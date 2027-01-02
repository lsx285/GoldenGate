#include "kern.h"

#pragma comment(lib, "user32")
#pragma comment(lib, "gdi32")
#pragma comment(lib, "delayimp")

static Shown shown;

static const u8 USAGE[128] = {
    0, 41, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 45, 46, 42, 43, 20, 26, 8, 21, 23, 28, 24, 12, 18, 19, 47, 48, 40, 227, 4, 22,
    7, 9, 10, 11, 13, 14, 15, 51, 52, 53, 225, 49, 29, 27, 6, 25, 5, 17, 16, 54, 55, 56, 229, 85, 226, 44, 57, 58, 59, 60, 61, 62,
    63, 64, 65, 66, 67, 83, 71, 95, 96, 97, 86, 92, 93, 94, 87, 89, 90, 91, 98, 99, 0, 0, 100, 68, 69, 103,
};
static const struct {
    u8 code, usage;
} EXTENDED[] = {
    {0x1C, 88}, {0x1D, 231}, {0x35, 84}, {0x37, 70}, {0x38, 230}, {0x47, 74}, {0x48, 82}, {0x49, 75}, {0x4B, 80}, {0x4D, 79},
    {0x4F, 77}, {0x50, 81}, {0x51, 78}, {0x52, 73}, {0x53, 76}, {0x5B, 224}, {0x5C, 228}, {0x5D, 101},
};

static void key(LPARAM l)
{
    u32 code = l >> 16 & 0x7F, usage = l >> 24 & 1 ? 0 : USAGE[code];
    bool down = !(l >> 31 & 1);
    for (u32 i = 0; i < countof(EXTENDED) && l >> 24 & 1; i++)
        if (EXTENDED[i].code == code) usage = EXTENDED[i].usage;
    if (usage && !(down && l >> 30 & 1)) hid_key(usage, down);
}

static void pointer(HWND window, WPARAM w, LPARAM l)
{
    RECT r;
    GetClientRect(window, &r);
    if (w & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)) SetCapture(window);
    else if (GetCapture() == window) ReleaseCapture();
    double x = (double)(i16)LOWORD(l) / r.right, y = (double)(i16)HIWORD(l) / r.bottom;
    hid_pointer(min(max(x, 0.0), 1.0), min(max(y, 0.0), 1.0), (w & MK_LBUTTON ? 1 : 0) | (w & MK_RBUTTON ? 2 : 0) | (w & MK_MBUTTON ? 4 : 0));
}

static void fit(HWND window)
{
    MONITORINFO m = {.cbSize = sizeof m};
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &m);
    RECT edge = {};
    AdjustWindowRectExForDpi(&edge, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(window));
    i32 dx = edge.right - edge.left, dy = edge.bottom - edge.top, room_x = m.rcWork.right - m.rcWork.left, room_y = m.rcWork.bottom - m.rcWork.top;
    double scale = min(1.0, min((double)(room_x - dx) / shown.width, (double)(room_y - dy) / shown.height));
    i32 w = (i32)(shown.width * scale) + dx, h = (i32)(shown.height * scale) + dy;
    SetWindowPos(window, nullptr, m.rcWork.left + (room_x - w) / 2, m.rcWork.top + (room_y - h) / 2, w, h, SWP_NOZORDER | SWP_SHOWWINDOW);
}

static void draw(HWND window)
{
    PAINTSTRUCT p;
    RECT r;
    HDC dc = BeginPaint(window, &p);
    GetClientRect(window, &r);
    BITMAPINFO info = {.bmiHeader = {sizeof info.bmiHeader, (i32)shown.row / 4, -(i32)shown.height, 1, 32}};
    SetStretchBltMode(dc, r.right == (i32)shown.width ? COLORONCOLOR : HALFTONE);
    if (shown.pixels) StretchDIBits(dc, 0, 0, r.right, r.bottom, 0, 0, (i32)shown.width, (i32)shown.height, shown.pixels, &info, DIB_RGB_COLORS, SRCCOPY);
    EndPaint(window, &p);
}

static void refresh(HWND window)
{
    Shown s;
    if (!surface_shown(&s)) return;
    bool resized = s.width != shown.width || s.height != shown.height;
    shown = s;
    if (resized) fit(window);
    InvalidateRect(window, nullptr, FALSE);
    UpdateWindow(window);
}

static LRESULT CALLBACK on_message(HWND window, UINT id, WPARAM w, LPARAM l)
{
    switch (id) {
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        pointer(window, w, l);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) != HTCLIENT) break;
        SetCursor(nullptr);
        return TRUE;
    case WM_MOUSEWHEEL: hid_scroll(0, (i16)HIWORD(w) / 120.0); return 0;
    case WM_MOUSEHWHEEL: hid_scroll((i16)HIWORD(w) / -120.0, 0); return 0;
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP:
        if (w == VK_F4 && l >> 29 & 1) break;
        key(l);
        return 0;
    case WM_CHAR: case WM_SYSCHAR: return 0;
    case WM_PAINT: draw(window); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window, id, w, l);
}

void boot_main(const wchar_t *dir)
{
    wchar_t root[MAX_PATH];
    GetFullPathNameW(dir, MAX_PATH, root, nullptr);
    vfs_init(dir);
    kernel_open();
    need_server(root);
    HANDLE wait[] = {frame_event(), OpenProcess(SYNCHRONIZE, FALSE, K->server)};
    if (!wait[1]) die("the server stopped");
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW c = {.lpfnWndProc = on_message, .hInstance = GetModuleHandleW(nullptr), .hCursor = LoadCursorW(nullptr, IDC_ARROW), .lpszClassName = L"GoldenGate"};
    RegisterClassW(&c);
    HWND window = CreateWindowExW(0, c.lpszClassName, L"GoldenGate", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 720, nullptr, nullptr, c.hInstance, nullptr);
    if (!window) die("cannot create a window (%lu)", GetLastError());
    refresh(window);
    for (;;) {
        u32 r = MsgWaitForMultipleObjects(countof(wait), wait, FALSE, INFINITE, QS_ALLINPUT);
        if (r == WAIT_OBJECT_0 + 1) return;
        if (r == WAIT_OBJECT_0) refresh(window);
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) {
            if (m.message == WM_QUIT) return;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
}

void shot_main(const wchar_t *dir, const wchar_t *file)
{
    vfs_init(dir);
    kernel_open();
    if (!surface_shown(&shown)) die("nothing is on the screen");
    HANDLE h = CreateFileW(file, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    u32 size = shown.row * shown.height;
    BITMAPFILEHEADER head = {0x4D42, 54 + size, 0, 0, 54};
    BITMAPINFOHEADER info = {40, (i32)shown.row / 4, -(i32)shown.height, 1, 32, BI_RGB, size};
    if (h == INVALID_HANDLE_VALUE || !host_write(h, &head, sizeof head, 0) || !host_write(h, &info, sizeof info, 14) || !host_write(h, shown.pixels, size, 54)) die("cannot write %ls (%lu)", file, GetLastError());
    CloseHandle(h);
}

void click_main(const wchar_t *dir, double x, double y)
{
    vfs_init(dir);
    kernel_open();
    if (!surface_shown(&shown)) die("nothing is on the screen");
    for (u32 i = 0; i < 4; i++) {
        hid_pointer(x / shown.width, y / shown.height, i == 2);
        Sleep(60);
    }
}

void press_main(const wchar_t *dir, u32 key)
{
    vfs_init(dir);
    kernel_open();
    hid_key(key, true);
    Sleep(40);
    hid_key(key, false);
}
