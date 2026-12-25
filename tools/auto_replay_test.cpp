#include "common/capture/game_name.h"
#include "common/capture/auto_replay.h"
#include <cassert>
int main(){
    using namespace ce::capture_policy;
    assert(ReplayKey("FiveM.exe") == ReplayKey("FiveM_b3258_GTAProcess.exe"));
    assert(ReplayKey("FIVEM_GameProcess.exe") == "fivem.exe");
    assert(ReplayKey("FiveM_b3095_GameProcess.exe") == "fivem.exe");
    assert(ReplayKey("FiveM_ChromeBrowser.exe") != "fivem.exe");
    assert(ReplayKey("FiveM_b123_GTAProcess.exe.bak") != "fivem.exe");
    assert(ReplayKey("VALORANT.exe") == "valorant.exe");
    using R=ReplayRule;
    assert(!AutoReplayAllowed(R::Default,false,true,42,42,0));
    assert(AutoReplayAllowed(R::Default,true,true,42,42,0));
    assert(!AutoReplayAllowed(R::Default,true,false,42,42,0));
    assert(AutoReplayAllowed(R::Always,false,false,42,42,0));
    assert(!AutoReplayAllowed(R::Never,true,true,42,42,0));
    assert(!AutoReplayAllowed(R::Always,true,true,42,24,0));
    assert(!AutoReplayAllowed(R::Always,true,true,42,42,42));
    assert(StopOnGameExit(true,true,false,true));
    assert(!StopOnGameExit(false,true,false,true));
    assert(!StopOnGameExit(true,true,true,true));
    assert(!StopOnGameExit(true,true,false,false));
    assert(!StopOnGameExit(true,false,false,true));
}
