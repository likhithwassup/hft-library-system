#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "library/types.hpp"

namespace library {

// Explicit cache-line padding avoids GCC -Winterference-size ABI warnings
// while preventing false sharing between adjacent shard mutexes.
inline constexpr std::size_t kCacheLineSize = 64;

// Transparent hash enables zero-allocation std::string_view lookups.
struct TransparentStringHash {
  using is_transparent = void;

  std::size_t operator()(std::string_view sv) const noexcept {
    return std::hash<std::string_view>{}(sv);
  }
  std::size_t operator()(const std::string& s) const noexcept {
    return std::hash<std::string_view>{}(s);
  }
  std::size_t operator()(const char* s) const noexcept {
    return std::hash<std::string_view>{}(s);
  }
};

struct BookRecord {
  std::string book_id;
  std::string title;
  std::string author;
  int32_t total_copies = 0;
  int32_t available_copies = 0;
  std::unordered_set<std::string> active_loans;
  std::unordered_set<std::string> active_reservations;
  std::priority_queue<WaitlistEntry, std::vector<WaitlistEntry>, WaitlistOrder>
      waitlist;
  std::unordered_set<std::string> waitlist_users;
};

// Sharded in-memory inventory store with per-shard fine-grained locking
// and price-time priority waitlist queues per book.
class ShardedStore {
 public:
  explicit ShardedStore(std::size_t shard_count = 64);

  ShardedStore(const ShardedStore&) = delete;
  ShardedStore& operator=(const ShardedStore&) = delete;

  OperationResult register_book(std::string_view book_id,
                                std::string_view title,
                                std::string_view author,
                                int32_t total_copies);

  OperationResult add_copies(std::string_view book_id, int32_t delta);

  OperationResult enqueue_waitlist(std::string_view book_id,
                                   std::string_view user_id,
                                   int32_t priority,
                                   int64_t timestamp_unix_ns = 0);

  std::optional<WaitlistEntry> pop_next_waitlisted(std::string_view book_id);

  BookSnapshot get_snapshot(std::string_view book_id) const;

  // Returns waitlist entries ordered from next-to-serve to last.
  std::vector<WaitlistEntry> get_waitlist(std::string_view book_id) const;

  std::size_t tracked_books() const;
  std::size_t shard_count() const noexcept { return shards_.size(); }
  std::size_t shard_index_for(std::string_view book_id) const noexcept;

 private:
  struct alignas(kCacheLineSize) Shard {
    mutable std::mutex mutex;
    std::unordered_map<std::string,
                       BookRecord,
                       TransparentStringHash,
                       std::equal_to<>>
        books;
  };

  static std::size_t next_power_of_two(std::size_t value) noexcept;
  static BookSnapshot snapshot_from_record(const BookRecord& rec);

  std::vector<std::unique_ptr<Shard>> shards_;
  std::size_t shard_mask_ = 0;
  std::atomic<uint64_t> next_sequence_{1};
};

}  // namespace library
