#pragma once

#include "tesseract_document.hpp"

#include <map>
#include <string>
#include <vector>

namespace stellar {

struct ReactExport {
    std::string code;                     // one .tsx module
    std::vector<std::string> components;  // exported component names, one per root frame
};

// Turns root frames into React components styled with Tailwind CSS utility classes (v3.3+ or v4).
// Layout maps onto flexbox the way Tesseract measures it: vertical/horizontal become flex-col/row,
// fill_container shares the main axis (flex-1) or stretches across it (self-stretch), and nodes
// with x/y are absolutely positioned inside their parent's padding. Strokes become inset rings
// because Tesseract draws them without taking space, and opacity tints only a node's own colours,
// not its children, so it becomes an alpha modifier instead of the CSS opacity property.
ReactExport tesseract_to_react(const std::vector<const TesseractNode*>& roots,
                               const std::map<std::string, std::string>& variables);

} // namespace stellar
