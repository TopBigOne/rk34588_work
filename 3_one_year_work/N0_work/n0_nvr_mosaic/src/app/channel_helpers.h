//
// Created by DEV on 2026/12/6.
//
#pragma once
#include "pipeline/decode_channel.h"
#include "pipeline/mosaic_compose_stage.h"
#include <memory>
#include <vector>
/**
 * 建好，并打开每一路通道
 * @param channelPtrs
 * @return
 */
bool openAllChannel(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs);
/**
 * jiaoding
 * @param channelPtrs
 */
void abortAllChannel(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs);
bool printAllChannelResult(std::vector<std::unique_ptr<DecodeChannel>>& channelPtrs,
    const MosaicComposeStage &composeStage,const char *tag);
