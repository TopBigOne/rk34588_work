// 来源：3_one_year_work/N7_work/n7_http_flv_hls/claude_reference/第34周_N7_M3M4_HLS/src/common/file_ptr.h
#pragma once

#include <cstdio>
#include <memory>

struct FileCloser {
    void operator()(FILE *file) const {
        if (file != nullptr) {
            fclose(file);
        }
    }
};
using FilePtr = std::unique_ptr<FILE, FileCloser>;
