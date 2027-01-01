// What the setup program does: puts the player's own Real Steel files where
// the game looks for them.
//
//   <game folder>/game/   the game package (default.xex, pac/, sound/, ...)
//                         plus the title update's default.xexp
//   <game folder>/tu/     the title update's data files (pac/)
//   <user data>/0000000000000000/584111E0/00000002/<package>/   each add-on
//   <user data>/0000000000000000/584111E0/Headers/00000002/<package>.header
//
// <user data> is where the game keeps saves: Documents\realsteel on Windows,
// ~/.local/share/realsteel on Linux (the game's own default).
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace rs::setup {

constexpr uint32_t kTitleId = 0x584111E0;       // Real Steel
constexpr uint32_t kTypeGame = 0x000D0000;      // Xbox Live Arcade title
constexpr uint32_t kTypeUpdate = 0x000B0000;    // title update
constexpr uint32_t kTypeAddon = 0x00000002;     // marketplace content (DLC)

// Packages found under a folder (an Xbox 360 "Content" folder, a USB stick
// dump, ...), told apart by their headers.
struct Scan {
  std::filesystem::path game;
  std::filesystem::path update;
  std::vector<std::filesystem::path> addons;
  size_t other_titles = 0;   // packages of other games, ignored
  size_t files_looked_at = 0;
};
Scan ScanFolder(const std::filesystem::path& dir);

// Add-ons anywhere inside |dir| (or |dir| itself): package files, and folders
// an add-on was already unpacked into (info/catalog.dlc inside). An add-on that
// is there both ways is listed once, as the package.
std::vector<std::filesystem::path> AddonsIn(const std::filesystem::path& dir);

// Whether an add-on that robots and imported fighters can be built on is
// installed under |user_root| (empty: the default): number 19 or later.
bool ModAddonInstalled(const std::filesystem::path& user_root);

// Where the game keeps saves and add-ons.
std::filesystem::path DefaultUserRoot();

// Whether the game itself is installed in |dest|.
bool GameInstalled(const std::filesystem::path& dest);

// Looks the installed add-ons over and repairs what it can without their
// packages: the header file an add-on copied there by hand lacks (the game
// does not see the add-on without it).
struct AddonCheck {
  struct Item {
    uint32_t number = 0;     // REAL STEEL Add-on NN
    std::string missing;     // a file it should have (empty: complete)
  };
  std::vector<Item> installed;                 // by number
  std::vector<std::filesystem::path> packed;   // still packages: to be unpacked (Run with them as add-ons)
  int repaired = 0;
  bool game = false, update = false;           // installed in |dest|
  // A checklist for the player (and to paste into a report): the game, its
  // update and every official add-on, found or not. Plain ASCII.
  std::string Text() const;
};
AddonCheck CheckAddons(const std::filesystem::path& user_root, const std::filesystem::path& dest);

struct Plan {
  std::filesystem::path game;                  // the game package; empty: it is installed, only add the add-ons
  std::filesystem::path update;                // the title update package (optional)
  std::vector<std::filesystem::path> addons;   // add-on packages or unpacked folders (optional)
  std::filesystem::path dest;                  // the game folder (realsteel.exe's)
  std::filesystem::path user_root;             // DefaultUserRoot() unless overridden
};

using Log = std::function<void(const std::string& line)>;
using Progress = std::function<void(double fraction, const std::string& what)>;

// Runs the plan. Every step logs a line; false with |error| set on failure.
bool Run(const Plan& plan, const Log& log, const Progress& progress, std::string* error);

// A one-line description of a package for the user ("REAL STEEL (game)").
std::string Describe(const std::filesystem::path& package);

}  // namespace rs::setup
