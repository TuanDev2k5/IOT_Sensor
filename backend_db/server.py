import csv
import io
import json
import os
import sqlite3
import statistics
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from contextlib import contextmanager
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from cau2_store import Cau2StoreMixin, init_cau2_schema

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_CONFIG_PATH = os.path.join(BASE_DIR, "backend_config.json")
STATIC_DIR = os.path.join(BASE_DIR, "static")


def utc_now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.%f")[:-3] + "Z"


def load_config(config_path: str = DEFAULT_CONFIG_PATH) -> dict:
    with open(config_path, "r", encoding="utf-8") as f:
        cfg = json.load(f)
    # Optional backend-only secret, kept outside tracked configuration/source.
    key_path = os.path.join(os.path.dirname(os.path.abspath(config_path)), "cloud_write_key.local.txt")
    if os.path.isfile(key_path):
        with open(key_path, "r", encoding="utf-8-sig") as key_file:
            cfg.setdefault("supabase", {})["write_key"] = key_file.read().strip()
    if not os.path.isabs(cfg["db_path"]):
        cfg["db_path"] = os.path.join(BASE_DIR, cfg["db_path"])
    return cfg


class DatabaseManager(Cau2StoreMixin):
    def __init__(self, db_path: str):
        self.db_path = db_path
        self.lock = threading.Lock()
        self.duplicate_events_seen = 0
        self._init_schema()

    @contextmanager
    def _connect(self):
        conn = sqlite3.connect(self.db_path, check_same_thread=False)
        conn.row_factory = sqlite3.Row
        conn.execute("PRAGMA journal_mode=WAL;")
        conn.execute("PRAGMA foreign_keys=ON;")
        try:
            with conn:
                yield conn
        finally:
            conn.close()

    def _init_schema(self):
        with self.lock, self._connect() as conn:
            conn.executescript(
                """
                CREATE TABLE IF NOT EXISTS devices (
                    device_id TEXT PRIMARY KEY,
                    name TEXT NOT NULL,
                    sensor1_type TEXT NOT NULL DEFAULT 'BH1750_I2C',
                    sensor2_type TEXT NOT NULL DEFAULT 'MAX31855_SPI',
                    last_seen_at TEXT NOT NULL
                );

                CREATE TABLE IF NOT EXISTS sensor_readings (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    device_id TEXT NOT NULL,
                    client_event_id TEXT NOT NULL,
                    recorded_at TEXT NOT NULL,
                    seq INTEGER NOT NULL,
                    lux INTEGER NOT NULL,
                    lux_raw INTEGER NOT NULL,
                    s1_ok INTEGER NOT NULL,
                    s1_status INTEGER NOT NULL,
                    temp_c REAL NOT NULL,
                    amb_temp_c REAL NOT NULL DEFAULT 0,
                    s2_aux INTEGER NOT NULL,
                    s2_ok INTEGER NOT NULL,
                    s2_mode INTEGER NOT NULL,
                    s2_err INTEGER NOT NULL DEFAULT 0,
                    sample_period_ms INTEGER NOT NULL,
                    adv_period_ms INTEGER NOT NULL,
                    filter_mode INTEGER NOT NULL,
                    sensor_mask INTEGER NOT NULL,
                    is_anomaly INTEGER NOT NULL DEFAULT 0,
                    anomaly_reason TEXT NOT NULL DEFAULT '',
                    cloud_synced INTEGER NOT NULL DEFAULT 0,
                    UNIQUE(device_id, client_event_id),
                    FOREIGN KEY(device_id) REFERENCES devices(device_id)
                );

                CREATE INDEX IF NOT EXISTS idx_readings_time
                    ON sensor_readings(recorded_at DESC);
                CREATE INDEX IF NOT EXISTS idx_readings_cloud
                    ON sensor_readings(cloud_synced, id);

                CREATE TABLE IF NOT EXISTS config_history (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    device_id TEXT NOT NULL,
                    changed_at TEXT NOT NULL,
                    sample_period_ms INTEGER NOT NULL,
                    adv_period_ms INTEGER NOT NULL,
                    filter_mode INTEGER NOT NULL,
                    sensor_mask INTEGER NOT NULL,
                    ack_ok INTEGER NOT NULL DEFAULT 1,
                    FOREIGN KEY(device_id) REFERENCES devices(device_id)
                );

                CREATE TABLE IF NOT EXISTS sync_audit_log (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    event_time TEXT NOT NULL,
                    source TEXT NOT NULL,
                    status TEXT NOT NULL,
                    detail TEXT NOT NULL
                );
                """
            )
            init_cau2_schema(conn)
            existing_cols = {
                row["name"]
                for row in conn.execute("PRAGMA table_info(sensor_readings);").fetchall()
            }
            for col_name, col_def in (
                ("lux", "INTEGER NOT NULL DEFAULT 0"),
                ("lux_raw", "INTEGER NOT NULL DEFAULT 0"),
                ("amb_temp_c", "REAL NOT NULL DEFAULT 0"),
                ("s2_err", "INTEGER NOT NULL DEFAULT 0"),
            ):
                if col_name not in existing_cols:
                    conn.execute(f"ALTER TABLE sensor_readings ADD COLUMN {col_name} {col_def};")

    @staticmethod
    def validate_and_tag_reading(item: dict) -> tuple[bool, dict, str]:
        required = ["device_id", "client_event_id", "recorded_at"]
        for key in required:
            if key not in item or str(item[key]).strip() == "":
                return False, {}, f"missing_{key}"

        try:
            device_id = str(item["device_id"])[:64]
            device_name = str(item.get("device_name", "IoT26_LUXT"))[:64]
            client_event_id = str(item["client_event_id"])[:128]
            recorded_at = str(item["recorded_at"])[:40]
            seq = int(item.get("seq", 0))
            lux = int(item.get("lux", item.get("dist_mm", 0)))
            lux_raw = int(item.get("lux_raw", item.get("dist_raw_mm", lux)))
            s1_ok = int(item.get("s1_ok", 0))
            s1_status = int(item.get("s1_status", 0))
            temp_c = float(item.get("temp_c", 0.0))
            s2_aux = int(item.get("s2_aux", 0))
            s2_ok = int(item.get("s2_ok", 0))
            s2_mode = int(item.get("s2_mode", 2))
            s2_err = int(item.get("s2_err", 0))
            default_amb = (s2_aux / 100.0) if s2_mode == 2 else 0.0
            amb_temp_c = float(item.get("amb_temp_c", default_amb))
            sample_period_ms = int(item.get("sample_period_ms", 1000))
            adv_period_ms = int(item.get("adv_period_ms", 200))
            filter_mode = int(item.get("filter_mode", 0))
            sensor_mask = int(item.get("sensor_mask", 3))
        except (TypeError, ValueError):
            return False, {}, "invalid_numeric_field"

        reasons = []
        if sensor_mask & 1:
            if s1_status == 2 or lux >= 54612:
                reasons.append("s1_saturated")
            elif s1_ok == 0:
                reasons.append("s1_bh1750_err")

        if sensor_mask & 2:
            err_map = {
                1: "s2_open_thermocouple",
                2: "s2_short_gnd",
                3: "s2_short_vcc",
                4: "s2_spi_no_resp",
                5: "s2_frame_err",
                7: "s2_timeout",
                8: "s2_checksum_err",
            }
            if s2_err in err_map:
                reasons.append(err_map[s2_err])
            elif s2_ok == 0:
                reasons.append("s2_sensor_err")
            elif s2_mode in (2, 3) and (temp_c < -200.0 or temp_c > 1350.0):
                reasons.append("s2_temp_oor")
            elif s2_mode not in (2, 3) and (temp_c < -40.0 or temp_c > 125.0):
                reasons.append("s2_invalid_temp")

        if s2_mode == 1 and s2_aux > 10000:
            reasons.append("s2_invalid_rh")

        clean = {
            "device_id": device_id,
            "device_name": device_name,
            "client_event_id": client_event_id,
            "recorded_at": recorded_at,
            "seq": seq,
            "lux": lux,
            "lux_raw": lux_raw,
            "s1_ok": s1_ok,
            "s1_status": s1_status,
            "temp_c": round(temp_c, 2),
            "amb_temp_c": round(amb_temp_c, 2),
            "s2_aux": s2_aux,
            "s2_ok": s2_ok,
            "s2_mode": s2_mode,
            "s2_err": s2_err,
            "sample_period_ms": sample_period_ms,
            "adv_period_ms": adv_period_ms,
            "filter_mode": filter_mode,
            "sensor_mask": sensor_mask,
            "is_anomaly": 1 if reasons else 0,
            "anomaly_reason": ",".join(reasons),
        }
        return True, clean, ""

    def insert_readings(self, items: list[dict]) -> dict:
        inserted = 0
        deduplicated = 0
        rejected = 0
        errors = []
        s2_type_map = {
            0: "EFR32_IADC_EMU",
            1: "DHT22_1WIRE",
            2: "MAX31855_SPI",
            3: "MAX6675_SPI",
        }

        with self.lock, self._connect() as conn:
            for item in items:
                ok, clean, err = self.validate_and_tag_reading(item)
                if not ok:
                    rejected += 1
                    errors.append(err)
                    continue

                s2_type = s2_type_map.get(clean["s2_mode"], "MAX31855_SPI")
                conn.execute(
                    """
                    INSERT INTO devices (device_id, name, sensor1_type, sensor2_type, last_seen_at)
                    VALUES (?, ?, 'BH1750_I2C', ?, ?)
                    ON CONFLICT(device_id) DO UPDATE SET
                        name = excluded.name,
                        sensor1_type = excluded.sensor1_type,
                        sensor2_type = excluded.sensor2_type,
                        last_seen_at = excluded.last_seen_at
                    """,
                    (clean["device_id"], clean["device_name"], s2_type, clean["recorded_at"]),
                )

                cur = conn.execute(
                    """
                    INSERT OR IGNORE INTO sensor_readings (
                        device_id, client_event_id, recorded_at, seq,
                        lux, lux_raw, s1_ok, s1_status,
                        temp_c, amb_temp_c, s2_aux, s2_ok, s2_mode, s2_err,
                        sample_period_ms, adv_period_ms, filter_mode, sensor_mask,
                        is_anomaly, anomaly_reason, cloud_synced
                    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 0)
                    """,
                    (
                        clean["device_id"],
                        clean["client_event_id"],
                        clean["recorded_at"],
                        clean["seq"],
                        clean["lux"],
                        clean["lux_raw"],
                        clean["s1_ok"],
                        clean["s1_status"],
                        clean["temp_c"],
                        clean["amb_temp_c"],
                        clean["s2_aux"],
                        clean["s2_ok"],
                        clean["s2_mode"],
                        clean["s2_err"],
                        clean["sample_period_ms"],
                        clean["adv_period_ms"],
                        clean["filter_mode"],
                        clean["sensor_mask"],
                        clean["is_anomaly"],
                        clean["anomaly_reason"],
                    ),
                )
                if cur.rowcount > 0:
                    inserted += 1
                else:
                    deduplicated += 1
                    self.duplicate_events_seen += 1

            conn.execute(
                "INSERT INTO sync_audit_log (event_time, source, status, detail) VALUES (?, 'ingest', 'ok', ?)",
                (utc_now_iso(), f"inserted={inserted}, dedup={deduplicated}, rejected={rejected}"),
            )

        return {
            "inserted": inserted,
            "deduplicated": deduplicated,
            "rejected": rejected,
            "errors": errors[:10],
        }

    def query_readings(
        self,
        from_ts: str | None = None,
        to_ts: str | None = None,
        valid_only: bool = False,
        limit: int = 200,
    ) -> list[dict]:
        clauses = []
        params: list = []
        if from_ts:
            clauses.append("recorded_at >= ?")
            params.append(from_ts)
        if to_ts:
            clauses.append("recorded_at <= ?")
            params.append(to_ts)
        if valid_only:
            clauses.append("is_anomaly = 0")

        where_sql = ("WHERE " + " AND ".join(clauses)) if clauses else ""
        limit = max(1, min(int(limit), 2000))
        params.append(limit)

        with self.lock, self._connect() as conn:
            rows = conn.execute(
                f"""
                SELECT id, device_id, client_event_id, recorded_at, seq,
                       lux, lux_raw, s1_ok, s1_status,
                       temp_c, amb_temp_c, s2_aux, s2_ok, s2_mode, s2_err,
                       sample_period_ms, adv_period_ms, filter_mode, sensor_mask,
                       is_anomaly, anomaly_reason, cloud_synced
                FROM sensor_readings
                {where_sql}
                ORDER BY id DESC
                LIMIT ?
                """,
                params,
            ).fetchall()
            return [dict(r) for r in reversed(rows)]

    def insert_config_log(self, item: dict) -> dict:
        device_id = str(item.get("device_id", "EFR32_NODE_01"))[:64]
        changed_at = str(item.get("changed_at", utc_now_iso()))[:40]
        sample_period_ms = int(item.get("sample_period_ms", 1000))
        adv_period_ms = int(item.get("adv_period_ms", 1000))
        filter_mode = int(item.get("filter_mode", 0))
        sensor_mask = int(item.get("sensor_mask", 3))
        ack_ok = int(item.get("ack_ok", 1))

        with self.lock, self._connect() as conn:
            conn.execute(
                """
                INSERT INTO devices (device_id, name, sensor1_type, sensor2_type, last_seen_at)
                VALUES (?, 'IoT26_LUXT', 'BH1750_I2C', 'MAX31855_SPI', ?)
                ON CONFLICT(device_id) DO NOTHING
                """,
                (device_id, changed_at),
            )
            cur = conn.execute(
                """
                INSERT INTO config_history (
                    device_id, changed_at, sample_period_ms, adv_period_ms,
                    filter_mode, sensor_mask, ack_ok
                ) VALUES (?, ?, ?, ?, ?, ?, ?)
                """,
                (device_id, changed_at, sample_period_ms, adv_period_ms, filter_mode, sensor_mask, ack_ok),
            )
            return {"id": cur.lastrowid, "saved": True}

    def query_config_history(self, limit: int = 30) -> list[dict]:
        limit = max(1, min(int(limit), 200))
        with self.lock, self._connect() as conn:
            rows = conn.execute(
                """
                SELECT id, device_id, changed_at, sample_period_ms, adv_period_ms,
                       filter_mode, sensor_mask, ack_ok
                FROM config_history
                ORDER BY id DESC
                LIMIT ?
                """,
                (limit,),
            ).fetchall()
            return [dict(r) for r in rows]

    @staticmethod
    def _linear_slope(values: list[float]) -> float:
        n = len(values)
        if n < 2:
            return 0.0
        mean_x = (n - 1) / 2.0
        mean_y = sum(values) / n
        num = sum((i - mean_x) * (v - mean_y) for i, v in enumerate(values))
        den = sum((i - mean_x) ** 2 for i in range(n))
        return round(num / den, 4) if den > 0 else 0.0

    @staticmethod
    def _summarize_series(values: list[float]) -> dict:
        if not values:
            return {
                "count": 0,
                "min": None,
                "max": None,
                "mean": None,
                "median": None,
                "stdev": None,
                "trend_slope": 0.0,
            }
        return {
            "count": len(values),
            "min": round(min(values), 2),
            "max": round(max(values), 2),
            "mean": round(statistics.mean(values), 2),
            "median": round(statistics.median(values), 2),
            "stdev": round(statistics.pstdev(values), 2) if len(values) > 1 else 0.0,
            "trend_slope": DatabaseManager._linear_slope(values),
        }

    def compute_analytics(self, from_ts: str | None = None, to_ts: str | None = None, limit: int = 500) -> dict:
        rows = self.query_readings(from_ts=from_ts, to_ts=to_ts, valid_only=False, limit=limit)
        total = len(rows)
        anomalies = sum(1 for r in rows if r["is_anomaly"] == 1)
        valid_rows = [r for r in rows if r["is_anomaly"] == 0]

        lux_vals = [float(r["lux"]) for r in rows if r["s1_ok"] == 1]
        lux_raw_vals = [float(r["lux_raw"]) for r in rows if r["s1_ok"] == 1]
        temp_vals = [float(r["temp_c"]) for r in rows if r["s2_ok"] == 1]
        amb_vals = [
            float(r["amb_temp_c"])
            for r in rows
            if r["s2_mode"] == 2 and r["s2_err"] not in (4, 5, 6)
        ]
        aux_vals = [float(r["s2_aux"]) for r in rows if r["s2_ok"] == 1]

        # Duong trung binh truot 5 mau cho do thi phan tich anh sang (lux)
        ma5_lux = []
        for i in range(len(rows)):
            win = [rows[j]["lux"] for j in range(max(0, i - 4), i + 1) if rows[j]["s1_ok"] == 1]
            ma5_lux.append(round(sum(win) / len(win), 1) if win else None)

        # Histogram cuong do anh sang 6 khoang (lux)
        bins = [
            ("0-50lx", 0, 50),
            ("50-200lx", 50, 200),
            ("200-500lx", 200, 500),
            ("500-1500lx", 500, 1500),
            ("1500-5000lx", 1500, 5000),
            (">5000lx", 5000, 999999),
        ]
        histogram = []
        for label, lo, hi in bins:
            cnt = sum(1 for v in lux_vals if lo <= v < hi)
            histogram.append({"bucket": label, "count": cnt})

        # Tinh Jitter chu ky lay mau (ms)
        deltas = []
        for i in range(1, len(rows)):
            try:
                t0 = datetime.fromisoformat(rows[i - 1]["recorded_at"].replace("Z", "+00:00"))
                t1 = datetime.fromisoformat(rows[i]["recorded_at"].replace("Z", "+00:00"))
                dt_ms = (t1 - t0).total_seconds() * 1000.0
                if 50.0 <= dt_ms <= 15000.0:
                    deltas.append(dt_ms)
            except ValueError:
                pass

        return {
            "window_count": total,
            "valid_count": len(valid_rows),
            "anomaly_count": anomalies,
            "valid_rate_pct": round((len(valid_rows) * 100.0 / total), 2) if total else 100.0,
            "duplicate_events_seen": self.duplicate_events_seen,
            "lux": self._summarize_series(lux_vals),
            "lux_raw": self._summarize_series(lux_raw_vals),
            "temperature_c": self._summarize_series(temp_vals),
            "ambient_temp_c": self._summarize_series(amb_vals),
            "s2_aux": self._summarize_series(aux_vals),
            "sampling_jitter_ms": self._summarize_series(deltas),
            "histogram_lux": histogram,
            "ma5_lux_series": ma5_lux[-100:],
            "latest_reading": rows[-1] if rows else None,
        }

    def get_health(self) -> dict:
        with self.lock, self._connect() as conn:
            integrity = conn.execute("PRAGMA integrity_check;").fetchone()[0]
            total_rows = conn.execute("SELECT COUNT(*) FROM sensor_readings;").fetchone()[0]
            unsynced_rows = conn.execute("SELECT COUNT(*) FROM sensor_readings WHERE cloud_synced = 0;").fetchone()[0]
            cfg_rows = conn.execute("SELECT COUNT(*) FROM config_history;").fetchone()[0]
            devices = [dict(r) for r in conn.execute("SELECT * FROM devices;").fetchall()]

        return {
            "status": "ok" if integrity == "ok" else "degraded",
            "sqlite_integrity": integrity,
            "total_readings": total_rows,
            "cloud_pending_rows": unsynced_rows,
            "config_changes": cfg_rows,
            "devices": devices,
            "server_time_utc": utc_now_iso(),
        }

    def fetch_unsynced_for_cloud(self, batch_size: int = 25) -> list[dict]:
        with self.lock, self._connect() as conn:
            rows = conn.execute(
                """
                SELECT id, device_id, client_event_id, recorded_at, seq,
                       lux, lux_raw, s1_ok, s1_status,
                       temp_c, amb_temp_c, s2_aux, s2_ok, s2_mode, s2_err,
                       sample_period_ms, adv_period_ms, filter_mode, sensor_mask,
                       is_anomaly, anomaly_reason
                FROM sensor_readings
                WHERE cloud_synced = 0
                ORDER BY id ASC
                LIMIT ?
                """,
                (batch_size,),
            ).fetchall()
            return [dict(r) for r in rows]

    def mark_cloud_synced(self, ids: list[int]):
        if not ids:
            return
        placeholders = ",".join("?" for _ in ids)
        with self.lock, self._connect() as conn:
            conn.execute(f"UPDATE sensor_readings SET cloud_synced = 1 WHERE id IN ({placeholders})", ids)
            conn.execute(
                "INSERT INTO sync_audit_log (event_time, source, status, detail) VALUES (?, 'supabase', 'ok', ?)",
                (utc_now_iso(), f"synced_rows={len(ids)}"),
            )


class CloudSyncWorker(threading.Thread):
    def __init__(self, db: DatabaseManager, cfg: dict):
        super().__init__(daemon=True)
        self.db = db
        self.supa = cfg.get("supabase", {})
        self.stop_event = threading.Event()
        self.last_cloud_status = "disabled"
        self.last_node_cloud_status = "disabled"

    def _post_batch(self, table, conflict, key, rows, mark, node=False):
        url = self.supa.get("url", "").rstrip("/")
        endpoint = f"{url}/rest/v1/{table}?on_conflict={conflict}"
        headers = {"apikey": key, "Content-Type": "application/json",
                   "Prefer": "resolution=ignore-duplicates,return=minimal"}
        # Modern sb_secret/sb_publishable keys are not JWT bearer tokens.
        if not key.startswith("sb_"):
            headers["Authorization"] = f"Bearer {key}"
        payload = [{k: v for k, v in row.items() if k != "id"} for row in rows]
        req = urllib.request.Request(endpoint, data=json.dumps(payload, allow_nan=False).encode("utf-8"),
                                     method="POST", headers=headers)
        try:
            with urllib.request.urlopen(req, timeout=5) as resp:
                if not 200 <= resp.status < 300:
                    return False, f"http_{resp.status}"
                mark([row["id"] for row in rows])
                return True, "online_synced"
        except urllib.error.HTTPError as exc:
            detail = exc.read(180).decode("utf-8", errors="replace").strip()
            exc.close()
            if node and exc.code in (401, 403):
                return False, f"write_key_required_http_{exc.code}: set supabase.write_key or IOT_SUPABASE_WRITE_KEY"
            if node and exc.code == 404:
                return False, "schema_missing: run backend_db/supabase_cau2_schema.sql"
            # Keys stay server-side; no request headers appear in health/logs.
            return False, f"http_{exc.code} ({detail or exc.reason})"
        except (urllib.error.URLError, TimeoutError, OSError) as exc:
            return False, f"network_retry ({type(exc).__name__})"

    def run(self):
        if not self.supa.get("enabled", False):
            return
        read_key = self.supa.get("anon_key", "")
        node_key = os.environ.get("IOT_SUPABASE_WRITE_KEY") or self.supa.get("write_key") or read_key
        interval = max(2, int(self.supa.get("sync_interval_sec", 5)))
        if not self.supa.get("url") or not read_key:
            self.last_cloud_status = "missing_credentials"
            self.last_node_cloud_status = "missing_credentials"
            return
        targets = [
            ("legacy", self.supa.get("table", "sensor_readings"), "device_id,client_event_id", read_key,
             self.db.fetch_unsynced_for_cloud, self.db.mark_cloud_synced, "last_cloud_status"),
            ("nodes", "cau2_node_readings", "node_id,client_event_id", node_key,
             self.db.fetch_unsynced_nodes, self.db.mark_nodes_synced, "last_node_cloud_status"),
        ]
        due = {"legacy": 0.0, "nodes": 0.0}
        failures = {"legacy": 0, "nodes": 0}
        # Each table has its own retry schedule; a missing Cau 2 key cannot stop Cau 1.
        while not self.stop_event.is_set():
            for name, table, conflict, key, fetch, mark, status_attr in targets:
                if self.stop_event.is_set() or time.monotonic() < due[name]:
                    continue
                rows = fetch(100)
                delay = interval
                if rows:
                    ok, status = self._post_batch(table, conflict, key, rows, mark, node=name == "nodes")
                    setattr(self, status_attr, status)
                    failures[name] = 0 if ok else failures[name] + 1
                    delay = (0.3 if len(rows) == 100 else interval) if ok else min(60, interval * 2 ** min(failures[name], 4))
                elif getattr(self, status_attr) == "disabled":
                    setattr(self, status_attr, "idle_no_pending_rows")
                due[name] = time.monotonic() + delay
            wait_sec = max(0.05, min(due.values()) - time.monotonic())
            self.stop_event.wait(min(wait_sec, interval))


def make_handler(db: DatabaseManager, cfg: dict, cloud_worker: CloudSyncWorker):
    api_key = cfg["api_key"]

    class IoTRequestHandler(BaseHTTPRequestHandler):
        def log_message(self, format, *args):
            return

        def _send_json(self, code: int, obj: dict):
            raw = json.dumps(obj, ensure_ascii=False).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Access-Control-Allow-Headers", "Content-Type, X-API-Key, Authorization")
            self.end_headers()
            self.wfile.write(raw)

        def _check_auth(self) -> bool:
            hdr_key = self.headers.get("X-API-Key", "")
            auth = self.headers.get("Authorization", "")
            if hdr_key == api_key:
                return True
            if auth.startswith("Bearer ") and auth[7:].strip() == api_key:
                return True
            return False

        def _read_json_body(self) -> dict | list | None:
            try:
                length = int(self.headers.get("Content-Length", "0"))
            except ValueError:
                return None
            if length <= 0 or length > 2_000_000:
                return None
            raw = self.rfile.read(length)
            try:
                return json.loads(raw.decode("utf-8"))
            except (json.JSONDecodeError, UnicodeDecodeError):
                return None

        def do_OPTIONS(self):
            self.send_response(204)
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
            self.send_header("Access-Control-Allow-Headers", "Content-Type, X-API-Key, Authorization")
            self.end_headers()

        def do_GET(self):
            parsed = urllib.parse.urlparse(self.path)
            qs = urllib.parse.parse_qs(parsed.query)

            if parsed.path == "/" or parsed.path == "/index.html":
                index_path = os.path.join(STATIC_DIR, "index.html")
                if not os.path.exists(index_path):
                    self._send_json(404, {"error": "dashboard_not_found"})
                    return
                with open(index_path, "rb") as f:
                    body = f.read()
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                return

            if parsed.path == "/api/v1/health":
                health = db.get_health()
                health.update(db.node_health())
                health["cloud_sync_mode"] = "supabase" if cfg.get("supabase", {}).get("enabled") else "local_sqlite_ready_for_cloud"
                health["cloud_worker_status"] = cloud_worker.last_cloud_status
                health["cloud_node_worker_status"] = cloud_worker.last_node_cloud_status
                self._send_json(200, health)
                return

            if parsed.path == "/api/v1/cau2/readings":
                try:
                    node_id = int(qs["node_id"][0]) if "node_id" in qs else None
                    limit = int(qs.get("limit", ["100"])[0])
                    if node_id is not None and node_id not in (1, 2, 3):
                        raise ValueError()
                except (ValueError, TypeError):
                    self._send_json(400, {"error": "invalid_node_id_or_limit"})
                    return
                rows = db.query_node_readings(node_id, limit)
                self._send_json(200, {"count": len(rows), "readings": rows})
                return

            if parsed.path == "/api/v1/readings":
                from_ts = qs.get("from", [None])[0]
                to_ts = qs.get("to", [None])[0]
                valid_only = qs.get("valid_only", ["0"])[0] in ("1", "true", "yes")
                limit = int(qs.get("limit", ["200"])[0])
                fmt = qs.get("format", ["json"])[0]

                rows = db.query_readings(from_ts=from_ts, to_ts=to_ts, valid_only=valid_only, limit=limit)
                if fmt == "csv":
                    out = io.StringIO()
                    if rows:
                        writer = csv.DictWriter(out, fieldnames=list(rows[0].keys()))
                        writer.writeheader()
                        writer.writerows(rows)
                    raw = out.getvalue().encode("utf-8")
                    self.send_response(200)
                    self.send_header("Content-Type", "text/csv; charset=utf-8")
                    self.send_header("Content-Disposition", "attachment; filename=iot_doan2026_readings.csv")
                    self.send_header("Content-Length", str(len(raw)))
                    self.end_headers()
                    self.wfile.write(raw)
                    return

                self._send_json(200, {"count": len(rows), "readings": rows})
                return

            if parsed.path == "/api/v1/analytics":
                from_ts = qs.get("from", [None])[0]
                to_ts = qs.get("to", [None])[0]
                limit = int(qs.get("limit", ["500"])[0])
                analytics = db.compute_analytics(from_ts=from_ts, to_ts=to_ts, limit=limit)
                self._send_json(200, analytics)
                return

            if parsed.path == "/api/v1/config-log":
                limit = int(qs.get("limit", ["30"])[0])
                self._send_json(200, {"history": db.query_config_history(limit)})
                return

            self._send_json(404, {"error": "not_found"})

        def do_POST(self):
            parsed = urllib.parse.urlparse(self.path)
            if not self._check_auth():
                self._send_json(401, {"error": "unauthorized_invalid_api_key"})
                return

            body = self._read_json_body()
            if body is None:
                self._send_json(400, {"error": "invalid_json_body"})
                return

            if parsed.path == "/api/v1/cau2/readings":
                if isinstance(body, dict) and isinstance(body.get("readings"), list):
                    items = body["readings"]
                elif isinstance(body, dict):
                    items = [body]
                else:
                    self._send_json(400, {"error": "expected_object_or_readings_list"})
                    return
                if not items or len(items) > 100:
                    self._send_json(400, {"error": "batch_size_must_be_1_to_100"})
                    return
                res = db.insert_node_readings(items)
                self._send_json(400 if res["rejected"] else 201, res)
                return

            if parsed.path == "/api/v1/readings":
                if isinstance(body, dict) and "readings" in body and isinstance(body["readings"], list):
                    items = body["readings"]
                elif isinstance(body, dict):
                    items = [body]
                else:
                    self._send_json(400, {"error": "expected_object_or_readings_list"})
                    return

                res = db.insert_readings(items)
                self._send_json(201, res)
                return

            if parsed.path == "/api/v1/config-log":
                if not isinstance(body, dict):
                    self._send_json(400, {"error": "expected_object"})
                    return
                res = db.insert_config_log(body)
                self._send_json(201, res)
                return

            self._send_json(404, {"error": "not_found"})

    return IoTRequestHandler


def create_server(cfg: dict) -> tuple[ThreadingHTTPServer, DatabaseManager, CloudSyncWorker]:
    db = DatabaseManager(cfg["db_path"])
    cloud_worker = CloudSyncWorker(db, cfg)
    handler = make_handler(db, cfg, cloud_worker)
    httpd = ThreadingHTTPServer((cfg["host"], int(cfg["port"])), handler)
    return httpd, db, cloud_worker


def main():
    cfg = load_config()
    httpd, _, cloud_worker = create_server(cfg)
    cloud_worker.start()
    print(f"[IoT Backend] Running at http://127.0.0.1:{cfg['port']}")
    print(f"[IoT Backend] SQLite DB: {cfg['db_path']}")
    print(f"[IoT Backend] Supabase Cloud Sync: {'ENABLED' if cfg.get('supabase', {}).get('enabled') else 'STANDBY (Local SQLite + API)'}")
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        cloud_worker.stop_event.set()
        cloud_worker.join(timeout=7)
        httpd.server_close()


if __name__ == "__main__":
    main()
