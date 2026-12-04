// 浏览器时钟和板子时钟的差，以及延迟统计。flv_player.html、hls_player.html 共用。
//
// 延迟 = 现在（换算成板子时钟）- 正在显示的这一帧从码流来源出来时的板子时间
// 不包括摄像头曝光和编码（码流来源是文件），所以比真实"镜头到屏幕"少几十毫秒（推断）

// 问 5 次 /api/time，取往返最短的那次：offset = 板子时间 - (发请求时刻 + 收到时刻) / 2
async function measureBoardClockOffsetMs() {
  let bestRoundTripMs = Infinity;
  let bestOffsetMs = 0;
  for (let attemptIndex = 0; attemptIndex < 5; ++attemptIndex) {
    const requestTimeMs = Date.now();
    const response = await fetch('/api/time', { cache: 'no-store' });
    const { boardTimeMs } = await response.json();
    const responseTimeMs = Date.now();
    const roundTripMs = responseTimeMs - requestTimeMs;
    if (roundTripMs < bestRoundTripMs) {
      bestRoundTripMs = roundTripMs;
      bestOffsetMs = boardTimeMs - (requestTimeMs + responseTimeMs) / 2;
    }
  }
  return { offsetMs: bestOffsetMs, roundTripMs: bestRoundTripMs };
}

// 最近 N 次延迟的统计
class LatencyStats {
  constructor(maxSampleCount) {
    this.maxSampleCount = maxSampleCount;
    this.samplesMs = [];
  }
  add(latencyMs) {
    this.samplesMs.push(latencyMs);
    if (this.samplesMs.length > this.maxSampleCount) this.samplesMs.shift();
  }
  describe() {
    if (this.samplesMs.length === 0) return '还没有数据';
    const sorted = [...this.samplesMs].sort((a, b) => a - b);
    const averageMs = sorted.reduce((sum, value) => sum + value, 0) / sorted.length;
    return `最近 ${sorted.length} 次：平均 ${averageMs.toFixed(0)} ms，最小 ${sorted[0].toFixed(0)}，最大 ${sorted[sorted.length - 1].toFixed(0)}`;
  }
}
