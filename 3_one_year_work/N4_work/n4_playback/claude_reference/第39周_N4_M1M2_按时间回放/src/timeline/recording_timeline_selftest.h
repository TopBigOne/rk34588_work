#pragma once

// 用假的段列表测 RecordingTimeline 的边界。返回失败的条数（0 = 全部通过）。
// 板子上 `n4_playback m1 selftest` 和 Mac 上 n4_mac_tests 都调它
int runRecordingTimelineSelftest();
