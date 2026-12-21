#include "platform/KeyStore.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>

#pragma comment(lib, "advapi32.lib")

namespace bb::platform
{
namespace
{
// Windows Credential Manager (CredWriteW / CredReadW): a generic credential per name, for this user
// on this computer, shown as "Beatbench Native/<name>" in Control Panel > Credential Manager.
class WindowsKeyStore final : public KeyStore
{
public:
    juce::String read (const juce::String& name) override
    {
        PCREDENTIALW c = nullptr;
        if (! CredReadW (target (name).toWideCharPointer(), CRED_TYPE_GENERIC, 0, &c))
            return {};
        juce::String s = juce::String::fromUTF8 (reinterpret_cast<const char*> (c->CredentialBlob), static_cast<int> (c->CredentialBlobSize));
        SecureZeroMemory (c->CredentialBlob, c->CredentialBlobSize);
        CredFree (c);
        return s;
    }

    bool write (const juce::String& name, const juce::String& secret) override
    {
        const auto t = target (name);
        const auto user = juce::String ("Beatbench");
        juce::MemoryBlock blob (secret.toRawUTF8(), secret.getNumBytesAsUTF8());
        CREDENTIALW c {};
        c.Type = CRED_TYPE_GENERIC;
        c.TargetName = const_cast<LPWSTR> (t.toWideCharPointer());
        c.CredentialBlobSize = static_cast<DWORD> (blob.getSize());
        c.CredentialBlob = static_cast<LPBYTE> (blob.getData());
        c.Persist = CRED_PERSIST_LOCAL_MACHINE;
        c.UserName = const_cast<LPWSTR> (user.toWideCharPointer());
        const bool ok = CredWriteW (&c, 0) != FALSE;
        SecureZeroMemory (blob.getData(), blob.getSize());
        return ok;
    }

    void remove (const juce::String& name) override { CredDeleteW (target (name).toWideCharPointer(), CRED_TYPE_GENERIC, 0); }

private:
    static juce::String target (const juce::String& name) { return "Beatbench Native/" + name; }
};
} // namespace

KeyStore& KeyStore::system()
{
    static WindowsKeyStore store;
    return store;
}
} // namespace bb::platform
