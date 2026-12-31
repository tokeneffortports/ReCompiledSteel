#include "primport_arena.h"

namespace rs::primport {

bool arena_fits(const Bytes&) { return false; }
void make_arena(const Bytes&, const std::filesystem::path&) { throw Error("no place to import"); }

}  // namespace rs::primport
