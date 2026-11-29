#pragma once

#include "app/experiment_args.h"

// M5：读 NV12 文件 → X264Encoder（libavcodec + libx264）→ .h264 + 每包 CSV + 汇总一行。返回 0 = 成功，1 = 失败
int runX264Encode(const ExperimentConfig &config);

// M5 的 CPU 基线：只读文件 + 按 stride 拷一遍（和两种编码器读、拷输入的工作量差不多），不编码。返回 0 / 1
int runReadOnlyBaseline(const ExperimentConfig &config);
