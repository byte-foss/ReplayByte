#pragma once
#include <windows.h>
#include <string>

namespace ce::ui {
enum class Notice { Update, GameReady, ClipSaved, ClipFailed, ReplayOn, ReplayOff, ScreenshotSaved, ScreenshotFailed, RecordingFailed, Startup };
class RecordingBadge {
    enum class Mode { Hidden, Clip, Start, Dot, Saving, Saved, Failed };
    HWND window_ = nullptr;
    ULONG_PTR token_ = 0;
    Mode mode_ = Mode::Hidden;
    ULONGLONG since_ = 0;
    POINT anchor_{};
    std::wstring shortcut_;
    Notice notice_ = Notice::ClipSaved;
    bool alerts_=true, dot_=true;
    bool holding_ = false;
    float scale_ = 1;
    bool Open();
    void Draw(float expansion, float slide);
public:
    ~RecordingBadge();
    void Start(bool alerts=true, bool dot=true);
    void Notify(Notice notice);
    void Startup(const std::string& shortcut);
private:
    void Begin(bool transient);
public:
    bool CanShowClip() const { return mode_ == Mode::Hidden || mode_ == Mode::Dot; }
    bool SuspendClip();
    void Dismiss();
    void Stopping();
    void Finish(bool ok);
    DWORD Tick();
};
}
