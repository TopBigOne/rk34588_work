#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "common/file_ptr.h"

class PsFileWriter {
public:
    bool open(const std::string &requestedFilePath);
    bool write(const std::vector<uint8_t> &psBytes);
    bool close();
    int64_t getWrittenBytes() const { return writtenBytes; }

private:
    FilePtr filePtr;
    std::string filePath;
    int64_t writtenBytes = 0;
};
