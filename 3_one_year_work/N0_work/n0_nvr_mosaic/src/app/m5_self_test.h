//
// Created by DEV on 2026/12/8.
//

#pragma once

/**
 * @brief M5 自测：不用码流文件，单独检查 MasterClock 和 FrameQueue::tryPopIfDue 的行为
 * @return 0 = 全部通过；1 = 有没通过的（每条结果都已打印）
 * @note 2026-12-09 上板 12 条全过。先跑它确认两个基础件没问题，再跑 m5
 */
int runM5SelfTest();
