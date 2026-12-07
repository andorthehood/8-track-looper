# Validation

The current behavior is defined in [the specification](specification.md).
The evidence below describes the current implementation.

## Local checks

These checks run locally, without flashing or probing the Field.
The [build manifest](evidence/build.json) identifies the base commit,
source-file hashes, pinned library, toolchain, and firmware binary hashes for
the validated source files.

- **39/39 host acceptance groups pass**, with strict C++14 warnings:
  [normal run](evidence/host-tests.txt).
- **39/39 pass under AddressSanitizer and UndefinedBehaviorSanitizer**:
  [sanitized run](evidence/sanitized-tests.txt).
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
  depends on the libDaisy archive. These build rules were inspected without
  running a programming command.

The local output artifact is the normal firmware. See the
[section report](evidence/firmware-sections.txt) for its memory use.
Callback timing and audio quality have not been measured for this build;
those require a hardware run.

## Coverage

Host checks cover the 4-second default, shared timeline, logical initialization,
overwrite/additive overdub, input isolation, pot endpoints and smoothing,
overwrite monitoring, ducking and clamp order, length/reset inhibition,
selection-key bounce, gate debounce/interlocks/deferred selection, LED profile
and raw PWM, pre-pot track activity, recording-input and loop-only mix meters,
and coherent concurrent display snapshots. The engine's multi-track controls
and benchmark stress workload remain deliberate internal coverage even though
the instrument UI arms one track at a time.
