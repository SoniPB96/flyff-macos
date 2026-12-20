// Self-checking test for the d3dx package (compat/src/d3dx9_*.cpp). Exit code 0 = every check passed.
// Built with the game's flags (ff_prefix.h) and run headless by tests/run_d3dx_test.sh (SDL offscreen + lavapipe).
// Covers: math against closed-form values, image loading (BMP, TGA + RLE, PNG, JPG, DDS uncompressed/DXT, colour key,
// mips, format conversion), D3DXSaveSurfaceToFile, the shader assembler on a real device (every client shader
// file + the embedded skinning resource, two of them rendered and read back), ID3DXSprite/ID3DXFont, ID3DXRenderToSurface.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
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

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

// SDL3 is used for the window only; declared here so that SDL's headers never meet `#define long int`.
struct SDL_Window;
extern "C" bool SDL_Init(uint32_t flags);
extern "C" SDL_Window* SDL_CreateWindow(const char* title, int w, int h, uint64_t flags);
extern "C" const char* SDL_GetError(void);
#define SDL_INIT_VIDEO 0x20u
#define SDL_WINDOW_HIDDEN 0x8ull
#define SDL_WINDOW_VULKAN 0x10000000ull

static int g_fail = 0, g_pass = 0;
static std::string g_dir;  // scratch directory for generated files

#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d  ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define CHECK_HR(expr) do { HRESULT hr_ = (expr); CHECK(SUCCEEDED(hr_), "%s -> 0x%08x %s", #expr, (unsigned)hr_, DXGetErrorString9(hr_)); } while (0)

static bool approx(float a, float b, float eps = 1e-4f) { return fabsf(a - b) <= eps * std::max(1.0f, fabsf(b)); }
static bool nearM(const D3DXMATRIX& a, const D3DXMATRIX& b, float eps = 1e-4f) {
    for (int i = 0; i < 16; i++) if (!approx(((const float*)a)[i], ((const float*)b)[i], eps)) return false;
    return true;
}
static bool nearV(const D3DXVECTOR3& a, float x, float y, float z, float eps = 1e-4f) { return approx(a.x, x, eps) && approx(a.y, y, eps) && approx(a.z, z, eps); }

// ================================================================ math
static void testMath() {
    const float pi = D3DX_PI;
    D3DXMATRIX a, b, c, d, I;
    D3DXMatrixIdentity(&I);

    D3DXMatrixTranslation(&a, 1, 2, 3);
    D3DXMatrixScaling(&b, 2, 2, 2);
    D3DXMatrixMultiply(&c, &a, &b);  // translate, then scale
    CHECK(approx(c._41, 2) && approx(c._42, 4) && approx(c._43, 6) && approx(c._11, 2) && approx(c._44, 1), "Translation*Scaling");
    d = a;
    D3DXMatrixMultiply(&d, &d, &b);
    CHECK(nearM(d, c), "MatrixMultiply out==in1 aliasing");
    d = b;
    D3DXMatrixMultiply(&d, &a, &d);
    CHECK(nearM(d, c), "MatrixMultiply out==in2 aliasing");

    D3DXMatrixScaling(&a, 2, 3, 4);
    CHECK(approx(D3DXMatrixDeterminant(&a), 24), "Determinant");
    D3DXMatrixRotationYawPitchRoll(&a, 0.3f, -0.7f, 1.1f);
    a._41 = 5; a._42 = -2; a._43 = 9;
    float det = 0;
    CHECK(D3DXMatrixInverse(&b, &det, &a) == &b, "Inverse returns out");
    D3DXMatrixMultiply(&c, &a, &b);
    CHECK(nearM(c, I), "M * M^-1 == I");
    CHECK(approx(det, 1), "det of rigid transform = 1 (%f)", det);
    d = a;
    D3DXMatrixInverse(&d, NULL, &d);
    CHECK(nearM(d, b), "Inverse aliasing");
    D3DXMatrixScaling(&a, 1, 0, 1);
    d = I;
    det = 5;
    CHECK(D3DXMatrixInverse(&d, &det, &a) == NULL && det == 0 && nearM(d, I), "singular Inverse -> NULL, out untouched, det 0");

    D3DXMatrixTranslation(&a, 1, 2, 3);
    a._12 = 7;
    D3DXMatrixTranspose(&a, &a);
    CHECK(a._14 == 1 && a._24 == 2 && a._34 == 3 && a._21 == 7 && a._41 == 0, "Transpose aliasing");

    D3DXVECTOR3 v(0, 0, 0), r;
    CHECK(D3DXVec3Normalize(&r, &v) == &r && r.x == 0 && r.y == 0 && r.z == 0, "Normalize(0) == 0");
    v = D3DXVECTOR3(3, 0, 4);
    D3DXVec3Normalize(&v, &v);
    CHECK(nearV(v, 0.6f, 0, 0.8f), "Normalize aliasing");
    D3DXVECTOR4 v4(0, 0, 0, 0), r4;
    D3DXVec4Normalize(&r4, &v4);
    CHECK(r4.x == 0 && r4.w == 0, "Vec4Normalize(0) == 0");
    v4 = D3DXVECTOR4(1, 1, 1, 1);
    D3DXVec4Normalize(&r4, &v4);
    CHECK(approx(r4.x, 0.5f) && approx(r4.w, 0.5f), "Vec4Normalize");

    // rotations (left-handed, row vectors)
    D3DXMatrixRotationY(&a, pi / 2);
    v = D3DXVECTOR3(1, 0, 0);
    D3DXVec3TransformCoord(&r, &v, &a);
    CHECK(nearV(r, 0, 0, -1), "RotationY(90) x -> -z (%f %f %f)", r.x, r.y, r.z);
    D3DXMatrixRotationX(&a, pi / 2);
    v = D3DXVECTOR3(0, 1, 0);
    D3DXVec3TransformCoord(&r, &v, &a);
    CHECK(nearV(r, 0, 0, 1), "RotationX(90) y -> z");
    D3DXMatrixRotationZ(&a, pi / 2);
    v = D3DXVECTOR3(1, 0, 0);
    D3DXVec3TransformCoord(&r, &v, &a);
    CHECK(nearV(r, 0, 1, 0), "RotationZ(90) x -> y");
    D3DXMatrixRotationX(&b, 0.8f);
    D3DXVECTOR3 ax(2, 0, 0);
    D3DXMatrixRotationAxis(&a, &ax, 0.8f);
    CHECK(nearM(a, b), "RotationAxis(unnormalised x) == RotationX");

    // yaw-pitch-roll order: roll (Z), then pitch (X), then yaw (Y)
    float yaw = 0.4f, pitch = -0.9f, roll = 1.3f;
    D3DXMATRIX rz, rx, ry;
    D3DXMatrixRotationZ(&rz, roll);
    D3DXMatrixRotationX(&rx, pitch);
    D3DXMatrixRotationY(&ry, yaw);
    D3DXMatrixMultiply(&b, &rz, &rx);
    D3DXMatrixMultiply(&b, &b, &ry);
    D3DXMatrixRotationYawPitchRoll(&a, yaw, pitch, roll);
    CHECK(nearM(a, b), "YawPitchRoll == Rz*Rx*Ry");

    // quaternions <-> matrices
    D3DXQUATERNION q, q2, q3;
    D3DXQuaternionRotationYawPitchRoll(&q, yaw, pitch, roll);
    D3DXMatrixRotationQuaternion(&c, &q);
    CHECK(nearM(c, a), "Matrix(QuatYawPitchRoll) == MatrixYawPitchRoll");
    D3DXQuaternionRotationMatrix(&q2, &c);
    float sgn = q2.w * q.w < 0 ? -1.0f : 1.0f;
    CHECK(approx(q2.x * sgn, q.x) && approx(q2.y * sgn, q.y) && approx(q2.z * sgn, q.z) && approx(q2.w * sgn, q.w), "Quat(Matrix(q)) == q");
    for (float ang : {0.1f, 2.0f, 3.1f}) {  // also the w ~ 0 branches of RotationMatrix
        for (int k = 0; k < 3; k++) {
            D3DXVECTOR3 axis(k == 0, k == 1, k == 2);
            D3DXQuaternionRotationAxis(&q, &axis, ang);
            D3DXMatrixRotationQuaternion(&c, &q);
            D3DXQuaternionRotationMatrix(&q2, &c);
            D3DXMatrixRotationQuaternion(&d, &q2);
            CHECK(nearM(c, d), "quat->matrix->quat->matrix round trip (axis %d angle %f)", k, ang);
        }
    }
    D3DXVECTOR3 yAxis(0, 3, 0);
    D3DXQuaternionRotationAxis(&q, &yAxis, 0.6f);
    D3DXMatrixRotationQuaternion(&c, &q);
    D3DXMatrixRotationY(&d, 0.6f);
    CHECK(nearM(c, d), "QuaternionRotationAxis(unnormalised y) == RotationY");
    D3DXQuaternionRotationYawPitchRoll(&q, 0.3f, 0, 0);
    D3DXQuaternionRotationYawPitchRoll(&q2, 0, 0.5f, 0);
    D3DXQuaternionMultiply(&q3, &q, &q2);
    D3DXMatrixRotationQuaternion(&a, &q);
    D3DXMatrixRotationQuaternion(&b, &q2);
    D3DXMatrixMultiply(&c, &a, &b);
    D3DXMatrixRotationQuaternion(&d, &q3);
    CHECK(nearM(c, d), "Matrix(q1*q2) == Matrix(q1)*Matrix(q2)");
    D3DXQUATERNION qi(0, 0, 0, 1), q90, q45;
    D3DXQuaternionRotationAxis(&q90, &yAxis, pi / 2);
    D3DXQuaternionRotationAxis(&q45, &yAxis, pi / 4);
    D3DXQuaternionSlerp(&q, &qi, &q90, 0.5f);
    CHECK(approx(q.y, q45.y) && approx(q.w, q45.w), "Slerp halfway");
    q2 = -q90;  // same rotation, opposite hemisphere: slerp must take the short arc
    D3DXQuaternionSlerp(&q, &qi, &q2, 0.5f);
    CHECK(approx(q.y, q45.y) && approx(q.w, q45.w), "Slerp shortest arc");
    D3DXQuaternionSlerp(&q, &q90, &q90, 0.3f);
    CHECK(approx(q.y, q90.y) && approx(q.w, q90.w), "Slerp(q, q) == q");

    // projection, look-at, transform with w divide, project
    D3DXMatrixPerspectiveFovLH(&a, pi / 2, 1.0f, 1.0f, 100.0f);
    CHECK(approx(a._11, 1) && approx(a._22, 1) && approx(a._33, 100.0f / 99) && a._34 == 1 && approx(a._43, -100.0f / 99) && a._44 == 0,
          "PerspectiveFovLH");
    v = D3DXVECTOR3(1, 1, 2);
    D3DXVec3TransformCoord(&r, &v, &a);
    CHECK(nearV(r, 0.5f, 0.5f, (2 * 100.0f / 99 - 100.0f / 99) / 2), "TransformCoord w divide");
    v = D3DXVECTOR3(0, 0, 1);
    D3DXVec3TransformCoord(&r, &v, &a);
    CHECK(approx(r.z, 0, 1e-5f), "near plane -> z 0");
    v = D3DXVECTOR3(0, 0, 100);
    D3DXVec3TransformCoord(&r, &v, &a);
    CHECK(approx(r.z, 1), "far plane -> z 1");
    D3DXMatrixPerspectiveFovLH(&a, pi / 3, 2.0f, 1.0f, 10.0f);
    CHECK(approx(a._22, 1.0f / tanf(pi / 6)) && approx(a._11, a._22 / 2), "PerspectiveFovLH aspect");
    D3DXMatrixOrthoLH(&a, 640, 480, 1, 11);
    CHECK(approx(a._11, 2.0f / 640) && approx(a._22, 2.0f / 480) && approx(a._33, 0.1f) && approx(a._43, -0.1f) && a._44 == 1, "OrthoLH");

    D3DXVECTOR3 eye(0, 0, -5), at(0, 0, 0), up(0, 1, 0);
    D3DXMatrixLookAtLH(&a, &eye, &at, &up);
    v = D3DXVECTOR3(1, 2, 0);
    D3DXVec3TransformCoord(&r, &v, &a);
    CHECK(nearV(r, 1, 2, 5), "LookAtLH front");
    eye = D3DXVECTOR3(5, 0, 0);
    D3DXMatrixLookAtLH(&a, &eye, &at, &up);
    v = D3DXVECTOR3(0, 0, 1);
    D3DXVec3TransformCoord(&r, &v, &a);
    CHECK(nearV(r, 1, 0, 5), "LookAtLH from +x: world +z is view +x (%f %f %f)", r.x, r.y, r.z);
    v = D3DXVECTOR3(5, 3, 0);
    D3DXVec3TransformCoord(&r, &v, &a);
    CHECK(nearV(r, 0, 3, 0), "LookAtLH eye maps to origin");

    D3DVIEWPORT9 vp = {0, 0, 640, 480, 0, 1};
    D3DXMatrixPerspectiveFovLH(&a, pi / 2, 1.0f, 1.0f, 100.0f);
    D3DXMatrixTranslation(&b, 0, 0, 5);  // view: push the scene 5 forward
    D3DXMatrixTranslation(&c, 5, 0, 0);  // world
    v = D3DXVECTOR3(0, 0, 5);
    D3DXVec3Project(&r, &v, &vp, &a, &b, &c);  // (5,0,10) -> ndc x 0.5
    CHECK(nearV(r, 480, 240, (10 * 100.0f / 99 - 100.0f / 99) / 10), "Vec3Project (%f %f %f)", r.x, r.y, r.z);
    D3DXVec3Project(&r, &v, &vp, NULL, NULL, NULL);
    CHECK(nearV(r, 320, 240, 5), "Vec3Project NULL matrices = identity");

    D3DXMatrixTranslation(&a, 10, 20, 30);
    v = D3DXVECTOR3(1, 2, 3);
    D3DXVec3TransformNormal(&r, &v, &a);
    CHECK(nearV(r, 1, 2, 3), "TransformNormal ignores translation");
    D3DXVec3Transform(&r4, &v, &a);
    CHECK(approx(r4.x, 11) && approx(r4.y, 22) && approx(r4.z, 33) && approx(r4.w, 1), "Vec3Transform");
    v4 = D3DXVECTOR4(1, 2, 3, 0);
    D3DXVec4Transform(&r4, &v4, &a);
    CHECK(approx(r4.x, 1) && approx(r4.w, 0), "Vec4Transform w=0");
    D3DXVECTOR2 v2(1, 2), r2;
    D3DXMatrixScaling(&b, 2, 2, 2);
    b._44 = 2;  // homogeneous scale cancels
    b._41 = 2;
    D3DXVec2TransformCoord(&r2, &v2, &b);
    CHECK(approx(r2.x, 2) && approx(r2.y, 2), "Vec2TransformCoord (%f %f)", r2.x, r2.y);

    D3DXQuaternionRotationAxis(&q, &yAxis, 0.7f);
    D3DXVECTOR3 t(1, 2, 3);
    D3DXMatrixAffineTransformation(&a, 1.0f, NULL, &q, &t);
    D3DXMatrixRotationQuaternion(&b, &q);
    D3DXMatrixTranslation(&c, 1, 2, 3);
    D3DXMatrixMultiply(&b, &b, &c);
    CHECK(nearM(a, b), "AffineTransformation(1, NULL, q, t) == R*T");
    D3DXVECTOR3 ctr(1, 0, 0);
    D3DXMatrixAffineTransformation(&a, 1.0f, &ctr, &q, NULL);
    v = D3DXVECTOR3(1, 0, 0);
    D3DXVec3TransformCoord(&r, &v, &a);
    CHECK(nearV(r, 1, 0, 0), "AffineTransformation rotation centre is fixed");

    // planes, intersection
    D3DXPLANE pl;
    D3DXVECTOR3 p0(0, 0, 0), p1(0, 1, 0), p2(1, 0, 0);
    D3DXPlaneFromPoints(&pl, &p0, &p1, &p2);
    CHECK(approx(pl.a, 0) && approx(pl.b, 0) && approx(pl.c, -1) && approx(pl.d, 0), "PlaneFromPoints (%f %f %f %f)", pl.a, pl.b, pl.c, pl.d);
    p0 = D3DXVECTOR3(0, 2, 0); p1 = D3DXVECTOR3(1, 2, 0); p2 = D3DXVECTOR3(0, 2, 1);
    D3DXPlaneFromPoints(&pl, &p0, &p1, &p2);
    CHECK(approx(pl.b, -1) && approx(pl.d, 2), "PlaneFromPoints y=2 (%f %f %f %f)", pl.a, pl.b, pl.c, pl.d);
    pl = D3DXPLANE(0, 0, 1, -5);
    p0 = D3DXVECTOR3(0, 0, 0); p1 = D3DXVECTOR3(0, 0, 10);
    CHECK(D3DXPlaneIntersectLine(&r, &pl, &p0, &p1) == &r && nearV(r, 0, 0, 5), "PlaneIntersectLine");
    p1 = D3DXVECTOR3(1, 0, 0);
    CHECK(D3DXPlaneIntersectLine(&r, &pl, &p0, &p1) == NULL, "PlaneIntersectLine parallel -> NULL");

    D3DXVECTOR3 t0(0, 0, 0), t1(1, 0, 0), t2(0, 1, 0), org(0.25f, 0.5f, -2), dir(0, 0, 2);
    float u = -1, w = -1, dist = -1;
    CHECK(D3DXIntersectTri(&t0, &t1, &t2, &org, &dir, &u, &w, &dist) && approx(u, 0.25f) && approx(w, 0.5f) && approx(dist, 1),
          "IntersectTri hit u=%f v=%f dist=%f", u, w, dist);
    org = D3DXVECTOR3(1, 1, -2);
    CHECK(!D3DXIntersectTri(&t0, &t1, &t2, &org, &dir, &u, &w, &dist), "IntersectTri miss");
    org = D3DXVECTOR3(0.25f, 0.25f, 2);
    CHECK(!D3DXIntersectTri(&t0, &t1, &t2, &org, &dir, &u, &w, &dist), "IntersectTri behind the ray");
}

// ================================================================ device helpers
static IDirect3DDevice9* g_dev;
static const int W = 64, H = 64;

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

static bool rgbNear(DWORD c, int r, int g, int b, int tol) {
    return abs((int)(c >> 16 & 255) - r) <= tol && abs((int)(c >> 8 & 255) - g) <= tol && abs((int)(c & 255) - b) <= tol;
}
#define CHECK_PX(px, x, y, r, g, b, tol, what) do { DWORD c_ = (px)[(y) * W + (x)]; \
    CHECK(rgbNear(c_, r, g, b, tol), "%s: pixel (%d,%d) = %06x, want %02x%02x%02x", what, x, y, (unsigned)(c_ & 0xFFFFFF), r, g, b); } while (0)

// ================================================================ file generators
static void put16(std::vector<uint8_t>& v, unsigned x) { v.push_back(x & 255); v.push_back(x >> 8 & 255); }
static void put32(std::vector<uint8_t>& v, unsigned x) { put16(v, x & 0xFFFF); put16(v, x >> 16); }
static void save(const std::string& name, const std::vector<uint8_t>& d) {
    FILE* f = fopen((g_dir + "/" + name).c_str(), "wb");
    fwrite(d.data(), 1, d.size(), f);
    fclose(f);
}
static std::vector<uint8_t> load(const std::string& name) {
    std::vector<uint8_t> d;
    FILE* f = fopen(name.c_str(), "rb");
    if (!f) return d;
    int ch;
    while ((ch = fgetc(f)) != EOF) d.push_back((uint8_t)ch);
    fclose(f);
    return d;
}

// 24 bpp (bottom-up) or 8 bpp with palette; px = 0xRRGGBB (8 bpp: palette index)
static std::vector<uint8_t> makeBmp(int w, int h, int bpp, const std::vector<uint32_t>& px, const std::vector<uint32_t>& pal = {}) {
    int stride = ((w * bpp / 8) + 3) & ~3, palBytes = (int)pal.size() * 4;
    std::vector<uint8_t> v;
    v.push_back('B'); v.push_back('M');
    put32(v, 54 + palBytes + stride * h); put32(v, 0); put32(v, 54 + palBytes);
    put32(v, 40); put32(v, w); put32(v, h); put16(v, 1); put16(v, bpp); put32(v, 0); put32(v, stride * h);
    put32(v, 2835); put32(v, 2835); put32(v, (unsigned)pal.size()); put32(v, 0);
    for (uint32_t c : pal) put32(v, c);
    for (int y = h - 1; y >= 0; y--) {
        size_t start = v.size();
        for (int x = 0; x < w; x++) {
            uint32_t c = px[y * w + x];
            if (bpp == 8) v.push_back((uint8_t)c);
            else { v.push_back(c & 255); v.push_back(c >> 8 & 255); v.push_back(c >> 16 & 255); }
        }
        while ((v.size() - start) % 4) v.push_back(0);
    }
    return v;
}

// type 2 (raw) 32 bpp, or type 10 (RLE) 24 bpp; top-left origin; px = 0xAARRGGBB
static std::vector<uint8_t> makeTga(int w, int h, bool rle, const std::vector<uint32_t>& px) {
    int bpp = rle ? 24 : 32;
    std::vector<uint8_t> v = {0, 0, (uint8_t)(rle ? 10 : 2), 0, 0, 0, 0, 0, 0, 0, 0, 0};
    put16(v, w); put16(v, h);
    v.push_back((uint8_t)bpp);
    v.push_back((uint8_t)(0x20 | (rle ? 0 : 8)));
    auto pix = [&](uint32_t c) { v.push_back(c & 255); v.push_back(c >> 8 & 255); v.push_back(c >> 16 & 255); if (bpp == 32) v.push_back(c >> 24); };
    if (!rle) { for (uint32_t c : px) pix(c); return v; }
    for (int y = 0; y < h; y++) {  // run-length packets never cross a scanline
        int x = 0;
        while (x < w) {
            int n = 1;
            while (x + n < w && n < 128 && px[y * w + x + n] == px[y * w + x]) n++;
            if (n > 1) { v.push_back((uint8_t)(0x80 | (n - 1))); pix(px[y * w + x]); x += n; continue; }
            int m = 1;
            while (x + m < w && m < 128 && px[y * w + x + m] != px[y * w + x + m - 1]) m++;
            v.push_back((uint8_t)(m - 1));
            for (int i = 0; i < m; i++) pix(px[y * w + x + i]);
            x += m;
        }
    }
    return v;
}

static std::vector<uint8_t> makeDds(int w, int h, int mips, D3DFORMAT f, const std::vector<std::vector<uint8_t>>& levels) {
    std::vector<uint8_t> v = {'D', 'D', 'S', ' '};
    bool dxt = f == D3DFMT_DXT1 || f == D3DFMT_DXT5;
    put32(v, 124); put32(v, 0x1 | 0x2 | 0x4 | 0x1000 | (mips > 1 ? 0x20000 : 0)); put32(v, h); put32(v, w);
    put32(v, 0); put32(v, 0); put32(v, mips);
    for (int i = 0; i < 11; i++) put32(v, 0);
    put32(v, 32);
    if (dxt) { put32(v, 0x4); put32(v, f == D3DFMT_DXT1 ? MAKEFOURCC('D', 'X', 'T', '1') : MAKEFOURCC('D', 'X', 'T', '5')); for (int i = 0; i < 5; i++) put32(v, 0); }
    else if (f == D3DFMT_A8R8G8B8) { put32(v, 0x41); put32(v, 0); put32(v, 32); put32(v, 0xFF0000); put32(v, 0xFF00); put32(v, 0xFF); put32(v, 0xFF000000); }
    else { put32(v, 0x40); put32(v, 0); put32(v, 16); put32(v, 0xF800); put32(v, 0x7E0); put32(v, 0x1F); put32(v, 0); }  // R5G6B5
    put32(v, 0x1000 | (mips > 1 ? 0x400008 : 0)); for (int i = 0; i < 4; i++) put32(v, 0);
    for (auto& l : levels) v.insert(v.end(), l.begin(), l.end());
    return v;
}

static std::vector<uint8_t> argbBytes(const std::vector<uint32_t>& px) {
    std::vector<uint8_t> v;
    for (uint32_t c : px) put32(v, c);
    return v;
}

// DXT1 block of a single colour (c0 = c1 = colour, all indices 0)
static std::vector<uint8_t> dxt1Solid(uint16_t c565) { return {(uint8_t)c565, (uint8_t)(c565 >> 8), (uint8_t)c565, (uint8_t)(c565 >> 8), 0, 0, 0, 0}; }

static IDirect3DTexture9* loadTex(const std::vector<uint8_t>& file, UINT w, UINT h, UINT mips, D3DFORMAT fmt, D3DCOLOR key,
                                  D3DXIMAGE_INFO* info, const char* what) {
    IDirect3DTexture9* t = NULL;
    HRESULT hr = D3DXCreateTextureFromFileInMemoryEx(g_dev, file.data(), (UINT)file.size(), w, h, mips, 0, fmt, D3DPOOL_MANAGED,
                                                     D3DX_FILTER_TRIANGLE | D3DX_FILTER_MIRROR, D3DX_FILTER_TRIANGLE | D3DX_FILTER_MIRROR,
                                                     key, info, NULL, &t);
    CHECK(SUCCEEDED(hr) && t, "%s: CreateTextureFromFileInMemoryEx -> 0x%08x", what, (unsigned)hr);
    return SUCCEEDED(hr) ? t : NULL;
}

static std::vector<uint8_t> lockBytes(IDirect3DTexture9* t, UINT level, D3DSURFACE_DESC* desc, int bytesPerRow, int rows) {
    std::vector<uint8_t> out;
    t->GetLevelDesc(level, desc);
    D3DLOCKED_RECT lr;
    if (FAILED(t->LockRect(level, &lr, NULL, D3DLOCK_READONLY))) return out;
    for (int y = 0; y < rows; y++) out.insert(out.end(), (uint8_t*)lr.pBits + y * lr.Pitch, (uint8_t*)lr.pBits + y * lr.Pitch + bytesPerRow);
    t->UnlockRect(level);
    return out;
}
static uint32_t texel32(IDirect3DTexture9* t, UINT level, int x, int y) {
    D3DLOCKED_RECT lr;
    uint32_t c = 0xDEADBEEF;
    if (SUCCEEDED(t->LockRect(level, &lr, NULL, D3DLOCK_READONLY))) { c = ((uint32_t*)((uint8_t*)lr.pBits + y * lr.Pitch))[x]; t->UnlockRect(level); }
    return c;
}

// ================================================================ images
static void testImages() {
    D3DXIMAGE_INFO info;
    D3DSURFACE_DESC desc;

    // BMP 24 bpp, 4x2 -> X8R8G8B8 (the device has no R8G8B8), exact texels
    std::vector<uint32_t> px = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF, 0x102030, 0xFF00FF, 0x808080, 0x000000};
    std::vector<uint8_t> bmp = makeBmp(4, 2, 24, px);
    save("t24.bmp", bmp);
    CHECK_HR(D3DXGetImageInfoFromFileInMemory(bmp.data(), (UINT)bmp.size(), &info));
    CHECK(info.Width == 4 && info.Height == 2 && info.Format == D3DFMT_R8G8B8 && info.ImageFileFormat == D3DXIFF_BMP && info.MipLevels == 1,
          "BMP info %ux%u fmt %d ff %d", info.Width, info.Height, info.Format, info.ImageFileFormat);
    if (IDirect3DTexture9* t = loadTex(bmp, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_UNKNOWN, 0, &info, "bmp24")) {
        t->GetLevelDesc(0, &desc);
        CHECK(desc.Format == D3DFMT_X8R8G8B8 && desc.Width == 4 && desc.Height == 2, "bmp24 -> X8R8G8B8 4x2 (fmt %d)", desc.Format);
        bool ok = true;
        for (int i = 0; i < 8; i++) ok &= (texel32(t, 0, i % 4, i / 4) & 0xFFFFFF) == px[i];
        CHECK(ok, "bmp24 texels");
        t->Release();
    }
    // colour key -> alpha format, keyed texel = transparent black
    if (IDirect3DTexture9* t = loadTex(bmp, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_UNKNOWN, 0xFFFF00FF, NULL, "bmp24 key")) {
        t->GetLevelDesc(0, &desc);
        CHECK(desc.Format == D3DFMT_A8R8G8B8, "colour key picks A8R8G8B8 (fmt %d)", desc.Format);
        CHECK(texel32(t, 0, 1, 1) == 0 && texel32(t, 0, 0, 1) == 0xFF102030 && texel32(t, 0, 0, 0) == 0xFFFF0000, "colour key texels %08x %08x",
              texel32(t, 0, 1, 1), texel32(t, 0, 0, 1));
        t->Release();
    }
    // non-power-of-two: D3DX_DEFAULT rounds up, D3DX_DEFAULT_NONPOW2 keeps
    std::vector<uint32_t> px3(9, 0x404040);
    std::vector<uint8_t> bmp3 = makeBmp(3, 3, 24, px3);
    if (IDirect3DTexture9* t = loadTex(bmp3, D3DX_DEFAULT, D3DX_DEFAULT, D3DX_DEFAULT, D3DFMT_UNKNOWN, 0, &info, "bmp 3x3")) {
        t->GetLevelDesc(0, &desc);
        CHECK(desc.Width == 4 && desc.Height == 4 && t->GetLevelCount() == 3 && info.Width == 3, "3x3 -> 4x4 with 3 levels (%ux%u, %u)",
              desc.Width, desc.Height, (unsigned)t->GetLevelCount());
        CHECK((texel32(t, 0, 3, 3) & 0xFFFFFF) == 0x404040 && (texel32(t, 2, 0, 0) & 0xFFFFFF) == 0x404040, "resized flat colour stays flat");
        t->Release();
    }
    if (IDirect3DTexture9* t = loadTex(bmp3, D3DX_DEFAULT_NONPOW2, D3DX_DEFAULT_NONPOW2, 1, D3DFMT_UNKNOWN, 0, NULL, "bmp nonpow2")) {
        t->GetLevelDesc(0, &desc);
        CHECK(desc.Width == 3 && desc.Height == 3, "D3DX_DEFAULT_NONPOW2 keeps 3x3");
        t->Release();
    }
    // 8 bpp palettised BMP (P8 is not a device format) -> A8R8G8B8
    std::vector<uint8_t> bmp8 = makeBmp(4, 4, 8, std::vector<uint32_t>{0, 1, 2, 3, 3, 2, 1, 0, 0, 0, 0, 0, 1, 1, 1, 1},
                                        std::vector<uint32_t>{0x000000, 0xFF0000, 0x00FF00, 0x0000FF});
    D3DXGetImageInfoFromFileInMemory(bmp8.data(), (UINT)bmp8.size(), &info);
    CHECK(info.Format == D3DFMT_P8, "8 bpp BMP reports P8");
    if (IDirect3DTexture9* t = loadTex(bmp8, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_UNKNOWN, 0, NULL, "bmp8")) {
        t->GetLevelDesc(0, &desc);
        CHECK(desc.Format == D3DFMT_A8R8G8B8 && texel32(t, 0, 1, 0) == 0xFFFF0000 && texel32(t, 0, 3, 0) == 0xFF0000FF, "bmp8 -> A8R8G8B8 texels");
        t->Release();
    }

    // TGA 32 bpp raw with alpha + mip generation (box)
    std::vector<uint32_t> tpx = {0xFF000000, 0x80FFFFFF, 0xFFFF0000, 0xFFFF0000, 0x40FFFFFF, 0x00000000, 0xFFFF0000, 0xFFFF0000,
                                 0xFF0000FF, 0xFF0000FF, 0xFF00FF00, 0xFF00FF00, 0xFF0000FF, 0xFF0000FF, 0xFF00FF00, 0xFF00FF00};
    std::vector<uint8_t> tga = makeTga(4, 4, false, tpx);
    save("t32.tga", tga);
    D3DXGetImageInfoFromFileInMemory(tga.data(), (UINT)tga.size(), &info);
    CHECK(info.Format == D3DFMT_A8R8G8B8 && info.ImageFileFormat == D3DXIFF_TGA, "TGA32 info fmt %d", info.Format);
    if (IDirect3DTexture9* t = loadTex(tga, D3DX_DEFAULT, D3DX_DEFAULT, 0, D3DFMT_UNKNOWN, 0, NULL, "tga32")) {
        bool ok = true;
        for (int i = 0; i < 16; i++) ok &= texel32(t, 0, i % 4, i / 4) == tpx[i];
        CHECK(ok, "tga32 texels incl. alpha");
        CHECK(t->GetLevelCount() == 3, "MipLevels 0 -> full chain (%u)", (unsigned)t->GetLevelCount());
        uint32_t m00 = texel32(t, 1, 0, 0), m10 = texel32(t, 1, 1, 0), m01 = texel32(t, 1, 0, 1), m11 = texel32(t, 1, 1, 1), m2 = texel32(t, 2, 0, 0);
        // (FF000000 + 80FFFFFF + 40FFFFFF + 00000000)/4 = 70 80 80 80 (rounded)
        CHECK(m00 == 0x70808080, "mip1 (0,0) = %08x", m00);
        CHECK(m10 == 0xFFFF0000 && m01 == 0xFF0000FF && m11 == 0xFF00FF00, "mip1 others %08x %08x %08x", m10, m01, m11);
        CHECK(m2 >> 24 == 0xDB, "mip2 alpha %08x", m2);  // (0x70 + 3 * 0xFF) / 4
        t->Release();
    }
    // requested format conversion: A4R4G4B4
    if (IDirect3DTexture9* t = loadTex(tga, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_A4R4G4B4, 0, NULL, "tga -> A4R4G4B4")) {
        std::vector<uint8_t> b = lockBytes(t, 0, &desc, 8, 4);
        uint16_t t1 = b[2] | b[3] << 8, t2 = b[4] | b[5] << 8;
        CHECK(desc.Format == D3DFMT_A4R4G4B4 && t1 == 0x8FFF && t2 == 0xFF00, "A4R4G4B4 texels %04x %04x", t1, t2);
        t->Release();
    }
    // what 2DRender.cpp asks for (A8B8G8R8): used as is when the device has it, else the closest alpha format
    if (IDirect3DTexture9* t = loadTex(tga, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_A8B8G8R8, 0, NULL, "tga -> A8B8G8R8")) {
        t->GetLevelDesc(0, &desc);
        uint32_t c = texel32(t, 0, 2, 0);
        CHECK((desc.Format == D3DFMT_A8B8G8R8 && c == 0xFF0000FF) || (desc.Format == D3DFMT_A8R8G8B8 && c == 0xFFFF0000),
              "A8B8G8R8 request -> fmt %d texel %08x", desc.Format, c);
        printf("info  A8B8G8R8 request gives format %d\n", desc.Format);
        t->Release();
    }
    // TGA RLE 24 bpp
    std::vector<uint32_t> rpx(8 * 2);
    for (int i = 0; i < 16; i++) rpx[i] = 0xFF000000 | (i < 5 ? 0x112233 : i == 5 ? 0xFF0000 : i == 6 ? 0x00FF00 : 0x445566);
    std::vector<uint8_t> rle = makeTga(8, 2, true, rpx);
    D3DXGetImageInfoFromFileInMemory(rle.data(), (UINT)rle.size(), &info);
    CHECK(info.Format == D3DFMT_R8G8B8 && info.Width == 8, "TGA RLE info");
    if (IDirect3DTexture9* t = loadTex(rle, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_UNKNOWN, 0, NULL, "tga rle")) {
        bool ok = true;
        for (int i = 0; i < 16; i++) ok &= (texel32(t, 0, i % 8, i / 8) | 0xFF000000) == rpx[i];
        CHECK(ok, "tga rle texels");
        t->Release();
    }

    // PNG (RGBA) and JPG through stb_image_write
    std::vector<uint8_t> rgba;
    for (uint32_t c : tpx) { rgba.push_back(c >> 16); rgba.push_back(c >> 8); rgba.push_back(c); rgba.push_back(c >> 24); }
    std::vector<uint8_t> png;
    stbi_write_png_to_func([](void* ctx, void* d, int n) { auto* v = (std::vector<uint8_t>*)ctx; v->insert(v->end(), (uint8_t*)d, (uint8_t*)d + n); },
                           &png, 4, 4, 4, rgba.data(), 16);
    D3DXGetImageInfoFromFileInMemory(png.data(), (UINT)png.size(), &info);
    CHECK(info.Format == D3DFMT_A8R8G8B8 && info.ImageFileFormat == D3DXIFF_PNG, "PNG info");
    if (IDirect3DTexture9* t = loadTex(png, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_UNKNOWN, 0, NULL, "png")) {
        bool ok = true;
        for (int i = 0; i < 16; i++) ok &= texel32(t, 0, i % 4, i / 4) == tpx[i];
        CHECK(ok, "png texels");
        t->Release();
    }
    std::vector<uint8_t> jrgb(16 * 16 * 3), jpg;
    for (size_t i = 0; i < jrgb.size(); i += 3) { jrgb[i] = 200; jrgb[i + 1] = 100; jrgb[i + 2] = 50; }
    stbi_write_jpg_to_func([](void* ctx, void* d, int n) { auto* v = (std::vector<uint8_t>*)ctx; v->insert(v->end(), (uint8_t*)d, (uint8_t*)d + n); },
                           &jpg, 16, 16, 3, jrgb.data(), 95);
    D3DXGetImageInfoFromFileInMemory(jpg.data(), (UINT)jpg.size(), &info);
    CHECK(info.ImageFileFormat == D3DXIFF_JPG && info.Width == 16, "JPG info");
    if (IDirect3DTexture9* t = loadTex(jpg, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_UNKNOWN, 0, NULL, "jpg")) {
        uint32_t c = texel32(t, 0, 8, 8);
        CHECK(rgbNear(c, 200, 100, 50, 4), "jpg texel %08x", c);
        t->Release();
    }

    // DDS A8R8G8B8 with a full mip chain: uploaded level by level, untouched
    std::vector<uint32_t> l0(16, 0x80112233), l1(4, 0x40445566), l2(1, 0x20778899);
    std::vector<uint8_t> dds = makeDds(4, 4, 3, D3DFMT_A8R8G8B8, {argbBytes(l0), argbBytes(l1), argbBytes(l2)});
    D3DXGetImageInfoFromFileInMemory(dds.data(), (UINT)dds.size(), &info);
    CHECK(info.Format == D3DFMT_A8R8G8B8 && info.MipLevels == 3 && info.ImageFileFormat == D3DXIFF_DDS, "DDS info mips %u", info.MipLevels);
    if (IDirect3DTexture9* t = loadTex(dds, D3DX_DEFAULT, D3DX_DEFAULT, D3DX_DEFAULT, D3DFMT_UNKNOWN, 0, NULL, "dds argb")) {
        CHECK(t->GetLevelCount() == 3 && texel32(t, 0, 3, 3) == 0x80112233 && texel32(t, 1, 1, 1) == 0x40445566 && texel32(t, 2, 0, 0) == 0x20778899,
              "dds argb levels come from the file");
        t->Release();
    }
    // DDS R5G6B5 (device format) -> uploaded as is
    std::vector<uint8_t> l565;
    for (int i = 0; i < 4; i++) put16(l565, 0xF800 | i);
    dds = makeDds(2, 2, 1, D3DFMT_R5G6B5, {l565});
    if (IDirect3DTexture9* t = loadTex(dds, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_UNKNOWN, 0, NULL, "dds 565")) {
        std::vector<uint8_t> b = lockBytes(t, 0, &desc, 4, 2);
        CHECK(desc.Format == D3DFMT_R5G6B5 && b.size() == 8 && b[0] == 0x00 && b[1] == 0xF8 && b[6] == 0x03, "dds 565 raw");
        t->Release();
    }
    // DXT1 8x8 (2x2 blocks: red, blue / green, white), no mips in the file; MipLevels default -> 4 levels, level 0 raw,
    // the rest generated (decode + box + encode)
    std::vector<uint8_t> blocks;
    for (uint16_t c : {0xF800, 0x001F, 0x07E0, 0xFFFF}) { auto b = dxt1Solid(c); blocks.insert(blocks.end(), b.begin(), b.end()); }
    dds = makeDds(8, 8, 1, D3DFMT_DXT1, {blocks});
    D3DXGetImageInfoFromFileInMemory(dds.data(), (UINT)dds.size(), &info);
    CHECK(info.Format == D3DFMT_DXT1 && info.Width == 8, "DXT1 info");
    if (IDirect3DTexture9* t = loadTex(dds, D3DX_DEFAULT, D3DX_DEFAULT, D3DX_DEFAULT, D3DFMT_UNKNOWN, 0, NULL, "dxt1")) {
        std::vector<uint8_t> raw = lockBytes(t, 0, &desc, 16, 2);
        CHECK(desc.Format == D3DFMT_DXT1 && t->GetLevelCount() == 4 && raw == blocks, "dxt1 level 0 uploaded untouched (fmt %d, %u levels)",
              desc.Format, (unsigned)t->GetLevelCount());
        t->Release();
    }
    // generated DXT1 mips stay DXT1: 8x8 red over blue -> level 1 is one block, top half red, bottom half blue
    std::vector<uint8_t> rb;
    for (uint16_t c : {0xF800, 0xF800, 0x001F, 0x001F}) { auto b = dxt1Solid(c); rb.insert(rb.end(), b.begin(), b.end()); }
    std::vector<uint8_t> ddsRB = makeDds(8, 8, 1, D3DFMT_DXT1, {rb});
    if (IDirect3DTexture9* t = loadTex(ddsRB, D3DX_DEFAULT, D3DX_DEFAULT, 2, D3DFMT_UNKNOWN, 0, NULL, "dxt1 mips")) {
        std::vector<uint8_t> m1 = lockBytes(t, 1, &desc, 8, 1);
        uint16_t c0 = m1[0] | m1[1] << 8, c1 = m1[2] | m1[3] << 8;
        uint32_t idx = m1[4] | m1[5] << 8 | m1[6] << 16 | (uint32_t)m1[7] << 24;
        auto at = [&](int x, int y) { int k = idx >> (2 * (y * 4 + x)) & 3; return k == 0 ? (int)c0 : k == 1 ? (int)c1 : -1; };
        CHECK(desc.Format == D3DFMT_DXT1 && c0 > c1 && at(0, 0) == 0xF800 && at(3, 1) == 0xF800 && at(0, 2) == 0x001F && at(3, 3) == 0x001F,
              "generated DXT1 mip: endpoints %04x %04x indices %08x", c0, c1, idx);
        t->Release();
    }
    // DXT1 + colour key: decoded to A8R8G8B8, key applied on the decoded colours
    if (IDirect3DTexture9* t = loadTex(dds, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_UNKNOWN, 0xFF0000FF, NULL, "dxt1 key")) {
        t->GetLevelDesc(0, &desc);
        CHECK(desc.Format == D3DFMT_A8R8G8B8 && texel32(t, 0, 0, 0) == 0xFFFF0000 && texel32(t, 0, 5, 1) == 0 && texel32(t, 0, 1, 6) == 0xFF00FF00 &&
              texel32(t, 0, 7, 7) == 0xFFFFFFFF, "dxt1 decode + key: %08x %08x %08x %08x", texel32(t, 0, 0, 0), texel32(t, 0, 5, 1),
              texel32(t, 0, 1, 6), texel32(t, 0, 7, 7));
        t->Release();
    }
    // DXT5 4x4 with mips in the file -> level 0 bytes untouched; also decode check via A8R8G8B8 request
    std::vector<uint8_t> d5 = {0xFF, 0x00, 0x49, 0x92, 0x24, 0x49, 0x92, 0x24, 0x00, 0xF8, 0x00, 0xF8, 0, 0, 0, 0};  // alpha idx 1 (=0) ... red
    std::vector<uint8_t> d5b = d5;
    dds = makeDds(4, 4, 1, D3DFMT_DXT5, {d5});
    if (IDirect3DTexture9* t = loadTex(dds, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_UNKNOWN, 0, NULL, "dxt5")) {
        std::vector<uint8_t> raw = lockBytes(t, 0, &desc, 16, 1);
        CHECK(desc.Format == D3DFMT_DXT5 && raw == d5b, "dxt5 uploaded untouched");
        t->Release();
    }
    if (IDirect3DTexture9* t = loadTex(dds, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_A8R8G8B8, 0, NULL, "dxt5 -> argb")) {
        uint32_t c = texel32(t, 0, 0, 0);
        CHECK(c == 0x00FF0000, "dxt5 decode %08x", c);  // every 3-bit alpha index is 1 -> a1 = 0
        t->Release();
    }

    // file API with Windows separators
    IDirect3DTexture9* t = NULL;
    std::string winPath = g_dir + "\\t32.tga";
    CHECK_HR(D3DXCreateTextureFromFileA(g_dev, winPath.c_str(), &t));
    if (t) { CHECK(texel32(t, 0, 2, 0) == 0xFFFF0000, "CreateTextureFromFile texel"); t->Release(); }
    CHECK_HR(D3DXGetImageInfoFromFileA((g_dir + "/t24.bmp").c_str(), &info));
    CHECK(D3DXCreateTextureFromFileA(g_dev, "/nonexistent/x.dds", &t) == D3DXERR_INVALIDDATA && !t, "missing file -> D3DXERR_INVALIDDATA");
    std::vector<uint8_t> junk = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20};
    CHECK(FAILED(D3DXCreateTextureFromFileInMemoryEx(g_dev, junk.data(), (UINT)junk.size(), D3DX_DEFAULT, D3DX_DEFAULT, 1, 0, D3DFMT_UNKNOWN,
                                                     D3DPOOL_MANAGED, D3DX_DEFAULT, D3DX_DEFAULT, 0, NULL, NULL, &t)), "garbage -> failure");
    // pool DEFAULT goes through a system-memory copy
    t = NULL;
    CHECK_HR(D3DXCreateTextureFromFileInMemoryEx(g_dev, tga.data(), (UINT)tga.size(), D3DX_DEFAULT, D3DX_DEFAULT, 1, 0, D3DFMT_UNKNOWN,
                                                 D3DPOOL_DEFAULT, D3DX_DEFAULT, D3DX_DEFAULT, 0, NULL, NULL, &t));
    if (t) t->Release();

    // D3DXCreateTexture / CheckTextureRequirements
    UINT w = 5, h = 0, lv = 0;
    D3DFORMAT f = D3DFMT_R8G8B8;
    CHECK_HR(D3DXCheckTextureRequirements(g_dev, &w, &h, &lv, 0, &f, D3DPOOL_MANAGED));
    CHECK(f == D3DFMT_X8R8G8B8 && h == 256 && lv == 9, "CheckTextureRequirements R8G8B8 -> X8R8G8B8 (%d), h %u, levels %u", f, h, lv);
    f = D3DFMT_P8;
    D3DXCheckTextureRequirements(g_dev, NULL, NULL, NULL, 0, &f, D3DPOOL_MANAGED);
    CHECK(f == D3DFMT_A8R8G8B8, "P8 -> A8R8G8B8");
}

// ================================================================ save surface
static void testSave() {
    g_dev->Clear(0, NULL, D3DCLEAR_TARGET, D3DCOLOR_XRGB(200, 100, 50), 1.0f, 0);
    IDirect3DSurface9* bb = NULL;
    g_dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
    const struct { D3DXIMAGE_FILEFORMAT ff; const char* name; int tol; } fmts[] = {
        {D3DXIFF_BMP, "shot.bmp", 0}, {D3DXIFF_JPG, "shot.jpg", 6}, {D3DXIFF_PNG, "shot.png", 0}, {D3DXIFF_TGA, "shot.tga", 0}};
    for (auto& f : fmts) {
        std::string path = g_dir + "/" + f.name;
        CHECK_HR(D3DXSaveSurfaceToFileA(path.c_str(), f.ff, bb, NULL, NULL));
        D3DXIMAGE_INFO info;
        CHECK(SUCCEEDED(D3DXGetImageInfoFromFileA(path.c_str(), &info)) && info.Width == (UINT)W && info.ImageFileFormat == f.ff, "%s readable", f.name);
        IDirect3DTexture9* t = NULL;
        if (SUCCEEDED(D3DXCreateTextureFromFileA(g_dev, path.c_str(), &t))) {
            uint32_t c = texel32(t, 0, 10, 10);
            CHECK(rgbNear(c, 200, 100, 50, f.tol), "%s pixel %08x", f.name, c);
            t->Release();
        }
    }
    RECT r = {8, 4, 24, 12};
    std::string path = g_dir + "/rect.png";
    CHECK_HR(D3DXSaveSurfaceToFileA(path.c_str(), D3DXIFF_PNG, bb, NULL, &r));
    D3DXIMAGE_INFO info;
    D3DXGetImageInfoFromFileA(path.c_str(), &info);
    CHECK(info.Width == 16 && info.Height == 8, "SaveSurfaceToFile rect -> %ux%u", info.Width, info.Height);
    bb->Release();
}

// ================================================================ shaders
// game Resource folder (shader sources); tests/run_d3dx_test.sh passes it as FF_RESOURCE
static const std::string kResourceDir = std::string(getenv("FF_RESOURCE") ? getenv("FF_RESOURCE") : "../../SourceFlyFF/Resource") + "/";
static const char* kResource = kResourceDir.c_str();

static ID3DXBuffer* assembleFile(const char* name) {
    ID3DXBuffer *code = NULL, *err = NULL;
    std::string p = std::string(kResource) + name;
    HRESULT hr = D3DXAssembleShaderFromFileA(p.c_str(), NULL, NULL, 0, &code, &err);
    CHECK(SUCCEEDED(hr), "assemble %s -> 0x%08x %s", name, (unsigned)hr, err ? (const char*)err->GetBufferPointer() : "");
    if (err) err->Release();
    return code;
}

static void testShaders() {
    // exact tokens against the hand-written vs_1_1 of tests/d3d9_smoke.cpp
    static const DWORD smoke[] = {0xFFFE0101, 0x0000001F, 0x80000000, 0x900F0000, 0x00000014, 0xC00F0000, 0x90E40000, 0xA0E40000,
                                  0x00000001, 0xD00F0000, 0xA0E40004, 0x0000FFFF};
    const char* src = "vs.1.1 ; comment\n dcl_position v0\n m4x4 oPos, v0, c0 // another\n mov oD0, c4\n";
    ID3DXBuffer *code = NULL, *err = NULL;
    CHECK_HR(D3DXAssembleShader(src, (UINT)strlen(src), NULL, NULL, 0, &code, NULL));
    CHECK(code && code->GetBufferSize() == sizeof(smoke) && !memcmp(code->GetBufferPointer(), smoke, sizeof(smoke)), "bytecode == smoke test's");
    if (code) code->Release();
    // token details: swizzle replication, negation, relative addressing, write mask, def, ps modifiers, co-issue
    struct { const char* src; std::vector<DWORD> tok; } cases[] = {
        {"vs_1_1\nmul r1, r0.xyz, -c95.x", {0xFFFE0101, 5, 0x800F0001, 0x80A40000, 0xA1000000 | 95, 0xFFFF}},
        {"vs_1_1\nm4x3 r0.xyz, v0, c[a0.x + 3]", {0xFFFE0101, 21, 0x80070000, 0x90E40000, 0xA0E42003, 0xFFFF}},
        {"vs_1_1\ndcl_texcoord3 v4\nmov oT1.xy, v4.yx", {0xFFFE0101, 31, 0x80030005, 0x900F0004, 1, 0xE0030001, 0x90010004, 0xFFFF}},
        {"vs_1_1\ndef c3, 1.0f, -2, 0.5, 0\nmov oFog, c3.w\nmov oPos, c3", {0xFFFE0101, 81, 0xA00F0003, 0x3F800000, 0xC0000000, 0x3F000000, 0, 1,
                                                                   0xC00F0001, 0xA0FF0003, 1, 0xC00F0000, 0xA0E40003, 0xFFFF}},
        {"ps_1_1\ntex t0\nmul_x2_sat r0.rgb, t0_bx2, 1-v0\n+mov r0.a, -t0.a", {0xFFFF0101, 66, 0xB00F0000, 5, 0x81170000, 0xB4E40000, 0x96E40000,
                                                                              0x40000001, 0x80080000, 0xB1FF0000, 0xFFFF}},
    };
    for (auto& c : cases) {
        code = NULL;
        HRESULT hr = D3DXAssembleShader(c.src, (UINT)strlen(c.src), NULL, NULL, 0, &code, &err);
        bool same = SUCCEEDED(hr) && code->GetBufferSize() == c.tok.size() * 4 && !memcmp(code->GetBufferPointer(), c.tok.data(), c.tok.size() * 4);
        CHECK(same, "tokens for \"%s\" (%s)", c.src, err ? (const char*)err->GetBufferPointer() : "mismatch");
        if (!same && code) {
            for (DWORD i = 0; i < code->GetBufferSize() / 4; i++) printf(" %08x", ((DWORD*)code->GetBufferPointer())[i]);
            printf("\n");
        }
        if (code) code->Release();
        if (err) { err->Release(); err = NULL; }
    }
    // errors come back as text with a line number
    const char* bad = "vs_1_1\nmov r0, q7\n";
    CHECK(D3DXAssembleShader(bad, (UINT)strlen(bad), NULL, NULL, 0, &code, &err) == D3DXERR_INVALIDDATA && err &&
          strstr((const char*)err->GetBufferPointer(), "line 2"), "error buffer");
    if (err) { printf("info  error text: %s\n", (const char*)err->GetBufferPointer()); err->Release(); err = NULL; }

    // every shader file of the client must assemble and be accepted by the device
    IDirect3DVertexShader9* vs[5] = {};
    const char* vsFiles[] = {"skining.vsh", "skining2.vsh", "Shadow.vsh", "water.vsh", "blur.vs"};
    for (int i = 0; i < 5; i++)
        if (ID3DXBuffer* b = assembleFile(vsFiles[i])) {
            HRESULT hr = g_dev->CreateVertexShader((DWORD*)b->GetBufferPointer(), &vs[i]);
            CHECK(SUCCEEDED(hr), "CreateVertexShader(%s) -> 0x%08x", vsFiles[i], (unsigned)hr);
            b->Release();
        }
    IDirect3DPixelShader9* blurPS = NULL;
    if (ID3DXBuffer* b = assembleFile("blur.ps")) {
        CHECK_HR(g_dev->CreatePixelShader((DWORD*)b->GetBufferPointer(), &blurPS));
        b->Release();
    }
    const char* fxAsm = "ps_1_1\ndef c0, 0.910f, 0.910f, 0.910f, 1.0\t\ntex t0\n\nmul r0, t0, c0\t// * 0.5\n";  // Blur.fx pass p
    IDirect3DPixelShader9* fxPS = NULL;
    code = NULL;
    CHECK_HR(D3DXAssembleShader(fxAsm, (UINT)strlen(fxAsm), NULL, NULL, 0, &code, NULL));
    if (code) { CHECK_HR(g_dev->CreatePixelShader((DWORD*)code->GetBufferPointer(), &fxPS)); code->Release(); }
    // the skinning shader the client actually uses: RCDATA IDR_DATA1 (151) of WinMain.rc
    IDirect3DVertexShader9* skin = NULL;
    code = NULL;
    CHECK_HR(D3DXAssembleShaderFromResourceA(NULL, MAKEINTRESOURCE(151), NULL, NULL, 0, &code, NULL));
    if (code) { CHECK_HR(g_dev->CreateVertexShader((DWORD*)code->GetBufferPointer(), &skin)); code->Release(); }
    CHECK(D3DXAssembleShaderFromResourceA(NULL, MAKEINTRESOURCE(999), NULL, NULL, 0, &code, NULL) == D3DXERR_INVALIDDATA, "unknown resource");

    // ---- render 1: the skinning resource. Bone index 3 selects c3..c5 (identity); c0..c2 stay zero, so a broken
    // relative address would collapse the quad. Lighting: N.L = 1 -> oD0 = min(c93 + c94, 1).
    if (skin) {
        D3DVERTEXELEMENT9 decl[] = {
            {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
            {0, 12, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BLENDWEIGHT, 0},
            {0, 20, D3DDECLTYPE_SHORT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BLENDINDICES, 0},
            {0, 24, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0},
            {0, 36, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
            D3DDECL_END()};
        struct V { float p[3], w[2]; short i[2]; float n[3], uv[2]; };
        V q[4] = {{{-1, -1, 0.5f}, {1, 0}, {3, 3}, {0, 0, -1}, {0, 1}}, {{-1, 1, 0.5f}, {1, 0}, {3, 3}, {0, 0, -1}, {0, 0}},
                  {{1, -1, 0.5f}, {1, 0}, {3, 3}, {0, 0, -1}, {1, 1}}, {{1, 1, 0.5f}, {1, 0}, {3, 3}, {0, 0, -1}, {1, 0}}};
        IDirect3DVertexDeclaration9* vd = NULL;
        CHECK_HR(g_dev->CreateVertexDeclaration(decl, &vd));
        float zero[4 * 96] = {}, idn[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, vp[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        float lightDir[4] = {0, 0, 1, 0}, diffuse[4] = {0.5f, 0, 0, 1}, ambient[4] = {0, 0.25f, 0, 0}, one[4] = {1, 1, 1, 100};
        g_dev->SetVertexShaderConstantF(0, zero, 96);
        g_dev->SetVertexShaderConstantF(3, idn, 3);
        g_dev->SetVertexShaderConstantF(84, vp, 4);
        g_dev->SetVertexShaderConstantF(92, lightDir, 1);
        g_dev->SetVertexShaderConstantF(93, diffuse, 1);
        g_dev->SetVertexShaderConstantF(94, ambient, 1);
        g_dev->SetVertexShaderConstantF(95, one, 1);
        g_dev->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
        g_dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        g_dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        g_dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
        g_dev->SetTexture(0, NULL);
        g_dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        g_dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        g_dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        g_dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        g_dev->SetVertexDeclaration(vd);
        g_dev->SetVertexShader(skin);
        g_dev->BeginScene();
        CHECK_HR(g_dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(V)));
        g_dev->EndScene();
        std::vector<DWORD> px = readBack();
        CHECK_PX(px, 5, 5, 128, 64, 0, 2, "skinning VS (resource 151)");
        CHECK_PX(px, 60, 40, 128, 64, 0, 2, "skinning VS (resource 151)");
        g_dev->SetVertexShader(NULL);
        vd->Release();
    }

    // ---- render 2: blur.vs + blur.ps (ps_1_3) with the same 2x2 texture on stages 0..2; weights 0.5/0.25/0.25
    if (vs[4] && blurPS) {
        std::vector<uint8_t> tga = makeTga(2, 2, false, {0xFFFF0000, 0xFF00FF00, 0xFF0000FF, 0xFFFFFFFF});
        IDirect3DTexture9* tex = loadTex(tga, D3DX_DEFAULT, D3DX_DEFAULT, 1, D3DFMT_UNKNOWN, 0, NULL, "blur texture");
        D3DVERTEXELEMENT9 decl[] = {{0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
                                    {0, 16, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0}, D3DDECL_END()};
        IDirect3DVertexDeclaration9* vd = NULL;
        g_dev->CreateVertexDeclaration(decl, &vd);
        struct V { float p[4], uv[2]; } q[4] = {{{-1, 1, 0.5f, 1}, {0, 0}}, {{1, 1, 0.5f, 1}, {1, 0}}, {{-1, -1, 0.5f, 1}, {0, 1}}, {{1, -1, 0.5f, 1}, {1, 1}}};
        float vzero[12] = {}, w0[4] = {0.5f, 0.5f, 0.5f, 0.5f}, w1[4] = {0.25f, 0.25f, 0.25f, 0.25f};
        g_dev->SetVertexShaderConstantF(0, vzero, 3);
        g_dev->SetPixelShaderConstantF(0, w0, 1);
        g_dev->SetPixelShaderConstantF(1, w1, 1);
        g_dev->SetPixelShaderConstantF(2, w1, 1);
        for (int s = 0; s < 3; s++) {
            g_dev->SetTexture(s, tex);
            g_dev->SetSamplerState(s, D3DSAMP_MINFILTER, D3DTEXF_POINT);
            g_dev->SetSamplerState(s, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
            g_dev->SetSamplerState(s, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        }
        g_dev->Clear(0, NULL, D3DCLEAR_TARGET, 0, 1.0f, 0);
        g_dev->SetVertexDeclaration(vd);
        g_dev->SetVertexShader(vs[4]);
        g_dev->SetPixelShader(blurPS);
        g_dev->BeginScene();
        CHECK_HR(g_dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(V)));
        g_dev->EndScene();
        std::vector<DWORD> px = readBack();
        CHECK_PX(px, 10, 10, 255, 0, 0, 2, "blur.vs/blur.ps top-left");
        CHECK_PX(px, 50, 10, 0, 255, 0, 2, "blur.vs/blur.ps top-right");
        CHECK_PX(px, 10, 50, 0, 0, 255, 2, "blur.vs/blur.ps bottom-left");
        CHECK_PX(px, 50, 50, 255, 255, 255, 2, "blur.vs/blur.ps bottom-right");
        // Blur.fx asm pass: tex * 0.91
        if (fxPS) {
            g_dev->SetPixelShader(fxPS);
            g_dev->BeginScene();
            g_dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(V));
            g_dev->EndScene();
            px = readBack();
            CHECK_PX(px, 50, 50, 232, 232, 232, 2, "Blur.fx ps_1_1 asm (x0.91)");
        }
        g_dev->SetVertexShader(NULL);
        g_dev->SetPixelShader(NULL);
        for (int s = 0; s < 3; s++) g_dev->SetTexture(s, NULL);
        vd->Release();
        if (tex) tex->Release();
    }
    for (auto* v : vs) if (v) v->Release();
    if (blurPS) blurPS->Release();
    if (fxPS) fxPS->Release();
    if (skin) skin->Release();

    D3DVERTEXELEMENT9 d[MAX_FVF_DECL_SIZE];
    CHECK_HR(D3DXDeclaratorFromFVF(D3DFVF_XYZRHW | D3DFVF_TEX1, d));
    CHECK(d[0].Usage == D3DDECLUSAGE_POSITIONT && d[0].Type == D3DDECLTYPE_FLOAT4 && d[1].Usage == D3DDECLUSAGE_TEXCOORD && d[1].Offset == 16 &&
          d[1].Type == D3DDECLTYPE_FLOAT2 && d[2].Stream == 0xFF, "DeclaratorFromFVF(XYZRHW|TEX1)");
    CHECK_HR(D3DXDeclaratorFromFVF(D3DFVF_XYZB3 | D3DFVF_LASTBETA_UBYTE4 | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2 | D3DFVF_TEXCOORDSIZE3(1), d));
    CHECK(d[1].Usage == D3DDECLUSAGE_BLENDWEIGHT && d[1].Type == D3DDECLTYPE_FLOAT2 && d[2].Usage == D3DDECLUSAGE_BLENDINDICES &&
          d[2].Offset == 20 && d[3].Offset == 24 && d[4].Offset == 36 && d[6].Type == D3DDECLTYPE_FLOAT3 && d[6].Offset == 48, "DeclaratorFromFVF skinned");

    ID3DXEffect* fx = (ID3DXEffect*)1;
    CHECK(FAILED(D3DXCreateEffectFromResourceA(g_dev, NULL, MAKEINTRESOURCE(191), NULL, NULL, 0, NULL, &fx, NULL)) && fx == NULL, "effect stub fails cleanly");
}

// ================================================================ fake GDI for the font test
// Every non-space character is a filled 6x10 box in an 8x14 cell. Built with -DD3DX_TEST_REAL_GDI
// (run_d3dx_test.sh --real-gdi) the gdi package's CoreText rasteriser is linked instead.
#ifndef D3DX_TEST_REAL_GDI
struct FakeObj { int kind; int w, h; uint32_t* bits; FakeObj* bmp; };  // kind 1 = DC, 2 = bitmap, 3 = font
static FakeObj g_font = {3, 0, 0, NULL, NULL};
HDC CreateCompatibleDC(HDC) { return (HDC) new FakeObj{1, 0, 0, NULL, NULL}; }
BOOL DeleteDC(HDC dc) { delete (FakeObj*)dc; return TRUE; }
HFONT CreateFontA(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCSTR) { return (HFONT)&g_font; }
HGDIOBJ SelectObject(HDC dc, HGDIOBJ o) {
    FakeObj *d = (FakeObj*)dc, *obj = (FakeObj*)o;
    if (obj && obj->kind == 2) { FakeObj* old = d->bmp; d->bmp = obj; return (HGDIOBJ)old; }
    return (HGDIOBJ)&g_font;
}
BOOL DeleteObject(HGDIOBJ o) { FakeObj* b = (FakeObj*)o; if (b && b->kind == 2) { delete[] b->bits; delete b; } return TRUE; }
HBITMAP CreateDIBSection(HDC, const BITMAPINFO* bmi, UINT, void** bits, HANDLE, DWORD) {
    int w = bmi->bmiHeader.biWidth, h = abs(bmi->bmiHeader.biHeight);
    FakeObj* b = new FakeObj{2, w, h, new uint32_t[(size_t)w * h](), NULL};
    *bits = b->bits;
    return (HBITMAP)b;
}
COLORREF SetTextColor(HDC, COLORREF c) { return c; }
COLORREF SetBkColor(HDC, COLORREF c) { return c; }
BOOL GetTextExtentPoint32A(HDC, LPCSTR, int n, LPSIZE s) { s->cx = 8 * n; s->cy = 14; return TRUE; }
BOOL GetTextMetricsA(HDC, LPTEXTMETRICA) { return FALSE; }
BOOL ExtTextOutA(HDC dc, int x0, int y0, UINT, const RECT*, LPCSTR s, UINT n, const INT*) {
    FakeObj* b = ((FakeObj*)dc)->bmp;
    if (!b) return FALSE;
    for (UINT i = 0; i < n; i++)
        if (s[i] != ' ')
            for (int y = 2; y < 12; y++)
                for (int x = 1; x < 7; x++) {
                    int px = x0 + (int)i * 8 + x, py = y0 + y;
                    if (px < b->w && py < b->h) b->bits[py * b->w + px] = 0x00FFFFFF;
                }
    return TRUE;
}
#endif

static void testFontSprite() {
    ID3DXFont* font = NULL;
    ID3DXSprite* sprite = NULL;
    CHECK_HR(D3DXCreateFontA(g_dev, -16, 0, FW_MEDIUM, 0, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, DEFAULT_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, "Arial", &font));
    CHECK_HR(D3DXCreateSprite(g_dev, &sprite));
    if (!font || !sprite) return;
    SIZE sz;
    GetTextExtentPoint32A(font->GetDC(), "AB", 2, &sz);
#ifdef D3DX_TEST_REAL_GDI
    CHECK(font->GetDC() != NULL && sz.cx > 8 && sz.cy > 8, "real GDI: GetTextExtentPoint32 on GetDC() = %dx%d", (int)sz.cx, (int)sz.cy);
    g_dev->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
    g_dev->BeginScene();
    CHECK_HR(sprite->Begin(D3DXSPRITE_ALPHABLEND | D3DXSPRITE_SORT_TEXTURE));
    RECT rr = {4, 4, 0, 0};
    CHECK(font->DrawTextA(sprite, "AB", -1, &rr, DT_NOCLIP, 0xFFFF0000) == sz.cy, "real GDI: DrawText height");
    sprite->End();
    g_dev->EndScene();
    std::vector<DWORD> rp = readBack();
    int lit = 0, stray = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            DWORD c = rp[y * W + x];
            bool inside = x >= 4 && x < 4 + sz.cx && y >= 4 && y < 4 + sz.cy;
            if ((c & 0xFFFF) != 0) stray++;  // only red may appear
            if (c & 0xFF0000) { if (inside) lit += (c >> 16 & 255) > 200; else stray++; }
        }
    CHECK(lit >= 20 && stray == 0, "real GDI: %d solid red text pixels inside the extent, %d stray", lit, stray);
    font->Release();
    sprite->Release();
    return;
#endif
    CHECK(font->GetDC() != NULL && sz.cx == 16, "GetDC usable for GetTextExtentPoint32");
    RECT rc = {10, 10, 0, 0};
    CHECK(font->DrawTextA(NULL, "AB\nC", -1, &rc, DT_CALCRECT, 0xFFFFFFFF) == 28 && rc.right == 26 && rc.bottom == 38, "DT_CALCRECT %d %d %d %d",
          (int)rc.left, (int)rc.top, (int)rc.right, (int)rc.bottom);

    // exactly what CD3DFontAPI::DrawText does: scale transform (z 0), ALPHABLEND|SORT_TEXTURE, DT_NOCLIP
    g_dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
    g_dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    g_dev->SetRenderState(D3DRS_ZENABLE, TRUE);
    g_dev->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
    D3DXMATRIX scale;
    D3DXMatrixScaling(&scale, 1.0f, 1.0f, 0.0f);
    g_dev->BeginScene();
    sprite->SetTransform(&scale);
    CHECK_HR(sprite->Begin(D3DXSPRITE_ALPHABLEND | D3DXSPRITE_SORT_TEXTURE));
    rc = {10, 10, 0, 0};
    CHECK(font->DrawTextA(sprite, "AB", -1, &rc, DT_NOCLIP, D3DXCOLOR(1, 0, 0, 1)) == 14, "DrawText returns the height");
    rc = {10, 40, 0, 0};
    font->DrawTextA(sprite, "C", -1, &rc, DT_NOCLIP, 0x8000FF00);  // 50% green over black
    CHECK_HR(sprite->End());
    rc = {40, 40, 0, 0};
    font->DrawTextA(NULL, "D", -1, &rc, DT_NOCLIP, 0xFF0000FF);  // no sprite: the font uses its own
    g_dev->EndScene();
    DWORD v = 0;
    g_dev->GetRenderState(D3DRS_CULLMODE, &v);
    CHECK(v == D3DCULL_CW, "sprite End restores CULLMODE (%u)", (unsigned)v);
    g_dev->GetRenderState(D3DRS_ALPHABLENDENABLE, &v);
    CHECK(v == FALSE, "sprite End restores ALPHABLENDENABLE");
    std::vector<DWORD> px = readBack();
    CHECK_PX(px, 13, 15, 255, 0, 0, 0, "glyph A");
    CHECK_PX(px, 17, 15, 0, 0, 0, 0, "gap between glyphs");
    CHECK_PX(px, 21, 21, 255, 0, 0, 0, "glyph B");
    CHECK_PX(px, 10, 15, 0, 0, 0, 0, "left of glyph A");
    CHECK_PX(px, 13, 11, 0, 0, 0, 0, "above glyph A");
    CHECK_PX(px, 12, 45, 0, 128, 0, 2, "alpha-blended glyph C");
    CHECK_PX(px, 44, 47, 0, 0, 255, 0, "glyph D (internal sprite)");
    font->OnLostDevice();
    sprite->OnLostDevice();
    font->OnResetDevice();
    sprite->OnResetDevice();
    CHECK(font->Release() == 0 && sprite->Release() == 0, "font/sprite release");
}

// ================================================================ render to surface
static void testRenderToSurface() {
    IDirect3DTexture9* tex = NULL;
    CHECK_HR(D3DXCreateTexture(g_dev, 32, 32, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R5G6B5, D3DPOOL_DEFAULT, &tex));
    if (!tex) return;
    D3DSURFACE_DESC desc;
    tex->GetLevelDesc(0, &desc);
    printf("info  D3DXCreateTexture(RENDERTARGET, R5G6B5) -> format %d\n", desc.Format);
    IDirect3DSurface9 *surf = NULL, *bb = NULL, *cur = NULL;
    tex->GetSurfaceLevel(0, &surf);
    g_dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
    for (int depth = 0; depth < 2; depth++) {
        ID3DXRenderToSurface* rts = NULL;
        CHECK_HR(D3DXCreateRenderToSurface(g_dev, 32, 32, desc.Format, depth, depth ? D3DFMT_D16 : D3DFMT_UNKNOWN, &rts));
        if (!rts) continue;
        g_dev->Clear(0, NULL, D3DCLEAR_TARGET, D3DCOLOR_XRGB(0, 0, 255), 1.0f, 0);
        if (depth) g_dev->BeginScene();  // CTextureSurface may be used inside the frame's scene
        CHECK_HR(rts->BeginScene(surf, NULL));
        D3DVIEWPORT9 vp;
        g_dev->GetViewport(&vp);
        CHECK(vp.Width == 32 && vp.Height == 32, "viewport covers the surface");
        CHECK_HR(g_dev->Clear(0, NULL, D3DCLEAR_TARGET | (depth ? D3DCLEAR_ZBUFFER : 0), D3DCOLOR_XRGB(0, 255, 0), 1.0f, 0));
        CHECK_HR(rts->EndScene(D3DX_FILTER_LINEAR));
        if (depth) g_dev->EndScene();
        g_dev->GetRenderTarget(0, &cur);
        g_dev->GetViewport(&vp);
        CHECK(cur == bb && vp.Width == (DWORD)W, "render target and viewport restored");
        if (cur) { cur->Release(); cur = NULL; }
        IDirect3DSurface9* sys = NULL;
        g_dev->CreateOffscreenPlainSurface(32, 32, desc.Format, D3DPOOL_SYSTEMMEM, &sys, NULL);
        CHECK_HR(g_dev->GetRenderTargetData(surf, sys));
        D3DLOCKED_RECT lr;
        if (sys && SUCCEEDED(sys->LockRect(&lr, NULL, D3DLOCK_READONLY))) {
            uint32_t c = desc.Format == D3DFMT_R5G6B5 ? *(uint16_t*)lr.pBits : *(uint32_t*)lr.pBits & 0xFFFFFF;
            CHECK(c == (desc.Format == D3DFMT_R5G6B5 ? 0x07E0u : 0x00FF00u), "render-to-surface content %x", c);
            sys->UnlockRect();
        }
        if (sys) sys->Release();
        std::vector<DWORD> px = readBack();
        CHECK_PX(px, 5, 5, 0, 0, 255, 0, "back buffer untouched");
        rts->OnLostDevice();
        rts->OnResetDevice();
        CHECK(rts->Release() == 0, "rts release");
    }
    surf->Release();
    bb->Release();
    tex->Release();
}

int main(int argc, char** argv) {
    g_dir = argc > 1 ? argv[1] : ".";
    testMath();
    CHECK(!strcmp(DXGetErrorString9(D3DERR_INVALIDCALL), "D3DERR_INVALIDCALL") && !strcmp(DXGetErrorString9(E_OUTOFMEMORY), "E_OUTOFMEMORY"),
          "DXGetErrorString9");
    CHECK(DXTRACE_ERR("x", E_FAIL) == E_FAIL && DXTRACE_ERR_MSGBOX("x", E_FAIL) == E_FAIL, "DXTRACE_* return hr");
    printf("math: %d passed, %d failed\n", g_pass, g_fail);

    if (!SDL_Init(SDL_INIT_VIDEO)) { printf("FATAL SDL_Init: %s\n", SDL_GetError()); return 2; }
    SDL_Window* win = SDL_CreateWindow("d3dx_test", W, H, SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN);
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
    pp.AutoDepthStencilFormat = D3DFMT_D16;
    pp.hDeviceWindow = (HWND)win;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, (HWND)win, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &g_dev);
    if (FAILED(hr)) { printf("FATAL CreateDevice 0x%08x\n", (unsigned)hr); return 2; }

    int before = g_pass + g_fail;
    testImages();
    testSave();
    testShaders();
    testFontSprite();
    testRenderToSurface();
    printf("device: %d checks\n", g_pass + g_fail - before);

    g_dev->Release();
    d3d->Release();
    printf("%s: %d passed, %d failed\n", g_fail ? "FAILED" : "OK", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
