#include "platform/Loopback.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#pragma comment(lib, "mmdevapi.lib")
#pragma comment(lib, "ole32.lib")

namespace bb::platform
{
namespace
{
using Microsoft::WRL::ComPtr;

struct Event
{
    HANDLE h = CreateEventW (nullptr, FALSE, FALSE, nullptr);
    Event() = default;
    Event (const Event&) = delete;
    Event& operator= (const Event&) = delete;
    ~Event() { CloseHandle (h); }
};

// (kept alive by Windows until it has answered, which can be after we stopped waiting)
class Ready final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, Microsoft::WRL::FtmBase, IActivateAudioInterfaceCompletionHandler>
{
public:
    STDMETHOD (ActivateCompleted) (IActivateAudioInterfaceAsyncOperation*) override
    {
        SetEvent (done.h);
        return S_OK;
    }
    Event done;
};

WAVEFORMATEX stereo (DWORD rate)
{
    WAVEFORMATEX f {};
    f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    f.nChannels = 2;
    f.nSamplesPerSec = rate;
    f.wBitsPerSample = 32;
    f.nBlockAlign = 8;
    f.nAvgBytesPerSec = rate * 8;
    return f;
}

// everything but this program
ComPtr<IAudioClient> withoutUs (const WAVEFORMATEX& f)
{
    AUDIOCLIENT_ACTIVATION_PARAMS p {};
    p.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    p.ProcessLoopbackParams.TargetProcessId = GetCurrentProcessId();
    p.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
    PROPVARIANT v {};
    v.vt = VT_BLOB;
    v.blob.cbSize = sizeof (p);
    v.blob.pBlobData = reinterpret_cast<BYTE*> (&p);
    auto ready = Microsoft::WRL::Make<Ready>();
    ComPtr<IActivateAudioInterfaceAsyncOperation> op;
    if (ready == nullptr || FAILED (ActivateAudioInterfaceAsync (VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof (IAudioClient), &v, ready.Get(), &op)))
        return nullptr;
    if (WaitForSingleObject (ready->done.h, 4000) != WAIT_OBJECT_0)
        return nullptr;
    HRESULT hr = E_FAIL;
    ComPtr<IUnknown> u;
    ComPtr<IAudioClient> c;
    if (FAILED (op->GetActivateResult (&hr, &u)) || FAILED (hr) || u == nullptr || FAILED (u.As (&c)))
        return nullptr;
    if (FAILED (c->Initialize (AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 2000000, 0, &f, nullptr)))
        return nullptr;
    return c;
}
// everything the default output plays
ComPtr<IAudioClient> everything (const WAVEFORMATEX& f)
{
    ComPtr<IMMDeviceEnumerator> e;
    ComPtr<IMMDevice> d;
    ComPtr<IAudioClient> c;
    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS (&e))) || FAILED (e->GetDefaultAudioEndpoint (eRender, eConsole, &d))
        || FAILED (d->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**> (c.GetAddressOf()))))
        return nullptr;
    if (FAILED (c->Initialize (AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 2000000, 0, &f, nullptr)))
        return nullptr;
    return c;
}
} // namespace

Heard hearPc (double seconds, double patience, const std::atomic<bool>& stop, const std::function<void (double)>& progress)
{
    Heard out;
    out.channels.resize (2);
    const HRESULT com = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    {
        const auto f = stereo (48000);
        ComPtr<IAudioClient> client = withoutUs (f);
        out.withoutUs = client != nullptr;
        if (client == nullptr)
            client = everything (f);
        ComPtr<IAudioCaptureClient> capture;
        if (client == nullptr || FAILED (client->GetService (IID_PPV_ARGS (&capture))) || FAILED (client->Start()))
            out.error = "Windows didn't let me listen to the PC's sound.";
        else
        {
            const auto now = [] { return juce::Time::getMillisecondCounterHiRes() / 1000; };
            const auto wanted = static_cast<size_t> (seconds * out.sampleRate), enough = static_cast<size_t> (12 * out.sampleRate);
            double lastSound = now(), told = 0;
            size_t quiet = 0; // silent samples at the end of what's kept
            bool lost = false;
            while (! stop && ! lost && out.channels[0].size() < wanted)
            {
                Sleep (15);
                UINT32 next = 0;
                while (! (lost = FAILED (capture->GetNextPacketSize (&next))) && next > 0)
                {
                    BYTE* data = nullptr;
                    UINT32 n = 0;
                    DWORD flags = 0;
                    if (FAILED (capture->GetBuffer (&data, &n, &flags, nullptr, nullptr)))
                    {
                        lost = true;
                        break;
                    }
                    const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr;
                    const auto* s = reinterpret_cast<const float*> (data);
                    for (UINT32 i = 0; i < n; ++i)
                    {
                        const float l = silent ? 0.0f : s[i * 2], r = silent ? 0.0f : s[i * 2 + 1];
                        const bool sound = std::abs (l) + std::abs (r) > 2e-4f;
                        if (sound)
                        {
                            quiet = 0;
                            lastSound = now();
                        }
                        else
                            ++quiet;
                        if (sound || ! out.channels[0].empty()) // (it starts with the song)
                        {
                            out.channels[0].push_back (l);
                            out.channels[1].push_back (r);
                        }
                    }
                    capture->ReleaseBuffer (n);
                }
                const double still = now() - lastSound;
                // the song was stopped: what there is may do, or it starts over
                if (still > 2.5 && ! out.channels[0].empty())
                {
                    if (out.channels[0].size() - std::min (quiet, out.channels[0].size()) >= enough)
                        break;
                    for (auto& c : out.channels)
                        c.clear();
                    quiet = 0;
                }
                if (still > patience)
                    break;
                if (now() - told > .25)
                {
                    told = now();
                    if (progress)
                        progress (static_cast<double> (out.channels[0].size()) / out.sampleRate);
                }
            }
            client->Stop();
            for (auto& c : out.channels)
                c.resize (c.size() - std::min (quiet, c.size()));
        }
    }
    if (SUCCEEDED (com))
        CoUninitialize();
    return out;
}
} // namespace bb::platform
