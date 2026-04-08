#include "fx/feed/feed.hpp"

#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {

struct TempDir {
  std::filesystem::path path;

  explicit TempDir(std::string_view prefix) {
    static std::uint64_t counter = 0U;
    path = std::filesystem::temp_directory_path() /
           std::filesystem::path(std::string(prefix) + "-" +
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
  std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  assert(out.is_open());
  out << content;
  assert(out.good());
}

bool message_contains(const std::exception &ex, std::string_view needle) {
  return std::string_view(ex.what()).find(needle) != std::string_view::npos;
}

void test_resolve_fx_csv_path_uses_forex_symbol_and_timeframe() {
  const fx::FxFeedRequest request{
      .symbol = "EURUSD",
      .timeframe = "M1",
  };

  const auto path =
      fx::resolve_fx_csv_path(std::filesystem::path("/tmp/cache"), request);

  assert(path == std::filesystem::path("/tmp/cache/forex/EURUSD/M1.csv"));
}

void test_feed_opens_local_predownloaded_file() {
  TempDir dir("fx-feed-open");
  write_text_file(dir.path / "forex/EURUSD/M1.csv",
                  "datetime,open,high,low,close,volume\n"
                  "2026-04-08T00:00:00Z,1.2000,1.2008,1.1992,1.2005,1000\n"
                  "2026-04-08T00:01:00Z,1.2005,1.2010,1.1995,1.2001,1200\n");

  fx::FxFeed feed(dir.path);
  const auto session = feed.open(fx::FxFeedRequest{
      .symbol = "EURUSD",
      .timeframe = "M1",
  });

  const auto bars = session.bars();
  assert(bars.size() == 2U);
  assert(bars.front().datetime == 1'775'606'400U);
  assert(bars.back().datetime == 1'775'606'460U);
}

void test_feed_filters_bars_by_optional_start_and_end() {
  TempDir dir("fx-feed-filter");
  write_text_file(dir.path / "forex/EURUSD/M1.csv",
                  "datetime,open,high,low,close,volume\n"
                  "2026-04-08T00:00:00Z,1.2000,1.2008,1.1992,1.2005,1000\n"
                  "2026-04-08T00:01:00Z,1.2005,1.2010,1.1995,1.2001,1200\n"
                  "2026-04-08T00:02:00Z,1.2001,1.2009,1.1998,1.2002,900\n");

  fx::FxFeed feed(dir.path);
  const auto session = feed.open(fx::FxFeedRequest{
      .symbol = "EURUSD",
      .timeframe = "M1",
      .start_datetime = 1'775'606'460U,
      .end_datetime = 1'775'606'460U,
  });

  const auto bars = session.bars();
  assert(bars.size() == 1U);
  assert(bars.front().datetime == 1'775'606'460U);
  assert(bars.front().close == 1.2001);
}

void test_feed_rejects_missing_file_with_clear_message() {
  TempDir dir("fx-feed-missing");
  fx::FxFeed feed(dir.path);

  bool rejected = false;
  try {
    (void)feed.open(fx::FxFeedRequest{
        .symbol = "EURUSD",
        .timeframe = "M1",
    });
  } catch (const std::runtime_error &ex) {
    rejected = message_contains(ex, "missing") &&
               message_contains(ex, "EURUSD") &&
               message_contains(ex, "M1");
  }

  assert(rejected);
}

} // namespace

int main() {
  test_resolve_fx_csv_path_uses_forex_symbol_and_timeframe();
  test_feed_opens_local_predownloaded_file();
  test_feed_filters_bars_by_optional_start_and_end();
  test_feed_rejects_missing_file_with_clear_message();
  return 0;
}
