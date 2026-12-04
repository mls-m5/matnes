#include "zip_reader.h"

#include "board_profile.h" // crc32
#include "inflate.h"

#include <stdexcept>

namespace matnes::zip {
namespace {
constexpr uint32_t localSignature = 0x04034b50u;
constexpr uint32_t centralSignature = 0x02014b50u;
constexpr uint32_t endSignature = 0x06054b50u;
constexpr uint32_t zip64LocatorSignature = 0x07064b50u;
constexpr std::size_t endSize = 22;
constexpr std::size_t centralSize = 46;
constexpr std::size_t localSize = 30;
constexpr std::size_t maxEntries = 65535;

[[noreturn]] void fail(const std::string &message) { throw std::invalid_argument("zip: " + message); }

uint16_t read16(std::string_view data, std::size_t at) {
    if (at + 2 > data.size()) fail("the archive is truncated");
    return static_cast<uint16_t>(static_cast<uint8_t>(data[at]) | (static_cast<uint8_t>(data[at + 1]) << 8));
}

uint32_t read32(std::string_view data, std::size_t at) {
    return static_cast<uint32_t>(read16(data, at)) | (static_cast<uint32_t>(read16(data, at + 2)) << 16);
}

// The end-of-central-directory record: the last one, searched backwards over
// at most the 64 KiB comment.
std::size_t findEnd(std::string_view file) {
    if (file.size() < endSize) fail("the file is too short to be a zip archive");
    const std::size_t lowest = file.size() > endSize + 0xffff ? file.size() - endSize - 0xffff : 0;
    for (std::size_t at = file.size() - endSize + 1; at-- > lowest;) {
        if (read32(file, at) == endSignature) return at;
    }
    fail("no central directory (not a zip archive, or truncated)");
}
} // namespace

bool looksLikeZip(std::string_view file) {
    return file.size() >= 4 && file[0] == 'P' && file[1] == 'K' &&
           ((file[2] == 3 && file[3] == 4) || (file[2] == 5 && file[3] == 6));
}

std::vector<Entry> list(std::string_view file) {
    const std::size_t end = findEnd(file);
    if (end >= 20 && read32(file, end - 20) == zip64LocatorSignature) fail("ZIP64 archives are not supported");
    const uint16_t disk = read16(file, end + 4), directoryDisk = read16(file, end + 6);
    const uint16_t onDisk = read16(file, end + 8), total = read16(file, end + 10);
    const uint32_t directorySize = read32(file, end + 12), directoryOffset = read32(file, end + 16);
    if (total == 0xffff || directorySize == 0xffffffffu || directoryOffset == 0xffffffffu) {
        fail("ZIP64 archives are not supported");
    }
    if (disk != 0 || directoryDisk != 0 || onDisk != total) fail("multi-part (split) archives are not supported");
    if (static_cast<uint64_t>(directoryOffset) + directorySize > end) fail("the central directory lies outside the file");

    std::vector<Entry> entries;
    std::size_t at = directoryOffset;
    for (unsigned i = 0; i < total; ++i) {
        if (entries.size() >= maxEntries) fail("too many entries");
        if (read32(file, at) != centralSignature) fail("damaged central directory");
        Entry entry;
        entry.flags = read16(file, at + 8);
        entry.method = read16(file, at + 10);
        entry.crc = read32(file, at + 16);
        entry.compressedSize = read32(file, at + 20);
        entry.size = read32(file, at + 24);
        const uint16_t nameLength = read16(file, at + 28), extraLength = read16(file, at + 30);
        const uint16_t commentLength = read16(file, at + 32);
        entry.localHeaderOffset = read32(file, at + 42);
        if (entry.compressedSize == 0xffffffffu || entry.size == 0xffffffffu || entry.localHeaderOffset == 0xffffffffu) {
            fail("ZIP64 archives are not supported");
        }
        if (at + centralSize + nameLength > file.size()) fail("the archive is truncated");
        entry.name = std::string(file.substr(at + centralSize, nameLength));
        entries.push_back(std::move(entry));
        at += centralSize + nameLength + extraLength + commentLength;
        if (at > end) fail("damaged central directory");
    }
    return entries;
}

std::string extract(std::string_view file, const Entry &entry, std::size_t maxSize) {
    if ((entry.flags & 0x0001u) != 0) fail(entry.name + " is encrypted; encrypted archives are not supported");
    if (entry.method != 0 && entry.method != 8) {
        fail(entry.name + " uses compression method " + std::to_string(entry.method) +
             "; only stored (0) and deflate (8) are supported");
    }
    if (entry.size > maxSize) {
        fail(entry.name + " is " + std::to_string(entry.size) + " bytes unpacked; the limit is " +
             std::to_string(maxSize));
    }
    const std::size_t local = entry.localHeaderOffset;
    if (read32(file, local) != localSignature) fail("damaged local header for " + entry.name);
    const std::size_t dataStart = local + localSize + read16(file, local + 26) + read16(file, local + 28);
    if (dataStart + entry.compressedSize > file.size()) fail(entry.name + " is truncated");
    const std::string_view data = file.substr(dataStart, entry.compressedSize);

    std::string out;
    if (entry.method == 0) {
        if (entry.compressedSize != entry.size) fail(entry.name + ": stored sizes disagree");
        out = std::string(data);
    } else {
        try {
            out = inflateRaw(data, entry.size);
        } catch (const std::invalid_argument &error) {
            fail(entry.name + ": " + error.what());
        }
    }
    if (out.size() != entry.size) fail(entry.name + " unpacks to a different size than recorded");
    if (crc32(out) != entry.crc) fail(entry.name + " is damaged (CRC-32 mismatch)");
    return out;
}

} // namespace matnes::zip
