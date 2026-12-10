#pragma once

#include <cstddef> // size_t
#include <cstdint> // uint32_t
#include <memory>  // std::unique_ptr
#include <rockchip/rk_mpi.h>
#include <string>

#include "common/mpp_utils.h"

/**
 * @brief 4 种配置的“编号”：界面、命令行、跨线程传递时只传这个编号；真正干活的是 FrameBufferMode 的 4 个子类
 * @note 出处：《MPP 开发参考》3.3.2 节"图像内存分配以及交互模式"（Rockchip_Developer_Guide_MPP_CN.md 第 456 行）。
 *       文档里只有 3 种模式；第 3 种"纯外部分配"按外部分配器再分成两种：dma-heap 和 DRM dumb buffer，一共 4 种配置。
 *       编号 → 对象：createFrameBufferMode
 */
enum class FrameBufferModeKind {
    PureInternal,    // 子类 PureInternalFrameBufferMode
    HalfInternal,    // 子类 HalfInternalFrameBufferMode
    ExternalDmaHeap, // 子类 ExternalDmaHeapFrameBufferMode
    ExternalDrmDumb, // 子类 ExternalDrmDumbFrameBufferMode
};

/** 4 种配置都在这里，界面按这个顺序列出来 */
inline constexpr FrameBufferModeKind kAllFrameBufferModeKinds[] = {
        FrameBufferModeKind::PureInternal,
        FrameBufferModeKind::HalfInternal,
        FrameBufferModeKind::ExternalDmaHeap,
        FrameBufferModeKind::ExternalDrmDumb,
};

/**
 * @brief 解码器输出图像（NV12 帧）的内存怎么准备：抽象类（策略模式里的“策略”）
 *
 * 流程定在父类（模板方法，不是 virtual，子类改不了顺序）：
 *   setUpFrameBuffers   info change 时调用：清空旧组 → 放掉旧内存 → 建组 → 准备组里的内存 → 交给解码器
 *   releaseFrameBuffers 销毁时调用：放掉组 → 放掉我们自己分配的内存
 *
 * 4 种配置不一样的地方全是子类要实现的 virtual 函数（看这几个函数就能看出 4 种配置的差别）：
 *   createGroup                 建哪种组：不建 / 内部组（MPP 分配）/ 外部组（只登记）
 *   setUpGroupMemory            组里的内存怎么来：解码器自己分配 / 定上限让 MPP 分配 / 我们分配后 commit
 *   releaseSelfAllocatedMemory  放掉我们自己分配的内存：只有外部配置有
 *
 * @note 对象只在视频线程（解码器所在的线程）里用；界面要的数字由 MppVideoDecoder 复制进 FrameBufferStats 再给界面
 */
class FrameBufferMode {
public:
    /**
     * @brief 析构：放掉 buffer 组（MppBufferGroupPtr 自动 mpp_buffer_group_put）
     * @return 无
     * @note 外部配置要求“先放组、再 close fd”，那个顺序在 ExternalFrameBufferMode 的析构里保证；
     *       MppVideoDecoder 的析构也会在 mpp_destroy 之后显式调用 releaseFrameBuffers
     */
    virtual ~FrameBufferMode() = default;

    FrameBufferMode(const FrameBufferMode &) = delete;            // 不能复制：两个对象拿着同一个组，会 put 两次
    FrameBufferMode &operator=(const FrameBufferMode &) = delete; // 同上

    // ———————— 这种配置是什么（给界面和命令行） ————————

    /**
     * @brief 这个对象是哪种配置
     * @return 编号
     * @note 每个子类返回固定的值
     */
    virtual FrameBufferModeKind getKind() const = 0;

    /**
     * @brief 短名字，给界面按钮和日志用
     * @return 例如 "半内部分配"；字符串常量，不用释放，对象销毁后也能用
     * @note 无
     */
    virtual const char *getTitle() const = 0;

    /**
     * @brief 说明：组谁建、内存谁分配、优缺点，给弹窗用
     * @return 一两句话；字符串常量
     * @note 内容按《MPP 开发参考》3.3.2 节概括
     */
    virtual const char *getDescription() const = 0;

    /**
     * @brief 命令行上的名字
     * @return "pure-internal" / "half-internal" / "ext-dma-heap" / "ext-drm-dumb"；字符串常量
     * @note 和 parseFrameBufferModeName 互为反操作
     */
    virtual const char *getCommandLineName() const = 0;

    // ———————— 申请流程（父类定死） ————————

    /**
     * @brief info change 时准备输出图像的内存，并交给解码器
     * @param[in] decoderCtx       解码器实例（mpp_create 得到的）
     * @param[in] decoderApi       解码器函数表，要用其中的 control
     * @param[in] bufferSizeBytes  一帧 buffer 要多大：info change 帧上的 mpp_frame_get_buf_size
     * @return true = 成功；false = 失败（已打印原因）
     * @note 第 1 步 清空旧组；第 2 步 放掉自己上次分配的内存；第 3 步 第一次时建组；
     *       第 4 步 准备组里的内存；第 5 步 有组就 SET_EXT_BUF_GROUP 交给解码器。
     *       调用方接着要调 MPP_DEC_SET_INFO_CHANGE_READY，解码器才会继续解
     */
    bool setUpFrameBuffers(MppCtx decoderCtx, MppApi *decoderApi, size_t bufferSizeBytes);

    /**
     * @brief 放掉组，再放掉我们自己分配的内存
     * @return 无
     * @note 必须在 mpp_destroy 之后调用（解码器已经不再用任何 buffer）。可以重复调用
     */
    void releaseFrameBuffers();

    // ———————— 统计 ————————

    /**
     * @brief 交给解码器的 buffer 组
     * @return 组的句柄；纯内部配置没有组，是 nullptr
     * @note 句柄仍归本对象所有，调用方不要 put
     */
    MppBufferGroup getFrameGroup() const { return frameGroupPtr.get(); }

    /**
     * @brief 帧内存是谁分配的，给界面显示
     * @return 例如 "dma-heap /dev/dma_heap/system-uncached（我们分配、commit 进外部组）"
     * @note 外部配置在第一次 setUpFrameBuffers 之后才知道实际打开的是哪个设备
     */
    virtual std::string getAllocatorName() const = 0;

    /**
     * @brief 组里的块数上限
     * @return 半内部 = limit_config 定的上限；外部 = commit 进去的块数；纯内部 = 0（不知道，解码器自己定）
     * @note 无
     */
    virtual int getGroupLimitCount() const = 0;

    /**
     * @brief 我们自己（不经过 MPP）一共分配了多少字节
     * @return 字节数；不是外部配置时是 0
     * @note 只有 ExternalFrameBufferMode 重写
     */
    virtual size_t getExternalAllocatedBytes() const { return 0; }

protected:
    FrameBufferMode() = default; // protected：只能通过子类创建

    /**
     * @brief 【子类实现】建一个 buffer 组
     * @param[out] outputGroup  建好的组；不建组时写 nullptr
     * @return true = 成功（包括“不建组”）；false = 失败
     * @note 只在第一次 setUpFrameBuffers 时调用；分辨率再变时父类 clear 旧组接着用
     */
    virtual bool createGroup(MppBufferGroup &outputGroup) = 0;

    /**
     * @brief 【子类实现】准备组里的内存
     * @param[in] frameGroup       createGroup 建的组；纯内部是 nullptr
     * @param[in] bufferSizeBytes  一帧 buffer 要多大
     * @return true = 成功；false = 失败
     * @note 调用时组已经是空的（父类刚建好或刚 clear 过）
     */
    virtual bool setUpGroupMemory(MppBufferGroup frameGroup, size_t bufferSizeBytes) = 0;

    /**
     * @brief 【子类可选】放掉我们自己分配的内存
     * @return 无
     * @note 父类保证调用时组已经 clear 或 put（MPP 不再引用这批内存）。默认什么都不做：内部配置的内存归 MPP
     */
    virtual void releaseSelfAllocatedMemory() {}

    // 组里最多几块（半内部的上限 / 外部 commit 的块数）。解码器自己要留参考帧（H.264 最多 16 帧），
    // 我们手里同时最多拿 1～2 帧，24 块够用（day8 上板实测通过；mpi_dec_test 外部模式也是 24 块）
    static constexpr int kFrameBufferCount = 24;

private:
    MppBufferGroupPtr frameGroupPtr; // 交给解码器的 buffer 组；纯内部一直是空的
};

/**
 * @brief 按编号新建对应的子类对象（简单工厂）
 * @param[in] kind  哪种配置
 * @return 新对象；不会是 nullptr
 * @note 只 new 对象，不打开设备、不分配内存（那些在 setUpFrameBuffers 里做），所以只为了取名字也可以调
 */
std::unique_ptr<FrameBufferMode> createFrameBufferMode(FrameBufferModeKind kind);

/**
 * @brief 配置的短名字
 * @param[in] kind  哪种配置
 * @return 名字，字符串常量
 * @note 新建一个对象取 getTitle()
 */
const char *getFrameBufferModeTitle(FrameBufferModeKind kind);

/**
 * @brief 配置的说明
 * @param[in] kind  哪种配置
 * @return 说明，字符串常量
 * @note 新建一个对象取 getDescription()
 */
const char *getFrameBufferModeDescription(FrameBufferModeKind kind);

/**
 * @brief 把命令行上的名字转成编号
 * @param[in]  commandLineName  名字，见 FrameBufferMode::getCommandLineName
 * @param[out] outputKind       转换结果，只有返回 true 时有效
 * @return true = 认识这个名字；false = 不认识
 * @note 区分大小写
 */
bool parseFrameBufferModeName(const char *commandLineName, FrameBufferModeKind &outputKind);

/**
 * @brief 解码器帧内存的统计，界面每 200 ms 取一次显示出来，用来对比 4 种配置
 * @note 由视频线程（解码器）写，界面线程读一份副本（MppVideoDecoder::getFrameBufferStats 加锁复制）
 */
struct FrameBufferStats {
    FrameBufferModeKind modeKind = FrameBufferModeKind::HalfInternal; // 当前配置
    std::string allocatorName;          // 帧内存是谁分配的，FrameBufferMode::getAllocatorName
    int infoChangeCount = 0;            // info change 发生了几次
    int frameWidth = 0;                 // 画面宽，像素
    int frameHeight = 0;                // 画面高，像素
    size_t frameBufferSizeBytes = 0;    // 一帧 buffer 要多大（info change 帧上的 buf_size）
    int groupLimitCount = 0;            // FrameBufferMode::getGroupLimitCount
    int groupBufferCount = 0;           // 组里现在一共有几块 buffer（纯内部拿不到组，是 0）
    int groupUnusedCount = 0;           // mpp_buffer_group_unused：内部组 = 上限 − 正在用，外部组 = 空闲块数
    size_t groupUsageBytes = 0;         // 组里所有 buffer 加起来多少字节（mpp_buffer_group_usage；纯内部是 0）
    int distinctOutputBufferCount = 0;  // 解出来的帧里一共见过几块不同的 buffer（4 种配置都能统计，纯内部就靠它看解码器分配了几块）
    size_t externalAllocatedBytes = 0;  // FrameBufferMode::getExternalAllocatedBytes
    // mpp_buffer_total_now()：整个进程里 MPP 内部组从程序启动以来一共分配过多少字节（外部 commit 的不算）。
    // 名字叫 "now"，实际只加不减：MPP 释放 buffer 时减的是已经清成 0 的 size（见 mpp_video_decoder.cpp 第 3 步），
    // 所以它是"累计分配"，不是"现在占着"；换配置、换文件时会一直往上累加
    uint32_t mppInternalAllocatedSinceStartBytes = 0;
    int outputFrameCount = 0;           // 一共取出了几帧（带画面的）
};
