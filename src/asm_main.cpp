#include "assembler_rom.h"
#include "symbols.h"

#include <filesystem>
#include <fstream>
#include <iostream>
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
    try {
        if ((argc != 4 && argc != 6) || std::string_view(argv[2]) != "-o" ||
            (argc == 6 && std::string_view(argv[4]) != "--symbols")) {
            throw std::invalid_argument("usage: matnes-asm INPUT.asm -o OUTPUT.nes [--symbols FILE.sym]");
        }
        const fs::path inputPath(argv[1]);
        const fs::path outputPath(argv[3]);
        const std::optional<fs::path> symbolPath = argc == 6 ? std::optional<fs::path>(argv[5]) : std::nullopt;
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
        const auto image = matnes::assembleProgram(input, matnes::nromAssemblyStart, inputPath);
        const auto rom = matnes::buildNromAssembly(image);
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
        std::cout << "Wrote " << outputPath.string() << ": mapper 0, 16384-byte PRG, CHR-RAM\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "matnes-asm: " << error.what() << '\n';
        return 1;
    }
}
