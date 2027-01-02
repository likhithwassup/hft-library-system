#include <iostream>

#include "library/sharded_store.hpp"
#include "library/thread_pool.hpp"
#include "library/types.hpp"

int main() {
  constexpr std::size_t kDefaultShards = 64;
  constexpr std::size_t kDefaultWorkers = 4;

  library::ShardedStore store(kDefaultShards);
  library::ThreadPool pool(kDefaultWorkers);

  std::cout << "hft-library-engine v0.1.0 ready"
            << " | shards=" << store.shard_count()
            << " | workers=" << pool.worker_count()
            << " | ts_ns=" << library::now_unix_ns() << '\n';
  return 0;
}
