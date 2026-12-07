#pragma once

// 4 个 GStreamer 示例的入口函数，由 src/main.cpp 按子命令名调用。
// 参数约定和普通 main 一样：argv[0] 是示例名（"gst01" 这样的），argv[1] 起是这个示例自己的参数。
// 调用前 main 已经 gst_init，示例里不用再初始化。

/**
 * @brief 示例 1：用 gst_parse_launch 建一条 MPP 硬解 pipeline 并跑完
 * @param[in] argc 参数个数（含 argv[0]）
 * @param[in] argv argv[0] 是示例名，argv[1] 可选，mp4 路径
 * @return 0 = 解码完成；1 = 建 pipeline 失败或运行出错
 * @note 学：gst_parse_launch、pipeline 状态切换、bus 等 EOS / ERROR。实现在 gst01_parse_launch_decode.cpp
 */
int runGst01ParseLaunchDecode(int argc, char* argv[]);

/**
 * @brief 示例 2：手动搭一条 MPP 硬解 pipeline，打印动态 pad 和每帧 buffer 的信息
 * @param[in] argc 参数个数（含 argv[0]）
 * @param[in] argv argv[0] 是示例名，argv[1] 可选，mp4 路径
 * @return 0 = 解码完成；1 = 创建元素失败或运行出错
 * @note 学：gst_element_factory_make、g_object_set、gst_element_link、pad-added 动态 pad、pad probe。
 *       实现在 gst02_build_pipeline_by_hand.cpp
 */
int runGst02BuildPipelineByHand(int argc, char* argv[]);

/**
 * @brief 示例 3：MPP 硬解 mp4，用 appsink 取出前若干帧写成 NV12 文件
 * @param[in] argc 参数个数（含 argv[0]）
 * @param[in] argv argv[0] 是示例名，argv[1] mp4 路径、argv[2] 最多保存几帧、argv[3] 输出路径，都可选
 * @return 0 = 至少保存了 1 帧；1 = 失败
 * @note 学：appsink、GstSample、GstVideoFrame 读 stride。实现在 gst03_appsink_save_nv12.cpp
 */
int runGst03AppsinkSaveNv12(int argc, char* argv[]);

/**
 * @brief 示例 4：用 appsrc 推 NV12 帧给 mpph264enc，编码成 H.264 文件
 * @param[in] argc 参数个数（含 argv[0]）
 * @param[in] argv argv[0] 是示例名，argv[1] 帧数、argv[2] 输出路径，都可选
 * @return 0 = 编码完成；1 = 失败
 * @note 学：appsrc、设 caps、打时间戳、push_buffer 的所有权、发 EOS。实现在 gst04_appsrc_encode_h264.cpp
 */
int runGst04AppsrcEncodeH264(int argc, char* argv[]);
