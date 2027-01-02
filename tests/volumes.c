#include <stdio.h>
#include <sys/mount.h>
#include <sys/stat.h>

static void show(const struct statfs *f)
{
    printf("on %s from %s type %s flags %08x ext %08x subtype %x fsid %x %x owner %u files %llu free %llu\n", f->f_mntonname, f->f_mntfromname, f->f_fstypename, f->f_flags,
        f->f_flags_ext, f->f_fssubtype, f->f_fsid.val[0], f->f_fsid.val[1], f->f_owner, f->f_files, f->f_ffree);
}

int main(void)
{
    static const char *const paths[] = {"/", "/System", "/System/Volumes", "/System/Volumes/Data", "/System/Volumes/Data/Users", "/System/Volumes/Data/System", "/Users", "/private", "/private/var/db",
        "/Applications", "/Library", "/usr", "/usr/local", "/System/Library/Caches", "/System/Volumes/Preboot", "/Volumes", "/dev"};
    struct statfs *all;
    int n = getmntinfo(&all, MNT_NOWAIT);
    for (int i = 0; i < n; i++) show(all + i);
    for (size_t i = 0; i < sizeof paths / sizeof *paths; i++) {
        struct stat s;
        struct statfs f;
        if (stat(paths[i], &s) || statfs(paths[i], &f)) {
            perror(paths[i]);
            continue;
        }
        printf("%s: device %x inode %llu links %u flags %x mounted %s\n", paths[i], s.st_dev, s.st_ino, s.st_nlink, s.st_flags, f.f_mntonname);
    }
}
