# Architecture Decision Records (ADRs)

## ADR-001: Split C++20 Transaction Core and Go API Gateway
- **Context:** We need deterministic, low-latency copy allocation under high contention alongside fast-to-evolve HTTP auth, REST, WebSockets, and Kafka integrations.
- **Decision:** Run the transaction core as a dedicated C++20 gRPC service and put HTTP/JWT/caching/streaming concerns in a Go (Gin) gateway.
- **Trade-offs:** Adds a local gRPC hop and proto codegen step, but keeps the C++ hot path small, testable, and free of HTTP/JSON/JWT boilerplate.

## ADR-002: Sharded Per-Book State with Fine-Grained Mutexes
- **Context:** A single global lock serializes operations on unrelated books and caps throughput.
- **Decision:** Partition books across `64` shards (power of 2) using `hash(book_id) & (N - 1)`. Each shard owns its mutex, book entries, and priority waitlists.
- **Trade-offs:** Cross-book multi-item atomic transactions would require ordered shard locking; for single-book borrow/return/renew operations this avoids global contention cleanly.

## ADR-003: Single-Node Kafka in KRaft Mode
- **Context:** Local development runs on a 16 GB RAM laptop alongside Postgres, Redis, Prometheus, Grafana, and app services.
- **Decision:** Use Apache Kafka 3.9 in KRaft mode (no ZooKeeper container) with explicit heap limits.
- **Trade-offs:** Saves ~500 MB–1 GB of RAM and simplifies `docker-compose.yml` while keeping full Kafka producer/consumer semantics.

## ADR-004: Append-Only Write-Ahead Log (WAL) in Engine
- **Context:** Keeping state strictly in memory risks losing accepted allocations on engine restart.
- **Decision:** Append every mutating engine operation (register, add copies, reserve, borrow, return, renew) to a local WAL file with replay on startup.
- **Trade-offs:** Small write syscall overhead on mutations; configurable sync mode allows benchmarking buffered vs fsync throughput.

## ADR-005: Redis Read-Through Cache with Explicit Invalidation
- **Context:** Catalog and availability reads greatly outnumber mutations.
- **Decision:** Cache book details and availability snapshots in Redis with a short TTL (`60s` default) and invalidate/refresh immediately after mutations.
- **Trade-offs:** Rare brief staleness window if an out-of-band DB edit happens; mutations through the gateway stay fresh immediately.
