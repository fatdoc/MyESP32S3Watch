#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
JWP 动态壁纸 -> 手表小电视 MJP1 资源（tvN.bin）

ESP32-S3-LVGL-Clock 的天气壁纸是 JWP1 容器，和本工程的 MJP1 结构完全一致：
    0   "JWP1"/"MJP1"   4 字节魔数
    4   u16 version     = 1
    6   u16 headerSize  = 32
    8   u16 width
    10  u16 height
    12  u16 fpsTimes100
    14  u16 pixelFormat = 1
    16  u32 frameCount
    20  u32 maxFrameBytes
    24  u32 payloadCrc32
    28  u32 reserved
    32  帧数据区：每帧 = u32 byteCount + JPEG 数据

区别只有两点：魔数、以及图片尺寸（参考工程是 360×480 竖屏 / 480×360 横屏，
本工程是 240×280）。所以转换 = 解出 JPEG -> 缩放裁切 -> 重编码 -> 换魔数重打包。

壁纸本体是 Git LFS 管理的，直接 clone 只拿到指针。单个文件直链：
    https://media.githubusercontent.com/media/maxiumlee/ESP32-S3-LVGL-Clock/main/tfcard/wallpaper/night/rotated/night_01.jwp

用法:
    python tool/jwp_to_mjp1.py night_01.jwp
    python tool/jwp_to_mjp1.py night_01.jwp -o main/assets/tv1.bin --fps 12 --quality 4
    python tool/jwp_to_mjp1.py night_01.jwp --width 240 --height 280 --preview preview.jpg
"""

import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

JWP_MAGIC = b"JWP1"
MJP_MAGIC = b"MJP1"
HEADER = struct.Struct("<4sHHHHHHIIII")     # 32 字节
FRAME_LEN = struct.Struct("<I")


def find_ffmpeg():
    """依次找：$FFMPEG、PATH 里的 ffmpeg"""
    cands = []
    env = os.environ.get("FFMPEG")
    if env:
        cands.append(env)
    cands += ["ffmpeg", "ffmpeg.exe"]
    # 需要固定路径时设置 FFMPEG 环境变量
    for c in cands:
        try:
            if os.path.sep in c and not os.path.exists(c):
                continue
            r = subprocess.run([c, "-version"], capture_output=True, timeout=15)
            if r.returncode == 0:
                return c
        except Exception:
            continue
    sys.exit("找不到 ffmpeg：设环境变量 FFMPEG=<路径>，或把 ffmpeg 加进 PATH")


def read_jwp(path):
    """解出 (header 元组, 帧字节列表)"""
    data = open(path, "rb").read()
    if len(data) < HEADER.size:
        sys.exit("文件太小，不是 JWP")
    h = HEADER.unpack(data[:HEADER.size])
    if h[0] not in (JWP_MAGIC, MJP_MAGIC):
        sys.exit(f"魔数不对：{h[0]!r}")
    if h[2] != HEADER.size:
        sys.exit(f"headerSize={h[2]}，不支持")

    n = h[7]
    frames = []
    off = HEADER.size
    for i in range(n):
        if off + 4 > len(data):
            sys.exit(f"第 {i} 帧长度越界")
        ln = FRAME_LEN.unpack(data[off:off + 4])[0]
        off += 4
        if off + ln > len(data):
            sys.exit(f"第 {i} 帧数据越界")
        frames.append(data[off:off + ln])
        off += ln
    return h, frames, off, len(data)


def main():
    ap = argparse.ArgumentParser(description="JWP/MP1 壁纸 -> 手表 MJP1")
    ap.add_argument("src", help="输入 .jwp")
    ap.add_argument("-o", "--out", default=None, help="输出 .bin（默认同名 .bin）")
    ap.add_argument("--width", type=int, default=240)
    ap.add_argument("--height", type=int, default=280)
    ap.add_argument("--fps", type=float, default=12.0, help="输出帧率（源是 30fps）")
    ap.add_argument("--quality", type=int, default=4, help="ffmpeg -q:v，2 最好 31 最差")
    ap.add_argument("--duration", type=float, default=0, help="只取前 N 秒（默认整段）")
    ap.add_argument("--rotate", choices=["none", "cw", "ccw"], default="none",
                    help="转 90 度后再输出（cw=顺时针）：表横过来看时用，输出仍是 宽x高")
    ap.add_argument("--preview", default=None, help="另外导一张首帧预览 jpg")
    args = ap.parse_args()

    h, frames, used, total = read_jwp(args.src)
    src_fps = h[5] / 100.0 if h[5] else 30.0
    print(f"源：{h[3]}x{h[4]}  {h[7]} 帧  {src_fps:g} fps  "
          f"{total/1024/1024:.1f} MB（解析到 {used} 字节）")

    out = args.out or os.path.splitext(args.src)[0] + ".bin"
    ffmpeg = find_ffmpeg()

    tmp = tempfile.mkdtemp(prefix="jwp_")
    fin = os.path.join(tmp, "in")
    fout = os.path.join(tmp, "out")
    os.makedirs(fin)
    os.makedirs(fout)
    try:
        for i, f in enumerate(frames):
            open(os.path.join(fin, f"{i:04d}.jpg"), "wb").write(f)

        # 缩放到铺满目标尺寸再居中裁切：任意源比例都不会变形
        if args.rotate == "none":
            vf = (f"scale={args.width}:{args.height}:force_original_aspect_ratio=increase,"
                  f"crop={args.width}:{args.height}")
        else:
            # 先按「横过来」的尺寸裁好（宽高互换），再整体转 90 度，
            # 这样输出仍是 width x height，播放器/解码器不用改。
            src_w, src_h = args.height, args.width
            vf = (f"scale={src_w}:{src_h}:force_original_aspect_ratio=increase,"
                  f"crop={src_w}:{src_h}"
                  + (",transpose=1" if args.rotate == "cw" else ",transpose=2"))
        cmd = [ffmpeg, "-y", "-loglevel", "error",
               "-framerate", f"{src_fps:g}", "-start_number", "0",
               "-i", os.path.join(fin, "%04d.jpg")]
        if args.duration > 0:
            cmd += ["-t", f"{args.duration:g}"]
        cmd += ["-vf", vf, "-r", f"{args.fps:g}",
                "-q:v", str(args.quality),
                os.path.join(fout, "%05d.jpg")]
        print("ffmpeg:", " ".join(cmd[:6]), "...")
        r = subprocess.run(cmd, capture_output=True)
        if r.returncode != 0:
            sys.exit("ffmpeg 失败：\n" + r.stderr.decode("utf-8", "replace")[:2000])

        outs = sorted(os.listdir(fout))
        if not outs:
            sys.exit("ffmpeg 没有输出任何帧")

        # 打包 MJP1
        blobs = [open(os.path.join(fout, n), "rb").read() for n in outs]
        fps100 = int(round(args.fps * 100))
        hdr = HEADER.pack(MJP_MAGIC, 1, HEADER.size,
                          args.width, args.height, fps100, 1,
                          len(blobs), max(len(b) for b in blobs), 0, 0)
        with open(out, "wb") as fp:
            fp.write(hdr)
            for b in blobs:
                fp.write(FRAME_LEN.pack(len(b)))
                fp.write(b)

        size = os.path.getsize(out)
        avg = sum(len(b) for b in blobs) / len(blobs) / 1024
        print(f"输出：{out}")
        print(f"      {len(blobs)} 帧 @ {args.fps:g} fps  {args.width}x{args.height}  "
              f"平均 {avg:.1f} KB/帧  共 {size/1024/1024:.2f} MB  "
              f"（时长 {len(blobs)/args.fps:.1f}s）")

        if args.preview:
            shutil.copyfile(os.path.join(fout, outs[0]), args.preview)
            print(f"预览：{args.preview}")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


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
