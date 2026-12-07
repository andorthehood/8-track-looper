"""Host checks for v1 status decoding and debugger transport boundaries."""

import importlib.util
from pathlib import Path
import subprocess
import unittest
from unittest.mock import Mock, patch


MODULE_PATH = Path(__file__).resolve().parents[1] / "tools" / "read_status.py"
SPEC = importlib.util.spec_from_file_location("looper_read_status", MODULE_PATH)
status = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(status)


def status_words():
    # At 200 MHz, 25,062 ticks represent 125.31 us or 12.531% of 1 ms.
    return [2, status.STATUS_MAGIC, status.STATUS_VERSION, 12345, 25062,
            200000000, 3, 4, 192000, 96000, 0x0201,
            7 | (0x0800 << 8), 2468, 246, 1]


class DecodeStatusTests(unittest.TestCase):
    def test_decodes_timing_position_modes_and_packed_flags(self):
        result = status.decode_status(status_words())
        self.assertEqual(result["callback_count"], 12345)
        self.assertEqual(result["max_callback_us"], 125.31)
        self.assertEqual(result["max_callback_percent"], 12.531)
        self.assertEqual(result["callback_deadline_misses"], 3)
        self.assertEqual(result["benchmark_phase"], 4)
        self.assertTrue(result["benchmark_enabled"])
        self.assertEqual(result["length_seconds"], 4.0)
        self.assertEqual(result["position"], 96000)
        self.assertEqual(result["mode_bits"], "0201")
        self.assertEqual(result["armed_mode_bits"], "0800")
        self.assertTrue(result["clipping"])
        self.assertTrue(result["gate_high"])
        self.assertTrue(result["gate_waiting_for_low"])
        self.assertEqual(result["led_updates"], 2468)
        self.assertEqual(result["oled_updates"], 246)

    def test_normal_unarmed_capture_has_no_gate_or_benchmark_flags(self):
        words = status_words()
        words[11] = words[14] = 0
        result = status.decode_status(words)
        self.assertFalse(result["benchmark_enabled"])
        self.assertFalse(result["clipping"])
        self.assertFalse(result["gate_high"])
        self.assertFalse(result["gate_waiting_for_low"])
        self.assertEqual(result["armed_mode_bits"], "0000")

    def test_rejects_wrong_protocol_shape_magic_or_version(self):
        variants = [status_words()[:-1], status_words() + [0]]
        for index, value in [(1, 0), (2, 2), (3, -1), (3, 0x100000000)]:
            words = status_words()
            words[index] = value
            variants.append(words)
        for words in variants:
            with self.subTest(words=words), self.assertRaises(RuntimeError):
                status.decode_status(words)

    def test_rejects_incomplete_capture_and_uninitialized_clock(self):
        for index, value in [(0, 3), (5, 0)]:
            words = status_words()
            words[index] = value
            with self.subTest(index=index), self.assertRaises(RuntimeError):
                status.decode_status(words)


class StatusTransportTests(unittest.TestCase):
    def test_watch_reader_resolves_elf_symbols_only_once(self):
        loader = Mock(return_value=status.StatusAddresses(0x20000000, 0x2000003C))
        transport = Mock(side_effect=[status_words(), status_words()])
        reader = status.StatusReader("firmware.elf", symbol_loader=loader,
                                     transport=transport)
        self.assertEqual(reader.read()["callback_count"], 12345)
        self.assertEqual(reader.read()["callback_count"], 12345)
        loader.assert_called_once_with(Path("firmware.elf"))
        self.assertEqual(transport.call_count, 2)
        transport.assert_called_with(0x20000000, 0x2000003C)

    def test_symbol_loader_uses_exported_c_names(self):
        output = "20000000 B looper_debug\n2000003c B looper_debug_request\n"
        with patch.object(status.subprocess, "check_output", return_value=output) as command:
            addresses = status.load_status_addresses(Path("firmware.elf"))
        self.assertEqual(addresses, (0x20000000, 0x2000003C))
        command.assert_called_once_with(
            ["arm-none-eabi-nm", "--defined-only", "firmware.elf"], text=True)

    def test_symbol_loader_rejects_missing_request_symbol(self):
        with patch.object(status.subprocess, "check_output",
                          return_value="20000000 B looper_debug\n"):
            with self.assertRaisesRegex(RuntimeError, "looper_debug_request"):
                status.load_status_addresses(Path("wrong.elf"))

    def test_openocd_transport_requests_fifteen_words_without_halting(self):
        words = status_words()
        result = subprocess.CompletedProcess([], 0,
            stdout="LOOPER_STATUS " + " ".join(map(str, words)) + "\n", stderr="")
        with patch.object(status.subprocess, "run", return_value=result) as command:
            self.assertEqual(status.read_status_words(0x20000000, 0x2000003C), words)
        args = command.call_args.args[0]
        self.assertEqual(args[0], "openocd")
        self.assertIn("read_memory $addr 32 15", args[-1])
        self.assertIn("mww $req 1", args[-1])
        self.assertNotIn("halt", args[-1])

    def test_transport_parser_keeps_tool_errors_separate_from_decoder(self):
        for output, code in [("no status", 0), ("LOOPER_STATUS 1 2 3\n", 1),
                             ("LOOPER_STATUS invalid\n", 0)]:
            with self.subTest(output=output), self.assertRaises(RuntimeError):
                status.parse_status_output(output, code)


if __name__ == "__main__":
    unittest.main()
