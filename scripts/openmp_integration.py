"""Run and qualify the installed Index component on the pinned open.mp runtime."""

import argparse
import ctypes
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import platform as host_platform
import re
import shutil
import socket
import struct
import subprocess
import tarfile
import tempfile
import time
import zipfile

from download_runtime import VERSION, check, sha256
from package import PLATFORMS, require_x86
from qualification_evidence import MINIMUM_SECONDS, RSS_INTERVAL_SECONDS, exact_package, verify_workload


LIMITS = {
    "max_slots": 1024,
    "max_registries_per_amx": 128,
    "max_pairs_per_registry": 1048576,
    "max_total_pairs": 2097152,
    "max_batch_rows": 4096,
    "max_requested_bytes": 134217728,
}


def utc_now():
    return datetime.now(timezone.utc).isoformat()


def write_evidence(path, result):
    partial = path.with_name(path.name + ".tmp")
    partial.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    partial.replace(path)


def resident_bytes(process):
    if os.name == "nt":
        from ctypes import wintypes

        class Counters(ctypes.Structure):
            _fields_ = [("size", wintypes.DWORD), ("faults", wintypes.DWORD)] + [
                (name, ctypes.c_size_t) for name in (
                    "peak_rss", "rss", "peak_paged_pool", "paged_pool", "peak_nonpaged_pool",
                    "nonpaged_pool", "page_file", "peak_page_file",
                )
            ]

        counters = Counters()
        counters.size = ctypes.sizeof(counters)
        read = ctypes.WinDLL("psapi.dll").GetProcessMemoryInfo
        read.argtypes = [wintypes.HANDLE, ctypes.POINTER(Counters), wintypes.DWORD]
        read.restype = wintypes.BOOL
        if read(wintypes.HANDLE(int(process._handle)), ctypes.byref(counters), counters.size):
            return counters.rss
        return None

    try:
        for line in Path(f"/proc/{process.pid}/status").read_text().splitlines():
            if line.startswith("VmRSS:"):
                return int(line.split()[1]) * 1024
    except (OSError, ValueError):
        return None
    return None


def unpack_verified(archive, platform, destination):
    check(archive, platform)
    if platform == "windows-x86":
        with zipfile.ZipFile(archive) as bundle:
            for member in bundle.infolist():
                if not (destination / member.filename).resolve().is_relative_to(destination):
                    raise ValueError(f"Unsafe archive member {member.filename}")
            bundle.extractall(destination)
        binary_name = "omp-server.exe"
    else:
        with tarfile.open(archive, "r:gz") as bundle:
            bundle.extractall(destination, filter="data")
        binary_name = "omp-server"
    servers = list(destination.rglob(binary_name))
    if len(servers) != 1:
        raise ValueError("The release must contain exactly one server executable")
    executable = servers[0]
    require_x86(executable.read_bytes(), platform)
    if os.name != "nt":
        executable.chmod(executable.stat().st_mode | 0o111)
    return executable


def compile_examples(args, server_directory, temporary):
    fixtures = {
        "smoke/runtime_mode.pwn": server_directory / "gamemodes/runtime_mode.amx",
        "smoke/runtime_survivor.pwn": server_directory / "filterscripts/runtime_survivor.amx",
    }
    examples = args.stage / "examples"
    for filename in fixtures:
        if not (examples / filename).is_file():
            raise ValueError(f"Missing runtime fixture {filename}")
    compiler_log = args.evidence.with_name(f"{args.evidence.stem}-pawn.log")
    hashes = {}
    with compiler_log.open("w", encoding="utf-8") as log:
        for number, source in enumerate(sorted(examples.rglob("*.pwn"))):
            relative = source.relative_to(examples).as_posix()
            output = fixtures.get(relative, temporary / f"example_{number}.amx")
            result = subprocess.run([
                str(args.pawncc), str(source), f"-i{args.stage / 'include'}", f"-i{source.parent}",
                f"-i{server_directory / 'qawno' / 'include'}", f"-o{output}", "-d3", "-E+",
                f"IDX_RUNTIME_SECONDS={args.duration}",
            ], cwd=server_directory, text=True, encoding="utf-8", errors="replace",
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
            log.write(f"{relative}\n{result.stdout}\n")
            if result.returncode or not output.is_file():
                raise ValueError(f"Pawn compilation failed for {relative}; see {compiler_log}")
            magic = output.read_bytes()[:6]
            if len(magic) != 6 or struct.unpack_from("<H", magic, 4)[0] != 0xF1E0:
                raise ValueError(f"Expected 32-bit AMX cells in {relative}")
            hashes[relative] = {"source_sha256": sha256(source), "amx_sha256": sha256(output)}
    return hashes


def loopback_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as handle:
        handle.bind(("127.0.0.1", 0))
        return handle.getsockname()[1]


def run_server(server, args, result):
    started = time.monotonic_ns()
    log = args.evidence.with_suffix(".log")
    memory_log = args.evidence.with_name(f"{args.evidence.stem}-rss.jsonl")
    result["rss_log"] = memory_log.name
    sample_period = RSS_INTERVAL_SECONDS if args.duration >= 600 else 1
    result["process"] = {"started_utc": utc_now(), "monotonic_started_ns": started,
                         "epoch_started_ns": time.time_ns(),
                         "rss_interval_seconds": sample_period}
    write_evidence(args.evidence, result)
    with log.open("w", encoding="utf-8") as output, memory_log.open("w", encoding="utf-8", buffering=1) as samples:
        process = subprocess.Popen(
            [str(server)], cwd=server.parent, stdin=subprocess.DEVNULL,
            stdout=output, stderr=subprocess.STDOUT,
            creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
        )
        try:
            while process.poll() is None:
                sampled_at = time.monotonic_ns()
                elapsed = (sampled_at - started) / 1e9
                if elapsed > args.duration + 120:
                    raise TimeoutError("Runtime did not complete the requested workload")
                sample = {"elapsed_seconds": round(elapsed, 3), "monotonic_ns": sampled_at,
                          "epoch_ns": time.time_ns(),
                          "bytes": resident_bytes(process)}
                samples.write(json.dumps(sample) + "\n")
                result["rss_samples"].append(sample)
                try:
                    process.wait(timeout=sample_period)
                except subprocess.TimeoutExpired:
                    continue
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=20)
            finished = time.monotonic_ns()
            result["process"].update(ended_utc=utc_now(), monotonic_ended_ns=finished,
                                     epoch_ended_ns=time.time_ns(),
                                     monotonic_elapsed_ns=finished - started)
            result["elapsed_seconds"] = round((finished - started) / 1e9, 3)
            result["server_exit_code"] = process.returncode
    return log.read_text(encoding="utf-8", errors="replace")


def verify_log(output, args, result):
    binary = PLATFORMS[result["platform"]]
    loaded = re.findall(
        r"(?m)^[ \t]*Successfully loaded component Index \([^)]+\) with UID 66a7b41ca0d8f3cf$",
        output,
    )
    # The loader reports successful construction before inserting each component by UID.
    expected_loads = 2 if args.verify_duplicate_uid else 1
    if output.splitlines().count(f"Loading component {binary}") != 1 or len(loaded) != expected_loads:
        raise ValueError(f"The official loader did not report loading {binary} as Index with the expected UID")
    expected = {
        "idx-runtime: gamemode passed": 3,
        "idx-runtime: group associations passed": 3,
        "idx-runtime: gamemode exit": 3,
        "idx-runtime: survivor load": 2,
        "idx-runtime: survivor unload": 2,
        "idx-runtime: survivor reset 1": 1,
        "idx-runtime: survivor reset 2": 1,
        "idx-runtime: filterscript reload passed": 1,
        "idx-runtime: complete": 1,
    }
    result["markers"] = {marker: output.count(marker) for marker in expected}
    if result["server_exit_code"] != 0 or "idx-runtime: FAIL" in output or result["markers"] != expected:
        raise ValueError("Unexpected lifecycle markers or exit status; inspect the server log")
    if args.verify_duplicate_uid and not re.search(r"conflicting UID\s+66a7b41ca0d8f3cf", output, re.IGNORECASE):
        raise ValueError("The official loader did not log the expected duplicate UID")
    if args.duration:
        verify_workload(output, args.duration, result, args.qualification)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--pawncc", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--duration", type=int, default=0, help="Seconds of sustained work after two GMX cycles")
    parser.add_argument("--qualification", action="store_true",
                        help="Require at least 24 hours and exact verified candidate provenance")
    parser.add_argument("--package", type=Path, help="Verified candidate ZIP matching the extracted stage")
    parser.add_argument("--expected-commit", help="Exact clean source commit for the candidate")
    parser.add_argument("--verify-duplicate-uid", action="store_true",
                        help="Probe official loader collision detection with a second copy of the component")
    args = parser.parse_args()
    if not 0 <= args.duration <= 259200:
        parser.error("duration must be in 0..259200 seconds")
    if args.qualification and (args.duration < MINIMUM_SECONDS or not args.package
                               or not re.fullmatch("[0-9a-f]{40}", args.expected_commit or "")
                               or args.verify_duplicate_uid):
        parser.error("Qualification requires at least 86400 seconds, --package, a full "
                     "--expected-commit, and a single installed component")
    if not args.qualification and (args.package or args.expected_commit):
        parser.error("--package and --expected-commit require --qualification")
    if args.duration >= MINIMUM_SECONDS and not args.qualification:
        parser.error("Runs of 24 hours or longer require --qualification")
    args.stage = args.stage.resolve()
    args.pawncc = args.pawncc.resolve()
    args.evidence = args.evidence.resolve()
    args.evidence.parent.mkdir(parents=True, exist_ok=True)
    platform = "windows-x86" if os.name == "nt" else "linux-x86"
    binary = PLATFORMS[platform]
    component = args.stage / "components" / binary
    result = {
        "status": "running",
        "platform": platform,
        "host": {"system": host_platform.system(), "release": host_platform.release(),
                 "machine": host_platform.machine(), "cpu_count": os.cpu_count(),
                 "python": host_platform.python_version()},
        "runtime_version": VERSION,
        "requested_seconds": args.duration,
        "qualification_requested": args.qualification,
        "duplicate_uid_probe": args.verify_duplicate_uid,
        "rss_samples": [],
    }
    try:
        if args.qualification:
            result.update(exact_package(args.package, args.stage, platform, args.expected_commit))
        result["runtime_sha256"] = check(args.archive, platform)
        result["component_sha256"] = sha256(component)
        result["pawncc_sha256"] = sha256(args.pawncc)
        result["runner_sha256"] = sha256(Path(__file__))
        result["evidence_validator_sha256"] = sha256(Path(__file__).with_name("qualification_evidence.py"))
        require_x86(component.read_bytes(), platform)
        # The x86 runtime uses 32-bit filesystem calls. Keep its working
        # tree on the OS temporary volume even when evidence is bind-mounted.
        with tempfile.TemporaryDirectory(prefix="omp-index-runtime-") as dirname:
            temporary = Path(dirname).resolve()
            server = unpack_verified(args.archive, platform, temporary)
            result["runtime_executable_sha256"] = sha256(server)
            for directory in ("gamemodes", "filterscripts", "scriptfiles", "components"):
                (server.parent / directory).mkdir(exist_ok=True)
            target = server.parent / "components" / binary
            shutil.copy2(component, target)
            if sha256(target) != result["component_sha256"]:
                raise ValueError("Runtime component bytes differ from the installed candidate")
            if args.verify_duplicate_uid:
                shutil.copy2(target, target.with_stem(f"{target.stem}-duplicate"))
            result["pawn_inputs"] = compile_examples(args, server.parent, temporary)
            result["include_sha256"] = sha256(args.stage / "include" / "omp_index.inc")
            config = {
                "name": "Index isolated integration",
                "announce": False,
                "enable_query": False,
                "network": {"bind": "127.0.0.1", "port": loopback_port()},
                "artwork": {"enable": False},
                "rcon": {"enable": False},
                "omp_index": LIMITS,
                "pawn": {"main_scripts": ["runtime_mode 1"], "side_scripts": ["filterscripts/runtime_survivor"], "legacy_plugins": []},
            }
            config_path = server.parent / "config.json"
            config_path.write_text(json.dumps(config), encoding="utf-8")
            result["configuration"] = config
            result["configuration_sha256"] = sha256(config_path)
            verify_log(run_server(server, args, result), args, result)
            result["status"] = "passed"
    except (OSError, ValueError, KeyError, subprocess.SubprocessError, tarfile.TarError, zipfile.BadZipFile,
            KeyboardInterrupt) as error:
        result["error"] = str(error)
        raise SystemExit(str(error)) from error
    finally:
        if result["status"] == "running":
            result["status"] = "failed"
        write_evidence(args.evidence, result)
    print(f"Verified {platform} {VERSION}; evidence at {args.evidence}")


if __name__ == "__main__":
    main()
