#include "engines/fx/feed/feed.hpp"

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
           (std::string(prefix) + "-" + std::to_string(counter++));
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

void copy_fixture_to_cache_root(const std::filesystem::path &cache_root) {
  const auto fixture = std::filesystem::path(__FILE__).parent_path() /
                       "fixtures" / "EURUSD_M1.csv";
  const auto dest = cache_root / "forex" / "EURUSD" / "M1.csv";
  std::filesystem::create_directories(dest.parent_path());
  std::filesystem::copy_file(fixture, dest,
                             std::filesystem::copy_options::overwrite_existing);
}

void test_resolve_fx_csv_path_uses_forex_symbol_and_timeframe() {
  const auto resolved =
      fx::resolve_fx_csv_path("/tmp/cache-root", "EURUSD", "M1");

  assert(resolved == std::filesystem::path(
                         "/tmp/cache-root/forex/EURUSD/M1.csv"));
}

void test_fx_feed_opens_local_predownloaded_csv() {
  TempDir dir("fx-feed-open");
  const auto csv_path = dir.path / "forex" / "EURUSD" / "M1.csv";
  write_text_file(csv_path,
                  "datetime,open,high,low,close,volume\n"
                  "2026-04-08T00:00:00Z,1.2000,1.2008,1.1992,1.2005,1000\n"
                  "2026-04-08T00:01:00Z,1.2005,1.2010,1.1995,1.2001,1200\n");

  const fx::FxFeed feed(dir.path);
  const auto session = feed.open(fx::FxFeedRequest{
      .symbol = "EURUSD",
      .timeframe = "M1",
  });

  assert(session.bars().size() == 2U);
  assert(session.bars()[0].datetime == 1'775'606'400U);
  assert(session.bars()[1].datetime == 1'775'606'460U);
}

void test_fx_feed_filters_bars_by_optional_time_range() {
  TempDir dir("fx-feed-range");
  const auto csv_path = dir.path / "forex" / "EURUSD" / "M1.csv";
  write_text_file(csv_path,
                  "datetime,open,high,low,close,volume\n"
                  "2026-04-08T00:00:00Z,1.2000,1.2008,1.1992,1.2005,1000\n"
                  "2026-04-08T00:01:00Z,1.2005,1.2010,1.1995,1.2001,1200\n"
                  "2026-04-08T00:02:00Z,1.2001,1.2011,1.1998,1.2009,1400\n");

  const fx::FxFeed feed(dir.path);
  const auto session = feed.open(fx::FxFeedRequest{
      .symbol = "EURUSD",
      .timeframe = "M1",
      .start_time = 1'775'606'460U,
      .end_time = 1'775'606'520U,
  });

  assert(session.bars().size() == 2U);
  assert(session.bars()[0].datetime == 1'775'606'460U);
  assert(session.bars()[1].datetime == 1'775'606'520U);
}

void test_fx_feed_rejects_missing_local_file() {
  TempDir dir("fx-feed-missing");
  const fx::FxFeed feed(dir.path);

  bool rejected = false;
  try {
    (void)feed.open(fx::FxFeedRequest{
        .symbol = "EURUSD",
        .timeframe = "M1",
    });
  } catch (const std::runtime_error &ex) {
    rejected = message_contains(ex, "missing") ||
               message_contains(ex, "not found");
  }

  assert(rejected);
}

void test_fx_feed_rejects_path_traversal_inputs() {
  TempDir dir("fx-feed-traversal");
  const fx::FxFeed feed(dir.path);

  bool rejected_symbol = false;
  try {
    (void)feed.open(fx::FxFeedRequest{
        .symbol = "EUR/USD",
        .timeframe = "M1",
    });
  } catch (const std::invalid_argument &ex) {
    rejected_symbol = message_contains(ex, "invalid") ||
                      message_contains(ex, "path");
  }

  bool rejected_timeframe = false;
  try {
    (void)feed.open(fx::FxFeedRequest{
        .symbol = "EURUSD",
        .timeframe = "..",
    });
  } catch (const std::invalid_argument &ex) {
    rejected_timeframe = message_contains(ex, "invalid") ||
                         message_contains(ex, "path");
  }

  assert(rejected_symbol);
  assert(rejected_timeframe);
}

void test_fx_feed_opens_fixture_from_local_cache_layout() {
  TempDir dir("fx-feed-fixture");
  copy_fixture_to_cache_root(dir.path);

  const fx::FxFeed feed(dir.path);
  const auto session = feed.open(fx::FxFeedRequest{
      .symbol = "EURUSD",
      .timeframe = "M1",
  });

  assert(session.bars().size() == 3U);
  assert(session.bars().front().open == 1.10);
  assert(session.bars().back().close == 1.24);
}

} // namespace

int main() {
  test_resolve_fx_csv_path_uses_forex_symbol_and_timeframe();
  test_fx_feed_opens_local_predownloaded_csv();
  test_fx_feed_filters_bars_by_optional_time_range();
  test_fx_feed_rejects_missing_local_file();
  test_fx_feed_rejects_path_traversal_inputs();
  test_fx_feed_opens_fixture_from_local_cache_layout();
  return 0;
}
