FROM sonix-zero-r1-builder:local
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    p7zip-full squashfs-tools genisoimage && rm -rf /var/lib/apt/lists/*
WORKDIR /work
