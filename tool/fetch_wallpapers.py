# -*- coding: utf-8 -*-
"""
把参考工程（ESP32-S3-LVGL-Clock）的全部 JWP 壁纸下载到项目根目录 photo/。

壁纸本体在 GitHub 的 Git LFS 上，本地 tfcard/wallpaper 里只有 132 字节的指针，
所以这里按指针里的文件名拼 media.githubusercontent.com 直链下载。

产出结构（镜像参考工程的目录）：
    photo/clear/clear_01.jwp ...          横版 72 个（正常朝向，做手表壁纸用这些）
    photo/rotated/clear/clear_01.jwp ...  竖版 71 个（横图逆时针转 90°，画面侧着）
    photo/_preview/<类>/<名>.jpg          每张的第一帧，资源管理器里直接能看

用法：
    python tool/fetch_wallpapers.py               # 全部（已下载的跳过）
    python tool/fetch_wallpapers.py --only main   # 只下横版
    python tool/fetch_wallpapers.py --force       # 全部重下
"""

import argparse
import concurrent.futures
import os
import re
import struct
import sys
import threading
import time
import urllib.error
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(os.path.dirname(ROOT), "ESP32-S3-LVGL-Clock-main",
                   "tfcard", "wallpaper")
OUT = os.path.join(ROOT, "photo")

BASE_URL = ("https://media.githubusercontent.com/media/maxiumlee/"
            "ESP32-S3-LVGL-Clock/main/tfcard/wallpaper/")

HEADER = struct.Struct("<4sHHHHHHIIII")
CATS = ["clear", "cloudy", "fog", "haze", "night", "overcast"]


def list_pointers():
    """从本地 LFS 指针里读出 (类别, 是否竖版, 文件名)，顺便拿到真实体积"""
    items = []
    for cat in CATS:
        for rotated in (False, True):
            d = os.path.join(SRC, cat, "rotated") if rotated else os.path.join(SRC, cat)
            if not os.path.isdir(d):
                continue
            for name in sorted(os.listdir(d)):
                if not name.lower().endswith(".jwp"):
                    continue
                real = 0
                try:
                    t = open(os.path.join(d, name), encoding="utf-8", errors="replace").read()
                    m = re.search(r"size (\d+)", t)
                    if m:
                        real = int(m.group(1))
                except OSError:
                    pass
                items.append((cat, rotated, name, real))
    return items


def target_path(cat, rotated, name):
    sub = os.path.join(OUT, "rotated", cat) if rotated else os.path.join(OUT, cat)
    return os.path.join(sub, name)


def preview_path(cat, rotated, name):
    sub = os.path.join(OUT, "_preview", cat)
    stem = os.path.splitext(name)[0]
    return os.path.join(sub, ("rotated_" if rotated else "") + stem + ".jpg")


def download(url, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    tmp = dst + ".part"
    req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
    with urllib.request.urlopen(req, timeout=300) as r, open(tmp, "wb") as f:
        while True:
            chunk = r.read(1 << 20)
            if not chunk:
                break
            f.write(chunk)
    os.replace(tmp, dst)
    return os.path.getsize(dst)


def first_frame(jwp_path, out_jpg):
    """JWP1 和 MJP1 同构：32 字节头 + 每帧 [u32 长度 + JPEG]，抽第 0 帧即可"""
    with open(jwp_path, "rb") as f:
        head = f.read(36)
        if len(head) < 36:
            return False
        h = HEADER.unpack(head[:32])
        if h[0] not in (b"JWP1", b"MJP1"):
            return False
        ln = struct.unpack("<I", head[32:36])[0]
        if ln <= 0 or ln > 4 << 20:
            return False
        jpg = f.read(ln)
    os.makedirs(os.path.dirname(out_jpg), exist_ok=True)
    with open(out_jpg, "wb") as g:
        g.write(jpg)
    return True


def fetch_one(item, force):
    """下载一个 + 抽首帧；返回 (状态, 字节数, 说明)"""
    cat, rotated, name, real = item
    dst = target_path(cat, rotated, name)
    prev = preview_path(cat, rotated, name)
    tag = ("rotated/" if rotated else "") + f"{cat}/{name}"

    got = os.path.getsize(dst) if os.path.exists(dst) else 0
    if got > 1 << 20 and not force:
        if got and not os.path.exists(prev):
            first_frame(dst, prev)
        return ("skip", got, tag)

    url = BASE_URL + cat + ("/rotated" if rotated else "") + "/" + name
    for attempt in range(3):
        try:
            got = download(url, dst)
            if not os.path.exists(prev):
                first_frame(dst, prev)
            return ("ok", got, tag)
        except (urllib.error.URLError, OSError) as e:
            if attempt == 2:
                return ("fail", real, f"{tag}：{e}")
            time.sleep(2)
    return ("fail", real, tag)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", choices=["main", "rotated"], default=None,
                    help="只下横版(main)或只下竖版(rotated)")
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--jobs", type=int, default=4, help="并发下载数（默认 4）")
    args = ap.parse_args()

    if not os.path.isdir(SRC):
        sys.exit(f"找不到参考工程目录：{SRC}")

    items = list_pointers()
    if args.only == "main":
        items = [it for it in items if not it[1]]
    elif args.only == "rotated":
        items = [it for it in items if it[1]]

    total_bytes = sum(it[3] for it in items)
    print(f"待处理 {len(items)} 个，约 {total_bytes/1073741824:.2f} GB → {OUT}"
          f"（{args.jobs} 并发）", flush=True)

    lock = threading.Lock()
    stat = {"ok": 0, "skip": 0, "fail": 0, "bytes": 0, "done": 0}
    t0 = time.time()

    def report(kind, nbytes, note):
        with lock:
            stat[kind] += 1
            stat["bytes"] += nbytes or 0
            stat["done"] += 1
            pct = stat["bytes"] / total_bytes * 100 if total_bytes else 0
            el = time.time() - t0
            print(f"[{stat['done']:3d}/{len(items)}] {pct:5.1f}%  "
                  f"{kind:<4} {note}  {nbytes/1048576:.1f}MB  已用 {el/60:.1f}min",
                  flush=True)

    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        futs = [ex.submit(fetch_one, it, args.force) for it in items]
        for f in concurrent.futures.as_completed(futs):
            kind, nbytes, note = f.result()
            report(kind, nbytes, note)

    print(f"\n完成：下载 {stat['ok']}、跳过 {stat['skip']}、失败 {stat['fail']}，"
          f"用时 {(time.time()-t0)/60:.1f} 分钟")
    print(f"原文件：{OUT}")
    print(f"预览图：{os.path.join(OUT, '_preview')}")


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
