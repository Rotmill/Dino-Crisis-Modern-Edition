// Pictures by the decoders of Windows (wic.h)
#include "wic.h"

#ifndef WIN32_LEAN_AND_MEAN   // 07.12.2026 (S109): the game (its build of the texture pack import) defines it on its command line
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincodec.h>

namespace dc {

namespace {
template <class T> struct Com {   // a COM pointer released at the end of its block
    T* p = nullptr;
    ~Com() {
        if (p) p->Release();
    }
};
}  // namespace

bool wic_decode(const uint8_t* data, size_t n, int& w, int& h, int& channels, std::vector<uint8_t>& rgba) {
    if (!data || !n || n > 0xFFFFFFFFu) return false;
    // the import's threads: COM of their own (on a thread where it is on already - as it is there)
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool ok = false;
    {
        Com<IWICImagingFactory> f;
        Com<IWICStream> s;
        Com<IWICBitmapDecoder> dec;
        Com<IWICBitmapFrameDecode> fr;
        Com<IWICFormatConverter> cv;
        UINT W = 0, H = 0;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f.p))) &&
            SUCCEEDED(f.p->CreateStream(&s.p)) && SUCCEEDED(s.p->InitializeFromMemory(const_cast<BYTE*>(data), (DWORD)n)) &&
            SUCCEEDED(f.p->CreateDecoderFromStream(s.p, nullptr, WICDecodeMetadataCacheOnDemand, &dec.p)) &&
            SUCCEEDED(dec.p->GetFrame(0, &fr.p)) && SUCCEEDED(fr.p->GetSize(&W, &H)) && W && H && W <= 16384 && H <= 16384 &&
            SUCCEEDED(f.p->CreateFormatConverter(&cv.p)) &&
            SUCCEEDED(cv.p->Initialize(fr.p, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                       WICBitmapPaletteTypeCustom))) {
            std::vector<uint8_t> px((size_t)W * H * 4);
            if (SUCCEEDED(cv.p->CopyPixels(nullptr, W * 4, (UINT)px.size(), px.data()))) {
                w = (int)W;
                h = (int)H;
                channels = 3;
                for (size_t i = 3; i < px.size(); i += 4)
                    if (px[i] != 255) {
                        channels = 4;
                        break;
                    }
                rgba.swap(px);
                ok = true;
            }
        }
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return ok;
}

}  // namespace dc
