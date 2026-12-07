#pragma once

/**
 * @brief 推流主循环：摄像头 → 编码 → RTSP 推到 kMainUrl（以及 kSubUrl），直到 Ctrl+C
 * @return 0 = 收到 Ctrl+C / kill 后正常收尾；1 = 某一步失败（打不开摄像头、连不上服务器、中途发送失败等，已打印原因）
 * @note 摄像头被别的进程占着、流媒体服务器没起来时都会直接返回 1，不重试
 */
int runDualStreamPush();
