import json
import sqlite3
import time
import uuid
from contextlib import contextmanager
from typing import Any, Dict, List, Optional

from config import (
    DB_PATH,
    DEFAULT_GATEWAY_CFG,
    DEFAULT_GATEWAY_ID,
    DEFAULT_THRESHOLDS,
    DEFAULT_WATCH_CFG,
    DEFAULT_WATCH_ID,
)


def now_ms() -> int:
    return int(time.time() * 1000)


@contextmanager
def get_conn():
    conn = sqlite3.connect(DB_PATH, check_same_thread=False)
    conn.row_factory = sqlite3.Row
    try:
        yield conn
        conn.commit()
    finally:
        conn.close()


def init_db() -> None:
    with get_conn() as conn:
        conn.executescript(
            """
            CREATE TABLE IF NOT EXISTS devices (
                dev_id TEXT PRIMARY KEY,
                name TEXT NOT NULL,
                dev_type TEXT NOT NULL,          -- watch | gateway
                elder_name TEXT DEFAULT '张爷爷',
                paired_gateway_id TEXT DEFAULT '',
                ip TEXT DEFAULT '',
                fw_version TEXT DEFAULT '1.0.7',
                online INTEGER DEFAULT 0,
                battery INTEGER DEFAULT 100,
                latest_json TEXT DEFAULT '{}',
                thresholds_json TEXT DEFAULT '{}',
                sensors_json TEXT DEFAULT '{}',
                last_seen_at INTEGER DEFAULT 0
            );

            CREATE TABLE IF NOT EXISTS telemetry_records (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                dev_id TEXT NOT NULL,
                heart_rate INTEGER DEFAULT 0,
                spo2 INTEGER DEFAULT 0,
                body_temp REAL DEFAULT 0.0,
                body_humidity REAL DEFAULT 0.0,
                step_count INTEGER DEFAULT 0,
                sleep_minutes INTEGER DEFAULT 0,
                deep_sleep_minutes INTEGER DEFAULT 0,
                battery_percent INTEGER DEFAULT 0,
                quality TEXT DEFAULT 'good',
                recorded_at INTEGER NOT NULL
            );

            CREATE INDEX IF NOT EXISTS idx_tel_dev_time
            ON telemetry_records(dev_id, recorded_at DESC);

            CREATE TABLE IF NOT EXISTS alert_events (
                event_id TEXT PRIMARY KEY,
                dev_id TEXT NOT NULL,
                elder_name TEXT DEFAULT '张爷爷',
                event_type TEXT NOT NULL,        -- fall_suspected | sos | hr_abnormal | spo2_low | gw_sos | sensor_fault
                severity TEXT DEFAULT 'critical',-- warn | critical
                status TEXT DEFAULT 'pending',   -- pending | contacted | resolved | archived | false_alarm
                summary TEXT DEFAULT '',
                evidence_json TEXT DEFAULT '{}',
                gateway_id TEXT DEFAULT '',
                gateway_ack TEXT DEFAULT 'none', -- none | sent | executed | cleared | failed
                handler_note TEXT DEFAULT '',
                created_at INTEGER NOT NULL,
                updated_at INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS event_timelines (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                event_id TEXT NOT NULL,
                step_name TEXT NOT NULL,
                actor TEXT NOT NULL,
                detail TEXT DEFAULT '',
                ts INTEGER NOT NULL
            );
            """
        )

        # 预置默认腕表 + 家庭应急联动终端（均来自 config.yaml）
        default_thresholds = json.dumps(DEFAULT_THRESHOLDS, ensure_ascii=False)
        default_sensors = json.dumps(
            {"max30102": True, "mpu6050": True, "aht20": True, "rtc": True},
            ensure_ascii=False,
        )
        conn.execute(
            """
            INSERT OR IGNORE INTO devices
            (dev_id, name, dev_type, elder_name, paired_gateway_id, fw_version, online, battery, thresholds_json, sensors_json, last_seen_at)
            VALUES (?, ?, 'watch', ?, ?, ?, 0, 88, ?, ?, 0)
            """,
            (
                DEFAULT_WATCH_CFG["dev_id"],
                DEFAULT_WATCH_CFG["name"],
                DEFAULT_WATCH_CFG["elder_name"],
                DEFAULT_WATCH_CFG["paired_gateway_id"],
                DEFAULT_WATCH_CFG["fw_version"],
                default_thresholds,
                default_sensors,
            ),
        )
        conn.execute(
            """
            INSERT OR IGNORE INTO devices
            (dev_id, name, dev_type, elder_name, paired_gateway_id, fw_version, online, battery, thresholds_json, sensors_json, last_seen_at)
            VALUES (?, ?, 'gateway', ?, '', ?, 0, 100, '{}', '{"buzzer":true,"led":true,"sos_btn":true}', 0)
            """,
            (
                DEFAULT_GATEWAY_CFG["dev_id"],
                DEFAULT_GATEWAY_CFG["name"],
                DEFAULT_GATEWAY_CFG["elder_name"],
                DEFAULT_GATEWAY_CFG["fw_version"],
            ),
        )

        # 若历史记录为空，写入近 7 天基线样例数据（脱敏演示，确保趋势图与 AI 基线立即可用）
        cnt = conn.execute("SELECT COUNT(*) FROM telemetry_records WHERE dev_id = ?", (DEFAULT_WATCH_ID,)).fetchone()[0]
        if cnt == 0:
            base_ts = now_ms()
            sample_hrs = [71, 74, 72, 76, 73, 75, 72, 78, 74, 73, 75, 72]
            sample_spo2 = [98, 98, 97, 98, 99, 98, 97, 98, 98, 99, 98, 98]
            sample_steps = [2850, 3420, 3100, 3890, 2960, 4120, 3280, 3510, 3340, 3680, 3190, 3460]
            for i in range(len(sample_hrs)):
                ts = base_ts - (len(sample_hrs) - i) * 3600 * 1000 * 12
                conn.execute(
                    """
                    INSERT INTO telemetry_records
                    (dev_id, heart_rate, spo2, body_temp, body_humidity, step_count, sleep_minutes, deep_sleep_minutes, battery_percent, quality, recorded_at)
                    VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, 'good', ?)
                    """,
                    (
                        DEFAULT_WATCH_ID,
                        sample_hrs[i],
                        sample_spo2[i],
                        round(36.3 + (i % 4) * 0.1, 1),
                        50.0 + (i % 5),
                        sample_steps[i],
                        410 + (i % 5) * 12,
                        105 + (i % 4) * 8,
                        88,
                        ts,
                    ),
                )


def _row_to_device(row: sqlite3.Row) -> Dict[str, Any]:
    return {
        "dev_id": row["dev_id"],
        "name": row["name"],
        "dev_type": row["dev_type"],
        "elder_name": row["elder_name"],
        "paired_gateway_id": row["paired_gateway_id"],
        "ip": row["ip"],
        "fw_version": row["fw_version"],
        "online": bool(row["online"]),
        "battery": row["battery"],
        "latest": json.loads(row["latest_json"] or "{}"),
        "thresholds": json.loads(row["thresholds_json"] or "{}"),
        "sensors": json.loads(row["sensors_json"] or "{}"),
        "last_seen_at": row["last_seen_at"],
    }


def list_devices() -> List[Dict[str, Any]]:
    with get_conn() as conn:
        rows = conn.execute("SELECT * FROM devices ORDER BY dev_type DESC, dev_id ASC").fetchall()
        return [_row_to_device(r) for r in rows]


def get_device(dev_id: str) -> Optional[Dict[str, Any]]:
    with get_conn() as conn:
        row = conn.execute("SELECT * FROM devices WHERE dev_id = ?", (dev_id,)).fetchone()
        return _row_to_device(row) if row else None


def set_device_online(dev_id: str, online: bool, fw: str = "", ip: str = "", dev_type: str = "watch") -> Dict[str, Any]:
    ts = now_ms()
    with get_conn() as conn:
        existing = conn.execute("SELECT * FROM devices WHERE dev_id = ?", (dev_id,)).fetchone()
        if not existing:
            conn.execute(
                "INSERT INTO devices (dev_id, name, dev_type, online, fw_version, ip, last_seen_at) VALUES (?, ?, ?, ?, ?, ?, ?)",
                (dev_id, dev_id, dev_type, 1 if online else 0, fw or "1.0.7", ip, ts),
            )
        else:
            conn.execute(
                """
                UPDATE devices
                SET online = ?,
                    fw_version = CASE WHEN ? != '' THEN ? ELSE fw_version END,
                    ip = CASE WHEN ? != '' THEN ? ELSE ip END,
                    last_seen_at = CASE WHEN ? = 1 THEN ? ELSE last_seen_at END
                WHERE dev_id = ?
                """,
                (1 if online else 0, fw, fw, ip, ip, 1 if online else 0, ts, dev_id),
            )
        row = conn.execute("SELECT * FROM devices WHERE dev_id = ?", (dev_id,)).fetchone()
        return _row_to_device(row)


def merge_telemetry(dev_id: str, patch: Dict[str, Any], ts: Optional[int] = None) -> Dict[str, Any]:
    """增量合并体征与阈值（兼容手表分多条小包上报的特性），并落盘历史时序记录。"""
    ts = ts or now_ms()
    with get_conn() as conn:
        row = conn.execute("SELECT * FROM devices WHERE dev_id = ?", (dev_id,)).fetchone()
        if not row:
            conn.execute(
                "INSERT INTO devices (dev_id, name, dev_type, paired_gateway_id, online, last_seen_at) VALUES (?, ?, 'watch', ?, 1, ?)",
                (dev_id, dev_id, DEFAULT_GATEWAY_ID, ts),
            )
            row = conn.execute("SELECT * FROM devices WHERE dev_id = ?", (dev_id,)).fetchone()

        latest = json.loads(row["latest_json"] or "{}")
        thresholds = json.loads(row["thresholds_json"] or "{}")
        sensors = json.loads(row["sensors_json"] or "{}")

        thr_keys = {"hr_high", "hr_low", "spo2_low", "sbp_high", "sbp_low", "dbp_high", "dbp_low", "temp_high", "temp_low", "bs_high", "bs_low", "blank_sec", "hr_smooth", "contact_dc"}
        for k, v in patch.items():
            if k == "thresholds" and isinstance(v, dict):
                thresholds.update(v)
            elif k == "sensors_ok" and isinstance(v, dict):
                sensors.update(v)
            elif k in thr_keys:
                thresholds[k] = v
            else:
                latest[k] = v

        battery = int(latest.get("battery_percent", row["battery"] or 0))
        conn.execute(
            """
            UPDATE devices
            SET online = 1, battery = ?, latest_json = ?, thresholds_json = ?, sensors_json = ?, last_seen_at = ?
            WHERE dev_id = ?
            """,
            (battery, json.dumps(latest, ensure_ascii=False), json.dumps(thresholds, ensure_ascii=False), json.dumps(sensors, ensure_ascii=False), ts, dev_id),
        )

        # 只有包含核心体征字段时才插入时序表，避免单发小配置包刷爆历史表
        if any(k in patch for k in ("heart_rate", "spo2", "body_temp", "step_count")):
            conn.execute(
                """
                INSERT INTO telemetry_records
                (dev_id, heart_rate, spo2, body_temp, body_humidity, step_count, sleep_minutes, deep_sleep_minutes, battery_percent, quality, recorded_at)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                """,
                (
                    dev_id,
                    int(latest.get("heart_rate", 0) or 0),
                    int(latest.get("spo2", 0) or 0),
                    float(latest.get("body_temp", 0.0) or 0.0),
                    float(latest.get("body_humidity", 0.0) or 0.0),
                    int(latest.get("step_count", 0) or 0),
                    int(latest.get("sleep_minutes", 0) or 0),
                    int(latest.get("deep_sleep_minutes", 0) or 0),
                    battery,
                    str(latest.get("quality", "good")),
                    ts,
                ),
            )

        updated = conn.execute("SELECT * FROM devices WHERE dev_id = ?", (dev_id,)).fetchone()
        return _row_to_device(updated)


def get_telemetry_history(dev_id: str, limit: int = 50) -> List[Dict[str, Any]]:
    with get_conn() as conn:
        rows = conn.execute(
            "SELECT * FROM telemetry_records WHERE dev_id = ? ORDER BY recorded_at DESC LIMIT ?",
            (dev_id, limit),
        ).fetchall()
        return [dict(r) for r in reversed(rows)]


def _row_to_event(row: sqlite3.Row, timelines: Optional[List[Dict[str, Any]]] = None) -> Dict[str, Any]:
    d = {
        "event_id": row["event_id"],
        "dev_id": row["dev_id"],
        "elder_name": row["elder_name"],
        "event_type": row["event_type"],
        "severity": row["severity"],
        "status": row["status"],
        "summary": row["summary"],
        "evidence": json.loads(row["evidence_json"] or "{}"),
        "gateway_id": row["gateway_id"],
        "gateway_ack": row["gateway_ack"],
        "handler_note": row["handler_note"],
        "created_at": row["created_at"],
        "updated_at": row["updated_at"],
    }
    if timelines is not None:
        d["timeline"] = timelines
    return d


def create_event(
    dev_id: str,
    event_type: str,
    severity: str,
    summary: str,
    evidence: Dict[str, Any],
    event_id: Optional[str] = None,
    actor: str = "系统规则引擎",
) -> Dict[str, Any]:
    ts = now_ms()
    eid = event_id or f"EVT-{time.strftime('%Y%m%d-%H%M%S')}-{uuid.uuid4().hex[:4].upper()}"
    dev = get_device(dev_id)
    elder_name = dev["elder_name"] if dev else "张爷爷"
    gw_id = (dev.get("paired_gateway_id") if dev else "") or DEFAULT_GATEWAY_ID

    with get_conn() as conn:
        conn.execute(
            """
            INSERT OR REPLACE INTO alert_events
            (event_id, dev_id, elder_name, event_type, severity, status, summary, evidence_json, gateway_id, gateway_ack, created_at, updated_at)
            VALUES (?, ?, ?, ?, ?, 'pending', ?, ?, ?, 'none', ?, ?)
            """,
            (eid, dev_id, elder_name, event_type, severity, summary, json.dumps(evidence, ensure_ascii=False), gw_id, ts, ts),
        )
        conn.execute(
            "INSERT INTO event_timelines (event_id, step_name, actor, detail, ts) VALUES (?, ?, ?, ?, ?)",
            (eid, "异常事件触发", actor, summary, ts),
        )
        row = conn.execute("SELECT * FROM alert_events WHERE event_id = ?", (eid,)).fetchone()
        tl = [dict(r) for r in conn.execute("SELECT * FROM event_timelines WHERE event_id = ? ORDER BY ts ASC", (eid,)).fetchall()]
        return _row_to_event(row, tl)


def add_event_timeline(event_id: str, step_name: str, actor: str, detail: str = "", gateway_ack: Optional[str] = None) -> Optional[Dict[str, Any]]:
    ts = now_ms()
    with get_conn() as conn:
        row = conn.execute("SELECT * FROM alert_events WHERE event_id = ?", (event_id,)).fetchone()
        if not row:
            return None
        conn.execute(
            "INSERT INTO event_timelines (event_id, step_name, actor, detail, ts) VALUES (?, ?, ?, ?, ?)",
            (event_id, step_name, actor, detail, ts),
        )
        if gateway_ack is not None:
            conn.execute("UPDATE alert_events SET gateway_ack = ?, updated_at = ? WHERE event_id = ?", (gateway_ack, ts, event_id))
        else:
            conn.execute("UPDATE alert_events SET updated_at = ? WHERE event_id = ?", (ts, event_id))
        row = conn.execute("SELECT * FROM alert_events WHERE event_id = ?", (event_id,)).fetchone()
        tl = [dict(r) for r in conn.execute("SELECT * FROM event_timelines WHERE event_id = ? ORDER BY ts ASC", (event_id,)).fetchall()]
        return _row_to_event(row, tl)


def transition_event(event_id: str, status: str, actor: str, note: str = "") -> Optional[Dict[str, Any]]:
    ts = now_ms()
    status_cn = {
        "pending": "待确认",
        "contacted": "已联系长者",
        "resolved": "已处理完成",
        "archived": "已归档",
        "false_alarm": "确认误报取消",
    }.get(status, status)
    with get_conn() as conn:
        row = conn.execute("SELECT * FROM alert_events WHERE event_id = ?", (event_id,)).fetchone()
        if not row:
            return None
        conn.execute(
            "UPDATE alert_events SET status = ?, handler_note = ?, updated_at = ? WHERE event_id = ?",
            (status, note or row["handler_note"], ts, event_id),
        )
        conn.execute(
            "INSERT INTO event_timelines (event_id, step_name, actor, detail, ts) VALUES (?, ?, ?, ?, ?)",
            (event_id, f"工单流转：{status_cn}", actor, note, ts),
        )
        row = conn.execute("SELECT * FROM alert_events WHERE event_id = ?", (event_id,)).fetchone()
        tl = [dict(r) for r in conn.execute("SELECT * FROM event_timelines WHERE event_id = ? ORDER BY ts ASC", (event_id,)).fetchall()]
        return _row_to_event(row, tl)


def list_events(status: str = "", limit: int = 50) -> List[Dict[str, Any]]:
    with get_conn() as conn:
        if status:
            rows = conn.execute("SELECT * FROM alert_events WHERE status = ? ORDER BY created_at DESC LIMIT ?", (status, limit)).fetchall()
        else:
            rows = conn.execute("SELECT * FROM alert_events ORDER BY created_at DESC LIMIT ?", (limit,)).fetchall()
        res = []
        for r in rows:
            tl = [dict(x) for x in conn.execute("SELECT * FROM event_timelines WHERE event_id = ? ORDER BY ts ASC", (r["event_id"],)).fetchall()]
            res.append(_row_to_event(r, tl))
        return res


def get_event(event_id: str) -> Optional[Dict[str, Any]]:
    with get_conn() as conn:
        r = conn.execute("SELECT * FROM alert_events WHERE event_id = ?", (event_id,)).fetchone()
        if not r:
            return None
        tl = [dict(x) for x in conn.execute("SELECT * FROM event_timelines WHERE event_id = ? ORDER BY ts ASC", (event_id,)).fetchall()]
        return _row_to_event(r, tl)
