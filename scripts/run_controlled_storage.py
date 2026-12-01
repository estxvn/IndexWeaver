"""Run the finite x86 storage matrix after the earlier local servers have stopped."""

import argparse
import ctypes
from ctypes import wintypes
from datetime import datetime, timedelta, timezone
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
from zipfile import ZipFile


PRIOR_AUDIT_FORMAT = "omp-index-prior-runs-v1"
RUNTIME_BANNER = re.compile(r"(?m)^Starting open\.mp server \(([\d.]+)\) from commit ([0-9a-f]{40})$")
SOAK_PROGRESS = re.compile(r"idx-runtime: soak elapsed=(\d+) operations=(\d+)")


def utc():
    return datetime.now(timezone.utc).isoformat()


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def write_json(path, value):
    temporary = path.with_suffix(".pending")
    temporary.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)


def capture(*command):
    return subprocess.check_output(command, text=True).strip()


class WindowsHost:
    def __init__(self):
        self.api = ctypes.WinDLL("kernel32", use_last_error=True)
        self.api.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
        self.api.OpenProcess.restype = wintypes.HANDLE
        self.api.CloseHandle.argtypes = (wintypes.HANDLE,)
        self.api.GetProcessTimes.argtypes = (wintypes.HANDLE, *((ctypes.POINTER(ctypes.c_uint64),) * 4))
        self.api.GetExitCodeProcess.argtypes = (wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD))
        self.api.GetSystemTimes.argtypes = (ctypes.POINTER(ctypes.c_uint64),) * 3
        self.api.GetCurrentProcess.restype = wintypes.HANDLE
        self.api.GetProcessAffinityMask.argtypes = (wintypes.HANDLE, *((ctypes.POINTER(ctypes.c_size_t),) * 2))
        self.api.SetProcessAffinityMask.argtypes = (wintypes.HANDLE, ctypes.c_size_t)

    def earlier_process_active(self, pid, started):
        handle = self.api.OpenProcess(0x1000, False, pid)
        if not handle:
            if ctypes.get_last_error() == 87:
                return False
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            times = [ctypes.c_uint64() for _ in range(4)]
            status = wintypes.DWORD()
            if not self.api.GetProcessTimes(handle, *map(ctypes.byref, times)):
                raise ctypes.WinError(ctypes.get_last_error())
            if not self.api.GetExitCodeProcess(handle, ctypes.byref(status)):
                raise ctypes.WinError(ctypes.get_last_error())
            filetime_epoch = datetime(1601, 1, 1, tzinfo=timezone.utc)
            process_start = filetime_epoch + timedelta(microseconds=times[0].value // 10)
            return status.value == 259 and abs((process_start - started).total_seconds()) < 10
        finally:
            self.api.CloseHandle(handle)

    def temporary_server_active(self):
        # A stopped launcher alone does not establish that its server stopped.
        command = (
            "$ErrorActionPreference='Stop'; "
            "$servers=Get-CimInstance Win32_Process -Filter \"Name='omp-server.exe'\" | Where-Object { "
            "!$_.ExecutablePath -or $_.ExecutablePath -match 'omp-index-runtime-' }; "
            "if ($servers) { 'running' } else { 'stopped' }"
        )
        status = capture("powershell.exe", "-NoProfile", "-NonInteractive", "-Command", command)
        if status not in ("running", "stopped"):
            raise RuntimeError("Could not establish whether a Windows runtime is still active")
        return status == "running"

    def cpu_times(self):
        values = [ctypes.c_uint64() for _ in range(3)]
        if not self.api.GetSystemTimes(*map(ctypes.byref, values)):
            raise ctypes.WinError(ctypes.get_last_error())
        idle, kernel, user = (value.value for value in values)
        return idle, kernel + user

    def measure(self, cpu, command):
        process = self.api.GetCurrentProcess()
        affinity = ctypes.c_size_t()
        system = ctypes.c_size_t()
        if not self.api.GetProcessAffinityMask(process, ctypes.byref(affinity), ctypes.byref(system)):
            raise ctypes.WinError(ctypes.get_last_error())
        if not self.api.SetProcessAffinityMask(process, 1 << cpu):
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            subprocess.run(command, check=True)
        finally:
            if not self.api.SetProcessAffinityMask(process, affinity.value):
                raise ctypes.WinError(ctypes.get_last_error())


def interrupted_disposition(saved, launch, result_status, stopped, observed_at):
    platform = launch["platform"]
    log = (saved / (platform + ".log")).read_text(encoding="utf-8")
    banner = RUNTIME_BANNER.search(log)
    marks = list(SOAK_PROGRESS.finditer(log))
    if not banner or not marks or "idx-runtime: soak complete" in log:
        raise ValueError(f"Missing or ambiguous interruption evidence for {platform}")
    elapsed, operations = map(int, marks[-1].groups())
    if not 0 < elapsed < launch["duration_seconds"] * 1000 or operations <= 0:
        raise ValueError(f"No incomplete workload checkpoint for {platform}")
    return {
        "platform": platform, "status": "interrupted",
        "requested_seconds": launch["duration_seconds"],
        "component_sha256": launch["component_sha256"],
        "observed_runtime": {"version": banner[1], "source_commit": banner[2]},
        "last_workload_checkpoint": {"elapsed_ms": elapsed, "operations": operations},
        "original_runner_status": result_status,
        "observed_stopped_utc": observed_at, "process": stopped,
    }


def archive_previous(args, launches, stopped):
    saved = args.output / "prior-runs"
    saved.mkdir()
    observed_at = utc()
    continuity = {}
    for name, launch in launches.items():
        platform = launch["platform"]
        if platform != name + "-x86" or launch["duration_seconds"] != 86400:
            raise ValueError(f"Invalid launch evidence for {platform}")
        source = args.previous / (platform + ".json")
        result_status = None
        if source.is_file():
            result = read_json(source)
            result_status = result["status"]
            if (result_status not in ("passed", "failed", "running") or result["requested_seconds"] != 86400
                    or result["platform"] != platform or result["component_sha256"] != launch["component_sha256"]):
                raise ValueError(f"Mismatched runner evidence for {platform}")
            shutil.copy2(source, saved / source.name)
        for suffix in (".log", "-pawn.log", "-rss.jsonl"):
            evidence = args.previous / (platform + suffix)
            shutil.copy2(evidence, saved / evidence.name)
        shutil.copy2(args.previous / (name + "-launch.json"), saved / (name + "-launch.json"))
        samples = [json.loads(line)["elapsed_seconds"] for line in
                   (saved / (platform + "-rss.jsonl")).read_text(encoding="utf-8").splitlines()]
        gaps = [later - earlier for earlier, later in zip(samples, samples[1:])]
        disposition = result_status
        if result_status in (None, "running"):
            if not samples:
                raise ValueError(f"Missing recorded samples for {platform}")
            interrupted = interrupted_disposition(saved, launch, result_status, stopped[platform], observed_at)
            write_json(saved / (platform + "-interrupted.json"), interrupted)
            disposition = interrupted["status"]
        continuity[platform] = {"reported_status": result_status, "disposition": disposition,
                               "samples": len(samples),
                               "maximum_sampling_gap_seconds": max(gaps, default=None),
                               "nonmonotonic_samples": sum(gap <= 0 for gap in gaps)}
    write_json(saved / "audit-snapshot.json", {
        "format": PRIOR_AUDIT_FORMAT, "observed_utc": observed_at,
        "processes": stopped, "continuity": continuity,
        "files": {file.name: hashlib.sha256(file.read_bytes()).hexdigest()
                  for file in sorted(saved.iterdir()) if file.is_file()},
    })
    return saved


def wait_for_previous(args, host, report):
    launches = {name: read_json(args.previous / (name + "-launch.json")) for name in ("windows", "linux")}
    starts = {name: datetime.fromisoformat(record["start_utc"]) for name, record in launches.items()}
    deadline = max(starts.values()) + timedelta(hours=26)
    report("waiting_for_previous_runs", deadline_utc=deadline.isoformat())
    while True:
        windows = host.earlier_process_active(launches["windows"]["pid"], starts["windows"])
        linux = json.loads(capture("docker", "inspect", "--format", "{{json .State}}",
                                   launches["linux"]["container"]))
        observed_start = datetime.fromisoformat(linux["StartedAt"])
        if abs((observed_start - starts["linux"]).total_seconds()) >= 10:
            raise ValueError("The earlier Linux container start does not match its launch evidence")
        if not windows and linux["Status"] in ("exited", "dead") and linux["Running"] is False:
            if not host.temporary_server_active():
                return archive_previous(args, launches, {
                    "windows-x86": {"pid": launches["windows"]["pid"], "running": False,
                                    "temporary_server_running": False},
                    "linux-x86": {"container": launches["linux"]["container"], "running": False,
                                  "state": linux["Status"], "exit_code": linux["ExitCode"],
                                  "oom_killed": linux["OOMKilled"], "finished_utc": linux["FinishedAt"]},
                })
        if datetime.now(timezone.utc) >= deadline:
            raise RuntimeError("An earlier process remains active after its qualification window")
        time.sleep(60)


def quiet_window(host, args, platform):
    samples = []
    consecutive = 0
    for _ in range(30):
        idle_before, total_before = host.cpu_times()
        time.sleep(5)
        idle_after, total_after = host.cpu_times()
        used = 100 * (1 - (idle_after - idle_before) / (total_after - total_before))
        samples.append({"utc": utc(), "total_cpu_percent": round(used, 2)})
        consecutive = consecutive + 1 if used <= args.maximum_cpu_percent else 0
        if consecutive == 3:
            break
    write_json(args.output / (platform + "-host-quiet.json"), {
        "limit_percent": args.maximum_cpu_percent, "samples": samples,
    })
    if consecutive != 3:
        raise RuntimeError(f"The host did not meet the quiet window for {platform}")


def execute(args, report):
    repo = args.repository
    if capture("git", "-C", str(repo), "branch", "--show-current") != "refactor/omp-index-v2":
        raise ValueError("Use the refactor/omp-index-v2 source checkout")
    if capture("git", "-C", str(repo), "rev-parse", "--verify", args.commit + "^{commit}") != args.commit:
        raise ValueError("Pass the full immutable source commit")
    subprocess.run(["git", "-C", str(repo), "merge-base", "--is-ancestor", args.commit, "HEAD"], check=True)
    host = WindowsHost()
    prior = wait_for_previous(args, host, report)
    report("snapshotting")
    source_zip = args.output / "source.zip"
    source = args.output / "source"
    subprocess.run(["git", "-C", str(repo), "archive", "--format=zip", f"--output={source_zip}", args.commit],
                   check=True)
    with ZipFile(source_zip) as archive:
        archive.extractall(source)
    experiment = source / "benchmarks" / "engine_selection"
    windows_build = args.output / "build-windows"
    report("building_windows")
    subprocess.run([args.cmake, "-S", str(experiment), "-B", str(windows_build), "-A", "Win32",
                    f"-DPython3_EXECUTABLE={sys.executable}", f"-DOMP_INDEX_ENGINE_SOURCE_COMMIT={args.commit}"],
                   check=True)
    subprocess.run([args.cmake, "--build", str(windows_build), "--config", "Release", "--parallel", "2"], check=True)
    report("checking_windows_idle")
    quiet_window(host, args, "windows-x86")
    report("measuring_windows", benchmark_cpu=args.cpu)
    host.measure(args.cpu, [sys.executable, str(experiment / "measure.py"), "--build", str(windows_build),
                            "--config", "Release", "--evidence-dir", str(prior),
                            "--output", str(args.output / "windows-x86")])

    docker = ["docker", "run", "--rm", "--network", "none", "--cpuset-cpus", str(args.cpu),
              "--mount", f"type=bind,source={args.output},target=/results",
              "--mount", f"type=bind,source={args.history},target=/history,readonly",
              "--mount", f"type=bind,source={args.robin},target=/robin,readonly",
              "--env", f"EVALUATED_COMMIT={args.commit}", args.linux_image, "sh", "-ec"]
    report("building_linux")
    subprocess.run(docker + [
        'cmake -S /results/source/benchmarks/engine_selection -B /results/build-linux -G Ninja '
        '-DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS=-m32 -DOMP_INDEX_ENGINE_SOURCE_COMMIT="$EVALUATED_COMMIT"\n'
        'cmake --build /results/build-linux --parallel 1'
    ], check=True)
    report("checking_linux_idle")
    quiet_window(host, args, "linux-x86")
    report("measuring_linux", benchmark_cpu=args.cpu)
    subprocess.run(docker + [
        "python3 /results/source/benchmarks/engine_selection/measure.py --build /results/build-linux "
        "--config Release --evidence-dir /results/prior-runs --output /results/linux-x86\n"
        "python3 /results/source/benchmarks/run_history.py --history /history --robin /robin "
        "--build /tmp/history-engine --output /results/historical-linux-x86.csv --arch x86"
    ], check=True)
    report("complete")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("repository", "previous", "output", "history", "robin"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--cmake", required=True)
    parser.add_argument("--linux-image", required=True)
    parser.add_argument("--cpu", type=int, default=9)
    parser.add_argument("--maximum-cpu-percent", type=int, default=15)
    args = parser.parse_args()
    for option in ("repository", "previous", "history", "robin"):
        setattr(args, option, getattr(args, option).resolve(strict=True))
    args.output = args.output.resolve()
    if args.output.is_relative_to(args.repository):
        parser.error("Use a new result directory outside the source checkout")
    if not 0 <= args.cpu <= 30 or not 5 <= args.maximum_cpu_percent <= 50:
        parser.error("CPU or quiet-window percentage is out of range")
    args.output.mkdir()

    def report(phase, **details):
        write_json(args.output / "state.json", {"phase": phase, "source_commit": args.commit, "utc": utc(), **details})

    try:
        execute(args, report)
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as error:
        report("blocked", reason=str(error))
        raise


if __name__ == "__main__":
    main()
