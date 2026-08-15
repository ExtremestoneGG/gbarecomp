#include "host_config.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
}

std::string read_all(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream out;
    out << input.rdbuf();
    return out.str();
}

}  // namespace

int main() {
    using gbarecomp::launcher_should_skip;

    check(!launcher_should_skip(false, true, false),
          "new config must show the launcher once");
    check(launcher_should_skip(true, true, false),
          "persisted opt-in must skip subsequent launcher runs");
    check(!launcher_should_skip(true, false, false),
          "persisted opt-out must keep showing the launcher");
    check(!launcher_should_skip(true, true, true),
          "--launcher must override a persisted skip");

    const char* temp_env = std::getenv("TEMP");
    check(temp_env && *temp_env, "TEMP must name the D: test directory");
    if (!temp_env || !*temp_env) return failures ? failures : 1;

    const std::filesystem::path dir =
        std::filesystem::path(temp_env) / "gbarecomp_host_config_test";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path config = dir / "config.ini";
    {
        std::ofstream output(config, std::ios::binary | std::ios::trunc);
        output << "; keep this comment\r\n"
                  "[KeyMap]\r\n"
                  "Turbo = Tab\r\n"
                  "\r\n"
                  "[Emulation]\r\n"
                  "StateSlot = 2\r\n"
                  "StateSlot = 3\r\n"
                  "\r\n"
                  "[Solar]\r\n"
                  "source = live\r\n";
    }

    std::string error;
    check(gbarecomp::update_ini_value(config.string(), "Emulation",
                                      "StateSlot", "7", &error),
          error.c_str());
    check(gbarecomp::update_ini_value(config.string(), "Emulation",
                                      "FastForwardMultiplier", "Unlimited",
                                      &error),
          error.c_str());
    check(gbarecomp::update_ini_value(config.string(), "Launcher",
                                      "skip_launcher", "0", &error),
          error.c_str());

    const std::string text = read_all(config);
    check(text.find("; keep this comment") != std::string::npos,
          "unrelated comments must survive");
    check(text.find("Turbo = Tab") != std::string::npos,
          "unrelated sections must survive");
    check(text.find("source = live") != std::string::npos,
          "game-owned sections must survive");
    check(text.find("StateSlot = 2") == std::string::npos &&
              text.find("StateSlot = 3") == std::string::npos,
          "all duplicate stale assignments must be replaced");
    check(text.find("StateSlot = 7") != std::string::npos,
          "state slot must be persisted");
    check(text.find("FastForwardMultiplier = Unlimited") != std::string::npos,
          "unlimited fast-forward must round-trip");
    check(text.find("[Launcher]\n") != std::string::npos &&
              text.find("skip_launcher = 0") != std::string::npos,
          "missing launcher section must be appended");

    std::filesystem::remove_all(dir, ec);
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "host_config_tests: PASS\n";
    return 0;
}
