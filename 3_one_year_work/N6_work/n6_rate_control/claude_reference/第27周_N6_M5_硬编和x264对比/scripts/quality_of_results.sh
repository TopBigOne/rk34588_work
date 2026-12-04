#!/bin/sh
# 对一个结果目录里的每次编码，和原始 NV12 比 PSNR、SSIM，写 quality.csv
# 板子上（busybox sh）和 Mac 上都能跑，只要 PATH 里有带 psnr、ssim 滤镜的 ffmpeg
# 用法：sh quality_of_results.sh <结果目录（有 summary.csv）> <原始 NV12 所在目录>
# 环境变量：FFMPEG（默认 ffmpeg）、WIDTH（默认 1920）、HEIGHT（默认 1080）
set -u

RESULT_DIR=${1:?缺少结果目录}
RAW_DIR=${2:?缺少原始 NV12 目录}
FFMPEG=${FFMPEG:-ffmpeg}
WIDTH=${WIDTH:-1920}
HEIGHT=${HEIGHT:-1080}
SUMMARY_PATH=$RESULT_DIR/summary.csv
QUALITY_PATH=$RESULT_DIR/quality.csv

if [ ! -f "$SUMMARY_PATH" ]; then
    echo "没有 $SUMMARY_PATH" >&2
    exit 1
fi

echo "runName,psnrY,psnrU,psnrV,psnrAverage,ssimY,ssimAll" > "$QUALITY_PATH"
# summary.csv 前 11 列：runName,encoder,input,codec,rcMode,targetBps,gop,fixedQp,loopCount,fps,frameCount
tail -n +2 "$SUMMARY_PATH" | while IFS=, read -r runName encoderName inputName codecName rcModeName targetBps \
    gopFrameCount fixedQp loopCount fps frameCount restColumns; do
    if [ "$encoderName" = none ]; then
        continue # readonly 基线，没有码流
    fi
    streamPath=$RESULT_DIR/$runName.h264
    streamFormat=h264
    if [ "$codecName" = h265 ]; then
        streamFormat=hevc
    fi
    # 原始素材循环 loopCount 遍才和编码结果的帧数对得上：-stream_loop 是“再多读几遍”，所以减 1
    # 第 0 路是编码结果（main），第 1 路是原始（reference）；-frames:v 按编码帧数截断
    # setpts=N/(fps*TB)：两路都按“第几帧”重新编时间戳。裸 .h264 没有时间戳，demuxer 猜的时间戳可能和原始对不上，
    # psnr 滤镜是按时间戳配对的，配错了 PSNR 会很低而且不随码率变（2026-11-29 Mac 上用 VideoToolbox 码流试出来的）
    # -nostdin：在 while read 循环里，ffmpeg 不能读 stdin，否则会吃掉 summary.csv 剩下的行
    logText=$("$FFMPEG" -nostdin -hide_banner -nostats \
        -f "$streamFormat" -framerate "$fps" -i "$streamPath" \
        -f rawvideo -pix_fmt nv12 -s "${WIDTH}x${HEIGHT}" -framerate "$fps" -stream_loop $((loopCount - 1)) \
        -i "$RAW_DIR/$inputName" \
        -lavfi "[0:v]setpts=N/($fps*TB),split[main1][main2];[1:v]setpts=N/($fps*TB),split[ref1][ref2];[main1][ref1]psnr;[main2][ref2]ssim" \
        -frames:v "$frameCount" -f null - 2>&1)
    psnrColumns=$(echo "$logText" | sed -n 's/.*PSNR y:\([0-9.inf]*\) u:\([0-9.inf]*\) v:\([0-9.inf]*\) average:\([0-9.inf]*\).*/\1,\2,\3,\4/p' | tail -n 1)
    ssimColumns=$(echo "$logText" | sed -n 's/.*SSIM Y:\([0-9.]*\) .* All:\([0-9.]*\) .*/\1,\2/p' | tail -n 1)
    if [ -z "$psnrColumns" ] || [ -z "$ssimColumns" ]; then
        echo "算不出 $runName 的 PSNR / SSIM，ffmpeg 输出最后几行：" >&2
        echo "$logText" | tail -n 5 >&2
        psnrColumns=",,,"
        ssimColumns=","
    fi
    echo "$runName,$psnrColumns,$ssimColumns" >> "$QUALITY_PATH"
    echo "${runName}：PSNR(y,u,v,平均) $psnrColumns  SSIM(Y,All) $ssimColumns"
done
echo "写好 $QUALITY_PATH"
