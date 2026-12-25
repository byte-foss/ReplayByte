#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include <cwctype>

namespace ce::media_names {
namespace fs = std::filesystem;
inline std::wstring Game(const std::string& exe) {
    if (exe.empty()) return L"Desktop";
    std::wstring name(exe.size(), L'\0');
    name.resize(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, exe.data(), int(exe.size()), name.data(), int(name.size())));
    name.erase(0, name.find_last_of(L"/\\")+1);
    if (name.size()>=4 && !_wcsicmp(name.c_str()+name.size()-4,L".exe")) name.resize(name.size()-4);
    if (!_wcsnicmp(name.c_str(),L"FiveM",5)) return L"FiveM";
    if (!_wcsnicmp(name.c_str(),L"VALORANT",8)) return L"Valorant";
    if (name.size()>64) name.resize(64);
    if (!name.empty() && IS_HIGH_SURROGATE(name.back())) name.pop_back();
    for (auto& c:name) if (c<32 || wcschr(L"<>:\"/\\|?*%",c)) c=L'_';
    while (!name.empty() && (name.back()==L'.' || iswspace(name.back()))) name.pop_back();
    if (name.empty()) return L"Desktop";
    if (name.front()==L'.' || iswspace(name.front())) name.front()=L'_';
    auto device=name.substr(0,name.find(L'.'));
    while (!device.empty() && device.back()==L' ') device.pop_back();
    for (auto& c:device) c=towupper(c);
    if (device==L"CON" || device==L"AUX" || device==L"NUL" || device==L"PRN" ||
        (device.size()==4 && (device.starts_with(L"COM") || device.starts_with(L"LPT")) &&
         wcschr(L"0123456789²³¹",device.back())) || !_wcsicmp(name.c_str(),L"Screenshots"))
        name.insert(0,1,L'_');
    return name;
}
inline std::string Utf8(const fs::path& path) {
    const auto bytes=path.u8string();
    return {bytes.begin(),bytes.end()};
}
inline bool Prepare(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir,ec);
    const DWORD attrs=GetFileAttributesW(dir.c_str());
    return !ec && attrs!=INVALID_FILE_ATTRIBUTES && (attrs&FILE_ATTRIBUTE_DIRECTORY) && !(attrs&FILE_ATTRIBUTE_REPARSE_POINT);
}
inline std::wstring Stem(const std::wstring& game, const wchar_t* suffix, SYSTEMTIME local) {
    wchar_t stamp[40]{};
    swprintf_s(stamp,L" %04u-%02u-%02u %02u-%02u-%02u",local.wYear,local.wMonth,local.wDay,
               local.wHour,local.wMinute,local.wSecond);
    return game+stamp+suffix;
}
inline std::wstring Now(const std::wstring& game, const wchar_t* suffix) {
    SYSTEMTIME local{};
    GetLocalTime(&local);
    return Stem(game,suffix,local);
}
inline fs::path Candidate(const fs::path& dir,const std::wstring& stem,const std::wstring& ext,unsigned attempt) {
    return dir/(stem+(attempt ? L" ("+std::to_wstring(attempt+1)+L")" : L"")+
                (ext.starts_with(L".") ? L"" : L".")+ext);
}
inline bool Publish(const fs::path& staging,const fs::path& dir,const std::wstring& stem,
                    const std::wstring& ext,fs::path& target) {
    for (unsigned i=0;i<1024;i++) {
        target=Candidate(dir,stem,ext,i);
        if (MoveFileExW(staging.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH)) return true;
        const auto err=GetLastError();
        if (err!=ERROR_FILE_EXISTS && err!=ERROR_ALREADY_EXISTS) return false;
    }
    return false;
}
}
