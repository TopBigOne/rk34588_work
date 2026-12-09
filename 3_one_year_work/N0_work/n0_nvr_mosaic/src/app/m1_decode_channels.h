//
// Created by DEV on 2026/11/26.
//

#pragma once

/**
 * @brief M1：4 路码流各起一个线程同时解码，只解不用（解出的帧马上释放），验证 4 路硬解能同时跑
 * @return 0 = 4 路都解完、没有错误帧；1 = 有一路打开失败、出错或有错误帧（原因已经打印）
 * @note 输入是 kChannelInputs。每路打印正常帧、错误帧、读入字节、用时
 */
int runM1DecodeChannels();
