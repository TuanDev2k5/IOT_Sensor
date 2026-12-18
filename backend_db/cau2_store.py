"""Cau 2 sensor storage, separate from Cau 1 and phone BLE RSSI."""
import math
from datetime import datetime, timezone

CLOUD_NODE_FIELDS = (
    "node_id", "device_name", "sensor_type", "client_event_id", "recorded_at", "seq",
    "sensor_ok", "value", "aux", "soil_do", "sample_period_ms", "adv_period_ms",
)
LOCAL_NODE_FIELDS = CLOUD_NODE_FIELDS + ("error_code",)


def init_cau2_schema(conn):
    conn.executescript("""
        CREATE TABLE IF NOT EXISTS cau2_node_readings (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            node_id INTEGER NOT NULL CHECK(node_id BETWEEN 1 AND 3),
            device_name TEXT NOT NULL, sensor_type TEXT NOT NULL,
            client_event_id TEXT NOT NULL, recorded_at TEXT NOT NULL,
            seq INTEGER NOT NULL, sensor_ok INTEGER NOT NULL,
            value REAL, aux REAL, soil_do INTEGER,
            sample_period_ms INTEGER NOT NULL, adv_period_ms INTEGER NOT NULL,
            error_code INTEGER NOT NULL DEFAULT 0,
            cloud_synced INTEGER NOT NULL DEFAULT 0,
            UNIQUE(node_id, client_event_id)
        );
        CREATE INDEX IF NOT EXISTS idx_cau2_local_node_time
            ON cau2_node_readings(node_id, recorded_at DESC, id DESC);
        CREATE INDEX IF NOT EXISTS idx_cau2_local_cloud
            ON cau2_node_readings(cloud_synced, id);
    """)


def validate_node(item):
    if not isinstance(item, dict):
        raise ValueError("expected_node_object")
    node_id = item.get("node_id")
    if type(node_id) is not int or not 1 <= node_id <= 3:
        raise ValueError("invalid_node_id")
    sensor_type = ("lux", "temperature", "soil")[node_id-1]
    if item.get("sensor_type") != sensor_type or item.get("device_name") != f"I26_0{node_id}":
        raise ValueError("node_sensor_identity_mismatch")
    event = item.get("client_event_id")
    if not isinstance(event, str) or not event.strip() or len(event) > 160:
        raise ValueError("invalid_client_event_id")
    try:
        ts = datetime.fromisoformat(str(item.get("recorded_at", "")).replace("Z", "+00:00"))
        if ts.tzinfo is None:
            raise ValueError("timestamp_requires_timezone")
        recorded_at = ts.astimezone(timezone.utc).isoformat(timespec="milliseconds").replace("+00:00", "Z")
    except (ValueError, TypeError, OverflowError) as exc:
        raise ValueError("invalid_recorded_at") from exc
    ok = item.get("sensor_ok")
    if type(ok) is not bool:
        raise ValueError("sensor_ok_requires_boolean")
    for key, low, high in (("seq", 0, 4294967295), ("sample_period_ms", 200, 10000), ("adv_period_ms", 100, 10000)):
        if type(item.get(key)) is not int or not low <= item[key] <= high:
            raise ValueError(f"invalid_{key}")
    value = item.get("value") if ok else None
    aux = item.get("aux") if ok else None
    if ok:
        if type(value) not in (int, float) or not math.isfinite(value):
            raise ValueError("invalid_value")
        if sensor_type == "lux" and not 0 <= value <= 65535:
            raise ValueError("invalid_lux")
        if sensor_type == "temperature" and not -200 <= value <= 1350:
            raise ValueError("invalid_temperature")
        if sensor_type == "soil" and (not 0 <= value <= 4095 or int(value) != value):
            raise ValueError("invalid_soil_adc")
    if aux is not None and (type(aux) not in (int, float) or not math.isfinite(aux)):
        raise ValueError("invalid_aux")
    digital = item.get("soil_do") if sensor_type == "soil" else None
    if sensor_type == "soil" and (type(digital) is not int or digital not in (0, 1)):
        raise ValueError("invalid_soil_do")
    error = item.get("error_code", 0)
    if type(error) is not int or not 0 <= error <= 255:
        raise ValueError("invalid_error_code")
    return dict(node_id=node_id, device_name=item["device_name"], sensor_type=sensor_type,
                client_event_id=event, recorded_at=recorded_at, seq=item["seq"], sensor_ok=ok,
                value=value, aux=aux, soil_do=digital, sample_period_ms=item["sample_period_ms"],
                adv_period_ms=item["adv_period_ms"], error_code=error)


class Cau2StoreMixin:
    def insert_node_readings(self, items):
        # Validate the whole batch first, before committing any row.
        clean, errors = [], []
        for index, item in enumerate(items):
            try:
                clean.append(validate_node(item))
            except ValueError as exc:
                errors.append(f"row_{index}: {exc}")
        if errors:
            return {"inserted": 0, "deduplicated": 0, "rejected": len(errors), "errors": errors[:10]}
        inserted = 0
        with self.lock, self._connect() as conn:
            for row in clean:
                cur = conn.execute(
                    "INSERT OR IGNORE INTO cau2_node_readings (" + ",".join(LOCAL_NODE_FIELDS) + ") VALUES (" +
                    ",".join("?" for _ in LOCAL_NODE_FIELDS) + ")", tuple(row[key] for key in LOCAL_NODE_FIELDS))
                inserted += cur.rowcount
        return {"inserted": inserted, "deduplicated": len(clean)-inserted, "rejected": 0, "errors": []}

    def query_node_readings(self, node_id=None, limit=100):
        query = "SELECT * FROM cau2_node_readings"
        args = []
        if node_id is not None:
            query += " WHERE node_id=?"
            args.append(node_id)
        query += " ORDER BY recorded_at DESC,id DESC LIMIT ?"
        args.append(max(1, min(1000, limit)))
        with self.lock, self._connect() as conn:
            rows = [dict(row) for row in conn.execute(query, args).fetchall()]
        for row in rows:
            row["sensor_ok"] = bool(row["sensor_ok"])
        return rows

    def node_health(self):
        with self.lock, self._connect() as conn:
            total, pending = conn.execute("SELECT COUNT(*),COALESCE(SUM(cloud_synced=0),0) FROM cau2_node_readings").fetchone()
        return {"total_node_readings": total, "cloud_node_pending_rows": pending}

    def fetch_unsynced_nodes(self, batch_size=100):
        with self.lock, self._connect() as conn:
            rows = [dict(row) for row in conn.execute(
                "SELECT id," + ",".join(CLOUD_NODE_FIELDS) + " FROM cau2_node_readings WHERE cloud_synced=0 ORDER BY id LIMIT ?",
                (batch_size,)).fetchall()]
        for row in rows:
            row["sensor_ok"] = bool(row["sensor_ok"])
        return rows

    def mark_nodes_synced(self, ids):
        if ids:
            with self.lock, self._connect() as conn:
                conn.execute("UPDATE cau2_node_readings SET cloud_synced=1 WHERE id IN (" + ",".join("?" for _ in ids) + ")", ids)
