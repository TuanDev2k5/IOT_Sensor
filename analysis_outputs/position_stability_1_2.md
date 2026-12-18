# Android 1.2: phát lại dữ liệu RSSI của bàn 3 × 1 m

Historical stationary captures only. P1-P4 also supplied reference medians; P0 was already inspected during development. This is regression evidence, not an independent accuracy evaluation or a moving-phone test.

Actual Java FingerprintEngine + 5-second EMA; no Cloud data modified.

| Capture | Old mean step (m) | New mean step (m) | Old mean error (m) | New mean error (m) |
|---|---:|---:|---:|---:|
| P1 | 0.104 | 0.028 | 0.237 | 0.187 |
| P2 | 0.148 | 0.037 | 0.263 | 0.173 |
| P3 | 0.119 | 0.013 | 0.236 | 0.080 |
| P4 | 0.058 | 0.016 | 0.270 | 0.132 |
| P0 | 0.286 | 0.067 | 0.426 | 0.241 |

Screenshot pair: old 0.665 m; new raw 0.189 m; first filtered step 0.057 m.

Adaptive EMA limits isolated large changes, introducing movement lag. Missing-node windows reset the filter. The left/right label still uses x=1.5 m.

Reproduce: python firmware_tools/analyze_position_stability.py (uses workspace JDK 17).
