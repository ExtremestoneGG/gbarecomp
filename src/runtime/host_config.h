// Small, host-neutral helpers for runtime-owned config.ini updates.
//
// The launcher and the in-game Guide share config.ini, so runtime changes must
// update one key without rewriting sections owned by the launcher, keybind UI,
// games, or future mods.  This header deliberately has no SDL/recomp-ui
// dependency, which also makes the policy and persistence path unit-testable.

#pragma once

#include <string>

namespace gbarecomp {

// A missing skip_launcher key means "first configuration": show the launcher
// once even though its checkbox defaults on.  Only an explicitly persisted
// choice is allowed to skip subsequent launches; --launcher always wins.
constexpr bool launcher_should_skip(bool persisted_choice_present,
                                    bool skip_launcher,
                                    bool force_launcher) noexcept {
    return persisted_choice_present && skip_launcher && !force_launcher;
}

// Atomically replace or append one INI assignment while preserving every
// unrelated line and section. Section and key matching is ASCII
// case-insensitive. Returns false without replacing the destination if the
// temporary write/commit fails; `error` is optional diagnostic text.
bool update_ini_value(const std::string& path,
                      const std::string& section,
                      const std::string& key,
                      const std::string& value,
                      std::string* error = nullptr);

}  // namespace gbarecomp
