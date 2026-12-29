FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends g++ make cmake pkg-config libmosquitto-dev libsqlite3-dev nlohmann-json3-dev libssl-dev libcpp-httplib-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt ./
COPY src ./src
COPY tests/self_test.cpp tests/self_test.hpp ./tests/
RUN cmake -S . -B /build -DCMAKE_BUILD_TYPE=Release && cmake --build /build -j2 && ctest --test-dir /build --output-on-failure

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends libmosquitto1 libsqlite3-0 libssl3 libcpp-httplib0.11 openssl ca-certificates && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY --from=build /build/heat-control /app/heat-control
COPY web /app/web
COPY entrypoint.sh /app/entrypoint.sh
RUN sed -i 's/\r$//' /app/entrypoint.sh && chmod 755 /app/entrypoint.sh && mkdir -p /data && chown 10001:10001 /data
USER 10001:10001
EXPOSE 4443
VOLUME ["/data"]
ENTRYPOINT ["/app/entrypoint.sh"]
