# So sánh bộ lọc trung vị đa cửa sổ (median-of-raw) với EMA trên dữ liệu thật P1-P4
# và mô phỏng di chuyển với mức nhiễu thực tế hơn.
import csv, math, os, statistics, random

ROOT = os.path.dirname(os.path.abspath(__file__))
FW = os.path.join(ROOT, "firmware_tools")
ROOM = [(0,0),(4,0),(0,4)]
POWER = [-59.0,-59.0,-59.0]

def median(xs):
    xs = sorted(xs); n = len(xs)
    return xs[n//2] if n % 2 else (xs[n//2-1]+xs[n//2])/2

def locate(d):
    d0,d1,d2 = d
    x = (d0*d0 + 16 - d1*d1)/8
    y = (d0*d0 + 16 - d2*d2)/8
    return (max(0,min(4,x)), max(0,min(4,y)))

def load(name):
    rows = []
    with open(os.path.join(FW, name + ".csv"), newline="", encoding="utf-8-sig") as f:
        for row in csv.DictReader(f):
            dev = row.get("peripheral name") or ""
            if dev.startswith("I26_0"):
                t = float(row["time since scan start (s)"])
                if t <= 60: rows.append((int(dev[-1])-1, t, int(row["RSSI value [dB]"])))
    return rows

def windows(name):
    rows = load(name); out = []; t0 = 0.0
    while t0 < 55:
        win = [[r for k,t,r in rows if k == kit and t0 <= t < t0+5] for kit in range(3)]
        if all(len(w) >= 3 for w in win):
            meds = [median(w) for w in win]
            iqrs = [sorted(w)[3*len(w)//4] - sorted(w)[len(w)//4] for w in win]
            out.append((t0+2.5, meds, iqrs))
        t0 += 5
    return out

def distances(meds):
    return [10**((POWER[i]-meds[i])/25.0) for i in range(3)]

POS = {"P1": (0.5,0.25), "P2": (2.5,0.25), "P3": (0.5,0.75), "P4": (2.5,0.75)}

def step_stats(path):
    s = [math.hypot(path[i][0]-path[i-1][0], path[i][1]-path[i-1][1]) for i in range(1,len(path))]
    return statistics.mean(s), max(s)

def err_stats(path, pos):
    e = [math.hypot(p[0]-pos[0], p[1]-pos[1]) for p in path]
    return statistics.mean(e), max(e)

def median_filter(raws, k):
    path = []
    for i in range(len(raws)):
        seg = raws[max(0, i-k+1):i+1]
        path.append((median([p[0] for p in seg]), median([p[1] for p in seg])))
    return path

print("ĐỨNG YÊN (dữ liệu thật) — bước 5s TB/max và sai số TB:")
for name in ("P1","P2","P3","P4"):
    ws = windows(name); raws = [locate(distances(m)) for _, m, _ in ws]
    med3 = median_filter(raws, 3)
    med5 = median_filter(raws, 5)
    r = step_stats(raws); m3 = step_stats(med3); m5 = step_stats(med5)
    e5 = err_stats(med5, POS[name])
    print(f"  {name}: RAW {r[1]:.2f} | median-3 max {m3[1]:.2f} | median-5 max {m5[1]:.2f} "
          f"(sai số TB {e5[0]:.2f} m)")

print()
print("DI CHUYỂN (mô phỏng, sigma 2 dB, drift ±4 dB):")
random.seed(3)
def move_sim(filter_fn):
    A, B = (0.5,0.5), (3.0,3.0)
    pos = A; raws = []; drift = [0.0]*3
    for step in range(33):
        t = step*5
        if 60 <= t < 90:
            f = (t-60)/30.0
            pos = (A[0]+(B[0]-A[0])*f, A[1]+(B[1]-A[1])*f)
        elif t >= 90: pos = B
        d_true = [math.hypot(pos[0]-a[0], pos[1]-a[1]) for a in ROOM]
        rssi = []
        for i in range(3):
            drift[i] = max(-4, min(4, drift[i] + random.gauss(0, 1.2)))
            rssi.append(POWER[i] - 25*math.log10(max(0.15,d_true[i])) + drift[i] + random.gauss(0, 2.0))
        win = [[rssi[i] + random.gauss(0, 1.6) for _ in range(5)] for i in range(3)]
        meds = [median(w) for w in win]
        iqrs = [sorted(w)[3] - sorted(w)[1] for w in win]
        raws.append((locate(distances(meds)), iqrs))
    path = [raws[0][0]]; last_raw = raws[0][0]; last_dx = last_dy = 0.0
    for i in range(1, len(raws)):
        point, iqrs = raws[i]; px, py = path[-1]
        shift = math.hypot(point[0]-px, point[1]-py)
        conf = 1.0/(1.0+(max(iqrs)/4.0)**2)
        if filter_fn == "ema":
            alpha = 0.3
            if shift > .35:
                confirmed = math.hypot(point[0]-last_raw[0], point[1]-last_raw[1]) < .25
                alpha = (.7 if shift > .7 else .35) if confirmed else min(alpha, .08/shift)
            elif shift < .15: alpha *= .6
        elif filter_fn == "conf":
            alpha = min(0.35, 0.35*conf + 0.08)
            if shift > .35:
                confirmed = math.hypot(point[0]-last_raw[0], point[1]-last_raw[1]) < .25
                if confirmed and conf > 0.5:
                    alpha = max(alpha, 0.5 if shift > .7 else 0.3)
                else:
                    alpha = min(alpha, 0.08/shift)
            elif shift < .15: alpha *= .6
        else:  # conf + dir
            alpha = min(0.35, 0.35*conf + 0.08)
            if shift > .35:
                confirmed = math.hypot(point[0]-last_raw[0], point[1]-last_raw[1]) < .25
                same_dir = (point[0]-last_raw[0])*last_dx + (point[1]-last_raw[1])*last_dy > 0
                if confirmed or same_dir:
                    alpha = max(alpha, 0.5 if shift > .7 else 0.3)
                else:
                    alpha = min(alpha, 0.08/shift)
            elif shift < .15: alpha *= .6
        path.append((px + alpha*(point[0]-px), py + alpha*(point[1]-py)))
        last_dx, last_dy = point[0]-last_raw[0], point[1]-last_raw[1]
        last_raw = point
    i90 = next(i for i in range(len(path)) if i*5 >= 90)
    def first_close(rad):
        for i in range(i90, len(path)):
            if math.hypot(path[i][0]-B[0], path[i][1]-B[1]) < rad: return i*5
        return None
    wob = max(math.hypot(path[i][0]-B[0], path[i][1]-B[1]) for i in range(i90, len(path)))
    return first_close(1.0), first_close(0.6), wob
for fn, label in (("ema","EMA cũ"), ("conf","EMA confidence"), ("confdir","EMA confidence + hướng")):
    s1, s2, wob = move_sim(fn)
    print(f"  {label}: vào 1.0m sau {s1}s, vào 0.6m sau {s2}s, lệch max tại B {wob:.2f} m")
