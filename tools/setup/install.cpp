#include "install.h"

#include "stfs.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <memory>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#else
#include <pwd.h>
#include <unistd.h>
#endif

namespace rs::setup {
namespace {

namespace fs = std::filesystem;

std::string Hex8(uint32_t v) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%08X", v);
  return buf;
}

// ASCII / BMP UTF-8 -> UTF-16BE, NUL-padded to |bytes|.
std::vector<uint8_t> Utf16Be(const std::string& text, size_t bytes) {
  std::vector<uint8_t> out;
  for (size_t i = 0; i < text.size() && out.size() + 2 <= bytes - 2;) {
    const uint8_t c = uint8_t(text[i]);
    uint32_t code = c;
    size_t len = 1;
    if (c >= 0xF0) {
      code = c & 0x07;
      len = 4;
    } else if (c >= 0xE0) {
      code = c & 0x0F;
      len = 3;
    } else if (c >= 0xC0) {
      code = c & 0x1F;
      len = 2;
    }
    for (size_t k = 1; k < len && i + k < text.size(); ++k) code = (code << 6) | (uint8_t(text[i + k]) & 0x3F);
    i += len;
    if (code > 0xFFFF) code = '?';
    out.push_back(uint8_t(code >> 8));
    out.push_back(uint8_t(code));
  }
  out.resize(bytes, 0);
  return out;
}

void Put32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(uint8_t(v >> 24));
  out.push_back(uint8_t(v >> 16));
  out.push_back(uint8_t(v >> 8));
  out.push_back(uint8_t(v));
}

bool IsTitle(const stfs::Identity& id) { return id.stfs && id.title_id == kTitleId; }

bool Fail(std::string* error, const std::string& text) {
  if (error) *error = text;
  return false;
}

// The content manager's header file: an XCONTENT_AGGREGATE_DATA (0x148
// bytes, big-endian: device id, content type, display name UTF-16, 42-char
// file name, xuid, title id) followed by the licence mask. Not the STFS
// header itself (that made the game see a device called 'LIVE').
bool WriteHeader(const fs::path& file, const stfs::Identity& id, const std::string& name,
                 std::string* error) {
  std::vector<uint8_t> data;
  Put32(data, 1);
  Put32(data, id.content_type);
  const std::vector<uint8_t> display = Utf16Be(id.display_name, 256);
  data.insert(data.end(), display.begin(), display.end());
  std::string file_name = name.substr(0, 42);
  file_name.resize(44, '\0');
  data.insert(data.end(), file_name.begin(), file_name.end());
  data.resize(0x138, 0);
  Put32(data, 0);
  Put32(data, 0);  // xuid (none: not tied to a profile)
  Put32(data, id.title_id);
  Put32(data, 0);
  if (data.size() != 0x148) return Fail(error, "internal: header size");
  Put32(data, 0xFFFFFFFFu);  // licence mask
  std::ofstream f(file, std::ios::binary | std::ios::trunc);
  if (!f || !f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()))) {
    return Fail(error, "cannot write " + file.string());
  }
  return true;
}

// Every add-on carries info/catalog.dlc: "DLCC", at 8 the add-on's number, at
// 12 / 14 the count of entries (0x40 bytes each, from 24 on) and of files. A
// file record is its size (u16), two index numbers, the path's length (u8) and
// the path.
constexpr const char* kModPackage = "4D4F44";  // the game's own mod package, made anew at start-up

uint32_t Le16(const std::vector<uint8_t>& d, size_t at) { return uint32_t(d[at]) | (uint32_t(d[at + 1]) << 8); }

bool IsCatalog(const std::vector<uint8_t>& d) { return d.size() >= 24 && std::memcmp(d.data(), "DLCC", 4) == 0; }

std::vector<uint8_t> ReadCatalog(const fs::path& dir) {
  std::ifstream in(dir / "info" / "catalog.dlc", std::ios::binary);
  std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (!IsCatalog(data)) data.clear();
  return data;
}

bool IsUnpackedAddon(const fs::path& dir) {
  std::error_code ec;
  if (!fs::is_regular_file(dir / "info" / "catalog.dlc", ec)) return false;
  if (dir.filename().string().rfind(kModPackage, 0) == 0) return false;
  // <title id>/00000002/<add-on>: another game's content is not for us
  const std::string title = dir.parent_path().parent_path().filename().string();
  if (title.size() == 8 && title.find_first_not_of("0123456789ABCDEFabcdef") == std::string::npos &&
      std::strtoul(title.c_str(), nullptr, 16) != kTitleId) {
    return false;
  }
  return !ReadCatalog(dir).empty();
}

// The add-on's number, 0 when it cannot be told.
uint32_t AddonNumber(const fs::path& addon) {
  std::error_code ec;
  std::vector<uint8_t> catalog;
  if (fs::is_directory(addon, ec)) {
    catalog = ReadCatalog(addon);
  } else {
    stfs::Package package;
    std::string why;
    if (!package.Open(addon, &why)) return 0;
    const stfs::Entry* entry = package.Find("info/catalog.dlc");
    if (entry == nullptr || !package.Read(*entry, catalog, &why) || !IsCatalog(catalog)) return 0;
  }
  return catalog.empty() ? 0 : catalog[8];
}

// The first file the add-on's own list names that is not in the folder.
std::string MissingFile(const fs::path& dir) {
  const std::vector<uint8_t> d = ReadCatalog(dir);
  if (d.empty()) return "info/catalog.dlc";
  size_t at = 24 + size_t(Le16(d, 12)) * 0x40;
  for (uint32_t i = 0, n = Le16(d, 14); i < n; ++i) {
    if (at + 7 > d.size()) return "info/catalog.dlc (damaged)";
    const size_t size = Le16(d, at), length = d[at + 6];
    if (size < 7 + length || at + size > d.size()) return "info/catalog.dlc (damaged)";
    std::string path(reinterpret_cast<const char*>(&d[at + 7]), length);
    path.resize(std::strlen(path.c_str()));
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.find("..") != std::string::npos) return "info/catalog.dlc (damaged)";
    std::error_code ec;
    if (!path.empty() && !fs::is_regular_file(dir / fs::path(path).relative_path(), ec)) return path;
    at += size;
  }
  return {};
}

// One entry per add-on, packages before unpacked folders.
void OneOfEach(std::vector<fs::path>* addons) {
  std::error_code ec;
  std::sort(addons->begin(), addons->end());
  std::stable_partition(addons->begin(), addons->end(), [&](const fs::path& p) { return !fs::is_directory(p, ec); });
  std::vector<uint32_t> seen;
  std::vector<fs::path> out;
  for (const fs::path& addon : *addons) {
    const uint32_t number = AddonNumber(addon);
    if (number != 0) {
      if (std::find(seen.begin(), seen.end(), number) != seen.end()) continue;
      seen.push_back(number);
    }
    out.push_back(addon);
  }
  *addons = std::move(out);
}

uint64_t FolderBytes(const fs::path& dir) {
  uint64_t total = 0;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(dir, ec), end; it != end; it.increment(ec)) {
    if (ec) break;
    if (it->is_regular_file(ec)) total += it->file_size(ec);
  }
  return total;
}

bool CopyFolder(const fs::path& from, const fs::path& to, const std::function<void(uint64_t, uint64_t)>& progress,
                std::string* error) {
  std::error_code ec;
  const uint64_t total = FolderBytes(from);
  uint64_t done = 0;
  fs::recursive_directory_iterator it(from, ec), end;
  if (ec) return Fail(error, "cannot read " + from.string());
  for (; it != end; it.increment(ec)) {
    if (ec) return Fail(error, "cannot read " + from.string());
    if (!it->is_regular_file(ec)) continue;
    const fs::path target = to / it->path().lexically_relative(from);
    fs::create_directories(target.parent_path(), ec);
    fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing, ec);
    if (ec) return Fail(error, "cannot write " + target.string());
    done += it->file_size(ec);
    if (progress) progress(done, total);
  }
  return true;
}

}  // namespace

Scan ScanFolder(const fs::path& dir) {
  Scan scan;
  std::error_code ec;
  if (IsUnpackedAddon(dir)) {
    scan.addons.push_back(dir);
    return scan;
  }
  if (fs::is_regular_file(dir, ec)) {
    const stfs::Identity id = stfs::Identify(dir);
    scan.files_looked_at = 1;
    if (IsTitle(id)) {
      if (id.content_type == kTypeGame) scan.game = dir;
      else if (id.content_type == kTypeUpdate) scan.update = dir;
      else if (id.content_type == kTypeAddon) scan.addons.push_back(dir);
    } else if (id.stfs) {
      ++scan.other_titles;
    }
    return scan;
  }
  for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
       it != end; it.increment(ec)) {
    if (ec) break;
    if (it->is_directory(ec)) {
      if (IsUnpackedAddon(it->path())) {
        scan.addons.push_back(it->path());
        it.disable_recursion_pending();
      }
      continue;
    }
    if (!it->is_regular_file(ec)) continue;
    const uint64_t size = it->file_size(ec);
    if (ec || size < 0xB000) continue;  // smaller than a package header
    ++scan.files_looked_at;
    const stfs::Identity id = stfs::Identify(it->path());
    if (!id.stfs) continue;
    if (!IsTitle(id)) {
      ++scan.other_titles;
      continue;
    }
    if (id.content_type == kTypeGame) {
      if (scan.game.empty() || size > fs::file_size(scan.game, ec)) scan.game = it->path();
    } else if (id.content_type == kTypeUpdate) {
      // The newest title update is the largest, in Real Steel's case the
      // only one that matters (the recompiled code is the 2015 update's).
      if (scan.update.empty() || size > fs::file_size(scan.update, ec)) scan.update = it->path();
    } else if (id.content_type == kTypeAddon) {
      scan.addons.push_back(it->path());
    }
  }
  OneOfEach(&scan.addons);
  return scan;
}

std::vector<fs::path> AddonsIn(const fs::path& dir) {
  std::vector<fs::path> out;
  std::error_code ec;
  if (fs::is_regular_file(dir, ec)) {
    out.push_back(dir);
    return out;
  }
  return ScanFolder(dir).addons;   // also in folders inside it, however deep
}

bool ModAddonInstalled(const fs::path& user_root) {
  std::error_code ec;
  const fs::path dir = (user_root.empty() ? DefaultUserRoot() : user_root) / "0000000000000000" / Hex8(kTitleId) / Hex8(kTypeAddon);
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    if (IsUnpackedAddon(it->path()) && fs::is_regular_file(it->path() / "pac" / "edit" / "DLC04_edit.pac", ec)) return true;
  return false;
}

bool GameInstalled(const fs::path& dest) {
  std::error_code ec;
  return fs::is_regular_file(dest / "game" / "default.xex", ec) && fs::is_regular_file(dest / "game" / "default.xexp", ec);
}

AddonCheck CheckAddons(const fs::path& user_root, const fs::path& dest) {
  AddonCheck check;
  std::error_code ec;
  check.game = fs::is_regular_file(dest / "game" / "default.xex", ec);
  check.update = fs::is_regular_file(dest / "game" / "default.xexp", ec) && fs::is_directory(dest / "tu" / "pac", ec);
  const fs::path base = (user_root.empty() ? DefaultUserRoot() : user_root) / "0000000000000000" / Hex8(kTitleId);
  for (fs::directory_iterator it(base / Hex8(kTypeAddon), ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code ignored;
    if (!it->is_directory(ignored)) {
      const stfs::Identity id = stfs::Identify(it->path());
      if (IsTitle(id) && id.content_type == kTypeAddon) check.packed.push_back(it->path());
      continue;
    }
    if (!IsUnpackedAddon(it->path())) continue;
    AddonCheck::Item item{AddonNumber(it->path()), MissingFile(it->path())};
    const std::string name = it->path().filename().string();
    const fs::path header = base / "Headers" / Hex8(kTypeAddon) / (name + ".header");
    const uintmax_t size = fs::file_size(header, ignored);
    if (name.size() <= 42 && (ignored || size < 0x148)) {
      stfs::Identity id;
      id.content_type = kTypeAddon;
      id.title_id = kTitleId;
      char display[48];
      std::snprintf(display, sizeof(display), "REAL STEEL Add-on %02u", unsigned(item.number));
      id.display_name = display;
      fs::create_directories(header.parent_path(), ignored);
      std::string error;
      if (WriteHeader(header, id, name, &error)) ++check.repaired;
    }
    check.installed.push_back(item);
  }
  std::sort(check.installed.begin(), check.installed.end(),
            [](const AddonCheck::Item& a, const AddonCheck::Item& b) { return a.number < b.number; });
  // packages of add-ons that are there unpacked as well need nothing
  check.packed.erase(std::remove_if(check.packed.begin(), check.packed.end(),
                                    [&](const fs::path& p) {
                                      const uint32_t n = AddonNumber(p);
                                      return std::any_of(check.installed.begin(), check.installed.end(),
                                                         [&](const AddonCheck::Item& i) { return i.number == n && i.missing.empty(); });
                                    }),
                     check.packed.end());
  return check;
}

std::string AddonCheck::Text() const {
  // the official add-ons there are, by the number in their name
  static constexpr uint32_t kOfficial[] = {1, 2, 3, 4, 5, 6, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 23, 24, 25, 26};
  const auto mark = [](bool there) { return there ? "[x] " : "[ ] "; };
  std::string text = mark(game) + std::string("Real Steel") + (game ? "" : ": not installed") + "\n" + mark(update) +
                     "Title update" + (update ? "" : ": not installed (required)") + "\n";
  size_t found = 0;
  std::string list;
  for (const uint32_t number : kOfficial) {
    const Item* item = nullptr;
    for (const Item& i : installed)
      if (i.number == number && (item == nullptr || i.missing.empty())) item = &i;
    const bool complete = item != nullptr && item->missing.empty();
    found += complete;
    char name[16];
    std::snprintf(name, sizeof(name), "Add-on %02u", unsigned(number));
    list += (item != nullptr && !complete ? "[!] " : mark(complete)) + std::string(name);
    if (item != nullptr && !complete) list += ": incomplete, add it again (" + item->missing + " is missing)";
    else if (number == 1) list += " (unlocks the full Designer)";
    list += "\n";
  }
  text += "\nAdd-ons, " + std::to_string(found) + " of " + std::to_string(std::size(kOfficial)) + " (optional):\n" + list;
  bool later = false;
  for (const Item& i : installed) later = later || (i.number >= 19 && i.missing.empty());
  if (!later) text += "\nMods and imported fighters need Add-on 19 or newer.\n";
  if (repaired > 0) text += "\nRepaired: " + std::to_string(repaired) + " add-on(s) the game could not see.\n";
  if (!packed.empty()) text += "\nStill packed, not seen by the game yet: " + std::to_string(packed.size()) + "\n";
  text.pop_back();
  return text;
}

fs::path DefaultUserRoot() {
#ifdef _WIN32
  PWSTR documents = nullptr;
  fs::path root;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &documents))) {
    root = fs::path(documents);
  }
  if (documents != nullptr) CoTaskMemFree(documents);
  if (root.empty()) {
    if (const char* profile = std::getenv("USERPROFILE")) root = fs::path(profile) / "Documents";
  }
  return root / "realsteel";
#else
  if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg != nullptr && *xdg != 0) {
    return fs::path(xdg) / "realsteel";
  }
  const char* home = std::getenv("HOME");
  if (home == nullptr || *home == 0) {
    if (const passwd* pw = getpwuid(getuid())) home = pw->pw_dir;
  }
  return fs::path(home != nullptr ? home : ".") / ".local" / "share" / "realsteel";
#endif
}

std::string Describe(const fs::path& package) {
  const stfs::Identity id = stfs::Identify(package);
  if (!id.stfs) return package.filename().string() + " (not an Xbox 360 package)";
  std::string kind;
  if (id.content_type == kTypeGame) kind = "game";
  else if (id.content_type == kTypeUpdate) kind = "title update";
  else if (id.content_type == kTypeAddon) kind = "add-on";
  else kind = "content type " + Hex8(id.content_type);
  std::string text = id.display_name + " (" + kind;
  if (id.title_id != kTitleId) text += ", title " + Hex8(id.title_id) + " - not Real Steel";
  return text + ")";
}

bool Run(const Plan& plan, const Log& log, const Progress& progress, std::string* error) {
  std::error_code ec;
  // Only add-ons, for a game that is installed already.
  const bool addons_only = plan.game.empty() && !plan.addons.empty() && GameInstalled(plan.dest);
  if (plan.game.empty() && !addons_only) return Fail(error, "No game package chosen.");
  if (plan.dest.empty()) return Fail(error, "No destination folder.");
  const fs::path user_root = plan.user_root.empty() ? DefaultUserRoot() : plan.user_root;

  // Open everything first so a bad file stops the run before anything is written.
  stfs::Package game;
  stfs::Package update;
  if (!addons_only) {
  if (!game.Open(plan.game, error)) return false;
  if (game.identity().title_id != kTitleId) {
    return Fail(error, plan.game.filename().string() + " is " + game.identity().display_name +
                           " (title " + Hex8(game.identity().title_id) + "), not Real Steel.");
  }
  if (game.Find("default.xex") == nullptr) {
    return Fail(error, plan.game.filename().string() + " is not the game itself (no default.xex inside): " +
                           Describe(plan.game));
  }
  // The title update is required: the recompiled code is the updated game's,
  // and the original default.xex alone does not start (2026-10-13).
  if (plan.update.empty()) {
    return Fail(error, "The title update package is missing. ReCompiled Steel needs it: the game is "
                       "built for the updated version. Copy it from your Xbox 360 too.");
  }
  {
    if (!update.Open(plan.update, error)) return false;
    if (update.identity().title_id != kTitleId || update.Find("default.xexp") == nullptr) {
      return Fail(error, plan.update.filename().string() + " is not a Real Steel title update: " +
                             Describe(plan.update));
    }
  }
  }
  struct Addon {
    fs::path file;
    stfs::Identity id;
    std::unique_ptr<stfs::Package> package;  // null: a folder it was unpacked into
    uint32_t number = 0;
    uint64_t bytes = 0;
  };
  std::vector<Addon> addons;
  // Adding to an installed game: what is there and complete stays as it is.
  std::vector<uint32_t> complete;
  if (addons_only) {
    for (const AddonCheck::Item& i : CheckAddons(plan.user_root, plan.dest).installed)
      if (i.number != 0 && i.missing.empty()) complete.push_back(i.number);
  }
  size_t skipped = 0;
  for (const fs::path& file : plan.addons) {
    if (!complete.empty() && std::find(complete.begin(), complete.end(), AddonNumber(file)) != complete.end()) {
      ++skipped;
      continue;
    }
    if (fs::is_directory(file, ec)) {
      const std::string missing = MissingFile(file);
      if (!missing.empty()) {
        log("Skipping " + file.filename().string() + ": this unpacked add-on is not complete, " + missing + " is missing");
        continue;
      }
      Addon addon{file, {}, nullptr, AddonNumber(file), FolderBytes(file)};
      char name[48];
      std::snprintf(name, sizeof(name), "REAL STEEL Add-on %02u", unsigned(addon.number));
      addon.id.content_type = kTypeAddon;
      addon.id.title_id = kTitleId;
      addon.id.display_name = name;
      addons.push_back(std::move(addon));
      continue;
    }
    Addon addon{file, stfs::Identify(file), std::make_unique<stfs::Package>()};
    std::string why;
    if (!addon.package->Open(file, &why) || addon.id.title_id != kTitleId ||
        addon.id.content_type != kTypeAddon) {
      log("Skipping " + file.filename().string() + ": " + (why.empty() ? Describe(file) : why));
      continue;
    }
    addon.number = AddonNumber(file);
    addon.bytes = addon.package->total_bytes();
    addons.push_back(std::move(addon));
  }

  if (skipped > 0) log(std::to_string(skipped) + " add-on(s) already installed and complete");
  if (addons_only && addons.empty()) {
    if (skipped == 0) return Fail(error, "None of these add-ons can be used.");
    if (progress) progress(1.0, "Done");
    return true;
  }

  uint64_t total = addons_only ? 0 : game.total_bytes() + update.total_bytes();
  for (const Addon& addon : addons) total += addon.bytes;
  uint64_t done_before = 0;
  auto report = [&](const std::string& what) {
    return [&, what](uint64_t done, uint64_t) {
      if (progress && total != 0) progress(double(done_before + done) / double(total), what);
    };
  };

  if (!addons_only) {
  // The game.
  const fs::path game_dir = plan.dest / "game";
  log("Game: " + game.identity().display_name + " -> " + game_dir.string());
  if (!game.Extract(game_dir, error, report("Copying the game"))) return false;
  done_before += game.total_bytes();

  // The title update: its data files beside the game, its code patch next to
  // the game's default.xex (the runtime applies it at load).
  if (!plan.update.empty()) {
    const fs::path tu_dir = plan.dest / "tu";
    log("Title update: " + update.identity().display_name + " -> " + tu_dir.string());
    if (!update.Extract(tu_dir, error, report("Copying the title update"))) return false;
    done_before += update.total_bytes();
    fs::copy_file(tu_dir / "default.xexp", game_dir / "default.xexp",
                  fs::copy_options::overwrite_existing, ec);
    if (ec) return Fail(error, "cannot copy default.xexp into " + game_dir.string());
  }
  }

  // Add-ons go where the game keeps saves, laid out the way its content
  // manager expects marketplace content (not tied to a profile).
  if (!addons.empty()) {
    const fs::path base = user_root / "0000000000000000" / Hex8(kTitleId);
    const fs::path header_dir = base / "Headers" / Hex8(kTypeAddon);
    fs::create_directories(header_dir, ec);
    if (ec) return Fail(error, "cannot create " + header_dir.string());
    // An add-on installed earlier under another name keeps that name, so the
    // game never sees the same one twice.
    std::vector<std::pair<uint32_t, std::string>> installed;
    for (fs::directory_iterator it(base / Hex8(kTypeAddon), ec), end; !ec && it != end; it.increment(ec)) {
      if (IsUnpackedAddon(it->path())) installed.emplace_back(AddonNumber(it->path()), it->path().filename().string());
    }
    for (Addon& addon : addons) {
      std::string file_name = addon.file.filename().string();
      for (const auto& [number, name] : installed) {
        if (number != 0 && number == addon.number) file_name = name;
      }
      // the package itself lies where its folder goes (copied there by hand)
      if (fs::is_regular_file(base / Hex8(kTypeAddon) / file_name, ec)) {
        char name[32];
        std::snprintf(name, sizeof(name), "REAL_STEEL_ADDON_%02u", unsigned(addon.number));
        file_name = name;
      }
      const fs::path target = base / Hex8(kTypeAddon) / file_name;
      log("Add-on: " + addon.id.display_name + " -> " + target.string());
      if (addon.package) {
        if (!addon.package->Extract(target, error, report("Copying " + addon.id.display_name))) return false;
      } else if (!fs::equivalent(addon.file, target, ec)) {  // the installed folder itself was picked: nothing to copy
        if (!CopyFolder(addon.file, target, report("Copying " + addon.id.display_name), error)) return false;
      }
      done_before += addon.bytes;
      if (!WriteHeader(header_dir / (file_name + ".header"), addon.id, file_name, error)) return false;
    }
    log(std::to_string(addons.size()) + " add-on(s) installed in " + user_root.string());
  }
  if (progress) progress(1.0, "Done");
  log("Done. Start the game from " + plan.dest.string());
  return true;
}

}  // namespace rs::setup
