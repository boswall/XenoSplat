# splat: the Gaussian splat viewer. Build it with xsdk's toolchain file (see ../AGENTS.md, "Building a title"):
#   cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$(realpath ../../xsdk)/cmake/xsdk.cmake \
#     -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake_minimum_required(VERSION 3.25)
project(splat C)

option(VIEWER_BREAK "Break the viewer on purpose, so its checks fail" OFF)

add_executable(splat main.c camera.c files.c pixels.c scene.c)
set_target_properties(splat PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_compile_options(splat PRIVATE -Wall -Wextra -Werror)
if(VIEWER_BREAK)
	target_compile_definitions(splat PRIVATE VIEWER_BREAK)
endif()
# Writes splat_shaders.h, with splat_vert and splat_frag.
xsdk_add_shaders(splat splat.vert splat.frag)
xsdk_add_xex(splat)
