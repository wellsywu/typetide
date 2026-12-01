#include "Credentials.h"
#include <windows.h>
#include <wincred.h>

namespace {
constexpr wchar_t kTarget[] = L"TypeTide/OpenAICompatibleApiKey";
constexpr wchar_t kExplainTarget[] = L"TypeTide/ExplainApiKey";
constexpr wchar_t kTavilyTarget[] = L"TypeTide/TavilyApiKey";
constexpr wchar_t kBochaTarget[] = L"TypeTide/BochaApiKey";

std::string load(const wchar_t* target) {
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &credential)) return {};

    std::string key;
    if (credential->CredentialBlob && credential->CredentialBlobSize) {
        const char* bytes = reinterpret_cast<const char*>(credential->CredentialBlob);
        key.assign(bytes, bytes + credential->CredentialBlobSize);
    }
    CredFree(credential);
    return key;
}

bool save(const wchar_t* target, const std::string& key) {
    if (key.empty()) {
        return CredDeleteW(target, CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    }

    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR>(target);
    credential.CredentialBlobSize = static_cast<DWORD>(key.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(key.data()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credential.UserName = const_cast<LPWSTR>(L"TypeTide");
    return CredWriteW(&credential, 0) != FALSE;
}
} // namespace

namespace credentials {

std::string LoadCloudApiKey() { return load(kTarget); }
bool SaveCloudApiKey(const std::string& key) { return save(kTarget, key); }
std::string LoadExplainApiKey() { return load(kExplainTarget); }
bool SaveExplainApiKey(const std::string& key) { return save(kExplainTarget, key); }
std::string LoadTavilyApiKey() { return load(kTavilyTarget); }
bool SaveTavilyApiKey(const std::string& key) { return save(kTavilyTarget, key); }
std::string LoadBochaApiKey() { return load(kBochaTarget); }
bool SaveBochaApiKey(const std::string& key) { return save(kBochaTarget, key); }

} // namespace credentials
