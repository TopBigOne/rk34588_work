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
//   SYSTEMUI_APP_NAME=buffertest       从正点原子桌面 BufferTest 图标启动时由 board/start_buffertest.sh 设置：设了才请桌面藏起来
//
#include <QApplication>
#include <QTimer>
#include <cstdio>     // printf
#include <cstdlib>    // atoi、getenv
#include <cstring>    // strcmp、strncmp
#include <functional> // std::function
#include <memory>     // std::unique_ptr

#include "app/m1_decode_video_to_nv12.h"
#include "app/m3_play_audio_only.h"
#include "ui/player_window.h"
#include "ui/systemui_client.h"
#include "video/frame_buffer_mode/frame_buffer_mode.h"

// 匿名命名空间（namespace 后面不写名字）：里面的常量和函数只在本文件里能用，别的 .cpp 看不见。
// 作用和以前在前面加 static 一样
namespace {
    // 不带文件参数启动时播的视频。视频源用户还没定（2026-12-10），先沿用 day8 的默认片源；
    // 放在 /userdata：数据分区，板子重启不会清空（/tmp 会）
    const char *const kDefaultMediaPath = "/userdata/day8_media/yequ_640x480.mp4";
    const char *const kBufferModeOptionPrefix = "--buffer-mode="; // 播放器参数：选内存配置

    /**
     * @brief 打印用法
     * @return 无
     * @note 参数不对时调用
     */
    void printUsage() {
        printf("用法：\n"
               "  day6_malloc_mpp_buffer_type [文件.mp4] [--no-audio] [--buffer-mode=配置]\n"
               "  day6_malloc_mpp_buffer_type m1 <文件.mp4> <输出.nv12> [帧数] [配置]\n"
               "  day6_malloc_mpp_buffer_type m3 <文件.mp4> [输出.pcm]\n"
               "配置：pure-internal | half-internal | ext-dma-heap | ext-drm-dumb\n");
    }

    /**
     * @brief 读 m1 子命令剩下的参数，再调用 m1::runDecodeVideoToNv12
     * @param[in] argc  参数个数（包括程序名），调用前已确认 ≥ 4
     * @param[in] argv  argv[2] = mp4 路径，argv[3] = 输出 .nv12 路径，argv[4] = 帧数（可选），argv[5] = 配置名（可选）
     * @return 进程退出码：0 = 成功；1 = 配置名不认识或运行失败
     * @note 帧数不写 = 0 = 全部解完；配置不写 = half-internal
     */
    int runM1FromCommandLine(int argc, char **argv) {
        const int maxFrameCount = argc >= 5 ? atoi(argv[4]) : 0; // atoi：字符串转 int
        FrameBufferModeKind bufferModeKind = FrameBufferModeKind::HalfInternal;
        if (argc >= 6 && !parseFrameBufferModeName(argv[5], bufferModeKind)) {
            printUsage();
            return 1;
        }
        return m1::runDecodeVideoToNv12(argv[2], argv[3], maxFrameCount, bufferModeKind);
    }

    /**
     * @brief 读 m3 子命令剩下的参数，再调用 m3::runPlayAudioOnly
     * @param[in] argc  参数个数（包括程序名），调用前已确认 ≥ 3
     * @param[in] argv  argv[2] = mp4 路径，argv[3] = 输出 .pcm 路径（可选）
     * @return 进程退出码：0 = 成功；1 = 运行失败
     * @note 不写 .pcm 路径就只播不存
     */
    int runM3FromCommandLine(int argc, char **argv) {
        return m3::runPlayAudioOnly(argv[2], argc >= 4 ? argv[3] : nullptr);
    }

    // 一条命令行子命令（m1、m3……）：叫什么名字、至少要几个参数、由哪个函数去跑
    struct MilestoneCommand {
        const char *name; // argv[1] 写什么才算这条命令，例如 "m1"
        int minArgCount;  // argc 至少要多少（包括程序名），不够就打印用法
        // std::function<int(int, char **)>：一个“能被调用的东西”，签名是 收 argc、argv，返回退出码。
        // 这里装的是上面的普通函数；以后也可以装 lambda，表的用法不变
        std::function<int(int argc, char **argv)> runCommand;
    };

    // 所有子命令。加一个里程碑 = 写一个 runMxFromCommandLine，再在这里加一行
    const MilestoneCommand kMilestoneCommands[] = {
            {"m1", 4, runM1FromCommandLine}, // 函数名当值用：把这个函数装进 runCommand
            {"m3", 3, runM3FromCommandLine},
    };
} // namespace

/**
 * @brief 程序入口：argv[1] 是 m1 / m3 时走命令行验证，其他情况打开播放器窗口
 * @param[in] argc  参数个数（包括程序名）
 * @param[in] argv  参数
 * @return 0 = 正常退出；1 = 参数不对或运行失败
 * @note m1、m3 不创建 QApplication（不需要窗口，也不用连 weston）。
 *       播放器模式下 QApplication 会先吃掉 Qt 自己认识的参数（例如 -platform wayland），所以在它之后再读 argv
 */
int main(int argc, char **argv) {
    // 第 1 步 argv[1] 是不是某个子命令：查表，名字对上就交给表里登记的函数
    if (argc >= 2) {
        for (const MilestoneCommand &command : kMilestoneCommands) {
            if (strcmp(argv[1], command.name) != 0) {
                continue;
            }
            if (argc < command.minArgCount) {
                printUsage();
                return 1;
            }
            return command.runCommand(argc, argv); // 像调用普通函数一样调用 std::function
        }
    }

    // 第 2 步 不是子命令：打开播放器。
    // QApplication 负责连上显示服务（weston），每个 Widgets 程序有且只有一个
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

    // 从正点原子桌面图标启动时（启动脚本设了 SYSTEMUI_APP_NAME），请桌面 systemui 藏起来，不然它的全屏窗口
    // 会盖住播放器（见 ui/systemui_client.h）。用 run 脚本从 adb 启动时不设：systemui 不知道有这个程序，
    // 藏起来以后程序退出它也不会自己回来，屏幕就空了
    const char *systemUiAppName = getenv("SYSTEMUI_APP_NAME");
    std::unique_ptr<SystemUiClient> systemUiClientPtr; // 不从桌面启动时是空的
    if (systemUiAppName) {
        systemUiClientPtr = std::make_unique<SystemUiClient>(QString::fromLocal8Bit(systemUiAppName));
        systemUiClientPtr->requestHideDesktop();
    }

    // exec()：进入事件循环，quit() 被调用（点了退出）后返回
    const int exitCode = app.exec();
    // 先停播放（声音立刻停、声卡关掉），再请桌面显示回来（反过来的话，请桌面显示后还要转 300 ms 事件循环，
    // 这段时间声音一直在播，day8 2026-11-19 踩过）
    playerWindow.stopPlayback();
    if (systemUiClientPtr) {
        systemUiClientPtr->requestShowDesktopBeforeExit(); // 退出前请桌面重新显示
    }
    return exitCode;
}
