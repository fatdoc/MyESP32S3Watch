# -*- coding: utf-8 -*-
"""
把 wallpaper_all/*.bin（72 张，280x240 的 MJP1）打包成网页用的数据：

    wpindex.js          全部壁纸的元数据 + 缩略图（首屏加载，约 0.15MB）
    wpdata/<id>.js       每张壁纸一个包（0.2~1.6MB），用到哪张才注入哪张，
                        用完就从内存里删掉 —— 手机端峰值只占一张，避免 OOM

用法：
    python tool/build_web_library.py
    python tool/build_web_library.py --thumb-width 104
"""

import argparse
import base64
import io
import os
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN_DIR = os.path.join(ROOT, "wallpaper_all")
OUT_INDEX = os.path.join(ROOT, "web", "wpindex.js")
OUT_DATA = os.path.join(ROOT, "web", "wpdata")

HEADER = struct.Struct("<4sHHHHHHIIII")
CATS = ["clear", "cloudy", "fog", "haze", "night", "overcast", "snow", "flower"]
CAT_CN = {"clear": "晴空", "cloudy": "多云", "fog": "雾",
          "haze": "雾霾", "night": "夜色", "overcast": "阴天",
          "snow": "雪景", "flower": "花朵"}

# 中文名：文件名 → 名字 的精确映射（想改就改这里，然后重跑）
# 注意是「按文件名」不是「按顺序」，缺编号（如 clear_13）也不会错位。
NAMES = {
    "clear": {
        "clear_01": "海滩地平线", "clear_02": "尼亚加拉", "clear_03": "海蚀崖",
        "clear_04": "樱花", "clear_05": "蜂鸟", "clear_06": "山涧瀑布",
        "clear_07": "湖上小舟", "clear_08": "碧海小岛", "clear_09": "青翠丘陵",
        "clear_10": "海面波光", "clear_11": "翡翠浅滩", "clear_12": "礁石海岸",
        "clear_13": "海鸥夕照", "clear_14": "沙滩航拍", "clear_15": "向日葵田",
        "clear_16": "海滩浪花", "clear_17": "飞瀑", "clear_18": "静谧海湾",
        "clear_19": "远山海湾",
    },
    "cloudy": {
        "cloudy_01": "积云", "cloudy_02": "厚重云层", "cloudy_03": "蓝天白云",
        "cloudy_04": "湖上帆船", "cloudy_05": "白色花丛", "cloudy_06": "草原山谷",
        "cloudy_07": "秋色湖面", "cloudy_08": "紫红晚霞", "cloudy_09": "山丘白云",
        "cloudy_10": "云海", "cloudy_11": "浪花", "cloudy_12": "山谷湖",
        "cloudy_13": "草原丘陵", "cloudy_14": "旷野公路", "cloudy_15": "山谷河流",
        "cloudy_16": "金色晚霞", "cloudy_17": "阴沉海面", "cloudy_18": "湖湾",
    },
    "fog": {"fog_01": "云雾青山", "fog_02": "雾中杉林", "fog_03": "雾漫山坡",
            "fog_04": "雾中密林", "fog_05": "雾中塔楼", "fog_06": "浓雾"},
    "haze": {"haze_01": "雾里城市"},
    "night": {
        "night_01": "星夜山湖", "night_02": "霓虹散景", "night_03": "极光",
        "night_04": "山脊银河", "night_05": "城市夜景", "night_06": "篝火",
        "night_07": "富士暮色", "night_08": "暮色云海", "night_09": "城市车流",
        "night_10": "一轮月", "night_11": "红灯笼", "night_12": "暮色熔金",
        "night_13": "水城夜色", "night_14": "城市楼群", "night_15": "月穿云",
        "night_16": "星轨", "night_17": "黑胶唱片", "night_18": "磁带随身听",
        "night_19": "唱针特写", "night_20": "唱片与咖啡",
    },
    "overcast": {"overcast_01": "水下阳光", "overcast_02": "彩色布片", "overcast_03": "阴天云层",
                 "overcast_04": "阴天草原", "overcast_05": "阴天原野", "overcast_06": "风力发电机",
                 "overcast_07": "输电铁塔", "overcast_08": "阴雨山路"},
    "snow": {"snow_01": "飘雪庭院", "snow_02": "雪枝黑水", "snow_03": "雪中林海",
             "snow_04": "雪夜亭台", "snow_05": "雪夜路灯"},
    "flower": {"flower_01": "月下昙花", "flower_02": "紫郁金香", "flower_03": "粉樱晴空",
               "flower_04": "樱花映蓝", "flower_05": "樱花特写", "flower_06": "桃花春雨"},
}

FFMPEG_CANDIDATES = [
    os.environ.get("FFMPEG"),   # 需要固定路径时设置这个环境变量
    "ffmpeg",
]


def find_ffmpeg():
    for c in FFMPEG_CANDIDATES:
        if not c:
            continue
        if os.path.sep in c and not os.path.exists(c):
            continue
        try:
            if subprocess.run([c, "-version"], capture_output=True, timeout=15).returncode == 0:
                return c
        except Exception:
            continue
    return None


def read_first_frame(path):
    data = open(path, "rb").read()
    if len(data) < HEADER.size + 4:
        raise RuntimeError(f"{path} 太小")
    h = HEADER.unpack(data[:HEADER.size])
    if h[0] != b"MJP1":
        raise RuntimeError(f"{path} 不是 MJP1")
    ln = struct.unpack("<I", data[HEADER.size:HEADER.size + 4])[0]
    jpeg = data[HEADER.size + 4:HEADER.size + 4 + ln]
    return h, jpeg, len(data)


def make_thumb(jpeg, ffmpeg, width):
    if ffmpeg is None:
        return jpeg
    fd, tmp_in = tempfile.mkstemp(suffix=".jpg")
    fd2, tmp_out = tempfile.mkstemp(suffix=".jpg")
    os.close(fd)
    os.close(fd2)
    try:
        open(tmp_in, "wb").write(jpeg)
        r = subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-i", tmp_in,
                            "-vf", f"scale={width}:-2", "-q:v", "7", tmp_out],
                           capture_output=True)
        if r.returncode == 0 and os.path.getsize(tmp_out) > 0:
            return open(tmp_out, "rb").read()
        return jpeg
    finally:
        for p in (tmp_in, tmp_out):
            try:
                os.remove(p)
            except OSError:
                pass


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--thumb-width", type=int, default=104)
    args = ap.parse_args()

    if not os.path.isdir(BIN_DIR):
        sys.exit(f"找不到 {BIN_DIR}（先跑 tool/build_all_wallpapers.py）")

    ffmpeg = find_ffmpeg()
    print("ffmpeg:", ffmpeg or "（没找到，缩略图用首帧原图，体积会大一点）")

    os.makedirs(OUT_DATA, exist_ok=True)
    index = []
    total_bytes = 0
    per_cat_parts = {}

    for cat in CATS:
        files = sorted(f for f in os.listdir(BIN_DIR)
                       if f.startswith(cat + "_") and f.endswith(".bin"))
        if not files:
            print(f"  {cat}: 没有 .bin，跳过")
            continue

        names = NAMES.get(cat, {})
        parts = []
        for fn in files:
            wid = os.path.splitext(fn)[0]
            path = os.path.join(BIN_DIR, fn)
            h, jpeg, total = read_first_frame(path)
            thumb = make_thumb(jpeg, ffmpeg, args.thumb_width)
            # 名字按文件名精确映射（NAMES 是 {文件名: 中文名}），
            # 而不是按排序位置 —— 避免缺编号时整列错位。
            name = names.get(wid) or names.get(fn) or wid

            index.append({
                "id": wid, "cat": cat, "name": name,
                "w": h[3], "h": h[4],
                "fps": round(h[5] / 100.0, 1),
                "frames": h[7], "bytes": total,
                "thumb": "data:image/jpeg;base64," + base64.b64encode(thumb).decode(),
            })
            b64 = base64.b64encode(open(path, "rb").read()).decode()
            data_out = os.path.join(OUT_DATA, wid + ".js")
            with io.open(data_out, "w", encoding="utf-8") as f:
                f.write("/* 由 tool/build_web_library.py 生成，别手改 */\n")
                f.write("(window.WP_DATA = window.WP_DATA || {})[%r] = \"%s\";\n"
                        % (wid, b64))
            parts.append((wid, os.path.getsize(data_out)))
            total_bytes += total

        per_cat_parts[cat] = len(parts)
        cat_bytes = sum(sz for _, sz in parts)
        print(f"  {cat:9s} {len(parts):2d} 张 → wpdata/<id>.js  "
              f"{cat_bytes/1048576:5.1f} MB（单张 {cat_bytes/len(parts)/1048576:.2f} MB）")

    with io.open(OUT_INDEX, "w", encoding="utf-8") as f:
        f.write("/* 由 tool/build_web_library.py 生成，别手改；换壁纸就重跑脚本 */\n")
        f.write("window.WP_CATS = [\n")
        f.write(",\n".join("  {id:%r, name:%r, n:%d}" % (c, CAT_CN[c], per_cat_parts.get(c, 0))
                           for c in CATS if c in per_cat_parts))
        f.write("\n];\n")
        f.write("window.WP_INDEX = [\n")
        lines = []
        for it in index:
            lines.append(
                "  {id:%r, cat:%r, name:%r, w:%d, h:%d, fps:%s, frames:%d, bytes:%d,\n"
                "   thumb:%r}" % (it["id"], it["cat"], it["name"], it["w"], it["h"],
                                  it["fps"], it["frames"], it["bytes"], it["thumb"]))
        f.write(",\n".join(lines))
        f.write("\n];\n")

    total_js = sum(os.path.getsize(os.path.join(OUT_DATA, f))
                   for f in os.listdir(OUT_DATA) if f.endswith(".js"))
    print(f"\n一共 {len(index)} 张，原始 .bin 合计 {total_bytes/1048576:.1f} MB")
    print(f"wpindex.js        {os.path.getsize(OUT_INDEX)/1048576:.2f} MB（首屏加载）")
    print(f"wpdata/*.js       {total_js/1048576:.1f} MB（按类懒加载）")


def _hold_window():
    """双击运行时留住窗口：跑完（或报错）后按一下回车才关。设置 NOPAUSE=1 可跳过。"""
    if os.name != "nt" or os.environ.get("NOPAUSE"):
        return
    try:
        input("\n按回车键关闭窗口…")
    except (EOFError, KeyboardInterrupt):
        pass


if __name__ == "__main__":
    try:
        main()
    except Exception:
        import traceback
        traceback.print_exc()
    finally:
        _hold_window()
