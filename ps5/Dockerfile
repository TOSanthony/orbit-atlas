# Mirrors tools/Dockerfile.sdk (kept there too, for anyone building the SDK image on its own).
# Folded in here as a build stage so this image's FROM resolves inside the same buildx
# build graph — the GitHub Actions cache can't see across a separate `docker build` pulling
# a same-host image that was never pushed to a registry.
FROM mirror.gcr.io/library/debian:trixie AS sdk
RUN apt-get update && apt-get install -y --no-install-recommends bash clang-19 lld-19 llvm-19 make ca-certificates curl unzip && rm -rf /var/lib/apt/lists/*
RUN curl --fail --location --retry 3 https://github.com/ps5-payload-dev/sdk/releases/download/v0.43/ps5-payload-sdk.zip -o /tmp/sdk.zip && echo 'a9cc9929f21b2b2c5d5b309f3bab4997067c45281c0622cf4838b1aecba66fcb  /tmp/sdk.zip' | sha256sum -c - && unzip -q /tmp/sdk.zip -d /opt && rm /tmp/sdk.zip
ENV PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
ENV LLVM_CONFIG=/usr/bin/llvm-config-19

FROM sdk
USER root
RUN apt-get update && apt-get install -y --no-install-recommends curl python3 cmake pkg-config autoconf automake libtool perl libcurl4-openssl-dev libmicrohttpd-dev libssl-dev zstd && rm -rf /var/lib/apt/lists/*
COPY tools/build-deps.sh /tmp/build-deps.sh
RUN apt-get update && apt-get install -y --no-install-recommends xz-utils && rm -rf /var/lib/apt/lists/*
RUN --mount=type=cache,target=/tmp/orbit-deps bash /tmp/build-deps.sh
RUN apt-get update && apt-get install -y --no-install-recommends clang-format-19 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
ENTRYPOINT ["make"]
CMD ["host"]
