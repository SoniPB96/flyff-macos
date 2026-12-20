// D3DX9 core objects: ID3DXSprite, ID3DXFont (rasterised through the GDI package, so the font metrics agree with
// the GetTextExtentPoint32 calls the client makes on ID3DXFont::GetDC), ID3DXRenderToSurface, DXGetErrorString9.
#include <d3dx9.h>
#include <algorithm>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>
#undef min
#undef max
// Self-contained: plain libc, not the kernel package's fopen/printf redirections (ff_api_kernel.h); this code
// translates '\\' itself and prints nothing MSVC-specific.
#undef fopen
#undef printf
#undef fprintf
#undef sprintf
#undef snprintf
#undef vsnprintf

template <class T> static void release(T*& p) { if (p) { p->Release(); p = NULL; } }

// ---------------------------------------------------------------- ID3DXSprite
namespace {
struct SpriteVtx { float x, y, z, rhw; D3DCOLOR c; float u, v; };
const DWORD kSpriteFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;

// Screen-space sprites only (no D3DXSPRITE_OBJECTSPACE / BILLBOARD: the client never asks for them). Vertices are
// pre-transformed on the CPU, so Begin/End do not touch the world/view/projection transforms.
struct Sprite final : ID3DXSprite {
    struct Quad { IDirect3DTexture9* tex; SpriteVtx v[4]; };
    ULONG refs = 1;
    IDirect3DDevice9* dev;
    IDirect3DStateBlock9* saved = NULL;
    D3DXMATRIX xf;
    DWORD flags = 0;
    bool begun = false;
    std::vector<Quad> quads;

    explicit Sprite(IDirect3DDevice9* d) : dev(d) { dev->AddRef(); D3DXMatrixIdentity(&xf); }
    ~Sprite() { release(saved); dev->Release(); }

    HRESULT WINAPI QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == IID_ID3DXSprite) { *out = this; AddRef(); return S_OK; }
        *out = NULL;
        return E_NOINTERFACE;
    }
    ULONG WINAPI AddRef() override { return ++refs; }
    ULONG WINAPI Release() override {
        ULONG r = --refs;
        if (!r) { if (begun) End(); delete this; }
        return r;
    }
    HRESULT WINAPI GetDevice(IDirect3DDevice9** d) override {
        if (!d) return D3DERR_INVALIDCALL;
        *d = dev; dev->AddRef();
        return S_OK;
    }
    HRESULT WINAPI GetTransform(D3DXMATRIX* m) override { if (!m) return D3DERR_INVALIDCALL; *m = xf; return S_OK; }
    HRESULT WINAPI SetTransform(const D3DXMATRIX* m) override { if (!m) return D3DERR_INVALIDCALL; xf = *m; return S_OK; }
    HRESULT WINAPI SetWorldViewRH(const D3DXMATRIX*, const D3DXMATRIX*) override { return E_NOTIMPL; }
    HRESULT WINAPI SetWorldViewLH(const D3DXMATRIX*, const D3DXMATRIX*) override { return E_NOTIMPL; }

    void setStates() {
        dev->SetVertexShader(NULL);
        dev->SetPixelShader(NULL);
        dev->SetFVF(kSpriteFvf);
        bool blend = (flags & D3DXSPRITE_ALPHABLEND) != 0;
        static const DWORD rs[][2] = {
            {D3DRS_ALPHAFUNC, D3DCMP_GREATER}, {D3DRS_ALPHAREF, 0}, {D3DRS_BLENDOP, D3DBLENDOP_ADD},
            {D3DRS_CLIPPING, TRUE}, {D3DRS_CLIPPLANEENABLE, 0}, {D3DRS_COLORWRITEENABLE, 0xF}, {D3DRS_CULLMODE, D3DCULL_NONE},
            {D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA}, {D3DRS_FILLMODE, D3DFILL_SOLID}, {D3DRS_FOGENABLE, FALSE},
            {D3DRS_LIGHTING, FALSE}, {D3DRS_SEPARATEALPHABLENDENABLE, FALSE}, {D3DRS_SHADEMODE, D3DSHADE_GOURAUD},
            {D3DRS_SPECULARENABLE, FALSE}, {D3DRS_SRCBLEND, D3DBLEND_SRCALPHA}, {D3DRS_SRGBWRITEENABLE, FALSE},
            {D3DRS_STENCILENABLE, FALSE}, {D3DRS_VERTEXBLEND, FALSE}, {D3DRS_WRAP0, 0},
        };
        for (auto& s : rs) dev->SetRenderState((D3DRENDERSTATETYPE)s[0], s[1]);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, blend);
        dev->SetRenderState(D3DRS_ALPHATESTENABLE, blend);
        static const DWORD ts[][2] = {
            {D3DTSS_COLOROP, D3DTOP_MODULATE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE}, {D3DTSS_COLORARG2, D3DTA_DIFFUSE},
            {D3DTSS_ALPHAOP, D3DTOP_MODULATE}, {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE},
            {D3DTSS_TEXCOORDINDEX, 0}, {D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE},
        };
        for (auto& s : ts) dev->SetTextureStageState(0, (D3DTEXTURESTAGESTATETYPE)s[0], s[1]);
        dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        dev->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        static const DWORD ss[][2] = {
            {D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP}, {D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP}, {D3DSAMP_MAGFILTER, D3DTEXF_LINEAR},
            {D3DSAMP_MINFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MIPFILTER, D3DTEXF_LINEAR}, {D3DSAMP_MAXMIPLEVEL, 0},
            {D3DSAMP_MIPMAPLODBIAS, 0}, {D3DSAMP_SRGBTEXTURE, 0},
        };
        for (auto& s : ss) dev->SetSamplerState(0, (D3DSAMPLERSTATETYPE)s[0], s[1]);
    }

    HRESULT WINAPI Begin(DWORD f) override {
        if (begun) return D3DERR_INVALIDCALL;
        flags = f;
        if (!(flags & D3DXSPRITE_DONOTSAVESTATE)) {
            if (!saved) {  // record a block that holds exactly the states setStates() touches
                dev->BeginStateBlock();
                dev->SetTexture(0, NULL);
                setStates();
                if (FAILED(dev->EndStateBlock(&saved))) saved = NULL;
            }
            if (saved) saved->Capture();
        }
        if (!(flags & D3DXSPRITE_DONOTMODIFY_RENDERSTATE)) setStates();
        begun = true;
        return S_OK;
    }

    HRESULT WINAPI Draw(IDirect3DTexture9* tex, const RECT* rc, const D3DXVECTOR3* center, const D3DXVECTOR3* pos,
                        D3DCOLOR color) override {
        if (!begun || !tex) return D3DERR_INVALIDCALL;
        D3DSURFACE_DESC d;
        tex->GetLevelDesc(0, &d);
        RECT r = rc ? *rc : RECT{0, 0, (LONG)d.Width, (LONG)d.Height};
        D3DXVECTOR3 c = center ? *center : D3DXVECTOR3(0, 0, 0), p = pos ? *pos : D3DXVECTOR3(0, 0, 0);
        float w = (float)(r.right - r.left), h = (float)(r.bottom - r.top);
        const float cx[4] = {0, w, w, 0}, cy[4] = {0, 0, h, h};
        Quad qd;
        qd.tex = tex;
        for (int i = 0; i < 4; i++) {
            D3DXVECTOR3 v(cx[i] - c.x + p.x, cy[i] - c.y + p.y, p.z - c.z), t;
            D3DXVec3TransformCoord(&t, &v, &xf);
            // -0.5: D3D9 samples at pixel centres, so this maps texels 1:1 onto pixels
            qd.v[i] = {t.x - 0.5f, t.y - 0.5f, t.z, 1.0f, color,
                       (r.left + (i == 1 || i == 2 ? w : 0)) / d.Width, (r.top + (i >= 2 ? h : 0)) / d.Height};
        }
        if (!(flags & D3DXSPRITE_DO_NOT_ADDREF_TEXTURE)) tex->AddRef();
        quads.push_back(qd);
        return S_OK;
    }

    HRESULT WINAPI Flush() override {
        if (!begun) return D3DERR_INVALIDCALL;
        if (quads.empty()) return S_OK;
        if (flags & D3DXSPRITE_SORT_TEXTURE)
            std::stable_sort(quads.begin(), quads.end(), [](const Quad& a, const Quad& b) { return a.tex < b.tex; });
        if (flags & (D3DXSPRITE_SORT_DEPTH_FRONTTOBACK | D3DXSPRITE_SORT_DEPTH_BACKTOFRONT)) {
            bool f2b = (flags & D3DXSPRITE_SORT_DEPTH_FRONTTOBACK) != 0;
            std::stable_sort(quads.begin(), quads.end(), [f2b](const Quad& a, const Quad& b) {
                return f2b ? a.v[0].z < b.v[0].z : a.v[0].z > b.v[0].z;
            });
        }
        std::vector<SpriteVtx> tri;
        for (size_t i = 0; i < quads.size();) {
            size_t j = i;
            tri.clear();
            for (; j < quads.size() && quads[j].tex == quads[i].tex; j++) {
                const SpriteVtx* v = quads[j].v;
                SpriteVtx six[6] = {v[0], v[1], v[2], v[0], v[2], v[3]};
                tri.insert(tri.end(), six, six + 6);
            }
            dev->SetFVF(kSpriteFvf);
            dev->SetTexture(0, quads[i].tex);
            dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, (UINT)(tri.size() / 3), tri.data(), sizeof(SpriteVtx));
            i = j;
        }
        if (!(flags & D3DXSPRITE_DO_NOT_ADDREF_TEXTURE))
            for (Quad& qd : quads) qd.tex->Release();
        quads.clear();
        return S_OK;
    }

    HRESULT WINAPI End() override {
        if (!begun) return D3DERR_INVALIDCALL;
        Flush();
        if (!(flags & D3DXSPRITE_DONOTSAVESTATE) && saved) saved->Apply();
        begun = false;
        return S_OK;
    }

    HRESULT WINAPI OnLostDevice() override { release(saved); return S_OK; }  // Reset() refuses live state blocks
    HRESULT WINAPI OnResetDevice() override { return S_OK; }
};
} // namespace

HRESULT WINAPI D3DXCreateSprite(IDirect3DDevice9* dev, ID3DXSprite** out) {
    if (!dev || !out) return D3DERR_INVALIDCALL;
    *out = new Sprite(dev);
    return S_OK;
}

// ---------------------------------------------------------------- ID3DXFont
namespace {
struct Font final : ID3DXFont {
    struct Line { IDirect3DTexture9* tex; SIZE size; unsigned lastUse; };
    ULONG refs = 1;
    IDirect3DDevice9* dev;
    D3DXFONT_DESCA desc;
    HDC dc = NULL;
    HFONT font = NULL;
    HGDIOBJ oldFont = NULL;
    ID3DXSprite* own = NULL;
    std::unordered_map<std::string, Line> cache;
    unsigned clock = 0;

    Font(IDirect3DDevice9* d, const D3DXFONT_DESCA& ds) : dev(d), desc(ds) { dev->AddRef(); }
    ~Font() {
        for (auto& e : cache) e.second.tex->Release();
        release(own);
        if (dc) { SelectObject(dc, oldFont); DeleteDC(dc); }
        if (font) DeleteObject(font);
        dev->Release();
    }

    HRESULT WINAPI QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == IID_ID3DXFont) { *out = this; AddRef(); return S_OK; }
        *out = NULL;
        return E_NOINTERFACE;
    }
    ULONG WINAPI AddRef() override { return ++refs; }
    ULONG WINAPI Release() override { ULONG r = --refs; if (!r) delete this; return r; }
    HRESULT WINAPI GetDevice(IDirect3DDevice9** d) override {
        if (!d) return D3DERR_INVALIDCALL;
        *d = dev; dev->AddRef();
        return S_OK;
    }
    HRESULT WINAPI GetDescA(D3DXFONT_DESCA* d) override { if (!d) return D3DERR_INVALIDCALL; *d = desc; return S_OK; }
    HRESULT WINAPI GetDescW(D3DXFONT_DESCW*) override { return E_NOTIMPL; }
    BOOL WINAPI GetTextMetricsA(TEXTMETRICA* tm) override { return tm && ::GetTextMetricsA(dc, tm); }
    BOOL WINAPI GetTextMetricsW(TEXTMETRICW*) override { return FALSE; }
    HDC WINAPI GetDC() override { return dc; }
    HRESULT WINAPI GetGlyphData(UINT, IDirect3DTexture9**, RECT*, POINT*) override { return E_NOTIMPL; }
    HRESULT WINAPI PreloadCharacters(UINT, UINT) override { return S_OK; }
    HRESULT WINAPI PreloadGlyphs(UINT, UINT) override { return S_OK; }
    HRESULT WINAPI PreloadTextA(const char*, INT) override { return S_OK; }
    HRESULT WINAPI PreloadTextW(const WCHAR*, INT) override { return S_OK; }
    INT WINAPI DrawTextW(ID3DXSprite*, const WCHAR*, INT, RECT*, DWORD, D3DCOLOR) override { return 0; }
    HRESULT WINAPI OnLostDevice() override { return own ? own->OnLostDevice() : S_OK; }  // line textures are MANAGED
    HRESULT WINAPI OnResetDevice() override { return own ? own->OnResetDevice() : S_OK; }

    SIZE measure(const std::string& s) {
        SIZE sz = {0, 0};
        GetTextExtentPoint32A(dc, s.empty() ? " " : s.c_str(), s.empty() ? 1 : (int)s.size(), &sz);
        if (s.empty()) sz.cx = 0;
        return sz;
    }

    // One texture per distinct line: white text, alpha = GDI coverage. The colour comes from the sprite's diffuse.
    // ponytail: whole-line cache (LRU, 256 lines) instead of a glyph atlas; fine for the client's few caption strings.
    const Line* line(const std::string& s) {
        auto it = cache.find(s);
        if (it != cache.end()) { it->second.lastUse = ++clock; return &it->second; }
        SIZE sz = measure(s);
        if (sz.cx <= 0 || sz.cy <= 0) return NULL;
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = sz.cx;
        bmi.bmiHeader.biHeight = -sz.cy;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = NULL;
        HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (!bmp || !bits) return NULL;
        HGDIOBJ oldBmp = SelectObject(dc, bmp);
        SetTextColor(dc, 0x00FFFFFF);
        SetBkColor(dc, 0);
        RECT rc = {0, 0, sz.cx, sz.cy};
        ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &rc, s.c_str(), (UINT)s.size(), NULL);
        IDirect3DTexture9* tex = NULL;
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(dev->CreateTexture(sz.cx, sz.cy, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, NULL)) &&
            SUCCEEDED(tex->LockRect(0, &lr, NULL, 0))) {
            for (int y = 0; y < sz.cy; y++)
                for (int x = 0; x < sz.cx; x++) {
                    const uint8_t* p = (const uint8_t*)bits + ((size_t)y * sz.cx + x) * 4;
                    uint32_t cov = std::max(p[0], std::max(p[1], p[2]));
                    ((uint32_t*)((uint8_t*)lr.pBits + y * lr.Pitch))[x] = cov << 24 | 0xFFFFFF;
                }
            tex->UnlockRect(0);
        } else {
            release(tex);
        }
        SelectObject(dc, oldBmp);
        DeleteObject(bmp);
        if (!tex) return NULL;
        if (cache.size() >= 256) {
            auto old = cache.begin();
            for (auto i = cache.begin(); i != cache.end(); ++i) if (i->second.lastUse < old->second.lastUse) old = i;
            old->second.tex->Release();
            cache.erase(old);
        }
        return &(cache[s] = Line{tex, sz, ++clock});
    }

    // Supports DT_LEFT/CENTER/RIGHT, DT_TOP/VCENTER/BOTTOM, DT_SINGLELINE, DT_CALCRECT, explicit newlines.
    // ponytail: no DT_WORDBREAK and no clipping to the rectangle (the client only draws with DT_NOCLIP).
    INT WINAPI DrawTextA(ID3DXSprite* sprite, const char* text, INT count, RECT* rect, DWORD fmt, D3DCOLOR color) override {
        if (!text || !rect) return 0;
        std::string all(text, count < 0 ? strlen(text) : (size_t)count);
        std::vector<std::string> lines;
        if (fmt & DT_SINGLELINE) {
            all.erase(std::remove(all.begin(), all.end(), '\r'), all.end());
            std::replace(all.begin(), all.end(), '\n', ' ');
            lines.push_back(all);
        } else {
            size_t b = 0;
            for (;;) {
                size_t e = all.find('\n', b);
                std::string l = all.substr(b, e == std::string::npos ? std::string::npos : e - b);
                if (!l.empty() && l.back() == '\r') l.pop_back();
                lines.push_back(l);
                if (e == std::string::npos) break;
                b = e + 1;
            }
        }
        std::vector<SIZE> sizes;
        int width = 0, height = 0;
        for (auto& l : lines) {
            sizes.push_back(measure(l));
            width = std::max(width, (int)sizes.back().cx);
            height += sizes.back().cy;
        }
        int top = rect->top;
        if (fmt & DT_VCENTER) top = (rect->top + rect->bottom - height) / 2;
        else if (fmt & DT_BOTTOM) top = rect->bottom - height;
        if (fmt & DT_CALCRECT) {
            int left = fmt & DT_CENTER ? (rect->left + rect->right - width) / 2 : fmt & DT_RIGHT ? rect->right - width : rect->left;
            *rect = RECT{left, top, left + width, top + height};
            return height;
        }
        ID3DXSprite* sp = sprite;
        if (!sp) {
            if (!own && FAILED(D3DXCreateSprite(dev, &own))) return 0;
            sp = own;
            sp->Begin(D3DXSPRITE_ALPHABLEND);
        }
        int y = top;
        for (size_t i = 0; i < lines.size(); i++) {
            int x = fmt & DT_CENTER ? (rect->left + rect->right - sizes[i].cx) / 2 : fmt & DT_RIGHT ? rect->right - sizes[i].cx : rect->left;
            if (const Line* l = line(lines[i])) {
                D3DXVECTOR3 pos((float)x, (float)y, 0);
                sp->Draw(l->tex, NULL, NULL, &pos, color);
            }
            y += sizes[i].cy;
        }
        if (!sprite) sp->End();
        return height;
    }
};
} // namespace

HRESULT WINAPI D3DXCreateFontIndirectA(IDirect3DDevice9* dev, const D3DXFONT_DESCA* d, ID3DXFont** out) {
    if (!dev || !d || !out) return D3DERR_INVALIDCALL;
    *out = NULL;
    Font* f = new Font(dev, *d);
    f->dc = CreateCompatibleDC(NULL);
    f->font = CreateFontA(d->Height, d->Width, 0, 0, d->Weight, d->Italic, FALSE, FALSE, d->CharSet, d->OutputPrecision,
                          CLIP_DEFAULT_PRECIS, d->Quality, d->PitchAndFamily, d->FaceName);
    if (!f->dc || !f->font) { f->Release(); return E_FAIL; }
    f->oldFont = SelectObject(f->dc, f->font);
    *out = f;
    return S_OK;
}

HRESULT WINAPI D3DXCreateFontA(IDirect3DDevice9* dev, INT height, UINT width, UINT weight, UINT mips, BOOL italic, DWORD charset,
                               DWORD precision, DWORD quality, DWORD pitch, const char* face, ID3DXFont** out) {
    D3DXFONT_DESCA d = {};
    d.Height = height; d.Width = width; d.Weight = weight; d.MipLevels = mips; d.Italic = italic;
    d.CharSet = (BYTE)charset; d.OutputPrecision = (BYTE)precision; d.Quality = (BYTE)quality; d.PitchAndFamily = (BYTE)pitch;
    if (face) strncpy(d.FaceName, face, sizeof(d.FaceName) - 1);
    return D3DXCreateFontIndirectA(dev, &d, out);
}

// ---------------------------------------------------------------- ID3DXRenderToSurface
namespace {
struct RenderToSurface final : ID3DXRenderToSurface {
    ULONG refs = 1;
    IDirect3DDevice9* dev;
    D3DXRTS_DESC desc;
    IDirect3DSurface9 *depth = NULL, *oldRT = NULL, *oldDS = NULL;
    D3DVIEWPORT9 oldVP = {};
    bool inScene = false, ownScene = false;

    RenderToSurface(IDirect3DDevice9* d, const D3DXRTS_DESC& ds) : dev(d), desc(ds) { dev->AddRef(); }
    ~RenderToSurface() { if (inScene) EndScene(0); release(depth); dev->Release(); }

    HRESULT WINAPI QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == IID_ID3DXRenderToSurface) { *out = this; AddRef(); return S_OK; }
        *out = NULL;
        return E_NOINTERFACE;
    }
    ULONG WINAPI AddRef() override { return ++refs; }
    ULONG WINAPI Release() override { ULONG r = --refs; if (!r) delete this; return r; }
    HRESULT WINAPI GetDevice(IDirect3DDevice9** d) override {
        if (!d) return D3DERR_INVALIDCALL;
        *d = dev; dev->AddRef();
        return S_OK;
    }
    HRESULT WINAPI GetDesc(D3DXRTS_DESC* d) override { if (!d) return D3DERR_INVALIDCALL; *d = desc; return S_OK; }

    // The client always passes a render-target surface of the size given at creation, so it is bound directly
    // (no intermediate copy; EndScene's mip filter has nothing to do).
    HRESULT WINAPI BeginScene(IDirect3DSurface9* surf, const D3DVIEWPORT9* vp) override {
        if (!surf || inScene) return D3DERR_INVALIDCALL;
        if (desc.DepthStencil && !depth) {
            HRESULT hr = dev->CreateDepthStencilSurface(desc.Width, desc.Height, desc.DepthStencilFormat, D3DMULTISAMPLE_NONE,
                                                        0, TRUE, &depth, NULL);
            if (FAILED(hr)) return hr;
        }
        dev->GetRenderTarget(0, &oldRT);
        if (FAILED(dev->GetDepthStencilSurface(&oldDS))) oldDS = NULL;
        dev->GetViewport(&oldVP);
        HRESULT hr = dev->SetRenderTarget(0, surf);
        if (FAILED(hr)) { release(oldRT); release(oldDS); return hr; }
        dev->SetDepthStencilSurface(depth);  // NULL when created without a depth buffer, like D3DX
        if (vp) dev->SetViewport(vp);        // otherwise SetRenderTarget already set a full-surface viewport
        ownScene = SUCCEEDED(dev->BeginScene());  // fails harmlessly if the caller is already inside a scene
        inScene = true;
        return S_OK;
    }

    HRESULT WINAPI EndScene(DWORD) override {
        if (!inScene) return D3DERR_INVALIDCALL;
        if (ownScene) dev->EndScene();
        dev->SetRenderTarget(0, oldRT);
        dev->SetDepthStencilSurface(oldDS);
        dev->SetViewport(&oldVP);
        release(oldRT);
        release(oldDS);
        inScene = false;
        return S_OK;
    }

    HRESULT WINAPI OnLostDevice() override { if (inScene) EndScene(0); release(depth); return S_OK; }
    HRESULT WINAPI OnResetDevice() override { return S_OK; }  // depth buffer is recreated by the next BeginScene
};
} // namespace

HRESULT WINAPI D3DXCreateRenderToSurface(IDirect3DDevice9* dev, UINT w, UINT h, D3DFORMAT fmt, BOOL depthStencil,
                                         D3DFORMAT depthFmt, ID3DXRenderToSurface** out) {
    if (!dev || !out || !w || !h) return D3DERR_INVALIDCALL;
    D3DXRTS_DESC d = {w, h, fmt, depthStencil, depthFmt};
    *out = new RenderToSurface(dev, d);
    return S_OK;
}

// ---------------------------------------------------------------- DXGetErrorString9
const char* WINAPI DXGetErrorString9A(HRESULT hr) {
    switch (hr) {
#define E(x) case (HRESULT)x: return #x;
    E(S_OK) E(S_FALSE) E(E_FAIL) E(E_OUTOFMEMORY) E(E_INVALIDARG) E(E_NOTIMPL) E(E_NOINTERFACE) E(E_POINTER)
    E(D3DERR_WRONGTEXTUREFORMAT) E(D3DERR_UNSUPPORTEDCOLOROPERATION) E(D3DERR_UNSUPPORTEDCOLORARG)
    E(D3DERR_UNSUPPORTEDALPHAOPERATION) E(D3DERR_UNSUPPORTEDALPHAARG) E(D3DERR_TOOMANYOPERATIONS)
    E(D3DERR_CONFLICTINGTEXTUREFILTER) E(D3DERR_UNSUPPORTEDFACTORVALUE) E(D3DERR_CONFLICTINGRENDERSTATE)
    E(D3DERR_UNSUPPORTEDTEXTUREFILTER) E(D3DERR_CONFLICTINGTEXTUREPALETTE) E(D3DERR_DRIVERINTERNALERROR)
    E(D3DERR_NOTFOUND) E(D3DERR_MOREDATA) E(D3DERR_DEVICELOST) E(D3DERR_DEVICENOTRESET) E(D3DERR_NOTAVAILABLE)
    E(D3DERR_OUTOFVIDEOMEMORY) E(D3DERR_INVALIDDEVICE) E(D3DERR_INVALIDCALL) E(D3DERR_DRIVERINVALIDCALL)
    E(D3DERR_WASSTILLDRAWING) E(D3DOK_NOAUTOGEN) E(D3DXERR_CANNOTMODIFYINDEXBUFFER) E(D3DXERR_INVALIDMESH)
    E(D3DXERR_CANNOTATTRSORT) E(D3DXERR_SKINNINGNOTSUPPORTED) E(D3DXERR_TOOMANYINFLUENCES) E(D3DXERR_INVALIDDATA)
    E(D3DXERR_LOADEDMESHASNODATA) E(D3DXERR_DUPLICATENAMEDFRAGMENT) E(D3DXERR_CANNOTREMOVELASTITEM)
#undef E
    default: return "Unknown";
    }
}

const char* WINAPI DXGetErrorDescription9A(HRESULT hr) { return DXGetErrorString9A(hr); }

HRESULT WINAPI DXTraceA(const char* file, DWORD line, HRESULT hr, const char* msg, BOOL) {
    fprintf(stderr, "%s(%u): %s hr=%s (0x%08x)\n", file ? file : "?", (unsigned)line, msg ? msg : "", DXGetErrorString9A(hr), (unsigned)hr);
    return hr;
}
