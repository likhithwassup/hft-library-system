#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

namespace library {

enum class OperationStatus {
  Ok = 0,
  Waitlisted,
  NotFound,
  NoCopies,
  AlreadyBorrowed,
  InvalidArgument,
  NoActiveLoan,
  ReservationConflict,
  DuplicateBook,
};

constexpr std::string_view to_string(OperationStatus status) noexcept {
  switch (status) {
    case OperationStatus::Ok:
      return "OK";
    case OperationStatus::Waitlisted:
      return "WAITLISTED";
    case OperationStatus::NotFound:
      return "NOT_FOUND";
    case OperationStatus::NoCopies:
      return "NO_COPIES";
    case OperationStatus::AlreadyBorrowed:
      return "ALREADY_BORROWED";
    case OperationStatus::InvalidArgument:
      return "INVALID_ARGUMENT";
    case OperationStatus::NoActiveLoan:
      return "NO_ACTIVE_LOAN";
    case OperationStatus::ReservationConflict:
      return "RESERVATION_CONFLICT";
    case OperationStatus::DuplicateBook:
      return "DUPLICATE_BOOK";
  }
  return "UNKNOWN";
}

struct WaitlistEntry {
  std::string user_id;
  int32_t priority = 0;
  int64_t enqueued_at_unix_ns = 0;
  // Monotonic sequence number enforces strict FIFO ordering among equal priorities.
  uint64_t sequence = 0;
};

// Comparator for std::priority_queue (max-heap):
// returns true when `a` should be served AFTER `b`.
struct WaitlistOrder {
  bool operator()(const WaitlistEntry& a, const WaitlistEntry& b) const noexcept {
    if (a.priority != b.priority) {
      return a.priority < b.priority;
    }
    return a.sequence > b.sequence;
  }
};

struct BookSnapshot {
  bool found = false;
  std::string book_id;
  std::string title;
  std::string author;
  int32_t total_copies = 0;
  int32_t available_copies = 0;
  int32_t active_loans = 0;
  int32_t active_reservations = 0;
  int32_t waitlist_size = 0;
};

struct OperationResult {
  OperationStatus status = OperationStatus::Ok;
  std::string message;
  std::string book_id;
  std::string user_id;
  int32_t available_copies = 0;
  int32_t total_copies = 0;
  int32_t waitlist_size = 0;
  int32_t waitlist_position = 0;
  std::string loan_id;
  int64_t engine_latency_ns = 0;
  std::string promoted_user_id;
};

inline int64_t now_unix_ns() noexcept {
  const auto now = std::chrono::system_clock::now();
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             now.time_since_epoch())
      .count();
}

inline int64_t steady_now_ns() noexcept {
  const auto now = std::chrono::steady_clock::now();
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             now.time_since_epoch())
      .count();
}

}  // namespace library
