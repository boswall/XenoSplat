# splat: the drawing core (core.h), and the Check title built from it (check/). Build it with xsdk's toolchain file
# (see ../AGENTS.md, "Building a title"):
#   cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$(realpath ../../xsdk)/cmake/xsdk.cmake \
#     -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake_minimum_required(VERSION 3.25)
# XenoSplat's version, here alone: the Viewer's .xex, its browser's heading and its log take it from here.
project(splat VERSION 1.0.0 LANGUAGES C)

# Break the drawing core or the Check title on purpose, so that the checks meant to catch it can be seen to fail. One
# break, or a list of breaks that don't hide each other ("start;pitch"):
#   focal       the projection a quarter too wide (one_splat's edge pixels fail)
#   heading     the error screen's heading drawn in its background's colour (its check fails)
#   quaternion  each rotation's w and x swapped (stretched fails)
#   dilation    no 0.3 px² added to the 2D covariance (stretched's thin Splat fails)
#   start       Start lands a degree to the side of the Start camera (the after-Start pixel checks fail)
#   pitch       pitch clamped at 120 degrees, not 89 (the pitch check fails once the right stick holds it past 89)
#   roll        up leans 5 degrees (the roll check fails, and so do a check run's pixels)
#   sort        Splats sorted front to back (overlap's stacks fail)
#   follow      no sort after the first, whatever the camera does (seen from behind, overlap's stacks show red on top)
#   still       a sort every frame, the camera still or not (the still-camera check fails)
#   fence       one instance buffer, rewritten while it's drawn from (with many in free flight, the buffer check fails
#               once turning has sorted a while)
#   bench       the Benchmark's orbit turns only half way round (the whole-orbit check fails)
#   cull        Chunks culled by the frustum not widened 1.3 times (surround's pixels at the frame's sides fail)
#   reach       each quad reaches half way to where its Splat's alpha falls to 1/255 (faint's 1-sigma pixels fail)
#   workers     each sort worker places its Splats as if the slices before its own were empty (overlap's stacks fail)
#   reload      a Scene loaded again in one run gets zero Draw records (a check run's pixels after loading again fail)
#   layout      a Scene file with no Scene info, the layout before it, loads (broken_layout loads, with no FAIL)
#   order       the browser's list in order of name with case deciding (the screens run's list order check fails)
#   message     a missing or empty Scenes folder's message drawn in the background's colour (its checks fail)
#   select      A in the browser loads the entry after the one highlighted (the screens run's pixels fail)
#   back        Back in the browser doesn't end the screens (the screens run's Back checks fail)
#   pause       Start while flying goes to the flight, opening no menu (the screens run's pause menu checks fail)
#   resume      Resume, Start and B in the pause menu return to the Start camera (the three "camera unchanged" fail)
#   home        Back to the Start camera in the pause menu leaves the camera where it is (its pixels fail)
#   info        Scene info in the pause menu does nothing (the info page's two checks fail)
#   open        Open another scene tears the Scene down (B in the browser returns to no flight, so its check fails)
#   dim         the pause menu's backdrop drawn black (the dimmed frame's check fails)
#   quit        Quit in the pause menu doesn't end the screens (its check fails)
#   leak        a Scene's teardown frees neither its buffers nor its Draw records (the swaps' two memory checks fail)
#   loading     the loading screen's words drawn in the background's colour, and no bar (its two checks fail)
#   blocking    the drawing thread waits for a load's read (the Scene arrives on A's own frame, and its check fails)
#   keep        the Scene flown is torn down before a load (after a broken file, B returns to no flight; pixels fail)
#   failure     why a load failed drawn in the background's colour (the failed load's message check fails)
#   dropped     a load that dropped the Scene flown for memory doesn't say so (the memory check's words fail)
#   retry       a load isn't tried again after dropping the Scene flown for memory (the drop that succeeds fails)
#   detail      the rows under the browser's list keep describing the first entry (the second entry's checks fail)
#   licence     the info page shows no licence row for a Scene with none (Many's "No licence given" fails)
#   glyphs      characters the font lacks drawn as its box, not "?" (Overlap's attribution row fails)
#   credit      the credit shows only after its five seconds (both credit checks fail)
#   neighbour   the rows under the browser's list describe the entry after the one highlighted (their six checks fail)
#   cycle       Back while flying skips a Stats overlay level
#   off         the overlay's off level shows the frame rate
#   unsaved     the overlay's level isn't written to settings.txt
#   default     a missing settings.txt, or one holding anything else, means the frame rate, not off
#   forget      settings.txt isn't read, so the overlay always starts off
#   short       the overlay's everything level shows the frame rate alone
set(VIEWER_BREAK "" CACHE STRING
	"Break the drawing core or the Check title on purpose: a list of the breaks above; empty for none")
set(breaks focal heading quaternion dilation start pitch roll sort follow still fence bench cull reach workers reload
	layout order message select back pause resume home info open dim quit leak loading blocking keep failure
	dropped retry detail licence glyphs credit neighbour cycle off unsaved default forget
	short)
foreach(break_name IN LISTS VIEWER_BREAK)
	if(NOT break_name IN_LIST breaks)
		message(FATAL_ERROR "VIEWER_BREAK=${VIEWER_BREAK}: ${break_name} isn't one of ${breaks}")
	endif()
endforeach()

# The sort's workers, on hardware threads 2 and up: 4 as the spec has it, or fewer to time the sort against them.
set(VIEWER_SORT_WORKERS 4 CACHE STRING "Sort workers, 1 to 4")
if(NOT VIEWER_SORT_WORKERS MATCHES "^[1-4]$")
	message(FATAL_ERROR "VIEWER_SORT_WORKERS=${VIEWER_SORT_WORKERS} isn't 1 to 4")
endif()

# The build's commit and time, written again each build (build_info.cmake).
set(build_info "${CMAKE_CURRENT_BINARY_DIR}/build_info.c")
add_custom_target(build_info
	COMMAND "${CMAKE_COMMAND}" -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${build_info} -P
		"${CMAKE_CURRENT_SOURCE_DIR}/build_info.cmake"
	BYPRODUCTS "${build_info}"
	VERBATIM)

# The drawing core: loading a Scene, its sort, its frames and its teardown, for every title built here.
add_library(splat_core STATIC
	backdrop.c core.c camera.c glyphs.c load.c cull.c files.c flight.c perf.c scene.c screens.c settings.c sort.c
	wrap.c "${build_info}")
add_dependencies(splat_core build_info)
target_include_directories(splat_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(splat_core PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_compile_options(splat_core PUBLIC -Wall -Wextra -Werror)
target_compile_definitions(splat_core PUBLIC VIEWER_SORT_WORKERS=${VIEWER_SORT_WORKERS}
	XENOSPLAT_VERSION="${PROJECT_VERSION}")
foreach(break_name IN LISTS VIEWER_BREAK)
	string(TOUPPER "${break_name}" break_name)
	target_compile_definitions(splat_core PUBLIC VIEWER_BREAK_${break_name})
endforeach()
# Writes splat_core_shaders.h: splat_vert and splat_frag for core.c, backdrop_vert and backdrop_frag for backdrop.c.
xsdk_add_shaders(splat_core splat.vert splat.frag backdrop.vert backdrop.frag)

# The Viewer, XenoSplat: default.xex, which the dashboard shows as XenoSplat, with its own title ID ("XSPL") and the
# version above (major.minor.build.qfe).
add_executable(default app/main.c app/pads.c)
set_target_properties(default PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_link_libraries(default PRIVATE splat_core)
xsdk_add_xex(default NAME "XenoSplat" TITLE_ID 0x5853504C VERSION "${PROJECT_VERSION}.0")

# The Check title: the target names the .xex and its log, so Aurora's file browser shows splat_check.xex. It goes in the
# tests folder of the install folder (docs/console-runs.md).
add_executable(splat_check check/main.c check/bench.c check/checks.c check/pixels.c check/screens_run.c)
target_include_directories(splat_check PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/check")
set_target_properties(splat_check PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_link_libraries(splat_check PRIVATE splat_core)
xsdk_add_xex(splat_check NAME "splat check")
