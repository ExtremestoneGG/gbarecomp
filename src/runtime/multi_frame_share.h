#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace gbarecomp {

// Cross-process RGB framebuffer transport used by the Windows multi-instance
// compositor. The producer publishes one complete frame and flips an even
// sequence number only after every byte is visible. The reader retries if a
// write overlaps its copy, so a composed tile is never torn between frames.
class MultiFrameShare {
public:
    static constexpr std::uint32_t kMaxWidth = 240;
    static constexpr std::uint32_t kMaxHeight = 160;
    static constexpr std::size_t kMaxBytes =
        static_cast<std::size_t>(kMaxWidth) * kMaxHeight * 3u;

    MultiFrameShare() = default;
    ~MultiFrameShare();

    MultiFrameShare(const MultiFrameShare&) = delete;
    MultiFrameShare& operator=(const MultiFrameShare&) = delete;
    MultiFrameShare(MultiFrameShare&& other) noexcept;
    MultiFrameShare& operator=(MultiFrameShare&& other) noexcept;

    bool create(const std::string& name, std::string* error = nullptr);
    bool open(const std::string& name, std::string* error = nullptr);
    void close() noexcept;
    bool is_open() const noexcept { return view_ != nullptr; }

    bool publish(const std::uint8_t* rgb888, std::uint32_t width,
                 std::uint32_t height, std::string* error = nullptr) noexcept;
    bool snapshot(std::uint8_t* output, std::size_t capacity,
                  std::uint32_t* width, std::uint32_t* height,
                  std::uint32_t* sequence = nullptr) const noexcept;

private:
    void* mapping_ = nullptr;
    void* view_ = nullptr;
};

}  // namespace gbarecomp
