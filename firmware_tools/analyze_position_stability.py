"""Replay existing CSV medians through the real Java app; never writes to Cloud."""
from __future__ import annotations

import csv
import io
import json
import math
import re
import statistics
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RADIOS = ("I26_01", "I26_02", "I26_03")
TRUTH = {"P1": (.5, .25), "P2": (2.5, .25), "P3": (.5, .75), "P4": (2.5, .75), "P0": (1.5, .5)}


def windows(file: Path):
    groups: dict[int, list[list[int]]] = {}
    seen = set()
    with file.open(encoding="utf-8-sig", newline="") as stream:
        for row in csv.reader(stream):
            if len(row) < 4 or row[0] not in RADIOS:
                continue
            time, rssi = float(row[2]), int(row[3])
            key = (row[0], row[1], time, rssi)
            if not 0 <= time < 60 or not -127 <= rssi < 0 or key in seen:
                continue
            seen.add(key)
            groups.setdefault(int(time // 5), [[], [], []])[RADIOS.index(row[0])].append(rssi)
    return [([statistics.median(v) for v in groups[i]] if i in groups and min(map(len, groups[i])) >= 3 else None) for i in range(12)]


def legacy(vector, references):
    ranked = sorted((math.dist(vector, r[2:]), *r[:2]) for r in references)
    if ranked[0][0] < 1e-9:
        return ranked[0][1:]
    selected = ranked[:3]
    total = sum(1 / p[0] for p in selected)
    return tuple(sum(p[j] / p[0] for p in selected) / total for j in (1, 2))


def summary(path, truth):
    jumps = [math.dist(a, b) for (n, a), (m, b) in zip(path, path[1:]) if m - n == 5000]
    errors = [math.dist(p, truth) for _, p in path]
    return {"windows": len(path), "mean_step_m": statistics.mean(jumps), "max_step_m": max(jumps),
            "mean_error_m": statistics.mean(errors)}


def main():
    android = ROOT / "cau2_android"
    chain = json.loads((ROOT.parent / ".codex-tools/android/toolchain.json").read_text(encoding="utf-8-sig"))
    java_bin = Path(chain["java_home"]) / "bin"
    source = android / "app/src/main/java/vn/iot26/indoor"
    output = android / "build/position-replay"
    output.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(java_bin / "javac.exe"), "-encoding", "UTF-8", "-d", str(output),
                    str(source / "BeaconFrame.java"), str(source / "FingerprintEngine.java"),
                    str(android / "tests/PositionReplay.java")], check=True)
    engine = (source / "FingerprintEngine.java").read_text(encoding="utf-8")
    block = engine.split("REFERENCES = {", 1)[1].split("};", 1)[0]
    references = [[float(n.strip()) for n in r.split(",")] for r in re.findall(r"\{([^{}]+)\}", block)]
    captures = {name: windows(ROOT / "firmware_tools" / (name + ".csv" if name != "P0" else "graph-data-12_13_26 11_36_25 AM.csv")) for name in TRUTH}
    captures["screenshots"] = [[-59, -64, -66], [-56, -63, -63]]
    lines = []
    for name, items in captures.items():
        for i, vector in enumerate(items):
            lines.append(",".join(map(str, [name, (i + 1) * 5000, *(vector if vector else ["NaN"] * 3)])))
    result = subprocess.run([str(java_bin / "java.exe"), "-cp", str(output), "vn.iot26.indoor.PositionReplay"],
                            input="\n".join(lines), text=True, encoding="utf-8", capture_output=True, check=True)
    replay = list(csv.DictReader(io.StringIO(result.stdout)))
    report = {"app_version": "1.2", "method": "Fingerprint WKNN k=4 + EMA", "rssi_window_ms": 5000,
              "position_alpha_per_5s": "adaptive", "weight": "1 / squared Euclidean RSSI distance",
              "preprocessing": "First 60 seconds, nonoverlapping 5-second medians, >=3 observations/node; exact duplicates (name,address,time,RSSI) removed.",
              "limitations": "Historical stationary captures only. P1-P4 also supplied reference medians; P0 was already inspected during development. This is regression evidence, not an independent accuracy evaluation or a moving-phone test.",
              "captures": {}}
    for name, truth in TRUTH.items():
        rows = [r for r in replay if r["case"] == name and math.isfinite(float(r["raw_x"]))]
        paths = {
            "legacy_k3": [((i+1)*5000, legacy(v, references)) for i, v in enumerate(captures[name]) if v is not None],
            "k4_raw": [(int(r["time_ms"]), (float(r["raw_x"]), float(r["raw_y"]))) for r in rows],
            "k4_ema": [(int(r["time_ms"]), (float(r["filtered_x"]), float(r["filtered_y"]))) for r in rows],
        }
        report["captures"][name] = {method: summary(path, truth) for method, path in paths.items()}
    photo = [r for r in replay if r["case"] == "screenshots"]
    report["screenshot_replay"] = {
        "vectors_dbm": captures["screenshots"],
        "legacy_step_m": math.dist(*(legacy(v, references) for v in captures["screenshots"])),
        "k4_raw_step_m": math.dist(*[(float(r["raw_x"]), float(r["raw_y"])) for r in photo]),
        "k4_ema_first_step_m": math.dist(*[(float(r["filtered_x"]), float(r["filtered_y"])) for r in photo]),
    }
    folder = ROOT / "analysis_outputs"
    folder.mkdir(exist_ok=True)
    (folder / "position_stability_1_2.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    (folder / "position_stability_1_2_replay.csv").write_text(result.stdout, encoding="utf-8")
    text = ["# Android 1.2: phát lại dữ liệu RSSI của bàn 3 × 1 m", "", report["limitations"], "",
            "Actual Java FingerprintEngine + 5-second EMA; no Cloud data modified.", "",
            "| Capture | Old mean step (m) | New mean step (m) | Old mean error (m) | New mean error (m) |",
            "|---|---:|---:|---:|---:|"]
    for name, metrics in report["captures"].items():
        old, new = metrics["legacy_k3"], metrics["k4_ema"]
        text.append(f"| {name} | {old['mean_step_m']:.3f} | {new['mean_step_m']:.3f} | {old['mean_error_m']:.3f} | {new['mean_error_m']:.3f} |")
    photo = report["screenshot_replay"]
    text += ["", f"Screenshot pair: old {photo['legacy_step_m']:.3f} m; new raw {photo['k4_raw_step_m']:.3f} m; first filtered step {photo['k4_ema_first_step_m']:.3f} m.",
             "", "Adaptive EMA limits isolated large changes, introducing movement lag. Missing-node windows reset the filter. The left/right label still uses x=1.5 m.",
             "", "Reproduce: python firmware_tools/analyze_position_stability.py (uses workspace JDK 17)."]
    (folder / "position_stability_1_2.md").write_text("\n".join(text) + "\n", encoding="utf-8")
    print(json.dumps({"screenshot_replay": report["screenshot_replay"], "captures": report["captures"]}, indent=2))


if __name__ == "__main__":
    main()
