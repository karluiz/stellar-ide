#pragma once

#include <string>

namespace stellar {

// The page `stellar-ide serve` answers on "/": a small client for a phone or any browser on the
// tailnet. It speaks the same JSON-RPC as the desktop app; see remote.hpp.
const std::string& web_client_page();

} // namespace stellar
