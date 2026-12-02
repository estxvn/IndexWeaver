import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from package import REQUIRED_FILES, verify_contents
from qualification_evidence import exact_package, rss_summary, verify_workload


def sample_line(elapsed_ms, ticks, checks, gap_ms):
    capacity = ticks // 256 + (ticks > 0)
    operations = 216 * ticks + 4107 * capacity
    return ("idx-qualification: sample "
            f"elapsed_ms={elapsed_ms} ticks={ticks} operations={operations} "
            f"moves={ticks * 8} reuses={ticks * 8} capacity={capacity} checks={checks} "
            f"hot=24576 tick_ms=2 gap_ms={gap_ms} pairs_bytes=589824 groups_bytes=1900656")


def workload(duration, interval, last_gap=100):
    lines = ["idx-qualification: begin profile=1 pair_rows=16384 group_rows=32768 "
             "tick_ms=100 sample_ms=60000", sample_line(0, 0, 1, 0)]
    milestones = list(range(interval, duration, interval)) + [duration]
    for checks, elapsed in enumerate(milestones, start=2):
        lines.append(sample_line(elapsed * 1000, elapsed * 10 - 1, checks,
                                 last_gap if elapsed == duration else 101))
    ticks = duration * 10 - 1
    operations = 216 * ticks + 4107 * (ticks // 256 + 1)
    lines.append(f"idx-runtime: soak complete seconds={duration} operations={operations}")
    return "\n".join(lines)


def process_samples(seconds):
    epoch = 1_800_000_000_000_000_000
    monotonic = 1_000_000_000
    span = seconds * 1_000_000_000
    process = {
        "monotonic_started_ns": monotonic, "monotonic_ended_ns": monotonic + span,
        "epoch_started_ns": epoch, "epoch_ended_ns": epoch + span, "monotonic_elapsed_ns": span,
    }
    samples = [
        {"elapsed_seconds": elapsed, "bytes": 64000000, "epoch_ns": epoch + elapsed * 1_000_000_000,
         "monotonic_ns": monotonic + elapsed * 1_000_000_000}
        for elapsed in range(1, seconds, 15)
    ]
    return {"process": process, "rss_samples": samples}


class ContinuityTests(unittest.TestCase):
    def test_continuous_24_hours(self):
        result = process_samples(86428)
        verify_workload(workload(86400, 60), 86400, result, qualification=True)
        self.assertEqual(result["workload"]["elapsed_seconds"], 86400)
        self.assertEqual(len(result["workload"]["samples"]), 1441)
        self.assertEqual(result["memory"]["median_change_bytes"], 0)

    def test_short_run_is_only_a_smoke(self):
        result = process_samples(30)
        verify_workload(workload(6, 60), 6, result, qualification=False)
        with self.assertRaisesRegex(ValueError, "at least 24"):
            verify_workload(workload(6, 60), 6, result, qualification=True)

    def test_wall_time_cannot_cover_a_workload_gap(self):
        result = process_samples(86428)
        with self.assertRaisesRegex(ValueError, "heartbeat coverage"):
            verify_workload(workload(86400, 90), 86400, result, qualification=True)

    def test_stalled_callback_fails(self):
        result = process_samples(86428)
        with self.assertRaisesRegex(ValueError, "callback continuity"):
            verify_workload(workload(86400, 60, last_gap=20000), 86400, result,
                            qualification=True)

    def test_malformed_and_duplicate_telemetry_fail(self):
        output = workload(6, 60)
        lines = output.splitlines()
        for name, changed, error in (
            ("malformed", output.replace("hot=24576", "hot=bad", 1), "Missing or malformed"),
            ("duplicate profile", "\n".join([lines[0], output]), "Unexpected qualification workload profile"),
            ("duplicate completion", "\n".join([output, lines[-1]]), "Workload completion"),
        ):
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, error):
                verify_workload(changed, 6, process_samples(30), qualification=False)

    def test_progress_and_integrity_are_checked_separately(self):
        output = workload(120, 60)
        checkpoint = sample_line(60000, 599, 2, 101)
        for name, changed, error in (
            ("no progress", sample_line(60000, 0, 2, 101), "No workload progress"),
            ("skipped check", sample_line(60000, 599, 3, 101), "Wrong workload integrity"),
            ("wrong moves", checkpoint.replace("moves=4792", "moves=4791"), "disagrees with the model"),
        ):
            with self.subTest(name=name):
                self.assertIn(checkpoint, output)
                self.assertNotEqual(changed, checkpoint)
                with self.assertRaisesRegex(ValueError, error):
                    verify_workload(output.replace(checkpoint, changed), 120, process_samples(130),
                                    qualification=False)

    def test_host_monotonic_duration_must_also_reach_target(self):
        result = process_samples(5)
        with self.assertRaisesRegex(ValueError, "Workload completion"):
            verify_workload(workload(6, 60), 6, result, qualification=False)

    def test_rss_gap_fails(self):
        result = process_samples(600)
        del result["rss_samples"][8:13]
        with self.assertRaisesRegex(ValueError, "monotonic RSS observation gap"):
            rss_summary(result["rss_samples"], result["process"])

    def test_epoch_gap_fails_even_with_normal_monotonic_samples(self):
        result = process_samples(600)
        result["process"]["epoch_ended_ns"] += 90 * 1_000_000_000
        for sample in result["rss_samples"][10:]:
            sample["epoch_ns"] += 90 * 1_000_000_000
        with self.assertRaisesRegex(ValueError, "epoch RSS observation gap"):
            rss_summary(result["rss_samples"], result["process"])

    def test_rss_requires_positive_samples_in_clock_order(self):
        result = process_samples(60)
        samples = result["rss_samples"]
        samples[0]["bytes"] = None
        samples[1]["bytes"] = 0
        self.assertEqual(rss_summary(samples, result["process"])["missing_samples"], 2)
        with self.assertRaisesRegex(ValueError, "Missing resident memory samples"):
            rss_summary(samples[:3], result["process"])
        with self.assertRaisesRegex(ValueError, "clock discontinuity"):
            rss_summary(list(reversed(samples)), result["process"])


class ProvenanceTests(unittest.TestCase):
    def test_package_requires_exact_component_binary(self):
        build = {"project": "omp-index", "version": "2.0.0", "dependencies": {}}
        payload = {name: b"" for name in REQUIRED_FILES}
        payload["build-info.json"] = json.dumps(build).encode()
        payload["include/omp_index.inc"] = b'#define IDX_INCLUDE_VERSION "2.0.0"\n'
        for platform, extension in (("windows-x86", "dll"), ("linux-x86", "so")):
            with self.subTest(platform=platform), patch("package.require_x86") as require_x86:
                expected = f"components/Index.{extension}"
                old = f"components/omp-index.{extension}"
                current = payload | {expected: b"Index binary"}
                self.assertEqual(verify_contents(current.__getitem__, set(current), platform), build)
                require_x86.assert_called_once_with(b"Index binary", platform)
                stale = payload | {old: b"old binary"}
                with self.assertRaisesRegex(ValueError, "Missing package inputs"):
                    verify_contents(stale.__getitem__, set(stale), platform)
                mixed = current | stale
                with self.assertRaisesRegex(ValueError, "Unexpected package components"):
                    verify_contents(mixed.__getitem__, set(mixed), platform)

    def test_rejects_mixed_stage_and_source_revisions(self):
        expected = "8" * 40
        with tempfile.TemporaryDirectory() as temporary:
            stage = Path(temporary) / "stage"
            stage.mkdir()
            (stage / "data").write_bytes(b"")
            package = Path(temporary) / "candidate.zip"
            manifest = {
                "source_commit": expected, "commit": expected, "worktree_dirty": False,
                "files": {"data": "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
            }
            raw = json.dumps(manifest).encode()
            (stage / "manifest.json").write_bytes(raw)
            with zipfile.ZipFile(package, "w") as archive:
                archive.writestr("manifest.json", raw)
            with patch("qualification_evidence.verify_zip") as verifier:
                self.assertEqual(exact_package(package, stage, "linux-x86", expected)["source_commit"], expected)
                verifier.assert_called_once_with(package, "linux-x86")
                with self.assertRaisesRegex(ValueError, "requested clean Git commit"):
                    exact_package(package, stage, "linux-x86", "9" * 40)
                (stage / "manifest.json").write_bytes(raw + b"\n")
                with self.assertRaisesRegex(ValueError, "Staged manifest differs"):
                    exact_package(package, stage, "linux-x86", expected)
                (stage / "manifest.json").write_bytes(raw)
                (stage / "unexpected").write_bytes(b"")
                with self.assertRaisesRegex(ValueError, "staged payload differs"):
                    exact_package(package, stage, "linux-x86", expected)
                (stage / "unexpected").unlink()
                (stage / "data").write_bytes(b"changed")
                with self.assertRaisesRegex(ValueError, "staged payload differs"):
                    exact_package(package, stage, "linux-x86", expected)


if __name__ == "__main__":
    unittest.main()
