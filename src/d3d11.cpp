// FocusCrashFix - standalone d3d11.dll proxy  (no DivaModLoader required)
// =====================================================================
// Fixes Project DIVA Mega Mix+ silently quitting at startup when the game
// window is not the foreground window during launch.
//
// Why a d3d11.dll proxy: d3d11.dll is a static import of DivaMegaMix.exe, so
// it is loaded at process init (before WinMain) -> our hook is active before
// the startup focus logic runs. It is not a KnownDLL, so the copy in the game
// folder is loaded in preference to the system one. It does not collide with
// DivaModLoader (which proxies dinput8.dll), so this works WITH or WITHOUT DML.
//
// Root cause (traced in WinMain @ DivaMegaMix.exe+0x2C33F0): startup does
// ShowWindow -> SetForegroundWindow(hwnd) -> a gate (DivaMegaMix.exe+0x2C3270)
// that checks an "is my window active" flag. If the window did not actually
// become active (Windows foreground lock blocks the focus steal while another
// app is active), the gate fails and WinMain returns early -> clean exit.
// Activation-dependent state is also created only when the window activates;
// skipping the gate just defers to a NULL-deref. So the game must believe it
// became the active window.
//
// Elegant fix (no focus steal): when the game calls SetForegroundWindow during
// startup we do NOT change the real system foreground. Instead we (1) make the
// window receive the activation messages it would get on a real activation, and
// (2) spoof GetForegroundWindow/GetActiveWindow to return the game window while
// it initializes, so the activation-dependent init runs. Once D3D is up
// (startup finished) we stop spoofing so the game backgrounds normally.

#include <windows.h>
#include <stdio.h>
#include "MinHook.h"

// ---- proxy forwarding of the single d3d11 export the game imports ----------
static HMODULE g_real = nullptr;
typedef HRESULT (WINAPI* tD3D11CDSC)(void*, UINT, HMODULE, UINT, const void*, UINT, UINT,
                                     const void*, void**, void**, void*, void**);
static tD3D11CDSC real_D3D11CreateDeviceAndSwapChain = nullptr;

// Set to 1 to write a diagnostic log next to the game exe (development only).
#define FOCUSFIX_LOG 0
static const char* LOGPATH = "FocusCrashFix.log";  // relative to the game's working dir
static void logln(const char* fmt, ...) {
#if !FOCUSFIX_LOG
    (void)fmt; return;
#else
    char b[512]; va_list ap; va_start(ap, fmt);
    int n = _vsnprintf_s(b, sizeof(b), _TRUNCATE, fmt, ap); va_end(ap); if (n < 0) n = (int)strlen(b);
    HANDLE h = CreateFileA(LOGPATH, FILE_APPEND_DATA, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(h, b, n, &w, NULL); WriteFile(h, "\r\n", 2, &w, NULL); FlushFileBuffers(h); CloseHandle(h); }
#endif
}

// ---- fix state -------------------------------------------------------------
static volatile HWND  g_gameWnd = nullptr;
static volatile LONG  g_faking  = 0;   // 1 = spoof foreground/active to game window

typedef BOOL (WINAPI* tSFW)(HWND);
typedef HWND (WINAPI* tGFW)(void);
typedef HWND (WINAPI* tGAW)(void);
typedef BOOL (WINAPI* tClip)(const RECT*);
typedef BOOL (WINAPI* tSCP)(int, int);
static tSFW  o_SetForegroundWindow;
static tGFW  o_GetForegroundWindow;
static tGAW  o_GetActiveWindow;
static tClip o_ClipCursor;
static tSCP  o_SetCursorPos;

// While faking, the activation handler also recenters the cursor onto the game
// window. Suppress that so the pointer stays where the user left it.
static BOOL WINAPI h_SetCursorPos(int x, int y) {
    if (g_faking) return TRUE;
    return o_SetCursorPos(x, y);
}

static volatile LONG g_started = 0;

// While faking, the game thinks it is the active window and tries to confine
// the cursor to itself (ClipCursor) -> the mouse can't leave the game's monitor.
// Suppress that during the fake-startup window so multitasking/multi-monitor
// keeps working. After startup we stop faking and ClipCursor passes through.
static BOOL WINAPI h_ClipCursor(const RECT* r) {
    if (g_faking) { o_ClipCursor(NULL); return TRUE; }   // keep cursor free during startup
    return o_ClipCursor(r);
}

// Stop spoofing a few seconds after startup so the game behaves normally
// afterwards (correctly pauses/clips when really focused, frees the cursor when
// backgrounded). 10s comfortably covers the ~5s startup init.
static DWORD WINAPI revertThread(LPVOID) {
    Sleep(10000);
    if (InterlockedExchange(&g_faking, 0)) { if (o_ClipCursor) o_ClipCursor(NULL); logln("[FocusFix] startup window elapsed -> stop spoofing"); }
    return 0;
}

static BOOL WINAPI h_SetForegroundWindow(HWND hwnd) {
    // First try the real thing. On a normal launch (nothing else holding the
    // foreground) this just works and the game behaves 100% natively - it comes
    // to the front, clips the cursor, etc., exactly as before.
    BOOL r = o_SetForegroundWindow(hwnd);
    if (r && o_GetForegroundWindow() == hwnd) {
        logln("[FocusFix] SetForegroundWindow(%p) -> really foregrounded (normal launch)", (void*)hwnd);
        return TRUE;
    }
    // Blocked by Windows' foreground lock (another app is focused). Do NOT steal
    // focus. Instead make the game believe its window became active so the
    // activation-dependent startup init runs (otherwise it crashes), while the
    // real foreground stays on the user's app.
    g_gameWnd = hwnd;
    InterlockedExchange(&g_faking, 1);
    if (!InterlockedExchange(&g_started, 1))
        CloseHandle(CreateThread(NULL, 0, revertThread, NULL, 0, NULL));
    // deliver activation to the window's WndProc (same thread -> synchronous)
    SendMessageW(hwnd, WM_NCACTIVATE,  TRUE, 0);
    SendMessageW(hwnd, WM_ACTIVATEAPP, TRUE, (LPARAM)GetCurrentThreadId());
    SendMessageW(hwnd, WM_ACTIVATE,    MAKEWPARAM(WA_ACTIVE, 0), 0);
    SendMessageW(hwnd, WM_SETFOCUS,    0, 0);
    o_ClipCursor(NULL);  // undo any clip the activation handler just applied
    logln("[FocusFix] SetForegroundWindow(%p) blocked -> faked activation (no focus steal)", (void*)hwnd);
    return TRUE;
}
static HWND WINAPI h_GetForegroundWindow(void) {
    if (g_faking && g_gameWnd) return (HWND)g_gameWnd;
    return o_GetForegroundWindow();
}
static HWND WINAPI h_GetActiveWindow(void) {
    if (g_faking && g_gameWnd) return (HWND)g_gameWnd;
    return o_GetActiveWindow();
}

// real D3D11CreateDeviceAndSwapChain getting called => startup passed the gate
// and D3D is initializing; stop spoofing so the game backgrounds normally.
extern "C" __declspec(dllexport)
HRESULT WINAPI D3D11CreateDeviceAndSwapChain(void* a, UINT b, HMODULE c, UINT d, const void* e,
        UINT f, UINT g, const void* h, void** i, void** j, void* k, void** l) {
    if (InterlockedExchange(&g_faking, 0)) logln("[FocusFix] D3D init reached -> stop spoofing (game may background now)");
    return real_D3D11CreateDeviceAndSwapChain(a, b, c, d, e, f, g, h, i, j, k, l);
}

static void install() {
    char sys[MAX_PATH]; GetSystemDirectoryA(sys, MAX_PATH);
    char path[MAX_PATH]; _snprintf_s(path, sizeof(path), _TRUNCATE, "%s\\d3d11.dll", sys);
    g_real = LoadLibraryA(path);
    if (g_real) real_D3D11CreateDeviceAndSwapChain = (tD3D11CDSC)GetProcAddress(g_real, "D3D11CreateDeviceAndSwapChain");
    logln("==== FocusFix d3d11 proxy loaded (pid=%lu) real=%p fn=%p ====",
          GetCurrentProcessId(), (void*)g_real, (void*)real_D3D11CreateDeviceAndSwapChain);

    if (MH_Initialize() != MH_OK) { logln("[FocusFix] MH_Initialize failed"); return; }
    HMODULE u = GetModuleHandleA("user32.dll");
    auto hook = [&](const char* fn, void* det, void** orig){
        void* t = (void*)GetProcAddress(u, fn);
        MH_STATUS s = t ? MH_CreateHook(t, det, orig) : MH_ERROR_MODULE_NOT_FOUND;
        if (s == MH_OK) s = MH_EnableHook(t);
        logln("[FocusFix] hook %s -> %s", fn, MH_StatusToString(s));
    };
    hook("SetForegroundWindow", (void*)h_SetForegroundWindow, (void**)&o_SetForegroundWindow);
    hook("GetForegroundWindow", (void*)h_GetForegroundWindow, (void**)&o_GetForegroundWindow);
    hook("GetActiveWindow",     (void*)h_GetActiveWindow,     (void**)&o_GetActiveWindow);
    hook("ClipCursor",          (void*)h_ClipCursor,          (void**)&o_ClipCursor);
    hook("SetCursorPos",        (void*)h_SetCursorPos,        (void**)&o_SetCursorPos);
}

BOOL APIENTRY DllMain(HMODULE m, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(m); install(); }
    return TRUE;
}
