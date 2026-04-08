#pragma once

#include "engines/fx/types/types.hpp"

#include <filesystem>
#include <vector>

namespace fx {

std::vector<FxBar> load_fx_bars(const std::filesystem::path &path);

} // namespace fx
