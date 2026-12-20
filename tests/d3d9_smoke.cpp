// D3D9 smoke test for the native DXVK build: renders a small fixed-function scene, reads the
// backbuffer back, writes out/d3d9_smoke.bmp and asserts pixel colours. Exit code 0 = all checks pass.
// Headless by default (run with SDL_VIDEODRIVER=offscreen); pass --window to show it for ~3 s.
#include <windows.h>
#include <d3d9.h>
#include <SDL3/SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static const int W = 640, H = 480;
static int g_fail = 0;

#define CHECK_HR(expr) do { HRESULT hr_ = (expr); if (FAILED(hr_)) { \
  printf("FAIL  %s -> 0x%08x (line %d)\n", #expr, (unsigned)hr_, __LINE__); g_fail++; } } while (0)
#define REQUIRE_HR(expr) do { HRESULT hr_ = (expr); if (FAILED(hr_)) { \
  printf("FATAL %s -> 0x%08x (line %d)\n", #expr, (unsigned)hr_, __LINE__); return 2; } } while (0)

struct VtxRHW { float x, y, z, rhw; DWORD color; };
struct VtxTex { float x, y, z; DWORD color; float u, v; };
struct VtxPos { float x, y, z; };
#define FVF_RHW (D3DFVF_XYZRHW | D3DFVF_DIFFUSE)
#define FVF_TEX (D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1)

// vs_1_1: dcl_position v0 ; m4x4 oPos, v0, c0 ; mov oD0, c4
static const DWORD g_vs11[] = {
  0xFFFE0101,
  0x0000001F, 0x80000000, 0x900F0000,
  0x00000014, 0xC00F0000, 0x90E40000, 0xA0E40000,
  0x00000001, 0xD00F0000, 0xA0E40004,
  0x0000FFFF,
};

static D3DMATRIX identity() {
  D3DMATRIX m = {};
  m._11 = m._22 = m._33 = m._44 = 1.0f;
  return m;
}

static void writeBmp(const char* path, const std::vector<DWORD>& px) {
  #pragma pack(push, 1)
  struct { uint16_t type; uint32_t size; uint32_t reserved; uint32_t offset;
           uint32_t hdr; int32_t w, h; uint16_t planes, bpp; uint32_t comp, imgSize, xppm, yppm, used, important; } h = {};
  #pragma pack(pop)
  h.type = 0x4D42; h.offset = sizeof(h); h.size = sizeof(h) + W * H * 4;
  h.hdr = 40; h.w = W; h.h = -H; h.planes = 1; h.bpp = 32; h.imgSize = W * H * 4;
  FILE* f = fopen(path, "wb");
  if (!f) { printf("FAIL  cannot write %s\n", path); g_fail++; return; }
  fwrite(&h, sizeof(h), 1, f);
  fwrite(px.data(), 4, px.size(), f);
  fclose(f);
}

static void expectPixel(const std::vector<DWORD>& px, int x, int y, int r, int g, int b, int tol, const char* what) {
  DWORD c = px[y * W + x];
  int cr = (c >> 16) & 0xFF, cg = (c >> 8) & 0xFF, cb = c & 0xFF;
  bool ok = abs(cr - r) <= tol && abs(cg - g) <= tol && abs(cb - b) <= tol;
  printf("%s  (%3d,%3d) got (%3d,%3d,%3d) want (%3d,%3d,%3d) +-%d  %s\n", ok ? "ok  " : "FAIL", x, y, cr, cg, cb, r, g, b, tol, what);
  if (!ok) g_fail++;
}

static const char* fmtSupport(IDirect3D9* d3d, D3DFORMAT fmt, DWORD usage, D3DRESOURCETYPE type) {
  return SUCCEEDED(d3d->CheckDeviceFormat(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, usage, type, fmt)) ? "yes" : "NO";
}

int main(int argc, char** argv) {
  bool windowed = argc > 1 && !strcmp(argv[1], "--window");
  setenv("DXVK_WSI_DRIVER", "SDL3", 0);            // DXVK native needs to be told which window backend to use
  setenv("DXVK_SHADER_CACHE_PATH", "out/cache", 0); // default would be ~/.cache/dxvk
  setenv("DXVK_LOG_PATH", "out", 0);

  if (!SDL_Init(SDL_INIT_VIDEO)) { printf("FATAL SDL_Init: %s\n", SDL_GetError()); return 2; }
  printf("SDL video driver: %s\n", SDL_GetCurrentVideoDriver());
  SDL_Window* window = SDL_CreateWindow("d3d9_smoke", W, H, SDL_WINDOW_VULKAN | (windowed ? 0 : SDL_WINDOW_HIDDEN));
  if (!window) { printf("FATAL SDL_CreateWindow: %s\n", SDL_GetError()); return 2; }
  HWND hwnd = (HWND)window;   // DXVK native + SDL3 WSI: HWND is the SDL_Window*

  IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
  if (!d3d) { printf("FATAL Direct3DCreate9 returned null\n"); return 2; }

  D3DADAPTER_IDENTIFIER9 id = {};
  CHECK_HR(d3d->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &id));
  printf("adapter: %s\n", id.Description);

  // Caps and format support come from the adapter, so they print even if device creation fails below.
  D3DCAPS9 caps = {};
  CHECK_HR(d3d->GetDeviceCaps(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, &caps));
  printf("caps: VS %u.%u  PS %u.%u  maxTex %ux%u  simultaneousTextures %u  maxBlendStages %u  maxVertexBlendMatrices %u  maxStreams %u\n",
    (unsigned)D3DSHADER_VERSION_MAJOR(caps.VertexShaderVersion), (unsigned)D3DSHADER_VERSION_MINOR(caps.VertexShaderVersion),
    (unsigned)D3DSHADER_VERSION_MAJOR(caps.PixelShaderVersion), (unsigned)D3DSHADER_VERSION_MINOR(caps.PixelShaderVersion),
    (unsigned)caps.MaxTextureWidth, (unsigned)caps.MaxTextureHeight, (unsigned)caps.MaxSimultaneousTextures,
    (unsigned)caps.MaxTextureBlendStages, (unsigned)caps.MaxVertexBlendMatrices, (unsigned)caps.MaxStreams);

  printf("texture formats:");
  const struct { D3DFORMAT f; const char* n; } texFmts[] = {
    { D3DFMT_A8R8G8B8, "A8R8G8B8" }, { D3DFMT_X8R8G8B8, "X8R8G8B8" }, { D3DFMT_R8G8B8, "R8G8B8" },
    { D3DFMT_A4R4G4B4, "A4R4G4B4" }, { D3DFMT_X4R4G4B4, "X4R4G4B4" }, { D3DFMT_R5G6B5, "R5G6B5" },
    { D3DFMT_A1R5G5B5, "A1R5G5B5" }, { D3DFMT_X1R5G5B5, "X1R5G5B5" }, { D3DFMT_A8, "A8" }, { D3DFMT_L8, "L8" },
    { D3DFMT_A8L8, "A8L8" }, { D3DFMT_P8, "P8" }, { D3DFMT_DXT1, "DXT1" }, { D3DFMT_DXT2, "DXT2" },
    { D3DFMT_DXT3, "DXT3" }, { D3DFMT_DXT4, "DXT4" }, { D3DFMT_DXT5, "DXT5" },
  };
  for (auto& t : texFmts) printf(" %s=%s", t.n, fmtSupport(d3d, t.f, 0, D3DRTYPE_TEXTURE));
  printf("\nrender-target textures: A8R8G8B8=%s X8R8G8B8=%s R5G6B5=%s A4R4G4B4=%s\n",
    fmtSupport(d3d, D3DFMT_A8R8G8B8, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE), fmtSupport(d3d, D3DFMT_X8R8G8B8, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE),
    fmtSupport(d3d, D3DFMT_R5G6B5, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE), fmtSupport(d3d, D3DFMT_A4R4G4B4, D3DUSAGE_RENDERTARGET, D3DRTYPE_TEXTURE));
  printf("depth formats: D16=%s D24S8=%s D24X8=%s D32=%s D15S1=%s D24X4S4=%s\n",
    fmtSupport(d3d, D3DFMT_D16, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE), fmtSupport(d3d, D3DFMT_D24S8, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE),
    fmtSupport(d3d, D3DFMT_D24X8, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE), fmtSupport(d3d, D3DFMT_D32, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE),
    fmtSupport(d3d, D3DFMT_D15S1, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE), fmtSupport(d3d, D3DFMT_D24X4S4, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE));

  D3DPRESENT_PARAMETERS pp = {};
  pp.Windowed = TRUE;
  pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
  pp.BackBufferFormat = D3DFMT_X8R8G8B8;
  pp.BackBufferWidth = W;
  pp.BackBufferHeight = H;
  pp.BackBufferCount = 1;
  pp.EnableAutoDepthStencil = TRUE;
  pp.AutoDepthStencilFormat = D3DFMT_D16;
  pp.hDeviceWindow = hwnd;
  pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;

  // The game's d3dapp.cpp may pick any of these behaviours; make sure each one creates a device.
  const struct { DWORD flags; const char* name; } behaviours[] = {
    { D3DCREATE_SOFTWARE_VERTEXPROCESSING, "SOFTWARE_VP" },
    { D3DCREATE_MIXED_VERTEXPROCESSING, "MIXED_VP" },
    { D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE, "HARDWARE_VP|PURE" },
  };
  for (auto& b : behaviours) {
    IDirect3DDevice9* tmp = nullptr;
    D3DPRESENT_PARAMETERS p2 = pp;
    HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, b.flags, &p2, &tmp);
    printf("%s  CreateDevice(%s) -> 0x%08x\n", SUCCEEDED(hr) ? "ok  " : "FAIL", b.name, (unsigned)hr);
    if (FAILED(hr)) g_fail++;
    if (tmp) {
      if (b.flags & D3DCREATE_MIXED_VERTEXPROCESSING)
        printf("      SetSoftwareVertexProcessing(TRUE) -> 0x%08x\n", (unsigned)tmp->SetSoftwareVertexProcessing(TRUE));
      tmp->Release();
    }
  }

  IDirect3DDevice9* dev = nullptr;
  REQUIRE_HR(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev));

  // --- resources -------------------------------------------------------------------------
  // 2x2 checker, A8R8G8B8: [white, green / blue, white]
  IDirect3DTexture9* tex = nullptr;
  REQUIRE_HR(dev->CreateTexture(2, 2, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, nullptr));
  D3DLOCKED_RECT lr = {};
  REQUIRE_HR(tex->LockRect(0, &lr, nullptr, 0));
  ((DWORD*)lr.pBits)[0] = 0xFFFFFFFF; ((DWORD*)lr.pBits)[1] = 0xFF00FF00;
  DWORD* row1 = (DWORD*)((BYTE*)lr.pBits + lr.Pitch);
  row1[0] = 0xFF0000FF; row1[1] = 0xFFFFFFFF;
  CHECK_HR(tex->UnlockRect(0));

  // Same checker in A4R4G4B4, the 16-bit format the game uses most.
  IDirect3DTexture9* tex16 = nullptr;
  REQUIRE_HR(dev->CreateTexture(2, 2, 1, 0, D3DFMT_A4R4G4B4, D3DPOOL_MANAGED, &tex16, nullptr));
  REQUIRE_HR(tex16->LockRect(0, &lr, nullptr, 0));
  ((WORD*)lr.pBits)[0] = 0xFFFF; ((WORD*)lr.pBits)[1] = 0xF0F0;
  WORD* row1w = (WORD*)((BYTE*)lr.pBits + lr.Pitch);
  row1w[0] = 0xF00F; row1w[1] = 0xFFFF;
  CHECK_HR(tex16->UnlockRect(0));

  // Quad in local space [-1,1]^2, clockwise strip, diffuse (255,128,255).
  const VtxTex quad[4] = {
    { -1,  1, 0, 0xFFFF80FF, 0, 0 }, {  1,  1, 0, 0xFFFF80FF, 1, 0 },
    { -1, -1, 0, 0xFFFF80FF, 0, 1 }, {  1, -1, 0, 0xFFFF80FF, 1, 1 },
  };
  IDirect3DVertexBuffer9* vb = nullptr;
  REQUIRE_HR(dev->CreateVertexBuffer(sizeof(quad), D3DUSAGE_WRITEONLY, FVF_TEX, D3DPOOL_MANAGED, &vb, nullptr));
  void* p = nullptr;
  REQUIRE_HR(vb->Lock(0, sizeof(quad), &p, 0));
  memcpy(p, quad, sizeof(quad));
  CHECK_HR(vb->Unlock());

  IDirect3DVertexShader9* vs = nullptr;
  HRESULT hrVs = dev->CreateVertexShader(g_vs11, &vs);
  printf("%s  CreateVertexShader(vs_1_1 bytecode) -> 0x%08x\n", SUCCEEDED(hrVs) ? "ok  " : "FAIL", (unsigned)hrVs);
  if (FAILED(hrVs)) g_fail++;

  // --- scene -----------------------------------------------------------------------------
  CHECK_HR(dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, D3DCOLOR_XRGB(16, 32, 64), 1.0f, 0));
  CHECK_HR(dev->BeginScene());
  CHECK_HR(dev->SetRenderState(D3DRS_LIGHTING, FALSE));

  // (a) pre-transformed gouraud triangle, DrawPrimitiveUP
  const VtxRHW tri[3] = {
    {  40,  60, 0.5f, 1, 0xFFFF0000 }, { 280,  60, 0.5f, 1, 0xFF00FF00 }, { 160, 260, 0.5f, 1, 0xFF0000FF },
  };
  CHECK_HR(dev->SetTexture(0, nullptr));
  CHECK_HR(dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
  CHECK_HR(dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE));
  CHECK_HR(dev->SetFVF(FVF_RHW));
  CHECK_HR(dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, tri, sizeof(VtxRHW)));

  // (b) transformed + textured quads from a vertex buffer, texture * diffuse.
  // Ortho projection 8x6 world units -> 80 px per unit; view pushes the scene to z=5.
  D3DMATRIX world = identity(), view = identity(), proj = identity();
  view._43 = 5.0f;
  proj._11 = 2.0f / 8.0f; proj._22 = 2.0f / 6.0f; proj._33 = 1.0f / (10.0f - 1.0f); proj._43 = -1.0f / (10.0f - 1.0f);
  CHECK_HR(dev->SetTransform(D3DTS_VIEW, &view));
  CHECK_HR(dev->SetTransform(D3DTS_PROJECTION, &proj));
  CHECK_HR(dev->SetStreamSource(0, vb, 0, sizeof(VtxTex)));
  CHECK_HR(dev->SetFVF(FVF_TEX));
  CHECK_HR(dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE));
  CHECK_HR(dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
  CHECK_HR(dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE));
  CHECK_HR(dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1));
  CHECK_HR(dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE));
  CHECK_HR(dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT));
  CHECK_HR(dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
  world._41 = 2.0f; world._42 = 1.0f;                       // -> screen centre (480,160), 160x160 px
  CHECK_HR(dev->SetTransform(D3DTS_WORLD, &world));
  CHECK_HR(dev->SetTexture(0, tex));
  CHECK_HR(dev->DrawPrimitive(D3DPT_TRIANGLESTRIP, 0, 2));
  world._11 = world._22 = 0.5f; world._41 = 2.5f; world._42 = -2.0f;   // -> centre (520,400), 80x80 px
  CHECK_HR(dev->SetTransform(D3DTS_WORLD, &world));
  CHECK_HR(dev->SetTexture(0, tex16));
  CHECK_HR(dev->DrawPrimitive(D3DPT_TRIANGLESTRIP, 0, 2));

  // (d) vs_1_1 shader: position through c0..c3, colour from c4
  if (vs) {
    const VtxPos vq[4] = { { -1, 1, 0.5f }, { 1, 1, 0.5f }, { -1, -1, 0.5f }, { 1, -1, 0.5f } };
    const float c[5][4] = {
      { 0.2f, 0, 0, -0.5f }, { 0, 0.2f, 0, -0.6f }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 },   // -> x 96..224, y 336..432
      { 1.0f, 0.5f, 0.0f, 1.0f },
    };
    CHECK_HR(dev->SetTexture(0, nullptr));
    CHECK_HR(dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
    CHECK_HR(dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE));
    CHECK_HR(dev->SetFVF(D3DFVF_XYZ));
    CHECK_HR(dev->SetVertexShader(vs));
    CHECK_HR(dev->SetVertexShaderConstantF(0, &c[0][0], 5));
    CHECK_HR(dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vq, sizeof(VtxPos)));
    CHECK_HR(dev->SetVertexShader(nullptr));
  }

  // (c) alpha-blended white quad, 50% over background, triangle-free area and the textured quad
  const VtxRHW aq[4] = {
    { 300,  80, 0.1f, 1, 0x80FFFFFF }, { 440,  80, 0.1f, 1, 0x80FFFFFF },
    { 300, 200, 0.1f, 1, 0x80FFFFFF }, { 440, 200, 0.1f, 1, 0x80FFFFFF },
  };
  CHECK_HR(dev->SetTexture(0, nullptr));
  CHECK_HR(dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
  CHECK_HR(dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE));
  CHECK_HR(dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE));
  CHECK_HR(dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA));
  CHECK_HR(dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA));
  CHECK_HR(dev->SetFVF(FVF_RHW));
  CHECK_HR(dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, aq, sizeof(VtxRHW)));
  CHECK_HR(dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE));
  CHECK_HR(dev->EndScene());

  // --- read back (before Present: DISCARD invalidates the backbuffer) ---------------------
  IDirect3DSurface9 *bb = nullptr, *sys = nullptr;
  REQUIRE_HR(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb));
  REQUIRE_HR(dev->CreateOffscreenPlainSurface(W, H, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, nullptr));
  REQUIRE_HR(dev->GetRenderTargetData(bb, sys));
  std::vector<DWORD> px(W * H);
  REQUIRE_HR(sys->LockRect(&lr, nullptr, D3DLOCK_READONLY));
  for (int y = 0; y < H; y++) memcpy(&px[y * W], (BYTE*)lr.pBits + y * lr.Pitch, W * 4);
  CHECK_HR(sys->UnlockRect());
  writeBmp("out/d3d9_smoke.bmp", px);

  // GDI interop does not exist off Windows: DXVK returns S_OK with a null HDC.
  HDC dc = nullptr;
  HRESULT hrDc = bb->GetDC(&dc);
  printf("info  backbuffer GetDC -> 0x%08x, HDC=%p (no GDI off Windows: expect a null HDC)\n", (unsigned)hrDc, (void*)dc);
  if (SUCCEEDED(hrDc)) bb->ReleaseDC(dc);

  CHECK_HR(dev->Present(nullptr, nullptr, nullptr, nullptr));
  printf("info  TestCooperativeLevel -> 0x%08x\n", (unsigned)dev->TestCooperativeLevel());

  expectPixel(px,  20,  20,  16,  32,  64, 1, "clear colour");
  expectPixel(px, 160, 127,  85,  85,  85, 6, "(a) triangle centroid, gouraud");
  expectPixel(px, 160,  70, 121, 121,  13, 6, "(a) triangle top edge, red+green");
  expectPixel(px,  40, 250,  16,  32,  64, 1, "(a) outside triangle");
  expectPixel(px, 460, 120, 255, 128, 255, 1, "(b) texel white * diffuse");
  expectPixel(px, 520, 120,   0, 128,   0, 1, "(b) texel green * diffuse");
  expectPixel(px, 440, 215,   0,   0, 255, 1, "(b) texel blue * diffuse");
  expectPixel(px, 520, 200, 255, 128, 255, 1, "(b) texel white * diffuse");
  expectPixel(px, 500, 380, 255, 128, 255, 1, "(b) A4R4G4B4 white * diffuse");
  expectPixel(px, 540, 380,   0, 128,   0, 1, "(b) A4R4G4B4 green * diffuse");
  expectPixel(px, 500, 420,   0,   0, 255, 1, "(b) A4R4G4B4 blue * diffuse");
  expectPixel(px, 350, 140, 136, 144, 160, 2, "(c) 50% white over clear colour");
  expectPixel(px, 420, 120, 255, 192, 255, 2, "(c) 50% white over textured quad");
  if (vs) {
    expectPixel(px, 160, 384, 255, 128,   0, 1, "(d) vs_1_1 quad, colour from c4");
    expectPixel(px,  90, 384,  16,  32,  64, 1, "(d) left of vs quad");
    expectPixel(px, 230, 384,  16,  32,  64, 1, "(d) right of vs quad");
  }

  // Reset with the same parameters, as the game does on resize / lost device.
  bb->Release(); sys->Release();
  HRESULT hrReset = dev->Reset(&pp);
  printf("%s  Reset -> 0x%08x\n", SUCCEEDED(hrReset) ? "ok  " : "FAIL", (unsigned)hrReset);
  if (FAILED(hrReset)) g_fail++;

  if (windowed) {
    // ponytail: just keeps the last frame on screen; no event-driven redraw.
    for (Uint64 end = SDL_GetTicks() + 3000; SDL_GetTicks() < end; SDL_Delay(16)) {
      SDL_Event e;
      while (SDL_PollEvent(&e)) {}
      dev->Present(nullptr, nullptr, nullptr, nullptr);
    }
  }

  if (vs) vs->Release();
  vb->Release(); tex->Release(); tex16->Release(); dev->Release(); d3d->Release();
  SDL_DestroyWindow(window);
  SDL_Quit();
  printf("%s (%d failed checks)\n", g_fail ? "SMOKE TEST FAILED" : "SMOKE TEST PASSED", g_fail);
  return g_fail ? 1 : 0;
}
