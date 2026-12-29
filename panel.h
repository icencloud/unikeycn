// Bảng điều khiển (include vào main.cpp sau các hàm Child, SaveDict, LoadMacros)
static HWND hPanel;
static const struct { int id; const wchar_t *text; } CHECKS[] = {
    {ID_VIET, L"Bật tiếng Việt (Ctrl+Shift)"}, {ID_TELEX, L"Kiểu Telex"}, {ID_VNI, L"Kiểu VNI"},
    {302, L"Tự viết hoa đầu câu"}, {300, L"Gợi ý và học từ"}, {ID_PREVIEW, L"Xem lại trước khi dán"},
    {ID_AUTORUN, L"Khởi động cùng Windows"}};

static void PanelRefresh() {
    if (!hPanel) return;
    bool on[] = {sh.vietKey != 0, sh.inMethod == TELEX_INPUT, sh.inMethod == VNI_INPUT, autoCap,
                 LoadedSuggest, LoadSetting(L"preview", 1) != 0, AutoRun()};
    for (int i = 0; i < 7; i++) CheckDlgButton(hPanel, CHECKS[i].id, on[i]);
    SetDlgItemTextW(hPanel, 500, syncDir.empty() ? L"Đồng bộ: đang tắt" : (L"Đồng bộ: " + syncDir).c_str());
}

static void EnableSync() {
    wchar_t pass[128] = L"", path[MAX_PATH] = L"";
    GetDlgItemTextW(hPanel, 501, pass, 128);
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
    SetDlgItemTextW(hPanel, 501, L"");
    PanelRefresh();
    MessageBoxW(hPanel, syncBad ? L"Có file của PC khác không mở được: kiểm tra mật khẩu." : L"Đã bật đồng bộ.", L"UniKey-CN", 0);
}

static LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_COMMAND) {
        int id = LOWORD(wp);
        if (id == 502) EnableSync();
        else if (id == 503) { syncDir.clear(); SaveSyncConfig(); LoadDict(ExeDir()); LoadMacros(); PanelRefresh(); }
        else if (id != 501 && id != 500) { SendMessageW(hMain, WM_COMMAND, id, 0); PanelRefresh(); }
        return 0;
    }
    if (m == WM_DESTROY) { hPanel = 0; return 0; }
    return DefWindowProcW(h, m, wp, lp);
}

static void ShowPanel() {
    if (hPanel) { SetForegroundWindow(hPanel); return; }
    hPanel = CreateWindowExW(0, L"UniKeyCNPanel", L"UniKey-CN", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                             CW_USEDEFAULT, CW_USEDEFAULT, Px(400), Px(550), 0, 0, 0, 0);
    int y = 10;
    for (auto &c : CHECKS) { Child(hPanel, L"BUTTON", c.text, BS_AUTOCHECKBOX, 16, y, 340, 24, c.id); y += 26; }
    Child(hPanel, L"BUTTON", L"Sửa gõ tắt", 0, 16, 200, 112, 30, ID_MACRO_EDIT);
    Child(hPanel, L"BUTTON", L"Nạp lại", 0, 136, 200, 112, 30, ID_MACRO_LOAD);
    Child(hPanel, L"BUTTON", L"Xóa dữ liệu học", 0, 256, 200, 112, 30, 301);
    Child(hPanel, L"STATIC", L"", SS_PATHELLIPSIS, 16, 245, 352, 20, 500);
    Child(hPanel, L"STATIC", L"Mật khẩu đồng bộ (giống nhau trên mọi PC):", 0, 16, 270, 352, 20, 0);
    Child(hPanel, L"EDIT", L"", WS_BORDER | ES_PASSWORD | ES_AUTOHSCROLL, 16, 292, 352, 24, 501);
    Child(hPanel, L"BUTTON", L"Chọn thư mục và bật", 0, 16, 324, 170, 30, 502);
    Child(hPanel, L"BUTTON", L"Tắt đồng bộ", 0, 198, 324, 170, 30, 503);
    Child(hPanel, L"STATIC", L"Phím tắt:\nCtrl+Shift+F8  dịch ô chat sang tiếng Trung\nCtrl+Shift+F7  dịch chữ bôi đen\nCtrl+Shift+F6  dịch chữ trong ảnh\nCtrl+Shift+F9  đọc chính tả (VN/EN)\nTab  nhận gợi ý", 0, 16, 370, 352, 110, 0);
    PanelRefresh();
    ShowWindow(hPanel, SW_SHOW);
    SetForegroundWindow(hPanel);
}
