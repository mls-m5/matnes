#include "rom_file.h"

#include "board_profile.h"
#include "loadnes.h"
#include "zip_reader.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <system_error>

namespace matnes::romfile {
namespace {
std::string lower(std::string_view text) {
    std::string out(text);
    for (char &c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool endsWith(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && lower(text.substr(text.size() - suffix.size())) == suffix;
}

std::string joined(const std::vector<std::string> &names) {
    std::string out;
    for (const auto &name : names) out += (out.empty() ? "" : ", ") + name;
    return out;
}

std::string readWhole(const std::filesystem::path &path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error) throw std::runtime_error(path.string() + " could not be opened");
    if (size > maxArchiveSize) {
        throw std::runtime_error(path.string() + " is larger than " + std::to_string(maxArchiveSize >> 20) + " MiB");
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error(path.string() + " could not be opened");
    return {std::istreambuf_iterator<char>(file), {}};
}

// Zip errors name the archive: "Game.zip: zip: Game.nes is damaged (CRC-32 mismatch)".
template <typename Action> auto inArchive(const std::string &archive, Action action) {
    try {
        return action();
    } catch (const std::invalid_argument &error) {
        throw std::invalid_argument(archive + ": " + error.what());
    }
}

bool isRegularFile(const std::filesystem::path &path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

// ARCHIVE.zip/ENTRY: the existing .zip file and the rest of the path.
std::optional<std::pair<std::filesystem::path, std::string>> zipMember(const std::filesystem::path &reference) {
    std::filesystem::path archive;
    for (auto part = reference.begin(); part != reference.end(); ++part) {
        archive /= *part;
        if (endsWith(part->string(), ".zip") && isRegularFile(archive)) {
            std::filesystem::path entry;
            for (auto rest = std::next(part); rest != reference.end(); ++rest) entry /= *rest;
            if (entry.empty()) return std::nullopt;
            return std::pair{archive, entry.generic_string()};
        }
    }
    return std::nullopt;
}
} // namespace

ChoiceNeeded::ChoiceNeeded(const std::string &archive, std::vector<std::string> entries)
    : std::runtime_error(archive + " contains several .nes files: " + joined(entries) +
                         ". Choose one (on the command line: " + archive + "/" +
                         (entries.empty() ? std::string("NAME.nes") : entries.front()) + ")"),
      _entries(std::move(entries)) {}

std::vector<std::string> nesEntries(std::string_view zipBytes) {
    std::vector<std::string> names;
    for (const auto &entry : zip::list(zipBytes)) {
        if (entry.directory() || !endsWith(entry.name, ".nes")) continue;
        const auto slash = entry.name.rfind('/');
        const std::string_view base = slash == std::string::npos ? std::string_view(entry.name)
                                                                 : std::string_view(entry.name).substr(slash + 1);
        if (entry.name.starts_with("__MACOSX/") || base.starts_with("._")) continue; // macOS metadata.
        names.push_back(entry.name);
    }
    return names;
}

Unpacked unpack(std::string bytes, std::string_view fileName, std::string_view entry) {
    if (!zip::looksLikeZip(bytes)) {
        if (!entry.empty()) throw std::invalid_argument(std::string(fileName) + " is not a zip archive");
        return {std::move(bytes), {}, regionFromName(fileName)};
    }
    const std::string archive(fileName);
    const auto entries = inArchive(archive, [&] { return zip::list(bytes); });
    const auto names = inArchive(archive, [&] { return nesEntries(bytes); });
    std::string chosen;
    if (!entry.empty()) {
        // An exact name, or a unique match on the file name inside folders.
        const auto exact = std::find(names.begin(), names.end(), entry);
        if (exact != names.end()) {
            chosen = *exact;
        } else {
            std::vector<std::string> byBase;
            for (const auto &name : names) {
                if (name.ends_with("/" + std::string(entry))) byBase.push_back(name);
            }
            if (byBase.size() != 1) {
                throw std::invalid_argument(archive + " has no .nes entry named " + std::string(entry) +
                                            (names.empty() ? "" : "; it has: " + joined(names)));
            }
            chosen = byBase.front();
        }
    } else if (names.empty()) {
        std::vector<std::string> others;
        for (const auto &item : entries) {
            if (!item.directory() && others.size() < 5) others.push_back(item.name);
        }
        throw std::invalid_argument(archive + " contains no .nes file" +
                                    (others.empty() ? std::string(" (it is empty)") : " (it has: " + joined(others) + ")"));
    } else if (names.size() > 1) {
        throw ChoiceNeeded(archive, names);
    } else {
        chosen = names.front();
    }
    const auto found = std::find_if(entries.begin(), entries.end(), [&](const auto &item) { return item.name == chosen; });
    const auto region = regionFromName(chosen) != cartrige::NameRegion::Unknown ? regionFromName(chosen)
                                                                                 : regionFromName(fileName);
    return {inArchive(archive, [&] { return zip::extract(bytes, *found, maxRomSize); }), chosen, region};
}

Unpacked readUnpacked(const std::filesystem::path &reference) {
    if (isRegularFile(reference)) {
        return unpack(readWhole(reference), reference.string());
    }
    if (const auto member = zipMember(reference)) {
        return unpack(readWhole(member->first), member->first.string(), member->second);
    }
    throw std::runtime_error(reference.string() + " could not be opened");
}

std::string read(const std::filesystem::path &reference) { return readUnpacked(reference).bytes; }

cartrige::NameRegion regionFromName(std::string_view name) {
    static constexpr std::string_view pal[] = {"europe", "e", "pal", "australia", "germany", "france", "scandinavia",
                                               "spain", "italy", "netherlands", "sweden", "uk", "united kingdom"};
    static constexpr std::string_view ntsc[] = {"usa", "japan", "u", "j", "ntsc", "canada"};
    // Only the file name, not folders.
    if (const auto slash = name.find_last_of("/\\"); slash != std::string_view::npos) name.remove_prefix(slash + 1);
    bool isPal = false, isNtsc = false;
    // (...) only: [...] holds dump flags such as [!], [a] or [h1].
    for (std::size_t open = name.find('('); open != std::string_view::npos; open = name.find('(', open + 1)) {
        const auto close = name.find(')', open);
        if (close == std::string_view::npos) break;
        std::string group(name.substr(open + 1, close - open - 1));
        for (auto &c : group) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        std::size_t start = 0;
        while (start <= group.size()) {
            auto end = group.find(',', start);
            if (end == std::string::npos) end = group.size();
            std::string_view word(group.data() + start, end - start);
            while (!word.empty() && word.front() == ' ') word.remove_prefix(1);
            while (!word.empty() && word.back() == ' ') word.remove_suffix(1);
            if (std::find(std::begin(pal), std::end(pal), word) != std::end(pal)) isPal = true;
            if (std::find(std::begin(ntsc), std::end(ntsc), word) != std::end(ntsc)) isNtsc = true;
            start = end + 1;
        }
    }
    if (isPal == isNtsc) return cartrige::NameRegion::Unknown;
    return isPal ? cartrige::NameRegion::Pal : cartrige::NameRegion::Ntsc;
}

std::string sideFileBase(const std::filesystem::path &reference) {
    if (!isRegularFile(reference)) {
        if (const auto member = zipMember(reference)) {
            return member->first.string() + "." + std::filesystem::path(member->second).filename().string();
        }
    }
    return reference.string();
}

bool needsBoardChoice(std::string_view nesBytes) {
    try {
        std::istringstream input{std::string(nesBytes), std::ios::binary};
        selectBoardProfile(cartrige::loadRom(input));
    } catch (const UnknownBoardError &) {
        return true;
    } catch (const std::exception &) {
        // Another problem: the normal load reports it.
    }
    return false;
}

bool isRomName(std::string_view name) { return endsWith(name, ".nes") || endsWith(name, ".zip"); }

} // namespace matnes::romfile
