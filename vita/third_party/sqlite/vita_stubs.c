/* vitasdk's newlib lacks these two; the unix VFS references them only for file ownership and symlink handling. */
#include <errno.h>
#include <sys/types.h>
int fchown(int fd, uid_t o, gid_t g) { (void)fd; (void)o; (void)g; return 0; }
int readlink(const char* p, char* b, unsigned long n) { (void)p; (void)b; (void)n; errno = EINVAL; return -1; }
