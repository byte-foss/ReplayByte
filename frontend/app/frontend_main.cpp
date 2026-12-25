#include "frontend/app/frontend_main.h"

#include "frontend/app/auto_record.h"
#include "frontend/app/desktop_user_open.h"
#include "frontend/app/setup_requests.h"
#include "frontend/app/command_line.h"
#include "frontend/tray/tray.h"
#include "frontend/ui/replaybyte_ui.h"
#include "frontend/ui/recording_badge.h"
#include "include/replaybyte/replaybyte.hpp"

#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace {

class FrontendLog {
public:
    void Write(replaybyte::LogLevel level, const std::string& message) {
        std::lock_guard<std::mutex> lock(mutex_);
        switch (state_) {
            case State::Pending:
                pending_.push_back({level, message});
                break;
            case State::Attached:
                (void)runtime_->log(level, message);
                break;
            case State::Closed:
                OutputDebugStringA((message + "\n").c_str());
                break;
        }
    }

    void Attach(replaybyte::Runtime& runtime) {
        std::lock_guard<std::mutex> lock(mutex_);
        runtime_ = &runtime;
        state_ = State::Attached;
        for (const Line& line : pending_)
            (void)runtime.log(line.level, line.text);
        pending_.clear();
    }

    void Close() {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const Line& line : pending_)
            OutputDebugStringA((line.text + "\n").c_str());
        pending_.clear();
        runtime_ = nullptr;
        state_ = State::Closed;
    }

private:
    enum class State { Pending, Attached, Closed };
    struct Line {
        replaybyte::LogLevel level;
        std::string text;
    };

    std::mutex mutex_;
    State state_ = State::Pending;
    replaybyte::Runtime* runtime_ = nullptr;
    std::vector<Line> pending_;
};

FrontendLog& FrontendLogSink() {
    static FrontendLog log;
    return log;
}

std::atomic<ce_runtime_t*> g_ConsoleRuntime{nullptr};

BOOL WINAPI ControllerConsoleHandler(DWORD ctrlType) {
    if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT || ctrlType == CTRL_CLOSE_EVENT ||
        ctrlType == CTRL_LOGOFF_EVENT || ctrlType == CTRL_SHUTDOWN_EVENT) {
        FrontendLogSink().Write(replaybyte::LogLevel::Info,
                                "[Controller] Console event " + std::to_string(ctrlType) + " received. Cleaning up...");
        if (ce_runtime_t* runtime = g_ConsoleRuntime.load())
            (void)ce_runtime_request_shutdown(runtime);
        return TRUE;
    }
    return FALSE;
}

std::string WideToUtf8(const std::wstring& text) {
    if (text.empty())
        return {};
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        return {};
    std::string utf8(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), utf8.data(), size,
                        nullptr, nullptr);
    return utf8;
}


std::wstring PackageDirectory() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0)
            return {};
        if (length < path.size()) {
            path.resize(length);
            break;
        }
        path.resize(path.size() * 2);
    }
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring AbsolutePath(const std::wstring& path) {
    const DWORD required = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (required == 0)
        return {};
    std::wstring absolute(required, L'\0');
    const DWORD length = GetFullPathNameW(path.c_str(), required, absolute.data(), nullptr);
    if (length == 0 || length >= required)
        return {};
    absolute.resize(length);
    return absolute;
}

void WaitForPriorInstance(uint32_t priorPid, FrontendLog& log) {
    const HANDLE prior = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, priorPid);
    if (!prior)
        return;
    log.Write(replaybyte::LogLevel::Info, "[Controller] Waiting for prior instance (PID " + std::to_string(priorPid) +
                                           ") to exit...");
    if (WaitForSingleObject(prior, 5000) == WAIT_TIMEOUT) {
        log.Write(replaybyte::LogLevel::Warning, "[Controller] Prior instance did not exit in 5s; terminating it");
        TerminateProcess(prior, 0);
        WaitForSingleObject(prior, 1000);
    }
    CloseHandle(prior);
}

void DisablePowerThrottling() {
    PROCESS_POWER_THROTTLING_STATE state = {};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    state.StateMask = 0;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
}

}

int FrontendMain(HINSTANCE hInstance) {
    const HRESULT comInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    struct ComUninitGuard {
        bool active = false;
        ~ComUninitGuard() {
            if (active)
                CoUninitialize();
        }
    } comGuard{SUCCEEDED(comInit)};
    using AutoRecordStep = ce::frontend::AutoRecordScript::Step;
    PrimeStartupCursor();
    const ce::frontend::FrontendOptions cli = ce::frontend::ParseCommandLine(GetCommandLineW());
    const std::wstring packageDir = PackageDirectory();

    const std::wstring settingsFile =
        cli.config == ce::frontend::ConfigArgumentStatus::Supplied ? AbsolutePath(cli.configPath)
                                                                  : packageDir + L"\\config.ini";
    if (cli.config == ce::frontend::ConfigArgumentStatus::Invalid || settingsFile.empty() || packageDir.empty()) {
        OutputDebugStringA("[ReplayByte] Invalid runtime executable/configuration paths\n");
        return 1;
    }
    FrontendLog& frontendLog = FrontendLogSink();
    frontendLog.Write(replaybyte::LogLevel::Info, "[Controller] Starting...");
    for (const std::string& warning : cli.warnings)
        frontendLog.Write(replaybyte::LogLevel::Warning, warning);
    if (!cli.launchCommand.empty())
        frontendLog.Write(replaybyte::LogLevel::Info, "[Launcher] Deferred launch path: " + cli.launchCommand);
    DisablePowerThrottling();
    if (cli.restartFromPid != 0)
        WaitForPriorInstance(cli.restartFromPid, frontendLog);

    replaybyte::Runtime runtime;
    std::unique_ptr<ce::ui::ReplayByteUi> ui;
    bool quitRequested = false;
    ce::frontend::SetupRequests setup;

    frontendLog.Write(replaybyte::LogLevel::Info, "[Controller] Creating tray icon...");
    TrayIcon::Callbacks trayCallbacks;
    trayCallbacks.onShowMain = [&] { if (ui) ui->OpenFromTray(false); };
    trayCallbacks.onSettings = [&] { if (ui) ui->OpenFromTray(true); };
    trayCallbacks.onRecordings = [&] { if (ui) ui->OpenRecordings(); };
    trayCallbacks.overlayShortcut = [&]() -> std::wstring {
        std::string key;
        if (!runtime || !runtime.setting("Hotkeys","side_overlay",key) || key=="ALT+Z") return L"Alt+Z";
        return std::wstring(key.begin(),key.end());
    };
    trayCallbacks.onToggleSideOverlay = [&]() {
        if (ui)
            ui->ToggleSideOverlay();
    };
    trayCallbacks.onQuit = [&]() {
        quitRequested = true;
        if (runtime)
            (void)runtime.requestShutdown();
    };
    trayCallbacks.setupState = [&]() {
        ce::frontend::TraySetupState state = setup.State(runtime);
        return state;
    };
    trayCallbacks.onSetupCommand = [&](ce::frontend::TrayCommand command) {
        if (runtime)
            setup.Command(runtime, command);
    };
    trayCallbacks.log = [](int32_t level, const char* message) {
        FrontendLogSink().Write(static_cast<replaybyte::LogLevel>(level), message);
    };
    auto tray = std::make_unique<TrayIcon>(hInstance, std::move(trayCallbacks));
    PrimeStartupCursor();

    replaybyte::Options options;
    options.clientName = "ReplayByte";
    if (cli.config == ce::frontend::ConfigArgumentStatus::Supplied)
        options.settingsPath = WideToUtf8(settingsFile);
    options.features = CE_FEATURE_GLOBAL_HOTKEYS | CE_FEATURE_DESKTOP_OVERLAY | CE_FEATURE_CRASH_HANDLER |
                       CE_FEATURE_WATCH_SETTINGS | CE_FEATURE_ISOLATED_HELPERS | CE_FEATURE_PROCESS_TUNING;
    const replaybyte::Status created = replaybyte::Runtime::create(options, runtime);
    if (!created) {
        frontendLog.Write(replaybyte::LogLevel::Error, std::string("[Controller] Failed to create the runtime: ") +
                                                        created.message());
        frontendLog.Close();
        tray->Remove();
        if (created.code() == CE_E_BUSY) {
            MessageBoxA(nullptr, "ReplayByte is already running.", "Error", MB_ICONERROR);
        } else if (created.code() == CE_E_PACKAGE) {
            MessageBoxA(nullptr,
                        "ReplayByte cannot run from this folder: its path cannot be expressed in the Windows code "
                        "page and has no 8.3 short name. Install ReplayByte to a folder with Latin characters or "
                        "enable 8.3 names on that volume.",
                        "ReplayByte", MB_ICONERROR);
        }
        return 1;
    }
    frontendLog.Attach(runtime);
    g_ConsoleRuntime.store(runtime.raw());
    SetConsoleCtrlHandler(ControllerConsoleHandler, TRUE);

    ui = std::make_unique<ce::ui::ReplayByteUi>(
        hInstance, runtime,
        ce::ui::ReplayByteUi::Callbacks{
            nullptr,
            [&]() {
                const ce::frontend::OpenResult opened = ce::frontend::OpenForDesktopUser(settingsFile);
                frontendLog.Write(opened.opened ? replaybyte::LogLevel::Info : replaybyte::LogLevel::Warning,
                                  "[Controller] Open config: " + opened.description);
            },
            [&]() {
                quitRequested = true;
                if (runtime)
                    (void)runtime.requestShutdown();
            },
            nullptr,
            [&] { return setup.State(runtime); },
            [&](ce::frontend::TrayCommand cmd) { setup.Command(runtime,cmd); },
        });
    ui->Initialize(false);
    bool startupPending = !cli.autoRecordRequested && cli.launchCommand.empty();

    ce::frontend::AutoRecordScript autoRecord =
        cli.autoRecordRequested ? ce::frontend::AutoRecordScript(cli.autoRecord.delayMs, cli.autoRecord.durationMs)
                                : ce::frontend::AutoRecordScript();
    const HANDLE eventHandle = static_cast<HANDLE>(runtime.eventHandle());
    bool shutdownRequested = false;
    bool runtimeEnded = false;
    bool runtimeFailed = false;
    int32_t lastReadinessState = 0;
    std::string lastReadinessDetail;
    ULONGLONG lastVisibleSyncMs = 0;
    using ce::ui::Notice;
    ce::ui::RecordingBadge badge, toast;
    std::deque<Notice> notices;
    Notice current = Notice::ClipSaved;
    auto preference = [&](const char* key, bool fallback=true) {
        std::string value;
        return runtime.setting("Notifications",key,value) && !value.empty() ? value=="true" : fallback;
    };
    auto sound = [&] { if (preference("sounds",false)) MessageBeep(MB_OK); };
    auto startBadge = [&] {
        badge.Start(preference("recording"),preference("dot"));
        sound();
    };
    auto finishBadge = [&](bool ok) { badge.Finish(ok); sound(); };
    auto queueNotice = [&](Notice n) {
        if ((n==Notice::ClipSaved && !preference("clip")) ||
            (n==Notice::ScreenshotSaved && !preference("screenshot")) ||
            (n==Notice::ReplayOff && !preference("replay"))) return;
        if (!notices.empty() && notices.back() == n) return;
        if (notices.size() == 5) notices.pop_front();
        notices.push_back(n);
    };
    wchar_t clipEventName[80]{};
    swprintf_s(clipEventName, L"Local\\ReplayByte_ClipSaved_%08X", GetCurrentProcessId());
    HANDLE clipEvent = CreateEventW(nullptr, FALSE, FALSE, clipEventName);
    swprintf_s(clipEventName, L"Local\\ReplayByte_ClipFailed_%08X", GetCurrentProcessId());
    HANDLE clipFailure = CreateEventW(nullptr, FALSE, FALSE, clipEventName);
    const HANDLE wakeEvents[] = {eventHandle, clipEvent, clipFailure};
    const DWORD wakeCount = clipEvent ? (clipFailure ? 3 : 2) : 1;
    uint64_t badgeRecordingId = 0;
    LONG savedFiles = 0;
    LONG lastReplayPhase = ce::replay::Idle;
    while (!runtimeEnded) {
        DWORD uiRefreshMs = 15000;
        const auto st = runtime.status();
        const bool isLive = st.result && st.value.recording_state == CE_RECORDING_LIVE;
        const LONG phase = ui ? ui->ReplayPhase() : ce::replay::Idle;
        const LONG savedNow = ui ? ui->SavedFileCount() : 0;
        if (savedNow != savedFiles) {
            finishBadge(true);
            savedFiles = savedNow;
        }
        const bool phaseChanged = phase != lastReplayPhase;
        if (phaseChanged) {
            if (phase == ce::replay::Writing) {
                badgeRecordingId = 0;
                startBadge();
            }
            if (phase == ce::replay::Closing) badge.Stopping();
            if (phase == ce::replay::FileError) {
                if (lastReplayPhase == ce::replay::WaitingForKey) queueNotice(Notice::RecordingFailed);
                else finishBadge(false);
            }
            lastReplayPhase = phase;
            tray->SetRecordingState(phase == ce::replay::Writing,
                                    phase != ce::replay::Idle && phase != ce::replay::Ended);
        }
        // Animation wakes must not trigger a settings read and WebView post every frame.
        if (ui && (isLive || ui->IsOverlayVisible())) {
            const auto nowMs = GetTickCount64();
            const DWORD interval = isLive ? 500 : 250;
            const auto elapsed = nowMs - lastVisibleSyncMs;
            if (phaseChanged || elapsed >= interval) {
                ce_readiness_info_t readiness{};
                const bool hasReadiness = static_cast<bool>(runtime.readiness(readiness));
                const bool readinessChanged = hasReadiness &&
                    (readiness.state != lastReadinessState || lastReadinessDetail != readiness.detail);
                if (isLive || readinessChanged || elapsed >= 1500) {
                    if (hasReadiness) {
                        lastReadinessState = readiness.state;
                        lastReadinessDetail = readiness.detail;
                    }
                    lastVisibleSyncMs = nowMs;
                    ui->SyncFromRuntime();
                }
                uiRefreshMs = isLive ? 500 : (hasReadiness && readiness.state == CE_READINESS_INITIALIZING ? 250 : 1500);
            } else {
                uiRefreshMs = interval - static_cast<DWORD>(elapsed);
            }
        }
        if (ui && !cli.autoRecordRequested && !shutdownRequested && !quitRequested)
            uiRefreshMs = (std::min)(uiRefreshMs,ui->PollAutoReplay());
        if (phase != ce::replay::Idle) uiRefreshMs = (std::min<DWORD>)(uiRefreshMs, 100);
        uiRefreshMs = (std::min)(uiRefreshMs, badge.Tick());
        const bool replayLive = isLive && phase != ce::replay::Idle && phase != ce::replay::Ended;
        if (ui && ui->TakeGameNotice()) queueNotice(Notice::GameReady);
        if (ui && ui->TakeReplayOff()) queueNotice(Notice::ReplayOff);
        if (current == Notice::ReplayOn && !replayLive) toast.SuspendClip();
        if (!badge.CanShowClip() && toast.SuspendClip() && current != Notice::ReplayOn && current != Notice::Startup && current != Notice::Update)
            notices.push_front(current);
        if(ui && !shutdownRequested && !quitRequested && !cli.autoRecordRequested &&
           ui->TickUpdates(st.result && st.value.runtime_state==CE_RUNTIME_READY &&
               st.value.recording_state==CE_RECORDING_IDLE && phase==ce::replay::Idle,
               notices.empty() && badge.CanShowClip() && toast.CanShowClip())) {
            current=Notice::Update;
            toast.Notify(current);
        }
        if (badge.CanShowClip() && toast.CanShowClip()) {
            if (!notices.empty()) {
                current = notices.front();
                notices.pop_front();
                toast.Notify(current);
                sound();
            } else if (ui && replayLive && ui->TakeReplayNotice() && preference("replay")) {
                sound();
                current = Notice::ReplayOn;
                toast.Notify(current);
            }
        }
        uiRefreshMs = (std::min)(uiRefreshMs, toast.Tick());
        if (toast.CanShowClip() && badge.CanShowClip() && !notices.empty()) uiRefreshMs = 0;
        const DWORD waitMs = (std::min<DWORD>)(uiRefreshMs, autoRecord.WaitMs(GetTickCount64()));
        const DWORD wake = MsgWaitForMultipleObjectsEx(wakeCount, wakeEvents, waitMs, QS_ALLINPUT,
                                                        MWMO_INPUTAVAILABLE);
        if (wakeCount >= 2 && wake == WAIT_OBJECT_0 + 1) {
            queueNotice(Notice::ClipSaved);
            if (ui) ui->RefreshRecentRecordings();
        } else if (wakeCount == 3 && wake == WAIT_OBJECT_0 + 2) {
            queueNotice(Notice::ClipFailed);
        }

        for (;;) {
            replaybyte::Event event;
            if (!runtime.nextEvent(std::chrono::milliseconds(0), event))
                break;
            const ce_event_t* raw = event.raw();
            switch (event.type()) {
                case CE_EVENT_RUNTIME_STATE: {
                    const int32_t state = raw->data.runtime.state;
                    autoRecord.OnRuntimeState(state, GetTickCount64());
                    if (state == CE_RUNTIME_READY) {
                        setup.OnReady(runtime);
                        if (startupPending) {
                            startupPending = false;
                            if (!ui->IsOverlayVisible() && badge.CanShowClip() && toast.CanShowClip()) {
                                std::string shortcut;
                                if (!runtime.setting("Hotkeys","side_overlay",shortcut)) shortcut="ALT+Z";
                                current = Notice::Startup;
                                toast.Startup(shortcut);
                            }
                        }
                        if (!cli.launchCommand.empty()) {
                            frontendLog.Write(replaybyte::LogLevel::Info,
                                              "[Controller] Launching deferred game: " + cli.launchCommand);
                            const replaybyte::Status launched = runtime.launch(cli.launchCommand);
                            if (!launched)
                                frontendLog.Write(replaybyte::LogLevel::Error,
                                                  std::string("[Controller] Deferred game launch refused: ") +
                                                      launched.message());
                        }
                        if (cli.autoRecordRequested)
                            frontendLog.Write(replaybyte::LogLevel::Info,
                                              "[Controller] Auto-record enabled: delay=" +
                                                  std::to_string(cli.autoRecord.delayMs) + "ms, duration=" +
                                                  std::to_string(cli.autoRecord.durationMs) + "ms");
                        PrimeStartupCursor();
                    } else if (state == CE_RUNTIME_STOPPED || state == CE_RUNTIME_FAILED) {
                        runtimeFailed = state == CE_RUNTIME_FAILED;
                        runtimeEnded = true;
                    }
                    break;
                }
                case CE_EVENT_RECORDING_STATE: {
                    const int32_t state = raw->data.recording.state;
                    if (!ui || ui->ReplayPhase() == ce::replay::Idle)
                        tray->SetRecordingState(state == CE_RECORDING_STARTING || state == CE_RECORDING_LIVE);
                    if (!ui || ui->ReplayPhase() == ce::replay::Idle) {
                        if (state == CE_RECORDING_LIVE && raw->data.recording.mode == CE_MODE_VIDEO) {
                            badgeRecordingId = raw->data.recording.recording_id;
                            startBadge();
                        }
                        if (state == CE_RECORDING_STOPPING || state == CE_RECORDING_IDLE)
                            badge.Stopping();
                    }
                    if (autoRecord.OnRecordingState(state, raw->data.recording.failure))
                        frontendLog.Write(replaybyte::LogLevel::Error,
                                          "[Controller] Auto-record disabled after a recording-integrity failure");
                    if (ui)
                        ui->SyncFromRuntime();
                    break;
                }
                case CE_EVENT_HOTKEY:
                    if (ui)
                        ui->HandleHotkey(raw->data.hotkey.action);
                    break;
                case CE_EVENT_RECORDING_FINALIZED: {
                    const char* outPath = raw->data.finalized.output_path ? raw->data.finalized.output_path : "";
                    if (badgeRecordingId && badgeRecordingId == raw->data.finalized.recording_id) {
                        if (raw->status == CE_OK && !*outPath) badge.Dismiss();
                        else finishBadge(raw->status == CE_OK);
                        badgeRecordingId = 0;
                    }
                    if (ui)
                        ui->HandleFinalized(outPath, raw->status == CE_OK, raw->message);
                    break;
                }
                case CE_EVENT_SCREENSHOT: {
                    const char* shotPath = (raw->data.screenshot.path_count > 0 && raw->data.screenshot.paths)
                                               ? raw->data.screenshot.paths[0]
                                               : "";
                    queueNotice(raw->status == CE_OK && shotPath && *shotPath
                                    ? Notice::ScreenshotSaved : Notice::ScreenshotFailed);
                    if (ui)
                        ui->HandleScreenshot(raw->status == CE_OK, shotPath);
                    break;
                }
                case CE_EVENT_SETTINGS_CHANGED:
                    if (ui)
                        ui->SyncFromRuntime();
                    break;
                case CE_EVENT_RECORDING_RECOVERED: {
                    const char* path = raw->data.finalized.output_path ? raw->data.finalized.output_path : "";
                    const std::u8string leaf =
                        std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path))).filename().u8string();
                    const std::string fileName(reinterpret_cast<const char*>(leaf.data()), leaf.size());
                    frontendLog.Write(replaybyte::LogLevel::Info,
                                      "[Controller] Recovered an interrupted recording: " + fileName);
                    tray->ShowNotification("ReplayByte",
                                           ("Recovered an interrupted recording: " + fileName).c_str());
                    break;
                }
                case CE_EVENT_COMMAND_COMPLETED:
                    if (ui) ui->SettingsCompleted(event.request(),raw->status==CE_OK,raw->message);
                    if (ui) ui->AutoReplayCompleted(event.request(),raw->status==CE_OK);
                    if (setup.Completed(runtime, event.request(), event.status().code(), raw->message) && ui)
                        ui->RefreshGeneral();
                    autoRecord.OnCommandCompleted(event.request(), event.status().code());
                    break;
                default:
                    break;
            }
        }

        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                quitRequested = true;
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        const AutoRecordStep step = autoRecord.Poll(GetTickCount64());
        if (step == AutoRecordStep::ToggleRecording) {
            frontendLog.Write(replaybyte::LogLevel::Info,
                              autoRecord.RecordingRequested() ? "[Controller] Auto-record: stopping recording..."
                                                              : "[Controller] Auto-record: starting recording...");
            ce_request_t request = 0;
            if (runtime.toggleRecording(replaybyte::Mode::Video, "auto-record", &request))
                autoRecord.OnToggleIssued(request);
            else
                autoRecord.OnToggleRejected();
        } else if (step == AutoRecordStep::RequestShutdown) {
            quitRequested = true;
        }

        if (quitRequested && !shutdownRequested) {
            shutdownRequested = true;
            tray->StartShutdownAnimation();
            (void)runtime.requestShutdown();
        }
    }

    if (clipFailure) CloseHandle(clipFailure);
    if (clipEvent) CloseHandle(clipEvent);
    g_ConsoleRuntime.store(nullptr);
    (void)runtime.setHotkeyCaptureActive(false);
    if (ui) {
        ui->Shutdown();
        ui.reset();
    }
    tray->StartShutdownAnimation();
    frontendLog.Write(replaybyte::LogLevel::Info, "[Controller] Exiting");
    frontendLog.Close();
    const replaybyte::Status destroyed = runtime.destroy();
    if (!destroyed)
        frontendLog.Write(replaybyte::LogLevel::Error,
                          std::string("[Controller] Runtime destroy failed: ") + destroyed.message());
    tray->Remove();
    tray.reset();
    return runtimeFailed ? 1 : 0;
}
