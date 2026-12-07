# 8 track looper

Eight aligned mono loop tracks for **Daisy Field**, implemented in C++14 with libDaisy. The keyboard selects one track and recording mode; an external momentary gate controls capture. Loops are volatile and start silent after power-up.

## Controls and audio routing

| Control | Function |
| --- | --- |
| Pots 1–8 | Playback volume for tracks 1–8; quadratic taper, exact mute endpoint |
| Upper keys B1–B8 | Press to arm the corresponding track for overwrite |
| Lower keys A1–A8 | Press to arm the corresponding track for additive overdub |
| Gate input | Hold HIGH to record the armed track; LOW stops capture |
| SW1 / SW2 | Decrease / increase the common duration by one second per press |

Columns run left to right. The instrument starts **UNARMED**. Each debounced key press replaces the single pending track/mode selection; releasing the key leaves that selection armed. Press one selection key at a time. Keyboard selection uses latched SDK press/release edges, so a brief contact dropout does not create another selection.

The gate requires seven consistent 1 kHz scans for both HIGH and LOW transitions. A debounced LOW must be observed after startup before a later HIGH can start recording. Capture starts on a fresh debounced HIGH using the armed selection and stops at the next block boundary after debounced LOW, independently of audio gain fades. Selecting another track or mode while the gate is HIGH changes the **next** recording; it does not switch an ongoing recording or start capture midway through a HIGH hold.

An actual duration change clears the loops and stops capture. A gate held HIGH through that reset is inhibited until a debounced LOW and a new HIGH. Simultaneous SW1/SW2 holds are ignored; an unchanged duration request is a complete no-op.

The [current specification](docs/specification.md) defines the complete control, audio, and display behavior.

- **Left input:** recorded source, always directly monitored.
- **Right input:** always monitored, never written into the loops.
- **Both outputs:** the same mono sum of both inputs and the eight tracks.
- Effective gated recording ducks the **entire output** through one envelope. Recording storage is tapped before that ducking, the pots, and the master gain.
- Changing the duration clears all tracks and resets phase. Pressing beyond a duration limit leaves the audio and recording state unchanged.

The 16 key LEDs show only the moving read head: B1…B8, A8…A1. The symmetric three-LED spot completes one circuit per loop, with no afterglow. The OLED shows the armed selection separately from actual recording state (`-`, `W`, or `D`). `CLIP` indicates the final output guard was active recently. The two switch LEDs remain off.

The eight LEDs above the pots show each track's playback activity at the current read head, **independently of pot volume**, master gain, and output ducking. A muted track still shows activity. These are signal-level indicators, not markers that a buffer contains audio: silent regions remain dark. They follow the track's monitored sample before its volume gain, so overwrite monitoring fades them down and freshly captured input is excluded until it becomes existing material on a later lap. Their envelope rises immediately, decays with a 150 ms time constant, and maps linearly to raw PWM, reaching full brightness at a pre-pot peak of 0.25. The playhead dot is unaffected by these indicators.

The playhead maps its B-spline weights directly to rounded 12-bit PWM with `SetLedRaw`: at an LED centre the weights are 12.5%, 75%, 12.5% (counts 512, 3071, 512), and halfway between centres they are 0%, 50%, 50% (0, 2048, 2048). No gamma curve is added.

**Input normalization:** the official Field Rev4 schematic shows the left input normalled to the right. With only the left jack connected, the same source may therefore reach both monitored ADC streams. The firmware preserves both routes and does not infer cable insertion. Use independent sources on both inputs, including a silent source where needed, to check recording isolation. Verify applicability to the actual board revision.

## Momentary gate switch wiring

The firmware holds **GATE OUT HIGH** while running. Connect a normally-open momentary contact in series between the output and input tips, with the cable sleeves joined to the common ground:

```text
GATE OUT tip ---- normally-open switch ---- GATE IN tip
GATE OUT sleeve -------------------------- GATE IN sleeve
```

Opening the contact leaves the gate input LOW; closing it carries the output HIGH to the input. Do not wire the switch from the driven output tip to its sleeve: that shorts the output instead of making this series connection. The [Field Rev4 schematic, sheet 2](https://daisy.nyc3.cdn.digitaloceanspaces.com/products/field/daisy_field_schematic_rev4.pdf) shows the output buffer, input pulldown, and inverting input stage. The SDK's `GateIn::State()` compensates for that inversion. The buffered output is nominally about **5 V HIGH** on this reference circuit; the connected unit's board revision and actual jack voltage have not been independently measured.

## Defaults

Musical and timing defaults are collected in [`src/config.h`](src/config.h).

| Setting | Default |
| --- | --- |
| Audio / storage | 48 kHz, 32-bit float; 48-frame blocks (1 ms) |
| Common duration | 1–30 seconds; starts at 4 seconds |
| Gate control | Seven-scan HIGH/LOW debounce at 1 kHz; starts unarmed and requires initial LOW |
| Recording and both direct-monitor gains | 1.0 |
| Pot response | 0.005 lower dead zone, quadratic taper, 10 ms smoothing |
| Overwrite audition fade | 5 ms |
| Global duck | −12 dB; 5 ms attack, 100 ms release |
| Master / protection | 0.5 gain, clamp to ±1, then final ducking |
| Displays | LEDs target 200 Hz; OLED target 20 Hz; clipping held 500 ms |
| OLED I/O meters | Recording input and eight-loop mix peaks; −60…0 dBFS bars, 300 ms release time constant |
| Track activity LEDs | Instant attack; 150 ms release time constant; full brightness at a pre-pot peak of 0.25; exact silence below 0.00001 |

Writing occurs at the current shared sample position before the position advances. Overwrite stores the new input; overdub stores `old + input`, with no averaging, decay, or storage clipping. Pots affect playback only.

New input is audible through its direct monitor once: an overwriting track fades its old material toward silence, while an overdubbing track plays the **old sample before this frame's addition**. Old material from previous laps remains available. The monitor fade never extends the recording gate beyond release. Arbitrary punch boundaries and loop joins can still produce discontinuities; this version does not rewrite surrounding samples or promise click-free splices.

Storage is interleaved as eight adjacent float samples per frame, aligned in external SDRAM. The full 30-second allocation is **46,080,000 bytes** of the linker's 67,108,864-byte SDRAM region. A sequential validity frontier treats each fresh frame as logical silence and writes each track’s final value during its first transaction after a reset. Initialization stays bounded to the current frame and never erases a fresh recording later.

## Build and program

Install the [Daisy toolchain](https://docs.daisy.audio/tutorials/cpp-dev-env/), including `arm-none-eabi-gcc`, GNU Make, and `dfu-util` or OpenOCD.

```sh
git clone --recurse-submodules https://github.com/andorthehood/8-track-looper.git
cd 8-track-looper
```

From an existing checkout, initialize the pinned dependencies and build:

```sh
git submodule update --init --recursive
make build_libs -j4
make -j4
```

Dependency: **libDaisy v9.0.0**, commit `08087203debc646d3710ec8caa35bac6cf20ab5e`. No DaisySP dependency is needed. Rebuild the library after changing it; the application relinks when its archive changes. Changing library build options may also require cleaning its objects.

Firmware is generated as `build/eight_track_looper.bin`, `.elf`, and `.hex`. For the connected ST-Link SWD debugger, program through OpenOCD:

```sh
make program              # builds, then programs through SWD
```

USB DFU is an alternative through the Seed's own USB port. Hold the Seed's BOOT button, press and release RESET, then release BOOT. Confirm STM32 DFU is visible with `dfu-util -l`, then run:

```sh
make flash                 # builds, then programs through DFU
```

## On-target status

The OLED top line shows loop length and the pending selection, for example `4s ARM 3W` or `4s UNARMED`. `GATE` indicates an active debounced HIGH input; `WAIT` means open the switch once before a new recording can start. The track-mode row shows actual capture (`-`, `W`, or `D`); a HIGH indication alone does not mean recording is active. The screen also shows `CLIP` and two peak meters: `REC IN` and `LOOPS`. `REC IN` follows the recording source after recording gain. `LOOPS` follows the signed sum of the eight loop tracks after their volume pots and audition fades, before either live input is added and before master gain, output protection, or ducking. The logarithmic bars span −60 to 0 dBFS with immediate attack and a 300 ms exponential release time constant. The instrument title and CPU percentage are omitted from the screen.

Maximum callback timing remains available through ST-Link without occupying display space:

```sh
python3 tools/read_status.py --elf build/eight_track_looper.elf
```

The script uses OpenOCD to read the uncached debug status without halting the processor. It reports callback count, maximum callback time in microseconds, maximum load as a percentage of the 1 ms budget, deadline misses, benchmark phase, loop length and position, packed track modes, and LED/OLED update counts. Track modes use two bits each (`0` playback, `1` overwrite, `2` overdub), starting with track 1 in the lowest bits. Deadline misses count callbacks reaching or exceeding the measured budget; they are not independently detected DMA underruns. Increasing display counters confirm that foreground updates continue during audio processing.

## Tests and on-device stress build

```sh
make test                  # focused engine, LED, and snapshot host checks
make test-sanitize         # AddressSanitizer and UndefinedBehaviorSanitizer
```

The optional engineering stress build exercises controls, displays, SDRAM, and the engine while **muting both physical outputs**:

```sh
make BENCHMARK=1 -j4
make BENCHMARK=1 program
```

It uses a 30-second loop and full playback gains. The reported benchmark phase progresses through arming (`0`, 100 ms), first-lap initialization with eight overdubs (`1`, 30 seconds), eight-track playback (`2`, five seconds), eight overwrites (`3`, five seconds), then continuous eight-track overdubbing (`4`). Leave it running through phase 4 to observe the maximum load. Synthetic controls replace physical selection, gating, and pots in this build; input data is generated internally.

Restore normal operation through ST-Link:

```sh
make BENCHMARK=0 -j4
make BENCHMARK=0 program
```

When using USB DFU instead, enter the bootloader manually and use `make BENCHMARK=1 flash` or `make BENCHMARK=0 flash` for the corresponding image.

The Makefile tracks the benchmark option and rebuilds the affected objects and firmware artifacts when it changes. See [`docs/validation.md`](docs/validation.md) for the actual host, build, memory-map, and hardware measurement results, plus the outstanding physical acceptance checks. Successful programming and callback timing alone do not verify audio quality, control wiring, or the input-normalization behavior.

The benchmark build also exposes a separate frozen metrics packet with per-phase callback counts, total ticks, maximum ticks, and display snapshot read/publication counts. It preserves the normal status packet's exported symbols and version. Metric accumulation and freezing happen after the application callback timing sample. Normal builds omit this extra packet and its instrumentation.

For repeatable on-device trials, first save a known normal ELF outside `build/`, build the benchmark image, and run:

```sh
python3 tools/benchmark_field.py --elf build/eight_track_looper.elf --program \
  --trials 3 --restore-elf /path/to/normal.elf --output /tmp/field-benchmark.json
```

This programs muted synthetic firmware, runs through the first lap and every stress phase, saves raw captures, and restores the supplied normal image even when a trial fails. Record the compiler, source revision, exact image hashes, and the same workload when comparing changes. The measured interval covers the application callback; SDK codec conversion and outer ISR work are outside it.

Measured results are available for [display scheduling](docs/benchmarks/display-scheduling.md) and [first-lap initialization](docs/benchmarks/first-lap-initialization.md).

## Sources and implementation

The authoritative behavior is in [`docs/specification.md`](docs/specification.md), with current checks in [`docs/validation.md`](docs/validation.md). The pure loop engine, instrument control routing, benchmark workload, and LED profile can be tested without hardware; Field mappings live in [`src/field_mapping.h`](src/field_mapping.h), foreground LED/OLED rendering lives in [`src/field_ui.cpp`](src/field_ui.cpp), and engineering status/timing live in [`src/diagnostics.cpp`](src/diagnostics.cpp).

Hardware mapping follows the [Field databrief](https://daisy.nyc3.cdn.digitaloceanspaces.com/products/field/field_databrief-3-13.pdf), [official Field sampler](https://github.com/daisyaudio/DaisyExamples/blob/master/field/sampler/sampler.cpp), and pinned libDaisy sources. The [Rev4 schematic](https://daisy.nyc3.cdn.digitaloceanspaces.com/products/field/daisy_field_schematic_rev4.pdf) documents input normalization. The firmware uses the LED driver's raw PWM interface to bypass its gamma table.
