#!/usr/bin/env python3
"""Read the looper's uncached status window through ST-Link without halting it."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import time


def read_status(elf):
    symbols = subprocess.check_output(
        ["arm-none-eabi-nm", "--defined-only", str(elf)], text=True
    )
    match = re.search(r"^([0-9a-fA-F]+)\s+\w\s+looper_debug$", symbols, re.MULTILINE)
    if not match:
        raise RuntimeError("ELF has no looper_debug symbol")
    address = int(match.group(1), 16)
    request = re.search(r"^([0-9a-fA-F]+)\s+\w\s+looper_debug_request$", symbols, re.MULTILINE)
    if not request:
        raise RuntimeError("ELF has no looper_debug_request symbol")
    request_address = int(request.group(1), 16)
    # The ISR services a one-shot request and then leaves this debug copy frozen.
    # This avoids requiring a complete USB/SWD read within the 1 ms audio block.
    command = (
        f"adapter speed 24000; init; set addr {address}; set req {request_address}; "
        "mww $req 1; "
        "for {set i 0} {$i < 100} {incr i} { "
        "if {[lindex [read_memory $req 32 1] 0] == 0} { "
        "set words [read_memory $addr 32 15]; "
        "puts \"LOOPER_STATUS $words\"; break; } }; shutdown"
    )
    result = subprocess.run(
        ["openocd", "-f", "interface/stlink.cfg", "-f", "target/stm32h7x.cfg", "-c", command],
        text=True, capture_output=True, timeout=15, check=False
    )
    output = result.stdout + result.stderr
    match = re.search(r"^LOOPER_STATUS (.*)$", output, re.MULTILINE)
    if result.returncode or not match:
        raise RuntimeError("Could not read a coherent running status:\n" + output)
    words = [int(value, 0) for value in match.group(1).split()]
    if len(words) != 15 or words[1] != 0x38544C50 or words[2] != 1:
        raise RuntimeError("Target does not contain the matching looper firmware")
    (_, _, _, count, ticks, tick_hz, misses, phase, length, position,
     modes, flags, led_updates, oled_updates, benchmark) = words
    if not tick_hz:
        raise RuntimeError("Audio has not initialized its timing clock")
    return {
        "callback_count": count,
        "max_callback_us": round(ticks * 1_000_000 / tick_hz, 3),
        "max_callback_percent": round(ticks * 100_000 / tick_hz, 3),
        "callback_deadline_misses": misses,
        "benchmark_phase": phase,
        "benchmark_enabled": bool(benchmark),
        "length_seconds": length / 48000,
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--elf", type=Path, default=Path("build/eight_track_looper.elf"))
    parser.add_argument("--duration", type=float, default=0, help="Watch for this many seconds")
    parser.add_argument("--interval", type=float, default=5)
    args = parser.parse_args()
    if args.duration < 0 or args.interval <= 0:
        parser.error("duration must be nonnegative and interval must be positive")
    started = time.monotonic()
    while True:
        status = read_status(args.elf)
        status["elapsed_seconds"] = round(time.monotonic() - started, 3)
        print(json.dumps(status), flush=True)
        remaining = args.duration - (time.monotonic() - started)
        if remaining <= 0:
            break
        time.sleep(min(args.interval, remaining))


if __name__ == "__main__":
    main()
