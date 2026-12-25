#pragma once
#include <cstdint>

namespace ce::capture_policy {
enum class ReplayRule { Default, Always, Never };

constexpr bool AutoReplayAllowed(ReplayRule rule, bool fullscreenEnabled, bool fullscreen,
                                 uint32_t pid, uint32_t foreground, uint32_t suppressed) {
    if (!pid || pid != foreground || pid == suppressed) return false;
    return rule == ReplayRule::Always ||
           (rule == ReplayRule::Default && fullscreenEnabled && fullscreen);
}

constexpr bool StopOnGameExit(bool owned, bool exited, bool fileRequested, bool buffering) {
    return owned && exited && !fileRequested && buffering;
}
}
