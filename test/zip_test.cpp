#include "board_profile.h"
#include "inflate.h"
#include "loadnes.h"
#include "rom_file.h"
#include "zip_reader.h"
#include "mls-unit-test/unittest.h"

#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace {
using namespace matnes;

// A small iNES file: 16 KiB PRG, 8 KiB CHR with long runs (good to compress).
std::string makeRom(uint8_t seed) {
    std::string rom = std::string("NES\x1a", 4) + std::string(1, '\x01') + std::string(1, '\x01') + std::string(10, '\0');
    for (int i = 0; i < 16384 + 8192; ++i) rom.push_back(static_cast<char>(i % 97 < 60 ? seed : (i * 7 + seed) & 0xff));
    return rom;
}

// Raw deflate with the fixed Huffman code (RFC 1951 3.2.6): literals, and
// back-references (distance 1..30 limited to 3..10 byte lengths) for runs.
class FixedDeflate {
public:
    std::string encode(const std::string &data) {
        put(1, 1); // BFINAL
        put(1, 2); // BTYPE = 01 (fixed)
        std::size_t i = 0;
        while (i < data.size()) {
            std::size_t length = 0;
            if (i > 0) {
                while (length < 10 && i + length < data.size() && data[i + length] == data[i - 1]) ++length;
            }
            if (length >= 3) {
                code(254 + static_cast<unsigned>(length)); // Symbols 257..264 = lengths 3..10.
                i += length;
                putReversed(0, 5); // Distance code 0 = distance 1.
            } else {
                literal(static_cast<uint8_t>(data[i++]));
            }
        }
        code(256); // End of block.
        if (_count > 0) _out.push_back(static_cast<char>(_buffer));
        return _out;
    }

private:
    void put(unsigned value, int bits) { // LSB first.
        for (int b = 0; b < bits; ++b) {
            _buffer |= ((value >> b) & 1u) << _count;
            if (++_count == 8) {
                _out.push_back(static_cast<char>(_buffer));
                _buffer = 0;
                _count = 0;
            }
        }
    }
    void putReversed(unsigned value, int bits) { // Huffman codes go MSB first.
        for (int b = bits - 1; b >= 0; --b) put((value >> b) & 1u, 1);
    }
    void literal(uint8_t value) {
        if (value < 144) putReversed(0x30u + value, 8);
        else putReversed(0x190u + (value - 144u), 9);
    }
    void code(unsigned symbol) { // 256..279: 7 bits.
        putReversed(symbol - 256u, 7);
    }
    std::string _out;
    unsigned _buffer = 0;
    int _count = 0;
};

struct Item {
    std::string name;
    std::string data;     // Uncompressed.
    uint16_t method = 0;  // 0 stored, 8 deflate (fixed Huffman), others raw.
    uint16_t flags = 0;
    bool badCrc = false;
    uint32_t claimedSize = 0; // Non-zero: lie about the unpacked size.
};

void le16(std::string &out, unsigned v) { out.push_back(static_cast<char>(v)); out.push_back(static_cast<char>(v >> 8)); }
void le32(std::string &out, uint32_t v) { le16(out, v & 0xffff); le16(out, v >> 16); }

std::string makeZip(const std::vector<Item> &items) {
    std::string file, central;
    for (const auto &item : items) {
        const std::string payload = item.method == 8 ? FixedDeflate().encode(item.data) : item.data;
        const uint32_t crc = crc32(item.data) ^ (item.badCrc ? 1u : 0u);
        const uint32_t size = item.claimedSize ? item.claimedSize : static_cast<uint32_t>(item.data.size());
        const auto offset = static_cast<uint32_t>(file.size());
        le32(file, 0x04034b50); le16(file, 20); le16(file, item.flags); le16(file, item.method);
        le16(file, 0); le16(file, 0); le32(file, crc); le32(file, static_cast<uint32_t>(payload.size())); le32(file, size);
        le16(file, static_cast<unsigned>(item.name.size())); le16(file, 0);
        file += item.name + payload;
        le32(central, 0x02014b50); le16(central, 20); le16(central, 20); le16(central, item.flags); le16(central, item.method);
        le16(central, 0); le16(central, 0); le32(central, crc); le32(central, static_cast<uint32_t>(payload.size()));
        le32(central, size); le16(central, static_cast<unsigned>(item.name.size())); le16(central, 0); le16(central, 0);
        le16(central, 0); le16(central, 0); le32(central, 0); le32(central, offset);
        central += item.name;
    }
    const auto directoryOffset = static_cast<uint32_t>(file.size());
    file += central;
    le32(file, 0x06054b50); le16(file, 0); le16(file, 0);
    le16(file, static_cast<unsigned>(items.size())); le16(file, static_cast<unsigned>(items.size()));
    le32(file, static_cast<uint32_t>(central.size())); le32(file, directoryOffset); le16(file, 0);
    return file;
}

template <typename Action> std::string errorOf(Action action) {
    try {
        action();
    } catch (const std::exception &error) {
        return error.what();
    }
    return "no error";
}

bool contains(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }
} // namespace

TEST_SUIT_BEGIN(Zip)

TEST_CASE("Fixed-Huffman deflate with back-references round-trips through inflateRaw") {
    const std::string rom = makeRom(0x42);
    const std::string packed = FixedDeflate().encode(rom);
    EXPECT_TRUE(packed.size() < rom.size() * 3 / 4); // Runs became back-references.
    EXPECT_TRUE(inflateRaw(packed, rom.size()) == rom);
    EXPECT_TRUE(contains(errorOf([&] { inflateRaw(packed, rom.size() - 1); }), "exceeds"));
}

TEST_CASE("A stored and a deflated zip give the same ROM and the same PRG+CHR CRC") {
    const std::string rom = makeRom(7);
    for (uint16_t method : {uint16_t{0}, uint16_t{8}}) {
        const std::string archive = makeZip({{"readme.txt", "hello", 0}, {"Game (E).nes", rom, method}});
        EXPECT_TRUE(zip::looksLikeZip(archive));
        const auto unpacked = romfile::unpack(archive, "Game.zip");
        EXPECT_TRUE(unpacked.bytes == rom);
        EXPECT_EQ(unpacked.entry, "Game (E).nes");
    }
    // A plain .nes passes through untouched.
    EXPECT_TRUE(romfile::unpack(rom, "Game.nes").bytes == rom);
}

TEST_CASE("Damaged and unsupported archives give clear messages") {
    const std::string rom = makeRom(3);
    EXPECT_TRUE(contains(errorOf([&] { romfile::unpack(makeZip({{"g.nes", rom, 8, 0, true}}), "Bad.zip"); }),
                         "Bad.zip: zip: g.nes is damaged (CRC-32 mismatch)"));
    EXPECT_TRUE(contains(errorOf([&] { romfile::unpack(makeZip({{"notes.txt", "x"}, {"art/", ""}}), "Empty.zip"); }),
                         "Empty.zip contains no .nes file (it has: notes.txt)"));
    EXPECT_TRUE(contains(errorOf([&] { romfile::unpack(makeZip({{"g.nes", rom, 0, 1}}), "Locked.zip"); }),
                         "encrypted"));
    EXPECT_TRUE(contains(errorOf([&] { romfile::unpack(makeZip({{"g.nes", rom, 12}}), "Bzip.zip"); }),
                         "compression method 12; only stored (0) and deflate (8) are supported"));
    // Zip bomb guards: a huge declared size is refused before inflating, and a
    // stream that inflates past its declared size stops at that size.
    EXPECT_TRUE(contains(errorOf([&] { romfile::unpack(makeZip({{"g.nes", rom, 8, 0, false, 9u << 20}}), "Big.zip"); }),
                         "the limit is 8388608"));
    EXPECT_TRUE(contains(errorOf([&] { romfile::unpack(makeZip({{"g.nes", rom, 8, 0, false, 1000}}), "Lie.zip"); }),
                         "exceeds 1000 bytes"));
    std::string zip64 = makeZip({{"g.nes", rom}});
    zip64.replace(zip64.size() - 6, 4, "\xff\xff\xff\xff"); // Central directory offset 0xFFFFFFFF.
    EXPECT_TRUE(contains(errorOf([&] { romfile::unpack(zip64, "Huge.zip"); }), "ZIP64 archives are not supported"));
    EXPECT_TRUE(contains(errorOf([&] { romfile::unpack(std::string("PK\x03\x04 truncated", 14), "Cut.zip"); }),
                         "Cut.zip: zip:"));
}

TEST_CASE("Several .nes files need a choice; macOS metadata is ignored") {
    const std::string a = makeRom(1), b = makeRom(2);
    const std::string archive = makeZip({{"__MACOSX/._A.nes", "junk"}, {"set/A.nes", a, 8}, {"set/B.nes", b},
                                         {"set/._B.nes", "junk"}});
    EXPECT_TRUE(romfile::nesEntries(archive) == std::vector<std::string>({"set/A.nes", "set/B.nes"}));
    try {
        romfile::unpack(archive, "Set.zip");
        EXPECT_TRUE(false);
    } catch (const romfile::ChoiceNeeded &choice) {
        EXPECT_EQ(choice.entries().size(), 2u);
        EXPECT_TRUE(contains(choice.what(), "Set.zip contains several .nes files: set/A.nes, set/B.nes"));
    }
    EXPECT_TRUE(romfile::unpack(archive, "Set.zip", "set/B.nes").bytes == b);
    EXPECT_TRUE(romfile::unpack(archive, "Set.zip", "A.nes").bytes == a); // Unique file name inside a folder.
    EXPECT_TRUE(contains(errorOf([&] { romfile::unpack(archive, "Set.zip", "C.nes"); }), "has no .nes entry named C.nes"));
}

TEST_CASE("Files on disk: FILE.zip, ARCHIVE.zip/ENTRY.nes and loadRom") {
    const auto root = std::filesystem::temp_directory_path() / ("matnes-zip-" + std::to_string(::getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    const std::string a = makeRom(1), b = makeRom(2);
    std::ofstream(root / "One.zip", std::ios::binary) << makeZip({{"One.nes", a, 8}});
    std::ofstream(root / "Two.zip", std::ios::binary) << makeZip({{"A.nes", a}, {"B.nes", b, 8}});
    EXPECT_TRUE(romfile::read(root / "One.zip") == a);
    EXPECT_TRUE(romfile::read(root / "Two.zip" / "B.nes") == b);
    EXPECT_TRUE(contains(errorOf([&] { romfile::read(root / "Two.zip"); }), "contains several .nes files"));
    EXPECT_TRUE(contains(errorOf([&] { romfile::read(root / "Missing.zip"); }), "could not be opened"));
    EXPECT_EQ(romfile::sideFileBase(root / "Two.zip" / "B.nes"), (root / "Two.zip").string() + ".B.nes");
    EXPECT_EQ(romfile::sideFileBase(root / "One.zip"), (root / "One.zip").string());
    std::istringstream plain(b, std::ios::binary);
    EXPECT_EQ(prgChrCrc32(cartrige::loadRom(root / "Two.zip" / "B.nes")), prgChrCrc32(cartrige::loadRom(plain)));
    EXPECT_TRUE(romfile::isRomName("x.ZIP") && romfile::isRomName("y.nes") && !romfile::isRomName("z.txt"));
    std::filesystem::remove_all(root);
}

TEST_CASE("Region tags in file names: (Europe) and friends are PAL, (USA)/(Japan) NTSC, mixed or none unknown") {
    using R = cartrige::NameRegion;
    EXPECT_TRUE(romfile::regionFromName("Super Mario Bros. 3 (Europe).nes") == R::Pal);
    EXPECT_TRUE(romfile::regionFromName("roms/Game (E) [!].nes") == R::Pal);
    EXPECT_TRUE(romfile::regionFromName("Game (Germany) (Rev A).zip") == R::Pal);
    EXPECT_TRUE(romfile::regionFromName("Game (Australia).nes") == R::Pal);
    EXPECT_TRUE(romfile::regionFromName("Game (PAL).nes") == R::Pal);
    EXPECT_TRUE(romfile::regionFromName("Game (Scandinavia, France).nes") == R::Pal);
    EXPECT_TRUE(romfile::regionFromName("Super Mario Bros. (Japan, USA).zip") == R::Ntsc);
    EXPECT_TRUE(romfile::regionFromName("Game (U) [a1].nes") == R::Ntsc);
    EXPECT_TRUE(romfile::regionFromName("Game (J).nes") == R::Ntsc);
    EXPECT_TRUE(romfile::regionFromName("Game (USA, Europe).nes") == R::Unknown);
    EXPECT_TRUE(romfile::regionFromName("Game (World).nes") == R::Unknown);
    EXPECT_TRUE(romfile::regionFromName("Game [a].nes") == R::Unknown); // Dump flags, not a region.
    EXPECT_TRUE(romfile::regionFromName("Europe Games (Hack)/Game.nes") == R::Unknown); // Folders do not count.

    // The entry's name wins; the archive's name is the fallback.
    const auto rom = makeRom(5);
    EXPECT_TRUE(romfile::unpack(makeZip({{"Game (Europe).nes", rom}}), "Game (USA).zip").nameRegion == R::Pal);
    EXPECT_TRUE(romfile::unpack(makeZip({{"game.nes", rom}}), "Game (Europe).zip").nameRegion == R::Pal);
    EXPECT_TRUE(romfile::unpack(rom, "Game (U).nes").nameRegion == R::Ntsc);
}

TEST_SUIT_END
