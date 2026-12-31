
// Places to fight in: none is imported (see primport.h).
#pragma once

#include <filesystem>
#include <string>

#include "primport_core.h"

namespace rs::primport {

inline constexpr const char* kArenaName = "";
inline constexpr const char* kArenaPack = "";

bool arena_fits(const Bytes& pack);
void make_arena(const Bytes& pack, const std::filesystem::path& dir);

}  // namespace rs::primport
