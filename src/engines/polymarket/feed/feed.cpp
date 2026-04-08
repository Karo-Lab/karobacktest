#include "engines/polymarket/feed/feed.hpp"

#include "engines/polymarket/data/loader.hpp"
#include "util/util.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <format>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace feed {

namespace {

template <typename T>
std::span<const T> as_span(std::span<const std::byte> bytes,
                           std::size_t offset_bytes, std::size_t count) {
  const std::size_t size_bytes = count * sizeof(T);
  if (offset_bytes > bytes.size() || bytes.size() - offset_bytes < size_bytes) {
    throw std::runtime_error("artifact payload exceeds mapped file size");
  }

  const auto *data =
      reinterpret_cast<const T *>(bytes.data() + offset_bytes);
  return std::span<const T>(data, count);
}

template <typename Header>
const Header &read_header(std::span<const std::byte> bytes) {
  if (bytes.size() < sizeof(Header)) {
    throw std::runtime_error("artifact file is smaller than its header");
  }

  return *reinterpret_cast<const Header *>(bytes.data());
}

void write_bytes(const std::filesystem::path &path, const void *data,
                 std::size_t size_bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    throw std::runtime_error("failed to open artifact for writing");
  }

  out.write(static_cast<const char *>(data),
            static_cast<std::streamsize>(size_bytes));
  if (!out.good()) {
    throw std::runtime_error("failed to write artifact payload");
  }
}

std::unordered_map<std::string, PolyBacktestApiSchemas::SnapshotsResponse>
group_snapshot_pages_by_condition_id(
    const std::vector<PolyBacktestApiSchemas::SnapshotsResponse>
        &snapshot_pages) {
  std::unordered_map<std::string, PolyBacktestApiSchemas::SnapshotsResponse>
      grouped_snapshot_pages;

  for (const auto &page : snapshot_pages) {
    auto [it, inserted] =
        grouped_snapshot_pages.try_emplace(page.market.condition_id);
    auto &grouped_page = it->second;

    if (inserted) {
      grouped_page.market = page.market;
      grouped_page.total = 0U;
      grouped_page.limit = page.limit;
      grouped_page.offset = 0U;
    }

    grouped_page.snapshots.insert(grouped_page.snapshots.end(),
                                  page.snapshots.begin(), page.snapshots.end());
    grouped_page.total += static_cast<std::uint32_t>(page.snapshots.size());
  }

  return grouped_snapshot_pages;
}

void sort_snapshots_by_time(PolyBacktestApiSchemas::SnapshotsResponse &page) {
  std::sort(
      page.snapshots.begin(), page.snapshots.end(),
      [](const auto &lhs, const auto &rhs) { return lhs.time < rhs.time; });
}

void append_depth_snapshot_levels(
    FeedArtifacts &artifacts,
    const std::vector<PolyBacktestApiSchemas::Level> &levels,
    std::uint64_t exch_ts, std::int8_t token_id, std::int8_t side) {
  if (levels.empty()) {
    return;
  }

  const std::uint64_t levels_offset = artifacts.levels.size();
  for (const auto &level : levels) {
    artifacts.levels.push_back(
        WiredLevel{.price = level.price, .size = level.size});
  }

  artifacts.snapshot_refs.push_back(DepthSnapshotRef{
      .exch_ts = exch_ts,
      .token_id = token_id,
      .side = side,
      .reserved = 0U,
      .levels_offset = levels_offset,
      .levels_count = static_cast<std::uint32_t>(levels.size()),
      .flags = 0U,
  });
}

void append_snapshot_depth_artifacts(
    FeedArtifacts &artifacts,
    const PolyBacktestApiSchemas::SnapshotsResponse &snapshot_page) {
  for (const auto &snapshot : snapshot_page.snapshots) {
    const auto exch_ts = to_epoch_milliseconds(to_timepoint(snapshot.time));
    append_depth_snapshot_levels(artifacts, snapshot.orderbook_up.bids, exch_ts,
                                 UP_TOKEN, BID);
    append_depth_snapshot_levels(artifacts, snapshot.orderbook_up.asks, exch_ts,
                                 UP_TOKEN, ASK);
    append_depth_snapshot_levels(artifacts, snapshot.orderbook_down.bids,
                                 exch_ts, DOWN_TOKEN, BID);
    append_depth_snapshot_levels(artifacts, snapshot.orderbook_down.asks,
                                 exch_ts, DOWN_TOKEN, ASK);
  }
}

void replace_file_atomically(const std::filesystem::path &from,
                             const std::filesystem::path &to) {
  std::error_code error;
  std::filesystem::remove(to, error);
  if (std::rename(from.c_str(), to.c_str()) != 0) {
    throw std::runtime_error("failed to rename temporary artifact");
  }
}

} // namespace

struct MappedEventArtifact::Impl {
  core::mmap_reader<std::byte> reader;
  const EventFileHeader *header = nullptr;
  std::span<const KaroBTCoreData::MarketEvent> events;

  explicit Impl(const std::filesystem::path &path) : reader(path.c_str()) {
    const std::span<const std::byte> bytes = reader.get_elements();
    header = &read_header<EventFileHeader>(bytes);

    if (header->version != EVENT_ARTIFACT_VERSION) {
      throw std::runtime_error("unsupported event artifact version");
    }

    const std::size_t payload_offset = sizeof(EventFileHeader);
    const std::size_t expected_size =
        payload_offset +
        header->event_count * sizeof(KaroBTCoreData::MarketEvent);
    if (bytes.size() != expected_size) {
      throw std::runtime_error("event artifact size does not match header");
    }

    events = as_span<KaroBTCoreData::MarketEvent>(bytes, payload_offset,
                                                  header->event_count);
  }
};

struct MappedDepthArtifact::Impl {
  core::mmap_reader<std::byte> reader;
  const DepthFileHeader *header = nullptr;
  std::span<const DepthSnapshotRef> snapshot_refs;
  std::span<const WiredLevel> levels;

  explicit Impl(const std::filesystem::path &path) : reader(path.c_str()) {
    const std::span<const std::byte> bytes = reader.get_elements();
    header = &read_header<DepthFileHeader>(bytes);

    if (header->version != DEPTH_ARTIFACT_VERSION) {
      throw std::runtime_error("unsupported depth artifact version");
    }

    const std::size_t snapshot_refs_offset = sizeof(DepthFileHeader);
    const std::size_t levels_offset =
        snapshot_refs_offset +
        header->snapshot_ref_count * sizeof(DepthSnapshotRef);
    const std::size_t expected_size =
        levels_offset + header->level_count * sizeof(WiredLevel);
    if (bytes.size() != expected_size) {
      throw std::runtime_error("depth artifact size does not match header");
    }

    snapshot_refs = as_span<DepthSnapshotRef>(bytes, snapshot_refs_offset,
                                              header->snapshot_ref_count);
    levels = as_span<WiredLevel>(bytes, levels_offset, header->level_count);
  }
};

MappedEventArtifact::MappedEventArtifact() = default;

MappedEventArtifact::MappedEventArtifact(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

MappedEventArtifact::~MappedEventArtifact() = default;

MappedEventArtifact::MappedEventArtifact(MappedEventArtifact &&) noexcept =
    default;

MappedEventArtifact &
MappedEventArtifact::operator=(MappedEventArtifact &&) noexcept = default;

const EventFileHeader &MappedEventArtifact::header() const {
  if (impl_ == nullptr) {
    throw std::runtime_error("event artifact is not open");
  }

  return *impl_->header;
}

std::span<const KaroBTCoreData::MarketEvent> MappedEventArtifact::events()
    const {
  if (impl_ == nullptr) {
    throw std::runtime_error("event artifact is not open");
  }

  return impl_->events;
}

MappedDepthArtifact::MappedDepthArtifact() = default;

MappedDepthArtifact::MappedDepthArtifact(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

MappedDepthArtifact::~MappedDepthArtifact() = default;

MappedDepthArtifact::MappedDepthArtifact(MappedDepthArtifact &&) noexcept =
    default;

MappedDepthArtifact &
MappedDepthArtifact::operator=(MappedDepthArtifact &&) noexcept = default;

const DepthFileHeader &MappedDepthArtifact::header() const {
  if (impl_ == nullptr) {
    throw std::runtime_error("depth artifact is not open");
  }

  return *impl_->header;
}

std::span<const DepthSnapshotRef> MappedDepthArtifact::snapshot_refs() const {
  if (impl_ == nullptr) {
    throw std::runtime_error("depth artifact is not open");
  }

  return impl_->snapshot_refs;
}

std::span<const WiredLevel> MappedDepthArtifact::levels() const {
  if (impl_ == nullptr) {
    throw std::runtime_error("depth artifact is not open");
  }

  return impl_->levels;
}

std::span<const WiredLevel>
MappedDepthArtifact::levels_at(std::size_t snapshot_index) const {
  if (impl_ == nullptr) {
    throw std::runtime_error("depth artifact is not open");
  }
  if (snapshot_index >= impl_->snapshot_refs.size()) {
    throw std::out_of_range("depth snapshot index is out of range");
  }

  const auto &ref = impl_->snapshot_refs[snapshot_index];
  if (ref.levels_offset > impl_->levels.size() ||
      impl_->levels.size() - ref.levels_offset < ref.levels_count) {
    throw std::runtime_error("depth snapshot ref exceeds level payload");
  }

  return impl_->levels.subspan(ref.levels_offset, ref.levels_count);
}

void write_event_artifact(
    const std::filesystem::path &path,
    std::span<const KaroBTCoreData::MarketEvent> events) {
  const EventFileHeader header{
      .version = EVENT_ARTIFACT_VERSION,
      .reserved = 0U,
      .event_count = events.size(),
  };

  std::vector<std::byte> bytes(sizeof(EventFileHeader) +
                               events.size_bytes());
  std::memcpy(bytes.data(), &header, sizeof(header));
  if (!events.empty()) {
    std::memcpy(bytes.data() + sizeof(EventFileHeader), events.data(),
                events.size_bytes());
  }

  write_bytes(path, bytes.data(), bytes.size());
}

MappedEventArtifact open_event_artifact(const std::filesystem::path &path) {
  return MappedEventArtifact(std::make_unique<MappedEventArtifact::Impl>(path));
}

void write_depth_artifact(const std::filesystem::path &path,
                          std::span<const DepthSnapshotRef> snapshot_refs,
                          std::span<const WiredLevel> levels) {
  const DepthFileHeader header{
      .version = DEPTH_ARTIFACT_VERSION,
      .reserved = 0U,
      .snapshot_ref_count = snapshot_refs.size(),
      .level_count = levels.size(),
  };

  const std::size_t size_bytes =
      sizeof(DepthFileHeader) + snapshot_refs.size_bytes() + levels.size_bytes();
  std::vector<std::byte> bytes(size_bytes);

  std::size_t offset = 0U;
  std::memcpy(bytes.data() + offset, &header, sizeof(header));
  offset += sizeof(header);

  if (!snapshot_refs.empty()) {
    std::memcpy(bytes.data() + offset, snapshot_refs.data(),
                snapshot_refs.size_bytes());
    offset += snapshot_refs.size_bytes();
  }

  if (!levels.empty()) {
    std::memcpy(bytes.data() + offset, levels.data(), levels.size_bytes());
  }

  write_bytes(path, bytes.data(), bytes.size());
}

MappedDepthArtifact open_depth_artifact(const std::filesystem::path &path) {
  return MappedDepthArtifact(std::make_unique<MappedDepthArtifact::Impl>(path));
}

FeedCachePaths resolve_cache_paths(const std::filesystem::path &cache_root,
                                   const FeedRequest &request) {
  const auto window_name = std::format("{}-{}", request.epoch_range.start_seconds,
                                       request.epoch_range.end_seconds);
  const auto directory = cache_root / request.slug / window_name;
  return FeedCachePaths{
      .directory = directory,
      .events_path = directory / "events.bin",
      .depth_path = directory / "depth.bin",
  };
}

BacktestFeedSession::BacktestFeedSession() = default;

BacktestFeedSession::BacktestFeedSession(MappedEventArtifact event_artifact,
                                         MappedDepthArtifact depth_artifact)
    : event_artifact_(std::move(event_artifact)),
      depth_artifact_(std::move(depth_artifact)) {}

BacktestFeedSession::~BacktestFeedSession() = default;

BacktestFeedSession::BacktestFeedSession(BacktestFeedSession &&) noexcept =
    default;

BacktestFeedSession &
BacktestFeedSession::operator=(BacktestFeedSession &&) noexcept = default;

std::span<const KaroBTCoreData::MarketEvent> BacktestFeedSession::events()
    const {
  return event_artifact_.events();
}

std::span<const DepthSnapshotRef> BacktestFeedSession::depth_index() const {
  return depth_artifact_.snapshot_refs();
}

std::span<const WiredLevel>
BacktestFeedSession::levels_at(std::size_t snapshot_index) const {
  return depth_artifact_.levels_at(snapshot_index);
}

BacktestFeed::BacktestFeed(std::filesystem::path cache_root,
                           FeedArtifactBuilder builder)
    : cache_root_(std::move(cache_root)),
      builder_(builder ? std::move(builder) : build_feed_artifacts_from_loader) {}

BacktestFeedSession BacktestFeed::open(const FeedRequest &request) const {
  const auto cache_paths = resolve_cache_paths(cache_root_, request);

  try {
    return BacktestFeedSession(open_event_artifact(cache_paths.events_path),
                               open_depth_artifact(cache_paths.depth_path));
  } catch (const std::exception &) {
  }

  std::filesystem::create_directories(cache_paths.directory);
  const FeedArtifacts artifacts = builder_(request);

  auto events_tmp_path = cache_paths.events_path;
  events_tmp_path += ".tmp";
  auto depth_tmp_path = cache_paths.depth_path;
  depth_tmp_path += ".tmp";

  write_event_artifact(events_tmp_path, artifacts.events);
  write_depth_artifact(depth_tmp_path, artifacts.snapshot_refs, artifacts.levels);
  replace_file_atomically(events_tmp_path, cache_paths.events_path);
  replace_file_atomically(depth_tmp_path, cache_paths.depth_path);

  return BacktestFeedSession(open_event_artifact(cache_paths.events_path),
                             open_depth_artifact(cache_paths.depth_path));
}

FeedArtifacts build_feed_artifacts_from_loader(const FeedRequest &request) {
  cpr::Session snapshot_session;
  const auto start_epoch = std::optional<std::uint64_t>{
      request.epoch_range.start_seconds};
  const auto end_epoch = std::optional<std::uint64_t>{
      request.epoch_range.end_seconds > request.epoch_range.start_seconds
          ? request.epoch_range.end_seconds - 1U
          : request.epoch_range.end_seconds};

  const auto snapshot_pages = fetch_book_snapshot_data(
      snapshot_session, request.slug, start_epoch, end_epoch, request.api_key,
      request.interval_secs);
  auto grouped_snapshot_pages = group_snapshot_pages_by_condition_id(snapshot_pages);

  cpr::Session trade_session;
  std::unordered_map<std::string, std::vector<PolymarketApiSchemas::Trade>>
      trades_by_condition;
  trades_by_condition.reserve(grouped_snapshot_pages.size());

  for (const auto &[condition_id, grouped_snapshot_page] :
       grouped_snapshot_pages) {
    (void)grouped_snapshot_page;
    auto trades = fetch_trade_data_for_condition(trade_session, condition_id);
    auto filtered = filter_trades_by_epoch_range(
        std::span<const PolymarketApiSchemas::Trade>{trades},
        request.epoch_range);
    trades_by_condition.emplace(condition_id, std::move(filtered));
  }

  FeedArtifacts artifacts;
  artifacts.events =
      build_polymarket_market_events(snapshot_pages, trades_by_condition);

  for (auto &[condition_id, grouped_snapshot_page] : grouped_snapshot_pages) {
    (void)condition_id;
    sort_snapshots_by_time(grouped_snapshot_page);
    append_snapshot_depth_artifacts(artifacts, grouped_snapshot_page);
  }

  return artifacts;
}

} // namespace feed
