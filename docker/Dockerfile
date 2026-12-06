# syntax=docker/dockerfile:1
# King Chess C++ server + a Stockfish built from a pinned release tag.
# NOTE: written but not built in the environment that produced this repository. Build once, then pin
# STOCKFISH_REF to a commit you have verified and (optionally) add a checksum of the source archive.
ARG STOCKFISH_REF=sf_17.1
ARG STOCKFISH_ARCH=x86-64-modern
ARG BUILD_JOBS=2

FROM debian:bookworm-slim AS engine
ARG STOCKFISH_REF
ARG STOCKFISH_ARCH
ARG BUILD_JOBS
RUN apt-get update && apt-get install -y --no-install-recommends build-essential git ca-certificates wget \
    && rm -rf /var/lib/apt/lists/*
RUN git clone --depth 1 --branch "${STOCKFISH_REF}" https://github.com/official-stockfish/Stockfish.git /src
WORKDIR /src/src
RUN make -j"${BUILD_JOBS}" build ARCH="${STOCKFISH_ARCH}" && strip stockfish

FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends build-essential cmake python3 \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY server/ server/
RUN cmake -S server -B /build -DCMAKE_BUILD_TYPE=Release -DKC_BUILD_TESTS=OFF \
    && cmake --build /build --target king-chess-server -j"$(nproc)" \
    && strip /build/king-chess-server

FROM debian:bookworm-slim AS runtime
RUN apt-get update && apt-get install -y --no-install-recommends tini && rm -rf /var/lib/apt/lists/* \
    && useradd --system --uid 10001 --no-create-home kc
COPY --from=engine /src/src/stockfish /usr/local/bin/stockfish
COPY --from=build /build/king-chess-server /usr/local/bin/king-chess-server
ENV KC_HOST=0.0.0.0 KC_PORT=3001 KC_ENGINE_PATH=/usr/local/bin/stockfish
USER kc
EXPOSE 3001
HEALTHCHECK --interval=15s --timeout=3s --start-period=10s --retries=3 CMD ["/usr/local/bin/king-chess-server", "--healthcheck"]
# tini forwards SIGTERM so the server can drain connections and stop Stockfish cleanly
ENTRYPOINT ["/usr/bin/tini", "--", "/usr/local/bin/king-chess-server"]
