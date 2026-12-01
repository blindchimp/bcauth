#!/bin/sh

/home/dwight/Qt/Tools/CMake/bin/cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_PREFIX_PATH=/home/dwight/Qt/6.12.1/gcc_64 \
  -DBCAUTH_CRYPTO8_DIR=/home/dwight/git/dwyco/bld/crypto8

/home/dwight/Qt/Tools/CMake/bin/cmake --build build --parallel
