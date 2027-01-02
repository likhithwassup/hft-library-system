#include "library/sharded_store.hpp"

#include <bit>
#include <stdexcept>
#include <utility>

namespace library {

std::size_t ShardedStore::next_power_of_two(std::size_t value) noexcept {
  if (value <= 1) {
    return 1;
  }
  return std::bit_ceil(value);
}

ShardedStore::ShardedStore(std::size_t shard_count) {
  if (shard_count == 0) {
    throw std::invalid_argument("ShardedStore requires at least 1 shard");
  }
  const std::size_t actual_shards = next_power_of_two(shard_count);
  shards_.reserve(actual_shards);
  for (std::size_t i = 0; i < actual_shards; ++i) {
    shards_.push_back(std::make_unique<Shard>());
  }
  shard_mask_ = actual_shards - 1;
}

std::size_t ShardedStore::shard_index_for(
    std::string_view book_id) const noexcept {
  return std::hash<std::string_view>{}(book_id) & shard_mask_;
}

BookSnapshot ShardedStore::snapshot_from_record(const BookRecord& rec) {
  BookSnapshot snap;
  snap.found = true;
  snap.book_id = rec.book_id;
  snap.title = rec.title;
  snap.author = rec.author;
  snap.total_copies = rec.total_copies;
  snap.available_copies = rec.available_copies;
  snap.active_loans = static_cast<int32_t>(rec.active_loans.size());
  snap.active_reservations =
      static_cast<int32_t>(rec.active_reservations.size());
  snap.waitlist_size = static_cast<int32_t>(rec.waitlist.size());
  return snap;
}

OperationResult ShardedStore::register_book(std::string_view book_id,
                                            std::string_view title,
                                            std::string_view author,
                                            int32_t total_copies) {
  OperationResult res;
  res.book_id = std::string(book_id);

  if (book_id.empty() || title.empty() || total_copies < 0) {
    res.status = OperationStatus::InvalidArgument;
    res.message = "book_id/title required and total_copies must be >= 0";
    return res;
  }

  Shard& shard = *shards_[shard_index_for(book_id)];
  std::lock_guard<std::mutex> lock(shard.mutex);

  if (shard.books.find(book_id) != shard.books.end()) {
    res.status = OperationStatus::DuplicateBook;
    res.message = "book already registered";
    return res;
  }

  BookRecord record;
  record.book_id = std::string(book_id);
  record.title = std::string(title);
  record.author = std::string(author);
  record.total_copies = total_copies;
  record.available_copies = total_copies;

  shard.books.emplace(record.book_id, std::move(record));

  res.status = OperationStatus::Ok;
  res.message = "book registered";
  res.total_copies = total_copies;
  res.available_copies = total_copies;
  return res;
}

OperationResult ShardedStore::add_copies(std::string_view book_id,
                                         int32_t delta) {
  OperationResult res;
  res.book_id = std::string(book_id);

  if (book_id.empty() || delta <= 0) {
    res.status = OperationStatus::InvalidArgument;
    res.message = "book_id required and delta must be > 0";
    return res;
  }

  Shard& shard = *shards_[shard_index_for(book_id)];
  std::lock_guard<std::mutex> lock(shard.mutex);

  auto it = shard.books.find(book_id);
  if (it == shard.books.end()) {
    res.status = OperationStatus::NotFound;
    res.message = "book not found";
    return res;
  }

  it->second.total_copies += delta;
  it->second.available_copies += delta;

  res.status = OperationStatus::Ok;
  res.message = "copies added";
  res.total_copies = it->second.total_copies;
  res.available_copies = it->second.available_copies;
  res.waitlist_size = static_cast<int32_t>(it->second.waitlist.size());
  return res;
}

OperationResult ShardedStore::enqueue_waitlist(std::string_view book_id,
                                               std::string_view user_id,
                                               int32_t priority,
                                               int64_t timestamp_unix_ns) {
  OperationResult res;
  res.book_id = std::string(book_id);
  res.user_id = std::string(user_id);

  if (book_id.empty() || user_id.empty()) {
    res.status = OperationStatus::InvalidArgument;
    res.message = "book_id and user_id are required";
    return res;
  }

  const int64_t ts =
      timestamp_unix_ns > 0 ? timestamp_unix_ns : now_unix_ns();

  Shard& shard = *shards_[shard_index_for(book_id)];
  std::lock_guard<std::mutex> lock(shard.mutex);

  auto it = shard.books.find(book_id);
  if (it == shard.books.end()) {
    res.status = OperationStatus::NotFound;
    res.message = "book not found";
    return res;
  }

  BookRecord& rec = it->second;
  if (rec.waitlist_users.contains(res.user_id)) {
    res.status = OperationStatus::ReservationConflict;
    res.message = "user already on waitlist";
    res.total_copies = rec.total_copies;
    res.available_copies = rec.available_copies;
    res.waitlist_size = static_cast<int32_t>(rec.waitlist.size());
    return res;
  }

  WaitlistEntry entry;
  entry.user_id = res.user_id;
  entry.priority = priority;
  entry.enqueued_at_unix_ns = ts;
  entry.sequence = next_sequence_.fetch_add(1, std::memory_order_relaxed);

  rec.waitlist.push(std::move(entry));
  rec.waitlist_users.insert(res.user_id);

  res.status = OperationStatus::Waitlisted;
  res.message = "added to waitlist";
  res.total_copies = rec.total_copies;
  res.available_copies = rec.available_copies;
  res.waitlist_size = static_cast<int32_t>(rec.waitlist.size());
  res.waitlist_position = res.waitlist_size;
  return res;
}

std::optional<WaitlistEntry> ShardedStore::pop_next_waitlisted(
    std::string_view book_id) {
  Shard& shard = *shards_[shard_index_for(book_id)];
  std::lock_guard<std::mutex> lock(shard.mutex);

  auto it = shard.books.find(book_id);
  if (it == shard.books.end() || it->second.waitlist.empty()) {
    return std::nullopt;
  }

  WaitlistEntry top = it->second.waitlist.top();
  it->second.waitlist.pop();
  it->second.waitlist_users.erase(top.user_id);
  return top;
}

BookSnapshot ShardedStore::get_snapshot(std::string_view book_id) const {
  const Shard& shard = *shards_[shard_index_for(book_id)];
  std::lock_guard<std::mutex> lock(shard.mutex);

  auto it = shard.books.find(book_id);
  if (it == shard.books.end()) {
    BookSnapshot missing;
    missing.book_id = std::string(book_id);
    return missing;
  }
  return snapshot_from_record(it->second);
}

std::vector<WaitlistEntry> ShardedStore::get_waitlist(
    std::string_view book_id) const {
  const Shard& shard = *shards_[shard_index_for(book_id)];
  std::lock_guard<std::mutex> lock(shard.mutex);

  auto it = shard.books.find(book_id);
  if (it == shard.books.end()) {
    return {};
  }

  // Copy heap on the cold read path so we can return entries in serving order.
  auto copy = it->second.waitlist;
  std::vector<WaitlistEntry> ordered;
  ordered.reserve(copy.size());
  while (!copy.empty()) {
    ordered.push_back(copy.top());
    copy.pop();
  }
  return ordered;
}

std::size_t ShardedStore::tracked_books() const {
  std::size_t total = 0;
  for (const auto& shard : shards_) {
    std::lock_guard<std::mutex> lock(shard->mutex);
    total += shard->books.size();
  }
  return total;
}

}  // namespace library
