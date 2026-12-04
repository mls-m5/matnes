#include "matnes_version.h"
#include <cstdio>
#include "assembler_rom.h"
#include "symbols.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <random>
#include <stdexcept>
#include <string_view>

namespace {
namespace fs = std::filesystem;
// An exclusively created sibling directory avoids races opening a predictable
// temporary filename with C++20's non-exclusive ofstream. rename stays on the
// destination filesystem; no existing destination is removed before commit.
class StagedOutput {
public:
    explicit StagedOutput(const fs::path &destination) {
        const auto parent = destination.has_parent_path() ? destination.parent_path() : fs::path(".");
        std::random_device random;
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            const auto directory = parent / (".matnes-asm-tmp-" + std::to_string(random()) + "-" + std::to_string(random()));
            if (fs::create_directory(directory)) { _directory = directory; return; }
        }
        throw std::runtime_error("could not create unique temporary output directory");
    }
    StagedOutput(const StagedOutput &) = delete;
    StagedOutput &operator=(const StagedOutput &) = delete;
    ~StagedOutput() {
        std::error_code ignored;
        fs::remove_all(_directory, ignored);
    }
    fs::path file() const { return _directory / "output.nes"; }
private:
    fs::path _directory;
};

void saveAtomically(const matnes::cartrige::RomData &rom, const fs::path &destination) {
    StagedOutput staged(destination);
    std::ofstream file(staged.file(), std::ios::binary);
    if (!file || !matnes::cartrige::saveRom(rom, file)) throw std::runtime_error("could not write temporary ROM");
    file.flush();
    if (!file) throw std::runtime_error("could not flush temporary ROM");
    file.close();
    if (file.fail()) throw std::runtime_error("could not close temporary ROM");
    fs::rename(staged.file(), destination);
}
}

int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::printf("matnes-asm %s (%s)\n", matnes::version, matnes::buildType);
        return 0;
    }
    try {
        const std::string usage = "usage: matnes-asm INPUT.asm -o OUTPUT.nes [--nrom 128|256 | --fme7 PRG_KIB] [--chr TILES.chr] "
                                  "[--mirroring horizontal|vertical] [--symbols FILE.sym]";
        if (argc < 4 || argc % 2 != 0) throw std::invalid_argument(usage);
        const fs::path inputPath(argv[1]);
        std::optional<fs::path> output;
        std::optional<fs::path> symbolPath;
        std::optional<fs::path> chrPath;
        std::optional<unsigned> nrom;
        std::optional<unsigned> fme7;
        std::optional<bool> vertical;
        for (int i = 2; i < argc; i += 2) {
            const std::string_view option(argv[i]);
            const std::string_view value(argv[i + 1]);
            if (option == "-o" && !output) output = fs::path(argv[i + 1]);
            else if (option == "--symbols" && !symbolPath) symbolPath = fs::path(argv[i + 1]);
            else if (option == "--chr" && !chrPath) chrPath = fs::path(argv[i + 1]);
            else if (option == "--nrom" && !nrom && (value == "128" || value == "256")) nrom = value == "128" ? 16u : 32u;
            else if (option == "--fme7" && !fme7 && (value == "16" || value == "32" || value == "64" || value == "128" ||
                                                      value == "256" || value == "512"))
                fme7 = static_cast<unsigned>(std::stoul(std::string(value)));
            else if (option == "--mirroring" && !vertical && (value == "horizontal" || value == "vertical")) vertical = value == "vertical";
            else throw std::invalid_argument("unknown, repeated or invalid option " + std::string(option) + "\n" + usage);
        }
        if (!output) throw std::invalid_argument(usage);
        const fs::path outputPath = *output;
        matnes::NromLayout layout;
        layout.prgKiB = nrom.value_or(16);
        layout.verticalMirroring = vertical.value_or(false);
        if (chrPath) {
            std::ifstream chr(*chrPath, std::ios::binary);
            if (!chr) throw std::runtime_error("could not open CHR file " + chrPath->string());
            layout.chrData = std::string((std::istreambuf_iterator<char>(chr)), std::istreambuf_iterator<char>());
        }
        if (symbolPath && (symbolPath->filename().empty() || *symbolPath == outputPath || *symbolPath == inputPath)) {
            throw std::invalid_argument("symbol path must name a separate file");
        }
        if (outputPath.filename().empty()) throw std::invalid_argument("output path must name a file");
        std::ifstream input(inputPath);
        if (!input) throw std::runtime_error("could not open input " + inputPath.string());
        if (fs::exists(outputPath)) {
            if (!fs::is_regular_file(outputPath)) throw std::invalid_argument("output exists and is not a regular file");
            if (fs::equivalent(inputPath, outputPath)) throw std::invalid_argument("input and output refer to the same file");
        }
        // The input path names diagnostics and anchors .include/.incbin.
        if (fme7 && (nrom || vertical)) throw std::invalid_argument("--fme7 cannot be combined with --nrom or --mirroring");
        if (fme7 && !chrPath) throw std::invalid_argument("--fme7 needs --chr");
        const auto image = matnes::assembleProgram(input, fme7 ? uint16_t{0xe000} : matnes::nromPrgStart(layout), inputPath);
        const auto rom = fme7 ? matnes::buildFme7(image, matnes::Fme7Layout{*fme7, *layout.chrData}) : matnes::buildNrom(image, layout);
        input.close();
        // Parsing and vector validation are complete before touching output.
        saveAtomically(rom, outputPath);
        if (symbolPath) {
            const fs::path temporary = symbolPath->string() + ".tmp";
            {
                std::ofstream symbols(temporary, std::ios::trunc);
                symbols << matnes::formatSymbols(image);
                if (!symbols.flush()) throw std::runtime_error("could not write " + temporary.string());
            }
            fs::rename(temporary, *symbolPath);
            std::cout << "Wrote " << symbolPath->string() << ": " << image.labels.size() << " labels, "
                      << image.constants.size() << " constants\n";
        }
        std::cout << "Wrote " << outputPath.string() << ": mapper " << rom.header.mapper() << ", " << rom.progRomData.size() << "-byte PRG, "
                  << (rom.charRomData.empty() ? std::string("CHR-RAM") : std::to_string(rom.charRomData.size()) + "-byte CHR-ROM")
                  << (layout.verticalMirroring ? ", vertical mirroring" : "") << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "matnes-asm: " << error.what() << '\n';
        return 1;
    }
}
