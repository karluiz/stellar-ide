#include "ship.hpp"

#include "music.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string_view>
#include <tuple>

namespace stellar {
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr size_t text_files_most = 600;
constexpr std::uintmax_t text_file_most = 512u * 1024u;
constexpr size_t shipped_files_most = 20000;
constexpr size_t credit_files_most = 2000;
constexpr size_t friend_notes_most = 50;

std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string trim(std::string text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.pop_back();
    const auto first = text.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? std::string() : text.substr(first);
}

std::string slurp(const fs::path& file, std::uintmax_t most) {
    std::error_code error;
    if (!fs::is_regular_file(file, error) || fs::file_size(file, error) > most) return {};
    std::ifstream in(file, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string put_file(const fs::path& file, const std::string& content) {
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    if (error) return "The folder " + file.parent_path().string() + " could not be made: " + error.message();
    auto part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out << content;
        out.flush();
        if (!out) return "The file " + file.string() + " could not be written";
    }
    fs::rename(part, file, error);
    if (error) {
        fs::remove(part, error);
        return "The file " + file.string() + " could not be written";
    }
    return {};
}

std::string place_of(const fs::path& root, const fs::path& file) {
    std::error_code error;
    const auto from = fs::relative(file, root, error);
    return error || from.empty() ? file.generic_string() : from.generic_string();
}

long long unix_seconds(const fs::path& file) {
    std::error_code error;
    const auto changed = fs::last_write_time(file, error);
    if (error) return 0;
    const auto system = std::chrono::file_clock::to_sys(changed);
    return std::chrono::duration_cast<std::chrono::seconds>(system.time_since_epoch()).count();
}

bool never_read(const std::string& folder) {
    return folder == "node_modules" || folder == ".git" || folder == ".stellar";
}

// The files under a folder, by path. `skip` names the folders that are not entered.
template <typename Wanted, typename Skip>
void walk(const fs::path& folder, size_t most, const Wanted& wanted, const Skip& skip, std::vector<fs::path>& out) {
    std::error_code error;
    if (!fs::is_directory(folder, error)) return;
    fs::recursive_directory_iterator at(folder, fs::directory_options::skip_permission_denied, error), end;
    for (; !error && at != end; at.increment(error)) {
        const auto status = at->symlink_status(error);
        if (error) { error.clear(); continue; }
        if (fs::is_symlink(status)) { if (at->is_directory(error)) at.disable_recursion_pending(); continue; }
        if (fs::is_directory(status)) {
            if (skip(at->path().filename().string())) at.disable_recursion_pending();
            continue;
        }
        if (!fs::is_regular_file(status) || !wanted(at->path())) continue;
        out.push_back(at->path());
        if (out.size() >= most) break;
    }
}

// ---- The game's text ------------------------------------------------------------------------------
struct TextFile { std::string place, text, low; bool html = false; };

std::vector<TextFile> game_text(const fs::path& root, bool with_css) {
    static const std::set<std::string> code = {".js", ".ts", ".jsx", ".tsx", ".html", ".gd", ".cs", ".lua", ".py"};
    const auto wanted = [&](const fs::path& file) {
        const auto kind = lower(file.extension().string());
        return code.count(kind) > 0 || (with_css && kind == ".css");
    };
    const auto skip = [](const std::string& folder) { return never_read(folder) || folder == "dist" || folder == "build"; };
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::directory_iterator at(root, fs::directory_options::skip_permission_denied, error), end; !error && at != end; at.increment(error))
        if (at->is_regular_file(error) && !at->is_symlink(error) && wanted(at->path())) files.push_back(at->path());
    walk(root / "src", 5000, wanted, skip, files);
    walk(root / "public", 5000, wanted, skip, files);
    std::sort(files.begin(), files.end());
    std::vector<TextFile> out;
    for (const auto& file : files) {
        if (out.size() >= text_files_most) break;
        auto text = slurp(file, text_file_most);
        if (text.empty()) continue;
        TextFile one;
        one.place = place_of(root, file);
        one.html = lower(file.extension().string()) == ".html";
        one.low = lower(text);
        one.text = std::move(text);
        out.push_back(std::move(one));
    }
    return out;
}

int line_of(const std::string& text, size_t at) {
    return 1 + static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(std::min(at, text.size())), '\n'));
}

// A word begins here: after something that is not a letter or digit, or at a capital inside a name (isPaused).
bool starts_word(const std::string& text, size_t at) {
    if (at == 0) return true;
    const auto before = static_cast<unsigned char>(text[at - 1]);
    if (!std::isalnum(before)) return true;
    return std::isupper(static_cast<unsigned char>(text[at])) && std::islower(before);
}

// Inside quotes on its line: an odd count of one kind of quote before it.
bool in_quotes(const std::string& text, size_t at) {
    const auto start = text.rfind('\n', at);
    int doubles = 0, singles = 0, ticks = 0;
    for (size_t i = start == std::string::npos ? 0 : start + 1; i < at; ++i) {
        if (text[i] == '"') ++doubles;
        else if (text[i] == '\'') ++singles;
        else if (text[i] == '`') ++ticks;
    }
    return doubles % 2 == 1 || singles % 2 == 1 || ticks % 2 == 1;
}

struct Wanted { const char* id; ShipFound* found; };

// The first place in the file where a word of each fact still open is met.
void find_words(const TextFile& file, const std::vector<Wanted>& wanted) {
    for (const auto& want : wanted) {
        if (want.found->found) continue;
        size_t best = std::string::npos;
        const char* met = nullptr;
        for (const auto& row : ship_words()) {
            if (std::string_view(row.id) != want.id) continue;
            const std::string_view word(row.word);
            for (auto at = file.low.find(word); at != std::string::npos && at < best; at = file.low.find(word, at + 1)) {
                if (!starts_word(file.text, at)) continue;
                if (row.said && !file.html && !in_quotes(file.text, at)) continue;
                best = at;
                met = row.word;
                break;
            }
        }
        if (best == std::string::npos) continue;
        want.found->found = true;
        want.found->file = file.place;
        want.found->line = line_of(file.text, best);
        want.found->word = met;
    }
}

// ---- Fonts ----------------------------------------------------------------------------------------
bool family_name(const std::string& name) {
    if (name.empty() || name.size() > 60) return false;
    if (name == "inherit" || name == "initial" || name == "unset" || name == "revert") return false;
    for (const auto c : name)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-' || c == '_')) return false;
    return true;
}

std::string bare(std::string name) {
    name = trim(std::move(name));
    if (const auto bang = name.find('!'); bang != std::string::npos) name = trim(name.substr(0, bang));
    while (!name.empty() && (name.front() == '"' || name.front() == '\'' || name.front() == '`' || name.front() == ' ')) name.erase(0, 1);
    while (!name.empty() && (name.back() == '"' || name.back() == '\'' || name.back() == '`' || name.back() == ' ')) name.pop_back();
    return name;
}

void add_family(InterfaceScan& out, const std::string& said, const std::string& place) {
    const auto name = bare(said.substr(0, said.find(',')));
    if (!family_name(name)) return;
    for (const auto& have : out.families)
        if (have.name == name) return;
    out.families.push_back({name, place});
}

void add_size(InterfaceScan& out, double px, const std::string& place) {
    if (!(px > 0) || px > 500) return;
    if (out.smallest_px > 0 && px >= out.smallest_px) return;
    out.smallest_px = px;
    out.smallest_place = place;
}

// Every "font…" of a file: font-family and fontFamily, font-size and fontSize, and the short form
// ("12px Arial", as CSS's font: and a canvas's font = say it).
void read_fonts(const TextFile& file, InterfaceScan& out) {
    const auto& t = file.low;
    const auto is = [&](size_t at, const char* word) { return t.compare(at, std::char_traits<char>::length(word), word) == 0; };
    for (auto p = t.find("font"); p != std::string::npos; p = t.find("font", p + 4)) {
        size_t q = p + 4;
        bool family = false, size = false;
        if (is(q, "-family")) { family = true; q += 7; }
        else if (is(q, "family")) { family = true; q += 6; }
        else if (is(q, "-size")) { size = true; q += 5; }
        else if (is(q, "size")) { size = true; q += 4; }
        if (q < t.size() && (t[q] == '"' || t[q] == '\'')) ++q;
        while (q < t.size() && (t[q] == ' ' || t[q] == '\t')) ++q;
        if (q >= t.size() || (t[q] != ':' && t[q] != '=')) continue;
        ++q;
        if (q < t.size() && t[q] == '=') continue;
        while (q < t.size() && (t[q] == ' ' || t[q] == '\t')) ++q;
        auto stop = t.find_first_of(";\n}", q);
        if (stop == std::string::npos) stop = t.size();
        const auto value = t.substr(q, std::min<size_t>(stop - q, 200));
        if (value.empty() || value.find_first_of("$(+") != std::string::npos) continue;
        const auto place = file.place + ":" + std::to_string(line_of(t, p));

        if (size) {
            const auto from = value.find_first_not_of("\"'` ");
            if (from == std::string::npos || !std::isdigit(static_cast<unsigned char>(value[from]))) continue;
            char* after = nullptr;
            const double number = std::strtod(value.c_str() + from, &after);
            std::string unit;
            for (const char* c = after; *c && std::isalpha(static_cast<unsigned char>(*c)); ++c) unit += *c;
            if (unit == "px" || (unit.empty() && *after != '%')) add_size(out, number, place);
        } else if (family) {
            auto inner = value;
            if (inner[0] == '"' || inner[0] == '\'' || inner[0] == '`') {
                const auto close = inner.find(inner[0], 1);
                inner = inner.substr(1, close == std::string::npos ? std::string::npos : close - 1);
            }
            add_family(out, inner, place);
        } else {
            // (the first number that ends in px, and the family after it)
            for (auto px = value.find("px"); px != std::string::npos; px = value.find("px", px + 2)) {
                auto from = px;
                while (from > 0 && (std::isdigit(static_cast<unsigned char>(value[from - 1])) || value[from - 1] == '.')) --from;
                if (from == px) continue;
                add_size(out, std::strtod(value.c_str() + from, nullptr), place);
                auto rest = px + 2;
                if (rest < value.size() && value[rest] == '/')
                    while (rest < value.size() && value[rest] != ' ') ++rest;
                if (rest < value.size() && value[rest] == ' ') add_family(out, value.substr(rest), place);
                break;
            }
        }
    }
}

// ---- Colour ---------------------------------------------------------------------------------------
using Triple = std::array<double, 3>;

double to_linear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
double from_linear(double c) { return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055; }

Triple linear_of(const StyleColour& colour) {
    return {to_linear(colour.r / 255.0), to_linear(colour.g / 255.0), to_linear(colour.b / 255.0)};
}

// Viénot, Brettel and Mollon (1999): a dichromat's view, as a matrix on linear RGB.
constexpr double deuteranopia_matrix[3][3] = {{0.29275, 0.70725, 0.0}, {0.29275, 0.70725, 0.0}, {-0.02234, 0.02234, 1.0}};
constexpr double protanopia_matrix[3][3] = {{0.11238, 0.88762, 0.0}, {0.11238, 0.88762, 0.0}, {0.00401, -0.00401, 1.0}};

Triple seen(const Triple& linear, const double matrix[3][3]) {
    Triple out{};
    for (int row = 0; row < 3; ++row)
        out[row] = std::clamp(matrix[row][0] * linear[0] + matrix[row][1] * linear[1] + matrix[row][2] * linear[2], 0.0, 1.0);
    return out;
}

Triple lab_of(const Triple& linear) {
    const double x = (0.4124564 * linear[0] + 0.3575761 * linear[1] + 0.1804375 * linear[2]) / 0.95047;
    const double y = 0.2126729 * linear[0] + 0.7151522 * linear[1] + 0.0721750 * linear[2];
    const double z = (0.0193339 * linear[0] + 0.1191920 * linear[1] + 0.9503041 * linear[2]) / 1.08883;
    const auto f = [](double t) { return t > 216.0 / 24389.0 ? std::cbrt(t) : (24389.0 / 27.0 * t + 16.0) / 116.0; };
    return {116.0 * f(y) - 16.0, 500.0 * (f(x) - f(y)), 200.0 * (f(y) - f(z))};
}

double apart(const Triple& a, const Triple& b) {
    const auto one = lab_of(a), two = lab_of(b);
    return std::sqrt((one[0] - two[0]) * (one[0] - two[0]) + (one[1] - two[1]) * (one[1] - two[1]) + (one[2] - two[2]) * (one[2] - two[2]));
}

StyleColour colour_of(const std::string& name, const Triple& linear) {
    StyleColour out;
    out.name = name;
    const auto byte = [](double c) { return static_cast<std::uint8_t>(std::lround(std::clamp(from_linear(c), 0.0, 1.0) * 255.0)); };
    out.r = byte(linear[0]);
    out.g = byte(linear[1]);
    out.b = byte(linear[2]);
    return out;
}

double luminance(const StyleColour& colour) {
    const auto linear = linear_of(colour);
    return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2];
}

// ---- What ships -----------------------------------------------------------------------------------
struct Shipped { fs::path file; std::string name; std::uintmax_t bytes = 0; };
struct ShipSet { std::string folder; std::vector<Shipped> files; };

bool never_shipped(const std::string& folder) { return never_read(folder) || folder == "notes"; }

ShipSet ship_set(const fs::path& root) {
    ShipSet out;
    std::error_code error;
    std::vector<fs::path> files;
    const auto any = [](const fs::path& file) { return file.filename() != ".DS_Store" && file.filename() != "Thumbs.db"; };
    fs::path base = root;
    for (const char* folder : {"dist", "build", "public"}) {
        if (!fs::is_regular_file(root / folder / "index.html", error)) continue;
        out.folder = folder;
        base = root / folder;
        walk(base, shipped_files_most, any, never_shipped, files);
        break;
    }
    if (out.folder.empty()) {
        if (!fs::is_regular_file(root / "index.html", error)) return out;
        out.folder = ".";
        for (fs::directory_iterator at(root, fs::directory_options::skip_permission_denied, error), end; !error && at != end; at.increment(error)) {
            if (!at->is_regular_file(error) || at->is_symlink(error)) continue;
            const auto kind = lower(at->path().extension().string());
            if (at->path().filename() == "index.html" || kind == ".js" || kind == ".css") files.push_back(at->path());
        }
        for (const char* folder : {"src", "assets", "data", "levels", "story"})
            if (files.size() < shipped_files_most) walk(root / folder, shipped_files_most - files.size(), any, never_shipped, files);
    }
    for (const auto& file : files) {
        Shipped one;
        one.file = file;
        one.name = fs::relative(file, base, error).generic_string();
        if (error || one.name.empty()) { error.clear(); continue; }
        one.bytes = fs::file_size(file, error);
        if (error) { error.clear(); continue; }
        out.files.push_back(std::move(one));
    }
    std::sort(out.files.begin(), out.files.end(), [](const Shipped& a, const Shipped& b) { return a.name < b.name; });
    return out;
}

// ---- A zip, stored ---------------------------------------------------------------------------------
std::uint32_t crc32_more(std::uint32_t crc, const char* bytes, size_t count) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> made{};
        for (std::uint32_t n = 0; n < 256; ++n) {
            std::uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            made[n] = c;
        }
        return made;
    }();
    crc = ~crc;
    for (size_t i = 0; i < count; ++i) crc = table[(crc ^ static_cast<std::uint8_t>(bytes[i])) & 0xFFu] ^ (crc >> 8);
    return ~crc;
}

void put(std::string& out, std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) out += static_cast<char>((value >> (8 * i)) & 0xFFu);
}

// MS-DOS date and time of a file's last change: {time, date}.
std::pair<std::uint16_t, std::uint16_t> dos_time(const fs::path& file) {
    const std::time_t seconds = static_cast<std::time_t>(unix_seconds(file));
    std::tm when{};
    if (seconds <= 0 || !localtime_r(&seconds, &when) || when.tm_year < 80) return {0, static_cast<std::uint16_t>((0 << 9) | (1 << 5) | 1)};
    return {static_cast<std::uint16_t>((when.tm_hour << 11) | (when.tm_min << 5) | (when.tm_sec / 2)),
            static_cast<std::uint16_t>(((std::min(when.tm_year, 207) - 80) << 9) | ((when.tm_mon + 1) << 5) | when.tm_mday)};
}

struct Entry { std::string name; std::uint32_t crc = 0, size = 0, offset = 0; std::uint16_t time = 0, date = 0; };
constexpr std::uint16_t zip_flags = 0x0800;   // names are UTF-8
constexpr std::uint64_t zip_most = 0xFFFFFFFFull;

// "" on success. The zip is written beside its place and moved there when whole.
std::string write_zip(const fs::path& zip, const ShipSet& set, std::uintmax_t& bytes_out) {
    if (set.files.size() >= 0xFFFFu) return "There are too many files for one zip (" + std::to_string(set.files.size()) + ")";
    std::ofstream out(zip, std::ios::binary | std::ios::trunc);
    if (!out) return "The file " + zip.string() + " could not be written";
    std::vector<Entry> entries;
    std::uint64_t offset = 0;
    std::vector<char> buffer(1u << 16);
    for (const auto& file : set.files) {
        if (file.bytes >= zip_most) return file.name + " is over 4 GiB: a zip of this kind cannot hold it";
        if (file.name.size() > 0xFFFFu) return "A path is too long for a zip: " + file.name.substr(0, 80);
        if (offset >= zip_most) return "The game is over 4 GiB: a zip of this kind cannot hold it";
        std::ifstream in(file.file, std::ios::binary);
        if (!in) return file.name + " could not be read";
        Entry entry;
        entry.name = file.name;
        entry.offset = static_cast<std::uint32_t>(offset);
        std::tie(entry.time, entry.date) = dos_time(file.file);
        std::string head;
        put(head, 0x04034b50u, 4); put(head, 10, 2); put(head, zip_flags, 2); put(head, 0, 2);
        put(head, entry.time, 2); put(head, entry.date, 2);
        put(head, 0, 4); put(head, 0, 4); put(head, 0, 4);   // the sum and the sizes, written once the bytes are through
        put(head, static_cast<std::uint32_t>(entry.name.size()), 2); put(head, 0, 2);
        head += entry.name;
        out.write(head.data(), static_cast<std::streamsize>(head.size()));
        std::uint64_t size = 0;
        while (in) {
            in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const auto got = static_cast<size_t>(in.gcount());
            if (got == 0) break;
            entry.crc = crc32_more(entry.crc, buffer.data(), got);
            out.write(buffer.data(), static_cast<std::streamsize>(got));
            size += got;
            if (size >= zip_most) return file.name + " is over 4 GiB: a zip of this kind cannot hold it";
        }
        if (in.bad()) return file.name + " could not be read";
        entry.size = static_cast<std::uint32_t>(size);
        std::string sums;
        put(sums, entry.crc, 4); put(sums, entry.size, 4); put(sums, entry.size, 4);
        out.seekp(static_cast<std::streamoff>(offset + 14));
        out.write(sums.data(), static_cast<std::streamsize>(sums.size()));
        offset += head.size() + size;
        out.seekp(static_cast<std::streamoff>(offset));
        bytes_out += size;
        entries.push_back(std::move(entry));
    }
    if (offset >= zip_most) return "The game is over 4 GiB: a zip of this kind cannot hold it";
    std::string directory;
    for (const auto& entry : entries) {
        put(directory, 0x02014b50u, 4);
        put(directory, (3u << 8) | 20u, 2);          // made on Unix, so the files keep sane rights when unpacked
        put(directory, 10, 2); put(directory, zip_flags, 2); put(directory, 0, 2);
        put(directory, entry.time, 2); put(directory, entry.date, 2);
        put(directory, entry.crc, 4); put(directory, entry.size, 4); put(directory, entry.size, 4);
        put(directory, static_cast<std::uint32_t>(entry.name.size()), 2);
        put(directory, 0, 2); put(directory, 0, 2); put(directory, 0, 2); put(directory, 0, 2);
        put(directory, 0100644u << 16, 4);
        put(directory, entry.offset, 4);
        directory += entry.name;
    }
    if (offset + directory.size() >= zip_most) return "The game is over 4 GiB: a zip of this kind cannot hold it";
    put(directory, 0x06054b50u, 4); put(directory, 0, 2); put(directory, 0, 2);
    put(directory, static_cast<std::uint32_t>(entries.size()), 2); put(directory, static_cast<std::uint32_t>(entries.size()), 2);
    put(directory, static_cast<std::uint32_t>(directory.size() - 12), 4);
    put(directory, static_cast<std::uint32_t>(offset), 4);
    put(directory, 0, 2);
    out.write(directory.data(), static_cast<std::streamsize>(directory.size()));
    out.flush();
    if (!out) return "The file " + zip.string() + " could not be written";
    return {};
}

// "Lantern Marsh!" → "lantern-marsh"
std::string file_word(const std::string& name) {
    std::string out;
    for (const auto c : name) {
        if (std::isalnum(static_cast<unsigned char>(c))) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else if (!out.empty() && out.back() != '-') out += '-';
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    if (out.size() > 60) out.resize(60);
    return out.empty() ? "game" : out;
}

std::string text_of(const json& object, const char* key) {
    const auto at = object.find(key);
    return at != object.end() && at->is_string() ? at->get<std::string>() : std::string();
}

ShipCheck found_check(const char* id, const char* title, const ShipFound& found, const char* missing, const char* fix) {
    ShipCheck out;
    out.id = id;
    out.title = title;
    out.passes = found.found;
    out.words = found.found ? "Found at " + found.place() : missing;
    if (!found.found) out.fix = fix;
    return out;
}

} // namespace

std::string ShipFound::place() const { return found ? file + ":" + std::to_string(line) : std::string(); }

const std::vector<ShipWord>& ship_words() {
    // A word is met where a word begins (also at a capital inside a name: isPaused), in any case.
    // `said` words count only inside quotes, or in an .html file: they are what the game tells the player.
    static const std::vector<ShipWord> words = {
        {"title", "title scene", false}, {"title", "titlescene", false}, {"title", "title_scene", false},
        {"title", "title screen", false}, {"title", "titlescreen", false}, {"title", "title_screen", false},
        {"title", "menu scene", false}, {"title", "menuscene", false}, {"title", "menu_scene", false},
        {"title", "main menu", false}, {"title", "mainmenu", false}, {"title", "main_menu", false},
        {"title", "press start", true}, {"title", "press any key", true}, {"title", "click to start", true}, {"title", "tap to start", true},

        {"howto", "how to play", true}, {"howto", "howtoplay", false}, {"howto", "how_to_play", false},
        {"howto", "controls", true}, {"howto", "instructions", true}, {"howto", "tutorial", false},

        {"pause", "pause", false}, {"pause", "ispaused", false},

        {"sound", "mute", false}, {"sound", "sound off", true}, {"sound", "togglesound", false}, {"sound", "toggle_sound", false},
        {"sound", "soundenabled", false}, {"sound", "sound_enabled", false}, {"sound", "volume", false},

        {"end", "game over", true}, {"end", "gameover", false}, {"end", "game_over", false},
        {"end", "you win", true}, {"end", "you won", true}, {"end", "the end", true}, {"end", "victory", false},
        {"end", "credits scene", false}, {"end", "creditsscene", false}, {"end", "credits_scene", false},
        {"end", "end screen", false}, {"end", "endscreen", false}, {"end", "end_screen", false},

        {"saves", "localstorage", false}, {"saves", "save game", false}, {"saves", "savegame", false}, {"saves", "save_game", false},
        {"saves", "user://", false}, {"saves", "indexeddb", false}, {"saves", "playerprefs", false},

        {"keys", "remap", false}, {"keys", "rebind", false}, {"keys", "keybind", false}, {"keys", "key bindings", false}, {"keys", "key_bindings", false},

        {"textsize", "text size", false}, {"textsize", "textsize", false}, {"textsize", "text_size", false},
        {"textsize", "text scale", false}, {"textsize", "textscale", false}, {"textsize", "text_scale", false},
        {"textsize", "font scale", false}, {"textsize", "fontscale", false}, {"textsize", "font_scale", false},
        {"textsize", "large text", false}, {"textsize", "largetext", false}, {"textsize", "large_text", false},
        {"textsize", "ui scale", false}, {"textsize", "uiscale", false}, {"textsize", "ui_scale", false},

        {"nopressure", "assist", false}, {"nopressure", "relaxed", false}, {"nopressure", "no timer", false},
        {"nopressure", "notimer", false}, {"nopressure", "no_timer", false}, {"nopressure", "untimed", false},
        {"nopressure", "zen mode", false}, {"nopressure", "zenmode", false}, {"nopressure", "zen_mode", false},
    };
    return words;
}

ShipScan scan_game(const fs::path& root) {
    ShipScan out;
    const std::vector<Wanted> wanted = {{"title", &out.title}, {"howto", &out.howto}, {"pause", &out.pause},
                                        {"sound", &out.sound}, {"end", &out.end}, {"saves", &out.saves}};
    for (const auto& file : game_text(root, false)) {
        ++out.files;
        find_words(file, wanted);
    }
    return out;
}

std::string weight_words(std::uintmax_t bytes) {
    const auto one_decimal = [](double value) {
        std::ostringstream out;
        out.setf(std::ios::fixed);
        out.precision(1);
        out << value;
        return out.str();
    };
    if (bytes >= 1024u * 1024u) return one_decimal(static_cast<double>(bytes) / (1024.0 * 1024.0)) + " MiB";
    if (bytes >= 1024u) return std::to_string((bytes + 512u) / 1024u) + " KiB";
    return std::to_string(bytes) + (bytes == 1 ? " byte" : " bytes");
}

GameWeight game_weight(const fs::path& root) {
    GameWeight out;
    const auto set = ship_set(root);
    out.folder = set.folder;
    out.files = static_cast<int>(set.files.size());
    std::vector<WeightFile> all;
    const auto before = set.folder.empty() || set.folder == "." ? std::string() : set.folder + "/";
    for (const auto& file : set.files) {
        out.bytes += file.bytes;
        all.push_back({before + file.name, file.bytes});
    }
    std::stable_sort(all.begin(), all.end(), [](const WeightFile& a, const WeightFile& b) { return a.bytes > b.bytes; });
    if (all.size() > 5) all.resize(5);
    out.heaviest = std::move(all);
    return out;
}

CreditScan asset_credits(const fs::path& root) {
    static const std::set<std::string> kinds = {".png", ".jpg", ".jpeg", ".webp", ".gif", ".svg", ".wav", ".ogg", ".mp3", ".flac", ".m4a"};
    CreditScan out;
    const auto credits = read_credits(root);
    out.has_file = !credits.empty();
    std::vector<fs::path> files;
    const auto wanted = [](const fs::path& file) { return kinds.count(lower(file.extension().string())) > 0; };
    walk(root / "assets", credit_files_most, wanted, never_read, files);
    if (files.size() < credit_files_most) walk(root / "public" / "assets", credit_files_most - files.size(), wanted, never_read, files);
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        // (music's reader takes a cue: its name is the stem, and it reads the file's own name first)
        Cue cue;
        cue.name = file.stem().string();
        cue.file = file;
        AssetCredit one;
        one.place = place_of(root, file);
        one.line = credit_of(credits, cue);
        one.credited = !one.line.empty();
        if (!one.credited) ++out.missing;
        out.assets.push_back(std::move(one));
    }
    return out;
}

// The game's own size: the first place its code says a width and a height together.
void read_view(const TextFile& file, InterfaceScan& out) {
    if (out.view_w > 0) return;
    const auto& t = file.low;
    const auto number_after = [&](size_t at, int& value) {
        while (at < t.size() && (t[at] == ' ' || t[at] == '"' || t[at] == '\'' || t[at] == ':' || t[at] == '=')) ++at;
        if (at >= t.size() || !std::isdigit(static_cast<unsigned char>(t[at]))) return false;
        value = std::atoi(t.c_str() + at);
        return value >= 64 && value <= 8192;
    };
    for (auto p = t.find("width"); p != std::string::npos; p = t.find("width", p + 5)) {
        if (p > 0 && (std::isalnum(static_cast<unsigned char>(t[p - 1])) && t.compare(p > 5 ? p - 5 : 0, 5, "game_") != 0 && t.compare(p > 5 ? p - 5 : 0, 5, "view_") != 0)) continue;
        int w = 0, h = 0;
        if (!number_after(p + 5, w)) continue;
        // (its height is said within the next few words)
        const auto q = t.find("height", p);
        if (q == std::string::npos || q - p > 60 || !number_after(q + 6, h)) continue;
        out.view_w = w, out.view_h = h;
        out.view_place = file.place + ":" + std::to_string(line_of(t, p));
        return;
    }
    // createCanvas(320, 180), as p5 says it.
    if (const auto p = t.find("createcanvas("); p != std::string::npos) {
        int w = 0, h = 0;
        const auto comma = t.find(',', p);
        if (number_after(p + 13, w) && comma != std::string::npos && comma - p < 24 && number_after(comma + 1, h))
            out.view_w = w, out.view_h = h, out.view_place = file.place + ":" + std::to_string(line_of(t, p));
    }
}

// The numbers the code names once ("const MARGIN = 4", "hud_x = 12"), by their lowered names. A name given
// two different numbers is not kept: which one a place means cannot be told.
void read_numbers(const TextFile& file, std::map<std::string, double>& numbers, std::set<std::string>& twice) {
    const auto& t = file.low;
    const auto word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$' || c == '.'; };
    for (auto p = t.find('='); p != std::string::npos; p = t.find('=', p + 1)) {
        if (p == 0 || p + 1 >= t.size() || t[p + 1] == '=' || t[p + 1] == '>' || std::string("=!<>+-*/%&|^").find(t[p - 1]) != std::string::npos) continue;
        size_t end = p;
        while (end > 0 && t[end - 1] == ' ') --end;
        size_t begin = end;
        while (begin > 0 && word(t[begin - 1])) --begin;
        if (begin == end || std::isdigit(static_cast<unsigned char>(t[begin]))) continue;
        size_t q = p + 1;
        while (q < t.size() && t[q] == ' ') ++q;
        char* after = nullptr;
        const double value = std::strtod(t.c_str() + q, &after);
        if (after == t.c_str() + q) continue;
        size_t stop = static_cast<size_t>(after - t.c_str());
        while (stop < t.size() && t[stop] == ' ') ++stop;
        if (stop < t.size() && std::string(";,\n\r})").find(t[stop]) == std::string::npos) continue;
        const auto name = t.substr(begin, end - begin);
        if (twice.count(name)) continue;
        const auto known = numbers.find(name);
        if (known == numbers.end()) numbers[name] = value;
        else if (known->second != value) numbers.erase(known), twice.insert(name);
    }
}

// A place as the code says it, worked out: numbers, the names read_numbers knows, the game's width and
// height by the names code gives them, and + - * / with brackets. False when any part is not known.
struct PlaceSum {
    const std::string& text;
    const std::map<std::string, double>& numbers;
    int view_w = 0, view_h = 0;
    size_t at = 0;
    bool named = false;   // a name was used, not only numbers

    void spaces() { while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\n')) ++at; }
    bool factor(double& value) {
        spaces();
        if (at >= text.size()) return false;
        if (text[at] == '-') { ++at; if (!factor(value)) return false; value = -value; return true; }
        if (text[at] == '(') {
            ++at;
            if (!sum(value)) return false;
            spaces();
            if (at >= text.size() || text[at] != ')') return false;
            ++at;
            return true;
        }
        if (std::isdigit(static_cast<unsigned char>(text[at])) || text[at] == '.') {
            char* after = nullptr;
            value = std::strtod(text.c_str() + at, &after);
            if (after == text.c_str() + at) return false;
            at = static_cast<size_t>(after - text.c_str());
            return true;
        }
        size_t end = at;
        while (end < text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '_' || text[end] == '$' || text[end] == '.')) ++end;
        if (end == at) return false;
        const auto name = text.substr(at, end - at);
        at = end;
        spaces();
        if (at < text.size() && (text[at] == '(' || text[at] == '[')) return false;   // (a call, a list: not a number here)
        named = true;
        if (const auto known = numbers.find(name); known != numbers.end()) { value = known->second; return true; }
        const auto ends = [&](const char* tail) { const auto n = std::char_traits<char>::length(tail); return name.size() >= n && name.compare(name.size() - n, n, tail) == 0; };
        if (view_w > 0 && (name == "width" || ends(".width") || ends("_width") || ends("_w"))) { value = view_w; return true; }
        if (view_h > 0 && (name == "height" || ends(".height") || ends("_height") || ends("_h"))) { value = view_h; return true; }
        return false;
    }
    bool product(double& value) {
        if (!factor(value)) return false;
        for (;;) {
            spaces();
            if (at >= text.size() || (text[at] != '*' && text[at] != '/')) return true;
            const char sign = text[at++];
            double other = 0;
            if (!factor(other)) return false;
            if (sign == '/' && other == 0) return false;
            value = sign == '*' ? value * other : value / other;
        }
    }
    bool sum(double& value) {
        if (!product(value)) return false;
        for (;;) {
            spaces();
            if (at >= text.size() || (text[at] != '+' && text[at] != '-')) return true;
            const char sign = text[at++];
            double other = 0;
            if (!product(other)) return false;
            value = sign == '+' ? value + other : value - other;
        }
    }
};

// Words drawn at a place the code says: fillText(words, x, y) of a canvas, add.text(x, y, words) of
// Phaser, print(words, x, y) of LÖVE. A place said in numbers is read, and one worked out from the code's
// own numbers (MARGIN, width - 8); a place that follows something moving (hero.x) is not a HUD's and is left.
void read_hud(const TextFile& file, const std::map<std::string, double>& numbers, int view_w, int view_h, std::vector<HudText>& found) {
    struct Call { const char* name; int x; };   // which argument is x; y follows it
    static const Call calls[] = {{"filltext(", 1}, {"stroketext(", 1}, {".add.text(", 0}, {".add.bitmaptext(", 0}, {"drawtext(", 1}, {"graphics.print(", 1}};
    const auto& t = file.low;
    for (const auto& call : calls) {
        const auto length = std::char_traits<char>::length(call.name);
        for (auto p = t.find(call.name); p != std::string::npos && found.size() < 400; p = t.find(call.name, p + length)) {
            // The arguments, split at the commas that are theirs.
            std::vector<std::string> args(1);
            int depth = 0;
            char quote = 0;
            for (size_t i = p + length; i < t.size() && i < p + length + 400; ++i) {
                const char c = t[i];
                if (quote) { if (c == quote && t[i - 1] != '\\') quote = 0; args.back() += c; continue; }
                if (c == '"' || c == '\'' || c == '`') { quote = c; args.back() += c; continue; }
                if (c == '(' || c == '[' || c == '{') ++depth;
                if (c == ')' || c == ']' || c == '}') { if (depth-- == 0) break; }
                if (c == ',' && depth == 0) { args.emplace_back(); continue; }
                args.back() += c;
            }
            if (static_cast<int>(args.size()) < call.x + 2) continue;
            HudText one;
            const auto place = [&](const std::string& said, double& value) {
                PlaceSum sum{said, numbers, view_w, view_h};
                if (!sum.sum(value)) return false;
                sum.spaces();
                if (sum.at != said.size()) return false;
                one.worked_out = one.worked_out || sum.named;
                return true;
            };
            if (!place(args[static_cast<size_t>(call.x)], one.x) || !place(args[static_cast<size_t>(call.x) + 1], one.y)) continue;
            one.place = file.place + ":" + std::to_string(line_of(t, p));
            found.push_back(std::move(one));
        }
    }
}

InterfaceScan scan_interface(const fs::path& root) {
    InterfaceScan out;
    std::vector<HudText> hud;
    const std::vector<Wanted> wanted = {{"keys", &out.keys}, {"textsize", &out.text_size}, {"nopressure", &out.no_pressure}};
    const auto files = game_text(root, true);
    std::map<std::string, double> numbers;
    std::set<std::string> twice;
    const auto css = [](const TextFile& file) { return file.place.size() >= 4 && file.place.compare(file.place.size() - 4, 4, ".css") == 0; };
    for (const auto& file : files) {
        ++out.files;
        find_words(file, wanted);
        read_fonts(file, out);
        read_view(file, out);
        if (!css(file)) read_numbers(file, numbers, twice);
    }
    // (the places, once the game's size and the code's own numbers are known)
    for (const auto& file : files) if (!css(file)) read_hud(file, numbers, out.view_w, out.view_h, hud);
    // The safe area: 3.5% of the shorter side in from every edge. With no size said, only the near edges can be judged.
    out.hud_texts = static_cast<int>(hud.size());
    out.safe_px = out.view_w > 0 ? std::max(4.0, std::round(0.035 * std::min(out.view_w, out.view_h))) : 4.0;
    for (auto& one : hud) {
        if (one.x < 0 || one.y < 0 || (out.view_w > 0 && (one.x > out.view_w || one.y > out.view_h))) one.edge = "outside the picture";
        else if (one.x < out.safe_px) one.edge = "the left edge";
        else if (one.y < out.safe_px) one.edge = "the top edge";
        else if (out.view_w > 0 && one.x > out.view_w - out.safe_px) one.edge = "the right edge";
        else if (out.view_h > 0 && one.y > out.view_h - out.safe_px) one.edge = "the bottom edge";
        if (!one.edge.empty() && out.hud_close.size() < 12) out.hud_close.push_back(one);
    }
    out.many_families = out.families.size() > 1;
    out.small_text = out.smallest_px > 0 && out.smallest_px < 12.0;
    return out;
}

StyleColour as_deuteranopia(const StyleColour& colour) { return colour_of(colour.name, seen(linear_of(colour), deuteranopia_matrix)); }
StyleColour as_protanopia(const StyleColour& colour) { return colour_of(colour.name, seen(linear_of(colour), protanopia_matrix)); }

double colour_delta_e(const StyleColour& a, const StyleColour& b) { return apart(linear_of(a), linear_of(b)); }

double contrast_ratio(const StyleColour& a, const StyleColour& b) {
    const double one = luminance(a), two = luminance(b);
    return (std::max(one, two) + 0.05) / (std::min(one, two) + 0.05);
}

std::vector<ColourPair> palette_confusions(const std::vector<StyleColour>& palette) {
    std::vector<ColourPair> out;
    std::vector<Triple> plain, deutan, protan;
    for (const auto& colour : palette) {
        plain.push_back(linear_of(colour));
        deutan.push_back(seen(plain.back(), deuteranopia_matrix));
        protan.push_back(seen(plain.back(), protanopia_matrix));
    }
    for (size_t a = 0; a < palette.size(); ++a) {
        for (size_t b = a + 1; b < palette.size(); ++b) {
            ColourPair pair;
            pair.apart = apart(plain[a], plain[b]);
            if (pair.apart < 20.0) continue;
            pair.deuteranopia = apart(deutan[a], deutan[b]);
            pair.protanopia = apart(protan[a], protan[b]);
            pair.deutan = pair.deuteranopia < 12.0;
            pair.protan = pair.protanopia < 12.0;
            if (!pair.deutan && !pair.protan) continue;
            pair.a = static_cast<int>(a);
            pair.b = static_cast<int>(b);
            pair.a_name = palette[a].name;
            pair.b_name = palette[b].name;
            out.push_back(std::move(pair));
        }
    }
    return out;
}

std::vector<ShipCheck> ready_to_show(const ShipFacts& facts) {
    std::vector<ShipCheck> out;
    out.push_back(found_check("title", "Title screen", facts.scan.title, "No title screen was found in the game's code",
                              "Add a title screen: the game's name, and a wait for the player before the game begins."));
    out.push_back(found_check("howto", "How to play", facts.scan.howto, "Nothing in the game tells the player how to play",
                              "Add a how to play screen that names the keys and the goal, reached from the title screen."));
    out.push_back(found_check("pause", "Pause", facts.scan.pause, "No way to pause was found",
                              "Add a pause on Escape that stops the game and its sound, and says how to go on."));
    out.push_back(found_check("sound", "Sound on and off", facts.scan.sound, "No way to turn the sound off was found",
                              "Add a way to turn the sound off and on, on a key and in the pause screen, and remember the choice."));
    out.push_back(found_check("end", "An end", facts.scan.end, "No end was found: nothing says the game is over or won",
                              "Add an end: a screen that says the game is over, won or lost, and offers another play."));

    {
        ShipCheck check;
        check.id = "credits";
        check.title = "Credits";
        const auto total = facts.credits.assets.size();
        check.passes = facts.credits.missing == 0;
        if (total == 0) check.words = "No picture or sound under assets/ yet";
        else if (check.passes) check.words = "All " + std::to_string(total) + " pictures and sounds are in CREDITS.md";
        else {
            std::string names;
            int said = 0;
            for (const auto& asset : facts.credits.assets) {
                if (asset.credited) continue;
                if (said == 3) { names += " and " + std::to_string(facts.credits.missing - 3) + " more"; break; }
                names += (said ? ", " : "") + asset.place;
                ++said;
            }
            check.words = std::to_string(facts.credits.missing) + " of " + std::to_string(total) +
                          (facts.credits.has_file ? " not in assets/CREDITS.md: " : " without a source (there is no assets/CREDITS.md): ") + names;
            check.fix = "Write assets/CREDITS.md with a line for every picture and sound that is not in it: the file's name, where it came from "
                        "(\"made here\" for what the crew made), and its licence.";
        }
        out.push_back(std::move(check));
    }

    {
        ShipCheck check;
        check.id = "weight";
        check.title = "Weight";
        if (facts.weight.files == 0) {
            check.unknown = true;
            check.words = "No index.html was found (in dist/, build/, public/ or the game's folder): there is nothing to weigh yet";
            check.fix = "Make a web build of the game: a folder with index.html at its top and everything the game loads beside it.";
        } else {
            check.passes = !facts.weight.over();
            check.words = weight_words(facts.weight.bytes) + " in " + std::to_string(facts.weight.files) + (facts.weight.files == 1 ? " file" : " files") +
                          (check.passes ? ", under " : ", over ") + weight_words(facts.weight.budget);
            if (!check.passes) {
                check.words += ". The heaviest: ";
                for (size_t i = 0; i < facts.weight.heaviest.size() && i < 3; ++i)
                    check.words += (i ? ", " : "") + facts.weight.heaviest[i].place + " (" + weight_words(facts.weight.heaviest[i].bytes) + ")";
                check.fix = "Bring the game under " + weight_words(facts.weight.budget) + ": begin with its heaviest files (smaller pictures, "
                            "sound as ogg and not wav, nothing shipped that the game does not load).";
            }
        }
        out.push_back(std::move(check));
    }

    {
        ShipCheck check;
        check.id = "fps";
        check.title = "Frame rate";
        const auto wanted = facts.fps_wanted > 0 ? facts.fps_wanted : 60.0;
        if (facts.fps_low < 0) {
            check.unknown = true;
            check.words = facts.has_run_command ? "No play was measured yet" : "The game cannot be started yet, so no play was measured";
            check.fix = facts.has_run_command ? "Play the game through once in Stellar so its frame rate is measured."
                                              : "Give the game one command that starts it, so a play can be measured.";
        } else {
            check.passes = facts.fps_low >= wanted * 0.9;
            check.words = "Its lowest was " + std::to_string(std::lround(facts.fps_low)) + " frames a second, of " + std::to_string(std::lround(wanted));
            if (!check.passes)
                check.fix = "Find where the frame rate falls to " + std::to_string(std::lround(facts.fps_low)) + " and make that moment cheaper, until the game holds " +
                            std::to_string(std::lround(wanted)) + " frames a second.";
        }
        out.push_back(std::move(check));
    }

    {
        ShipCheck check;
        check.id = "errors";
        check.title = "Errors";
        if (facts.errors_seen < 0) {
            check.unknown = true;
            check.words = facts.has_run_command ? "No full play was watched yet" : "The game cannot be started yet, so no play was watched";
            check.fix = facts.has_run_command ? "Play the game from its title screen to its end once in Stellar, so its errors are seen."
                                              : "Give the game one command that starts it, so a full play can be watched.";
        } else {
            check.passes = facts.errors_seen == 0;
            check.words = check.passes ? "No error in a full play" : std::to_string(facts.errors_seen) + (facts.errors_seen == 1 ? " error" : " errors") + " in a full play";
            if (!check.passes) check.fix = "Play the game from its title screen to its end, read every error it logs, and fix each one at its cause.";
        }
        out.push_back(std::move(check));
    }
    return out;
}

int ship_checks_failing(const std::vector<ShipCheck>& checks) {
    int count = 0;
    for (const auto& check : checks) count += check.passes ? 0 : 1;
    return count;
}

int ship_checks_unknown(const std::vector<ShipCheck>& checks) {
    int count = 0;
    for (const auto& check : checks) count += check.unknown ? 1 : 0;
    return count;
}

PackageResult package_game(const fs::path& root, const std::string& name) {
    PackageResult out;
    const auto set = ship_set(root);
    out.folder = set.folder;
    if (set.folder.empty()) {
        out.error = "No index.html was found in dist/, build/, public/ or the game's folder: there is no web game to pack yet";
        return out;
    }
    bool has_index = false;
    for (const auto& file : set.files) has_index = has_index || file.name == "index.html";
    if (!has_index) {
        out.error = "index.html could not be read";
        return out;
    }
    std::error_code error;
    fs::create_directories(root / "ship", error);
    if (error) {
        out.error = "The folder ship/ could not be made: " + error.message();
        return out;
    }
    const auto zip = root / "ship" / (file_word(name) + "-web.zip");
    auto part = zip;
    part += ".part";
    out.error = write_zip(part, set, out.bytes);
    if (out.error.empty()) {
        fs::rename(part, zip, error);
        if (error) out.error = "The file " + zip.string() + " could not be written: " + error.message();
    }
    if (!out.error.empty()) {
        fs::remove(part, error);
        out.bytes = 0;
        return out;
    }
    out.zip = zip;
    out.files = static_cast<int>(set.files.size());
    return out;
}

std::string ship_instructions(const PackageResult& result) {
    if (!result.error.empty()) return "No package was made: " + result.error + ".";
    return "The game is packed in " + result.zip.string() + ": " + std::to_string(result.files) + (result.files == 1 ? " file, " : " files, ") + weight_words(result.bytes) +
           ", with index.html at the top. Upload that zip to a web host for games, such as itch.io, as an HTML game that is played in the browser. "
           "Stellar publishes nowhere itself: the file stays on this computer until you upload it.";
}

fs::path store_page_file(const fs::path& root) { return root / "notes" / "store" / "page.json"; }

StorePage read_store_page(const fs::path& root, const std::string& name) {
    StorePage out;
    out.name = name;
    const auto text = slurp(store_page_file(root), 2u * 1024u * 1024u);
    if (text.empty()) return out;
    const auto page = json::parse(text, nullptr, false);
    if (!page.is_object()) return out;
    out.known = true;
    if (const auto said = text_of(page, "name"); !said.empty()) out.name = said;
    out.line = text_of(page, "line");
    out.words = text_of(page, "words");
    out.trailer = text_of(page, "trailer");
    if (const auto pictures = page.find("pictures"); pictures != page.end() && pictures->is_array())
        for (const auto& picture : *pictures)
            if (picture.is_string() && !picture.get<std::string>().empty()) out.pictures.push_back(picture.get<std::string>());
    return out;
}

std::string write_store_page(const fs::path& root, const StorePage& page) {
    json out = {{"name", page.name}, {"line", page.line}, {"words", page.words}, {"pictures", page.pictures}, {"trailer", page.trailer}};
    return put_file(store_page_file(root), out.dump(2, ' ', false, json::error_handler_t::replace) + "\n");
}

std::vector<FriendNote> read_friend_notes(const fs::path& root) {
    std::vector<FriendNote> out;
    std::error_code error;
    const auto folder = root / "notes" / "feedback";
    if (!fs::is_directory(folder, error)) return out;
    std::vector<std::pair<long long, fs::path>> files;
    for (fs::directory_iterator at(folder, fs::directory_options::skip_permission_denied, error), end; !error && at != end; at.increment(error)) {
        if (!at->is_regular_file(error)) continue;
        const auto kind = lower(at->path().extension().string());
        if (kind != ".md" && kind != ".txt") continue;
        files.push_back({unix_seconds(at->path()), at->path()});
        if (files.size() >= 2000) break;
    }
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    for (const auto& [when, file] : files) {
        if (out.size() >= friend_notes_most) break;
        auto text = slurp(file, 256u * 1024u);
        if (trim(text).empty()) continue;
        FriendNote note;
        note.file = file.filename().string();
        note.when = when;
        const auto first = text.find_first_not_of(" \t\r\n");
        if (lower(text.substr(first, 5)) == "from:") {
            const auto stop = text.find('\n', first);
            note.who = trim(text.substr(first + 5, stop == std::string::npos ? std::string::npos : stop - first - 5));
            text = stop == std::string::npos ? std::string() : text.substr(stop + 1);
        }
        note.words = trim(std::move(text));
        out.push_back(std::move(note));
    }
    return out;
}

} // namespace stellar
