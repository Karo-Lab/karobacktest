#pragma once

#include <string_view>

namespace app {

enum class RuntimeMode { PolymarketHft, FxCandles };

RuntimeMode parse_runtime_mode(std::string_view value);
RuntimeMode read_runtime_mode_from_env();
std::string_view runtime_mode_name(RuntimeMode mode);

int run_from_env();

} // namespace app
