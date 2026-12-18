"""Isolated HTTP/SQLite/Cloud tests; optionally exercises the real WinHTTP C worker.
No production database or external Supabase project is used.
"""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import time
import unittest
import urllib.error
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from server import create_server, utc_now_iso


def node(i, event=None, **extra):
    return dict(node_id=i, device_name=f"I26_0{i}", sensor_type=("lux", "temperature", "soil")[i-1],
                client_event_id=event or f"event_{i}", recorded_at="2026-12-13T06:00:00Z", seq=42,
                sensor_ok=True, value=(13, 32.35, 2400)[i-1], aux=(None, 36.06, 1934)[i-1],
                soil_do=1 if i == 3 else None, sample_period_ms=1000, adv_period_ms=200) | extra


def frame(body):
    crc = 0xFFFF
    for c in body.encode():
        crc ^= c << 8
        for _ in range(8):
            crc = ((crc << 1) ^ (0x1021 if crc & 0x8000 else 0)) & 0xFFFF
    return f"${body}*{crc:04X}\r\n"


class BackendTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.cfg = dict(host="127.0.0.1", port=0, api_key="test-local-key",
                        db_path=str(Path(self.temp.name)/"test.db"), supabase={"enabled": False})
        self.http, self.db, self.worker = create_server(self.cfg)
        self.thread = threading.Thread(target=self.http.serve_forever, daemon=True)
        self.thread.start()
        self.url = f"http://127.0.0.1:{self.http.server_port}"

    def tearDown(self):
        self.worker.stop_event.set()
        if self.worker.is_alive():
            self.worker.join(10)
        self.http.shutdown()
        self.http.server_close()
        self.thread.join(2)
        self.temp.cleanup()

    def request(self, path, body=None, auth=True):
        headers = {"Content-Type": "application/json"}
        if auth:
            headers["X-API-Key"] = "test-local-key"
        req = urllib.request.Request(self.url+path, data=None if body is None else json.dumps(body).encode(), headers=headers)
        try:
            with urllib.request.urlopen(req, timeout=3) as res:
                return res.status, json.load(res)
        except urllib.error.HTTPError as err:
            with err:
                return err.code, json.load(err)

    def test_auth_validation_atomic_dedup_and_faults(self):
        path = "/api/v1/cau2/readings"
        self.assertEqual(self.request(path,node(1),auth=False)[0],401)
        status, body = self.request(path,{"readings":[node(1),node(3,value=4096)]})
        self.assertEqual(status,400)
        self.assertEqual(self.db.node_health()["total_node_readings"],0)
        for bad in [node(3,value=float("nan")),node(3,soil_do=True),node(2,sensor_ok=1),
                    node(1,recorded_at="2026-12-13T06:00:00"),node(2,seq=4294967296),node(2,sensor_type="soil")]:
            self.assertEqual(self.request(path,bad)[0],400)
        self.assertEqual(self.request(path,{"readings":[node(1),node(2),node(3)]})[1]["inserted"],3)
        self.assertEqual(self.request(path,node(3))[1]["deduplicated"],1)
        self.assertEqual(self.request(path,node(2,"fault",sensor_ok=False,value=9999,error_code=1))[0],201)
        self.assertEqual(self.request(path,node(2,"long-running",seq=4294967295))[0],201)
        fault = next(r for r in self.db.query_node_readings() if r["client_event_id"]=="fault")
        self.assertIsNone(fault["value"])
        self.assertIs(fault["sensor_ok"],False)
        self.assertEqual(self.request(path+"?node_id=3")[1]["count"],1)
        self.assertEqual(self.request(path+"?node_id=4")[0],400)
        self.assertEqual(self.request("/api/v1/health")[1]["total_node_readings"],5)
        self.assertEqual(self.db.get_health()["total_readings"],0,"Never store soil in legacy temperature columns")

    def run_c_worker(self, queue, data, timeout_ms=8000):
        exe = Path(__file__).resolve().parents[1]/"pc_app_c"/"test_pc_pipeline.exe"
        if os.name != "nt" or not exe.exists():
            self.skipTest("Build pc_app_c/test_pc_pipeline.exe to test the native WinHTTP queue")
        return subprocess.run([str(exe),self.url,str(queue),str(timeout_ms)], input=data,
                              text=True,capture_output=True,timeout=20)

    def test_actual_c_parser_queue_http_sqlite_pipeline_and_replay(self):
        queue = Path(self.temp.name)/"native-queue.jsonl"
        bodies = [
            "DATA,seq=42,lux=385,lux_raw=392,s1_ok=1,s1_st=0,temp=3425,amb=2812,s2_aux=2812,s2_ok=1,s2_mode=2,s2_err=0,period=1000,adv=200,filt=1,mask=3",
            "NODE,id=1,type=1,seq=12,value=13,aux=0,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=1",
            "NODE,id=2,type=2,seq=351,value=3235,aux=3606,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=2",
            "NODE,id=3,type=3,seq=4294967295,value=2400,aux=1934,ok=1,err=0,do=1,soil_pct=8239,period=1000,adv=200,filt=1,mask=2",
            "NODE,id=2,type=2,seq=352,value=-1525,aux=65036,ok=1,err=0,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=2",
            "NODE,id=2,type=2,seq=353,value=0,aux=0,ok=0,err=1,do=0,soil_pct=-1,period=1000,adv=200,filt=1,mask=2",
        ]
        result=self.run_c_worker(queue,"".join(map(frame,bodies)))
        self.assertEqual(result.returncode,0,result.stdout+result.stderr)
        self.assertEqual(queue.read_text(),"")
        self.assertEqual(self.db.get_health()["total_readings"],1)
        rows=self.db.query_node_readings()
        self.assertEqual(len(rows),5)
        temp=next(r for r in rows if r["seq"]==351)
        self.assertEqual((temp["value"],temp["aux"]),(32.35,36.06))
        neg=next(r for r in rows if r["seq"]==352)
        self.assertEqual((neg["value"],neg["aux"]),(-15.25,-5))
        self.assertIsNone(next(r for r in rows if r["seq"]==353)["value"])
        # Replay the exact acknowledged queue lines: same timestamps/event IDs, no duplicates.
        for row in rows:
            row.pop("id");row.pop("cloud_synced")
        queue.write_text("".join(json.dumps(r)+"\n" for r in rows))
        self.assertEqual(self.run_c_worker(queue,"").returncode,0)
        self.assertEqual(len(self.db.query_node_readings()),5)

    def test_native_worker_keeps_queue_on_http_404_or_rejected_rows(self):
        original=self.url
        self.url += "/not-supported"
        queue=Path(self.temp.name)/"offline.jsonl"
        packet=frame("NODE,id=3,type=3,seq=5,value=2400,aux=1934,ok=1,err=0,do=1,soil_pct=-1,period=1000,adv=200,filt=1,mask=2")
        result=self.run_c_worker(queue,packet,timeout_ms=300)
        self.assertEqual(result.returncode,2)
        saved=json.loads(queue.read_text().strip())
        self.assertEqual(saved["node_id"],3)
        self.url=original
        self.assertEqual(self.run_c_worker(queue,"").returncode,0)
        self.assertEqual(self.db.query_node_readings()[0]["recorded_at"],saved["recorded_at"])
        queue.write_text(json.dumps(saved|{"client_event_id":"bad","value":4096})+"\n")
        self.assertEqual(self.run_c_worker(queue,"",timeout_ms=300).returncode,2)
        self.assertEqual(json.loads(queue.read_text())["value"],4096)

    def test_cloud_uses_separate_tables_boolean_units_and_write_key(self):
        calls=[]
        deny_nodes=[True]
        class Cloud(BaseHTTPRequestHandler):
            def log_message(self,*args): pass
            def do_POST(handler):
                body=json.loads(handler.rfile.read(int(handler.headers["Content-Length"])))
                is_node="cau2_node_readings" in handler.path
                calls.append((handler.path,dict(handler.headers),body))
                code=403 if is_node and deny_nodes[0] else 201
                handler.send_response(code);handler.end_headers()
                handler.wfile.write(b"permission denied" if code==403 else b"")
        cloud=ThreadingHTTPServer(("127.0.0.1",0),Cloud)
        ct=threading.Thread(target=cloud.serve_forever,daemon=True);ct.start()
        try:
            self.db.insert_node_readings([node(1),node(2),node(3),node(2,"fault",sensor_ok=False)])
            self.db.insert_readings([dict(device_id="legacy",client_event_id="old_01",recorded_at=utc_now_iso())])
            self.worker.supa={"enabled":True,"url":f"http://127.0.0.1:{cloud.server_port}","anon_key":"test-read-key","write_key":"sb_secret_test_only","sync_interval_sec":2}
            self.worker.start()
            deadline=time.monotonic()+5
            while time.monotonic()<deadline and "write_key_required" not in self.worker.last_node_cloud_status:
                time.sleep(.03)
            self.assertIn("write_key_required",self.worker.last_node_cloud_status)
            self.assertEqual(self.db.get_health()["cloud_pending_rows"],0,"Node 403 does not block legacy sync")
            self.assertEqual(self.db.node_health()["cloud_node_pending_rows"],4)
            path,headers,body=next(c for c in calls if "cau2_node_readings" in c[0])
            self.assertIn("node_id,client_event_id",path)
            self.assertEqual(headers.get("Apikey"),"sb_secret_test_only")
            self.assertNotIn("Authorization",headers)
            self.assertIs(type(body[0]["sensor_ok"]),bool)
            self.assertEqual(body[1]["value"],32.35)
            self.assertIsNone(body[3]["value"])
            self.assertNotIn("error_code",body[0])
            deny_nodes[0]=False
            deadline=time.monotonic()+7
            while time.monotonic()<deadline and self.db.node_health()["cloud_node_pending_rows"]:
                time.sleep(.05)
            self.assertEqual(self.db.node_health()["cloud_node_pending_rows"],0)
            self.assertEqual(self.worker.last_node_cloud_status,"online_synced")
        finally:
            self.worker.stop_event.set();self.worker.join(7)
            cloud.shutdown();cloud.server_close();ct.join(2)


if __name__=="__main__":
    unittest.main(verbosity=2)
