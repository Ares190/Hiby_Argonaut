FROM debian:bookworm-slim
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential git ca-certificates curl wget xz-utils bzip2 gzip patch \
    texinfo automake autoconf libtool libtool-bin bison flex pkg-config python3 \
    libgmp-dev libmpfr-dev libmpc-dev gawk gettext \
    libsdl2-dev libfreetype6-dev libopusfile-dev libwavpack-dev libasound2-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /work/sonix-player
