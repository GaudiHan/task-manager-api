# ---- Build stage ----
# This part compiles the server w any headers and toolchain necesarry
# The image is discarded aftr the build
# The resulting binary is moved to the next stage
# Bcs of this, the final image stay small
FROM ubuntu:24.04 AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    git \
    ca-certificates \
    libsqlite3-dev \
    libssl-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

# BUILD_TESTS=OFF: the production image dont need the Catch2 or the test binary
# Do run the tests separately (see README) before building this image
RUN cmake -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=OFF \
    && cmake --build build -j"$(nproc)"

# ---- Runtime stage ----
FROM ubuntu:24.04 AS runtime

RUN apt-get update && apt-get install -y --no-install-recommends \
    libsqlite3-0 \
    libssl3 \
    ca-certificates \
    curl \
    && rm -rf /var/lib/apt/lists/*

RUN useradd --create-home appuser

WORKDIR /app
COPY --from=builder /src/build/task_manager_api /app/task_manager_api

RUN mkdir -p /app/data && chown -R appuser:appuser /app
USER appuser

ENV TASKMANAGER_DB_PATH=/app/data/tasks.db
ENV TASKMANAGER_PORT=8080

EXPOSE 8080
VOLUME ["/app/data"]

HEALTHCHECK --interval=30s --timeout=3s --start-period=5s --retries=3 \
    CMD curl -f http://localhost:8080/api/health || exit 1

ENTRYPOINT ["/app/task_manager_api"]