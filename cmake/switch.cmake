# SPDX-License-Identifier: GPL-3.0-or-later
# Nintendo Switch (libnx + deko3d) build rules, modeled on cmake/linux.cmake.
if(DEFINED ENV{DEVKITPRO})
  set(DEVKITPRO "$ENV{DEVKITPRO}")
else()
  set(DEVKITPRO "/opt/devkitpro")
endif()
set(NX_ROOT "${DEVKITPRO}/libnx")
set(DKP_A64 "${DEVKITPRO}/devkitA64")
set(NX_ELF2NRO "${DEVKITPRO}/tools/bin/elf2nro")
set(NX_NACPTOOL "${DEVKITPRO}/tools/bin/nacptool")
set(NX_UAM "${DEVKITPRO}/tools/bin/uam")
set(RA2_SWITCH_ZLIB "${DEVKITPRO}/portlibs/switch/lib/libz.a")
if(NOT EXISTS "${RA2_SWITCH_ZLIB}" OR NOT EXISTS "${DEVKITPRO}/portlibs/switch/include/zlib.h")
  message(FATAL_ERROR "The Switch asset reader requires switch-zlib. Install it with devkitPro's package manager.")
endif()

# Compile Switch deko3d GLSL shaders with uam and embed them as C byte arrays.
set(_sw_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/switch_shaders")
file(MAKE_DIRECTORY "${_sw_shader_dir}")
function(ra2_switch_compile_shader glsl_path stage symbol_name out_hdr)
  get_filename_component(_base "${glsl_path}" NAME_WE)
  set(_dksh "${_sw_shader_dir}/${_base}.dksh")
  set(_hdr  "${_sw_shader_dir}/${_base}_dksh.h")
  add_custom_command(
    OUTPUT "${_dksh}" "${_hdr}"
    COMMAND "${NX_UAM}" -s "${stage}" -o "${_dksh}" "${glsl_path}"
    COMMAND "${Python3_EXECUTABLE}" -c
      "import pathlib,sys; b=pathlib.Path(sys.argv[1]).read_bytes(); arr=','.join(str(x) for x in b); pathlib.Path(sys.argv[2]).write_text(f'#pragma once\\n#include <stddef.h>\\n#include <stdint.h>\\nalignas(256) static const uint8_t {sys.argv[3]}[{len(b)}] = {{{arr}}};\\nstatic const size_t {sys.argv[3]}_size = {len(b)};\\n')"
      "${_dksh}" "${_hdr}" "${symbol_name}"
    DEPENDS "${glsl_path}"
    COMMENT "Compiling deko3d shader ${_base} (${stage})"
    VERBATIM)
  set(${out_hdr} "${_hdr}" PARENT_SCOPE)
endfunction()

ra2_switch_compile_shader("${CMAKE_CURRENT_SOURCE_DIR}/platform/switch/shaders/present_vsh.glsl" vert present_vsh_dksh RA2_SWITCH_PRESENT_VSH_H)
ra2_switch_compile_shader("${CMAKE_CURRENT_SOURCE_DIR}/platform/switch/shaders/present_fsh.glsl" frag present_fsh_dksh RA2_SWITCH_PRESENT_FSH_H)
add_custom_target(ra2_switch_shaders DEPENDS "${RA2_SWITCH_PRESENT_VSH_H}" "${RA2_SWITCH_PRESENT_FSH_H}")

set(RA2_LLVM_MINGW "$ENV{RA2_LLVM_MINGW}" CACHE PATH "Extracted llvm-mingw release folder (Win32 headers)")
if(RA2_LLVM_MINGW)
  set(ENV{RA2_LLVM_MINGW} "${RA2_LLVM_MINGW}")
endif()

# Drop leading Mach-O underscores from __asm__ labels for ELF (same as Linux).
function(ra2_switch_elf_sources out_var)
  set(compiled "")
  foreach(source IN LISTS ARGN)
    if(NOT source MATCHES "\\.cpp$")
      list(APPEND compiled "${source}")
      continue()
    endif()
    # Generated sources can live outside the checkout. Keep their transformed
    # copies under coff/ even when the path from the source tree starts with ../.
    cmake_path(IS_PREFIX CMAKE_CURRENT_BINARY_DIR "${source}" NORMALIZE generated)
    if(generated)
      file(RELATIVE_PATH relative "${CMAKE_CURRENT_BINARY_DIR}" "${source}")
      set(relative "generated/${relative}")
    else()
      file(RELATIVE_PATH relative "${CMAKE_CURRENT_SOURCE_DIR}" "${source}")
    endif()
    set(copy "${CMAKE_CURRENT_BINARY_DIR}/coff/${relative}")
    add_custom_command(OUTPUT "${copy}"
      COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tools/coff_asm_labels.py" "${source}" "${copy}"
      DEPENDS "${source}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/coff_asm_labels.py"
      VERBATIM)
    list(APPEND compiled "${copy}")
  endforeach()
  set(${out_var} "${compiled}" PARENT_SCOPE)
endfunction()

# Static system libraries whose defined symbols link_closure.py must treat as system exports.
file(GLOB _dkp_gcc_libdirs "${DKP_A64}/lib/gcc/aarch64-none-elf/*")
list(GET _dkp_gcc_libdirs 0 _dkp_gcc_libdir)
set(RA2_SWITCH_SYSTEM_LIBS
  "${DKP_A64}/aarch64-none-elf/lib/libc.a"
  "${DKP_A64}/aarch64-none-elf/lib/libm.a"
  "${DKP_A64}/aarch64-none-elf/lib/libsysbase.a"
  "${DKP_A64}/aarch64-none-elf/lib/libpthread.a"
  "${DKP_A64}/aarch64-none-elf/lib/libstdc++.a"
  "${DKP_A64}/aarch64-none-elf/lib/libsupc++.a"
  "${_dkp_gcc_libdir}/libgcc.a"
  "${NX_ROOT}/lib/libnx.a"
  "${NX_ROOT}/lib/libdeko3d.a"
  "${RA2_SWITCH_ZLIB}"
)

# Link RA2 ELF for Switch:
# - --allow-multiple-definition keeps first unit definition (VC6 COMDAT duplicates)
# - -Wl,@alias_list applies --defsym=<alias>=<target> from link_closure.py
# - --no-gc-sections keeps rb_init_func (deferred VC6 static initializers) intact
function(ra2_switch_game_link target alias_list)
  set_target_properties(${target} PROPERTIES SUFFIX ".elf")
  target_link_options(${target} PRIVATE
    "LINKER:--allow-multiple-definition"
    "LINKER:--no-gc-sections"
    "-Wl,@${alias_list}"
  )
  target_link_libraries(${target} PRIVATE deko3d nx m "${RA2_SWITCH_ZLIB}")
endfunction()

# Package ELF -> NRO with NACP metadata.
function(ra2_switch_add_nro target name author version)
  set(nacp "${CMAKE_CURRENT_BINARY_DIR}/${target}.nacp")
  set(nro "${CMAKE_CURRENT_BINARY_DIR}/${target}.nro")
  set(icon "${NX_ROOT}/default_icon.jpg")
  add_custom_command(
    OUTPUT "${nacp}"
    COMMAND "${NX_NACPTOOL}" --create "${name}" "${author}" "${version}" "${nacp}"
    VERBATIM)
  add_custom_command(
    OUTPUT "${nro}"
    COMMAND "${NX_ELF2NRO}" "$<TARGET_FILE:${target}>" "${nro}" "--icon=${icon}" "--nacp=${nacp}"
    DEPENDS ${target} "${nacp}"
    COMMENT "Packaging ${target}.nro"
    VERBATIM)
  add_custom_target(${target}-nro ALL DEPENDS "${nro}")
endfunction()
