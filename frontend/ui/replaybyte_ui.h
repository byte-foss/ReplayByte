#pragma once

#include <windows.h>
#include "frontend/app/updates.h"
#include "frontend/app/setup_model.h"

#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include "common/capture/auto_replay.h"
#include <deque>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "include/replaybyte/replaybyte.hpp"
#include "common/ipc/replay_session.h"

namespace ce::ui {

class WebViewHost;

// One picker row's cached shell icon (PNG data URI).
struct ProcessIconEntry {
    uint32_t pid = 0;
    std::string exe;
    std::string dataUri;
};

class ReplayByteUi {
public:
    struct Callbacks {
        std::function<void()> onOpenCapturesFolder;
        std::function<void()> onOpenConfig;
        std::function<void()> onExitRequested;
        std::function<void(const std::string&)> onToast;
        std::function<ce::frontend::TraySetupState()> setupState;
        std::function<void(ce::frontend::TrayCommand)> setupCommand;
    };

    ReplayByteUi(HINSTANCE hInstance, replaybyte::Runtime& runtime, Callbacks callbacks);
    ~ReplayByteUi();

    ReplayByteUi(const ReplayByteUi&) = delete;
    ReplayByteUi& operator=(const ReplayByteUi&) = delete;

    bool Initialize(bool showOverlayInitially);
    void Shutdown();

    void OpenFromTray(bool settings);
    void OpenRecordings();
    void RefreshGeneral();
    void ShowSideOverlay();
    void HideSideOverlay();
    void ToggleSideOverlay();
    void StartRegionSnip();

    void SyncFromRuntime(const char* optionalToast = nullptr);
    DWORD PollAutoReplay();
    bool TickUpdates(bool idle, bool canShow);
    bool TakeGameNotice() {
        const bool pending = gameNotice_;
        gameNotice_ = false;
        return pending;
    }
    bool TakeReplayNotice() {
        if (manualOffPending_ || autoStopping_ || replayNotified_ || replaySession_.Read()!=ce::replay::Buffering ||
            !replaySession_->ready) return false;
        replayNotified_=true;
        return true;
    }
    bool TakeReplayOff() {
        if (!manualOffPending_ || ReplayPhase()!=ce::replay::Idle) return false;
        manualOffPending_=false;
        return true;
    }
    void SettingsCompleted(ce_request_t request, bool success, const char* message);
    void AutoReplayCompleted(ce_request_t request, bool success);
    LONG ReplayPhase() const { return replaySession_.Read(); }
    LONG SavedFileCount() const {
        return replaySession_.operator->() ? InterlockedCompareExchange(&replaySession_->saved, 0, 0) : 0;
    }
    void HandleHotkey(int32_t hotkeyAction);
    void HandleFinalized(const char* outputPath, bool ok, const char* message = nullptr);
    void HandleScreenshot(bool ok, const char* pathUtf8);

    bool IsOverlayVisible() const noexcept;

private:
    struct RecentClip {
        std::string name;
        std::string sizeText, game, key, dir;
        long long time;
        bool image;
        std::string issue;
    };

    bool RegisterWindowClasses();
    bool CreateSideOverlayWindow();

    void FinishHideSideOverlay();
    std::deque<std::pair<std::string,std::filesystem::path>> thumbnails_;
    std::future<std::pair<std::string,std::string>> thumbnailJob_;
    std::filesystem::file_time_type captureSince_{};
    std::string captureGame_;
    void PumpThumbnails();
public:
    void RefreshRecentRecordings();
private:
    void HandleWebCommand(const std::string& jsonUtf8);
    void ApplySettingsEdits(const std::vector<std::tuple<std::string, std::string, std::string>>& edits,
                            const char* successToast, bool advanced = false);
    std::string BuildStateJson(const char* optionalToast);

    static LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK SnipWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE hInstance_ = nullptr;
    replaybyte::Runtime& runtime_;
    Callbacks callbacks_;
    std::string trayPage_;

    HWND overlayHwnd_ = nullptr;
    HWND previousForeground_ = nullptr;

    rb::Updates updates_;
    struct AudioMeters;
    std::unique_ptr<AudioMeters> meters_;
    void StopMeters();
    std::unique_ptr<WebViewHost> overlayWebView_;

    using ReplayRule = ce::capture_policy::ReplayRule;
    struct ReplayGame { std::string name; ReplayRule rule = ReplayRule::Default; };
    std::map<std::string,ReplayGame> replayGames_;
    bool manualOffPending_ = false;
    bool replayNotified_ = false;
    HWND scanWindow_ = nullptr;
    DWORD scanPid_ = 0;
    RECT scanRect_{};
    bool autoStarted_ = false, autoFullscreen_ = false, autoStopping_ = false;
    bool pickingGame_ = false;
    ce_request_t addGameRequest_ = 0;
    std::string pendingGame_;
    bool rulesVisible_ = false;
    DWORD gamePid_ = 0, manualDesktopPid_ = 0;
    bool gameNotice_ = false, initialMode_ = true;
    DWORD autoPid_ = 0, suppressedPid_ = 0;
    ULONGLONG nextAutoPoll_ = 0, nextGameScan_ = 0;
    ce_request_t applyRequest_ = 0;
    std::string applyResult_;
    ce_request_t modeRequest_ = 0, replayRequest_ = 0;
    void LoadReplayRules();
    bool SaveReplayRules();
    void ScanReplayGames();
    void StartBackgroundReplay(DWORD pid);
    bool shuttingDown_ = false;
    bool animClosing_ = false;
    bool outsideMouseWasDown_ = false;
    uint64_t overlayShownAtMs_ = 0;
    // Fast drawer refresh deadline (ms, GetTickCount64) set when a start is
    // fired so the LIVE transition is reflected immediately.
    uint64_t fastPollUntilMs_ = 0;
    uint64_t liveSinceMs_ = 0;
    ce::replay::Channel replaySession_;
    LONG replaySaved_ = 0;
    uint64_t replayStartDeadline_ = 0;
    int32_t lastRecordingState_ = CE_RECORDING_IDLE;
    std::string gpuName_;
    bool galleryDirty_ = true;
    std::vector<RecentClip> recentClips_;
    std::vector<std::pair<std::string, std::string>> saveIssues_;
    // Last successful target-window preview (JPEG data URI), refreshed at most
    // every 1s while the drawer is visible. Empty = no preview available.
    std::string previewDataUri_;
    uint32_t previewPid_ = 0;
    uint64_t lastPreviewMs_ = 0;

    // Process/games scan cache: the enumeration opens and probes the modules
    // of every windowed process, far too slow to run on the UI thread for
    // every state push (it was stalling the Alt+Z slide-out). Refreshed at
    // most every 2.5s; show + the 1s timer reuse the cached scan.
    std::vector<ce_game_info_t> gamesCache_;

    uint64_t lastProcessScanMs_ = 0;


    // Shell icons (PNG data URIs) for the process picker, keyed by pid + exe so
    // unchanged processes never pay for extraction twice.
    std::vector<ProcessIconEntry> processIconCache_;
};

}
