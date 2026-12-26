// Zerkalo: живая копия куска окна игры в другом месте экрана (миниатюра DWM).
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cmath>
using std::min;
using std::max;
#include <objidl.h>
#include <gdiplus.h>
#include <cstdlib>
#include <string>
#include <vector>

#include "sharp.h"

struct Copy {
    HWND win = nullptr, src = nullptr;
    HTHUMBNAIL th = nullptr;
    RECT area{};                 // кусок клиентской области источника
    int x = 100, y = 100, zoom = 150;
    int key = 0, mods = 0;       // своя клавиша показать / скрыть
    bool off = false;
    int sharp = 0;               // резкость (свой захват вместо миниатюры DWM)
    Sharp img;
    std::wstring cls, title, label;
};

static const int SIZES[] = { 100, 150, 200, 300, 500, 800, 1000, 1500, 2000 };
// шаг 10%, а выше 300% - по 50%, чтобы не крутить слишком долго
static int Step(int z, bool up) {
    z += up ? (z >= 1000 ? 100 : z >= 300 ? 50 : 10) : (z > 1000 ? -100 : z > 300 ? -50 : -10);
    return z < 30 ? 30 : z > 2000 ? 2000 : z;
}
static int LH(const Copy* c) { return c->label.empty() ? 0 : 24; }   // высота подписи

static std::vector<Copy*> g_copies;
static HWND g_main, g_sel, g_target;
static bool g_edit = false, g_hidden = false, g_drag = false, g_moving = false;
static POINT g_a, g_b;
static std::wstring g_exeDir, g_dir, g_profile = L"Основной";
static bool g_asking = false;
static const size_t MAX_COPIES = 3;
static const int B = 3;          // рамка в режиме настройки

static std::wstring Path(const std::wstring& name) { return g_dir + name + L".ini"; }

static void Save() {
    FILE* f = _wfopen(Path(g_profile).c_str(), L"w, ccs=UTF-8");
    if (f) {
        fwprintf(f, L"v2\n");
        for (auto c : g_copies)
            fwprintf(f, L"%ld %ld %ld %ld %d %d %d %d %d %d\n%ls\n%ls\n%ls\n", c->area.left, c->area.top,
                     c->area.right, c->area.bottom, c->x, c->y, c->zoom, c->key, c->mods, c->sharp, c->cls.c_str(),
                     c->title.c_str(), c->label.c_str());
        fclose(f);
    }
    f = _wfopen((g_dir + L"current.txt").c_str(), L"w, ccs=UTF-8");
    if (f) { fwprintf(f, L"%ls\n", g_profile.c_str()); fclose(f); }
}

static void Unbind(Copy* c) {
    if (c->th) DwmUnregisterThumbnail(c->th);
    c->th = nullptr;
    c->src = nullptr;
}

static bool UseSharp(const Copy* c) {
    const long long w = MulDiv(c->area.right - c->area.left, c->zoom, 100),
                    h = MulDiv(c->area.bottom - c->area.top, c->zoom, 100);
    return c->sharp && w * h <= 3000000;
}

// в режиме резкости берём пиксели с экрана, поэтому прячемся, когда поверх игры другая программа
static bool Away(const Copy* c) {
    if (!UseSharp(c) || g_edit) return false;
    DWORD fg = 0, src = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &fg);
    GetWindowThreadProcessId(c->src, &src);
    return fg != src && fg != GetCurrentProcessId();
}

static void Update(Copy* c) {
    if (c->src && !IsWindow(c->src)) Unbind(c);
    if (!c->src) {                       // игру перезапустили: ищем окно заново
        c->src = FindWindowW(c->cls.c_str(), c->title.empty() ? nullptr : c->title.c_str());
        if (c->src && FAILED(DwmRegisterThumbnail(c->win, c->src, &c->th))) Unbind(c);
    }
    if (g_hidden || (c->off && !g_edit) || !c->th || IsIconic(c->src) || Away(c)) { ShowWindow(c->win, SW_HIDE); return; }

    const int w = MulDiv(c->area.right - c->area.left, c->zoom, 100);
    const int h = MulDiv(c->area.bottom - c->area.top, c->zoom, 100);
    const int e = g_edit ? B : 0;
    const int lh = LH(c);
    SetWindowPos(c->win, HWND_TOPMOST, c->x - e, c->y - e - lh, w + 2 * e, h + 2 * e + lh,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    DWM_THUMBNAIL_PROPERTIES p{};
    p.dwFlags = DWM_TNP_RECTSOURCE | DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE |
                DWM_TNP_SOURCECLIENTAREAONLY;
    p.rcSource = c->area;
    p.rcDestination = { e, e + lh, e + w, e + lh + h };
    p.fVisible = UseSharp(c) ? FALSE : TRUE;
    p.fSourceClientAreaOnly = TRUE;
    DwmUpdateThumbnailProperties(c->th, &p);
}

static bool Ask(const wchar_t* caption, std::wstring& text);

static void SetEdit(bool on) {
    g_edit = on;
    for (auto c : g_copies) {
        LONG_PTR ex = GetWindowLongPtrW(c->win, GWL_EXSTYLE);
        SetWindowLongPtrW(c->win, GWL_EXSTYLE, on ? ex & ~WS_EX_TRANSPARENT : ex | WS_EX_TRANSPARENT);
        Update(c);
        InvalidateRect(c->win, nullptr, TRUE);
    }
    if (!on) Save();
}

static HWND g_main_wnd;

// одна клавиша может быть у нескольких окон - тогда они переключаются вместе
static bool Rebind() { return true; }   // клавиши окон опрашиваются в PollKeys

// ждём нажатия: true - key/mods заданы (Delete: key = 0), false - отмена (Esc)
static bool AskKey(int& key, int& mods) {
    g_asking = true;
    HINSTANCE in = GetModuleHandleW(nullptr);
    HWND d = CreateWindowExW(WS_EX_TOPMOST, L"ZAsk", L"Клавиша окна", WS_POPUP | WS_CAPTION,
                             GetSystemMetrics(SM_CXSCREEN) / 2 - 190, GetSystemMetrics(SM_CYSCREEN) / 2 - 60,
                             380, 130, nullptr, nullptr, in, nullptr);
    HWND t = CreateWindowW(L"STATIC", L"Нажми клавишу или сочетание.\nDelete - убрать клавишу, Esc - отмена.",
                           WS_CHILD | WS_VISIBLE | SS_CENTER, 10, 25, 345, 45, d, nullptr, in, nullptr);
    SendMessageW(t, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 0);
    ShowWindow(d, SW_SHOW); SetForegroundWindow(d); SetFocus(d);
    bool done = false, ok = false;
    MSG msg;
    while (!done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
            const int vk = (int)msg.wParam;
            if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) continue;
            done = true;
            if (vk == VK_ESCAPE) break;
            ok = true;
            key = vk == VK_DELETE ? 0 : vk;
            mods = 0;
            if (key && GetKeyState(VK_CONTROL) < 0) mods |= MOD_CONTROL;
            if (key && GetKeyState(VK_MENU) < 0) mods |= MOD_ALT;
            if (key && GetKeyState(VK_SHIFT) < 0) mods |= MOD_SHIFT;
        } else { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    DestroyWindow(d);
    g_asking = false;
    return ok;
}

static int g_answer;
static LRESULT CALLBACK AskProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL)) { g_answer = LOWORD(wp); return 0; }
    if (m == WM_CLOSE) { g_answer = IDCANCEL; return 0; }
    return DefWindowProcW(h, m, wp, lp);
}

static bool Ask(const wchar_t* caption, std::wstring& text) {
    g_asking = true; g_answer = 0;
    HINSTANCE in = GetModuleHandleW(nullptr);
    HWND d = CreateWindowExW(WS_EX_TOPMOST, L"ZAsk", caption, WS_POPUP | WS_CAPTION | WS_SYSMENU,
                             GetSystemMetrics(SM_CXSCREEN) / 2 - 180, GetSystemMetrics(SM_CYSCREEN) / 2 - 60,
                             360, 130, nullptr, nullptr, in, nullptr);
    HWND e = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text.c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                             15, 12, 312, 26, d, nullptr, in, nullptr);
    HWND ok = CreateWindowW(L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                            227, 50, 100, 28, d, (HMENU)IDOK, in, nullptr);
    for (HWND w : { e, ok }) SendMessageW(w, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 0);
    SendMessageW(e, EM_SETLIMITTEXT, 40, 0);
    ShowWindow(d, SW_SHOW); SetForegroundWindow(d); SetFocus(e);
    MSG msg;
    while (!g_answer && GetMessageW(&msg, nullptr, 0, 0) > 0)
        if (!IsDialogMessageW(d, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    wchar_t buf[64] = L"";
    GetWindowTextW(e, buf, 64);
    DestroyWindow(d);
    g_asking = false;
    if (g_answer != IDOK) return false;
    text = buf;
    return true;
}

static LRESULT CALLBACK CopyProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    Copy* c = (Copy*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (c) switch (m) {
    case WM_NCHITTEST: {
        if (!g_edit) return HTTRANSPARENT;
        RECT r; GetWindowRect(h, &r);
        const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp), m = 12;
        const bool L = x < r.left + m, R = x >= r.right - m, T = y < r.top + m, D = y >= r.bottom - m;
        if (T) return L ? HTTOPLEFT : R ? HTTOPRIGHT : HTTOP;
        if (D) return L ? HTBOTTOMLEFT : R ? HTBOTTOMRIGHT : HTBOTTOM;
        return L ? HTLEFT : R ? HTRIGHT : HTCAPTION;
    }
    case WM_SETCURSOR: {                 // стрелки размера на краях
        const WORD ht = LOWORD(lp);
        LPCWSTR id = ht == HTLEFT || ht == HTRIGHT ? (LPCWSTR)IDC_SIZEWE
                   : ht == HTTOP || ht == HTBOTTOM ? (LPCWSTR)IDC_SIZENS
                   : ht == HTTOPLEFT || ht == HTBOTTOMRIGHT ? (LPCWSTR)IDC_SIZENWSE
                   : ht == HTTOPRIGHT || ht == HTBOTTOMLEFT ? (LPCWSTR)IDC_SIZENESW
                   : (LPCWSTR)IDC_SIZEALL;
        SetCursor(LoadCursorW(nullptr, id));
        return TRUE;
    }
    case WM_ENTERSIZEMOVE: g_moving = true; return 0;
    case WM_SIZING: {                    // тянем за край, пропорции сохраняются
        RECT* r = (RECT*)lp;
        const int aw = c->area.right - c->area.left, ah = c->area.bottom - c->area.top;
        int z = (wp == WMSZ_TOP || wp == WMSZ_BOTTOM) ? MulDiv(r->bottom - r->top - 2 * B - LH(c), 100, ah)
                                                      : MulDiv(r->right - r->left - 2 * B, 100, aw);
        c->zoom = z < 30 ? 30 : z > 2000 ? 2000 : z;
        const int w = MulDiv(aw, c->zoom, 100) + 2 * B, hh = MulDiv(ah, c->zoom, 100) + 2 * B + LH(c);
        if (wp == WMSZ_LEFT || wp == WMSZ_TOPLEFT || wp == WMSZ_BOTTOMLEFT) r->left = r->right - w;
        else r->right = r->left + w;
        if (wp == WMSZ_TOP || wp == WMSZ_TOPLEFT || wp == WMSZ_TOPRIGHT) r->top = r->bottom - hh;
        else r->bottom = r->top + hh;
        return TRUE;
    }
    case WM_SIZE:
        if (g_moving && c->th) {
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags = DWM_TNP_RECTDESTINATION;
            p.rcDestination = { B, B + LH(c), LOWORD(lp) - B, HIWORD(lp) - B };
            DwmUpdateThumbnailProperties(c->th, &p);
            InvalidateRect(h, nullptr, TRUE);
        }
        return 0;
    case WM_EXITSIZEMOVE: {
        g_moving = false;
        RECT r; GetWindowRect(h, &r);
        c->x = r.left + B; c->y = r.top + B + LH(c); Save();
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        if (UseSharp(c) && !c->img.out.empty()) {
            const int e = g_edit ? B : 0;
            BITMAPINFO bi = Info(c->img.w, c->img.h);
            SetDIBitsToDevice(dc, e, e + LH(c), c->img.w, c->img.h, 0, 0, 0, c->img.h,
                              c->img.out.data(), &bi, DIB_RGB_COLORS);
        }
        if (LH(c)) {
            RECT t; GetClientRect(h, &t);
            const int e = g_edit ? B : 0;
            t = { e, e, t.right - e, e + LH(c) };
            HBRUSH br = CreateSolidBrush(RGB(30, 30, 30));
            FillRect(dc, &t, br); DeleteObject(br);
            SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
            HGDIOBJ old = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
            DrawTextW(dc, c->label.c_str(), -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            SelectObject(dc, old);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_NCLBUTTONDBLCLK: {           // двойной клик: подписать окно
        if (g_asking) return 0;
        std::wstring t = c->label;
        if (Ask(L"Подпись окна (пусто - без подписи)", t)) {
            c->label = t; Update(c); InvalidateRect(h, nullptr, TRUE); Save();
        }
        return 0;
    }
    case WM_NCMBUTTONUP: {               // клик колёсиком: назначить клавишу
        if (g_asking) return 0;
        int key = c->key, mods = c->mods;
        if (!AskKey(key, mods)) return 0;
        const int oldKey = c->key, oldMods = c->mods;
        c->key = key; c->mods = mods; c->off = false;
        if (!Rebind()) {
            c->key = oldKey; c->mods = oldMods; Rebind();
            MessageBoxW(nullptr, L"Эта клавиша занята. Выбери другую.", L"Зеркало", MB_OK | MB_TOPMOST);
        }
        Save();
        return 0;
    }
    case WM_MOUSEWHEEL:
        c->zoom = Step(c->zoom, GET_WHEEL_DELTA_WPARAM(wp) > 0);
        Update(c); Save();
        return 0;
    case WM_NCRBUTTONUP:                 // удалить копию
        if (g_asking) return 0;
        for (size_t i = 0; i < g_copies.size(); i++)
            if (g_copies[i] == c) { g_copies.erase(g_copies.begin() + i); break; }
        Unbind(c);
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        DestroyWindow(h);
        delete c; Rebind(); Save();
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static void Create(Copy* c) {
    c->win = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                             WS_EX_LAYERED | WS_EX_TRANSPARENT, L"ZCopy", L"", WS_POPUP,
                             0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    SetLayeredWindowAttributes(c->win, 0, 255, LWA_ALPHA);
    SetWindowLongPtrW(c->win, GWLP_USERDATA, (LONG_PTR)c);
    g_copies.push_back(c);
    Update(c);
}

static void Line(FILE* f, std::wstring& out) {
    wchar_t b[512] = L"";
    if (!fgetws(b, 512, f)) b[0] = 0;
    b[wcscspn(b, L"\r\n")] = 0;
    out = b;
}

static void Load(const std::wstring& file) {
    FILE* f = _wfopen(file.c_str(), L"r, ccs=UTF-8");
    if (!f) return;
    std::wstring a;
    Line(f, a);
    const bool v2 = a == L"v2";          // старый файл без подписей тоже читается
    if (v2) Line(f, a);
    while (!a.empty() && g_copies.size() < MAX_COPIES) {
        Copy* c = new Copy;
        if (swscanf(a.c_str(), L"%ld %ld %ld %ld %d %d %d %d %d %d", &c->area.left, &c->area.top, &c->area.right,
                    &c->area.bottom, &c->x, &c->y, &c->zoom, &c->key, &c->mods, &c->sharp) < 7) { delete c; break; }
        Line(f, c->cls); Line(f, c->title);
        if (v2) Line(f, c->label);
        c->off = c->key != 0;            // окно со своей клавишей сначала скрыто
        Create(c);
        Line(f, a);
    }
    fclose(f);
}

static std::vector<std::wstring> Profiles() {
    std::vector<std::wstring> v;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((g_dir + L"*.ini").c_str(), &d);
    if (h != INVALID_HANDLE_VALUE) {
        do { std::wstring n = d.cFileName; v.push_back(n.substr(0, n.size() - 4)); } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    return v;
}

static void Clear() {
    for (auto c : g_copies) {
        Unbind(c);
        SetWindowLongPtrW(c->win, GWLP_USERDATA, 0);
        DestroyWindow(c->win);
        delete c;
    }
    g_copies.clear();
}

static void Switch(const std::wstring& name, bool saveOld) {
    if (saveOld) Save();
    Clear();
    g_profile = name;
    g_hidden = false;
    Load(Path(name));
    Rebind();
    Save();
}

static bool g_reopen = false;    // область выбирали из окна настроек - потом вернуть его
static void ShowUi();
static void Reopen() { if (g_reopen) { g_reopen = false; ShowUi(); } }

static RECT Sel() {
    return { std::min(g_a.x, g_b.x), std::min(g_a.y, g_b.y), std::max(g_a.x, g_b.x), std::max(g_a.y, g_b.y) };
}

static LRESULT CALLBACK SelProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    switch (m) {
    case WM_LBUTTONDOWN: g_a = g_b = p; g_drag = true; SetCapture(h); return 0;
    case WM_MOUSEMOVE: if (g_drag) { g_b = p; InvalidateRect(h, nullptr, TRUE); } return 0;
    case WM_LBUTTONUP: {
        if (!g_drag) return 0;
        g_drag = false; ReleaseCapture(); g_b = p;
        RECT r = Sel();
        MapWindowPoints(h, g_target, (POINT*)&r, 2);
        RECT cr, out;
        GetClientRect(g_target, &cr);
        DestroyWindow(h); g_sel = nullptr;
        if (IntersectRect(&out, &r, &cr) && out.right - out.left > 5 && out.bottom - out.top > 5) {
            wchar_t cls[256] = L"", title[256] = L"";
            GetClassNameW(g_target, cls, 256);
            GetWindowTextW(g_target, title, 256);
            Copy* c = new Copy;
            c->area = out; c->cls = cls; c->title = title;
            c->x = c->y = 100 + 40 * (int)g_copies.size();
            Create(c);
            SetEdit(true);
            Save();
        }
        Reopen();
        return 0;
    }
    case WM_KEYDOWN: if (wp == VK_ESCAPE) { DestroyWindow(h); g_sel = nullptr; Reopen(); } return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT r = Sel();
        HBRUSH br = CreateSolidBrush(RGB(0, 255, 60));
        FillRect(dc, &r, br);
        DeleteObject(br);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, wp, lp);
}

static void StartSelect() {
    if (g_sel) return;
    if (g_copies.size() >= MAX_COPIES) {
        MessageBoxW(nullptr, L"Уже 3 окна. Удали одно (правый клик в режиме настройки).",
                    L"Зеркало", MB_OK | MB_TOPMOST);
        return;
    }
    g_target = GetForegroundWindow();
    wchar_t cls[64] = L"";
    GetClassNameW(g_target, cls, 64);
    if (!g_target || !wcscmp(cls, L"ZCopy") || !wcscmp(cls, L"ZSel") || !wcscmp(cls, L"ZAsk") ||
        !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW")) {
        MessageBoxW(nullptr, L"Сначала переключись в окно игры, потом нажми Ctrl+Alt+A.",
                    L"Зеркало", MB_OK | MB_TOPMOST);
        return;
    }
    g_a = g_b = { 0, 0 };
    g_sel = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, L"ZSel", L"", WS_POPUP,
                            GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                            GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN),
                            nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    SetLayeredWindowAttributes(g_sel, 0, 90, LWA_ALPHA);
    ShowWindow(g_sel, SW_SHOW);
    SetForegroundWindow(g_sel);
}

static NOTIFYICONDATAW g_tray{};
static const UINT WM_TRAY = WM_APP + 1;

static const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

static std::wstring ExePath();

static bool AutoStartOn() {
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"Zerkalo", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

static void SetAutoStart(bool on) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
    if (on) {                            // --tray: при старте Windows окно не открывать
        const std::wstring v = L"\"" + ExePath() + L"\" --tray";
        RegSetValueExW(k, L"Zerkalo", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    } else RegDeleteValueW(k, L"Zerkalo");
    RegCloseKey(k);
}

static HWND g_last;              // последнее чужое окно: из него выделяем область через трей

static bool Usable(HWND w) {
    if (!w) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    wchar_t cls[64] = L"";
    GetClassNameW(w, cls, 64);
    for (auto bad : { L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"NotifyIconOverflowWindow",
                      L"TopLevelWindowForOverflowXamlIsland", L"Progman", L"WorkerW" })
        if (!wcscmp(cls, bad)) return false;
    return pid != GetCurrentProcessId();
}

static bool MakeShortcut() {
    wchar_t exe[MAX_PATH], desk[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desk))) return false;
    bool ok = false;
    CoInitialize(nullptr);
    IShellLinkW* link = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&link))) {
        link->SetPath(exe);
        link->SetWorkingDirectory(g_exeDir.c_str());
        link->SetIconLocation(exe, 0);
        IPersistFile* file = nullptr;
        if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, (void**)&file))) {
            ok = SUCCEEDED(file->Save((std::wstring(desk) + L"\\Зеркало.lnk").c_str(), TRUE));
            file->Release();
        }
        link->Release();
    }
    CoUninitialize();
    return ok;
}

#include "update.h"
#include "ui.h"

static void TrayMenu(HWND h) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (g_copies.size() < MAX_COPIES ? 0 : MF_GRAYED), 80,
                L"Выделить область\tCtrl+Alt+A");
    for (size_t i = 0; i < g_copies.size(); i++) {
        const Copy* c = g_copies[i];
        const UINT id = 200 + (UINT)i * 20;
        HMENU w = CreatePopupMenu();
        AppendMenuW(w, MF_STRING | (c->off ? 0 : MF_CHECKED), id, L"Показывать");
        AppendMenuW(w, MF_STRING, id + 1, L"Подпись...");
        AppendMenuW(w, MF_STRING, id + 2, L"Клавиша...");
        for (int k = 0; k < 9; k++) {
            wchar_t t[32];
            swprintf(t, 32, L"Размер %d%%", SIZES[k]);
            AppendMenuW(w, MF_STRING | (c->zoom == SIZES[k] ? MF_CHECKED : 0), id + 10 + k, t);
        }
        AppendMenuW(w, MF_STRING | (c->sharp ? MF_CHECKED : 0), id + 7, L"Резкость");
        AppendMenuW(w, MF_STRING, id + 3, L"Удалить");
        const std::wstring name = c->label.empty() ? L"Окно " + std::to_wstring(i + 1) : c->label;
        AppendMenuW(m, MF_POPUP, (UINT_PTR)w, name.c_str());
    }
    AppendMenuW(m, MF_STRING, 2, L"Настройка копий\tCtrl+Alt+E");
    AppendMenuW(m, MF_STRING, 3, L"Скрыть / показать\tF8");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    const std::vector<std::wstring> names = Profiles();
    HMENU sub = CreatePopupMenu();
    for (size_t i = 0; i < names.size(); i++)
        AppendMenuW(sub, MF_STRING | (names[i] == g_profile ? MF_CHECKED : 0), 100 + i, names[i].c_str());
    AppendMenuW(sub, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sub, MF_STRING, 90, L"Новый профиль...");
    AppendMenuW(sub, MF_STRING | (names.size() > 1 ? 0 : MF_GRAYED), 91, L"Удалить текущий");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)sub, (L"Профиль: " + g_profile).c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (AutoStartOn() ? MF_CHECKED : 0), 83, L"Автозапуск вместе с Windows");
    AppendMenuW(m, MF_STRING, 81, L"Ярлык на рабочий стол");
    AppendMenuW(m, MF_STRING, 4, L"Выход\tCtrl+Alt+X");
    AppendMenuW(m, MF_STRING, 70, L"Открыть настройки");
    POINT p; GetCursorPos(&p);
    SetForegroundWindow(h);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, h, nullptr);
    DestroyMenu(m);
    if (cmd) Do(cmd);
}

static void Do(int cmd) {
    const HWND h = g_main_wnd;
    std::vector<std::wstring> names = Profiles();
    if (cmd == 70) { ShowUi(); return; }
    if (cmd == 94) {                       // выпадающий список профилей
        HMENU m = CreatePopupMenu();
        for (size_t i = 0; i < names.size(); i++)
            AppendMenuW(m, MF_STRING | (names[i] == g_profile ? MF_CHECKED : 0), i + 1, names[i].c_str());
        POINT pt; GetCursorPos(&pt);
        const int pick = TrackPopupMenu(m, TPM_RETURNCMD, pt.x, pt.y, 0, g_ui, nullptr);
        DestroyMenu(m);
        if (pick) Switch(names[pick - 1], true);
        return;
    }
    if (cmd == 83) { SetAutoStart(!AutoStartOn()); return; }
    if (cmd == 92 || cmd == 93) {          // предыдущий / следующий профиль
        for (size_t i = 0; i < names.size(); i++)
            if (names[i] == g_profile) {
                Switch(names[(i + (cmd == 92 ? names.size() - 1 : 1)) % names.size()], true);
                break;
            }
        return;
    }
    if (cmd == 81) {
        MessageBoxW(nullptr, MakeShortcut() ? L"Ярлык на рабочем столе создан." : L"Не получилось создать ярлык.",
                    L"Зеркало", MB_OK | MB_TOPMOST);
    } else if (cmd == 80) {
        g_reopen = IsWindowVisible(g_ui) != 0;
        ShowWindow(g_ui, SW_HIDE);
        if (Usable(g_last)) SetForegroundWindow(g_last);
        SendMessageW(h, WM_HOTKEY, 1, 0);
        if (!g_sel) Reopen();          // выделение не началось
    } else if (cmd >= 200 && cmd < 200 + (int)g_copies.size() * 20) {
        Copy* c = g_copies[(cmd - 200) / 20];
        const int act = (cmd - 200) % 20;
        if (act == 0) { c->off = !c->off; g_hidden = false; for (auto x : g_copies) Update(x); }
        if (act == 1) SendMessageW(c->win, WM_NCLBUTTONDBLCLK, 0, 0);
        if (act == 2) SendMessageW(c->win, WM_NCMBUTTONUP, 0, 0);
        if (act == 3) SendMessageW(c->win, WM_NCRBUTTONUP, 0, 0);
        if (act == 4) {                    // клик по проценту в окне: список размеров
            HMENU z = CreatePopupMenu();
            for (int k = 0; k < 9; k++)
                AppendMenuW(z, MF_STRING | (c->zoom == SIZES[k] ? MF_CHECKED : 0), k + 1,
                            (std::to_wstring(SIZES[k]) + L"%").c_str());
            POINT pt; GetCursorPos(&pt);
            const int pick = TrackPopupMenu(z, TPM_RETURNCMD, pt.x, pt.y, 0, g_ui, nullptr);
            DestroyMenu(z);
            if (pick) c->zoom = SIZES[pick - 1];
        }
        if (act == 7) {
            c->sharp = !c->sharp;
            c->img = Sharp();
            Update(c);
            InvalidateRect(c->win, nullptr, TRUE);
            Save();
        }
        if (act >= 10 && act <= 18) c->zoom = SIZES[act - 10];
        if (act == 8 || act == 9) c->zoom = Step(c->zoom, act == 9);
        if (act >= 4) { Update(c); Save(); }
    }
    else if (cmd >= 100 && cmd < 100 + (int)names.size()) Switch(names[cmd - 100], true);
    else if (cmd == 90) {
        std::wstring n;
        if (!Ask(L"Название профиля", n)) return;
        for (auto& ch : n) if (wcschr(L"\\/:*?\"<>|", ch)) ch = L'_';
        if (!n.empty()) Switch(n, true);
    } else if (cmd == 91) {
        if (MessageBoxW(nullptr, (L"Удалить профиль \"" + g_profile + L"\"?").c_str(), L"Зеркало",
                        MB_YESNO | MB_TOPMOST) != IDYES) return;
        DeleteFileW(Path(g_profile).c_str());
        for (auto& n : names) if (n != g_profile) { Switch(n, false); break; }
    } else if (cmd) SendMessageW(h, WM_HOTKEY, cmd, 0);
}

static void Toggle(int key, int mods) {
    // прячем, только если окно сейчас видно; из настройки и из «скрыть всё» выходим
    bool visible = false;
    for (auto c : g_copies)
        if (c->key == key && c->mods == mods && !c->off) visible = true;
    const bool off = !g_hidden && (g_edit || visible);
    g_hidden = false;
    for (auto c : g_copies)
        if (c->key == key && c->mods == mods) c->off = off;
    if (g_edit) SetEdit(false);
    else for (auto c : g_copies) Update(c);
    if (IsWindowVisible(g_ui)) InvalidateRect(g_ui, nullptr, FALSE);
}

// Опрос клавиш: не занимает их у игры и срабатывает, даже если зажаты лишние Shift / Ctrl
static void PollKeys() {
    static bool was[256];
    bool now[256] = {}, used[256] = {};
    auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    std::vector<std::pair<int, int>> hit;
    for (auto c : g_copies) {
        const int k = c->key & 255;
        if (!k) continue;
        used[k] = true;
        now[k] = down(k);
        if (!now[k] || was[k] || g_asking) continue;
        if ((c->mods & MOD_CONTROL) && !down(VK_CONTROL)) continue;
        if ((c->mods & MOD_ALT) && !down(VK_MENU)) continue;
        if ((c->mods & MOD_SHIFT) && !down(VK_SHIFT)) continue;
        bool seen = false;
        for (auto& p : hit) seen |= p.first == c->key && p.second == c->mods;
        if (!seen) hit.push_back({ c->key, c->mods });
    }
    for (int k = 0; k < 256; k++) was[k] = used[k] ? now[k] : down(k);
    for (auto& p : hit) Toggle(p.first, p.second);
}

static HANDLE g_mutex;

static void Restart() {
    g_updReady = false;
    Save();
    Shell_NotifyIconW(NIM_DELETE, &g_tray);
    CloseHandle(g_mutex);                // чтобы новая копия не решила, что программа уже запущена
    const bool hidden = !IsWindowVisible(g_ui);
    ShowWindow(g_ui, SW_HIDE);
    SetWindowTextW(g_ui, L"");
    std::wstring cmd = L"\"" + ExePath() + L"\"" + (hidden ? L" --tray" : L"");
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, g_exeDir.c_str(), &si, &pi)) {
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    DestroyWindow(g_ui);
    PostQuitMessage(0);
}

// ~30 раз в секунду; картинку пересчитываем, только если пиксели или размер изменились
static void SharpTick() {
    if (g_sel || g_moving) return;
    static std::vector<uint32_t> now;
    for (auto c : g_copies) {
        if (!UseSharp(c) || !c->th || g_hidden || (c->off && !g_edit) || IsIconic(c->src)) continue;
        if (Away(c)) { ShowWindow(c->win, SW_HIDE); continue; }
        if (!IsWindowVisible(c->win)) Update(c);
        const int sw = c->area.right - c->area.left, sh = c->area.bottom - c->area.top;
        const int dw = MulDiv(sw, c->zoom, 100), dh = MulDiv(sh, c->zoom, 100);
        if (dw < 1 || dh < 1 || !Grab(c->src, c->area, now)) continue;
        if (now == c->img.prev && dw == c->img.w && dh == c->img.h) continue;
        Enlarge(now, sw, sh, c->img.out, dw, dh);
        c->img.prev = now; c->img.w = dw; c->img.h = dh;
        InvalidateRect(c->win, nullptr, FALSE);
        UpdateWindow(c->win);
    }
}

static LRESULT CALLBACK MainProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (g_asking && (m == WM_TRAY || m == WM_HOTKEY)) return 0;
    if (m == WM_TRAY) {
        if (lp == WM_RBUTTONUP) TrayMenu(h);
        if (lp == WM_LBUTTONUP) ShowUi();
        return 0;
    }
    if (m == WM_HOTKEY) {
        if (wp == 1) StartSelect();
        if (wp == 2) SetEdit(!g_edit);
        if (wp == 3) { g_hidden = !g_hidden; for (auto c : g_copies) Update(c); }
        if (wp == 4) { Save(); PostQuitMessage(0); }
        return 0;
    }
    if (m == WM_UPDATE) { g_updReady = true; return 0; }
    if (m == WM_TIMER && wp == 1 && g_updReady && !g_sel && !g_asking && !g_moving && !g_drag) { Restart(); return 0; }
    if (m == WM_TIMER && wp == 3) { SharpTick(); return 0; }
    if (m == WM_TIMER && wp == 2) { PollKeys(); return 0; }
    if (m == WM_TIMER) {
        if (IsWindowVisible(g_ui)) InvalidateRect(g_ui, nullptr, FALSE);
        if (Usable(GetForegroundWindow())) g_last = GetForegroundWindow(); if (!g_drag && !g_moving) for (auto c : g_copies) Update(c); return 0; }
    return DefWindowProcW(h, m, wp, lp);
}

static void Register(const wchar_t* name, WNDPROC proc, HBRUSH bg) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = name;
    wc.hbrBackground = bg;
    wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    RegisterClassW(&wc);
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR args, int) {
    const bool tray = wcsstr(args, L"--tray") != nullptr;
    g_mutex = CreateMutexW(nullptr, TRUE, L"Zerkalo_one");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {      // уже запущена: открыть её окно
        if (HWND w = FindWindowW(L"ZUi", nullptr)) { ShowWindow(w, SW_SHOWNORMAL); SetForegroundWindow(w); }
        return 0;
    }
    SetProcessDPIAware();
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    g_exeDir = path;
    g_exeDir = g_exeDir.substr(0, g_exeDir.find_last_of(L'\\') + 1);
    wchar_t app[MAX_PATH] = L"";
    GetEnvironmentVariableW(L"APPDATA", app, MAX_PATH);
    g_dir = app[0] ? std::wstring(app) + L"\\Zerkalo\\" : g_exeDir;
    CreateDirectoryW(g_dir.c_str(), nullptr);

    Register(L"ZMain", MainProc, nullptr);
    Register(L"ZCopy", CopyProc, CreateSolidBrush(RGB(255, 220, 0)));
    Register(L"ZSel", SelProc, (HBRUSH)GetStockObject(BLACK_BRUSH));
    Register(L"ZAsk", AskProc, (HBRUSH)(COLOR_BTNFACE + 1));
    g_main = CreateWindowW(L"ZMain", L"", 0, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);
    const UINT keys[] = { 'A', 'E', VK_F8, 'X' };
    const wchar_t* keyNames[] = { L"Ctrl+Alt+A", L"Ctrl+Alt+E", L"F8", L"Ctrl+Alt+X" };
    for (int i = 0; i < 4; i++)
        if (!RegisterHotKey(g_main, i + 1, (i == 2 ? 0 : MOD_CONTROL | MOD_ALT) | MOD_NOREPEAT, keys[i]))
            g_busy += (g_busy.empty() ? L"" : L", ") + std::wstring(keyNames[i]);
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR token;
    Gdiplus::GdiplusStartup(&token, &gsi, nullptr);
    CreateUi();
    g_tray.cbSize = sizeof(g_tray);
    g_tray.hWnd = g_main;
    g_tray.uID = 1;
    g_tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_tray.uCallbackMessage = WM_TRAY;
    g_tray.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    wcscpy(g_tray.szTip, L"Зеркало");
    Shell_NotifyIconW(NIM_ADD, &g_tray);
    if (FILE* f = _wfopen((g_dir + L"current.txt").c_str(), L"r, ccs=UTF-8")) {
        std::wstring n; Line(f, n); fclose(f);
        if (!n.empty()) g_profile = n;
    }
    // настройки прошлой версии лежали рядом с программой
    if (Profiles().empty()) Load(g_exeDir + L"zerkalo.ini");
    else Load(Path(g_profile));
    g_main_wnd = g_main;
    Rebind();
    Save();
    SetTimer(g_main, 1, 500, nullptr);
    SetTimer(g_main, 2, 20, nullptr);
    SetTimer(g_main, 3, 33, nullptr);
    if (!tray) ShowUi();
    if (AutoStartOn()) SetAutoStart(true);                // программу могли переместить
    DeleteFileW((ExePath() + L".old").c_str());          // остаток прошлого обновления
    CloseHandle(CreateThread(nullptr, 0, UpdateThread, g_main, 0, nullptr));

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    Shell_NotifyIconW(NIM_DELETE, &g_tray);
    return 0;
}
