import asyncio
import logging
from contextlib import asynccontextmanager
from typing import Any, Dict, List, Optional, Set

from fastapi import FastAPI, HTTPException, WebSocket, WebSocketDisconnect
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel

import ai_engine
import db
from config import (
    CORS_ORIGINS,
    DEFAULT_GATEWAY_ID,
    DEFAULT_WATCH_ID,
    MQTT_HOST,
    MQTT_PORT,
    PROJECT_ROOT,
    SERVER_HOST,
    SERVER_PORT,
    get_public_config,
)
from mqtt_bridge import MqttBridge

logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(levelname)s] %(name)s: %(message)s")


class ConnectionManager:
    def __init__(self):
        self.active: Set[WebSocket] = set()

    async def connect(self, ws: WebSocket):
        await ws.accept()
        self.active.add(ws)

    def disconnect(self, ws: WebSocket):
        self.active.discard(ws)

    async def broadcast(self, message: Dict[str, Any]):
        dead = []
        for ws in list(self.active):
            try:
                await ws.send_json(message)
            except Exception:
                dead.append(ws)
        for ws in dead:
            self.active.discard(ws)


ws_manager = ConnectionManager()
mqtt_bridge = MqttBridge(broadcaster=ws_manager.broadcast)


@asynccontextmanager
async def lifespan(app: FastAPI):
    db.init_db()
    loop = asyncio.get_running_loop()
    mqtt_bridge.start(loop)
    yield
    mqtt_bridge.stop()


app = FastAPI(title="颐护智联 · AI多模态康养监测与智能联动后端", version="1.0.0", lifespan=lifespan)

app.add_middleware(
    CORSMiddleware,
    allow_origins=CORS_ORIGINS,
    allow_credentials=True,
    allow_methods=["*"],
    allow_headers=["*"],
)


class DeviceCmdReq(BaseModel):
    action: str
    params: Dict[str, Any] = {}


class EventTransitionReq(BaseModel):
    status: str  # pending | contacted | resolved | archived | false_alarm
    actor: str = "家属端"
    note: str = ""
    clear_gateway_alarm: bool = True


class SimulateEventReq(BaseModel):
    dev_id: str = DEFAULT_WATCH_ID
    event_type: str = "fall_suspected"
    summary: str = "疑似跌倒：自由落体(0.41g) → 落地冲击(1.86g) → 静止1.4s，15秒未人工取消"
    auto_gateway_ack: bool = True


@app.get("/api/health")
def api_health():
    return {
        "status": "ok",
        "mqtt_broker": f"{MQTT_HOST}:{MQTT_PORT}",
        "mqtt_connected": mqtt_bridge.connected,
        "ws_clients": len(ws_manager.active),
    }


@app.get("/api/config")
def api_config():
    """查看当前从 config.yaml 加载的脱敏运行配置。"""
    return get_public_config()


@app.get("/api/dashboard/overview")
def api_dashboard_overview():
    devices = db.list_devices()
    events = db.list_events(limit=30)
    pending_events = [e for e in events if e["status"] in ("pending", "contacted")]
    watch = next((d for d in devices if d["dev_type"] == "watch"), None)
    gateway = next((d for d in devices if d["dev_type"] == "gateway"), None)
    return {
        "online_count": sum(1 for d in devices if d["online"]),
        "total_devices": len(devices),
        "pending_event_count": len(pending_events),
        "mqtt_connected": mqtt_bridge.connected,
        "watch": watch,
        "gateway": gateway,
        "devices": devices,
        "recent_events": events[:10],
    }


@app.get("/api/devices")
def api_list_devices():
    return {"devices": db.list_devices()}


@app.get("/api/devices/{dev_id}/telemetry")
def api_device_telemetry(dev_id: str, limit: int = 50):
    return {"dev_id": dev_id, "records": db.get_telemetry_history(dev_id, limit=limit)}


@app.post("/api/devices/{dev_id}/cmd")
def api_device_cmd(dev_id: str, req: DeviceCmdReq):
    dev = db.get_device(dev_id)
    if not dev:
        raise HTTPException(status_code=404, detail="Device not found")
    if dev["dev_type"] == "gateway":
        return mqtt_bridge.send_gateway_cmd(dev_id, action=req.action, text=str(req.params.get("text", "远程自检")))
    return mqtt_bridge.send_watch_cmd(dev_id, action=req.action, params=req.params)


@app.get("/api/events")
def api_list_events(status: str = "", limit: int = 50):
    return {"events": db.list_events(status=status, limit=limit)}


@app.get("/api/events/{event_id}")
def api_get_event(event_id: str):
    ev = db.get_event(event_id)
    if not ev:
        raise HTTPException(status_code=404, detail="Event not found")
    return ev


@app.post("/api/events/{event_id}/transition")
async def api_transition_event(event_id: str, req: EventTransitionReq):
    ev = db.transition_event(event_id, status=req.status, actor=req.actor, note=req.note)
    if not ev:
        raise HTTPException(status_code=404, detail="Event not found")
    if req.clear_gateway_alarm and req.status in ("resolved", "archived", "false_alarm") and ev.get("gateway_id"):
        mqtt_bridge.send_gateway_cmd(ev["gateway_id"], action="alarm_off", event_id=event_id, text="告警已处置消警")
        ev = db.add_event_timeline(event_id, "远程下发家庭网关消警指令", actor=req.actor, detail=f"已通知 {ev['gateway_id']} 停止声光报警", gateway_ack="cleared") or ev
    await ws_manager.broadcast({"type": "event_updated", "ts": db.now_ms(), "data": ev})
    return ev


@app.post("/api/events/simulate")
async def api_simulate_event(req: SimulateEventReq):
    """无硬件/演示排练辅助接口：一键触发完整的“腕表疑似跌倒 → 网关声光联动 → 回执 → APP弹窗”闭环。"""
    ev = mqtt_bridge.trigger_alert_and_linkage(
        dev_id=req.dev_id,
        event_type=req.event_type,
        severity="critical",
        summary=req.summary,
        evidence={
            "freefall_g": 0.41,
            "impact_g": 1.86,
            "still_sec": 1.4,
            "confirm_timeout_sec": 15,
            "summary": req.summary,
        },
        trigger_gateway=True,
        actor=f"腕表 {req.dev_id} (演示触发)",
    )
    if req.auto_gateway_ack:
        gw_id = ev.get("gateway_id") or DEFAULT_GATEWAY_ID
        db.set_device_online(gw_id, True, dev_type="gateway")
        ev2 = db.add_event_timeline(
            ev["event_id"],
            "家庭网关回执：executed",
            actor=f"网关 {gw_id}",
            detail="警示灯闪烁 + 蜂鸣器报警已启动（模拟回执）",
            gateway_ack="executed",
        )
        if ev2:
            ev = ev2
            await ws_manager.broadcast({"type": "gateway_ack", "ts": db.now_ms(), "data": {"gateway_id": gw_id, "event": ev}})
    return ev


@app.get("/api/ai/baseline/{dev_id}")
def api_ai_baseline(dev_id: str):
    return ai_engine.compute_personal_baseline(dev_id)


class AiGenerateReq(BaseModel):
    dev_id: str = DEFAULT_WATCH_ID
    focus: str = "daily"  # daily | weekly | sleep | fall_review
    question: str = ""


@app.get("/api/ai/report/{dev_id}")
def api_ai_report(dev_id: str, period: str = "daily"):
    return ai_engine.generate_care_report(dev_id, period=period)


@app.post("/api/ai/generate")
def api_ai_generate(req: AiGenerateReq):
    """按专项主题与家属自定义问题，即时生成结构化 AI 康养报告。"""
    return ai_engine.generate_custom_ai_report(req.dev_id, focus=req.focus, question=req.question)


@app.websocket("/ws/realtime")
async def ws_realtime(ws: WebSocket):
    await ws_manager.connect(ws)
    try:
        # 首次连接立即推送一次当前概览快照
        await ws.send_json({"type": "snapshot", "ts": db.now_ms(), "data": api_dashboard_overview()})
        while True:
            await ws.receive_text()
    except WebSocketDisconnect:
        ws_manager.disconnect(ws)
    except Exception:
        ws_manager.disconnect(ws)


@app.get("/")
def api_root():
    return {
        "service": "颐护智联 · AI 多模态康养监测与智能联动后端",
        "frontend": "app-uniapp (Uni-app Vue 3)",
        "docs": "/docs",
        "health": "/api/health",
        "ws": "/ws/realtime",
    }


if __name__ == "__main__":
    import uvicorn

    uvicorn.run("app:app", host=SERVER_HOST, port=SERVER_PORT, reload=False)
