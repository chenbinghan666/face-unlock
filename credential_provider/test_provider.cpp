// 离线测试：不安装、不接触登录界面，用假凭据模拟登录界面的调用过程。
#include <windows.h>
#include <ntsecapi.h>
#include <stdio.h>
struct Login;
static DWORD FakeLogin(Login* login);
#define LOAD_LOGIN FakeLogin
#include "provider.cpp"

static DWORD g_loginError = 0;
static bool g_microsoft = false;
static DWORD FakeLogin(Login* login) {
    if (g_loginError) return g_loginError;
    wcscpy(login->domain, g_microsoft ? L"MicrosoftAccount" : L"");
    wcscpy(login->user, g_microsoft ? L"someone@example.com" : L"测试用户");
    wcscpy(login->sid, L"S-1-5-21-1-2-3-1001");
    wcscpy(login->password, L"测试-pass 1");
    return 0;
}

static int g_failed = 0;
#define CHECK(x) do { bool ok_ = (x); printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); if (!ok_) g_failed++; } while (0)

struct Events final : ICredentialProviderEvents {
    LONG refs = 1;
    HANDLE changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    UINT_PTR context = 0;
    IFACEMETHODIMP QueryInterface(REFIID, void** out) override { *out = nullptr; return E_NOINTERFACE; }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
    IFACEMETHODIMP_(ULONG) Release() override { return InterlockedDecrement(&refs); }
    IFACEMETHODIMP CredentialsChanged(UINT_PTR c) override { context = c; SetEvent(changed); return S_OK; }
};

static bool Same(const BYTE* base, const UNICODE_STRING& s, const wchar_t* expected) {
    return s.Length == wcslen(expected) * 2 && !memcmp(base + (ULONG_PTR)s.Buffer, expected, s.Length);
}

static void Serialize(ICredentialProvider* provider, KERB_LOGON_SUBMIT_TYPE type) {
    ICredentialProviderCredential* credential = nullptr;
    CHECK(provider->GetCredentialAt(0, &credential) == S_OK);
    ICredentialProviderCredential2* v2 = nullptr;
    CHECK(credential->QueryInterface(IID_ICredentialProviderCredential2, (void**)&v2) == S_OK);
    PWSTR sid = nullptr;
    CHECK(v2->GetUserSid(&sid) == S_OK && !wcscmp(sid, L"S-1-5-21-1-2-3-1001"));
    CoTaskMemFree(sid);
    v2->Release();
    CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE response;
    CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION s;
    PWSTR text;
    CREDENTIAL_PROVIDER_STATUS_ICON icon;
    CHECK(credential->GetSerialization(&response, &s, &text, &icon) == S_OK);
    CHECK(response == CPGSR_RETURN_CREDENTIAL_FINISHED && s.clsidCredentialProvider == CLSID_FaceUnlock);
    auto* k = (KERB_INTERACTIVE_UNLOCK_LOGON*)s.rgbSerialization;
    Login expected = {};
    FakeLogin(&expected);
    CHECK(k->Logon.MessageType == type);
    wchar_t computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD length = ARRAYSIZE(computer);
    GetComputerNameW(computer, &length);
    CHECK(Same(s.rgbSerialization, k->Logon.LogonDomainName, g_microsoft ? L"MicrosoftAccount" : computer));
    CHECK(Same(s.rgbSerialization, k->Logon.UserName, expected.user));
    CHECK(Same(s.rgbSerialization, k->Logon.Password, expected.password));
    CHECK((ULONG_PTR)k->Logon.Password.Buffer + k->Logon.Password.Length == s.cbSerialization);
    CoTaskMemFree(s.rgbSerialization);
    g_loginError = ERROR_FILE_NOT_FOUND;
    CHECK(FAILED(credential->GetSerialization(&response, &s, &text, &icon)) && !s.rgbSerialization);
    g_loginError = 0;
    credential->Release();
}

int main() {
    CoInitialize(nullptr);
    IClassFactory* factory;
    ICredentialProvider* provider;
    CHECK(DllGetClassObject(CLSID_FaceUnlock, IID_IClassFactory, (void**)&factory) == S_OK);
    CHECK(DllGetClassObject(IID_IUnknown, IID_IClassFactory, (void**)&provider) == CLASS_E_CLASSNOTAVAILABLE);
    CHECK(factory->CreateInstance(nullptr, IID_ICredentialProvider, (void**)&provider) == S_OK);
    CHECK(provider->SetUsageScenario(CPUS_CREDUI, 0) == E_NOTIMPL);
    CHECK(provider->SetUsageScenario(CPUS_LOGON, 0) == S_OK);

    Events events;
    DWORD count, selected;
    BOOL autoLogon;
    CHECK(provider->Advise(&events, 42) == S_OK);
    provider->GetCredentialCount(&count, &selected, &autoLogon);
    CHECK(count == 0 && !autoLogon);

    // 后台程序比登录界面晚启动，也要能收到信号
    Sleep(100);
    HANDLE approved = CreateEventW(nullptr, FALSE, FALSE, EVENT_NAME);
    SetEvent(approved);
    CHECK(WaitForSingleObject(events.changed, 3000) == WAIT_OBJECT_0 && events.context == 42);
    provider->GetCredentialCount(&count, &selected, &autoLogon);
    CHECK(count == 1 && selected == 0 && autoLogon);
    Serialize(provider, KerbInteractiveLogon);
    provider->GetCredentialCount(&count, &selected, &autoLogon);
    CHECK(count == 0 && !autoLogon);

    g_microsoft = true;
    provider->SetUsageScenario(CPUS_UNLOCK_WORKSTATION, 0);
    SetEvent(approved);
    CHECK(WaitForSingleObject(events.changed, 3000) == WAIT_OBJECT_0);
    provider->GetCredentialCount(&count, &selected, &autoLogon);
    CHECK(count == 1);
    Serialize(provider, KerbWorkstationUnlockLogon);

    CHECK(provider->UnAdvise() == S_OK);
    SetEvent(approved);
    CHECK(WaitForSingleObject(events.changed, 300) == WAIT_TIMEOUT);
    for (int i = 0; i < 200; i++) {
        provider->Advise(&events, i);
        provider->UnAdvise();
    }
    provider->Release();
    CHECK(events.refs == 1);
    CHECK(DllCanUnloadNow() == S_OK);
    printf(g_failed ? "FAILED: %d\n" : "ALL OK\n", g_failed);
    return g_failed;
}
