//
// day6_malloc_mpp_buffer_type：在 day8_qt_player 的基础上，让 MPP 解码器输出图像的内存可以在 4 种配置之间切换
// （纯内部 / 半内部 / 纯外部 dma-heap / 纯外部 DRM dumb），界面上实时显示内存统计，对比 4 种配置的区别
//
// 用法：
//   day6_malloc_mpp_buffer_type [文件.mp4] [--no-audio] [--buffer-mode=配置]
//       播放器（不写文件 = 播 kDefaultMediaPath；--no-audio = 只播画面；配置默认 half-internal）
//   day6_malloc_mpp_buffer_type m1 <文件.mp4> <输出.nv12> [帧数] [配置]
//       只解视频，存成 NV12 文件。4 种配置分别跑一次，md5 应该完全一样（内存从哪来不影响解码结果）
//   day6_malloc_mpp_buffer_type m3 <文件.mp4> [输出.pcm]
//       只播声音（和内存配置无关，从 day8 原样带过来）
//
// 配置的名字：pure-internal / half-internal / ext-dma-heap / ext-drm-dumb
//
// 环境变量：
//   PLAYER_ALSA_DEVICE=plughw:1,0      指定声卡（默认 "default"）
//   PLAYER_SCREENSHOT_PATH=/tmp/a.png  调试用：播放器启动 3 秒后把窗口截图存到这里
//
#include <QApplication>
#include <QTimer>
#include <cstdio>  // printf
#include <cstdlib> // atoi、getenv
#include <cstring> // strcmp、strncmp

#include "app/m1_decode_video_to_nv12.h"
#include "app/m3_play_audio_only.h"
#include "ui/player_window.h"
#include "video/frame_buffer_mode/frame_buffer_mode.h"

// 不带文件参数启动时播的视频。视频源用户还没定（2026-12-10），先沿用 day8 的默认片源；
// 放在 /userdata：数据分区，板子重启不会清空（/tmp 会）
static const char *const kDefaultMediaPath = "/userdata/day8_media/yequ_640x480.mp4";
static const char *const kBufferModeOptionPrefix = "--buffer-mode="; // 播放器参数：选内存配置

/**
 * @brief 打印用法
 * @return 无
 * @note 参数不对时调用
 */
static void printUsage() {
    printf("用法：\n"
           "  day6_malloc_mpp_buffer_type [文件.mp4] [--no-audio] [--buffer-mode=配置]\n"
           "  day6_malloc_mpp_buffer_type m1 <文件.mp4> <输出.nv12> [帧数] [配置]\n"
           "  day6_malloc_mpp_buffer_type m3 <文件.mp4> [输出.pcm]\n"
           "配置：pure-internal | half-internal | ext-dma-heap | ext-drm-dumb\n");
}

/**
 * @brief 程序入口：m1 / m3 走命令行验证，其他情况打开播放器窗口
 * @param[in] argc  参数个数（包括程序名）
 * @param[in] argv  参数
 * @return 0 = 正常退出；1 = 参数不对或运行失败
 * @note m1、m3 不创建 QApplication（不需要窗口，也不用连 weston）。
 *       播放器模式下 QApplication 会先吃掉 Qt 自己认识的参数（例如 -platform wayland），所以在它之后再读 argv
 */
int main(int argc, char **argv) {
    if (argc >= 2 && strcmp(argv[1], "m1") == 0) {
        if (argc < 4) {
            printUsage();
            return 1;
        }
        const int maxFrameCount = argc >= 5 ? atoi(argv[4]) : 0; // atoi：字符串转 int
        FrameBufferModeKind bufferModeKind = FrameBufferModeKind::HalfInternal;
        if (argc >= 6 && !parseFrameBufferModeName(argv[5], bufferModeKind)) {
            printUsage();
            return 1;
        }
        return runM1DecodeVideoToNv12(argv[2], argv[3], maxFrameCount, bufferModeKind);
    }
    if (argc >= 2 && strcmp(argv[1], "m3") == 0) {
        if (argc < 3) {
            printUsage();
            return 1;
        }
        return runM3PlayAudioOnly(argv[2], argc >= 4 ? argv[3] : nullptr);
    }

    // 播放器：QApplication 负责连上显示服务（weston），每个 Widgets 程序有且只有一个
    QApplication app(argc, argv);
    // setApplicationName：程序的名字，Qt 用它当窗口标题的默认值（Wayland 下 weston 也用它认窗口）
    QApplication::setApplicationName(QStringLiteral("BufferModePlayer"));

    // 读参数：以 -- 开头的是选项，其他的是文件路径
    const char *mediaPath = kDefaultMediaPath;
    bool shouldPlayAudio = true;
    FrameBufferModeKind bufferModeKind = FrameBufferModeKind::HalfInternal;
    const size_t bufferModePrefixLength = strlen(kBufferModeOptionPrefix);
    for (int argIndex = 1; argIndex < argc; argIndex++) {
        const char *argument = argv[argIndex];
        if (strcmp(argument, "--no-audio") == 0) {
            shouldPlayAudio = false;
        } else if (strncmp(argument, kBufferModeOptionPrefix, bufferModePrefixLength) == 0) {
            // strncmp(a, b, n)：只比较前 n 个字符；"=" 后面的部分就是配置名
            if (!parseFrameBufferModeName(argument + bufferModePrefixLength, bufferModeKind)) {
                printUsage();
                return 1;
            }
        } else {
            mediaPath = argument;
        }
    }

    PlayerWindow playerWindow;
    playerWindow.setWindowTitle(QStringLiteral("BufferModePlayer"));
    // showFullScreen：铺满整个屏幕，盖住 weston 的任务栏；退出用界面上的「退出」按钮
    playerWindow.showFullScreen();
    // QString::fromLocal8Bit：命令行参数是本地编码（UTF-8）的字节串，转成 QString
    playerWindow.openFile(QString::fromLocal8Bit(mediaPath), shouldPlayAudio, bufferModeKind);

    // 调试用：设了环境变量 PLAYER_SCREENSHOT_PATH，就在 3 秒后把整个窗口存成图片。
    // 板子上的 weston 不是 --debug 启动的，系统截屏工具 weston-screenshooter 会报 unauthorized，
    // 所以让程序自己截。QWidget::grab()：让窗口把自己（连同所有子控件）画到一张 QPixmap 上，不经过 weston
    const char *screenshotPath = getenv("PLAYER_SCREENSHOT_PATH"); // getenv：读环境变量，没设时返回 nullptr
    if (screenshotPath) {
        const QString screenshotFilePath = QString::fromLocal8Bit(screenshotPath);
        // QTimer::singleShot(毫秒, 接收对象, 函数)：过一段时间在界面线程里调用一次函数
        QTimer::singleShot(3000, &playerWindow, [&playerWindow, screenshotFilePath]() {
            const bool isSaved = playerWindow.grab().save(screenshotFilePath); // save：按扩展名选格式（.png）
            printf("截图 %s：%s\n", isSaved ? "成功" : "失败", screenshotFilePath.toLocal8Bit().constData());
            fflush(stdout); // adb shell 的输出有缓冲，立刻刷出去
        });
    }

    // exec()：进入事件循环，quit() 被调用（点了退出）后返回
    const int exitCode = app.exec();
    // 先停播放（声音立刻停、声卡关掉）
    playerWindow.stopPlayback();
    return exitCode;
}
