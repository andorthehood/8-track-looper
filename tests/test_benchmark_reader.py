"""Benchmark protocol and runner-control tests; never connect to a device."""

import argparse
from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import benchmark_field as benchmark  # noqa: E402


def metrics_packet(counts=(100, 30000, 5000, 5000, 5000), phase=4):
    total = sum(counts)
    words = [2, benchmark.BENCHMARK_MAGIC, 1, 240_000_000, total,
             total // 5, total * 3, 5, phase]
    for count in counts:
        ticks = count * 180_000
        words.extend((count, 200_000 if count else 0,
                      ticks & 0xFFFFFFFF, ticks >> 32))
    return words


def status_packet():
    return [2, 0x38544C50, 1, 45100, 200_000, 240_000_000, 0, 4,
            1_440_000, 1000, 0xAAAA, 0, 9000, 900, 1]


class BenchmarkPacketTests(unittest.TestCase):
    def test_decodes_all_phase_counts_and_64_bit_tick_totals(self):
        decoded = benchmark.decode_benchmark(metrics_packet())
        self.assertEqual(decoded["callback_count"], 45100)
        self.assertEqual(decoded["current_phase"], 4)
        phase = decoded["phases"][1]
        self.assertEqual(phase["callback_count"], 30000)
        self.assertEqual(phase["sum_ticks"], 5_400_000_000)
        self.assertAlmostEqual(phase["mean_us"], 750.0)
        self.assertAlmostEqual(phase["max_us"], 833.3333333333334)

    def test_unvisited_phases_have_no_mean(self):
        decoded = benchmark.decode_benchmark(metrics_packet((100, 50, 0, 0, 0), 1))
        self.assertIsNone(decoded["phases"][2]["mean_us"])
        self.assertEqual(decoded["phases"][2]["max_us"], 0)

    def test_rejects_bad_shape_word_types_and_range(self):
        cases = [metrics_packet()[:-1], metrics_packet() + [0]]
        for invalid in (-1, 0x100000000, 1.5, True):
            packet = metrics_packet()
            packet[10] = invalid
            cases.append(packet)
        for packet in cases:
            with self.subTest(packet=packet), self.assertRaises(RuntimeError):
                benchmark.decode_benchmark(packet)

    def test_rejects_incomplete_or_wrong_protocol_packets(self):
        for index, value in ((0, 3), (1, 0), (2, 2), (3, 0), (7, 4), (8, 5)):
            packet = metrics_packet()
            packet[index] = value
            with self.subTest(index=index), self.assertRaises(RuntimeError):
                benchmark.decode_benchmark(packet)

    def test_rejects_phase_total_mismatch(self):
        packet = metrics_packet()
        packet[4] += 1
        with self.assertRaisesRegex(RuntimeError, "do not sum"):
            benchmark.decode_benchmark(packet)

    def test_rejects_inconsistent_timing_sums(self):
        for low, high in ((1, 0), (0xFFFFFFFF, 0xFFFFFFFF)):
            packet = metrics_packet()
            packet[11:13] = [low, high]
            with self.subTest(total=(high << 32) | low), self.assertRaises(RuntimeError):
                benchmark.decode_benchmark(packet)

    def test_rejects_measurements_in_empty_or_future_phases(self):
        packet = metrics_packet((100, 50, 0, 0, 0), 1)
        packet[18] = 1  # Phase 2 maximum with no phase-2 callbacks.
        with self.assertRaises(RuntimeError):
            benchmark.decode_benchmark(packet)
        packet = metrics_packet()
        packet[8] = 3
        with self.assertRaisesRegex(RuntimeError, "future"):
            benchmark.decode_benchmark(packet)

    def test_rejects_invalid_publication_count(self):
        packet = metrics_packet()
        packet[5] = packet[4] + 1
        with self.assertRaisesRegex(RuntimeError, "publications"):
            benchmark.decode_benchmark(packet)

    def test_valid_capture_allows_small_counter_lag_between_windows(self):
        status = benchmark.decode_status(status_packet())
        status["callback_count"] -= 2
        benchmark.validate_capture(status, benchmark.decode_benchmark(metrics_packet()))

    def test_capture_requires_stress_workload_and_deadline_margin(self):
        decoded = benchmark.decode_benchmark(metrics_packet())
        for key, value in (("benchmark_enabled", False), ("length_seconds", 4),
                           ("callback_deadline_misses", 1), ("tick_hz", 1),
                           ("callback_count", 45101), ("benchmark_phase", 5)):
            status = benchmark.decode_status(status_packet())
            status[key] = value
            with self.subTest(key=key), self.assertRaises(RuntimeError):
                benchmark.validate_capture(status, decoded)
        decoded["phases"][4]["max_ticks"] = 240000
        with self.assertRaisesRegex(RuntimeError, "deadline"):
            benchmark.validate_capture(benchmark.decode_status(status_packet()), decoded)

    def test_symbol_parser_requires_exact_four_aligned_addresses(self):
        output = "\n".join(
            f"{0x20000000 + index * 64:08x} B {name}"
            for index, name in enumerate(benchmark.SYMBOL_NAMES)
        )
        addresses = benchmark.parse_symbols(output)
        self.assertEqual(set(addresses), set(benchmark.SYMBOL_NAMES))
        with self.assertRaises(RuntimeError):
            benchmark.parse_symbols(output.splitlines()[0])
        with self.assertRaises(RuntimeError):
            benchmark.parse_symbols(output.replace("20000000", "20000001"))


class BenchmarkRunnerTests(unittest.TestCase):
    def test_first_capture_can_retry_while_audio_initializes(self):
        trial = {"index": 1, "snapshots": [], "completed": False}
        args = argparse.Namespace(timeout=75, trials=1, interval=5)
        with mock.patch.object(
            benchmark, "read_windows",
            side_effect=[benchmark.CaptureUnavailable("audio is starting"),
                         (status_packet(), metrics_packet())],
        ) as reader, mock.patch.object(benchmark.time, "sleep"), redirect_stdout(StringIO()):
            benchmark._collect_trial(trial, {}, args)
        self.assertTrue(trial["completed"])
        self.assertEqual(reader.call_count, 2)
        self.assertTrue(trial["snapshots"][0]["initializing"])
        self.assertEqual(trial["snapshots"][1]["benchmark_words"], metrics_packet())

    def test_zero_initialized_window_retries_but_wrong_normal_image_fails(self):
        trial = {"index": 1, "snapshots": [], "completed": False}
        args = argparse.Namespace(timeout=75, trials=1, interval=5)
        with mock.patch.object(
            benchmark, "read_windows",
            side_effect=[([0] * 15, [0] * 29), (status_packet(), metrics_packet())],
        ), mock.patch.object(benchmark.time, "sleep"), redirect_stdout(StringIO()):
            benchmark._collect_trial(trial, {}, args)
        self.assertTrue(trial["completed"])
        normal = status_packet()
        normal[14] = 0
        trial = {"index": 1, "snapshots": []}
        with mock.patch.object(benchmark, "read_windows", return_value=(normal, [0] * 29)):
            with self.assertRaisesRegex(RuntimeError, "normal firmware"):
                benchmark._collect_trial(trial, {}, args)

    def test_completed_trial_requires_the_common_phase_durations(self):
        trial = {"index": 1, "snapshots": [], "completed": False}
        args = argparse.Namespace(timeout=75, trials=1, interval=5)
        shortened = metrics_packet((100, 29999, 5000, 5000, 5000))
        status = status_packet()
        status[3] = shortened[4]
        with mock.patch.object(benchmark, "read_windows", return_value=(status, shortened)), \
                redirect_stdout(StringIO()):
            with self.assertRaisesRegex(RuntimeError, "common benchmark workload"):
                benchmark._collect_trial(trial, {}, args)

    def test_programmed_failure_still_restores_the_known_normal_image(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            image, normal, output = root / "benchmark.elf", root / "normal.elf", root / "run.json"
            image.write_bytes(b"frozen benchmark")
            normal.write_bytes(b"frozen normal")
            arguments = ["--elf", str(image), "--output", str(output), "--program",
                         "--restore-elf", str(normal), "--trials", "1"]
            with mock.patch.object(benchmark, "tool_versions", return_value={}), \
                    mock.patch.object(benchmark, "resolve_symbols", return_value={}), \
                    mock.patch.object(benchmark, "program_image", return_value="verified") as programmer, \
                    mock.patch.object(benchmark, "_collect_trial", side_effect=RuntimeError("injected failure")), \
                    redirect_stdout(StringIO()), redirect_stderr(StringIO()):
                result = benchmark.main(arguments)
            self.assertEqual(result, 1)
            self.assertEqual(programmer.call_args_list,
                             [mock.call(image.resolve()), mock.call(normal.resolve())])
            report = json.loads(output.read_text())
            self.assertFalse(report["success"])
            self.assertTrue(report["restore"]["success"])
            self.assertIn("injected failure", report["error"])
            self.assertEqual(report["benchmark_elf"]["sha256"], benchmark.image_metadata(image)["sha256"])

    def test_repeated_trials_require_programming_and_programming_requires_restore(self):
        for arguments in (["--elf", "x", "--output", "x", "--trials", "2"],
                          ["--elf", "x", "--output", "x", "--program", "--trials", "1"]):
            with self.subTest(arguments=arguments), redirect_stderr(StringIO()):
                with self.assertRaises(SystemExit) as error:
                    benchmark.parse_args(arguments)
                self.assertEqual(error.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
