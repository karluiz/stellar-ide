#include "pricing.hpp"

#include "workspace.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>

namespace stellar {

PriceTable::PriceTable() {
    // Anthropic API list prices (Claude Code's aliases name the current generation), and
    // Moonshot's published Kimi K3 rates. Kimi Code's own models are billed by subscription;
    // they are estimated at the K3 API rate as a reference, and say so.
    const auto add = [&](const std::string& key, const std::string& name, double input, double output, double cache) {
        prices_[key] = ModelPrice{name, input, output, cache};
    };
    add("claude:opus", "Claude Opus 5.5", 4.0, 20.0, 0.20);
    add("claude:sonnet", "Claude Sonnet 5.5", 2.0, 10.0, 0.10);
    add("claude:haiku", "Claude Haiku 5.5", 0.10, 0.50, 0.01);
    add("claude:", "Claude Opus 5.5", 4.0, 20.0, 0.20);
    add("kimi:kimi-code/k3", "Kimi K3", 3.0, 15.0, 0.30);
    add("kimi:kimi-code/k3-256k", "Kimi K3", 3.0, 15.0, 0.30);
    add("kimi:kimi-code/k3.1-pro", "Kimi K3.1 Pro", 2.0, 10.0, 0.20);
    add("kimi:kimi-code/k3.1-pro-highspeed", "Kimi K3.1 Pro", 2.0, 10.0, 0.20);
    add("kimi:kimi-code/kimi-for-coding", "Kimi K3 API rate", 3.0, 15.0, 0.30);
    add("kimi:kimi-code/kimi-for-coding-highspeed", "Kimi K3 API rate", 3.0, 15.0, 0.30);
    add("kimi:", "Kimi K3 API rate", 3.0, 15.0, 0.30);
}

std::filesystem::path PriceTable::default_path() {
    if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config) {
        return std::filesystem::path(config) / "stellar-ide" / "prices.json";
    }
    const char* home = std::getenv("HOME");
    return std::filesystem::path(home ? home : ".") / ".config" / "stellar-ide" / "prices.json";
}

// An entry's key is a model name as chosen in Stellar ("opus", "kimi-code/k3"); it applies to
// both harnesses unless prefixed with "claude:" or "kimi:".
void PriceTable::load(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) return;
    const auto data = nlohmann::json::parse(read_file(path), nullptr, false);
    if (!data.is_object()) return;
    for (const auto& [key, value] : data.items()) {
        if (!value.is_object()) continue;
        ModelPrice price;
        price.model = value.value("name", key);
        price.input = value.value("input", 0.0);
        price.output = value.value("output", 0.0);
        price.cache_read = value.value("cache_read", price.input);
        if (price.input < 0 || price.output < 0 || price.cache_read < 0) continue;
        if (key.rfind("claude:", 0) == 0 || key.rfind("kimi:", 0) == 0 || key.rfind("codex:", 0) == 0) prices_[key] = price;
        else {
            prices_["claude:" + key] = price;
            prices_["kimi:" + key] = price;
            prices_["codex:" + key] = price;
        }
    }
}

std::optional<ModelPrice> PriceTable::find(Harness harness, const std::string& model) const {
    // Copilot bills premium requests, not tokens, and Grok, Cursor and Antigravity bill their own plans: there is
    // no list price to estimate from.
    if (harness_plain(harness)) return std::nullopt;
    const auto prefix = std::string(harness_key(harness)) + ":";
    if (const auto found = prices_.find(prefix + model); found != prices_.end()) return found->second;
    // A full Claude model id ("claude-opus-5-5") is priced by its family.
    if (harness == Harness::ClaudeCode) {
        for (const char* family : {"opus", "sonnet", "haiku"}) {
            if (model.find(family) != std::string::npos) return prices_.at(prefix + family);
        }
    }
    return std::nullopt;
}

double estimate_cost(const ModelPrice& price, std::uint64_t input_tokens, std::uint64_t output_tokens,
                     std::uint64_t cache_tokens) {
    const auto cached = std::min(cache_tokens, input_tokens);
    return (static_cast<double>(input_tokens - cached) * price.input + static_cast<double>(cached) * price.cache_read +
            static_cast<double>(output_tokens) * price.output) / 1e6;
}

} // namespace stellar
