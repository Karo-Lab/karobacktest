#pragma once

#include "engines/polymarket/engine/accountant.hpp"
#include "types/types.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

namespace feed {

constexpr std::uint32_t EVENT_ARTIFACT_VERSION = 1U;
constexpr std::uint32_t DEPTH_ARTIFACT_VERSION = 1U;

struct alignas(alignof(KaroBTCoreData::MarketEvent)) EventFileHeader {
  std::uint32_t version = EVENT_ARTIFACT_VERSION;
  std::uint32_t reserved = 0U;
  std::uint64_t event_count = 0U;
  char pad_[16];
};

struct DepthFileHeader {
  std::uint32_t version = DEPTH_ARTIFACT_VERSION;
  std::uint32_t reserved = 0U;
  std::uint64_t snapshot_ref_count = 0U;
  std::uint64_t level_count = 0U;
};

struct DepthSnapshotRef {
  std::uint64_t exch_ts = 0U;
  std::int8_t token_id = -1;
  std::int8_t side = 0;
  std::uint16_t reserved = 0U;
  std::uint64_t levels_offset = 0U;
  std::uint32_t levels_count = 0U;
  std::uint32_t flags = 0U;
};

struct WiredLevel {
  float price = 0.0f;
  float size = 0.0f;
};

static_assert(std::is_trivially_copyable_v<EventFileHeader>);
static_assert(std::is_trivially_copyable_v<DepthFileHeader>);
static_assert(std::is_trivially_copyable_v<DepthSnapshotRef>);
static_assert(std::is_trivially_copyable_v<WiredLevel>);
static_assert(sizeof(EventFileHeader) % alignof(KaroBTCoreData::MarketEvent) ==
              0U);

class MappedEventArtifact {
private:
  struct Impl;
  std::unique_ptr<Impl> impl_;

  explicit MappedEventArtifact(std::unique_ptr<Impl> impl);
  friend MappedEventArtifact
  open_event_artifact(const std::filesystem::path &path);

public:
  MappedEventArtifact();
  ~MappedEventArtifact();

  MappedEventArtifact(const MappedEventArtifact &) = delete;
  MappedEventArtifact &operator=(const MappedEventArtifact &) = delete;
  MappedEventArtifact(MappedEventArtifact &&) noexcept;
  MappedEventArtifact &operator=(MappedEventArtifact &&) noexcept;

  const EventFileHeader &header() const;
  std::span<const KaroBTCoreData::MarketEvent> events() const;
};

class MappedDepthArtifact {
private:
  struct Impl;
  std::unique_ptr<Impl> impl_;

  explicit MappedDepthArtifact(std::unique_ptr<Impl> impl);
  friend MappedDepthArtifact
  open_depth_artifact(const std::filesystem::path &path);

public:
  MappedDepthArtifact();
  ~MappedDepthArtifact();

  MappedDepthArtifact(const MappedDepthArtifact &) = delete;
  MappedDepthArtifact &operator=(const MappedDepthArtifact &) = delete;
  MappedDepthArtifact(MappedDepthArtifact &&) noexcept;
  MappedDepthArtifact &operator=(MappedDepthArtifact &&) noexcept;

  const DepthFileHeader &header() const;
  std::span<const DepthSnapshotRef> snapshot_refs() const;
  std::span<const WiredLevel> levels() const;
  std::span<const WiredLevel> levels_at(std::size_t snapshot_index) const;
};

/// Write into file at path events 
void write_event_artifact(const std::filesystem::path &path,
                          std::span<const KaroBTCoreData::MarketEvent> events);

/// Return an mapped event artifact, for reading the file
MappedEventArtifact open_event_artifact(const std::filesystem::path &path);

void write_depth_artifact(const std::filesystem::path &path,
                          std::span<const DepthSnapshotRef> snapshot_refs,
                          std::span<const WiredLevel> levels);

MappedDepthArtifact open_depth_artifact(const std::filesystem::path &path);

struct FeedRequest {
  std::string slug;
  EpochRange epoch_range;
  std::optional<std::string> api_key;
  std::uint32_t interval_secs = 60U;
};

struct FeedArtifacts {
  std::vector<KaroBTCoreData::MarketEvent> events;
  std::vector<DepthSnapshotRef> snapshot_refs;
  std::vector<WiredLevel> levels;
};

struct FeedCachePaths {
  std::filesystem::path directory;
  std::filesystem::path events_path;
  std::filesystem::path depth_path;
};

FeedCachePaths resolve_cache_paths(const std::filesystem::path &cache_root,
                                   const FeedRequest &request);

class BacktestFeedSession {
private:
  MappedEventArtifact event_artifact_;
  MappedDepthArtifact depth_artifact_;

public:
  BacktestFeedSession();
  BacktestFeedSession(MappedEventArtifact event_artifact,
                      MappedDepthArtifact depth_artifact);
  ~BacktestFeedSession();

  BacktestFeedSession(const BacktestFeedSession &) = delete;
  BacktestFeedSession &operator=(const BacktestFeedSession &) = delete;
  BacktestFeedSession(BacktestFeedSession &&) noexcept;
  BacktestFeedSession &operator=(BacktestFeedSession &&) noexcept;

  std::span<const KaroBTCoreData::MarketEvent> events() const;
  std::span<const DepthSnapshotRef> depth_index() const;
  std::span<const WiredLevel> levels_at(std::size_t snapshot_index) const;
};

using FeedArtifactBuilder = std::function<FeedArtifacts(const FeedRequest &)>;

class BacktestFeed {
public:
  BacktestFeed(std::filesystem::path cache_root,
               FeedArtifactBuilder builder = {});

  BacktestFeedSession open(const FeedRequest &request) const;

private:
  std::filesystem::path cache_root_;
  FeedArtifactBuilder builder_;
};

FeedArtifacts build_feed_artifacts_from_loader(const FeedRequest &request);

} // namespace feed
