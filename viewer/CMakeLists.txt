# splat: the Gaussian splat viewer. Build it with xsdk's toolchain file (see ../AGENTS.md, "Building a title"):
#   cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$(realpath ../../xsdk)/cmake/xsdk.cmake \
#     -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake_minimum_required(VERSION 3.25)
project(splat C)

option(VIEWER_BREAK "Break the viewer on purpose, so its checks fail" OFF)

# The target names the .xex and its log, so Aurora's file browser shows splat_experiment.xex.
set(title splat_experiment)
# The build's commit and time, written again each build (build_info.cmake).
set(build_info "${CMAKE_CURRENT_BINARY_DIR}/build_info.c")
add_custom_target(build_info
	COMMAND "${CMAKE_COMMAND}" -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${build_info} -P
		"${CMAKE_CURRENT_SOURCE_DIR}/build_info.cmake"
	BYPRODUCTS "${build_info}"
	VERBATIM)
add_executable(${title} main.c camera.c files.c pixels.c scene.c "${build_info}")
add_dependencies(${title} build_info)
target_include_directories(${title} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(${title} PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_compile_options(${title} PRIVATE -Wall -Wextra -Werror)
if(VIEWER_BREAK)
	target_compile_definitions(${title} PRIVATE VIEWER_BREAK)
endif()
# Writes splat_experiment_shaders.h, with splat_vert and splat_frag.
xsdk_add_shaders(${title} splat.vert splat.frag)
xsdk_add_xex(${title} NAME "splat experiment")
