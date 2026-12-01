// Explorer-Erweiterung: zeigt das in .fwpart/.fwasm gespeicherte Vorschaubild als Miniatur an.
// Nur Windows. Wird vom Setup unter HKCR\.fwpart\ShellEx\{e357fccd-...} eingetragen.

#include <windows.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <new>
#include <string>
#include <vector>

#include "core/Thumbnail.h"

using Microsoft::WRL::ComPtr;

// {842BA5C2-75F8-4DF2-A9DB-0532F7CA0A35}
static const CLSID CLSID_FormWerkThumbnail = {0x842ba5c2, 0x75f8, 0x4df2, {0xa9, 0xdb, 0x05, 0x32, 0xf7, 0xca, 0x0a, 0x35}};

static LONG g_objects = 0;
static LONG g_locks = 0;

namespace {

std::string readHead(IStream* s)
{
    // Die Vorschauzeile steht in den ersten Zeilen; hoechstens 4 MB lesen
    std::string text;
    char buf[65536];
    int lines = 0;
    while (text.size() < 4u * 1024 * 1024 && lines < 4) {
        ULONG got = 0;
        const HRESULT hr = s->Read(buf, sizeof buf, &got);
        if (FAILED(hr) || got == 0) break;
        for (ULONG i = 0; i < got; ++i)
            if (buf[i] == '\n') ++lines;
        text.append(buf, got);
        if (hr == S_FALSE) break;
    }
    return text;
}

HRESULT pngToBitmap(const std::vector<unsigned char>& png, UINT cx, HBITMAP* out)
{
    ComPtr<IWICImagingFactory> fac;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac));
    if (FAILED(hr)) return hr;
    ComPtr<IWICStream> ws;
    if (FAILED(hr = fac->CreateStream(&ws))) return hr;
    if (FAILED(hr = ws->InitializeFromMemory(const_cast<BYTE*>(png.data()), static_cast<DWORD>(png.size())))) return hr;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(hr = fac->CreateDecoderFromStream(ws.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec))) return hr;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(hr = dec->GetFrame(0, &frame))) return hr;
    UINT w = 0, h = 0;
    if (FAILED(hr = frame->GetSize(&w, &h)) || w == 0 || h == 0) return E_FAIL;

    ComPtr<IWICBitmapSource> src = frame;
    if (cx > 0 && (w > cx || h > cx)) {
        const double f = static_cast<double>(cx) / (w > h ? w : h);
        const UINT nw = static_cast<UINT>(w * f + 0.5) ? static_cast<UINT>(w * f + 0.5) : 1;
        const UINT nh = static_cast<UINT>(h * f + 0.5) ? static_cast<UINT>(h * f + 0.5) : 1;
        ComPtr<IWICBitmapScaler> sc;
        if (SUCCEEDED(fac->CreateBitmapScaler(&sc)) && SUCCEEDED(sc->Initialize(frame.Get(), nw, nh, WICBitmapInterpolationModeFant))) {
            src = sc;
            w = nw;
            h = nh;
        }
    }
    ComPtr<IWICFormatConverter> cv;
    if (FAILED(hr = fac->CreateFormatConverter(&cv))) return hr;
    if (FAILED(hr = cv->Initialize(src.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeCustom)))
        return hr;

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = static_cast<LONG>(w);
    bi.bmiHeader.biHeight = -static_cast<LONG>(h); // von oben nach unten
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp) return E_OUTOFMEMORY;
    hr = cv->CopyPixels(nullptr, w * 4, w * 4 * h, static_cast<BYTE*>(bits));
    if (FAILED(hr)) {
        DeleteObject(bmp);
        return hr;
    }
    *out = bmp;
    return S_OK;
}

class ThumbnailProvider : public IThumbnailProvider, public IInitializeWithStream {
public:
    ThumbnailProvider() { InterlockedIncrement(&g_objects); }
    virtual ~ThumbnailProvider()
    {
        if (m_stream) m_stream->Release();
        InterlockedDecrement(&g_objects);
    }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override
    {
        static const QITAB qit[] = {
            QITABENT(ThumbnailProvider, IInitializeWithStream),
            QITABENT(ThumbnailProvider, IThumbnailProvider),
            {nullptr, 0},
        };
        return QISearch(this, qit, riid, ppv);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_ref); }
    IFACEMETHODIMP_(ULONG) Release() override
    {
        const ULONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return r;
    }

    IFACEMETHODIMP Initialize(IStream* stream, DWORD) override
    {
        if (m_stream) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        if (!stream) return E_INVALIDARG;
        m_stream = stream;
        m_stream->AddRef();
        return S_OK;
    }

    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP* bmp, WTS_ALPHATYPE* alpha) override
    {
        if (!bmp || !alpha) return E_POINTER;
        *bmp = nullptr;
        *alpha = WTSAT_UNKNOWN;
        if (!m_stream) return E_UNEXPECTED;
        const std::vector<unsigned char> png = fw::thumbnailOf(readHead(m_stream));
        if (png.empty()) return E_FAIL; // keine Vorschau gespeichert: Explorer zeigt das Programmsymbol
        const HRESULT hr = pngToBitmap(png, cx, bmp);
        if (SUCCEEDED(hr)) *alpha = WTSAT_ARGB;
        return hr;
    }

private:
    LONG m_ref = 1;
    IStream* m_stream = nullptr;
};

class ClassFactory : public IClassFactory {
public:
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override
    {
        static const QITAB qit[] = {
            QITABENT(ClassFactory, IClassFactory),
            {nullptr, 0},
        };
        return QISearch(this, qit, riid, ppv);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return 2; }
    IFACEMETHODIMP_(ULONG) Release() override { return 1; }

    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override
    {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* p = new (std::nothrow) ThumbnailProvider();
        if (!p) return E_OUTOFMEMORY;
        const HRESULT hr = p->QueryInterface(riid, ppv);
        p->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override
    {
        if (lock) InterlockedIncrement(&g_locks);
        else InterlockedDecrement(&g_locks);
        return S_OK;
    }
};

ClassFactory g_factory;

} // namespace

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (!IsEqualCLSID(clsid, CLSID_FormWerkThumbnail)) return CLASS_E_CLASSNOTAVAILABLE;
    return g_factory.QueryInterface(riid, ppv);
}

STDAPI DllCanUnloadNow()
{
    return (g_objects == 0 && g_locks == 0) ? S_OK : S_FALSE;
}
