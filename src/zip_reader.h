#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Minimal, dependency-free zip reader for ROM archives: the central directory,
// stored (0) and deflate (8) entries, CRC-32 checked. Zip64, encrypted entries,
// multi-disk archives and other compression methods are rejected with a clear
// std::invalid_argument, and every size is capped (zip bombs).
namespace matnes::zip {

struct Entry {
    std::string name;            // As stored, '/' separated.
    uint16_t flags = 0;
    uint16_t method = 0;
    uint32_t crc = 0;
    uint32_t compressedSize = 0;
    uint32_t size = 0;
    uint32_t localHeaderOffset = 0;
    bool directory() const { return !name.empty() && name.back() == '/'; }
};

// True when the bytes start like a zip file (local header or empty archive).
bool looksLikeZip(std::string_view file);

// The central directory. Throws on a damaged or unsupported archive.
std::vector<Entry> list(std::string_view file);

// One entry's bytes, at most maxSize (refused before inflating if the entry
// says it is larger). The CRC-32 and size are verified.
std::string extract(std::string_view file, const Entry &entry, std::size_t maxSize);

} // namespace matnes::zip
