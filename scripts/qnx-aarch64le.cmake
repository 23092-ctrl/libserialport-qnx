# Cross-compile for QNX 8.0 aarch64le (e.g. Raspberry Pi 4). Source the SDP environment first:
#   source ~/qnx800/qnxsdp-env.sh
#   cmake -B build-qnx -DCMAKE_TOOLCHAIN_FILE=cmake/qnx-aarch64le.cmake && cmake --build build-qnx
set(CMAKE_SYSTEM_NAME QNX)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER qcc)
set(CMAKE_C_COMPILER_TARGET gcc_ntoaarch64le)
set(CMAKE_C_FLAGS_INIT "-Vgcc_ntoaarch64le")
set(CMAKE_FIND_ROOT_PATH $ENV{QNX_TARGET})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
