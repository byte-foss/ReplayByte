#include "updates.h"
#include "common/build_version.h"
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <filesystem>
#include <vector>
#include <algorithm>
#include <chrono>
#include <stdexcept>
#pragma comment(lib,"winhttp.lib")
#pragma comment(lib,"windowsapp.lib")
namespace rb {
namespace {
constexpr wchar_t key[]=L"Software\\ReplayByte\\Updates";
constexpr auto repo="https://github.com/byte-foss/ReplayByte/releases/download/v";
constexpr uint64_t day=86400000;
using namespace winrt::Windows::Data::Json;
struct HttpHandle {
    HINTERNET value = nullptr;
    ~HttpHandle() {
        if (value)
            WinHttpCloseHandle(value);
    }
    HttpHandle() = default;
    HttpHandle(const HttpHandle&) = delete;
    HttpHandle& operator=(const HttpHandle&) = delete;
    void Reset(HINTERNET handle = nullptr) {
        if (value)
            WinHttpCloseHandle(value);
        value = handle;
    }
};

// One WinHTTP request connection for `urlText`. Returns false (with the last
// Win32/WinHTTP error preserved in *error) when the session cannot be opened.
bool OpenRequest(const std::wstring& urlText, HttpHandle* session, HttpHandle* connection, HttpHandle* request) {
    // Explicit buffers for every component: leaving the pointers null and the
    // lengths zero makes WinHttpCrackUrl fail with ERROR_WINHTTP_INVALID_URL
    // (12005) on some Windows builds, even for well-formed URLs.
    URL_COMPONENTSW parts{};
    parts.dwStructSize = sizeof(parts);
    wchar_t schemeBuffer[64]{};
    wchar_t hostBuffer[512]{};
    wchar_t userBuffer[128]{};
    wchar_t passwordBuffer[128]{};
    wchar_t pathBuffer[4096]{};
    wchar_t extraBuffer[4096]{};
    parts.lpszScheme = schemeBuffer;
    parts.dwSchemeLength = static_cast<DWORD>(std::size(schemeBuffer));
    parts.lpszHostName = hostBuffer;
    parts.dwHostNameLength = static_cast<DWORD>(std::size(hostBuffer));
    parts.lpszUserName = userBuffer;
    parts.dwUserNameLength = static_cast<DWORD>(std::size(userBuffer));
    parts.lpszPassword = passwordBuffer;
    parts.dwPasswordLength = static_cast<DWORD>(std::size(passwordBuffer));
    parts.lpszUrlPath = pathBuffer;
    parts.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuffer));
    parts.lpszExtraInfo = extraBuffer;
    parts.dwExtraInfoLength = static_cast<DWORD>(std::size(extraBuffer));
    if (!WinHttpCrackUrl(urlText.c_str(), 0, 0, &parts))
        return false;
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    const std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    const std::wstring extra(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;

    session->Reset(WinHttpOpen(L"ReplayByte-Updater/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session->value)
        return false;
    WinHttpSetTimeouts(session->value, 4000, 5000, 8000, 10000);
    connection->Reset(WinHttpConnect(session->value, host.c_str(), parts.nPort, 0));
    if (!connection->value)
        return false;
    request->Reset(WinHttpOpenRequest(connection->value, L"GET", (path + extra).c_str(), nullptr,
                                      WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      secure ? WINHTTP_FLAG_SECURE : 0));
    if (!request->value)
        return false;
    if (!secure) return false;
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(request->value, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    if (!WinHttpSendRequest(request->value, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0))
        return false;
    if (!WinHttpReceiveResponse(request->value, nullptr))
        return false;
    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (!WinHttpQueryHeaders(request->value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX) ||
        status != 200) {
        SetLastError(ERROR_INVALID_DATA);
        return false;
    }
    return true;
}

// Errors are captured into *error before the RAII handles close, because a
// successful WinHttpCloseHandle would otherwise reset the last error to 0
// and the caller's log line would lose the real failure (network, 404, ...).
bool HttpGetText(const std::wstring& urlText, std::string* out, DWORD* error, size_t maxBytes = 1u << 20) {
    HttpHandle session;
    HttpHandle connection;
    HttpHandle request;
    if (!OpenRequest(urlText, &session, &connection, &request)) {
        if (error)
            *error = GetLastError();
        return false;
    }
    std::string body;
    std::array<char, 8192> buffer{};
    for (;;) {
        DWORD read = 0;
        if (!WinHttpReadData(request.value, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) {
            if (error)
                *error = GetLastError();
            return false;
        }
        if (read == 0)
            break;
        if (body.size() + read > maxBytes) {
            if (error)
                *error = ERROR_INVALID_DATA;
            return false;
        }
        body.append(buffer.data(), read);
    }
    *out = std::move(body);
    return true;
}

bool HttpDownloadToFile(const std::wstring& urlText, const std::wstring& destination, DWORD* error, uint64_t remaining) {
    HttpHandle session;
    HttpHandle connection;
    HttpHandle request;
    if (!OpenRequest(urlText, &session, &connection, &request)) {
        if (error)
            *error = GetLastError();
        return false;
    }
    const HANDLE file = CreateFileW(destination.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error)
            *error = GetLastError();
        return false;
    }
    bool ok = true;
    std::array<char, 128 * 1024> buffer{};
    for (;;) {
        DWORD read = 0;
        if (!WinHttpReadData(request.value, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) {
            ok = false;
            break;
        }
        if (read == 0)
            break;
        if (read>remaining) { ok=false; break; }
        remaining-=read;
        DWORD written = 0;
        if (!WriteFile(file, buffer.data(), read, &written, nullptr) || written != read) {
            ok = false;
            break;
        }
    }
    if (ok && !FlushFileBuffers(file))
        ok = false;
    if (!ok && error)
        *error = GetLastError();
    CloseHandle(file);
    return ok;
}

std::string Sha256HexOfFile(const std::wstring& path) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
        return {};
    struct AlgorithmGuard {
        BCRYPT_ALG_HANDLE value;
        ~AlgorithmGuard() {
            if (value)
                BCryptCloseAlgorithmProvider(value, 0);
        }
    } guard{algorithm};
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) != 0)
        return {};
    struct HashGuard {
        BCRYPT_HASH_HANDLE value;
        ~HashGuard() {
            if (value)
                BCryptDestroyHash(value);
        }
    } hashGuard{hash};

    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return {};
    std::array<unsigned char, 128 * 1024> buffer{};
    bool ok = true;
    DWORD read = 0;
    while (ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) && read > 0) {
        if (BCryptHashData(hash, buffer.data(), read, 0) != 0) {
            ok = false;
            break;
        }
    }
    CloseHandle(file);
    if (!ok)
        return {};
    std::array<unsigned char, 32> digest{};
    if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) != 0)
        return {};
    constexpr char kHex[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (const unsigned char byte : digest) {
        result.push_back(kHex[byte >> 4]);
        result.push_back(kHex[byte & 0x0f]);
    }
    return result;
}

uint64_t FileSizeOrZero(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
        return 0;
    return (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

DWORD RunAndWaitZero(const std::wstring& exePath, const wchar_t* arguments) {
    std::wstring commandLine = L"\"" + exePath + L"\" " + (arguments ? arguments : L"");
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exePath.c_str(), commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &startup, &process))
        return GetLastError();
    const DWORD waited = WaitForSingleObject(process.hProcess, 120000);
    DWORD exitCode = ERROR_TIMEOUT;
    if (waited == WAIT_OBJECT_0)
        GetExitCodeProcess(process.hProcess, &exitCode);
    else
        TerminateProcess(process.hProcess, ERROR_TIMEOUT);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return exitCode;
}

std::string Fetch(std::string url){
    std::string body;
    DWORD error{};
    if(!HttpGetText(std::wstring(url.begin(),url.end()),&body,&error,4*1024*1024))
        throw std::runtime_error("Cannot reach releases. Check your connection or try later.");
    return body;
}
template<class Fetcher> Release Check(bool beta, Fetcher fetch){
    auto releases=JsonArray::Parse(winrt::to_hstring(fetch("https://api.github.com/repos/byte-foss/ReplayByte/releases?per_page=30")));
    std::string best=CAPTURE_VERSION, newestStable=CAPTURE_VERSION;
    for(uint32_t i=0;i<releases.Size();i++){
        auto item=releases.GetObjectAt(i);
        if(item.GetNamedBoolean(L"draft"))continue;
        auto tag=winrt::to_string(item.GetNamedString(L"tag_name"));
        if(!tag.starts_with("v"))continue;
        auto version=tag.substr(1);
        if(item.GetNamedBoolean(L"prerelease") && version.find("-beta.")==std::string::npos) continue;
        if(Newer(newestStable,version))newestStable=version;
        if(Newer(CAPTURE_VERSION,version,beta) && *Version(version)>*Version(best))best=version;
    }
    if(best==CAPTURE_VERSION || (beta && *Version(best)<=*Version(newestStable)))return {};
    auto prefix=repo+best+"/";
    auto json=JsonObject::Parse(winrt::to_hstring(fetch(prefix+"latest.json")));
    auto field=[&](const wchar_t* name){return winrt::to_string(json.GetNamedString(name));};
    Release r{field(L"version"),field(L"notes"),field(L"setupUrl"),field(L"setupSha256")};
    double size=json.GetNamedNumber(L"setupSize");
    if(r.version!=best || r.url!=prefix+"ReplayByteSetup.exe" || r.hash.size()!=64 ||
       r.hash.find_first_not_of("0123456789abcdef")!=std::string::npos ||
       !(size>=65536 && size<=536870912) || size!=uint64_t(size))
        throw std::runtime_error("Invalid release metadata");
    r.bytes=uint64_t(size);
    if(r.notes.size()>8192)r.notes="See the full notes on GitHub.";
    return r;
}
std::shared_ptr<Package> Download(const Release& r){
    GUID guid{};
    wchar_t id[64]{};
    if(FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid,id,64))return {};
    auto dir=std::filesystem::temp_directory_path()/(std::wstring(L"ReplayByte-")+id);
    if(!std::filesystem::create_directory(dir))return {};
    auto file=std::make_shared<Package>();
    file->path=(dir/L"ReplayByteSetup.exe").wstring();
    DWORD error{};
    if(!HttpDownloadToFile(std::wstring(r.url.begin(),r.url.end()),file->path,&error,r.bytes))return {};
    file->lock=CreateFileW(file->path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(file->lock==INVALID_HANDLE_VALUE || FileSizeOrZero(file->path)!=r.bytes ||
       Sha256HexOfFile(file->path)!=r.hash || RunAndWaitZero(file->path,L"--verify-payload")!=0)return {};
    return file;
}
}
Package::~Package(){
    if(lock && lock!=INVALID_HANDLE_VALUE)CloseHandle(lock);
    if(!path.empty()){
        DeleteFileW(path.c_str());
        RemoveDirectoryW(path.substr(0,path.find_last_of(L"\\/")).c_str());
    }
}
Updates::Updates(){
    DWORD value=1,size=sizeof(value);
    if(RegGetValueW(HKEY_CURRENT_USER,key,L"Automatic",RRF_RT_REG_DWORD,nullptr,&value,&size)==ERROR_SUCCESS)
        automatic=value!=0;
    due=GetTickCount64()+30000;
}
void Updates::SetAuto(bool enabled){
    DWORD value=enabled;
    if(RegSetKeyValueW(HKEY_CURRENT_USER,key,L"Automatic",REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS)
        automatic=enabled;
    else status="Could not save update preference";
}
void Updates::Start(bool download,bool beta,bool manual){
    if(task.valid() || (download && (package || release.version.empty())))return;
    if(!download && package)package.reset();
    if(!download){checkingBeta=beta;manualCheck=manual;release=beta?Release{}:stable;}
    status=download?"Downloading and verifying…":"Checking GitHub…";
    if(!download && !beta)due=GetTickCount64()+day;
    try {
        std::packaged_task<Result()> work([download,beta,r=release]{
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
            Result result;
            try {
                winrt::init_apartment();
                if(download){
                    result.package=Download(r);
                    if(!result.package)result.error="Download or verification failed";
                }else result.release=Check(beta,Fetch);
                winrt::uninit_apartment();
            } catch(const std::runtime_error& e){result.error=e.what();}
              catch(...){result.error="Release unavailable or invalid. Try again later.";}
            return result;
        });
        auto future=work.get_future();
        std::thread(std::move(work)).detach();
        task=std::move(future);
    } catch(...){status="Could not start update check";}
}
bool Updates::Tick(bool idle){
    if(task.valid()){
        if(task.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
        auto result=task.get();
        if(!result.error.empty())status=result.error;
        else if(result.package){package=result.package;status="Verified. Install when ready.";}
        else {
            release=std::move(result.release);
            status=release.version.empty()?"No newer release found":"Update available";
            if(checkingBeta)status=release.version.empty()?"No newer beta found":"Beta available · may be unstable";
            else {
                stable=release;
                notify=!manualCheck && Available() && announced!=stable.version;
            }
        }
        return true;
    }
    if(automatic && idle && !package && GetTickCount64()>=due){Start(false,false,false);return true;}
    return false;
}
bool Updates::Launch(){
    if(!package)return false;
    if(INT_PTR(ShellExecuteW(nullptr,L"open",package->path.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32){
        status="Installer cancelled or unavailable";return false;
    }
    return true;
}
}
