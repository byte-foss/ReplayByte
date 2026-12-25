#pragma once
#include <windows.h>

namespace ce::replay {
// Frontend owns the request. The media writer alone publishes file state.
// No paths, handles or pointers cross this boundary.
enum Phase : LONG { Idle, Requested, Buffering, WaitingForKey, Writing, Closing, FileError, Ended };
struct alignas(8) State {
    volatile LONG phase;
    volatile LONG wantFile;
    volatile LONG64 startedMs;
    volatile LONG saved;
    volatile LONG ready;
};

class Channel {
    HANDLE mapping_ = nullptr;
    State* state_ = nullptr;
    const wchar_t* name_;
public:
    explicit Channel(const wchar_t* name = L"Local\\ReplayByte_ReplaySession_v1") : name_(name) {}
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;
    ~Channel() { Close(); }
    void Close() {
        if (state_) UnmapViewOfFile(state_);
        if (mapping_) CloseHandle(mapping_);
        state_ = nullptr;
        mapping_ = nullptr;
    }
    bool Open(bool create = false) {
        if (state_) return true;
        mapping_ = create ? CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(State), name_)
                          : OpenFileMappingW(FILE_MAP_WRITE, FALSE, name_);
        if (!mapping_) return false;
        state_ = static_cast<State*>(MapViewOfFile(mapping_, FILE_MAP_WRITE, 0, 0, sizeof(State)));
        if (!state_) Close();
        return state_ != nullptr;
    }
    State* operator->() const { return state_; }
    LONG Read() const { return state_ ? InterlockedCompareExchange(&state_->phase, 0, 0) : Idle; }
    void Set(Phase phase) { InterlockedExchange(&state_->phase, phase); }
    bool Claim() {
        return Open() && InterlockedCompareExchange(&state_->phase, Buffering, Requested) == Requested;
    }
    bool WantsFile() const { return state_ && InterlockedCompareExchange(&state_->wantFile, 0, 0) != 0; }
    // Preserve session ownership until the controller acknowledges teardown.
    // Idle while the controller is still live means a standalone file recording.
    void End() {
        InterlockedExchange(&state_->ready, 0);
        InterlockedExchange(&state_->wantFile, 0);
        Set(Ended);
    }
    void Reset() {
        if (!state_) return;
        InterlockedExchange(&state_->wantFile, 0);
        InterlockedExchange(&state_->ready, 0);
        InterlockedExchange64(&state_->startedMs, 0);
        Set(Idle);
    }
};
} // namespace ce::replay
