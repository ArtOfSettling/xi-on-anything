#!/bin/bash
# Builds what the Android app uses to build the game on the phone
# (BuildActivity, build_android.py --split-game):
#
#   android-llvm/android/bin/llvm   LLVM 18's multi-call driver (clang, lld)
#   android-python/.../prefix       CPython 3.14 for Android (its own Android/ build)
#   android-python/capstone/build   capstone 5 (x86 only), the translator's disassembler
#
# All go in the toolchains folder (tools/paths.py). Needs ANDROID_HOME, cmake
# and ninja. Takes about an hour, mostly LLVM. Runs on macOS and Linux.
#
#   tools/build_android_phone_deps.sh [llvm|python|capstone ...]   (default: all three)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
B="$(python3 "$ROOT/tools/paths.py" toolchains)"
for t in android-llvm android-python; do
  python3 "$ROOT/tools/paths.py" toolchain $t >/dev/null
done
: "${ANDROID_HOME:?set ANDROID_HOME to the Android SDK}"
NDK="${ANDROID_NDK_HOME:-$ANDROID_HOME/ndk/27.0.12077973}"
API=28
LLVM_VER=18.1.8 PY_VER=3.14.7 CS_VER=5.0.9
JOBS="$(getconf _NPROCESSORS_ONLN)"
if [ $# -gt 0 ]; then WHAT=("$@"); else WHAT=(llvm python capstone); fi

# Phones with 16 KB pages load only libraries aligned for them.
ANDROID_CMAKE=(-DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake"
  -DANDROID_ABI=arm64-v8a "-DANDROID_PLATFORM=android-$API"
  -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON)

fetch() { # url dest-dir
  local name; name=$(basename "$1")
  mkdir -p "$2"
  if [ ! -f "$2/$name" ]; then
    curl -fL --retry 3 -o "$2/$name.part" "$1" >&2
    mv "$2/$name.part" "$2/$name"
  fi
  echo "$2/$name"
}

llvm() {
  local src="$B/android-llvm/src/llvm-project-$LLVM_VER.src"
  if [ ! -d "$src" ]; then
    tar -xf "$(fetch "https://github.com/llvm/llvm-project/releases/download/llvmorg-$LLVM_VER/llvm-project-$LLVM_VER.src.tar.xz" "$B/android-llvm/src")" -C "$B/android-llvm/src"
  fi
  # the build machine's tablegen tools first (build_ios_deps.sh shares them)
  local native="$B/android-llvm/native"
  if [ ! -x "$native/bin/clang-tblgen" ]; then
    cmake -G Ninja -S "$src/llvm" -B "$native" -DCMAKE_BUILD_TYPE=Release -DLLVM_ENABLE_PROJECTS=clang \
      -DLLVM_TARGETS_TO_BUILD=AArch64 -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF
    ninja -C "$native" llvm-tblgen clang-tblgen llvm-min-tblgen
  fi
  # One binary that picks clang or lld from the name it runs as. The phone
  # gives it the NDK's headers and builtins (the kit), so it needs none here.
  local out="$B/android-llvm/build"
  cmake -G Ninja -S "$src/llvm" -B "$out" "${ANDROID_CMAKE[@]}" -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DLLVM_ENABLE_PROJECTS="clang;lld" -DLLVM_TARGETS_TO_BUILD=AArch64 \
    -DLLVM_HOST_TRIPLE=aarch64-linux-android$API -DLLVM_DEFAULT_TARGET_TRIPLE=aarch64-linux-android$API \
    -DLLVM_TOOL_LLVM_DRIVER_BUILD=ON \
    -DLLVM_NATIVE_TOOL_DIR="$native/bin" -DLLVM_TABLEGEN="$native/bin/llvm-tblgen" -DCLANG_TABLEGEN="$native/bin/clang-tblgen" \
    -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_LIBXML2=OFF -DLLVM_ENABLE_TERMINFO=OFF \
    -DLLVM_ENABLE_LIBEDIT=OFF -DLLVM_ENABLE_THREADS=ON \
    -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_UTILS=OFF \
    -DLLVM_INCLUDE_DOCS=OFF -DCLANG_ENABLE_ARCMT=OFF -DCLANG_ENABLE_STATIC_ANALYZER=OFF -DCLANG_INCLUDE_TESTS=OFF \
    -DCLANG_INCLUDE_DOCS=OFF -DLLVM_ENABLE_BINDINGS=OFF
  ninja -C "$out" -j "$JOBS" llvm-driver
  mkdir -p "$B/android-llvm/android/bin"
  cp "$out/bin/llvm" "$B/android-llvm/android/bin/llvm"
}

python() {
  local src="$B/android-python/src/Python-$PY_VER"
  if [ ! -d "$src" ]; then
    tar -xf "$(fetch "https://www.python.org/ftp/python/$PY_VER/Python-$PY_VER.tgz" "$B/android-python/src")" -C "$B/android-python/src"
  fi
  # CPython's own Android build: a build-machine Python, then the phone's,
  # installed in cross-build/aarch64-linux-android/prefix. It installs the
  # NDK it wants itself.
  python3 "$src/Android/android.py" build build
  python3 "$src/Android/android.py" build aarch64-linux-android
  [ -f "$src/cross-build/aarch64-linux-android/prefix/lib/libpython3.14.so" ] ||
    { echo "CPython for Android did not build" >&2; exit 1; }
}

capstone() {
  local src="$B/android-python/capstone/capstone-$CS_VER"
  if [ ! -d "$src" ]; then
    tar -xf "$(fetch "https://files.pythonhosted.org/packages/source/c/capstone/capstone-$CS_VER.tar.gz" "$B/android-python/capstone")" -C "$B/android-python/capstone"
  fi
  local out="$B/android-python/capstone/build"
  cmake -G Ninja -S "$src/src" -B "$out" "${ANDROID_CMAKE[@]}" -DCMAKE_BUILD_TYPE=Release \
    -DCAPSTONE_ARCHITECTURE_DEFAULT=OFF -DCAPSTONE_X86_SUPPORT=ON -DBUILD_SHARED_LIBS=ON -DBUILD_STATIC_LIBS=OFF \
    -DCAPSTONE_BUILD_TESTS=OFF -DCAPSTONE_BUILD_CSTOOL=OFF
  ninja -C "$out"
}

for w in "${WHAT[@]}"; do "$w"; done
