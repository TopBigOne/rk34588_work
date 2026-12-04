#pragma once

#include "app/experiment_args.h"

// M1～M4：读 NV12 文件 → MppEncoder → .h264 + 每帧 CSV + 汇总一行。返回 0 = 成功，1 = 失败
int runMppEncode(const ExperimentConfig &config);
