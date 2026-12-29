#!/usr/bin/env bash
# Build SAGrafik ARM64 menggunakan Android NDK resmi.
set -euo pipefail
cd "$(dirname "$0")"
API="${ANDROID_API:-24}"
HOST_TAG="${ANDROID_NDK_HOST_TAG:-linux-x86_64}"
NDK="${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}"
if [[ -z "$NDK" || ! -d "$NDK/toolchains/llvm/prebuilt/$HOST_TAG" ]]; then
  echo "ERROR: set ANDROID_NDK_HOME ke folder Android NDK." >&2
  exit 1
fi
TC="$NDK/toolchains/llvm/prebuilt/$HOST_TAG/bin"
CXX="$TC/aarch64-linux-android${API}-clang++"
mkdir -p build/obj
FLAGS=(-fPIC -O2 -std=c++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics -fvisibility=hidden -Wall -Wextra)
for f in gfx config main; do
  "$CXX" "${FLAGS[@]}" -c "src/$f.cpp" -o "build/obj/$f.o"
done
"$CXX" -shared build/obj/*.o -Wl,-soname,libSAGrafik.so \
  -Wl,-z,defs -Wl,-z,now -Wl,-z,relro -Wl,-z,max-page-size=16384 \
  -Wl,--hash-style=both -llog -lEGL -lGLESv2 -ldl -o build/libSAGrafik.so
"$TC/llvm-strip" --strip-unneeded build/libSAGrafik.so
file build/libSAGrafik.so
