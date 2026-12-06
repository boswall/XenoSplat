// Which build this is, so the screen and the log can tell one build from another (build_info.cmake writes them).
#ifndef SPLAT_BUILD_INFO_H
#define SPLAT_BUILD_INFO_H

// The viewer's commit, 7 hex digits, with "+" when the viewer's files had changed since it.
extern const char build_commit[];
// When it was built, "YYYY-MM-DD HH:MM" in the PC's local time.
extern const char build_time[];

#endif
