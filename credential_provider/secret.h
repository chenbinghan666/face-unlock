// 用 LSA 私有数据保存登录凭据：只有管理员和 SYSTEM（登录界面）能读取。
#pragma once
#include <windows.h>
#include <ntsecapi.h>
#include <wchar.h>
#include <new>

struct Login {
    wchar_t domain[32];     // 本地账户为空，微软账户为 MicrosoftAccount
    wchar_t user[257];      // 本地用户名，或微软账户的邮箱
    wchar_t password[257];
    wchar_t sid[185];       // 对应的 Windows 账户 SID，验证密码时取得
};

inline LSA_UNICODE_STRING LsaString(const wchar_t* text) {
    LSA_UNICODE_STRING s;
    s.Buffer = const_cast<wchar_t*>(text);
    s.Length = (USHORT)(wcslen(text) * sizeof(wchar_t));
    s.MaximumLength = s.Length + sizeof(wchar_t);
    return s;
}

inline DWORD OpenPolicy(ACCESS_MASK access, LSA_HANDLE* policy) {
    LSA_OBJECT_ATTRIBUTES attributes = {};
    return LsaNtStatusToWinError(LsaOpenPolicy(nullptr, &attributes, access, policy));
}

// login 为空表示删除。
inline DWORD SaveLogin(const Login* login) {
    LSA_HANDLE policy;
    DWORD error = OpenPolicy(POLICY_CREATE_SECRET, &policy);
    if (error) return error;
    LSA_UNICODE_STRING key = LsaString(L"L$FaceUnlock"), data = {};
    data.Buffer = (wchar_t*)login;
    data.Length = data.MaximumLength = sizeof(Login);
    error = LsaNtStatusToWinError(LsaStorePrivateData(policy, &key, login ? &data : nullptr));
    LsaClose(policy);
    return error;
}

inline DWORD ReadLogin(Login* login) {
    LSA_HANDLE policy;
    DWORD error = OpenPolicy(POLICY_GET_PRIVATE_INFORMATION, &policy);
    if (error) return error;
    LSA_UNICODE_STRING key = LsaString(L"L$FaceUnlock"), *data = nullptr;
    error = LsaNtStatusToWinError(LsaRetrievePrivateData(policy, &key, &data));
    LsaClose(policy);
    if (error) return error;
    if (!data) return ERROR_FILE_NOT_FOUND;
    if (data->Length == sizeof(Login)) {
        memcpy(login, data->Buffer, sizeof(Login));
        login->domain[31] = login->user[256] = login->password[256] = login->sid[184] = 0;
    } else {
        error = ERROR_INVALID_DATA;
    }
    if (data->Buffer) SecureZeroMemory(data->Buffer, data->Length);
    LsaFreeMemory(data);
    return error;
}
