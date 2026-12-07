# first lap initialization

B baseline → C candidate. Three sequential reset trials per variant; all captures and normal-image restorations succeeded.

Application callback time in microseconds. Mean columns show the median of three per-trial means, followed by their minimum–maximum; maximum columns show the worst observed callback.

| Phase | B mean µs, median [range] | C mean µs, median [range] | Mean change | B worst max µs | C worst max µs |
|---|---:|---:|---:|---:|---:|
| 1: First-lap overdub | 133.054 [133.052–133.281] | 106.238 [106.232–106.241] | -20.15% | 139.620 | 120.310 |
| 2: Playback | 103.173 [103.160–103.254] | 103.151 [103.150–103.242] | -0.02% | 115.760 | 115.550 |
| 3: Overwrite | 114.919 [114.905–114.978] | 114.942 [114.940–115.062] | +0.02% | 121.440 | 121.130 |
| 4: Steady overdub | 115.516 [115.490–115.530] | 115.566 [115.555–115.599] | +0.04% | 124.870 | 123.050 |

Mean change = (candidate median / baseline median − 1) × 100%; negative means less callback time.
Phase 0 warmup measurements are included in the CSV and raw windows.

Rates below use whole-trial counts divided by callback-derived time (1,000 callbacks/s); each cell is the median [minimum–maximum] of three trials. LED/OLED rates use the independently frozen status packet's callback count.

| Variant | UI publications/s | UI reads/s | LED updates/s | OLED updates/s |
|---|---:|---:|---:|---:|
| B | 200.01 [200.01–200.02] | 199.93 [199.93–199.93] | 199.93 [199.93–199.93] | 19.98 [19.97–19.98] |
| C | 200.01 [200.01–200.01] | 199.93 [199.92–199.93] | 199.93 [199.93–199.93] | 19.98 [19.98–19.99] |

Normal `.bin` size: B **114,744 bytes**; C **115,024 bytes** (+280 bytes, +0.24%).

Compiler: `arm-none-eabi-gcc (GNU Arm Embedded Toolchain 10.3-2021.10) 10.3.1 20210824 (release)`. Shared libDaisy pin: `08087203debc646d3710ec8caa35bac6cf20ab5e`; GNU Make 3.81; `BENCHMARK=1`.
The application Makefile, configuration, workload, diagnostics, and reader source hashes match between variants. Exact image/tool/source hashes are retained in the JSON.
Shared resolved flags include `-mcpu=cortex-m7 -mfpu=fpv5-d16 -mfloat-abi=hard -O2 -std=gnu++14`; the full compiler/linker flags and build commands are retained in the JSON.

Limits: application callback timing excludes the SDK ISR wrapper and the observer-only metric accumulation/freeze after the timing sample. Counter instrumentation overhead is common to both images. Phase 1 spans 30 seconds with a 100 ms already-initialized tail after warmup. Phase 4 exposure varies with host polling (B 7,862–7,988 callbacks; C 7,873–7,997 callbacks); maxima therefore have different observation lengths. Three sequential reset trials do not establish universal worst-case execution time or audio quality.

[Per-trial phase CSV](first-lap-initialization.csv) · [Final raw windows and provenance](first-lap-initialization.json)
