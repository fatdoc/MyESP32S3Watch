import os
from pathlib import Path
from typing import Any, Dict

import yaml

BASE_DIR = Path(__file__).resolve().parent
PROJECT_ROOT = BASE_DIR.parent
CONFIG_FILE = Path(os.getenv("YIHU_CONFIG_FILE", str(BASE_DIR / "config.yaml")))


def load_yaml_config() -> Dict[str, Any]:
    if not CONFIG_FILE.exists():
        return {}
    with open(CONFIG_FILE, "r", encoding="utf-8") as f:
        return yaml.safe_load(f) or {}


SETTINGS: Dict[str, Any] = load_yaml_config()

_srv = SETTINGS.get("server", {})
_db = SETTINGS.get("database", {})
_mqtt = SETTINGS.get("mqtt", {})
_devs = SETTINGS.get("devices", {})
_watch = _devs.get("default_watch", {})
_gw = _devs.get("default_gateway", {})
_thr = SETTINGS.get("thresholds", {})
_ai = SETTINGS.get("ai", {})

# Server
SERVER_HOST: str = os.getenv("YIHU_SERVER_HOST", str(_srv.get("host", "0.0.0.0")))
SERVER_PORT: int = int(os.getenv("YIHU_SERVER_PORT", str(_srv.get("port", 8099))))
CORS_ORIGINS = _srv.get("cors_origins", ["*"])

# Database
_raw_db = os.getenv("YIHU_DB_PATH", str(_db.get("sqlite_path", "yihu_watch.db")))
DB_PATH: str = _raw_db if Path(_raw_db).is_absolute() else str(BASE_DIR / _raw_db)

# MQTT / EMQX
MQTT_HOST: str = os.getenv("YIHU_MQTT_HOST", str(_mqtt.get("host", "127.0.0.1")))
MQTT_PORT: int = int(os.getenv("YIHU_MQTT_PORT", str(_mqtt.get("port", 1883))))
MQTT_USERNAME: str = os.getenv("YIHU_MQTT_USER", str(_mqtt.get("username", "")))
MQTT_PASSWORD: str = os.getenv("YIHU_MQTT_PASS", str(_mqtt.get("password", "")))
MQTT_CLIENT_ID: str = os.getenv("YIHU_MQTT_CLIENT_ID", str(_mqtt.get("client_id", "yihu-fastapi-backend")))
MQTT_KEEPALIVE: int = int(_mqtt.get("keepalive", 60))
MQTT_TOPIC_PREFIX: str = str(_mqtt.get("topic_prefix", "yihu"))
DEFAULT_PRODUCT_ID: str = os.getenv("YIHU_PRODUCT_ID", str(_mqtt.get("legacy_product_id", "watch")))

# Default Devices
DEFAULT_WATCH_CFG: Dict[str, Any] = {
    "dev_id": os.getenv("YIHU_WATCH_ID", str(_watch.get("dev_id", "ESP32S3Watch"))),
    "name": str(_watch.get("name", "自研智能腕表 1 号")),
    "elder_name": str(_watch.get("elder_name", "张爷爷 (74岁·独居)")),
    "fw_version": str(_watch.get("fw_version", "1.0.7")),
    "paired_gateway_id": os.getenv("YIHU_GATEWAY_ID", str(_watch.get("paired_gateway_id", "GW-HOME-01"))),
}
DEFAULT_GATEWAY_CFG: Dict[str, Any] = {
    "dev_id": os.getenv("YIHU_GATEWAY_ID", str(_gw.get("dev_id", "GW-HOME-01"))),
    "name": str(_gw.get("name", "家庭应急联动网关")),
    "elder_name": str(_gw.get("elder_name", "张爷爷卧室·应急终端")),
    "fw_version": str(_gw.get("fw_version", "1.0.0")),
}
DEFAULT_WATCH_ID: str = DEFAULT_WATCH_CFG["dev_id"]
DEFAULT_GATEWAY_ID: str = DEFAULT_GATEWAY_CFG["dev_id"]

# Default Thresholds
DEFAULT_THRESHOLDS: Dict[str, Any] = {
    "hr_high": int(_thr.get("hr_high", 120)),
    "hr_low": int(_thr.get("hr_low", 50)),
    "spo2_low": int(_thr.get("spo2_low", 92)),
    "temp_high": float(_thr.get("temp_high", 37.5)),
    "temp_low": float(_thr.get("temp_low", 35.0)),
    "blank_sec": int(_thr.get("blank_sec", 15)),
}

# AI Parameters
AI_BASELINE_MIN_MARGIN: float = float(_ai.get("baseline_min_margin_bpm", 12.0))
AI_BASELINE_SIGMA: float = float(_ai.get("baseline_sigma", 2.0))
AI_SPO2_WARN_LOW: int = int(_ai.get("spo2_warn_low", 94))
AI_REPORT_DISCLAIMER: str = str(
    _ai.get(
        "report_disclaimer",
        "声明：本报告基于自研腕表多传感器时序数据与个人基线统计生成，仅作居家康养观察与照护提醒，不构成任何医疗诊断或用药依据。",
    )
)


def get_public_config() -> Dict[str, Any]:
    """返回脱敏后的运行配置（供 /api/config 查看，隐藏密码）。"""
    return {
        "config_file": str(CONFIG_FILE),
        "server": {"host": SERVER_HOST, "port": SERVER_PORT},
        "database": {"sqlite_path": DB_PATH},
        "mqtt": {
            "host": MQTT_HOST,
            "port": MQTT_PORT,
            "client_id": MQTT_CLIENT_ID,
            "username": MQTT_USERNAME,
            "has_password": bool(MQTT_PASSWORD),
            "topic_prefix": MQTT_TOPIC_PREFIX,
            "legacy_product_id": DEFAULT_PRODUCT_ID,
        },
        "devices": {
            "default_watch": DEFAULT_WATCH_CFG,
            "default_gateway": DEFAULT_GATEWAY_CFG,
        },
        "thresholds": DEFAULT_THRESHOLDS,
        "ai": {
            "baseline_min_margin_bpm": AI_BASELINE_MIN_MARGIN,
            "baseline_sigma": AI_BASELINE_SIGMA,
            "spo2_warn_low": AI_SPO2_WARN_LOW,
        },
    }
