#include "engines/fx/data/loader.hpp"

#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

namespace {

struct TempDir {
  std::filesystem::path path;

  explicit TempDir(std::string_view prefix) {
    static std::uint64_t counter = 0U;
    path = std::filesystem::temp_directory_path() / std::filesystem::path(
                                                        std::string(prefix) +
                                                        "-" +
                                                        std::to_string(counter++));
    std::filesystem::create_directories(path);
  }

  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

void write_text_file(const std::filesystem::path &path,
                     std::string_view content) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  assert(out.is_open());
  out << content;
  assert(out.good());
}

bool message_contains(const std::exception &ex, std::string_view needle) {
  return std::string_view(ex.what()).find(needle) != std::string_view::npos;
}

void test_loads_and_sorts_bars() {
  TempDir dir("fx-loader-sort");
  const auto csv_path = dir.path / "EURUSD_M1.csv";
  write_text_file(csv_path,
                  "datetime,open,high,low,close,volume\n"
                  "2026-04-08T00:01:00Z,1.2005,1.2010,1.1995,1.2001,1200\n"
                  "2026-04-08T00:00:00Z,1.2000,1.2008,1.1992,1.2005,1000\n");

  const auto bars = fx::load_fx_bars(csv_path);

  assert(bars.size() == 2U);
  assert(bars[0].datetime == 1'775'606'400U);
  assert(bars[1].datetime == 1'775'606'460U);
  assert(bars[0].open == 1.2000);
  assert(bars[1].close == 1.2001);
}

void test_rejects_invalid_header() {
  TempDir dir("fx-loader-header");
  const auto csv_path = dir.path / "EURUSD_M1.csv";
  write_text_file(csv_path,
                  "datetime,open,high,low,close,spread\n"
                  "2026-04-08T00:00:00Z,1.2000,1.2008,1.1992,1.2005,1000\n");

  bool rejected = false;
  try {
    (void)fx::load_fx_bars(csv_path);
  } catch (const std::runtime_error &ex) {
    rejected = message_contains(ex, "datetime,open,high,low,close,volume");
  }

  assert(rejected);
}

void test_rejects_invalid_numeric_value() {
  TempDir dir("fx-loader-numeric");
  const auto csv_path = dir.path / "EURUSD_M1.csv";
  write_text_file(csv_path,
                  "datetime,open,high,low,close,volume\n"
                  "2026-04-08T00:00:00Z,1.2000,not-a-number,1.1992,1.2005,1000\n");

  bool rejected = false;
  try {
    (void)fx::load_fx_bars(csv_path);
  } catch (const std::runtime_error &ex) {
    rejected = message_contains(ex, "numeric");
  }

  assert(rejected);
}

void test_rejects_non_finite_numeric_value() {
  TempDir dir("fx-loader-nan");
  const auto csv_path = dir.path / "EURUSD_M1.csv";
  write_text_file(csv_path,
                  "datetime,open,high,low,close,volume\n"
                  "2026-04-08T00:00:00Z,nan,1.2008,1.1992,1.2005,1000\n");

  bool rejected = false;
  try {
    (void)fx::load_fx_bars(csv_path);
  } catch (const std::runtime_error &ex) {
    rejected = message_contains(ex, "numeric");
  }

  assert(rejected);
}

void test_rejects_invalid_datetime_time_fields() {
  TempDir dir("fx-loader-datetime");
  const auto csv_path = dir.path / "EURUSD_M1.csv";
  write_text_file(csv_path,
                  "datetime,open,high,low,close,volume\n"
                  "2026-04-08T99:99:99Z,1.2000,1.2008,1.1992,1.2005,1000\n");

  bool rejected = false;
  try {
    (void)fx::load_fx_bars(csv_path);
  } catch (const std::runtime_error &ex) {
    rejected = message_contains(ex, "datetime");
  }

  assert(rejected);
}

void test_rejects_missing_file() {
  TempDir dir("fx-loader-missing");
  const auto csv_path = dir.path / "EURUSD_M1.csv";

  bool rejected = false;
  try {
    (void)fx::load_fx_bars(csv_path);
  } catch (const std::runtime_error &ex) {
    rejected = message_contains(ex, "missing") ||
               message_contains(ex, "not found");
  }

  assert(rejected);
}

} // namespace

int main() {
  test_loads_and_sorts_bars();
  test_rejects_invalid_header();
  test_rejects_invalid_numeric_value();
  test_rejects_non_finite_numeric_value();
  test_rejects_invalid_datetime_time_fields();
  test_rejects_missing_file();
  return 0;
}
