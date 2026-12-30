// realsteel - mod arenas made by the game from their source files (2026-12-30).
//
// An arena folder holds only its creator's own files: arena.txt, arena.obj
// (+ .mtl) and PNG textures, see docs/arenas.md. At start-up each one becomes
// an arena file next to the title update's archives (in our copy of them): the
// lights, the camera set-up, the crowd's people and, if wanted, the ring come
// from the player's own stock arena, so a mod never carries data taken from the
// game. No add-on package is involved and no save ever refers to an arena.
//
// The same files are made on every system.
#pragma once

#include <filesystem>
#include <vector>

#include <rex/rex_app.h>

namespace realsteel::mods {

// Makes and installs the arenas found in |places| (folders of mod folders) and
// tells realsteel::arenas about them. May point paths.update_data_root at a
// copy of the update. Never throws; problems end in Notices().
void InstallArenas(rex::PathConfig& paths, const std::vector<std::filesystem::path>& places);

}  // namespace realsteel::mods
