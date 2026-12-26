// SPDX-License-Identifier: GPL-3.0-or-later
// Local software decoder. All decoder objects die before entering guest code.
// Reference: Microsoft Learn, H.264 Video Decoder and IMFTransform.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#if defined(_WIN32) && defined(_MSC_VER) && !defined(S4_NO_MF_VIDEO)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <wmcodecdsp.h>
#include <codecapi.h>
#include <wrl/client.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "wmcodecdspuuid.lib")
#pragma comment(lib, "strmiids.lib")
#define S4_HAS_MF_VIDEO 1
#endif

namespace s4_video {
struct Packet { const uint8_t* bytes; uint32_t length; };
#ifdef S4_HAS_MF_VIDEO
using Microsoft::WRL::ComPtr;
struct Runtime {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool active = (SUCCEEDED(com) || com == RPC_E_CHANGED_MODE) &&
                  SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    ~Runtime() {
        if (active) MFShutdown();
        if (SUCCEEDED(com)) CoUninitialize();
    }
};

inline bool sample(DWORD size, ComPtr<IMFSample>& s, const uint8_t* data = nullptr) {
    ComPtr<IMFMediaBuffer> b;
    if (!size || size > (64u << 20) || FAILED(MFCreateSample(&s)) ||
        FAILED(MFCreateMemoryBuffer(size, &b)) || FAILED(s->AddBuffer(b.Get()))) return false;
    if (data) {
        BYTE* p;
        if (FAILED(b->Lock(&p, nullptr, nullptr))) return false;
        std::memcpy(p, data, size);
        if (FAILED(b->Unlock()) || FAILED(b->SetCurrentLength(size))) return false;
    }
    return true;
}

struct Decoder {
    ComPtr<IMFTransform> codec;
    MFT_OUTPUT_STREAM_INFO info{};
    uint32_t stride = 0;
    const uint32_t width, height;
    static constexpr LONGLONG interval = 333333; // unique internal packet labels
    LONGLONG desired;
    bool output_type() {
        for (DWORD i = 0; i < 32; ++i) {
            ComPtr<IMFMediaType> t;
            GUID format;
            if (FAILED(codec->GetOutputAvailableType(0, i, &t))) break;
            if (FAILED(t->GetGUID(MF_MT_SUBTYPE, &format)) || format != MFVideoFormat_NV12) continue;
            UINT32 w, h;
            if (FAILED(MFGetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, &w, &h)) || w != width || h != height ||
                FAILED(codec->SetOutputType(0, t.Get(), 0)) || FAILED(codec->GetOutputStreamInfo(0, &info))) return false;
            stride = MFGetAttributeUINT32(t.Get(), MF_MT_DEFAULT_STRIDE, w);
            return stride >= width && stride <= 16384;
        }
        return false;
    }
    bool init() {
        if (FAILED(CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&codec)))) return false;
        // No device manager, GPU surface or renderer. Prefer one CPU worker.
        ComPtr<IMFAttributes> attrs;
        if (SUCCEEDED(codec->GetAttributes(&attrs))) {
            attrs->SetUINT32(CODECAPI_AVDecVideoAcceleration_H264, 0);
            attrs->SetUINT32(CODECAPI_AVDecNumWorkerThreads, 1);
            attrs->SetUINT32(CODECAPI_AVLowLatencyMode, 1);
        }
        ComPtr<IMFMediaType> t;
        return SUCCEEDED(MFCreateMediaType(&t)) &&
               SUCCEEDED(t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) &&
               SUCCEEDED(t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264)) &&
               SUCCEEDED(MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, width, height)) &&
               SUCCEEDED(MFSetAttributeRatio(t.Get(), MF_MT_FRAME_RATE, 30, 1)) &&
               SUCCEEDED(t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive)) &&
               SUCCEEDED(codec->SetInputType(0, t.Get(), 0)) && output_type() &&
               SUCCEEDED(codec->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0)) &&
               SUCCEEDED(codec->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0));
    }
    bool pull(std::vector<uint8_t>& nv12) {
        for (int pass = 0; pass < 64; ++pass) {
            ComPtr<IMFSample> out;
            const bool supplies = (info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) != 0;
            if (!supplies && !sample(info.cbSize, out)) return false;
            MFT_OUTPUT_DATA_BUFFER buf{0, out.Get(), 0, nullptr};
            DWORD flags = 0;
            HRESULT hr = codec->ProcessOutput(0, 1, &buf, &flags);
            if (buf.pEvents) buf.pEvents->Release();
            if (supplies && buf.pSample) out.Attach(buf.pSample);
            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return true;
            if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
                if (!output_type()) return false;
                continue;
            }
            if (FAILED(hr) || !out || (buf.dwStatus & MFT_OUTPUT_DATA_BUFFER_NO_SAMPLE)) return false;
            LONGLONG stamp;
            if (FAILED(out->GetSampleTime(&stamp))) return false;
            if (stamp != desired) continue;
            if (!nv12.empty()) return false;
            ComPtr<IMFMediaBuffer> block;
            if (FAILED(out->ConvertToContiguousBuffer(&block))) return false;
            const auto rows = height + height / 2;
            nv12.resize(width * rows);
            BYTE* p;
            DWORD size;
            if (FAILED(block->Lock(&p, nullptr, &size))) return false;
            const bool fits = size == stride * rows;
            if (fits) {
                for (uint32_t y = 0; y != rows; ++y)
                    std::memcpy(nv12.data() + y * width, p + y * stride, width);
            }
            if (FAILED(block->Unlock()) || !fits) return false;
        }
        return false;
    }
};

inline bool decode(const std::vector<Packet>& packets, uint32_t width, uint32_t height,
                   std::vector<uint8_t>& nv12) {
    if (packets.empty() || !width || !height || width > 2800 || height > 1408) return false;
    Runtime runtime;
    Decoder d{{}, {}, 0, width, height, LONGLONG(packets.size() - 1) * Decoder::interval};
    if (!runtime.active || !d.init()) return false;
    LONGLONG stamp = 0;
    for (auto packet : packets) {
        ComPtr<IMFSample> in;
        if (!sample(packet.length, in, packet.bytes) ||
            FAILED(in->SetSampleTime(stamp)) || FAILED(in->SetSampleDuration(Decoder::interval)) ||
            FAILED(d.codec->ProcessInput(0, in.Get(), 0)) || !d.pull(nv12)) return false;
        stamp += Decoder::interval;
    }
    return SUCCEEDED(d.codec->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0)) &&
           d.pull(nv12) && !nv12.empty();
}
#else
inline bool decode(const std::vector<Packet>&, uint32_t, uint32_t, std::vector<uint8_t>&) {
    return false;
}
#endif
} // namespace s4_video
