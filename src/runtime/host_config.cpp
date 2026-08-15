#include "host_config.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <system_error>
#include <vector>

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

std::string_view trim(std::string_view value) {
    while (!value.empty() &&
           std::isspace(static_cast<unsigned char>(value.front()))) {
        value.remove_prefix(1);
    }
    while (!value.empty() &&
           std::isspace(static_cast<unsigned char>(value.back()))) {
        value.remove_suffix(1);
    }
    return value;
}

bool ascii_iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto ac = static_cast<unsigned char>(a[i]);
        const auto bc = static_cast<unsigned char>(b[i]);
        if (std::tolower(ac) != std::tolower(bc)) return false;
    }
    return true;
}

bool section_name(std::string_view line, std::string_view* name) {
    line = trim(line);
    if (line.size() < 2 || line.front() != '[') return false;
    const std::size_t close = line.find(']');
    if (close == std::string_view::npos) return false;
    if (name) *name = trim(line.substr(1, close - 1));
    return true;
}

bool assignment_key(std::string_view line, std::string_view* key) {
    line = trim(line);
    if (line.empty() || line.front() == '#' || line.front() == ';' ||
        line.front() == '[') {
        return false;
    }
    const std::size_t equals = line.find('=');
    if (equals == std::string_view::npos) return false;
    if (key) *key = trim(line.substr(0, equals));
    return true;
}

void set_error(std::string* error, const std::string& message) {
    if (error) *error = message;
}

bool commit_temp_file(const std::filesystem::path& temp,
                      const std::filesystem::path& destination,
                      std::string* error) {
#if defined(_WIN32)
    if (MoveFileExW(temp.c_str(), destination.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }
    set_error(error, "could not replace config.ini (Windows error " +
                         std::to_string(GetLastError()) + ")");
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    return false;
#else
    std::error_code ec;
    std::filesystem::rename(temp, destination, ec);
    if (!ec) return true;
    set_error(error, "could not replace config.ini: " + ec.message());
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    return false;
#endif
}

}  // namespace

bool update_ini_value(const std::string& path,
                      const std::string& section,
                      const std::string& key,
                      const std::string& value,
                      std::string* error) {
    if (path.empty() || section.empty() || key.empty()) {
        set_error(error, "config path, section, and key must be non-empty");
        return false;
    }

    std::vector<std::string> lines;
    {
        std::ifstream input(path);
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            lines.push_back(std::move(line));
        }
        if (input.bad()) {
            set_error(error, "could not read existing config.ini");
            return false;
        }
    }

    const std::string assignment = key + " = " + value;
    bool found_section = false;
    bool in_section = false;
    bool found_key = false;
    std::size_t insert_at = lines.size();

    for (std::size_t i = 0; i < lines.size(); ++i) {
        std::string_view parsed;
        if (section_name(lines[i], &parsed)) {
            if (in_section && !found_key) insert_at = i;
            in_section = ascii_iequals(parsed, section);
            found_section = found_section || in_section;
            continue;
        }
        if (!in_section) continue;
        if (assignment_key(lines[i], &parsed) && ascii_iequals(parsed, key)) {
            // Replace every duplicate assignment. INI readers commonly use
            // the last value, so leaving a later stale duplicate is unsafe.
            lines[i] = assignment;
            found_key = true;
        }
    }
    if (in_section && !found_key) insert_at = lines.size();

    if (!found_section) {
        while (!lines.empty() && lines.back().empty()) lines.pop_back();
        if (!lines.empty()) lines.emplace_back();
        lines.push_back("[" + section + "]");
        lines.push_back(assignment);
    } else if (!found_key) {
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(insert_at),
                     assignment);
    }

    const std::filesystem::path destination(path);
    std::filesystem::path temp = destination;
    temp += ".runtime.tmp";
    {
        std::ofstream output(temp, std::ios::binary | std::ios::trunc);
        if (!output) {
            set_error(error, "could not open temporary config.ini");
            return false;
        }
        for (const std::string& line : lines) output << line << '\n';
        output.flush();
        if (!output) {
            set_error(error, "could not write temporary config.ini");
            output.close();
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            return false;
        }
    }
    if (!commit_temp_file(temp, destination, error)) return false;
    if (error) error->clear();
    return true;
}

}  // namespace gbarecomp
