//
// Created by DEV on 2026/12/6.
//

/*
 * M2～M5 共用的几个小函数：开 4 路通道、叫停所有通道、检查并打印每一路的结果
 */
#pragma once
#include "pipeline/decode_channel.h"
#include "pipeline/mosaic_compose_stage.h"
#include <memory>
#include <vector>

/**
 * @brief 按 kChannelInputs 建好 4 路通道，并打开每一路的码流文件和解码器
 * @param[out] channelPtrs  建好的通道追加到这里（调用前应该是空的）
 * @return true = 4 路都打开了；false = 某一路打开失败（已打印原因），已经建好的通道留在 channelPtrs 里，随它析构
 * @note 只打开，不起线程；M5 有自己的版本（openChannelsWithTimestamps），多设置了帧率和停顿
 */
bool openAllChannels(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs);

/**
 * @brief 叫停所有通道：每一路的帧队列都 abort，让还在 push 里等的解码线程尽快退出
 * @param[in,out] channelPtrs  所有通道
 * @return 无
 * @note 拼图或编码出错时调用。不叫停的话，解码线程会卡在 push（队列满、没人取），join 就永远等下去
 */
void abortAllChannels(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs);

/**
 * @brief 检查每一路的结果是否正常，并逐路打印（M2～M4）
 * @param[in] channelPtrs   所有通道（解码线程已经 join）
 * @param[in] composeStage  拼图段，读每一路贴了几帧
 * @param[in] tag           日志标签，例如 "M2"
 * @return true = 每一路都正常解完、没有错误帧、贴进大图的帧数 = 解出的帧数；false = 有一路不正常
 * @note M5 有丢弃，"贴进的帧数 = 解出的帧数"不成立，所以 M5 自己打印，不用这个函数
 */
bool checkAndPrintChannelResults(const std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs,
    const MosaicComposeStage& composeStage, const char* tag);
