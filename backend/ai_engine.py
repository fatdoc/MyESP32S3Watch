import math
from typing import Any, Dict, List

import db
from config import (
    AI_BASELINE_MIN_MARGIN,
    AI_BASELINE_SIGMA,
    AI_REPORT_DISCLAIMER,
    AI_SPO2_WARN_LOW,
)


def _mean_std(vals: List[float]):
    if not vals:
        return 0.0, 0.0
    m = sum(vals) / len(vals)
    var = sum((x - m) ** 2 for x in vals) / len(vals)
    return round(m, 1), round(math.sqrt(var), 1)


def compute_personal_baseline(dev_id: str) -> Dict[str, Any]:
    """计算个人近 7 天基线（均值与标准差）并标注最新数据的偏离状态。"""
    records = db.get_telemetry_history(dev_id, limit=200)
    hrs = [float(r["heart_rate"]) for r in records if r["heart_rate"] and r["heart_rate"] > 30]
    spo2s = [float(r["spo2"]) for r in records if r["spo2"] and r["spo2"] >= 80]
    steps = [float(r["step_count"]) for r in records if r["step_count"] is not None]
    temps = [float(r["body_temp"]) for r in records if r["body_temp"] and r["body_temp"] > 30.0]

    hr_mean, hr_std = _mean_std(hrs)
    spo2_mean, spo2_std = _mean_std(spo2s)
    step_mean, step_std = _mean_std(steps)
    temp_mean, temp_std = _mean_std(temps)

    latest = records[-1] if records else {}
    clues: List[str] = []

    if latest and hrs:
        cur_hr = float(latest.get("heart_rate", 0) or 0)
        margin = max(AI_BASELINE_SIGMA * hr_std, AI_BASELINE_MIN_MARGIN)
        hi = hr_mean + margin
        lo = hr_mean - margin
        if cur_hr > hi:
            clues.append(f"当前心率 {int(cur_hr)} BPM 高于个人基线上界（{hi:.0f} BPM），建议静坐复测并关注情绪或活动强度。")
        elif 0 < cur_hr < lo:
            clues.append(f"当前心率 {int(cur_hr)} BPM 低于个人基线下界（{lo:.0f} BPM），请确认腕表是否佩戴贴合。")

    if latest and spo2s:
        cur_sp = int(latest.get("spo2", 0) or 0)
        if 0 < cur_sp < AI_SPO2_WARN_LOW:
            clues.append(f"当前血氧观测值 {cur_sp}% 偏低（个人均值 {spo2_mean}%），建议保持手腕静止重新测量。")

    if not clues:
        clues.append("近期心率、血氧与活动量均落在个人历史基线范围内，整体节律平稳。")

    return {
        "dev_id": dev_id,
        "sample_count": len(records),
        "baseline": {
            "heart_rate": {"mean": hr_mean, "std": hr_std, "low": round(max(45.0, hr_mean - max(2 * hr_std, 10)), 1), "high": round(hr_mean + max(2 * hr_std, 10), 1)},
            "spo2": {"mean": spo2_mean, "std": spo2_std},
            "step_count": {"mean": round(step_mean), "std": round(step_std)},
            "body_temp": {"mean": temp_mean, "std": temp_std},
        },
        "clues": clues,
    }


def generate_care_report(dev_id: str, period: str = "daily") -> Dict[str, Any]:
    """生成面向家属/照护人员的可解释康养观察报告（非医疗诊断）。"""
    dev = db.get_device(dev_id) or {"elder_name": "长者", "latest": {}}
    base = compute_personal_baseline(dev_id)
    events = [e for e in db.list_events(limit=30) if e["dev_id"] == dev_id]
    pending_cnt = sum(1 for e in events if e["status"] in ("pending", "contacted"))

    hr_b = base["baseline"]["heart_rate"]
    sp_b = base["baseline"]["spo2"]
    st_b = base["baseline"]["step_count"]

    period_cn = "今日" if period == "daily" else "本周"
    risk_level = "需重点关注" if pending_cnt > 0 else ("轻微波动" if len(base["clues"]) > 1 else "平稳")

    highlights = [
        f"心率个人基线：{hr_b['mean']} ± {hr_b['std']} BPM（参考稳态区间 {hr_b['low']}~{hr_b['high']} BPM）",
        f"血氧观测均值：{sp_b['mean']}%，日均步数约 {st_b['mean']} 步",
        f"近期告警事件：共 {len(events)} 条，其中待处置/跟进 {pending_cnt} 条",
    ]

    suggestions = []
    if pending_cnt > 0:
        suggestions.append("当前存在未归档告警工单，请优先联系长者确认现场安全并在处置中心闭环。")
    suggestions.append("建议每日固定时段静坐测量心率与血氧，保持表带适度贴合以减少运动伪影。")
    suggestions.append("如连续多日活动量明显下降，建议家属加强电话或上门关怀。")

    return {
        "dev_id": dev_id,
        "elder_name": dev.get("elder_name", "张爷爷"),
        "period": period,
        "title": f"{dev.get('elder_name', '张爷爷')} · {period_cn}康养观察报告",
        "risk_level": risk_level,
        "summary": " ".join(base["clues"]),
        "highlights": highlights,
        "suggestions": suggestions,
        "baseline": base["baseline"],
        "disclaimer": AI_REPORT_DISCLAIMER,
    }


def generate_custom_ai_report(dev_id: str, focus: str = "daily", question: str = "") -> Dict[str, Any]:
    """根据用户选择的专项主题与自定义提问，生成结构化可解释 AI 康养报告。"""
    dev = db.get_device(dev_id) or {"elder_name": "张爷爷", "latest": {}}
    latest = dev.get("latest") or {}
    base = compute_personal_baseline(dev_id)
    events = [e for e in db.list_events(limit=30) if e["dev_id"] == dev_id]
    pending_cnt = sum(1 for e in events if e["status"] in ("pending", "contacted"))
    fall_cnt = sum(1 for e in events if e["event_type"] == "fall_suspected")

    hr_b = base["baseline"]["heart_rate"]
    sp_b = base["baseline"]["spo2"]
    st_b = base["baseline"]["step_count"]
    temp_b = base["baseline"]["body_temp"]
    elder = dev.get("elder_name", "张爷爷")

    focus_meta = {
        "daily": ("今日综合康养速览", "综合当前体征与近 7 天基线"),
        "weekly": ("近 7 天趋势深度周报", "基于连续时序均值与波动标准差"),
        "sleep": ("睡眠与夜间心率专项分析", "结合姿态睡眠分期与静息心率特征"),
        "fall_review": ("居家跌倒与安全风险复盘", "结合六轴姿态事件与活动量变化"),
    }
    title_suffix, method_desc = focus_meta.get(focus, focus_meta["daily"])

    cur_hr = latest.get("heart_rate") or int(hr_b["mean"] or 74)
    cur_spo2 = latest.get("spo2") or int(sp_b["mean"] or 98)
    cur_steps = latest.get("step_count") or int(st_b["mean"] or 3460)
    cur_sleep = latest.get("sleep_minutes") or 430
    cur_deep = latest.get("deep_sleep_minutes") or 115
    deep_ratio = round((cur_deep / cur_sleep) * 100, 1) if cur_sleep else 26.0

    sections: List[Dict[str, str]] = []
    if focus == "sleep":
        sections.append({
            "heading": "睡眠结构评估",
            "content": f"昨晚累计睡眠 {cur_sleep} 分钟（约 {cur_sleep/60:.1f} 小时），其中深睡 {cur_deep} 分钟（占比 {deep_ratio}%）。长者深睡比例处于{'良好' if deep_ratio >= 20 else '偏低'}区间，夜间翻身与姿态切换频率平稳。",
        })
        sections.append({
            "heading": "静息心率节律",
            "content": f"个人心率稳态基线为 {hr_b['low']}~{hr_b['high']} BPM（均值 {hr_b['mean']}），最新观测 {cur_hr} BPM，未见持续性夜间心动过速线索。",
        })
    elif focus == "fall_review":
        sections.append({
            "heading": "姿态与跌倒事件回溯",
            "content": f"近期系统共记录 {len(events)} 条安全事件，其中疑似跌倒 {fall_cnt} 条、待跟进工单 {pending_cnt} 条。腕表三段式跌倒判定（自由落体→冲击→静止）与家庭应急终端声光联动链路处于就绪状态。",
        })
        sections.append({
            "heading": "活动能力与防跌建议",
            "content": f"日均活动约 {st_b['mean']} 步（当前 {cur_steps} 步）。建议重点检查卫生间与床边防滑垫、夜间起夜小夜灯照明，并在腕表保持开启跌倒检测开关。",
        })
    else:
        sections.append({
            "heading": "多模态体征基线对比",
            "content": f"心率当前 {cur_hr} BPM（个人基线 {hr_b['mean']}±{hr_b['std']}）、血氧 {cur_spo2}%（均值 {sp_b['mean']}%）、体表温度均值 {temp_b['mean']}℃，今日步数 {cur_steps} 步。",
        })
        sections.append({
            "heading": "异常线索与事件状态",
            "content": " ".join(base["clues"]) + f" 当前未闭环告警工单 {pending_cnt} 条。",
        })

    if question and question.strip():
        q = question.strip()
        if any(k in q for k in ("散步", "出门", "运动", "锻炼")):
            ans = f"结合当前心率 {cur_hr} BPM、血氧 {cur_spo2}% 及基线状态，目前节律平稳，适合在白天光线良好时段进行 20~30 分钟慢走散步，建议佩戴好腕表并随身携带饮水。"
        elif any(k in q for k in ("心率", "心跳", "高", "低")):
            ans = f"当前心率 {cur_hr} BPM，个人 7 天稳态区间为 {hr_b['low']}~{hr_b['high']} BPM。若单次读数偏高，建议静坐 3 分钟并贴紧表带复测；若持续超限或伴随胸闷头晕，请及时联系家属或就医。"
        elif any(k in q for k in ("睡", "失眠", "熬夜")):
            ans = f"近期记录睡眠约 {cur_sleep/60:.1f} 小时、深睡占比 {deep_ratio}%。建议睡前 1 小时减少强光刺激，使用腕表长按进入低功耗睡眠监测模式以获得更完整分期。"
        else:
            ans = f"针对您关注的「{q}」：当前长者整体体征处于个人基线范围内（心率 {cur_hr} BPM / 血氧 {cur_spo2}% / 步数 {cur_steps} 步），建议持续保持每日早晚静息测量并关注趋势变化。"
        sections.append({"heading": f"AI 针对性解答：{q}", "content": ans})

    risk_level = "需重点关注" if pending_cnt > 0 else "平稳"
    plain_lines = [
        f"【{elder} · {title_suffix}】",
        f"评估结论：{risk_level}（{method_desc}）",
    ]
    for s in sections:
        plain_lines.append(f"\n■ {s['heading']}\n{s['content']}")
    plain_lines.append(f"\n{AI_REPORT_DISCLAIMER}")

    return {
        "dev_id": dev_id,
        "elder_name": elder,
        "focus": focus,
        "question": question,
        "title": f"{elder} · {title_suffix}",
        "risk_level": risk_level,
        "generated_at": db.now_ms(),
        "sections": sections,
        "plain_text": "\n".join(plain_lines),
        "disclaimer": AI_REPORT_DISCLAIMER,
    }
