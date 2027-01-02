#include <stdio.h>
#include <sys/attr.h>
#include <sys/fsgetpath.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

static void show(const struct statfs *f)
{
    printf("on %s from %s type %s flags %08x ext %08x subtype %x fsid %x %x owner %u files %llu free %llu\n", f->f_mntonname, f->f_mntfromname, f->f_fstypename, f->f_flags,
        f->f_flags_ext, f->f_fssubtype, f->f_fsid.val[0], f->f_fsid.val[1], f->f_owner, f->f_files, f->f_ffree);
}

static void ids(const char *path)
{
    struct __attribute__((packed)) {
        uint32_t size, dev;
        fsid_t fsid;
        uint32_t type;
        fsobj_id_t object, permanent, parent;
        uint64_t file, parent_id;
        uint32_t status;
        attrreference_t relative;
        uint64_t link;
        attrreference_t direct;
        uint32_t real_dev;
        fsid_t real_fsid;
        char text[4096];
    } a = {};
    struct attrlist list = {.bitmapcount = ATTR_BIT_MAP_COUNT, .commonattr = ATTR_CMN_DEVID | ATTR_CMN_FSID | ATTR_CMN_OBJTYPE | ATTR_CMN_OBJID | ATTR_CMN_OBJPERMANENTID | ATTR_CMN_PAROBJID | ATTR_CMN_FILEID | ATTR_CMN_PARENTID,
        .dirattr = ATTR_DIR_MOUNTSTATUS, .forkattr = ATTR_CMNEXT_RELPATH | ATTR_CMNEXT_LINKID | ATTR_CMNEXT_NOFIRMLINKPATH | ATTR_CMNEXT_REALDEVID | ATTR_CMNEXT_REALFSID};
    if (getattrlist(path, &list, &a, sizeof a, FSOPT_ATTR_CMN_EXTENDED | FSOPT_NOFOLLOW)) {
        perror(path);
        return;
    }
    printf("%s: dev %x fsid %x %x object %x.%x parent %x.%x file %llu parent %llu status %x relative %s link %llu direct %s real dev %x fsid %x %x\n", path, a.dev, a.fsid.val[0], a.fsid.val[1], a.object.fid_objno,
        a.object.fid_generation, a.parent.fid_objno, a.parent.fid_generation, a.file, a.parent_id, a.status, (char *)&a.relative + a.relative.attr_dataoffset, a.link,
        (char *)&a.direct + a.direct.attr_dataoffset, a.real_dev, a.real_fsid.val[0], a.real_fsid.val[1]);
    char name[1024];
    for (int i = 0; i < 2; i++) {
        struct statfs f;
        statfs(i ? "/System/Volumes/Data" : "/", &f);
        printf("  fsgetpath in %s: %s\n", f.f_mntonname, fsgetpath(name, sizeof name, &f.f_fsid, a.file) < 0 ? "fails" : name);
    }
}

static void abilities(const char *path)
{
    struct { uint32_t length; vol_capabilities_attr_t can; vol_attributes_attr_t has; } __attribute__((packed)) got;
    struct attrlist want = {ATTR_BIT_MAP_COUNT, .volattr = ATTR_VOL_INFO | ATTR_VOL_CAPABILITIES | ATTR_VOL_ATTRIBUTES};
    if (getattrlist(path, &want, &got, sizeof got, 0)) return perror(path);
    printf("%s: abilities %08x %08x valid %08x %08x attributes %x %x %x %x %x native %x %x %x %x %x\n", path, got.can.capabilities[0], got.can.capabilities[1],
           got.can.valid[0], got.can.valid[1], got.has.validattr.commonattr, got.has.validattr.volattr, got.has.validattr.dirattr, got.has.validattr.fileattr,
           got.has.validattr.forkattr, got.has.nativeattr.commonattr, got.has.nativeattr.volattr, got.has.nativeattr.dirattr, got.has.nativeattr.fileattr,
           got.has.nativeattr.forkattr);
}

int main(void)
{
    abilities("/");
    abilities("/System/Volumes/Data");
    abilities("/System/Volumes/Preboot");
    static const char *const paths[] = {"/", "/System", "/System/Volumes", "/System/Volumes/Data", "/System/Volumes/Data/Users", "/System/Volumes/Data/System", "/Users", "/private", "/private/var/db",
        "/Applications", "/Library", "/usr", "/usr/local", "/System/Library/Caches", "/System/Volumes/Preboot", "/Volumes", "/dev"};
    struct statfs *all;
    int n = getmntinfo(&all, MNT_NOWAIT);
    for (int i = 0; i < n; i++) show(all + i);
    for (size_t i = 0; i < sizeof paths / sizeof *paths; i++) {
        struct stat s;
        ids(paths[i]);
        struct statfs f;
        if (stat(paths[i], &s) || statfs(paths[i], &f)) {
            perror(paths[i]);
            continue;
        }
        printf("%s: device %x inode %llu links %u flags %x mounted %s\n", paths[i], s.st_dev, s.st_ino, s.st_nlink, s.st_flags, f.f_mntonname);
    }
}
