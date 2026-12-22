#include "tesseract_export.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <set>
#include <sstream>

namespace stellar {
namespace {

enum class Parent { Root, Horizontal, Vertical, Free };

// The colour Tesseract draws when a value or variable is not a valid hex colour.
constexpr const char* kFallbackColor = "#1F2421";

std::string number(float value) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << value;
    auto text = out.str();
    while (!text.empty() && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
    return text == "-0" || text.empty() ? "0" : text;
}

std::string px(float value) { return "[" + number(value) + "px]"; }

std::string resolve_color(const std::string& raw, const std::map<std::string, std::string>& variables) {
    std::string value = raw;
    if (!value.empty() && value.front() == '$') {
        const auto found = variables.find(value.substr(1));
        if (found == variables.end()) return kFallbackColor;
        value = found->second;
    }
    if (value.size() < 4 || value.front() != '#') return kFallbackColor;
    const auto hex = value.substr(1);
    if (!std::all_of(hex.begin(), hex.end(), [](unsigned char c) { return std::isxdigit(c); })) return kFallbackColor;
    if (hex.size() != 3 && hex.size() != 6 && hex.size() != 8) return kFallbackColor;
    return value;
}

// A colour utility such as bg-[#FFFFFF] or text-[#131714]/[0.5].
std::string color_class(const char* prefix, const std::string& raw, float opacity,
                        const std::map<std::string, std::string>& variables) {
    auto result = std::string(prefix) + "-[" + resolve_color(raw, variables) + "]";
    if (opacity < 1.0f) result += "/[" + number(opacity) + "]";
    return result;
}

std::string component_name(const std::string& name, std::set<std::string>& used) {
    std::string result;
    bool upper = true;
    for (const unsigned char c : name) {
        if (std::isalnum(c)) {
            result.push_back(upper ? static_cast<char>(std::toupper(c)) : static_cast<char>(c));
            upper = false;
        } else {
            upper = true;
        }
    }
    if (result.empty() || std::isdigit(static_cast<unsigned char>(result.front()))) result = "Frame" + result;
    auto unique = result;
    for (int n = 2; used.count(unique); ++n) unique = result + std::to_string(n);
    used.insert(unique);
    return unique;
}

bool positioned(const TesseractNode& node, Parent parent) {
    return parent == Parent::Free || (parent != Parent::Root && (node.has_x || node.has_y));
}

void size_classes(std::vector<std::string>& classes, const TesseractNode& node, Parent parent, bool absolute) {
    const bool flow = !absolute && (parent == Parent::Horizontal || parent == Parent::Vertical);
    const auto axis = [&](const TesseractDimension& dimension, bool horizontal, float measured) {
        const char* size = horizontal ? "w-" : "h-";
        if (dimension.kind == TesseractSizeKind::Fixed) {
            classes.push_back(size + px(dimension.value));
        } else if (dimension.kind == TesseractSizeKind::Fill) {
            const bool main_axis = (parent == Parent::Horizontal) == horizontal;
            if (flow && main_axis) {
                classes.push_back("flex-1");
                classes.push_back(horizontal ? "min-w-0" : "min-h-0");
            } else if (flow) {
                classes.push_back("self-stretch");
            } else {
                classes.push_back(std::string(size) + "full");
            }
        } else if (node.kind == TesseractNodeKind::Frame && node.layout == "none" && !node.children.empty()) {
            // Every child is absolute, so CSS cannot size the frame from them; keep Tesseract's size.
            classes.push_back(size + px(measured));
        }
    };
    axis(node.width, true, node.measured_width);
    axis(node.height, false, node.measured_height);
    // Tesseract never shrinks an element to make room, so flow children opt out of flex-shrink.
    if (flow && node.width.kind != TesseractSizeKind::Fill && node.height.kind != TesseractSizeKind::Fill) {
        classes.push_back("shrink-0");
    }
}

void padding_classes(std::vector<std::string>& classes, const float padding[4]) {
    const float top = padding[0], right = padding[1], bottom = padding[2], left = padding[3];
    if (top == 0.0f && right == 0.0f && bottom == 0.0f && left == 0.0f) return;
    if (top == right && right == bottom && bottom == left) {
        classes.push_back("p-" + px(top));
    } else if (top == bottom && left == right) {
        if (top > 0.0f) classes.push_back("py-" + px(top));
        if (left > 0.0f) classes.push_back("px-" + px(left));
    } else {
        if (top > 0.0f) classes.push_back("pt-" + px(top));
        if (right > 0.0f) classes.push_back("pr-" + px(right));
        if (bottom > 0.0f) classes.push_back("pb-" + px(bottom));
        if (left > 0.0f) classes.push_back("pl-" + px(left));
    }
}

std::string font_weight_class(const std::string& weight) {
    if (weight.empty() || weight == "normal" || weight == "regular" || weight == "400") return {};
    if (weight == "bold" || weight == "700") return "font-bold";
    if (weight == "semibold" || weight == "demibold" || weight == "600") return "font-semibold";
    if (weight == "medium" || weight == "500") return "font-medium";
    if (weight == "light" || weight == "300") return "font-light";
    if (std::all_of(weight.begin(), weight.end(), [](unsigned char c) { return std::isdigit(c); })) return "font-[" + weight + "]";
    return {};
}

std::string join(const std::vector<std::string>& classes) {
    std::string result;
    for (const auto& item : classes) {
        if (item.empty()) continue;
        if (!result.empty()) result.push_back(' ');
        result += item;
    }
    return result;
}

void emit(std::ostringstream& out, const TesseractNode& node, Parent parent, const float parent_padding[4],
          const std::map<std::string, std::string>& variables, int depth) {
    const std::string indent(static_cast<std::size_t>(depth) * 2, ' ');
    std::vector<std::string> classes;
    const bool absolute = positioned(node, parent);
    if (absolute) {
        // Tesseract measures x/y from the parent's padded content; CSS from its padding edge.
        classes.push_back("absolute");
        classes.push_back("left-" + px(parent_padding[3] + (node.has_x || parent == Parent::Free ? node.x : 0.0f)));
        classes.push_back("top-" + px(parent_padding[0] + (node.has_y || parent == Parent::Free ? node.y : 0.0f)));
    }

    if (node.kind == TesseractNodeKind::Frame) {
        const bool free = node.layout == "none";
        const bool any_positioned = std::any_of(node.children.begin(), node.children.end(), [&](const TesseractNode& child) {
            return free || child.has_x || child.has_y;
        });
        if (!absolute && (parent == Parent::Root || any_positioned)) classes.push_back("relative");
        if (!free) {
            classes.push_back("flex");
            classes.push_back(node.layout == "vertical" ? "flex-col" : "flex-row");
            if (node.justify_content == "center") classes.push_back("justify-center");
            else if (node.justify_content == "end") classes.push_back("justify-end");
            else if (node.justify_content == "space_between") classes.push_back("justify-between");
            classes.push_back(node.align_items == "center" ? "items-center" : node.align_items == "end" ? "items-end" : "items-start");
            if (node.gap > 0.0f) classes.push_back("gap-" + px(node.gap));
        }
    }
    size_classes(classes, node, parent, absolute);
    if (node.kind == TesseractNodeKind::Frame) padding_classes(classes, node.padding);

    if (node.kind != TesseractNodeKind::Text) {
        if (const auto gradient = tesseract_gradient(node.fill, variables); !gradient.stops.empty()) {
            // An arbitrary value holds no spaces: Tailwind reads an underscore as one.
            std::string value;
            for (const char c : node.fill) if (c != ' ') value.push_back(c);
            for (std::size_t at = value.find('$'); at != std::string::npos; at = value.find('$', at)) {
                auto end = at + 1;
                while (end < value.size() && (std::isalnum(static_cast<unsigned char>(value[end])) || value[end] == '-' || value[end] == '_')) ++end;
                const auto found = variables.find(value.substr(at + 1, end - at - 1));
                value.replace(at, end - at, found == variables.end() ? "#000000" : found->second);
            }
            classes.push_back("bg-[" + value + "]");
        } else if (!node.fill.empty()) classes.push_back(color_class("bg", node.fill, node.opacity, variables));
        if (node.shadow_blur > 0.0f || node.shadow_x != 0.0f || node.shadow_y != 0.0f) {
            const auto tone = variables.count(node.shadow_color.size() > 1 && node.shadow_color.front() == '$' ? node.shadow_color.substr(1) : std::string())
                ? variables.at(node.shadow_color.substr(1)) : node.shadow_color;
            classes.push_back("shadow-[" + number(node.shadow_x) + "px_" + number(node.shadow_y) + "px_" + number(node.shadow_blur) + "px_" + tone + "]");
        }
        if (node.kind == TesseractNodeKind::Image) classes.push_back(node.fit == "contain" ? "object-contain" : node.fit == "fill" ? "object-fill" : "object-cover");
        if (!node.stroke.empty() && node.stroke_width > 0.0f) {
            classes.push_back("ring-inset");
            classes.push_back("ring-" + px(node.stroke_width));
            classes.push_back(color_class("ring", node.stroke, node.opacity, variables));
        }
        if (node.corner_radius > 0.0f) classes.push_back("rounded-" + px(node.corner_radius));
        if (node.clip) classes.push_back("overflow-hidden");
    } else {
        if (node.font_family == "mono") classes.push_back("font-mono");
        classes.push_back("text-" + px(node.font_size));
        classes.push_back("leading-[" + number(node.line_height) + "]");
        classes.push_back(font_weight_class(node.font_weight));
        classes.push_back(color_class("text", node.fill.empty() ? "$ink" : node.fill, node.opacity, variables));
        if (node.text_align == "center") classes.push_back("text-center");
        else if (node.text_align == "right") classes.push_back("text-right");
        classes.push_back(node.text_growth == "auto" ? "whitespace-pre" : "whitespace-pre-wrap break-words");
    }

    const auto class_name = join(classes);
    if (node.kind == TesseractNodeKind::Text) {
        // A JSON string is a valid JavaScript string literal, so any content is escaped safely.
        out << indent << "<p className=\"" << class_name << "\">{" << nlohmann::json(node.content).dump() << "}</p>\n";
        return;
    }
    if (node.kind == TesseractNodeKind::Image) {
        if (!node.src.empty()) out << indent << "<img className=\"" << class_name << "\" src={" << nlohmann::json(node.src).dump() << "} alt={" << nlohmann::json(node.name).dump() << "} />\n";
        else out << indent << "<div className=\"" << class_name << "\" role=\"img\" aria-label={" << nlohmann::json(node.name).dump() << "} dangerouslySetInnerHTML={{ __html: " << nlohmann::json(node.svg).dump() << " }} />\n";
        return;
    }
    if (node.children.empty()) {
        out << indent << "<div className=\"" << class_name << "\" />\n";
        return;
    }
    out << indent << "<div className=\"" << class_name << "\">\n";
    const Parent child_parent = node.layout == "none" ? Parent::Free : node.layout == "vertical" ? Parent::Vertical : Parent::Horizontal;
    for (const auto& child : node.children) emit(out, child, child_parent, node.padding, variables, depth + 1);
    out << indent << "</div>\n";
}

} // namespace

ReactExport tesseract_to_react(const std::vector<const TesseractNode*>& roots,
                               const std::map<std::string, std::string>& variables) {
    ReactExport result;
    std::ostringstream out;
    out << "// Generated by Stellar from .stellar/tesseract.json · React + Tailwind CSS (v3.3+ or v4).\n";
    if (!variables.empty()) {
        out << "// Document variables:";
        for (const auto& [name, value] : variables) out << " $" << name << " " << value << ";";
        out << "\n";
    }
    std::set<std::string> used;
    const float no_padding[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (const auto* root : roots) {
        if (!root) continue;
        const auto name = component_name(root->name.empty() ? root->id : root->name, used);
        result.components.push_back(name);
        out << "\nexport function " << name << "() {\n  return (\n";
        emit(out, *root, Parent::Root, no_padding, variables, 2);
        out << "  );\n}\n";
    }
    result.code = out.str();
    return result;
}

} // namespace stellar
