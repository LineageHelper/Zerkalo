// Режим «Резкость»: сами берём кусок с экрана, усиливаем края и увеличиваем (Catmull-Rom).
struct Sharp {
    std::vector<uint32_t> prev, out;
    int w = 0, h = 0;            // размер готовой картинки
};

static void Enlarge(const std::vector<uint32_t>& src, int sw, int sh, std::vector<uint32_t>& dst, int dw, int dh) {
    // 1) резкость на исходных пикселях: максимум, amount = 1.8
    std::vector<float> a((size_t)sw * sh * 3);
    for (int y = 0; y < sh; y++)
        for (int x = 0; x < sw; x++)
            for (int k = 0; k < 3; k++) {
                auto px = [&](int i, int j) {
                    i = i < 0 ? 0 : i >= sw ? sw - 1 : i;
                    j = j < 0 ? 0 : j >= sh ? sh - 1 : j;
                    return (int)((src[(size_t)j * sw + i] >> (k * 8)) & 255);
                };
                const float v = (float)px(x, y);
                const float blur = (4 * v + 2 * (px(x - 1, y) + px(x + 1, y) + px(x, y - 1) + px(x, y + 1)) +
                                    px(x - 1, y - 1) + px(x + 1, y - 1) + px(x - 1, y + 1) + px(x + 1, y + 1)) / 16.0f;
                a[((size_t)y * sw + x) * 3 + k] = v + 1.8f * (v - blur);
            }
    // 2) увеличение: сначала по ширине, потом по высоте
    struct Tap { int i[4]; float w[4]; };
    auto taps = [](int from, int to) {
        std::vector<Tap> t(to);
        for (int d = 0; d < to; d++) {
            const float s = (d + 0.5f) * from / to - 0.5f;
            const int b = (int)floorf(s);
            const float f = s - b, f2 = f * f, f3 = f2 * f;
            const float w[4] = { -0.5f * f3 + f2 - 0.5f * f, 1.5f * f3 - 2.5f * f2 + 1,
                                 -1.5f * f3 + 2 * f2 + 0.5f * f, 0.5f * f3 - 0.5f * f2 };
            for (int k = 0; k < 4; k++) {
                const int i = b - 1 + k;
                t[d].i[k] = i < 0 ? 0 : i >= from ? from - 1 : i;
                t[d].w[k] = w[k];
            }
        }
        return t;
    };
    const std::vector<Tap> tx = taps(sw, dw), ty = taps(sh, dh);
    std::vector<float> mid((size_t)dw * sh * 3);
    for (int y = 0; y < sh; y++)
        for (int x = 0; x < dw; x++) {
            float* o = &mid[((size_t)y * dw + x) * 3];
            for (int n = 0; n < 4; n++) {
                const float* p = &a[((size_t)y * sw + tx[x].i[n]) * 3];
                for (int k = 0; k < 3; k++) o[k] += p[k] * tx[x].w[n];
            }
        }
    dst.resize((size_t)dw * dh);
    for (int y = 0; y < dh; y++) {
        const float* r[4];
        for (int n = 0; n < 4; n++) r[n] = &mid[(size_t)ty[y].i[n] * dw * 3];
        for (int x = 0; x < dw; x++) {
            uint32_t px = 0;
            for (int k = 0; k < 3; k++) {
                float v = 0;
                for (int n = 0; n < 4; n++) v += r[n][x * 3 + k] * ty[y].w[n];
                px |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : (int)(v + 0.5f)) << (k * 8);
            }
            dst[(size_t)y * dw + x] = px;
        }
    }
}

static BITMAPINFO Info(int w, int h) {
    BITMAPINFO bi{};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB };
    return bi;
}

// снять кусок окна источника с экрана
static bool Grab(HWND src, const RECT& area, std::vector<uint32_t>& px) {
    const int w = area.right - area.left, h = area.bottom - area.top;
    POINT p{ area.left, area.top };
    if (w < 1 || h < 1 || !ClientToScreen(src, &p)) return false;
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
    BITMAPINFO bi = Info(w, h);
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bmp) {
        HGDIOBJ old = SelectObject(mem, bmp);
        ok = BitBlt(mem, 0, 0, w, h, screen, p.x, p.y, SRCCOPY) != 0;
        GdiFlush();
        if (ok) px.assign((uint32_t*)bits, (uint32_t*)bits + (size_t)w * h);
        SelectObject(mem, old);
        DeleteObject(bmp);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return ok;
}
