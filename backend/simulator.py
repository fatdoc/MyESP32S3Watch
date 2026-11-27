"""
《颐护智联》双硬件 MQTT 模拟器（同时模拟：自研腕表 + 家庭应急联动网关）

用法：
  python3 backend/simulator.py              # 默认连接 127.0.0.1:1883 的 EMQX
  python3 backend/simulator.py --fall       # 启动后 3 秒自动触发一次“疑似跌倒”全链路演练
"""
import argparse
import json
import random
import time

import paho.mqtt.client as mqtt

from config import DEFAULT_GATEWAY_ID, DEFAULT_WATCH_ID, MQTT_HOST, MQTT_PORT


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default=MQTT_HOST)
    parser.add_argument("--port", type=int, default=MQTT_PORT)
    parser.add_argument("--watch", default=DEFAULT_WATCH_ID)
    parser.add_argument("--gateway", default=DEFAULT_GATEWAY_ID)
    parser.add_argument("--fall", action="store_true", help="3 秒后自动触发一次疑似跌倒演示")
    args = parser.parse_args()

    cli = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="yihu-hw-simulator")
    cli.will_set(f"yihu/status/{args.watch}", json.dumps({"online": False, "reason": "lwt"}), qos=1, retain=True)

    def on_connect(client, userdata, flags, reason_code, properties=None):
        print(f"[SIM] 已连接 EMQX {args.host}:{args.port} (code={reason_code})")
        client.publish(f"yihu/status/{args.watch}", json.dumps({"online": True, "fw": "1.0.7", "ip": "192.168.1.50"}), qos=1, retain=True)
        client.publish(f"yihu/status/{args.gateway}", json.dumps({"online": True, "fw": "1.0.0", "ip": "192.168.1.51"}), qos=1, retain=True)
        client.subscribe(f"yihu/watch/{args.watch}/cmd", qos=1)
        client.subscribe(f"yihu/gateway/{args.gateway}/cmd", qos=1)

    def on_message(client, userdata, msg):
        data = json.loads(msg.payload.decode("utf-8", errors="ignore"))
        print(f"[SIM] 收到指令 topic={msg.topic} payload={data}")
        if msg.topic == f"yihu/gateway/{args.gateway}/cmd":
            action = data.get("action")
            ack = {
                "cmd_id": data.get("cmd_id"),
                "event_id": data.get("event_id"),
                "status": "cleared" if action == "alarm_off" else "executed",
                "detail": "模拟网关：已关闭声光报警" if action == "alarm_off" else "模拟网关：红灯闪烁 + 蜂鸣器鸣响",
                "ts": int(time.time() * 1000),
            }
            time.sleep(0.3)
            client.publish(f"yihu/gateway/{args.gateway}/ack", json.dumps(ack, ensure_ascii=False), qos=1)
            print(f"[SIM] 家庭网关已回执 -> {ack}")

    cli.on_connect = on_connect
    cli.on_message = on_message
    cli.connect(args.host, args.port, keepalive=60)
    cli.loop_start()

    steps = 3300
    tick = 0
    try:
        while True:
            tick += 1
            steps += random.randint(0, 8)
            telemetry = {
                "msg_id": str(tick),
                "ts": int(time.time() * 1000),
                "heart_rate": random.randint(70, 82),
                "spo2": random.randint(96, 99),
                "body_temp": round(random.uniform(36.3, 36.7), 1),
                "body_humidity": round(random.uniform(48.0, 56.0), 1),
                "step_count": steps,
                "sleep_minutes": 430,
                "deep_sleep_minutes": 118,
                "battery_percent": 86,
                "quality": "good",
                "sensors_ok": {"max30102": True, "mpu6050": True, "aht20": True, "rtc": True},
            }
            cli.publish(f"yihu/watch/{args.watch}/telemetry", json.dumps(telemetry), qos=1)
            print(f"[SIM] 腕表上报 #{tick}: HR={telemetry['heart_rate']} SpO2={telemetry['spo2']}% Steps={steps}")

            if args.fall and tick == 2:
                ev = {
                    "type": "fall_suspected",
                    "stage": "escalated",
                    "severity": "critical",
                    "ts": int(time.time() * 1000),
                    "evidence": {
                        "freefall_g": 0.42,
                        "impact_g": 1.89,
                        "still_sec": 1.3,
                        "confirm_timeout_sec": 15,
                        "summary": "自由落体(0.42g) → 落地冲击(1.89g) → 静止1.3s，15秒未人工取消",
                    },
                }
                cli.publish(f"yihu/watch/{args.watch}/event", json.dumps(ev, ensure_ascii=False), qos=1)
                print("[SIM] >>> 已触发【疑似跌倒】事件！")

            time.sleep(3)
    except KeyboardInterrupt:
        cli.loop_stop()
        cli.disconnect()


if __name__ == "__main__":
    main()
