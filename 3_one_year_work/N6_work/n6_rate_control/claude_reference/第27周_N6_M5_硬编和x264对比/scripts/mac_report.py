#!/usr/bin/env python3
"""汇总一组结果：summary.csv + quality.csv + 每帧 CSV → report.md、per_second_bitrate.csv、*.svg

用法：python3 scripts/mac_report.py m1 [结果根目录，默认 results]
只用标准库（Mac 上没装 matplotlib），曲线自己画成 SVG。
"""
import csv
import statistics
import sys
from pathlib import Path

# 每组额外画的曲线：(x 列, y 列, 标题, 只取哪些行)。y 列可以是 summary 或 quality 里的任何列
GROUP_CURVES = {
    "m3": [
        ("gop", "actualBps", "GOP 长度 vs 实际码率（CBR 4 Mbps）", lambda row: True),
        ("gop", "psnrAverage", "GOP 长度 vs PSNR", lambda row: True),
    ],
    "m4qp": [
        ("fixedQp", "actualBps", "FIXQP：QP vs 实际码率", lambda row: row["rcMode"] == "fixqp"),
        ("fixedQp", "psnrAverage", "FIXQP：QP vs PSNR", lambda row: row["rcMode"] == "fixqp"),
    ],
    "m2": [
        ("targetBps", "psnrAverage", "CBR 目标码率 vs PSNR（拐点）", lambda row: row["rcMode"] == "cbr"),
        ("targetBps", "ssimAll", "CBR 目标码率 vs SSIM", lambda row: row["rcMode"] == "cbr"),
    ],
}

SERIES_COLORS = ["#2a6fdb", "#e0662b", "#2f9e44", "#b23aa8", "#c99a06", "#0f8b8d", "#d6336c", "#5c5f66"]


def read_csv_rows(path):
    if not path.exists():
        return []
    with path.open(newline="") as csv_file:
        return list(csv.DictReader(csv_file))


def to_float(text, default=None):
    try:
        return float(text)
    except (TypeError, ValueError):
        return default


def material_name(input_name):
    return input_name.replace("_1080p.nv12", "").replace(".nv12", "")


def compute_per_second_bitrates(frame_rows, fps):
    """按帧号每 fps 帧算一秒；最后不满一秒的部分不算"""
    bitrates = []
    for second_index in range(len(frame_rows) // fps):
        second_rows = frame_rows[second_index * fps:(second_index + 1) * fps]
        bitrates.append(sum(int(row["sizeBytes"]) for row in second_rows) * 8)
    return bitrates


def average_or_none(values):
    return sum(values) / len(values) if values else None


def format_number(value, digits=2):
    return "-" if value is None else f"{value:.{digits}f}"


def write_svg_line_chart(svg_path, title, x_label, y_label, series_list):
    """series_list: [(名字, [(x, y), ...]), ...]"""
    all_points = [point for _, points in series_list for point in points if point[1] is not None]
    if not all_points:
        return False
    width, height = 760, 420
    left, right, top, bottom = 80, 190, 40, 50
    plot_width, plot_height = width - left - right, height - top - bottom
    x_min = min(point[0] for point in all_points)
    x_max = max(point[0] for point in all_points)
    y_min = min(point[1] for point in all_points)
    y_max = max(point[1] for point in all_points)
    if x_max == x_min:
        x_max = x_min + 1
    y_padding = (y_max - y_min) * 0.08 or abs(y_max) * 0.05 or 1
    y_min, y_max = y_min - y_padding, y_max + y_padding

    def to_svg_x(x_value):
        return left + (x_value - x_min) / (x_max - x_min) * plot_width

    def to_svg_y(y_value):
        return top + (1 - (y_value - y_min) / (y_max - y_min)) * plot_height

    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" font-family="sans-serif" font-size="12">',
        f'<rect width="{width}" height="{height}" fill="#ffffff"/>',
        f'<text x="{left}" y="22" font-size="15" font-weight="bold">{title}</text>',
        f'<line x1="{left}" y1="{top + plot_height}" x2="{left + plot_width}" y2="{top + plot_height}" stroke="#333"/>',
        f'<line x1="{left}" y1="{top}" x2="{left}" y2="{top + plot_height}" stroke="#333"/>',
        f'<text x="{left + plot_width / 2}" y="{height - 12}" text-anchor="middle">{x_label}</text>',
        f'<text x="18" y="{top + plot_height / 2}" text-anchor="middle" transform="rotate(-90 18 {top + plot_height / 2})">{y_label}</text>',
    ]
    for tick_index in range(6):
        tick_y = y_min + (y_max - y_min) * tick_index / 5
        svg_y = to_svg_y(tick_y)
        parts.append(f'<line x1="{left}" y1="{svg_y:.1f}" x2="{left + plot_width}" y2="{svg_y:.1f}" stroke="#e5e5e5"/>')
        parts.append(f'<text x="{left - 6}" y="{svg_y + 4:.1f}" text-anchor="end">{tick_y:.3g}</text>')
        tick_x = x_min + (x_max - x_min) * tick_index / 5
        svg_x = to_svg_x(tick_x)
        parts.append(f'<text x="{svg_x:.1f}" y="{top + plot_height + 18}" text-anchor="middle">{tick_x:.3g}</text>')
    for series_index, (series_name, points) in enumerate(series_list):
        color = SERIES_COLORS[series_index % len(SERIES_COLORS)]
        valid_points = sorted(point for point in points if point[1] is not None)
        if not valid_points:
            continue
        path_text = " ".join(f"{to_svg_x(x):.1f},{to_svg_y(y):.1f}" for x, y in valid_points)
        parts.append(f'<polyline points="{path_text}" fill="none" stroke="{color}" stroke-width="2"/>')
        if len(valid_points) <= 20:
            for x_value, y_value in valid_points:
                parts.append(f'<circle cx="{to_svg_x(x_value):.1f}" cy="{to_svg_y(y_value):.1f}" r="3" fill="{color}"/>')
        legend_y = top + 10 + series_index * 18
        parts.append(f'<rect x="{left + plot_width + 14}" y="{legend_y - 9}" width="12" height="12" fill="{color}"/>')
        parts.append(f'<text x="{left + plot_width + 32}" y="{legend_y + 1}">{series_name}</text>')
    parts.append("</svg>")
    svg_path.write_text("\n".join(parts), encoding="utf-8")
    return True


def build_run_rows(result_dir):
    summary_rows = read_csv_rows(result_dir / "summary.csv")
    quality_by_run = {row["runName"]: row for row in read_csv_rows(result_dir / "quality.csv")}
    seek_by_run = {row["runName"]: row for row in read_csv_rows(result_dir / "seek.csv")}
    run_rows = []
    for summary_row in summary_rows:
        run_row = dict(summary_row)
        run_row.update(quality_by_run.get(summary_row["runName"], {}))
        run_row.update(seek_by_run.get(summary_row["runName"], {}))
        fps = int(summary_row["fps"])
        frame_rows = read_csv_rows(result_dir / f"{summary_row['runName']}.csv")
        per_second = compute_per_second_bitrates(frame_rows, fps)
        run_row["perSecondBps"] = per_second
        run_row["maxSecondBps"] = max(per_second) if per_second else None
        run_row["minSecondBps"] = min(per_second) if per_second else None
        run_row["stdevSecondBps"] = statistics.pstdev(per_second) if len(per_second) > 1 else None
        key_sizes = [int(row["sizeBytes"]) for row in frame_rows if row["isKeyFrame"] == "1"]
        other_sizes = [int(row["sizeBytes"]) for row in frame_rows if row["isKeyFrame"] != "1"]
        run_row["keyFrameAverageKb"] = average_or_none([size / 1024 for size in key_sizes])
        run_row["otherFrameAverageKb"] = average_or_none([size / 1024 for size in other_sizes])
        run_row["material"] = material_name(summary_row["input"])
        run_row["longTermRefFrameCount"] = sum(1 for row in frame_rows if row.get("isUsingLongTermRef") == "1")
        run_rows.append(run_row)
    return run_rows


def write_main_table(lines, run_rows):
    lines.append("| 名字 | 编码器 | 素材 | 码控 | 目标 Mbps | 实际 Mbps | 偏差 | 每秒最大 / 最小 Mbps | 每秒标准差 Mbps "
                 "| 平均 QP | I 帧平均 KB | 其他帧平均 KB | PSNR 平均 dB | SSIM | 每帧 ms（平均 / 最大） | CPU |")
    lines.append("|" + "---|" * 16)
    for run_row in run_rows:
        if run_row["encoder"] == "none":
            continue
        target_bps = to_float(run_row["targetBps"])
        actual_bps = to_float(run_row["actualBps"])
        deviation_text = "-"
        if run_row["rcMode"] != "fixqp" and target_bps:
            deviation_text = f"{(actual_bps - target_bps) / target_bps * 100:+.1f}%"
        max_text = format_number(run_row["maxSecondBps"] / 1e6 if run_row["maxSecondBps"] else None)
        min_text = format_number(run_row["minSecondBps"] / 1e6 if run_row["minSecondBps"] else None)
        stdev_text = format_number(run_row["stdevSecondBps"] / 1e6 if run_row["stdevSecondBps"] is not None else None)
        target_text = "-" if run_row["rcMode"] == "fixqp" else format_number(target_bps / 1e6)
        rc_text = run_row["rcMode"] + (f" qp{run_row['fixedQp']}" if run_row["rcMode"] == "fixqp" else "")
        if run_row.get("preset", "-") != "-":
            rc_text += f"（{run_row['preset']}）"
        lines.append(
            f"| {run_row['runName']} | {run_row['encoder']} | {run_row['material']} | {rc_text} | {target_text} "
            f"| {format_number(actual_bps / 1e6)} | {deviation_text} | {max_text} / {min_text} | {stdev_text} "
            f"| {format_number(to_float(run_row['averageQp']), 1)} | {format_number(run_row['keyFrameAverageKb'], 1)} "
            f"| {format_number(run_row['otherFrameAverageKb'], 1)} | {format_number(to_float(run_row.get('psnrAverage')))} "
            f"| {format_number(to_float(run_row.get('ssimAll')), 4)} "
            f"| {format_number(to_float(run_row['averageEncodeMs']))} / {format_number(to_float(run_row['maxEncodeMs']))} "
            f"| {run_row['cpuPercent']}% |")


def write_storage_table(lines, run_rows):
    lines.append("")
    lines.append("## 存储量（按实测平均码率换算）")
    lines.append("")
    lines.append("每路每天 = 平均码率 × 86400 ÷ 8；4 路 30 天 = 每路每天 × 4 × 30。1 GB = 10^9 字节。")
    lines.append("")
    lines.append("| 名字 | 实际 Mbps | 每路每天 GB | 4 路 30 天 TB |")
    lines.append("|---|---|---|---|")
    for run_row in run_rows:
        if run_row["encoder"] == "none":
            continue
        actual_bps = to_float(run_row["actualBps"])
        gigabytes_per_day = actual_bps * 86400 / 8 / 1e9
        lines.append(f"| {run_row['runName']} | {actual_bps / 1e6:.2f} | {gigabytes_per_day:.1f} "
                     f"| {gigabytes_per_day * 4 * 30 / 1000:.2f} |")


def write_charts(lines, group, result_dir, run_rows):
    lines.append("")
    lines.append("## 曲线")
    lines.append("")
    for material in sorted({run_row["material"] for run_row in run_rows}):
        series_list = []
        for run_row in run_rows:
            if run_row["material"] == material and run_row["perSecondBps"]:
                points = [(second_index, bps / 1e6) for second_index, bps in enumerate(run_row["perSecondBps"])]
                series_list.append((run_row["runName"], points))
        svg_name = f"per_second_bitrate_{material}.svg"
        if write_svg_line_chart(result_dir / svg_name, f"{group} 每秒码率（{material}）", "第几秒", "Mbps", series_list):
            lines.append(f"![每秒码率 {material}]({svg_name})")
            lines.append("")
    for curve_index, (x_column, y_column, title, row_filter) in enumerate(GROUP_CURVES.get(group, [])):
        series_list = []
        for material in sorted({run_row["material"] for run_row in run_rows}):
            points = []
            for run_row in run_rows:
                if run_row["material"] == material and row_filter(run_row):
                    x_value = to_float(run_row.get(x_column))
                    if x_column.endswith("Bps") and x_value is not None:
                        x_value /= 1e6
                    points.append((x_value, to_float(run_row.get(y_column))))
            if points:
                series_list.append((material, points))
        svg_name = f"curve_{curve_index}_{x_column}_{y_column}.svg"
        x_label = x_column + ("（Mbps）" if x_column.endswith("Bps") else "")
        if write_svg_line_chart(result_dir / svg_name, title, x_label, y_column, series_list):
            lines.append(f"![{title}]({svg_name})")
            lines.append("")
        lines.append(f"{title}：")
        lines.append("")
        for series_name, points in series_list:
            valid_points = sorted(point for point in points if point[0] is not None)
            point_text = "，".join(f"{x:g} → {format_number(y)}" for x, y in valid_points)
            lines.append(f"- {series_name}：{point_text}")
        lines.append("")


def write_per_second_csv(result_dir, run_rows):
    with (result_dir / "per_second_bitrate.csv").open("w", newline="") as csv_file:
        writer = csv.writer(csv_file)
        writer.writerow(["runName", "secondIndex", "bps"])
        for run_row in run_rows:
            for second_index, bps in enumerate(run_row["perSecondBps"]):
                writer.writerow([run_row["runName"], second_index, bps])


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    group = sys.argv[1]
    results_root = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parent.parent / "results"
    result_dir = results_root / group
    run_rows = build_run_rows(result_dir)
    if not run_rows:
        print(f"{result_dir}/summary.csv 不存在或是空的")
        return 1

    lines = [f"# {group} 结果汇总", "", f"来源：`{result_dir}`，{len(run_rows)} 次编码。", ""]
    write_main_table(lines, run_rows)
    if group == "m5":
        write_encoder_comparison_table(lines, run_rows)
    if any(row.get("smartGop") == "1" for row in run_rows):
        write_smart_gop_table(lines, run_rows)
    if any(row.get("seekDecodeFrameCount") for row in run_rows):
        write_seek_table(lines, run_rows)
    write_storage_table(lines, run_rows)
    write_charts(lines, group, result_dir, run_rows)
    write_per_second_csv(result_dir, run_rows)
    report_path = result_dir / "report.md"
    report_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines))
    print(f"\n写好 {report_path}")
    return 0


def write_encoder_comparison_table(lines, run_rows):
    lines.append("")
    lines.append("## MPP 硬编 vs x264 软编（CPU 占用：CPU 秒 ÷ 墙钟秒，8 核满载 = 800%）")
    lines.append("")
    baseline_by_material = {row["material"]: row for row in run_rows if row["encoder"] == "none"}
    lines.append("| 素材 | 目标 Mbps | 编码器 | 实际 Mbps | PSNR 平均 dB | SSIM | CPU 占用 | 减去只读基线 | 处理速度 fps "
                 "| 能否 30fps 实时 |")
    lines.append("|---|---|---|---|---|---|---|---|---|---|")
    encoder_rows = sorted((row for row in run_rows if row["encoder"] != "none"),
                          key=lambda row: (row["material"], int(row["targetBps"]), row["encoder"], row["preset"]))
    for run_row in encoder_rows:
        wall_seconds = to_float(run_row["wallSec"], 0)
        processing_fps = int(run_row["frameCount"]) / wall_seconds if wall_seconds else None
        baseline_row = baseline_by_material.get(run_row["material"])
        cpu_percent = to_float(run_row["cpuPercent"])
        net_text = "-"
        if baseline_row is not None and cpu_percent is not None:
            net_text = f"{cpu_percent - to_float(baseline_row['cpuPercent'], 0):.0f}%"
        encoder_text = run_row["encoder"] + ("" if run_row["preset"] == "-" else f" {run_row['preset']}")
        realtime_text = "-" if processing_fps is None else ("能" if processing_fps >= int(run_row["fps"]) else "不能")
        lines.append(f"| {run_row['material']} | {int(run_row['targetBps']) / 1e6:g} | {encoder_text} "
                     f"| {to_float(run_row['actualBps']) / 1e6:.2f} | {format_number(to_float(run_row.get('psnrAverage')))} "
                     f"| {format_number(to_float(run_row.get('ssimAll')), 4)} | {cpu_percent:.0f}% | {net_text} "
                     f"| {format_number(processing_fps, 1)} | {realtime_text} |")
    for material, baseline_row in sorted(baseline_by_material.items()):
        lines.append("")
        lines.append(f"只读不编（{material}）：{baseline_row['frameCount']} 帧，{baseline_row['wallSec']} 秒，"
                     f"CPU {baseline_row['cpuPercent']}%")


def write_smart_gop_table(lines, run_rows):
    lines.append("")
    lines.append("## smart GOP 对比（同码控、同素材：smart 比 normal）")
    lines.append("")
    lines.append("| 素材 | 码控 | normal 实际 Mbps | smart 实际 Mbps | 码率变化 | normal PSNR | smart PSNR | PSNR 差 dB "
                 "| smart 的 I 帧数 | smart 的虚拟 I 帧数 |")
    lines.append("|---|---|---|---|---|---|---|---|---|---|")
    for smart_row in run_rows:
        if smart_row.get("smartGop") != "1":
            continue
        normal_rows = [row for row in run_rows if row.get("smartGop") != "1" and row["material"] == smart_row["material"]
                       and row["rcMode"] == smart_row["rcMode"]]
        if not normal_rows:
            continue
        normal_row = normal_rows[0]
        normal_bps, smart_bps = to_float(normal_row["actualBps"]), to_float(smart_row["actualBps"])
        normal_psnr, smart_psnr = to_float(normal_row.get("psnrAverage")), to_float(smart_row.get("psnrAverage"))
        psnr_difference = smart_psnr - normal_psnr if normal_psnr is not None and smart_psnr is not None else None
        lines.append(f"| {smart_row['material']} | {smart_row['rcMode']} | {normal_bps / 1e6:.2f} | {smart_bps / 1e6:.2f} "
                     f"| {(smart_bps - normal_bps) / normal_bps * 100:+.1f}% | {format_number(normal_psnr)} "
                     f"| {format_number(smart_psnr)} | {format_number(psnr_difference)} | {smart_row['keyFrameCount']} "
                     f"| {smart_row['longTermRefFrameCount']} |")


def write_seek_table(lines, run_rows):
    lines.append("")
    lines.append("## seek")
    lines.append("")
    lines.append("| 名字 | GOP | 目标帧 | 要从哪个 I 帧开始解 | 要解几帧 | Mac 上 seek 耗时 ms（多次平均） |")
    lines.append("|---|---|---|---|---|---|")
    for run_row in run_rows:
        if run_row.get("seekDecodeFrameCount"):
            lines.append(f"| {run_row['runName']} | {run_row['gop']} | {run_row['seekTargetFrameIndex']} "
                         f"| {run_row['seekKeyFrameIndex']} | {run_row['seekDecodeFrameCount']} "
                         f"| {run_row['seekAverageMs']} |")


if __name__ == "__main__":
    sys.exit(main())
