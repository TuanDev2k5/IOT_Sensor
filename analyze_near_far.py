# Phân tích lỗi định vị khi đứng GẦN vs XA các cảm biến, dùng dữ liệu đo thật của dự án.
# Nguồn: firmware_tools/rssi_calibration.csv (1m/2m), firmware_tools/P1..P4.csv (60s đứng yên),
# analysis_outputs/P1_P4_analysis.json (median tham chiếu).
import csv, json, math, statistics, os

ROOT = os.path.dirname(os.path.abspath(__file__))
FW = os.path.join(ROOT, "firmware_tools")

def load_csv(path):
    with open(path, newline="", encoding="utf-8-sig") as f:
        return list(csv.DictReader(f))

def median(xs):
    xs = sorted(xs); n = len(xs)
    return xs[n//2] if n % 2 else (xs[n//2-1]+xs[n//2])/2

def iqr(xs):
    xs = sorted(xs); n = len(xs)
    q1 = xs[n//4]; q3 = xs[(3*n)//4]
    return q3 - q1

print("="*78)
print("1) HIỆU CHUẨN 1m/2m (rssi_calibration.csv): RSSI có theo khoảng cách không?")
print("="*78)
cal = load_csv(os.path.join(FW, "rssi_calibration.csv"))
per_kit = {}
for row in cal:
    if not (row.get("anchor_id") or "").isdigit(): continue
    k = int(row["anchor_id"]); d = float(row["distance_m"]); r = int(row["rssi_dbm"])
    per_kit.setdefault(k, {}).setdefault(d, []).append(r)
for k in (1,2,3):
    r1, r2 = per_kit[k][1.0], per_kit[k][2.0]
    m1, m2 = median(r1), median(r2)
    n = (m1-m2)/(10*math.log10(2)) if m2 < m1 else float("nan")
    print(f"Kit {k}: 1m median={m1} (dải {min(r1)}..{max(r1)}, IQR={iqr(r1)} dB)"
          f" | 2m median={m2} (dải {min(r2)}..{max(r2)}, IQR={iqr(r2)} dB) -> n={n:.2f}")

print()
print("="*78)
print("2) ĐỨNG YÊN 60s (P1..P4.csv): RSSI trôi bao nhiêu? (nguồn nhảy vị trí)")
print("="*78)
# P1=(0.5,0.25) gần Kit1; P2=(2.5,0.25) gần Kit2; P3=(0.5,0.75) gần Kit3; P4=(2.5,0.75)
captures = {}
for name in ("P1","P2","P3","P4"):
    rows = load_csv(os.path.join(FW, name + ".csv"))
    kits = {}
    for row in rows:
        dev = row.get("peripheral name") or ""
        if not dev.startswith("I26_0"): continue
        k = int(dev[-1]); t = float(row["time since scan start (s)"])
        if t > 60: continue
        kits.setdefault(k, []).append((t, int(row["RSSI value [dB]"])))
    captures[name] = kits
for name in ("P1","P2","P3","P4"):
    line = []
    for k in (1,2,3):
        ts, rs = zip(*captures[name][k])
        # trung vị 5s trượt (như app) rồi xem bản thân trung vị trôi bao nhiêu trong 60s
        meds = []
        for i in range(0, len(rs)-4, 1):
            w = rs[i:i+5]
            if ts[i+4]-ts[i] <= 6.0: meds.append(median(w))
        line.append(f"K{k}: RSSI={median(rs)} (min {min(rs)}..max {max(rs)}, "
                    f"trung vị 5s trôi {min(meds)}..{max(meds)} = {max(meds)-min(meds)} dB)")
    print(f"{name}: " + " | ".join(line))

print()
print("="*78)
print("3) MÔ PHỎNG TRILATERATION PHÒNG 4x4: nhảy bao nhiêu khi đứng GẦN / GIỮA / XA")
print("="*78)
# Mô hình nhiễu lấy từ dữ liệu thật: sigma RSSI ~3 dB (trung vị), nhiễu tương quan chậm.
import random
random.seed(42)
ROOM = [(0,0),(4,0),(0,4)]
POWER = [-59,-59,-59]; N_PATH = 2.5
def dist_of(rssi, i): return 10**((POWER[i]-rssi)/25.0)
def locate(d):
    d0,d1,d2 = d
    x = (d0*d0 + 16 - d1*d1)/8
    y = (d0*d0 + 16 - d2*d2)/8
    return (max(0,min(4,x)), max(0,min(4,y)))

def simulate(pos, sigma_db, seconds=60, label=""):
    # mỗi kit: RSSI đúng theo mô hình + nhiễu chậm (random walk) + nhiễu trắng
    xs, ys = [], []
    drift = [0.0,0.0,0.0]
    for t in range(0, seconds, 5):
        d_true = [math.hypot(pos[0]-a[0], pos[1]-a[1]) for a in ROOM]
        rssi = []
        for i in range(3):
            drift[i] = max(-8, min(8, drift[i] + random.gauss(0, 2.0)))  # nhiễu tương quan
            r = POWER[i] - 10*N_PATH*math.log10(max(0.15, d_true[i])) + drift[i] + random.gauss(0, sigma_db)
            rssi.append(r)
        p = locate([dist_of(rssi[i], i) for i in range(3)])
        xs.append(p[0]); ys.append(p[1])
    steps = [math.hypot(xs[i]-xs[i-1], ys[i]-ys[i-1]) for i in range(1, len(xs))]
    errs = [math.hypot(xs[i]-pos[0], ys[i]-pos[1]) for i in range(len(xs))]
    print(f"{label}: điểm thật {pos} | bước nhảy TB {statistics.mean(steps):.2f} m "
          f"(max {max(steps):.2f}) | sai số TB {statistics.mean(errs):.2f} m (max {max(errs):.2f})")

simulate((0.3, 0.3), 3.0, label="GẦN Kit1 (0.3, 0.3)")
simulate((0.3, 3.7), 3.0, label="GẦN Kit3 (0.3, 3.7)")
simulate((2.0, 2.0), 3.0, label="GIỮA phòng (2, 2)")
simulate((3.7, 3.7), 3.0, label="XA nhất (3.7, 3.7)")
print("  (sigma 3 dB là ước lượng thận trọng; dữ liệu P1 cho thấy trung vị 5s trôi 3-10 dB)")

print()
print("="*78)
print("4) VÌ SAO ĐỨNG GẦN KIT MÀ VỊ TRÍ VẪN NHẢY: khuếch đại hình học")
print("="*78)
# Gần Kit1: x = (d0^2 + 16 - d1^2)/8, d1 ~ 3.6m bị nhiễu -> x nhạy với d1
for label, pos in (("Gần Kit1", (0.3,0.3)), ("Giữa", (2.0,2.0))):
    d_true = [math.hypot(pos[0]-a[0], pos[1]-a[1]) for a in ROOM]
    rssi_true = [POWER[i] - 25*math.log10(d_true[i]) for i in range(3)]
    perturbs = []
    for i in range(3):
        for sign in (-1, 1):
            r = list(rssi_true); r[i] += sign*1.0  # 1 dB
            p = locate([dist_of(v, j) for j, v in enumerate(r)])
            perturbs.append((i, sign, math.hypot(p[0]-pos[0], p[1]-pos[1])))
    print(f"{label} tại {pos}: 1 dB nhiễu lên từng kit -> dịch chuyển: " +
          "; ".join(f"Kit{i+1}: {d:.2f} m" for i, s, d in perturbs))

print()
print("="*78)
print("5) EMA + 'confirmed boost' hiện tại: nhiễu tương quan có bị biến thành dịch chuyển?")
print("="*78)
def ema_current(pos, sigma_db, seconds=120, label=""):
    px = py = None; last_raw = None
    drift = [0.0]*3
    path = []
    for t in range(0, seconds, 5):
        d_true = [math.hypot(pos[0]-a[0], pos[1]-a[1]) for a in ROOM]
        rssi = []
        for i in range(3):
            drift[i] = max(-8, min(8, drift[i] + random.gauss(0, 2.0)))
            rssi.append(POWER[i] - 25*math.log10(max(0.15,d_true[i])) + drift[i] + random.gauss(0, sigma_db))
        point = locate([dist_of(v, i) for i, v in enumerate(rssi)])
        if px is None:
            px, py = point; last_raw = point
        else:
            shift = math.hypot(point[0]-px, point[1]-py)
            alpha = 1 - (1-0.3)**1
            if shift > .35:
                confirmed = math.hypot(point[0]-last_raw[0], point[1]-last_raw[1]) < .25
                alpha = (.7 if shift > .7 else .35) if confirmed else min(alpha, .08/shift)
            elif shift < .15:
                alpha *= .6
            px += alpha*(point[0]-px); py += alpha*(point[1]-py)
            last_raw = point
        path.append((px, py))
    steps = [math.hypot(path[i][0]-path[i-1][0], path[i][1]-path[i-1][1]) for i in range(1,len(path))]
    span = math.hypot(max(p[0] for p in path)-min(p[0] for p in path),
                      max(p[1] for p in path)-min(p[1] for p in path))
    print(f"{label}: vị trí đứng yên nhưng lọc xong vẫn TRÔI: span {span:.2f} m, "
          f"bước 5s TB {statistics.mean(steps):.2f} m (max {max(steps):.2f} m)")
ema_current((0.3, 0.3), 3.0, label="GẦN Kit1")
ema_current((2.0, 2.0), 3.0, label="GIỮA phòng")
