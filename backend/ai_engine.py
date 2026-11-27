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
