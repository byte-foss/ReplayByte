#include "frontend/ui/recording_badge.h"
#include <algorithm>
#include <cmath>
#include <objidl.h>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")

namespace ce::ui {
RecordingBadge::~RecordingBadge() {
    if (window_) DestroyWindow(window_);
    if (token_) Gdiplus::GdiplusShutdown(token_);
}

bool RecordingBadge::Open() {
    if (window_) return true;
    Gdiplus::GdiplusStartupInput input;
    if (!token_ && Gdiplus::GdiplusStartup(&token_, &input, nullptr) != Gdiplus::Ok) return false;
    window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW |
                              WS_EX_TRANSPARENT | WS_EX_TOPMOST, L"STATIC", L"", WS_POPUP,
                              0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    DWORD affinity = 0;
    if (window_ && (!SetWindowDisplayAffinity(window_, WDA_EXCLUDEFROMCAPTURE) ||
                    !GetWindowDisplayAffinity(window_, &affinity) || affinity != WDA_EXCLUDEFROMCAPTURE)) {
        DestroyWindow(window_);
        window_ = nullptr;
    }
    return window_ != nullptr;
}

void RecordingBadge::Start(bool alerts, bool dot) {
    alerts_=alerts;
    dot_=dot;
    Begin(false);
    if (!alerts_ && mode_==Mode::Start) {
        mode_=Mode::Dot;
        if (dot_) Draw(0,0);
        else ShowWindow(window_,SW_HIDE);
    }
}

void RecordingBadge::Startup(const std::string& shortcut) {
    shortcut_.assign(shortcut.begin(),shortcut.end());
    if (_wcsicmp(shortcut_.c_str(),L"none")==0 || shortcut_.empty()) shortcut_=L"Tray menu";
    Notify(Notice::Startup);
}

void RecordingBadge::Notify(Notice notice) {
    notice_ = notice;
    Begin(true);
}

void RecordingBadge::Begin(bool clip) {
    if (mode_ == Mode::Start || mode_ == Mode::Dot || !Open()) return;
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &info)) return;
    anchor_ = {info.rcMonitor.right, info.rcMonitor.top};
    SetWindowPos(window_, HWND_TOPMOST, anchor_.x-2, anchor_.y, 1, 1, SWP_NOACTIVATE);
    scale_ = std::clamp(GetDpiForWindow(window_) / 96.f, 1.f, 2.5f);
    mode_ = clip ? Mode::Clip : Mode::Start;
    holding_ = false;
    since_ = GetTickCount64();
    Tick();
}

bool RecordingBadge::SuspendClip() {
    if (mode_ != Mode::Clip) return false;
    ShowWindow(window_, SW_HIDE);
    mode_ = Mode::Hidden;
    return true;
}

void RecordingBadge::Dismiss() {
    if (window_) ShowWindow(window_, SW_HIDE);
    mode_ = Mode::Hidden;
}

void RecordingBadge::Stopping() {
    if (mode_ != Mode::Start && mode_ != Mode::Dot) return;
    mode_ = Mode::Saving;
    holding_ = false;
    since_ = GetTickCount64();
    if (dot_) Draw(0, 0);
    else ShowWindow(window_,SW_HIDE);
}

void RecordingBadge::Finish(bool ok) {
    if (mode_ != Mode::Start && mode_ != Mode::Dot && mode_ != Mode::Saving) return;
    if (ok && !alerts_) { Dismiss(); return; }
    mode_ = ok ? Mode::Saved : Mode::Failed;
    holding_ = false;
    since_ = GetTickCount64();
    Tick();
}

// The controller's message loop only wakes for animation frames or a hold deadline.
DWORD RecordingBadge::Tick() {
    const auto elapsed = GetTickCount64() - since_;
    if (mode_ == Mode::Saving) {
        if (elapsed < 30000) return static_cast<DWORD>(30000 - elapsed);
        ShowWindow(window_, SW_HIDE);
        mode_ = Mode::Hidden;
    }
    if (mode_ == Mode::Hidden || mode_ == Mode::Dot) return INFINITE;
    const bool start = mode_ == Mode::Start;
    auto ease = [](float t) { return t*t*(3.f-2.f*t); };
    if (elapsed < 220) {
        float u = 1.f - elapsed / 220.f;
        float progress = 1.f - u*u*u;
        const bool enter = start || mode_ == Mode::Clip;
        Draw(enter ? 1.f : progress, enter ? 1.f-progress : 0.f);
    } else if (elapsed < 1570) {
        if (!holding_) Draw(1, 0);
        holding_ = true;
        return static_cast<DWORD>(1570 - elapsed);
    } else if (elapsed < 1810) {
        float progress = ease((elapsed - 1570) / 240.f);
        Draw(start && dot_ ? 1.f-progress : 1.f, start && dot_ ? 0.f : progress);
    } else {
        mode_ = start ? Mode::Dot : Mode::Hidden;
        if (start && dot_) Draw(0, 0);
        else ShowWindow(window_, SW_HIDE);
        return INFINITE;
    }
    return 16;
}

void RecordingBadge::Draw(float expansion, float slide) {
    using namespace Gdiplus;
    const bool clip = mode_ == Mode::Clip;
    const bool game = clip && notice_ == Notice::GameReady;
    const bool replay = clip && (notice_ == Notice::ReplayOn || notice_ == Notice::ReplayOff);
    const bool shot = clip && (notice_ == Notice::ScreenshotSaved || notice_ == Notice::ScreenshotFailed);
    const bool failed = mode_ == Mode::Failed || (clip && (notice_ == Notice::ClipFailed ||
                        notice_ == Notice::ScreenshotFailed || notice_ == Notice::RecordingFailed));
    const wchar_t* label = failed ? L"Recording failed" : mode_ == Mode::Saved ? L"Recording saved" : L"Recording started";
    if (clip) {
        switch (notice_) {
        case Notice::Update: label = L"Update available"; break;
        case Notice::GameReady: label = L"Game Locked In"; break;
        case Notice::Startup: label = L"ReplayByte is on"; break;
        case Notice::ReplayOn: label = L"Replay On"; break;
        case Notice::ReplayOff: label = L"Replay Off"; break;
        case Notice::ClipSaved: label = L"Clip Saved"; break;
        case Notice::ClipFailed: label = L"Clip failed"; break;
        case Notice::ScreenshotSaved: label = L"Screenshot Saved"; break;
        case Notice::ScreenshotFailed: label = L"Screenshot failed"; break;
        case Notice::RecordingFailed: break;
        }
    }
    const bool startup = clip && notice_ == Notice::Startup;
    const float keyWidth = startup ? 20.f + 9.f * shortcut_.size() : 0.f;
    const float width = notice_==Notice::Update && clip ? 182.f : game ? 166.f : startup ? 184.f + keyWidth : shot ? 188.f : clip && notice_ != Notice::RecordingFailed ? 138.f : 182.f;
    const float w = 12 + (width-12)*expansion, h = 12 + 28*expansion;
    SIZE size{LONG(std::ceil(w*scale_)), LONG(std::ceil(h*scale_))};
    // Clip at the monitor edge so sliding out never crosses onto a second display.
    const int shift = int((size.cx + (clip ? 36 : 14)*scale_)*slide);
    POINT pos{anchor_.x - LONG((clip ? 36 : 14)*scale_) - size.cx + shift, anchor_.y + LONG(14*scale_)};
    size.cx = (std::min)(size.cx, anchor_.x-pos.x-LONG((clip ? 26 : 0)*scale_));
    if (size.cx < 1) return;
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), size.cx, -size.cy, 1, 32, BI_RGB};
    void* pixels = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return;
    HBITMAP dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!dib) { DeleteDC(dc); return; }
    auto old = SelectObject(dc, dib);
    {
        Bitmap image(size.cx, size.cy, 4*size.cx, PixelFormat32bppPARGB, static_cast<BYTE*>(pixels));
        Graphics g(&image);
        g.Clear(Color(0,0,0,0));
        g.ScaleTransform(scale_,scale_);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        GraphicsPath path;
        const float d = 12 + 5*expansion;
        path.AddArc(0.f,0.f,d,d,180.f,90.f);
        path.AddArc(w-d,0.f,d,d,270.f,90.f);
        path.AddArc(w-d,h-d,d,d,0.f,90.f);
        path.AddArc(0.f,h-d,d,d,90.f,90.f);
        path.CloseFigure();
        SolidBrush bg(Color(244,17,20,26));
        g.FillPath(&bg,&path);
        const float x = 6 + 15*expansion, y = h/2;
        const bool success = clip || mode_ == Mode::Saved;
        const Color accent = game ? Color(103,218,255) : failed ? Color(255,94,94) : replay ? Color(105,198,255)
                           : success ? Color(83,231,178) : Color(255,58,76);
        Pen ink(accent,1.9f);
        ink.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
        if (expansion > .5f) {
            Pen edge(Color(48,218,227,240),1.f);
            g.DrawPath(&edge,&path);
            const float lift = 5*(1-expansion+slide);
            Font font(L"Segoe UI Semibold",14.f,FontStyleRegular,UnitPixel);
            SolidBrush white(Color(BYTE(255*(expansion-.5f)*2),245,247,251));
            StringFormat format;
            format.SetLineAlignment(StringAlignmentCenter);
            format.SetFormatFlags(StringFormatFlagsNoWrap);
            g.DrawString(label,-1,&font,RectF(40+lift,0,w-43,h),&format,&white);
            if (startup) {
                const float left=w-keyWidth-9;
                SolidBrush keyBg(Color(255,42,47,58));
                g.FillRectangle(&keyBg,left,8.f,keyWidth,24.f);
                Font keyFont(L"Segoe UI",12.f,FontStyleBold,UnitPixel);
                format.SetAlignment(StringAlignmentCenter);
                g.DrawString(shortcut_.c_str(),-1,&keyFont,RectF(left,8.f,keyWidth,24.f),&format,&white);
            }
        }
        if (failed) {
            g.DrawLine(&ink,x-5,y-5,x+5,y+5);
            g.DrawLine(&ink,x-5,y+5,x+5,y-5);
        } else if (game) {
            const float r = 6.f + 3.f*slide;
            g.DrawEllipse(&ink,x-r,y-r,2*r,2*r);
            g.DrawLine(&ink,x-9,y,x-4,y);
            g.DrawLine(&ink,x+4,y,x+9,y);
            g.DrawLine(&ink,x,y-9,x,y-4);
            g.DrawLine(&ink,x,y+4,x,y+9);
        } else if (replay) {
            g.DrawArc(&ink,x-7,y-7,14.f,14.f,205.f+slide*60,285.f);
            g.DrawLine(&ink,x-7,y-3,x-7,y-8);
            g.DrawLine(&ink,x-7,y-3,x-2,y-3);
            if (notice_ == Notice::ReplayOff) g.DrawLine(&ink,x-6,y+6,x+6,y-6);
        } else if (success) {
            g.DrawLine(&ink,x-6,y,x-2,y+4);
            g.DrawLine(&ink,x-2,y+4,x+6,y-5);
        } else {
            SolidBrush icon(accent);
            g.FillEllipse(&icon,x-4,y-4,8.f,8.f);
            if (expansion>.6f) g.DrawArc(&ink,x-8,y-8,16.f,16.f,-90.f,320.f*expansion*(1-slide));
        }
    }
    POINT src{};
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    if (UpdateLayeredWindow(window_,nullptr,&pos,&size,dc,&src,0,&blend,ULW_ALPHA))
        ShowWindow(window_,SW_SHOWNOACTIVATE);
    SelectObject(dc,old);
    DeleteObject(dib);
    DeleteDC(dc);
}
}
