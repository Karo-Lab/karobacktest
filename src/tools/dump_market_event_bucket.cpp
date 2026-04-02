#include "data/loader.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

constexpr int DEFAULT_EXIT_FAILURE = 1;

constexpr int DEFAULT_MARKET_EVENTS_CAPACITY = 50000;

struct alignas(64) MarketEventBucket {
  std::atomic<std::uint64_t> events_written;
  uint64_t start_time_ms;
  uint64_t end_time_ms;
  char reserved[40];
  KaroBTCoreData::MarketEvent events[DEFAULT_MARKET_EVENTS_CAPACITY];
};

struct MappedBucket {
  MarketEventBucket *bucket = nullptr;
  int fd = -1;

  ~MappedBucket() {
    if (bucket != nullptr) {
      munmap(bucket, sizeof(MarketEventBucket));
    }
    if (fd != -1) {
      close(fd);
    }
  }
};

void print_usage() {
  std::cerr << "Usage: dump_market_event_bucket [--json] <bucket-file>\n";
}

MappedBucket map_bucket_file(const std::filesystem::path &path) {
  const auto file_size = std::filesystem::file_size(path);
  if (file_size < sizeof(MarketEventBucket)) {
    throw std::runtime_error("File is smaller than a market event bucket: " +
                             path.string());
  }

  const int fd = open(path.c_str(), O_RDONLY);
  if (fd == -1) {
    throw std::runtime_error("Failed to open bucket file: " + path.string());
  }

  void *map_ptr =
      mmap(nullptr, sizeof(MarketEventBucket), PROT_READ, MAP_SHARED, fd, 0);
  if (map_ptr == MAP_FAILED) {
    close(fd);
    throw std::runtime_error("Failed to mmap bucket file: " + path.string());
  }

  return {.bucket = static_cast<MarketEventBucket *>(map_ptr), .fd = fd};
}

int main(int argc, char **argv) {
  bool json_output = false;
  std::filesystem::path bucket_path;

  if (argc == 2) {
    bucket_path = argv[1];
  } else if (argc == 3 && std::string_view(argv[1]) == "--json") {
    json_output = true;
    bucket_path = argv[2];
  } else {
    print_usage();
    return DEFAULT_EXIT_FAILURE;
  }

  try {
    const auto mapped_bucket = map_bucket_file(bucket_path);
    const auto *bucket = mapped_bucket.bucket;
    const uint64_t events_written = std::min<uint64_t>(
        bucket->events_written.load(std::memory_order_acquire),
        DEFAULT_MARKET_EVENTS_CAPACITY);
    const auto output_path = build_market_event_bucket_view_path(
        bucket_path, json_output, std::filesystem::current_path());

    std::filesystem::create_directories(output_path.parent_path());
    std::ofstream output_file(output_path);
    if (!output_file.is_open()) {
      throw std::runtime_error("Failed to open output file: " +
                               output_path.string());
    }

    if (json_output) {
      nlohmann::json output{
          {"start_time_ms", bucket->start_time_ms},
          {"end_time_ms", bucket->end_time_ms},
          {"events_written", events_written},
          {"events", nlohmann::json::array()},
      };

      for (uint64_t i = 0; i < events_written; ++i) {
        output["events"].push_back(market_event_to_json(bucket->events[i]));
      }
      output_file << output.dump(2) << '\n';
    } else {
      output_file << render_market_event_bucket_text(
          bucket->start_time_ms, bucket->end_time_ms,
          std::span<const KaroBTCoreData::MarketEvent>(bucket->events,
                                                       events_written));
    }

    std::cout << "wrote " << output_path << '\n';

    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return DEFAULT_EXIT_FAILURE;
  }
}
