#!/usr/bin/env python3
"""生成 n0_nvr_mosaic 的 M1～M5 五张数据流图 SVG（n0_m1_dataflow.svg ～ n0_m5_dataflow.svg）。

用法（在 n0_nvr_mosaic 目录下）：
    python3 doc/img/arch/generate_n0_dataflow_svgs.py doc/img/arch

每张图只画这个里程碑自己的数据流，不写“同 M2”“M3 起”之类，别的里程碑当不存在
（2026-12-10 用户定，见 memory/feedback_svg_single_milestone.md）。

布局都一样：左边 4 路（每路一个线程），中间主线程，右边输出，最下面是实测数字。
改图：内容在 build_m1 ～ build_m5 里；坐标常量在文件开头。
改完要渲染检查有没有文字重叠、出框（Mac 上用 Chrome，宽高写 SVG 第一行里的 width、height）：
    "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --headless --disable-gpu \\
        --hide-scrollbars --window-size=宽,高 --screenshot=out.png "file://$PWD/doc/img/arch/n0_m1_dataflow.svg"
"""
import sys
from html import escape

FONT = "PingFang SC, Hiragino Sans GB, Microsoft YaHei, sans-serif"
WIDTH = 1240
LEFT_X, LEFT_W = 20, 450          # 左边：4 路
MID_X, MID_W = 520, 290           # 中间：主线程
RIGHT_X, RIGHT_W = 860, 360       # 右边：输出
TOP_Y = 100                        # 三列方框的上边
CHANNEL_H, CHANNEL_GAP = 104, 12   # 每一路方框的高度、间距
BOTTOM_Y = TOP_Y + 4 * CHANNEL_H + 3 * CHANNEL_GAP  # 三列方框的下边

GREEN, GREEN_DARK, GREEN_FILL = "#4e9a3a", "#2f6b22", "#eef6ee"
BLUE, BLUE_FILL = "#2c6fb0", "#cfe0f3"
ORANGE, ORANGE_DARK, ORANGE_FILL = "#d08a3a", "#8a5a1c", "#fff4e0"
PURPLE, PURPLE_FILL = "#7a5ab0", "#f3eefa"
GRAY = "#888"


class Svg:
    def __init__(self, title, subtitle):
        self.items = []
        self.title, self.subtitle = title, subtitle
        self.height = BOTTOM_Y + 40

    def rect(self, x, y, w, h, fill, stroke, dash=False, rx=8):
        dash_attr = ' stroke-dasharray="6,4"' if dash else ""
        self.items.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" stroke="{stroke}"{dash_attr}/>')

    def text(self, x, y, s, size=12, color="#333", anchor="start", bold=False):
        weight = ' font-weight="bold"' if bold else ""
        self.items.append(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" fill="{color}"{weight}>{escape(s)}</text>')

    def arrow(self, x1, y1, x2, y2, color=BLUE, dash=False):
        dash_attr = ' stroke-dasharray="6,4"' if dash else ""
        marker = "arrowGray" if color == GRAY else "arrow"
        self.items.append(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{color}" stroke-width="2"{dash_attr} marker-end="url(#{marker})"/>')

    def queue(self, x, y):
        """FrameQueue 小图标：4 个格子 + “≤4”，左上角写名字"""
        self.rect(x, y, 136, 32, "#ffffff", BLUE, rx=5)
        for slot_index in range(4):
            self.rect(x + 8 + slot_index * 26, y + 6, 22, 20, BLUE_FILL, BLUE, rx=0)
        self.text(x + 122, y + 21, "≤4", size=10, color=BLUE, anchor="middle")
        self.text(x + 68, y - 7, "FrameQueue", size=11, color=BLUE, anchor="middle")

    def mosaic(self, center_x, y, w=200, h=112):
        """2×2 大图小图标"""
        x = center_x - w / 2
        self.rect(x, y, w, h, "#ffffff", ORANGE_DARK, rx=0)
        self.items.append(f'<line x1="{center_x}" y1="{y}" x2="{center_x}" y2="{y + h}" stroke="{ORANGE_DARK}"/>')
        self.items.append(f'<line x1="{x}" y1="{y + h / 2}" x2="{x + w}" y2="{y + h / 2}" stroke="{ORANGE_DARK}"/>')
        for cell_index, (cell_x, cell_y) in enumerate([(x + w / 4, y + h / 4), (x + 3 * w / 4, y + h / 4),
                                                       (x + w / 4, y + 3 * h / 4), (x + 3 * w / 4, y + 3 * h / 4)]):
            self.text(cell_x, cell_y + 5, f"ch{cell_index}", size=13, color="#222", anchor="middle")

    def lines(self, x, y, rows, anchor="start", step=19):
        """一行一个 (文字, 字号, 颜色, 是否加粗)；返回下一行的 y"""
        for text, size, color, bold in rows:
            self.text(x, y, text, size=size, color=color, anchor=anchor, bold=bold)
            y += step
        return y

    def notes(self, rows):
        """图最下面的说明行"""
        y = BOTTOM_Y + 30
        for text, color in rows:
            self.text(WIDTH / 2, y, text, size=12, color=color, anchor="middle")
            y += 22
        self.height = y + 10

    def save(self, path):
        out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{WIDTH}" height="{self.height}" viewBox="0 0 {WIDTH} {self.height}" font-family="{FONT}">',
               f'<rect x="0" y="0" width="{WIDTH}" height="{self.height}" fill="#ffffff"/>',
               '<defs>',
               f'<marker id="arrow" markerWidth="10" markerHeight="10" refX="9" refY="5" orient="auto" markerUnits="userSpaceOnUse"><path d="M0,0 L10,5 L0,10 z" fill="{BLUE}"/></marker>',
               f'<marker id="arrowGray" markerWidth="10" markerHeight="10" refX="9" refY="5" orient="auto" markerUnits="userSpaceOnUse"><path d="M0,0 L10,5 L0,10 z" fill="{GRAY}"/></marker>',
               '</defs>',
               f'<text x="{WIDTH / 2}" y="32" font-size="20" font-weight="bold" text-anchor="middle" fill="#222">{escape(self.title)}</text>',
               f'<text x="{WIDTH / 2}" y="56" font-size="13" text-anchor="middle" fill="#555">{escape(self.subtitle)}</text>']
        out += self.items
        out.append('</svg>')
        with open(path, "w", encoding="utf-8") as f:
            f.write("\n".join(out) + "\n")


# 4 路输入（app/app_config.h 的 kChannelInputs；分辨率、帧数是 2026-11-17 ffprobe 数的）
CHANNEL_INPUTS = ["aaa.264（H.264 1920×1080，1803 帧）",
                  "out_720p.h265（H.265 1280×720，1803 帧）",
                  "main_1080p.h264（H.264 1920×1080，60 帧）",
                  "out.h265（H.265 1920×1080，stride 2304，60 帧）"]


def channel_y(channel_index):
    return TOP_Y + channel_index * (CHANNEL_H + CHANNEL_GAP)


def draw_channel_with_queue(svg, channel_index, input_text, stage_text):
    """一路：线程方框，里面 解码段 → FrameQueue；返回队列右边缘的中点"""
    y = channel_y(channel_index)
    svg.rect(LEFT_X, y, LEFT_W, CHANNEL_H, GREEN_FILL, GREEN)
    svg.text(LEFT_X + 14, y + 22, f"ch{channel_index} · 解码线程 {channel_index}", size=13, color=GREEN_DARK, bold=True)
    svg.text(LEFT_X + 14, y + 44, input_text)
    svg.rect(LEFT_X + 14, y + 58, 210, 32, "#ffffff", GREEN, rx=5)
    svg.text(LEFT_X + 119, y + 79, stage_text, anchor="middle", color="#222")
    svg.arrow(LEFT_X + 226, y + 74, LEFT_X + 264, y + 74, color=GRAY)
    svg.text(LEFT_X + 245, y + 67, "push", size=10, color=GRAY, anchor="middle")
    svg.queue(LEFT_X + 270, y + 58)
    return LEFT_X + 406, y + 74


def draw_queues_to_main(svg, queue_ends, pop_labels=("pop",)):
    """4 个队列 → 主线程方框左边"""
    for channel_index, (x, y) in enumerate(queue_ends):
        svg.arrow(x, y, MID_X - 4, TOP_Y + 150 + channel_index * 36)
    for label_index, pop_label in enumerate(pop_labels):
        svg.text(LEFT_X + 410, TOP_Y + 46 + label_index * 14, pop_label, size=10, color=BLUE)


def draw_right_boxes(svg, boxes, has_arrows=True):
    """右边一列从上往下排的方框，相邻两个之间画向下的箭头。boxes：(高度, 边框色, 底色, 是否虚线, 行列表)"""
    y = TOP_Y
    centers = []
    for box_index, (h, stroke, fill, dash, rows) in enumerate(boxes):
        if box_index > 0 and has_arrows:
            svg.arrow(RIGHT_X + RIGHT_W / 2, y - 26, RIGHT_X + RIGHT_W / 2, y - 4, color=PURPLE)
        svg.rect(RIGHT_X, y, RIGHT_W, h, fill, stroke, dash=dash)
        svg.lines(RIGHT_X + RIGHT_W / 2, y + 24, rows, anchor="middle")
        centers.append(y + h / 2)
        y += h + 30
    return centers


def title_row(text):
    return (text, 13, "#222", True)


def row(text, size=12, color="#333"):
    return (text, size, color, False)


def small(text):
    return (text, 11, "#555", False)


def build_m1(path):
    svg = Svg("M1 数据流：4 个线程各解一路，解出的帧只计数",
              "每一路一个线程、一个 DecodeStage（StreamFileReader 读文件 + MppDecoder 解码）；4 路互不相干，主线程只负责起线程、等结束、打印")
    for channel_index, input_text in enumerate(CHANNEL_INPUTS):
        y = channel_y(channel_index)
        svg.rect(LEFT_X, y, LEFT_W, CHANNEL_H, GREEN_FILL, GREEN)
        svg.text(LEFT_X + 14, y + 22, f"ch{channel_index} · 线程 {channel_index}：decodeChannelToEnd", size=13, color=GREEN_DARK, bold=True)
        svg.text(LEFT_X + 14, y + 44, input_text)
        svg.rect(LEFT_X + 14, y + 58, 130, 32, "#ffffff", GREEN, rx=5)
        svg.text(LEFT_X + 79, y + 79, "StreamFileReader", anchor="middle", color="#222")
        svg.arrow(LEFT_X + 146, y + 74, LEFT_X + 196, y + 74, color=GRAY)
        svg.text(LEFT_X + 171, y + 67, "Chunk", size=10, color=GRAY, anchor="middle")
        svg.rect(LEFT_X + 200, y + 58, 100, 32, "#ffffff", GREEN, rx=5)
        svg.text(LEFT_X + 250, y + 79, "MppDecoder", anchor="middle", color="#222")
        svg.arrow(LEFT_X + 302, y + 74, LEFT_X + 336, y + 74, color=GRAY)
        svg.text(LEFT_X + 319, y + 67, "Frame", size=10, color=GRAY, anchor="middle")
        svg.text(LEFT_X + 342, y + 70, "计数后析构", size=11, color="#555")
        svg.text(LEFT_X + 342, y + 86, "buffer 还回组", size=11, color="#555")
        svg.arrow(MID_X - 4, y + CHANNEL_H / 2, LEFT_X + LEFT_W + 4, y + CHANNEL_H / 2, color=GRAY, dash=True)

    svg.rect(MID_X, TOP_Y, MID_W, BOTTOM_Y - TOP_Y, ORANGE_FILL, ORANGE)
    cx = MID_X + MID_W / 2
    svg.lines(cx, TOP_Y + 26, [
        ("主线程", 14, ORANGE_DARK, True),
        row("runM1DecodeChannels"),
        ("", 8, "#555", False),
        row("① 4 路依次 open"),
        small("fopen(\"rb\")、mpp_create、mpp_init"),
        small("split_parse = 1：解码器自己找帧边界"),
        small("有一路失败就 return 1"),
        ("", 8, "#555", False),
        row("② 起 4 个线程（std::thread）"),
        small("每个线程跑 decodeChannelToEnd"),
        ("", 8, "#555", False),
        row("③ join：等 4 个线程都结束"),
        small("这期间主线程什么都不做"),
        ("", 8, "#555", False),
        row("④ 每路打印一行"),
        small("正常帧、错误帧、读入字节、用时"),
        small("有一路出错或错误帧 > 0 就 return 1"),
    ], anchor="middle", step=21)
    svg.text((LEFT_X + LEFT_W + MID_X) / 2, TOP_Y + CHANNEL_H / 2 - 8, "起 / join", size=10, color=GRAY, anchor="middle")

    draw_right_boxes(svg, [
        (210, PURPLE, PURPLE_FILL, False, [
            title_row("每一路线程里一圈一圈做"),
            row("① 取帧 decode_get_frame（不阻塞）"),
            row("② 没有帧：fread 一块 64 KB 的 Chunk"),
            row("③ decode_put_packet 送进解码器"),
            small("一块可能是半帧，也可能有好几帧"),
            small("第一次取到 info change：建 DRM buffer 组"),
            small("（每块 buf_size，最多 24 块）"),
            small("读到文件末尾：送带 EOS 的包，取完剩下的帧"),
        ]),
        (190, PURPLE, "#ffffff", True, [
            title_row("没有输出文件，只有日志"),
            small("2026-11-23 上板实测"),
            row("ch0 aaa.264：1803 帧，58449590 字节，2856 ms"),
            row("ch1 out_720p.h265：1803 帧，2268 ms"),
            row("ch2 main_1080p.h264：60 帧，225 ms"),
            row("ch3 out.h265：60 帧，214 ms"),
            row("4 路全部结束，总用时 2856 ms"),
            small("错误帧都是 0；帧数和 ffprobe 数的一致"),
        ]),
    ], has_arrows=False)
    svg.notes([("数据：文件 →（fread 64 KB）Chunk →（包成 MppPacket 送进解码器）Packet →（硬件解码）Frame → 计数后马上析构，不往别处送", "#a0522d")])
    svg.save(path)


def draw_mosaic_main(svg, func_name, rows_before, rows_after):
    """中间主线程方框：名字、拼图说明、2×2 大图、结束说明"""
    svg.rect(MID_X, TOP_Y, MID_W, BOTTOM_Y - TOP_Y, ORANGE_FILL, ORANGE)
    cx = MID_X + MID_W / 2
    y = svg.lines(cx, TOP_Y + 24, [("主线程", 14, ORANGE_DARK, True), small(func_name)] + rows_before, anchor="middle")
    svg.mosaic(cx, y - 4)
    svg.lines(cx, y + 128, rows_after, anchor="middle")


def build_m2(path):
    svg = Svg("M2 数据流：4 个解码线程放帧，主线程用 RGA 拼 2×2 大图，抽两张存成 .yuv",
              "每一路一个线程、一个解码器、一个最多排 4 帧的队列；主线程每拼一张，从 4 个队列各取一帧")
    queue_ends = [draw_channel_with_queue(svg, i, CHANNEL_INPUTS[i], "DecodeStage → MppDecoder") for i in range(4)]
    draw_queues_to_main(svg, queue_ends)
    draw_mosaic_main(svg, "runM2ComposeMosaic", [
        title_row("MosaicComposeStage"),
        row("composeNextMosaic()"),
        small("ch0～ch3 各 pop 一帧（空了就等）"),
        small("RGA improcess 缩成 960×540 贴进格子"),
        small("帧析构 → buffer 还回那一路解码器"),
        ("", 4, "#555", False),
    ], [
        small("大图 1920×1080（stride 1920×1088）"),
        small("只有一块 buffer，每张都在上面改"),
        small("某一路解完：不再 pop，格子停在最后一帧"),
        small("4 路都解完：返回 AllChannelsEnded"),
    ])
    centers = draw_right_boxes(svg, [
        (130, PURPLE, PURPLE_FILL, False, [
            title_row("Nv12FileWriter"),
            row("只存第 30、300 张（isSnapshotMosaic）"),
            small("mpp_buffer_get_ptr 拿 CPU 地址"),
            small("Y 写 1080 行；UV 从第 1088 行起写 540 行"),
            small("每张 3110400 字节，不带文件头"),
        ]),
        (110, PURPLE, "#ffffff", True, [
            title_row("/userdata/av/mosaic_m2_snapshots.yuv"),
            row("2 张，一共 6220800 字节"),
            small("拉回 Mac，ffmpeg 转成 PNG 看"),
            small("第 30 张 4 路都在动；第 300 张 ch2、ch3 已停"),
        ]),
    ])
    svg.arrow(MID_X + MID_W + 4, centers[0], RIGHT_X - 4, centers[0], color=PURPLE)
    svg.notes([
        ("队列是缓冲：解码线程放满 4 帧就等，主线程取空了就等，两边谁快谁等", "#555"),
        ("2026-11-17 上板实测：拼 1803 张，7164 ms（251.7 张/秒）；每一路 贴进大图的帧数 = 解出的帧数（1803 / 1803 / 60 / 60），一帧不丢", "#a0522d"),
    ])
    svg.save(path)


def encoder_box(fps_text):
    return (150, PURPLE, PURPLE_FILL, False, [
        title_row("EncodeStage → MppEncoder"),
        row(f"H.265，CBR 4 Mbps，{fps_text}，GOP 60"),
        small("大图 buffer 包成 MppFrame，不拷像素"),
        small("encode_put_frame → encode_get_packet"),
        small("返回时编码器已经读完大图，可以接着贴"),
        small("结束时 drainEncoder：送 EOS，取完剩下的包"),
    ])


def build_m3(path):
    svg = Svg("M3 数据流：4 个解码线程放帧，主线程拼一张、编一张，写进 mosaic.h265",
              "每一路一个线程、一个解码器、一个最多排 4 帧的队列；主线程拼好一张大图，马上交给 MPP 编码器编成 H.265")
    queue_ends = [draw_channel_with_queue(svg, i, CHANNEL_INPUTS[i], "DecodeStage → MppDecoder") for i in range(4)]
    draw_queues_to_main(svg, queue_ends)
    draw_mosaic_main(svg, "runMosaicEncodePipeline", [
        title_row("MosaicComposeStage"),
        row("composeNextMosaic()"),
        small("ch0～ch3 各 pop 一帧（空了就等）"),
        small("RGA improcess 缩成 960×540 贴进格子"),
        small("帧析构 → buffer 还回那一路解码器"),
        ("", 4, "#555", False),
    ], [
        small("大图 1920×1080（stride 1920×1088）"),
        small("只有一块 buffer：拼一张、编一张"),
        small("某一路解完：格子停在最后一帧"),
        small("4 路都解完：AllChannelsEnded → 排空编码器"),
    ])
    centers = draw_right_boxes(svg, [
        encoder_box("30 fps"),
        (96, PURPLE, PURPLE_FILL, False, [
            title_row("StreamFileWriter"),
            row("最前面写码流头（VPS / SPS / PPS）"),
            small("之后每编出一个 Packet 就 fwrite"),
        ]),
        (90, PURPLE, "#ffffff", True, [
            title_row("/userdata/av/mosaic.h265"),
            row("裸 H.265 码流，1920×1080"),
            small("拉回 Mac 用 ffplay 看"),
        ]),
    ])
    svg.arrow(MID_X + MID_W + 4, centers[0], RIGHT_X - 4, centers[0], color=PURPLE)
    svg.notes([
        ("拼图节奏由解码速度决定：能多快就多快；队列满了解码线程等，队列空了主线程等", "#555"),
        ("2026-12-08 上板实测：1803 帧，15728 ms（114.6 fps），29806407 字节；两次运行 md5 一致", "#a0522d"),
    ])
    svg.save(path)


def build_m4(path):
    svg = Svg("M4 数据流：程序把大图编成 H.265 写进 FIFO，gst 从另一头读出来硬解、显示到屏幕",
              "脚本 run_m4_on_board_with_mac.sh 建 FIFO、后台起 gst-launch-1.0、再起本程序；两个进程通过 FIFO 传码流")
    queue_ends = [draw_channel_with_queue(svg, i, CHANNEL_INPUTS[i], "DecodeStage → MppDecoder") for i in range(4)]
    draw_queues_to_main(svg, queue_ends)
    draw_mosaic_main(svg, "runM4EncodeMosaicToFifo", [
        small("→ runMosaicEncodePipeline(kM4FifoPath)"),
        title_row("MosaicComposeStage"),
        small("ch0～ch3 各 pop 一帧（空了就等）"),
        small("RGA improcess 缩成 960×540 贴进格子"),
        small("帧析构 → buffer 还回那一路解码器"),
        ("", 4, "#555", False),
    ], [
        small("大图 1920×1080（stride 1920×1088）"),
        small("只有一块 buffer：拼一张、编一张"),
        small("4 路都解完：排空编码器，关 FIFO 写端"),
        small("gst 读到 EOF，播完最后一帧退出"),
    ])
    centers = draw_right_boxes(svg, [
        (82, PURPLE, PURPLE_FILL, False, [
            title_row("EncodeStage → MppEncoder"),
            row("H.265，CBR 4 Mbps，30 fps，GOP 60"),
            small("StreamFileWriter 先写码流头，再逐包 fwrite"),
        ]),
        (82, BLUE, "#eef4fb", False, [
            title_row("FIFO /tmp/n0_mosaic.fifo"),
            row("mkfifo 建的命名管道，数据不落盘"),
            small("内核缓冲 64 KB：写满了 fwrite 就等（背压）"),
        ]),
        (110, GREEN, GREEN_FILL, False, [
            title_row("gst-launch-1.0（另一个进程）"),
            row("filesrc → h265parse → mppvideodec"),
            row("→ waylandsink"),
            small("h265parse 切出一帧帧；mppvideodec 用 MPP 硬解"),
        ]),
        (60, "#666", "#ffffff", True, [
            title_row("屏幕"),
            small("Wayland 合成器画到 HDMI 屏"),
        ]),
    ])
    svg.arrow(MID_X + MID_W + 4, centers[0], RIGHT_X - 4, centers[0], color=PURPLE)
    svg.notes([
        ("FIFO 有背压：gst 读得慢，内核缓冲写满，本程序的 fwrite 就停住，整条流水线被拖到和播放一样快", "#555"),
        ("2026-12-09 上板实测：1803 帧，用时 60048 ms，按正常速度播，没有快放", "#a0522d"),
    ])
    svg.save(path)


def build_m5(path):
    svg = Svg("M5 数据流：4 路帧率不同，主线程按主时钟每 1/30 秒拼一张，编进 mosaic_m5.h265",
              "解码线程给每一帧打时间戳 pts；主线程每一拍只贴“到点了的最新一帧”，没到点就保持上一帧，过时的丢掉")
    m5_inputs = ["aaa.264：30 fps，1803 帧",
                 "n0_ch1_15fps.h264：15 fps，902 帧",
                 "n0_ch2_60fps.h264：60 fps，3606 帧",
                 "aaa.264：30 fps，第 300 帧放进队列前停 2 秒"]
    queue_ends = [draw_channel_with_queue(svg, i, m5_inputs[i], "DecodeStage：解码 + 打 pts") for i in range(4)]
    draw_queues_to_main(svg, queue_ends, pop_labels=("第一张：pop", "tryPopIfDue"))
    draw_mosaic_main(svg, "runMosaicByClockEncodePipeline", [
        title_row("MasterClock"),
        small("第一张：阻塞着等 4 路的第一帧，拼完才 start"),
        small("第 k 拍：睡到 k × 1000000 / 30 微秒"),
        title_row("composeMosaicByClock"),
        small("每路 tryPopIfDue：取出所有到点的帧"),
        small("只贴最新一帧，旧的丢弃（dropped）"),
        small("一帧都没到点：格子不动（repeated）"),
    ], [
        small("大图 1920×1080，只有一块 buffer"),
        small("4 路都解完：AllChannelsEnded → 排空编码器"),
    ])
    centers = draw_right_boxes(svg, [
        encoder_box("30 fps（拼图节拍）"),
        (96, PURPLE, PURPLE_FILL, False, [
            title_row("StreamFileWriter"),
            row("最前面写码流头（VPS / SPS / PPS）"),
            small("之后每编出一个 Packet 就 fwrite"),
        ]),
        (90, PURPLE, "#ffffff", True, [
            title_row("/userdata/av/mosaic_m5.h265"),
            row("裸 H.265 码流，每秒 30 张大图"),
            small("拉回 Mac 用 ffplay 看"),
        ]),
    ])
    svg.arrow(MID_X + MID_W + 4, centers[0], RIGHT_X - 4, centers[0], color=PURPLE)
    svg.notes([
        ("pts = 帧序号 × 1000000 / fps（微秒）；帧的 pts ≤ 主时钟位置，就算“到点了”", "#555"),
        ("2026-12-09 上板实测：拼 1804 张，60185 ms；ch0 显示 1803；ch1 显示 902、重复 901；ch2 显示 1804、丢弃 1802；ch3 重复 55、丢弃 55", "#a0522d"),
    ])
    svg.save(path)


def main():
    out_dir = sys.argv[1] if len(sys.argv) > 1 else "."
    for milestone_index, build in enumerate([build_m1, build_m2, build_m3, build_m4, build_m5], start=1):
        build(f"{out_dir}/n0_m{milestone_index}_dataflow.svg")


if __name__ == "__main__":
    main()
