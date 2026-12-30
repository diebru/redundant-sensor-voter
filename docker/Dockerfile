# Build, test and benchmark environment (GCC 14, CMake, GoogleTest, stress-ng).
FROM debian:trixie-slim
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      g++ cmake ninja-build libgtest-dev clang-tidy clang-format stress-ng \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
