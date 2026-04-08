#pragma once

#include <cstdint>

constexpr float INITIAL_CAPITAL = 10000.0F;

constexpr std::int8_t BID = 1;
constexpr std::int8_t ASK = -1;

constexpr std::int8_t UP_TOKEN = 0;
constexpr std::int8_t DOWN_TOKEN = 1;

constexpr std::int8_t FILL_TAKER = 0;
constexpr std::int8_t FILL_MAKER = 1;
