// 保存或删除登录密码（需要管理员权限）。
//   setup.exe 用户名    输入密码，验证正确后保存
//   setup.exe /delete   删除已保存的密码
#include <stdio.h>
#include "secret.h"
#include <lm.h>
#include <sddl.h>

static void Print(const wchar_t* text) {
    DWORD written;
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!WriteConsoleW(out, text, (DWORD)wcslen(text), &written, nullptr)) {
        char utf8[1024];
        int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, sizeof(utf8), nullptr, nullptr);
        if (size > 1) WriteFile(out, utf8, size - 1, &written, nullptr);
    }
}

static int Fail(const wchar_t* what, DWORD error) {
    wchar_t text[128];
    swprintf(text, 128, L"%ls（错误代码 %lu）\n", what, error);
    Print(text);
    return 1;
}

static bool ReadPassword(wchar_t* password, DWORD capacity) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode, length = 0;
    if (!GetConsoleMode(in, &mode)) return false;
    SetConsoleMode(in, (mode | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT) & ~ENABLE_ECHO_INPUT);
    BOOL ok = ReadConsoleW(in, password, capacity - 1, &length, nullptr);
    SetConsoleMode(in, mode);
    Print(L"\n");
    while (length && (password[length - 1] == L'\r' || password[length - 1] == L'\n')) length--;
    password[length] = 0;
    return ok && length;
}

// 判断是本地账户还是微软账户，填好登录用的域和用户名。
static DWORD FindAccount(const wchar_t* name, Login* login) {
    USER_INFO_24* info = nullptr;
    DWORD error = NetUserGetInfo(nullptr, name, 24, (BYTE**)&info);
    if (error) return error;
    bool microsoft = info->usri24_internet_identity && info->usri24_internet_principal_name;
    const wchar_t* user = microsoft ? info->usri24_internet_principal_name : name;
    if (wcslen(user) > 256) {
        error = ERROR_INVALID_PARAMETER;
    } else {
        wcscpy(login->user, user);
        if (microsoft) wcscpy(login->domain, L"MicrosoftAccount");
    }
    NetApiBufferFree(info);
    return error;
}

// 确认登录得到的就是目标 Windows 用户，并记下它的 SID。
static DWORD CheckOwner(HANDLE token, const wchar_t* name, Login* login) {
    BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE], expected[SECURITY_MAX_SID_SIZE];
    wchar_t computer[MAX_COMPUTERNAME_LENGTH + 1], full[300], domain[256];
    DWORD size, sidSize = sizeof(expected), domainSize = 256, length = MAX_COMPUTERNAME_LENGTH + 1;
    SID_NAME_USE use;
    if (!GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size) ||
        !GetComputerNameW(computer, &length))
        return GetLastError();
    // 带上电脑名，避免用户名与电脑名相同时查错对象
    if (swprintf(full, 300, L"%ls\\%ls", computer, name) < 0) return ERROR_INVALID_PARAMETER;
    if (!LookupAccountNameW(nullptr, full, expected, &sidSize, domain, &domainSize, &use))
        return GetLastError();
    PSID actual = ((TOKEN_USER*)buffer)->User.Sid;
    if (!EqualSid(actual, expected)) return ERROR_NO_SUCH_USER;
    wchar_t* text;
    if (!ConvertSidToStringSidW(actual, &text)) return GetLastError();
    wcscpy(login->sid, text);
    LocalFree(text);
    return 0;
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) {
        Print(L"用法: setup.exe 用户名 | setup.exe /delete\n");
        return 1;
    }
    if (!wcscmp(argv[1], L"/delete")) {
        DWORD error = SaveLogin(nullptr);
        if (error && error != ERROR_FILE_NOT_FOUND) return Fail(L"删除密码失败", error);
        Print(L"已删除保存的密码\n");
        return 0;
    }
    Login login = {};
    DWORD error = FindAccount(argv[1], &login);
    if (error) return Fail(L"找不到这个 Windows 用户", error);
    bool microsoft = login.domain[0] != 0;
    Print(microsoft ? L"账户类型: 微软账户\n" : L"账户类型: 本地账户\n");
    Print(L"请输入 ");
    Print(login.user);
    Print(microsoft ? L" 的微软账户密码" : L" 的 Windows 登录密码");
    Print(L"（不是 PIN，输入时不显示）: ");
    if (!ReadPassword(login.password, 257)) return Fail(L"没有读到密码", GetLastError());

    HANDLE token;
    if (!LogonUserW(login.user, microsoft ? login.domain : L".", login.password,
                    LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &token)) {
        error = GetLastError();
        SecureZeroMemory(&login, sizeof(login));
        return Fail(L"密码验证失败，没有保存", error);
    }
    error = CheckOwner(token, argv[1], &login);
    CloseHandle(token);
    if (!error) error = SaveLogin(&login);
    SecureZeroMemory(&login, sizeof(login));
    if (error) return Fail(L"保存失败", error);
    Print(L"密码验证正确，已保存\n");
    return 0;
}
