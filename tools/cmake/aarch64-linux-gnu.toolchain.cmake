# PATCH 0016 (fork build-system): native aarch64-linux builds use the system
# compiler directly. Upstream's cross toolchain assumes an x86_64 build host; on a
# native aarch64-linux host (ARM64 Linux machines, ARM cloud instances, Apple-Silicon
# Linux VMs) the prebuilt cross toolchain is unnecessary and its host check fatal.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    # Native compilation: no cross toolchain needed. Statically link libgcc/libstdc++
    # for the same distribution portability the upstream toolchains provide.
    set(CMAKE_EXE_LINKER_FLAGS_INIT "-Xlinker --exclude-libs=libgcc.a,libstdc++.a -static-libgcc -static-libstdc++")
    set(CMAKE_SHARED_LINKER_FLAGS_INIT "-Xlinker --exclude-libs=libgcc.a,libstdc++.a -static-libgcc -static-libstdc++")
    set(CMAKE_MODULE_LINKER_FLAGS_INIT "-Xlinker --exclude-libs=libgcc.a,libstdc++.a -static-libgcc -static-libstdc++")
    set(REALM_LINUX_TOOLCHAIN ON)
    return()
endif()

set(_TRIPLET "aarch64-unknown-linux-gnu")
set(_TOOLCHAIN_MD5 a3a14d87f98904c2558b43bbd310f337)
include("${CMAKE_CURRENT_LIST_DIR}/linux.toolchain.base.cmake")
