// 人脸解锁 Credential Provider。
// 平时不显示任何登录选项；收到后台程序的信号后，才提供一个自动提交的凭据。
#include <initguid.h>
#include <windows.h>
#include <credentialprovider.h>
#include <shlwapi.h>
#include "secret.h"

#ifndef LOAD_LOGIN
#define LOAD_LOGIN ReadLogin
#endif

// {7B1E5C52-3F0A-4D6E-9A57-2C8D41F6E0B3}，与 install.ps1 保持一致
static const CLSID CLSID_FaceUnlock =
    {0x7b1e5c52, 0x3f0a, 0x4d6e, {0x9a, 0x57, 0x2c, 0x8d, 0x41, 0xf6, 0xe0, 0xb3}};
static const wchar_t EVENT_NAME[] = L"Local\\FaceUnlockApproved";
static const ULONGLONG APPROVAL_MS = 15000;  // 信号的有效时间

static LONG g_refs = 0;
static HMODULE g_module = nullptr;

static HRESULT CopyText(const wchar_t* text, PWSTR* out) { return SHStrDupW(text, out); }

// 把用户名和密码打包成 LSA 需要的格式，字符串指针改为相对偏移。
static HRESULT PackLogin(const Login& login, bool unlock, BYTE** out, ULONG* size) {
    wchar_t computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD length = ARRAYSIZE(computer);
    if (!GetComputerNameW(computer, &length)) return HRESULT_FROM_WIN32(GetLastError());

    const wchar_t* domain = login.domain[0] ? login.domain : computer;
    const wchar_t* text[3] = {domain, login.user, login.password};
    ULONG total = sizeof(KERB_INTERACTIVE_UNLOCK_LOGON);
    for (const wchar_t* t : text) total += (ULONG)(wcslen(t) * sizeof(wchar_t));
    BYTE* buffer = (BYTE*)CoTaskMemAlloc(total);
    if (!buffer) return E_OUTOFMEMORY;
    ZeroMemory(buffer, total);

    auto* packed = (KERB_INTERACTIVE_UNLOCK_LOGON*)buffer;
    packed->Logon.MessageType = unlock ? KerbWorkstationUnlockLogon : KerbInteractiveLogon;
    UNICODE_STRING* target[3] = {&packed->Logon.LogonDomainName, &packed->Logon.UserName,
                                 &packed->Logon.Password};
    ULONG offset = sizeof(KERB_INTERACTIVE_UNLOCK_LOGON);
    for (int i = 0; i < 3; i++) {
        USHORT bytes = (USHORT)(wcslen(text[i]) * sizeof(wchar_t));
        memcpy(buffer + offset, text[i], bytes);
        target[i]->Length = target[i]->MaximumLength = bytes;
        target[i]->Buffer = (PWSTR)(ULONG_PTR)offset;
        offset += bytes;
    }
    *out = buffer;
    *size = total;
    return S_OK;
}

static HRESULT NegotiatePackage(ULONG* package) {
    HANDLE lsa;
    NTSTATUS status = LsaConnectUntrusted(&lsa);
    if (status < 0) return HRESULT_FROM_WIN32(LsaNtStatusToWinError(status));
    char text[] = "Negotiate";
    LSA_STRING name = {(USHORT)strlen(text), (USHORT)sizeof(text), text};
    status = LsaLookupAuthenticationPackage(lsa, &name, package);
    LsaDeregisterLogonProcess(lsa);
    return status < 0 ? HRESULT_FROM_WIN32(LsaNtStatusToWinError(status)) : S_OK;
}

class Credential final : public ICredentialProviderCredential2 {
public:
    Credential(bool unlock) : refs_(1), unlock_(unlock) { InterlockedIncrement(&g_refs); }

    IFACEMETHODIMP QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (id == IID_IUnknown || id == IID_ICredentialProviderCredential ||
            id == IID_ICredentialProviderCredential2) {
            *out = static_cast<ICredentialProviderCredential2*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    IFACEMETHODIMP_(ULONG) Release() override {
        LONG refs = InterlockedDecrement(&refs_);
        if (!refs) delete this;
        return refs;
    }

    IFACEMETHODIMP Advise(ICredentialProviderCredentialEvents*) override { return S_OK; }
    IFACEMETHODIMP UnAdvise() override { return S_OK; }
    IFACEMETHODIMP SetSelected(BOOL* autoLogon) override {
        *autoLogon = TRUE;
        return S_OK;
    }
    IFACEMETHODIMP SetDeselected() override { return S_OK; }
    IFACEMETHODIMP GetFieldState(DWORD field, CREDENTIAL_PROVIDER_FIELD_STATE* state,
                                 CREDENTIAL_PROVIDER_FIELD_INTERACTIVE_STATE* interactive) override {
        if (field != 0) return E_INVALIDARG;
        *state = CPFS_DISPLAY_IN_BOTH;
        *interactive = CPFIS_NONE;
        return S_OK;
    }
    IFACEMETHODIMP GetStringValue(DWORD field, PWSTR* text) override {
        return field == 0 ? CopyText(L"人脸解锁", text) : E_INVALIDARG;
    }
    IFACEMETHODIMP GetBitmapValue(DWORD, HBITMAP*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetCheckboxValue(DWORD, BOOL*, PWSTR*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetSubmitButtonValue(DWORD, DWORD*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetComboBoxValueCount(DWORD, DWORD*, DWORD*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetComboBoxValueAt(DWORD, DWORD, PWSTR*) override { return E_NOTIMPL; }
    IFACEMETHODIMP SetStringValue(DWORD, PCWSTR) override { return E_NOTIMPL; }
    IFACEMETHODIMP SetCheckboxValue(DWORD, BOOL) override { return E_NOTIMPL; }
    IFACEMETHODIMP SetComboBoxSelectedValue(DWORD, DWORD) override { return E_NOTIMPL; }
    IFACEMETHODIMP CommandLinkClicked(DWORD) override { return E_NOTIMPL; }

    IFACEMETHODIMP GetSerialization(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* response,
                                    CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* result,
                                    PWSTR* statusText,
                                    CREDENTIAL_PROVIDER_STATUS_ICON* icon) override {
        *response = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
        *statusText = nullptr;
        *icon = CPSI_NONE;
        ZeroMemory(result, sizeof(*result));

        Login login = {};
        DWORD error = LOAD_LOGIN(&login);
        HRESULT hr = HRESULT_FROM_WIN32(error);
        if (SUCCEEDED(hr)) hr = NegotiatePackage(&result->ulAuthenticationPackage);
        if (SUCCEEDED(hr))
            hr = PackLogin(login, unlock_, &result->rgbSerialization, &result->cbSerialization);
        SecureZeroMemory(&login, sizeof(login));
        if (FAILED(hr)) return hr;
        result->clsidCredentialProvider = CLSID_FaceUnlock;
        *response = CPGSR_RETURN_CREDENTIAL_FINISHED;
        return S_OK;
    }
    IFACEMETHODIMP ReportResult(NTSTATUS, NTSTATUS, PWSTR* text,
                                CREDENTIAL_PROVIDER_STATUS_ICON* icon) override {
        *text = nullptr;  // 使用系统自带的错误提示
        *icon = CPSI_NONE;
        return S_OK;
    }
    // 把凭据归到对应账户名下，而不是“其他用户”。
    IFACEMETHODIMP GetUserSid(PWSTR* out) override {
        *out = nullptr;
        Login login = {};
        DWORD error = LOAD_LOGIN(&login);
        SecureZeroMemory(login.password, sizeof(login.password));
        if (error) return HRESULT_FROM_WIN32(error);
        return CopyText(login.sid, out);
    }

private:
    ~Credential() { InterlockedDecrement(&g_refs); }
    LONG refs_;
    bool unlock_;
};

class Provider final : public ICredentialProvider {
public:
    Provider() : refs_(1) { InterlockedIncrement(&g_refs); }

    IFACEMETHODIMP QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (id == IID_IUnknown || id == IID_ICredentialProvider) {
            *out = static_cast<ICredentialProvider*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    IFACEMETHODIMP_(ULONG) Release() override {
        LONG refs = InterlockedDecrement(&refs_);
        if (!refs) delete this;
        return refs;
    }

    IFACEMETHODIMP SetUsageScenario(CREDENTIAL_PROVIDER_USAGE_SCENARIO scenario, DWORD) override {
        // Windows 10 以后，锁屏解锁也可能以 CPUS_LOGON 出现，两种都要支持
        if (scenario != CPUS_LOGON && scenario != CPUS_UNLOCK_WORKSTATION) return E_NOTIMPL;
        unlock_ = scenario == CPUS_UNLOCK_WORKSTATION;
        return S_OK;
    }
    IFACEMETHODIMP SetSerialization(const CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION*) override {
        return E_NOTIMPL;
    }

    IFACEMETHODIMP Advise(ICredentialProviderEvents* events, UINT_PTR context) override {
        UnAdvise();
        stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stop_) return HRESULT_FROM_WIN32(GetLastError());
        Watch* watch = new (std::nothrow) Watch{this, events, context, nullptr, nullptr};
        if (!watch) return E_OUTOFMEMORY;
        // 线程持有自己的句柄和引用，即使登录界面先释放本对象也不会访问无效内存
        if (!DuplicateHandle(GetCurrentProcess(), stop_, GetCurrentProcess(), &watch->stop, 0,
                             FALSE, DUPLICATE_SAME_ACCESS) ||
            !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)&g_module,
                                &watch->module)) {
            HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
            if (watch->stop) CloseHandle(watch->stop);
            delete watch;
            return hr;
        }
        AddRef();
        events->AddRef();
        thread_ = CreateThread(nullptr, 0, WatchThread, watch, 0, nullptr);
        if (!thread_) {
            HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
            events->Release();
            CloseHandle(watch->stop);
            FreeLibrary(watch->module);
            delete watch;
            Release();
            return hr;
        }
        return S_OK;
    }
    IFACEMETHODIMP UnAdvise() override {
        if (stop_) {
            SetEvent(stop_);
            CloseHandle(stop_);
            stop_ = nullptr;
        }
        if (thread_) {
            WaitForSingleObject(thread_, 1000);  // 有限等待，避免卡住登录界面
            CloseHandle(thread_);
            thread_ = nullptr;
        }
        return S_OK;
    }

    IFACEMETHODIMP GetFieldDescriptorCount(DWORD* count) override {
        *count = 1;
        return S_OK;
    }
    IFACEMETHODIMP GetFieldDescriptorAt(DWORD index,
                                        CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR** out) override {
        *out = nullptr;
        if (index != 0) return E_INVALIDARG;
        auto* field = (CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR*)CoTaskMemAlloc(sizeof(**out));
        if (!field) return E_OUTOFMEMORY;
        ZeroMemory(field, sizeof(*field));
        field->cpft = CPFT_LARGE_TEXT;
        HRESULT hr = CopyText(L"人脸解锁", &field->pszLabel);
        if (FAILED(hr)) {
            CoTaskMemFree(field);
            return hr;
        }
        *out = field;
        return S_OK;
    }

    IFACEMETHODIMP GetCredentialCount(DWORD* count, DWORD* selected, BOOL* autoLogon) override {
        // 每次信号只用一次：密码错误时不会反复提交，以免触发账户锁定
        LONGLONG approved = InterlockedExchange64(&approvedAt_, 0);
        bool ready = approved && GetTickCount64() - (ULONGLONG)approved < APPROVAL_MS;
        *count = ready ? 1 : 0;
        *selected = ready ? 0 : CREDENTIAL_PROVIDER_NO_DEFAULT;
        *autoLogon = ready;
        return S_OK;
    }
    IFACEMETHODIMP GetCredentialAt(DWORD index, ICredentialProviderCredential** out) override {
        *out = nullptr;
        if (index != 0) return E_INVALIDARG;
        *out = new (std::nothrow) Credential(unlock_);
        return *out ? S_OK : E_OUTOFMEMORY;
    }

private:
    struct Watch {
        Provider* provider;
        ICredentialProviderEvents* events;
        UINT_PTR context;
        HANDLE stop;
        HMODULE module;
    };

    ~Provider() {
        UnAdvise();
        InterlockedDecrement(&g_refs);
    }

    // 等待后台程序的信号，然后通知登录界面重新读取凭据。
    static DWORD WINAPI WatchThread(void* parameter) {
        Watch* watch = (Watch*)parameter;
        HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        HANDLE approved = nullptr;
        for (;;) {
            if (!approved) approved = OpenEventW(SYNCHRONIZE, FALSE, EVENT_NAME);
            if (!approved) {  // 后台程序还没启动，稍后再找
                if (WaitForSingleObject(watch->stop, 500) != WAIT_TIMEOUT) break;
                continue;
            }
            HANDLE handles[2] = {watch->stop, approved};
            if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) break;
            InterlockedExchange64(&watch->provider->approvedAt_, (LONGLONG)GetTickCount64());
            watch->events->CredentialsChanged(watch->context);
        }
        if (approved) CloseHandle(approved);
        watch->events->Release();
        CloseHandle(watch->stop);
        watch->provider->Release();
        HMODULE module = watch->module;
        delete watch;
        if (SUCCEEDED(com)) CoUninitialize();
        FreeLibraryAndExitThread(module, 0);
        return 0;
    }

    LONG refs_;
    bool unlock_ = false;
    HANDLE stop_ = nullptr;
    HANDLE thread_ = nullptr;
    LONGLONG approvedAt_ = 0;
};

class Factory final : public IClassFactory {
public:
    IFACEMETHODIMP QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (id == IID_IUnknown || id == IID_IClassFactory) {
            *out = this;
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return 2; }  // 静态对象，不需要计数
    IFACEMETHODIMP_(ULONG) Release() override { return 1; }
    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID id, void** out) override {
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        Provider* provider = new (std::nothrow) Provider();
        if (!provider) return E_OUTOFMEMORY;
        HRESULT hr = provider->QueryInterface(id, out);
        provider->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override {
        if (lock) InterlockedIncrement(&g_refs);
        else InterlockedDecrement(&g_refs);
        return S_OK;
    }
};

static Factory g_factory;

STDAPI DllGetClassObject(REFCLSID clsid, REFIID id, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    return clsid == CLSID_FaceUnlock ? g_factory.QueryInterface(id, out)
                                     : CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow() { return g_refs ? S_FALSE : S_OK; }

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}
