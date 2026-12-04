#include "sink/ps_file_writer.h"

#include "common/log.h"

static const char *const kTag = "PsFile";

bool PsFileWriter::open(const std::string &requestedFilePath) {
    filePath = requestedFilePath;
    writtenBytes = 0;
    filePtr.reset(fopen(filePath.c_str(), "wb"));
    if (!filePtr) {
        LOGE(kTag, "打不开 %s", filePath.c_str());
        return false;
    }
    return true;
}

bool PsFileWriter::write(const std::vector<uint8_t> &psBytes) {
    if (!filePtr || fwrite(psBytes.data(), 1, psBytes.size(), filePtr.get()) != psBytes.size()) {
        LOGE(kTag, "写 %s 失败", filePath.c_str());
        return false;
    }
    writtenBytes += static_cast<int64_t>(psBytes.size());
    return true;
}

bool PsFileWriter::close() {
    if (!filePtr) {
        return false;
    }
    const bool isClosed = fclose(filePtr.release()) == 0;
    LOGI(kTag, "%s：%lld 字节", filePath.c_str(), static_cast<long long>(writtenBytes));
    return isClosed;
}
