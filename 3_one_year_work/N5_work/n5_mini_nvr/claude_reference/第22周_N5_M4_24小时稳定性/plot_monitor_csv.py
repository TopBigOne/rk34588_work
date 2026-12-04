#!/usr/bin/env python3
"""M4 分析：monitor CSV → 3 条曲线（SVG，不用 matplotlib）；录像索引里的空档和 chaos 日志对照。
用法：python3 plot_monitor_csv.py <结果目录>   （目录里有 monitor.csv、chaos.csv、record_index.db，run_long_test.sh collect 拉回来的）
"""
import csv
import os
import sqlite3
import sys

def readCsvRows(path):
    with open(path) as csvFile:
        return list(csv.DictReader(csvFile))

def writeSvgChart(path, title, times, values, unit):
    width, height, margin = 900, 260, 60
    if len(values) < 2:
        return
    minTime, maxTime = times[0], times[-1]
    minValue, maxValue = min(values), max(values)
    if maxValue == minValue:
        maxValue = minValue + 1
    def toX(timeValue):
        return margin + (timeValue - minTime) / max(maxTime - minTime, 1) * (width - 2 * margin)
    def toY(value):
        return height - margin + (minValue - value) / (maxValue - minValue) * (height - 2 * margin)
    points = " ".join(f"{toX(t):.1f},{toY(v):.1f}" for t, v in zip(times, values))
    hours = (maxTime - minTime) / 3600
    svg = f"""<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}" font-family="sans-serif" font-size="12">
<rect width="100%" height="100%" fill="white"/>
<text x="{margin}" y="20" font-size="14">{title}</text>
<line x1="{margin}" y1="{height - margin}" x2="{width - margin}" y2="{height - margin}" stroke="#888"/>
<line x1="{margin}" y1="{margin}" x2="{margin}" y2="{height - margin}" stroke="#888"/>
<text x="{margin - 5}" y="{toY(maxValue) + 4}" text-anchor="end">{maxValue:g}</text>
<text x="{margin - 5}" y="{toY(minValue) + 4}" text-anchor="end">{minValue:g}</text>
<text x="{margin}" y="{height - margin + 18}">0 h</text>
<text x="{width - margin}" y="{height - margin + 18}" text-anchor="end">{hours:.2f} h</text>
<text x="{width - margin}" y="20" text-anchor="end">{unit}</text>
<polyline points="{points}" fill="none" stroke="#1f6feb" stroke-width="1.5"/>
</svg>"""
    with open(path, "w") as svgFile:
        svgFile.write(svg)

def main():
    resultDir = sys.argv[1]
    rows = readCsvRows(os.path.join(resultDir, "monitor.csv"))
    if len(rows) < 2:
        print("monitor.csv 不到 2 行")
        return 1
    times = [int(row["time_s"]) for row in rows]
    rssMb = [int(row["vmrss_kb"]) / 1024 for row in rows]
    threads = [int(row["threads"]) for row in rows]
    fds = [int(row["fds"]) for row in rows]
    writeSvgChart(os.path.join(resultDir, "rss.svg"), "VmRSS", times, rssMb, "MB")
    writeSvgChart(os.path.join(resultDir, "threads.svg"), "线程数", times, threads, "个")
    writeSvgChart(os.path.join(resultDir, "fds.svg"), "fd 数", times, fds, "个")

    # RSS：跳过前 1 小时（短测试跳过前 10%）当作预热，比较剩下部分的首尾
    durationSeconds = times[-1] - times[0]
    warmupSeconds = 3600 if durationSeconds > 2 * 3600 else durationSeconds * 0.1
    steadyRss = [rss for t, rss in zip(times, rssMb) if t - times[0] >= warmupSeconds]
    growthPercent = (steadyRss[-1] - steadyRss[0]) / steadyRss[0] * 100 if len(steadyRss) >= 2 else 0
    print(f"时长 {durationSeconds / 3600:.2f} 小时，{len(rows)} 个采样点")
    print(f"RSS：预热后 {steadyRss[0]:.1f} → {steadyRss[-1]:.1f} MB，增长 {growthPercent:+.2f}%（验收 < 5%），"
          f"最大 {max(rssMb):.1f} MB")
    print(f"线程数：{min(threads)}～{max(threads)}；fd 数：{min(fds)}～{max(fds)}")
    cpuValues = [float(row["cpu_percent"]) for row in rows]
    print(f"CPU：平均 {sum(cpuValues) / len(cpuValues):.1f}%，最大 {max(cpuValues):.1f}%")

    # 录像空档：同一路相邻两段，前一段结束到后一段开始超过 100 ms
    chaosEvents = []
    chaosPath = os.path.join(resultDir, "chaos.csv")
    if os.path.exists(chaosPath):
        chaosEvents = [(int(r["channel"]), int(r["stop_board_ms"]), int(r["start_board_ms"])) for r in readCsvRows(chaosPath)]
    database = sqlite3.connect(os.path.join(resultDir, "record_index.db"))
    gaps = database.execute("""
        SELECT a.channel_index, a.end_time_ms, b.start_time_ms, b.start_time_ms - a.end_time_ms AS gap_ms
        FROM recordings a JOIN recordings b ON a.channel_index = b.channel_index
         AND b.start_time_ms = (SELECT min(start_time_ms) FROM recordings
                                WHERE channel_index = a.channel_index AND start_time_ms > a.start_time_ms)
        WHERE a.end_time_ms IS NOT NULL AND b.start_time_ms - a.end_time_ms > 100
        ORDER BY a.end_time_ms""").fetchall()
    segmentCounts = database.execute("SELECT channel_index, count(*) FROM recordings GROUP BY channel_index").fetchall()
    print("每路还留着的段数：" + "，".join(f"ch{channel} {count}" for channel, count in segmentCounts) +
          "（循环覆盖会删最早的段，空档只统计留着的部分）")
    unexplainedCount = 0
    for channel, gapStartMs, gapEndMs, gapMs in gaps:
        # 空档能对上一次断线：断开前 10 秒到恢复后 30 秒之内（重连 + 等下一个 IDR）
        matchedEvent = next((event for event in chaosEvents if event[0] == channel
                             and event[1] - 10000 <= gapStartMs <= event[2] + 30000), None)
        unexplainedCount += 0 if matchedEvent else 1
        print(f"  空档 ch{channel} {gapMs / 1000:.1f} 秒：{'对得上断线（断 ' + str((matchedEvent[2] - matchedEvent[1]) // 1000) + ' 秒）' if matchedEvent else '对不上任何断线！'}")
    print(f"空档 {len(gaps)} 个，断线 {len(chaosEvents)} 次，对不上的空档 {unexplainedCount} 个")
    return 0

if __name__ == "__main__":
    sys.exit(main())
