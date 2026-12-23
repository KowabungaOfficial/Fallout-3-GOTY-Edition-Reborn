#!/bin/sh
# Downloads the libraries the build uses into deps/: Dear ImGui 1.91.9b (MIT), MinHook (BSD 2-clause), SDL 3.4.22 (zlib),
# libogg 1.3.5 and libvorbis 1.3.7 (both BSD 3-clause).
set -e
cd "$(dirname "$0")"; mkdir -p deps; cd deps
if [ ! -f imgui/imgui.cpp ]; then
  git clone -q --branch v1.91.9b --depth 1 https://github.com/ocornut/imgui.git imgui
fi
if [ ! -f minhook/src/hook.c ]; then
  git clone -q https://github.com/TsudaKageyu/minhook.git minhook
  git -C minhook checkout -q 6c159f4e551edaff1bc00b4dd267fa53bfabca74
fi
# SDL 3 has no ready-made static library for MinGW, so its source is built here (needs cmake and ninja): only the
# controller part of it, without sound, video and the rest.
if [ ! -f sdl3/lib/libSDL3.a ]; then
  V=3.4.22
  curl -sSL -o sdl.tar.gz https://github.com/libsdl-org/SDL/releases/download/release-$V/SDL3-$V.tar.gz
  echo "60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427  sdl.tar.gz" | sha256sum -c -
  tar xzf sdl.tar.gz && rm sdl.tar.gz
  cmake -S SDL3-$V -B SDL3-$V/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$(pwd)/sdl3" \
    -DCMAKE_TOOLCHAIN_FILE="$(pwd)/SDL3-$V/build-scripts/cmake-toolchain-mingw64-i686.cmake" \
    -DCMAKE_C_FLAGS="-mincoming-stack-boundary=2 -msse2" \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF -DSDL_AUDIO=OFF -DSDL_VIDEO=OFF -DSDL_GPU=OFF \
    -DSDL_RENDER=OFF -DSDL_CAMERA=OFF -DSDL_SENSOR=OFF -DSDL_DIALOG=OFF -DSDL_TRAY=OFF -DSDL_POWER=OFF
  cmake --build SDL3-$V/build && cmake --install SDL3-$V/build && rm -r SDL3-$V
fi
[ -f ogg/src/framing.c ] || git clone -q --branch v1.3.5 --depth 1 https://github.com/xiph/ogg.git ogg
[ -f vorbis/lib/vorbisfile.c ] || git clone -q --branch v1.3.7 --depth 1 https://github.com/xiph/vorbis.git vorbis
# zlib-ng (zlib license), a static library
if [ ! -f zlibng/lib/libz-ng.a ]; then
  git clone -q --branch 2.3.3 --depth 1 https://github.com/zlib-ng/zlib-ng.git zlibng-src
  printf 'set(CMAKE_SYSTEM_NAME Windows)\nset(CMAKE_SYSTEM_PROCESSOR i686)\nset(CMAKE_C_COMPILER i686-w64-mingw32-gcc)\nset(CMAKE_RC_COMPILER i686-w64-mingw32-windres)\n' > zlibng-src/mingw.cmake
  cmake -S zlibng-src -B zlibng-src/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$(pwd)/zlibng-src/mingw.cmake" -DBUILD_SHARED_LIBS=OFF -DZLIB_COMPAT=OFF \
    -DZLIB_ENABLE_TESTS=OFF -DBUILD_TESTING=OFF -DWITH_GTEST=OFF -DWITH_GZFILEOP=OFF -DCMAKE_C_FLAGS="-mincoming-stack-boundary=2 -mstackrealign"
  cmake --build zlibng-src/build && mkdir -p zlibng/lib zlibng/include
  cp zlibng-src/build/libz-ng.a zlibng/lib/ && cp zlibng-src/build/zlib-ng.h zlibng-src/build/zconf-ng.h zlibng-src/build/zlib_name_mangling-ng.h zlibng/include/ && rm -r zlibng-src
fi
echo "deps ready"
