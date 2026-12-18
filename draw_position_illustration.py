# -*- coding: utf-8 -*-
"""Vẽ hình minh họa thuật toán định vị IoT26 từ dữ liệu đo thật P1-P4.

- Bản đồ phòng 4x4 m: 3 board, baseline tự tính, dữ liệu thật P4 (raw / EMA cũ / bộ lọc mới),
  mũi tên + nhãn khoảng cách tới board gần nhất.
- Biểu đồ RSSI trôi khi đứng yên (P4.csv).
- Biểu đồ bước nhảy max mỗi 5 s (P1..P4, raw vs EMA cũ vs bộ lọc mới).

Chạy: python draw_position_illustration.py
Xuất: analysis_outputs/minh_hoa_vi_tri_va_khoang_cach.png
"""
import csv
import math
import os
import statistics

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle, FancyArrowPatch, FancyBboxPatch
import matplotlib.patheffects as pe

ROOT = os.path.dirname(os.path.abspath(__file__))
FW = os.path.join(ROOT, "firmware_tools")
OUT = os.path.join(ROOT, "analysis_outputs", "minh_hoa_vi_tri_va_khoang_cach.png")

ROOM = [(0.0, 0.0), (4.0, 0.0), (0.0, 4.0)]
KIT_NAMES = ["Kit 1", "Kit 2", "Kit 3"]
POWER = [-59.0, -59.0, -59.0]
CAP = 1.25 * math.hypot(4.0, 4.0)
POS = {"P1": (0.5, 0.25), "P2": (2.5, 0.25), "P3": (0.5, 0.75), "P4": (2.5, 0.75)}
KIT_COL = ["#22d3ee", "#f59e0b", "#a78bfa"]

BG = "#0b1220"
PANEL = "#101b30"
GRID = "#1e293b"
TXT = "#e2e8f0"
SUB = "#94a3b8"
RAW_C = "#94a3b8"
OLD_C = "#f87171"
NEW_C = "#34d399"
ARROW_C = "#facc15"

plt.rcParams.update({
    "font.family": "Segoe UI",
    "figure.facecolor": BG,
    "savefig.facecolor": BG,
    "axes.facecolor": PANEL,
    "text.color": TXT,
    "axes.labelcolor": TXT,
    "xtick.color": SUB,
    "ytick.color": SUB,
    "axes.edgecolor": "#334155",
    "axes.titlecolor": "white",
})


def median(xs):
    xs = sorted(xs)
    n = len(xs)
    return xs[n // 2] if n % 2 else (xs[n // 2 - 1] + xs[n // 2]) / 2


def locate(d):
    d0, d1, d2 = d
    x = (d0 * d0 + 16.0 - d1 * d1) / 8.0
    y = (d0 * d0 + 16.0 - d2 * d2) / 8.0
    return (max(0.0, min(4.0, x)), max(0.0, min(4.0, y)))


def dist_of(meds):
    return [max(0.15, min(CAP, 10 ** ((POWER[i] - meds[i]) / 25.0))) for i in range(3)]


def load_rows(name):
    """Trả về dict kit_index -> list (t, rssi) trong 60 s đầu."""
    rows = {0: [], 1: [], 2: []}
    with open(os.path.join(FW, name + ".csv"), newline="", encoding="utf-8-sig") as f:
        for row in csv.DictReader(f):
            dev = row.get("peripheral name") or ""
            if dev.startswith("I26_0"):
                t = float(row["time since scan start (s)"])
                if t <= 60.0:
                    rows[int(dev[-1]) - 1].append((t, int(row["RSSI value [dB]"])))
    return rows


def windows(name):
    rows = load_rows(name)
    out = []
    t0 = 0.0
    while t0 < 55.0:
        win = [[r for t, r in rows[kit] if t0 <= t < t0 + 5.0] for kit in range(3)]
        if all(len(w) >= 3 for w in win):
            meds = [median(w) for w in win]
            iqrs = [sorted(w)[3 * len(w) // 4] - sorted(w)[len(w) // 4] for w in win]
            out.append((meds, iqrs))
        t0 += 5.0
    return out


def filter_replay(raw_points, iqr_list, mode):
    """Port 1:1 bộ lọc trong FingerprintEngine.java (mode='new') / bản EMA cũ (mode='old')."""
    px, py = raw_points[0]
    last_raw = raw_points[0]
    last_d = (0.0, 0.0)
    streak = 0
    path = [(px, py)]
    for i in range(1, len(raw_points)):
        point = raw_points[i]
        shift = math.hypot(point[0] - px, point[1] - py)
        if mode == "old":
            alpha = 0.3
            if shift > .35:
                confirmed = math.hypot(point[0] - last_raw[0], point[1] - last_raw[1]) < .25
                alpha = (.7 if shift > .7 else .35) if confirmed else min(alpha, .08 / shift)
            elif shift < .15:
                alpha *= .6
        else:
            conf = 1.0 / (1.0 + (max(iqr_list[i]) / 4.0) ** 2)
            alpha = min(0.35, 0.35 * conf + 0.08)
            if shift > .35:
                confirmed = math.hypot(point[0] - last_raw[0], point[1] - last_raw[1]) < .25
                rd = (point[0] - last_raw[0], point[1] - last_raw[1])
                same_dir = rd[0] * last_d[0] + rd[1] * last_d[1] > 0
                streak = streak + 1 if same_dir else 0
                trusted = conf > .55
                if trusted and (confirmed or streak >= 2):
                    alpha = max(alpha, .5 if shift > .7 else .3)
                else:
                    alpha = min(alpha, .08 / shift)
            else:
                streak = 0
                if shift < .15:
                    alpha *= .6
        last_d = (point[0] - last_raw[0], point[1] - last_raw[1])
        last_raw = point
        px += alpha * (point[0] - px)
        py += alpha * (point[1] - py)
        path.append((px, py))
    return path


def steps(path):
    return [math.hypot(path[i][0] - path[i - 1][0], path[i][1] - path[i - 1][1])
            for i in range(1, len(path))]


def rolling_median(ts, rs, width=5, max_dt=6.0):
    out = []
    for i in range(len(rs) - width + 1):
        if ts[i + width - 1] - ts[i] <= max_dt:
            out.append(((ts[i] + ts[i + width - 1]) / 2.0, median(rs[i:i + width])))
    return out


# ---------- Số liệu thật ----------
real = {}
for name in ("P1", "P2", "P3", "P4"):
    ws = windows(name)
    raw = [locate(dist_of(m)) for m, _ in ws]
    iqrs = [q for _, q in ws]
    real[name] = {
        "raw": raw,
        "iqr": iqrs,
        "old": filter_replay(raw, iqrs, "old"),
        "new": filter_replay(raw, iqrs, "new"),
    }

p4 = real["P4"]
raw_max = max(steps(p4["raw"]))
old_max = max(steps(p4["old"]))
new_max = max(steps(p4["new"]))
final = p4["new"][-1]
dists = [math.hypot(final[0] - a[0], final[1] - a[1]) for a in ROOM]
nearest = min(range(3), key=lambda i: dists[i])

p4_rows = load_rows("P4")
drift_series = []
drift_span = []
for k in range(3):
    ts, rs = zip(*p4_rows[k])
    rm = rolling_median(list(ts), list(rs))
    drift_series.append(rm)
    vals = [v for _, v in rm]
    drift_span.append(max(vals) - min(vals))

print("P4 raw max step  : %.3f m" % raw_max)
print("P4 old EMA max   : %.3f m" % old_max)
print("P4 new filter max: %.3f m" % new_max)
print("P4 filtered final: (%.3f, %.3f)" % final)
for i in range(3):
    print("  dist to Kit%d: %.3f m" % (i + 1, dists[i]))
print("P4 nearest: Kit%d, %.2f m" % (nearest + 1, dists[nearest]))
print("P4 RSSI drift (dB, median 5 mau truot): " + " / ".join("%.0f" % s for s in drift_span))
print("All max steps: raw=%s old=%s new=%s" % (
    [round(max(steps(real[n]["raw"])), 3) for n in ("P1", "P2", "P3", "P4")],
    [round(max(steps(real[n]["old"])), 3) for n in ("P1", "P2", "P3", "P4")],
    [round(max(steps(real[n]["new"])), 3) for n in ("P1", "P2", "P3", "P4")],
))

# ---------- Hình ----------
fig = plt.figure(figsize=(20, 11.2), dpi=150)

fig.text(0.5, 0.968, "MINH HỌA THUẬT TOÁN ĐỊNH VỊ IoT26 — PHÒNG 4 × 4 m, 3 BOARD BLE",
         ha="center", va="center", fontsize=25, fontweight="bold", color="white")
fig.text(0.5, 0.936,
         "Dữ liệu đo THẬT P1–P4 (mỗi điểm đứng yên 60 s)  ·  Mũi tên & khoảng cách luôn trỏ board gần nhất  ·  "
         "Khoảng cách giữa 3 board tự tính từ tọa độ",
         ha="center", va="center", fontsize=12.5, color="#cbd5e1")

# ===== Panel trái: bản đồ phòng =====
ax = fig.add_axes([0.03, 0.155, 0.445, 0.735])
ax.set_facecolor(PANEL)
ax.set_aspect("equal")
ax.set_xlim(-0.72, 4.62)
ax.set_ylim(-0.68, 4.55)
ax.set_xticks([0, 1, 2, 3, 4])
ax.set_xticklabels(["0", "1", "2", "3", "4 m"], fontsize=10)
ax.set_yticks([0, 1, 2, 3, 4])
ax.set_yticklabels(["0", "1", "2", "3", "4 m"], fontsize=10)
for s in ("top", "right"):
    ax.spines[s].set_visible(False)
for s in ("left", "bottom"):
    ax.spines[s].set_color("#334155")
ax.tick_params(length=3, colors=SUB)

# Nền phòng + lưới 1 m
ax.add_patch(Rectangle((0, 0), 4, 4, facecolor="#0d182b", edgecolor="#64748b", lw=2.2, zorder=1))
for g in range(1, 4):
    ax.plot([g, g], [0, 4], color=GRID, lw=1.0, ls=":", zorder=1)
    ax.plot([0, 4], [g, g], color=GRID, lw=1.0, ls=":", zorder=1)

# Baseline tự tính giữa 3 board
for a, b in ((0, 1), (0, 2), (1, 2)):
    ax.plot([ROOM[a][0], ROOM[b][0]], [ROOM[a][1], ROOM[b][1]],
            color="#38bdf8", lw=1.8, ls=(0, (6, 4)), alpha=.65, zorder=2)

base_box = dict(boxstyle="round,pad=0.28", fc="#0b1628", ec="#1e4a6b", alpha=.96)
ax.text(2.0, -0.33, "Kit1–Kit2 = 4.00 m  (tự tính)", ha="center", va="center",
        fontsize=10, color="#7dd3fc", bbox=base_box, zorder=7)
ax.text(-0.35, 2.0, "Kit1–Kit3 = 4.00 m", ha="center", va="center", rotation=90,
        fontsize=10, color="#7dd3fc", bbox=base_box, zorder=7)
ax.text(0.95, 3.05, "Kit2–Kit3 = 5.66 m", ha="center", va="center", rotation=-45,
        fontsize=10, color="#7dd3fc", bbox=base_box, zorder=7)

# Board vẽ dạng chip + ăng-ten
for i, (bx, by) in enumerate(ROOM):
    ax.add_patch(Rectangle((bx - 0.12, by - 0.12), 0.24, 0.24, facecolor=KIT_COL[i],
                           edgecolor="white", lw=1.6, zorder=9))
    ax.add_patch(Rectangle((bx - 0.045, by - 0.045), 0.09, 0.09, facecolor="#0b1220",
                           edgecolor="none", zorder=10))
    ax.plot([bx + 0.09, bx + 0.17], [by + 0.09, by + 0.29], color=KIT_COL[i], lw=2.0, zorder=9)
    ax.scatter([bx + 0.17], [by + 0.29], s=38, color=KIT_COL[i], edgecolor="white", lw=.8, zorder=10)

ax.text(-0.06, -0.33, "Kit 1 (0, 0)", ha="left", va="center", fontsize=11.5, color=KIT_COL[0], fontweight="bold")
ax.text(4.06, -0.33, "Kit 2 (4, 0)", ha="right", va="center", fontsize=11.5, color=KIT_COL[1], fontweight="bold")
ax.text(0.26, 4.24, "Kit 3 (0, 4)", ha="left", va="center", fontsize=11.5, color=KIT_COL[2], fontweight="bold")

# Lớp dữ liệu thật P4
raw_xy = np.array(p4["raw"])
old_xy = np.array(p4["old"])
new_xy = np.array(p4["new"])

h_raw = ax.scatter(raw_xy[:, 0], raw_xy[:, 1], marker="x", s=95, color="#cbd5e1",
                   linewidths=2.1, zorder=5,
                   label="Vị trí thô trilateration (mỗi 5 s) — max %.2f m" % raw_max)
h_old, = ax.plot(old_xy[:, 0], old_xy[:, 1], color=OLD_C, lw=2.3, ls="--", marker="o",
                 ms=5.5, mfc="#0b1220", mec=OLD_C, mew=1.6, zorder=6,
                 label="EMA cũ (boost khi 2 raw gần nhau) — max %.2f m" % old_max)
h_new, = ax.plot(new_xy[:, 0], new_xy[:, 1], color=NEW_C, lw=3.2, marker="o",
                 ms=5.2, mfc=NEW_C, mec="white", mew=1.0, zorder=7,
                 label="Bộ lọc mới (EMA confidence + gate IQR) — max %.2f m" % new_max)

# Điểm đặt P4 (danh định) và vị trí đã lọc cuối
true_p = POS["P4"]
ax.scatter([true_p[0]], [true_p[1]], marker="D", s=130, facecolor="none",
           edgecolor="white", lw=1.5, zorder=8)
ax.text(true_p[0] - 0.08, true_p[1] - 0.22, "Điểm đặt P4 (2.50; 0.75)", ha="right", va="top",
        fontsize=9.5, color="#e2e8f0", zorder=10)

# Đường tới 3 board (hai board xa vẽ mảnh, board gần nhất vẽ mũi tên vàng)
for i in range(3):
    if i == nearest:
        continue
    ax.plot([final[0], ROOM[i][0]], [final[1], ROOM[i][1]], color="#64748b",
            lw=1.25, ls=":", zorder=3, alpha=.9)
    mx = (final[0] + ROOM[i][0]) / 2.0
    my = (final[1] + ROOM[i][1]) / 2.0
    if i == 0:
        ax.text(1.15, 0.78, "%.2f m" % dists[i], fontsize=9.5, color="#94a3b8",
                ha="center", va="center", zorder=6,
                bbox=dict(boxstyle="round,pad=.18", fc=PANEL, ec="none", alpha=.85))
    else:
        ax.text(1.15, 2.42, "%.2f m" % dists[i], fontsize=9.5, color="#94a3b8",
                ha="center", va="center", zorder=6,
                bbox=dict(boxstyle="round,pad=.18", fc=PANEL, ec="none", alpha=.85))

# Mũi tên vàng tới board gần nhất
tx, ty = ROOM[nearest]
dd = math.hypot(tx - final[0], ty - final[1])
ux, uy = (tx - final[0]) / dd, (ty - final[1]) / dd
end = (tx - ux * 0.32, ty - uy * 0.32)
arrow = FancyArrowPatch((final[0] + ux * 0.14, final[1] + uy * 0.14), end,
                        arrowstyle="-|>", mutation_scale=26, lw=3.4, color=ARROW_C,
                        shrinkA=0, shrinkB=0, zorder=11,
                        path_effects=[pe.withStroke(linewidth=6, foreground="#3f3206", alpha=.55)])
ax.add_patch(arrow)
ax.text(3.47, 0.99, "Board gần nhất: Kit 2\n≈ %.2f m" % dists[nearest],
        ha="center", va="center", fontsize=12.5, fontweight="bold", color="#fde047",
        zorder=12, bbox=dict(boxstyle="round,pad=.42", fc="#3b2f07", ec=ARROW_C, lw=1.6, alpha=.97))

# Điểm cuối đã lọc (ngôi sao xanh) + nhãn
ax.scatter([final[0]], [final[1]], marker="*", s=560, color="#38bdf8",
           edgecolor="white", lw=1.5, zorder=13)
ax.annotate("Vị trí hiển thị (đã lọc)\n(%.2f; %.2f)" % (final[0], final[1]),
            xy=(final[0] - 0.05, final[1] + 0.02), xytext=(1.42, 1.52),
            ha="center", va="center", fontsize=10.5, color="#e0f2fe", fontweight="bold",
            bbox=dict(boxstyle="round,pad=.32", fc="#0c2a44", ec="#38bdf8", lw=1.2, alpha=.97),
            arrowprops=dict(arrowstyle="-", color="#38bdf8", lw=1.3, shrinkA=2, shrinkB=6),
            zorder=14)

leg = ax.legend(handles=[h_raw, h_old, h_new], loc="upper left", bbox_to_anchor=(0.42, 0.80),
                fontsize=9.3, framealpha=.95, facecolor="#0b1628", edgecolor="#334155",
                labelcolor="#e2e8f0", borderpad=.65, labelspacing=.45, handlelength=1.6)
leg.set_zorder(20)
ax.set_title("BẢN ĐỒ PHÒNG 4 × 4 m — DỮ LIỆU THẬT P4 (đứng yên 60 s)", fontsize=14.5,
             fontweight="bold", color="white", pad=10)

# ===== Panel phải trên: RSSI trôi khi đứng yên =====
ax2 = fig.add_axes([0.535, 0.585, 0.435, 0.305])
ax2.set_facecolor(PANEL)
for k in range(3):
    xs = [p[0] for p in drift_series[k]]
    ys = [p[1] for p in drift_series[k]]
    ax2.plot(xs, ys, color=KIT_COL[k], lw=2.3, alpha=.95,
             label="%s — trôi %.0f dB" % (KIT_NAMES[k], drift_span[k]))
ax2.set_xlim(0, 60)
ax2.set_ylim(-95, -28)
ax2.set_xlabel("Thời gian (giây)", fontsize=10.5)
ax2.set_ylabel("RSSI (dBm)", fontsize=10.5)
ax2.grid(True, color=GRID, lw=.8, alpha=.8)
ax2.tick_params(labelsize=9.5)
ax2.set_title("RSSI 3 board khi ĐỨNG YÊN tại P4 (P4.csv, 60 s) — trung vị 5 mẫu trượt",
              fontsize=12.5, fontweight="bold", color="white", pad=8)
ax2.legend(loc="lower center", ncol=3, fontsize=9.4, framealpha=.9, facecolor="#0b1628",
           edgecolor="#334155", labelcolor=TXT, borderpad=.5, columnspacing=1.2)
ax2.text(0.985, 0.955, "Trôi %.0f–%.0f dB trong 60 s đứng yên\n→ khoảng cách 10^(ΔRSSI/25) khuếch đại theo cấp số nhân" % (
    min(drift_span), max(drift_span)),
    transform=ax2.transAxes, ha="right", va="top", fontsize=9.6, color="#fecaca",
    bbox=dict(boxstyle="round,pad=.4", fc="#2a1215", ec="#7f1d1d", alpha=.94))

# ===== Panel phải dưới: bước nhảy lớn nhất mỗi 5 s =====
ax3 = fig.add_axes([0.535, 0.195, 0.435, 0.295])
ax3.set_facecolor(PANEL)
names = ("P1", "P2", "P3", "P4")
raw_vals = [max(steps(real[n]["raw"])) for n in names]
old_vals = [max(steps(real[n]["old"])) for n in names]
new_vals = [max(steps(real[n]["new"])) for n in names]
x = np.arange(len(names))
w = 0.25
b1 = ax3.bar(x - w, raw_vals, width=w, color=RAW_C, edgecolor="#e2e8f0", lw=.6, label="Vị trí thô")
b2 = ax3.bar(x, old_vals, width=w, color=OLD_C, edgecolor="#fecaca", lw=.6, label="EMA cũ")
b3 = ax3.bar(x + w, new_vals, width=w, color=NEW_C, edgecolor="#d1fae5", lw=.6, label="Bộ lọc mới")
ax3.set_yscale("log")
ax3.set_ylim(0.012, 3.2)
ax3.set_xlim(-0.42, 3.82)
ax3.set_xticks(x)
ax3.set_xticklabels(["P1\n(0.50; 0.25)", "P2\n(2.50; 0.25)", "P3\n(0.50; 0.75)", "P4\n(2.50; 0.75)"],
                    fontsize=9.8)
ax3.set_ylabel("Bước nhảy lớn nhất (mét / 5 s, thang log)", fontsize=10)
ax3.grid(True, axis="y", color=GRID, lw=.8, alpha=.8)
ax3.tick_params(labelsize=9.5)
ax3.set_title("BƯỚC NHẢY LỚN NHẤT MỖI 5 s KHI ĐỨNG YÊN — DỮ LIỆU THẬT P1–P4",
              fontsize=12.5, fontweight="bold", color="white", pad=8)
for bars, vals, color in ((b1, raw_vals, "#e2e8f0"), (b2, old_vals, "#fecaca"), (b3, new_vals, "#d1fae5")):
    for rect, v in zip(bars, vals):
        ax3.text(rect.get_x() + rect.get_width() / 2.0, v * 1.16, ("%.2f" % v) if v >= .1 else ("%.3f" % v),
                 ha="center", va="bottom", fontsize=8.3, color=color)
ax3.legend(loc="upper left", ncol=3, fontsize=9.5, framealpha=.9, facecolor="#0b1628",
           edgecolor="#334155", labelcolor=TXT, borderpad=.5, columnspacing=1.2)
ax3.text(3.42, 0.50, "P4:\n%.2f → %.2f m\n≈ %.1f×" % (old_vals[3], new_vals[3], old_vals[3] / new_vals[3]),
         ha="left", va="center", fontsize=9.6, color="#d1fae5", fontweight="bold",
         bbox=dict(boxstyle="round,pad=.38", fc="#0b2a22", ec="#065f46", alpha=.94))
fig.text(0.7525, 0.132,
         "Bộ lọc mới: ≤ %.3f m / 5 s ở cả 4 điểm   ·   EMA cũ: tới %.2f m (P4)   ·   Vị trí thô: tới %.2f m" % (
             max(new_vals), max(old_vals), max(raw_vals)),
         ha="center", va="center", fontsize=9.8, color="#d1fae5")

# ===== Dải 3 ô tóm tắt ý tưởng =====
boxes = [
    (0.175, "1.  KHOẢNG CÁCH GIỮA 3 BOARD — TỰ TÍNH TỪ TỌA ĐỘ",
     "Phòng 4 × 4 m:  Kit1–Kit2 = 4.00 m  ·  Kit1–Kit3 = 4.00 m  ·  Kit2–Kit3 = 5.66 m\n"
     "(Chế độ bàn 3 × 1 m: 3.00 m · 1.00 m · 3.16 m — dùng làm baseline trilateration)"),
    (0.50, "2.  VỊ TRÍ ĐIỆN THOẠI — TRILATERATION + EMA CONFIDENCE",
     "3 khoảng cách RSSI → nghiệm đại số duy nhất → EMA theo confidence cửa sổ (IQR)\n"
     "Cửa sổ ồn → chấm gần như đứng yên; boost chỉ khi cửa sổ sạch + có dấu hiệu di chuyển thật"),
    (0.825, "3.  MŨI TÊN & KHOẢNG CÁCH — BOARD GẦN NHẤT",
     "Luôn trỏ tới board gần vị trí ĐÃ LỌC nhất, kèm nhãn ≈ d mét\n"
     "Ví dụ P4: gần Kit 2 nhất → mũi tên vàng, nhãn ≈ %.2f m" % dists[nearest]),
]
for cx, head, body in boxes:
    fig.text(cx, 0.082, head, ha="center", va="bottom", fontsize=11.2, fontweight="bold", color="#7dd3fc")
    fig.text(cx, 0.028, body, ha="center", va="bottom", fontsize=9.7, color="#cbd5e1", linespacing=1.5)

# Đường kẻ phân cách mảnh phía trên dải tóm tắt
sep = fig.add_axes([0.03, 0.132, 0.94, 0.0015])
sep.set_axis_off()
sep.add_patch(Rectangle((0, 0), 1, 1, transform=sep.transAxes, facecolor="#1e3a5f", edgecolor="none"))

os.makedirs(os.path.dirname(OUT), exist_ok=True)
fig.savefig(OUT, dpi=150)
print("Saved:", OUT)
