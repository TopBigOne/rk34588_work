// FilePtr 从 N0 第02周 src/common/mpp_utils.h 拆出来：不依赖 MPP，Mac 上的测试程序也能用
#pragma once

#include <cstdio>
#include <memory>

struct FileCloser {
    void operator()(FILE *file) const { fclose(file); }
};
using FilePtr = std::unique_ptr<FILE, FileCloser>;
