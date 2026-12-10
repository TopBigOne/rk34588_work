"""生成 day6_malloc_mpp_buffer_type 的 4 张图：MPP 解码器输出图像内存的 4 种配置，
每张画一种配置从"准备内存"到"释放"的完整流程，并标出哪里是零拷贝、哪里用了 mmap、哪里是 CPU 复制。

用法（在 day6_malloc_mpp_buffer_type 目录下）：
    python3 doc/img/buffer_modes/generate_buffer_mode_svgs.py doc/img/buffer_modes

输出：
    mode1_pure_internal.svg、mode2_half_internal.svg、mode3_external_dma_heap.svg、mode4_external_drm_dumb.svg

每张图只画自己这一种配置，不写"同配置 2"之类，别的配置当不存在
（2026-12-10 用户定，见 memory/feedback_svg_single_milestone.md）。

布局：4 列 = 我们的代码 / MPP 库 / Linux 内核 / 硬件和 DDR；从上到下 6 个阶段；最下面是"这块内存的身份证"。
图里的源码行号都对着 2026-12-10 的代码核对过；内核里的行为（mpp_service、RGA 驱动怎么处理 fd 和虚拟地址、
weston 怎么合成）没看内核和 Qt 源码，图里标了"推断"。

改完要渲染检查有没有文字重叠、出框（Mac 上用 Chrome，宽高写在 SVG 第一行的 width、height）：
    "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --headless --disable-gpu \\
        --hide-scrollbars --window-size=宽,高 --screenshot=out.png "file://$PWD/doc/img/buffer_modes/mode1_pure_internal.svg"
脚本自己也会估算每行文字的宽度，超出方框就报错退出（估算：中文按字号宽，ASCII 按 0.6 倍字号）。
"""
import sys
from html import escape

FONT = "PingFang SC, Hiragino Sans GB, Microsoft YaHei, sans-serif"
MONO = "Menlo, Monaco, Consolas, monospace"

WIDTH = 1660
# 4 列：x、宽。列之间留 70 像素放箭头和箭头上的短标签
COLUMNS = {
    "app": (20, 450),
    "mpp": (540, 430),
    "kernel": (1040, 280),
    "hw": (1390, 250),
}
COLUMN_TITLES = {
    "app": "我们的代码（day6 进程，用户态）",
    "mpp": "MPP 库 librockchip_mpp（同一个进程里）",
    "kernel": "Linux 内核 / 系统进程",
    "hw": "硬件 和 DDR 物理内存",
}
TITLE_SIZE, LINE_SIZE, LINE_STEP = 15, 13, 19
BOX_PAD_TOP, BOX_PAD_BOTTOM, BOX_PAD_X = 26, 12, 12
BOX_GAP = 16

# 颜色：每列一种底色；箭头按"传的是什么"分 5 种
COLUMN_COLORS = {
    "app": ("#eef6ee", "#4e9a3a"),
    "mpp": ("#e8f0fa", "#2c6fb0"),
    "kernel": ("#fff4e0", "#c07a20"),
    "hw": ("#f3eefa", "#7a5ab0"),
}
ARROW_STYLES = {
    # 种类: (颜色, 线宽, 虚线, 图例文字)
    "fd": ("#2e8b57", 2.2, None, "只传 dma-buf fd / 句柄（零拷贝，不碰像素）"),
    "dma": ("#1f5fbf", 3.6, None, "硬件 DMA 直接读写 DDR（CPU 不参与）"),
    "mmap": ("#8e44ad", 2.2, "7,4", "mmap：把同一块物理内存映射进进程（不复制）"),
    "copy": ("#d0392b", 2.6, None, "CPU 复制像素（不是零拷贝）"),
    "call": ("#666666", 1.6, None, "函数调用 / ioctl（只传参数）"),
}
GOOD, BAD, NOTE = "#2e7d32", "#c62828", "#555555"


def estimate_text_width(text, size):
    """估算一行文字的像素宽度：中文等宽字符按字号算，ASCII 按 0.6 倍字号算。"""
    width = 0.0
    for character in text:
        width += size if ord(character) > 0x2E7F else size * 0.6
    return width


class Box:
    """一个方框：标题 + 若干行。行可以是 str，也可以是 (文字, 颜色, 是否等宽字体)。"""

    def __init__(self, box_id, column, title, lines, strong=False, spacer_height=0):
        self.box_id, self.column, self.title, self.lines = box_id, column, title, lines
        self.strong = strong                # 这一种配置特有的关键步骤：边框加粗
        self.spacer_height = spacer_height  # > 0 表示这是一个看不见的占位（给横穿的箭头让路）
        self.x, self.w = COLUMNS[column]
        self.y = 0
        if spacer_height:
            self.h = spacer_height
        else:
            self.h = BOX_PAD_TOP + len(lines) * LINE_STEP + BOX_PAD_BOTTOM

    def check_width(self):
        """检查每一行有没有超出方框，超出就报错（宁可脚本失败，也不要画出出框的图）。"""
        if self.spacer_height:
            return
        rows = [(self.title, TITLE_SIZE)] + [(line if isinstance(line, str) else line[0], LINE_SIZE)
                                            for line in self.lines]
        for text, size in rows:
            if estimate_text_width(text, size) > self.w - 2 * BOX_PAD_X:
                raise SystemExit(f"方框 {self.box_id} 里这一行太长（估 {estimate_text_width(text, size):.0f} "
                                 f"> {self.w - 2 * BOX_PAD_X}）：{text}")

    @property
    def bottom(self):
        return self.y + self.h

    @property
    def right(self):
        return self.x + self.w


class Stage:
    """一个阶段：标题条 + 4 列方框 + 箭头 + 底部结论行（横跨整张图）。"""

    def __init__(self, title, subtitle=""):
        self.title, self.subtitle = title, subtitle
        self.columns = {name: [] for name in COLUMNS}
        self.arrows = []
        self.verdicts = []  # (文字, 颜色)

    def add(self, box):
        self.columns[box.column].append(box)
        return box

    def spacer(self, column, height):
        self.columns[column].append(Box(f"spacer_{column}_{len(self.columns[column])}", column, "", [],
                                        spacer_height=height))

    def arrow(self, source_id, target_id, kind, label="", source_fraction=0.5, target_fraction=None):
        self.arrows.append((source_id, target_id, kind, label, source_fraction, target_fraction))

    def arrow_below(self, source_id, target_id, kind, label=""):
        """从源方框底边下去，在这一阶段所有方框下面横着走，再上到目标方框底边（中间列从上到下都是框时用）。"""
        self.arrows.append((source_id, target_id, kind, label, "below", None))

    def top_of(self, column, box_index):
        """这一列第 box_index 个方框的上沿离阶段顶部多远（前面方框的高度加间距）。"""
        return sum(box.h + BOX_GAP for box in self.columns[column][:box_index])

    def verdict(self, text, color):
        self.verdicts.append((text, color))


class Svg:
    def __init__(self):
        self.items = []

    def add(self, item):
        self.items.append(item)

    def rect(self, x, y, w, h, fill, stroke, stroke_width=1.5, dash=None, rx=8):
        dash_attr = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" '
                 f'stroke="{stroke}" stroke-width="{stroke_width}"{dash_attr}/>')

    def text(self, x, y, s, size=LINE_SIZE, color="#222", bold=False, anchor="start", mono=False):
        weight = ' font-weight="bold"' if bold else ""
        family = MONO if mono else FONT
        self.add(f'<text x="{x}" y="{y}" font-family="{family}" font-size="{size}" fill="{color}" '
                 f'text-anchor="{anchor}"{weight} xml:space="preserve">{escape(s)}</text>')

    def polyline(self, points, kind):
        color, width, dash, _ = ARROW_STYLES[kind]
        dash_attr = f' stroke-dasharray="{dash}"' if dash else ""
        point_text = " ".join(f"{x:.1f},{y:.1f}" for x, y in points)
        self.add(f'<polyline points="{point_text}" fill="none" stroke="{color}" stroke-width="{width}"'
                 f'{dash_attr} marker-end="url(#arrow_{kind})"/>')

    def save(self, path, height):
        defs = []
        for kind, (color, _, _, _) in ARROW_STYLES.items():
            defs.append(f'<marker id="arrow_{kind}" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" '
                        f'markerHeight="7" orient="auto-start-reverse"><path d="M0,0 L10,5 L0,10 z" '
                        f'fill="{color}"/></marker>')
        content = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{WIDTH}" height="{height}" '
                   f'viewBox="0 0 {WIDTH} {height}">',
                   f'<defs>{"".join(defs)}</defs>',
                   f'<rect x="0" y="0" width="{WIDTH}" height="{height}" fill="white"/>']
        content += self.items
        content.append("</svg>")
        with open(path, "w", encoding="utf-8") as output_file:
            output_file.write("\n".join(content) + "\n")


def draw_box(svg, box):
    if box.spacer_height:
        return
    fill, stroke = COLUMN_COLORS[box.column]
    svg.rect(box.x, box.y, box.w, box.h, fill, stroke, stroke_width=3.2 if box.strong else 1.4)
    svg.text(box.x + BOX_PAD_X, box.y + 19, box.title, size=TITLE_SIZE, bold=True, color=stroke)
    for line_index, line in enumerate(box.lines):
        if isinstance(line, str):
            text, color, is_mono = line, "#222", False
        else:
            text, color, is_mono = (list(line) + [False])[:3]
        svg.text(box.x + BOX_PAD_X, box.y + BOX_PAD_TOP + 14 + line_index * LINE_STEP, text,
                 color=color, mono=is_mono)


def draw_arrow(svg, boxes_by_id, all_boxes, arrow):
    source_id, target_id, kind, label, source_fraction, target_fraction = arrow
    source, target = boxes_by_id[source_id], boxes_by_id[target_id]
    color = ARROW_STYLES[kind][0]

    if source_fraction == "below":
        lowest_bottom = max(box.bottom for box in all_boxes
                            if min(source.x, target.x) <= box.x <= max(source.x, target.x))
        via_y = lowest_bottom + 14
        start_x = source.x + source.w * 0.8
        end_x = target.x + target.w / 2
        points = [(start_x, source.bottom), (start_x, via_y), (end_x, via_y), (end_x, target.bottom + 2)]
        check_segments_avoid_boxes(points, source, target, all_boxes, f"{source_id} → {target_id}")
        svg.polyline(points, kind)
        if label:
            svg.text((start_x + end_x) / 2, via_y + 18, label, size=12, color=color, bold=True, anchor="middle")
        return

    if source.column == target.column:
        # 同一列：从上一个方框的底边中间，竖着到下一个方框的顶边中间
        x = source.x + source.w / 2
        points = [(x, source.bottom), (x, target.y - 2)]
        svg.polyline(points, kind)
        if label:
            svg.text(x + 8, (source.bottom + target.y) / 2 + 4, label, size=12, color=color, bold=True)
        return

    going_right = target.x > source.x
    start_x = source.right if going_right else source.x
    end_x = target.x if going_right else target.right
    start_y = source.y + source.h * source_fraction
    if target_fraction is not None:
        end_y = target.y + target.h * target_fraction
    elif target.y + 10 <= start_y <= target.bottom - 10:
        end_y = start_y
    else:
        end_y = min(max(start_y, target.y + 18), target.bottom - 18)

    if abs(start_y - end_y) < 1:
        points = [(start_x, start_y), (end_x - (2 if going_right else -2), end_y)]
        label_x = (start_x + end_x) / 2
        label_y = start_y - 6
    else:
        # 折线：先横着走到两列之间的空隙中间，再竖着，再横着进目标
        middle_x = (start_x + end_x) / 2 if abs(end_x - start_x) <= 80 else (
            end_x - 35 if going_right else end_x + 35)
        points = [(start_x, start_y), (middle_x, start_y), (middle_x, end_y),
                  (end_x - (2 if going_right else -2), end_y)]
        label_x = middle_x
        label_y = min(start_y, end_y) - 6
    check_segments_avoid_boxes(points, source, target, all_boxes, f"{source_id} → {target_id}")
    svg.polyline(points, kind)
    if label:
        svg.text(label_x, label_y, label, size=12, color=color, bold=True, anchor="middle")


def check_segments_avoid_boxes(points, source, target, all_boxes, arrow_name):
    """检查折线的每一段有没有穿过别的方框（起点、终点方框除外），穿过就报错。"""
    for (x1, y1), (x2, y2) in zip(points, points[1:]):
        for other in all_boxes:
            if other in (source, target) or other.spacer_height:
                continue
            if abs(y1 - y2) < 1:  # 横线
                crosses = (other.y - 2 <= y1 <= other.bottom + 2 and
                           min(x1, x2) < other.right and max(x1, x2) > other.x)
            else:  # 竖线
                crosses = (other.x - 2 <= x1 <= other.right + 2 and
                           min(y1, y2) < other.bottom and max(y1, y2) > other.y)
            if crosses:
                raise SystemExit(f"箭头 {arrow_name} 穿过了方框 {other.box_id}")


def render(path, title, subtitle, stages, identity_rows, footnotes):
    svg = Svg()
    # 标题
    svg.text(20, 38, title, size=26, bold=True, color="#1a1a1a")
    svg.text(20, 66, subtitle, size=14, color=NOTE)

    # 图例
    legend_y = 92
    legend_x = 20
    for kind, (color, _, _, legend_text) in ARROW_STYLES.items():
        svg.polyline([(legend_x, legend_y), (legend_x + 42, legend_y)], kind)
        svg.text(legend_x + 50, legend_y + 5, legend_text, size=13, color=color)
        legend_x += 60 + estimate_text_width(legend_text, 13) + 22
        if legend_x > WIDTH - 360:
            legend_x, legend_y = 20, legend_y + 26
    svg.text(20, legend_y + 30, "粗边框 = 这种配置特有的步骤；“推断” = 没看内核 / Qt 源码，按机制推断，未上板实测",
             size=13, color=NOTE)

    # 列标题
    y = legend_y + 56
    for name, (x, w) in COLUMNS.items():
        fill, stroke = COLUMN_COLORS[name]
        svg.rect(x, y, w, 34, stroke, stroke, rx=6)
        svg.text(x + w / 2, y + 23, COLUMN_TITLES[name], size=15, bold=True, color="white", anchor="middle")
    y += 50

    for stage in stages:
        # 阶段标题条
        svg.rect(20, y, WIDTH - 40, 34, "#37474f", "#37474f", rx=6)
        svg.text(34, y + 23, stage.title, size=16, bold=True, color="white")
        if stage.subtitle:
            svg.text(34 + estimate_text_width(stage.title, 16) + 24, y + 23, stage.subtitle, size=13,
                     color="#cfd8dc")
        y += 48

        # 各列方框从上往下排
        stage_boxes = []
        stage_bottom = y
        for name in COLUMNS:
            box_y = y
            for box in stage.columns[name]:
                box.check_width()
                box.y = box_y
                box_y += box.h + BOX_GAP
                stage_boxes.append(box)
                stage_bottom = max(stage_bottom, box.bottom)
        boxes_by_id = {box.box_id: box for box in stage_boxes}
        for box in stage_boxes:
            draw_box(svg, box)
        for arrow in stage.arrows:
            draw_arrow(svg, boxes_by_id, stage_boxes, arrow)
        has_below_arrow = any(arrow[4] == "below" for arrow in stage.arrows)
        y = stage_bottom + (52 if has_below_arrow else 16)

        # 结论行
        if stage.verdicts:
            verdict_h = 16 + len(stage.verdicts) * 22
            svg.rect(20, y, WIDTH - 40, verdict_h, "#fafafa", "#bdbdbd", rx=6)
            for verdict_index, (text, color) in enumerate(stage.verdicts):
                if estimate_text_width(text, 14) > WIDTH - 80:
                    raise SystemExit(f"结论行太长：{text}")
                svg.text(36, y + 26 + verdict_index * 22, text, size=14, color=color, bold=True)
            y += verdict_h + 16
        y += 14

    # 身份证表格
    svg.rect(20, y, WIDTH - 40, 34, "#37474f", "#37474f", rx=6)
    svg.text(34, y + 23, "这块内存的“身份证”", size=16, bold=True, color="white")
    y += 44
    key_w = 260
    for row_index, (key, value) in enumerate(identity_rows):
        row_fill = "#f5f5f5" if row_index % 2 == 0 else "white"
        svg.rect(20, y, WIDTH - 40, 28, row_fill, "#e0e0e0", stroke_width=1, rx=0)
        svg.text(34, y + 19, key, size=14, bold=True, color="#37474f")
        if estimate_text_width(value, 14) > WIDTH - 60 - key_w:
            raise SystemExit(f"身份证这一行太长：{value}")
        svg.text(20 + key_w, y + 19, value, size=14, color="#222")
        y += 28
    y += 18
    for note in footnotes:
        if estimate_text_width(note, 13) > WIDTH - 40:
            raise SystemExit(f"脚注太长：{note}")
        svg.text(20, y, note, size=13, color=NOTE)
        y += 20
    svg.save(path, y + 10)


# ---------------------------------------------------------------------------------------------
# 4 种配置都会画到的方框的文字。每张图里都画全，不引用别的图
# 我们的代码在 src/ 下；MPP 的在 rk_code/external/mpp/ 下（见每张图最下面的脚注）
# ---------------------------------------------------------------------------------------------

def mono(text, color="#222"):
    return (text, color, True)


def build_stage_create(mode_class_name):
    stage = Stage("阶段 1  创建解码器", "这一步还不分配任何帧内存：解码器要先从码流里解析出宽高")
    stage.add(Box("app_init", "app", "MppVideoDecoder::init  mpp_video_decoder.cpp", [
        mono("frameBufferModePtr =                  :26"),
        mono("    createFrameBufferMode(kind)"),
        ("  → new " + mode_class_name, GOOD),
        "  只 new 策略对象，不开设备、不分配内存",
        mono("mpp_create(&ctx, &api)"),
        mono("mpp_init(ctx, MPP_CTX_DEC, AVC/HEVC)"),
        mono("dec_cfg: base:split_parse = 0"),
    ]))
    stage.add(Box("mpp_init", "mpp", "MPP 建好解码器实例", [
        "建输入码流队列、解析线程",
        "帧 buffer 组（mFrameGroup）此时还是空的",
    ]))
    stage.arrow("app_init", "mpp_init", "call", "调用")
    return stage


def build_stage_decode(group_text, buffer_text):
    stage = Stage("阶段 3  解码：硬件把像素写进帧 buffer", "CPU 全程不碰像素")
    stage.add(Box("app_feed", "app", "VideoWorker::decodePacket", [
        "mp4 包 → Annex B（AnnexbConverter）",
        mono("decoder.feedPacket → decode_put_packet"),
        "码流会被复制进 MPP 的码流 buffer（几十 KB，",
        "这是码流，不是画面像素）",
    ]))
    stage.add(Box("mpp_get_buffer", "mpp", "MPP 给这一帧挑一块输出 buffer", [
        group_text,
        "hal_h264d_vdpu34x.c:580～581（RK3588 走这个 hal）：",
        mono("fd = mpp_buffer_get_fd(buffer);"),
        mono("regs->reg130_decout_base = fd;"),
        ("写进寄存器的是 fd，不是地址，更不是像素", GOOD),
    ], strong=True))
    stage.add(Box("kernel_mpp_service", "kernel", "mpp_service 驱动", [
        "收到寄存器表，把里面的 fd 换成",
        "解码器 IOMMU 能用的地址（推断）",
        "然后启动硬件",
    ]))
    stage.add(Box("hw_vpu", "hw", "VPU（rkvdec 解码硬件）", [
        "解出 NV12 像素",
        "DMA 写进 DDR 里那块 buffer",
    ]))
    stage.add(Box("hw_ddr_decode", "hw", "DDR：帧 buffer", [
        buffer_text,
        "现在装着刚解出来的一帧",
    ]))
    stage.arrow("app_feed", "mpp_get_buffer", "call", "送码流", source_fraction=0.4)
    stage.arrow("mpp_get_buffer", "kernel_mpp_service", "fd", "fd", source_fraction=0.55)
    stage.arrow("kernel_mpp_service", "hw_vpu", "call", "启动", source_fraction=0.5)
    stage.arrow("hw_vpu", "hw_ddr_decode", "dma", "DMA 写")
    stage.verdict("✓ 零拷贝：MPP 和硬件之间只传 fd，像素由 VPU 直接写进 DDR，没有经过 CPU", GOOD)
    return stage


def build_stage_play(buffer_text, extra_verdict=None):
    stage = Stage("阶段 4  播放路径：取帧 → RGA 转色缩放 → Qt 显示", "VideoWorker::presentFrame（视频线程）")
    stage.add(Box("app_get_frame", "app", "取帧  MppVideoDecoder::getFrame", [
        mono("decode_get_frame(ctx, &frame)"),
        "MppFrame = 宽高、stride、pts + MppBuffer 句柄",
        "句柄背后就是阶段 3 那块 buffer 的 fd",
    ]))
    stage.add(Box("app_rga", "app", "RGA  rga_color_converter.cpp", [
        mono("importbuffer_fd(帧 fd)               :42"),
        mono("make_shared<vector>(宽×高×4)        :34"),
        mono("importbuffer_virtualaddr(vector地址) :44"),
        mono("improcess(..., IM_SYNC)              :89"),
        "NV12 → RGBA，同时缩放到窗口大小",
    ]))
    stage.add(Box("app_qimage", "app", "交给界面  player_controller.cpp:240", [
        mono("QImage(vector 地址, 宽, 高, ...)"),
        ("QImage 不复制，只是包一层，引用同一块内存", GOOD),
    ]))
    stage.add(Box("app_paint", "app", "画到窗口  video_widget.cpp:42", [
        mono("painter.drawImage(x, y, picture)"),
        ("CPU 把 RGBA 复制进窗口的 buffer", BAD),
    ]))
    stage.add(Box("mpp_frame", "mpp", "MppFrame / MppBuffer", [
        "decode_get_frame 只交出句柄，不复制像素",
        "我们拿着 MppFramePtr 期间，",
        "这块 buffer 不会被解码器拿去写下一帧",
    ]))
    stage.add(Box("kernel_rga", "kernel", "RGA 驱动", [
        "源：fd → 导入 dma-buf（推断）",
        "目标：虚拟地址 → 找到 vector",
        "的物理页并锁住（推断）",
    ]))
    stage.add(Box("kernel_wayland", "kernel", "weston（合成器，另一个进程）", [
        "Qt 窗口用共享内存 buffer（推断）",
        "weston 合成到屏幕，又一次复制",
    ]))
    stage.add(Box("hw_rga", "hw", "RGA3 硬件", [
        "DMA 读 NV12 帧 buffer",
        "转色 + 缩放",
        "DMA 写进 vector 的物理页",
    ]))
    stage.add(Box("hw_ddr_play", "hw", "DDR", [
        buffer_text,
        "vector：RGBA 输出（普通堆内存）",
        "窗口 buffer、屏幕 framebuffer",
    ]))
    stage.arrow("mpp_frame", "app_get_frame", "fd", "句柄", source_fraction=0.3)
    stage.arrow("app_get_frame", "app_rga", "fd", "fd")
    stage.arrow("app_rga", "kernel_rga", "fd", "fd", source_fraction=0.2, target_fraction=0.3)
    stage.arrow("kernel_rga", "hw_rga", "call", "启动", source_fraction=0.5)
    stage.arrow("hw_rga", "hw_ddr_play", "dma", "DMA")
    stage.arrow("app_rga", "app_qimage", "fd", "地址")
    stage.arrow("app_qimage", "app_paint", "fd", "引用")
    stage.arrow("app_paint", "kernel_wayland", "copy", "复制", source_fraction=0.5)
    stage.verdict("✓ 零拷贝：帧 buffer → RGA 只传 fd；RGA 结果 → QImage 只传地址", GOOD)
    stage.verdict("✗ 不是零拷贝：QImage → 窗口 buffer → 屏幕，CPU 和 weston 各复制一次（本 demo 的显示没做零拷贝）", BAD)
    if extra_verdict:
        stage.verdict(*extra_verdict)
    return stage


def build_stage_mmap(mmap_text_lines, cache_lines):
    stage = Stage("阶段 5  m1 路径：CPU 读像素写 NV12 文件（这里才用到 mmap）",
                  "播放路径从不 mmap 帧 buffer；只有 m1 要 CPU 读像素")
    stage.add(Box("app_m1", "app", "writeCompactNv12  m1_decode_video_to_nv12.cpp", [
        mono("ptr = mpp_buffer_get_ptr(buffer)       :64"),
        mono("syncDmaBufForCpuRead(fd, START)        :76"),
        mono("  ioctl(fd, DMA_BUF_IOCTL_SYNC, ...)   :40"),
        mono("fwrite(ptr + 行 × horStride, width)"),
        mono("syncDmaBufForCpuRead(fd, END)          :92"),
        ("fwrite 把像素复制到文件：这里本来就要 CPU 读", BAD),
    ], strong=True))
    stage.add(Box("mpp_get_ptr", "mpp", "mpp_buffer_get_ptr", [
        "mpp_buffer.cpp:175～176：",
        mono("if (info.ptr == NULL) mpp_buffer_mmap()"),
        "分配时只拿 fd、不 mmap；第一次要地址时才映射",
    ]))
    stage.add(Box("mpp_mmap", "mpp", "分配器的 mmap", mmap_text_lines, strong=True))
    stage.add(Box("kernel_mmap", "kernel", "mmap 系统调用", [
        "把这块 dma-buf 的物理页填进",
        "本进程的页表，返回一个虚拟地址",
        ("不分配新内存，不复制", GOOD),
    ]))
    stage.add(Box("kernel_sync", "kernel", "DMA_BUF_IOCTL_SYNC", cache_lines))
    stage.add(Box("hw_ddr_mmap", "hw", "DDR：同一块帧 buffer", [
        "VPU 写的、RGA 读的、",
        "CPU 通过 mmap 读的，",
        "是同一块物理内存",
    ]))
    stage.arrow("app_m1", "mpp_get_ptr", "call", "get_ptr", source_fraction=0.12, target_fraction=0.3)
    stage.arrow("mpp_get_ptr", "mpp_mmap", "call", "")
    stage.arrow("mpp_mmap", "kernel_mmap", "mmap", "mmap", source_fraction=0.5)
    stage.arrow("kernel_mmap", "hw_ddr_mmap", "mmap", "映射", source_fraction=0.5)
    stage.arrow_below("app_m1", "kernel_sync", "call", "ioctl(DMA_BUF_IOCTL_SYNC)：START 在读之前、END 在读之后")
    return stage


def build_stage_release(per_frame_lines, destroy_boxes, arrows):
    stage = Stage("阶段 6  释放", "每帧用完还回去；退出或换配置时整个销毁")
    stage.add(Box("app_frame_release", "app", "每一帧用完", per_frame_lines))
    for box in destroy_boxes:
        stage.add(box)
    for arrow in arrows:
        stage.arrow(*arrow)
    return stage


FOOTNOTES = [
    "源码位置：我们的代码在 1_base_work/day6_malloc_mpp_buffer_type/src/video/（decode/mpp_video_decoder.cpp；convert/rga_color_converter.cpp；frame_buffer_mode/ 下父类和 internal/、external/ 里的子类）；",
    "MPP 的在 rk_code/external/mpp/（mpp_allocator.cpp、allocator_*.c 在 osal/ 下；mpp_buffer*.cpp 在 mpp/base/；mpp_dec_normal.cpp 在 mpp/codec/；hal 在 mpp/hal/rkdec/h264d/）。",
    "行号按 2026-12-10 的代码核对。按源码整理，还没上板实测：上板后用 dma_heap_debug=1（MPP 打印 dma-heap 的打开、分配）和界面统计核对。",
]


# ---------------------------------------------------------------------------------------------
# 配置 1：纯内部分配
# ---------------------------------------------------------------------------------------------
def build_handle_info_change_box():
    return Box("app_info", "app", "handleInfoChange  mpp_video_decoder.cpp:145", [
        "getFrame 取到 info change 帧（没有画面）",
        "读宽、高、stride、buf_size（一帧要多大）",
        mono("frameBufferModePtr->setUpFrameBuffers  :167"),
        "  父类定的 5 步，具体怎么做交给子类 ↓",
        mono("control(INFO_CHANGE_READY)            :178"),
    ])


def build_mode1(path):
    MODE_CLASS = "PureInternalFrameBufferMode"
    prepare = Stage("阶段 2  info change：准备帧内存", "我们什么都不给，解码器自己建组、自己分配")
    prepare.add(build_handle_info_change_box())
    prepare.add(Box("app_mode", "app", "子类 PureInternalFrameBufferMode", [
        "internal/pure_internal_frame_buffer_mode.cpp",
        mono("③ createGroup:  outputGroup = nullptr :58"),
        mono("④ setUpGroupMemory:  什么都不做"),
        mono("⑤ 父类：组是空的 → 不交组"),
        mono("     if (frameGroupPtr)  frame_buffer_mode.cpp:52"),
        ("不建组、不调 SET_EXT_BUF_GROUP", GOOD),
    ], strong=True))
    prepare.add(Box("mpp_group", "mpp", "没有组就自己建  mpp_dec_normal.cpp:574～577", [
        mono("if (mFrameGroup == NULL)"),
        mono('  mpp_log("...use internal frame buffer group")'),
        mono("  group_get_internal(ION | CACHABLE)"),
        ("组归解码器，我们拿不到它的句柄", NOTE),
    ], strong=True))
    prepare.add(Box("mpp_allocator", "mpp", "选分配器  mpp_allocator.cpp:161～162", [
        "请求的是 ION；有 /dev/dma_heap 就用 dma-heap",
        "带 CACHABLE → heap_infos[2] = \"system\"",
        "（allocator_dma_heap.c:79）：带 CPU 缓存的 heap",
    ]))
    prepare.add(Box("mpp_alloc", "mpp", "按需分配（解码器要输出 buffer 时）", [
        "组里没有空闲块 → 新分配一块：",
        mono("ioctl(DMA_HEAP_IOCTL_ALLOC)    dma_heap.c:196"),
        mono("info->ptr = NULL                dma_heap.c:268"),
        "只拿 fd，不 mmap",
        ("没有块数上限：要几块分配几块", BAD),
        "每块 inc_total → 算进 mpp_buffer_total_now",
        "（mpp_buffer_impl.cpp:470～471，只算内部组）",
    ], strong=True))
    alloc_top = prepare.top_of("mpp", 2)  # 内核、硬件两列和"按需分配"方框上沿对齐，箭头画直线
    prepare.spacer("kernel", alloc_top - BOX_GAP)
    prepare.add(Box("kernel_heap", "kernel", "dma-heap 驱动", [
        mono("/dev/dma_heap/system"),
        "分配物理页（不要求连续）",
        "包成 dma-buf，返回 fd",
        "带缓存：硬件写完、CPU 要读，",
        "得先让 CPU 缓存作废",
    ]))
    prepare.spacer("hw", alloc_top - BOX_GAP)
    prepare.add(Box("hw_ddr_prepare", "hw", "DDR：帧 buffer", [
        "N 块 NV12，每块 buf_size 字节",
        "N 由解码器决定（看界面上",
        "“输出帧见过的不同 buffer”）",
    ]))
    prepare.arrow("app_info", "app_mode", "call", "")
    prepare.arrow("app_info", "mpp_group", "call", "READY", source_fraction=0.85, target_fraction=0.4)
    prepare.arrow("mpp_group", "mpp_allocator", "call", "")
    prepare.arrow("mpp_allocator", "mpp_alloc", "call", "")
    prepare.arrow("mpp_alloc", "kernel_heap", "call", "ioctl", source_fraction=0.22)
    prepare.arrow("kernel_heap", "mpp_alloc", "fd", "fd", source_fraction=0.75)
    prepare.arrow("kernel_heap", "hw_ddr_prepare", "call", "分配", source_fraction=0.4)
    prepare.verdict("整个准备过程我们只说了一句 INFO_CHANGE_READY；组、分配器、块数全由解码器决定", NOTE)

    release = build_stage_release(
        [mono("MppFramePtr 析构 → mpp_frame_deinit"),
         "buffer 引用计数 −1 → 回到解码器内部组的空闲列表",
         "解码器下一帧可以再用它"],
        [Box("app_destroy", "app", "~MppVideoDecoder  mpp_video_decoder.cpp", [
            mono("reset(ctx)  先清掉参考帧和帧槽引用       :257"),
            mono("mpp_destroy(ctx)                      :258"),
            mono("frameBufferModePtr->releaseFrameBuffers() :261"),
            "  没有组、没有自己分配的内存 → 什么都不做",
            mono("frameBufferModePtr.reset()            :262"),
        ], strong=True),
         Box("mpp_destroy", "mpp", "mpp_destroy 里放掉解码器自己的组", [
             "每块 buffer：dec_total（mpp_buffer_impl.cpp:302～303）",
             mono("munmap（映射过的话）   dma_heap.c:306"),
             mono("close(fd)               dma_heap.c:309"),
         ], strong=True),
         Box("kernel_free", "kernel", "dma-buf 最后一个引用没了", ["内核回收物理页"]),
         ],
        [("app_destroy", "mpp_destroy", "call", "destroy", 0.25, 0.3),
         ("mpp_destroy", "kernel_free", "call", "close", 0.75, 0.5)])

    stages = [build_stage_create(MODE_CLASS), prepare,
              build_stage_decode("从解码器自己建的内部组里拿；没有就新分配", "解码器自己分配的某一块"),
              build_stage_play("解码器自己分配的某一块"),
              build_stage_mmap([
                  "内部组用 dma-heap 分配器：",
                  mono("mmap(NULL, size, 读写, MAP_SHARED, fd, 0)"),
                  "allocator_dma_heap.c:345",
                  "映射后地址存进 info.ptr，以后直接返回",
              ], [
                  "带缓存的 heap：START 让 CPU 缓存",
                  "作废，读到的才是 VPU 刚写的像素；",
                  ("不同步可能读到上一帧的旧数据", BAD),
              ]),
              release]
    identity = [
        ("代码里是哪个类", "PureInternalFrameBufferMode：createGroup 返回空组，setUpGroupMemory 什么都不做"),
        ("组谁建", "解码器自己（mpp_dec_normal.cpp:576），我们拿不到"),
        ("内存谁分配", "MPP：请求 ION | CACHABLE，有 /dev/dma_heap 时实际用 dma-heap 的 system"),
        ("CPU 缓存", "带缓存：CPU 读之前必须 DMA_BUF_IOCTL_SYNC，否则可能读到旧数据"),
        ("块数", "不限：解码器要几块分配几块（码流送得快、我们不及时还帧，内存会一直涨）"),
        ("fd 谁 close", "MPP（allocator_dma_heap.c:309），mpp_destroy 时"),
        ("算进 total_now", "算（内部组）"),
        ("零拷贝", "VPU → RGA → QImage 零拷贝；显示到屏幕不是；m1 用 mmap 读像素，再 fwrite 复制到文件"),
        ("优点 / 缺点", "最简单，适合快速出 demo / 内存用量控制不了；内存不一定和显示系统兼容，难做零拷贝显示"),
    ]
    render(path, "配置 1：纯内部分配（pure-internal）",
           "《MPP 开发参考》3.3.2 模式一：不给解码器 buffer 组，组和内存都由解码器自己建、自己分配",
           stages, identity, FOOTNOTES)


# ---------------------------------------------------------------------------------------------
# 配置 2：半内部分配
# ---------------------------------------------------------------------------------------------
def build_mode2(path):
    MODE_CLASS = "HalfInternalFrameBufferMode"
    prepare = Stage("阶段 2  info change：准备帧内存", "我们建组、定块数上限，内存由 MPP 分配")
    prepare.add(build_handle_info_change_box())
    prepare.add(Box("app_group", "app", "子类 HalfInternalFrameBufferMode", [
        "internal/half_internal_frame_buffer_mode.cpp",
        mono("③ createGroup:"),
        mono("     group_get_internal(&组, DRM)     :59"),
        mono("④ setUpGroupMemory:"),
        mono("     limit_config(组, buf_size, 24)   :72"),
        mono("⑤ 父类：control(SET_EXT_BUF_GROUP, 组)"),
        mono("                  frame_buffer_mode.cpp:53"),
        "组的句柄存在父类的 frameGroupPtr，归我们",
    ], strong=True))
    prepare.add(Box("mpp_allocator", "mpp", "选分配器  mpp_allocator.cpp:170～171", [
        "请求的是 DRM；有 /dev/dma_heap 就用 dma-heap",
        "没带 CACHABLE → heap_infos[0] =",
        "\"system-uncached\"（allocator_dma_heap.c:77）",
        "不带 CPU 缓存",
    ], strong=True))
    prepare.add(Box("mpp_limit", "mpp", "limit 模式的组", [
        "每块最大 buf_size，最多 24 块",
        "解码器拿 buffer 时：组里有空闲 → 直接给；",
        "没空闲但不到 24 块 → 新分配一块；",
        ("到 24 块 → 解码器等我们还 buffer", GOOD),
    ]))
    prepare.add(Box("mpp_alloc", "mpp", "新分配一块时", [
        mono("ioctl(DMA_HEAP_IOCTL_ALLOC)    dma_heap.c:196"),
        mono("info->ptr = NULL                dma_heap.c:268"),
        "只拿 fd，不 mmap；inc_total → 算进",
        "mpp_buffer_total_now（mpp_buffer_impl.cpp:471）",
    ]))
    alloc_top = prepare.top_of("mpp", 2)  # 内核、硬件两列和"新分配一块时"方框上沿对齐，箭头画直线
    prepare.spacer("kernel", alloc_top - BOX_GAP)
    prepare.add(Box("kernel_heap", "kernel", "dma-heap 驱动", [
        mono("/dev/dma_heap/system-uncached"),
        "分配物理页（不要求连续）",
        "包成 dma-buf，返回 fd",
        "不带缓存：CPU 读写不走缓存，",
        "不用同步，但 CPU 读得慢",
    ]))
    prepare.spacer("hw", alloc_top - BOX_GAP)
    prepare.add(Box("hw_ddr_prepare", "hw", "DDR：帧 buffer", [
        "最多 24 块 NV12",
        "每块 buf_size 字节",
        "块数慢慢涨到需要的数量",
    ]))
    prepare.arrow("app_info", "app_group", "call", "")
    prepare.arrow("app_group", "mpp_allocator", "call", "建组", source_fraction=0.2, target_fraction=0.3)
    prepare.arrow("mpp_allocator", "mpp_limit", "call", "")
    prepare.arrow("mpp_limit", "mpp_alloc", "call", "")
    prepare.arrow("mpp_alloc", "kernel_heap", "call", "ioctl", source_fraction=0.25)
    prepare.arrow("kernel_heap", "mpp_alloc", "fd", "fd", source_fraction=0.55)
    prepare.arrow("kernel_heap", "hw_ddr_prepare", "call", "分配", source_fraction=0.4)
    prepare.verdict("我们决定“用哪个组、最多几块”；分配器、什么时候分配、分配几块（≤ 24）由 MPP 决定", NOTE)
    prepare.verdict("注意：代码里写的类型是 DRM，但板子上有 /dev/dma_heap 时实际用 dma-heap（mpp_allocator.cpp:170～171），类型只是“请求”", BAD)

    release = build_stage_release(
        [mono("MppFramePtr 析构 → mpp_frame_deinit"),
         "buffer 引用计数 −1 → 回到我们这个组的空闲列表",
         "解码器下一帧可以再用它"],
        [Box("app_destroy", "app", "~MppVideoDecoder  mpp_video_decoder.cpp", [
            mono("reset(ctx)  先清掉参考帧和帧槽引用       :257"),
            mono("mpp_destroy(ctx)                      :258"),
            mono("frameBufferModePtr->releaseFrameBuffers() :261"),
            mono("  frameGroupPtr.reset() = group_put(组)"),
            mono("                  frame_buffer_mode.cpp:65"),
            "  releaseSelfAllocatedMemory：父类默认，空的",
            mono("frameBufferModePtr.reset()            :262"),
            "顺序：解码器先停用 buffer，再放组",
        ], strong=True),
         Box("mpp_group_put", "mpp", "group_put 里释放每一块", [
             "dec_total（mpp_buffer_impl.cpp:302～303）",
             mono("munmap（映射过的话）   dma_heap.c:306"),
             mono("close(fd)               dma_heap.c:309"),
         ], strong=True),
         Box("kernel_free", "kernel", "dma-buf 最后一个引用没了", ["内核回收物理页"]),
         ],
        [("app_destroy", "mpp_group_put", "call", "put", 0.4, 0.3),
         ("mpp_group_put", "kernel_free", "call", "close", 0.75, 0.5)])

    stages = [build_stage_create(MODE_CLASS), prepare,
              build_stage_decode("从我们交给它的组里拿（最多 24 块）", "我们的组里的某一块"),
              build_stage_play("我们的组里的某一块"),
              build_stage_mmap([
                  "内部组用 dma-heap 分配器：",
                  mono("mmap(NULL, size, 读写, MAP_SHARED, fd, 0)"),
                  "allocator_dma_heap.c:345",
                  "映射后地址存进 info.ptr，以后直接返回",
              ], [
                  "不带缓存的 heap：内核基本不用",
                  "做事，调用没有坏处；",
                  "CPU 读不走缓存，比较慢",
              ]),
              release]
    identity = [
        ("代码里是哪个类", "HalfInternalFrameBufferMode：createGroup 建内部组，setUpGroupMemory 只调 limit_config"),
        ("组谁建", "我们（mpp_buffer_group_get_internal，half_internal_frame_buffer_mode.cpp:59），句柄在父类 frameGroupPtr"),
        ("内存谁分配", "MPP：请求 DRM，有 /dev/dma_heap 时实际用 dma-heap 的 system-uncached"),
        ("CPU 缓存", "不带缓存：CPU 读不用同步，但读得慢"),
        ("块数", "最多 24 块（limit_config）；按需分配，慢慢涨到需要的数量（文档说限制“不是 100% 准确”）"),
        ("fd 谁 close", "MPP（allocator_dma_heap.c:309），我们 group_put 时"),
        ("算进 total_now", "算（内部组）"),
        ("零拷贝", "VPU → RGA → QImage 零拷贝；显示到屏幕不是；m1 用 mmap 读像素，再 fwrite 复制到文件"),
        ("优点 / 缺点", "简单，能限制内存用量（mpi_dec_test 默认用这种）/ 限制不精确；内存仍由 MPP 分配，难做零拷贝显示"),
    ]
    render(path, "配置 2：半内部分配（half-internal）",
           "《MPP 开发参考》3.3.2 模式二：我们建一个内部组并限制块数，交给解码器；组里的内存由 MPP 分配",
           stages, identity, FOOTNOTES)


# ---------------------------------------------------------------------------------------------
# 配置 3、4：纯外部分配（只有"外部分配器"那几个方框不一样，各自画全）
# ---------------------------------------------------------------------------------------------
def build_external_prepare(allocator_box, kernel_box, mode_note):
    prepare = Stage("阶段 2  info change：准备帧内存", mode_note)
    prepare.add(build_handle_info_change_box())
    prepare.add(Box("app_group", "app", "③ createGroup  中间类 ExternalFrameBufferMode", [
        "external/external_frame_buffer_mode.cpp", "两种外部配置共用这一层",
        mono("group_get_external(&组, EXT_DMA)       :40"),
        "外部组自己不分配内存，只登记别人给的 buffer",
    ], strong=True))
    prepare.add(allocator_box)
    prepare.add(Box("app_commit", "app", "④-3 登记  中间类，external_frame_buffer_mode.cpp", [
        "24 次：",
        mono("info.type = EXT_DMA;  info.fd = fd[i];"),
        mono("info.ptr = NULL;  info.size = buf_size;"),
        mono("mpp_buffer_commit(组, &info)           :88"),
    ], strong=True))
    prepare.add(Box("app_ready", "app", "⑤ 交给解码器", [
        mono("SET_EXT_BUF_GROUP   frame_buffer_mode.cpp:53"),
        mono("INFO_CHANGE_READY   mpp_video_decoder.cpp:178"),
    ]))
    prepare.add(Box("mpp_group", "mpp", "建外部组", [
        "mode = MPP_BUFFER_EXTERNAL",
        "分配器 = ext_dma（只会导入，不会分配）",
    ]))
    # "commit = import" 方框和左边"④-3 登记"方框上沿对齐（app 列第 3 个）：commit 箭头画直线，
    # 上面空出来的地方留给分配器的 ioctl、fd 两条箭头横穿
    commit_top = prepare.top_of("app", 3)
    prepare.spacer("mpp", commit_top - prepare.top_of("mpp", 1) - BOX_GAP)
    prepare.add(Box("mpp_import", "mpp", "commit = import  mpp_buffer_impl.cpp:417～418", [
        "外部组走 import，不走 alloc：",
        "allocator_ext_dma.c:74 只检查 fd ≥ 0，",
        "ptr 必须是 NULL（不然报错）；",
        ("不 dup fd、不 mmap、不 close fd", GOOD),
        "这一块直接进“空闲”列表",
        ("不 inc_total：不算进 mpp_buffer_total_now", NOTE),
        "（mpp_buffer_impl.cpp:470 只算内部组）",
    ], strong=True))
    prepare.add(Box("mpp_ready", "mpp", "解码器拿到组", [
        "以后只在这 24 块里循环用；",
        "24 块都被占着 → 解码器等",
    ]))
    # 内核、硬件两列往下让，和"② 外部分配器"方框上沿对齐：ioctl、fd 两条箭头就能直着横穿 MPP 列的空白处
    allocator_top = prepare.columns["app"][0].h + BOX_GAP + prepare.columns["app"][1].h + BOX_GAP
    prepare.spacer("kernel", allocator_top - BOX_GAP)
    prepare.add(kernel_box)
    prepare.spacer("hw", allocator_top - BOX_GAP)
    prepare.add(Box("hw_ddr_prepare", "hw", "DDR：帧 buffer", [
        "一开始就是 24 块 NV12",
        "每块 ≥ buf_size 字节",
        "info change 时一次分配完",
    ]))
    prepare.arrow("app_info", "app_group", "call", "")
    prepare.arrow("app_group", "mpp_group", "call", "建组", source_fraction=0.5)
    prepare.arrow("app_group", "app_alloc", "call", "")
    prepare.arrow("app_alloc", "kernel_alloc", "call", "ioctl 分配", source_fraction=0.08)
    prepare.arrow("kernel_alloc", "app_alloc", "fd", "返回 dma-buf fd", source_fraction=0.8)
    prepare.arrow("kernel_alloc", "hw_ddr_prepare", "call", "分配", source_fraction=0.4)
    prepare.arrow("app_alloc", "app_commit", "fd", "24 个 fd")
    prepare.arrow("app_commit", "mpp_import", "fd", "commit fd", source_fraction=0.5)
    prepare.arrow("app_commit", "app_ready", "call", "")
    prepare.arrow("app_ready", "mpp_ready", "call", "交组", source_fraction=0.5)
    prepare.verdict("内存是我们直接找内核要的，MPP 没参与分配；MPP 只拿到 fd，在这 24 块里循环用", NOTE)
    return prepare


def build_external_release(extra_app_line, kernel_lines):
    return build_stage_release(
        [mono("MppFramePtr 析构 → mpp_frame_deinit"),
         "buffer 引用计数 −1 → 回到外部组的空闲列表",
         "解码器下一帧可以再用它（还是那 24 块之一）"],
        [Box("app_destroy", "app", "~MppVideoDecoder  mpp_video_decoder.cpp", [
            mono("① reset(ctx)  先清掉参考帧和帧槽引用     :257"),
            mono("② mpp_destroy(ctx)                    :258"),
            mono("③ frameBufferModePtr->releaseFrameBuffers() :261"),
            mono("     group_put(组)     frame_buffer_mode.cpp:65"),
            mono("     close(fd) × 24"),
            mono("         external_frame_buffer_mode.cpp:101"),
            mono("④ frameBufferModePtr.reset()          :262"),
            extra_app_line,
            ("顺序不能反：先让 MPP 不再引用，再 close fd", BAD),
        ], strong=True),
         Box("mpp_group_put", "mpp", "group_put 里释放每一块", [
             "ext_dma 的 release：",
             mono("munmap（映射过的话）  ext_dma.c:123"),
             ("不 close fd：fd 归我们", GOOD),
             "不 dec_total（本来就没算进去）",
         ], strong=True),
         Box("kernel_free", "kernel", "内核：dma-buf 引用归零", kernel_lines),
         ],
        [("app_destroy", "mpp_group_put", "call", "put", 0.22, 0.3),
         ("app_destroy", "kernel_free", "call", "close", 0.6, 0.5)])


def build_mode3(path):
    MODE_CLASS = "ExternalDmaHeapFrameBufferMode"
    allocator_box = Box("app_alloc", "app", "④-1/2 子类 ExternalDmaHeapFrameBufferMode", [
        "external/external_dma_heap_frame_buffer_mode.cpp",
        "openAllocatorDeviceIfNeeded：",
        mono("open(\"/dev/dma_heap/system-uncached\",    :77"),
        mono("     O_RDONLY | O_CLOEXEC)"),
        "打不开再试 /dev/dma_heap/system",
        "allocOneDmaBuf × 24（中间类循环调）：",
        mono("data.len = buf_size;"),
        mono("data.fd_flags = O_RDWR | O_CLOEXEC;"),
        mono("ioctl(heapFd, DMA_HEAP_IOCTL_ALLOC, &data) :108"),
        "→ data.fd 就是一块 dma-buf 的 fd",
        "24 个 fd 存在中间类的 dmaBufFds，归我们",
    ], strong=True)
    kernel_box = Box("kernel_alloc", "kernel", "dma-heap 驱动", [
        mono("/dev/dma_heap/system-uncached"),
        "分配物理页（不要求连续）",
        "包成 dma-buf，返回 fd",
        "不带缓存：CPU 读不用同步，",
        "但读得慢",
    ])
    prepare = build_external_prepare(allocator_box, kernel_box, "我们自己向内核要 24 块 dma-buf，commit 给 MPP")
    release = build_external_release(mono("   heapFd：子类析构时 close  :24"),
                                     ["dma-buf 没有引用了", "内核回收物理页"])
    stages = [build_stage_create(MODE_CLASS), prepare,
              build_stage_decode("从外部组里拿（就是我们 commit 的 24 块之一）", "我们分配的 24 块之一"),
              build_stage_play("我们分配的 24 块之一"),
              build_stage_mmap([
                  "外部组用 ext_dma 分配器：",
                  mono("mmap(NULL, size, 读写, MAP_SHARED, fd, 0)"),
                  "allocator_ext_dma.c:108（fd 是 O_RDWR 打开的",
                  "才加写权限）；地址存进 info.ptr",
              ], [
                  "system-uncached 不带缓存：内核",
                  "基本不用做事，调用没有坏处",
                  "MPP 自己的 sync 对外部组直接跳过",
              ]),
              release]
    identity = [
        ("代码里是哪个类", "ExternalDmaHeapFrameBufferMode：只实现“开哪个设备、怎么拿一块 fd”；建组、commit、close 在中间类 ExternalFrameBufferMode"),
        ("组谁建", "我们（mpp_buffer_group_get_external，类型 EXT_DMA，external_frame_buffer_mode.cpp:40），句柄在父类 frameGroupPtr"),
        ("内存谁分配", "我们：ioctl(/dev/dma_heap/system-uncached, DMA_HEAP_IOCTL_ALLOC)，MPP 不参与"),
        ("CPU 缓存", "不带缓存（system-uncached）；打不开改用 system 时带缓存，CPU 读前必须同步"),
        ("块数", "固定 24 块，info change 时一次分配完"),
        ("fd 谁 close", "我们（ExternalFrameBufferMode，external_frame_buffer_mode.cpp:101），父类流程保证在 group_put 之后"),
        ("算进 total_now", "不算（外部 commit 的不算），所以界面上“MPP 内部组总量”明显变小"),
        ("零拷贝", "VPU → RGA → QImage 零拷贝；显示到屏幕不是；m1 用 mmap 读像素，再 fwrite 复制到文件"),
        ("优点 / 缺点", "内存完全由我们管：块数、heap 都能选 / 要多写代码，释放顺序要自己保证"),
    ]
    render(path, "配置 3：纯外部分配 —— dma-heap（ext-dma-heap）",
           "《MPP 开发参考》3.3.2 模式三：我们从 /dev/dma_heap 分配 dma-buf，把 fd commit 进外部组，交给解码器",
           stages, identity, FOOTNOTES)


def build_mode4(path):
    MODE_CLASS = "ExternalDrmDumbFrameBufferMode"
    allocator_box = Box("app_alloc", "app", "④-1/2 子类 ExternalDrmDumbFrameBufferMode", [
        "external/external_drm_dumb_frame_buffer_mode.cpp",
        "openAllocatorDeviceIfNeeded：",
        mono("open(\"/dev/dri/card0\", O_RDWR|O_CLOEXEC) :76"),
        "allocOneDmaBuf × 24，每次 3 个 ioctl：",
        mono("a. MODE_CREATE_DUMB                    :106"),
        mono("   width=4096 bpp=8"),
        mono("   height=buf_size÷4096（向上取整）"),
        "   → GEM handle（card0 里的编号，不是 fd）",
        mono("b. PRIME_HANDLE_TO_FD                  :116"),
        mono("   flags = DRM_CLOEXEC | DRM_RDWR → fd"),
        mono("c. MODE_DESTROY_DUMB                   :123"),
        "   放掉 handle；内存由 dma-buf fd 撑着",
        "24 个 fd 存在中间类的 dmaBufFds，归我们",
    ], strong=True)
    kernel_box = Box("kernel_alloc", "kernel", "DRM 驱动（rockchipdrm）", [
        "CREATE_DUMB：给 GEM 对象分配内存",
        "PRIME：把 GEM 对象导出成 dma-buf",
        "缓存属性由驱动决定（未核对）",
    ])
    prepare = build_external_prepare(allocator_box, kernel_box,
                                     "我们从显示驱动要 24 块 dumb buffer，导出成 dma-buf fd，commit 给 MPP")
    release = build_external_release(mono("   drmCardFd：子类析构时 close  :26"),
                                     ["dma-buf 没有引用了，GEM", "对象也没有 handle 了 →", "内核回收内存"])
    stages = [build_stage_create(MODE_CLASS), prepare,
              build_stage_decode("从外部组里拿（就是我们 commit 的 24 块之一）", "我们分配的 24 块之一"),
              build_stage_play("我们分配的 24 块之一",
                               ("○ 这块内存来自显示驱动，本可以 drmModeAddFB2 变成 framebuffer 让显示控制器直接扫描输出"
                                "（真正的零拷贝显示）—— 本 demo 没做", NOTE)),
              build_stage_mmap([
                  "外部组用 ext_dma 分配器：",
                  mono("mmap(NULL, size, 读写, MAP_SHARED, fd, 0)"),
                  "allocator_ext_dma.c:108（mmap 的是 PRIME",
                  "导出的 dma-buf fd，不走 MODE_MAP_DUMB）",
              ], [
                  "dumb buffer 带不带缓存没核对，",
                  "所以照样 START / END 同步；",
                  "MPP 自己的 sync 对外部组直接跳过",
              ]),
              release]
    identity = [
        ("代码里是哪个类", "ExternalDrmDumbFrameBufferMode：只实现“开哪个设备、怎么拿一块 fd”；建组、commit、close 在中间类 ExternalFrameBufferMode"),
        ("组谁建", "我们（mpp_buffer_group_get_external，类型 EXT_DMA，external_frame_buffer_mode.cpp:40），句柄在父类 frameGroupPtr"),
        ("内存谁分配", "我们：DRM_IOCTL_MODE_CREATE_DUMB（/dev/dri/card0），再 PRIME 导出成 dma-buf fd"),
        ("CPU 缓存", "由 rockchip DRM 驱动决定，没核对；所以 m1 读之前照样 DMA_BUF_IOCTL_SYNC"),
        ("块数", "固定 24 块，info change 时一次分配完；每块按 4096 字节一行取整，比 buf_size 稍大"),
        ("fd 谁 close", "我们（ExternalFrameBufferMode，external_frame_buffer_mode.cpp:101），父类流程保证在 group_put 之后"),
        ("算进 total_now", "不算（外部 commit 的不算），所以界面上“MPP 内部组总量”明显变小"),
        ("零拷贝", "VPU → RGA → QImage 零拷贝；显示到屏幕不是；m1 用 mmap 读像素，再 fwrite 复制到文件"),
        ("优点 / 缺点", "内存来自显示驱动，最容易接上零拷贝显示 / 理解和使用最难，要懂 DRM 的 GEM、PRIME"),
    ]
    render(path, "配置 4：纯外部分配 —— DRM dumb buffer（ext-drm-dumb）",
           "《MPP 开发参考》3.3.2 模式三：我们从 /dev/dri/card0 分配 dumb buffer，导出成 dma-buf fd，commit 进外部组",
           stages, identity, FOOTNOTES)


def main():
    output_dir = sys.argv[1] if len(sys.argv) > 1 else "."
    build_mode1(f"{output_dir}/mode1_pure_internal.svg")
    build_mode2(f"{output_dir}/mode2_half_internal.svg")
    build_mode3(f"{output_dir}/mode3_external_dma_heap.svg")
    build_mode4(f"{output_dir}/mode4_external_drm_dumb.svg")
    print("生成了 4 张图 →", output_dir)


if __name__ == "__main__":
    main()
