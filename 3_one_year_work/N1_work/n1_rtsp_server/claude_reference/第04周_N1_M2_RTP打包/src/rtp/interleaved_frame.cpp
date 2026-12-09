#include "rtp/interleaved_frame.h"

void appendInterleavedFrame(uint8_t channel, const uint8_t *rtpPacket, size_t packetSizeBytes,
                            std::vector<uint8_t> &output) {
    output.push_back('$');
    output.push_back(channel);
    output.push_back(static_cast<uint8_t>(packetSizeBytes >> 8));
    output.push_back(static_cast<uint8_t>(packetSizeBytes & 0xFF));
    output.insert(output.end(), rtpPacket, rtpPacket + packetSizeBytes);
}
