# -*- coding: utf-8 -*-
"""
把 photo/<类>/*.jwp（横版，72 个）全部转成手表规格的 MJP1，输出到 wallpaper_all/。

规格和网页那 16 张一致：280x240 / 10fps / 9s / q4，单张约 0.3~0.9MB。
（原图 2.5~23MB，手表的 storage 只有 3.88MB，必须转小才能传。）

用法：
    python tool/build_all_wallpapers.py                 # 全部（已有的跳过）
    python tool/build_all_wallpapers.py --force
    python tool/build_all_wallpapers.py --jobs 4        # 并发转换，默认 4
    python tool/build_all_wallpapers.py clear night     # 只转这两类
"""

import argparse
import concurrent.futures
import os
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PHOTO = os.path.join(ROOT, "photo")
OUT = os.path.join(ROOT, "wallpaper_all")
SCRIPT = os.path.join(ROOT, "tool", "jwp_to_mjp1.py")

CATS = ["clear", "cloudy", "fog", "haze", "night", "overcast"]
PROFILE = ["--width", "280", "--height", "240",
           "--fps", "10", "--quality", "4", "--duration", "9"]


def collect(cats):
    items = []
    for cat in cats:
        d = os.path.join(PHOTO, cat)
        if not os.path.isdir(d):
            continue
        for name in sorted(os.listdir(d)):
            if name.lower().endswith(".jwp"):
                items.append((cat, name))
    return items


def convert(item, force):
    cat, name = item
    stem = os.path.splitext(name)[0]
    out = os.path.join(OUT, f"{stem}.bin")
    if os.path.exists(out) and not force:
        return ("skip", cat, name, os.path.getsize(out), "")

    os.makedirs(OUT, exist_ok=True)
    cmd = [sys.executable, SCRIPT, os.path.join(PHOTO, cat, name), "-o", out] + PROFILE
    r = subprocess.run(cmd, capture_output=True)
    if r.returncode != 0 or not os.path.exists(out):
        return ("fail", cat, name, 0, r.stderr.decode("utf-8", "replace")[-200:])
    return ("ok", cat, name, os.path.getsize(out), "")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cats", nargs="*", help="只转这几类（默认全部）")
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--jobs", type=int, default=4)
    args = ap.parse_args()

    cats = args.cats or CATS
    items = collect(cats)
    if not items:
        sys.exit(f"{PHOTO} 里没有 .jwp（先跑 tool/fetch_wallpapers.py）")

    print(f"待转 {len(items)} 张 → {OUT}（{args.jobs} 并发，280x240/10fps/9s/q4）", flush=True)

    ok = skip = fail = 0
    total = 0
    t0 = time.time()
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        futs = [ex.submit(convert, it, args.force) for it in items]
        for i, f in enumerate(concurrent.futures.as_completed(futs), 1):
            kind, cat, name, size, err = f.result()
            if kind == "ok":
                ok += 1
            elif kind == "skip":
                skip += 1
            else:
                fail += 1
                print(f"  !! {cat}/{name} 失败：{err}", flush=True)
            total += size
            print(f"[{i:3d}/{len(items)}] {kind:<4} {cat}/{name:<18} "
                  f"{size/1048576:5.2f}MB  累计 {total/1048576:5.1f}MB  "
                  f"{time.time()-t0:.0f}s", flush=True)

    print(f"\n完成：转换 {ok}、跳过 {skip}、失败 {fail}，"
          f"合计 {total/1048576:.1f} MB，用时 {(time.time()-t0)/60:.1f} 分钟")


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
