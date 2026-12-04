#include "mux/crc32_mpeg2.h"

uint32_t computeCrc32Mpeg2(const uint8_t *data, size_t sizeBytes) {
    uint32_t crc = 0xFFFFFFFF;
    for (size_t byteIndex = 0; byteIndex < sizeBytes; ++byteIndex) {
        crc ^= static_cast<uint32_t>(data[byteIndex]) << 24;
        for (int bitIndex = 0; bitIndex < 8; ++bitIndex) {
            crc = (crc & 0x80000000) ? (crc << 1) ^ 0x04C11DB7 : crc << 1;
        }
    }
    return crc;
}
