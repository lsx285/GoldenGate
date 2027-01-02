#include <errno.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <removefile.h>
#include <sys/stat.h>
#include <unistd.h>

static const char home[] = "/var/setup";

static id destroy(id self, SEL sel, id user)
{
    removefile(home, nullptr, REMOVEFILE_RECURSIVE);
    return nullptr;
}

static id make(id self, SEL sel, id user)
{
    enum { SETUP_USER = 248 };
    destroy(self, sel, user);
    if (!mkdir(home, 0700) && !chown(home, SETUP_USER, SETUP_USER)) return nullptr;
    id domain = ((id (*)(Class, SEL, const char *))objc_msgSend)(objc_getClass("NSString"), sel_getUid("stringWithUTF8String:"), "NSPOSIXErrorDomain");
    return ((id (*)(Class, SEL, id, long, id))objc_msgSend)(objc_getClass("NSError"), sel_getUid("errorWithDomain:code:userInfo:"), domain, errno, nullptr);
}

[[gnu::constructor]] static void hook(void)
{
    Class server = objc_getClass("MBSAServer");
    method_setImplementation(class_getInstanceMethod(server, sel_getUid("_makeRAMDiskForUser:")), (IMP)make);
    method_setImplementation(class_getInstanceMethod(server, sel_getUid("_destroyRAMDiskHomeDirectoryForUser:")), (IMP)destroy);
}
