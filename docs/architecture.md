# Architecture — HFT-Style Library Management System

## Overview

This system models high-contention library operations (reservations, borrows, returns, renewals, and waitlist promotions) using architecture patterns borrowed from low-latency trading engines:

- **Sharded in-memory matching/transaction core (C++20)** — eliminates database round-trips from the critical allocation path.
- **Fine-grained shard locking + priority waitlist queues** — prevents overselling copies under concurrent demand while guaranteeing deterministic ordering.
- **Bounded custom thread pool + Boost.Asio async networking** — predictable concurrency without unbounded thread spawning.
- **Write-ahead log (WAL)** — append-only durability for state recovery and auditability.
- **Go/Gin API gateway** — isolates auth (JWT), rate limiting, validation, REST, caching, Kafka event publishing, and WebSocket fan-out away from the hot path.

## System Diagram

```mermaid
flowchart LR
    Client["React + TS Dashboard"] -->|REST / JWT| API["Go + Gin API Gateway"]
    Client -->|WebSocket| API
    API -->|gRPC| Engine["C++20 Transaction Engine"]
    Engine -->|Append| WAL["Write-Ahead Log"]
    Engine -->|Health/Ping| Asio["Boost.Asio TCP Port"]
    API -->|Read/Write| PG["PostgreSQL"]
    API -->|Cache / Snapshots| Redis["Redis"]
    API -->|Publish Events| Kafka["Apache Kafka (KRaft)"]
    Kafka -->|Consume| Worker["Audit & Notification Worker"]
    Worker -->|Persist Audit| PG
    Prom["Prometheus"] -->|Scrape /metrics| Engine
    Prom -->|Scrape /metrics| API
    Grafana["Grafana"] --> Prom
```

## Service Boundaries & Ports

| Service | Tech | Default Port | Responsibility |
| --- | --- | --- | --- |
| `engine` | C++20, Boost.Asio, gRPC | `50051` (gRPC), `50052` (TCP health), `9091` (metrics) | Authoritative hot-path allocation, waitlist matching, latency histogram, WAL |
| `api` | Go, Gin, pgx, go-redis, kafka-go | `8080` (HTTP + WS + `/metrics`) | Auth (JWT + RBAC), rate limiting, validation, caching, Kafka producer/consumer, WebSocket hub |
| `web` | React, TypeScript, Tailwind, Recharts | `5173` (dev) | Catalog, borrow/return UI, live WebSocket availability, admin & latency analytics |
| `postgres` | PostgreSQL 16 | `5432` | Durable relational store for books, copies, users, transactions, audit history |
| `redis` | Redis 7 | `6379` | Read-through cache and hot availability snapshots |
| `kafka` | Apache Kafka 3.9 (KRaft) | `9092` | Async event stream (`library.events`) for notifications and audit log ingestion |
| `prometheus` | Prometheus | `9090` | Time-series scraping for engine and gateway metrics |
| `grafana` | Grafana | `3000` | Pre-provisioned dashboards (throughput, p50/p95/p99 latency, cache hits) |

## Hot Path Flow (Borrow Request)

1. Client sends `POST /api/v1/loans/borrow` with a Bearer JWT.
2. Go gateway validates the token, enforces per-IP/user token-bucket rate limiting, and validates the payload.
3. Go calls `LibraryEngine.BorrowBook` over gRPC with a `request_id` for idempotency.
4. C++20 engine hashes `book_id` to one of `N` shards (default `64`), locks only that shard, updates available copy count or enqueues the user into the priority waitlist, appends a record to the WAL, and records execution duration in the nanosecond histogram.
5. Go persists the authoritative transaction row in PostgreSQL, invalidates/updates the Redis snapshot, publishes a `BookBorrowed` event to Kafka, and pushes a WebSocket update to connected clients.
6. The async Kafka worker consumes the event, writes an immutable record to `audit_events`, and logs/dispatches any notification (e.g., waitlist promotion).

## Roles & Access Control

- **`MEMBER`**: Browse catalog, reserve/borrow/return/renew own loans, join waitlists, view personal history.
- **`ADMIN`**: All `MEMBER` permissions plus catalog management (create books, adjust copies), inspect waitlists across books, view global analytics and system metrics.
