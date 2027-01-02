#include "kern.h"
#include <winioctl.h>

enum { LINK_DATA = 16384 };

static void copy_link(const wchar_t *from, const wchar_t *to)
{
    static u8 data[LINK_DATA];
    DWORD n;
    HANDLE a = CreateFileW(from, FILE_READ_ATTRIBUTES, 7, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    HANDLE b = CreateFileW(to, FILE_WRITE_ATTRIBUTES | FILE_WRITE_DATA, 7, nullptr, CREATE_NEW, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (b != INVALID_HANDLE_VALUE) {
        if (!DeviceIoControl(a, FSCTL_GET_REPARSE_POINT, nullptr, 0, data, LINK_DATA, &n, nullptr) || !DeviceIoControl(b, FSCTL_SET_REPARSE_POINT, data, n, nullptr, 0, &n, nullptr)) die("cannot copy the link %ls (%lu)", from, GetLastError());
        CloseHandle(b);
    }
    CloseHandle(a);
}

static void copy_tree(const wchar_t *from, const wchar_t *to)
{
    wchar_t a[1024], b[1024];
    WIN32_FIND_DATAW d;
    CreateDirectoryW(to, nullptr);
    swprintf(a, countof(a), L"%ls\\*", from);
    HANDLE h = FindFirstFileW(a, &d);
    if (h == INVALID_HANDLE_VALUE) die("cannot list %ls (%lu)", from, GetLastError());
    do {
        if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
        swprintf(a, countof(a), L"%ls\\%ls", from, d.cFileName);
        swprintf(b, countof(b), L"%ls\\%ls", to, d.cFileName);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) copy_link(a, b);
        else if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) copy_tree(a, b);
        else if (!CopyFileW(a, b, TRUE) && GetLastError() != ERROR_FILE_EXISTS) die("cannot copy %ls (%lu)", a, GetLastError());
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

static void write_file(const wchar_t *root, const wchar_t *file, const void *data, size_t n)
{
    wchar_t path[MAX_PATH];
    swprintf(path, countof(path), L"%ls\\%ls", root, file);
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD done;
    if (h == INVALID_HANDLE_VALUE || !WriteFile(h, data, (DWORD)n, &done, nullptr)) die("cannot write %ls (%lu)", path, GetLastError());
    CloseHandle(h);
}

static void add_network(const wchar_t *root)
{
    static const char plist[] =
               "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict>"
               "<key>Label</key><string>goldengate.network</string>"
               "<key>ProgramArguments</key><array><string>/usr/sbin/scutil</string></array>"
               "<key>StandardInPath</key><string>/private/var/run/goldengate.network</string>"
               "<key>RunAtLoad</key><true/>"
               "</dict></plist>\n";
    write_file(root, L"System\\Library\\LaunchDaemons\\goldengate.network.plist", plist, sizeof plist - 1);
}

static void add_audio(const wchar_t *root)
{
    static const char info[] = {
#embed "../guest/audio.plist"
    }, code[] = {
#embed "../guest/audio.driver"
    };
    static const wchar_t *const dirs[] = {L"", L"\\Contents", L"\\Contents\\MacOS"};
    wchar_t path[1024];
    for (u32 i = 0; i < countof(dirs); i++) {
        swprintf(path, countof(path), L"%ls\\Library\\Audio\\Plug-Ins\\HAL\\GoldenGate.driver%ls", root, dirs[i]);
        CreateDirectoryW(path, nullptr);
    }
    write_file(root, L"Library\\Audio\\Plug-Ins\\HAL\\GoldenGate.driver\\Contents\\Info.plist", info, sizeof info);
    write_file(root, L"Library\\Audio\\Plug-Ins\\HAL\\GoldenGate.driver\\Contents\\MacOS\\GoldenGate", code, sizeof code);
}

static void add_setup(const wchar_t *root)
{
    static const char plist[] = {
#embed "../guest/setup.plist"
    }, code[] = {
#embed "../guest/setup.dylib"
    };
    write_file(root, L"System\\Library\\LaunchDaemons\\com.apple.mbsystemadministration.plist", plist, sizeof plist);
    write_file(root, L"usr\\lib\\goldengate.setup.dylib", code, sizeof code);
}

static void switch_off(const wchar_t *root, const wchar_t *file)
{
    wchar_t path[1024], off[1024];
    swprintf(path, countof(path), L"%ls\\%ls", root, file);
    swprintf(off, countof(off), L"%ls.off", path);
    if (!MoveFileExW(path, off, 0) && GetLastError() != ERROR_ALREADY_EXISTS && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) die("cannot rename %ls (%lu)", path, GetLastError());
}

static bool listed(const char *names, const wchar_t *name)
{
    char line[300];
    u64 n = (u64)snprintf(line, sizeof line, "%ls\n", name);
    for (; *names; names = strchr(names, '\n') + 1)
        if (!strncmp(names, line, n)) return true;
    return false;
}

static void move_services(const wchar_t *from, const wchar_t *to, const char *names, bool named)
{
    wchar_t a[1024], b[1024];
    WIN32_FIND_DATAW d;
    swprintf(a, countof(a), L"%ls\\*.plist", from);
    HANDLE h = FindFirstFileW(a, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        d.cFileName[wcslen(d.cFileName) - 6] = 0;
        if (listed(names, d.cFileName) != named) continue;
        swprintf(a, countof(a), L"%ls\\%ls.plist", from, d.cFileName);
        swprintf(b, countof(b), L"%ls\\%ls.plist", to, d.cFileName);
        if (!MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING)) die("cannot move %ls (%lu)", a, GetLastError());
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

static void choose(const wchar_t *root, const wchar_t *dir, const char *names)
{
    wchar_t on[1024], off[1024];
    swprintf(on, countof(on), L"%ls\\%ls", root, dir);
    swprintf(off, countof(off), L"%ls.off", on);
    CreateDirectoryW(off, nullptr);
    move_services(on, off, names, true);
    move_services(off, on, names, false);
}

static void choose_services(const wchar_t *root)
{
    static const wchar_t *const boot[] = {
        L"usr\\libexec\\sysstatuscheck", L"usr\\libexec\\MobileAssetEarlyBootTask", L"usr\\libexec\\aidearlyboot", L"usr\\libexec\\tzinit",
        L"usr\\libexec\\applekeystored", L"usr\\libexec\\init_data_protection", L"usr\\libexec\\systemstats_boot", L"usr\\libexec\\rootless-init",
        L"usr\\libexec\\prng_seedctl", L"usr\\libexec\\endpointsecurityd", L"usr\\libexec\\mobile_obliterator",
        L"usr\\libexec\\init_exclavekit", L"usr\\sbin\\BootCacheControl", L"private\\etc\\rc.netboot", L"System\\Library\\CoreServices\\rc.trampoline",
        L"System\\Library\\PrivateFrameworks\\MobileAccessoryUpdater.framework\\Support\\auearlyboot", L"System\\Library\\xpc\\launchd.plist", L"System\\Library\\xpc\\launchd.plist.sig",
        L"System\\Library\\Templates\\Data\\Library\\Audio\\Plug-Ins\\HAL\\ParrotAudioPlugin.driver"};
    static const wchar_t *const idle[] = {L"dirs_cleaner", L"cc_fips_test"};
    static const char off[] = {
#embed "../guest/off.txt" suffix(, 0)
    };
    wchar_t path[1024];
    for (u32 i = 0; i < countof(boot); i++) switch_off(root, boot[i]);
    for (u32 i = 0; i < countof(idle); i++) {
        wchar_t yes[1024];
        swprintf(yes, countof(yes), L"%ls\\usr\\bin\\true", root);
        swprintf(path, countof(path), L"%ls\\usr\\libexec\\%ls", root, idle[i]);
        if (!CopyFileW(yes, path, FALSE)) die("cannot replace %ls (%lu)", path, GetLastError());
    }
    choose(root, L"System\\Library\\LaunchDaemons", off);
    choose(root, L"System\\Library\\LaunchAgents", off);
    choose(root, L"System\\Library\\LaunchAngels", off);
}

void setup(const wchar_t *dir)
{
    static const wchar_t *const extra[] = {L"private\\var\\select", L"private\\var\\folders", L"private\\var\\run", L"private\\var\\db"};
    wchar_t root[MAX_PATH], from[MAX_PATH], path[MAX_PATH];
    GetFullPathNameW(dir, MAX_PATH, root, nullptr);
    swprintf(from, countof(from), L"\\\\?\\%ls\\System\\Library\\Templates\\Data", root);
    swprintf(path, countof(path), L"\\\\?\\%ls", root);
    choose_services(root);
    copy_tree(from, path);
    for (u32 i = 0; i < countof(extra); i++) {
        swprintf(path, countof(path), L"%ls\\%ls", root, extra[i]);
        CreateDirectoryW(path, nullptr);
    }
    swprintf(from, countof(from), L"%ls\\System\\Volumes\\*", root);
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(from, &d);
    if (h == INVALID_HANDLE_VALUE) die("cannot list %ls (%lu)", from, GetLastError());
    do {
        swprintf(path, countof(path), L"%ls\\System\\Volumes\\%ls", root, d.cFileName);
        if (*d.cFileName != '.') RemoveDirectoryW(path);
    } while (FindNextFileW(h, &d));
    FindClose(h);
    swprintf(path, countof(path), L"%ls\\System\\Volumes\\Data", root);
    CreateDirectoryW(path, nullptr);
    add_network(root);
    add_audio(root);
    add_setup(root);
    cache_prepare(root);
}
