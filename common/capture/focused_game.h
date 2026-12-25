#pragma once
#include "include/replaybyte/replaybyte.h"
#include <span>

namespace ce::capture_policy {
inline uint32_t ChooseGame(std::span<const ce_game_info_t> games, uint32_t foreground) {
    uint32_t only = 0;
    bool ambiguous = false;
    for (const auto& game : games) {
        if (!(game.flags & CE_GAME_FLAG_DETECTED) || !game.pid) continue;
        if (game.pid == foreground) return foreground;
        if (only && only != game.pid) ambiguous = true;
        only = game.pid;
    }
    return ambiguous ? 0 : only;
}
}
