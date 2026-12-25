#pragma once
// Đồng bộ qua thư mục cloud. Mỗi PC ghi file riêng (AES-256-GCM) nên không đụng nhau.
#include <windows.h>
#include <bcrypt.h>
#include <dpapi.h>
#include <string>

static std::wstring syncDir, syncPass;  // syncDir rỗng = tắt đồng bộ
static const wchar_t *SKEY = L"Software\\UniKeyCN";

static std::wstring PcName() {
    wchar_t n[64]; DWORD len = 64;
    return GetComputerNameW(n, &len) ? std::wstring(n, len) : L"PC";
}

// seal=true: mã hóa. Định dạng: salt(16) nonce(12) tag(16) dữ liệu
static bool Crypt(bool seal, const std::string &in, std::string &out) {
    if (!seal && in.size() < 44) return false;
    UCHAR head[44] = {0}, key[32];
    if (seal) BCryptGenRandom(0, head, 28, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    else memcpy(head, in.data(), 44);
    BCRYPT_ALG_HANDLE sha = 0, aes = 0; BCRYPT_KEY_HANDLE k = 0;
    bool ok = !BCryptOpenAlgorithmProvider(&sha, BCRYPT_SHA256_ALGORITHM, 0, BCRYPT_ALG_HANDLE_HMAC_FLAG)
        && !BCryptDeriveKeyPBKDF2(sha, (PUCHAR)syncPass.data(), (ULONG)syncPass.size() * 2, head, 16, 20000, key, 32, 0)
        && !BCryptOpenAlgorithmProvider(&aes, BCRYPT_AES_ALGORITHM, 0, 0)
        && !BCryptSetProperty(aes, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof(BCRYPT_CHAIN_MODE_GCM), 0)
        && !BCryptGenerateSymmetricKey(aes, &k, 0, 0, key, 32, 0);
    if (ok) {
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce = head + 16; info.cbNonce = 12; info.pbTag = head + 28; info.cbTag = 16;
        std::string src = seal ? in : in.substr(44), dst(src.size(), 0);
        ULONG n = 0;
        ok = !(seal ? BCryptEncrypt : BCryptDecrypt)(k, (PUCHAR)src.data(), (ULONG)src.size(), &info, 0, 0,
                                                     (PUCHAR)dst.data(), (ULONG)dst.size(), &n, 0);
        if (ok) out = seal ? std::string((char *)head, 44) + dst : dst;
    }
    if (k) BCryptDestroyKey(k);
    if (aes) BCryptCloseAlgorithmProvider(aes, 0);
    if (sha) BCryptCloseAlgorithmProvider(sha, 0);
    return ok;
}

static void SaveSyncConfig() {
    RegSetKeyValueW(HKEY_CURRENT_USER, SKEY, L"syncdir", REG_SZ, syncDir.c_str(), (DWORD)(syncDir.size() + 1) * 2);
    DATA_BLOB in = {(DWORD)syncPass.size() * 2, (BYTE *)syncPass.data()}, out = {};
    if (!syncPass.empty() && CryptProtectData(&in, 0, 0, 0, 0, 0, &out)) {
        RegSetKeyValueW(HKEY_CURRENT_USER, SKEY, L"syncpass", REG_BINARY, out.pbData, out.cbData);
        LocalFree(out.pbData);
    }
}
static void LoadSyncConfig() {
    wchar_t dir[MAX_PATH] = L""; DWORD n = sizeof(dir);
    RegGetValueW(HKEY_CURRENT_USER, SKEY, L"syncdir", RRF_RT_REG_SZ, 0, dir, &n);
    BYTE blob[2048]; DWORD size = sizeof(blob);
    DATA_BLOB in = {0, blob}, out = {};
    if (!RegGetValueW(HKEY_CURRENT_USER, SKEY, L"syncpass", RRF_RT_REG_BINARY, 0, blob, &size)) {
        in.cbData = size;
        if (CryptUnprotectData(&in, 0, 0, 0, 0, 0, &out)) {
            syncPass.assign((wchar_t *)out.pbData, out.cbData / 2); syncDir = dir; LocalFree(out.pbData);
        }
    }
}
