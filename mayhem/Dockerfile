# syntax=docker/dockerfile:1.7
#
# Commit image for Tencent/Hippy's engine-independent C++ core (footstone, dom, devtools FrameCodec).
#   DOCKER_BUILDKIT=1 docker build -f mayhem/Dockerfile --build-arg COMMIT=$(git rev-parse HEAD) -t hippy .
FROM ghcr.io/savantenvs/base:20261023

ARG COMMIT
ARG REPO_URL
ARG SOURCE_DATE_EPOCH
ARG SANITIZER_FLAGS
ARG COVERAGE_FLAGS=
ARG MAYHEM_JOBS=

# Taitank 1.0.6 — the layout engine dom/CMakeLists.txt fetches by default (LAYOUT_ENGINE=Taitank)
# from Hippy's infra package mirror. Pinned by sha256, built once, uninstrumented, DWARF 3,
# static only (SPEC §6.2 item 19). Taitank's own CMake uses -fno-rtti; RTTI is kept here because UBSan's vptr check in the instrumented dom code needs Taitank's typeinfo.
USER root
ARG TAITANK_VER=1.0.6
ARG TAITANK_SHA256=d538cf1ba8bb8e627d0448d1d891b3a9cc3e8ba1beea71a4625f2b49877b288a
RUN d=/opt/toolchains/deps/taitank-${TAITANK_VER} && mkdir -p "$d/src" "$d/include" "$d/lib" /tmp/dep-build \
 && curl -fsSL -o /tmp/dep.tgz \
      "https://infra-packages.openhippy.com/hippy/dom/third_party/taitank/${TAITANK_VER}/git-repo.tar.gz" \
 && echo "${TAITANK_SHA256}  /tmp/dep.tgz" | sha256sum -c - \
 && tar -xzf /tmp/dep.tgz --strip-components=1 -C "$d/src" && rm -rf "$d/src/.git" \
 && cd /tmp/dep-build \
 && for f in "$d"/src/src/*.cc; do \
      clang++ -std=c++11 -O2 -g -gdwarf-3 -fPIC -c "$f" -o "$(basename "$f" .cc).o" || exit 1; done \
 && llvm-ar rcs "$d/lib/libtaitank.a" ./*.o \
 && cp "$d"/src/src/*.h "$d/include/" \
 && cd / && rm -rf /tmp/dep-build /tmp/dep.tgz && chmod -R a+rX,go-w "$d"

# devtools-backend's header-only deps, from the same mirror devtools-backend/CMakeLists.txt uses
# (InfraPackage_Add json 3.10.5 and websocketpp "develop"; only base64.hpp of the latter is used).
# Pinned by sha256; headers only, so nothing is compiled here (SPEC §6.2 item 19).
ARG JSON_VER=3.10.5
ARG JSON_SHA256=344be97b757a36c5b180f1c8162f6c5f6ebd760b117f6e64b77866e97b217280
ARG WSPP_SHA256=323de8aa4ebb02ee7f289d003195735c457e85b677a73402f5c57e99013f0628
RUN m=https://infra-packages.openhippy.com/hippy/devtools/backend/third_party \
 && d=/opt/toolchains/deps/nlohmann_json-${JSON_VER} && mkdir -p "$d/src" \
 && curl -fsSL -o /tmp/json.txz "$m/json/${JSON_VER}/json.tar.xz" \
 && echo "${JSON_SHA256}  /tmp/json.txz" | sha256sum -c - \
 && tar -xJf /tmp/json.txz --strip-components=1 -C "$d/src" && rm /tmp/json.txz \
 && w=/opt/toolchains/deps/websocketpp-develop && mkdir -p "$w/src" \
 && curl -fsSL -o /tmp/wspp.tgz "$m/websocketpp/develop/git-repo.tgz" \
 && echo "${WSPP_SHA256}  /tmp/wspp.tgz" | sha256sum -c - \
 && tar -xzf /tmp/wspp.tgz -C "$w/src" && rm -rf /tmp/wspp.tgz "$w/src/.git" \
 && chmod -R a+rX,go-w "$d" "$w"

USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

RUN if [ -x /opt/mayhem/ccache/prefill ]; then /opt/mayhem/ccache/prefill bash mayhem/build.sh; \
    else bash mayhem/build.sh; fi

RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem
