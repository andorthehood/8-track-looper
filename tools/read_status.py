#!/usr/bin/env python3
"""Read the looper's uncached status window through ST-Link without halting it."""

import argparse
from collections import namedtuple
import json
from pathlib import Path
import re
import subprocess
import time


STATUS_MAGIC = 0x38544C50
STATUS_VERSION = 1
STATUS_WORD_COUNT = 15
SAMPLE_RATE = 48000
BLOCK_FRAMES = 48
StatusAddresses = namedtuple("StatusAddresses", "status request")


def decode_status(words):
    """Decode the stable v1 wire protocol, without invoking tools or hardware."""
    words = list(words)
    if (len(words) != STATUS_WORD_COUNT
            or any(not isinstance(word, int) or not 0 <= word <= 0xFFFFFFFF
                   for word in words)
            or words[1] != STATUS_MAGIC or words[2] != STATUS_VERSION):
        raise RuntimeError("Target does not contain the matching looper firmware")
    if words[0] & 1:
        raise RuntimeError("Target status is not a completed coherent capture")
    (_, _, _, count, ticks, tick_hz, misses, phase, length, position,
     modes, flags, led_updates, oled_updates, benchmark) = words
    if not tick_hz:
        raise RuntimeError("Audio has not initialized its timing clock")
    return {
        "callback_count": count,
        "max_callback_us": round(ticks * 1_000_000 / tick_hz, 3),
        "max_callback_percent": round(
            ticks * SAMPLE_RATE * 100 / (tick_hz * BLOCK_FRAMES), 3),
        "callback_deadline_misses": misses,
        "benchmark_phase": phase,
        "benchmark_enabled": bool(benchmark),
        "length_seconds": length / SAMPLE_RATE,
        "position": position,
        "mode_bits": f"{modes:04x}",
        "clipping": bool(flags & 1),
        "gate_high": bool(flags & 2),
        "gate_waiting_for_low": bool(flags & 4),
        "armed_mode_bits": f"{(flags >> 8) & 0xffff:04x}",
        "led_updates": led_updates,
        "oled_updates": oled_updates,
        "tick_hz": tick_hz,
    }


def load_status_addresses(elf):
    """Resolve both exported symbols once for a reader/watch session."""
    symbols = subprocess.check_output(
        ["arm-none-eabi-nm", "--defined-only", str(elf)], text=True
    )
    addresses = []
    for name in ("looper_debug", "looper_debug_request"):
        match = re.search(
            r"^([0-9a-fA-F]+)\s+\w\s+" + re.escape(name) + r"$",
            symbols, re.MULTILINE)
        if not match:
            raise RuntimeError(f"ELF has no {name} symbol")
        addresses.append(int(match.group(1), 16))
    return StatusAddresses(*addresses)


def parse_status_output(output, returncode=0):
    match = re.search(r"^LOOPER_STATUS (.*)$", output, re.MULTILINE)
    if returncode or not match:
        raise RuntimeError("Could not read a coherent running status:\n" + output)
    try:
        return [int(value, 0) for value in match.group(1).split()]
    except ValueError as error:
        raise RuntimeError("Debugger returned an invalid status word") from error


def read_status_words(status_address, request_address):
    """Request a frozen copy and transport its words through OpenOCD."""
    # The ISR services a one-shot request and then leaves this copy frozen.
    # Reading it does not need to fit inside the 1 ms audio block.
    command = (
        f"adapter speed 24000; init; set addr {status_address}; "
        f"set req {request_address}; mww $req 1; "
        "for {set i 0} {$i < 100} {incr i} { "
        "if {[lindex [read_memory $req 32 1] 0] == 0} { "
        f"set words [read_memory $addr 32 {STATUS_WORD_COUNT}]; "
        "puts \"LOOPER_STATUS $words\"; break; } }; shutdown"
    )
    result = subprocess.run(
        ["openocd", "-f", "interface/stlink.cfg", "-f", "target/stm32h7x.cfg", "-c", command],
        text=True, capture_output=True, timeout=15, check=False
    )
    return parse_status_output(result.stdout + result.stderr, result.returncode)


class StatusReader:
    def __init__(self, elf, *, symbol_loader=None, transport=None):
        loader = symbol_loader or load_status_addresses
        self.addresses = loader(Path(elf))
        self.transport = transport or read_status_words

    def read(self):
        return decode_status(self.transport(*self.addresses))


def read_status(elf):
    """Read once. Reuse StatusReader when watching to avoid repeated nm calls."""
    return StatusReader(elf).read()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--elf", type=Path, default=Path("build/eight_track_looper.elf"))
    parser.add_argument("--duration", type=float, default=0, help="Watch for this many seconds")
    parser.add_argument("--interval", type=float, default=5)
    args = parser.parse_args()
    if args.duration < 0 or args.interval <= 0:
        parser.error("duration must be nonnegative and interval must be positive")
    reader = StatusReader(args.elf)
    started = time.monotonic()
    while True:
        status = reader.read()
        status["elapsed_seconds"] = round(time.monotonic() - started, 3)
        print(json.dumps(status), flush=True)
        remaining = args.duration - (time.monotonic() - started)
        if remaining <= 0:
            break
        time.sleep(min(args.interval, remaining))


if __name__ == "__main__":
    main()
