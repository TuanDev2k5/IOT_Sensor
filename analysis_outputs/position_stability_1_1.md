# Android 1.1: phat lai du lieu RSSI da do

Historical stationary captures only. P1-P4 also supplied reference medians; P0 was already inspected during development. This is regression evidence, not an independent accuracy evaluation or a moving-phone test.

Actual Java FingerprintEngine + 5-second EMA; no Cloud data modified.

| Capture | Old mean step (m) | New mean step (m) | Old mean error (m) | New mean error (m) |
|---|---:|---:|---:|---:|
| P1 | 0.104 | 0.032 | 0.237 | 0.169 |
| P2 | 0.148 | 0.042 | 0.263 | 0.178 |
| P3 | 0.119 | 0.017 | 0.236 | 0.075 |
| P4 | 0.058 | 0.022 | 0.270 | 0.140 |
| P0 | 0.286 | 0.082 | 0.426 | 0.270 |

Screenshot pair: old 0.665 m; new raw 0.189 m; first filtered step 0.057 m.

EMA retains 70% of previous position per update, introducing movement lag. Missing-node windows reset the filter. The left/right label still uses x=1.5 m.

Reproduce: python firmware_tools/analyze_position_stability.py (uses workspace JDK 17).
