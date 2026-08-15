#include "multi_frame_share.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

int fail(const char* message) {
    std::cerr << "FAIL: " << message << '\n';
    return 1;
}

}  // namespace

int main() {
#if !defined(_WIN32)
    std::cout << "multi_frame_share_tests: skipped (Windows-only transport)\n";
    return 0;
#else
    const auto nonce = std::chrono::steady_clock::now()
                           .time_since_epoch().count();
    const std::string name =
        "Local\\Gen3RecompFrameShareTest-" + std::to_string(nonce);
    gbarecomp::MultiFrameShare owner;
    gbarecomp::MultiFrameShare producer;
    std::string error;
    if (!owner.create(name, &error)) return fail(error.c_str());
    if (!producer.open(name, &error)) return fail(error.c_str());

    std::array<std::uint8_t, 4u * 3u * 3u> input{};
    for (std::size_t i = 0; i < input.size(); ++i)
        input[i] = static_cast<std::uint8_t>((i * 17u) & 0xFFu);
    if (!producer.publish(input.data(), 4, 3, &error))
        return fail(error.c_str());

    std::array<std::uint8_t, input.size()> output{};
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t sequence = 0;
    if (!owner.snapshot(output.data(), output.size(), &width, &height,
                        &sequence)) {
        return fail("could not read published frame");
    }
    if (width != 4 || height != 3 || sequence == 0 ||
        (sequence & 1u) != 0 || output != input) {
        return fail("published frame was not preserved byte-for-byte");
    }
    if (producer.publish(input.data(),
                         gbarecomp::MultiFrameShare::kMaxWidth + 1u, 1u,
                         &error)) {
        return fail("oversized frame was accepted");
    }
    std::cout << "multi_frame_share_tests: atomic RGB transport passed\n";
    return 0;
#endif
}
