#include "png_indexed.h"

#include "board_profile.h" // crc32

#include <array>
#include <stdexcept>

namespace matnes {
namespace {
[[noreturn]] void fail(const std::string &message) { throw std::invalid_argument(message); }

class BitReader {
public:
    explicit BitReader(std::string_view data) : _data(data) {}
    unsigned bits(int count) {
        while (_count < count) {
            if (_pos >= _data.size()) fail("deflate stream ends early");
            _buffer |= static_cast<uint32_t>(static_cast<uint8_t>(_data[_pos++])) << _count;
            _count += 8;
        }
        const unsigned value = _buffer & ((1u << count) - 1u);
        _buffer >>= count;
        _count -= count;
        return value;
    }
    void alignToByte() { _buffer = 0; _count = 0; } // Fewer than 8 bits are ever buffered.
    uint8_t byte() {
        if (_pos >= _data.size()) fail("deflate stream ends early");
        return static_cast<uint8_t>(_data[_pos++]);
    }
    std::size_t position() const { return _pos; }
private:
    std::string_view _data;
    std::size_t _pos = 0;
    uint32_t _buffer = 0;
    int _count = 0;
};

// Canonical Huffman table in the style of zlib's "puff" reference decoder.
struct Huffman {
    std::array<uint16_t, 16> count{};
    std::vector<uint16_t> symbol;
    Huffman(const uint8_t *lengths, unsigned n) : symbol(n) {
        for (unsigned i = 0; i < n; ++i) ++count[lengths[i]];
        count[0] = 0;
        int left = 1;
        for (int len = 1; len < 16; ++len) {
            left = left * 2 - count[len];
            if (left < 0) fail("over-subscribed Huffman code");
        }
        std::array<uint16_t, 16> offset{};
        for (int len = 1; len < 15; ++len) offset[len + 1] = static_cast<uint16_t>(offset[len] + count[len]);
        for (unsigned i = 0; i < n; ++i) {
            if (lengths[i] != 0) symbol[offset[lengths[i]]++] = static_cast<uint16_t>(i);
        }
    }
    unsigned decode(BitReader &in) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= static_cast<int>(in.bits(1));
            const int n = count[len];
            if (code - n < first) return symbol[static_cast<std::size_t>(index + (code - first))];
            index += n;
            first += n;
            first <<= 1;
            code <<= 1;
        }
        fail("invalid Huffman code");
    }
};

constexpr std::array<uint16_t, 29> lengthBase = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                                 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<uint8_t, 29> lengthExtra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<uint16_t, 30> distanceBase = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
                                                   193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
                                                   6145, 8193, 12289, 16385, 24577};
constexpr std::array<uint8_t, 30> distanceExtra = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                                   6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

void inflateBlock(BitReader &in, std::string &out, const Huffman &lengths, const Huffman &distances) {
    while (true) {
        const unsigned symbol = lengths.decode(in);
        if (symbol < 256) {
            out.push_back(static_cast<char>(symbol));
        } else if (symbol == 256) {
            return;
        } else {
            const unsigned index = symbol - 257;
            if (index >= 29) fail("invalid deflate length symbol");
            const unsigned length = lengthBase[index] + in.bits(lengthExtra[index]);
            const unsigned distanceSymbol = distances.decode(in);
            if (distanceSymbol >= 30) fail("invalid deflate distance symbol");
            const std::size_t distance = distanceBase[distanceSymbol] + in.bits(distanceExtra[distanceSymbol]);
            if (distance > out.size()) fail("deflate distance before start of output");
            for (unsigned i = 0; i < length; ++i) out.push_back(out[out.size() - distance]);
        }
        if (out.size() > (64u << 20)) fail("inflated data exceeds 64 MiB");
    }
}

uint32_t readBig32(std::string_view data, std::size_t at) {
    return (static_cast<uint32_t>(static_cast<uint8_t>(data[at])) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(data[at + 1])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(data[at + 2])) << 8) |
           static_cast<uint32_t>(static_cast<uint8_t>(data[at + 3]));
}

uint8_t paeth(int a, int b, int c) {
    const int p = a + b - c;
    const int pa = p > a ? p - a : a - p;
    const int pb = p > b ? p - b : b - p;
    const int pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc) return static_cast<uint8_t>(a);
    return static_cast<uint8_t>(pb <= pc ? b : c);
}
} // namespace

std::string inflateZlib(std::string_view stream) {
    if (stream.size() < 6) fail("zlib stream too short");
    const auto cmf = static_cast<uint8_t>(stream[0]);
    const auto flg = static_cast<uint8_t>(stream[1]);
    if ((cmf & 0x0f) != 8 || (cmf >> 4) > 7) fail("zlib stream is not deflate");
    if (((cmf << 8) | flg) % 31 != 0) fail("zlib header check failed");
    if ((flg & 0x20) != 0) fail("zlib preset dictionaries are not supported");
    BitReader in(stream.substr(2));
    std::string out;
    bool last = false;
    while (!last) {
        last = in.bits(1) != 0;
        const unsigned type = in.bits(2);
        if (type == 0) {
            in.alignToByte();
            const unsigned length = in.byte() | (in.byte() << 8);
            const unsigned inverse = in.byte() | (in.byte() << 8);
            if ((length ^ 0xffffu) != inverse) fail("stored deflate block length check failed");
            for (unsigned i = 0; i < length; ++i) out.push_back(static_cast<char>(in.byte()));
        } else if (type == 1) {
            std::array<uint8_t, 288> fixedLengths{};
            for (unsigned i = 0; i < 288; ++i) fixedLengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            std::array<uint8_t, 30> fixedDistances{};
            fixedDistances.fill(5);
            inflateBlock(in, out, Huffman(fixedLengths.data(), 288), Huffman(fixedDistances.data(), 30));
        } else if (type == 2) {
            const unsigned literalCount = in.bits(5) + 257;
            const unsigned distanceCount = in.bits(5) + 1;
            const unsigned codeCount = in.bits(4) + 4;
            if (literalCount > 286 || distanceCount > 30) fail("bad dynamic deflate counts");
            static constexpr std::array<uint8_t, 19> order = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            std::array<uint8_t, 19> codeLengths{};
            for (unsigned i = 0; i < codeCount; ++i) codeLengths[order[i]] = static_cast<uint8_t>(in.bits(3));
            const Huffman codes(codeLengths.data(), 19);
            std::array<uint8_t, 316> lengths{};
            unsigned index = 0;
            while (index < literalCount + distanceCount) {
                const unsigned symbol = codes.decode(in);
                if (symbol < 16) {
                    lengths[index++] = static_cast<uint8_t>(symbol);
                    continue;
                }
                uint8_t repeated = 0;
                unsigned times = 0;
                if (symbol == 16) {
                    if (index == 0) fail("deflate repeat without previous length");
                    repeated = lengths[index - 1];
                    times = 3 + in.bits(2);
                } else if (symbol == 17) {
                    times = 3 + in.bits(3);
                } else {
                    times = 11 + in.bits(7);
                }
                if (index + times > literalCount + distanceCount) fail("deflate code lengths overflow");
                while (times-- != 0) lengths[index++] = repeated;
            }
            if (lengths[256] == 0) fail("deflate block lacks an end code");
            inflateBlock(in, out, Huffman(lengths.data(), literalCount), Huffman(lengths.data() + literalCount, distanceCount));
        } else {
            fail("invalid deflate block type");
        }
    }
    in.alignToByte();
    const std::size_t trailer = 2 + in.position();
    if (trailer + 4 > stream.size()) fail("zlib stream lacks its Adler-32");
    uint32_t a = 1, b = 0;
    for (const char c : out) {
        a = (a + static_cast<uint8_t>(c)) % 65521u;
        b = (b + a) % 65521u;
    }
    if (((b << 16) | a) != readBig32(stream, trailer)) fail("zlib Adler-32 mismatch");
    return out;
}

IndexedImage decodeIndexedPng(std::string_view file) {
    static constexpr std::string_view signature("\x89PNG\r\n\x1a\n", 8);
    if (file.substr(0, 8) != signature) fail("not a PNG file");
    std::size_t pos = 8;
    IndexedImage image;
    unsigned depth = 0;
    bool header = false;
    bool palette = false;
    bool end = false;
    std::string compressed;
    while (!end) {
        if (pos + 12 > file.size()) fail("PNG ends without IEND");
        const uint32_t length = readBig32(file, pos);
        if (length > file.size() - pos - 12) fail("PNG chunk exceeds file");
        const auto type = file.substr(pos + 4, 4);
        const auto data = file.substr(pos + 8, length);
        if (crc32(file.substr(pos + 4, 4 + length)) != readBig32(file, pos + 8 + length)) {
            fail("PNG chunk " + std::string(type) + " has a bad CRC");
        }
        pos += 12 + length;
        if (type == "IHDR") {
            if (length != 13) fail("bad IHDR");
            image.width = readBig32(data, 0);
            image.height = readBig32(data, 4);
            depth = static_cast<uint8_t>(data[8]);
            const auto colorType = static_cast<uint8_t>(data[9]);
            if (colorType != 3) fail("expected an indexed (palette) PNG, got colour type " + std::to_string(colorType));
            if (depth != 1 && depth != 2 && depth != 4 && depth != 8) fail("bad indexed PNG bit depth");
            if (data[10] != 0 || data[11] != 0) fail("unsupported PNG compression or filter method");
            if (data[12] != 0) fail("interlaced PNGs are not supported");
            if (image.width == 0 || image.height == 0 || image.width > 4096 || image.height > 4096) fail("PNG size outside 1..4096");
            header = true;
        } else if (type == "PLTE") {
            if (length == 0 || length % 3 != 0) fail("bad PLTE chunk");
            image.paletteSize = length / 3;
            palette = true;
        } else if (type == "IDAT") {
            compressed.append(data);
        } else if (type == "IEND") {
            end = true;
        } else if ((static_cast<uint8_t>(type[0]) & 0x20) == 0) {
            fail("unsupported critical PNG chunk " + std::string(type));
        }
    }
    if (!header) fail("PNG lacks IHDR");
    if (!palette) fail("indexed PNG lacks PLTE");
    const std::string raw = inflateZlib(compressed);
    const std::size_t stride = (static_cast<std::size_t>(image.width) * depth + 7) / 8;
    if (raw.size() != (stride + 1) * image.height) fail("PNG image data has the wrong size");
    std::vector<uint8_t> previous(stride, 0);
    std::vector<uint8_t> row(stride);
    image.indices.resize(static_cast<std::size_t>(image.width) * image.height);
    for (unsigned y = 0; y < image.height; ++y) {
        const std::size_t base = y * (stride + 1);
        const auto filter = static_cast<uint8_t>(raw[base]);
        for (std::size_t i = 0; i < stride; ++i) {
            const int x = static_cast<uint8_t>(raw[base + 1 + i]);
            const int a = i > 0 ? row[i - 1] : 0; // Indexed images have one byte per pixel step.
            const int b = previous[i];
            const int c = i > 0 ? previous[i - 1] : 0;
            int value = 0;
            switch (filter) {
            case 0: value = x; break;
            case 1: value = x + a; break;
            case 2: value = x + b; break;
            case 3: value = x + (a + b) / 2; break;
            case 4: value = x + paeth(a, b, c); break;
            default: fail("bad PNG filter type " + std::to_string(filter));
            }
            row[i] = static_cast<uint8_t>(value);
        }
        for (unsigned x = 0; x < image.width; ++x) {
            const std::size_t bit = static_cast<std::size_t>(x) * depth;
            const unsigned shift = 8 - depth - static_cast<unsigned>(bit % 8);
            const auto index = static_cast<uint8_t>((row[bit / 8] >> shift) & ((1u << depth) - 1u));
            if (index >= image.paletteSize) fail("pixel uses an index outside the palette");
            image.indices[static_cast<std::size_t>(y) * image.width + x] = index;
        }
        previous.swap(row);
    }
    return image;
}
} // namespace matnes
