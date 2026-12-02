#!/usr/bin/env bash
#
# mayhem/build.sh — build Hippy's engine-independent C++ core (modules/footstone, dom,
# devtools FrameCodec and CDP
# DomainDispatch) for Linux and link the fuzz harnesses + the known-answer self-test.
#
# Upstream's CMake only supports Android/iOS/OHOS (modules/footstone/CMakeLists.txt FATAL_ERRORs
# elsewhere), so the same source lists are compiled directly here. Two Linux adaptations, both
# additive: `-std=c++20` (string_view.cc's libstdc++ branch only compiles with char8_t) and a
# forced-include prelude (mayhem/prelude.h) for the std headers upstream gets transitively from
# libc++. Platform files: the iOS logging.cc (plain C++/syslog) and the Android worker_impl.cc
# (pthread_setname_np(pthread_self(), ...)). Layout engine: Taitank 1.0.6 from
# /opt/toolchains/deps (built by mayhem/Dockerfile, upstream's default LAYOUT_ENGINE); the devtools
# headers nlohmann/json 3.10.5 and websocketpp (base64 only) from /opt/toolchains/deps too.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${AR:=llvm-ar}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
: "${TAITANK_DIR:=/opt/toolchains/deps/taitank-1.0.6}"
: "${JSON_DIR:=/opt/toolchains/deps/nlohmann_json-3.10.5}"
: "${WSPP_DIR:=/opt/toolchains/deps/websocketpp-develop}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
B="$SRC/mayhem/build"     # gitignored (mayhem/.gitignore)
OUT="$SRC/mayhem/out"     # gitignored; fuzz + standalone + selftest binaries
mkdir -p "$B" "$OUT"

FOOTSTONE=(base_timer cv_driver deserializer hippy_value idle_task idle_timer log_settings
           log_settings_state one_shot_timer repeating_timer serializer string_utils task
           task_runner string_view worker worker_manager)
SOURCES=()
for f in "${FOOTSTONE[@]}"; do SOURCES+=("modules/footstone/src/$f.cc"); done
SOURCES+=(modules/footstone/src/platform/ios/logging.cc
          modules/footstone/src/platform/adr/worker_impl.cc)
SOURCES+=(dom/src/dom/animation/animation.cc dom/src/dom/animation/animation_manager.cc
          dom/src/dom/animation/animation_math.cc dom/src/dom/animation/animation_set.cc
          dom/src/dom/animation/cubic_bezier_animation.cc dom/src/dom/tools/tools.cc
          dom/src/dom/diff_utils.cc dom/src/dom/dom_argument.cc dom/src/dom/dom_event.cc
          dom/src/dom/dom_listener.cc dom/src/dom/dom_manager.cc dom/src/dom/dom_node.cc
          dom/src/dom/layer_optimized_render_manager.cc dom/src/dom/layout_node.cc
          dom/src/dom/root_node.cc dom/src/dom/scene.cc dom/src/dom/scene_builder.cc
          dom/src/dom/taitank_layout_node.cc
          devtools/devtools-backend/src/tunnel/tcp/frame_codec.cc)
# devtools-backend CDP/TDF dispatch: the domains, their request parsers, models and adapter
# data types (devtools-backend/CMakeLists.txt SOURCE_SET minus the socket/tunnel transport,
# DevtoolsBackendService and the OHOS JSH glue, which need a live connection or a JS engine).
while IFS= read -r f; do SOURCES+=("$f"); done < <(
  find devtools/devtools-backend/src/module devtools/devtools-backend/src/api/adapter \
       devtools/devtools-backend/src/api/notification -name '*.cc' | LC_ALL=C sort)

INCLUDES=(-I"$SRC/modules/footstone" -I"$SRC/modules/footstone/include" -I"$SRC/dom/include"
          -I"$SRC/devtools/devtools-backend/include" -I"$TAITANK_DIR/include"
          -I"$JSON_DIR/src/single_include" -I"$WSPP_DIR/src")
COMMON=(-std=c++20 -include "$SRC/mayhem/prelude.h" -DLAYOUT_ENGINE_TAITANK -Wno-deprecated-declarations
        -DJSON_NOEXCEPTION -D_WEBSOCKETPP_NO_EXCEPTIONS_
        "${INCLUDES[@]}")

# devtools-backend is C++17 upstream (CMAKE_CXX_STANDARD 17), and its headers do not compile as
# C++20 with libstdc++ (update_dom_node_metas.h builds a std::vector of a still-incomplete type in
# an inline constructor), so its sources and the harness including them get -std=c++17 (last wins).
STD17=-std=c++17

# compile_lib <objdir> <libpath> <flags...>: every source -> one static library.
compile_lib() {
  local objdir="$1" lib="$2"; shift 2
  mkdir -p "$objdir"
  printf '%s\n' "${SOURCES[@]}" | xargs -P "$MAYHEM_JOBS" -I{} bash -c '
    set -e; src="$1"; shift; obj="'"$objdir"'/$(echo "$src" | tr / _).o"
    std=; case "$src" in devtools/devtools-backend/src/module/*|devtools/devtools-backend/src/api/*) std='"$STD17"';; esac
    '"$CXX"' "$@" $std -c "'"$SRC"'/$src" -o "$obj"' _ {} "$@"
  rm -f "$lib"
  "$AR" rcs "$lib" "$objdir"/*.o
}

# 1) The project, instrumented (ASan+UBSan halting, SanCov, DWARF 3).
# shellcheck disable=SC2086
FUZZ_FLAGS=($SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link)
compile_lib "$B/fuzz" "$B/libhippy_fuzz.a" "${COMMON[@]}" "${FUZZ_FLAGS[@]}"

# 2) Harnesses: libFuzzer binary + standalone reproducer each.
# shellcheck disable=SC2086
"$CXX" $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/lsan_off.cc" -o "$B/lsan_off.o"
# shellcheck disable=SC2086
"$CC" $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$B/standalone_main.o"
TAITANK_LIB="$TAITANK_DIR/lib/libtaitank.a"
for h in fuzz_deserializer fuzz_dom_argument fuzz_dom_ops fuzz_frame_codec fuzz_string_view \
         fuzz_domain_dispatch; do
  std=; [ "$h" != fuzz_domain_dispatch ] || std=$STD17
  # shellcheck disable=SC2086
  "$CXX" "${COMMON[@]}" "${FUZZ_FLAGS[@]}" $std -c "$SRC/mayhem/harnesses/$h.cc" -o "$B/$h.o"
  # shellcheck disable=SC2086
  "$CXX" $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$B/$h.o" "$B/lsan_off.o" \
    "$B/libhippy_fuzz.a" "$TAITANK_LIB" -lpthread -lm -o "$OUT/$h"
  # shellcheck disable=SC2086
  "$CXX" $SANITIZER_FLAGS $DEBUG_FLAGS "$B/standalone_main.o" "$B/$h.o" "$B/lsan_off.o" \
    "$B/libhippy_fuzz.a" "$TAITANK_LIB" -lpthread -lm -o "$OUT/$h-standalone"
done

# 3) Self-test (functional oracle) with normal flags, separate objects.
# shellcheck disable=SC2086
compile_lib "$B/test" "$B/libhippy_test.a" "${COMMON[@]}" -O1 $COVERAGE_FLAGS
# shellcheck disable=SC2086
"$CXX" "${COMMON[@]}" -O1 $COVERAGE_FLAGS "$SRC/mayhem/selftest/selftest.cc" \
  "$B/libhippy_test.a" "$TAITANK_LIB" -lpthread -lm -o "$OUT/selftest"
echo "build.sh: done"
