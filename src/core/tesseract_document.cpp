#include "tesseract_document.hpp"

#include "workspace.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <stdexcept>

namespace stellar {
namespace {

using json = nlohmann::json;

// Without a toolkit (a headless server, the tests) text is measured from its length: close enough
// to lay frames out the same way, and the desktop app installs the real font measure.
float approximate_text_width(const TesseractNode&, float size, const std::string& text) {
    std::size_t characters = 0;
    for (const unsigned char c : text) if ((c & 0xC0) != 0x80) ++characters;
    return static_cast<float>(characters) * size * 0.55f;
}

float number(const json& object, const char* key, float fallback) {
    const auto found = object.find(key);
    return found != object.end() && found->is_number() ? found->get<float>() : fallback;
}

TesseractDimension dimension(const json& object, const char* key, TesseractDimension fallback) {
    const auto found = object.find(key);
    if (found == object.end()) return fallback;
    if (found->is_number()) return {TesseractSizeKind::Fixed, std::max(0.0f, found->get<float>())};
    if (found->is_string()) {
        const auto value = found->get<std::string>();
        if (value == "fill_container") return {TesseractSizeKind::Fill, 0.0f};
        if (value == "fit_content") return {TesseractSizeKind::Fit, 0.0f};
    }
    throw std::runtime_error(std::string("Invalid ") + key + "; use a number, fit_content, or fill_container");
}

TesseractNode parse_node(const json& value, bool root, int& next_id, std::set<std::string>& ids, int& count) {
    if (++count > 2000) throw std::runtime_error("Tesseract supports at most 2,000 nodes");
    if (!value.is_object()) throw std::runtime_error("Every Tesseract node must be a JSON object");
    auto type = value.value("type", "");
    if (type.empty()) {
        if (value.contains("content")) type = "text";
        else if (root || value.contains("children") || value.contains("layout") || value.contains("padding") || value.contains("gap")) type = "frame";
        else type = "rect";
    }
    TesseractNode node;
    if (type == "frame") node.kind = TesseractNodeKind::Frame;
    else if (type == "text") node.kind = TesseractNodeKind::Text;
    else if (type == "rect") node.kind = TesseractNodeKind::Rect;
    else if (type == "image") node.kind = TesseractNodeKind::Image;
    else throw std::runtime_error("Unsupported node type '" + type + "'; use frame, text, rect, or image");

    node.id = value.value("id", "");
    if (node.id.empty()) node.id = type + "-" + std::to_string(next_id++);
    if (!ids.insert(node.id).second) throw std::runtime_error("Duplicate node id '" + node.id + "'");
    node.name = value.value("name", node.id);
    node.content = value.value("content", "");
    node.layout = value.value("layout", "horizontal");
    if (node.layout != "horizontal" && node.layout != "vertical" && node.layout != "none") {
        throw std::runtime_error("Invalid layout on '" + node.id + "'; use horizontal, vertical, or none");
    }
    node.justify_content = value.value("justifyContent", "start");
    node.align_items = value.value("alignItems", "start");
    node.fill = value.value("fill", "");
    node.stroke = value.value("stroke", "");
    node.font_family = value.value("fontFamily", "sans");
    if (value.contains("fontWeight")) {
        const auto& weight = value["fontWeight"];
        node.font_weight = weight.is_string() ? weight.get<std::string>() : weight.dump();
    }
    node.text_align = value.value("textAlign", "left");
    node.text_growth = value.value("textGrowth", "auto");
    node.width = dimension(value, "width", root && node.kind == TesseractNodeKind::Frame
        ? TesseractDimension{TesseractSizeKind::Fixed, 360.0f}
        : node.kind == TesseractNodeKind::Rect || node.kind == TesseractNodeKind::Image ? TesseractDimension{TesseractSizeKind::Fixed, 120.0f}
        : TesseractDimension{});
    node.height = dimension(value, "height", node.kind == TesseractNodeKind::Rect || node.kind == TesseractNodeKind::Image
        ? TesseractDimension{TesseractSizeKind::Fixed, 80.0f} : TesseractDimension{});
    node.x = number(value, "x", 0.0f);
    node.y = number(value, "y", 0.0f);
    node.has_x = value.contains("x");
    node.has_y = value.contains("y");
    if (value.contains("padding")) {
        const auto& padding = value["padding"];
        if (padding.is_number()) {
            const float all = std::max(0.0f, padding.get<float>());
            std::fill(std::begin(node.padding), std::end(node.padding), all);
        } else if (padding.is_array() && (padding.size() == 2 || padding.size() == 4)) {
            if (padding.size() == 2) {
                node.padding[0] = node.padding[2] = std::max(0.0f, padding[0].get<float>());
                node.padding[1] = node.padding[3] = std::max(0.0f, padding[1].get<float>());
            } else {
                for (std::size_t i = 0; i < 4; ++i) node.padding[i] = std::max(0.0f, padding[i].get<float>());
            }
        } else {
            throw std::runtime_error("Padding on '" + node.id + "' must be a number, [vertical, horizontal], or [top, right, bottom, left]");
        }
    }
    node.gap = std::max(0.0f, number(value, "gap", 0.0f));
    node.corner_radius = std::max(0.0f, number(value, "cornerRadius", 0.0f));
    node.stroke_width = std::max(0.0f, number(value, "strokeWidth", node.stroke.empty() ? 0.0f : 1.0f));
    node.font_size = std::clamp(number(value, "fontSize", 14.0f), 4.0f, 240.0f);
    node.line_height = std::clamp(number(value, "lineHeight", 1.3f), 0.8f, 3.0f);
    node.opacity = std::clamp(number(value, "opacity", 1.0f), 0.0f, 1.0f);
    node.clip = value.value("clip", false);
    if (value.contains("src") && value["src"].is_string()) node.src = value["src"].get<std::string>();
    if (value.contains("svg") && value["svg"].is_string()) node.svg = value["svg"].get<std::string>();
    if (value.contains("fit") && value["fit"].is_string()) node.fit = value["fit"].get<std::string>();
    if (node.fit != "contain" && node.fit != "fill") node.fit = "cover";
    if (value.contains("variantOf") && value["variantOf"].is_string()) node.variant_of = value["variantOf"].get<std::string>();
    if (value.contains("shadow") && value["shadow"].is_object()) {
        const auto& shadow = value["shadow"];
        node.shadow_x = number(shadow, "x", 0.0f);
        node.shadow_y = number(shadow, "y", 0.0f);
        node.shadow_blur = std::clamp(number(shadow, "blur", 0.0f), 0.0f, 200.0f);
        node.shadow_color = shadow.value("color", "#00000040");
    }
    node.planned = value.contains("planned") && value["planned"].is_boolean() && value["planned"].get<bool>();
    if (value.contains("by") && value["by"].is_string()) node.by = value["by"].get<std::string>();
    if (node.planned && node.kind == TesseractNodeKind::Frame) {
        // A part still to come holds its place: as wide as its parent lets it, and tall enough for its name.
        if (node.height.kind == TesseractSizeKind::Fit) node.height = {TesseractSizeKind::Fixed, 96.0f};
        if (node.width.kind == TesseractSizeKind::Fit && !root) node.width = {TesseractSizeKind::Fill, 0.0f};
    }
    if (root && node.kind == TesseractNodeKind::Frame && node.fill.empty()) node.fill = "#FFFFFF";
    if (value.contains("children")) {
        if (!value["children"].is_array()) throw std::runtime_error("Children on '" + node.id + "' must be an array");
        for (const auto& child : value["children"]) node.children.push_back(parse_node(child, false, next_id, ids, count));
    }
    return node;
}

std::vector<std::string> wrap_text(const TesseractNode& node, float max_width, const TesseractTextMeasure& measure) {
    std::vector<std::string> lines;
    std::size_t paragraph_start = 0;
    while (paragraph_start <= node.content.size()) {
        const auto paragraph_end = node.content.find('\n', paragraph_start);
        const auto paragraph = node.content.substr(paragraph_start,
            paragraph_end == std::string::npos ? std::string::npos : paragraph_end - paragraph_start);
        if (paragraph.empty()) {
            lines.emplace_back();
        } else if (max_width <= 0.0f) {
            lines.push_back(paragraph);
        } else {
            std::string line;
            std::size_t at = 0;
            while (at < paragraph.size()) {
                while (at < paragraph.size() && paragraph[at] == ' ') ++at;
                if (at >= paragraph.size()) break;
                const auto end = paragraph.find(' ', at);
                const auto word = paragraph.substr(at, end == std::string::npos ? std::string::npos : end - at);
                const auto candidate = line.empty() ? word : line + " " + word;
                if (!line.empty() && measure(node, node.font_size, candidate) > max_width) {
                    lines.push_back(line);
                    line = word;
                } else {
                    line = candidate;
                }
                if (end == std::string::npos) break;
                at = end + 1;
            }
            if (!line.empty()) lines.push_back(line);
        }
        if (paragraph_end == std::string::npos) break;
        paragraph_start = paragraph_end + 1;
    }
    if (lines.empty()) lines.emplace_back();
    return lines;
}

void measure_node(TesseractNode& node, float available_width, float available_height, const TesseractTextMeasure& measure) {
    float width = node.width.kind == TesseractSizeKind::Fixed ? node.width.value
        : node.width.kind == TesseractSizeKind::Fill ? std::max(0.0f, available_width) : 0.0f;
    float height = node.height.kind == TesseractSizeKind::Fixed ? node.height.value
        : node.height.kind == TesseractSizeKind::Fill ? std::max(0.0f, available_height) : 0.0f;

    if (node.kind == TesseractNodeKind::Text) {
        const bool wraps = node.text_growth != "auto" && (node.width.kind != TesseractSizeKind::Fit || available_width > 0.0f);
        const float wrap_width = wraps ? (node.width.kind == TesseractSizeKind::Fit ? available_width : width) : 0.0f;
        const auto lines = wrap_text(node, wrap_width, measure);
        node.line_count = lines.size();
        float natural_width = 0.0f;
        for (const auto& line : lines) natural_width = std::max(natural_width, measure(node, node.font_size, line));
        const float natural_height = static_cast<float>(lines.size()) * node.font_size * node.line_height;
        if (node.width.kind == TesseractSizeKind::Fit) width = natural_width;
        if (node.height.kind == TesseractSizeKind::Fit) height = natural_height;
    } else if (node.kind == TesseractNodeKind::Frame) {
        const float horizontal = node.padding[1] + node.padding[3];
        const float vertical = node.padding[0] + node.padding[2];
        const float inner_width = std::max(0.0f, (width > 0.0f ? width : available_width) - horizontal);
        const float inner_height = std::max(0.0f, (height > 0.0f ? height : available_height) - vertical);
        float children_width = 0.0f;
        float children_height = 0.0f;
        std::size_t flow_children = 0;
        for (auto& child : node.children) {
            measure_node(child, inner_width, inner_height, measure);
            if (node.layout != "none" && (child.has_x || child.has_y)) continue;
            ++flow_children;
            if (node.layout == "vertical") {
                children_width = std::max(children_width, child.measured_width);
                children_height += child.measured_height;
            } else if (node.layout == "horizontal") {
                children_width += child.measured_width;
                children_height = std::max(children_height, child.measured_height);
            } else {
                children_width = std::max(children_width, child.x + child.measured_width);
                children_height = std::max(children_height, child.y + child.measured_height);
            }
        }
        if (flow_children > 1 && node.layout != "none") {
            const float gaps = node.gap * static_cast<float>(flow_children - 1);
            if (node.layout == "vertical") children_height += gaps;
            else children_width += gaps;
        }
        if (node.width.kind == TesseractSizeKind::Fit) width = children_width + horizontal;
        if (node.height.kind == TesseractSizeKind::Fit) height = children_height + vertical;
    }
    node.measured_width = std::max(0.0f, width);
    node.measured_height = std::max(0.0f, height);
}

void place_node(TesseractNode& node, float x, float y, float width, float height) {
    node.bounds = {x, y, std::max(0.0f, width), std::max(0.0f, height)};
    if (node.kind != TesseractNodeKind::Frame) return;
    const float left = x + node.padding[3];
    const float top = y + node.padding[0];
    const float inner_width = std::max(0.0f, width - node.padding[1] - node.padding[3]);
    const float inner_height = std::max(0.0f, height - node.padding[0] - node.padding[2]);
    if (node.layout == "none") {
        for (auto& child : node.children) {
            const float child_width = child.width.kind == TesseractSizeKind::Fill ? inner_width : child.measured_width;
            const float child_height = child.height.kind == TesseractSizeKind::Fill ? inner_height : child.measured_height;
            place_node(child, left + child.x, top + child.y, child_width, child_height);
        }
        return;
    }

    const bool vertical = node.layout == "vertical";
    const float inner_main = vertical ? inner_height : inner_width;
    float fixed_main = 0.0f;
    std::size_t fill_count = 0;
    std::size_t flow_children = 0;
    for (const auto& child : node.children) {
        if (child.has_x || child.has_y) continue;
        ++flow_children;
        const auto& dimension = vertical ? child.height : child.width;
        if (dimension.kind == TesseractSizeKind::Fill) ++fill_count;
        else fixed_main += vertical ? child.measured_height : child.measured_width;
    }
    const float gaps = flow_children > 1 ? node.gap * static_cast<float>(flow_children - 1) : 0.0f;
    const float fill_main = fill_count > 0 ? std::max(0.0f, inner_main - fixed_main - gaps) / static_cast<float>(fill_count) : 0.0f;
    float content_main = gaps;
    for (const auto& child : node.children) {
        if (child.has_x || child.has_y) continue;
        const auto& dimension = vertical ? child.height : child.width;
        content_main += dimension.kind == TesseractSizeKind::Fill ? fill_main : vertical ? child.measured_height : child.measured_width;
    }
    float cursor = vertical ? top : left;
    const float extra = std::max(0.0f, inner_main - content_main);
    float gap = node.gap;
    if (node.justify_content == "center") cursor += extra * 0.5f;
    else if (node.justify_content == "end") cursor += extra;
    else if (node.justify_content == "space_between" && flow_children > 1 && fill_count == 0) {
        gap += extra / static_cast<float>(flow_children - 1);
    }

    for (auto& child : node.children) {
        if (child.has_x || child.has_y) {
            const float child_width = child.width.kind == TesseractSizeKind::Fill ? inner_width : child.measured_width;
            const float child_height = child.height.kind == TesseractSizeKind::Fill ? inner_height : child.measured_height;
            place_node(child, left + child.x, top + child.y, child_width, child_height);
            continue;
        }
        const float child_main = (vertical ? child.height : child.width).kind == TesseractSizeKind::Fill
            ? fill_main : vertical ? child.measured_height : child.measured_width;
        const float inner_cross = vertical ? inner_width : inner_height;
        const float child_cross = (vertical ? child.width : child.height).kind == TesseractSizeKind::Fill
            ? inner_cross : vertical ? child.measured_width : child.measured_height;
        float cross = vertical ? left : top;
        if (node.align_items == "center") cross += (inner_cross - child_cross) * 0.5f;
        else if (node.align_items == "end") cross += inner_cross - child_cross;
        if (vertical) place_node(child, cross, cursor, child_cross, child_main);
        else place_node(child, cursor, cross, child_main, child_cross);
        cursor += child_main + gap;
    }
}

bool intersects(const TesseractRect& a, const TesseractRect& b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

const TesseractNode* find_in(const std::vector<TesseractNode>& nodes, const std::string& id) {
    for (const auto& node : nodes) {
        if (node.id == id) return &node;
        if (const auto* found = find_in(node.children, id)) return found;
    }
    return nullptr;
}

TesseractNode* find_in(std::vector<TesseractNode>& nodes, const std::string& id) {
    for (auto& node : nodes) {
        if (node.id == id) return &node;
        if (auto* found = find_in(node.children, id)) return found;
    }
    return nullptr;
}

const TesseractNode* parent_in(const std::vector<TesseractNode>& nodes, const std::string& id) {
    for (const auto& node : nodes) {
        for (const auto& child : node.children) if (child.id == id) return &node;
        if (const auto* found = parent_in(node.children, id)) return found;
    }
    return nullptr;
}

void assign_path(TesseractNode& node, const std::vector<std::size_t>& path) {
    node.path = path;
    for (std::size_t i = 0; i < node.children.size(); ++i) {
        auto child_path = path;
        child_path.push_back(i);
        assign_path(node.children[i], child_path);
    }
}

std::string default_document() {
    return R"({
  "version": "stellar-tesseract/1",
  "variables": {
    "accent": "#65C18C",
    "ink": "#131714",
    "paper": "#FFFFFF"
  },
  "children": []
}
)";
}

void collect_ids(const nlohmann::json& node, std::set<std::string>& ids) {
    if (!node.is_object()) return;
    if (node.contains("id") && node["id"].is_string()) ids.insert(node["id"].get<std::string>());
    if (node.contains("children") && node["children"].is_array())
        for (const auto& child : node["children"]) collect_ids(child, ids);
}

void rename_ids(nlohmann::json& node, std::set<std::string>& ids) {
    if (!node.is_object()) return;
    if (node.contains("id") && node["id"].is_string()) {
        const auto base = node["id"].get<std::string>() + "-copy";
        auto id = base;
        for (int n = 2; ids.count(id); ++n) id = base + "-" + std::to_string(n);
        ids.insert(id);
        node["id"] = id;
    }
    if (node.contains("name") && node["name"].is_string()) node["name"] = node["name"].get<std::string>() + " copy";
    if (node.contains("children") && node["children"].is_array())
        for (auto& child : node["children"]) rename_ids(child, ids);
}

} // namespace

TesseractColor tesseract_color(const std::string& raw, const std::map<std::string, std::string>& variables, float opacity) {
    TesseractColor fallback{0.12f, 0.14f, 0.13f, opacity};
    std::string value = raw;
    if (!value.empty() && value.front() == '$') {
        const auto found = variables.find(value.substr(1));
        if (found == variables.end()) return fallback;
        value = found->second;
    }
    if (value.size() < 4 || value.front() != '#') return fallback;
    const std::string hex = value.substr(1);
    if (!std::all_of(hex.begin(), hex.end(), [](unsigned char c) { return std::isxdigit(c); })) return fallback;
    std::string full;
    if (hex.size() == 3) {
        for (const char c : hex) { full.push_back(c); full.push_back(c); }
    } else if (hex.size() == 6 || hex.size() == 8) {
        full = hex;
    } else {
        return fallback;
    }
    const auto channel = [&](std::size_t offset) {
        return static_cast<float>(std::stoi(full.substr(offset, 2), nullptr, 16)) / 255.0f;
    };
    const float alpha = full.size() == 8 ? channel(6) : 1.0f;
    return {channel(0), channel(2), channel(4), alpha * opacity};
}

TesseractGradient tesseract_gradient(const std::string& fill, const std::map<std::string, std::string>& variables, float opacity) {
    TesseractGradient gradient;
    static const std::string head = "linear-gradient(";
    if (fill.compare(0, head.size(), head) != 0 || fill.back() != ')') return gradient;
    std::vector<std::string> parts;
    std::string part;
    for (std::size_t i = head.size(); i + 1 < fill.size(); ++i) {
        if (fill[i] == ',') parts.push_back(std::exchange(part, {}));
        else if (!std::isspace(static_cast<unsigned char>(fill[i])) || !part.empty()) part.push_back(fill[i]);
    }
    parts.push_back(part);
    for (auto& one : parts) {
        while (!one.empty() && std::isspace(static_cast<unsigned char>(one.back()))) one.pop_back();
        if (one.empty()) continue;
        if (one.size() > 3 && one.compare(one.size() - 3, 3, "deg") == 0 && gradient.stops.empty()) {
            try { gradient.angle = std::stof(one.substr(0, one.size() - 3)); } catch (const std::exception&) {}
            continue;
        }
        if (one == "to right") { gradient.angle = 90.0f; continue; }
        if (one == "to left") { gradient.angle = 270.0f; continue; }
        if (one == "to bottom") { gradient.angle = 180.0f; continue; }
        if (one == "to top") { gradient.angle = 0.0f; continue; }
        // (A stop's place, "#A 40%", is not kept: the colours are spread evenly.)
        if (const auto space = one.find(' '); space != std::string::npos) one.resize(space);
        if (one.front() == '#' || one.front() == '$') gradient.stops.push_back(tesseract_color(one, variables, opacity));
    }
    if (gradient.stops.size() < 2 || gradient.stops.size() > 8) gradient.stops.clear();
    return gradient;
}

std::string tesseract_project_tokens(const std::filesystem::path& workspace) {
    namespace fs = std::filesystem;
    static const std::set<std::string> skipped = {"node_modules", ".git", "build", "dist", "out", ".next", "target", "vendor", "third_party", ".stellar", "coverage", ".venv"};
    std::vector<std::pair<std::string, std::string>> tokens;
    std::set<std::string> seen, fonts;
    std::vector<std::string> sources;
    std::size_t visited = 0;
    std::error_code error;
    const auto is_hex = [](const std::string& value) {
        if (value.size() != 4 && value.size() != 7 && value.size() != 9) return false;
        return value.front() == '#' && std::all_of(value.begin() + 1, value.end(), [](unsigned char c) { return std::isxdigit(c); });
    };
    for (auto it = fs::recursive_directory_iterator(workspace, fs::directory_options::skip_permission_denied, error);
         !error && it != fs::recursive_directory_iterator() && visited < 4000 && tokens.size() < 48; it.increment(error)) {
        ++visited;
        const auto name = it->path().filename().string();
        if (it->is_directory(error)) {
            if (it.depth() >= 5 || skipped.count(name) || (name.size() > 1 && name.front() == '.')) it.disable_recursion_pending();
            continue;
        }
        const auto extension = it->path().extension().string();
        const bool css = extension == ".css" || extension == ".scss";
        const bool tailwind = name.rfind("tailwind.config.", 0) == 0;
        if (!css && !tailwind) continue;
        if (it->file_size(error) > 400 * 1024 || error) { error.clear(); continue; }
        const auto text = read_file(it->path());
        const auto before = tokens.size();
        for (std::size_t at = 0; at < text.size() && tokens.size() < 48;) {
            std::string key, value;
            if (css) {
                at = text.find("--", at);
                if (at == std::string::npos) break;
                auto end = at + 2;
                while (end < text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '-' || text[end] == '_')) ++end;
                key = text.substr(at + 2, end - at - 2);
                at = end;
                while (end < text.size() && std::isspace(static_cast<unsigned char>(text[end]))) ++end;
                if (end >= text.size() || text[end] != ':') continue;
                auto stop = text.find_first_of(";}\n", end);
                if (stop == std::string::npos) stop = text.size();
                value = text.substr(end + 1, stop - end - 1);
            } else {
                at = text.find('#', at);
                if (at == std::string::npos) break;
                auto end = at + 1;
                while (end < text.size() && std::isxdigit(static_cast<unsigned char>(text[end]))) ++end;
                value = text.substr(at, end - at);
                // The key before it: name: '#hex' or "name": "#hex".
                auto back = at;
                while (back > 0 && (text[back - 1] == '\'' || text[back - 1] == '"' || std::isspace(static_cast<unsigned char>(text[back - 1])))) --back;
                at = end;
                if (back == 0 || text[back - 1] != ':') continue;
                --back;
                while (back > 0 && (text[back - 1] == '\'' || text[back - 1] == '"' || std::isspace(static_cast<unsigned char>(text[back - 1])))) --back;
                auto start = back;
                while (start > 0 && (std::isalnum(static_cast<unsigned char>(text[start - 1])) || text[start - 1] == '-' || text[start - 1] == '_')) --start;
                key = text.substr(start, back - start);
            }
            while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.erase(value.begin());
            while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.pop_back();
            if (key.empty()) continue;
            if (css && key.find("font") != std::string::npos && !value.empty() && value.size() < 80 && value.find("var(") == std::string::npos) fonts.insert(value);
            if (!is_hex(value) || !seen.insert(key).second) continue;
            tokens.emplace_back(key, value);
        }
        if (tokens.size() > before && sources.size() < 4) sources.push_back(fs::relative(it->path(), workspace, error).generic_string());
    }
    if (tokens.empty()) return {};
    std::string out = "PROJECT DESIGN TOKENS (this workspace's own, from";
    for (std::size_t i = 0; i < sources.size(); ++i) out += (i ? ", " : " ") + sources[i];
    out += "): build with these, as the document's variables under the same names, before inventing any colour of your own.\n";
    for (const auto& [key, value] : tokens) out += key + " " + value + "; ";
    if (!fonts.empty()) {
        out += "\nFonts it names:";
        std::size_t count = 0;
        for (const auto& font : fonts) if (count++ < 3) out += " " + font + ";";
    }
    return out;
}

void TesseractDocument::set_text_measure(TesseractTextMeasure measure) {
    measure_ = std::move(measure);
    layout();
}

float TesseractDocument::measure_text(const TesseractNode& node, float size, const std::string& text) const {
    return measure_ ? measure_(node, size, text) : approximate_text_width(node, size, text);
}

std::vector<std::string> TesseractDocument::wrap(const TesseractNode& node, float max_width) const {
    return wrap_text(node, max_width, [this](const TesseractNode& n, float size, const std::string& text) {
        return measure_text(n, size, text);
    });
}

void TesseractDocument::open(const std::filesystem::path& file) {
    file_ = file;
    roots_.clear();
    variables_.clear();
    selected_id_.clear();
    error_.clear();
    has_modified_ = false;
    emptiness_changed_ = true;
    next_poll_ = {};
    load();
}

// Takes a parsed document as the one shown: its frames, its variables, their places. Throws when it is not one.
void TesseractDocument::read(const json& document) {
    if (!document.is_object() || !document.contains("children") || !document["children"].is_array()) {
        throw std::runtime_error("Tesseract document needs a children array");
    }
    std::vector<TesseractNode> roots;
    std::map<std::string, std::string> variables;
    if (document.contains("variables") && document["variables"].is_object()) {
        for (const auto& [key, value] : document["variables"].items()) {
            if (value.is_string()) variables[key] = value.get<std::string>();
            else if (value.is_number()) variables[key] = value.dump();
        }
    }
    int next_id = 1;
    int count = 0;
    std::set<std::string> ids;
    for (const auto& value : document["children"]) {
        auto node = parse_node(value, true, next_id, ids, count);
        if (node.kind != TesseractNodeKind::Frame) throw std::runtime_error("Root nodes must be frames");
        roots.push_back(std::move(node));
    }
    const bool changed_emptiness = roots_.empty() != roots.empty();
    for (std::size_t i = 0; i < roots.size(); ++i) assign_path(roots[i], {i});
    roots_ = std::move(roots);
    variables_ = std::move(variables);
    document_ = document;
    saved_document_ = document_.dump(2) + "\n";
    if (changed_emptiness) emptiness_changed_ = true;
    error_.clear();
    if (!selected_id_.empty() && !find(selected_id_)) selected_id_.clear();
    layout();
}

bool TesseractDocument::preview(const std::string& text) {
    try {
        read(json::parse(text));
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

void TesseractDocument::load() {
    std::error_code error;
    if (!std::filesystem::exists(file_, error)) {
        write_file(file_, default_document());
    }
    const auto modified = std::filesystem::last_write_time(file_, error);
    if (error) throw std::runtime_error("Cannot inspect Tesseract document: " + error.message());
    try {
        read(json::parse(read_file(file_)));
        modified_ = modified;
        has_modified_ = true;
    } catch (const std::exception& parse_error) {
        error_ = parse_error.what();
        modified_ = modified;
        has_modified_ = true;
    }
}

bool TesseractDocument::reload_if_changed() {
    const auto now = std::chrono::steady_clock::now();
    if (now < next_poll_) return false;
    next_poll_ = now + std::chrono::milliseconds(350);
    std::error_code error;
    if (!std::filesystem::exists(file_, error)) {
        if (!has_modified_ && roots_.empty()) return false;
        roots_.clear();
        selected_id_.clear();
        has_modified_ = false;
        error_.clear();
        return true;
    }
    const auto modified = std::filesystem::last_write_time(file_, error);
    if (error || (has_modified_ && modified == modified_)) return false;
    load();
    // Someone else (usually the agent) rewrote the document.
    undo_stack_.clear();
    redo_stack_.clear();
    return true;
}

bool TesseractDocument::restore(std::vector<std::string>& from, std::vector<std::string>& to) {
    if (from.empty()) return false;
    try {
        const auto previous = saved_document_;
        write_file(file_, from.back());
        from.pop_back();
        to.push_back(previous);
        load();
        return error_.empty();
    } catch (const std::exception& restore_error) {
        error_ = restore_error.what();
        return false;
    }
}

bool TesseractDocument::undo() { return restore(undo_stack_, redo_stack_); }

bool TesseractDocument::redo() { return restore(redo_stack_, undo_stack_); }

void TesseractDocument::layout() {
    std::vector<TesseractRect> placed;
    for (auto& root : roots_) {
        measure_node(root, 360.0f, 240.0f, [this](const TesseractNode& n, float size, const std::string& text) { return measure_text(n, size, text); });
        if (root.has_x || root.has_y) {
            TesseractRect bounds{root.x, root.y, root.measured_width, root.measured_height};
            root.bounds = bounds;
            placed.push_back(bounds);
        }
    }
    float cursor_x = 0.0f;
    float cursor_y = 0.0f;
    float row_height = 0.0f;
    int column = 0;
    for (auto& root : roots_) {
        if (root.has_x || root.has_y) continue;
        TesseractRect candidate{cursor_x, cursor_y, root.measured_width, root.measured_height};
        int attempts = 0;
        bool moving = true;
        while (moving && attempts++ < 10000) {
            moving = false;
            for (const auto& other : placed) {
                if (!intersects(candidate, other)) continue;
                candidate.x = other.x + other.width + 40.0f;
                moving = true;
            }
            if (candidate.x > 1600.0f) {
                candidate.x = 0.0f;
                candidate.y += row_height + 40.0f;
                row_height = 0.0f;
                moving = true;
            }
        }
        root.bounds = candidate;
        placed.push_back(candidate);
        cursor_x = candidate.x + candidate.width + 40.0f;
        row_height = std::max(row_height, candidate.height);
        if (++column >= 3) {
            column = 0;
            cursor_x = 0.0f;
            cursor_y = candidate.y + row_height + 40.0f;
            row_height = 0.0f;
        }
    }
    for (auto& root : roots_) place_node(root, root.bounds.x, root.bounds.y, root.measured_width, root.measured_height);
}

const std::filesystem::path& TesseractDocument::file() const { return file_; }
const std::vector<TesseractNode>& TesseractDocument::roots() const { return roots_; }
const std::string& TesseractDocument::selected_id() const { return selected_id_; }
const std::string& TesseractDocument::error() const { return error_; }
const TesseractNode* TesseractDocument::find(const std::string& id) const { return find_in(roots_, id); }
TesseractNode* TesseractDocument::find_mutable(const std::string& id) { return find_in(roots_, id); }

const TesseractNode* TesseractDocument::parent(const std::string& id) const { return parent_in(roots_, id); }

const TesseractNode* TesseractDocument::root(const std::string& id) const {
    for (const auto& candidate : roots_) if (find_in(candidate.children, id) || candidate.id == id) return &candidate;
    return nullptr;
}

nlohmann::json* TesseractDocument::raw_node(const TesseractNode& node) {
    auto* current = &document_;
    for (const auto index : node.path) {
        if (!current->is_object() || !current->contains("children") || !(*current)["children"].is_array() ||
            index >= (*current)["children"].size()) return nullptr;
        current = &(*current)["children"][index];
    }
    return current;
}

bool TesseractDocument::save_selected() {
    const auto* selected = find(selected_id_);
    if (!selected || !raw_node(*selected)) return false;
    return commit_document();
}

// Writes the in-memory document as one undoable step.
bool TesseractDocument::commit_document() {
    try {
        const auto updated = document_.dump(2) + "\n";
        if (updated != saved_document_) {
            undo_stack_.push_back(saved_document_);
            if (undo_stack_.size() > 100) undo_stack_.erase(undo_stack_.begin());
            redo_stack_.clear();
        }
        write_file(file_, updated);
        load();
        return error_.empty();
    } catch (const std::exception& save_error) {
        error_ = save_error.what();
        return false;
    }
}

void TesseractDocument::select(const std::string& id) {
    selected_id_ = find(id) ? id : "";
}

void TesseractDocument::clear_selection() {
    selected_id_.clear();
}

bool TesseractDocument::delete_selected() {
    const auto* selected = find(selected_id_);
    if (!selected || selected->path.empty()) return false;
    auto* parent = &document_;
    for (std::size_t i = 0; i + 1 < selected->path.size(); ++i) {
        if (!parent->contains("children") || !(*parent)["children"].is_array()) return false;
        parent = &(*parent)["children"][selected->path[i]];
    }
    if (!parent->contains("children") || !(*parent)["children"].is_array()) return false;
    auto& children = (*parent)["children"];
    const auto index = selected->path.back();
    if (index >= children.size()) return false;
    children.erase(children.begin() + static_cast<std::ptrdiff_t>(index));
    selected_id_.clear();
    return commit_document();
}

TesseractColor TesseractDocument::text_color(const TesseractNode& node) const {
    const auto color = tesseract_color(node.fill.empty() ? "$ink" : node.fill, variables_, node.opacity);
    return {color.r, color.g, color.b, color.a};
}

bool TesseractDocument::update_selected_text(const std::string& text) {
    auto* selected = find_mutable(selected_id_);
    if (!selected || selected->kind != TesseractNodeKind::Text) return false;
    auto* raw = raw_node(*selected);
    if (!raw) return false;
    selected->content = text;
    (*raw)["content"] = text;
    return save_selected();
}

std::string TesseractDocument::selection_context() const {
    const auto* selected = find(selected_id_);
    if (!selected) return {};
    const auto* selected_root = root(selected_id_);
    if (selected == selected_root) {
        return "The user selected root frame '" + selected->id + "' named '" + selected->name +
            "'. Read its current JSON first and limit the requested changes to that frame unless the user explicitly asks for broader changes.";
    }
    const auto kind = selected->kind == TesseractNodeKind::Text ? "text" : selected->kind == TesseractNodeKind::Rect ? "rect"
                    : selected->kind == TesseractNodeKind::Image ? "image" : "frame";
    return "The user selected " + std::string(kind) + " node '" + selected->id + "' named '" + selected->name +
        "' inside root frame '" + (selected_root ? selected_root->id : "") +
        "'. Read its current JSON first and limit the requested changes to that node unless the user explicitly asks for broader changes.";
}

std::string TesseractDocument::agent_guide(const std::optional<std::string>& frozen_selection) const {
    auto guide = std::string(R"(TESSERACT CANVAS CONTRACT:
Create or refine the native UI document at `.stellar/tesseract.json`; do not replace it with HTML, Markdown, or source-code instructions. Use Read before editing and Write/Edit to keep a complete valid JSON document. Raven reloads it automatically about every 350 ms, so make small coherent changes that the user can see appear live. Preserve unrelated existing frames and never discard a design merely to start over.
Prioritize visible progress: your first tool call may Read `.stellar/tesseract.json`; your next tool call must Write a complete first version. Do not explore the workspace, wiki, or source files before that first render.

Schema: {"version":"stellar-tesseract/1","variables":{"accent":"#65C18C","ink":"#131714","paper":"#FFFFFF"},"children":[ROOT_FRAMES]}.
Every node needs an explicit "type", including nested children. Complete example:
{"type":"frame","id":"login","name":"Login","width":420,"height":480,"layout":"vertical","padding":32,"gap":16,"fill":"$paper","children":[{"type":"text","id":"title","content":"Sign in","fontSize":28,"fill":"$ink"},{"type":"frame","id":"email","width":"fill_container","height":48,"padding":12,"stroke":"#D8DDD9","strokeWidth":1,"children":[{"type":"text","id":"email-placeholder","content":"you@company.com","fill":"#68736C"}]},{"type":"rect","id":"accent-rule","width":"fill_container","height":4,"fill":"$accent"}]}
Node types: frame, text, rect, image. Every root child must be a frame with a unique stable id and a useful name. Supported common fields: id, name, x, y, width, height, fill, stroke, strokeWidth, cornerRadius, opacity. Width/height accept a number, "fit_content", or "fill_container". Root frames default to 360px wide and are auto-placed without overlap when x/y are omitted.
Frames: layout "vertical"|"horizontal"|"none", justifyContent "start"|"center"|"end"|"space_between", alignItems "start"|"center"|"end", gap, padding (number, [vertical,horizontal], or [top,right,bottom,left]), clip, children. Prefer vertical/horizontal layouts and fit_content/fill_container for new structures. A nested node with x/y is absolutely positioned relative to its parent's padded content and leaves other siblings in the automatic flow; preserve those coordinates as user-authored direct edits.
Text: content, fontSize, fontWeight, fontFamily "sans"|"mono", fill, lineHeight, textAlign "left"|"center"|"right", textGrowth "auto"|"fixed-width". Set a fixed/fill width when text should wrap. Text has no padding; use a parent frame for that.
Rect: a colored geometric surface; width and height default to 120×80.
Colors: #RGB, #RRGGBB, #RRGGBBAA, or "$variable" from the document's flat variables map. Set text fill deliberately for contrast. A frame's or rect's fill may also be a gradient, written as the string linear-gradient(135deg, #A, #B): an angle and two to four colours, which may be $variables. Frames, rects and images take "shadow":{"x":0,"y":12,"blur":32,"color":"#00000033"}. No browsers, refs, notes, slides, or arbitrary CSS.
Image: {"type":"image","id":"hero-art","src":".stellar/art/hero.svg","width":320,"height":240,"fit":"cover","cornerRadius":16}. "src" is a PNG, JPEG or SVG file by its path from the workspace root; a small icon may instead carry its markup inline in "svg":"<svg …>". "fit" is "cover" (default), "contain" or "fill"; give the node the picture's own proportions when it has rounded corners.
ART: never stand a grey or flat box where a picture belongs. When the workspace has the image, use it. When it has not, draw it: Write an SVG to `.stellar/art/<name>.svg` (a viewBox with the node's proportions; real shapes and paths, with depth built from layered flat shapes, lighter and darker, since gradients inside an SVG may be drawn flat: a character, a scene, a product shot, a pattern, an icon set) and place it with an image node. One strong, specific illustration is worth more than six abstract blobs; draw what the product actually is.

LOOK AT YOUR WORK: Stellar draws the whole document to `.stellar/tesseract.png` about two seconds after each of your writes. Read that picture after each section and again before you say you are done, and fix what you see in it: overlaps, text that is cut or hard to read, weak contrast, uneven spacing, a part that looks empty or generic.
VARIATIONS: when asked for takes or variations of a frame, leave that frame as it is and add each take as a new root frame with "variantOf":"<that frame's id>" and a name that says what the take tries. Each is a complete design that differs in something real (structure, hierarchy, mood), never in colour alone. The person keeps one on the canvas; the rest go.
FROM CODE: when asked to bring a source file onto the canvas, Read it and the styles it uses and rebuild it faithfully as one root frame named after it: the same structure, copy, colours, spacing and type, with nothing invented.

Build in the open, the person watches every write land: first Write the outer frame with every section of the page as an empty frame that has a useful name and "planned":true (it shows as a dashed outline with that name), then fill one section per Edit, removing "planned" from it as you do; never write the whole finished page in one go. If you hand sections to sub-agents, give each its own sections and have it set "by":"<its name>" on each section frame it writes, and edit one section at a time so two writers never hold the same one; the canvas shows each of them at work. Use real product copy and coherent spacing; avoid decorative cards inside cards. Do not implement the design in repository code unless the user separately asks for implementation. Finish only after the JSON parses and the requested visual structure is complete.)");
    const auto selection = frozen_selection ? *frozen_selection : selection_context();
    if (!selection.empty()) guide += "\n\nSELECTION:\n" + selection;
    return guide;
}

std::vector<const TesseractNode*> TesseractDocument::variants_of(const std::string& id) const {
    std::vector<const TesseractNode*> takes;
    for (const auto& one : roots_) if (!id.empty() && one.variant_of == id) takes.push_back(&one);
    return takes;
}

bool TesseractDocument::keep_variant(const std::string& id) {
    const auto* kept = find(id);
    if (!kept || kept->path.size() != 1 || kept->variant_of.empty()) return false;
    const auto of = kept->variant_of;
    auto& children = document_["children"];
    if (!children.is_array()) return false;
    nlohmann::json next = nlohmann::json::array();
    nlohmann::json place = nullptr;
    for (std::size_t i = 0; i < children.size() && i < roots_.size(); ++i)
        if (roots_[i].id == of) place = children[i];
    for (std::size_t i = 0; i < children.size() && i < roots_.size(); ++i) {
        if (roots_[i].id == of || (roots_[i].variant_of == of && roots_[i].id != id)) continue;
        auto node = children[i];
        if (roots_[i].id == id) {
            node.erase("variantOf");
            // It stands where the frame it replaces stood (or is placed again, when that one was).
            node.erase("x");
            node.erase("y");
            if (place.is_object() && place.contains("x")) node["x"] = place["x"];
            if (place.is_object() && place.contains("y")) node["y"] = place["y"];
        }
        next.push_back(std::move(node));
    }
    children = std::move(next);
    selected_id_ = id;
    return commit_document();
}

// Moves the selected child to another position among its siblings, as one undoable step.
bool TesseractDocument::move_in_flow(int to_index) {
    const auto* selected = find(selected_id_);
    if (!selected || selected->path.size() < 2 || to_index < 0) return false;
    auto* parent_json = &document_;
    for (std::size_t i = 0; i + 1 < selected->path.size(); ++i) parent_json = &(*parent_json)["children"][selected->path[i]];
    auto& siblings = (*parent_json)["children"];
    const auto from = selected->path.back();
    if (!siblings.is_array() || from >= siblings.size()) return false;
    const auto target = std::min<std::size_t>(static_cast<std::size_t>(to_index), siblings.size() - 1);
    if (target == from) return false;
    auto node = siblings[from];
    siblings.erase(siblings.begin() + static_cast<std::ptrdiff_t>(from));
    siblings.insert(siblings.begin() + static_cast<std::ptrdiff_t>(target), node);
    return commit_document();
}

bool TesseractDocument::nudge_selected(float dx, float dy) {
    auto* node = find_mutable(selected_id_);
    if (!node) return false;
    float x = node->x;
    float y = node->y;
    if (const auto* parent_node = parent(selected_id_)) {
        if (!node->has_x) x = node->bounds.x - parent_node->bounds.x - parent_node->padding[3];
        if (!node->has_y) y = node->bounds.y - parent_node->bounds.y - parent_node->padding[0];
    } else {
        if (!node->has_x) x = node->bounds.x;
        if (!node->has_y) y = node->bounds.y;
    }
    auto* raw = raw_node(*node);
    if (!raw) return false;
    (*raw)["x"] = std::round(x + dx);
    (*raw)["y"] = std::round(y + dy);
    return commit_document();
}

bool TesseractDocument::duplicate_selected() {
    const auto* selected = find(selected_id_);
    if (!selected || selected->path.empty()) return false;
    auto* parent_json = &document_;
    for (std::size_t i = 0; i + 1 < selected->path.size(); ++i) parent_json = &(*parent_json)["children"][selected->path[i]];
    auto& siblings = (*parent_json)["children"];
    const auto index = selected->path.back();
    if (!siblings.is_array() || index >= siblings.size()) return false;
    auto copy = siblings[index];
    std::set<std::string> ids;
    collect_ids(document_, ids);
    rename_ids(copy, ids);
    if (selected->path.size() == 1) {
        // A root copy sits to the right of the original, like a new artboard.
        copy["x"] = std::round(selected->bounds.x + selected->bounds.width + 40.0f);
        copy["y"] = std::round(selected->bounds.y);
    } else if (copy.contains("x") || copy.contains("y")) {
        copy["x"] = copy.value("x", 0.0f) + 16.0f;
        copy["y"] = copy.value("y", 0.0f) + 16.0f;
    }
    const auto new_id = copy["id"].get<std::string>();
    siblings.insert(siblings.begin() + static_cast<std::ptrdiff_t>(index + 1), copy);
    if (!commit_document()) return false;
    select(new_id);
    return true;
}

} // namespace stellar
