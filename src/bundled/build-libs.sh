#!/bin/bash
# Build from a clean checkout on Linux or WSL.
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$src/../../build"
cd "$src/../../build"
out="$PWD/out"
mkdir -p "$out"
fetch() {
    if [ ! -f "$1" ]; then curl -fLSs "$2" -o "$1"; fi
    echo "$3  $1" | sha256sum -c -
}
fetch ffmpeg-7.1.6.tar.xz https://ffmpeg.org/releases/ffmpeg-7.1.6.tar.xz d1406dea139dba8b99409d78222272fe25fe30cc5dad7e11c70874f45e4ed17f
fetch zig-linux.tar.xz https://ziglang.org/download/0.13.0/zig-linux-x86_64-0.13.0.tar.xz d45312e61ebcc48032b77bc4cf7fd6915c11fa16e4aad116b66c9468211230ea
work=$(mktemp -d "$HOME/snurk-XXXXXXXX")
if [ "${KEEP_BUILD:-0}" = 1 ]; then
    echo "$work" > "$out/workdir"
else
trap 'rm -rf -- "$work"' EXIT
fi
export ZIG_GLOBAL_CACHE_DIR="$work/cache"
tar -xf zig-linux.tar.xz
ln -s "$PWD/zig-linux-x86_64-0.13.0" "$work/"
tar -C "$work" -xf ffmpeg-7.1.6.tar.xz
cd "$work/ffmpeg-7.1.6"
for f in cc-ce configure-ce math-ce; do tr -d '\r' < "$src/$f" > "$f"; done
chmod +x cc-ce
python3 "$src/transform_tables.py"
bash configure-ce
bash math-ce
./cc-ce -O2 -I. -c "$src/ffdecode.c" -o ffdecode.o
cp libavcodec/libavcodec.a libavutil/libavutil.a libm-ce.a ffdecode.o config.h config_components.h "$out/"
# The compiler also caches a runtime for configure probes with different flags.
# Build a single matching runtime in a clean cache using the actual CE flags.
echo 'int main(void){return 0;}' > probe.c
ZIG_GLOBAL_CACHE_DIR="$work/runtime" ./cc-ce -nostdlib probe.c -o probe
cp "$work"/runtime/o/*/libcompiler_rt.a "$out/libcompiler_rt.a"
cp COPYING.LGPLv2.1 "$out/FFmpeg-LICENSE"
cp ../zig-linux-x86_64-0.13.0/lib/libc/musl/COPYRIGHT "$out/musl-COPYRIGHT"
