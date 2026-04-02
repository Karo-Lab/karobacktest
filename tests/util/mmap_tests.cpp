#include "util/util.hpp"

#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

struct TempFileGuard {
  std::filesystem::path path;

  ~TempFileGuard() {
    if (!path.empty()) {
      std::error_code error;
      std::filesystem::remove(path, error);
    }
  }
};

void test_mmap_writer_and_reader_round_trip() {
  const auto unique_name = std::string("mmap-test-") +
                           std::to_string(std::chrono::steady_clock::now()
                                              .time_since_epoch()
                                              .count()) +
                           ".bin";
  TempFileGuard temp_file{
      .path = std::filesystem::temp_directory_path() / unique_name,
  };

  {
    core::mmap_writer<int> writer(temp_file.path.c_str(), 3);
    assert(writer.push_back(11));
    assert(writer.push_back(22));
    assert(writer.push_back(33));
    assert(!writer.push_back(44));
  }

  core::mmap_reader<int> reader(temp_file.path.c_str());
  const std::span<const int> elements = reader.get_elements();

  assert(elements.size() == 3);
  assert(elements[0] == 11);
  assert(elements[1] == 22);
  assert(elements[2] == 33);

  std::cout << "test_mmap_writer_and_reader_round_trip pass" << '\n';
}

} // namespace

int main() {
  test_mmap_writer_and_reader_round_trip();
  return 0;
}
