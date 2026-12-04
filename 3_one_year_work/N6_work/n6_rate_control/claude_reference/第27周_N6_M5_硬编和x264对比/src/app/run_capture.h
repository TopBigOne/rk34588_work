#pragma once

#include "app/experiment_args.h"

// M0：录一段原始 NV12。返回 0 = 成功，1 = 失败（main 直接拿去当退出码）
int runCapture(const ExperimentConfig &config);
