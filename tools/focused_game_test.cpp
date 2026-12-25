#include "common/capture/focused_game.h"
#include <cassert>
int main() {
    using ce::capture_policy::ChooseGame;
    ce_game_info_t games[3]{};
    assert(!ChooseGame(games, 0));
    games[0].pid = 12;
    games[0].flags = CE_GAME_FLAG_DETECTED;
    games[1].pid = 27;
    assert(ChooseGame(games, 27) == 12);
    games[1].flags = CE_GAME_FLAG_DETECTED;
    assert(ChooseGame(games, 27) == 27);
    assert(ChooseGame(games, 12) == 12);
    assert(!ChooseGame(games, 54));
    assert(!ChooseGame(games, 0));
}
