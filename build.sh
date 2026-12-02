#!/bin/sh

/home/dwight/Qt/Tools/CMake/bin/cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_PREFIX_PATH=/home/dwight/Qt/6.12.1/gcc_64

/home/dwight/Qt/Tools/CMake/bin/cmake --build build --parallel
