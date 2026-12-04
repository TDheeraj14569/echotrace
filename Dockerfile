# Stage 1: Build and test C++20 engine + vendored Tree-sitter grammars
FROM debian:bookworm-slim AS engine-builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    ninja-build \
    ca-certificates \
  && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY CMakeLists.txt CMakePresets.json ./
COPY cmake/ cmake/
COPY include/ include/
COPY src/ src/
COPY tests/ tests/
COPY benchmarks/ benchmarks/
COPY third_party/ third_party/
COPY sample_files/ sample_files/

RUN cmake -S . -B /build -G Ninja \
      -DCMAKE_BUILD_TYPE=Release \
      -DECHOTRACE_BUILD_TESTS=ON \
      -DECHOTRACE_BUILD_BENCH=ON \
  && cmake --build /build --parallel 2 \
  && ctest --test-dir /build --output-on-failure

# Stage 2: Build React + TypeScript frontend
FROM node:22-bookworm-slim AS frontend-builder
WORKDIR /frontend
COPY web/frontend/package*.json ./
RUN npm ci
COPY web/frontend/ ./
RUN npm run typecheck && npm test && npm run build

# Stage 3: Non-root production runtime
FROM node:22-bookworm-slim AS runtime

RUN groupadd --system echotrace \
  && useradd --system --gid echotrace --create-home echotrace

WORKDIR /app/web/backend

COPY --from=engine-builder /build/bin/echotrace /usr/local/bin/echotrace
RUN chmod 755 /usr/local/bin/echotrace

COPY web/backend/package*.json ./
RUN npm ci --omit=dev

COPY web/backend/src/ ./src/
COPY --from=frontend-builder /frontend/dist/ /app/web/frontend/dist/

RUN mkdir -p /app/web/backend/data /app/web/backend/uploads \
  && chown -R echotrace:echotrace /app

USER echotrace

ENV NODE_ENV=production \
    PORT=3001 \
    HOST=0.0.0.0 \
    ECHOTRACE_BIN=/usr/local/bin/echotrace \
    ECHOTRACE_DATA_DIR=/app/web/backend/data \
    ECHOTRACE_UPLOAD_DIR=/app/web/backend/uploads \
    ECHOTRACE_STATIC_DIR=/app/web/frontend/dist

EXPOSE 3001

HEALTHCHECK --interval=30s --timeout=5s --start-period=10s --retries=3 \
  CMD ["node", "-e", "fetch('http://127.0.0.1:' + (process.env.PORT || 3001) + '/api/health').then((r) => process.exit(r.ok ? 0 : 1)).catch(() => process.exit(1))"]

CMD ["node", "src/server.js"]
