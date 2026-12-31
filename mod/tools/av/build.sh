#!/bin/bash
# build.sh <work folder> - dcme_av.dll of the mod. Runs under WSL (bash and make that can start Windows programs), the work folder on a Windows disk (/mnt/c/...).
# FFmpeg as released, LGPL 2.1 or later (no --enable-gpl, no --enable-nonfree, no assembler), only MP4 / MOV with H.264 and AAC; over it dcme_av.cpp and dc_movie_av.inl of the mod.
# The compiler is the one of this package (mod/tools/llvm). The result: <work folder>/out/dcme_av.dll; it goes into data\ of the game.
set -e
A=$(cd "$(dirname "$0")" && pwd); M=$(cd "$A/../.." && pwd); V=9.1; W=${1:?build.sh <work folder on a Windows disk>}; mkdir -p "$W"; cd "$W"; W=$(pwd)
export DCME_LLVM="$M/tools/llvm/bin"; mkdir -p src b tmp out bin; cp "$A/tool.sh" tool.sh; chmod +x tool.sh; for n in cc ar ranlib; do ln -sf ../tool.sh bin/$n; done
[ -d src/ffmpeg-$V ] || tar xf "$A/ffmpeg-$V.tar.xz" -C src
export PATH=$W/bin:$PATH TMPDIR=../tmp; cd b
[ -f ffbuild/config.mak ] || ../src/ffmpeg-$V/configure --target-os=mingw32 --arch=x86_64 --enable-cross-compile --cc=cc --ar=ar --ranlib=ranlib --nm=/usr/bin/nm --disable-x86asm --disable-inline-asm --disable-autodetect \
  --disable-programs --disable-doc --disable-debug --disable-network --disable-everything --disable-avdevice --disable-avfilter --enable-static --disable-shared --enable-w32threads \
  --enable-protocol=file --enable-demuxer=mov --enable-decoder=h264,aac --enable-parser=h264,aac > configure.txt 2>&1 || { tail -30 configure.txt; exit 1; }
grep -i "license" configure.txt
make -j"$(nproc)" > make.txt 2>&1 || { grep -i "error" make.txt | head -20; exit 1; }
cd ..; cp "$M/src/runtime/dcme_av.cpp" "$M/src/runtime/dc_movie_av.inl" tmp/
cc -x c++ -std=c++17 -O2 -shared -static -s -Isrc/ffmpeg-$V -Ib tmp/dcme_av.cpp -x none b/libavformat/libavformat.a b/libavcodec/libavcodec.a b/libswscale/libswscale.a b/libswresample/libswresample.a \
  b/libavutil/libavutil.a -lbcrypt -lole32 -luser32 -lpsapi -lc++ -lunwind -o out/dcme_av.dll
ls -l out/dcme_av.dll
