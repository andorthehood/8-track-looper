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

## Debounce-fix image memory map (bff2d87)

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

Debounce-fix firmware SHA-256:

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

- Confirm every B/A selection key, pot number, polarity, and end stop, including
  held-at-boot and held-through-reset behavior on this unit.
- Feed independent signals to both inputs and verify left-only capture, always-on
  right pass-through, identical mono outputs, and recording-monitor balance.
- Audition the global duck depth and transitions, gated overwrite/overdub, muted
  track recording, and overload indication with real signals.
- Identify the actual board revision and test left-to-right input normalization;
  the Rev4 schematic's one-jack behavior is documented, not inferred in firmware.
- Listen to arbitrary punch boundaries and loop joins. Exact overwrite/addition
  can create splices; no untested click-free claim is made.
- Check the LED's optical profile over the entire perimeter and at all durations.
  Raw PWM preserves numerical weights; LED variation and perception remain physical.
- Independently assess DMA/SAI errors, end-to-end latency, and extended operation.

## OLED recording-input and loop-mix meters

The display update replaces the instrument title and CPU percentage
with two peak bars: `REC IN` for the gain-adjusted recording source, and `LOOPS`
for the signed eight-track sum after track pots and audition fades. Both live
monitor paths are excluded from `LOOPS`; its tap precedes master gain, protection,
and ducking. Loop length, track modes, and the clipping hold remain visible.
Meter bars span -60 to 0 dBFS with a 300 ms release time constant. Audio routing
is unchanged.

Normal and ASan/UBSan host suites pass 35/35, including signed loop summing,
live-input exclusion, pot and audition behavior, reset silence, peak response,
and coherent publication of both meter values. The normal image built without
warnings, uses 113,144 flash bytes and 54,656 AXI SRAM bytes, and was programmed
and verified through ST-Link. Display bounds and zero/full meter bars were
reviewed against the pinned SDK drawing API.

The running image reported benchmark disabled, a 4-second loop at capture, maximum observed
normal-operation callback 133.31 us (13.331% of its block budget),
zero callback-duration violations, and advancing display counters. Earlier
stress measurements above refer to the debounce-fix image.

OLED meter audition firmware SHA-256: `a4e0844c31bc83656c728730922aba8bd8edb6a507a834391ba22ccb737276e7`.

## Gate-controlled recording

The user selected one armed track and recording mode at a time. Upper keys arm
overwrite and lower keys arm overdub; key release no longer stops capture. A
seven-scan debounced gate holds the selected capture active. Selection changes
while HIGH prepare the next gate, and startup requires a stable LOW. Existing
engine inhibition keeps a gate held through a length reset from restarting capture.

The OLED shows pending ARM selection separately from actual W/D recording;
WAIT requests a gate release and GATE indicates an effective high hold. The
recording-input and loop-only mix meters, read-head dot, and pot LEDs remain.
Gate Out is held HIGH as the series-switch source.

The official Rev4 schematic was visually inspected: a non-inverting 1.5x buffer
fed from the Seed's 3.3V GPIO provides nominally about 5V at Gate Out. Gate In
uses a transistor and pull-down path, so a series normally-open tip-to-tip
switch yields LOW when open and HIGH when closed, with sleeves sharing ground.
Actual jack voltage and the connected board revision are not yet measured.

Normal and ASan/UBSan tests pass 41/41, including startup-high protection,
seven-scan edge/glitch behavior, exclusive and deferred selection, exact gated
storage intervals, and queued-selection/reset inhibition. Firmware built without
warnings, uses 113,984 flash bytes and 54,696 AXI SRAM bytes, and was programmed
and verified through ST-Link. The initial running capture showed no armed
selection and no effective recording while the input was HIGH, exercising the
startup interlock. A later debugger capture confirmed the gate transitioned LOW
and cleared the interlock. The user then confirmed end-to-end gate recording
works on the connected Field.

The current normal-operation capture reports maximum callback
125.31 us (12.531% of its 1 ms budget), zero
callback-duration violations, and advancing display counters.

Gate-control firmware SHA-256: `67bf5e211e039e05a398c8a2398c1f6e0c5c6f16b7c204c569d55a068625ab79`.
