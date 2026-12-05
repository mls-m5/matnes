#include "png_writer.h"

#include "board_profile.h"
#include "nes_ppu.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace matnes {
namespace {
void put32(std::string &out, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<char>((value >> shift) & 0xffu));
}

void chunk(std::string &out, const char *type, const std::string &data) {
    put32(out, static_cast<uint32_t>(data.size()));
    const std::string body = std::string(type, 4) + data;
    out += body;
    put32(out, crc32(body));
}
} // namespace

std::string encodeNesPng(unsigned width, unsigned height, const std::vector<uint8_t> &indices) {
    if (width == 0 || height == 0 || indices.size() != static_cast<std::size_t>(width) * height) {
        throw std::invalid_argument("PNG: image size does not match its pixels");
    }
    std::string out("\x89PNG\r\n\x1a\n", 8);
    std::string header;
    put32(header, width);
    put32(header, height);
    header += std::string("\x08\x03\x00\x00\x00", 5); // 8-bit, indexed, deflate, filter 0, no interlace.
    chunk(out, "IHDR", header);
    std::string palette, alpha;
    for (const auto &pixel : nesRgbPalette()) {
        palette.push_back(static_cast<char>(pixel[0]));
        palette.push_back(static_cast<char>(pixel[1]));
        palette.push_back(static_cast<char>(pixel[2]));
        alpha.push_back(static_cast<char>(0xff));
    }
    palette += std::string(3, '\0');
    alpha.push_back('\0');
    chunk(out, "PLTE", palette);
    chunk(out, "tRNS", alpha);

    // Raw scanlines (filter byte 0) in stored deflate blocks inside a zlib stream.
    std::string raw;
    raw.reserve(static_cast<std::size_t>(width + 1) * height);
    for (unsigned y = 0; y < height; ++y) {
        raw.push_back('\0');
        raw.append(reinterpret_cast<const char *>(indices.data()) + static_cast<std::size_t>(y) * width, width);
    }
    std::string zlib("\x78\x01", 2);
    for (std::size_t at = 0; at < raw.size() || at == 0;) {
        const std::size_t length = std::min<std::size_t>(raw.size() - at, 65535);
        const bool last = at + length == raw.size();
        zlib.push_back(static_cast<char>(last ? 1 : 0));
        zlib.push_back(static_cast<char>(length & 0xffu));
        zlib.push_back(static_cast<char>(length >> 8));
        zlib.push_back(static_cast<char>(~length & 0xffu));
        zlib.push_back(static_cast<char>((~length >> 8) & 0xffu));
        zlib.append(raw, at, length);
        at += length;
        if (last) break;
    }
    uint32_t a = 1, b = 0;
    for (unsigned char c : raw) {
        a = (a + c) % 65521u;
        b = (b + a) % 65521u;
    }
    put32(zlib, (b << 16) | a);
    chunk(out, "IDAT", zlib);
    chunk(out, "IEND", {});
    return out;
}

void writeNesPng(const std::string &path, unsigned width, unsigned height, const std::vector<uint8_t> &indices) {
    const std::string bytes = encodeNesPng(width, height, indices);
    const std::string temporary = path + ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!out.flush()) throw std::runtime_error("cannot write " + temporary);
    }
    std::filesystem::rename(temporary, path);
}
} // namespace matnes
