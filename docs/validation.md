# Validation — 8 track looper

Date: 2026-12-06. Specification: [v0.3](specification-v0.3.md).

## Build and host checks

- GNU Arm Embedded GCC 10.3.1 (10.3-2021.10), libDaisy v9.0.0,
  `08087203debc646d3710ec8caa35bac6cf20ab5e`.
- Clean library build and firmware build succeeded without compiler warnings.
- 30/30 focused host acceptance groups passed with C++14, strict warnings,
  and again under AddressSanitizer plus UndefinedBehaviorSanitizer.
- Coverage: boot release arming; continuous shared head; partial and multi-lap
  overwrite/overdub; additive storage above unity; input isolation; pot endpoints
  and smoothing; overwrite monitoring; global duck attack/release/retargeting;
  clamp-before-duck ordering; bounded lazy clearing; independent held-key
  inhibition after resets; unchanged-length and simultaneous-button no-ops;
  LED perimeter/blend/continuity; direct PWM mapping; pre-pot playback meters,
  meter decay/reset/isolation; concurrent coherent UI reads including meter values.

## Final normal-image memory map

| Region | Used | Allocation |
| --- | ---: | ---: |
| Internal flash | 111,216 bytes (84.85%) | 131,072 bytes |
| AXI SRAM | 54,624 bytes | 524,288 bytes |
| Non-cached DTCM status window | 64 bytes | 131,072 bytes |
| D2 SRAM, including SDK DMA buffers | 17,224 bytes | 294,912 bytes |
| Backup SRAM | 12 bytes | 4,096 bytes |
| External SDRAM | 46,080,000 bytes (68.66%) | 67,108,864 bytes |

The sole loop allocation is `.sdram_bss`, address `0xc0000000`, aligned to 32 bytes.
Its eight float samples per frame are contiguous. The binary contains no SDRAM
payload; runtime initialization uses the sequential frontier. Small engine/UI state
is internal. The SDK's DMA buffer placement/cache policy is retained.

Final firmware: `build/eight_track_looper.bin`, SHA-256:

```text
2ff5e3079a779830e0c82115586acec669a80ee39bc36a76dc50b7db05c80c86
```

Full section report: [firmware-sections.txt](evidence/firmware-sections.txt).

## Connected-device results

Programmed the connected Cortex-M7 through STLINK-V3 and OpenOCD 0.12.0.
OpenOCD reported 128 KiB internal flash and verified the normal image after
programming. The first 128 KiB of the preceding internal firmware were saved
locally as `build/pre-looper-flash.bin` before the first replacement.

The engineering stress image used the full 30-second allocation, synthetic input,
full track gains, actual Field control scanning, and active foreground LED/OLED
work. Its physical outputs were muted. It ran the complete first lap with eight
simultaneous overdubs, then eight-track playback, overwrite, and initialized-buffer
overdubbing. At the final capture it had completed **55,251 audio callbacks**.

- Maximum observed application callback: **134.7 microseconds**, **13.47%**
  of the 1 ms block budget, below the proposed 70% first-build target.
- Callback-duration deadline violations: **0**.
- At the final capture: 11,047 LED updates and 1,104 OLED updates; both continued
  advancing throughout the workload, approximately 200 Hz and 20 Hz.
- Measurement timer: 200,000,000 ticks/second. Status was captured without halting
  the CPU; a one-shot request freezes only a small uncached debug copy while
  audio continues.

The stress image includes the corrected direct-PWM playhead and the new
volume-independent pot LED meters and the recording-key latch fix. The **final normal image** was separately
programmed, verified, and observed running: benchmark disabled, 10-second loop,
maximum callback **113.57 us** (**11.357%**), no
callback-duration violations, and advancing LED/OLED counters. See the
[stress captures](evidence/benchmark-status.jsonl),
[final normal capture](evidence/normal-status.json), and
[flash verification](evidence/flash-verification.txt).

The timer spans application control processing, engine work, and UI publication.
It excludes the SDK's outer ISR prologue/epilogue and integer/float codec-buffer
conversion. Deadline violations are measured application-callback overruns;
**SAI/DMA underruns were not independently instrumented**. These measurements
are workload observations, not a proof of every possible timing condition.

## Hardware audition feedback

The user confirmed the OLED instrument name, moving perimeter indication, and
one-second length controls. The first LED rendering used the SDK gamma table,
which reduced logical 12.5% side weights to 11/4095 PWM (0.269%) and made the
spot too narrow. Following feedback, the adapter now uses direct rounded 12-bit
PWM: center weights map to **512 / 3071 / 512**, midpoint to **0 / 2048 / 2048**.
The B-spline, path, and audio-derived timing are unchanged. The user reported the
corrected appearance is “a lot better.” This supersedes section 9.3's provisional
choice to start with the gamma-corrected float API; it adds no second gamma curve.

The user also requested playback feedback on the LEDs above the eight pots,
independent of the pots' mix volumes. These now use per-track peak envelopes of
`abs(audition_gain * old)`, before pot/master/duck gain, with immediate attack,
a 150 ms release time constant, an exact-zero floor below 0.00001, and full PWM
at 0.25 pre-pot peak. This explicitly supersedes the specification's initial
unassigned-pot-LED policy. The 16-key moving dot remains separate and unchanged.
Host tests verify independence at zero and unity pot volume and different duck
gains, plus next-lap playback, meter isolation, decay, and clearing. The user subsequently
confirmed that recorded-track activity remains visible with the volume pot fully down.

## Recording-key dropout correction

A later hardware report identified recording-key dropouts while held. The pinned
SDK's `KeyboardState()` requires eight pressed samples but reports release after
one raw released sample. A single contact glitch can therefore report released
for eight processing blocks. Recording now uses an independent per-key held latch
updated only by `KeyboardRisingEdge()` / `KeyboardFallingEdge()`, which recognize
seven consistent raw scans. The latch starts held until a stable release, so a
boot-held key or a key inhibited by a length change cannot rearm on a brief glitch.
No capture envelope or additional debounce timer was introduced; capture ends
at the next block boundary once the SDK recognizes the debounced release.

Five added regression groups reproduce the actual SDK history patterns and check
boot bounce, transient release immunity, short-press rejection, uninterrupted
capture, exact effective-release boundaries, and reset inhibition. Both normal
and ASan/UBSan runs pass all 30 groups. The timing results and normal firmware
capture above were repeated with this fix. The user confirmed that a recording
key now stays steady while held after release and a fresh press. Exhaustive
key-by-key wiring checks remain listed below.

## Still requiring physical acceptance checks

- Confirm every B/A recording key, pot number, polarity, and end stop, including
  held-at-boot and held-through-reset behavior on this unit.
- Feed independent signals to both inputs and verify left-only capture, always-on
  right pass-through, identical mono outputs, and recording-monitor balance.
- Audition the global duck depth and transitions, simultaneous recordings, muted
  track recording, and overload indication with real signals.
- Identify the actual board revision and test left-to-right input normalization;
  the Rev4 schematic's one-jack behavior is documented, not inferred in firmware.
- Listen to arbitrary punch boundaries and loop joins. Exact overwrite/addition
  can create splices; no untested click-free claim is made.
- Check the LED's optical profile over the entire perimeter and at all durations.
  Raw PWM preserves numerical weights; LED variation and perception remain physical.
- Independently assess DMA/SAI errors, end-to-end latency, and extended operation.
