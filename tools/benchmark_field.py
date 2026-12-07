#!/usr/bin/env python3
"""Collect repeated muted Field benchmark runs and restore a normal image."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import math
from pathlib import Path
import platform
import re
import subprocess
import sys
import time

from read_status import STATUS_WORD_COUNT, decode_status


BENCHMARK_MAGIC = 0x3854424D
BENCHMARK_VERSION = 1
BENCHMARK_PHASE_COUNT = 5
BENCHMARK_WORD_COUNT = 29
MINIMUM_PHASE4_CALLBACKS = 5000
COMPLETED_PHASE_CALLBACKS = (100, 30000, 5000, 5000)
STARTUP_GRACE_SECONDS = 10
SYMBOL_NAMES = (
    "looper_debug",
    "looper_debug_request",
    "looper_benchmark_debug",
    "looper_benchmark_request",
)
OPENOCD_OPTIONS = ("-f", "interface/stlink.cfg", "-f", "target/stm32h7x.cfg")


class CaptureUnavailable(RuntimeError):
    """The audio ISR has not completed both requested frozen copies yet."""


def decode_benchmark(words):
    """Decode and validate the optional frozen benchmark packet, without I/O."""
    if len(words) != BENCHMARK_WORD_COUNT:
        raise RuntimeError("Benchmark status must contain 29 words")
    if any(type(word) is not int or not 0 <= word <= 0xFFFFFFFF for word in words):
        raise RuntimeError("Benchmark words must be unsigned 32-bit integers")
    if words[0] & 1:
        raise RuntimeError("Benchmark sequence is odd; snapshot is incomplete")
    if words[1] != BENCHMARK_MAGIC or words[2] != BENCHMARK_VERSION:
        raise RuntimeError("Target does not contain benchmark protocol version 1")
    tick_hz, callback_count, publications, reads, phase_count, phase = words[3:9]
    if not tick_hz:
        raise RuntimeError("Benchmark timing clock is not initialized")
    if phase_count != BENCHMARK_PHASE_COUNT or phase >= phase_count:
        raise RuntimeError("Benchmark phase count or current phase is invalid")
    if publications > callback_count:
        raise RuntimeError("UI publications exceed the number of callbacks")

    phases = []
    for index in range(phase_count):
        offset = 9 + index * 4
        count, maximum, low, high = words[offset:offset + 4]
        total = (high << 32) | low
        if not count and (maximum or total):
            raise RuntimeError("An empty benchmark phase contains timing samples")
        if count and (not maximum or not maximum <= total <= count * maximum):
            raise RuntimeError("Benchmark timing sum is inconsistent with its count/max")
        if index > phase and count:
            raise RuntimeError("A future benchmark phase already contains callbacks")
        phases.append({
            "phase": index,
            "callback_count": count,
            "max_ticks": maximum,
            "sum_ticks": total,
            "mean_ticks": total / count if count else None,
            "mean_us": total * 1_000_000 / (count * tick_hz) if count else None,
            "max_us": maximum * 1_000_000 / tick_hz,
        })
    if sum(record["callback_count"] for record in phases) != callback_count:
        raise RuntimeError("Benchmark phase callback counts do not sum to the total")
    if not phases[phase]["callback_count"]:
        raise RuntimeError("The current benchmark phase has no callback samples")
    return {
        "sequence": words[0],
        "tick_hz": tick_hz,
        "callback_count": callback_count,
        "ui_publications": publications,
        "ui_reads": reads,
        "current_phase": phase,
        "phases": phases,
    }


def validate_capture(status, benchmark):
    """Require the documented stress workload and valid timing/counter state."""
    if not status["benchmark_enabled"]:
        raise RuntimeError("Target is running normal firmware, not the muted benchmark")
    if status["length_seconds"] != 30:
        raise RuntimeError("Benchmark loop length is not 30 seconds")
    if status["callback_deadline_misses"]:
        raise RuntimeError("Benchmark reported a callback deadline miss")
    if status["tick_hz"] != benchmark["tick_hz"]:
        raise RuntimeError("The two frozen packets disagree on the timing clock")
    # The ordinary request is written first, so its frozen count may precede the
    # benchmark count by a few callbacks. Each window is coherent independently.
    if status["callback_count"] > benchmark["callback_count"]:
        raise RuntimeError("Frozen callback counts are inconsistent")
    if not 0 <= status["benchmark_phase"] <= benchmark["current_phase"]:
        raise RuntimeError("Frozen benchmark phases are inconsistent")
    if any(record["max_ticks"] * 1000 >= benchmark["tick_hz"]
           for record in benchmark["phases"]):
        raise RuntimeError("Benchmark timing reached the one-millisecond deadline")


def parse_symbols(output):
    """Read the four required C symbols from one nm result."""
    addresses = {}
    for line in output.splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[2] in SYMBOL_NAMES:
            if fields[2] in addresses:
                raise RuntimeError("ELF defines a benchmark symbol more than once")
            addresses[fields[2]] = int(fields[0], 16)
    missing = set(SYMBOL_NAMES) - set(addresses)
    if missing:
        raise RuntimeError("ELF is missing benchmark symbols: " + ", ".join(sorted(missing)))
    if any(address > 0xFFFFFFFF or address % 4 for address in addresses.values()):
        raise RuntimeError("ELF benchmark symbols are not aligned 32-bit addresses")
    return addresses


def resolve_symbols(elf):
    output = subprocess.check_output(
        ["arm-none-eabi-nm", "--defined-only", str(elf)], text=True
    )
    return parse_symbols(output)


def _tcl_quote(value):
    value = str(value)
    for character, replacement in (("\\", "\\\\"), ('"', '\\"'), ("$", "\\$"),
                                   ("[", "\\["), ("]", "\\]"), ("\n", "\\n"),
                                   ("\r", "\\r")):
        value = value.replace(character, replacement)
    return '"' + value + '"'


def _openocd(command, timeout):
    result = subprocess.run(
        ["openocd", *OPENOCD_OPTIONS, "-c", command], text=True,
        capture_output=True, timeout=timeout, check=False
    )
    output = result.stdout + result.stderr
    if result.returncode:
        raise RuntimeError("OpenOCD failed:\n" + output)
    return output


def program_image(elf):
    return _openocd(
        "adapter speed 24000; program " + _tcl_quote(elf) + " verify reset exit", 30
    )


def read_windows(addresses, timeout=15):
    """Freeze both windows in one non-halting OpenOCD attachment."""
    command = (
        "adapter speed 24000; init; "
        f"set status_addr {addresses['looper_debug']}; "
        f"set status_req {addresses['looper_debug_request']}; "
        f"set benchmark_addr {addresses['looper_benchmark_debug']}; "
        f"set benchmark_req {addresses['looper_benchmark_request']}; "
        "mww $status_req 1; mww $benchmark_req 1; "
        "for {set i 0} {$i < 100} {incr i} { "
        "set status_ready [lindex [read_memory $status_req 32 1] 0]; "
        "set benchmark_ready [lindex [read_memory $benchmark_req 32 1] 0]; "
        "if {$status_ready == 0 && $benchmark_ready == 0} { "
        f"set status [read_memory $status_addr 32 {STATUS_WORD_COUNT}]; "
        f"set benchmark [read_memory $benchmark_addr 32 {BENCHMARK_WORD_COUNT}]; "
        "puts \"LOOPER_STATUS $status\"; "
        "puts \"LOOPER_BENCHMARK $benchmark\"; break; }; sleep 1; }; shutdown"
    )
    output = _openocd(command, timeout)
    windows = []
    for label in ("LOOPER_STATUS", "LOOPER_BENCHMARK"):
        match = re.search(r"^" + label + r" (.*)$", output, re.MULTILINE)
        if not match:
            raise CaptureUnavailable("Could not capture both frozen benchmark windows:\n" + output)
        windows.append([int(word, 0) for word in match.group(1).split()])
    return windows[0], windows[1]


def image_metadata(path):
    path = path.resolve()
    data = path.read_bytes()
    return {"path": str(path), "sha256": hashlib.sha256(data).hexdigest(),
            "size_bytes": len(data)}


def require_unchanged(image):
    if image_metadata(Path(image["path"]))["sha256"] != image["sha256"]:
        raise RuntimeError("ELF changed during the benchmark session: " + image["path"])


def tool_versions():
    versions = {"python": platform.python_version(), "platform": platform.platform()}
    for name, command in (("openocd", ["openocd", "--version"]),
                          ("arm_compiler", ["arm-none-eabi-gcc", "--version"])):
        try:
            result = subprocess.run(command, capture_output=True, text=True, timeout=5)
            lines = (result.stdout + result.stderr).strip().splitlines()
            versions[name] = lines[0] if lines else "unknown"
        except (OSError, subprocess.SubprocessError) as error:
            versions[name] = "unavailable: " + str(error)
    return versions


def _collect_trial(trial, addresses, args):
    started = time.monotonic()
    deadline = started + args.timeout
    startup_deadline = started + min(STARTUP_GRACE_SECONDS, args.timeout)
    captured = False
    while True:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError("Trial did not reach 5,000 phase-4 callbacks before timeout")
        if not captured and time.monotonic() >= startup_deadline:
            raise TimeoutError("Firmware did not produce initialized benchmark packets within startup grace")
        snapshot = {"elapsed_seconds": round(time.monotonic() - started, 3)}
        trial["snapshots"].append(snapshot)
        initializing = False
        try:
            read_timeout = min(15, remaining)
            if not captured:
                read_timeout = min(3, read_timeout, startup_deadline - time.monotonic())
            try:
                status_words, benchmark_words = read_windows(addresses, read_timeout)
            except (CaptureUnavailable, subprocess.TimeoutExpired) as error:
                if captured or time.monotonic() >= startup_deadline:
                    raise
                snapshot["capture_retry"] = str(error)
                initializing = True
            else:
                snapshot["elapsed_seconds"] = round(time.monotonic() - started, 3)
                snapshot["status_words"] = status_words
                snapshot["benchmark_words"] = benchmark_words
                # Early requests can be cleared by diagnostics initialization.
                # Preserve the raw observation and retry before the startup
                # deadline; nonzero malformed packets remain hard failures.
                if not any(status_words):
                    initializing = True
                else:
                    status = decode_status(status_words)
                    snapshot["status"] = status
                    if not status["benchmark_enabled"]:
                        raise RuntimeError("Target is running normal firmware, not the muted benchmark")
                    if not any(benchmark_words):
                        initializing = True
                    else:
                        benchmark = decode_benchmark(benchmark_words)
                        snapshot["benchmark"] = benchmark
                        validate_capture(status, benchmark)
                        captured = True
                        phase4 = benchmark["phases"][4]["callback_count"]
                        largest = max(record["max_us"] for record in benchmark["phases"])
                        print(f"trial {trial['index']}/{args.trials}: "
                              f"{snapshot['elapsed_seconds']:.1f}s phase={benchmark['current_phase']} "
                              f"callbacks={benchmark['callback_count']} phase4={phase4} "
                              f"pubs={benchmark['ui_publications']} reads={benchmark['ui_reads']} "
                              f"max_us={largest:.3f}", flush=True)
                        if phase4 >= MINIMUM_PHASE4_CALLBACKS:
                            completed_counts = tuple(record["callback_count"]
                                                     for record in benchmark["phases"][:4])
                            if completed_counts != COMPLETED_PHASE_CALLBACKS:
                                raise RuntimeError("Completed phase counts differ from the common benchmark workload")
                            if not benchmark["ui_publications"] or not benchmark["ui_reads"]:
                                raise RuntimeError("UI counters did not advance during the benchmark")
                            if not status["led_updates"] or not status["oled_updates"]:
                                raise RuntimeError("Display updates did not advance during the benchmark")
                            trial["completed"] = True
                            trial["elapsed_seconds"] = round(time.monotonic() - started, 3)
                            trial["summary"] = benchmark
                            return
            if initializing:
                if captured or time.monotonic() >= startup_deadline:
                    raise RuntimeError("Benchmark packets are uninitialized after startup")
                snapshot["initializing"] = True
                print(f"trial {trial['index']}/{args.trials}: waiting for audio initialization",
                      flush=True)
        except Exception as error:
            snapshot["error"] = str(error)
            raise
        remaining = deadline - time.monotonic()
        if remaining > 0:
            time.sleep(min(1 if initializing else args.interval, remaining))


def write_report(path, report):
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_text(json.dumps(report, indent=2) + "\n")
    temporary.replace(path)


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--elf", type=Path, required=True, help="Frozen BENCHMARK=1 ELF")
    parser.add_argument("--output", type=Path, required=True, help="JSON report path")
    parser.add_argument("--trials", type=int, default=3)
    parser.add_argument("--program", action="store_true", help="Program/restart each trial")
    parser.add_argument("--restore-elf", type=Path, help="Known normal ELF restored in finally")
    parser.add_argument("--interval", type=float, default=5)
    parser.add_argument("--timeout", type=float, default=75)
    args = parser.parse_args(argv)
    if (args.trials < 1 or not math.isfinite(args.interval) or args.interval <= 0
            or not math.isfinite(args.timeout) or args.timeout <= 0):
        parser.error("trials, interval, and timeout must be positive")
    if args.trials > 1 and not args.program:
        parser.error("--trials greater than 1 requires --program to restart each trial")
    if args.program and args.restore_elf is None:
        parser.error("--restore-elf is required with --program")
    if not args.elf.is_file():
        parser.error("--elf must name an existing frozen ELF file")
    if args.program and not args.restore_elf.is_file():
        parser.error("--restore-elf must name an existing normal ELF file")
    return args


def main(argv=None):
    args = parse_args(argv)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    image = image_metadata(args.elf)
    restore = image_metadata(args.restore_elf) if args.program else None
    if restore and restore["sha256"] == image["sha256"]:
        raise RuntimeError("Benchmark and normal restore images must differ")
    report = {
        "schema_version": 1,
        "started_at_utc": datetime.now(timezone.utc).isoformat(),
        "benchmark_elf": image,
        "restore_elf": restore,
        "tools": tool_versions(),
        "settings": {"trials": args.trials, "program": args.program,
                     "interval_seconds": args.interval, "timeout_seconds": args.timeout,
                     "minimum_phase4_callbacks": MINIMUM_PHASE4_CALLBACKS},
        "trials": [],
        "success": False,
    }
    # Fail before touching hardware if this output destination is unwritable.
    write_report(args.output, report)
    exit_code = 0
    try:
        addresses = resolve_symbols(args.elf)
        report["symbol_addresses"] = addresses
        for index in range(1, args.trials + 1):
            require_unchanged(image)
            trial = {"index": index, "completed": False, "snapshots": []}
            report["trials"].append(trial)
            if args.program:
                print(f"trial {index}/{args.trials}: programming {image['sha256'][:12]}",
                      flush=True)
                trial["program_log"] = program_image(args.elf.resolve())
            _collect_trial(trial, addresses, args)
            require_unchanged(image)
            write_report(args.output, report)
        report["success"] = True
    except BaseException as error:
        report["error"] = type(error).__name__ + ": " + str(error)
        print(report["error"], file=sys.stderr, flush=True)
        exit_code = 130 if isinstance(error, KeyboardInterrupt) else 1
    finally:
        if args.program:
            report["restore"] = {"attempted": True, "success": False}
            try:
                require_unchanged(restore)
                print("restoring normal image " + restore["sha256"][:12], flush=True)
                report["restore"]["program_log"] = program_image(args.restore_elf.resolve())
                report["restore"]["success"] = True
            except BaseException as error:
                report["restore"]["error"] = type(error).__name__ + ": " + str(error)
                report["success"] = False
                print("NORMAL IMAGE RESTORATION FAILED: " + str(error),
                      file=sys.stderr, flush=True)
                exit_code = 1
        report["completed_at_utc"] = datetime.now(timezone.utc).isoformat()
        write_report(args.output, report)
    return exit_code


if __name__ == "__main__":
    raise SystemExit(main())
