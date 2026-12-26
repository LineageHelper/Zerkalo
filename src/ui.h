// Главное окно настроек (подключается внутри zerkalo.cpp)
static HWND g_ui;
struct Btn { RECT r; int cmd; };
static std::vector<Btn> g_btns;
static int g_hover = -1;
static std::wstring g_busy;                 // занятые горячие клавиши
static float g_s = 1.0f;                    // масштаб экрана
static const int UIW = 800, UIH = 696;
static void Do(int cmd);
#define WIDE2(x) L##x
#define WIDE(x) WIDE2(x)
#define APP_VERSION_W WIDE(APP_VERSION)

static std::wstring KeyName(int key, int mods) {
    if (!key) return L"нет";
    std::wstring s;
    if (mods & MOD_CONTROL) s += L"Ctrl+";
    if (mods & MOD_ALT) s += L"Alt+";
    if (mods & MOD_SHIFT) s += L"Shift+";
    wchar_t n[64] = L"";
    LONG sc = (LONG)MapVirtualKeyW(key, MAPVK_VK_TO_VSC) << 16;
    if ((key >= VK_PRIOR && key <= VK_DOWN) || key == VK_INSERT) sc |= 1 << 24;
    GetKeyNameTextW(sc, n, 64);
    return s + n;
}

static void Txt(Gdiplus::Graphics& g, const std::wstring& t, int x, int y, int w, int h, int size,
                Gdiplus::Color c, bool bold = false, bool center = false) {
    using namespace Gdiplus;
    FontFamily fam(L"Segoe UI");
    Font f(&fam, (REAL)size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    StringFormat sf;
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetAlignment(center ? StringAlignmentCenter : StringAlignmentNear);
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);
    SolidBrush b(c);
    g.DrawString(t.c_str(), -1, &f, RectF((REAL)x, (REAL)y, (REAL)w, (REAL)h), &sf, &b);
}

static Gdiplus::Color Rgb(int r, int g, int b, int a = 255) { return Gdiplus::Color((BYTE)a, (BYTE)r, (BYTE)g, (BYTE)b); }

static void Path(Gdiplus::GraphicsPath& p, int x, int y, int w, int h, int rad) {
    const int d = rad * 2;
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
}

// плашка с вертикальным градиентом и рамкой
static void Plate(Gdiplus::Graphics& g, int x, int y, int w, int h, int rad, Gdiplus::Color top,
                  Gdiplus::Color bottom, Gdiplus::Color edge, bool dashed = false) {
    using namespace Gdiplus;
    GraphicsPath p;
    Path(p, x, y, w, h, rad);
    LinearGradientBrush b(Point(x, y - 1), Point(x, y + h + 1), top, bottom);
    g.FillPath(&b, &p);
    Pen pen(edge, 1.2f);
    if (dashed) pen.SetDashStyle(DashStyleDash);
    g.DrawPath(&pen, &p);
}

enum Icon { I_NONE, I_PLUS, I_EYE, I_EYEOFF, I_TRASH, I_KEYS, I_TAG, I_SCREEN, I_MOVE, I_POWER };

// значок 22x22 с центром в (x, y)
static void Draw(Gdiplus::Graphics& g, Icon i, float x, float y, Gdiplus::Color c) {
    using namespace Gdiplus;
    Pen p(c, i == I_PLUS ? 3.0f : 1.8f);
    p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound); p.SetLineJoin(LineJoinRound);
    auto L = [&](float a, float b, float d, float e) { g.DrawLine(&p, x + a, y + b, x + d, y + e); };
    switch (i) {
    case I_PLUS: L(-9, 0, 9, 0); L(0, -9, 0, 9); break;
    case I_EYE: case I_EYEOFF:
        g.DrawBezier(&p, x - 11, y, x - 5, y - 10, x + 5, y - 10, x + 11, y);
        g.DrawBezier(&p, x - 11, y, x - 5, y + 10, x + 5, y + 10, x + 11, y);
        g.DrawEllipse(&p, x - 3.5f, y - 3.5f, 7.0f, 7.0f);
        if (i == I_EYEOFF) L(-9, -9, 9, 9);
        break;
    case I_TRASH: L(-8, -6, 8, -6); L(-3, -9, 3, -9); L(-6, -6, -5, 9); L(-5, 9, 5, 9); L(5, 9, 6, -6); L(-2, -2, -2, 5); L(2, -2, 2, 5); break;
    case I_KEYS:
        g.DrawRectangle(&p, x - 11, y - 7, 22.0f, 14.0f);
        for (int k = -6; k <= 6; k += 4) L((float)k, -3, k + 0.5f, -3);
        L(-5, 3, 5, 3);
        break;
    case I_TAG: L(-9, -2, -1, -9); L(-1, -9, 9, -2); L(9, -2, 9, 2); L(9, 2, 0, 9); L(0, 9, -9, 2); L(-9, 2, -9, -2); g.DrawEllipse(&p, x - 2.0f, y - 5.0f, 3.0f, 3.0f); break;
    case I_SCREEN: g.DrawRectangle(&p, x - 11, y - 9, 22.0f, 15.0f); L(0, 6, 0, 10); L(-6, 10, 6, 10); break;
    case I_MOVE: L(-10, 0, 10, 0); L(0, -10, 0, 10);
        L(-10, 0, -6, -4); L(-10, 0, -6, 4); L(10, 0, 6, -4); L(10, 0, 6, 4);
        L(0, -10, -4, -6); L(0, -10, 4, -6); L(0, 10, -4, 6); L(0, 10, 4, 6); break;
    case I_POWER: g.DrawArc(&p, x - 9, y - 8, 18.0f, 18.0f, -55, 290); L(0, -11, 0, -1); break;
    default: break;
    }
}

static float Wide(Gdiplus::Graphics& g, const std::wstring& t, int size, bool bold) {
    using namespace Gdiplus;
    FontFamily fam(L"Segoe UI");
    Font f(&fam, (REAL)size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    RectF box;
    g.MeasureString(t.c_str(), -1, &f, PointF(0, 0), StringFormat::GenericTypographic(), &box);
    return box.Width;
}

static void Paint(Gdiplus::Graphics& g) {
    using Gdiplus::Color;
    const Color white = Rgb(240, 242, 248), grey = Rgb(150, 159, 176), dark = Rgb(20, 18, 8),
        gold = Rgb(255, 196, 0), red = Rgb(255, 110, 110), edge = Rgb(58, 70, 96);
    {   // фон и косые полосы в шапке
        Gdiplus::LinearGradientBrush bg(Gdiplus::Point(0, 0), Gdiplus::Point(0, UIH), Rgb(17, 23, 37), Rgb(9, 12, 20));
        g.FillRectangle(&bg, 0, 0, UIW, UIH);
        Gdiplus::SolidBrush stripe(Rgb(90, 130, 200, 20));
        Gdiplus::Point a[] = { { 580, 0 }, { 650, 0 }, { 570, 88 }, { 500, 88 } };
        Gdiplus::Point b[] = { { 670, 0 }, { 700, 0 }, { 620, 88 }, { 590, 88 } };
        g.FillPolygon(&stripe, a, 4);
        g.FillPolygon(&stripe, b, 4);
    }
    g_btns.clear();
    auto hot = [&](bool enabled) { return enabled && g_hover == (int)g_btns.size(); };
    auto hit = [&](int x, int y, int w, int h, int cmd) { g_btns.push_back({ { x, y, x + w, y + h }, cmd }); };
    auto button = [&](int x, int y, int w, int h, const std::wstring& t, int cmd, Icon icon = I_NONE,
                      bool enabled = true, int size = 16) {
        const bool on = hot(enabled);
        Plate(g, x, y, w, h, 8, on ? Rgb(58, 70, 98) : Rgb(37, 46, 68), on ? Rgb(44, 54, 78) : Rgb(24, 31, 48), edge);
        const Color c = enabled ? white : grey;
        if (icon == I_NONE) Txt(g, t, x, y, w, h, size, c, false, true);
        else {
            const float total = 34 + Wide(g, t, size, false), left = x + (w - total) / 2;
            Draw(g, icon, left + 11, y + h / 2.0f, c);
            Txt(g, t, (int)left + 30, y, w, h, size, c);
        }
        hit(x, y, w, h, enabled ? cmd : 0);
    };

    // шапка
    Plate(g, 23, 11, 73, 69, 12, Rgb(38, 48, 70), Rgb(22, 29, 45), edge);
    {
        Gdiplus::Pen gp(grey, 5.0f), yp(gold, 5.0f);
        g.DrawRectangle(&gp, 37, 45, 27, 21);
        g.DrawLine(&yp, 52, 51, 66, 39);
        g.DrawRectangle(&yp, 64, 24, 19, 16);
    }
    Txt(g, L"Зеркало", 122, 14, 300, 40, 30, white, true);
    Txt(g, L"Копия части экрана в удобном месте", 124, 51, 420, 24, 17, grey);
    Txt(g, L"v" APP_VERSION_W, 712, 16, 80, 24, 14, grey, false, true);

    // профиль
    {
        const bool on = hot(true);
        Plate(g, 21, 100, 153, 41, 8, on ? Rgb(58, 70, 98) : Rgb(37, 46, 68), Rgb(24, 31, 48), edge);
        Txt(g, L"Профиль", 40, 100, 90, 41, 16, white);
        Gdiplus::Pen p(white, 1.8f);
        g.DrawLine(&p, 144, 118, 150, 124); g.DrawLine(&p, 150, 124, 156, 118);
        hit(21, 100, 153, 41, 94);
    }
    Plate(g, 187, 100, 314, 41, 8, Rgb(24, 31, 48), Rgb(18, 24, 38), edge);
    button(191, 103, 36, 35, L"‹", 92, I_NONE, true, 22);
    Txt(g, g_profile, 232, 100, 224, 41, 17, white, true, true);
    button(461, 103, 36, 35, L"›", 93, I_NONE, true, 22);
    button(520, 100, 130, 41, L"Новый", 90);
    button(659, 100, 129, 41, L"Удалить", 91, I_NONE, Profiles().size() > 1);

    // большая кнопка со свечением
    const bool room = g_copies.size() < MAX_COPIES;
    {
        for (int k = 4; k >= 1 && room; k--) {
            Gdiplus::GraphicsPath p;
            Path(p, 18 - k, 160 - k, 774 + 2 * k, 47 + 2 * k, 10 + k);
            Gdiplus::Pen pen(Rgb(255, 190, 0, 60 / k), 2.0f);
            g.DrawPath(&pen, &p);
        }
        const bool on = hot(room);
        Plate(g, 18, 160, 774, 47, 10, !room ? Rgb(70, 70, 76) : on ? Rgb(255, 222, 70) : Rgb(255, 206, 20),
              !room ? Rgb(55, 55, 60) : on ? Rgb(255, 180, 10) : Rgb(250, 160, 0), room ? Rgb(255, 225, 100) : edge);
        const std::wstring t = room ? L"Выделить область" : L"Занято 3 окна из 3";
        const float left = 405 - (34 + Wide(g, t, 22, true)) / 2;
        const Color c = room ? dark : grey;
        Draw(g, I_PLUS, left + 10, 184, c);
        Txt(g, t, (int)left + 30, 160, 500, 47, 22, c, true);
        hit(18, 160, 774, 47, room ? 80 : 0);
    }

    // карточки окон: занятая выше, свободные ниже
    int y = 222;
    for (int i = 0; i < (int)MAX_COPIES; i++) {
        const int id = 200 + i * 20;
        if (i >= (int)g_copies.size()) {
            Plate(g, 19, y, 772, 104, 10, Rgb(24, 31, 48, 140), Rgb(17, 22, 35, 140), Rgb(80, 94, 124), true);
            Draw(g, I_SCREEN, 321, y + 52.0f, grey);
            Txt(g, L"Свободное место", 350, y, 250, 104, 17, grey);
            y += 115;
            continue;
        }
        const Copy* c = g_copies[i];
        const std::wstring name = c->label.empty() ? L"Окно " + std::to_wstring(i + 1) : c->label;
        Plate(g, 19, y, 772, 104, 10, Rgb(28, 36, 55), Rgb(18, 24, 39), edge);
        Txt(g, name, 34, y + 8, 290, 40, 22, white, true);
        button(334, y + 8, 157, 38, c->sharp ? L"Резкость: макс" : L"Резкость: выкл", id + 7);
        button(503, y + 8, 141, 38, c->off ? L"Скрыто" : L"Показано", id, c->off ? I_EYEOFF : I_EYE);
        button(656, y + 8, 125, 38, L"Удалить", id + 3, I_TRASH);
        Txt(g, L"Размер", 34, y + 55, 80, 37, 16, white);
        button(126, y + 55, 43, 37, L"−", id + 8, I_NONE, true, 22);
        button(178, y + 55, 84, 37, std::to_wstring(c->zoom) + L"%", id + 4, I_NONE, true, 18);
        button(271, y + 55, 43, 37, L"+", id + 9, I_NONE, true, 22);
        button(334, y + 55, 283, 37, L"Клавиша: " + KeyName(c->key, c->mods), id + 2, I_KEYS);
        button(629, y + 55, 152, 37, L"Подпись", id + 1, I_TAG);
        y += 115;
    }
    y += 3;
    button(20, y, 378, 40, g_edit ? L"Закрепить окна" : L"Двигать окна (Ctrl+Alt+E)", 2, I_MOVE);
    button(410, y, 378, 40, g_hidden ? L"Показать всё (F8)" : L"Скрыть всё (F8)", 3, g_hidden ? I_EYE : I_EYEOFF);
    button(20, y + 47, 378, 40, L"Ярлык на рабочий стол", 81, I_SCREEN);
    button(410, y + 47, 378, 40, L"Выйти из программы", 4, I_POWER);

    {   // подвал и жёлтая полоса
        Gdiplus::Pen line(edge, 1.0f), y2(gold, 3.0f);
        const bool busy = !g_busy.empty();
        if (!busy) { g.DrawLine(&line, 20, UIH - 19, 260, UIH - 19); g.DrawLine(&line, 550, UIH - 19, 790, UIH - 19); }
        Txt(g, busy ? L"Заняты другой программой: " + g_busy : L"Крестик сворачивает программу в трей",
            20, UIH - 31, 770, 24, 14, busy ? red : grey, false, true);
        g.DrawLine(&y2, 0, UIH - 2, UIW, UIH - 2);
    }
    Gdiplus::Pen grip(grey, 2.0f);                 // уголок для изменения размера
    for (int k = 5; k <= 15; k += 5) g.DrawLine(&grip, UIW - 3 - k, UIH - 5, UIW - 3, UIH - 8 - k + 3);
}

static int HitBtn(LPARAM lp) {
    POINT p{ (LONG)(GET_X_LPARAM(lp) / g_s), (LONG)(GET_Y_LPARAM(lp) / g_s) };
    for (size_t i = 0; i < g_btns.size(); i++)
        if (g_btns[i].cmd && PtInRect(&g_btns[i].r, p)) return (int)i;
    return -1;
}

static LRESULT CALLBACK UiProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_NCHITTEST: {
        POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(h, &p);
        RECT r; GetClientRect(h, &r);
        const int z = (int)(24 * g_s);
        if (p.x >= r.right - z && p.y >= r.bottom - z && p.x < r.right && p.y < r.bottom) return HTBOTTOMRIGHT;
        break;
    }
    case WM_SIZING: {                    // пропорции сохраняются, за какой край ни тяни
        RECT* r = (RECT*)lp;
        RECT wr, cr; GetWindowRect(h, &wr); GetClientRect(h, &cr);
        const int fw = wr.right - wr.left - cr.right, fh = wr.bottom - wr.top - cr.bottom;
        float k = (wp == WMSZ_TOP || wp == WMSZ_BOTTOM) ? (r->bottom - r->top - fh) / (float)UIH
                                                        : (r->right - r->left - fw) / (float)UIW;
        k = k < 0.7f ? 0.7f : k > 2.5f ? 2.5f : k;
        const int w = (int)(UIW * k) + fw, ht = (int)(UIH * k) + fh;
        if (wp == WMSZ_LEFT || wp == WMSZ_TOPLEFT || wp == WMSZ_BOTTOMLEFT) r->left = r->right - w;
        else r->right = r->left + w;
        if (wp == WMSZ_TOP || wp == WMSZ_TOPLEFT || wp == WMSZ_TOPRIGHT) r->top = r->bottom - ht;
        else r->bottom = r->top + ht;
        return TRUE;
    }
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED && LOWORD(lp)) {
            g_s = min(LOWORD(lp) / (float)UIW, HIWORD(lp) / (float)UIH);
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_EXITSIZEMOVE:                // запомнить размер
        if (FILE* f = _wfopen((g_dir + L"ui2.txt").c_str(), L"w")) { fprintf(f, "%d", (int)(g_s * 1000)); fclose(f); }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT r; GetClientRect(h, &r);
        {
            Gdiplus::Bitmap bmp(r.right, r.bottom, PixelFormat32bppPARGB);
            Gdiplus::Graphics g(&bmp);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            g.ScaleTransform(g_s, g_s);
            Paint(g);
            Gdiplus::Graphics screen(dc);
            screen.DrawImage(&bmp, 0, 0, r.right, r.bottom);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        const int i = HitBtn(lp);
        if (i != g_hover) { g_hover = i; InvalidateRect(h, nullptr, FALSE); }
        return 0;
    }
    case WM_LBUTTONUP: {
        const int i = HitBtn(lp);
        if (i >= 0 && !g_asking) { Do(g_btns[i].cmd); InvalidateRect(h, nullptr, FALSE); }
        return 0;
    }
    case WM_CLOSE: ShowWindow(h, SW_HIDE); return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static void ShowUi() {
    ShowWindow(g_ui, SW_SHOWNORMAL);
    SetForegroundWindow(g_ui);
    InvalidateRect(g_ui, nullptr, FALSE);
}

static void CreateUi() {
    HINSTANCE in = GetModuleHandleW(nullptr);
    HDC dc = GetDC(nullptr);
    g_s = GetDeviceCaps(dc, LOGPIXELSX) / 96.0f;
    ReleaseDC(nullptr, dc);
    if (FILE* f = _wfopen((g_dir + L"ui2.txt").c_str(), L"r")) {
        int v = 0;
        if (fscanf(f, "%d", &v) == 1 && v >= 700 && v <= 2500) g_s = v / 1000.0f;
        fclose(f);
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = UiProc;
    wc.hInstance = in;
    wc.lpszClassName = L"ZUi";
    wc.hIcon = LoadIconW(in, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_THICKFRAME;
    RECT r{ 0, 0, (LONG)(UIW * g_s), (LONG)(UIH * g_s) };
    AdjustWindowRect(&r, style, FALSE);
    g_ui = CreateWindowW(L"ZUi", L"Зеркало", style, CW_USEDEFAULT, CW_USEDEFAULT,
                         r.right - r.left, r.bottom - r.top, nullptr, nullptr, in, nullptr);
    BOOL darkTitle = TRUE;
    DwmSetWindowAttribute(g_ui, 20, &darkTitle, sizeof(darkTitle));
}
