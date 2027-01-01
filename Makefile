.PHONY: help infra-up infra-down infra-logs proto engine-build engine-test api-test web-build test clean

help:
	@echo "HFT-Style Library Management System"
	@echo ""
	@echo "Targets:"
	@echo "  infra-up      Start Postgres, Redis, Kafka (KRaft), Prometheus, Grafana"
	@echo "  infra-down    Stop local infrastructure containers"
	@echo "  infra-logs    Tail logs from local infrastructure containers"
	@echo "  engine-build  Configure and build the C++20 transaction engine"
	@echo "  engine-test   Run C++20 engine unit tests"
	@echo "  api-test      Run Go API unit tests"
	@echo "  web-build     Type-check and build the React frontend"
	@echo "  clean         Remove local build outputs"

infra-up:
	docker compose up -d postgres redis kafka prometheus grafana

infra-down:
	docker compose down

infra-logs:
	docker compose logs -f

engine-build:
	cmake -S engine -B engine/build -G Ninja -DCMAKE_BUILD_TYPE=Release
	cmake --build engine/build -j

engine-test: engine-build
	ctest --test-dir engine/build --output-on-failure

api-test:
	cd api && go test -race -v ./...

web-build:
	cd web && npm run build

clean:
	rm -rf engine/build api/bin web/dist
