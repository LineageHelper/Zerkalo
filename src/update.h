// Автообновление с GitHub (подключается внутри zerkalo.cpp).
// В репозитории лежат version.txt (версия и SHA-256) и Zerkalo.exe.
#define APP_VERSION "1.07"
static const wchar_t* UPD_PATH = L"/LineageHelper/Zerkalo/main/";
static const UINT WM_UPDATE = WM_APP + 2;
static bool g_updReady = false;

static bool Download(const wchar_t* name, std::string& out) {
    out.clear();
    HINTERNET s = WinHttpOpen(L"Zerkalo", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!s) return false;
    WinHttpSetTimeouts(s, 5000, 5000, 10000, 20000);
    HINTERNET c = WinHttpConnect(s, L"raw.githubusercontent.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    const std::wstring path = std::wstring(UPD_PATH) + name;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
    bool ok = false;
    DWORD code = 0, len = sizeof(code);
    if (r && WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr) &&
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &len, nullptr) &&
        code == 200) {
        char buf[16384];
        DWORD n = 0;
        while ((ok = !!WinHttpReadData(r, buf, sizeof(buf), &n)) && n) {
            out.append(buf, n);
            if (out.size() > 20 * 1024 * 1024) { ok = false; break; }
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok;
}

static std::string Sha256(const std::string& data) {
    HCRYPTPROV prov = 0;
    HCRYPTHASH hash = 0;
    BYTE d[32];
    DWORD n = 32;
    std::string hex;
    if (CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        if (CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
            if (CryptHashData(hash, (const BYTE*)data.data(), (DWORD)data.size(), 0) &&
                CryptGetHashParam(hash, HP_HASHVAL, d, &n, 0))
                for (DWORD i = 0; i < n; i++) { char t[3]; sprintf(t, "%02x", d[i]); hex += t; }
            CryptDestroyHash(hash);
        }
        CryptReleaseContext(prov, 0);
    }
    return hex;
}

static int VerNum(const char* v) {
    int a = 0, b = 0;
    return sscanf(v, "%d.%d", &a, &b) == 2 ? a * 1000 + b : 0;
}

static std::wstring ExePath() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return p;
}

// фоновый поток: проверить, скачать, подменить exe; перезапуск делает главное окно
static DWORD WINAPI UpdateThread(LPVOID wnd) {
    std::string info, exe;
    if (!Download(L"version.txt", info)) return 0;
    char ver[16] = "", sum[80] = "";
    if (sscanf(info.c_str(), "%15s %79s", ver, sum) != 2 || VerNum(ver) <= VerNum(APP_VERSION)) return 0;
    if (!Download(L"Zerkalo.exe", exe) || exe.size() < 2 || exe.compare(0, 2, "MZ") || _stricmp(Sha256(exe).c_str(), sum))
        return 0;                        // неполный или не тот файл - остаёмся на старой версии
    const std::wstring me = ExePath(), fresh = me + L".new", old = me + L".old";
    FILE* f = _wfopen(fresh.c_str(), L"wb");
    if (!f) return 0;
    const bool written = fwrite(exe.data(), 1, exe.size(), f) == exe.size();
    if (fclose(f) != 0 || !written) { DeleteFileW(fresh.c_str()); return 0; }
    DeleteFileW(old.c_str());
    if (!MoveFileW(me.c_str(), old.c_str())) { DeleteFileW(fresh.c_str()); return 0; }
    if (!MoveFileW(fresh.c_str(), me.c_str())) { MoveFileW(old.c_str(), me.c_str()); return 0; }
    PostMessageW((HWND)wnd, WM_UPDATE, 0, 0);
    return 0;
}

