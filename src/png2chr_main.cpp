#include "chr_tiles.h"
#include "matnes_version.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>

int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::printf("matnes-png2chr %s (%s)\n", matnes::version, matnes::buildType);
        return 0;
    }
    try {
        if (argc != 4 || std::string_view(argv[2]) != "-o") {
            throw std::invalid_argument("usage: matnes-png2chr IMAGE.png -o TILES.chr");
        }
        const std::filesystem::path input(argv[1]);
        const std::filesystem::path output(argv[3]);
        std::ifstream file(input, std::ios::binary);
        if (!file) throw std::runtime_error("could not open " + input.string());
        const std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        const auto image = matnes::decodeIndexedPng(bytes);
        const auto chr = matnes::encodeChr(image);
        const std::filesystem::path temporary = output.string() + ".tmp";
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            out.write(chr.data(), static_cast<std::streamsize>(chr.size()));
            if (!out.flush()) throw std::runtime_error("could not write " + temporary.string());
        }
        std::filesystem::rename(temporary, output);
        std::cout << "Wrote " << output.string() << ": " << chr.size() / 16 << " tiles, " << chr.size() << " bytes from "
                  << image.width << "x" << image.height << " image\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "matnes-png2chr: " << error.what() << '\n';
        return 1;
    }
}
