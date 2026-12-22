# Mixtape - a music player for the PS Vita, built on Astro.
#
#   Vita:     cmake -S . -B build-vita && cmake --build build-vita -j        (needs $VITASDK)
#   Desktop:  cmake -S . -B build -DASTRO_DESKTOP=ON && cmake --build build -j
#             (iteration + screenshots; plays audio through SDL)
cmake_minimum_required(VERSION 3.16)
option(ASTRO_DESKTOP "Desktop build (SDL2) instead of the Vita" OFF)
if(NOT ASTRO_DESKTOP AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Set VITASDK, or configure with -DASTRO_DESKTOP=ON.")
  endif()
endif()

project(Mixtape C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_C_FLAGS_RELEASE "-O2")

set(VITA_APP_NAME "Vpod")
set(VITA_TITLEID  "PPODV0001")
# One version for the whole app: the About screen, the log and the Vita's param.sfo (##.##).
set(APP_VERSION 1.24-net-stage17)
set(VITA_VERSION  "01.24")
add_compile_definitions(MIXTAPE_VERSION="${APP_VERSION}")
# Public builds read the NetEase cookie from ux0:/data/Vpod/cookie.txt.
# This opt-in is only for local/private test builds and must stay OFF for any
# package or source archive shared with other people.
option(POCKETPOD_PRIVATE_COOKIE "Embed the developer's own cookie header (never distribute)" OFF)
if(POCKETPOD_PRIVATE_COOKIE)
  set(POCKETPOD_PRIVATE_COOKIE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../private_do_not_share"
      CACHE PATH "Local folder holding the private netease_cookie_private.h")
  if(NOT EXISTS "${POCKETPOD_PRIVATE_COOKIE_DIR}/netease_cookie_private.h")
    message(FATAL_ERROR "POCKETPOD_PRIVATE_COOKIE=ON needs netease_cookie_private.h in POCKETPOD_PRIVATE_COOKIE_DIR")
  endif()
  add_compile_definitions(POCKETPOD_PRIVATE_COOKIE=1)
  message(WARNING "Private cookie will be embedded in this build. Do not distribute it.")
endif()

# ---- Astro + the shared media code
set(ASTRO_GALLERY OFF CACHE BOOL "" FORCE)
set(ASTRO_DIR ${CMAKE_SOURCE_DIR}/../astro CACHE PATH "Astro checkout")
add_subdirectory(${ASTRO_DIR} astro)
include(${CMAKE_SOURCE_DIR}/../media-common/media_common.cmake)

file(GLOB MIXTAPE_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.c)
add_executable(mixtape ${MIXTAPE_SRC} third_party/cJSON.c)
target_include_directories(mixtape PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/third_party)
if(POCKETPOD_PRIVATE_COOKIE)
  target_include_directories(mixtape PRIVATE "${POCKETPOD_PRIVATE_COOKIE_DIR}")
endif()
target_compile_options(mixtape PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
  -Wno-format-truncation -fsigned-char)
# the single-file decoders are compiled in decoders.c; keep their warnings out of ours
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/decoders.c PROPERTIES COMPILE_OPTIONS
  "-w")
if(PSP)
  find_package(SDL2 REQUIRED)
  target_link_libraries(mixtape SDL2::SDL2main)   # main -> SDL_main, HOME-button exit callback
endif()
target_link_libraries(mixtape media_common astro)

if(PSP)
  # PSP:  psp-cmake -S . -B build-psp && cmake --build build-psp -j
  # Copy build-psp/PSP/ onto the Memory Stick root (gives ms0:/PSP/GAME/Mixtape/ with EBOOT.PBP + assets/); music goes in ms0:/MUSIC.
  target_link_libraries(mixtape pspmp3 psputility)   # MP3 on the Media Engine (decoders.c)
  set(PSP_OUT ${CMAKE_BINARY_DIR}/PSP/GAME/Mixtape)
  create_pbp_file(TARGET mixtape TITLE "Mixtape" VERSION 01.00
    ICON_PATH ${CMAKE_SOURCE_DIR}/psp/ICON0.png
    BACKGROUND_PATH ${CMAKE_SOURCE_DIR}/psp/PIC1.png
    OUTPUT_DIR ${PSP_OUT})
  set(PSP_ASSETS)
  astro_add_assets(PSP_ASSETS)
  list(LENGTH PSP_ASSETS n)
  while(n GREATER 1)
    list(GET PSP_ASSETS 0 src)
    list(GET PSP_ASSETS 1 dst)
    list(REMOVE_AT PSP_ASSETS 0 1)
    add_custom_command(TARGET mixtape POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${src}" "${PSP_OUT}/${dst}" VERBATIM)
    list(LENGTH PSP_ASSETS n)
  endwhile()
  return()
endif()

if(ASTRO_DESKTOP)
  target_link_libraries(mixtape m)
  return()
endif()

include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -ffunction-sections -fdata-sections")
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--defsym,__sce_headroom=0x2000 -Wl,--gc-sections -Wl,--undefined=sceLibcHeapSize")
target_link_libraries(mixtape SceAvPlayer_stub SceAudio_stub SceAppMgr_stub SceShellSvc_stub ${ASTRO_VITA_LIBS})
target_link_libraries(mixtape curl ssl crypto z zstd SceNet_stub SceNetCtl_stub SceKernelModulemgr_stub SceIofilemgr_stub SceProcessmgr_stub)
# UNSAFE: full access to the memory card. A "safe" homebrew is walled off from ux0:music and
# ux0:video, and on some boots the Vita enforces that (the songs fail with errno 1, EPERM).
vita_create_self(eboot.bin mixtape UNSAFE)
set(VPK_FILES
  ${CMAKE_SOURCE_DIR}/sce_sys/icon0.png sce_sys/icon0.png
  ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml)
# the quick menu's icons (mixtapeshell reads them from Mixtape's folder: shell/icons/make_icons.py)
foreach(icon mixtape prev play pause next)
  list(APPEND VPK_FILES ${CMAKE_SOURCE_DIR}/shell/icons/${icon}.png qm/${icon}.png)
endforeach()
astro_add_assets(VPK_FILES)
astro_add_cjk_fonts(VPK_FILES)   # titles, artists and file names in any language
list(APPEND VPK_FILES ${CMAKE_SOURCE_DIR}/LICENSE LICENSE.txt
  ${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES.md THIRD_PARTY_NOTICES.md)
list(APPEND VPK_FILES
  ${CMAKE_SOURCE_DIR}/assets/certs/digicert-global-root-g2.pem assets/certs/digicert-global-root-g2.pem)
list(APPEND VPK_FILES
  ${CMAKE_SOURCE_DIR}/assets/ui/vpod_wallpaper.png assets/ui/vpod_wallpaper.png)
# ATTRIBUTE 0x88008: keeps running behind PS (0x8) and no system suspend (0x80000), so music plays
# on without a plugin, through the power button too; standby when idle is Mixtape's (src/bg.c).
# With the SDK's default no-communication-zone bit (0x8000). As ABSvita and ElevenMPV-A do.
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE=0x88008")
# (No ENABLE BGM PROXY (ATTRIBUTE 0x800): it lets SceShell's background music be heard over Mixtape,
# which brings a theme's music in with it. Mixtape plays its own in-step copy while it's in front
# instead: see player.c.)
astro_create_vpk(Vpod.vpk ${VITA_TITLEID} "${VITA_APP_NAME}" ${VITA_VERSION} eboot.bin ${VPK_FILES})
