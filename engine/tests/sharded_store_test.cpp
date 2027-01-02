#include "library/sharded_store.hpp"

#include <gtest/gtest.h>

#include <future>
#include <stdexcept>
#include <string>
#include <vector>

#include "library/thread_pool.hpp"

namespace library {
namespace {

TEST(ShardedStoreTest, RoundsShardCountToPowerOfTwo) {
  EXPECT_THROW(ShardedStore(0), std::invalid_argument);

  ShardedStore s1(1);
  EXPECT_EQ(s1.shard_count(), 1u);

  ShardedStore s10(10);
  EXPECT_EQ(s10.shard_count(), 16u);

  ShardedStore s64(64);
  EXPECT_EQ(s64.shard_count(), 64u);
  EXPECT_LT(s64.shard_index_for("isbn-978-0132350884"), 64u);
}

TEST(ShardedStoreTest, RegisterAddCopiesAndSnapshot) {
  ShardedStore store(16);

  auto bad = store.register_book("", "Title", "Author", 3);
  EXPECT_EQ(bad.status, OperationStatus::InvalidArgument);

  auto reg = store.register_book("b1", "Designing Data-Intensive Apps",
                                 "Martin Kleppmann", 3);
  EXPECT_EQ(reg.status, OperationStatus::Ok);
  EXPECT_EQ(reg.total_copies, 3);
  EXPECT_EQ(reg.available_copies, 3);

  auto dup = store.register_book("b1", "Duplicate", "Other", 1);
  EXPECT_EQ(dup.status, OperationStatus::DuplicateBook);

  auto add = store.add_copies("b1", 2);
  EXPECT_EQ(add.status, OperationStatus::Ok);
  EXPECT_EQ(add.total_copies, 5);
  EXPECT_EQ(add.available_copies, 5);

  auto missing = store.add_copies("nope", 1);
  EXPECT_EQ(missing.status, OperationStatus::NotFound);

  auto snap = store.get_snapshot("b1");
  ASSERT_TRUE(snap.found);
  EXPECT_EQ(snap.title, "Designing Data-Intensive Apps");
  EXPECT_EQ(snap.total_copies, 5);
  EXPECT_EQ(snap.available_copies, 5);
  EXPECT_EQ(snap.waitlist_size, 0);
  EXPECT_EQ(store.tracked_books(), 1u);

  auto miss_snap = store.get_snapshot("nope");
  EXPECT_FALSE(miss_snap.found);
}

TEST(ShardedStoreTest, WaitlistFollowsPriorityThenFIFO) {
  ShardedStore store(8);
  ASSERT_EQ(store.register_book("b1", "C++ Concurrency", "Williams", 0).status,
            OperationStatus::Ok);

  EXPECT_EQ(store.enqueue_waitlist("b1", "u_low_1", 1).status,
            OperationStatus::Waitlisted);
  EXPECT_EQ(store.enqueue_waitlist("b1", "u_high_1", 10).status,
            OperationStatus::Waitlisted);
  EXPECT_EQ(store.enqueue_waitlist("b1", "u_low_2", 1).status,
            OperationStatus::Waitlisted);
  EXPECT_EQ(store.enqueue_waitlist("b1", "u_high_2", 10).status,
            OperationStatus::Waitlisted);
  EXPECT_EQ(store.enqueue_waitlist("b1", "u_mid", 5).status,
            OperationStatus::Waitlisted);

  // Duplicate user enqueue is rejected.
  EXPECT_EQ(store.enqueue_waitlist("b1", "u_mid", 99).status,
            OperationStatus::ReservationConflict);

  auto ordered = store.get_waitlist("b1");
  ASSERT_EQ(ordered.size(), 5u);
  EXPECT_EQ(ordered[0].user_id, "u_high_1");
  EXPECT_EQ(ordered[1].user_id, "u_high_2");
  EXPECT_EQ(ordered[2].user_id, "u_mid");
  EXPECT_EQ(ordered[3].user_id, "u_low_1");
  EXPECT_EQ(ordered[4].user_id, "u_low_2");

  // Popping preserves the same serving order and frees the user to re-join.
  EXPECT_EQ(store.pop_next_waitlisted("b1")->user_id, "u_high_1");
  EXPECT_EQ(store.pop_next_waitlisted("b1")->user_id, "u_high_2");
  EXPECT_EQ(store.enqueue_waitlist("b1", "u_high_1", 1).status,
            OperationStatus::Waitlisted);
  EXPECT_EQ(store.get_snapshot("b1").waitlist_size, 4);
}

TEST(ShardedStoreTest, ConcurrentRegistrationsAndCopiesAreConsistent) {
  ShardedStore store(32);
  ThreadPool pool(8, 2048);

  constexpr int kBooks = 200;
  std::vector<std::future<OperationResult>> reg_futures;
  reg_futures.reserve(kBooks);
  for (int i = 0; i < kBooks; ++i) {
    reg_futures.push_back(pool.submit([&store, i]() {
      return store.register_book("book-" + std::to_string(i),
                                 "Title " + std::to_string(i), "Author", 1);
    }));
  }
  for (auto& f : reg_futures) {
    EXPECT_EQ(f.get().status, OperationStatus::Ok);
  }
  EXPECT_EQ(store.tracked_books(), static_cast<std::size_t>(kBooks));

  // Concurrently increment copies of a single hot book from 8 worker threads.
  constexpr int kAdds = 400;
  std::vector<std::future<OperationResult>> add_futures;
  add_futures.reserve(kAdds);
  for (int i = 0; i < kAdds; ++i) {
    add_futures.push_back(
        pool.submit([&store]() { return store.add_copies("book-0", 1); }));
  }
  for (auto& f : add_futures) {
    EXPECT_EQ(f.get().status, OperationStatus::Ok);
  }

  auto snap = store.get_snapshot("book-0");
  EXPECT_EQ(snap.total_copies, 1 + kAdds);
  EXPECT_EQ(snap.available_copies, 1 + kAdds);
}

}  // namespace
}  // namespace library
