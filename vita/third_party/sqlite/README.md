SQLite 3.54.1 amalgamation (public domain), https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip
(zip sha256 0A9C8E34352DAD46006AA82836D5383BFF9DC6BC9CE5A60553C05AA30E6AD1F9). Only sqlite3.c and sqlite3.h are kept.
shim/sys/ioctl.h and vita_stubs.c exist only because vitasdk's newlib lacks <sys/ioctl.h>, fchown and readlink.
Compile options: see vita/CMakeLists.txt (no load-extension, no threads, no WAL, temp in memory, exclusive locking).
