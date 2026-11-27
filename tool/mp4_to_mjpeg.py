#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
mp4 -> 手表小电视 MJPEG 资源（tvN.bin）

与 ESP32-S3-LVGL-Clock 参考工程的 MJP1 容器格式一致：
    0   "MJP1"          4 字节魔数
    4   u16 version     = 1
    6   u16 headerSize  = 32
    8   u16 width       视频宽（默认 240）
    10  u16 height      视频高（默认 280）
    12  u16 fpsTimes100 帧率 × 100
    14  u16 pixelFormat = 1
    16  u32 frameCount  帧数
    20  u32 maxFrameBytes 单帧最大字节数
    24  u32 payloadCrc32
    28  u32 reserved    IDX1 索引表在文件里的偏移（无索引则 0）
    32  帧数据区：每帧 = u32 byteCount + JPEG 数据
    ... IDX1 索引表："IDX1" + u32 frameCount + u32 offset[frameCount]

手表端用 esp_new_jpeg（官方优化库）软解 JPEG，直接输出 RGB565，
所以这里存的每帧都是标准 JPEG，体积只有裸 RGB565 的 1/8 左右。

用法:
    python tool/mp4_to_mjpeg.py 111.mp4
    python tool/mp4_to_mjpeg.py 111.mp4 --start 30 --sec 5 --fps 12
    python tool/mp4_to_mjpeg.py 111.mp4 --quality 6 --width 240 --height 280
"""

import argparse
import os
import struct
import subprocess
import sys


MAGIC = b"MJP1"
IDX_MAGIC = b"IDX1"
HEADER_SIZE = 32


def find_ffmpeg():
    """找一个可用的 ffmpeg：优先 imageio-ffmpeg 自带的，再找 PATH 里的"""
    try:
        import imageio_ffmpeg
        p = imageio_ffmpeg.get_ffmpeg_exe()
        if p and os.path.exists(p):
            return p
    except Exception:
        pass
    for name in ("ffmpeg", "ffmpeg.exe"):
        try:
            out = subprocess.run([name, "-version"], capture_output=True, timeout=8)
            if out.returncode == 0:
                return name
        except Exception:
            continue
    sys.exit("找不到 ffmpeg。请先 `pip install imageio-ffmpeg`，或自行安装 ffmpeg 并加入 PATH。")


def probe(ffmpeg, src):
    """取视频时长/宽高"""
    cmd = [ffmpeg, "-hide_banner", "-i", src]
    out = subprocess.run(cmd, capture_output=True, text=True, errors="ignore").stderr
    dur, vw, vh = 0.0, 0, 0
    for line in out.splitlines():
        if "Duration:" in line:
            hms = line.split("Duration:")[1].split(",")[0].strip()
            try:
                h, m, s = hms.split(":")
                dur = int(h) * 3600 + int(m) * 60 + float(s)
            except Exception:
                pass
        if "Video:" in line and "x" in line:
            try:
                seg = line.split("Video:")[1]
                res = seg.split(",")[0].strip().split(" ")[-1]
                if "x" in res:
                    a, b = res.split("x")
                    vw, vh = int(a), int(b)
            except Exception:
                pass
    return dur, vw, vh


def grab_jpegs(ffmpeg, src, start, sec, fps, w, h, quality):
    """从视频里抽帧并编码成 JPEG，逐张返回字节"""
    cmd = [
        ffmpeg, "-hide_banner", "-loglevel", "error",
        "-ss", "%.3f" % start,
        "-t", "%.3f" % sec,
        "-i", src,
        "-an",
        "-vf", "fps=%s,scale=%d:%d:force_original_aspect_ratio=increase,crop=%d:%d" % (fps, w, h, w, h),
        "-q:v", str(quality),
        "-f", "image2pipe", "-vcodec", "mjpeg", "-",
    ]
    p = subprocess.run(cmd, capture_output=True)
    if p.returncode != 0:
        sys.stderr.write(p.stderr.decode("utf-8", "ignore")[:400] + "\n")
        return []

    # mjpeg 管道里每张图以 FFD8 开头、FFD9 结束，按这两个标记切分
    data = p.stdout
    frames = []
    i = 0
    n = len(data)
    while i < n - 1:
        if data[i] == 0xFF and data[i + 1] == 0xD8:
            j = data.find(b"\xff\xd9", i + 2)
            if j < 0:
                break
            frames.append(data[i:j + 2])
            i = j + 2
        else:
            i += 1
    return frames


def build_mjpeg(frames, w, h, fps):
    """打包成 MJP1 容器（含 IDX1 索引表）"""
    payload = bytearray()
    offsets = []
    for f in frames:
        offsets.append(HEADER_SIZE + len(payload))
        payload += struct.pack("<I", len(f))
        payload += f

    idx_pos = HEADER_SIZE + len(payload)
    index = bytearray()
    index += IDX_MAGIC
    index += struct.pack("<I", len(frames))
    for off in offsets:
        index += struct.pack("<I", off)

    max_frame = max((len(f) for f in frames), default=0)
    header = bytearray()
    header += MAGIC
    header += struct.pack("<HHH", 1, HEADER_SIZE, w)
    header += struct.pack("<HH", h, int(round(fps * 100)))
    header += struct.pack("<H", 1)                     # pixelFormat
    header += struct.pack("<I", len(frames))
    header += struct.pack("<I", max_frame)
    header += struct.pack("<I", 0)                     # crc32（固件不校验，留 0）
    header += struct.pack("<I", idx_pos)               # reserved = 索引表位置

    return bytes(header) + bytes(payload) + bytes(index)


def main():
    ap = argparse.ArgumentParser(description="mp4 -> 手表小电视 MJPEG（tvN.bin）")
    ap.add_argument("src")
    ap.add_argument("--out", default="main/assets", help="输出目录（默认 main/assets）")
    ap.add_argument("--name", default="tv1", help="输出文件名（不含扩展名）")
    ap.add_argument("--start", type=float, default=0.0, help="从第几秒开始")
    ap.add_argument("--sec", type=float, default=5.0, help="取多长（秒）")
    ap.add_argument("--fps", type=float, default=12.0, help="帧率")
    ap.add_argument("--width", type=int, default=240, help="视频宽（8 的倍数）")
    ap.add_argument("--height", type=int, default=280, help="视频高（8 的倍数）")
    ap.add_argument("--quality", type=int, default=5,
                    help="JPEG 质量 2(最好)~31(最差)，默认 5；越大文件越小")
    args = ap.parse_args()

    if not os.path.isfile(args.src):
        sys.exit("找不到输入文件：%s" % args.src)
    if args.width % 8 or args.height % 8:
        sys.exit("宽高必须是 8 的倍数（JPEG 解码器要求），当前 %dx%d" % (args.width, args.height))

    ffmpeg = find_ffmpeg()
    dur, vw, vh = probe(ffmpeg, args.src)
    print("输入 : %s  %dx%d  %.2f 秒" % (os.path.basename(args.src), vw, vh, dur))
    print("输出 : %dx%d  MJPEG  %.0f fps  %.1f 秒  质量 %d"
          % (args.width, args.height, args.fps, args.sec, args.quality))

    frames = grab_jpegs(ffmpeg, args.src, args.start, args.sec,
                        args.fps, args.width, args.height, args.quality)
    if not frames:
        sys.exit("一帧都没取到，检查 --start 是否超出视频长度")

    blob = build_mjpeg(frames, args.width, args.height, args.fps)
    os.makedirs(args.out, exist_ok=True)
    dst = os.path.join(args.out, args.name + ".bin")
    with open(dst, "wb") as f:
        f.write(blob)

    avg = len(blob) / len(frames)
    print("   %d 帧  平均 %.1f KB/帧  合计 %.2f MB"
          % (len(frames), avg / 1024.0, len(blob) / 1048576.0))
    print("   → %s" % dst)
    print("提示：storage 分区有限，帧数 × 平均帧大小别超过可用空间")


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
