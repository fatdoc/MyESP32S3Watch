# 颐护智联 · AI 多模态康养监测与智能联动平台（软件侧 README）

> 面向世界职业院校技能大赛《颐护智联》项目，基于原有 ESP32-S3 自研腕表扩展的 **Wi-Fi 局域网 EMQX + Python FastAPI + AI 个人基线引擎 + 移动端/康养大屏** 一体化软件后端与前端原型。

---

## 1. 系统架构与核心能力

```text
ESP32-S3 自研腕表 ──┐
                    ├──(Wi-Fi 局域网 MQTT:1883)──▶ 本地 EMQX Broker ◀──(MQTT)── FastAPI 后端 (backend/)
家庭应急联动终端 ────┘                                                                │
                                                                         REST API + WebSocket
                                                                                      ▼
                                                                      家属移动端 / 康养驾驶舱大屏
                                                                     (web/yihu.html 或自研 APP)
```

- **双协议兼容**：同时支持《颐护智联》标准 Topic（`yihu/watch/...`、`yihu/gateway/...`）和原有腕表固件的 OneJson Topic（`$sys/+/+/thing/property/post`），腕表只需改 Broker IP 即可直连。
- **双硬件联动闭环**：收到腕表疑似跌倒/体征超限事件 → 自动创建工单 → 向家庭应急终端下发声光报警指令 → 接收网关 `executed` 回执 → WebSocket 毫秒级推送给 APP/大屏 → 家属处置并远程消警归档。
- **AI 健康趋势与可解释报告**：基于 SQLite 历史时序计算个人近 7 天均值/标准差基线，自动生成带风险线索与非医疗声明的《康养观察日报/周报》。
- **内置硬件模拟器**：无需等待真实腕表与家庭网关，单机即可完整演练体征上报、疑似跌倒触发、网关回执与 LWT 掉线检测。

---

## 2. 目录结构

```text
├── docs/
│   └── PROTOCOL_AND_API.md       # MQTT Topic、Payload、REST API 与 WebSocket 完整协议文档
├── backend/
│   ├── app.py                    # FastAPI 主入口（REST API + /ws/realtime + 静态托管 web/）
│   ├── mqtt_bridge.py            # EMQX 双向桥接器（兼容 OneJson 与颐护智联双协议）
│   ├── db.py                     # SQLite 持久化（devices / telemetry / alert_events / timelines）
│   ├── ai_engine.py              # AI 个人基线统计与可解释康养日报/周报引擎
│   ├── simulator.py              # 双硬件 MQTT 模拟器（模拟腕表 + 家庭应急联动终端）
│   ├── config.yaml               # 统一 YAML 配置文件（服务/EMQX/设备/阈值/AI 参数）
│   ├── config.py                 # YAML 配置加载器（支持环境变量覆盖）
│   └── requirements.txt          # Python 依赖清单
├── web/
│   ├── yihu.html                 # 局域网版《颐护智联》移动端 + 康养驾驶舱双视角原型
│   └── index.html                # 原有 OneNET 静态设备管理台（保留未改动）
└── MyESP32S3Watch_Architecture.html  # 固件与系统工程级架构认知手册
```

---

## 3. 快速启动指南

### 3.1 安装 Python 依赖（Python 3.10+）
```bash
pip install -r backend/requirements.txt
```

### 3.2 启动 FastAPI 后端（自动读取 `backend/config.yaml`）
```bash
PYTHONPATH=backend python3 backend/app.py
```
启动后访问：
- **移动端 / 康养驾驶舱原型**：`http://localhost:8099/yihu.html`（右上角可一键切换「📱 移动端视角」和「🖥️ 康养驾驶舱」）
- **Swagger 交互式 API 文档**：`http://localhost:8099/docs`
- **当前生效配置检查**：`http://localhost:8099/api/config`
- **WebSocket 实时推送**：`ws://localhost:8099/ws/realtime`

> 修改端口或 EMQX 地址，直接编辑 `backend/config.yaml` 后重启即可。

### 3.3 搭配本地 EMQX 与双硬件模拟器联调
1. 在电脑启动本地 **EMQX**（监听 `1883` 端口，局域网联调阶段开启允许匿名登录）。
2. 新开一个终端运行模拟器：
   ```bash
   PYTHONPATH=backend python3 backend/simulator.py --fall
   ```
   模拟器会自动上线腕表 `ESP32S3Watch` 与家庭网关 `GW-HOME-01`，每 3 秒上报实时体征，并在第 6 秒自动触发一次【疑似跌倒】事件，演示全链路声光联动与回执。

### 3.4 接入真实 ESP32-S3 腕表（最小改动）
只需修改固件两处配置后重新烧录（`idf.py app-flash`）：
1. `main/Inc/platform_config.h`：将 `IOT_MQTT_HOST` 改为你电脑的局域网 IP（端口保持 `1883`）。
2. `main/Inc/device_config.h`：填写 `IOT_PRODUCT_ID="watch"`、`IOT_DEVICE_NAME="ESP32S3Watch"`，以及一段合法 Base64 占位给 `IOT_DEVICE_KEY`（如 `"MTIzNDU2Nzg="`）。

---

## 4. 环境变量配置

| 变量名 | 默认值 | 说明 |
|---|---|---|
| `YIHU_MQTT_HOST` | `127.0.0.1` | EMQX Broker 地址 |
| `YIHU_MQTT_PORT` | `1883` | EMQX TCP 端口 |
| `YIHU_MQTT_USER` | `""` | EMQX 用户名（匿名时留空） |
| `YIHU_MQTT_PASS` | `""` | EMQX 密码 |
| `YIHU_DB_PATH` | `backend/yihu_watch.db` | SQLite 数据库文件路径 |

---

## 5. 声明
本系统定位于居家康养辅助观察与异常应急联动，所有生理趋势与 AI 观察报告均不构成医疗诊断依据。
