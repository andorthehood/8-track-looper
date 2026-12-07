# Due-only display snapshot reads

Only the foreground mailbox read is guarded by the existing LED/OLED deadlines. Publication remains at 1 kHz; audio, controls, displays, and diagnostics retain their existing rates. No scheduling class or additional production state is introduced.

Three reset trials per variant on the same Field, using the existing muted 30-second stress build. Each measurement window lies within its first-lap overdub phase; exact callback/read deltas and raw frozen status words are in the CSV.

| Variant | Snapshot reads/s, median [range] | LED updates/s | OLED updates/s | Observed maximum callback range, µs |
| --- | ---: | ---: | ---: | ---: |
| baseline | 680207.95 [679789.92–680346.88] | 199.88 | 20.05 | 138.37–139.16 |
| candidate | 199.98 [199.95–199.98] | 199.98 | 19.96 | 138.75–139.98 |

This demonstrates fewer redundant snapshot reads. It does **not** establish lower callback time or power consumption: averages were not collected, observed maxima overlap, and the foreground still busy-polls. All captures reported zero measured callback deadline misses.

A temporary single-writer atomic counter increments after each mailbox read. Its frozen 32-bit copy is captured alongside the ordinary v1 status before clearing the existing request flag. The same observer is used in both images; it is absent from production sources and normal firmware. No additional benchmark protocol, runner, or counter is retained in the PR.

The v1 maxima are cumulative since reset, not confined to the rate-measurement window. Read rate = Δreads × 1,000 / Δcallbacks. LED/OLED rates use the same callback window. The application callback maximum excludes SDK outer ISR/codec conversion; these short observations are not a worst-case timing guarantee. Normal firmware was restored after each variant.

Compiler: `arm-none-eabi-gcc 10.3.1`, Cortex-M7 hard-float, `-O2 -std=gnu++14`, `BENCHMARK=1`; libDaisy `08087203debc646d3710ec8caa35bac6cf20ab5e`. Both temporary images were rebuilt with `make -W Makefile BENCHMARK=1 -j4`, then the production source bytes were restored.

| Variant | Production main.cpp SHA-256 | Instrumented image SHA-256 |
| --- | --- | --- |
| baseline | `8d61a390609d3d97c1fb3ee02012e8ad814f15d94cfcece89294288e540d1d56` | `deb8cbe6f7a5a4845b1df5959559ac9fb50fee7df52531d20c4dd88b30b3f0f8` |
| candidate | `dcec25860bf958121c37ea569ffbbe6345986c1f20dcd273aee9e3bdce340052` | `95b5ec9bd17b7c32135bcb0468bd41154f211b9ed11120c2957848f5f372782f` |

[Per-trial counters and raw status words](display-scheduling.csv)
