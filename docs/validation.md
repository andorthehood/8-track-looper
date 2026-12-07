# Validation

The current behavior is defined in [the specification](specification.md).
The evidence below describes the current implementation.

## Local checks

Host checks and firmware builds are reproducible locally. On-device benchmark comparisons record their own image hashes, raw captures, and restoration results.
The [build manifest](evidence/build.json) identifies the base commit,
source-file hashes, pinned library, toolchain, and firmware binary hashes for
the validated source files.

- **57/57 C++ checks pass** (39 engine/display, 8 control routing, 2 workload, 6 UI scheduling, 2 fresh-frame storage), with strict C++14 warnings:
  [normal run](evidence/host-tests.txt).
- **57/57 pass under AddressSanitizer and UndefinedBehaviorSanitizer**:
  [sanitized run](evidence/sanitized-tests.txt).
- **25 Python protocol/runner unit tests pass**, including 64-bit timing totals, workload validation, startup retries, and normal-image restoration on failure.
- The snapshot concurrency test checks every display payload word and has a
  bounded failure path. Deliberately forcing rejected reads
  in a temporary source copy produced the expected timeout failure after about
  five seconds, rather than hanging: [injected-failure log](evidence/snapshot-timeout.txt).
- Normal and benchmark firmware compile without warnings. A `0→1→0` mode
  switch rebuilds the mode-dependent object and all image formats. Explicit
  forced dependencies make this independent of timestamp granularity. A
  deliberately failed switch preserves the prior successful mode and image;
  retry succeeds, and same-mode builds remain incremental:
  [build log](evidence/firmware-build.txt).
- The SWD programming target depends on the application build, and the ELF
  depends on the libDaisy archive. Benchmark-dependent objects and all image
  formats are invalidated together on mode changes.

The local output artifact is the normal firmware. See the
[section report](evidence/firmware-sections.txt) for its memory use.
The separate benchmark runner captures per-phase timing on the Field and
restores a supplied normal image. Comparative timing results refer to the exact
muted engineering images named in each report; they do not measure audio quality
or the SDK outer ISR/codec conversion.

## On-device display scheduling comparison

[Three-trial before/after results](benchmarks/display-scheduling.md) include raw
frozen packets, exact image/source hashes, per-phase average/max timings, snapshot
work rates, and measurement limits. All compared runs reported zero measured
callback deadline misses.

## On-device initialization comparison

[Three-trial before/after results](benchmarks/first-lap-initialization.md) compare
the fused, specialized fresh-frame path against the display-scheduling build.
The report includes all measured phases, the normal-image size tradeoff, raw
packets, source/image hashes, and the callback timing limits. All compared runs
reported zero measured callback deadline misses.

## Coverage

Host checks cover the 4-second default, shared timeline, logical initialization,
overwrite/additive overdub, input isolation, pot endpoints and smoothing,
overwrite monitoring, ducking and clamp order, length/reset inhibition,
selection-key bounce, gate debounce/interlocks/deferred selection, LED profile
and raw PWM, pre-pot track activity, recording-input and loop-only mix meters,
coherent concurrent display snapshots, physical-key routing and same-scan selection, deterministic benchmark phase/input generation, and pure SWD packet decoding. The engine's multi-track controls
and benchmark stress workload remain deliberate internal coverage even though
the instrument UI arms one track at a time.
