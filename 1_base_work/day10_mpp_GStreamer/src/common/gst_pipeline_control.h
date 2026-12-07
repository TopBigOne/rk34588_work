#pragma once

#include <gst/gst.h>

/**
 * @brief 把 pipeline 切到目标状态（NULL / READY / PAUSED / PLAYING）
 * @param[in] pipeline     要切换的 pipeline，不能为空
 * @param[in] targetState  目标状态，常用 GST_STATE_PLAYING（开始跑）和 GST_STATE_NULL（停下并释放资源）
 * @return true = 切换成功或正在异步切换；false = 切换失败（日志里会打印原因）
 * @note 切到 PLAYING 通常返回 GST_STATE_CHANGE_ASYNC：要等数据流到 sink 才算真正切完，
 *       这不是错误，真正的出错信息会以 ERROR 消息的形式出现在 bus 上
 */
bool changePipelineState(GstElement* pipeline, GstState targetState);

/**
 * @brief 阻塞读取 pipeline 的 bus，直到收到 EOS（流结束）或 ERROR（出错）
 * @param[in] pipeline 正在运行的 pipeline，不能为空
 * @return true = 收到 EOS，数据全部处理完；false = 收到 ERROR（错误内容已打印）
 * @note 过程中顺带打印 pipeline 自己的状态变化（NULL→READY→PAUSED→PLAYING），帮助理解状态机。
 *       调用前要先 changePipelineState(pipeline, GST_STATE_PLAYING)
 */
bool waitForEndOfStreamOrError(GstElement* pipeline);
