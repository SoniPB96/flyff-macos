// Self-checking test for the fx package: D3DX effects (compat/src/d3dx9_effect.cpp), D3DXFloat32To16Array,
// D3DXFilterTexture and D3DXLoadSurfaceFromFileInMemory (compat/src/d3dx9_tex.cpp). Exit code 0 = every check passed.
// Built with the game's flags and run headless by tests/run_fx_test.sh (SDL offscreen + lavapipe).
//   argv[1] = scratch directory (rendered PNGs), argv[2] = DC test data (WaterHQ.fxo, Grass.fxo, WaterRipple.fx);
//   the DC checks are skipped when that data is missing.
// A small fx_2_0 binary written here (with hand-made CTABs) checks the parameter API and the exact constant layout;
// the DC effects are listed, their preshader outputs checked, and every technique rendered.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>
#undef min
#undef max
#undef fopen
#undef printf
#undef fprintf
#undef sprintf
#undef snprintf
#undef vsnprintf

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

struct SDL_Window;
extern "C" bool SDL_Init(uint32_t flags);
extern "C" SDL_Window* SDL_CreateWindow(const char* title, int w, int h, uint64_t flags);
extern "C" const char* SDL_GetError(void);
#define SDL_INIT_VIDEO 0x20u
#define SDL_WINDOW_HIDDEN 0x8ull
#define SDL_WINDOW_VULKAN 0x10000000ull

static int g_fail = 0, g_pass = 0;
static std::string g_dir, g_data;
static IDirect3DDevice9* g_dev;
static const int W = 64, H = 64;
static const D3DCOLOR kClear = 0xFF102030;

#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d  ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define CHECK_HR(expr) CHECK(SUCCEEDED(expr), "%s", #expr)

static bool approx(float a, float b, float eps = 1e-4f) { return fabsf(a - b) <= eps * std::max(1.0f, fabsf(b)); }
static uint32_t F(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }
static bool exists(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); if (f) fclose(f); return f != NULL; }

static std::vector<DWORD> readBack() {
    std::vector<DWORD> px(W * H);
    IDirect3DSurface9 *bb = NULL, *sys = NULL;
    g_dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
    g_dev->CreateOffscreenPlainSurface(W, H, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, NULL);
    g_dev->GetRenderTargetData(bb, sys);
    D3DLOCKED_RECT lr;
    if (SUCCEEDED(sys->LockRect(&lr, NULL, D3DLOCK_READONLY))) {
        for (int y = 0; y < H; y++) memcpy(&px[y * W], (char*)lr.pBits + y * lr.Pitch, W * 4);
        sys->UnlockRect();
    }
    sys->Release();
    bb->Release();
    return px;
}
static void saveBackBuffer(const std::string& name) {
    IDirect3DSurface9* bb = NULL;
    g_dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
    D3DXSaveSurfaceToFileA((g_dir + "/" + name).c_str(), D3DXIFF_PNG, bb, NULL, NULL);
    bb->Release();
}
static bool rgbNear(DWORD c, int r, int g, int b, int tol) {
    return abs((int)(c >> 16 & 255) - r) <= tol && abs((int)(c >> 8 & 255) - g) <= tol && abs((int)(c & 255) - b) <= tol;
}
#define CHECK_PX(px, x, y, r, g, b, tol, what) do { DWORD c_ = (px)[(y) * W + (x)]; \
    CHECK(rgbNear(c_, r, g, b, tol), "%s: pixel (%d,%d) = %06x, want %02x%02x%02x", what, x, y, (unsigned)(c_ & 0xFFFFFF), r, g, b); } while (0)

// ================================================================ D3DXFloat32To16Array
static void testHalf() {
    struct { float f; uint16_t h; } v[] = {
        {0.0f, 0x0000}, {-0.0f, 0x8000}, {1.0f, 0x3C00}, {-2.0f, 0xC000}, {0.5f, 0x3800}, {1.0f / 3, 0x3555},
        {65504.0f, 0x7BFF}, {65519.0f, 0x7BFF}, {65520.0f, 0x7C00} /* tie -> even; 0x7C00 = 65536, no Inf */,
        {131008.0f, 0x7FFF}, {200000.0f, 0x7FFF}, {1e10f, 0x7FFF}, {-1e10f, 0xFFFF}, {INFINITY, 0x7FFF},
        {6.1035156e-5f, 0x0400} /* 2^-14 */, {5.9604645e-8f, 0x0001} /* 2^-24 */, {2.9802322e-8f, 0x0000} /* tie -> 0 */,
        {2.9802326e-8f, 0x0001}, {8.940697e-8f, 0x0002} /* 1.5 ulp tie -> even */, {1.0e-9f, 0x0000},
        {1.0009765625f, 0x3C01}, {1.00048828125f, 0x3C00} /* tie -> even */, {1.00146484375f, 0x3C02} /* tie -> even */,
        {1.000488400f, 0x3C01} /* just above the tie */,
    };
    const int n = sizeof(v) / sizeof(v[0]);
    float in[n];
    D3DXFLOAT16 out[n];
    for (int i = 0; i < n; i++) in[i] = v[i].f;
    CHECK(D3DXFloat32To16Array(out, in, n) == out, "Float32To16Array returns out");
    for (int i = 0; i < n; i++) {
        uint16_t h;
        memcpy(&h, &out[i], 2);
        CHECK(h == v[i].h, "half(%g) = 0x%04x, want 0x%04x", v[i].f, h, v[i].h);
    }
}

// ================================================================ synthetic fx_2_0 binary
// Builder for the layout d3dx9_effect.cpp documents (the same one fxc writes).
struct FxWriter {
    std::vector<uint32_t> d{0};  // data section; offset 0 = "none"
    uint32_t at() const { return (uint32_t)d.size() * 4; }
    uint32_t str(const char* t) {
        if (!t) return 0;
        uint32_t o = at();
        size_t n = strlen(t) + 1;
        d.push_back((uint32_t)n);
        std::vector<uint32_t> w((n + 3) / 4);
        memcpy(w.data(), t, n);
        d.insert(d.end(), w.begin(), w.end());
        return o;
    }
    uint32_t type(uint32_t ty, uint32_t cls, const char* name, const char* sem = NULL, uint32_t elems = 0, uint32_t cols = 1, uint32_t rows = 1) {
        uint32_t n = str(name), s = str(sem), o = at();
        d.insert(d.end(), {ty, cls, n, s, elems});
        if (cls < D3DXPC_OBJECT) d.insert(d.end(), {cols, rows});
        return o;
    }
    uint32_t val(std::vector<uint32_t> v) { uint32_t o = at(); d.insert(d.end(), v.begin(), v.end()); return o; }
};

struct CtabEntry { const char* name; uint16_t set, reg, count, cls, type, rows, cols; };
static std::vector<DWORD> withCtab(const std::vector<DWORD>& code, const std::vector<CtabEntry>& es) {
    size_t n = es.size();
    std::vector<uint32_t> t(7 + 9 * n);
    t[0] = 28; t[2] = code[0]; t[3] = (uint32_t)n; t[4] = 28;
    for (size_t i = 0; i < n; i++) {
        uint32_t* ci = &t[7 + 5 * i];
        uint32_t* ti = &t[7 + 5 * n + 4 * i];
        ci[1] = es[i].set | (uint32_t)es[i].reg << 16;
        ci[2] = es[i].count;
        ci[3] = (uint32_t)(ti - t.data()) * 4;
        ti[0] = es[i].cls | (uint32_t)es[i].type << 16;
        ti[1] = es[i].rows | (uint32_t)es[i].cols << 16;
        ti[2] = 1;
    }
    for (size_t i = 0; i < n; i++) {
        t[7 + 5 * i] = (uint32_t)t.size() * 4;
        size_t len = strlen(es[i].name) + 1;
        std::vector<uint32_t> w((len + 3) / 4);
        memcpy(w.data(), es[i].name, len);
        t.insert(t.end(), w.begin(), w.end());
    }
    std::vector<DWORD> out = {code[0], 0xFFFEu | (uint32_t)(t.size() + 1) << 16, MAKEFOURCC('C', 'T', 'A', 'B')};
    out.insert(out.end(), t.begin(), t.end());
    out.insert(out.end(), code.begin() + 1, code.end());
    return out;
}
static std::vector<DWORD> assemble(const char* src) {
    ID3DXBuffer *code = NULL, *err = NULL;
    HRESULT hr = D3DXAssembleShader(src, (UINT)strlen(src), NULL, NULL, 0, &code, &err);
    CHECK(SUCCEEDED(hr), "assemble: %s", err ? (const char*)err->GetBufferPointer() : "?");
    std::vector<DWORD> v;
    if (code) {
        v.assign((DWORD*)code->GetBufferPointer(), (DWORD*)code->GetBufferPointer() + code->GetBufferSize() / 4);
        code->Release();
    }
    if (err) err->Release();
    return v;
}

static std::vector<uint8_t> buildSyntheticFx() {
    std::vector<DWORD> vs = withCtab(assemble("vs_1_1\ndcl_position v0\ndcl_texcoord v1\nm4x4 oPos, v0, c0\nmov oT0, v1\n"),
                                     {{"g_mWVP", D3DXRS_FLOAT4, 0, 4, D3DXPC_MATRIX_COLUMNS, D3DXPT_FLOAT, 4, 4}});
    std::vector<DWORD> ps = withCtab(assemble("ps_1_1\ntex t0\nmul r0, t0, c0\n"),
                                     {{"g_vColor", D3DXRS_FLOAT4, 0, 1, D3DXPC_VECTOR, D3DXPT_FLOAT, 1, 4},
                                      {"samp", D3DXRS_SAMPLER, 0, 1, D3DXPC_OBJECT, D3DXPT_SAMPLER2D, 1, 1}});
    FxWriter b;
    std::vector<uint32_t> s;  // structure section
    auto param = [&](uint32_t t, uint32_t v, std::vector<std::pair<uint32_t, uint32_t>> ann = {}) {
        s.insert(s.end(), {t, v, 0, (uint32_t)ann.size()});
        for (auto& a : ann) s.insert(s.end(), {a.first, a.second});
    };
    uint32_t tInt = b.type(D3DXPT_INT, D3DXPC_SCALAR, NULL);
    auto ival = [&](uint32_t v) { return b.val({v}); };
    const uint32_t nParams = 10, nObjects = 7;
    s.insert(s.end(), {nParams, 2, 0, nObjects});
    param(b.type(D3DXPT_FLOAT, D3DXPC_MATRIX_ROWS, "g_mWVP", NULL, 0, 4, 4),
          b.val({F(1), 0, 0, 0, 0, F(1), 0, 0, 0, 0, F(1), 0, 0, 0, 0, F(1)}),
          {{b.type(D3DXPT_STRING, D3DXPC_OBJECT, "UIName"), b.val({1})}});
    param(b.type(D3DXPT_FLOAT, D3DXPC_VECTOR, "g_vColor", "TINT", 0, 4, 1), b.val({F(1), F(0.5f), F(0.25f), F(1)}));
    param(b.type(D3DXPT_TEXTURE, D3DXPC_OBJECT, "g_tex"), b.val({2}));
    uint32_t tTex = b.type(D3DXPT_TEXTURE, D3DXPC_OBJECT, NULL), vTex = b.val({3});
    uint32_t tSamp = b.type(D3DXPT_SAMPLER2D, D3DXPC_OBJECT, "samp");
    param(tSamp, b.val({4, 164, 0, tTex, vTex, 170, 0, tInt, ival(D3DTEXF_POINT), 169, 0, tInt, ival(D3DTEXF_POINT),
                        165, 0, tInt, ival(D3DTADDRESS_CLAMP)}));
    param(b.type(D3DXPT_FLOAT, D3DXPC_SCALAR, "g_arr", NULL, 3), b.val({F(1), F(2), F(3)}));
    param(b.type(D3DXPT_INT, D3DXPC_SCALAR, "g_i"), b.val({7}));
    param(b.type(D3DXPT_BOOL, D3DXPC_SCALAR, "g_b"), b.val({1}));
    param(b.type(D3DXPT_FLOAT, D3DXPC_VECTOR, "g_v3", "CAMPOS", 0, 3, 1), b.val({F(1), F(2), F(3)}));
    param(b.type(D3DXPT_STRING, D3DXPC_OBJECT, "g_s"), b.val({4}));
    param(b.type(D3DXPT_FLOAT, D3DXPC_MATRIX_ROWS, "g_m43", NULL, 0, 3, 4), b.val(std::vector<uint32_t>(12, 0)));
    // technique T0 (annotation int Quality = 2), pass P0
    uint32_t tVS = b.type(D3DXPT_VERTEXSHADER, D3DXPC_OBJECT, NULL), tPS = b.type(D3DXPT_PIXELSHADER, D3DXPC_OBJECT, NULL);
    uint32_t tQ = b.type(D3DXPT_INT, D3DXPC_SCALAR, "Quality"), vQ = ival(2);
    s.insert(s.end(), {b.str("T0"), 1, 1, tQ, vQ});
    s.insert(s.end(), {b.str("P0"), 0, 6});
    s.insert(s.end(), {146, 0, tVS, b.val({5})});
    s.insert(s.end(), {147, 0, tPS, b.val({6})});
    s.insert(s.end(), {8, 0, tInt, ival(D3DCULL_NONE)});
    s.insert(s.end(), {0, 0, tInt, ival(FALSE)});
    s.insert(s.end(), {30, 0, tInt, ival(0)});  // TextureFactor = <g_i>
    s.insert(s.end(), {13, 0, tInt, ival(FALSE)});
    // technique T1: pass P0 { CullMode = CW; }
    s.insert(s.end(), {b.str("T1"), 0, 1});
    s.insert(s.end(), {b.str("P0"), 0, 1});
    s.insert(s.end(), {8, 0, tInt, ival(D3DCULL_CW)});
    // strings, resources
    auto blob = [&](std::vector<uint32_t> head, const void* p, size_t n) {
        s.insert(s.end(), head.begin(), head.end());
        s.push_back((uint32_t)n);
        std::vector<uint32_t> w((n + 3) / 4);
        memcpy(w.data(), p, n);
        s.insert(s.end(), w.begin(), w.end());
    };
    s.insert(s.end(), {2, 4});
    blob({1}, "wvp", 4);
    blob({4}, "hello", 6);
    blob({0, 0, 0xFFFFFFFF, 0, 0}, vs.data(), vs.size() * 4);
    blob({0, 0, 0xFFFFFFFF, 1, 0}, ps.data(), ps.size() * 4);
    blob({0, 0, 0xFFFFFFFF, 4, 1}, "g_i", 4);
    blob({0xFFFFFFFF, 3, 0, 0, 1}, "g_tex", 6);
    std::vector<uint32_t> file = {0xFEFF0901, b.at()};
    file.insert(file.end(), b.d.begin(), b.d.end());
    file.insert(file.end(), s.begin(), s.end());
    std::vector<uint8_t> out(file.size() * 4);
    memcpy(out.data(), file.data(), out.size());
    return out;
}

// Counts the calls routed through an effect state manager and forwards them to the device.
struct CountingManager : ID3DXEffectStateManager {
    ULONG refs = 1;
    int renderStates = 0, shaders = 0, constants = 0;
    HRESULT WINAPI QueryInterface(REFIID, void** o) override { *o = NULL; return E_NOINTERFACE; }
    ULONG WINAPI AddRef() override { return ++refs; }
    ULONG WINAPI Release() override { return --refs; }
    HRESULT WINAPI SetTransform(D3DTRANSFORMSTATETYPE s, const D3DMATRIX* m) override { return g_dev->SetTransform(s, m); }
    HRESULT WINAPI SetMaterial(const D3DMATERIAL9* m) override { return g_dev->SetMaterial(m); }
    HRESULT WINAPI SetLight(DWORD i, const D3DLIGHT9* l) override { return g_dev->SetLight(i, l); }
    HRESULT WINAPI LightEnable(DWORD i, WINBOOL e) override { return g_dev->LightEnable(i, e); }
    HRESULT WINAPI SetRenderState(D3DRENDERSTATETYPE s, DWORD v) override { renderStates++; return g_dev->SetRenderState(s, v); }
    HRESULT WINAPI SetTexture(DWORD s, IDirect3DBaseTexture9* t) override { return g_dev->SetTexture(s, t); }
    HRESULT WINAPI SetTextureStageState(DWORD s, D3DTEXTURESTAGESTATETYPE t, DWORD v) override { return g_dev->SetTextureStageState(s, t, v); }
    HRESULT WINAPI SetSamplerState(DWORD s, D3DSAMPLERSTATETYPE t, DWORD v) override { return g_dev->SetSamplerState(s, t, v); }
    HRESULT WINAPI SetNPatchMode(FLOAT n) override { return g_dev->SetNPatchMode(n); }
    HRESULT WINAPI SetFVF(DWORD f) override { return g_dev->SetFVF(f); }
    HRESULT WINAPI SetVertexShader(IDirect3DVertexShader9* s) override { shaders++; return g_dev->SetVertexShader(s); }
    HRESULT WINAPI SetVertexShaderConstantF(UINT r, const FLOAT* d, UINT n) override { constants++; return g_dev->SetVertexShaderConstantF(r, d, n); }
    HRESULT WINAPI SetVertexShaderConstantI(UINT r, const INT* d, UINT n) override { return g_dev->SetVertexShaderConstantI(r, d, n); }
    HRESULT WINAPI SetVertexShaderConstantB(UINT r, const WINBOOL* d, UINT n) override { return g_dev->SetVertexShaderConstantB(r, d, n); }
    HRESULT WINAPI SetPixelShader(IDirect3DPixelShader9* s) override { shaders++; return g_dev->SetPixelShader(s); }
    HRESULT WINAPI SetPixelShaderConstantF(UINT r, const FLOAT* d, UINT n) override { constants++; return g_dev->SetPixelShaderConstantF(r, d, n); }
    HRESULT WINAPI SetPixelShaderConstantI(UINT r, const INT* d, UINT n) override { return g_dev->SetPixelShaderConstantI(r, d, n); }
    HRESULT WINAPI SetPixelShaderConstantB(UINT r, const WINBOOL* d, UINT n) override { return g_dev->SetPixelShaderConstantB(r, d, n); }
};

static ULONG refCount(IUnknown* u) { u->AddRef(); return u->Release(); }

static void drawQuad() {
    struct V { float x, y, z, u, v; } q[4] = {{-1, -1, 0.5f, 0, 1}, {-1, 1, 0.5f, 0, 0}, {1, -1, 0.5f, 1, 1}, {1, 1, 0.5f, 1, 0}};
    g_dev->SetFVF(D3DFVF_XYZ | D3DFVF_TEX1);
    g_dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(V));
}

static void testSynthetic() {
    std::vector<uint8_t> bin = buildSyntheticFx();
    ID3DXEffect* fx = NULL;
    ID3DXBuffer* err = NULL;
    HRESULT hr = D3DXCreateEffect(g_dev, bin.data(), (UINT)bin.size(), NULL, NULL, 0, NULL, &fx, &err);
    CHECK(SUCCEEDED(hr) && fx, "synthetic effect: 0x%08x %s", (unsigned)hr, err ? (const char*)err->GetBufferPointer() : "");
    if (err) err->Release();
    if (!fx) return;
    printf("synthetic effect:\n%s", ff_d3dx_effect_dump(fx).c_str());

    D3DXEFFECT_DESC ed;
    CHECK(SUCCEEDED(fx->GetDesc(&ed)) && ed.Parameters == 10 && ed.Techniques == 2, "GetDesc");
    D3DXHANDLE hM = fx->GetParameterByName(NULL, "g_mWVP"), hC = fx->GetParameterByName(NULL, "g_vColor"),
               hArr = fx->GetParameterByName(NULL, "g_arr"), hI = fx->GetParameterByName(NULL, "g_i"),
               hB = fx->GetParameterByName(NULL, "g_b"), hS = fx->GetParameterByName(NULL, "g_s"),
               hTex = fx->GetParameterByName(NULL, "g_tex"), hM43 = fx->GetParameterByName(NULL, "g_m43");
    CHECK(hM && hC && hArr && hI && hB && hS && hTex && hM43 && fx->GetParameterByName(NULL, "nope") == NULL, "GetParameterByName");
    CHECK(fx->GetParameter(NULL, 1) == hC && fx->GetParameterBySemantic(NULL, "campos") == fx->GetParameter(NULL, 7), "GetParameter / BySemantic");
    D3DXPARAMETER_DESC pd;
    CHECK(SUCCEEDED(fx->GetParameterDesc(hM, &pd)) && pd.Class == D3DXPC_MATRIX_ROWS && pd.Rows == 4 && pd.Columns == 4 &&
          pd.Bytes == 64 && pd.Annotations == 1 && !strcmp(pd.Name, "g_mWVP") && pd.Semantic == NULL, "matrix desc");
    CHECK(SUCCEEDED(fx->GetParameterDesc(hArr, &pd)) && pd.Elements == 3 && pd.Bytes == 12, "array desc");
    CHECK(SUCCEEDED(fx->GetParameterDesc("samp", &pd)) && pd.Type == D3DXPT_SAMPLER2D && pd.Class == D3DXPC_OBJECT, "sampler desc (by name)");
    const char* str = NULL;
    CHECK(SUCCEEDED(fx->GetString(fx->GetAnnotationByName(hM, "UIName"), &str)) && str && !strcmp(str, "wvp"), "string annotation");
    CHECK(SUCCEEDED(fx->GetString(hS, &str)) && !strcmp(str, "hello"), "string parameter");
    CHECK(SUCCEEDED(fx->SetString(hS, "bye")) && SUCCEEDED(fx->GetString("g_s", &str)) && !strcmp(str, "bye"), "SetString");

    D3DXHANDLE t0 = fx->GetTechniqueByName("T0"), t1 = fx->GetTechnique(1);
    INT q = 0;
    CHECK(t0 && t1 && SUCCEEDED(fx->GetInt(fx->GetAnnotationByName(t0, "Quality"), &q)) && q == 2, "technique annotation");
    D3DXTECHNIQUE_DESC td;
    CHECK(SUCCEEDED(fx->GetTechniqueDesc("T1", &td)) && td.Passes == 1 && !strcmp(td.Name, "T1"), "technique by name");
    D3DXPASS_DESC passd;
    CHECK(SUCCEEDED(fx->GetPassDesc(fx->GetPass(t0, 0), &passd)) && passd.pVertexShaderFunction && passd.pPixelShaderFunction &&
          passd.pVertexShaderFunction[0] == 0xFFFE0101 && passd.pPixelShaderFunction[0] == 0xFFFF0101 && fx->GetPassByName(t0, "P0"), "pass desc");
    D3DXHANDLE next = NULL;
    CHECK(fx->GetCurrentTechnique() == t0 && SUCCEEDED(fx->ValidateTechnique(t0)) && SUCCEEDED(fx->FindNextValidTechnique(NULL, &next)) &&
          next == t0 && SUCCEEDED(fx->FindNextValidTechnique(t0, &next)) && next == t1, "Validate/FindNextValidTechnique");
    CHECK(fx->IsParameterUsed(hC, t0) && fx->IsParameterUsed(hTex, t0) && fx->IsParameterUsed(hI, t0) && !fx->IsParameterUsed(hS, t0) &&
          !fx->IsParameterUsed(hC, t1), "IsParameterUsed");

    // conversions, arrays, elements
    FLOAT f = 0;
    BOOL bo = FALSE;
    CHECK(SUCCEEDED(fx->SetFloat(hI, 3.6f)) && SUCCEEDED(fx->GetInt(hI, &q)) && q == 4 && SUCCEEDED(fx->GetFloat(hI, &f)) && f == 4.0f, "float -> int param");
    CHECK(SUCCEEDED(fx->SetInt(hB, 5)) && SUCCEEDED(fx->GetBool(hB, &bo)) && bo == TRUE && SUCCEEDED(fx->GetInt(hB, &q)) && q == 1, "int -> bool param");
    CHECK(SUCCEEDED(fx->GetFloat(fx->GetParameterElement(hArr, 1), &f)) && f == 2.0f && fx->GetParameterElement(hArr, 3) == NULL, "array element");
    float arr[3] = {4, 5, 6}, back[3] = {};
    CHECK(SUCCEEDED(fx->SetFloatArray(hArr, arr, 3)) && SUCCEEDED(fx->GetFloatArray(hArr, back, 3)) && back[2] == 6 &&
          SUCCEEDED(fx->GetFloat("g_arr[2]", &f)) && f == 6 && FAILED(fx->SetFloatArray(hArr, arr, 4)), "float arrays");
    D3DXVECTOR4 v4(9, 9, 9, 9);
    CHECK(SUCCEEDED(fx->GetVector("g_v3", &v4)) && v4.x == 1 && v4.z == 3 && v4.w == 0, "GetVector on float3");
    D3DXMATRIX m, mb, mt;
    for (int i = 0; i < 16; i++) ((float*)m)[i] = (float)(i + 1);
    CHECK(SUCCEEDED(fx->SetMatrix(hM43, &m)) && SUCCEEDED(fx->GetMatrix(hM43, &mb)) && mb._11 == 1 && mb._13 == 3 && mb._14 == 0 &&
          mb._43 == 15 && mb._44 == 0, "float4x3 keeps 4 rows x 3 columns");
    CHECK(SUCCEEDED(fx->GetMatrixTranspose(hM43, &mt)) && mt._31 == 3 && mt._34 == 15, "GetMatrixTranspose");
    CHECK(SUCCEEDED(fx->SetMatrixTranspose(hM43, &m)) && SUCCEEDED(fx->GetMatrix(hM43, &mb)) && mb._12 == 5 && mb._21 == 2, "SetMatrixTranspose");
    float raw[12];
    CHECK(SUCCEEDED(fx->GetValue(hM43, raw, sizeof(raw))) && raw[1] == 5 && raw[3] == 2, "GetValue raw row-major layout");

    // parameter block
    D3DXVECTOR4 red(1, 0, 0, 1), blue(0, 0, 1, 1), green(0, 1, 0, 1);
    CHECK_HR(fx->BeginParameterBlock());
    fx->SetVector(hC, &red);
    D3DXHANDLE blk = fx->EndParameterBlock();
    fx->SetVector(hC, &blue);
    CHECK(blk && SUCCEEDED(fx->ApplyParameterBlock(blk)) && SUCCEEDED(fx->GetVector(hC, &v4)) && v4.x == 1 && v4.z == 0, "parameter block");
    CHECK(SUCCEEDED(fx->DeleteParameterBlock(blk)) && FAILED(fx->ApplyParameterBlock(blk)), "DeleteParameterBlock");

    // texture reference counting
    IDirect3DTexture9* tex = NULL;
    g_dev->CreateTexture(2, 2, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, NULL);
    D3DLOCKED_RECT lr;
    tex->LockRect(0, &lr, NULL, 0);
    for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++) ((DWORD*)((char*)lr.pBits + y * lr.Pitch))[x] = 0xFFFFFFFF;
    tex->UnlockRect(0);
    ULONG before = refCount(tex);
    CHECK(SUCCEEDED(fx->SetTexture(hTex, tex)) && refCount(tex) == before + 1, "SetTexture AddRefs");
    IDirect3DBaseTexture9* got = NULL;
    CHECK(SUCCEEDED(fx->GetTexture(hTex, &got)) && got == tex, "GetTexture");
    if (got) got->Release();

    // render: quad [-1,1]^2 scaled by 0.5 and moved by (0.5, 0.5) -> top-right quarter of the screen
    D3DXMATRIX s, t, wvp;
    D3DXMatrixScaling(&s, 0.5f, 0.5f, 1);
    D3DXMatrixTranslation(&t, 0.5f, 0.5f, 0);
    D3DXMatrixMultiply(&wvp, &s, &t);
    fx->SetMatrix(hM, &wvp);
    D3DXVECTOR4 color(1, 0.5f, 0.25f, 1);
    fx->SetVector("g_vColor", &color);
    fx->SetInt(hI, 7);
    g_dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
    g_dev->SetRenderState(D3DRS_TEXTUREFACTOR, 0x11);
    g_dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    g_dev->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kClear, 1.0f, 0);
    g_dev->BeginScene();
    UINT passes = 0;
    DWORD rs = 0;
    CHECK(SUCCEEDED(fx->SetTechnique("T0")) && SUCCEEDED(fx->Begin(&passes, 0)) && passes == 1, "Begin");
    CHECK_HR(fx->BeginPass(0));
    g_dev->GetRenderState(D3DRS_TEXTUREFACTOR, &rs);
    CHECK(rs == 7, "TextureFactor = <g_i> -> %u", (unsigned)rs);
    g_dev->GetRenderState(D3DRS_CULLMODE, &rs);
    CHECK(rs == D3DCULL_NONE, "CullMode = NONE");
    g_dev->GetSamplerState(0, D3DSAMP_MINFILTER, &rs);
    CHECK(rs == D3DTEXF_POINT, "sampler_state MinFilter");
    IDirect3DBaseTexture9* bound = NULL;
    g_dev->GetTexture(0, &bound);
    CHECK(bound == tex, "sampler_state Texture = <g_tex> bound to s0");
    if (bound) bound->Release();
    float c[16] = {};
    g_dev->GetVertexShaderConstantF(0, c, 4);
    CHECK(approx(c[0], 0.5f) && approx(c[3], 0.5f) && approx(c[5], 0.5f) && approx(c[7], 0.5f) && c[1] == 0 && c[12] == 0 && approx(c[15], 1),
          "float4x4 -> column-major registers (c0 = %g %g %g %g, c3 = %g %g %g %g)", c[0], c[1], c[2], c[3], c[12], c[13], c[14], c[15]);
    drawQuad();
    fx->SetInt(hI, 9);
    CHECK_HR(fx->CommitChanges());
    g_dev->GetRenderState(D3DRS_TEXTUREFACTOR, &rs);
    CHECK(rs == 9, "CommitChanges re-applies <g_i> -> %u", (unsigned)rs);
    CHECK_HR(fx->EndPass());
    CHECK_HR(fx->End());
    g_dev->EndScene();
    g_dev->GetRenderState(D3DRS_CULLMODE, &rs);
    CHECK(rs == D3DCULL_CCW, "End restores CullMode (%u)", (unsigned)rs);
    g_dev->GetRenderState(D3DRS_TEXTUREFACTOR, &rs);
    CHECK(rs == 0x11, "End restores TextureFactor");
    g_dev->GetSamplerState(0, D3DSAMP_MINFILTER, &rs);
    CHECK(rs == D3DTEXF_LINEAR, "End restores sampler state");
    std::vector<DWORD> px = readBack();
    saveBackBuffer("synthetic.png");
    CHECK_PX(px, 48, 16, 255, 128, 64, 3, "quad (tex * g_vColor)");
    CHECK_PX(px, 16, 16, 0x10, 0x20, 0x30, 1, "left of quad");
    CHECK_PX(px, 48, 48, 0x10, 0x20, 0x30, 1, "below quad");

    // CommitChanges between draws picks up new constants; DONOTSAVESTATE leaves the states set
    g_dev->Clear(0, NULL, D3DCLEAR_TARGET, kClear, 1.0f, 0);
    g_dev->BeginScene();
    fx->Begin(&passes, D3DXFX_DONOTSAVESTATE);
    fx->BeginPass(0);
    fx->SetVector(hC, &green);
    fx->CommitChanges();
    drawQuad();
    fx->EndPass();
    fx->End();
    g_dev->EndScene();
    px = readBack();
    CHECK_PX(px, 48, 16, 0, 255, 0, 3, "after CommitChanges");
    g_dev->GetRenderState(D3DRS_CULLMODE, &rs);
    CHECK(rs == D3DCULL_NONE, "D3DXFX_DONOTSAVESTATE keeps the effect's CullMode");

    // state manager receives the calls
    CountingManager mgr;
    fx->SetStateManager(&mgr);
    fx->Begin(&passes, D3DXFX_DONOTSAVESTATE);
    fx->BeginPass(0);
    fx->EndPass();
    fx->End();
    ID3DXEffectStateManager* gm = NULL;
    CHECK(SUCCEEDED(fx->GetStateManager(&gm)) && gm == &mgr && mgr.renderStates == 4 && mgr.shaders == 2 && mgr.constants == 2,
          "state manager: %d render states, %d shaders, %d constants", mgr.renderStates, mgr.shaders, mgr.constants);
    if (gm) gm->Release();
    fx->SetStateManager(NULL);
    CHECK(mgr.refs == 1, "state manager released");

    CHECK(fx->Release() == 0, "effect released");
    CHECK(refCount(tex) == before, "effect released its texture reference");
    tex->Release();
}

// ================================================================ HLSL source and bad input
static void testRejects() {
    const char hlsl[] = "float4 c; float4 PS() : COLOR0 { return c; } technique T { pass P { PixelShader = compile ps_2_0 PS(); } }";
    ID3DXEffect* fx = (ID3DXEffect*)1;
    ID3DXBuffer* err = NULL;
    HRESULT hr = D3DXCreateEffect(g_dev, hlsl, sizeof(hlsl), NULL, NULL, 0, NULL, &fx, &err);
    CHECK(FAILED(hr) && fx == NULL && err && !strcmp((const char*)err->GetBufferPointer(),
          "HLSL effect compilation is not available on macOS; ship a precompiled .fxo"), "HLSL source rejected with the error text");
    if (err) err->Release();
    std::string ripple = g_data + "/WaterRipple.fx";
    if (exists(ripple)) {
        err = NULL;
        hr = D3DXCreateEffectFromFileA(g_dev, ripple.c_str(), NULL, NULL, 0, NULL, &fx, &err);
        CHECK(FAILED(hr) && fx == NULL && err, "WaterRipple.fx (HLSL) fails cleanly: 0x%08x", (unsigned)hr);
        if (err) { printf("WaterRipple.fx -> 0x%08x \"%s\"\n", (unsigned)hr, (const char*)err->GetBufferPointer()); err->Release(); }
    } else {
        printf("SKIP WaterRipple.fx (no DC test data in %s)\n", g_data.c_str());
    }
    uint32_t junk[8] = {0xFEFF0901, 0x7FFFFFF0, 1, 2, 3, 4, 5, 6};
    err = NULL;
    CHECK(FAILED(D3DXCreateEffect(g_dev, junk, sizeof(junk), NULL, NULL, 0, NULL, &fx, &err)) && fx == NULL, "corrupt binary rejected");
    if (err) err->Release();
    CHECK(FAILED(D3DXCreateEffectFromFileA(g_dev, "no/such/file.fxo", NULL, NULL, 0, NULL, &fx, NULL)), "missing file");
    CHECK(FAILED(D3DXCreateEffectFromResourceA(g_dev, NULL, MAKEINTRESOURCE(191), NULL, NULL, 0, NULL, &fx, NULL)) && fx == NULL,
          "IDR_DATA2 (HLSL blur effect) fails cleanly");
}

// ================================================================ DC effects
// Vertex shader inputs (usage, index) from the dcl instructions of SM2/3 bytecode.
static std::vector<std::pair<BYTE, BYTE>> vsInputs(const DWORD* code) {
    std::vector<std::pair<BYTE, BYTE>> r;
    for (size_t i = 1; code[i] != 0x0000FFFF;) {
        DWORD t = code[i];
        if ((t & 0xFFFF) == 0xFFFE) { i += 1 + ((t >> 16) & 0x7FFF); continue; }
        if ((t & 0xFFFF) == 31) {
            DWORD u = code[i + 1], reg = code[i + 2];
            if ((((reg >> 28) & 7) | ((reg >> 8) & 0x18)) == D3DSPR_INPUT) r.push_back({(BYTE)(u & 0x1F), (BYTE)((u >> 16) & 0xF)});
        }
        i += 1 + ((t >> 24) & 0xF);
    }
    return r;
}

static IDirect3DTexture9* patternTexture(int seed) {
    IDirect3DTexture9* t = NULL;
    g_dev->CreateTexture(32, 32, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, NULL);
    D3DLOCKED_RECT lr;
    t->LockRect(0, &lr, NULL, 0);
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++)
            ((DWORD*)((char*)lr.pBits + y * lr.Pitch))[x] = 0xFF000000 | (x * 8 + seed * 40) % 256 << 16 | (y * 8) << 8 | ((x ^ y) * 8 + seed * 90) % 256;
    t->UnlockRect(0);
    CHECK_HR(D3DXFilterTexture(t, NULL, 0, D3DX_FILTER_BOX));
    return t;
}
static IDirect3DVolumeTexture9* volumeTexture() {
    IDirect3DVolumeTexture9* t = NULL;
    g_dev->CreateVolumeTexture(8, 8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, NULL);
    D3DLOCKED_BOX lb;
    t->LockBox(0, &lb, NULL, 0);
    for (int z = 0; z < 8; z++)
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++) ((DWORD*)((char*)lb.pBits + z * lb.SlicePitch + y * lb.RowPitch))[x] = 0xFF000000 | x * 32 << 16 | y * 32 << 8 | z * 32;
    t->UnlockBox(0);
    return t;
}

// Renders every technique of a DC effect over a grid with all vertex inputs as float4. Techniques that use the
// 4x4 matrix get a world-space grid in the XZ plane (setCommon maps x, z to the screen); the others (full-screen
// passes) get clip-space positions.
static void renderAll(ID3DXEffect* fx, const char* tag, float scale) {
    D3DXEFFECT_DESC ed;
    fx->GetDesc(&ed);
    for (UINT ti = 0; ti < ed.Techniques; ti++) {
        D3DXHANDLE th = fx->GetTechnique(ti);
        D3DXTECHNIQUE_DESC td;
        fx->GetTechniqueDesc(th, &td);
        bool world = false;
        for (UINT i = 0; i < ed.Parameters; i++) {
            D3DXPARAMETER_DESC d;
            fx->GetParameterDesc(fx->GetParameter(NULL, i), &d);
            if (d.Class == D3DXPC_MATRIX_ROWS && d.Rows == 4 && fx->IsParameterUsed(fx->GetParameter(NULL, i), th)) world = true;
        }
        CHECK(SUCCEEDED(fx->ValidateTechnique(th)), "%s/%s validates", tag, td.Name);
        CHECK_HR(fx->SetTechnique(th));
        D3DXPASS_DESC pd;
        fx->GetPassDesc(fx->GetPass(th, 0), &pd);
        if (!pd.pVertexShaderFunction) { CHECK(false, "%s/%s has a vertex shader", tag, td.Name); continue; }
        std::vector<std::pair<BYTE, BYTE>> ins = vsInputs(pd.pVertexShaderFunction);
        std::vector<D3DVERTEXELEMENT9> decl;
        for (size_t i = 0; i < ins.size(); i++) decl.push_back({0, (WORD)(16 * i), D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, ins[i].first, ins[i].second});
        decl.push_back(D3DDECL_END());
        IDirect3DVertexDeclaration9* vd = NULL;
        CHECK_HR(g_dev->CreateVertexDeclaration(decl.data(), &vd));
        const int N = 8;
        std::vector<float> vb;
        auto vert = [&](int gx, int gy) {
            float u = (float)gx / N, v = (float)gy / N;
            for (auto& in : ins) {
                float e[4] = {0, 0, 0, 1};
                switch (in.first) {
                case D3DDECLUSAGE_POSITION:
                    e[0] = (u * 2 - 1) * (world ? scale : 1);
                    e[world ? 2 : 1] = (1 - v * 2) * (world ? scale : 1);
                    break;
                case D3DDECLUSAGE_NORMAL: e[0] = 0; e[1] = 0; e[2] = -1; e[3] = 0; break;
                case D3DDECLUSAGE_TEXCOORD: e[0] = u; e[1] = v; e[2] = u; e[3] = v; break;
                case D3DDECLUSAGE_COLOR: e[0] = e[1] = e[2] = 1; break;
                case D3DDECLUSAGE_TANGENT: e[0] = 1; e[3] = 0; break;
                case D3DDECLUSAGE_BINORMAL: e[1] = 1; e[3] = 0; break;
                }
                vb.insert(vb.end(), e, e + 4);
            }
        };
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++) { vert(x, y); vert(x + 1, y); vert(x, y + 1); vert(x + 1, y); vert(x + 1, y + 1); vert(x, y + 1); }

        g_dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
        g_dev->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
        g_dev->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, kClear, 1.0f, 0);
        g_dev->BeginScene();
        UINT passes = 0;
        HRESULT hb = fx->Begin(&passes, 0);
        CHECK(SUCCEEDED(hb) && passes >= 1, "%s/%s Begin", tag, td.Name);
        for (UINT p = 0; p < passes; p++) {
            CHECK(SUCCEEDED(fx->BeginPass(p)), "%s/%s BeginPass(%u)", tag, td.Name, p);
            g_dev->SetVertexDeclaration(vd);
            CHECK(SUCCEEDED(g_dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2 * N * N, vb.data(), (UINT)(16 * ins.size()))), "%s/%s draw", tag, td.Name);
            CHECK_HR(fx->EndPass());
        }
        CHECK_HR(fx->End());
        g_dev->EndScene();
        DWORD cull = 0;
        g_dev->GetRenderState(D3DRS_CULLMODE, &cull);
        CHECK(cull == D3DCULL_CCW, "%s/%s End restores CullMode", tag, td.Name);
        std::vector<DWORD> px = readBack();
        saveBackBuffer(std::string(tag) + "_" + td.Name + ".png");
        std::set<DWORD> colors;
        int changed = 0;
        for (DWORD c : px) { changed += (c & 0xFFFFFF) != (kClear & 0xFFFFFF); colors.insert(c & 0xFFFFFF); }
        printf("  %s/%s (%s positions): %zu vertex inputs, %d%% pixels drawn, %zu distinct colours\n", tag, td.Name, world ? "world" : "clip", ins.size(), changed * 100 / (W * H), colors.size());
        CHECK(changed > W * H / 10 && colors.size() > 8, "%s/%s renders non-trivial output (%d changed, %zu colours)", tag, td.Name, changed, colors.size());
        vd->Release();
    }
}

static ID3DXEffect* loadDC(const char* name) {
    std::string path = g_data + "/" + name;
    if (!exists(path)) { printf("SKIP %s (no DC test data in %s)\n", name, g_data.c_str()); return NULL; }
    ID3DXEffect* fx = NULL;
    ID3DXBuffer* err = NULL;
    HRESULT hr = D3DXCreateEffectFromFileA(g_dev, path.c_str(), NULL, NULL, 0, NULL, &fx, &err);
    CHECK(SUCCEEDED(hr) && fx, "%s: 0x%08x %s", name, (unsigned)hr, err ? (const char*)err->GetBufferPointer() : "");
    if (err) err->Release();
    if (fx) printf("---- %s\n%s", name, ff_d3dx_effect_dump(fx).c_str());
    return fx;
}

static void setCommon(ID3DXEffect* fx, std::vector<IUnknown*>& keep, float scale) {
    D3DXMATRIX m(1 / scale, 0, 0, 0, 0, 0, 0, 0, 0, 1 / scale, 0, 0, 0, 0, 0.5f, 1);  // world (x, z) / scale -> clip (x, y), depth 0.5
    D3DXEFFECT_DESC ed;
    fx->GetDesc(&ed);
    for (UINT i = 0; i < ed.Parameters; i++) {
        D3DXHANDLE h = fx->GetParameter(NULL, i);
        D3DXPARAMETER_DESC d;
        fx->GetParameterDesc(h, &d);
        if (d.Class == D3DXPC_MATRIX_ROWS && d.Rows == 4 && d.Columns == 4) CHECK_HR(fx->SetMatrix(h, &m));
        if (d.Type >= D3DXPT_TEXTURE && d.Type <= D3DXPT_TEXTURECUBE) {
            IDirect3DBaseTexture9* t = strstr(d.Name, "Vol") ? (IDirect3DBaseTexture9*)volumeTexture() : (IDirect3DBaseTexture9*)patternTexture(i);
            CHECK_HR(fx->SetTexture(h, t));
            keep.push_back(t);
        }
    }
    fx->SetFloat("g_fTime", 2.0f);
}

static void testGrass() {
    ID3DXEffect* fx = loadDC("Grass.fxo");
    if (!fx) return;
    D3DXEFFECT_DESC ed;
    D3DXTECHNIQUE_DESC t0, t1;
    CHECK(SUCCEEDED(fx->GetDesc(&ed)) && ed.Parameters == 11 && ed.Techniques == 2 && SUCCEEDED(fx->GetTechniqueDesc(fx->GetTechnique(0), &t0)) &&
          SUCCEEDED(fx->GetTechniqueDesc(fx->GetTechnique(1), &t1)) && !strcmp(t0.Name, "GrassHigh") && !strcmp(t1.Name, "GrassMed"), "Grass layout");
    D3DXPARAMETER_DESC pd;
    CHECK(SUCCEEDED(fx->GetParameterDesc("g_mVP", &pd)) && pd.Class == D3DXPC_MATRIX_ROWS && pd.Bytes == 64, "g_mVP");
    CHECK(SUCCEEDED(fx->GetParameterDesc("sampBlade", &pd)) && pd.Type == D3DXPT_SAMPLER2D, "sampBlade");
    CHECK(fx->IsParameterUsed("g_texBlade", "GrassHigh") && fx->IsParameterUsed("g_fTime", "GrassMed") && fx->IsParameterUsed("g_vFade", "GrassMed"),
          "IsParameterUsed through sampler / preshader");
    std::vector<IUnknown*> keep;
    setCommon(fx, keep, 1);
    D3DXVECTOR4 fade(10, 30, 0, 0), fog(100, 400, 0, 0), wind(1, 0, 0.5f, 1), fogc(0.5f, 0.6f, 0.7f, 1), tint(1, 1, 1, 1);
    fx->SetVector("g_vFade", &fade);
    fx->SetVector("g_vFogRange", &fog);
    fx->SetVector("g_vWind", &wind);
    fx->SetVector("g_vFogColor", &fogc);
    fx->SetVector("g_vSunTint", &tint);
    // preshader outputs: time * 1.7 / 3.4 (/ 6.1), 1 / max(fade.y - fade.x, 0.001), 1 / max(fog.y - fog.x, 0.001)
    UINT passes;
    float c[20] = {};
    fx->SetTechnique("GrassHigh");
    fx->Begin(&passes, D3DXFX_DONOTSAVESTATE);
    fx->BeginPass(0);
    g_dev->GetVertexShaderConstantF(0, c, 5);
    CHECK(approx(c[0], 3.4f) && approx(c[4], 6.8f) && approx(c[8], 12.2f) && approx(c[12], 0.05f) && approx(c[16], 1 / 300.0f),
          "GrassHigh preshader -> c0..c4.x = %g %g %g %g %g", c[0], c[4], c[8], c[12], c[16]);
    fx->EndPass();
    fx->End();
    fx->SetTechnique("GrassMed");
    fx->Begin(&passes, D3DXFX_DONOTSAVESTATE);
    fx->BeginPass(0);
    g_dev->GetVertexShaderConstantF(4, c, 4);
    CHECK(approx(c[0], 3.4f) && approx(c[4], 6.8f) && approx(c[8], 0.05f) && approx(c[12], 1 / 300.0f),
          "GrassMed preshader -> c4..c7.x = %g %g %g %g", c[0], c[4], c[8], c[12]);
    fx->EndPass();
    fx->End();
    renderAll(fx, "Grass", 1);
    CHECK(fx->Release() == 0, "Grass released");
    for (IUnknown* u : keep) u->Release();
}

static void testWater() {
    ID3DXEffect* fx = loadDC("WaterHQ.fxo");
    if (!fx) return;
    D3DXEFFECT_DESC ed;
    CHECK(SUCCEEDED(fx->GetDesc(&ed)) && ed.Parameters == 36 && ed.Techniques == 6, "WaterHQ layout");
    static const char* names[] = {"Underwater", "WaterHigh", "WaterMid", "WaterStorm", "WaterOceanMid", "WaterCloudSea"};
    for (int i = 0; i < 6; i++) CHECK(fx->GetTechniqueByName(names[i]) == fx->GetTechnique(i), "technique %s", names[i]);
    D3DXVECTOR4 v;
    CHECK(SUCCEEDED(fx->GetVector("g_vSunDir", &v)) && approx(v.x, 0.38f, 1e-3f) && approx(v.y, 0.72f, 1e-3f), "file default g_vSunDir");
    std::vector<IUnknown*> keep;
    setCommon(fx, keep, 1000);  // a 2000 x 2000 unit sea: the shaders sample their textures every few hundred units
    // ocean grid at y = 70, inside the cloud layer g_vCloud.x - g_vCloud.y .. g_vCloud.x (the file default y = -10000 parks
    // it far below), camera above it
    D3DXVECTOR4 ocean(0, 70, 0, 0), camPos(0, 120, 0, 1);
    fx->SetVector("g_vOcean", &ocean);
    fx->SetVector("g_vCamPos", &camPos);
    // WaterCloudSea pixel shader preshader: c0.x = cloud.y * 0.3, c1.x = time * 0.0006,
    // c4.xy = 2 * (cloud.w * 0.22 + 0.15) * time * (cos a, sin a) with a = cloud.z wrapped to [-pi, pi]
    D3DXVECTOR4 cloud(86, 34, 0.7f, 0.5f);
    fx->SetVector("g_vCloud", &cloud);
    UINT passes;
    float c[20] = {};
    fx->SetTechnique("WaterCloudSea");
    fx->Begin(&passes, D3DXFX_DONOTSAVESTATE);
    fx->BeginPass(0);
    g_dev->GetPixelShaderConstantF(0, c, 5);
    float k = 2 * (0.5f * 0.22f + 0.15f) * 2.0f;
    CHECK(approx(c[0], 10.2f) && approx(c[4], 0.0012f) && approx(c[16], k * cosf(0.7f)) && approx(c[17], k * sinf(0.7f)),
          "WaterCloudSea preshader -> c0.x %g c1.x %g c4.xy %g %g", c[0], c[4], c[16], c[17]);
    fx->EndPass();
    fx->End();
    renderAll(fx, "WaterHQ", 1000);
    CHECK(fx->Release() == 0, "WaterHQ released");
    for (IUnknown* u : keep) u->Release();
}

// ================================================================ D3DXFilterTexture / D3DXLoadSurfaceFromFileInMemory
static void stbToVec(void* ctx, void* data, int size) { ((std::vector<uint8_t>*)ctx)->insert(((std::vector<uint8_t>*)ctx)->end(), (uint8_t*)data, (uint8_t*)data + size); }

static void testTextureHelpers() {
    IDirect3DTexture9* t = NULL;
    CHECK_HR(g_dev->CreateTexture(4, 4, 3, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, NULL));
    D3DLOCKED_RECT lr;
    t->LockRect(0, &lr, NULL, 0);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) ((DWORD*)((char*)lr.pBits + y * lr.Pitch))[x] = D3DCOLOR_ARGB(255, x * 60, y * 60, (x + y) % 2 ? 200 : 0);
    t->UnlockRect(0);
    CHECK_HR(D3DXFilterTexture(t, NULL, 0, D3DX_DEFAULT));
    t->LockRect(1, &lr, NULL, D3DLOCK_READONLY);
    DWORD l1 = ((DWORD*)lr.pBits)[0], l1b = ((DWORD*)((char*)lr.pBits + lr.Pitch))[1];
    t->UnlockRect(1);
    t->LockRect(2, &lr, NULL, D3DLOCK_READONLY);
    DWORD l2 = ((DWORD*)lr.pBits)[0];
    t->UnlockRect(2);
    CHECK(l1 == D3DCOLOR_ARGB(255, 30, 30, 100) && l1b == D3DCOLOR_ARGB(255, 150, 150, 100), "box level 1: %08x %08x", (unsigned)l1, (unsigned)l1b);
    CHECK(l2 == D3DCOLOR_ARGB(255, 90, 90, 100), "box level 2: %08x", (unsigned)l2);
    CHECK_HR(D3DXFilterTexture(t, NULL, 0, D3DX_FILTER_POINT));
    t->LockRect(1, &lr, NULL, D3DLOCK_READONLY);
    l1b = ((DWORD*)((char*)lr.pBits + lr.Pitch))[1];
    t->UnlockRect(1);
    CHECK(l1b == D3DCOLOR_ARGB(255, 120, 120, 0), "point level 1: %08x", (unsigned)l1b);
    CHECK(FAILED(D3DXFilterTexture(t, NULL, 3, D3DX_DEFAULT)), "source level out of range");
    t->Release();

    // DXT1 mips survive a decode/box/encode round trip (solid colour stays solid)
    IDirect3DTexture9* dxt = NULL;
    CHECK_HR(g_dev->CreateTexture(8, 8, 0, 0, D3DFMT_DXT1, D3DPOOL_MANAGED, &dxt, NULL));
    dxt->LockRect(0, &lr, NULL, 0);
    for (int by = 0; by < 2; by++)
        for (int bx = 0; bx < 2; bx++) {
            uint8_t* b = (uint8_t*)lr.pBits + by * lr.Pitch + bx * 8;
            b[0] = 0x00; b[1] = 0xF8; b[2] = 0x00; b[3] = 0xF8;  // red 565 both endpoints
            memset(b + 4, 0, 4);
        }
    dxt->UnlockRect(0);
    CHECK_HR(D3DXFilterTexture(dxt, NULL, 0, D3DX_FILTER_BOX));
    dxt->LockRect(3, &lr, NULL, D3DLOCK_READONLY);
    uint16_t c0 = ((uint16_t*)lr.pBits)[0];
    dxt->UnlockRect(3);
    CHECK(c0 == 0xF800, "DXT1 1x1 level stays red (%04x)", c0);
    dxt->Release();

    // PNG 4x2 -> surfaces
    uint8_t rgba[4 * 2 * 4];
    for (int i = 0; i < 8; i++) { rgba[i * 4] = (uint8_t)(i * 30); rgba[i * 4 + 1] = 100; rgba[i * 4 + 2] = (uint8_t)(255 - i * 30); rgba[i * 4 + 3] = 255; }
    std::vector<uint8_t> png;
    stbi_write_png_to_func(stbToVec, &png, 4, 2, 4, rgba, 16);
    IDirect3DSurface9* s = NULL;
    CHECK_HR(g_dev->CreateOffscreenPlainSurface(4, 2, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &s, NULL));
    D3DXIMAGE_INFO info = {};
    CHECK_HR(D3DXLoadSurfaceFromFileInMemory(s, NULL, NULL, png.data(), (UINT)png.size(), NULL, D3DX_FILTER_NONE, 0, &info));
    CHECK(info.Width == 4 && info.Height == 2 && info.ImageFileFormat == D3DXIFF_PNG, "srcInfo");
    s->LockRect(&lr, NULL, D3DLOCK_READONLY);
    DWORD p5 = ((DWORD*)((char*)lr.pBits + lr.Pitch))[1];
    s->UnlockRect();
    CHECK(p5 == D3DCOLOR_ARGB(255, 150, 100, 105), "1:1 load: %08x", (unsigned)p5);
    RECT src = {2, 0, 4, 2}, dst = {0, 0, 1, 1};
    CHECK_HR(D3DXLoadSurfaceFromFileInMemory(s, NULL, &dst, png.data(), (UINT)png.size(), &src, D3DX_FILTER_BOX, D3DCOLOR_ARGB(255, 60, 100, 195), NULL));
    s->LockRect(&lr, NULL, D3DLOCK_READONLY);
    DWORD p0 = ((DWORD*)lr.pBits)[0], p1 = ((DWORD*)lr.pBits)[1];
    s->UnlockRect();
    // box of (60,100,195 keyed -> 0), (90,100,165), (180,100,75), (210,100,45)
    CHECK(p0 == D3DCOLOR_ARGB(191, 120, 75, 71) && p1 == D3DCOLOR_ARGB(255, 30, 100, 225), "rect + colour key + box: %08x %08x", (unsigned)p0, (unsigned)p1);
    s->Release();
    IDirect3DSurface9* rt = NULL;
    CHECK_HR(g_dev->CreateRenderTarget(4, 2, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &rt, NULL));
    CHECK_HR(D3DXLoadSurfaceFromFileInMemory(rt, NULL, NULL, png.data(), (UINT)png.size(), NULL, D3DX_DEFAULT, 0, NULL));
    IDirect3DSurface9* sys = NULL;
    g_dev->CreateOffscreenPlainSurface(4, 2, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, NULL);
    g_dev->GetRenderTargetData(rt, sys);
    sys->LockRect(&lr, NULL, D3DLOCK_READONLY);
    p5 = ((DWORD*)((char*)lr.pBits + lr.Pitch))[1];
    sys->UnlockRect();
    CHECK(p5 == D3DCOLOR_ARGB(255, 150, 100, 105), "D3DPOOL_DEFAULT target through UpdateSurface: %08x", (unsigned)p5);
    sys->Release();
    rt->Release();
}

int main(int argc, char** argv) {
    g_dir = argc > 1 ? argv[1] : ".";
    g_data = argc > 2 ? argv[2] : "../dc-testdata/fx";
    testHalf();
    printf("half: %d passed, %d failed\n", g_pass, g_fail);

    if (!SDL_Init(SDL_INIT_VIDEO)) { printf("FATAL SDL_Init: %s\n", SDL_GetError()); return 2; }
    SDL_Window* win = SDL_CreateWindow("fx_test", W, H, SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN);
    if (!win) { printf("FATAL SDL_CreateWindow: %s\n", SDL_GetError()); return 2; }
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d3d) { printf("FATAL Direct3DCreate9\n"); return 2; }
    D3DPRESENT_PARAMETERS pp = {};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferWidth = W;
    pp.BackBufferHeight = H;
    pp.BackBufferCount = 1;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.hDeviceWindow = (HWND)win;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, (HWND)win, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &g_dev);
    if (FAILED(hr)) { printf("FATAL CreateDevice 0x%08x\n", (unsigned)hr); return 2; }

    testRejects();
    testSynthetic();
    testTextureHelpers();
    printf("synthetic + helpers: %d passed, %d failed\n", g_pass, g_fail);
    testGrass();
    testWater();

    g_dev->Release();
    d3d->Release();
    printf("%s: %d passed, %d failed\n", g_fail ? "FAILED" : "OK", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
