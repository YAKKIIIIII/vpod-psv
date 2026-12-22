# Mixtape's SceShell plugin (stage 1 test): plays a song inside SceShell, which keeps running when
# apps are left or closed and while games run. Built on its own (no C library: SceShell gives a
# user plugin only the system's own libraries).
#   export VITASDK=$HOME/vitasdk PATH=$VITASDK/bin:$PATH
#   cmake -S shell -B build-shell && cmake --build build-shell     # -> build-shell/mixtapeshell.suprx
cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
endif()
project(mixtapeshell C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O2 -Wall -Wno-unused-function -ffunction-sections -fdata-sections")
add_executable(mixtapeshell main.c)
target_include_directories(mixtapeshell PRIVATE ${CMAKE_SOURCE_DIR}/../third_party)
set_target_properties(mixtapeshell PROPERTIES LINK_FLAGS "-nostdlib -Wl,--gc-sections -Wl,--undefined=module_start -Wl,--undefined=module_stop")
target_link_libraries(mixtapeshell
  SceLibKernel_stub SceIofilemgr_stub SceAudio_stub SceAppMgr_stub SceKernelThreadMgr_stub SceSysmem_stub taihen_stub
  gcc)
# (vita_create_self splits its flags on spaces, and this folder's path has one: the two steps
# are spelled out here, with each path a single argument)
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/mixtapeshell.suprx
  COMMAND ${VITA_ELF_CREATE} -e ${CMAKE_SOURCE_DIR}/exports.yml $<TARGET_FILE:mixtapeshell> ${CMAKE_BINARY_DIR}/mixtapeshell.velf
  COMMAND ${VITA_MAKE_FSELF} -c ${CMAKE_BINARY_DIR}/mixtapeshell.velf ${CMAKE_BINARY_DIR}/mixtapeshell.suprx
  DEPENDS mixtapeshell ${CMAKE_SOURCE_DIR}/exports.yml VERBATIM)
add_custom_target(mixtapeshell-suprx ALL DEPENDS ${CMAKE_BINARY_DIR}/mixtapeshell.suprx)
