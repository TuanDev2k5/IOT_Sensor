# Port 1:1 của FingerprintEngine Java (sau sửa đổi) để chạy mọi kịch bản test
# cũ + mới và lấy giá trị kỳ vọng chính xác cho các assertion.
import math

KIT = [(0,0),(3,0),(0,1)]
ROOM = [(0,0),(4,0),(0,4)]
WINDOW_MS = 5000
POSITION_UPDATE_MS = 5000
REFERENCES = [
    (.5,.25,-52,-65,-45), (2.5,.25,-60.5,-43,-67),
    (.5,.75,-35,-61,-51), (2.5,.75,-66,-43,-73)
]
ONE_METRE = [-47.5,-70,-53]
PATH_LOSS = [4.484602928097939,1.660964047443681,3.6541209043760983]
PHOTO_A = [-59.,-64.,-66.]
PHOTO_B = [-56.,-63.,-63.]

def med(v):
    v = sorted(v); n = len(v)
    return v[n//2] if n % 2 else (v[n//2-1]+v[n//2])/2

def locate_wknn(rssi):
    x=y=tot=0.0
    for ref in REFERENCES:
        sq = sum((rssi[j]-ref[j+2])**2 for j in range(3))
        if sq < 1e-18: return [ref[0], ref[1]]
        w = 1/sq
        x += w*ref[0]; y += w*ref[1]; tot += w
    return [x/tot, y/tot]

def cap_of(room): return 1.25*math.hypot(4,4) if room else 1.25*math.hypot(3,1)

class Engine:
    def __init__(self, room=False, power=None):
        self.room = room
        self.power = list(power) if power else [-59.0,-59.0,-59.0]
        self.samples = [[],[],[]]
        self.position_at = -1
        self.px = self.py = 0.0
        self.last_raw = (0.0,0.0)
        self.last_raw_d = (0.0,0.0)
        self.rejected = 0
        self.same_dir_streak = 0
        self.last_dist = [None,None,None]

    def clear_pos(self):
        self.position_at = -1; self.px = self.py = 0.0; self.rejected = 0
        self.same_dir_streak = 0

    def add(self, kit, rssi, t):
        lst = self.samples[kit]
        if lst and t - lst[-1][1] > WINDOW_MS:
            lst.clear(); self.clear_pos()
        if lst and lst[-1] == (rssi, t): return
        lst.append((rssi, t))

    def snapshot(self, now, update=True):
        room = self.room
        for lst in self.samples:
            if lst and now - lst[-1][1] > WINDOW_MS:
                lst.clear()
        ready = True
        rssi = [None]*3; dist = [None]*3; max_iqr = 0.0
        cap = cap_of(room)
        for i, lst in enumerate(self.samples):
            while lst and (now - lst[0][1] > 2*WINDOW_MS or lst[0][1] > now):
                lst.pop(0)
            vals = sorted(v for v,t in lst if now - t <= WINDOW_MS)
            if len(vals) < 3: ready = False
            if vals:
                n = len(vals)
                rssi[i] = vals[n//2] if n%2 else (vals[n//2-1]+vals[n//2])/2
                iqr = vals[(3*n)//4] - vals[n//4]
                max_iqr = max(max_iqr, iqr)
                raw = (10**((self.power[i]-rssi[i])/25.0) if room
                       else 10**((ONE_METRE[i]-rssi[i])/(10*PATH_LOSS[i])))
                dist[i] = max(0.15, min(cap, raw))
        self.last_dist = dist
        if not ready:
            self.clear_pos(); return None
        if not update and (self.position_at < 0 or now < self.position_at or now-self.position_at > 2*WINDOW_MS):
            self.clear_pos(); return None
        elapsed = 0 if self.position_at < 0 else now - self.position_at
        if update:
            if room:
                point = locate_room(dist)
                resid = residual(point, dist)
            else:
                point = locate_wknn(rssi)
                resid = 0.0
            if self.position_at < 0 or elapsed < 0 or elapsed > 2*WINDOW_MS:
                self.px, self.py = point
                self.last_raw = point; self.last_raw_d = (0.0,0.0)
                self.position_at = now; self.rejected = 0; self.same_dir_streak = 0
            elif elapsed >= POSITION_UPDATE_MS:
                dx, dy = point[0]-self.px, point[1]-self.py
                shift = math.hypot(dx, dy)
                mean = sum(dist)/3
                if room and shift > 1.0 and resid > max(1.5, 0.5*mean) and self.rejected < 3:
                    self.rejected += 1; self.position_at = now
                else:
                    self.rejected = 0
                    conf = 1.0/(1.0 + (max_iqr/4.0)**2)
                    alpha = min(0.35, 0.35*conf + 0.08)
                    if shift > .35:
                        confirmed = math.hypot(point[0]-self.last_raw[0], point[1]-self.last_raw[1]) < .25
                        same_dir = ((point[0]-self.last_raw[0])*self.last_raw_d[0]
                                    + (point[1]-self.last_raw[1])*self.last_raw_d[1]) > 0
                        self.same_dir_streak = self.same_dir_streak + 1 if same_dir else 0
                        trusted = conf > .55
                        if trusted and (confirmed or self.same_dir_streak >= 2):
                            alpha = max(alpha, 0.5 if shift > .7 else 0.3)
                        else:
                            alpha = min(alpha, 0.08/shift)
                    else:
                        self.same_dir_streak = 0
                        if shift < .15:
                            alpha *= .6
                    self.px += alpha*dx; self.py += alpha*dy
                    self.position_at = now
                    self.last_raw_d = (point[0]-self.last_raw[0], point[1]-self.last_raw[1])
                    self.last_raw = point
        return (self.px, self.py)

def locate_room(d):
    d0,d1,d2 = d
    x = (d0*d0 + 16 - d1*d1)/8
    y = (d0*d0 + 16 - d2*d2)/8
    return (max(0,min(4,x)), max(0,min(4,y)))

def residual(p, d):
    s = 0
    for i in range(3):
        e = math.hypot(p[0]-ROOM[i][0], p[1]-ROOM[i][1]) - d[i]
        s += e*e
    return math.sqrt(s/3)

def samples(e, radio, end):
    for kit in range(3):
        for j in (2,1,0):
            e.add(kit, int(radio[kit]), end-j)

def ref(index):
    r = REFERENCES[index]
    return [r[2], r[3], r[4]]

checks = 0
def check(cond, label, detail=""):
    global checks
    checks += 1
    status = "PASS" if cond else "FAIL"
    print(f"{status}: {label} {detail}")
    if not cond:
        raise SystemExit(1)

# ---- Các kịch bản test hiện có (desk + room) với bộ lọc MỚI ----
# 1. heldOutCenterAndReferencesMatchMeasuredModel (locate WKNN không đổi)
c = locate_wknn([-56.,-64.,-62.])
check(abs(c[0]-1.330877289566218)<1e-10 and abs(c[1]-.4399446325538368)<1e-10,
      "WKNN center held-out", f"got {c}")
for r in REFERENCES:
    p = locate_wknn([r[2],r[3],r[4]])
    check(abs(p[0]-r[0])<1e-12 and abs(p[1]-r[1])<1e-12, "WKNN reference exact")

# 2. updatesOnlyOncePerFiveSecondsDespiteRepeatedUiAndUploadReads (desk)
e = Engine(); samples(e, PHOTO_A, 1000)
first = e.snapshot(1000)
samples(e, PHOTO_B, 5999)
check(abs(first[0]-e.snapshot(5999)[0])<1e-12, "no advance at 5999")
rawB = locate_wknn(PHOTO_B)
nxt = e.snapshot(6000)
shift = math.hypot(rawB[0]-first[0], rawB[1]-first[1])
print(f"   INFO: shift={shift:.6f}, next-step={(nxt[0]-first[0]):.12f} -> alpha={(nxt[0]-first[0])/(rawB[0]-first[0]):.6f}")
check(abs(nxt[0]-(first[0]+0.35*(rawB[0]-first[0])))<1e-9,
      "update once per 5s, alpha=0.35 (conf=1, iqr=0)",
      f"next.x={nxt[0]:.12f} expect={first[0]+0.35*(rawB[0]-first[0]):.12f}")
check(abs(nxt[1]-(first[1]+0.35*(rawB[1]-first[1])))<1e-9, "same for y")
check(math.hypot(nxt[0]-first[0], nxt[1]-first[1])<.07, "step still bounded (alpha 0.35)")

# 3. oneBadWindowDoesNotTeleportAcrossDesk
e = Engine(); samples(e, ref(0), 1000)
first = e.snapshot(1000)
samples(e, ref(3), 6000)
spike = e.snapshot(6000)
d = math.hypot(spike[0]-first[0], spike[1]-first[1])
print(f"   INFO: oneBadWindow move={d:.6f} m")
check(d <= .081, "one bad window does not teleport (desk)")

# 4. missingKitHidesPositionAndReacquisitionDoesNotReuseOldFilter
e = Engine(); samples(e, ref(0), 1000)
check(e.snapshot(1000) is not None, "acquire ref0")
for kid in (0,1):
    for j in (0,1,2):
        e.add(kid, -60, 7000+j)
check(e.snapshot(7002) is None, "hide when kit missing")
samples(e, ref(3), 7100)
# debug: dump medians
for i, lst in enumerate(e.samples):
    vals = sorted(v for v,t in lst if 7100 - t <= 5000)
    print(f"   DEBUG kit{i+1}: samples={[(v,t) for v,t in lst]} window={vals} median={med(vals) if vals else None}")
fresh = e.snapshot(7100)
# kit1: [-60x3, -66x3] -> median -63; kit2: [-60x3, -43x3] -> median -51.5; kit3: [-73x3]
raw = locate_wknn([-63.0, -51.5, float(ref(3)[2])])
print(f"   INFO: reacquire pos={fresh}, raw WKNN={raw}")
check(fresh is not None, "reacquire available")
check(abs(fresh[0]-raw[0])<1e-9 and abs(fresh[1]-raw[1])<1e-9, "reacquire starts fresh from raw WKNN")

# 5. resetAndLongUnobservedGapStartFromFreshEstimate
e = Engine(); samples(e, ref(0), 1000); e.snapshot(1000)
e = Engine(); samples(e, ref(3), 2000)
check(abs(e.snapshot(2000)[0]-2.5)<1e-12 and abs(e.snapshot(2000)[1]-.75)<1e-12, "reset -> fresh ref3")
e2 = Engine(); samples(e2, ref(0), 1000); e2.snapshot(1000)
samples(e2, ref(0), 20000)
check(abs(e2.snapshot(20000)[0]-.5)<1e-12, "long gap -> fresh ref0")

# 6. sustainedMovementConvergesWithoutFreezingOrOvershooting
e = Engine(); samples(e, ref(0), 1000); e.snapshot(1000)
prev = float("inf")
for i in range(1, 11):
    now = 1000 + i*5000
    samples(e, ref(3), now)
    s = e.snapshot(now)
    err = math.hypot(2.5-s[0], .75-s[1])
    check(s is not None and err < prev, f"movement step {i} improves")
    check(.5 <= s[0] <= 2.5 and .25 <= s[1] <= .75, "stays in hull")
    prev = err
check(prev < .07, f"converges (final error {prev:.4f})")

# 7. isolatedRssiOutlierCannotDisplaceMedianPosition
e = Engine(); samples(e, PHOTO_A, 1000)
x = e.snapshot(1000)[0]
e.add(0, -100, 1001)
check(abs(e.snapshot(1001)[0]-x) < 1e-9, "outlier ignored")

# 8. roomGeometryAndJson (room, bộ lọc mới)
e = Engine(room=True, power=[-59,-59,-59]); samples(e, [-72.,-75.,-63.], 1000)
s = e.snapshot(1000)
print(f"   INFO: room first fix={s}")
check(s[1] > 2, "room y>2")
# nearest: min range
def nearest(pos):
    return min(range(3), key=lambda i: math.hypot(pos[0]-ROOM[i][0], pos[1]-ROOM[i][1]))
check(nearest(s) == 2, f"room nearest=Kit3 (pos {s})")

# 9. roomTrilaterationIsContinuousUnderSmallRssiNoise
e = Engine(room=True, power=[-59,-59,-59]); samples(e, [-72.,-75.,-63.], 1000)
first = e.snapshot(1000)
samples(e, [-71.,-76.,-64.], 6000)
nxt = e.snapshot(6000)
m = math.hypot(nxt[0]-first[0], nxt[1]-first[1])
print(f"   INFO: room ±1dB move={m:.4f}")
check(m < .35, "room noise continuity")

# 10. inconsistentRoomDistancesDoNotTeleport
e = Engine(room=True, power=[-59,-59,-59]); samples(e, [-72.,-75.,-63.], 1000)
s0 = e.snapshot(1000)
for end in (2000, 3500, 5000, 6001):
    samples(e, [-59.,-59.,-59.], end)
s1 = e.snapshot(6001)
check(s1 is not None and abs(s1[0]-s0[0])<1e-12 and abs(s1[1]-s0[1])<1e-12, "reject inconsistent window")

# 11. MỚI: confidence gating — cùng median nhưng cửa sổ ồn phải dịch ít hơn
clean = Engine(); samples(clean, PHOTO_A, 1000)
c0 = clean.snapshot(1000)
samples(clean, PHOTO_B, 6000)
c1 = clean.snapshot(6000)
cs = math.hypot(c1[0]-c0[0], c1[1]-c0[1])
noisy = Engine(); samples(noisy, PHOTO_A, 1000)
n0 = noisy.snapshot(1000)
wide = [-90,-88,-80,-72,-56,-56,-40,-32,-30,-28]
for j, v in enumerate(wide):
    noisy.add(0, v, 5992+j)
for kid in (1,2):
    for j in (0,1,2):
        noisy.add(kid, int(PHOTO_B[kid]), 5999+j)
n1 = noisy.snapshot(6001)
ns = math.hypot(n1[0]-n0[0], n1[1]-n0[1])
print(f"   INFO: clean step={cs:.4f}, noisy step={ns:.4f}")
check(ns < cs*0.5, "noisy window moves less than clean window")

# 12. MỚI: cap khoảng cách xa (room)
cap = cap_of(True)
check(abs(cap-1.25*math.sqrt(32))<1e-9, "room cap=7.07")
e = Engine(room=True, power=[-59,-59,-59]); samples(e, [-72.,-75.,-90.], 1000)
s = e.snapshot(1000)
print(f"   INFO: far rssi -90 -> distance[2]={e.last_dist[2]:.4f}, first fix={s}")
check(abs(e.last_dist[2]-cap) < 1e-9, "far distance capped at 1.25*diagonal")

# 13. MỚI: cửa sổ ỒN + raw đi cùng hướng liên tiếp (giống drift thật P1/P4) KHÔNG được boost
def add_noisy(e, meds, end):
    for kit in range(3):
        m = int(meds[kit])
        for j, v in enumerate([m-30, m-30, m-1, m+1, m+30, m+30]):
            e.add(kit, v, end-5+j)

e = Engine(room=True, power=[-59,-59,-59]); samples(e, [-72.,-75.,-63.], 1000)
prev = e.snapshot(1000)
steps_noisy = []
for k, meds in enumerate([[-74.,-75.,-63.], [-76.,-75.,-63.], [-78.,-75.,-63.]]):
    end = 6000 + k*5000
    add_noisy(e, meds, end)
    p = e.snapshot(end+1)
    steps_noisy.append(math.hypot(p[0]-prev[0], p[1]-prev[1])); prev = p
print("   INFO: noisy same-dir steps=" + str([round(v, 4) for v in steps_noisy]))
check(all(s <= .081 for s in steps_noisy), "noisy same-direction drift never boosted (step <= 8 cm)")

# 14. MỚI: cửa sổ SẠCH + raw đi cùng hướng >= 2 bước (di chuyển thật) ĐƯỢC boost
e2 = Engine(room=True, power=[-59,-59,-59]); samples(e2, [-72.,-75.,-63.], 1000)
prev = e2.snapshot(1000)
steps_clean = []
for k, meds in enumerate([[-74.,-75.,-63.], [-76.,-75.,-63.], [-78.,-75.,-63.]]):
    end = 6000 + k*5000
    samples(e2, meds, end)
    p = e2.snapshot(end+1)
    steps_clean.append(math.hypot(p[0]-prev[0], p[1]-prev[1])); prev = p
print("   INFO: clean same-dir steps=" + str([round(v, 4) for v in steps_clean]))
check(steps_clean[0] <= .081 and steps_clean[2] > .5,
      "clean same-direction movement boosts from 2nd consecutive step")

print(f"\nALL {checks} CHECKS PASSED")
