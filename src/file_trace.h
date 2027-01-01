#pragma once

#include <cstdint>
#include <string>
#include <vector>

class PS2Runtime;

// Every file the game opens, and where it came from: for people who change
// the game's files (docs/GAME-FILES.md).
//
// Every open goes through FileSlotOpenPath (0x1810A0, called only by
// FileSlotOpen 0x180710, which the sync reads, the size checks, the async
// loader and the sound streams all call). A hook there notes the path, lets
// the open run, and keeps what it found: the size, the file it came from and
// the sector it starts at in that file. A "cddat:" name is looked up in the
// open DATA archives' indexes (DirTableFindFile 0x182F70); a hook on that
// lookup that fills the entry itself (the European text, the Director's Cut
// files) says so with served().
//
// The opens are kept for the F1 menu's System > File log window; with
// RG_FILE_TRACE=1 each one is also a line in the log.
namespace rg::filetrace
{

void install(PS2Runtime &runtime);

// From a hook on DirTableFindFile that filled the entry at `entryAddress`
// itself, on the game's thread: the open in progress came from `source`, a
// name for people (such as "EU/ES.DAT") that outlives the call, whose first
// sector, as the game reads it, is `firstSector`: the entry's sector less it
// is where the file starts in `source`.
void served(uint32_t entryAddress, const char *source, uint32_t firstSector);

struct Open
{
    double seconds = 0.0;      // since the game started
    std::string device;        // "cddat", "cdrom", "host"...
    std::string path;          // as asked, without the device
    std::string renamed;       // the name found instead, when a hook changed it; empty when none did
    const char *how = "";      // read, size, queue, stream (who asked), or open
    std::string source;        // where it came from (DATA0_0.DAT, EU/ES.DAT, disc...); "missing" when not found
    int64_t size = -1;         // bytes; -1 when not found or not known
    bool inArchive = false;    // whether `sector` is known: a file inside `source`
    uint32_t sector = 0;       // where it starts in `source`, in 2048-byte sectors
    uint32_t times = 0;        // the opens of this name so far, this one too; 0 for a size check
    uint64_t number = 0;       // its place among every open since the start, from 1; not reused after clear()
};

// The opens kept (the last few thousand), oldest first, into `out` when
// `version` is not the current one, which it then becomes; false, and `out`
// untouched, when nothing changed. Any thread.
bool snapshot(uint64_t &version, std::vector<Open> &out);
// Forgets the opens kept and their counts (the window's Clear); the log
// keeps its lines.
void clear();

} // namespace rg::filetrace
