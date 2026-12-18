"""Read-only observation of the latest phone frames. No credentials in output."""
import argparse
import datetime as dt
import json
import math
from pathlib import Path
import time
from urllib.parse import urlencode
from urllib.request import Request, urlopen

parser = argparse.ArgumentParser()
parser.add_argument("--seconds", type=int, default=30)
parser.add_argument("--scanner", default="")
args = parser.parse_args()
db = Path(__file__).resolve().parents[1] / "backend_db"
cloud = json.loads((db / "backend_config.json").read_text(encoding="utf-8-sig"))["supabase"]
base = cloud["url"].strip().rstrip("/")
key = cloud["anon_key"].strip()
if not base.startswith("https://") or not key:
    raise SystemExit("Set supabase.url and supabase.anon_key in backend_db/backend_config.json")
headers = {"apikey": key}
if not key.startswith("sb_"):
    headers["Authorization"] = "Bearer " + key
query = dict(select="id,model_id,scanner_id,recorded_at,window_ms,samples_1,samples_2,samples_3,rssi_1_dbm,rssi_2_dbm,rssi_3_dbm,position_available,x_m,y_m",
             source="eq.android", order="recorded_at.desc,id.desc", limit=6)
if args.scanner:
    query["scanner_id"] = "eq." + args.scanner
url = base + "/rest/v1/cau2_rssi_frames?" + urlencode(query)
seen = set()
deadline = time.monotonic() + args.seconds
while True:
    try:
        with urlopen(Request(url, headers=headers), timeout=7) as response:
            rows = json.load(response)
        for row in reversed(rows):
            if row["id"] in seen:
                continue
            seen.add(row["id"])
            stamp = dt.datetime.fromisoformat(row["recorded_at"].replace("Z", "+00:00"))
            age = time.time() - stamp.timestamp()
            counts = [row[f"samples_{i}"] for i in range(1, 4)]
            radio = [row[f"rssi_{i}_dbm"] for i in range(1, 4)]
            state = "NO FIX"
            if not -10 <= age <= 15:
                state = "STALE"
            elif row["position_available"]:
                x, y = row["x_m"], row["y_m"]
                anchors = [(0,0),(4,0),(0,4)] if row["model_id"]=="room_4x4_v1" else [(0,0),(3,0),(0,1)]
                distance, kit = min((math.hypot(x-a,y-b), i) for i,(a,b) in enumerate(anchors,1))
                state = f"xy=({x:.2f},{y:.2f}) kit={kit} range={distance:.2f}m"
            print(stamp.astimezone().isoformat(timespec="seconds"), row["scanner_id"][-5:],
                  row["window_ms"], counts, radio, state, flush=True)
    except OSError as exc:
        print("Connection error", type(exc).__name__, getattr(exc,"code",""), flush=True)
    if time.monotonic()+5 > deadline:
        break
    time.sleep(5)
