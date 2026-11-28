# 从 Desktop/A.svg 的设计生成多尺寸 ICO
# 用 Pillow 直接按 SVG 坐标重绘（该 SVG 只有矩形、线段和文字，无需 SVG 解析器）
# 4 倍超采样后缩放到 16/32/48/256，手工组装 ICO（各尺寸独立 PNG，避免二次缩放模糊）

import io
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SQ = 4                      # 超采样倍数（基准坐标系 256x256）
BASE = 256
W = BASE * SQ

FONT_BOLD = r"C:\Windows\Fonts\consolab.ttf"

WHITE = (255, 255, 255, 255)
BG    = (17, 17, 17, 255)
GREEN = (0, 255, 0, 255)
BLACK = (0, 0, 0, 255)      # 描边色：透明背景下保证浅色底也看得清


def px(v: float) -> float:
    return v * SQ


def render() -> Image.Image:
    img = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    # 黑色圆角背景（rx=40，与 SVG 一致）
    d.rounded_rectangle([0, 0, W - 1, W - 1], radius=px(40), fill=BG)

    stroke = px(8)
    r = stroke / 2

    def segment(x1, y1, x2, y2):
        d.line([px(x1), px(y1), px(x2), px(y2)], fill=WHITE, width=int(stroke))
        # 圆头
        for cx, cy in ((x1, y1), (x2, y2)):
            d.ellipse([px(cx) - r, px(cy) - r, px(cx) + r, px(cy) + r], fill=WHITE)

    # Y 形岔路：主干 + 三条分支（圆头连接，交汇点用圆覆盖）
    segment(100, 220, 100, 140)
    segment(100, 140, 40, 70)
    segment(100, 140, 160, 70)
    segment(100, 140, 100, 70)

    # 顶部标签 A / ? / B（Consolas Bold 42，基线在 y=45）
    font_ab = ImageFont.truetype(FONT_BOLD, int(px(42)))
    for tx, ch in ((40, "A"), (100, "?"), (160, "B")):
        d.text((px(tx), px(45)), ch, font=font_ab, fill=WHITE, anchor="ms")

    # 右下角绿色 CLI（Consolas Bold 56，右对齐、基线 y=230）
    font_cli = ImageFont.truetype(FONT_BOLD, int(px(56)))
    d.text((px(238), px(230)), "CLI", font=font_cli, fill=GREEN, anchor="rs")

    return img


def build_ico(img: Image.Image, sizes, dest: Path) -> None:
    entries, datas, offset = [], [], 6 + 16 * len(sizes)

    for sz in sizes:
        frame = img.resize((sz, sz), Image.LANCZOS)
        buf = io.BytesIO()
        frame.save(buf, format="PNG", optimize=True)
        data = buf.getvalue()

        # 256 在 ICO 目录里宽高记作 0
        wh = 0 if sz >= 256 else sz
        entries.append(struct.pack("<BBBBHHII", wh, wh, 0, 0, 1, 32, len(data), offset))
        datas.append(data)
        offset += len(data)

    header = struct.pack("<HHH", 0, 1, len(sizes))
    dest.write_bytes(header + b"".join(entries) + b"".join(datas))


def checker_board(size: int, cell: int = 8) -> Image.Image:
    """棋盘格背景，用来肉眼检查透明区域"""
    board = Image.new("RGB", (size, size), (255, 255, 255))
    d = ImageDraw.Draw(board)
    for y in range(0, size, cell):
        for x in range(0, size, cell):
            if (x // cell + y // cell) % 2:
                d.rectangle([x, y, x + cell - 1, y + cell - 1], fill=(204, 204, 204))
    return board


if __name__ == "__main__":
    out_dir = Path(__file__).resolve().parent
    sizes = [16, 32, 48, 256]

    big = render()
    ico = out_dir / "app.ico"
    build_ico(big, sizes, ico)

    # 导出各尺寸 PNG：透明原图 + 棋盘格 + 深色底（模拟任务栏）
    for sz in sizes:
        frame = big.resize((sz, sz), Image.LANCZOS)
        frame.save(out_dir / f"preview-{sz}.png")

        board = checker_board(sz, max(4, sz // 16))
        board.paste(frame, (0, 0), frame)
        board.save(out_dir / f"preview-{sz}-checker.png")

        dark = Image.new("RGB", (sz, sz), (32, 32, 32))
        dark.paste(frame, (0, 0), frame)
        dark.save(out_dir / f"preview-{sz}-dark.png")

    print(f"written: {ico} ({ico.stat().st_size} bytes)")
    print("sizes:", sizes)
