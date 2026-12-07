// 来源：3_one_year_work/N13_work/n13_camera_pipeline/claude_reference/第35周_N13_摄像头链路/src/common/file_ptr.h
// 来源：3_one_year_work/N12_work/n12_webrtc/claude_reference/第31周_N12_M2_WebRTC发视频/src/common/file_ptr.h（再往前是 Day 4）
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
