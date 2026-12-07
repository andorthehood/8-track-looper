# 8 track looper — current specification

This specification defines the Daisy Field instrument's controls, audio
processing, displays, and startup behavior.

## Platform and timeline

- C++14 with pinned libDaisy v9.0.0; no DaisySP dependency.
- Eight mono float32 tracks, 48 kHz, 48-frame audio blocks (1 ms).
- One shared forward head, advancing once per audio frame, including silence.
- One common duration: 1–30 seconds, starting at **4 seconds**.
- SW1 decreases duration and SW2 increases it by one second per debounced press.
  No hold-repeat. Simultaneous holds and requests beyond the range are no-ops.
- An actual duration change clears all tracks logically, resets phase, and stops
  capture. No sample-buffer clear may block the callback. A gate held through
  that reset must return LOW before a fresh HIGH can record again.
- Audio and settings are volatile. Power-up begins with silent loops.

## Selection and recording gate

Keys select one pending track and recording mode. They do not directly gate
capture. Upper keys B1–B8 select overwrite; lower keys A1–A8 select additive
overdub. Columns and pots map left to right to tracks 1–8. Selection persists
after key release. Startup is unarmed.

Selection uses paired SDK debounced press/release edges, with an independent
held latch for each key. A boot-held key must be released before a fresh press
can select it. Press one selection key at a time; if multiple new presses are
recognized in one scan, the lowest track wins, with overwrite taking precedence
over overdub on that track.

Gate In requires seven consecutive identical 1 kHz samples for either edge.
After startup, a debounced LOW must be observed before any HIGH can capture.
A fresh debounced HIGH snapshots the pending selection for that hold. A
debounced LOW ends capture at the next block boundary. Gain ramps never extend
the storage-writing interval. Selection changes while HIGH prepare the next
hold; they neither redirect current capture nor start capture halfway through
a hold that began unarmed.

Gate Out is held HIGH. A normally-open momentary switch connects Gate Out tip
to Gate In tip in series, with sleeves sharing ground. Open means LOW; closed
means HIGH. CV outputs remain zero. No CV, MIDI, or clock control is implemented.

## Storage, monitoring, and output

The physical left input is the only recording source and is always directly
monitored. The physical right input is always monitored and never recorded.
Both physical outputs carry the same mono sum. Hardware input normalization
is retained: the firmware does not detect cable insertion.

At the shared position, retain the previous sample `old`, then perform the
effective operation:

| Mode | Stored sample | Loop monitoring source |
| --- | --- | --- |
| Playback | `old` | `old` |
| Overwrite | `recording_gain * left_input` | `old`, faded toward zero |
| Overdub | `old + recording_gain * left_input` | `old` before this addition |

Advance the head after processing all eight tracks. There is no intentional
offset between read and write positions. Overdubbing has no averaging, decay,
or storage clamp. Newly captured input is heard once through direct monitoring;
it becomes existing loop material on subsequent laps. Arbitrary punch and loop
boundaries may create discontinuities; no splice rewriting is performed.

Each pot affects playback only. For normalized raw position `p`, use
`q = clamp((p - 0.005) / 0.995, 0, 1)` and target gain `q * q`. Smooth at audio
rate with a 10 ms one-pole time constant. Set exact mute below 0.00001 when the
target is zero, and exact unity within 0.0001 when the target is one. Overwrite
monitoring fades into and out of silence with a 5 ms linear ramp.

Recording and both direct-monitor gains are 1.0. Sum the eight pot-weighted,
audition-faded loop contributions and both live monitors, apply master gain
0.5, clamp to ±1, then apply one global output-duck envelope. Effective capture
ducks the complete output by −12 dB (gain 0.25118864), with 5 ms linear attack
and 100 ms linear release. Recording storage is tapped before all these output
gains. Clipping is indicated for 500 ms after the protection clamp is active.

Storage is frame-interleaved, with eight adjacent floats per frame, aligned in
external SDRAM. The maximum allocation is 46,080,000 bytes. A sequential
validity frontier treats each fresh frame as logical silence, then installs
each track’s final sample in the same transaction. The frontier advances after
all eight values are installed. Stale SDRAM is never played or added to new recordings.

## LEDs and OLED

The 16 key LEDs show only the shared head, completing one circuit per loop in
the order B1…B8, A8…A1. Use the symmetric three-LED quadratic B-spline with no
afterglow. Map weights directly to rounded 12-bit PWM, bypassing SDK gamma:
at a center the three counts are 512 / 3071 / 512; at a midpoint they are
0 / 2048 / 2048. Selection and audio level do not alter this animation.

The eight pot LEDs show playback activity before pot, master, and duck gains,
so muted tracks still indicate activity. They follow `abs(audition_gain * old)`,
excluding newly captured input on its first pass. Their envelopes have instant
attack, a 150 ms exponential release time constant, an exact-zero floor below
0.00001, and full raw PWM at a peak of 0.25. Switch LEDs stay off.

The OLED shows:

- Duration and pending selection, such as `4s UNARMED` or `4s ARM 3W`.
- `GATE` for a debounced HIGH with effective capture; `WAIT` for a HIGH without
  effective capture. The actual eight-track mode row uses `-`, `W`, and `D`.
- The clipping hold and two peak bars: `REC IN` and `LOOPS`.

`REC IN` measures the left recording source after recording gain, whether or
not capture is active. `LOOPS` measures the signed sum of the eight tracks after
pots and audition fades, before both live inputs, master, protection, and duck.
The bars span −60…0 dBFS with instant attack and a 300 ms exponential release
time constant; values above full scale saturate the display. The screen does
not show the instrument title or callback percentage.

LED and OLED updates run in the foreground at targets of 200 Hz and 20 Hz.
The interrupt publishes a coherent, nonblocking atomic snapshot at 200 Hz,
with immediate publication at startup and after an actual length change. Only
display state is decimated: controls remain at 1 kHz and audio/meters at 48 kHz.
Foreground reads occur when a display update is due and may retain the last
snapshot if publication is in progress. Display work
never runs inside the audio callback.

## Engineering support and scope

Callback timing, deadline counts, and display update counters remain available
through the separate non-halting SWD status interface. The optional benchmark
stresses all eight engine tracks and the full 30-second allocation, replacing
physical recording controls and muting both outputs. Its multi-track operations
are deliberate stress coverage beyond the single-selection instrument UI.

Host regressions cover audio arithmetic, storage initialization, controls,
meters, LED math, and concurrent display publication. Hardware measurements
and their limits are recorded separately in [validation](validation.md).
File storage, tempo synchronization, independent track lengths, reverse or
variable-speed playback, undo, effects, and settings menus are outside scope.
