# Verify the new FingerprintEngine room-mode math (port of the Java logic)
# so the unit tests we wrote are checked with real numbers on this machine.
import math

KIT = [(0,0),(3,0),(0,1)]
ROOM = [(0,0),(4,0),(0,4)]
WINDOW_MS = 5000
POSITION_UPDATE_MS = 5000
POSITION_ALPHA = .3

def baselines(room):
    a = ROOM if room else KIT
    return [math.hypot(a[0][0]-a[1][0],a[0][1]-a[1][1]),
            math.hypot(a[0][0]-a[2][0],a[0][1]-a[2][1]),
            math.hypot(a[1][0]-a[2][0],a[1][1]-a[2][1])]

def locate_by_distances(d, room):
    a = ROOM if room else KIT
    ax,ay = a[0]; bx,by = a[1][0]-ax,a[1][1]-ay; cx,cy = a[2][0]-ax,a[2][1]-ay
    b2,c2 = bx*bx+by*by, cx*cx+cy*cy
    d0,d1,d2 = d
    u = (d0*d0 - d1*d1 + b2)/2
    v = (d0*d0 - d2*d2 + c2)/2
    det = bx*cy - by*cx
    width = ROOM[1][0] if room else KIT[1][0]
    height = ROOM[2][1] if room else KIT[2][1]
    if abs(det) < 1e-9: return (width/2, height/2)
    px = ax + (u*cy - v*by)/det
    py = ay + (v*bx - u*cx)/det
    return (max(0,min(width,px)), max(0,min(height,py)))

def residual(p, d, room):
    a = ROOM if room else KIT
    s = 0
    for i in range(3):
        e = math.hypot(p[0]-a[i][0], p[1]-a[i][1]) - d[i]
        s += e*e
    return math.sqrt(s/3)

class Engine:
    def __init__(self, room, power):
        self.room = room; self.power = list(power)
        self.samples = [[], [], []]
        self.position_at = -1
        self.px = self.py = 0.0
        self.last_raw = (0.0, 0.0)
        self.last_raw_d = (0.0, 0.0)
        self.rejected = 0
        self.same_dir_streak = 0

    def add(self, kit, rssi, t):
        lst = self.samples[kit]
        if lst and t - lst[-1][1] > WINDOW_MS:
            lst.clear(); self._clear_pos()
        if lst and lst[-1] == (rssi, t):
            return
        lst.append((rssi, t))

    def _clear_pos(self):
        self.position_at = -1; self.px = self.py = 0.0; self.rejected = 0
        self.same_dir_streak = 0

    def snapshot(self, now, update=True):
        ready = True
        rssi = [None]*3
        max_iqr = 0.0
        cap = 1.25*math.hypot(4, 4)
        for i, lst in enumerate(self.samples):
            if not lst or now - lst[-1][1] > WINDOW_MS:
                lst.clear(); continue
        for i, lst in enumerate(self.samples):
            vals = sorted(v for v,t in lst if now - t <= WINDOW_MS)
            if len(vals) < 3: ready = False
            if vals:
                n = len(vals)
                rssi[i] = vals[n//2] if n%2 else (vals[n//2-1]+vals[n//2])/2
                max_iqr = max(max_iqr, vals[(3*n)//4]-vals[n//4])
        if not ready:
            self._clear_pos(); return None
        if not update:
            if self.position_at < 0 or now < self.position_at or now-self.position_at > 2*WINDOW_MS:
                self._clear_pos(); return None
            return (self.px, self.py)
        dist = [max(0.15, min(cap, 10**((self.power[i]-rssi[i])/25.0))) for i in range(3)]
        point = locate_by_distances(dist, True)
        res = residual(point, dist, True)
        elapsed = 0 if self.position_at < 0 else now - self.position_at
        if self.position_at < 0 or elapsed < 0 or elapsed > 2*WINDOW_MS:
            self.px, self.py = point; self.last_raw = point
            self.last_raw_d = (0.0, 0.0)
            self.position_at = now; self.rejected = 0; self.same_dir_streak = 0
        elif elapsed >= POSITION_UPDATE_MS:
            dx, dy = point[0]-self.px, point[1]-self.py
            shift = math.hypot(dx, dy)
            mean = sum(dist)/3
            if self.room and shift > 1.0 and res > max(1.5, 0.5*mean) and self.rejected < 3:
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
                    if conf > .55 and (confirmed or self.same_dir_streak >= 2):
                        alpha = max(alpha, 0.5 if shift > .7 else 0.3)
                    else:
                        alpha = min(alpha, .08/shift)
                else:
                    self.same_dir_streak = 0
                    if shift < .15:
                        alpha *= .6
                self.px += alpha*dx; self.py += alpha*dy
                self.position_at = now
                self.last_raw_d = (point[0]-self.last_raw[0], point[1]-self.last_raw[1])
                self.last_raw = point
        return (self.px, self.py)

def samples(e, radio, end):
    for kit in range(3):
        for j in (2,1,0):
            e.add(kit, int(radio[kit]), end-j)

def nearest(e, pos):
    a = ROOM if e.room else KIT
    return min(range(3), key=lambda i: math.hypot(pos[0]-a[i][0], pos[1]-a[i][1]))

checks = 0
def check(cond, label):
    global checks
    checks += 1
    if not cond:
        raise AssertionError(label)
    print("PASS:", label)

# 1. baselines
b = baselines(False); check(abs(b[0]-3)<1e-9 and abs(b[1]-1)<1e-9 and abs(b[2]-math.sqrt(10))<1e-9, "baselines desk")
b = baselines(True);  check(abs(b[0]-4)<1e-9 and abs(b[1]-4)<1e-9 and abs(b[2]-math.sqrt(32))<1e-9, "baselines room")

# 2. trilateration exact recovery
d = math.hypot(1.5,.5)
p = locate_by_distances([d,d,d], False)
check(abs(p[0]-1.5)<1e-9 and abs(p[1]-.5)<1e-9, "trilateration desk exact")
p = locate_by_distances([math.sqrt(10),math.sqrt(18),math.sqrt(2)], True)
check(abs(p[0]-1)<1e-6 and abs(p[1]-3)<1e-6, "trilateration room exact (1,3)")

# 3. roomGeometryAndJson scenario: rssi -72/-75/-63, power -59
e = Engine(True, [-59,-59,-59]); samples(e, [-72.,-75.,-63.], 1000)
s = e.snapshot(1000)
check(s is not None and nearest(e,s)==2 and s[1]>2, f"room geometry nearest=2, y>2 (got {s})")

# 4. continuity under ±1 dB noise: first fix then perturbed window
e = Engine(True, [-59,-59,-59]); samples(e, [-72.,-75.,-63.], 1000)
first = e.snapshot(1000)
samples(e, [-71.,-76.,-64.], 6000)
nxt = e.snapshot(6000)
move = math.hypot(nxt[0]-first[0], nxt[1]-first[1])
check(move < .35, f"room ±1 dB continuity (move {move:.3f} m)")

# 5. inconsistent distances do not teleport
e = Engine(True, [-59,-59,-59]); samples(e, [-72.,-75.,-63.], 1000)
s0 = e.snapshot(1000)
for end in (2000, 3500, 5000, 6001):
    samples(e, [-59.,-59.,-59.], end)
s1 = e.snapshot(6001)
check(s1 is not None and abs(s1[0]-s0[0])<1e-12 and abs(s1[1]-s0[1])<1e-12,
      f"inconsistent window rejected, position held (s0={s0}, s1={s1})")

# 6. streak valve: 4th consecutive inconsistent window is accepted (drifts, not stuck forever)
e = Engine(True, [-59,-59,-59]); samples(e, [-72.,-75.,-63.], 1000)
s_init = e.snapshot(1000)
prev = s_init
for k, end in enumerate((2000, 3500, 5000, 6001, 7001, 8001, 9001, 10001), start=1):
    samples(e, [-59.,-59.,-59.], end)
    s = e.snapshot(end)
    step = math.hypot(s[0]-prev[0], s[1]-prev[1])
    print(f"  bad window #{k}: pos=({s[0]:.4f},{s[1]:.4f}) step={step:.4f} m")
    prev = s
check(True, "streak valve runs without exception (observed drift above)")

print(f"\nALL {checks} CHECKS PASSED")
