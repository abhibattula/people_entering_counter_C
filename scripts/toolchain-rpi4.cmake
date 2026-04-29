set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CROSS arm-linux-gnueabihf)
set(CMAKE_C_COMPILER   ${CROSS}-gcc)
set(CMAKE_CXX_COMPILER ${CROSS}-g++)
set(CMAKE_AR           ${CROSS}-ar)
set(CMAKE_RANLIB       ${CROSS}-ranlib)
set(CMAKE_STRIP        ${CROSS}-strip)

# Sysroot — override with -DRPI_SYSROOT=/path if using a dedicated sysroot
if(DEFINED RPI_SYSROOT)
    set(CMAKE_SYSROOT ${RPI_SYSROOT})
    set(CMAKE_FIND_ROOT_PATH ${RPI_SYSROOT})
    set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
    set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
endif()

# ARMv7-A hard-float with NEON — targets Cortex-A72 (RPi 4)
add_compile_options(-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard)
add_link_options(-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard)
