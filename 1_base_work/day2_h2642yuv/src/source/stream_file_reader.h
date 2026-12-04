#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/handle_ptrs.h"

/**
 * 读出来的一块码流。
 * data 指向 StreamFileReader 内部的缓冲区，下一次 readNextChunk() 会覆盖它。
 */
struct StreamChunk {
    const uint8_t *data = nullptr; ///< 这块码流的起始地址
    size_t sizeBytes = 0;          ///< 这块码流的有效字节数（最后一块可能不满 4 KB）
    bool isLastChunk = false;      ///< true = 这是文件的最后一块
};

/**
 * 按固定大小（4 KB）一块一块地读码流文件。
 *
 * 只管“从文件里拿字节”，不管 H.264 的帧边界在哪：
 * 分帧交给 MPP 内部的分帧器（解码器开了 split_parse，见 MppDecoder::init）。
 *
 * 和重构前的区别：原来的 reader 开一个后台线程把整个文件预读进内存；
 * 这里改成需要时同步 fread，输出完全一样，代码少很多。
 */
class StreamFileReader {
public:
    /// 每次读多少字节。和原来的 SZ_4K 一样
    static constexpr size_t kChunkSizeBytes = 4096;

    StreamFileReader() = default;
    StreamFileReader(const StreamFileReader &) = delete;
    StreamFileReader &operator=(const StreamFileReader &) = delete;

    /**
     * @brief 打开码流文件，记下文件大小
     * @param[in] requestedFilePath 码流文件路径
     * @return true = 打开成功；false = 文件打不开（已打印原因）
     * @note 文件由成员 inputFilePtr 持有，对象析构时自动 fclose
     */
    bool open(const std::string &requestedFilePath);

    /**
     * @brief 从当前位置读下一块（最多 kChunkSizeBytes 字节）
     * @return 读到的这一块；isLastChunk = true 表示文件读完了
     * @note 调用前必须 open() 成功。返回的 data 在下一次调用前一直有效
     */
    StreamChunk readNextChunk();

    /**
     * @brief 回到文件开头，下一次 readNextChunk() 从第 0 个字节读起
     * @note 不会改动上一次 readNextChunk() 返回的数据
     */
    void rewindToStart();

private:
    FilePtr inputFilePtr;             ///< 输入文件，析构时自动关闭
    size_t fileSizeBytes = 0;         ///< 文件总字节数，用来判断是不是读完了
    size_t readTotalBytes = 0;        ///< 从文件开头（或上次 rewind）到现在一共读了多少字节
    std::vector<uint8_t> chunkBuffer; ///< 存放当前这一块码流，大小固定 kChunkSizeBytes
};
