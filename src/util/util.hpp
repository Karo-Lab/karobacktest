#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <fcntl.h>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/stat.h>
#include <type_traits>
#include <unistd.h>
#include <utility>
#include <vector>

constexpr size_t DEFAULT_CAPACITY = 1024;

/// Single Producer Single Consumer
namespace spsc {
template <typename T, std::size_t Capacity> struct Buffer {
  static_assert(Capacity >= 2, "Size must be at least 2");
  static_assert((Capacity & (Capacity - 1)) == 0, "Size must be a power of 2");

  // All slots are defaulted-constructed, all slot existed when channel were
  // created. Send assigns into an existing slot. Receive either move-constructs
  // or copy-constructs (return std::optional<T>), or asign into T& out
  static_assert(std::is_default_constructible_v<T>);
  static_assert(std::is_destructible_v<T>);

  std::array<T, Capacity> buffer_{};

  alignas(std::hardware_destructive_interference_size)
      std::atomic<std::size_t> head_{0}; // consumer-owned
  alignas(std::hardware_destructive_interference_size)
      std::atomic<std::size_t> tail_{0}; // producer-owned
};

/// Producer of the spsc ring buffer, owned the tail of the ring
template <typename T, std::size_t Capacity> class Sender {
private:
  std::shared_ptr<Buffer<T, Capacity>> buf_;
  std::size_t head_cache_{0};

public:
  explicit Sender(std::shared_ptr<Buffer<T, Capacity>> buf);

  explicit operator bool() const noexcept;

  Sender(const Sender &) = delete;
  Sender &operator=(const Sender &) = delete;
  Sender(Sender &&) noexcept = default;
  Sender &operator=(Sender &&) noexcept = default;

  bool try_send(const T &value)
    requires std::is_copy_assignable_v<T>;
  bool try_send(T &&value)
    requires std::is_move_assignable_v<T>;

  /// Available space for write
  std::size_t write_available() const;
};

/// Consumer of the spsc ring buffer, owned the head of the ring
template <typename T, std::size_t Capacity> class Receiver {
private:
  std::shared_ptr<Buffer<T, Capacity>> buf_;
  std::size_t tail_cache_{0};

public:
  explicit Receiver(std::shared_ptr<Buffer<T, Capacity>> buf);

  explicit operator bool() const noexcept;

  Receiver(const Receiver &) = delete;
  Receiver &operator=(const Receiver &) = delete;
  Receiver(Receiver &&) noexcept = default;
  Receiver &operator=(Receiver &&) noexcept = default;

  std::optional<T> try_recv()
    requires(std::is_move_constructible_v<T> || std::is_copy_constructible_v<T>)
  ;
  bool try_recv(T &out)
    requires std::is_move_assignable_v<T>;
  std::size_t read_available() const;
};

/// Instantinate a ring buffer, return a pair of Sender and Receiver
template <typename T, std::size_t Capacity>
std::pair<Sender<T, Capacity>, Receiver<T, Capacity>> channel();

extern template class Sender<int, 8>;
extern template class Receiver<int, 8>;
extern template std::pair<Sender<int, 8>, Receiver<int, 8>> channel<int, 8>();
extern template class Sender<int, 4>;
extern template class Receiver<int, 4>;
extern template std::pair<Sender<int, 4>, Receiver<int, 4>> channel<int, 4>();

} // namespace spsc

/// try to follow rigtorp mpmc design with a twist for mpsc
namespace mpsc {

template <typename T> struct Slot {
  std::atomic<std::uint64_t> turn{0};
  T data;
};

template <typename T, std::size_t Capacity> struct Queue {
  static_assert(Capacity > 0);
  static_assert(std::is_default_constructible_v<T>);
  static_assert(std::is_destructible_v<T>);

  std::array<Slot<T>, Capacity> data_{};
  alignas(std::hardware_destructive_interference_size)
      std::atomic<std::uint64_t> writer_ticket{0};
  alignas(std::hardware_destructive_interference_size) std::uint64_t
      reader_ticket{0};

  Queue();
};

template <typename T, std::size_t Capacity> class Sender {
private:
  std::shared_ptr<Queue<T, Capacity>> queue_;

public:
  explicit Sender(std::shared_ptr<Queue<T, Capacity>> q);
  explicit operator bool() const noexcept;

  Sender(const Sender &) = default;
  Sender &operator=(const Sender &) = default;

  void blocking_send(T value)
    requires(std::is_move_assignable_v<T> || std::is_copy_assignable_v<T>);

  bool try_send(T value)
    requires(std::is_move_assignable_v<T> || std::is_copy_assignable_v<T>);
};

template <typename T, std::size_t Capacity> class Receiver {
private:
  std::shared_ptr<Queue<T, Capacity>> queue_;

public:
  explicit Receiver(std::shared_ptr<Queue<T, Capacity>> q);
  explicit operator bool() const noexcept;

  Receiver(const Receiver &) = delete;
  Receiver &operator=(const Receiver &) = delete;
  Receiver(Receiver &&) noexcept = default;
  Receiver &operator=(Receiver &&) noexcept = default;

  std::optional<T> try_recv()
    requires(std::is_move_constructible_v<T> || std::is_copy_constructible_v<T>)
  ;

  T blocking_recv()
    requires(std::is_move_constructible_v<T> || std::is_copy_constructible_v<T>)
  ;

  bool try_recv(T &out)
    requires(std::is_move_assignable_v<T> || std::is_copy_assignable_v<T>);
};

template <typename T, std::size_t Capacity>
std::pair<Sender<T, Capacity>, Receiver<T, Capacity>> channel();

} // namespace mpsc

#include <cstdint>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace core {

constexpr std::uint32_t DEFAULT_CAPACITY = 256;

template <typename Tag> struct gen_handle {
  uint32_t index = 0;
  uint32_t generation = 0;

  bool operator==(const gen_handle &other) const {
    return index == other.index && generation == other.generation;
  }
  bool operator!=(const gen_handle &other) const { return !(*this == other); }
};

template <typename T> class generation_vec {
  static_assert(std::is_default_constructible_v<T>,
                "T must be default constructible");
  static_assert(std::is_destructible_v<T>, "T must be destructible");

private:
  struct slot {
    T data;
    uint32_t generation = 0;
    bool active = false;
    uint32_t next_free = 0;
  };

  std::vector<slot> slots;
  uint32_t free_head = UINT32_MAX;
  uint32_t active_count = 0;

public:
  class iterator {
  public:
    using iterator_category = std::forward_iterator_tag;
    using difference_type = std::ptrdiff_t;
    using value_type = T;
    using pointer = T *;
    using reference = T &;

  private:
    std::vector<slot> *vec_slots;
    size_t index;

    void skip_inactive() {
      while (index < vec_slots->size() && !(*vec_slots)[index].active) {
        ++index;
      }
    }

  public:
    iterator(std::vector<slot> *slots, size_t start_index)
        : vec_slots(slots), index(start_index) {
      skip_inactive();
    }

    reference operator*() const { return (*vec_slots)[index].data; }
    pointer operator->() { return &(*vec_slots)[index].data; }

    iterator &operator++() {
      ++index;
      skip_inactive();
      return *this;
    }

    iterator operator++(int) {
      iterator tmp = *this;
      ++(*this);
      return tmp;
    }

    friend bool operator==(const iterator &a, const iterator &b) {
      return a.index == b.index;
    }

    friend bool operator!=(const iterator &a, const iterator &b) {
      return a.index != b.index;
    }
  };

  iterator begin() { return iterator(&slots, 0); }
  iterator end() { return iterator(&slots, slots.size()); }

  gen_handle<T> insert(T value) {
    if (free_head == UINT32_MAX || active_count == slots.size()) {
      auto old_size = slots.size();
      slots.resize(old_size == 0 ? DEFAULT_CAPACITY : old_size * 2);

      for (size_t i = old_size; i < slots.size(); ++i) {
        slots[i].next_free = static_cast<uint32_t>(i + 1);
      }
      slots.back().next_free = UINT32_MAX;
      free_head = static_cast<uint32_t>(old_size);
    }

    auto index = free_head;
    free_head = slots[index].next_free;

    slots[index].data = std::move(value);
    slots[index].active = true;
    ++active_count;

    return gen_handle<T>{.index = index, .generation = slots[index].generation};
  }

  T *get(gen_handle<T> handle) {
    if (handle.index >= slots.size())
      return nullptr;

    slot &s = slots[handle.index];
    if (s.active && s.generation == handle.generation) {
      return &s.data;
    }
    return nullptr;
  }

  const T *get(gen_handle<T> handle) const {
    if (handle.index >= slots.size())
      return nullptr;

    const slot &s = slots[handle.index];
    if (s.active && s.generation == handle.generation) {
      return &s.data;
    }
    return nullptr;
  }

  // return the removed value if remove successfull, else return nullopt
  std::optional<T> remove(gen_handle<T> handle) {
    if (handle.index >= slots.size())
      return std::nullopt;

    slot &s = slots[handle.index];

    if (s.active && s.generation == handle.generation) {
      s.active = false;
      ++s.generation;
      s.next_free = free_head;
      free_head = handle.index;
      --active_count;

      auto removed = std::move(s.data);
      s.data = T{};
      return removed;
    }

    return std::nullopt;
  }

  void clear() {
    for (size_t i = 0; i < slots.size(); ++i) {
      if (slots[i].active) {
        slots[i].active = false;
        ++slots[i].generation;
        slots[i].data = T{};
      }
      slots[i].next_free = static_cast<uint32_t>(i + 1);
    }

    if (!slots.empty()) {
      slots.back().next_free = UINT32_MAX;
      free_head = 0;
    } else {
      free_head = UINT32_MAX;
    }

    active_count = 0;
  }

  uint32_t size() const { return active_count; }
  uint32_t capacity() const { return static_cast<uint32_t>(slots.size()); }
};

template <typename T> class mmap_writer {
  // only primitive type.
  // no std::string,
  // std::vector,...
  static_assert(std::is_trivially_copyable_v<T>,
                "mmap_writer requires trivially copyable T");
  static_assert(std::is_trivially_destructible_v<T>,
                "mmap_writer require trivially destructible T");

private:
  int fd = -1;
  size_t file_size = 0;
  T *mapped_data = nullptr;
  size_t current_index = 0;
  size_t max_elements = 0;

  void cleanup() noexcept {
    if (mapped_data != nullptr && file_size != 0U) {
      msync(mapped_data, file_size, MS_ASYNC); // tell OS to sync to disk
      munmap(mapped_data, file_size);
    }

    mapped_data = nullptr;
    file_size = 0;
    current_index = 0;
    max_elements = 0;

    if (fd != -1) {
      close(fd);
      fd = -1;
    }
  }

public:
  mmap_writer<T>(const char *file_path, size_t num_elements)
      : max_elements(num_elements) {
    file_size = num_elements * sizeof(T);

    fd = open(file_path, O_RDWR | O_CREAT | O_TRUNC, 0666);

    if (fd == -1) {
      throw std::runtime_error("Failed to open file");
    }

    if (ftruncate(fd, static_cast<off_t>(file_size)) == -1) {
      close(fd);
      fd = -1;
      throw std::runtime_error("Failed to allocate disk space");
    }

    if (file_size == 0U) {
      return;
    }

    void *map_ptr =
        mmap(nullptr, file_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map_ptr == MAP_FAILED) {
      close(fd);
      fd = -1;
      throw std::runtime_error("mmap failed");
    }

    mapped_data = static_cast<T *>(map_ptr);
  }

  ~mmap_writer<T>() { cleanup(); }

  mmap_writer(const mmap_writer &) = delete;
  mmap_writer &operator=(const mmap_writer &) = delete;

  mmap_writer(mmap_writer &&other) noexcept
      : fd(other.fd), file_size(other.file_size),
        mapped_data(other.mapped_data), current_index(other.current_index),
        max_elements(other.max_elements) {
    other.fd = -1;
    other.file_size = 0;
    other.mapped_data = nullptr;
    other.current_index = 0;
    other.max_elements = 0;
  }

  mmap_writer &operator=(mmap_writer &&other) noexcept {
    if (this == &other) {
      return *this;
    }

    cleanup();

    fd = other.fd;
    file_size = other.file_size;
    mapped_data = other.mapped_data;
    current_index = other.current_index;
    max_elements = other.max_elements;

    other.fd = -1;
    other.file_size = 0;
    other.mapped_data = nullptr;
    other.current_index = 0;
    other.max_elements = 0;

    return *this;
  }

  bool push_back(const T &element) {
    if (current_index >= max_elements)
      return false;

    mapped_data[current_index] = element;
    ++current_index;
    return true;
  }
};

template <typename T> class mmap_reader {
  static_assert(std::is_trivially_copyable_v<T>,
                "mmap_reader requires trivially copyable T");

private:
  int fd = -1;
  size_t file_size = 0;
  const T *mapped_data = nullptr;
  size_t num_elements = 0;

  void cleanup() noexcept {
    if (mapped_data != nullptr && file_size != 0U) {
      munmap(const_cast<T *>(mapped_data), file_size);
    }

    mapped_data = nullptr;
    file_size = 0;
    num_elements = 0;

    if (fd != -1) {
      close(fd);
      fd = -1;
    }
  }

public:
  mmap_reader<T>(const char *file_path) {
    fd = open(file_path, O_RDONLY);

    if (fd == -1) {
      throw std::runtime_error("Failed to open file for reading");
    }

    struct stat st;
    if (fstat(fd, &st) == -1) {
      close(fd);
      fd = -1;
      throw std::runtime_error("Failed to stat file");
    }

    if (st.st_size < 0) {
      close(fd);
      fd = -1;
      throw std::runtime_error("Negative file size");
    }

    file_size = static_cast<size_t>(st.st_size);
    if (file_size % sizeof(T) != 0U) {
      close(fd);
      fd = -1;
      throw std::runtime_error(
          "Mapped file size is not aligned to element size");
    }

    num_elements = file_size / sizeof(T);

    if (file_size == 0U) {
      return;
    }

    void *mapped_ptr = mmap(nullptr, file_size, PROT_READ, MAP_SHARED, fd, 0);
    if (mapped_ptr == MAP_FAILED) {
      close(fd);
      fd = -1;
      throw std::runtime_error("mmap failed");
    }

    mapped_data = static_cast<const T *>(mapped_ptr);
  }

  ~mmap_reader<T>() { cleanup(); }

  mmap_reader(const mmap_reader &) = delete;
  mmap_reader &operator=(const mmap_reader &) = delete;

  mmap_reader(mmap_reader &&other) noexcept
      : fd(other.fd), file_size(other.file_size),
        mapped_data(other.mapped_data), num_elements(other.num_elements) {
    other.fd = -1;
    other.file_size = 0;
    other.mapped_data = nullptr;
    other.num_elements = 0;
  }

  mmap_reader &operator=(mmap_reader &&other) noexcept {
    if (this == &other) {
      return *this;
    }

    cleanup();

    fd = other.fd;
    file_size = other.file_size;
    mapped_data = other.mapped_data;
    num_elements = other.num_elements;

    other.fd = -1;
    other.file_size = 0;
    other.mapped_data = nullptr;
    other.num_elements = 0;

    return *this;
  }

  std::span<const T> get_elements() const {
    return std::span<const T>(mapped_data, num_elements);
  }
};

template <typename MappedType>
inline constexpr bool mmap_handle_is_move_only_v =
    !std::is_copy_constructible_v<MappedType> &&
    !std::is_copy_assignable_v<MappedType> &&
    std::is_move_constructible_v<MappedType> &&
    std::is_move_assignable_v<MappedType>;

static_assert(mmap_handle_is_move_only_v<mmap_writer<int>>,
              "mmap_writer must remain move-only");
static_assert(mmap_handle_is_move_only_v<mmap_reader<int>>,
              "mmap_reader must remain move-only");

} // namespace core
