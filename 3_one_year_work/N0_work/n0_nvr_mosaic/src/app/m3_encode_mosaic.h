//
// Created by DEV on 2026/11/26.
//

#pragma once
/**
 *  1--->4路解码
 *  2--->RGA 拼2x2 大图
 *  3--->MPP 编码成H265，写进outputPath
 * @param outputPath
 * @param tag
 * @return
 */
int runMosaicEncodePipeline(const char* outputPath, const char* tag);

int runM3EncodeMosaic();
