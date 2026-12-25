#include "common/capture/media_names.h"
#include "common/capture/game_name.h"
#include "frontend/ui/replaybyte_ui.h"

#include <dwmapi.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include "common/build_version.h"
#include <dxgi.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincodec.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <chrono>
#include "frontend/ui/media_popup.h"
#include <string_view>
#include <vector>

#include "common/ipc/shared_defs.h"
#include "frontend/tray/tray_resources.h"
#include "frontend/ui/ui_assets.h"
#include "frontend/ui/webview_host.h"

namespace ce::ui {
namespace {

constexpr wchar_t kOverlayClass[] = L"ReplayByteSideOverlayClass";
constexpr wchar_t kSnipClass[] = L"ReplayByteRegionSnipClass";
constexpr UINT_PTR kHideAnimTimerId = 1;
constexpr UINT_PTR kStateRefreshTimerId = 2;
constexpr UINT_PTR kOutsideClickTimerId = 3;
constexpr UINT kHideAnimTimeoutMs = 240;
constexpr UINT kStateRefreshMs = 1000;
constexpr UINT kOutsideClickPollMs = 45;

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

// Defined further down; the process-icon path needs them before that point.
std::string WideToUtf8(const std::wstring& w);
std::wstring Utf8ToWide(const std::string& s);

void EnableBorderlessGlass(HWND hwnd) {
    const MARGINS margins{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);
}

std::string EscapeJson(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (unsigned char ch : input) {
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", ch);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

std::string JsonField(const std::string& json, const char* key) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos)
        return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos)
        return {};
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t'))
        ++pos;
    if (pos >= json.size())
        return {};

    if (json[pos] == '"') {
        ++pos;
        std::string val;
        const auto appendCodePoint = [&val](uint32_t cp) {
            if (cp < 0x80) {
                val.push_back(static_cast<char>(cp));
            } else if (cp < 0x800) {
                val.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                val.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            } else if (cp < 0x10000) {
                val.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                val.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                val.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            } else {
                val.push_back(static_cast<char>(0xF0u | (cp >> 18)));
                val.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
                val.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                val.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
        };
        const auto readHex4 = [&](size_t at, uint32_t& out) {
            if (at + 4 > json.size())
                return false;
            out = 0;
            for (size_t i = 0; i < 4; ++i) {
                const char c = json[at + i];
                out <<= 4;
                if (c >= '0' && c <= '9')
                    out |= static_cast<uint32_t>(c - '0');
                else if (c >= 'a' && c <= 'f')
                    out |= static_cast<uint32_t>(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F')
                    out |= static_cast<uint32_t>(c - 'A' + 10);
                else
                    return false;
            }
            return true;
        };
        while (pos < json.size() && json[pos] != '"') {
            if (json[pos] == '\\' && pos + 1 < json.size()) {
                ++pos;
                switch (json[pos]) {
                    case '"': val.push_back('"'); break;
                    case '\\': val.push_back('\\'); break;
                    case '/': val.push_back('/'); break;
                    case 'b': val.push_back('\b'); break;
                    case 'f': val.push_back('\f'); break;
                    case 'n': val.push_back('\n'); break;
                    case 'r': val.push_back('\r'); break;
                    case 't': val.push_back('\t'); break;
                    case 'u': {
                        // WebView2 may escape non-ASCII as \uXXXX (with surrogate
                        // pairs); decode to UTF-8 instead of dropping the escape.
                        uint32_t cp = 0;
                        if (readHex4(pos + 1, cp)) {
                            pos += 4;
                            if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 < json.size() && json[pos + 1] == '\\' &&
                                json[pos + 2] == 'u') {
                                uint32_t low = 0;
                                if (readHex4(pos + 3, low) && low >= 0xDC00 && low <= 0xDFFF) {
                                    cp = 0x10000u + ((cp - 0xD800u) << 10) + (low - 0xDC00u);
                                    pos += 6;
                                }
                            }
                            appendCodePoint(cp);
                        }
                        break;
                    }
                    default: val.push_back(json[pos]); break;
                }
            } else {
                val.push_back(json[pos]);
            }
            ++pos;
        }
        return val;
    }

    size_t end = pos;
    while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != ' ')
        ++end;
    return json.substr(pos, end - pos);
}

std::string ReadSettingOr(const replaybyte::Runtime& rt, const char* sec, const char* key, const char* fallback) {
    std::string out;
    if (rt.setting(sec, key, out) && !out.empty())
        return out;
    return fallback;
}

bool ReadBoolOr(const replaybyte::Runtime& rt, const char* sec, const char* key, bool fallback) {
    std::string val = ReadSettingOr(rt, sec, key, fallback ? "true" : "false");
    for (char& c : val)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return val == "true" || val == "1" || val == "yes" || val == "on";
}

struct AdvancedField {
    const char* id;
    const char* section;
    const char* key;
    const char* fallback;
    const char* options;
};
constexpr AdvancedField kAdvancedFields[] = {
    {"recordAlerts","Notifications","recording","true","|false|true|"},
    {"recordDot","Notifications","dot","true","|false|true|"},
    {"replayAlerts","Notifications","replay","true","|false|true|"},
    {"clipAlerts","Notifications","clip","true","|false|true|"},
    {"shotAlerts","Notifications","screenshot","true","|false|true|"},
    {"sounds","Notifications","sounds","false","|false|true|"},
    {"minTray","Interface","minimize_to_tray","true","|false|true|"},
    {"nvPreset","NVENC","preset","p4","|p1|p2|p3|p4|p5|p6|p7|"},
    {"amfPreset","AMF","preset","balanced","|speed|balanced|quality|high_quality|"},
    {"systemGain","SystemAudio","volume_percent","100","percent"},
    {"micGain","Microphone","volume_percent","100","percent"},
    {"sysDevice","SystemAudio","device","@default","device"},
    {"micDevice","Microphone","device","@default","device"},
    {"sysTrack","SystemAudio","track","1","|1|2|3|4|"},
    {"micTrack","Microphone","track","1","|1|2|3|4|"},
    {"videosPath","Output","output_dir","%VIDEOS%\\ReplayByte","folder"},
    {"shotsPath","Output","screenshot_dir","%VIDEOS%\\ReplayByte\\Screenshots","folder"},
    {"perfWarnings", "DesktopOverlay", "performance_warnings", "false", "|false|true|"},
    {"encoder", "Video", "encoder", "auto", "|auto|h264_auto|hevc_auto|av1_auto|h264_qsv|hevc_qsv|av1_qsv|h264_nvenc|hevc_nvenc|av1_nvenc|h264_amf|hevc_amf|av1_amf|"},
    {"size", "VideoScaling", "output_resolution", "native", "|native|720p|1080p|1440p|2160p|"},
    {"fps", "Video", "fps", "original", "|original|24|30|60|90|120|144|240|"},
    {"rate", "Video", "rate_control", "VBR", "|VBR|CBR|"},
    {"br", "Video", "bitrate", "auto", "|auto|3Mbps|5Mbps|8Mbps|12Mbps|15Mbps|20Mbps|30Mbps|50Mbps|80Mbps|"},
    {"peak", "Video", "max_bitrate", "auto", "|auto|5Mbps|8Mbps|12Mbps|20Mbps|30Mbps|50Mbps|80Mbps|120Mbps|"},
    {"gop", "Video", "keyframe_interval", "2", "|2|1|3|4|5|"},
    {"bf", "Video", "b_frames", "0", "|0|1|2|3|4|"},
    {"depth", "Video", "bit_depth", "auto", "|auto|8|10|"},
    {"speed", "QuickSync", "preset", "veryfast", "|veryfast|faster|fast|medium|slow|slower|veryslow|"},
    {"container", "Output", "container", "mkv", "|mkv|mp4|"},
    {"audio", "Audio", "codec", "flac", "|flac|aac|opus|"},
    {"audioRate", "Audio", "bitrate", "320", "|320|128|160|192|256|"},
    {"priority", "Performance", "gpu_priority", "0", "|0|-2|-1|1|2|"},
    {"seconds", "Replay", "duration_seconds", "30", "|30|15|60|120|180|300|"},
    {"ram", "Replay", "max_memory_mb", "0", "|0|128|160|192|256|384|512|1024|"},
};

std::string NormalizeResolutionToken(std::string raw) {
    for (char& c : raw)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (raw == "4k" || raw == "2160p" || raw == "3840x2160")
        return "2160p";
    if (raw == "2k" || raw == "1440p" || raw == "2560x1440")
        return "1440p";
    if (raw == "1080p" || raw == "1920x1080")
        return "1080p";
    if (raw == "720p" || raw == "1280x720")
        return "720p";
    return "native";
}

bool IsAutoToken(std::string raw) {
    for (char& c : raw)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return raw.empty() || raw == "auto" || raw == "smart";
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    }
    return true;
}

// ---- Target-window preview (lightweight: one frame on demand, 320px JPEG) ----
// The preview is a confirmation aid only: it never starts a capture session and
// adds no per-frame cost to recording. PrintWindow is tried first (works even
// when the game window is partially covered); a near-black result (typical for
// exclusive-fullscreen DirectX) falls back to a screen BitBlt of the client
// rect, and if that is also black no preview is shown.
struct PreviewWindowSearch {
    DWORD pid = 0;
    HWND best = nullptr;
    LONG bestArea = 0;
};

BOOL CALLBACK FindPreviewWindowProc(HWND hwnd, LPARAM lParam) {
    auto* search = reinterpret_cast<PreviewWindowSearch*>(lParam);
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr)
        return TRUE;
    // A minimized window renders nothing (its rect sits at -32000,-32000),
    // so capturing it only yields black frames; skip it.
    if (IsIconic(hwnd))
        return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != search->pid)
        return TRUE;
    RECT rect{};
    if (!GetWindowRect(hwnd, &rect))
        return TRUE;
    const LONG area = (rect.right - rect.left) * (rect.bottom - rect.top);
    if (area > search->bestArea && rect.right > rect.left && rect.bottom > rect.top) {
        search->bestArea = area;
        search->best = hwnd;
    }
    return TRUE;
}

bool CaptureWindowBgra(HWND hwnd, bool viaPrintWindow, std::vector<uint8_t>& out, int& width, int& height) {
    RECT client{};
    if (!GetClientRect(hwnd, &client) || client.right <= client.left || client.bottom <= client.top)
        return false;
    width = static_cast<int>(client.right - client.left);
    height = static_cast<int>(client.bottom - client.top);
    if (width < 16 || height < 16 || width > 8192 || height > 8192)
        return false;

    HDC screenDc = GetDC(nullptr);
    if (!screenDc)
        return false;
    HDC memDc = CreateCompatibleDC(screenDc);
    if (!memDc) {
        ReleaseDC(nullptr, screenDc);
        return false;
    }
    HBITMAP bitmap = CreateCompatibleBitmap(screenDc, width, height);
    if (!bitmap) {
        DeleteDC(memDc);
        ReleaseDC(nullptr, screenDc);
        return false;
    }
    HGDIOBJ previous = SelectObject(memDc, bitmap);
    bool painted = false;
    if (viaPrintWindow) {
        painted = PrintWindow(hwnd, memDc, PW_CLIENTONLY | PW_RENDERFULLCONTENT) != FALSE;
    } else {
        POINT origin{client.left, client.top};
        ClientToScreen(hwnd, &origin);
        painted = BitBlt(memDc, 0, 0, width, height, screenDc, origin.x, origin.y, SRCCOPY) != FALSE;
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;  // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    out.assign(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u, 0);
    const int lines = GetDIBits(memDc, bitmap, 0, static_cast<UINT>(height), out.data(), &info, DIB_RGB_COLORS);
    SelectObject(memDc, previous);
    DeleteObject(bitmap);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);
    return painted && lines == height;
}

double AverageSampledLuminance(const std::vector<uint8_t>& bgra) {
    if (bgra.empty())
        return 0.0;
    uint64_t sum = 0;
    uint64_t count = 0;
    for (size_t i = 0; i + 3 < bgra.size(); i += 64) {  // every 16th pixel
        sum += static_cast<uint64_t>(bgra[i]) + bgra[i + 1] + bgra[i + 2];
        ++count;
    }
    return count == 0 ? 0.0 : static_cast<double>(sum) / (static_cast<double>(count) * 3.0);
}

std::string Base64EncodeBytes(const uint8_t* data, size_t size) {
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((size + 2) / 3) * 4);
    for (size_t i = 0; i < size; i += 3) {
        const size_t remaining = size - i;
        uint32_t triple = static_cast<uint32_t>(data[i]) << 16;
        if (remaining > 1)
            triple |= static_cast<uint32_t>(data[i + 1]) << 8;
        if (remaining > 2)
            triple |= data[i + 2];
        out += kAlphabet[(triple >> 18) & 0x3Fu];
        out += kAlphabet[(triple >> 12) & 0x3Fu];
        out += remaining > 1 ? kAlphabet[(triple >> 6) & 0x3Fu] : '=';
        out += remaining > 2 ? kAlphabet[triple & 0x3Fu] : '=';
    }
    return out;
}

std::string EncodeBgraAsJpegDataUri(const std::vector<uint8_t>& bgra, int width, int height) {
    // Downscale to at most 320px wide (nearest neighbour is plenty for a
    // confirmation thumbnail and keeps this path's cost negligible).
    constexpr int kMaxPreviewWidth = 320;
    int outWidth = width;
    int outHeight = height;
    std::vector<uint8_t> pixels = bgra;
    if (width > kMaxPreviewWidth) {
        outWidth = kMaxPreviewWidth;
        outHeight = std::max(1, height * kMaxPreviewWidth / width);
        pixels.assign(static_cast<size_t>(outWidth) * static_cast<size_t>(outHeight) * 4u, 0);
        for (int y = 0; y < outHeight; ++y) {
            const int srcY = y * height / outHeight;
            for (int x = 0; x < outWidth; ++x) {
                const int srcX = x * width / outWidth;
                const size_t src = (static_cast<size_t>(srcY) * static_cast<size_t>(width) + srcX) * 4u;
                const size_t dst = (static_cast<size_t>(y) * static_cast<size_t>(outWidth) + x) * 4u;
                pixels[dst] = bgra[src];
                pixels[dst + 1] = bgra[src + 1];
                pixels[dst + 2] = bgra[src + 2];
                pixels[dst + 3] = 255;
            }
        }
    }

    const HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE)
        return {};

    IWICImagingFactory* factory = nullptr;
    IStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* options = nullptr;
    HGLOBAL global = nullptr;
    std::string dataUri;
    do {
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
            break;
        global = GlobalAlloc(GMEM_MOVEABLE, 0);
        if (!global || FAILED(CreateStreamOnHGlobal(global, FALSE, &stream)))
            break;
        if (FAILED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder)))
            break;
        if (FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache)))
            break;
        // The options bag is an OUT parameter of CreateNewFrame and must be
        // handed to Initialize (passing nullptr here made every encode fail,
        // which is why previews came up empty). Mirrors screenshot_encoding.
        if (FAILED(encoder->CreateNewFrame(&frame, &options)))
            break;
        if (FAILED(frame->Initialize(options)))
            break;
        if (FAILED(frame->SetSize(static_cast<UINT>(outWidth), static_cast<UINT>(outHeight))))
            break;
        WICPixelFormatGUID pixelFormat = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(frame->SetPixelFormat(&pixelFormat)))
            break;
        // The JPEG encoder does not support 32bpp BGRA: SetPixelFormat returns
        // the closest format it accepts (24bpp BGR). Rejecting that made every
        // preview encode fail (PNG screenshots keep BGRA, so the same check is
        // fine there). Accept what WIC picked and convert when needed.
        const UINT pitch = static_cast<UINT>(outWidth) * 4u;
        if (pixelFormat == GUID_WICPixelFormat32bppBGRA) {
            if (FAILED(frame->WritePixels(static_cast<UINT>(outHeight), pitch,
                                          static_cast<UINT>(pixels.size()), pixels.data())))
                break;
        } else if (pixelFormat == GUID_WICPixelFormat24bppBGR) {
            std::vector<uint8_t> bgr(static_cast<size_t>(outWidth) * static_cast<size_t>(outHeight) * 3u, 0);
            for (int y = 0; y < outHeight; ++y) {
                for (int x = 0; x < outWidth; ++x) {
                    const size_t src = (static_cast<size_t>(y) * outWidth + x) * 4u;
                    const size_t dst = (static_cast<size_t>(y) * outWidth + x) * 3u;
                    bgr[dst] = pixels[src];
                    bgr[dst + 1] = pixels[src + 1];
                    bgr[dst + 2] = pixels[src + 2];
                }
            }
            if (FAILED(frame->WritePixels(static_cast<UINT>(outHeight), static_cast<UINT>(outWidth) * 3u,
                                          static_cast<UINT>(bgr.size()), bgr.data())))
                break;
        } else {
            break;  // encoder picked an unexpected format: no preview this tick
        }
        if (FAILED(frame->Commit()) || FAILED(encoder->Commit()))
            break;
        HGLOBAL written = nullptr;
        if (FAILED(GetHGlobalFromStream(stream, &written)) || !written)
            break;
        const SIZE_T size = GlobalSize(written);
        const void* locked = GlobalLock(written);
        if (locked && size > 0) {
            dataUri = "data:image/jpeg;base64," +
                      Base64EncodeBytes(static_cast<const uint8_t*>(locked), size);
        }
        if (locked)
            GlobalUnlock(written);
    } while (false);

    if (options)
        options->Release();
    if (frame)
        frame->Release();
    if (encoder)
        encoder->Release();
    if (stream)
        stream->Release();
    if (factory)
        factory->Release();
    if (global)
        GlobalFree(global);
    return dataUri;
}

std::string CaptureProcessPreviewDataUri(uint32_t pid) {
    if (pid == 0)
        return {};
    PreviewWindowSearch search;
    search.pid = pid;
    EnumWindows(FindPreviewWindowProc, reinterpret_cast<LPARAM>(&search));
    if (!search.best)
        return {};
    std::vector<uint8_t> bgra;
    int width = 0;
    int height = 0;
    if (!CaptureWindowBgra(search.best, true, bgra, width, height))
        return {};
    const double printLuminance = AverageSampledLuminance(bgra);
    if (printLuminance < 6.0) {
        // PrintWindow came back black (common for hardware-accelerated games):
        // try copying what is actually on screen inside the client rect.
        std::vector<uint8_t> screenBgra;
        int screenW = 0;
        int screenH = 0;
        const bool screenOk = CaptureWindowBgra(search.best, false, screenBgra, screenW, screenH);
        const double screenLuminance = screenOk ? AverageSampledLuminance(screenBgra) : 0.0;
        if (screenOk && screenLuminance >= 1.5) {
            bgra = std::move(screenBgra);
            width = screenW;
            height = screenH;
        } else if (printLuminance < 1.5) {
            return {};  // genuinely black from both routes: no preview frame
        }
        // else: very dark scene (night/dark game) — keep the PrintWindow frame
    }
    return EncodeBgraAsJpegDataUri(bgra, width, height);
}

// Small RGBA images (process icons) encode far better as PNG: crisp at 16 px
// and lossless, which is what makes them look like Task Manager's icons.
std::string EncodeRgbaAsPngDataUri(const std::vector<uint8_t>& rgba, int width, int height) {
    if (rgba.empty() || width <= 0 || height <= 0)
        return {};
    const HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE)
        return {};

    IWICImagingFactory* factory = nullptr;
    IStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* options = nullptr;
    HGLOBAL global = nullptr;
    std::string dataUri;
    do {
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))))
            break;
        global = GlobalAlloc(GMEM_MOVEABLE, 0);
        if (!global || FAILED(CreateStreamOnHGlobal(global, FALSE, &stream)))
            break;
        if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)))
            break;
        if (FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache)))
            break;
        if (FAILED(encoder->CreateNewFrame(&frame, &options)))
            break;
        if (FAILED(frame->Initialize(options)))
            break;
        if (FAILED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height))))
            break;
        WICPixelFormatGUID pixelFormat = GUID_WICPixelFormat32bppRGBA;
        if (FAILED(frame->SetPixelFormat(&pixelFormat)) || pixelFormat != GUID_WICPixelFormat32bppRGBA)
            break;
        const UINT pitch = static_cast<UINT>(width) * 4u;
        if (FAILED(frame->WritePixels(static_cast<UINT>(height), pitch, static_cast<UINT>(rgba.size()),
                                      const_cast<BYTE*>(rgba.data()))))
            break;
        if (FAILED(frame->Commit()) || FAILED(encoder->Commit()))
            break;
        HGLOBAL written = nullptr;
        if (FAILED(GetHGlobalFromStream(stream, &written)) || !written)
            break;
        const SIZE_T size = GlobalSize(written);
        const void* locked = GlobalLock(written);
        if (locked && size > 0)
            dataUri = "data:image/png;base64," + Base64EncodeBytes(static_cast<const uint8_t*>(locked), size);
        if (locked)
            GlobalUnlock(written);
    } while (false);

    if (options)
        options->Release();
    if (frame)
        frame->Release();
    if (encoder)
        encoder->Release();
    if (stream)
        stream->Release();
    if (factory)
        factory->Release();
    if (global)
        GlobalFree(global);
    return dataUri;
}

// Resolves the executable behind a pid through the documented image-name query
// so the shell can hand back the very icon Explorer and Task Manager display.
std::string QueryProcessImagePath(uint32_t pid) {
    if (pid == 0)
        return {};
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return {};
    std::wstring path(32768, L'\0');
    DWORD size = static_cast<DWORD>(path.size());
    std::string narrow;
    if (QueryFullProcessImageNameW(process, 0, path.data(), &size) && size > 0) {
        path.resize(size);
        narrow = WideToUtf8(path);
    }
    CloseHandle(process);
    return narrow;
}

std::string EncodeShellIconDataUri(HICON icon) {
    if (!icon)
        return {};
    const int extent = 32;  // large icon size: crisp when scaled to 16 px
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = extent;
    bmi.bmiHeader.biHeight = -extent;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits)
        return {};
    HDC dc = CreateCompatibleDC(nullptr);
    std::string dataUri;
    if (dc) {
        HGDIOBJ previous = SelectObject(dc, dib);
        DrawIconEx(dc, 0, 0, icon, extent, extent, 0, nullptr, DI_NORMAL);
        SelectObject(dc, previous);
        const auto* pixels = static_cast<const uint8_t*>(bits);
        std::vector<uint8_t> rgba(static_cast<size_t>(extent) * static_cast<size_t>(extent) * 4u, 0);
        for (size_t i = 0; i < rgba.size(); i += 4) {
            rgba[i] = pixels[i + 2];
            rgba[i + 1] = pixels[i + 1];
            rgba[i + 2] = pixels[i];
            rgba[i + 3] = pixels[i + 3];
        }
        dataUri = EncodeRgbaAsPngDataUri(rgba, extent, extent);
        DeleteDC(dc);
    }
    DeleteObject(dib);
    return dataUri;
}

// Japanese apps ship 256 px icons: the 32 px variant keeps the list identical
// to Task Manager. Falls back to the path-based shell icon when a process image
// cannot be opened (protected/elevated targets).
std::string ShellIconDataUriForProcess(uint32_t pid, const std::string& exeName) {
    SHFILEINFOW info{};
    int largeIconSize = 32;
    int smallIconSize = 16;
    using GetIconSizesForDpiFn = HRESULT(WINAPI*)(UINT, int*, int*);
    static GetIconSizesForDpiFn getIconSizesForDpi = []() -> GetIconSizesForDpiFn {
        HMODULE shell32 = LoadLibraryExW(L"shell32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!shell32)
            return nullptr;
        return reinterpret_cast<GetIconSizesForDpiFn>(
            reinterpret_cast<void*>(GetProcAddress(shell32, "GetIconSizesForDpi")));
    }();
    if (getIconSizesForDpi)
        (void)getIconSizesForDpi(96, &smallIconSize, &largeIconSize);
    largeIconSize = std::clamp(largeIconSize, 16, 64);
    (void)smallIconSize;

    std::string imagePath = QueryProcessImagePath(pid);
    if (!imagePath.empty()) {
        const std::wstring widePath = Utf8ToWide(imagePath);
        if (!widePath.empty() &&
            SHGetFileInfoW(widePath.c_str(), 0, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON)) {
            if (info.hIcon) {
                std::string uri = EncodeShellIconDataUri(info.hIcon);
                DestroyIcon(info.hIcon);
                if (!uri.empty())
                    return uri;
            }
        }
    }
    if (!exeName.empty()) {
        // A bare exe name would be resolved against the current directory, so it
        // could pick up an unrelated file. Only use it when it names a real path
        // we failed to open above.
        const std::wstring wideExe = Utf8ToWide(exeName);
        if (wideExe.find_first_of(L"\\/") != std::wstring::npos &&
            SHGetFileInfoW(wideExe.c_str(), 0, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON)) {
            if (info.hIcon) {
                std::string uri = EncodeShellIconDataUri(info.hIcon);
                DestroyIcon(info.hIcon);
                if (!uri.empty())
                    return uri;
            }
        }
    }
    // Last resort: the generic application icon, never an empty gap.
    if (SHGetFileInfoW(L"x.exe", FILE_ATTRIBUTE_NORMAL, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON)) {
        if (info.hIcon) {
            std::string uri = EncodeShellIconDataUri(info.hIcon);
            DestroyIcon(info.hIcon);
            return uri;
        }
    }
    return {};
}

// Cached per-pid icon lookup. The candidate list is rebuilt on every state
// publish, so the cache is keyed by pid + exe and pruned to the live list; only
// genuinely new processes pay for icon extraction and PNG encoding.
std::vector<ProcessIconEntry> ResolveProcessIconDataUris(std::vector<ProcessIconEntry>& cache,
                                                         const std::vector<ce_game_info_t>& processes) {
    std::vector<ProcessIconEntry> resolved;
    resolved.reserve(processes.size());
    std::vector<ProcessIconEntry> nextCache;
    nextCache.reserve(cache.size());
    for (const auto& p : processes) {
        const std::string exe(p.exe_name);
        const auto hit = std::find_if(cache.begin(), cache.end(), [&](const ProcessIconEntry& entry) {
            return entry.pid == p.pid && EqualsIgnoreCase(entry.exe, exe);
        });
        if (hit != cache.end()) {
            nextCache.push_back(*hit);
            resolved.push_back(*hit);
            continue;
        }
        ProcessIconEntry entry{p.pid, exe, ShellIconDataUriForProcess(p.pid, exe)};
        nextCache.push_back(entry);
        resolved.push_back(std::move(entry));
    }
    cache = std::move(nextCache);
    return resolved;
}

std::string NormalizeFpsToken(std::string raw) {
    size_t start = 0;
    while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start])))
        ++start;
    size_t end = raw.size();
    while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1])))
        --end;
    raw = raw.substr(start, end - start);
    for (char& c : raw)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (raw.empty() || raw == "original" || raw == "native" || raw == "0")
        return "original";
    return raw;
}

std::string NormalizeQualityPresetToken(std::string raw) {
    for (char& c : raw)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (raw.empty() || raw == "max" || raw == "original")
        return "original";
    if (raw == "high" || raw == "balanced" || raw == "fast")
        return raw;
    return "original";
}

int ExtractMbps(std::string raw, int fallback) {
    if (IsAutoToken(raw))
        return fallback;
    for (char& c : raw)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    int n = 0;
    try {
        n = std::stoi(raw);
    } catch (...) {
        return fallback;
    }
    if (raw.find("kbps") != std::string::npos)
        n /= 1000;
    return std::clamp(n, 10, 250);
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty())
        return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty())
        return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0)
        return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string DetectPrimaryGpuName() {
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) || !factory) {
        return "Hardware GPU";
    }
    std::string name = "Hardware GPU";
    IDXGIAdapter1* adapter = nullptr;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        if (!adapter)
            continue;
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
            std::string candidate = WideToUtf8(desc.Description);
            if (!candidate.empty()) {
                name = std::move(candidate);
                adapter->Release();
                break;
            }
        }
        adapter->Release();
        adapter = nullptr;
    }
    factory->Release();
    return name;
}

std::filesystem::path ResolveCapturesFolder(const replaybyte::Runtime& rt, bool shots = false, bool legacy = false) {
    std::string dir = ReadSettingOr(rt, "Output", shots ? "screenshot_dir" : "output_dir", "");
    std::wstring wdir = Utf8ToWide(dir);
    if (wdir.empty())
        wdir = shots ? L"%VIDEOS%\\ReplayByte\\Screenshots" : L"%VIDEOS%\\ReplayByte";

    // Only include the former default when the corresponding new default is selected.
    if (legacy) {
        const auto expected=shots?L"%VIDEOS%\\ReplayByte\\Screenshots":L"%VIDEOS%\\ReplayByte";
        if (_wcsicmp(wdir.c_str(),expected)) return {};
        wdir=shots?L"%VIDEOS%\\ReplayByte\\Screenshots":L"%VIDEOS%\\ReplayByte";
    }
    wchar_t* videos = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &videos)) && videos) {
        size_t pos = 0;
        while ((pos = wdir.find(L"%VIDEOS%", pos)) != std::wstring::npos) {
            wdir.replace(pos, 8, videos);
        }
        CoTaskMemFree(videos);
    }
    wchar_t expanded[MAX_PATH]{};
    ExpandEnvironmentStringsW(wdir.c_str(), expanded, MAX_PATH);
    return std::filesystem::path(expanded);
}

bool IsImage(const std::filesystem::path& ext) {
    for (auto e : {L".png",L".jpg",L".jpeg",L".bmp",L".avif",L".webp"})
        if (!_wcsicmp(ext.c_str(),e)) return true;
    return false;
}

bool IsVideoFileExtension(const std::filesystem::path& ext) {
    std::string e = WideToUtf8(ext.wstring());
    for (char& c : e)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e == ".mkv" || e == ".mp4" || e == ".mov" || e == ".avi" || e == ".webm";
}

std::string FormatFileSize(uint64_t bytes) {
    char buf[32]{};
    if (bytes >= 1024ull * 1024ull * 1024ull) {
        snprintf(buf, sizeof(buf), "%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= 1024ull * 1024ull) {
        snprintf(buf, sizeof(buf), "%.0f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else {
        snprintf(buf, sizeof(buf), "%llu KB", static_cast<unsigned long long>((bytes + 1023ull) / 1024ull));
    }
    return buf;
}

bool ResolveSafeClipPath(const replaybyte::Runtime& rt, const std::string& filenameUtf8, std::filesystem::path& outPath, const std::string& folder="videos") {
    if (filenameUtf8.empty() || filenameUtf8.find('/') != std::string::npos ||
        filenameUtf8.find('\\') != std::string::npos) {
        return false;
    }
    const std::wstring wname = Utf8ToWide(filenameUtf8);
    if (wname.empty() || wname == L"." || wname == L"..")
        return false;
    // The name must be a single leaf segment ("a..b.mkv" is fine, ".." traversal is not).
    const std::filesystem::path leaf(wname);
    if (leaf.filename().wstring() != wname)
        return false;
    const auto split=folder.find('/');
    const auto kind=folder.substr(0,split);
    if(kind!="videos" && kind!="shots" && kind!="oldvideos" && kind!="oldshots") return false;
    auto root=ResolveCapturesFolder(rt,kind=="shots" || kind=="oldshots",kind.starts_with("old"));
    if(split!=std::string::npos) {
        const auto sub=Utf8ToWide(folder.substr(split+1));
        if(root.empty() || sub.empty() || sub.front()==L'.' || sub.back()==L'.' || sub.back()==L' ' ||
           sub.find_first_of(L"/\\:")!=std::wstring::npos || sub.find(L'\0')!=std::wstring::npos) return false;
        root/=sub;
        if(GetFileAttributesW(root.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) return false;
    }
    if (root.empty()) return false;
    std::filesystem::path candidate = root / wname;
    if (wname.find(L':') != std::wstring::npos ||
        (GetFileAttributesW(candidate.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(candidate, ec) || (!IsVideoFileExtension(candidate.extension()) && !IsImage(candidate.extension())))
        return false;
    outPath = std::move(candidate);
    return true;
}

// Query active endpoints only when opening Audio. Store names as expected by WASAPI capture.
std::string EndpointList(EDataFlow flow) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDeviceCollection> devices;
    UINT count = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&enumerator))) ||
        FAILED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &devices)) ||
        FAILED(devices->GetCount(&count))) return "[]";
    std::string list = "[";
    for (UINT i=0; i<count; ++i) {
        ComPtr<IMMDevice> endpoint;
        ComPtr<IPropertyStore> props;
        if (FAILED(devices->Item(i,&endpoint)) || FAILED(endpoint->OpenPropertyStore(STGM_READ,&props))) continue;
        PROPVARIANT name{};
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName,&name)) && name.vt==VT_LPWSTR && name.pwszVal) {
            if (list.size()>1) list += ",";
            list += "\"" + EscapeJson(WideToUtf8(name.pwszVal)) + "\"";
        }
        PropVariantClear(&name);
    }
    return list + "]";
}

std::string BrowseForExecutable(HWND owner, bool folder=false) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))) || !dlg)
        return {};
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
        dlg->SetOptions(opts | (folder ? FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM : FOS_FILEMUSTEXIST) | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
    }
    const COMDLG_FILTERSPEC filter[] = {{L"Executable Files (*.exe)", L"*.exe"}};
    if (!folder) {
        dlg->SetFileTypes(1, filter);
        dlg->SetDefaultExtension(L"exe");
    }
    std::string picked;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item)) && item) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                picked = WideToUtf8(path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    return picked;
}

struct LiveSharedTelemetry {
    bool paused = false;
    uint32_t smartBitrateMbps = 0;
};

LiveSharedTelemetry ReadLiveSharedTelemetry() {
    LiveSharedTelemetry out;
    HANDLE hDisc = OpenFileMappingW(FILE_MAP_READ, FALSE, SHARED_MEM_DISCOVERY);
    if (!hDisc)
        return out;
    auto* disc = static_cast<DiscoveryInfo*>(MapViewOfFile(hDisc, FILE_MAP_READ, 0, 0, sizeof(DiscoveryInfo)));
    uint32_t pid = 0;
    if (disc && ValidateDiscoveryInfo(disc)) {
        pid = disc->GetInjectPid();
    }
    if (disc)
        UnmapViewOfFile(disc);
    CloseHandle(hDisc);
    if (pid == 0)
        return out;

    wchar_t name[64]{};
    GenerateSharedMemName(name, std::size(name), pid);
    HANDLE hMap = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
    if (!hMap)
        return out;
    auto* shm = static_cast<SharedMemoryLayout*>(MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, sizeof(SharedMemoryLayout)));
    if (shm && ValidateSharedMemory(shm) && shm->GetVersion() == SHARED_MEMORY_VERSION) {
        out.paused = shm->runtimeState.recordingPaused.load(std::memory_order_acquire) != 0;
        out.smartBitrateMbps = shm->runtimeState.activeSmartBitrateMbps.load(std::memory_order_acquire);
    }
    if (shm)
        UnmapViewOfFile(shm);
    CloseHandle(hMap);
    return out;
}

struct SnipSessionState {
    int vx = 0;
    int vy = 0;
    int vw = 0;
    int vh = 0;
    HDC memBgDc = nullptr;
    HBITMAP memBgBm = nullptr;
    HDC memDimDc = nullptr;
    HBITMAP memDimBm = nullptr;
    bool dragging = false;
    POINT startPt{};
    POINT curPt{};
    RECT result{};
    bool accepted = false;
    bool closed = false;
};

RECT NormalizedRect(POINT a, POINT b, int maxW, int maxH) {
    RECT r{};
    r.left = std::clamp(static_cast<int>((std::min)(a.x, b.x)), 0, maxW);
    r.right = std::clamp(static_cast<int>((std::max)(a.x, b.x)), 0, maxW);
    r.top = std::clamp(static_cast<int>((std::min)(a.y, b.y)), 0, maxH);
    r.bottom = std::clamp(static_cast<int>((std::max)(a.y, b.y)), 0, maxH);
    return r;
}

}

struct ReplayByteUi::AudioMeters {
    using Meter=Microsoft::WRL::ComPtr<IAudioMeterInformation>;
    Meter system, mic;
    static Meter Open(EDataFlow flow,const std::string& selected) {
        using Microsoft::WRL::ComPtr;
        ComPtr<IMMDeviceEnumerator> devices;
        ComPtr<IMMDevice> device;
        Meter meter;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&devices)))) return {};
        if (selected.empty() || selected=="@default") {
            if (FAILED(devices->GetDefaultAudioEndpoint(flow,eConsole,&device))) return {};
        } else {
            ComPtr<IMMDeviceCollection> list;
            UINT count=0;
            if (FAILED(devices->EnumAudioEndpoints(flow,DEVICE_STATE_ACTIVE,&list)) ||
                FAILED(list->GetCount(&count))) return {};
            for (UINT i=0;i<count;++i) {
                ComPtr<IMMDevice> item;
                ComPtr<IPropertyStore> props;
                if (FAILED(list->Item(i,&item)) || FAILED(item->OpenPropertyStore(STGM_READ,&props))) continue;
                PROPVARIANT name{};
                const bool match=SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName,&name)) &&
                    name.vt==VT_LPWSTR && name.pwszVal && selected==WideToUtf8(name.pwszVal);
                PropVariantClear(&name);
                if (match) { device=item; break; }
            }
        }
        if (device) device->Activate(__uuidof(IAudioMeterInformation),CLSCTX_ALL,nullptr,
                                     reinterpret_cast<void**>(meter.GetAddressOf()));
        return meter;
    }
    static float Peak(const Meter& meter) {
        float value=0;
        return meter && SUCCEEDED(meter->GetPeakValue(&value)) ? value : -1.f;
    }
};
void ReplayByteUi::StopMeters() {
    if (overlayHwnd_) KillTimer(overlayHwnd_,92);
    meters_.reset();
}

ReplayByteUi::ReplayByteUi(HINSTANCE hInstance, replaybyte::Runtime& runtime, Callbacks callbacks)
    : hInstance_(hInstance), runtime_(runtime), callbacks_(std::move(callbacks)), gpuName_(DetectPrimaryGpuName()) {}

ReplayByteUi::~ReplayByteUi() {
    Shutdown();
}

bool ReplayByteUi::RegisterWindowClasses() {
    HICON appIcon =
        static_cast<HICON>(LoadImageW(hInstance_, MAKEINTRESOURCEW(IDI_ICON_IDLE), IMAGE_ICON, 0, 0,
                                      LR_DEFAULTSIZE | LR_SHARED));

    WNDCLASSEXW ovWc{};
    ovWc.cbSize = sizeof(ovWc);
    ovWc.style = CS_HREDRAW | CS_VREDRAW;
    ovWc.lpfnWndProc = OverlayWndProc;
    ovWc.hInstance = hInstance_;
    ovWc.hIcon = appIcon;
    ovWc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    ovWc.hbrBackground = nullptr;
    ovWc.lpszClassName = kOverlayClass;
    RegisterClassExW(&ovWc);

    WNDCLASSEXW snipWc{};
    snipWc.cbSize = sizeof(snipWc);
    snipWc.style = CS_HREDRAW | CS_VREDRAW;
    snipWc.lpfnWndProc = SnipWndProc;
    snipWc.hInstance = hInstance_;
    snipWc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    snipWc.hbrBackground = nullptr;
    snipWc.lpszClassName = kSnipClass;
    RegisterClassExW(&snipWc);
    return true;
}

bool ReplayByteUi::CreateSideOverlayWindow() {
    overlayHwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kOverlayClass, L"ReplayByte",
        WS_POPUP | WS_CLIPCHILDREN,
        0, 0, 404, 760,
        nullptr, nullptr, hInstance_, this);
    if (!overlayHwnd_)
        return false;
    EnableBorderlessGlass(overlayHwnd_);
    SetWindowDisplayAffinity(overlayHwnd_, WDA_EXCLUDEFROMCAPTURE);
    RefreshRecentRecordings();
    overlayWebView_ = std::make_unique<WebViewHost>();
    overlayWebView_->Initialize(overlayHwnd_, GetSideOverlayHtml(), true,
        [this](const std::string& msg) { HandleWebCommand(msg); },
        [this]() {
            if (overlayWebView_ && IsOverlayVisible())
                overlayWebView_->ExecuteScript(L"window.__gfSetOpen && window.__gfSetOpen(true);");
            SyncFromRuntime();
        });
    return true;
}

bool ReplayByteUi::Initialize(bool showOverlayInitially) {
    LoadReplayRules();
    RegisterWindowClasses();
    if (!CreateSideOverlayWindow())
        return false;
    if (showOverlayInitially)
        ShowSideOverlay();
    else
        FinishHideSideOverlay();
    return true;
}

void ReplayByteUi::Shutdown() {
    CloseMediaPopup();
    (void)gpuName_;
    shuttingDown_ = true;
    (void)runtime_.setHotkeyCaptureActive(false);
    if (overlayHwnd_) {
        KillTimer(overlayHwnd_, kHideAnimTimerId);
        KillTimer(overlayHwnd_, kStateRefreshTimerId);
        KillTimer(overlayHwnd_, kOutsideClickTimerId);
    }
    overlayWebView_.reset();
    if (overlayHwnd_) {
        DestroyWindow(overlayHwnd_);
        overlayHwnd_ = nullptr;
    }
}

void ReplayByteUi::OpenFromTray(bool settings) {
    trayPage_=settings?"settings":"home";
    if (!IsOverlayVisible()) ShowSideOverlay();
    else SyncFromRuntime();
}

void ReplayByteUi::OpenRecordings() {
    HandleWebCommand(R"({"cmd":"open_captures_folder"})");
}

void ReplayByteUi::RefreshGeneral() {
    if (IsOverlayVisible()) HandleWebCommand(R"({"cmd":"settings_info","page":"general"})");
}

void ReplayByteUi::ShowSideOverlay() {
    if (!overlayHwnd_ && !CreateSideOverlayWindow())
        return;
    KillTimer(overlayHwnd_, kHideAnimTimerId);

    animClosing_ = false;
    overlayShownAtMs_ = GetTickCount64();
    outsideMouseWasDown_ =
        ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000) != 0;
    HWND fg = GetForegroundWindow();
    if (fg && fg != overlayHwnd_)
        previousForeground_ = fg;
    // The drawer takes foreground when clicked. Preserve the window from Alt+Z.
    SetPropW(overlayHwnd_, L"ReplayByte.FocusBeforeDrawer", previousForeground_);

    if (overlayWebView_)
        overlayWebView_->SetVisible(true);

    HMONITOR mon = MonitorFromWindow(previousForeground_ ? previousForeground_ : overlayHwnd_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) {
        const RECT r = mi.rcMonitor;
        const int w = 404;
        const int h = static_cast<int>(r.bottom - r.top);
        const int x = static_cast<int>(r.left);
        const int y = static_cast<int>(r.top);
        SetWindowPos(overlayHwnd_, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    } else {
        ShowWindow(overlayHwnd_, SW_SHOWNOACTIVATE);
    }
    SetTimer(overlayHwnd_, kStateRefreshTimerId, kStateRefreshMs, nullptr);
    SetTimer(overlayHwnd_, kOutsideClickTimerId, kOutsideClickPollMs, nullptr);
    if (overlayWebView_)
        overlayWebView_->ExecuteScript(L"window.__gfSetOpen && window.__gfSetOpen(true);");
    RefreshRecentRecordings();
    SyncFromRuntime();
}

void ReplayByteUi::FinishHideSideOverlay() {
    StopMeters();
    if (!overlayHwnd_)
        return;
    KillTimer(overlayHwnd_, kHideAnimTimerId);
    KillTimer(overlayHwnd_, kStateRefreshTimerId);
    KillTimer(overlayHwnd_, kOutsideClickTimerId);
    (void)runtime_.setHotkeyCaptureActive(false);
    animClosing_ = false;
    if (overlayWebView_)
        overlayWebView_->SetVisible(false);
    ShowWindow(overlayHwnd_, SW_HIDE);
    if (GetForegroundWindow() == overlayHwnd_ && previousForeground_ && IsWindow(previousForeground_) &&
        previousForeground_ != overlayHwnd_) {
        SetForegroundWindow(previousForeground_);
    }
    previousForeground_ = nullptr;
    // Deliberately no SetProcessWorkingSetSize here. Trimming the working set
    // evicts the suspended WebView2 document, so the next Alt+Z pages it back
    // in and the drawer stops being instant. Suspension is the idle-memory
    // control that does not fight the first paint.
}

void ReplayByteUi::HideSideOverlay() {
    CloseMediaPopup();
    (void)runtime_.setHotkeyCaptureActive(false);
    if (!overlayHwnd_ || !IsWindowVisible(overlayHwnd_)) {
        FinishHideSideOverlay();
        return;
    }
    if (shuttingDown_) {
        FinishHideSideOverlay();
        return;
    }
    if (animClosing_)
        return;

    if (overlayWebView_ && overlayWebView_->IsReady()) {
        animClosing_ = true;
        overlayWebView_->ExecuteScript(L"window.__gfSetOpen && window.__gfSetOpen(false);");
        SetTimer(overlayHwnd_, kHideAnimTimerId, kHideAnimTimeoutMs, nullptr);
    } else {
        FinishHideSideOverlay();
    }
}

void ReplayByteUi::ToggleSideOverlay() {
    if (IsOverlayVisible())
        HideSideOverlay();
    else
        ShowSideOverlay();
}

bool ReplayByteUi::IsOverlayVisible() const noexcept {
    return overlayHwnd_ && IsWindowVisible(overlayHwnd_) && !animClosing_;
}

LRESULT CALLBACK ReplayByteUi::SnipWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SnipSessionState* st = nullptr;
    if (msg == WM_NCCREATE) {
        st = static_cast<SnipSessionState*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    } else {
        st = reinterpret_cast<SnipSessionState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!st)
        return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_LBUTTONDOWN:
            st->dragging = true;
            st->startPt = {static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            st->curPt = st->startPt;
            SetCapture(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_MOUSEMOVE:
            if (st->dragging) {
                st->curPt = {static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP:
            if (st->dragging) {
                ReleaseCapture();
                st->dragging = false;
                st->curPt = {static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
                st->result = NormalizedRect(st->startPt, st->curPt, st->vw, st->vh);
                st->accepted = (st->result.right - st->result.left >= 8) && (st->result.bottom - st->result.top >= 8);
                st->closed = true;
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_RBUTTONUP:
            st->accepted = false;
            st->closed = true;
            DestroyWindow(hwnd);
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                st->accepted = false;
                st->closed = true;
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            HDC backDc = CreateCompatibleDC(hdc);
            HBITMAP backBm = CreateCompatibleBitmap(hdc, st->vw, st->vh);
            HBITMAP oldBackBm = static_cast<HBITMAP>(SelectObject(backDc, backBm));

            BitBlt(backDc, 0, 0, st->vw, st->vh, st->memDimDc, 0, 0, SRCCOPY);
            if (st->dragging) {
                const RECT sel = NormalizedRect(st->startPt, st->curPt, st->vw, st->vh);
                const int rw = sel.right - sel.left;
                const int rh = sel.bottom - sel.top;
                if (rw > 0 && rh > 0) {
                    BitBlt(backDc, sel.left, sel.top, rw, rh, st->memBgDc, sel.left, sel.top, SRCCOPY);
                    HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 38, 56));
                    HPEN oldPen = static_cast<HPEN>(SelectObject(backDc, pen));
                    HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(backDc, GetStockObject(NULL_BRUSH)));
                    Rectangle(backDc, sel.left, sel.top, sel.right, sel.bottom);
                    SelectObject(backDc, oldBrush);
                    SelectObject(backDc, oldPen);
                    DeleteObject(pen);

                    char badge[48]{};
                    snprintf(badge, sizeof(badge), " %d x %d px ", rw, rh);
                    SetBkMode(backDc, OPAQUE);
                    SetBkColor(backDc, RGB(14, 15, 22));
                    SetTextColor(backDc, RGB(244, 245, 250));
                    const int labelY = (sel.top >= 24) ? (sel.top - 22) : (sel.bottom + 4);
                    TextOutA(backDc, sel.left, labelY, badge, static_cast<int>(strlen(badge)));
                }
            }
            BitBlt(hdc, 0, 0, st->vw, st->vh, backDc, 0, 0, SRCCOPY);
            SelectObject(backDc, oldBackBm);
            DeleteObject(backBm);
            DeleteDC(backDc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            st->closed = true;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ReplayByteUi::StartRegionSnip() {
    const bool wasVisible = IsOverlayVisible();
    if (wasVisible) {
        FinishHideSideOverlay();
        Sleep(80);
    }

    SnipSessionState st{};
    st.vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    st.vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    st.vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    st.vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (st.vw <= 0 || st.vh <= 0)
        return;

    HDC screenDc = GetDC(nullptr);
    st.memBgDc = CreateCompatibleDC(screenDc);
    st.memBgBm = CreateCompatibleBitmap(screenDc, st.vw, st.vh);
    HBITMAP oldBg = static_cast<HBITMAP>(SelectObject(st.memBgDc, st.memBgBm));
    BitBlt(st.memBgDc, 0, 0, st.vw, st.vh, screenDc, st.vx, st.vy, SRCCOPY | CAPTUREBLT);

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = st.vw;
    bi.bmiHeader.biHeight = -st.vh;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* dimBits = nullptr;
    st.memDimDc = CreateCompatibleDC(screenDc);
    st.memDimBm = CreateDIBSection(screenDc, &bi, DIB_RGB_COLORS, &dimBits, nullptr, 0);
    HBITMAP oldDim = static_cast<HBITMAP>(SelectObject(st.memDimDc, st.memDimBm));
    if (st.memDimBm && dimBits) {
        GetDIBits(st.memBgDc, st.memBgBm, 0, st.vh, dimBits, &bi, DIB_RGB_COLORS);
        auto* px = static_cast<uint8_t*>(dimBits);
        const size_t totalBytes = static_cast<size_t>(st.vw) * static_cast<size_t>(st.vh) * 4;
        for (size_t i = 0; i < totalBytes; ++i) {
            px[i] = static_cast<uint8_t>(px[i] >> 1);
        }
    }
    ReleaseDC(nullptr, screenDc);

    HWND snipHwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kSnipClass, L"",
        WS_POPUP | WS_VISIBLE,
        st.vx, st.vy, st.vw, st.vh,
        nullptr, nullptr, hInstance_, &st);

    if (snipHwnd) {
        SetForegroundWindow(snipHwnd);
        MSG msg{};
        while (!st.closed && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    SelectObject(st.memBgDc, oldBg);
    SelectObject(st.memDimDc, oldDim);
    DeleteObject(st.memBgBm);
    DeleteObject(st.memDimBm);
    DeleteDC(st.memBgDc);
    DeleteDC(st.memDimDc);

    if (st.accepted) {
        const int32_t absX = st.vx + st.result.left;
        const int32_t absY = st.vy + st.result.top;
        const int32_t w = st.result.right - st.result.left;
        const int32_t h = st.result.bottom - st.result.top;
        runtime_.takeRegionScreenshot(absX, absY, w, h);
    } else if (wasVisible) {
        ShowSideOverlay();
        SyncFromRuntime("Region screenshot canceled");
    }
}

void ReplayByteUi::HandleHotkey(int32_t hotkeyAction) {
    if (hotkeyAction == CE_HOTKEY_SIDE_OVERLAY) {
        ToggleSideOverlay();
    } else if (hotkeyAction == CE_HOTKEY_TOGGLE_REPLAY) {
        const auto status = runtime_.status();
        if (ReplayPhase()!=ce::replay::Idle) HandleWebCommand("{\"cmd\":\"end_background_replay\"}");
        else if (status.result && status.value.recording_state==CE_RECORDING_IDLE)
            HandleWebCommand("{\"cmd\":\"instant_replay_action\"}");
    } else if (hotkeyAction == CE_HOTKEY_SAVE_REPLAY) {
        HandleWebCommand("{\"cmd\":\"save_replay\"}");

    } else if (hotkeyAction == CE_HOTKEY_REGION_SHOT) {
        StartRegionSnip();
    }
}

void ReplayByteUi::HandleFinalized(const char* outputPath, bool ok, const char* message) {
    const std::string detail = message ? message : "";
    std::string msg;
    if (outputPath && *outputPath) {
        std::filesystem::path p(Utf8ToWide(outputPath));
        const std::string name = WideToUtf8(p.filename().wstring());
        if (ok && !detail.empty()) {
            if (saveIssues_.size() >= 100) saveIssues_.erase(saveIssues_.begin());
            saveIssues_.emplace_back(name, detail);
        }
        if (!ok)
            msg = detail.empty() ? ("Recording failed: " + name) : (detail + ": " + name);
        else if (!detail.empty())
            msg = "Saved with issues: " + name + " (" + detail + ")";
        else
            msg = "Saved: " + name;
    } else if (!ok) {
        msg = detail.empty() ? "Recording failed" : detail;
    } else {
        msg = detail.empty() ? "Recording saved cleanly" : detail;
    }
    RefreshRecentRecordings();
    SyncFromRuntime(msg.c_str());
}

// Shell thumbnail providers run off the controller thread. Only one job is active.
void ReplayByteUi::PumpThumbnails() {
    if (thumbnailJob_.valid()) {
        if (thumbnailJob_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        auto [key,url] = thumbnailJob_.get();
        if (overlayWebView_) overlayWebView_->ExecuteScript(Utf8ToWide(
            "window.showThumb?.('"+key+"','"+url+"')"));
    }
    if (thumbnails_.empty()) { KillTimer(overlayHwnd_, 91); return; }
    auto request=std::move(thumbnails_.front());
    thumbnails_.pop_front();
    thumbnailJob_=std::async(std::launch::async,[request] {
        std::string uri;
        const HRESULT init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        IShellItemImageFactory* factory=nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(request.second.c_str(),nullptr,IID_PPV_ARGS(&factory)))) {
            HBITMAP bmp=nullptr;
            if (SUCCEEDED(factory->GetImage({192,108},SIIGBF_THUMBNAILONLY,&bmp))) {
                BITMAP bm{};
                if (GetObjectW(bmp,sizeof(bm),&bm) && bm.bmWidth>0 && bm.bmHeight>0 &&
                    bm.bmWidth<1024 && bm.bmHeight<1024) {
                    BITMAPINFO info{};
                    info.bmiHeader={sizeof(BITMAPINFOHEADER),bm.bmWidth,-bm.bmHeight,1,32,BI_RGB};
                    std::vector<uint8_t> pixels(bm.bmWidth*bm.bmHeight*4);
                    HDC dc=GetDC(nullptr);
                    if (GetDIBits(dc,bmp,0,bm.bmHeight,pixels.data(),&info,DIB_RGB_COLORS))
                        uri=EncodeBgraAsJpegDataUri(pixels,bm.bmWidth,bm.bmHeight);
                    ReleaseDC(nullptr,dc);
                }
                DeleteObject(bmp);
            }
            factory->Release();
        }
        if (SUCCEEDED(init)) CoUninitialize();
        return std::make_pair(request.first,uri);
    });
}

void ReplayByteUi::RefreshRecentRecordings() {
    namespace fs=std::filesystem;
    galleryDirty_ = true;
    recentClips_.clear();
    std::vector<fs::path> scanned;
    for (bool legacy : {false,true}) for (bool shots : {false,true}) {
        const auto root=ResolveCapturesFolder(runtime_,shots,legacy);
        if(root.empty())continue;
        std::error_code ec;
        if(std::any_of(scanned.begin(),scanned.end(),[&](const auto& prior){return fs::equivalent(root,prior,ec);}))continue;
        scanned.push_back(root);
        fs::recursive_directory_iterator it(root,fs::directory_options::skip_permission_denied,ec);
        for (; !ec && it!=fs::recursive_directory_iterator(); it.increment(ec)) {
            const auto& file=*it;
            const auto& path=file.path();
            if(it.depth() || path.filename().wstring().starts_with(L".") ||
               (GetFileAttributesW(path.c_str()) & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_HIDDEN)) ||
               (!shots && !_wcsicmp(path.filename().c_str(),L"Screenshots")))
                it.disable_recursion_pending();
            const auto sub=it.depth()?WideToUtf8(path.parent_path().filename().wstring()):std::string{};
            const bool image=IsImage(path.extension());
            if ((!image && !IsVideoFileExtension(path.extension())) || !file.is_regular_file(ec) ||
                (GetFileAttributesW(path.c_str()) & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_HIDDEN))) continue;
            const auto size=file.file_size(ec);
            if(ec || !size) continue;
            const auto modified=file.last_write_time(ec);
            if(ec) continue;
            const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::clock_cast<std::chrono::system_clock>(modified).time_since_epoch()).count();
            const auto name=WideToUtf8(path.filename().wstring());
            if(name.find(".partial")!=std::string::npos || name.find(".staging")!=std::string::npos) continue;
            const std::string dir=std::string(shots?"shots":"videos")+(sub.empty()?"":"/"+sub);
            const auto key=std::to_string(std::hash<std::string>{}(dir+name+std::to_string(ms)));
            std::string game="Uncategorized";
            std::string lower=name;
            for(auto& c:lower)c=static_cast<char>(tolower((unsigned char)c));
            if(!sub.empty()) game=sub;
            else if(lower.find("fivem")!=std::string::npos)game="FiveM";
            else if(lower.find("valorant")!=std::string::npos)game="Valorant";
            else if(lower.starts_with("frame_"))game="Saved frames";
            else {
                const auto index=root/(legacy?L".ReplayByte-games":L".replaybyte-games");
                std::ifstream in(index/key);
                std::string tag;
                if(std::getline(in,tag) && !tag.empty() && tag.size()<260) game=tag;
                else if(!legacy && !captureGame_.empty() && modified>=captureSince_ &&
                        (lower.starts_with("capture_") || lower.starts_with("replay_") || image)) {
                    game=captureGame_;
                    std::error_code err;
                    fs::create_directory(index,err);
                    if(!err && !(GetFileAttributesW(index.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)) {
                        HANDLE h=CreateFileW((index/key).c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr);
                        if(h!=INVALID_HANDLE_VALUE){DWORD bytes;WriteFile(h,game.data(),DWORD(game.size()),&bytes,nullptr);CloseHandle(h);}
                    }
                }
            }
            recentClips_.push_back({name,FormatFileSize(size),game,legacy?"old"+key:key,legacy?"old"+dir:dir,ms,image,{}});
            if (!image) {
                for (auto issue = saveIssues_.rbegin(); issue != saveIssues_.rend(); ++issue) {
                    if (issue->first != name) continue;
                    recentClips_.back().issue = issue->second;
                    break;
                }
            }
        }
    }
    std::sort(recentClips_.begin(),recentClips_.end(),[](const auto& a,const auto& b){return a.time>b.time;});
}

void ReplayByteUi::HandleScreenshot(bool ok, const char* pathUtf8) {
    if (!ok) {
        SyncFromRuntime("Screenshot capture failed");
        return;
    }
    RefreshRecentRecordings();
    std::string msg = "Screenshot saved";
    if (pathUtf8 && *pathUtf8) {
        std::filesystem::path p(Utf8ToWide(pathUtf8));
        msg = "Shot: " + WideToUtf8(p.filename().wstring());
    }
    SyncFromRuntime(msg.c_str());
}

void ReplayByteUi::ApplySettingsEdits(const std::vector<std::tuple<std::string, std::string, std::string>>& edits,
                                      const char* successToast, bool advanced) {
    replaybyte::SettingsEdit edit;
    if (!runtime_.editSettings(edit)) {
        SyncFromRuntime("Settings unavailable right now");
        return;
    }
    for (const auto& [sec, key, val] : edits) {
        const auto value = EqualsIgnoreCase(sec, "Video") && EqualsIgnoreCase(key, "fps")
            ? NormalizeFpsToken(val) : val;
        if (!edit.set(sec, key, value)) {
            SyncFromRuntime("Could not stage setting. Changes were not saved.");
            return;
        }
    }
    const replaybyte::Status status = edit.commit(advanced ? &applyRequest_ : nullptr);
    if (!status) {
        std::string err = "Failed to save setting";
        std::vector<replaybyte::Diagnostic> diags;
        if (edit.diagnostics(diags) && !diags.empty() && !diags[0].message.empty()) {
            err = diags[0].message;
        }
        SyncFromRuntime(err.c_str());
        return;
    }
    SyncFromRuntime(advanced ? nullptr : successToast);
}

void ReplayByteUi::SettingsCompleted(ce_request_t request, bool success, const char* message) {
    if (!request || request != applyRequest_) return;
    applyRequest_=0;
    applyResult_=success ? "Settings saved" : (message && *message ? message : "Failed to save settings");
    SyncFromRuntime();
}

bool ReplayByteUi::TickUpdates(bool idle, bool canShow) {
    const bool safe=idle && !gamePid_ && !modeRequest_ && !replayRequest_ && !autoPid_;
    if(updates_.Tick(safe)) SyncFromRuntime();
    if(!safe || !canShow || !updates_.notify || !updates_.automatic) return false;
    updates_.notify=false;
    updates_.announced=updates_.stable.version;
    return true;
}

void ReplayByteUi::HandleWebCommand(const std::string& jsonUtf8) {
    const std::string cmd = JsonField(jsonUtf8, "cmd");
    if (cmd.empty())
        return;

    if (cmd=="updates") {
        const auto action=JsonField(jsonUtf8,"action");
        if(action=="auto") updates_.SetAuto(JsonField(jsonUtf8,"value")=="on");
        else {
            const auto st=runtime_.status();
            if(!st.result || st.value.runtime_state!=CE_RUNTIME_READY ||
               st.value.recording_state!=CE_RECORDING_IDLE || ReplayPhase()!=ce::replay::Idle ||
               modeRequest_ || replayRequest_ || gamePid_ || autoPid_){
                SyncFromRuntime("Close the game and end capture first");return;
            }
            if(action=="stable" || action=="beta") updates_.Start(false,action=="beta");
            if(action=="download" && JsonField(jsonUtf8,"version")==updates_.release.version)
                updates_.Start(true);
            if(action=="install" && updates_.package && !applyRequest_ &&
               JsonField(jsonUtf8,"version")==updates_.release.version && callbacks_.onExitRequested &&
               updates_.Launch()) callbacks_.onExitRequested();
        }
        SyncFromRuntime();
        return;
    }
    if (cmd=="audio_meters") {
        StopMeters();
        if (JsonField(jsonUtf8,"state")=="on" && IsOverlayVisible() && !animClosing_) {
            meters_=std::make_unique<AudioMeters>();
            meters_->system=AudioMeters::Open(eRender,JsonField(jsonUtf8,"sysDevice"));
            meters_->mic=AudioMeters::Open(eCapture,JsonField(jsonUtf8,"micDevice"));
            SetTimer(overlayHwnd_,92,50,nullptr);
        }
        return;
    }
    if (cmd == "settings_info") {
        const auto page = JsonField(jsonUtf8,"page");
        if (!overlayWebView_) return;
        std::string msg = "{\"info\":\"" + EscapeJson(page) + "\"";
        if (page == "audio") {
            msg += ",\"sysDevice\":" + EndpointList(eRender) + ",\"micDevice\":" + EndpointList(eCapture);
        } else if (page == "general") {
            msg += ",\"version\":\"" CAPTURE_VERSION "\",\"startup\":";
            const auto setup=callbacks_.setupState();
            msg += setup.autostartChecked ? "true" : "false";
            msg += ",\"serviceText\":\""+EscapeJson(WideToUtf8(setup.serviceText))+"\"";
            msg += std::string(",\"service\":")+(setup.serviceChecked?"true":"false");
            msg += std::string(",\"elevated\":")+(setup.elevatedChecked?"true":"false");
            msg += std::string(",\"setupBusy\":")+(setup.busy?"true":"false");
        } else if (page == "storage") {
            for (bool shots : {false,true}) {
                auto dir = ResolveCapturesFolder(runtime_,shots);
                ULARGE_INTEGER free{};
                while (!dir.empty() && !GetDiskFreeSpaceExW(dir.c_str(),&free,nullptr,nullptr)) {
                    if (dir==dir.parent_path()) break;
                    dir=dir.parent_path();
                }
                msg += std::string(shots ? ",\"shotsFree\":" : ",\"videosFree\":") + std::to_string(free.QuadPart);
            }
        }
        overlayWebView_->PostJson(msg+"}");
        return;
    }
    if (cmd == "browse_folder") {
        const bool shots=JsonField(jsonUtf8,"kind")=="shots";
        pickingGame_=true;
        const auto path=BrowseForExecutable(overlayHwnd_,true);
        outsideMouseWasDown_=true;
        pickingGame_=false;
        if (!path.empty() && overlayWebView_) overlayWebView_->PostJson(
            std::string("{\"info\":\"folder\",\"key\":\"")+(shots?"shotsPath":"videosPath")+
            "\",\"path\":\""+EscapeJson(path)+"\"}");
        return;
    }
    if (cmd=="open_config") {
        if (callbacks_.onOpenConfig) callbacks_.onOpenConfig();
        return;
    }
    if (cmd=="startup" || cmd=="toggle_service" || cmd=="toggle_admin") {
        using ce::frontend::TrayCommand;
        callbacks_.setupCommand(cmd=="startup"?TrayCommand::ToggleAutostart:
            cmd=="toggle_service"?TrayCommand::ToggleService:TrayCommand::ToggleElevated);
        RefreshGeneral();
        return;
    }
    if (cmd=="ready") {
        galleryDirty_ = true;
        SyncFromRuntime();
        return;
    }
    if (cmd == "toggle_record") {
        // Fire the start/toggle immediately and reflect the engine's answer in
        // the same sync. A refusal must never leave the drawer stuck on
        // "Starting" with nothing happening.
        const replaybyte::Status st = runtime_.toggleRecording(replaybyte::Mode::Video, "ReplayByte UI");
        std::string toast;
        if (!st) {
            const int code = static_cast<int>(st.code());
            if (code == CE_E_NOT_FOUND)
                toast = "Focus a game before starting capture";
            else if (code == CE_E_INVALID_STATE)
                toast = "Recorder is still starting up - try again in a moment";
            else if (code == CE_E_BUSY)
                toast = st.message() && *st.message() ? st.message() : "Recorder busy";
            else if (const char* msg = st.message(); msg && *msg)
                toast = msg;
            else
                toast = "Recording could not be started";
        }
        SyncFromRuntime(toast.empty() ? nullptr : toast.c_str());
        // The engine confirms live on its own thread; poll fast for a short
        // window so the drawer flips to "Recording" the instant it happens
        // instead of waiting for the 1 s refresh tick.
        if (st)
            fastPollUntilMs_ = GetTickCount64() + 4000;
        return;
    }
    if (cmd == "screenshot") {
        runtime_.takeScreenshot();
        return;
    }
    if (cmd == "screenshot_region") {
        StartRegionSnip();
        return;
    }
    if (cmd == "show_replay_rules") {
        rulesVisible_ = JsonField(jsonUtf8,"visible") == "yes";
        if (rulesVisible_) SyncFromRuntime();
        return;
    }
    if (cmd == "scan_replay_games") {
        ScanReplayGames();
        return;
    }
    if (cmd == "manual_replay_game") {
        if (pickingGame_ || addGameRequest_) return;
        std::string exe=JsonField(jsonUtf8,"exe");
        if (JsonField(jsonUtf8,"browse")=="yes") {
            pickingGame_=true;
            const auto path=BrowseForExecutable(overlayHwnd_);
            outsideMouseWasDown_=true;
            pickingGame_=false;
            if(path.empty())return;
            exe=WideToUtf8(std::filesystem::path(Utf8ToWide(path)).filename().wstring());
        }
        if(exe.empty() || exe.size()>240 || exe.find_first_of("\\/:*?\"<>|;\r\n")!=std::string::npos) {
            SyncFromRuntime("Enter a game executable, for example FiveM.exe");
            return;
        }
        if(!ce::capture_policy::ReplayKey(exe).ends_with(".exe")) exe+=".exe";
        const auto key=ce::capture_policy::ReplayKey(exe);
        if(key=="fivem.exe") {
            replayGames_.try_emplace(key,ReplayGame{"FiveM.exe"});
            SyncFromRuntime(SaveReplayRules()?"FiveM added. Turn on its replay switch.":"Could not save FiveM");
            return;
        }
        pendingGame_=exe;
        if(!runtime_.addManualGame(exe,&addGameRequest_)) {
            addGameRequest_=0;
            SyncFromRuntime("Could not add game. Check the executable name.");
        }
        return;
    }
    if (cmd == "replay_rule") {
        const auto key = JsonField(jsonUtf8,"key");
        const auto value = JsonField(jsonUtf8,"value");
        const auto previous = replayGames_;
        const bool oldFullscreen = autoFullscreen_;
        if (key == "*") autoFullscreen_ = value == "on";
        else if (value == "remove") replayGames_.erase(key);
        else if (auto game = replayGames_.find(key); game != replayGames_.end())
            game->second.rule = value == "on" ? ReplayRule::Always :
                                value == "off" ? ReplayRule::Never : ReplayRule::Default;
        else return;
        if (!SaveReplayRules()) {
            replayGames_ = previous;
            autoFullscreen_ = oldFullscreen;
            SyncFromRuntime("Could not save replay preferences");
            return;
        }
        if (value=="on" && !ReadBoolOr(runtime_,"Replay","enabled",true)) {
            ApplySettingsEdits({{"Replay","enabled","true"}}, "Replay enabled");
        }
        suppressedPid_ = 0;
        nextAutoPoll_ = nextGameScan_ = 0;
        SyncFromRuntime(autoPid_ ? "Rules updated for the next launch" : "Auto replay updated");
        return;
    }
    if (cmd == "end_background_replay") {
        if (replaySession_.Read() == ce::replay::Idle) return;
        if (replaySession_.WantsFile() || replaySession_.Read() == ce::replay::Writing ||
            replaySession_.Read() == ce::replay::Closing) {
            SyncFromRuntime("Stop recording first. Replay will stay active.");
            return;
        }
        const auto result = runtime_.stopRecording("Stop background replay");
        if (result) manualOffPending_=true;
        if (result && !autoPid_) {
            ce_readiness_info_t ready{};
            if (runtime_.readiness(ready)) suppressedPid_=ready.target_pid;
        }
        if (result && autoPid_) {
            suppressedPid_ = autoPid_;
            autoStopping_ = true;
        }
        SyncFromRuntime(result ? "Stopping replay" : "Could not stop replay");
        return;
    }
    if (cmd == "instant_replay_action") {
        if (modeRequest_ || autoPid_) {
            SyncFromRuntime("Auto replay is changing capture mode");
            return;
        }
        const auto st = runtime_.status();
        const bool isLive = st.result && st.value.recording_state == CE_RECORDING_LIVE;
        const bool replayOn = ReadBoolOr(runtime_, "Replay", "enabled", true);
        if (isLive) {
            HandleWebCommand("{\"cmd\":\"save_replay\"}");
        } else if (!st.result || st.value.recording_state != CE_RECORDING_IDLE ||
                   replaySession_.Read() != ce::replay::Idle) {
            SyncFromRuntime("Capture is starting or stopping");
        } else if (!replayOn) {
            ApplySettingsEdits({{"Replay", "enabled", "true"}}, "Replay enabled");
            if (ReadBoolOr(runtime_, "Replay", "enabled", false)) HandleWebCommand(jsonUtf8);
        } else {
            StartBackgroundReplay(0);
        }
        return;
    }
    if (cmd == "save_replay") {
        const auto st = runtime_.status();
        const bool isLive = st.result && st.value.recording_state == CE_RECORDING_LIVE;
        if (!isLive) {
            SyncFromRuntime("Turn Replay on to buffer highlights");
            return;
        }
        if (replaySession_.Read() != ce::replay::Idle && !replaySession_->ready) {
            SyncFromRuntime("Waiting for a video keyframe");
            return;
        }
        if (!ReadBoolOr(runtime_, "Replay", "enabled", true)) {
            SyncFromRuntime("Turn Replay on first");
            return;
        }
        HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\ReplayByte_SaveReplay");
        if (ev) {
            SetEvent(ev);
            CloseHandle(ev);
            SyncFromRuntime("Saving Instant Replay clip...");
        } else {
            SyncFromRuntime("Replay buffer initializing...");
        }
        return;
    }
    if (cmd == "toggle_side_overlay") {
        ToggleSideOverlay();
        return;
    }
    if (cmd == "hide_overlay") {
        HideSideOverlay();
        return;
    }
    if (cmd == "overlay_close_done") {
        if (animClosing_)
            FinishHideSideOverlay();
        return;
    }
    if (cmd == "open_captures_folder") {
        const auto folder = ResolveCapturesFolder(runtime_, JsonField(jsonUtf8,"kind")=="shots");
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    if (cmd == "refresh_recordings") {
        RefreshRecentRecordings();
        SyncFromRuntime();
        return;
    }
    if (cmd == "thumbnail") {
        const auto key=JsonField(jsonUtf8,"key");
        std::filesystem::path file;
        if (!key.empty() && key.size()<=23 && key.find_first_not_of("0123456789",key.starts_with("old")?3:0)==std::string::npos &&
            ResolveSafeClipPath(runtime_,JsonField(jsonUtf8,"name"),file,JsonField(jsonUtf8,"dir"))) {
            thumbnails_.emplace_back(key,file);
            SetTimer(overlayHwnd_,91,40,nullptr);
        }
        return;
    }
    if (cmd == "play_recording") {
        std::filesystem::path clip;
        if (ResolveSafeClipPath(runtime_, JsonField(jsonUtf8, "name"), clip, JsonField(jsonUtf8,"dir"))) {
            auto group=std::wstring(L"Desktop");
            const auto source=JsonField(jsonUtf8,"dir");
            if(source.find('/')!=std::string::npos) group=clip.parent_path().filename().wstring();
            else for(const auto& item:recentClips_) {
                if(item.dir==source && item.name==JsonField(jsonUtf8,"name") && item.game!="Uncategorized") {
                    group=ce::media_names::Game(item.game);
                    break;
                }
            }
            if (!OpenMediaPopup(clip,ResolveCapturesFolder(runtime_,true)/group,IsImage(clip.extension()),overlayHwnd_))
                SyncFromRuntime("Cannot open preview. Check VLC 2.2/3 x64 and the media file.");
        } else {
            RefreshRecentRecordings();
            SyncFromRuntime("Recording file not found");
        }
        return;
    }
    if (cmd == "reveal_recording") {
        std::filesystem::path clip;
        if (ResolveSafeClipPath(runtime_, JsonField(jsonUtf8, "name"), clip, JsonField(jsonUtf8,"dir"))) {
            const std::wstring args = L"/select,\"" + clip.wstring() + L"\"";
            ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        } else {
            RefreshRecentRecordings();
            SyncFromRuntime("Recording file not found");
        }
        return;
    }
    if (cmd == "delete_recording") {
        const std::string name = JsonField(jsonUtf8, "name");
        std::filesystem::path clip;
        if (!ResolveSafeClipPath(runtime_, name, clip)) {
            RefreshRecentRecordings();
            SyncFromRuntime("Recording file not found");
            return;
        }
        std::wstring from = clip.wstring();
        from.push_back(L'\0');
        from.push_back(L'\0');
        SHFILEOPSTRUCTW op{};
        op.hwnd = overlayHwnd_;
        op.wFunc = FO_DELETE;
        op.pFrom = from.data();
        op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
        const int shRes = SHFileOperationW(&op);
        std::error_code ec;
        if (shRes != 0 && std::filesystem::exists(clip, ec)) {
            std::filesystem::remove(clip, ec);
        }
        RefreshRecentRecordings();
        SyncFromRuntime(("Deleted: " + name).c_str());
        return;
    }
    if (cmd == "apply_advanced") {
        if (applyRequest_) return;
        const auto st = runtime_.status();
        if (!st.result || st.value.recording_state != CE_RECORDING_IDLE || replaySession_.Read()) {
            SyncFromRuntime("End capture before applying settings");
            return;
        }
        std::vector<std::tuple<std::string, std::string, std::string>> edits;
        for (const auto& field : kAdvancedFields) {
            auto value = JsonField(jsonUtf8, field.id);
            if (value.empty()) continue;
            const std::string_view kind(field.options);
            bool valid = value.find('|')==std::string::npos && kind.find("|" + value + "|") != std::string_view::npos;
            if (kind=="percent") valid=value.size()<=3 && value.find_first_not_of("0123456789")==std::string::npos &&
                std::stoi(value)<=(std::string_view(field.id)=="micGain" ? 300 : 100);
            if (kind=="device" || kind=="folder") {
                valid=value.size()<4096 && value.find_first_of("\r\n")==std::string::npos;
                if (kind=="device" && value=="@default") value.clear();
                if (kind=="folder" && valid) {
                    const std::filesystem::path path(Utf8ToWide(value));
                    std::error_code ec;
                    valid=field.fallback==value || (path.is_absolute() && std::filesystem::is_directory(path,ec));
                }
            }
            if (!valid) {
                SyncFromRuntime("Unsupported recording option");
                return;
            }
            if (std::string_view(field.id) == "size")
                edits.emplace_back("VideoScaling", "enabled", value == "native" ? "false" : "true");
            edits.emplace_back(field.section, field.key, value);
        }
        for (const char* key : {"start_stop","side_overlay","toggle_replay","save_replay","screenshot","region_screenshot"}) {
            auto binding=JsonField(jsonUtf8,key);
            if (!binding.empty() && binding.size()<64 && binding.find_first_of("\r\n")==std::string::npos)
                edits.emplace_back("Hotkeys",key,binding);
        }
        if (!edits.empty()) ApplySettingsEdits(edits, nullptr, true);
        return;
    }
    if (cmd == "set_setting") {
        const std::string sec = JsonField(jsonUtf8, "section");
        const std::string key = JsonField(jsonUtf8, "key");
        const std::string val = JsonField(jsonUtf8, "value");
        if (!sec.empty() && !key.empty()) {
            ApplySettingsEdits({{sec, key, val}}, nullptr);
        }
        return;
    }
    if (cmd == "set_hotkey_capture") {
        const bool active = JsonField(jsonUtf8, "active") == "true";
        (void)runtime_.setHotkeyCaptureActive(active);
        return;
    }
    if (cmd == "set_hotkey") {
        (void)runtime_.setHotkeyCaptureActive(false);
        const std::string key = JsonField(jsonUtf8, "key");
        const std::string val = JsonField(jsonUtf8, "value");
        if (!key.empty()) {
            ApplySettingsEdits({{"Hotkeys", key, val}}, "Shortcut updated");
        }
        return;
    }
    if (cmd == "set_capture_mode") {
        std::string mode = JsonField(jsonUtf8, "mode");
        for (char& c : mode)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (mode != "game")
            mode = "desktop";
        if (modeRequest_) return;
        const replaybyte::Status st = runtime_.setCaptureMode(mode);
        if (st) {
            initialMode_=false;
            manualDesktopPid_=mode=="desktop" ? gamePid_ : 0;
            gameNotice_=false;
            nextGameScan_=0;
        }
        SyncFromRuntime(st ? (mode == "game" ? "Game Mode (strict game-only)" : "Desktop Mode") : st.message());
        return;
    }
    if (cmd == "set_codec") {
        const std::string encoder = JsonField(jsonUtf8, "encoder");
        ApplySettingsEdits({{"Video", "encoder", encoder.empty() ? "auto" : encoder}}, nullptr);
        return;
    }
    if (cmd == "set_audio_codec") {
        const std::string codec = JsonField(jsonUtf8, "codec");
        ApplySettingsEdits({{"Audio", "codec", codec.empty() ? "flac" : codec}}, nullptr);
        return;
    }
    if (cmd == "set_resolution") {
        const std::string res = NormalizeResolutionToken(JsonField(jsonUtf8, "resolution"));
        ApplySettingsEdits({{"VideoScaling", "enabled", res == "native" ? "false" : "true"},
                            {"VideoScaling", "output_resolution", res}},
                           res == "native" ? "Resolution: Original" : nullptr);
        return;
    }
    if (cmd == "set_video") {
        std::vector<std::tuple<std::string, std::string, std::string>> edits;
        const std::string fps = JsonField(jsonUtf8, "fps");
        const std::string br = JsonField(jsonUtf8, "bitrate");
        const std::string maxBr = JsonField(jsonUtf8, "max_bitrate");
        if (!fps.empty())
            edits.emplace_back("Video", "fps", NormalizeFpsToken(fps));
        if (!br.empty())
            edits.emplace_back("Video", "bitrate", br);
        if (!maxBr.empty())
            edits.emplace_back("Video", "max_bitrate", maxBr);
        if (!edits.empty())
            ApplySettingsEdits(edits, nullptr);
        return;
    }
    if (cmd == "set_quality_preset") {
        struct QualityProfile {
            const char* name;
            const char* nvencPreset;
            const char* nvencTuning;
            const char* multipass;
            const char* spatialAq;
            const char* temporalAq;
            const char* amfPreset;
            const char* qsvPreset;
            const char* mfQualityVsSpeed;
        };
        static constexpr QualityProfile kProfiles[] = {
            {"original", "p6", "hq", "qres", "true", "true", "high_quality", "slow", "100"},
            {"high", "p4", "hq", "disabled", "false", "false", "quality", "medium", "75"},
            {"balanced", "p2", "hq", "disabled", "false", "false", "balanced", "fast", "50"},
            {"fast", "p1", "ll", "disabled", "false", "false", "speed", "veryfast", "0"},
        };
        const std::string preset = NormalizeQualityPresetToken(JsonField(jsonUtf8, "preset"));
        for (const auto& prof : kProfiles) {
            if (preset == prof.name) {
                ApplySettingsEdits({{"Video", "quality_preset", prof.name},
                                    {"NVENC", "preset", prof.nvencPreset},
                                    {"NVENC", "tuning", prof.nvencTuning},
                                    {"NVENC", "multipass", prof.multipass},
                                    {"NVENC", "spatial_aq", prof.spatialAq},
                                    {"NVENC", "temporal_aq", prof.temporalAq},
                                    {"NVENC", "aq_strength", "8"},
                                    {"NVENC", "lookahead", "off"},
                                    {"AMF", "preset", prof.amfPreset},
                                    {"AMF", "spatial_aq", prof.spatialAq},
                                    {"QuickSync", "preset", prof.qsvPreset},
                                    {"MediaFoundation", "quality_vs_speed", prof.mfQualityVsSpeed}},
                                   nullptr);
                break;
            }
        }
        return;
    }
}

namespace {
std::filesystem::path ReplayRulesFile() {
    PWSTR local=nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&local))) return {};
    auto file=std::filesystem::path(local)/L"ReplayByte"/L"auto-replay.txt";
    CoTaskMemFree(local);
    return file;
}
std::string GameKey(const std::string& name) {
    return ce::capture_policy::ReplayKey(name);
}
bool HasExited(DWORD pid) {
    HANDLE process=OpenProcess(SYNCHRONIZE,FALSE,pid);
    if (!process) return GetLastError()==ERROR_INVALID_PARAMETER;
    const bool exited=WaitForSingleObject(process,0)==WAIT_OBJECT_0;
    CloseHandle(process);
    return exited;
}
}

void ReplayByteUi::LoadReplayRules() {
    const auto file=ReplayRulesFile();
    std::error_code ec;
    if(!file.empty() && !std::filesystem::exists(file,ec)){
        auto old=file.parent_path().parent_path()/L"ReplayByte"/file.filename();
        if(std::filesystem::is_regular_file(old,ec)){
            std::filesystem::create_directories(file.parent_path(),ec);
            std::filesystem::copy_file(old,file,std::filesystem::copy_options::skip_existing,ec);
        }
    }
    std::ifstream in(file);
    int flag=0;
    if (!(in>>flag)) return;
    autoFullscreen_=flag==1;
    std::string name;
    while (in>>flag>>std::quoted(name)) {
        if (name.empty() || name.size()>260 || flag<0 || flag>2) continue;
        const auto key=GameKey(name);
        replayGames_[key]={key=="fivem.exe"?"FiveM.exe":name,static_cast<ReplayRule>(flag)};
    }
}

bool ReplayByteUi::SaveReplayRules() {
    const auto file=ReplayRulesFile();
    if (file.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(),ec);
    if (ec) return false;
    auto tmp=file;
    tmp+=L".tmp";
    std::ofstream out(tmp);
    out<<autoFullscreen_<<'\n';
    for(const auto& [key,g]:replayGames_)
        out<<static_cast<int>(g.rule)<<' '<<std::quoted(g.name)<<'\n';
    out.close();
    return out && MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING);
}

void ReplayByteUi::ScanReplayGames() {
    gamesCache_.clear();
    if (!runtime_.queryGames(gamesCache_)) {
        SyncFromRuntime("Could not scan running games");
        return;
    }
    const auto oldCount=replayGames_.size();
    for(const auto& game:gamesCache_) {
        if (!(game.flags & CE_GAME_FLAG_DETECTED) || !game.pid || !game.exe_name[0]) continue;
        const auto key=GameKey(game.exe_name);
        replayGames_.try_emplace(key,ReplayGame{key=="fivem.exe"?"FiveM.exe":game.exe_name});
    }
    const auto added=replayGames_.size()-oldCount;
    nextGameScan_=0;
    if(added && !SaveReplayRules()) SyncFromRuntime("Could not save game list");
    else SyncFromRuntime(added ? (std::to_string(added)+" games added").c_str() :
                         "No new games found. Try Manual Add.");
}

void ReplayByteUi::StartBackgroundReplay(DWORD pid) {
    if (!replaySession_.Open(true)) {
        SyncFromRuntime("Could not initialize replay controls");
        return;
    }
    replaySession_.Reset();
    replayNotified_=manualOffPending_=false;
    replaySession_.Set(ce::replay::Requested);
    replayStartDeadline_=GetTickCount64()+10000;
    const auto reason=pid ? "Auto replay pid "+std::to_string(pid) : std::string("Background replay");
    if (!runtime_.startRecording(replaybyte::Mode::Video,reason,&replayRequest_)) {
        replaySession_.Reset();
        replayRequest_=0;
        SyncFromRuntime("Cannot start replay. Check capture settings.");
        return;
    }
    fastPollUntilMs_=GetTickCount64()+4000;
    SyncFromRuntime(pid?"Starting auto replay":"Starting replay");
}

void ReplayByteUi::AutoReplayCompleted(ce_request_t request,bool success) {
    if (!request) return;
    if (request==addGameRequest_) {
        addGameRequest_=0;
        if (!success) { SyncFromRuntime("Could not register game. Try again when idle."); return; }
        replayGames_.try_emplace(GameKey(pendingGame_),ReplayGame{pendingGame_});
        nextGameScan_=0;
        SyncFromRuntime(SaveReplayRules()?"Game added. Choose its replay setting.":"Could not save game list");
        return;
    }
    if (request==modeRequest_) {
        modeRequest_=0;
        if (success) {
            gameNotice_=gamePid_ && !HasExited(gamePid_);
            SyncFromRuntime();
        } else if (gamePid_) gamePid_=0;
        else initialMode_=true;
        nextGameScan_=0;
        nextAutoPoll_=0;
    }
    if (request==replayRequest_) {
        replayRequest_=0;
        if(!success) {
            replaySession_.Reset();
            if(autoPid_) autoStopping_=true;
            SyncFromRuntime("Replay could not start. Check the focused game.");
        }
    }
}

DWORD ReplayByteUi::PollAutoReplay() {
    const auto now=GetTickCount64();
    if (now<nextAutoPoll_) return DWORD(nextAutoPoll_-now);
    nextAutoPoll_=now+1000;
    if (modeRequest_ || replayRequest_) return 1000;
    const auto status=runtime_.status();
    if (!status.result || status.value.runtime_state!=CE_RUNTIME_READY) return 1000;
    const bool idle=status.value.recording_state==CE_RECORDING_IDLE;
    if (suppressedPid_ && HasExited(suppressedPid_)) suppressedPid_=0;
    if (autoPid_ && replaySession_.Read()!=ce::replay::Idle) {
        const LONG phase=replaySession_.Read();
        if (ce::capture_policy::StopOnGameExit(autoStarted_ && !autoStopping_,HasExited(autoPid_),
                replaySession_.WantsFile(),phase==ce::replay::Buffering || phase==ce::replay::FileError))
            autoStopping_=static_cast<bool>(runtime_.stopRecording("Auto replay game exited"));
        if(idle && (phase==ce::replay::Ended || now>=replayStartDeadline_)) replaySession_.Reset();
        return 1000;
    }
    if(autoPid_ && (autoStopping_ || autoStarted_ || !idle)) {
        if(!idle) return 1000;
        suppressedPid_=autoPid_;
        autoPid_=0;
        autoStopping_=autoStarted_=false;
        nextGameScan_=0;
    }
    // Never retarget an active recording or discard a live replay buffer.
    if (!idle || replaySession_.Read()!=ce::replay::Idle) return 1000;
    if (manualDesktopPid_ && HasExited(manualDesktopPid_)) manualDesktopPid_=0;
    if (gamePid_ && HasExited(gamePid_)) {
        gamePid_=0;
        gameNotice_=false;
        nextGameScan_=0;
        initialMode_=true;
    }
    // Cheap foreground checks replace repeated enumeration of every window
    // and its loaded modules. Recheck once after launch, then back off.
    const HWND window=GetForegroundWindow();
    DWORD fg=0;
    if (window) GetWindowThreadProcessId(window,&fg);
    RECT bounds{};
    if (window) GetWindowRect(window,&bounds);
    const bool changed=window!=scanWindow_ || fg!=scanPid_ || !EqualRect(&bounds,&scanRect_);
    if (!changed && !autoPid_ && now<nextGameScan_) return 1000;
    scanWindow_=window;
    scanPid_=fg;
    scanRect_=bounds;
    nextGameScan_=now+(changed?4000:60000);
    // Preserve the current game across Alt-Tab. Never auto-add replay rules.
    do {
        if(!fg || fg==GetCurrentProcessId() || IsIconic(window)) break;
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,fg);
        if(!process) break;
        wchar_t path[32768];
        DWORD length=DWORD(std::size(path));
        const bool ok=QueryFullProcessImageNameW(process,0,path,&length)!=FALSE;
        CloseHandle(process);
        if(!ok) break;
        const auto exe=WideToUtf8(std::filesystem::path(path).filename().wstring());
        if (EqualsIgnoreCase(exe,"FiveM.exe")) break;
        const auto it=replayGames_.find(GameKey(exe));
        if (it==replayGames_.end()) {
            uint32_t detected=0;
            if (ce_foreground_game_pid(runtime_.raw(),&detected)!=CE_OK || detected!=fg) break;
        }
        initialMode_=false;
        gamePid_=fg;
        if (manualDesktopPid_==fg) return 1000;
        if (ReadSettingOr(runtime_,"Capture","mode","desktop")!="game") {
            if (!runtime_.setCaptureMode("game",&modeRequest_)) gamePid_=0;
            return 1000;
        }
        if (it==replayGames_.end()) return 1000;
        MONITORINFO mi{sizeof(mi)};
        const bool fullscreen=GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&mi) &&
            bounds.left<=mi.rcMonitor.left+2 && bounds.top<=mi.rcMonitor.top+2 &&
            bounds.right>=mi.rcMonitor.right-2 && bounds.bottom>=mi.rcMonitor.bottom-2;
        if(!ce::capture_policy::AutoReplayAllowed(it->second.rule,autoFullscreen_,fullscreen,fg,fg,suppressedPid_)) break;
        if (!ReadBoolOr(runtime_,"Replay","enabled",true)) break;
        autoPid_=fg;
        StartBackgroundReplay(autoPid_);
        autoStarted_=true;
    } while(false);
    if (initialMode_ && !gamePid_) {
        initialMode_=false;
        if (ReadSettingOr(runtime_,"Capture","mode","desktop")=="game" &&
            !runtime_.setCaptureMode("desktop",&modeRequest_)) {
            initialMode_=true;
            nextGameScan_=0;
        }
    }
    return 1000;
}

std::string ReplayByteUi::BuildStateJson(const char* optionalToast) {
    const auto st = runtime_.status();
    const int32_t recState = st.result ? st.value.recording_state : CE_RECORDING_IDLE;
    const LiveSharedTelemetry live = ReadLiveSharedTelemetry();

    ce_readiness_info_t readiness{};
    readiness.struct_size = sizeof(readiness);
    const bool readinessOk = runtime_.readiness(readiness).ok();
    const char* recorderStatus = "initializing";
    std::string recorderDetail = readinessOk ? readiness.detail : "Initializing recorder...";
    if (readinessOk) {
        switch (readiness.state) {
            case CE_READINESS_READY:
                recorderStatus = "ready";
                if (recorderDetail.empty()) {
                    recorderDetail = readiness.encoder_name[0]
                                         ? (std::string("Ready (") + readiness.encoder_name + ")")
                                         : "Recorder ready";
                }
                break;
            case CE_READINESS_ERROR:
                recorderStatus = "error";
                if (recorderDetail.empty())
                    recorderDetail = "Recorder initialization error";
                break;
            case CE_READINESS_RECORDING:
                recorderStatus = "recording";
                break;
            case CE_READINESS_PAUSED:
                recorderStatus = "paused";
                break;
            case CE_READINESS_INITIALIZING:
            default:
                recorderStatus = "initializing";
                if (recorderDetail.empty())
                    recorderDetail = "Setting up encoder & capture...";
                break;
        }
    }
    const bool isPaused = live.paused || (readinessOk && readiness.state == CE_READINESS_PAUSED);

    std::string captureMode = (readinessOk && readiness.capture_mode[0])
                                  ? std::string(readiness.capture_mode)
                                  : ReadSettingOr(runtime_, "Capture", "mode", "desktop");
    for (char& c : captureMode)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (captureMode != "game")
        captureMode = "desktop";

    const std::string targetExe = (readinessOk && readiness.target_exe[0])
                                      ? std::string(readiness.target_exe)
                                      : ReadSettingOr(runtime_, "Capture", "target_process", "");
    const uint32_t targetPid = readinessOk ? readiness.target_pid : 0;

    std::string elapsed = "00:00";
    const LONG replayPhase = replaySession_.Read();
    const uint64_t since = replayPhase == ce::replay::Writing
        ? static_cast<uint64_t>(InterlockedCompareExchange64(&replaySession_->startedMs, 0, 0)) : liveSinceMs_;
    if (recState == CE_RECORDING_LIVE && since != 0) {
        const uint64_t secs = (GetTickCount64() - since) / 1000;
        char buf[16];
        if (secs >= 3600) {
            snprintf(buf, sizeof(buf), "%llu:%02llu:%02llu",
                     static_cast<unsigned long long>(secs / 3600),
                     static_cast<unsigned long long>((secs / 60) % 60),
                     static_cast<unsigned long long>(secs % 60));
        } else {
            snprintf(buf, sizeof(buf), "%02llu:%02llu",
                     static_cast<unsigned long long>(secs / 60),
                     static_cast<unsigned long long>(secs % 60));
        }
        elapsed = buf;
    }

    const std::string fps = NormalizeFpsToken(ReadSettingOr(runtime_, "Video", "fps", "original"));
    const std::string brSetting = ReadSettingOr(runtime_, "Video", "bitrate", "auto");
    const bool bitrateAuto = IsAutoToken(brSetting);
    const int brMbps = ExtractMbps(brSetting, 75);
    const std::string qPreset =
        NormalizeQualityPresetToken(ReadSettingOr(runtime_, "Video", "quality_preset", "original"));
    const std::string encoder = ReadSettingOr(runtime_, "Video", "encoder", "auto");
    const std::string audioCodec = ReadSettingOr(runtime_, "Audio", "codec", "flac");
    const bool scalingOn = ReadBoolOr(runtime_, "VideoScaling", "enabled", false);
    const std::string resolution =
        scalingOn ? NormalizeResolutionToken(ReadSettingOr(runtime_, "VideoScaling", "output_resolution", "native"))
                  : std::string("native");
    const bool sysAudio = ReadBoolOr(runtime_, "SystemAudio", "enabled", true);
    const bool micAudio = ReadBoolOr(runtime_, "Microphone", "enabled", false);
    const bool replayOn = ReadBoolOr(runtime_, "Replay", "enabled", true);
    int replaySec = 30;
    try {
        replaySec = std::clamp(std::stoi(ReadSettingOr(runtime_, "Replay", "duration_seconds", "30")), 10, 300);
    } catch (...) {}

    const std::string hkRec = ReadSettingOr(runtime_, "Hotkeys", "start_stop", "F9");
    const std::string hkPause = ReadSettingOr(runtime_, "Hotkeys", "toggle_replay", "none");
    const std::string hkOv = ReadSettingOr(runtime_, "Hotkeys", "side_overlay", "ALT+Z");
    const std::string hkRep = ReadSettingOr(runtime_, "Hotkeys", "save_replay", "ALT+F10");
    const std::string hkShot = ReadSettingOr(runtime_, "Hotkeys", "screenshot", "CTRL+0");
    const std::string hkReg = ReadSettingOr(runtime_, "Hotkeys", "region_screenshot", "CTRL+SHIFT+S");

    std::string j = "{";
    if (!trayPage_.empty() && overlayWebView_ && overlayWebView_->IsReady()) {
        j += "\"trayPage\":\""+trayPage_+"\",";
        trayPage_.clear();
    }
    j += "\"overlayOpen\":" + std::string(IsOverlayVisible() ? "true" : "false");
    j += ",\"recordingState\":" + std::to_string(recState);
    j += ",\"paused\":" + std::string(isPaused ? "true" : "false");
    j += ",\"recorderStatus\":\"" + EscapeJson(recorderStatus) + "\"";
    j += ",\"recorderStatusDetail\":\"" + EscapeJson(recorderDetail) + "\"";
    j += ",\"captureMode\":\"" + EscapeJson(captureMode) + "\"";
    j += ",\"targetExe\":\"" + EscapeJson(targetExe) + "\"";
    j += ",\"targetPid\":" + std::to_string(targetPid);
    j += ",\"elapsedText\":\"" + EscapeJson(elapsed) + "\"";
    j += ",\"fps\":\"" + EscapeJson(fps) + "\"";
    j += ",\"bitrateAuto\":" + std::string(bitrateAuto ? "true" : "false");
    j += ",\"bitrateMbps\":" + std::to_string(brMbps);
    j += ",\"smartBitrateMbps\":" + std::to_string(live.smartBitrateMbps);
    j += ",\"qualityPreset\":\"" + EscapeJson(qPreset) + "\"";
    j += ",\"encoder\":\"" + EscapeJson(encoder) + "\"";
    j += ",\"audioCodec\":\"" + EscapeJson(audioCodec) + "\"";
    j += ",\"advanced\":{";
    for (const auto& field : kAdvancedFields) {
        if (&field != &kAdvancedFields[0]) j += ",";
        const auto value = std::string_view(field.id) == "size" ? resolution
            : ReadSettingOr(runtime_, field.section, field.key, field.fallback);
        j += "\"" + std::string(field.id) + "\":\"" + EscapeJson(value) + "\"";
    }
    j += "}";
    j += ",\"resolution\":\"" + EscapeJson(resolution) + "\"";
    j += ",\"systemAudio\":" + std::string(sysAudio ? "true" : "false");
    j += ",\"micAudio\":" + std::string(micAudio ? "true" : "false");
    j += ",\"replayEnabled\":" + std::string(replayOn ? "true" : "false");
    j += ",\"replayEnding\":" + std::string(replayPhase == ce::replay::Ended ? "true" : "false");
    j += ",\"backgroundReplay\":" + std::string(replayPhase != ce::replay::Idle ? "true" : "false");
    j += ",\"replayReady\":" + std::string(replayPhase && replaySession_->ready ? "true" : "false");
    j += ",\"fileActive\":" + std::string(replayPhase == ce::replay::Writing ? "true" : "false");
    j += ",\"filePending\":" + std::string(replayPhase && replaySession_.WantsFile() ? "true" : "false");
    j += ",\"fileError\":" + std::string(replayPhase == ce::replay::FileError ? "true" : "false");
    j += ",\"fileClosing\":" + std::string(replayPhase == ce::replay::Closing ? "true" : "false");
    j += ",\"replaySeconds\":" + std::to_string(replaySec);
    int replayRam = 0;
    try {
        replayRam = std::clamp(std::stoi(ReadSettingOr(runtime_, "Replay", "max_memory_mb", "0")), 0, 4096);
    } catch (...) {
    }
    j += ",\"replayRam\":" + std::to_string(replayRam);
    j += ",\"hkRecord\":\"" + EscapeJson(hkRec) + "\"";
    j += ",\"hkToggleReplay\":\"" + EscapeJson(hkPause) + "\"";
    j += ",\"hkSideOverlay\":\"" + EscapeJson(hkOv) + "\"";
    j += ",\"hkSaveReplay\":\"" + EscapeJson(hkRep) + "\"";
    j += ",\"hkScreenshot\":\"" + EscapeJson(hkShot) + "\"";
    j += ",\"hkRegionShot\":\"" + EscapeJson(hkReg) + "\"";
    // Avoid streaming the full library on each recording timer update.
    if (rulesVisible_ && IsOverlayVisible()) {
        j += ",\"autoFullscreen\":" + std::string(autoFullscreen_?"true":"false") + ",\"autoGames\":[";
        bool first=true;
        for (const auto& [key,g] : replayGames_) {
            if (!first) j += ",";
            first=false;
            j += "{\"key\":\""+EscapeJson(key)+"\",\"name\":\""+EscapeJson(g.name)+
                 "\",\"rule\":\""+(g.rule==ReplayRule::Always?"on":g.rule==ReplayRule::Never?"off":"default")+"\"}";
        }
        j += "]";
    }
    if (galleryDirty_ && IsOverlayVisible()) {
        galleryDirty_ = false;
        j += ",\"recentClips\":[";
        for (size_t i = 0; i < recentClips_.size(); ++i) {
            if (i != 0)
                j += ",";
            j += "{\"name\":\"" + EscapeJson(recentClips_[i].name) + "\",\"size\":\"" +
                 EscapeJson(recentClips_[i].sizeText) + "\",\"dir\":\"" + EscapeJson(recentClips_[i].dir) +
                 "\",\"key\":\"" + recentClips_[i].key + "\",\"game\":\"" + EscapeJson(recentClips_[i].game) +
                 "\",\"issue\":\"" + EscapeJson(recentClips_[i].issue) +
                 "\",\"time\":" + std::to_string(recentClips_[i].time) + ",\"image\":" +
                 (recentClips_[i].image?"true":"false") + "}";
        }
        j += "]";
    }

    j += ",\"updates\":{\"current\":\"" CAPTURE_VERSION "\",\"build\":"+std::to_string(BUILD_NUMBER);
    j += std::string(",\"automatic\":")+(updates_.automatic?"true":"false");
    j += std::string(",\"available\":")+(updates_.Available()?"true":"false");
    j += std::string(",\"busy\":")+(updates_.task.valid()?"true":"false");
    j += std::string(",\"ready\":")+(updates_.package?"true":"false");
    j += std::string(",\"blocked\":")+(gamePid_ || recState!=CE_RECORDING_IDLE || replayPhase!=ce::replay::Idle?"true":"false");
    j += ",\"status\":\""+EscapeJson(updates_.status)+"\",\"version\":\""+updates_.release.version+
         "\",\"notes\":\""+EscapeJson(updates_.release.notes)+"\"}";
    if (applyRequest_) j += ",\"applying\":true";
    if (!applyResult_.empty()) {
        optionalToast=applyResult_.c_str();
        j += ",\"applyDone\":true";
    }
    if (optionalToast && *optionalToast) {
        j += ",\"toast\":\"" + EscapeJson(optionalToast) + "\"";
    }
    j += "}";
    return j;
}

void ReplayByteUi::SyncFromRuntime(const char* optionalToast) {
    const auto st = runtime_.status();
    const int32_t recState = st.result ? st.value.recording_state : CE_RECORDING_IDLE;
    if (st.result && recState == CE_RECORDING_IDLE &&
        (lastRecordingState_ != CE_RECORDING_IDLE || replaySession_.Read()==ce::replay::Ended ||
         (!replayRequest_ && GetTickCount64() >= replayStartDeadline_)))
        replaySession_.Reset();
    if (replaySession_.Read() != ce::replay::Idle && replaySaved_ != replaySession_->saved) {
        replaySaved_ = replaySession_->saved;
        RefreshRecentRecordings();
        if (!optionalToast) optionalToast = "Recording saved. Replay is still active.";
    }
    if (recState == CE_RECORDING_LIVE && lastRecordingState_ != CE_RECORDING_LIVE) {
        liveSinceMs_ = GetTickCount64();
        captureSince_=std::filesystem::file_time_type::clock::now();
        ce_readiness_info_t ready{};
        runtime_.readiness(ready);
        const bool gameMode=EqualsIgnoreCase(ready.capture_mode,"game");
        captureGame_=gameMode ? ready.target_exe : "Desktop";
        if(gameMode && captureGame_.empty())
            captureGame_=ReadSettingOr(runtime_,"Capture","target_process","");
        if (captureGame_.ends_with(".exe")) captureGame_.resize(captureGame_.size()-4);
        if (captureGame_.starts_with("FiveM")) captureGame_="FiveM";
        if (captureGame_.starts_with("VALORANT")) captureGame_="Valorant";
    } else if (recState == CE_RECORDING_IDLE) {
        if (lastRecordingState_ != CE_RECORDING_IDLE)
            RefreshRecentRecordings();
        liveSinceMs_ = 0;
    }
    if(st.result && recState==CE_RECORDING_IDLE && !st.value.finalizing_count) captureGame_.clear();
    lastRecordingState_ = recState;

    // Session tracking above stays live. Hidden drawers do not need a JSON snapshot.
    if (!IsOverlayVisible()) return;
    const std::string json = BuildStateJson(optionalToast);
    applyResult_.clear();
    if (overlayWebView_)
        overlayWebView_->PostJson(json);
}

LRESULT CALLBACK ReplayByteUi::OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ReplayByteUi* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ReplayByteUi*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<ReplayByteUi*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self && msg==WM_TIMER && wParam==92) {
        if (!self->meters_ || !self->overlayWebView_ || !self->IsOverlayVisible() || self->animClosing_) {
            self->StopMeters();
            return 0;
        }
        auto& m=*self->meters_;
        self->overlayWebView_->PostJson("{\"levels\":["+std::to_string(AudioMeters::Peak(m.system))+
                                        ","+std::to_string(AudioMeters::Peak(m.mic))+"]}");
        return 0;
    }
    if (self && msg==WM_TIMER && wParam==91) { self->PumpThumbnails();return 0; }
    if (self) {
        switch (msg) {
            case WM_SIZE:
                if (self->overlayWebView_) {
                    self->overlayWebView_->Resize(LOWORD(lParam), HIWORD(lParam));
                }
                return 0;
            case WM_TIMER:
                if (wParam == kHideAnimTimerId) {
                    self->FinishHideSideOverlay();
                    return 0;
                }
                if (wParam == kStateRefreshTimerId) {
                    const bool pollFast = self->fastPollUntilMs_ != 0 &&
                                          GetTickCount64() < self->fastPollUntilMs_ &&
                                          self->lastRecordingState_ != CE_RECORDING_LIVE;
                    self->fastPollUntilMs_ = pollFast ? self->fastPollUntilMs_ : 0;
                    if (self->IsOverlayVisible() && (pollFast || self->lastRecordingState_ != CE_RECORDING_LIVE)) {
                        self->SyncFromRuntime();
                        // Force re-arm at the fast cadence while a start is in
                        // flight, then fall back to the 1 s drawer refresh.
                        SetTimer(self->overlayHwnd_, kStateRefreshTimerId,
                                 pollFast && self->lastRecordingState_ != CE_RECORDING_LIVE ? 60 : kStateRefreshMs,
                                 nullptr);
                    }
                    return 0;
                }
                if (wParam == kOutsideClickTimerId) {
                    if (!self->pickingGame_ && self->IsOverlayVisible() && !self->animClosing_) {
                        const SHORT btns =
                            GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON);
                        const bool down = (btns & 0x8000) != 0;
                        if (down && !self->outsideMouseWasDown_ &&
                            (GetTickCount64() - self->overlayShownAtMs_) >= 160) {
                            POINT pt{};
                            RECT rc{};
                            if (GetCursorPos(&pt) && GetWindowRect(hwnd, &rc) && !PtInRect(&rc, pt) && !MediaPopupContains(pt)) {
                                self->HideSideOverlay();
                            }
                        }
                        self->outsideMouseWasDown_ = down;
                    }
                    return 0;
                }
                break;
            case WM_ACTIVATE:
                if (LOWORD(wParam) == WA_INACTIVE) {
                    (void)self->runtime_.setHotkeyCaptureActive(false);
                    if (!self->pickingGame_ && self->IsOverlayVisible() && !self->animClosing_ && !self->shuttingDown_ && !MediaPopupOpen() &&
                        (GetTickCount64() - self->overlayShownAtMs_) >= 120) {
                        POINT pt{};
                        RECT rc{};
                        if (!GetCursorPos(&pt) || !GetWindowRect(hwnd, &rc) || !PtInRect(&rc, pt)) {
                            self->HideSideOverlay();
                        }
                    }
                }
                break;
            case WM_KEYDOWN:
                if (wParam == VK_ESCAPE) {
                    self->HideSideOverlay();
                    return 0;
                }
                break;
            case WM_CLOSE:
                if (!self->shuttingDown_) {
                    const auto st=self->runtime_.status();
                    if (!ReadBoolOr(self->runtime_,"Interface","minimize_to_tray",true) &&
                        st.result && st.value.recording_state==CE_RECORDING_IDLE && self->callbacks_.onExitRequested)
                        self->callbacks_.onExitRequested();
                    else self->HideSideOverlay();
                    return 0;
                }
                break;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}
