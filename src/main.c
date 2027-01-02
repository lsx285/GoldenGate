#include "kern.h"

static int cmd_unaea(wchar_t **a)
{
    const wchar_t *key = a[2];
    View v = map_file(a[0]);
    HANDLE h = CreateFileW(a[1], GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) die("cannot create %ls (%lu)", a[1], GetLastError());
    aea_decrypt(v.data, v.size, key, h);
    return 0;
}

static int cmd_unapfs(wchar_t **a)
{
    apfs_extract(map_file(a[0]), a[1]);
    return 0;
}

static int cmd_undmg(wchar_t **a)
{
    View v = map_file(a[0]);
    HANDLE h = CreateFileW(a[1], GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) die("cannot create %ls (%lu)", a[1], GetLastError());
    udif_expand(v, h);
    return 0;
}

static int cmd_install(wchar_t **a)
{
    install(a[0], a[1]);
    return 0;
}

static int cmd_setup(wchar_t **a)
{
    setup(a[0]);
    return 0;
}

static int cmd_serve(wchar_t **a)
{
    server_main(a[0]);
    return 0;
}

static int cmd_guest(wchar_t **a)
{
    guest_main(a[0]);
    return 0;
}

static int cmd_ps(wchar_t **a)
{
    list_main(a[0]);
    return 0;
}

static int cmd_boot(wchar_t **a)
{
    boot_main(a[0]);
    return 0;
}

static int cmd_shot(wchar_t **a)
{
    shot_main(a[0], a[1]);
    return 0;
}

static int cmd_click(wchar_t **a)
{
    click_main(a[0], wcstod(a[1], nullptr), wcstod(a[2], nullptr));
    return 0;
}

static int cmd_press(wchar_t **a)
{
    press_main(a[0], wcstoul(a[1], nullptr, 16));
    return 0;
}

static int cmd_stop(wchar_t **a)
{
    stop_main(a[0]);
    return 0;
}

static const struct {
    const wchar_t *name;
    int args;
    int (*run)(wchar_t **);
    const char *help;
} commands[] = {
    {L"install", 2, cmd_install, "install <macos.ipsw> <root>"},
    {L"boot", 1, cmd_boot, "boot <root>"},
    {L"unaea", 2, cmd_unaea, "unaea <image.aea> <image> [key]"},
    {L"unaea", 3, cmd_unaea},
    {L"unapfs", 2, cmd_unapfs, "unapfs <image> <dir>"},
    {L"undmg", 2, cmd_undmg, "undmg <image.dmg> <image>"},
    {L"setup", 1, cmd_setup, "setup <root>"},
    {L"ps", 1, cmd_ps, "ps <root>"},
    {L"shot", 2, cmd_shot, "shot <root> <picture.bmp>"},
    {L"click", 3, cmd_click, "click <root> <x> <y>"},
    {L"press", 2, cmd_press, "press <root> <key usage>"},
    {L"stop", 1, cmd_stop, "stop <root>"},
    {L"serve", 1, cmd_serve},
    {L"guest", 1, cmd_guest},
};

int wmain(int argc, wchar_t **argv)
{
    bool root = argc > 3 && !wcscmp(argv[1], L"sudo");
    if (root || (argc > 3 && !wcscmp(argv[1], L"run"))) {
        char **args = calloc((size_t)argc, sizeof *args);
        for (int i = 3; i < argc; i++) {
            int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
            args[i - 3] = malloc((size_t)n);
            WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, args[i - 3], n, nullptr, nullptr);
        }
        return client_main(argv[2], root, args);
    }
    for (u32 i = 0; i < countof(commands); i++)
        if (argc == commands[i].args + 2 && !wcscmp(argv[1], commands[i].name)) return commands[i].run(argv + 2);
    for (u32 i = 0; i < countof(commands); i++)
        if (commands[i].help) fprintf(stderr, "%s goldengate %s\n", i ? "      " : "usage:", commands[i].help);
    fprintf(stderr, "       goldengate run <root> <program> [arguments]\n       goldengate sudo <root> <program> [arguments]\n");
    return 2;
}
