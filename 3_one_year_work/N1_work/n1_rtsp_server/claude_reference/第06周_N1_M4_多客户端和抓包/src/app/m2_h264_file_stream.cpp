#include "app/m2_h264_file_stream.h"

#include "app/m3_single_client_stream.h"

int runM2H264FileStream(const char *filePath) {
    // M3 起文件读取、分帧挪进了 FileAccessUnitSource，m2 = 文件源、不循环（M3 验收第 5 条用它重测 M2）
    return runSingleClientFileStream(filePath, false);
}
