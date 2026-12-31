#include <dirent.h>
#include <errno.h>

/* xsdk resolves absolute paths in the kernel namespace.  HddX is the
 * system partition, distinct from hdd: (the user data partition). */
const char *compat_path(void)
{
    return "/Device/Harddisk0/SystemPartition/Compatibility";
}

/* Check that the existing directory can be listed, without creating
 * a drive alias, a directory or a test file.  Return 0 or -1 with errno. */
int mount_compat(void)
{
    DIR *dir = opendir(compat_path());
    if (!dir)
        return -1;

    errno = 0;
    int error = readdir(dir) ? 0 : errno;
    int result = closedir(dir);
    if (error) {
        errno = error;
        return -1;
    }
    return result;
}

void unmount_compat(void)
{
    /* No open handles or system-wide symbolic links belong to this module. */
}
