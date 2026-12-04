// 来源：3_one_year_work/N10_work/n10_ai_event/claude_reference/第18周_N10_M3_YOLOv8和NPU多核/src/tests/check.h
#pragma once

#include <cstdio>

// Mac 单测的检查宏（不引入 gtest）：失败时打印文件、行号和表达式，最后 main 按失败数返回
extern int g_failedCheckCount;
extern int g_passedCheckCount;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (condition) {                                                                                               \
            g_passedCheckCount++;                                                                                      \
        } else {                                                                                                       \
            g_failedCheckCount++;                                                                                      \
            printf("  [FAIL] %s:%d  %s\n", __FILE__, __LINE__, #condition);                                            \
        }                                                                                                              \
    } while (0)

