set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(ARM_SYSROOT "" CACHE PATH "Path to the ARM sysroot")
set(PI_SYSROOT "/opt/pi-sysroot" CACHE PATH "Path to the Raspberry Pi sysroot")
if(NOT ARM_SYSROOT STREQUAL "")
    set(PI_SYSROOT "${ARM_SYSROOT}" CACHE PATH "Path to the Raspberry Pi sysroot" FORCE)
endif()
set(ARM_SYSROOT "${PI_SYSROOT}" CACHE PATH "Path to the ARM sysroot" FORCE)

set(CMAKE_SYSROOT "${PI_SYSROOT}")

set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)

set(PI_MULTIARCH_LIBDIR "${PI_SYSROOT}/lib/aarch64-linux-gnu")
set(PI_MULTIARCH_USR_LIBDIR "${PI_SYSROOT}/usr/lib/aarch64-linux-gnu")
set(PI_MULTIARCH_INCLUDEDIR "${PI_SYSROOT}/usr/include/aarch64-linux-gnu")

set(ENV{PKG_CONFIG_DIR} "")
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${PI_SYSROOT}")
set(ENV{PKG_CONFIG_LIBDIR}
    "${PI_SYSROOT}/usr/lib/aarch64-linux-gnu/pkgconfig:${PI_SYSROOT}/usr/lib/pkgconfig:${PI_SYSROOT}/usr/share/pkgconfig:${PI_SYSROOT}/lib/aarch64-linux-gnu/pkgconfig:${PI_SYSROOT}/lib/pkgconfig")

set(CMAKE_FIND_ROOT_PATH "${PI_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

set(CMAKE_IGNORE_PATH /usr/include /usr/local/include /usr/lib /usr/local/lib)

string(APPEND CMAKE_EXE_LINKER_FLAGS_INIT " -L${PI_MULTIARCH_LIBDIR} -L${PI_MULTIARCH_USR_LIBDIR}")
string(APPEND CMAKE_SHARED_LINKER_FLAGS_INIT " -L${PI_MULTIARCH_LIBDIR} -L${PI_MULTIARCH_USR_LIBDIR}")
string(APPEND CMAKE_MODULE_LINKER_FLAGS_INIT " -L${PI_MULTIARCH_LIBDIR} -L${PI_MULTIARCH_USR_LIBDIR}")
string(APPEND CMAKE_EXE_LINKER_FLAGS_INIT " -Wl,-rpath-link,${PI_MULTIARCH_LIBDIR} -Wl,-rpath-link,${PI_MULTIARCH_USR_LIBDIR}")
string(APPEND CMAKE_SHARED_LINKER_FLAGS_INIT " -Wl,-rpath-link,${PI_MULTIARCH_LIBDIR} -Wl,-rpath-link,${PI_MULTIARCH_USR_LIBDIR}")
string(APPEND CMAKE_MODULE_LINKER_FLAGS_INIT " -Wl,-rpath-link,${PI_MULTIARCH_LIBDIR} -Wl,-rpath-link,${PI_MULTIARCH_USR_LIBDIR}")
# The cross compiler supplies a matched set of glibc headers. Do not prepend
# the synced system's multiarch headers: doing so can combine one compiler's
# pthread.h with another compiler's bits/ directory.
