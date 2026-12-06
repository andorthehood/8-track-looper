# 8 track looper

## Firmware implementation specification

Version: 0.3 — complete implementation handoff\
Updated: 2026-12-06\
Target: Daisy Field\
Status: Design specification. No firmware has been implemented or tested on hardware as part of this document.

## 1. Instructions to the implementing agent

Implement a self-contained, eight-track mono looper for Daisy Field using C++ and libDaisy. This document contains the complete first-version behaviour; the earlier conversation is not required.

**Confirmed requirements** below describe the user's choices. **Implementation defaults** make previously unspecified details concrete. Use those defaults for the first build, keep them together in a clearly named configuration section, and identify them in the README. They are recommendations for the first hardware audition, not claims that the user explicitly selected every number or interaction.

Proceed with these defaults without blocking on ordinary tuning decisions. Ask only if the actual hardware or project constraints require changing a confirmed requirement. In particular, preserve momentary recording, additive overdubbing, global output ducking, the 30-second maximum, and the selected three-LED moving dot.

Keep the implementation focused on this instrument. External encoders, MIDI control, CV control, file storage, tempo synchronization, independent track lengths, reverse playback, variable speed, undo, and additional effect modes are outside this version.

## 2. Confirmed instrument behaviour

The instrument has eight mono loop tracks. Their audio is summed into a mono output, and eight pots independently control their playback volumes. The loop runs continuously at normal speed.

One audio input is the recording source and is always directly monitored, including when no track is recording. The other input always passes through to the mono mix and is not recorded by the firmware.

Eight keys provide momentary overwrite recording, one per track. The other eight keys provide momentary overdubbing, one per track. Capture input only while the relevant key is held. The intended relationship is that writing happens just before playback reaches the new material.

Whenever any track records in either mode, reduce the level of the **complete output mix**. This attenuation includes both live inputs and all audible loop tracks. The captured input itself must not be reduced by this output ducking.

Loop length is selected with buttons, with a maximum of 30 seconds. An actual length change clears all eight tracks. Store samples for the eight tracks next to one another in external memory.

The 16 key LEDs form a separate read-head display. A soft dot travels around the perimeter of the two-row, eight-column grid, completing one circuit per loop. Use the **three-LED blend selected from the visual demonstration**, with no trailing afterglow. The display is independent of each key's track, recording state, and audio level.

Use the name **8 track looper**. No external encoder is required.

## 3. Defaults for the first implementation

These decisions fill gaps in the discussion. They should be easy to adjust in code, without adding a settings menu.

| Parameter | Implementation default |
| --- | --- |
| Audio sample rate | 48,000 Hz |
| Loop sample format | 32-bit floating point; no compression or reduced-bit-depth storage |
| Audio block size | 48 frames per channel; 1 ms at 48 kHz |
| Track timing | One shared, continuously advancing sample position and one common length |
| Recording input | Physical left input, normally `in[0]` |
| Pass-through input | Physical right input, normally `in[1]` |
| Outputs | Identical mono signal on both physical audio outputs |
| Loop length range | 1–30 seconds, in one-second steps |
| Startup loop length | 10 seconds |
| Length controls | SW1 decreases; SW2 increases; one change per debounced press; no hold-repeat |
| Overwrite keys | Upper row, printed B1–B8, for tracks 1–8 |
| Overdub keys | Lower row, printed A1–A8, for tracks 1–8 |
| Same-track key conflict | Overwrite takes precedence while both keys are held |
| Head separation | Same sample position; update storage before completing that position's playback transaction |
| Monitoring during recording | Exclude the freshly added input from the recording track's audible loop contribution; details in section 6 |
| Recording gain | 1.0 |
| Direct-monitor gains | 1.0 for each input, before master gain and ducking |
| Pot gain | Mute to 1.0, quadratic taper; details in section 4 |
| Pot smoothing | One-pole smoothing with a 10 ms time constant, plus an exact-mute endpoint |
| Overwrite monitoring transition | 5 ms linear gain ramp into or out of the track's monitoring mute |
| Global ducking | −12 dB: gain approximately 0.25118864 |
| Duck attack / release | 5 ms / 100 ms linear ramps |
| Master gain | 0.5, approximately −6 dB, before output protection |
| Output protection | Clamp the master-scaled mix to −1…+1, then apply final global ducking |
| LED updates | Target 200 Hz, outside the audio callback |
| OLED updates | Target 20 Hz, outside the audio callback |
| Power-cycle behaviour | Volatile loops; start with silence; no saved audio or settings |

The most significant provisional musical choice is the recording-monitor policy. The user required continuous direct monitoring but had not settled whether freshly written audio should also be heard through the active track. This specification uses the policy in section 6 to avoid multiplying the new input by the number of recording tracks.

## 4. Physical controls and user interface

### 4.1 Track mapping

The official Field diagram labels the upper key row **B** and the lower row **A**. Columns run left to right from 1 to 8. Use these physical labels rather than assuming that key indices and LED indices are interchangeable. [S1, S5, S6]

| Track | Playback volume | Hold to overwrite: upper row | Hold to overdub: lower row |
| --- | --- | --- | --- |
| 1 | Pot 1 | B1 | A1 |
| 2 | Pot 2 | B2 | A2 |
| 3 | Pot 3 | B3 | A3 |
| 4 | Pot 4 | B4 | A4 |
| 5 | Pot 5 | B5 | A5 |
| 6 | Pot 6 | B6 | A6 |
| 7 | Pot 7 | B7 | A7 |
| 8 | Pot 8 | B8 | A8 |

Verify this mapping, key polarity, and pot numbering on the actual device. Use libDaisy's Field helpers for the board's control wiring. Put button-to-track mapping and LED-path mapping in separate tables.

### 4.2 Recording keys

Use debounced held states, not toggle or latch behaviour. A press begins the selected operation at the current position; it does not restart the loop or wait for a beat or loop boundary. A recognized release stops acquiring new input for that operation immediately at the next processing boundary.

Poll/process controls at a stable rate, nominally 1 kHz with the default block size. Use the SDK's supported debounce handling and verify its actual press/release behaviour. Do not introduce an additional long recording envelope that extends capture beyond the effective debounced hold.

At startup, require a key to be observed released before it can begin recording. This avoids boot-time held keys or uninitialized debounce histories starting an unintended recording.

### 4.3 Pots

For a normalized pot position `p` in [0, 1], use an endpoint dead zone followed by a quadratic gain:

```text
q = clamp((p - 0.005) / 0.995, 0, 1)
target_track_gain = q * q
```

Smooth gain changes at audio rate. For the proposed one-pole smoother, use a 10 ms time constant; precompute its coefficient. When the target is zero and the smoothed gain is below 0.00001, set the gain exactly to zero. When the target is one and the smoothed gain is within 0.0001 of one, set it exactly to one. The maximum pot position must reach unity.

Pots affect playback only. A muted track can still overwrite or overdub at full recording gain. Pot movements must not alter stored samples, input monitoring, ducking depth, or LED position.

### 4.4 Length buttons and OLED

SW1 decreases length by one second and SW2 increases it by one second. Apply one step per debounced rising edge. Ignore adjustment when both switches are recognized held together; do not treat the combination as a separate command. Clamp to 1–30 seconds. A request that leaves length unchanged does nothing and does not clear audio.

Use the OLED for a simple status screen: instrument name, active length, and eight track mode indicators (`-`, `W`, or `D`). Also show when output protection is clipping, with a short readable hold such as 500 ms. No menu is required. Any additional status must use the OLED rather than repurposing the 16 playhead LEDs.

Leave other LEDs without an assigned function off in this version. Screen or LED work must never block the audio callback.

## 5. Loop engine and recording semantics

### 5.1 Shared timeline

Let `Fs` be the sample rate, `T` the selected duration in seconds, and `N = T * Fs` the active number of frames. A frame contains one sample for each of the eight mono tracks.

Maintain a single position `r` in the range `0…N-1`. Process every track at `r`, then advance `r` once per input audio frame, wrapping to zero after `N-1`. All tracks remain aligned. The timeline advances when buffers are empty, pots are muted, or recording is active.

Playback is always forward at one stored frame per audio frame. Length changes reset and clear the loops rather than stretching, resampling, or changing their speed.

### 5.2 Write-before-playback interpretation

Use a transaction at the same sample index:

1. Retain the old sample when needed for addition or monitoring.
2. Apply the recording operation to the current frame.
3. Determine that frame's playback/monitoring contribution.
4. Advance the shared position.

This is the default interpretation of “write just before play.” There is no intentional one-sample, block-sized, or full-loop offset. Normal codec and block-processing latency still exists. Keeping `old` for overdubbing or direct-monitor compensation is not a separate delayed playback head.

### 5.3 Storage operations

Let `x = recording_gain * recording_input` and `old = samples[r][track]`.

| Effective mode | Stored sample after this frame |
| --- | --- |
| Playback | `old` — no recording write |
| Overwrite | `x` |
| Overdub | `old + x` |

Overdub is additive with unity retention of the old material. Do not average layers, normalize a loop, decay earlier passes, or clamp every stored addition to the audio output range. Floating-point samples may exceed ±1 internally; output protection acts only on the final audible mix.

Unrecorded positions retain their existing content. The only other authorized storage changes are initialization and the explicit all-track clear caused by a duration change. The first implementation preserves these exact storage equations; it does not rewrite surrounding samples to conceal an edit.

### 5.4 Multiple keys and multiple laps

All tracks may record independently and simultaneously, using the same recording input. Overwrite on one track and overdub on another is valid.

For one track, overwrite wins when both of its keys are held. Releasing overwrite while overdub remains held changes to overdub; releasing overdub while overwrite remains held leaves overwrite active. This does not reset the timeline.

A held key stays active through loop wrap. Holding overwrite for multiple laps replaces the previous pass. Holding overdub for multiple laps adds another pass each lap. Do not restart a recording attack at the wrap merely because the position becomes zero.

The pass-through channel, summed output, track playback gains, and ducking envelope are never routed into recording storage internally. External acoustic or cable feedback can still reach the recording input; that is the user's reason for output ducking.

## 6. Direct monitoring and the recording track's contribution

Both input streams remain in the direct-monitor mix in every normal operating state. “Direct monitoring” here means the short firmware input-to-output path; it does not require an analog bypass or promise zero hardware latency.

The default avoids hearing the current captured sample again through each active recording track:

| Track mode | Steady-state loop contribution before its volume pot |
| --- | --- |
| Playback | Stored sample at the current position |
| Overwrite | Silence from that track; new sound is heard through the direct monitor |
| Overdub | The stored sample from before this frame's addition; new sound is heard through the direct monitor |

Retain `old` before writing. Do not recover it by subtracting `x` from the updated float when it is already available. On subsequent laps, audio captured during earlier laps is existing material and is heard accordingly.

For smooth overwrite monitoring transitions, maintain an `audition_gain` per track: target zero during overwrite and one otherwise, with a 5 ms linear ramp. The loop contribution is `audition_gain * old`. Consequently, old material may fade briefly into or out of an overwrite hold; freshly injected audio is still excluded from that frame's loop contribution. The storage operation always begins and ends with the effective key hold, independently of this monitor fade.

This monitoring choice is a default for auditioning, not an additional user-facing mode. It is intentionally documented so it can be changed explicitly later without changing the storage engine.

### Hardware input normalization

The official Field Rev4 schematic shows the left input normalled to the right input. On that hardware, leaving the right jack empty can present the left signal to both ADC channels. Summing both monitor paths can then produce two copies even when the recording-track compensation is correct. [S8]

Route the two ADC streams as specified. Do not infer cable insertion or suppress a channel by comparing waveforms. Verify the actual board revision and document the one-jack result. Test independent recording/pass-through routing with both inputs connected to independent sources, including a silent source when appropriate.

## 7. Mixing, global ducking, and output level

For each audio frame:

```text
x = recording_gain * input_left

loop_mix = sum over tracks(
    smoothed_track_gain[track] * monitored_track_sample[track]
)

mix = record_input_monitor_gain * input_left
    + passthrough_gain * input_right
    + loop_mix

protected_mix = clamp(master_gain * mix, -1, +1)
output = global_duck_gain * protected_mix

output_left = output
output_right = output
```

The recording input is tapped before all output gain changes. Keep recording gain separate from the direct-monitor gain, even though both default to 1.0.

Use one global ducking envelope. Its target is `10^(-12/20)` whenever at least one effective overwrite or overdub operation is active, otherwise 1.0. Keys inhibited after a reset do not count as active recording. Additional active tracks do not compound attenuation or restart an already settled duck.

On the first active recording operation, ramp from the current gain to the duck target over 5 ms. On the last operation ending, ramp from the current gain to unity over 100 ms. If the state changes during a ramp, begin the new ramp from the current gain without a discontinuity. At 48 kHz these durations are 240 and 4,800 samples.

There is no pre-record wait for ducking to settle: capture begins with the effective key press. Thus the attack is a brief transition, not instantaneous full attenuation. This is a tunable first-build choice.

Place master gain and output protection **before the final ducking multiplier**. Nothing audible bypasses that multiplier, and no subsequent makeup gain counteracts it. This ordering keeps the global attenuation predictable even when the pre-duck mix reaches the output guard.

The 0.5 master gain provides some summing headroom; it cannot guarantee clean output for eight loud loops, two live inputs, and unlimited additive overdubs. The first-build clamp is an explicit last-resort overload policy, not a transparent limiter. Show its activity on the OLED. Do not change stored loops to fix an output overload, and do not automatically divide by the number of active tracks.

## 8. Length changes, startup, and clearing

### 8.1 Applying a real length change

Apply the change coherently at an audio-block boundary, before processing that block's first frame:

1. Stop all active recording operations.
2. Install the new `N` and reset `r` to zero.
3. Make every track logically silent, including previously allocated regions beyond an earlier shorter length.
4. Reset per-track monitor-transition state for the empty loops.
5. Inhibit each recording key that is currently held until that key is recognized released. A later fresh press can record normally.
6. Retarget global ducking according to effective recording activity; do not abruptly reset its current gain.
7. Publish the new position and duration to the display.

Use per-key release inhibition. A key held through the reset must not restart recording, but it must not prevent a different, newly pressed key from recording. A same-length request or an out-of-range button press is a complete no-op, including for recording and the read head.

Both live inputs keep passing through while length changes and clearing occur. The loops begin running immediately at the new length; there is no long clearing screen or suspended audio callback.

### 8.2 Bounded clearing for the shared sequential head

Use a simple initialization frontier rather than clearing the entire 46 MB allocation in one callback:

```text
On startup or actual duration change:
    position = 0
    initialized_frames = 0

Before processing a frame:
    if position >= initialized_frames:
        set all eight samples at position to zero
        initialized_frames = position + 1
    process recording and playback at position
```

Because the head advances sequentially from zero, each frame is cleared immediately before its first access. During the first lap, this adds at most eight float stores per frame. Once `initialized_frames == N`, normal subsequent laps require no clearing. A fresh recording written after that frame's initialization must not be cleared again on the next lap.

This is immediate **logical** clearing: stale SDRAM contents cannot become audible or be added into an overdub. Any helper that reads a position at or beyond `initialized_frames` must return silence. Do not add a competing background memset that can erase fresh recordings.

The strategy depends on the specified shared forward timeline. Any future seeking, lookahead, or separate heads would need to respect validity or replace this strategy.

## 9. Three-LED read-head display

### 9.1 Path and independence

Use a clockwise path starting at the upper-left key. Traverse the upper row left to right, cross down at the right edge, traverse the lower row right to left, then cross up at the left edge.

| Physical row | Column 1 | Column 2 | Column 3 | Column 4 | Column 5 | Column 6 | Column 7 | Column 8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Upper, printed B | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
| Lower, printed A | 15 | 14 | 13 | 12 | 11 | 10 | 9 | 8 |

These numbers are logical path positions, not track numbers. The named path is:

```text
B1, B2, B3, B4, B5, B6, B7, B8,
A8, A7, A6, A5, A4, A3, A2, A1
```

One traversal takes exactly one active audio loop. Derive phase from the shared audio position, not from an independent free-running animation timer.

The dot keeps moving when the tracks are empty, muted, or recording. Buttons do not light their own LEDs for recording feedback. Pot positions, signal levels, ducking, and track modes must not change this animation.

### 9.2 Exact blend selected from the demonstration

Use a symmetric quadratic B-spline footprint spanning at most three neighbouring path positions. It represents a light spot moving behind the lamps. There is no history-dependent fade or afterglow.

For current position `r` and active length `N`:

```text
position = 16.0 * r / N
center = floor(position + 0.5)
d = position - center

brightness[all 16 positions] = 0
brightness[wrap(center - 1)] = 0.5 * (0.5 - d)^2
brightness[wrap(center)]     = 0.75 - d^2
brightness[wrap(center + 1)] = 0.5 * (0.5 + d)^2
```

Here `wrap(i)` maps any integer to 0–15, including negative values. Calculate the position with fractional precision; do not use integer division. `center` is allowed to be 16 near the end of the circuit before its LED index is wrapped.

The requested weights are nonnegative and sum to one. At an LED centre the three weights are **12.5%, 75%, 12.5%**. Halfway between centres they are **0%, 50%, 50%**, so exactly three LEDs need not be nonzero at every instant. The profile joins smoothly when the nearest centre changes and at the loop boundary.

At phase zero, B1 is the centre, with A1 and B2 its neighbours. This symmetric illumination is intentional; the left neighbour is part of the current spot, not a trailing light from an earlier time.

### 9.3 Brightness and hardware updates

The values above are logical brightness requests. Their constant sum does not guarantee constant measured optical output after PWM mapping, LED variation, or perceptual correction.

Current libDaisy's Field LED enum follows the perimeter ordering, but use named constants in a dedicated path table. The current LED driver's floating-point `SetLed` path quantizes brightness and already applies a gamma lookup; do not unknowingly apply a second gamma curve. Start with that supported API. If visible stepping needs improvement, the raw PWM interface allows a more precise calibrated mapping without changing the three-LED profile. [S5, S7]

Refresh at a target 200 Hz in the foreground/UI work. Use a coherent snapshot of position and length; a length reset must appear by the next scheduled LED update. Clear all 16 logical weights each update so no stale LED remains lit.

Keep LED transmission and OLED rendering outside the audio callback. In the reviewed driver, `SwapBuffersAndTransmit()` may wait for an earlier transfer; it is not appropriate inside the audio interrupt. [S7]

## 10. Memory budget and performance

### 10.1 Storage calculation

The official linker script allocates 64 MiB to external SDRAM. Use the actual linker allocation, not an assumption that all internal memory is one interchangeable region. [S2]

| Item | Amount at 48 kHz |
| --- | ---: |
| Maximum seconds per track | 30 |
| Maximum frames per track | 1,440,000 |
| Tracks | 8 mono |
| Bytes per sample | 4 |
| Bytes per interleaved frame | 32 |
| Total loop sample storage | 46,080,000 bytes |
| Total loop storage in MiB | 43.9453125 MiB |
| SDRAM allocation | 67,108,864 bytes / 64 MiB |
| Remaining before other SDRAM allocations | 21,028,864 bytes / 20.0546875 MiB |

Allocate a static array equivalent to `float samples[1440000][8]` in the supported SDRAM section. Keep each frame's eight track samples contiguous. Align the array suitably for the target, preferably to 32 bytes. Keep small control, envelope, position, and UI state in internal RAM.

At 96 kHz the same eight 30-second float loops would need 92,160,000 bytes, or 87.890625 MiB, and would not fit. The 48 kHz default preserves the floating-point format while meeting the requested duration.

“Full resolution” here means using the normal 32-bit floating-point audio path and storage at 48 kHz. Daisy's documented hardware audio format is 24-bit; float storage does not create extra converter resolution. [S3]

### 10.2 Initialization and throughput

Initialize the board/SDRAM before touching the large buffer. Use `DSY_SDRAM_BSS` or the supported equivalent. Its contents are initially undefined; static placement in that section does not imply valid zero samples. [S4]

Calculated sample payload at 48 kHz is 1.536 MB/s for eight float reads per frame, or 3.072 MB/s for eight reads plus eight writes. First-lap initialization, redundant accesses, bus/cache effects, and other firmware activity add overhead. These figures are arithmetic, **not an SDRAM throughput benchmark**.

External SDRAM is the intended large-buffer storage; faster internal RAM is appropriate for the small active state. The documentation supports SDRAM audio-buffer use, but this exact eight-track workload still needs measurement on the target. [S4]

At 48 kHz and 48-frame blocks, the callback has a 1 ms deadline. Measure worst-case execution with eight-track playback, simultaneous overdubbing, first-lap initialization, control processing, and active display work. Aim for useful margin below that deadline; a first-build engineering target is a measured maximum below 70% of the block budget under the test load. Report the measured value, not just average CPU load. [S3]

## 11. Implementation structure and audio integrity

Use a small separation between the pure loop engine, Field control mapping, and foreground display code. Make the storage operations and LED-weight calculation testable without hardware. The audio callback owns timeline and buffer mutation.

Within the callback, use bounded processing only: sample arithmetic, fixed-size track loops, gain updates, and the SDK's suitable bounded control handling. Keep dynamic allocation, filesystem access, logging, bulk buffer clearing, screen rendering, and LED bus transfers out of it. [S3]

Publish UI state with a coherent snapshot or another brief, correct synchronization mechanism. Do not rely on `volatile` alone for a multi-field snapshot of position, length, and recording modes. UI reads must not stall audio, and display updates must not mutate the loop engine's memory.

Use the board library's supported audio/DMA setup. If changing buffer placement or cache settings, account for the target's DMA/cache requirements explicitly; do not add unmeasured cache operations to every loop sample.

Smooth pot, monitor-mode, and ducking gain changes as specified. Recording gates remain independent of these fades. Capture ends at effective release even if an audible gain ramp continues.

The exact overwrite/additive rules can produce a discontinuity when unrelated waveforms meet at a punch boundary or loop endpoint. This first version must not silently alter storage outside the held region, introduce an ongoing loop-end fade, or capture additional input after release to conceal it. Test and report audible splice behaviour honestly. Any later splice treatment must specify its boundary width and effect on the stored samples; guaranteed click-free arbitrary splices are not implied by this specification.

### Core processing pseudocode

This illustrates steady-state semantics; detailed gain ramps and input handling remain part of the implementation.

```text
At each block boundary:
    process/snapshot debounced controls
    apply an actual pending length change before using loop memory
    update per-key release inhibition
    resolve per-track modes, with overwrite priority
    set the single duck target from whether any effective mode records

For each input audio frame:
    ensure the current frame is initialized for this loop
    x = recording_gain * left_input
    loop_mix = 0

    for each of the eight tracks:
        old = samples[position][track]

        if mode == OVERWRITE:
            samples[position][track] = x
        else if mode == OVERDUB:
            samples[position][track] = old + x

        update the track gain and overwrite audition gain
        monitored = audition_gain[track] * old
        loop_mix += track_gain[track] * monitored

    mix = left_monitor_gain * left_input
        + right_monitor_gain * right_input
        + loop_mix
    protected_mix = clamp(master_gain * mix, -1, +1)
    update the single duck envelope
    output = duck_gain * protected_mix
    write output to both physical output channels
    advance position once, wrapping at active_length_frames

Publish a coherent display snapshot after processing the block.
```

## 12. Acceptance criteria

Use focused host tests for engine arithmetic/state and actual-device checks for wiring, latency, audio quality, LEDs, and execution time. Distinguish tests that ran from tests still requiring hardware.

| Area | Required result |
| --- | --- |
| Startup | All loops are silent, timeline and dot advance, both direct input paths work, and held boot keys require release before use. |
| Pot mapping | Each pot changes only its own track's playback; minimum reaches silence and maximum reaches unity. Recording remains possible at zero playback volume. |
| Input isolation | With distinct sources on both inputs, only the left source is stored; the right source remains live in the mono mix. Document the one-jack normalization behaviour separately. |
| Mono output | Left and right digital output buffers contain identical samples. |
| Partial overwrite | Only visited positions during the effective hold change; other positions and tracks retain their data. No fresh input is stored after effective release. |
| Overdub arithmetic | Old sample 0.20 plus input 0.10 becomes 0.30; another equal pass becomes 0.40, within float tolerance. No automatic decay or averaging occurs. |
| Internal headroom | An overdub result exceeding ±1 remains in float storage; only output protection bounds the audible mix. |
| Shared head | Recording never restarts a track or introduces a different track phase; every track wraps after exactly `N` frames. |
| Hold across wrap | Overwrite and overdub continue across zero and through several laps without retriggering or skipping frames. |
| Simultaneous keys | Mixed modes on different tracks work; same-track overwrite priority and transition back to overdub work as specified. |
| Recording monitor | After transition ramps settle, overwrite contributes no loop audio; overdub plays old material, with the current input present through its direct monitor path once. |
| Global duck | Either recording mode attenuates both live paths and every audible loop through one envelope. Two or eight recording tracks produce the same duck target. |
| Duck release | Releasing one of several active keys does not restore full level. Releasing the last effective recording operation starts the release ramp from the current gain. |
| Storage independence | The same input produces the same stored samples at different pot positions and duck gains. |
| Length change | A real change clears all tracks, resets phase, keeps direct monitoring active, and requires held keys to be released before they record again. |
| Length limits | At 1 or 30 seconds, a button press beyond the boundary does not clear, reset, or interrupt recording. |
| Clear correctness | Seed memory with recognizable stale values, reset, then overwrite and overdub during the first lap. No stale audio appears and new recordings survive later laps. Repeat after shortening and lengthening. |
| LED path | The dot follows B1…B8, A8…A1 and completes one circuit per audio loop, including both row-end turns. |
| LED blend | Logical weights are nonnegative, sum to one within tolerance, and involve at most three neighbours. Centre and midpoint values match section 9, including wrap. |
| LED independence | Recording buttons, pots, ducking, silent tracks, and loud tracks do not change the path or brightness profile. A length reset appears by the next display update. |
| Memory fit | The final linker map includes all eight 30-second float loops in SDRAM without overflow or unintended internal-RAM allocation. |
| Real-time operation | Worst-case callback time stays below its deadline with controls, clearing, OLED, and LEDs active; report the maximum and any underruns. |
| Audible transitions | Pot, monitor, and duck ramps avoid control-induced steps. Listen to punch boundaries and loop joins; document remaining discontinuities rather than claiming untested click-free operation. |

For a simple duck test with loops silent, use two independent low-level input signals and compare settled output before/during recording: the amplitude ratio should be approximately 0.25118864. Use levels below the output guard to isolate the routing and envelope behaviour.

## 13. Implementation deliverables and first audition

The implementing agent should provide:

1. Buildable firmware source and the project/build configuration for Daisy Field.
2. A central configuration section containing the defaults in section 3.
3. A short README with controls, routing, build/flash instructions, dependency versions or commits, and the input-normalization note.
4. Focused engine/LED checks and an explicit list of hardware acceptance checks completed or outstanding.
5. Memory-map totals and measured worst-case callback load when hardware is available.
6. A firmware binary if the toolchain is available and the build succeeds; otherwise an exact account of the missing dependency or build blocker.

The first hardware audition should primarily assess ducking depth and timing, direct-monitor balance, the provisional recording-monitor policy, pot taper, and the visible LED brightness curve. Keep these tunable without adding interface complexity. Do not describe the firmware as hardware-verified until those checks have actually run.

## 14. Primary references

Hardware and library details below were reviewed on 2026-12-06. The linked library branches can change; the implementing agent should inspect and record the actual dependency revision used. All memory and traffic figures in this specification are calculations for this design.

- **[S1] [Daisy Field databrief](https://daisy.nyc3.cdn.digitaloceanspaces.com/products/field/field_databrief-3-13.pdf).** Hardware controls, connections, memory overview, and physical row labels; the layout is on PDF page 3.
- **[S2] [libDaisy STM32H750IB flash linker script](https://github.com/daisyaudio/libDaisy/blob/master/core/STM32H750IB_flash.lds).** Memory regions, including the 64 MiB SDRAM allocation.
- **[S3] [Daisy audio tutorial](https://docs.daisy.audio/tutorials/_a3_Getting-Started-Audio/).** Float audio processing, hardware sample format, audio configuration, callback deadlines, and load measurement.
- **[S4] [Daisy external SDRAM tutorial](https://docs.daisy.audio/tutorials/_a6_Getting-Started-External-SDRAM/).** SDRAM placement, undefined initial contents, initialization order, and large-buffer use.
- **[S5] [libDaisy Field header](https://github.com/daisyaudio/libDaisy/blob/master/src/daisy_field.h).** Named control/LED definitions and Field interfaces.
- **[S6] [libDaisy Field implementation](https://github.com/daisyaudio/libDaisy/blob/master/src/daisy_field.cpp).** Control processing, board initialization, and hardware mapping.
- **[S7] [libDaisy LED driver source](https://docs.daisy.audio/libDaisy/leddriver_8h_source/).** Brightness conversion, raw PWM access, and transmission scheduling behaviour.
- **[S8] [Daisy Field Rev4 schematic](https://daisy.nyc3.cdn.digitaloceanspaces.com/products/field/daisy_field_schematic_rev4.pdf).** Left-input normalization to the right input, noted on sheet 1. Verify applicability to the user's board revision.

The LED profile, control interactions, signal-routing policy, gain defaults, and lazy-clear strategy are design decisions specified here, not manufacturer performance claims.
