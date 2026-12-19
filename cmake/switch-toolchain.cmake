# SPDX-License-Identifier: GPL-3.0-or-later
# CMake toolchain file for Nintendo Switch (devkitA64 + libnx + deko3d + Clang VC6 unit dispatcher).
set(CMAKE_SYSTEM_NAME NintendoSwitch)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(NINTENDO_SWITCH TRUE)
set(RA2_SWITCH ON CACHE BOOL "Build for Nintendo Switch (libnx + deko3d)" FORCE)

if(DEFINED ENV{DEVKITPRO})
  set(DEVKITPRO "$ENV{DEVKITPRO}")
else()
  set(DEVKITPRO "/opt/devkitpro")
endif()
set(DEVKITPRO "${DEVKITPRO}" CACHE PATH "devkitPro root")
set(NX_ROOT "${DEVKITPRO}/libnx")
set(DKP_A64 "${DEVKITPRO}/devkitA64")

set(CMAKE_C_COMPILER "${DKP_A64}/bin/aarch64-none-elf-gcc" CACHE FILEPATH "")
set(CMAKE_CXX_COMPILER "${CMAKE_CURRENT_LIST_DIR}/../platform/switch/switch_cxx_wrapper.sh" CACHE FILEPATH "")
set(CMAKE_ASM_COMPILER "${DKP_A64}/bin/aarch64-none-elf-gcc" CACHE FILEPATH "")
set(CMAKE_AR "${DKP_A64}/bin/aarch64-none-elf-ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "${DKP_A64}/bin/aarch64-none-elf-ranlib" CACHE FILEPATH "")
set(CMAKE_NM "${DKP_A64}/bin/aarch64-none-elf-nm" CACHE FILEPATH "")
set(CMAKE_STRIP "${DKP_A64}/bin/aarch64-none-elf-strip" CACHE FILEPATH "")
set(CMAKE_OBJCOPY "${DKP_A64}/bin/aarch64-none-elf-objcopy" CACHE FILEPATH "")

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(NX_ARCH_FLAGS "-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -ftls-model=local-exec -fPIE -fsigned-char -D__SWITCH__ -D_GNU_SOURCE")
set(CMAKE_C_FLAGS_INIT "${NX_ARCH_FLAGS} -isystem ${NX_ROOT}/include -isystem ${DEVKITPRO}/portlibs/switch/include")
set(CMAKE_CXX_FLAGS_INIT "${NX_ARCH_FLAGS} -isystem ${NX_ROOT}/include -isystem ${DEVKITPRO}/portlibs/switch/include")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -specs=${NX_ROOT}/switch.specs -L${NX_ROOT}/lib -L${DEVKITPRO}/portlibs/switch/lib")

set(CMAKE_FIND_ROOT_PATH "${DEVKITPRO}/portlibs/switch" "${NX_ROOT}" "${DKP_A64}/aarch64-none-elf")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
