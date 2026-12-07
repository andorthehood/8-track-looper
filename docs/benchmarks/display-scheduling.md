# display scheduling

A baseline → B candidate. Three sequential reset trials per variant; all captures and normal-image restorations succeeded.

Application callback time in microseconds. Mean columns show the median of three per-trial means, followed by their minimum–maximum; maximum columns show the worst observed callback.

| Phase | A mean µs, median [range] | B mean µs, median [range] | Mean change | A worst max µs | B worst max µs |
|---|---:|---:|---:|---:|---:|
| 1: First-lap overdub | 134.599 [134.501–134.751] | 133.054 [133.052–133.281] | -1.15% | 139.920 | 139.620 |
| 2: Playback | 104.959 [104.886–104.961] | 103.173 [103.160–103.254] | -1.70% | 119.290 | 115.760 |
| 3: Overwrite | 116.751 [116.671–116.757] | 114.919 [114.905–114.978] | -1.57% | 122.730 | 121.440 |
| 4: Steady overdub | 117.425 [117.406–117.450] | 115.516 [115.490–115.530] | -1.63% | 126.940 | 124.870 |

Mean change = (candidate median / baseline median − 1) × 100%; negative means less callback time.
Phase 0 warmup measurements are included in the CSV and raw windows.

Rates below use whole-trial counts divided by callback-derived time (1,000 callbacks/s); each cell is the median [minimum–maximum] of three trials. LED/OLED rates use the independently frozen status packet's callback count.

| Variant | UI publications/s | UI reads/s | LED updates/s | OLED updates/s |
|---|---:|---:|---:|---:|
| A | 1000.00 [1000.00–1000.00] | 687795.96 [687656.83–687836.19] | 199.94 [199.94–199.94] | 19.98 [19.98–19.99] |
| B | 200.01 [200.01–200.02] | 199.93 [199.93–199.93] | 199.93 [199.93–199.93] | 19.98 [19.97–19.98] |

Normal `.bin` size: A **114,616 bytes**; B **114,744 bytes** (+128 bytes, +0.11%).

Compiler: `arm-none-eabi-gcc (GNU Arm Embedded Toolchain 10.3-2021.10) 10.3.1 20210824 (release)`. Shared libDaisy pin: `08087203debc646d3710ec8caa35bac6cf20ab5e`; GNU Make 3.81; `BENCHMARK=1`.
The application Makefile, configuration, workload, diagnostics, and reader source hashes match between variants. Exact image/tool/source hashes are retained in the JSON.
Shared resolved flags include `-mcpu=cortex-m7 -mfpu=fpv5-d16 -mfloat-abi=hard -O2 -std=gnu++14`; the full compiler/linker flags and build commands are retained in the JSON.

Limits: application callback timing excludes the SDK ISR wrapper and the observer-only metric accumulation/freeze after the timing sample. Counter instrumentation overhead is common to both images. Phase 1 spans 30 seconds with a 100 ms already-initialized tail after warmup. Phase 4 exposure varies with host polling (A 7,824–7,940 callbacks; B 7,862–7,988 callbacks); maxima therefore have different observation lengths. Three sequential reset trials do not establish universal worst-case execution time or audio quality.

[Per-trial phase CSV](display-scheduling.csv) · [Final raw windows and provenance](display-scheduling.json)
