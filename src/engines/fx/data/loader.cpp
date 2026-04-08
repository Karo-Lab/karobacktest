#include "engines/fx/data/loader.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fx {
namespace {

constexpr std::array<std::string_view, 6> EXPECTED_HEADERS{
    "datetime", "open", "high", "low", "close", "volume"};

std::string trim_copy(std::string_view input) {
  const auto first = input.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) {
    return {};
  }

  const auto last = input.find_last_not_of(" \t\r\n");
  return std::string(input.substr(first, last - first + 1));
}

std::vector<std::string> split_csv_line(std::string_view line) {
  std::vector<std::string> fields;
  std::size_t start = 0U;
  while (start <= line.size()) {
    const auto comma = line.find(',', start);
    const auto end = comma == std::string_view::npos ? line.size() : comma;
    fields.push_back(trim_copy(line.substr(start, end - start)));
    if (comma == std::string_view::npos) {
      break;
    }
    start = comma + 1U;
  }

  return fields;
}

double parse_double(std::string_view value, std::string_view column) {
  std::string copied(value);
  char *end = nullptr;
  const double parsed = std::strtod(copied.c_str(), &end);
  if (end == copied.c_str() || *end != '\0' || !std::isfinite(parsed)) {
    throw std::runtime_error("invalid numeric value in column '" +
                             std::string(column) + "': " +
                             std::string(value));
  }

  return parsed;
}

int parse_int(std::string_view value, std::string_view column) {
  int parsed = 0;
  const auto *begin = value.data();
  const auto *end = value.data() + value.size();
  const auto result = std::from_chars(begin, end, parsed);
  if (result.ec != std::errc{} || result.ptr != end) {
    throw std::runtime_error("invalid numeric value in column '" +
                             std::string(column) + "': " +
                             std::string(value));
  }

  return parsed;
}

std::uint64_t parse_datetime(std::string_view value) {
  const bool has_z_suffix = value.size() == 20U && value.back() == 'Z';
  const std::string_view core = has_z_suffix ? value.substr(0, 19) : value;

  if (core.size() != 19U) {
    throw std::runtime_error("invalid datetime value: " + std::string(value));
  }

  const int year_value = parse_int(core.substr(0, 4), "datetime");
  const int month_value = parse_int(core.substr(5, 2), "datetime");
  const int day_value = parse_int(core.substr(8, 2), "datetime");
  const int hour_value = parse_int(core.substr(11, 2), "datetime");
  const int minute_value = parse_int(core.substr(14, 2), "datetime");
  const int second_value = parse_int(core.substr(17, 2), "datetime");

  if (hour_value < 0 || hour_value > 23 || minute_value < 0 ||
      minute_value > 59 || second_value < 0 || second_value > 59) {
    throw std::runtime_error("invalid datetime clock values: " +
                             std::string(value));
  }

  if (core[4] != '-' || core[7] != '-' ||
      (core[10] != 'T' && core[10] != ' ') || core[13] != ':' ||
      core[16] != ':') {
    throw std::runtime_error("invalid datetime format: " + std::string(value));
  }

  using namespace std::chrono;
  const year_month_day ymd{
      std::chrono::year{year_value} / std::chrono::month{static_cast<unsigned>(
                                            month_value)} /
      std::chrono::day{static_cast<unsigned>(day_value)}};
  if (!ymd.ok()) {
    throw std::runtime_error("invalid datetime calendar values: " +
                             std::string(value));
  }

  const sys_seconds ts = sys_days{ymd} + hours{hour_value} +
                         minutes{minute_value} + seconds{second_value};
  return static_cast<std::uint64_t>(ts.time_since_epoch().count());
}

bool is_expected_header(const std::vector<std::string> &headers) {
  if (headers.size() != EXPECTED_HEADERS.size()) {
    return false;
  }

  for (std::size_t i = 0; i < EXPECTED_HEADERS.size(); ++i) {
    if (headers[i] != EXPECTED_HEADERS[i]) {
      return false;
    }
  }

  return true;
}

} // namespace

std::vector<FxBar> load_fx_bars(const std::filesystem::path &path) {
  std::ifstream in(path);
  if (!in.is_open()) {
    throw std::runtime_error("missing FX CSV file: " + path.string());
  }

  std::string line;
  if (!std::getline(in, line)) {
    throw std::runtime_error("FX CSV file is empty: " + path.string());
  }

  const auto headers = split_csv_line(line);
  if (!is_expected_header(headers)) {
    throw std::runtime_error(
        "FX CSV header must be exactly datetime,open,high,low,close,volume");
  }

  std::vector<FxBar> bars;
  while (std::getline(in, line)) {
    if (trim_copy(line).empty()) {
      continue;
    }

    const auto fields = split_csv_line(line);
    if (fields.size() != EXPECTED_HEADERS.size()) {
      throw std::runtime_error("FX CSV row has unexpected column count");
    }

    FxBar bar;
    bar.datetime = parse_datetime(fields[0]);
    bar.open = parse_double(fields[1], "open");
    bar.high = parse_double(fields[2], "high");
    bar.low = parse_double(fields[3], "low");
    bar.close = parse_double(fields[4], "close");
    bar.volume = parse_double(fields[5], "volume");
    bars.push_back(bar);
  }

  std::sort(bars.begin(), bars.end(),
            [](const FxBar &lhs, const FxBar &rhs) {
              return lhs.datetime < rhs.datetime;
            });
  return bars;
}

} // namespace fx
