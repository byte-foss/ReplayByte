#include "runtime/platform/diagnostics_session.h"

#include "common/crash/crash_handler.h"
#include "common/crash/wer_dump_adoption.h"
#include "common/ipc/process_ipc.h"
#include "common/logging/log_privacy.h"
#include "common/logging/logging.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

namespace ce::runtime {

std::string SessionDirectoryName(const SYSTEMTIME& localTime) {
    char name[32];
    snprintf(name, sizeof(name), "%04d%02d%02d_%02d%02d%02d", localTime.wYear, localTime.wMonth, localTime.wDay,
             localTime.wHour, localTime.wMinute, localTime.wSecond);
    return name;
}

void CleanupOldSessionDirs(const std::string& logsRoot, size_t keep) {
    namespace fs = std::filesystem;
    std::error_code ec;

    if (GetFileAttributesW(fs::path(logsRoot).c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) return;
    std::vector<fs::path> sessions;
    for (const auto& entry : fs::directory_iterator(logsRoot, ec)) {
        if (!entry.is_directory(ec))
            continue;
        const std::string name = entry.path().filename().string();
        if (name.size() == 15 && name[8] == '_' &&
            name.substr(0,8).find_first_not_of("0123456789")==std::string::npos &&
            name.substr(9).find_first_not_of("0123456789")==std::string::npos &&
            !(GetFileAttributesW(entry.path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) &&
            fs::is_regular_file(entry.path() / "session_manifest.txt",ec))
            sessions.push_back(entry.path());
    }
    std::sort(sessions.begin(), sessions.end(),
              [](const fs::path& a, const fs::path& b) { return a.filename() < b.filename(); });
    if (sessions.size() > keep) {
        for (size_t i = 0; i < sessions.size() - keep; ++i) {
            ec.clear();
            std::ifstream manifest(sessions[i]/"session_manifest.txt");
            std::string first;
            if(!std::getline(manifest,first)||!first.starts_with("build_version="))continue;
            manifest.close();
            bool safe=true;
            for (fs::recursive_directory_iterator it(sessions[i],ec),end; !ec && it!=end; it.increment(ec)) {
                const auto& path=it->path();
                const DWORD attr=GetFileAttributesW(path.c_str());
                if (attr & FILE_ATTRIBUTE_REPARSE_POINT) { safe=false; break; }
                if (attr & FILE_ATTRIBUTE_DIRECTORY) continue;
                const auto ext=path.extension();
                if (ext!=L".log" && ext!=L".txt" && ext!=L".manifest" && ext!=L".csv" &&
                    ext!=L".dll" && ext!=L".exe" && ext!=L".pdb") {safe=false;break;}
                HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
                if (f==INVALID_HANDLE_VALUE) {safe=false;break;}
                CloseHandle(f);
            }
            if (safe && !ec) fs::remove_all(sessions[i],ec);
        }
    }


}

void WriteSessionManifest(const std::string& sessionDir, const AppConfig& config, bool loggerEnabled,
                          bool sensorEnabled) {
    std::ofstream manifest(sessionDir + "\\session_manifest.txt", std::ios::out | std::ios::trunc);
    if (!manifest.is_open())
        return;
    manifest << "build_version=" << GetCaptureVersion() << "\n";
    manifest << "build_timestamp=" << GetBuildTimestamp() << "\n";
    manifest << "session_dir=" << ce::privacy::RedactUserAccountComponents(sessionDir) << "\n";
    manifest << "process_mode=Controller\n";
    manifest << "log_level=" << LogLevelToConfigString(config.logLevel) << "\n";
    manifest << "capture_method=" << config.captureMethod << "\n";
    manifest << "capture_monitor=" << config.captureMonitor << "\n";
    manifest << "overlay_enabled=" << (config.overlay.showOverlay ? 1 : 0) << "\n";
    manifest << "overlay_observer_only=" << (config.overlay.observerOnly ? 1 : 0) << "\n";
    manifest << "overlay_observer_policy_only=" << (config.overlay.observerPolicyOnly ? 1 : 0) << "\n";
    manifest << "overlay_observer_startup_present_only=" << (config.overlay.observerStartupPresentOnly ? 1 : 0) << "\n";
    manifest << "steam_overlay_loaded=0\n";
    manifest << "streamline_loaded=0\n";
    manifest << "ffx_loaded=0\n";
    manifest << "fg_shadow_state_enabled=1\n";
    manifest << "fg_state_schema_version=1\n";
    manifest << "logger_enabled=" << (loggerEnabled ? 1 : 0) << "\n";
    manifest << "sensor_enabled=" << (sensorEnabled ? 1 : 0) << "\n";
    manifest << "game_whitelist_entries=" << config.gameWhitelist.size() << "\n";
    manifest << "overlay_whitelist_entries=" << config.overlayWhitelist.size() << "\n";
    manifest << "logs=" << GetLogFileName(ProcessMode::Controller) << "\n";
    manifest << "media_logs=media_*.log\n";
    manifest << "recording_manifests=recording_*.manifest\n";
    manifest << "notes=Use this file as the compact session entrypoint before reading detailed logs.\n";
}

std::string CrashDumpDirectory(const std::string& sessionDir, const std::string& configured) {
    if (configured.empty())
        return sessionDir;
    const std::filesystem::path normalized = std::filesystem::path(configured).lexically_normal();
    const bool traversal = std::any_of(normalized.begin(), normalized.end(),
                                       [](const std::filesystem::path& part) { return part == ".."; });
    if (normalized.empty() || normalized == "." || normalized.has_root_name() || normalized.has_root_directory() ||
        traversal)
        return sessionDir;
    return (std::filesystem::path(sessionDir) / normalized).string();
}

std::unique_ptr<DiagnosticsSession> DiagnosticsSession::Open(const DiagnosticsOptions& options,
                                                             const AppConfig& config) {
    std::unique_ptr<DiagnosticsSession> session(new DiagnosticsSession());
    SYSTEMTIME now;
    GetLocalTime(&now);
    session->name_ = SessionDirectoryName(now);
    g_SessionDirName = session->name_;
    const std::string sessionDir = options.logsRoot + "\\" + session->name_;
    session->logPath_ =
        sessionDir + "\\" + GetProcessLogFileName(ProcessMode::Controller, std::string(), GetCurrentProcessId());
    if (!IsAnyLoggingEnabled(config.logLevel)) {
        OutputDebugStringA("[ReplayByte] log_level=none: no log directory, crash handler or debug machinery\n");
        return session;
    }

    SetCrashSymbolStoreRoot(options.logsRoot);
    CleanupOldSessionDirs(options.logsRoot, 3);
    CreateDirectoryA(options.logsRoot.c_str(), nullptr);
    CreateDirectoryA(sessionDir.c_str(), nullptr);
    SetCrashDumpDirectory(sessionDir);
    if (options.crashHandler) {
        HMODULE handlerModule = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&InstallCrashHandler), &handlerModule);
        InstallCrashHandler();
        ce::wer_dump_adoption::PurgeInertReplayByteLocalDumpsRegistration(options.logsRoot);
    }
    WriteSessionManifest(sessionDir, config, options.loggerEnabled, options.sensorEnabled);
    Log_Init(session->logPath_, config.logLevel);
    session->logOpened_ = true;
    LogInfo("ReplayByte Starting... Version: %s (Built: %s)", GetCaptureVersion(), GetBuildTimestamp());
    LogInfo("Process Mode: Controller (runtime, crash handler %s)", options.crashHandler ? "installed" : "not requested");
    SetCrashDumpDirectory(CrashDumpDirectory(sessionDir, config.crashDumpDir));
    PruneCrashSymbolStore();
    return session;
}

DiagnosticsSession::~DiagnosticsSession() {
    if (logOpened_)
        Log_Shutdown();
}

}
