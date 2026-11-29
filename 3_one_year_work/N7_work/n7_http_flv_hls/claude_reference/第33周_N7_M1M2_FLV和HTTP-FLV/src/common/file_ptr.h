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
