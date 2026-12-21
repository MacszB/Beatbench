#include "platform/windows/MediaFoundationDecoder.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mferror.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <propvarutil.h>
 #include <wrl/client.h>

 #pragma comment(lib, "mfplat.lib")
 #pragma comment(lib, "mfreadwrite.lib")
 #pragma comment(lib, "mfuuid.lib")
 #pragma comment(lib, "propsys.lib")

namespace bb::platform
{
using Microsoft::WRL::ComPtr;

juce::Result decodeWithMediaFoundation (const juce::File& file, std::vector<std::vector<float>>& channels, double& sampleRate, double maxSeconds)
{
    channels.clear();
    sampleRate = 0;
    const HRESULT co = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    const bool coOwned = SUCCEEDED (co);
    if (FAILED (MFStartup (MF_VERSION, MFSTARTUP_LITE)))
    {
        if (coOwned)
            CoUninitialize();
        return juce::Result::fail ("Media Foundation is not available");
    }
    juce::String error;
    {
        ComPtr<IMFSourceReader> reader;
        if (FAILED (MFCreateSourceReaderFromURL (file.getFullPathName().toWideCharPointer(), nullptr, &reader)))
            error = "could not be read";
        if (error.isEmpty())
        {
            reader->SetStreamSelection (static_cast<DWORD> (MF_SOURCE_READER_ALL_STREAMS), FALSE);
            reader->SetStreamSelection (static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
            ComPtr<IMFMediaType> want;
            MFCreateMediaType (&want);
            want->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            want->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_Float);
            if (FAILED (reader->SetCurrentMediaType (static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, want.Get())))
                error = "has no audio Windows can decode";
        }
        UINT32 chans = 0, rate = 0;
        if (error.isEmpty())
        {
            ComPtr<IMFMediaType> got;
            reader->GetCurrentMediaType (static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM), &got);
            got->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &chans);
            got->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
            if (chans == 0 || rate == 0)
                error = "has no audio";
            // the length, to refuse very long files before decoding them
            PROPVARIANT dur;
            PropVariantInit (&dur);
            if (maxSeconds > 0 && SUCCEEDED (reader->GetPresentationAttribute (static_cast<DWORD> (MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &dur)))
            {
                ULONGLONG hns = 0;
                if (SUCCEEDED (PropVariantToUInt64 (dur, &hns)) && hns / 1e7 > maxSeconds)
                    error = "longer than the limit";
            }
            PropVariantClear (&dur);
        }
        if (error.isEmpty())
        {
            const UINT32 keep = std::min (2u, chans);
            channels.assign (keep, {});
            for (;;)
            {
                DWORD flags = 0;
                ComPtr<IMFSample> sample;
                if (FAILED (reader->ReadSample (static_cast<DWORD> (MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, nullptr, &sample)))
                {
                    error = "could not be decoded";
                    break;
                }
                if (sample != nullptr)
                {
                    ComPtr<IMFMediaBuffer> buffer;
                    sample->ConvertToContiguousBuffer (&buffer);
                    BYTE* data = nullptr;
                    DWORD bytes = 0;
                    if (buffer != nullptr && SUCCEEDED (buffer->Lock (&data, nullptr, &bytes)))
                    {
                        const auto* f = reinterpret_cast<const float*> (data);
                        const size_t frames = bytes / sizeof (float) / chans;
                        for (UINT32 c = 0; c < keep; ++c)
                            for (size_t i = 0; i < frames; ++i)
                                channels[c].push_back (f[i * chans + c]);
                        buffer->Unlock();
                    }
                }
                if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                    break;
                if (maxSeconds > 0 && ! channels.empty() && channels[0].size() > maxSeconds * rate)
                {
                    error = "longer than the limit";
                    break;
                }
            }
            sampleRate = rate;
            if (error.isEmpty() && (channels.empty() || channels[0].empty()))
                error = "has no audio";
        }
    }
    MFShutdown();
    if (coOwned)
        CoUninitialize();
    if (error.isNotEmpty())
    {
        channels.clear();
        return juce::Result::fail (error);
    }
    return juce::Result::ok();
}
} // namespace bb::platform
#endif
