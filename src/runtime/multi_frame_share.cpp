#include "multi_frame_share.h"

#include <cstring>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace gbarecomp {
namespace {

constexpr std::uint32_t kMagic = 0x31464D47u;  // "GMF1"
constexpr std::uint32_t kVersion = 1u;

#if defined(_WIN32)
struct alignas(64) SharedFrame {
    std::uint32_t magic;
    std::uint32_t version;
    std::uint32_t capacity;
    volatile LONG sequence;
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t bytes;
    std::uint32_t reserved;
    std::uint8_t pixels[MultiFrameShare::kMaxBytes];
};

void set_error(std::string* error, const char* message) {
    if (error) *error = message;
}
#else
void set_error(std::string* error, const char* message) {
    if (error) *error = message;
}
#endif

}  // namespace

MultiFrameShare::~MultiFrameShare() { close(); }

MultiFrameShare::MultiFrameShare(MultiFrameShare&& other) noexcept
    : mapping_(std::exchange(other.mapping_, nullptr)),
      view_(std::exchange(other.view_, nullptr)) {}

MultiFrameShare& MultiFrameShare::operator=(
    MultiFrameShare&& other) noexcept {
    if (this == &other) return *this;
    close();
    mapping_ = std::exchange(other.mapping_, nullptr);
    view_ = std::exchange(other.view_, nullptr);
    return *this;
}

bool MultiFrameShare::create(const std::string& name, std::string* error) {
    close();
#if defined(_WIN32)
    if (name.empty()) {
        set_error(error, "frame-share name is empty");
        return false;
    }
    HANDLE mapping = CreateFileMappingA(
        INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
        static_cast<DWORD>(sizeof(SharedFrame)), name.c_str());
    if (!mapping) {
        set_error(error, "could not create frame-share mapping");
        return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mapping);
        set_error(error, "frame-share mapping already exists");
        return false;
    }
    void* view = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0,
                               sizeof(SharedFrame));
    if (!view) {
        CloseHandle(mapping);
        set_error(error, "could not map frame-share memory");
        return false;
    }
    mapping_ = mapping;
    view_ = view;
    auto* shared = static_cast<SharedFrame*>(view_);
    std::memset(shared, 0, sizeof(*shared));
    shared->magic = kMagic;
    shared->version = kVersion;
    shared->capacity = static_cast<std::uint32_t>(kMaxBytes);
    MemoryBarrier();
    return true;
#else
    (void)name;
    set_error(error, "frame sharing is currently available only on Windows");
    return false;
#endif
}

bool MultiFrameShare::open(const std::string& name, std::string* error) {
    close();
#if defined(_WIN32)
    HANDLE mapping = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE,
                                      name.c_str());
    if (!mapping) {
        set_error(error, "could not open frame-share mapping");
        return false;
    }
    void* view = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0,
                               sizeof(SharedFrame));
    if (!view) {
        CloseHandle(mapping);
        set_error(error, "could not map frame-share memory");
        return false;
    }
    auto* shared = static_cast<SharedFrame*>(view);
    if (shared->magic != kMagic || shared->version != kVersion ||
        shared->capacity != kMaxBytes) {
        UnmapViewOfFile(view);
        CloseHandle(mapping);
        set_error(error, "frame-share header is incompatible");
        return false;
    }
    mapping_ = mapping;
    view_ = view;
    return true;
#else
    (void)name;
    set_error(error, "frame sharing is currently available only on Windows");
    return false;
#endif
}

void MultiFrameShare::close() noexcept {
#if defined(_WIN32)
    if (view_) UnmapViewOfFile(view_);
    if (mapping_) CloseHandle(static_cast<HANDLE>(mapping_));
#endif
    view_ = nullptr;
    mapping_ = nullptr;
}

bool MultiFrameShare::publish(const std::uint8_t* rgb888,
                              std::uint32_t width, std::uint32_t height,
                              std::string* error) noexcept {
#if defined(_WIN32)
    if (!view_ || !rgb888 || width == 0 || height == 0 ||
        width > kMaxWidth || height > kMaxHeight) {
        set_error(error, "invalid frame-share publish request");
        return false;
    }
    const std::size_t bytes = static_cast<std::size_t>(width) * height * 3u;
    if (bytes > kMaxBytes) {
        set_error(error, "frame-share frame exceeds capacity");
        return false;
    }
    auto* shared = static_cast<SharedFrame*>(view_);
    InterlockedIncrement(&shared->sequence);  // odd: write in progress
    shared->width = width;
    shared->height = height;
    shared->bytes = static_cast<std::uint32_t>(bytes);
    std::memcpy(shared->pixels, rgb888, bytes);
    MemoryBarrier();
    InterlockedIncrement(&shared->sequence);  // even: complete frame
    return true;
#else
    (void)rgb888;
    (void)width;
    (void)height;
    set_error(error, "frame sharing is currently available only on Windows");
    return false;
#endif
}

bool MultiFrameShare::snapshot(std::uint8_t* output, std::size_t capacity,
                               std::uint32_t* width, std::uint32_t* height,
                               std::uint32_t* sequence) const noexcept {
#if defined(_WIN32)
    if (!view_ || !output || !width || !height) return false;
    auto* shared = static_cast<SharedFrame*>(view_);
    for (int attempt = 0; attempt < 8; ++attempt) {
        const LONG before = InterlockedCompareExchange(
            &shared->sequence, 0, 0);
        if ((before & 1) != 0 || before == 0) continue;
        MemoryBarrier();
        const std::uint32_t w = shared->width;
        const std::uint32_t h = shared->height;
        const std::uint32_t bytes = shared->bytes;
        if (w == 0 || h == 0 || w > kMaxWidth || h > kMaxHeight ||
            bytes != static_cast<std::size_t>(w) * h * 3u ||
            bytes > capacity) {
            return false;
        }
        std::memcpy(output, shared->pixels, bytes);
        MemoryBarrier();
        const LONG after = InterlockedCompareExchange(
            &shared->sequence, 0, 0);
        if (before == after && (after & 1) == 0) {
            *width = w;
            *height = h;
            if (sequence) *sequence = static_cast<std::uint32_t>(after);
            return true;
        }
    }
    return false;
#else
    (void)output;
    (void)capacity;
    (void)width;
    (void)height;
    (void)sequence;
    return false;
#endif
}

}  // namespace gbarecomp
