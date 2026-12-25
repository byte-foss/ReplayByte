#pragma once
#include <algorithm>
#include <cstdint>

namespace ce::audio {
// The packet clock may already have crossed a silent interval while another
// source advanced the track. Preserve only the part actually behind export.
inline int64_t ResumeOffset(int64_t previousWrite, int64_t exported, int64_t packetStart) {
    if (exported <= previousWrite || packetStart >= exported) return 0;
    return exported - (std::max)(previousWrite, packetStart);
}
}
