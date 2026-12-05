FROM ubuntu:24.04

ARG LLVM_VERSION=22
ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates curl gnupg lsb-release git unzip zstd ccache cmake ninja-build \
    build-essential g++-14 libstdc++-14-dev pkg-config \
    python3 python3-pip jq bc locales sudo \
    libncursesw5-dev mold gettext parallel libsqlite3-dev zlib1g-dev libvulkan-dev \
    mesa-vulkan-drivers xvfb \
    autoconf autoconf-archive automake libtool libltdl-dev \
    libasound2-dev libpulse-dev libaudio-dev libjack-dev libsndio-dev libx11-dev \
    libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev \
    libdrm-dev libgbm-dev libgl1-mesa-dev libgles2-mesa-dev libegl1-mesa-dev libdbus-1-dev \
    libibus-1.0-dev libudev-dev libpipewire-0.3-dev libwayland-dev libdecor-0-dev liburing-dev \
    libfreetype-dev libharfbuzz-dev \
    libtiff-dev libavif-dev libwebp-dev libjpeg-dev libjxl-dev \
    libflac-dev libvorbis-dev libxmp-dev libmpg123-dev libwavpack-dev \
  && locale-gen en_US.UTF-8 fr_FR.UTF-8 ru_RU.UTF-8 \
  && pip3 install --no-cache-dir --break-system-packages polib luaparser lit \
  && curl -fsSL https://apt.llvm.org/llvm-snapshot.gpg.key \
    | gpg --dearmor -o /usr/share/keyrings/llvm-archive-keyring.gpg \
  && echo "deb [signed-by=/usr/share/keyrings/llvm-archive-keyring.gpg] https://apt.llvm.org/noble/ llvm-toolchain-noble-${LLVM_VERSION} main" \
    > /etc/apt/sources.list.d/llvm.list \
  && curl -fsSL https://cli.github.com/packages/githubcli-archive-keyring.gpg \
    -o /usr/share/keyrings/githubcli-archive-keyring.gpg \
  && echo "deb [arch=$(dpkg --print-architecture) signed-by=/usr/share/keyrings/githubcli-archive-keyring.gpg] https://cli.github.com/packages stable main" \
    > /etc/apt/sources.list.d/github-cli.list \
  && apt-get update && apt-get install -y --no-install-recommends \
    clang-${LLVM_VERSION} lld-${LLVM_VERSION} llvm-${LLVM_VERSION}-dev \
    libclang-${LLVM_VERSION}-dev clang-tidy-${LLVM_VERSION} clang-format-${LLVM_VERSION} gh \
  && for tool in clang clang++ llvm-ar llvm-ranlib llvm-config clang-tidy clang-format lld; do \
    ln -sf "/usr/bin/${tool}-${LLVM_VERSION}" "/usr/local/bin/${tool}"; \
  done \
  && curl -fsSL https://deno.land/install.sh | DENO_INSTALL=/usr/local sh \
  && rm -rf /var/lib/apt/lists/*

COPY build-scripts/Shadercross.cmake /tmp/shadercross-src/build-scripts/Shadercross.cmake
COPY build-scripts/shadercross /tmp/shadercross-src/build-scripts/shadercross

RUN cmake -S /tmp/shadercross-src/build-scripts/shadercross -B /tmp/shadercross-build \
    -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  && cmake --build /tmp/shadercross-build --target shadercross \
  && install -Dm755 /tmp/shadercross-build/bin/shadercross /usr/local/bin/shadercross \
  && mkdir -p /usr/local/lib/shadercross \
  && cp -a /tmp/shadercross-build/_deps/sdl3-build/*.so* /usr/local/lib/shadercross/ \
  && cp -a /tmp/shadercross-build/_deps/sdl3_shadercross-build/*.so* /usr/local/lib/shadercross/ \
  && cp -a /tmp/shadercross-build/_deps/sdl3_shadercross-build/DirectXShaderCompiler-binaries/linux/lib/*.so* /usr/local/lib/shadercross/ \
  && echo "/usr/local/lib/shadercross" > /etc/ld.so.conf.d/shadercross.conf \
  && ldconfig \
  && rm -rf /tmp/shadercross-src /tmp/shadercross-build \
  && git config --system --add safe.directory '*'

ENV SHADERCROSS=/usr/local/bin/shadercross \
    GIT_CONFIG_COUNT=1 \
    GIT_CONFIG_KEY_0=safe.directory \
    GIT_CONFIG_VALUE_0=*
