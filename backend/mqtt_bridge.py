import asyncio
import json
import logging
import uuid
from typing import Any, Callable, Coroutine, Dict, Optional

import paho.mqtt.client as mqtt

import db
from config import (
    DEFAULT_GATEWAY_ID,
    DEFAULT_PRODUCT_ID,
    DEFAULT_WATCH_ID,
    MQTT_CLIENT_ID,
    MQTT_HOST,
    MQTT_KEEPALIVE,
    MQTT_PASSWORD,
    MQTT_PORT,
    MQTT_TOPIC_PREFIX,
    MQTT_USERNAME,
)

logger = logging.getLogger("yihu.mqtt")


class MqttBridge:
    def __init__(self, broadcaster: Callable[[Dict[str, Any]], Coroutine[Any, Any, None]]):
        self.broadcaster = broadcaster
        self.loop: Optional[asyncio.AbstractEventLoop] = None
        self.connected = False
        self.client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=MQTT_CLIENT_ID)
        if MQTT_USERNAME:
            self.client.username_pw_set(MQTT_USERNAME, MQTT_PASSWORD)
        self.client.on_connect = self._on_connect
        self.client.on_disconnect = self._on_disconnect
        self.client.on_message = self._on_message

    def start(self, loop: asyncio.AbstractEventLoop) -> None:
        self.loop = loop
        try:
            self.client.connect_async(MQTT_HOST, MQTT_PORT, keepalive=MQTT_KEEPALIVE)
            self.client.loop_start()
            logger.info("MQTT 客户端已启动异步连接 -> %s:%s", MQTT_HOST, MQTT_PORT)
        except Exception as e:
            logger.warning("MQTT 初始化失败（EMQX 未启动时可忽略，系统将自动重试）: %s", e)

    def stop(self) -> None:
        try:
            self.client.loop_stop()
            self.client.disconnect()
        except Exception:
            pass

    def _emit_ws(self, msg_type: str, data: Any) -> None:
        if self.loop and self.loop.is_running():
            asyncio.run_coroutine_threadsafe(
                self.broadcaster({"type": msg_type, "ts": db.now_ms(), "data": data}),
                self.loop,
            )

    def _on_connect(self, client, userdata, flags, reason_code, properties=None):
        if reason_code == 0:
            self.connected = True
            logger.info("已连接到本地 EMQX (%s:%s)", MQTT_HOST, MQTT_PORT)
            # 1) 精准订阅本项目配置的腕表与家庭网关（防止在公共 broker.emqx.io 上吸入陌生人设备）
            p = MQTT_TOPIC_PREFIX
            w = DEFAULT_WATCH_ID
            g = DEFAULT_GATEWAY_ID
            client.subscribe(f"{p}/watch/{w}/telemetry", qos=1)
            client.subscribe(f"{p}/watch/{w}/event", qos=1)
            client.subscribe(f"{p}/watch/{w}/ack", qos=1)
            client.subscribe(f"{p}/gateway/{g}/ack", qos=1)
            client.subscribe(f"{p}/gateway/{g}/event", qos=1)
            client.subscribe(f"{p}/status/{w}", qos=1)
            client.subscribe(f"{p}/status/{g}", qos=1)
            # 2) 兼容现有 ESP32-S3 腕表固件（精准匹配本产品与本设备）
            client.subscribe(f"$sys/{DEFAULT_PRODUCT_ID}/{w}/thing/property/post", qos=1)
            client.subscribe(f"$sys/{DEFAULT_PRODUCT_ID}/{w}/thing/property/set_reply", qos=1)
        else:
            logger.warning("EMQX 连接返回错误码: %s", reason_code)

    def _on_disconnect(self, client, userdata, disconnect_flags, reason_code, properties=None):
        self.connected = False
        logger.warning("EMQX 连接已断开 (code=%s)，将自动重连", reason_code)

    def _on_message(self, client, userdata, msg):
        topic = msg.topic
        try:
            payload = json.loads(msg.payload.decode("utf-8", errors="ignore"))
        except Exception:
            logger.warning("收到非 JSON 消息: topic=%s", topic)
            return

        # A. 兼容现有腕表 OneJson 上报: $sys/{pid}/{dev_id}/thing/property/post
        if topic.startswith("$sys/") and topic.endswith("/thing/property/post"):
            parts = topic.split("/")
            dev_id = parts[2] if len(parts) >= 3 else "ESP32S3Watch"
            params = payload.get("params") or {}
            flat: Dict[str, Any] = {}
            for k, v in params.items():
                flat[k] = v.get("value") if isinstance(v, dict) and "value" in v else v
            self._handle_telemetry(dev_id, flat)
            return

        # B. 颐护智联标准体征上报: yihu/watch/{dev_id}/telemetry
        if topic.startswith("yihu/watch/") and topic.endswith("/telemetry"):
            dev_id = topic.split("/")[2]
            self._handle_telemetry(dev_id, payload)
            return

        # C. 腕表异常事件（疑似跌倒/SOS）: yihu/watch/{dev_id}/event
        if topic.startswith("yihu/watch/") and topic.endswith("/event"):
            dev_id = topic.split("/")[2]
            self._handle_watch_event(dev_id, payload)
            return

        # D. 家庭网关执行回执: yihu/gateway/{gw_id}/ack
        if topic.startswith("yihu/gateway/") and topic.endswith("/ack"):
            gw_id = topic.split("/")[2]
            self._handle_gateway_ack(gw_id, payload)
            return

        # E. 家庭网关本地按键事件（SOS / 现场消警）: yihu/gateway/{gw_id}/event
        if topic.startswith("yihu/gateway/") and topic.endswith("/event"):
            gw_id = topic.split("/")[2]
            self._handle_gateway_event(gw_id, payload)
            return

        # F. 设备上下线状态/遗嘱: yihu/status/{dev_id}
        if topic.startswith("yihu/status/"):
            dev_id = topic.split("/")[2]
            online = bool(payload.get("online", False))
            dev_type = "gateway" if dev_id.upper().startswith("GW") else "watch"
            dev = db.set_device_online(dev_id, online, fw=str(payload.get("fw", "")), ip=str(payload.get("ip", "")), dev_type=dev_type)
            self._emit_ws("device_status", dev)
            return

    def _handle_telemetry(self, dev_id: str, data: Dict[str, Any]) -> None:
        dev = db.merge_telemetry(dev_id, data)
        self._emit_ws("telemetry_update", dev)

        # 后端规则引擎兜底：检测心率/血氧超阈值自动生成观察预警（简单防抖由前端/工单展示）
        thr = dev.get("thresholds", {})
        hr = int(data.get("heart_rate", 0) or 0)
        spo2 = int(data.get("spo2", 0) or 0)
        hr_high = int(thr.get("hr_high", 120) or 120)
        spo2_low = int(thr.get("spo2_low", 92) or 92)

        if hr > hr_high:
            self.trigger_alert_and_linkage(
                dev_id=dev_id,
                event_type="hr_abnormal",
                severity="warn",
                summary=f"心率偏高预警：{hr} BPM（超过设定上限 {hr_high} BPM）",
                evidence={"heart_rate": hr, "threshold_high": hr_high, "rule": "阈值超限检测"},
                trigger_gateway=True,
            )
        elif 0 < spo2 < spo2_low:
            self.trigger_alert_and_linkage(
                dev_id=dev_id,
                event_type="spo2_low",
                severity="warn",
                summary=f"血氧偏低预警：{spo2}%（低于设定下限 {spo2_low}%）",
                evidence={"spo2": spo2, "threshold_low": spo2_low, "rule": "血氧低限检测"},
                trigger_gateway=True,
            )

    def _handle_watch_event(self, dev_id: str, payload: Dict[str, Any]) -> None:
        ev_type = str(payload.get("type", "fall_suspected"))
        stage = str(payload.get("stage", "escalated"))
        severity = str(payload.get("severity", "critical"))
        evidence = payload.get("evidence") or {}
        summary = evidence.get("summary") or f"腕表上报事件：{ev_type} ({stage})"

        if stage == "canceled":
            eid = payload.get("event_id")
            if eid:
                ev = db.transition_event(eid, "false_alarm", actor="长者腕表端", note="长者在本地倒计时内点击了「我没事」")
                if ev:
                    self._emit_ws("event_updated", ev)
            return

        self.trigger_alert_and_linkage(
            dev_id=dev_id,
            event_type=ev_type,
            severity=severity,
            summary=summary,
            evidence=evidence,
            event_id=payload.get("event_id"),
            trigger_gateway=(stage == "escalated"),
            actor=f"腕表 {dev_id}",
        )

    def _handle_gateway_ack(self, gw_id: str, payload: Dict[str, Any]) -> None:
        db.set_device_online(gw_id, True, dev_type="gateway")
        eid = payload.get("event_id")
        status = str(payload.get("status", "executed"))
        detail = str(payload.get("detail", "声光报警器已响应"))
        if eid:
            ev = db.add_event_timeline(eid, f"家庭网关回执：{status}", actor=f"网关 {gw_id}", detail=detail, gateway_ack=status)
            if ev:
                self._emit_ws("gateway_ack", {"gateway_id": gw_id, "event": ev, "raw": payload})

    def _handle_gateway_event(self, gw_id: str, payload: Dict[str, Any]) -> None:
        db.set_device_online(gw_id, True, dev_type="gateway")
        ev_type = str(payload.get("type", "gw_sos"))
        if ev_type == "gw_sos":
            self.trigger_alert_and_linkage(
                dev_id=gw_id,
                event_type="gw_sos",
                severity="critical",
                summary=payload.get("detail") or "家庭应急终端物理 SOS 按键触发求助",
                evidence={"source": gw_id, "trigger": "physical_sos_button"},
                trigger_gateway=False,
                actor=f"家庭终端 {gw_id}",
            )
        elif ev_type == "gw_ack_clear":
            # 现场按下消警键：将最近一条待确认工单标记为已联系/消警
            pending = db.list_events(status="pending", limit=1)
            if pending:
                ev = db.add_event_timeline(pending[0]["event_id"], "家庭网关本地消警", actor=f"网关 {gw_id}", detail="现场按下物理消警按键", gateway_ack="cleared")
                if ev:
                    self._emit_ws("event_updated", ev)

    def trigger_alert_and_linkage(
        self,
        dev_id: str,
        event_type: str,
        severity: str,
        summary: str,
        evidence: Dict[str, Any],
        event_id: Optional[str] = None,
        trigger_gateway: bool = True,
        actor: str = "系统规则引擎",
    ) -> Dict[str, Any]:
        ev = db.create_event(dev_id, event_type, severity, summary, evidence, event_id=event_id, actor=actor)
        self._emit_ws("event_created", ev)

        if trigger_gateway and ev.get("gateway_id"):
            gw_id = ev["gateway_id"]
            self.send_gateway_cmd(gw_id, action="alarm_on", event_id=ev["event_id"], level=severity, text=summary)
            ev2 = db.add_event_timeline(ev["event_id"], "下发家庭网关声光联动指令", actor="FastAPI 联动引擎", detail=f"目标终端 {gw_id}，等待回执", gateway_ack="sent")
            if ev2:
                ev = ev2
                self._emit_ws("event_updated", ev)
        return ev

    def send_gateway_cmd(self, gw_id: str, action: str, event_id: str = "", level: str = "critical", text: str = "") -> Dict[str, Any]:
        cmd = {
            "cmd_id": f"CMD-{uuid.uuid4().hex[:6].upper()}",
            "event_id": event_id,
            "action": action,
            "level": level,
            "text": text,
            "ts": db.now_ms(),
        }
        topic = f"yihu/gateway/{gw_id}/cmd"
        if self.connected:
            self.client.publish(topic, json.dumps(cmd, ensure_ascii=False), qos=1)
        return {"topic": topic, "cmd": cmd, "mqtt_connected": self.connected}

    def send_watch_cmd(self, dev_id: str, action: str, params: Dict[str, Any]) -> Dict[str, Any]:
        """同时向颐护智联标准 Topic 与现有腕表 OneJson Topic 发布指令，保证双模式兼容。"""
        cmd_id = f"CMD-{uuid.uuid4().hex[:6].upper()}"
        std_payload = {"cmd_id": cmd_id, "action": action, "params": params, "ts": db.now_ms()}
        std_topic = f"yihu/watch/{dev_id}/cmd"

        legacy_topic = f"$sys/{DEFAULT_PRODUCT_ID}/{dev_id}/thing/property/set"
        legacy_payload = {"id": cmd_id, "version": "1.0", "params": params}

        if self.connected:
            self.client.publish(std_topic, json.dumps(std_payload, ensure_ascii=False), qos=1)
            self.client.publish(legacy_topic, json.dumps(legacy_payload, ensure_ascii=False), qos=1)

        # 本地同步记录最新阈值，避免离线时界面不同步
        if action == "set_threshold":
            dev = db.merge_telemetry(dev_id, {"thresholds": params})
            self._emit_ws("telemetry_update", dev)

        return {"cmd_id": cmd_id, "std_topic": std_topic, "legacy_topic": legacy_topic, "mqtt_connected": self.connected}
