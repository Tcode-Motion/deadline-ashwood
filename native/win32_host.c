// Win32 window + WM_INPUT raw relative mouse + ClipCursor + keyboard host.
#include "ashwood_native.h"

#ifdef _WIN32
#include <windows.h>
#include <string.h>

static HWND     g_hwnd = NULL;
static uint32_t g_w = 1280;
static uint32_t g_h = 720;
static uint32_t g_closed = 0;
static uint32_t g_focused = 1;
static uint32_t g_resized = 0;
static uint32_t g_locked = 0;

static float    g_raw_dx = 0.0f;
static float    g_raw_dy = 0.0f;
static float    g_mouse_x = 640.0f;
static float    g_mouse_y = 360.0f;
static uint32_t g_keys_down = 0;
static uint32_t g_keys_pressed = 0;
static uint32_t g_mouse_down = 0;
static uint32_t g_mouse_pressed = 0;
static LARGE_INTEGER g_qpc_freq;

static uint32_t vk_to_bit(WPARAM vk) {
    switch (vk) {
        case 'W': return ASH_KEY_W;
        case 'A': return ASH_KEY_A;
        case 'S': return ASH_KEY_S;
        case 'D': return ASH_KEY_D;
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return ASH_KEY_SHIFT;
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return ASH_KEY_CTRL;
        case VK_SPACE: return ASH_KEY_SPACE;
        case 'R': return ASH_KEY_R;
        case 'E': return ASH_KEY_E;
        case 'F': return ASH_KEY_F;
        case 'G': return ASH_KEY_G;
        case 'Q': return ASH_KEY_Q;
        case 'M': return ASH_KEY_M;
        case 'P': return ASH_KEY_P;
        case 'T': return ASH_KEY_T;
        case 'J': return ASH_KEY_J;
        case 'K': return ASH_KEY_K;
        case VK_ESCAPE: return ASH_KEY_ESC;
        case VK_RETURN: return ASH_KEY_ENTER;
        case '1': return ASH_KEY_1;
        case '2': return ASH_KEY_2;
        case '3': return ASH_KEY_3;
        case '4': return ASH_KEY_4;
        case '5': return ASH_KEY_5;
        case '6': return ASH_KEY_6;
        case VK_F3: return ASH_KEY_F3;
        case VK_F12: return ASH_KEY_F12;
        case VK_TAB: return ASH_KEY_TAB;
        case VK_LEFT: return ASH_KEY_LEFT;
        case VK_RIGHT: return ASH_KEY_RIGHT;
        case VK_UP: return ASH_KEY_UP;
        case VK_DOWN: return ASH_KEY_DOWN;
        default: return 0u;
    }
}

static void apply_cursor_lock(void) {
    if (!g_hwnd) return;
    if (g_locked && g_focused) {
        RECT r;
        GetClientRect(g_hwnd, &r);
        POINT tl = { r.left, r.top };
        POINT br = { r.right, r.bottom };
        ClientToScreen(g_hwnd, &tl);
        ClientToScreen(g_hwnd, &br);
        RECT sr = { tl.x, tl.y, br.x, br.y };
        ClipCursor(&sr);
        while (ShowCursor(FALSE) >= 0) {}
    } else {
        ClipCursor(NULL);
        while (ShowCursor(TRUE) < 0) {}
    }
}

static LRESULT CALLBACK ash_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CLOSE:
        case WM_DESTROY:
            g_closed = 1;
            ClipCursor(NULL);
            while (ShowCursor(TRUE) < 0) {}
            PostQuitMessage(0);
            return 0;

        case WM_SIZE: {
            uint32_t nw = LOWORD(lp);
            uint32_t nh = HIWORD(lp);
            if (nw > 0 && nh > 0 && (nw != g_w || nh != g_h)) {
                g_w = nw;
                g_h = nh;
                g_resized = 1;
            }
            if (g_locked && g_focused) apply_cursor_lock();
            return 0;
        }

        case WM_SETFOCUS:
            g_focused = 1;
            apply_cursor_lock();
            return 0;

        case WM_KILLFOCUS:
            g_focused = 0;
            g_keys_down = 0;
            g_mouse_down = 0;
            ClipCursor(NULL);
            while (ShowCursor(TRUE) < 0) {}
            return 0;

        case WM_INPUT: {
            UINT sz = 0;
            GetRawInputData((HRAWINPUT)lp, RID_INPUT, NULL, &sz, sizeof(RAWINPUTHEADER));
            if (sz > 0 && sz <= 256) {
                uint8_t buf[256];
                if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, buf, &sz, sizeof(RAWINPUTHEADER)) == sz) {
                    RAWINPUT *ri = (RAWINPUT *)buf;
                    if (ri->header.dwType == RIM_TYPEMOUSE) {
                        if ((ri->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0) {
                            float dx = (float)ri->data.mouse.lLastX;
                            float dy = (float)ri->data.mouse.lLastY;
                            // Guard against rare focus-regain spike
                            if (dx > -400.0f && dx < 400.0f) g_raw_dx += dx;
                            if (dy > -400.0f && dy < 400.0f) g_raw_dy += dy;
                        }
                    }
                }
            }
            return 0;
        }

        case WM_MOUSEMOVE:
            g_mouse_x = (float)(short)LOWORD(lp);
            g_mouse_y = (float)(short)HIWORD(lp);
            return 0;

        case WM_LBUTTONDOWN:
            if (!(g_mouse_down & 1u)) g_mouse_pressed |= 1u;
            g_mouse_down |= 1u;
            g_mouse_x = (float)(short)LOWORD(lp);
            g_mouse_y = (float)(short)HIWORD(lp);
            return 0;
        case WM_LBUTTONUP:
            g_mouse_down &= ~1u;
            return 0;

        case WM_RBUTTONDOWN:
            if (!(g_mouse_down & 2u)) g_mouse_pressed |= 2u;
            g_mouse_down |= 2u;
            return 0;
        case WM_RBUTTONUP:
            g_mouse_down &= ~2u;
            return 0;

        case WM_MBUTTONDOWN:
            if (!(g_mouse_down & 4u)) g_mouse_pressed |= 4u;
            g_mouse_down |= 4u;
            return 0;
        case WM_MBUTTONUP:
            g_mouse_down &= ~4u;
            return 0;

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            uint32_t b = vk_to_bit(wp);
            if (b) {
                if (!(lp & (1LL << 30))) g_keys_pressed |= b;
                g_keys_down |= b;
            }
            if (wp == VK_MENU || wp == VK_F10) return 0;
            return 0;
        }
        case WM_KEYUP:
        case WM_SYSKEYUP: {
            uint32_t b = vk_to_bit(wp);
            if (b) g_keys_down &= ~b;
            return 0;
        }

        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

int32_t ashwood_win_open(uint32_t w, uint32_t h) {
    QueryPerformanceFrequency(&g_qpc_freq);
    g_w = w; g_h = h;
    g_closed = 0;

    HINSTANCE hinst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ash_wndproc;
    wc.hInstance = hinst;
    wc.lpszClassName = L"Ashwood3DWnd";
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    RegisterClassExW(&wc);

    RECT wr = { 0, 0, (LONG)w, (LONG)h };
    DWORD style = WS_OVERLAPPEDWINDOW;
    AdjustWindowRect(&wr, style, FALSE);

    g_hwnd = CreateWindowExW(
        0, L"Ashwood3DWnd", L"DEADLINE: ASHWOOD 3D",
        style | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, hinst, NULL);
    if (!g_hwnd) return 0;

    // Register Raw Mouse input for silky third-person camera on mouse & touchpad
    RAWINPUTDEVICE rid;
    memset(&rid, 0, sizeof(rid));
    rid.usUsagePage = 0x01; // Generic desktop
    rid.usUsage     = 0x02; // Mouse
    rid.dwFlags     = 0;
    rid.hwndTarget  = g_hwnd;
    RegisterRawInputDevices(&rid, 1, sizeof(rid));

    ShowWindow(g_hwnd, SW_SHOW);
    UpdateWindow(g_hwnd);
    return 1;
}

void ashwood_win_close(void) {
    ClipCursor(NULL);
    while (ShowCursor(TRUE) < 0) {}
    if (g_hwnd) {
        DestroyWindow(g_hwnd);
        g_hwnd = NULL;
    }
}

void ashwood_win_set_lock(uint32_t locked) {
    if (g_locked != (locked ? 1u : 0u)) {
        g_locked = locked ? 1u : 0u;
        apply_cursor_lock();
    }
}

void *ashwood_win_hwnd(void) {
    return (void *)g_hwnd;
}

void ashwood_win_poll(AshwoodInput *out) {
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) g_closed = 1;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (out) {
        uint32_t kd = g_keys_down;
        if (g_focused) {
            if (GetAsyncKeyState(VK_SHIFT) & 0x8000) kd |= ASH_KEY_SHIFT;
            if (GetAsyncKeyState(VK_SPACE) & 0x8000) kd |= ASH_KEY_SPACE;
            if (GetAsyncKeyState('W') & 0x8000) kd |= ASH_KEY_W;
            if (GetAsyncKeyState('A') & 0x8000) kd |= ASH_KEY_A;
            if (GetAsyncKeyState('S') & 0x8000) kd |= ASH_KEY_S;
            if (GetAsyncKeyState('D') & 0x8000) kd |= ASH_KEY_D;
        }
        out->mouse_dx      = g_raw_dx;
        out->mouse_dy      = g_raw_dy;
        out->mouse_x       = g_mouse_x;
        out->mouse_y       = g_mouse_y;
        out->keys_down     = kd;
        out->keys_pressed  = g_keys_pressed;
        out->mouse_down    = g_mouse_down;
        out->mouse_pressed = g_mouse_pressed;
        out->width         = g_w;
        out->height        = g_h;
        out->flags         = (g_closed ? 1u : 0u)
                           | (g_focused ? 2u : 0u)
                           | (g_resized ? 4u : 0u)
                           | (g_locked ? 8u : 0u);
        out->_pad          = 0;
    }
    g_raw_dx = 0.0f;
    g_raw_dy = 0.0f;
    g_keys_pressed = 0;
    g_mouse_pressed = 0;
    g_resized = 0;
}

uint64_t ashwood_now_ns(void) {
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    if (g_qpc_freq.QuadPart == 0) return 0;
    return (uint64_t)((double)c.QuadPart * 1000000000.0 / (double)g_qpc_freq.QuadPart);
}

uint32_t ashwood_win_autoshot(void) {
    char b[8];
    DWORD n = GetEnvironmentVariableA("ASHWOOD_AUTOSHOT", b, sizeof(b));
    return (n > 0 && b[0] == '1') ? 1u : 0u;
}
#endif
