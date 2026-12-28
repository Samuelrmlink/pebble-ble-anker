# Direct CMake build against an OrlovSA/PebbleOS wristla/ble-central SDK tree.
# Example:
#   cmake -S cmake/wristla -B build-cmake -G Ninja -DPebbleSDK_DIR=/path/to/PebbleOS/build/sdk/cmake
#   cmake --build build-cmake

cmake_minimum_required(VERSION 3.20)

find_package(PebbleSDK REQUIRED HINTS $ENV{PEBBLE_SDK})

project(pebble_anker_solix C)

set(APP_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")

file(GLOB APP_C_SOURCES
  "${APP_ROOT}/src/c/*.c"
  "${APP_ROOT}/src/c/crypto/*.c"
)

pebble_app(SOURCES ${APP_C_SOURCES})
target_include_directories(app INTERFACE
  "${APP_ROOT}/src/c"
  "${APP_ROOT}/src/c/crypto"
  "${APP_ROOT}/src/c/sdk_compat"
)
