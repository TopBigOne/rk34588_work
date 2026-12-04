#pragma once

#include <memory>
#include <mutex>

#include "storage/record_index.h"
#include "storage/storage_reclaimer.h"

// 4 路共用的录像索引和循环覆盖（计划风险 5、11）。SegmentRecorder 会在 open / writeFrame / close 里调
// RecordIndex（一个 SQLite 连接）和 StorageReclaimer，它们都不是线程安全的，所以 4 个录像线程调 SegmentRecorder
// 的任何方法之前都要先锁 mutex。代价：4 路写盘串行（M3 看这里是不是热点）
struct SharedRecordStorage {
    RecordIndex recordIndex;
    std::unique_ptr<StorageReclaimer> storageReclaimerPtr;
    std::mutex mutex;
};
