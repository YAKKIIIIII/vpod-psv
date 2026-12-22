# Astro - design system and UI library for PlayStation Vita homebrew.
#
#   Desktop (iteration + specimens):  cmake -S . -B build -DASTRO_DESKTOP=ON && cmake --build build -j
#   Vita (gallery VPK):               cmake -S . -B build-vita && cmake --build build-vita -j
#
# Using Astro in an app: add_subdirectory(path/to/astro) and link `astro`. Ship assets/fonts in the
# VPK (see astro_add_assets below) and call as_app_init() with asset_root "app0:".
cmake_minimum_required(VERSION 3.16)

option(ASTRO_DESKTOP "Build for desktop (SDL2) instead of the Vita" OFF)
option(ASTRO_GALLERY "Build the gallery / specimen app" ON)
option(ASTRO_PSP_PREVIEW "Desktop build drawn at PSP size (480 x 272), to review the PSP look" OFF)

if(NOT ASTRO_DESKTOP AND NOT PSP AND NOT DEFINED CMAKE_TOOLCHAIN_FILE AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Set VITASDK, or configure with -DASTRO_DESKTOP=ON.")
  endif()
endif()

project(astro C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)

set(ASTRO_SRC
  ${CMAKE_CURRENT_SOURCE_DIR}/src/as_core.c
  ${CMAKE_CURRENT_SOURCE_DIR}/src/as_gfx_sdl.c
  ${CMAKE_CURRENT_SOURCE_DIR}/src/as_gfx_gu.c   # PSP only (empty elsewhere)
  ${CMAKE_CURRENT_SOURCE_DIR}/src/as_theme.c
  ${CMAKE_CURRENT_SOURCE_DIR}/src/as_palette.c
  ${CMAKE_CURRENT_SOURCE_DIR}/src/as_input.c
  ${CMAKE_CURRENT_SOURCE_DIR}/src/as_touch.c
  ${CMAKE_CURRENT_SOURCE_DIR}/src/as_icons.c
  ${CMAKE_CURRENT_SOURCE_DIR}/src/as_app.c)

# one file per component (see components.json for what each needs)
file(GLOB ASTRO_UI_SRC CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.c)
list(APPEND ASTRO_SRC ${ASTRO_UI_SRC})

add_library(astro STATIC ${ASTRO_SRC})
target_include_directories(astro PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
                                PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
set(ASTRO_ROOT ${CMAKE_CURRENT_SOURCE_DIR} CACHE INTERNAL "")
# nanosvg (vendored, unmodified) trips -Wsign-compare and a GCC maybe-uninitialized false positive; keep it quiet without touching the header
# stb is compiled static in as_gfx_sdl.c (so it never clashes with an app's own copy); its unused
# entry points would each warn
set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/src/as_gfx_sdl.c PROPERTIES COMPILE_OPTIONS "-Wno-unused-function")
set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/src/as_icons.c PROPERTIES COMPILE_OPTIONS
  "-Wno-sign-compare;$<$<C_COMPILER_ID:GNU>:-Wno-maybe-uninitialized>")

if(PSP)
  # PSP (pspdev): the 480 x 272 panel draws Astro's 960 x 544 layout at half size, straight to the
  # GE (as_gfx_gu.c under as_gfx_sdl.c; SDL is kept for events, threads and SDL_ttf)
  # libraries by name: the prebuilt freetype / harfbuzz CMake configs hardcode /usr/local/pspdev
  find_package(SDL2 REQUIRED)
  target_include_directories(astro PUBLIC $ENV{PSPDEV}/psp/include/SDL2)
  target_compile_options(astro PRIVATE -Wall -Wno-unused-parameter -Wno-format-truncation -Wno-missing-field-initializers)
  target_link_libraries(astro PUBLIC SDL2_ttf harfbuzz freetype png turbojpeg bz2 z SDL2::SDL2-static
    pspgu pspge pspdisplay pspctrl psppower psprtc psputility m)
elseif(ASTRO_DESKTOP)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2 SDL2_ttf)
  target_compile_options(astro PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
  target_link_libraries(astro PUBLIC PkgConfig::SDL2 m)
  if(ASTRO_PSP_PREVIEW)
    target_compile_definitions(astro PUBLIC ASTRO_PSP_PREVIEW)
  endif()
else()
  target_compile_options(astro PRIVATE -Wall -Wno-unused-parameter -Wno-format-truncation -fsigned-char)
  target_include_directories(astro PUBLIC $ENV{VITASDK}/arm-vita-eabi/include/SDL2)
  set(ASTRO_VITA_LIBS
    SDL2_ttf freetype harfbuzz png turbojpeg bz2 z SDL2
    SceDisplay_stub SceCtrl_stub SceTouch_stub SceMotion_stub SceAudio_stub SceAudioIn_stub
    SceGxm_stub SceSysmodule_stub ScePower_stub SceAppUtil_stub SceAppMgr_stub SceCommonDialog_stub
    SceRtc_stub SceHid_stub SceIme_stub SceIofilemgr_stub SceProcessmgr_stub SceKernelDmacMgr_stub
    m stdc++ -pthread CACHE INTERNAL "")
  target_link_libraries(astro PUBLIC ${ASTRO_VITA_LIBS})
endif()

# Appends the files a Astro app must ship (as "source dest" pairs) to a list variable.
function(astro_add_assets out_var)
  set(files ${${out_var}})
  foreach(w 400 500 600 700 800)
    list(APPEND files ${ASTRO_ROOT}/assets/fonts/Figtree-${w}.ttf assets/fonts/Figtree-${w}.ttf)
  endforeach()
  list(APPEND files ${ASTRO_ROOT}/assets/fonts/OFL-Figtree.txt assets/fonts/OFL-Figtree.txt)
  list(APPEND files ${ASTRO_ROOT}/LICENSE assets/LICENSE-Astro.txt)
  list(APPEND files ${ASTRO_ROOT}/THIRD_PARTY_NOTICES.md assets/THIRD_PARTY_NOTICES.md)
  file(GLOB_RECURSE icons RELATIVE ${ASTRO_ROOT} ${ASTRO_ROOT}/assets/icons/*)
  foreach(f ${icons})
    list(APPEND files ${ASTRO_ROOT}/${f} ${f})
  endforeach()
  set(${out_var} ${files} PARENT_SCOPE)
endfunction()

# Appends the CJK fallback faces (Noto Sans CJK, Regular + Bold, about 16 MB) to a list variable.
# Ship them when the app shows names it doesn't write itself (file names, tags): Chinese, Japanese,
# Korean, Cyrillic, Greek and Vietnamese text then draws instead of boxes. Astro opens them only
# when a string needs them.
function(astro_add_cjk_fonts out_var)
  set(files ${${out_var}})
  foreach(w Regular Bold)
    list(APPEND files ${ASTRO_ROOT}/assets/fonts/NotoSansCJK-${w}.otf assets/fonts/NotoSansCJK-${w}.otf)
  endforeach()
  list(APPEND files ${ASTRO_ROOT}/assets/fonts/OFL-NotoSansCJK.txt assets/fonts/OFL-NotoSansCJK.txt)
  set(${out_var} ${files} PARENT_SCOPE)
endfunction()

# astro_create_vpk(<out.vpk> <TITLEID> <name> <version ##.##> <eboot self> [src dest]...)
# Like vita_create_vpk, but safe for paths containing spaces (vita_create_vpk splits its flags
# on whitespace, so a project under "VITA PROJECTS/" fails to package).
function(astro_create_vpk out titleid name version eboot)
  set(bin ${CMAKE_CURRENT_BINARY_DIR})
  set(sfo ${bin}/${out}_param.sfo)
  # extra param.sfo flags (e.g. "-d ATTRIBUTE2=12" for a bigger memory budget) come from
  # VITA_MKSFOEX_FLAGS, as with vita_create_vpk; they hold no paths, so splitting them is safe
  separate_arguments(sfo_flags UNIX_COMMAND "${VITA_MKSFOEX_FLAGS}")
  add_custom_command(OUTPUT ${sfo}
    COMMAND ${VITA_MKSFOEX} ${sfo_flags} -s APP_VER=${version} -s TITLE_ID=${titleid} ${name} ${sfo}
    DEPENDS ${bin}/${eboot} VERBATIM)
  set(args)
  set(deps)
  set(files ${ARGN})
  list(LENGTH files n)
  while(n GREATER 1)
    list(GET files 0 src)
    list(GET files 1 dst)
    list(REMOVE_AT files 0 1)
    list(APPEND args -a "${src}=${dst}")
    list(APPEND deps "${src}")
    list(LENGTH files n)
  endwhile()
  add_custom_command(OUTPUT ${bin}/${out}
    COMMAND ${VITA_PACK_VPK} ${args} -s ${sfo} -b ${bin}/${eboot} ${bin}/${out}
    DEPENDS ${sfo} ${bin}/${eboot} ${deps} VERBATIM)
  add_custom_target(${out}-vpk ALL DEPENDS ${bin}/${out})
  add_dependencies(${out}-vpk ${eboot}-self)
endfunction()

if(NOT ASTRO_GALLERY OR NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  return()
endif()

set(GALLERY_SRC examples/gallery/gallery.c examples/gallery/scenes.c examples/gallery/content.c)

if(ASTRO_DESKTOP)
  add_executable(astro_gallery ${GALLERY_SRC})
  target_link_libraries(astro_gallery astro)
  add_executable(astro_theme tools/theme.c)
  target_link_libraries(astro_theme astro)
  add_executable(astro_touch_test tools/touch_test.c)
  target_link_libraries(astro_touch_test astro)
  return()
endif()

include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--defsym,__sce_headroom=0x2000")
add_executable(astro_gallery ${GALLERY_SRC})
target_link_libraries(astro_gallery astro)
vita_create_self(eboot.bin astro_gallery)
set(VPK_FILES ${CMAKE_CURRENT_SOURCE_DIR}/sce_sys/icon0.png sce_sys/icon0.png)
astro_add_assets(VPK_FILES)
astro_create_vpk(AstroGallery.vpk ASTRO00001 "Astro Gallery" 00.10 eboot.bin ${VPK_FILES})
