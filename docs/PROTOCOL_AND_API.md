# 《颐护智联》通信协议与前后端接口文档（v1.0）

> 适用范围：ESP32-S3 自研腕表（选手二）、家庭应急联动终端/网关（选手四）、Python FastAPI 后端与 AI 引擎（选手三）、移动端 APP 与 Web 康养大屏。
> 架构：Wi-Fi 局域网 + 本地 EMQX Broker (TCP 1883) + FastAPI (HTTP 8000 / WebSocket)。

---

## 一、EMQX 局域网 MQTT 通信协议

### 1.1 连接参数约定
- **Broker 地址**：电脑局域网固定 IP（示例 `192.168.1.100`），端口 `1883`（明文 MQTT）。
- **鉴权**：局域网联调阶段 EMQX 开启「允许匿名登录」，正式答辩可统一开启 `username/password`。
- **遗嘱消息（LWT，强烈建议配置）**：
  - Topic：`yihu/status/{dev_id}`
  - Payload：`{"online": false, "reason": "lwt"}`
  - QoS：`1`，Retain：`true`
  - 设备上线连接成功后立即向同一 Topic 发布 `{"online": true, "fw": "1.0.7", "ip": "192.168.1.50"}`（Retain=`true`）。

### 1.2 Topic 规范（双模式兼容）

后端同时兼容 **模式 A（现有腕表零改协议）** 与 **模式 B（颐护智联标准协议）**：

| 设备 | 方向 | 模式 B：颐护智联标准 Topic（推荐） | 模式 A：兼容现有腕表固件 Topic |
|---|---|---|---|
| **腕表** | 上报体征 | `yihu/watch/{dev_id}/telemetry` | `$sys/{pid}/{dev_id}/thing/property/post` |
| **腕表** | 上报事件（跌倒/SOS） | `yihu/watch/{dev_id}/event` | （同上或新增 `event` 字段） |
| **腕表** | 接收指令/阈值 | `yihu/watch/{dev_id}/cmd` | `$sys/{pid}/{dev_id}/thing/property/set` |
| **腕表** | 指令执行回执 | `yihu/watch/{dev_id}/ack` | `$sys/{pid}/{dev_id}/thing/property/set_reply` |
| **家庭网关** | 接收联动报警指令 | `yihu/gateway/{gw_id}/cmd` | — |
| **家庭网关** | 上报联动执行回执 | `yihu/gateway/{gw_id}/ack` | — |
| **家庭网关** | 上报本地 SOS / 消警 | `yihu/gateway/{gw_id}/event` | — |
| **全部设备** | 上下线心跳/遗嘱 | `yihu/status/{dev_id}` | — |

---

### 1.3 MQTT Payload JSON 契约

#### (1) 腕表体征上报（`yihu/watch/{dev_id}/telemetry`）
```json
{
  "msg_id": "1001",
  "ts": 1764215000000,
  "heart_rate": 76,
  "spo2": 98,
  "body_temp": 36.5,
  "body_humidity": 52.0,
  "step_count": 3286,
  "sleep_minutes": 430,
  "deep_sleep_minutes": 115,
  "battery_percent": 86,
  "quality": "good",
  "sensors_ok": {
    "max30102": true,
    "mpu6050": true,
    "aht20": true,
    "rtc": true
  },
  "thresholds": {
    "hr_high": 120,
    "hr_low": 50,
    "spo2_low": 92,
    "temp_high": 37.5,
    "temp_low": 35.0
  }
}
```
> 注：兼容模式 A 下，后端自动解析 OneJson 格式 `{"id":"1","version":"1.0","params":{"heart_rate":{"value":76},...}}` 并增量合并到同一设备模型中（不覆盖缺失字段）。

#### (2) 腕表异常事件上报（`yihu/watch/{dev_id}/event`）
```json
{
  "event_id": "EVT-20261127-001",
  "type": "fall_suspected",
  "stage": "escalated",
  "severity": "critical",
  "ts": 1764215012000,
  "evidence": {
    "freefall_g": 0.42,
    "impact_g": 1.88,
    "still_sec": 1.2,
    "confirm_timeout_sec": 15,
    "summary": "自由落体(0.42g) → 落地冲击(1.88g) → 静止1.2s，15秒未人工取消"
  }
}
```
- `type` 枚举：`fall_suspected`（疑似跌倒）、`sos`（腕表主动求助）、`hr_abnormal`（心率异常）、`spo2_low`（血氧偏低）、`sensor_fault`（传感器掉线）。
- `stage` 枚举：`local_confirm`（本地倒计时确认中）、`canceled`（长者已取消误报）、`escalated`（超时升级，触发家庭网关 + APP 告警）。

#### (3) 后端下发家庭网关声光联动（`yihu/gateway/{gw_id}/cmd`）
```json
{
  "cmd_id": "CMD-9001",
  "event_id": "EVT-20261127-001",
  "action": "alarm_on",
  "level": "critical",
  "text": "张爷爷疑似跌倒，请立即查看",
  "ts": 1764215012500
}
```
- `action` 枚举：`alarm_on`（开启声光警报）、`alarm_off`（关闭警报/消警）、`self_test`（蜂鸣器+指示灯自检）。

#### (4) 家庭网关回执（`yihu/gateway/{gw_id}/ack`）
```json
{
  "cmd_id": "CMD-9001",
  "event_id": "EVT-20261127-001",
  "status": "executed",
  "detail": "red_led_blink + buzzer_on",
  "ts": 1764215012800
}
```

#### (5) 家庭网关本地 SOS / 消警按键事件（`yihu/gateway/{gw_id}/event`）
```json
{
  "event_id": "EVT-GW-002",
  "type": "gw_sos",
  "ts": 1764215099000,
  "detail": "物理SOS按键触发"
}
```
- `type` 枚举：`gw_sos`（家庭终端一键求助）、`gw_ack_clear`（现场人员按下物理消警键）。

---

## 二、FastAPI REST API 规范（供 APP 与康养大屏调用）

Base URL：`http://<电脑局域网IP>:8000`

### 2.1 驾驶舱与设备总览
| 方法 | 路径 | 说明 |
|---|---|---|
| `GET` | `/api/health` | 后端与 EMQX 连接健康检查 |
| `GET` | `/api/dashboard/overview` | 康养驾驶舱聚合数据（在线设备数、最新体征、未处理事件数、家庭网关状态） |
| `GET` | `/api/devices` | 获取所有绑定设备（腕表 + 家庭网关）实时状态、电量、传感器自检结果 |
| `GET` | `/api/devices/{dev_id}/telemetry?limit=50` | 获取指定设备历史时序体征（用于趋势折线图与 7 天基线对比） |
| `POST` | `/api/devices/{dev_id}/cmd` | 下发控制指令（改阈值 / 推送文字关怀 / 触发网关声光或自检） |

`POST /api/devices/{dev_id}/cmd` 请求体示例：
```json
{
  "action": "set_threshold",
  "params": {
    "hr_high": 125,
    "hr_low": 50,
    "spo2_low": 92
  }
}
```
> 推送文字关怀：`{"action": "push_msg", "params": {"message": "爷爷记得吃降压药"}}`
> 家庭网关自检：`{"action": "self_test", "params": {}}`

### 2.2 事件工单闭环（核心）
状态机：`pending`（待确认）→ `contacted`（已联系）→ `resolved`（已处理）→ `archived`（已归档） / `false_alarm`（误报取消）

| 方法 | 路径 | 说明 |
|---|---|---|
| `GET` | `/api/events?status=&limit=50` | 查询异常事件列表（按时间倒序，含网关回执状态） |
| `GET` | `/api/events/{event_id}` | 查询单个事件详情 + 完整全链路时间线 `timeline[]` |
| `POST` | `/api/events/{event_id}/transition` | 推进事件处置状态；若传 `clear_gateway_alarm: true`，自动向家庭网关下发 `alarm_off` |
| `POST` | `/api/events/simulate` | （演示辅助）手动触发一条测试事件（仅用于无硬件时演练） |

`POST /api/events/{event_id}/transition` 请求体示例：
```json
{
  "status": "resolved",
  "actor": "家属-张女士",
  "note": "已电话联系确认安全，误触导致",
  "clear_gateway_alarm": true
}
```

### 2.3 AI 健康趋势分析与观察报告
| 方法 | 路径 | 说明 |
|---|---|---|
| `GET` | `/api/ai/baseline/{dev_id}` | 获取个人近 7 天心率/血氧/步数基线（均值、标准差、异常偏离标注） |
| `GET` | `/api/ai/report/{dev_id}?period=daily` | 生成面向家属的可解释《康养观察日报/周报》（含趋势变化、风险线索、非医疗声明） |

---

## 三、WebSocket 实时推送协议

连接地址：`ws://<电脑局域网IP>:8000/ws/realtime`

后端在收到任何 MQTT 消息或工单变更时，向所有在线 APP 和大屏客户端广播 JSON 帧：

```json
{
  "type": "telemetry_update | event_created | event_updated | gateway_ack | device_status",
  "ts": 1764215012800,
  "data": { ... }
}
```

- `telemetry_update`：腕表最新体征与信号质量，前端直接更新卡片和实时折线。
- `event_created`：发生疑似跌倒/SOS/体征超限，APP 立即弹出紧急告警弹窗并播报提示音。
- `gateway_ack`：家庭网关回传“警灯与蜂鸣器已启动”，大屏和 APP 同步点亮“家庭终端已响应”徽章。
- `event_updated`：任一端确认/消警/归档后，其余客户端实时同步状态。
- `device_status`：设备上线/掉线（LWT 触发），实时提示故障定位。
