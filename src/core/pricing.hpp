#pragma once

#include "claude.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace stellar {

// List prices in US dollars per million tokens.
struct ModelPrice {
    std::string model;   // the name the price is listed under, shown in the estimate's tooltip
    double input = 0.0;
    double output = 0.0;
    double cache_read = 0.0;
};

// Prices for estimating a run's cost when its harness reports tokens but no cost (Kimi Code).
// Built-in list prices can be replaced or extended in prices.json:
//   {"kimi-code/k3": {"input": 3, "output": 15, "cache_read": 0.3}, ...}
class PriceTable {
public:
    PriceTable();
    void load(const std::filesystem::path& path);
    std::optional<ModelPrice> find(Harness harness, const std::string& model) const;
    static std::filesystem::path default_path();

private:
    std::map<std::string, ModelPrice> prices_;
};

// input_tokens includes the cached ones, as harnesses report it.
double estimate_cost(const ModelPrice& price, std::uint64_t input_tokens, std::uint64_t output_tokens,
                     std::uint64_t cache_tokens);

} // namespace stellar
