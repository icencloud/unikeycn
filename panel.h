// Bảng điều khiển: 2 cột, công tắc kiểu hiện đại (include sau Child, SaveDict, LoadMacros)
static HWND hPanel;
static HFONT fTitle;
enum { ID_SOUND = 303, ID_SYNCTEXT = 500, ID_PASS = 501, ID_SYNCON = 502, ID_SYNCOFF = 503, ID_HK = 600, ID_HKSAVE = 620, ID_HKDEF = 621 };
static const struct { int id; const wchar_t *text; } CHECKS[] = {
    {ID_VIET, L"Gõ tiếng Việt"}, {ID_TELEX, L"Kiểu Telex"}, {ID_VNI, L"Kiểu VNI"},
    {302, L"Tự viết hoa đầu câu"}, {300, L"Gợi ý và học từ"}, {ID_PREVIEW, L"Xem lại trước khi dán"},
    {ID_SOUND, L"Âm báo khi đổi V/E"}, {ID_AUTORUN, L"Khởi động cùng Windows"}};
const int NCHECK = 8;

static bool IsOn(int id) {
    switch (id) {
    case ID_VIET: return sh.vietKey != 0;
    case ID_TELEX: return sh.inMethod == TELEX_INPUT;
    case ID_VNI: return sh.inMethod == VNI_INPUT;
    case 302: return autoCap;
    case 300: return LoadedSuggest;
    case ID_PREVIEW: return LoadSetting(L"preview", 1) != 0;
    case ID_SOUND: return LoadSetting(L"sound", 1) != 0;
    default: return AutoRun();
    }
}

static void PanelRefresh() {
    if (!hPanel) return;
    for (auto &c : CHECKS) InvalidateRect(GetDlgItem(hPanel, c.id), 0, TRUE);
    SetDlgItemTextW(hPanel, ID_SYNCTEXT, syncDir.empty() ? L"Đang tắt" : syncDir.c_str());
}

// Vẽ nút công tắc và nút bấm bo góc
static void DrawButton(const DRAWITEMSTRUCT *d) {
    wchar_t text[64]; GetWindowTextW(d->hwndItem, text, 64);
    RECT r = d->rcItem;
    bool toggle = d->CtlID < 500, down = (d->itemState & ODS_SELECTED) != 0;
    FillRect(d->hDC, &r, (HBRUSH)GetStockObject(WHITE_BRUSH));
    SetBkMode(d->hDC, TRANSPARENT);
    HGDIOBJ oldPen = SelectObject(d->hDC, GetStockObject(NULL_PEN));
    HBRUSH b;
    if (toggle) {
        bool on = IsOn(d->CtlID);
        int h = Px(20), w = Px(38), y = (r.top + r.bottom - h) / 2, x = r.right - w - Px(2);
        b = CreateSolidBrush(on ? RGB(37, 99, 235) : RGB(203, 213, 225));
        HGDIOBJ old = SelectObject(d->hDC, b);
        RoundRect(d->hDC, x, y, x + w, y + h, h, h);
        SelectObject(d->hDC, GetStockObject(WHITE_BRUSH));
        int kx = on ? x + w - h + Px(2) : x + Px(2);
        Ellipse(d->hDC, kx, y + Px(2), kx + h - Px(3), y + h - Px(1));
        SelectObject(d->hDC, old);
        SetTextColor(d->hDC, RGB(30, 41, 59));
        DrawTextW(d->hDC, text, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    } else {
        bool primary = d->CtlID == ID_SYNCON || d->CtlID == ID_HKSAVE;
        b = CreateSolidBrush(primary ? (down ? RGB(29, 78, 216) : RGB(37, 99, 235))
                                     : (down ? RGB(203, 213, 225) : RGB(241, 245, 249)));
        HGDIOBJ old = SelectObject(d->hDC, b);
        RoundRect(d->hDC, r.left, r.top, r.right, r.bottom, Px(8), Px(8));
        SelectObject(d->hDC, old);
        SetTextColor(d->hDC, primary ? RGB(255, 255, 255) : RGB(30, 41, 59));
        DrawTextW(d->hDC, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    DeleteObject(b);
    SelectObject(d->hDC, oldPen);
    if (d->itemState & ODS_FOCUS && !(d->itemState & ODS_NOFOCUSRECT)) DrawFocusRect(d->hDC, &d->rcItem);
}

static void EnableSync() {
    wchar_t pass[128] = L"", path[MAX_PATH] = L"";
    GetDlgItemTextW(hPanel, ID_PASS, pass, 128);
    if (lstrlenW(pass) < 8) { MessageBoxW(hPanel, L"Nhập mật khẩu đồng bộ từ 8 ký tự.", L"UniKey-CN", 0); return; }
    BROWSEINFOW bi = {}; bi.hwndOwner = hPanel; bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    bi.lpszTitle = L"Chọn một thư mục trong OneDrive / Google Drive / Dropbox";
    PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&bi);
    if (!id) return;
    BOOL ok = SHGetPathFromIDListW(id, path); CoTaskMemFree(id);
    if (!ok) return;
    SaveDict(ExeDir());
    syncDir = std::wstring(path) + L"\\"; syncPass = pass; SaveSyncConfig();
    CopyFileW((ExeDir() + L"macro.txt").c_str(), (syncDir + L"macro.txt").c_str(), TRUE);
    LoadDict(ExeDir()); SaveDict(ExeDir()); LoadMacros();
    SetDlgItemTextW(hPanel, ID_PASS, L"");
    PanelRefresh();
    MessageBoxW(hPanel, syncBad ? L"Có file của PC khác không mở được: kiểm tra mật khẩu." : L"Đã bật đồng bộ.", L"UniKey-CN", 0);
}

static void ApplyHotkeys() {
    WORD v[HK_COUNT];
    for (int i = 0; i < HK_COUNT; i++) {
        v[i] = (WORD)SendDlgItemMessageW(hPanel, ID_HK + i, HKM_GETHOTKEY, 0, 0);
        BYTE key = LOBYTE(v[i]), mod = HIBYTE(v[i]) & 7;
        bool fkey = key >= VK_F1 && key <= VK_F24;
        const wchar_t *err = 0;
        if (key && !fkey && !(mod & 6)) err = L"Phím tắt cần có Ctrl hoặc Alt (trừ F1-F24).";
        for (int j = 0; j < i; j++)
            if (key && LOBYTE(v[j]) == key && (HIBYTE(v[j]) & 7) == mod) err = L"Hai chức năng đang trùng phím tắt.";
        if (err) { MessageBoxW(hPanel, err, L"UniKey-CN", MB_ICONWARNING); return; }
    }
    for (int i = 0; i < HK_COUNT; i++) SaveHotkey(i, v[i]);
    MessageBoxW(hPanel, L"Đã lưu phím tắt.", L"UniKey-CN", MB_ICONINFORMATION);
}

static void ShowHotkeys() {
    for (int i = 0; i < HK_COUNT; i++) SendDlgItemMessageW(hPanel, ID_HK + i, HKM_SETHOTKEY, hk[i], 0);
}

static LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_COMMAND && HIWORD(wp) == BN_CLICKED) {
        int id = LOWORD(wp);
        if (id == ID_SYNCON) EnableSync();
        else if (id == ID_SYNCOFF) { syncDir.clear(); SaveSyncConfig(); LoadDict(ExeDir()); LoadMacros(); PanelRefresh(); }
        else if (id == ID_HKSAVE) ApplyHotkeys();
        else if (id == ID_HKDEF) { for (int i = 0; i < HK_COUNT; i++) SaveHotkey(i, HK_DEF[i]); ShowHotkeys(); }
        else if (id == ID_SOUND) {
            DWORD v = !IsOn(ID_SOUND);
            RegSetKeyValueW(HKEY_CURRENT_USER, CFG, L"sound", REG_DWORD, &v, sizeof(v));
            PanelRefresh();
        } else if (id < 500) { SendMessageW(hMain, WM_COMMAND, id, 0); PanelRefresh(); }
        return 0;
    }
    if (m == WM_DRAWITEM) { DrawButton((const DRAWITEMSTRUCT *)lp); return TRUE; }
    if (m == WM_CTLCOLORSTATIC || m == WM_CTLCOLOREDIT) {
        SetBkColor((HDC)wp, RGB(255, 255, 255));
        SetTextColor((HDC)wp, RGB(30, 41, 59));
        return (LRESULT)GetStockObject(WHITE_BRUSH);
    }
    if (m == WM_DESTROY) { hPanel = 0; return 0; }
    return DefWindowProcW(h, m, wp, lp);
}

static void Title(const wchar_t *text, int x, int y) {
    HWND t = Child(hPanel, L"STATIC", text, 0, x, y, 320, 24, 0);
    SendMessageW(t, WM_SETFONT, (WPARAM)fTitle, TRUE);
}
static void Button(const wchar_t *text, int x, int y, int w, int id) {
    Child(hPanel, L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, x, y, w, 30, id);
}

static void ShowPanel() {
    if (hPanel) { SetForegroundWindow(hPanel); return; }
    if (!fTitle) fTitle = CreateFontW(-Px(17), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    // kích thước tính theo vùng nội dung (client), không tính thanh tiêu đề
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = {0, 0, Px(760), Px(500)};
    AdjustWindowRectEx(&r, style, FALSE, 0);
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int W = r.right - r.left, H = r.bottom - r.top;
    hPanel = CreateWindowExW(0, L"UniKeyCNPanel", L"UniKey-CN", style,
                             (wa.left + wa.right - W) / 2, (wa.top + wa.bottom - H) / 2, W, H, 0, 0, 0, 0);
    Title(L"Tính năng", 24, 16);
    int y = 48;
    for (int i = 0; i < NCHECK; i++, y += 34) Button(CHECKS[i].text, 24, y, 320, CHECKS[i].id);
    Title(L"Gõ tắt và dữ liệu", 24, 336);
    Button(L"Sửa gõ tắt", 24, 368, 100, ID_MACRO_EDIT);
    Button(L"Nạp lại", 134, 368, 100, ID_MACRO_LOAD);
    Button(L"Xóa dữ liệu học", 244, 368, 116, 301);
    Child(hPanel, L"STATIC", L"Ctrl+Shift: đổi V/E\nTab: nhận gợi ý\n1-5: chọn gợi ý (kiểu VNI: Ctrl+1-5)", 0, 24, 414, 330, 66, 0);

    Title(L"Phím tắt", 396, 16);
    for (int i = 0; i < HK_COUNT; i++) {
        Child(hPanel, L"STATIC", HK_LABEL[i], 0, 396, 52 + i * 34, 170, 22, 0);
        Child(hPanel, HOTKEY_CLASSW, L"", WS_BORDER | WS_TABSTOP, 570, 48 + i * 34, 166, 26, ID_HK + i);
    }
    Button(L"Lưu phím tắt", 570, 222, 166, ID_HKSAVE);
    Button(L"Mặc định", 460, 222, 100, ID_HKDEF);

    Title(L"Đồng bộ cloud", 396, 272);
    Child(hPanel, L"STATIC", L"", SS_PATHELLIPSIS, 396, 302, 340, 22, ID_SYNCTEXT);
    Child(hPanel, L"STATIC", L"Mật khẩu đồng bộ (giống nhau trên mọi PC)", 0, 396, 330, 340, 22, 0);
    Child(hPanel, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_PASSWORD | ES_AUTOHSCROLL, 396, 354, 340, 26, ID_PASS);
    Button(L"Chọn thư mục và bật", 396, 392, 210, ID_SYNCON);
    Button(L"Tắt đồng bộ", 616, 392, 120, ID_SYNCOFF);
    ShowHotkeys();
    PanelRefresh();
    ShowWindow(hPanel, SW_SHOW);
    SetForegroundWindow(hPanel);
}
