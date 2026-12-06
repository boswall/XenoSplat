# Writes OUT, a C file naming the build: the viewer's commit, "+" if the viewer's files differ from it, and the time it
# was built. Run each build: cmake -DSOURCE=<viewer folder> -DOUT=<file> -P build_info.cmake
execute_process(COMMAND git -C "${SOURCE}" rev-parse --short=7 HEAD
	OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE failed)
if(failed)
	set(commit "unknown")
endif()
execute_process(COMMAND git -C "${SOURCE}" status --porcelain -- .
	OUTPUT_VARIABLE changes ERROR_QUIET)
if(changes)
	string(APPEND commit "+")
endif()
string(TIMESTAMP built "%Y-%m-%d %H:%M")
file(WRITE "${OUT}.new" "// Written by build_info.cmake each build.\n#include \"build_info.h\"\n\n"
	"const char build_commit[] = \"${commit}\";\nconst char build_time[] = \"${built}\";\n")
file(COPY_FILE "${OUT}.new" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.new")
