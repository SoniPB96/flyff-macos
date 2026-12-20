// D3DX9 effects over compiled fx_2_0 binaries (fxc /T fx_2_0 /Fo ...), plus D3DXFloat32To16Array.
// HLSL effect source cannot be compiled on macOS: D3DXCreateEffect* return E_FAIL and an error buffer for it.
//
// fx_2_0 layout (own analysis of fxc output; every offset is relative to byte 8 of the file):
//   FEFF0901, structure offset, data (names, typedefs, values)
//   structure  parameter count, technique count, ?, object count, parameters, techniques
//   parameter  typedef, value, flags, annotation count, {typedef, value} per annotation
//   typedef    type, class, name, semantic, elements, then columns, rows (numeric) | member count, member typedefs
//   value      numeric: rows*cols DWORDs per element; texture/shader/string: object id; sampler: count, states
//   technique  name, annotation count, pass count, annotations, passes {name, annotation count, state count, annotations, states}
//   state      operation (index into kStates), index ("[n]"), typedef, value
//   then string count, resource count; strings {object id, size, bytes}; resources {technique | -1, pass | parameter,
//   -1 | element, state, usage, size, bytes}: usage 0 = object data (shader bytecode), 1 = parameter name
//   ("state = <param>"), 2 = expression, 3 = indexed selector (unsupported)
// Shader constants are mapped through each shader's CTAB. Effect shaders may carry a preshader (comment "PRES": token
// 0x4658xxxx, CTAB inputs, CLIT double literals, FXLC code, PRSI output registers) that computes parameter-only
// expressions; it runs on the CPU at BeginPass/CommitChanges and its outputs go to the shader's float constants.
#include <d3dx9.h>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#undef min
#undef max
// Self-contained: plain libc, not the kernel package's fopen/printf redirections (ff_api_kernel.h).
#undef fopen
#undef printf
#undef fprintf
#undef sprintf
#undef snprintf
#undef vsnprintf

// The two non-pure virtuals of the SDK interfaces: defining them here emits the base vtables.
D3DXHANDLE WINAPI ID3DXBaseEffect::GetFunction(UINT) { return NULL; }
D3DXHANDLE WINAPI ID3DXBaseEffect::GetFunctionByName(const char*) { return NULL; }
D3DXHANDLE WINAPI ID3DXEffect::GetFunction(UINT) { return NULL; }
D3DXHANDLE WINAPI ID3DXEffect::GetFunctionByName(const char*) { return NULL; }

namespace {

void warn(const char* fmt, const char* arg = "") {
    fprintf(stderr, "d3dx9_effect: ");
    fprintf(stderr, fmt, arg);
    fprintf(stderr, "\n");
}

uint32_t rd32(const void* p) { uint32_t v; memcpy(&v, p, 4); return v; }
uint16_t rd16(const void* p) { uint16_t v; memcpy(&v, p, 2); return v; }
uint32_t fbits(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }
float bitsf(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }

// ---------------------------------------------------------------- state table (operation -> device call)
// Render states 0..102 follow D3DRENDERSTATETYPE order except that Wrap0..Wrap15 are contiguous (31..46), as
// MojoShader's effect parser (zlib) also documents; checked against the DC binaries for 0..14, 48 (Lighting), 146/147
// and 164..171. Texture stage, transform, material, light and shader-constant states (103..163) are unverified.
enum : uint8_t { K_RS, K_RSF, K_TSS, K_TSSF, K_NPATCH, K_FVF, K_XFORM, K_MAT, K_LIGHT, K_LIGHTON, K_VS, K_PS,
                 K_VSF, K_VSB, K_VSI, K_PSF, K_PSB, K_PSI, K_TEX, K_SAMP, K_SAMPLER };
struct StateDef { uint8_t kind; uint16_t id; uint8_t n; const char* name; };  // K_RSF/K_TSSF: float-valued
const StateDef kStates[] = {
    {K_RS, D3DRS_ZENABLE, 1, "ZEnable"}, {K_RS, D3DRS_FILLMODE, 1, "FillMode"}, {K_RS, D3DRS_SHADEMODE, 1, "ShadeMode"},
    {K_RS, D3DRS_ZWRITEENABLE, 1, "ZWriteEnable"}, {K_RS, D3DRS_ALPHATESTENABLE, 1, "AlphaTestEnable"},
    {K_RS, D3DRS_LASTPIXEL, 1, "LastPixel"}, {K_RS, D3DRS_SRCBLEND, 1, "SrcBlend"}, {K_RS, D3DRS_DESTBLEND, 1, "DestBlend"},
    {K_RS, D3DRS_CULLMODE, 1, "CullMode"}, {K_RS, D3DRS_ZFUNC, 1, "ZFunc"}, {K_RS, D3DRS_ALPHAREF, 1, "AlphaRef"},
    {K_RS, D3DRS_ALPHAFUNC, 1, "AlphaFunc"}, {K_RS, D3DRS_DITHERENABLE, 1, "DitherEnable"},
    {K_RS, D3DRS_ALPHABLENDENABLE, 1, "AlphaBlendEnable"}, {K_RS, D3DRS_FOGENABLE, 1, "FogEnable"},
    {K_RS, D3DRS_SPECULARENABLE, 1, "SpecularEnable"}, {K_RS, D3DRS_FOGCOLOR, 1, "FogColor"},
    {K_RS, D3DRS_FOGTABLEMODE, 1, "FogTableMode"}, {K_RSF, D3DRS_FOGSTART, 1, "FogStart"}, {K_RSF, D3DRS_FOGEND, 1, "FogEnd"},
    {K_RSF, D3DRS_FOGDENSITY, 1, "FogDensity"}, {K_RS, D3DRS_RANGEFOGENABLE, 1, "RangeFogEnable"},
    {K_RS, D3DRS_STENCILENABLE, 1, "StencilEnable"}, {K_RS, D3DRS_STENCILFAIL, 1, "StencilFail"},
    {K_RS, D3DRS_STENCILZFAIL, 1, "StencilZFail"}, {K_RS, D3DRS_STENCILPASS, 1, "StencilPass"},
    {K_RS, D3DRS_STENCILFUNC, 1, "StencilFunc"}, {K_RS, D3DRS_STENCILREF, 1, "StencilRef"},
    {K_RS, D3DRS_STENCILMASK, 1, "StencilMask"}, {K_RS, D3DRS_STENCILWRITEMASK, 1, "StencilWriteMask"},
    {K_RS, D3DRS_TEXTUREFACTOR, 1, "TextureFactor"}, {K_RS, D3DRS_WRAP0, 1, "Wrap0"}, {K_RS, D3DRS_WRAP1, 1, "Wrap1"},
    {K_RS, D3DRS_WRAP2, 1, "Wrap2"}, {K_RS, D3DRS_WRAP3, 1, "Wrap3"}, {K_RS, D3DRS_WRAP4, 1, "Wrap4"},
    {K_RS, D3DRS_WRAP5, 1, "Wrap5"}, {K_RS, D3DRS_WRAP6, 1, "Wrap6"}, {K_RS, D3DRS_WRAP7, 1, "Wrap7"},
    {K_RS, D3DRS_WRAP8, 1, "Wrap8"}, {K_RS, D3DRS_WRAP9, 1, "Wrap9"},
    {K_RS, D3DRS_WRAP10, 1, "Wrap10"}, {K_RS, D3DRS_WRAP11, 1, "Wrap11"}, {K_RS, D3DRS_WRAP12, 1, "Wrap12"},
    {K_RS, D3DRS_WRAP13, 1, "Wrap13"}, {K_RS, D3DRS_WRAP14, 1, "Wrap14"}, {K_RS, D3DRS_WRAP15, 1, "Wrap15"},
    {K_RS, D3DRS_CLIPPING, 1, "Clipping"}, {K_RS, D3DRS_LIGHTING, 1, "Lighting"}, {K_RS, D3DRS_AMBIENT, 1, "Ambient"},
    {K_RS, D3DRS_FOGVERTEXMODE, 1, "FogVertexMode"}, {K_RS, D3DRS_COLORVERTEX, 1, "ColorVertex"},
    {K_RS, D3DRS_LOCALVIEWER, 1, "LocalViewer"}, {K_RS, D3DRS_NORMALIZENORMALS, 1, "NormalizeNormals"},
    {K_RS, D3DRS_DIFFUSEMATERIALSOURCE, 1, "DiffuseMaterialSource"},
    {K_RS, D3DRS_SPECULARMATERIALSOURCE, 1, "SpecularMaterialSource"},
    {K_RS, D3DRS_AMBIENTMATERIALSOURCE, 1, "AmbientMaterialSource"},
    {K_RS, D3DRS_EMISSIVEMATERIALSOURCE, 1, "EmissiveMaterialSource"}, {K_RS, D3DRS_VERTEXBLEND, 1, "VertexBlend"},
    {K_RS, D3DRS_CLIPPLANEENABLE, 1, "ClipPlaneEnable"}, {K_RSF, D3DRS_POINTSIZE, 1, "PointSize"},
    {K_RSF, D3DRS_POINTSIZE_MIN, 1, "PointSize_Min"}, {K_RS, D3DRS_POINTSPRITEENABLE, 1, "PointSpriteEnable"},
    {K_RS, D3DRS_POINTSCALEENABLE, 1, "PointScaleEnable"}, {K_RSF, D3DRS_POINTSCALE_A, 1, "PointScale_A"},
    {K_RSF, D3DRS_POINTSCALE_B, 1, "PointScale_B"}, {K_RSF, D3DRS_POINTSCALE_C, 1, "PointScale_C"},
    {K_RS, D3DRS_MULTISAMPLEANTIALIAS, 1, "MultiSampleAntialias"}, {K_RS, D3DRS_MULTISAMPLEMASK, 1, "MultiSampleMask"},
    {K_RS, D3DRS_PATCHEDGESTYLE, 1, "PatchEdgeStyle"}, {K_RS, D3DRS_DEBUGMONITORTOKEN, 1, "DebugMonitorToken"},
    {K_RSF, D3DRS_POINTSIZE_MAX, 1, "PointSize_Max"}, {K_RS, D3DRS_INDEXEDVERTEXBLENDENABLE, 1, "IndexedVertexBlendEnable"},
    {K_RS, D3DRS_COLORWRITEENABLE, 1, "ColorWriteEnable"}, {K_RSF, D3DRS_TWEENFACTOR, 1, "TweenFactor"},
    {K_RS, D3DRS_BLENDOP, 1, "BlendOp"}, {K_RS, D3DRS_POSITIONDEGREE, 1, "PositionDegree"},
    {K_RS, D3DRS_NORMALDEGREE, 1, "NormalDegree"}, {K_RS, D3DRS_SCISSORTESTENABLE, 1, "ScissorTestEnable"},
    {K_RSF, D3DRS_SLOPESCALEDEPTHBIAS, 1, "SlopeScaleDepthBias"}, {K_RS, D3DRS_ANTIALIASEDLINEENABLE, 1, "AntialiasedLineEnable"},
    {K_RSF, D3DRS_MINTESSELLATIONLEVEL, 1, "MinTessellationLevel"}, {K_RSF, D3DRS_MAXTESSELLATIONLEVEL, 1, "MaxTessellationLevel"},
    {K_RSF, D3DRS_ADAPTIVETESS_X, 1, "AdaptiveTess_X"}, {K_RSF, D3DRS_ADAPTIVETESS_Y, 1, "AdaptiveTess_Y"},
    {K_RSF, D3DRS_ADAPTIVETESS_Z, 1, "AdaptiveTess_Z"}, {K_RSF, D3DRS_ADAPTIVETESS_W, 1, "AdaptiveTess_W"},
    {K_RS, D3DRS_ENABLEADAPTIVETESSELLATION, 1, "EnableAdaptiveTessellation"},
    {K_RS, D3DRS_TWOSIDEDSTENCILMODE, 1, "TwoSidedStencilMode"}, {K_RS, D3DRS_CCW_STENCILFAIL, 1, "CCW_StencilFail"},
    {K_RS, D3DRS_CCW_STENCILZFAIL, 1, "CCW_StencilZFail"}, {K_RS, D3DRS_CCW_STENCILPASS, 1, "CCW_StencilPass"},
    {K_RS, D3DRS_CCW_STENCILFUNC, 1, "CCW_StencilFunc"}, {K_RS, D3DRS_COLORWRITEENABLE1, 1, "ColorWriteEnable1"},
    {K_RS, D3DRS_COLORWRITEENABLE2, 1, "ColorWriteEnable2"}, {K_RS, D3DRS_COLORWRITEENABLE3, 1, "ColorWriteEnable3"},
    {K_RS, D3DRS_BLENDFACTOR, 1, "BlendFactor"}, {K_RS, D3DRS_SRGBWRITEENABLE, 1, "SRGBWriteEnable"},
    {K_RSF, D3DRS_DEPTHBIAS, 1, "DepthBias"},
    {K_RS, D3DRS_SEPARATEALPHABLENDENABLE, 1, "SeparateAlphaBlendEnable"}, {K_RS, D3DRS_SRCBLENDALPHA, 1, "SrcBlendAlpha"},
    {K_RS, D3DRS_DESTBLENDALPHA, 1, "DestBlendAlpha"}, {K_RS, D3DRS_BLENDOPALPHA, 1, "BlendOpAlpha"},
    // 103: texture stage states, [n] = stage
    {K_TSS, D3DTSS_COLOROP, 1, "ColorOp"}, {K_TSS, D3DTSS_COLORARG0, 1, "ColorArg0"}, {K_TSS, D3DTSS_COLORARG1, 1, "ColorArg1"},
    {K_TSS, D3DTSS_COLORARG2, 1, "ColorArg2"}, {K_TSS, D3DTSS_ALPHAOP, 1, "AlphaOp"}, {K_TSS, D3DTSS_ALPHAARG0, 1, "AlphaArg0"},
    {K_TSS, D3DTSS_ALPHAARG1, 1, "AlphaArg1"}, {K_TSS, D3DTSS_ALPHAARG2, 1, "AlphaArg2"}, {K_TSS, D3DTSS_RESULTARG, 1, "ResultArg"},
    {K_TSSF, D3DTSS_BUMPENVMAT00, 1, "BumpEnvMat00"}, {K_TSSF, D3DTSS_BUMPENVMAT01, 1, "BumpEnvMat01"},
    {K_TSSF, D3DTSS_BUMPENVMAT10, 1, "BumpEnvMat10"}, {K_TSSF, D3DTSS_BUMPENVMAT11, 1, "BumpEnvMat11"},
    {K_TSS, D3DTSS_TEXCOORDINDEX, 1, "TexCoordIndex"}, {K_TSSF, D3DTSS_BUMPENVLSCALE, 1, "BumpEnvLScale"},
    {K_TSSF, D3DTSS_BUMPENVLOFFSET, 1, "BumpEnvLOffset"}, {K_TSS, D3DTSS_TEXTURETRANSFORMFLAGS, 1, "TextureTransformFlags"},
    {K_TSS, D3DTSS_CONSTANT, 1, "Constant"},
    // 121
    {K_NPATCH, 0, 1, "NPatchMode"}, {K_FVF, 0, 1, "FVF"},
    {K_XFORM, D3DTS_PROJECTION, 16, "ProjectionTransform"}, {K_XFORM, D3DTS_VIEW, 16, "ViewTransform"},
    {K_XFORM, 256, 16, "WorldTransform"}, {K_XFORM, D3DTS_TEXTURE0, 16, "TextureTransform"},
    // 127: material (id = byte offset in D3DMATERIAL9), 132: light [n] (id = byte offset in D3DLIGHT9)
    {K_MAT, offsetof(D3DMATERIAL9, Diffuse), 4, "MaterialDiffuse"}, {K_MAT, offsetof(D3DMATERIAL9, Ambient), 4, "MaterialAmbient"},
    {K_MAT, offsetof(D3DMATERIAL9, Specular), 4, "MaterialSpecular"}, {K_MAT, offsetof(D3DMATERIAL9, Emissive), 4, "MaterialEmissive"},
    {K_MAT, offsetof(D3DMATERIAL9, Power), 1, "MaterialPower"},
    {K_LIGHT, offsetof(D3DLIGHT9, Type), 1, "LightType"}, {K_LIGHT, offsetof(D3DLIGHT9, Diffuse), 4, "LightDiffuse"},
    {K_LIGHT, offsetof(D3DLIGHT9, Specular), 4, "LightSpecular"}, {K_LIGHT, offsetof(D3DLIGHT9, Ambient), 4, "LightAmbient"},
    {K_LIGHT, offsetof(D3DLIGHT9, Position), 3, "LightPosition"}, {K_LIGHT, offsetof(D3DLIGHT9, Direction), 3, "LightDirection"},
    {K_LIGHT, offsetof(D3DLIGHT9, Range), 1, "LightRange"}, {K_LIGHT, offsetof(D3DLIGHT9, Falloff), 1, "LightFalloff"},
    {K_LIGHT, offsetof(D3DLIGHT9, Attenuation0), 1, "LightAttenuation0"},
    {K_LIGHT, offsetof(D3DLIGHT9, Attenuation1), 1, "LightAttenuation1"},
    {K_LIGHT, offsetof(D3DLIGHT9, Attenuation2), 1, "LightAttenuation2"}, {K_LIGHT, offsetof(D3DLIGHT9, Theta), 1, "LightTheta"},
    {K_LIGHT, offsetof(D3DLIGHT9, Phi), 1, "LightPhi"}, {K_LIGHTON, 0, 1, "LightEnable"},
    // 146
    {K_VS, 0, 1, "VertexShader"}, {K_PS, 0, 1, "PixelShader"},
    {K_VSF, 0, 0, "VertexShaderConstantF"}, {K_VSB, 0, 0, "VertexShaderConstantB"}, {K_VSI, 0, 0, "VertexShaderConstantI"},
    {K_VSF, 0, 0, "VertexShaderConstant"}, {K_VSF, 0, 0, "VertexShaderConstant1"}, {K_VSF, 0, 0, "VertexShaderConstant2"},
    {K_VSF, 0, 0, "VertexShaderConstant3"}, {K_VSF, 0, 0, "VertexShaderConstant4"},
    {K_PSF, 0, 0, "PixelShaderConstantF"}, {K_PSB, 0, 0, "PixelShaderConstantB"}, {K_PSI, 0, 0, "PixelShaderConstantI"},
    {K_PSF, 0, 0, "PixelShaderConstant"}, {K_PSF, 0, 0, "PixelShaderConstant1"}, {K_PSF, 0, 0, "PixelShaderConstant2"},
    {K_PSF, 0, 0, "PixelShaderConstant3"}, {K_PSF, 0, 0, "PixelShaderConstant4"},
    // 164: in a sampler_state, or "Texture[n]" / "AddressU[n]" ... in a pass
    {K_TEX, 0, 1, "Texture"}, {K_SAMP, D3DSAMP_ADDRESSU, 1, "AddressU"}, {K_SAMP, D3DSAMP_ADDRESSV, 1, "AddressV"},
    {K_SAMP, D3DSAMP_ADDRESSW, 1, "AddressW"}, {K_SAMP, D3DSAMP_BORDERCOLOR, 1, "BorderColor"},
    {K_SAMP, D3DSAMP_MAGFILTER, 1, "MagFilter"}, {K_SAMP, D3DSAMP_MINFILTER, 1, "MinFilter"},
    {K_SAMP, D3DSAMP_MIPFILTER, 1, "MipFilter"}, {K_SAMP, D3DSAMP_MIPMAPLODBIAS, 1, "MipMapLodBias"},
    {K_SAMP, D3DSAMP_MAXMIPLEVEL, 1, "MaxMipLevel"}, {K_SAMP, D3DSAMP_MAXANISOTROPY, 1, "MaxAnisotropy"},
    {K_SAMP, D3DSAMP_SRGBTEXTURE, 1, "SRGBTexture"}, {K_SAMP, D3DSAMP_ELEMENTINDEX, 1, "ElementIndex"},
    {K_SAMP, D3DSAMP_DMAPOFFSET, 1, "DMapOffset"}, {K_SAMPLER, 0, 1, "Sampler"},
};
const uint32_t kNumStates = sizeof(kStates) / sizeof(kStates[0]);

// ---------------------------------------------------------------- effect model
struct State;
struct Param {
    std::string name, semantic;
    D3DXPARAMETER_CLASS cls = D3DXPC_SCALAR;
    D3DXPARAMETER_TYPE type = D3DXPT_VOID;
    UINT rows = 0, cols = 0, elements = 0;
    DWORD flags = 0;
    std::vector<Param> members;  // array elements (elements > 0) or struct members
    std::vector<Param> annots;
    Param* top = nullptr;        // top-level parameter this one belongs to
    size_t off = 0, bytes = 0;   // numeric value: Effect::blob_[off, off + bytes), 4 bytes per component
    uint32_t obj = 0;            // object id (texture, shader, string)
    IDirect3DBaseTexture9* tex = nullptr;
    std::string str;
    std::vector<State> samp;     // sampler_state { ... }
    bool numeric() const { return cls < D3DXPC_OBJECT && type >= D3DXPT_BOOL && type <= D3DXPT_FLOAT; }
    bool isTexture() const { return type >= D3DXPT_TEXTURE && type <= D3DXPT_TEXTURECUBE; }
};

struct Const {  // one CTAB entry
    std::string name;
    Param* p = nullptr;
    UINT set = 0, reg = 0, count = 0, cls = 0, rows = 0, cols = 0, elems = 0;
};

struct Preshader {
    struct Op { uint32_t table, off; };
    struct Ins { uint32_t op, n; bool scalar; std::vector<Op> in; Op out; };
    std::vector<Const> inputs;               // CTAB: parameters -> input registers (table 2)
    std::vector<double> lits;                // CLIT (table 1)
    std::vector<Ins> ins;                    // FXLC
    std::vector<std::pair<UINT, UINT>> outs; // PRSI: output register ranges {first, count} (table 4)
    size_t need[8] = {};                     // components used per table
    bool ok = false;
};

struct State {
    uint32_t op = 0, index = 0;
    Param value;                     // literal from the file
    Param* ref = nullptr;            // state = <param>
    std::string refName;
    std::unique_ptr<Preshader> expr; // state = expression
};

struct Pass { std::string name; std::vector<Param> annots; std::vector<State> states; };
struct Tech { std::string name; std::vector<Param> annots; std::vector<Pass> passes; };

struct Shader {
    std::vector<DWORD> code;
    bool pixel = false;
    IDirect3DVertexShader9* vs = nullptr;
    IDirect3DPixelShader9* ps = nullptr;
    std::vector<Const> consts;
    Preshader pre;
};

struct Block {  // parameter block
    std::vector<Param*> touched;
    struct Snap { Param* p; std::vector<uint8_t> bytes; IDirect3DBaseTexture9* tex; std::string str; };
    std::vector<Snap> snaps;
};

enum { H_PARAM = 1, H_TECH, H_PASS, H_BLOCK };

// D3DXSHADER_CONSTANTTABLE (t = first byte after the "CTAB" fourcc, n bytes).
void parseCtab(const uint8_t* t, size_t n, std::vector<Const>& out) {
    if (n < 28) return;
    uint32_t count = rd32(t + 12), info = rd32(t + 16);
    for (uint32_t i = 0; i < count; i++) {
        size_t ci = info + 20 * (size_t)i;
        if (ci + 20 > n) return;
        uint32_t name = rd32(t + ci), type = rd32(t + ci + 12);
        if (name >= n || (size_t)type + 16 > n) return;
        Const c;
        c.name.assign((const char*)t + name, strnlen((const char*)t + name, n - name));
        c.set = rd16(t + ci + 4); c.reg = rd16(t + ci + 6); c.count = rd16(t + ci + 8);
        c.cls = rd16(t + type); c.rows = rd16(t + type + 4); c.cols = rd16(t + type + 6); c.elems = rd16(t + type + 8);
        out.push_back(c);
    }
}

// Preshader token stream: t[0] = version 0x4658xxxx, comments, 0x0000FFFF.
bool parsePre(const uint32_t* t, size_t n, Preshader& pr) {
    if (!n || (t[0] >> 16) != 0x4658) return false;
    for (size_t i = 1; i < n;) {
        uint32_t tok = t[i];
        if (tok == 0x0000FFFF) break;
        size_t len = (tok >> 16) & 0x7FFF;
        if ((tok & 0xFFFF) != 0xFFFE || !len || i + 1 + len > n) return false;
        uint32_t cc = t[i + 1];
        const uint32_t* b = t + i + 2;
        size_t bn = len - 1;
        if (cc == MAKEFOURCC('C', 'T', 'A', 'B')) {
            parseCtab((const uint8_t*)b, bn * 4, pr.inputs);
        } else if (cc == MAKEFOURCC('C', 'L', 'I', 'T')) {
            if (!bn || 1 + 2 * (size_t)b[0] > bn) return false;
            pr.lits.resize(b[0]);
            memcpy(pr.lits.data(), b + 1, (size_t)b[0] * 8);
        } else if (cc == MAKEFOURCC('F', 'X', 'L', 'C')) {
            if (!bn) return false;
            size_t k = 1;
            for (uint32_t j = 0; j < b[0]; j++) {
                if (k + 2 > bn) return false;
                Preshader::Ins in;
                in.op = (b[k] >> 16) & 0x7FFF;
                in.n = std::min<uint32_t>(b[k] & 0xFFFF, 16);
                in.scalar = b[k] >> 31;
                uint32_t nin = b[k + 1];
                k += 2;
                if (nin > 3) return false;
                for (uint32_t a = 0; a <= nin; a++) {
                    if (k + 3 > bn) return false;
                    if (b[k]) { warn("preshader with relative addressing is not supported"); return false; }
                    Preshader::Op o = {b[k + 1] & 7, b[k + 2]};
                    k += 3;
                    size_t used = o.off + (a < nin && a == 0 && in.scalar ? 1 : (a == nin && in.op == 0x5000 ? 1 : in.n));
                    pr.need[o.table] = std::max(pr.need[o.table], used);
                    if (a < nin) in.in.push_back(o); else in.out = o;
                }
                pr.ins.push_back(in);
            }
        } else if (cc == MAKEFOURCC('P', 'R', 'S', 'I')) {
            if (bn < 7 || 7 + 2 * (size_t)b[6] > bn) return false;
            for (uint32_t j = 0; j < b[6]; j++) {
                pr.outs.push_back({b[7 + 2 * j], b[8 + 2 * j]});
                pr.need[4] = std::max(pr.need[4], (size_t)(b[7 + 2 * j] + b[8 + 2 * j]) * 4);
            }
        }
        i += 1 + len;
    }
    for (const Const& c : pr.inputs) pr.need[2] = std::max(pr.need[2], (size_t)(c.reg + c.count) * 4);
    pr.ok = !pr.ins.empty();
    return pr.ok;
}

// FXLC opcodes (bits 16..30 of an instruction token; bit 31 = first input is a scalar, bits 0..15 = components).
void execPre(const Preshader& pr, std::vector<double> (&tab)[8]) {
    for (const Preshader::Ins& I : pr.ins) {
        auto in = [&](size_t a, uint32_t k) {
            if (a >= I.in.size()) return 0.0;
            const Preshader::Op& o = I.in[a];
            const std::vector<double>& v = tab[o.table];
            size_t i = o.off + (a == 0 && I.scalar ? 0 : k);
            return i < v.size() ? v[i] : 0.0;
        };
        double r[16] = {};
        uint32_t n = I.n;
        if (I.op == 0x5000) {  // dot
            for (uint32_t k = 0; k < n; k++) r[0] += in(0, k) * in(1, k);
            n = 1;
        } else {
            for (uint32_t k = 0; k < n; k++) {
                double x = in(0, k), y = in(1, k), z = in(2, k);
                switch (I.op) {
                case 0x1000: r[k] = x; break;                          // mov
                case 0x1010: r[k] = -x; break;                         // neg
                case 0x1030: r[k] = 1.0 / x; break;                    // rcp
                case 0x1040: r[k] = x - floor(x); break;               // frc
                case 0x1050: r[k] = exp2(x); break;                    // exp
                case 0x1060: r[k] = log2(fabs(x)); break;              // log
                case 0x1070: r[k] = 1.0 / sqrt(fabs(x)); break;        // rsq
                case 0x1080: r[k] = sin(x); break;
                case 0x1090: r[k] = cos(x); break;
                case 0x10A0: r[k] = asin(x); break;
                case 0x10B0: r[k] = acos(x); break;
                case 0x10C0: r[k] = atan(x); break;
                case 0x2000: r[k] = std::min(x, y); break;
                case 0x2010: r[k] = std::max(x, y); break;
                case 0x2020: r[k] = x < y ? 1.0 : 0.0; break;          // lt
                case 0x2030: r[k] = x >= y ? 1.0 : 0.0; break;         // ge
                case 0x2040: r[k] = x + y; break;
                case 0x2050: r[k] = x * y; break;
                case 0x2060: r[k] = atan2(x, y); break;
                case 0x2080: r[k] = x / y; break;                      // div
                case 0x3000: r[k] = x >= 0 ? y : z; break;             // cmp
                case 0x3010: r[k] = x != 0 ? y : z; break;             // movc
                default: {
                    static bool once;
                    char hex[16];
                    snprintf(hex, sizeof(hex), "0x%04x", I.op);
                    if (!once) warn("unsupported preshader opcode %s (result 0)", hex);
                    once = true;
                }
                }
            }
        }
        std::vector<double>& out = tab[I.out.table];
        for (uint32_t k = 0; k < n; k++)
            if (I.out.off + k < out.size()) out[I.out.off + k] = r[k];
    }
}

// D3DX's half has no Inf/NaN: exponent 31 is a normal exponent (largest value 0x7FFF = 131008). Round to nearest even.
uint16_t toHalf(float f) {
    uint32_t x = fbits(f), ax = x & 0x7FFFFFFF;
    uint16_t sign = (uint16_t)((x >> 16) & 0x8000);
    if (ax >= 0x7F800000) return sign | 0x7FFF;
    int e = (int)(ax >> 23) - 127;
    if (e >= 17) return sign | 0x7FFF;
    if (e < -26) return sign;  // below a quarter of the smallest denormal (also float denormals)
    uint32_t m = (ax & 0x7FFFFF) | 0x800000;
    int shift = e < -14 ? 13 + (-14 - e) : 13;
    uint32_t r = m >> shift, rem = m & ((1u << shift) - 1), half = 1u << (shift - 1);
    if (rem > half || (rem == half && (r & 1))) r++;
    uint32_t h = e < -14 ? r : ((uint32_t)(e + 15) << 10) + (r - 0x400);
    return sign | (uint16_t)std::min<uint32_t>(h, 0x7FFF);
}

const char* typeName(D3DXPARAMETER_TYPE t) {
    static const char* n[] = {"void", "bool", "int", "float", "string", "texture", "texture1D", "texture2D", "texture3D",
                              "textureCUBE", "sampler", "sampler1D", "sampler2D", "sampler3D", "samplerCUBE",
                              "pixelshader", "vertexshader", "pixelfragment", "vertexfragment", "unsupported"};
    return (unsigned)t < sizeof(n) / sizeof(*n) ? n[t] : "?";
}

// ---------------------------------------------------------------- ID3DXEffect
struct Effect final : ID3DXEffect {
    ULONG refs_ = 1;
    IDirect3DDevice9* dev_;
    ID3DXEffectStateManager* mgr_ = nullptr;
    std::vector<uint8_t> blob_;  // numeric parameter values
    std::vector<Param> params_;
    std::vector<Tech> techs_;
    std::map<uint32_t, std::vector<uint8_t>> objs_;  // object id -> data (shader bytecode, string)
    std::map<uint32_t, Shader> shaders_;
    std::unordered_map<const void*, int> handles_;
    std::vector<std::string> skip_;  // D3DXCreateEffectEx skip_constants
    Tech* tech_ = nullptr;
    Pass* pass_ = nullptr;
    Shader *vs_ = nullptr, *ps_ = nullptr;  // shaders of the current pass
    bool active_ = false, rec_ = false;
    DWORD flags_ = 0;
    IDirect3DStateBlock9* sb_ = nullptr;
    Block* block_ = nullptr;
    std::vector<std::unique_ptr<Block>> blocks_;
    // parser state
    const uint8_t* b_ = nullptr;
    size_t n_ = 0;
    bool bad_ = false;

    explicit Effect(IDirect3DDevice9* dev) : dev_(dev) { dev_->AddRef(); }
    ~Effect() {
        if (sb_) sb_->Release();
        for (auto& kv : shaders_) {
            if (kv.second.vs) kv.second.vs->Release();
            if (kv.second.ps) kv.second.ps->Release();
        }
        for (Param& p : params_) releaseTex(p);
        for (auto& b : blocks_) for (auto& s : b->snaps) if (s.tex) s.tex->Release();
        delete block_;
        if (mgr_) mgr_->Release();
        dev_->Release();
    }
    static void releaseTex(Param& p) {
        if (p.tex) p.tex->Release();
        p.tex = nullptr;
        for (Param& m : p.members) releaseTex(m);
    }

    // ------------------------------------------------ parsing
    uint32_t u32(size_t o) {
        if (o + 4 > n_) { bad_ = true; return 0; }
        return rd32(b_ + o);
    }
    std::string str(uint32_t o) {
        if (!o) return {};
        uint32_t len = u32(o);
        if (bad_ || (size_t)o + 4 + len > n_) { bad_ = true; return {}; }
        const char* s = (const char*)b_ + o + 4;
        return std::string(s, strnlen(s, len));
    }
    void push32(uint32_t w) { blob_.insert(blob_.end(), (const uint8_t*)&w, (const uint8_t*)&w + 4); }

    // Fills p from the typedef at t and the value at v (advanced past what it consumes). Returns the typedef's end.
    uint32_t fill(Param& p, uint32_t t, uint32_t& v, bool element, int depth = 0) {
        p.type = (D3DXPARAMETER_TYPE)u32(t);
        p.cls = (D3DXPARAMETER_CLASS)u32(t + 4);
        p.name = str(u32(t + 8));
        p.semantic = str(u32(t + 12));
        UINT elems = element ? 0 : u32(t + 16);
        if (bad_ || elems > 65536 || depth > 8) { bad_ = true; return t; }
        if (elems) {
            p.elements = elems;
            p.members.resize(elems);
            size_t off0 = blob_.size();
            uint32_t end = t;
            for (Param& m : p.members) if (!bad_) end = fill(m, t, v, true, depth + 1);
            p.rows = p.members[0].rows;
            p.cols = p.members[0].cols;
            p.off = off0;
            p.bytes = blob_.size() - off0;
            return end;
        }
        if (p.cls < D3DXPC_OBJECT) {
            p.cols = u32(t + 20);
            p.rows = u32(t + 24);
            if (p.rows > 4 || p.cols > 4) { bad_ = true; return t; }
            p.off = blob_.size();
            p.bytes = 4 * p.rows * p.cols;
            for (UINT i = 0; i < p.rows * p.cols; i++, v += 4) push32(u32(v));
            return t + 28;
        }
        if (p.cls == D3DXPC_STRUCT) {
            uint32_t nm = u32(t + 20), mt = t + 24;
            if (nm > 4096) { bad_ = true; return t; }
            p.members.resize(nm);
            size_t off0 = blob_.size();
            for (Param& m : p.members) if (!bad_) mt = fill(m, mt, v, false, depth + 1);
            p.off = off0;
            p.bytes = blob_.size() - off0;
            return mt;
        }
        if (p.type >= D3DXPT_SAMPLER && p.type <= D3DXPT_SAMPLERCUBE) {
            uint32_t ns = u32(v);
            v += 4;
            if (ns > 64) { bad_ = true; return t; }
            p.samp.resize(ns);
            for (State& s : p.samp) { state(s, v, depth + 1); v += 16; }
        } else {
            p.obj = u32(v);
            v += 4;
        }
        return t + 20;
    }
    void state(State& s, uint32_t at, int depth = 0) {
        s.op = u32(at);
        s.index = u32(at + 4);
        uint32_t v = u32(at + 12);
        fill(s.value, u32(at + 8), v, false, depth);
    }
    void annots(std::vector<Param>& a, uint32_t n, uint32_t& p) {
        if (n > 4096) { bad_ = true; return; }
        a.resize(n);
        for (Param& x : a) {
            uint32_t v = u32(p + 4);
            if (!bad_) fill(x, u32(p), v, false);
            p += 8;
        }
    }

    bool parse(const uint8_t* d, size_t n, std::string& err) {
        b_ = d + 8;
        n_ = n - 8;
        uint32_t p = rd32(d + 4);
        uint32_t np = u32(p), nt = u32(p + 4);
        p += 16;
        if (np > 65536 || nt > 4096) bad_ = true;
        if (!bad_) params_.resize(np);
        for (Param& x : params_) {
            if (bad_) break;
            uint32_t v = u32(p + 4);
            fill(x, u32(p), v, false);
            x.flags = u32(p + 8);
            uint32_t na = u32(p + 12);
            p += 16;
            annots(x.annots, na, p);
        }
        if (!bad_) techs_.resize(nt);
        for (Tech& t : techs_) {
            if (bad_) break;
            t.name = str(u32(p));
            uint32_t na = u32(p + 4), npass = u32(p + 8);
            p += 12;
            annots(t.annots, na, p);
            if (npass > 256) { bad_ = true; break; }
            t.passes.resize(npass);
            for (Pass& ps : t.passes) {
                if (bad_) break;
                ps.name = str(u32(p));
                uint32_t na2 = u32(p + 4), ns = u32(p + 8);
                p += 12;
                annots(ps.annots, na2, p);
                if (ns > 4096) { bad_ = true; break; }
                ps.states.resize(ns);
                for (State& s : ps.states) { state(s, p); p += 16; }
            }
        }
        uint32_t nstr = u32(p), nres = u32(p + 4);
        p += 8;
        for (uint32_t i = 0; i < nstr && !bad_; i++, p += 8) {
            uint32_t id = u32(p), sz = u32(p + 4);
            if (bad_ || sz > n_ - p - 8) { bad_ = true; break; }
            objs_[id].assign(b_ + p + 8, b_ + p + 8 + sz);
            p += (sz + 3) & ~3u;
        }
        for (uint32_t i = 0; i < nres && !bad_; i++, p += 24) {
            uint32_t f[6];
            for (int k = 0; k < 6; k++) f[k] = u32(p + 4 * k);
            if (bad_ || f[5] > n_ - p - 24) { bad_ = true; break; }
            resource(f, b_ + p + 24);
            p += (f[5] + 3) & ~3u;
        }
        if (bad_) { err = "corrupt or unsupported fx_2_0 effect binary"; return false; }
        for (Param& x : params_) resolve(x);
        for (Tech& t : techs_) {
            for (Param& a : t.annots) resolve(a);
            for (Pass& ps : t.passes) {
                for (Param& a : ps.annots) resolve(a);
                for (State& s : ps.states) resolve(s);
            }
        }
        for (Param& x : params_) reg(x, &x);
        for (Tech& t : techs_) {
            handles_[&t] = H_TECH;
            for (Param& a : t.annots) reg(a, &a);
            for (Pass& ps : t.passes) {
                handles_[&ps] = H_PASS;
                for (Param& a : ps.annots) reg(a, &a);
            }
        }
        tech_ = techs_.empty() ? nullptr : &techs_[0];
        return true;
    }

    void resource(const uint32_t* f, const uint8_t* d) {
        State* s = nullptr;
        Param* owner = nullptr;
        if (f[0] == 0xFFFFFFFF) {
            if (f[1] >= params_.size()) return;
            Param* p = &params_[f[1]];
            if (p->elements && f[2] < p->members.size()) p = &p->members[f[2]];
            if (f[3] < p->samp.size()) s = &p->samp[f[3]];
            else owner = p;
        } else if (f[0] < techs_.size() && f[1] < techs_[f[0]].passes.size() && f[3] < techs_[f[0]].passes[f[1]].states.size()) {
            s = &techs_[f[0]].passes[f[1]].states[f[3]];
        }
        if (!s && !owner) { warn("resource for an unknown state ignored"); return; }
        switch (f[4]) {
        case 0: {
            uint32_t id = s ? s->value.obj : owner->obj;
            if (id) objs_[id].assign(d, d + f[5]);
            break;
        }
        case 1:
            if (s) s->refName.assign((const char*)d, strnlen((const char*)d, f[5]));
            break;
        case 2: {
            std::vector<uint32_t> w((f[5] + 3) / 4);
            memcpy(w.data(), d, f[5]);
            auto e = std::unique_ptr<Preshader>(new Preshader);
            if (s && parsePre(w.data(), w.size(), *e)) s->expr = std::move(e);
            else warn("unsupported state expression (the literal value is used)");
            break;
        }
        default: warn("indexed state selectors (state = array[expression]) are not supported");
        }
    }
    void resolve(Param& p) {
        if (p.type == D3DXPT_STRING && !p.elements) {
            auto it = objs_.find(p.obj);
            if (it != objs_.end()) p.str.assign((const char*)it->second.data(), strnlen((const char*)it->second.data(), it->second.size()));
        }
        for (Param& m : p.members) resolve(m);
        for (Param& a : p.annots) resolve(a);
        for (State& s : p.samp) resolve(s);
    }
    void resolve(State& s) {
        if (!s.refName.empty() && !(s.ref = byName(nullptr, s.refName.c_str()))) warn("state refers to unknown parameter '%s'", s.refName.c_str());
        resolve(s.value);
    }
    void reg(Param& p, Param* top) {
        p.top = top;
        handles_[&p] = H_PARAM;
        for (Param& m : p.members) reg(m, top);
        for (Param& a : p.annots) reg(a, &a);
    }

    // ------------------------------------------------ handles
    // "name", "name[3]", "struct.member" (D3DX accepts names wherever a handle is expected).
    Param* byName(Param* parent, const char* name) {
        if (!name) return nullptr;
        std::vector<Param>& list = parent ? parent->members : params_;
        size_t len = strcspn(name, ".[");
        for (Param& p : list) {
            if (p.name.size() != len || p.name.compare(0, len, name, len)) continue;
            Param* r = &p;
            const char* e = name + len;
            while (*e == '[') {
                char* end;
                unsigned i = (unsigned)strtoul(e + 1, &end, 10);
                if (*end != ']' || !r->elements || i >= r->members.size()) return nullptr;
                r = &r->members[i];
                e = end + 1;
            }
            return *e == '.' ? byName(r, e + 1) : *e ? nullptr : r;
        }
        return nullptr;
    }
    int kind(D3DXHANDLE h) const {
        auto it = handles_.find(h);
        return it == handles_.end() ? 0 : it->second;
    }
    Param* P(D3DXHANDLE h) {
        if (!h) return nullptr;
        int k = kind(h);
        return k ? (k == H_PARAM ? (Param*)h : nullptr) : byName(nullptr, h);
    }
    Param* W(D3DXHANDLE h) {  // parameter about to be written (recorded into an open parameter block)
        Param* p = P(h);
        if (p && block_) block_->touched.push_back(p);
        return p;
    }
    Tech* T(D3DXHANDLE h) {
        if (!h) return nullptr;
        if (int k = kind(h)) return k == H_TECH ? (Tech*)h : nullptr;
        for (Tech& t : techs_) if (t.name == h) return &t;
        return nullptr;
    }
    Pass* PS(D3DXHANDLE h) { return h && kind(h) == H_PASS ? (Pass*)h : nullptr; }
    std::vector<Param>* annotsOf(D3DXHANDLE h) {
        switch (kind(h)) {
        case H_PARAM: return &((Param*)h)->annots;
        case H_TECH: return &((Tech*)h)->annots;
        case H_PASS: return &((Pass*)h)->annots;
        case 0: if (Param* p = P(h)) return &p->annots; if (Tech* t = T(h)) return &t->annots;
        }
        return nullptr;
    }

    // ------------------------------------------------ values
    uint32_t* words(Param* p) { return (uint32_t*)(blob_.data() + p->off); }
    UINT comps(Param* p) const { return (UINT)(p->bytes / 4); }
    static float toF(D3DXPARAMETER_TYPE t, uint32_t raw) {
        return t == D3DXPT_FLOAT ? bitsf(raw) : t == D3DXPT_BOOL ? (raw ? 1.0f : 0.0f) : (float)(int32_t)raw;
    }
    static int32_t toI(D3DXPARAMETER_TYPE t, uint32_t raw) {
        return t == D3DXPT_FLOAT ? (int32_t)lroundf(bitsf(raw)) : t == D3DXPT_BOOL ? (raw != 0) : (int32_t)raw;
    }
    static uint32_t fromF(D3DXPARAMETER_TYPE t, float f) {
        return t == D3DXPT_FLOAT ? fbits(f) : t == D3DXPT_BOOL ? (f != 0.0f) : (uint32_t)(int32_t)lroundf(f);
    }
    static uint32_t fromI(D3DXPARAMETER_TYPE t, int32_t i) { return t == D3DXPT_FLOAT ? fbits((float)i) : t == D3DXPT_BOOL ? (i != 0) : (uint32_t)i; }

    enum Src { S_FLOAT, S_INT, S_BOOL };
    HRESULT setComps(D3DXHANDLE h, const void* src, Src st, UINT n) {
        Param* p = W(h);
        if (!p || !p->numeric() || (n && !src) || n > comps(p)) return D3DERR_INVALIDCALL;
        uint32_t* d = words(p);
        for (UINT i = 0; i < n; i++) {
            uint32_t raw = ((const uint32_t*)src)[i];
            d[i] = st == S_FLOAT ? fromF(p->type, bitsf(raw)) : fromI(p->type, st == S_BOOL ? (raw != 0) : (int32_t)raw);
        }
        return S_OK;
    }
    HRESULT getComps(D3DXHANDLE h, void* dst, Src st, UINT n) {
        Param* p = P(h);
        if (!p || !p->numeric() || (n && !dst) || n > comps(p)) return D3DERR_INVALIDCALL;
        for (UINT i = 0; i < n; i++) {
            uint32_t raw = words(p)[i];
            ((uint32_t*)dst)[i] = st == S_FLOAT ? fbits(toF(p->type, raw)) : st == S_BOOL ? (toI(p->type, raw) != 0) : (uint32_t)toI(p->type, raw);
        }
        return S_OK;
    }
    Param* element(Param* p, UINT i) { return p->elements ? (i < p->members.size() ? &p->members[i] : nullptr) : (i ? nullptr : p); }
    // Vectors / matrices, count elements of an array (or the parameter itself).
    HRESULT setVecs(D3DXHANDLE h, const D3DXVECTOR4* v, UINT count) {
        Param* p = W(h);
        if (!p || !p->numeric() || (count && !v)) return D3DERR_INVALIDCALL;
        for (UINT i = 0; i < count; i++) {
            Param* e = element(p, i);
            if (!e) return D3DERR_INVALIDCALL;
            for (UINT k = 0; k < std::min(4u, comps(e)); k++) words(e)[k] = fromF(e->type, (&v[i].x)[k]);
        }
        return S_OK;
    }
    HRESULT getVecs(D3DXHANDLE h, D3DXVECTOR4* v, UINT count) {
        Param* p = P(h);
        if (!p || !p->numeric() || (count && !v)) return D3DERR_INVALIDCALL;
        for (UINT i = 0; i < count; i++) {
            Param* e = element(p, i);
            if (!e) return D3DERR_INVALIDCALL;
            v[i] = D3DXVECTOR4(0, 0, 0, 0);
            for (UINT k = 0; k < std::min(4u, comps(e)); k++) (&v[i].x)[k] = toF(e->type, words(e)[k]);
        }
        return S_OK;
    }
    HRESULT setMats(D3DXHANDLE h, const D3DXMATRIX* const* m, UINT count, bool transpose) {
        Param* p = W(h);
        if (!p || !p->numeric() || (count && !m)) return D3DERR_INVALIDCALL;
        for (UINT i = 0; i < count; i++) {
            Param* e = element(p, i);
            if (!e || !m[i]) return D3DERR_INVALIDCALL;
            for (UINT r = 0; r < e->rows; r++)
                for (UINT c = 0; c < e->cols; c++) words(e)[r * e->cols + c] = fromF(e->type, transpose ? m[i]->m[c][r] : m[i]->m[r][c]);
        }
        return S_OK;
    }
    HRESULT getMats(D3DXHANDLE h, D3DXMATRIX* const* m, UINT count, bool transpose) {
        Param* p = P(h);
        if (!p || !p->numeric() || (count && !m)) return D3DERR_INVALIDCALL;
        for (UINT i = 0; i < count; i++) {
            Param* e = element(p, i);
            if (!e || !m[i]) return D3DERR_INVALIDCALL;
            matrixOf(e, m[i], transpose);
        }
        return S_OK;
    }
    void matrixOf(Param* e, D3DXMATRIX* m, bool transpose) {
        memset(m, 0, sizeof(D3DXMATRIX));
        for (UINT r = 0; r < e->rows; r++)
            for (UINT c = 0; c < e->cols; c++) (transpose ? m->m[c][r] : m->m[r][c]) = toF(e->type, words(e)[r * e->cols + c]);
    }
    HRESULT setMatArray(D3DXHANDLE h, const D3DXMATRIX* m, UINT count, bool transpose) {
        std::vector<const D3DXMATRIX*> v(count);
        for (UINT i = 0; i < count; i++) v[i] = m ? m + i : nullptr;
        return setMats(h, v.data(), count, transpose);
    }
    HRESULT getMatArray(D3DXHANDLE h, D3DXMATRIX* m, UINT count, bool transpose) {
        std::vector<D3DXMATRIX*> v(count);
        for (UINT i = 0; i < count; i++) v[i] = m ? m + i : nullptr;
        return getMats(h, v.data(), count, transpose);
    }
    void setTex(Param* p, IDirect3DBaseTexture9* t) {
        if (t) t->AddRef();
        if (p->tex) p->tex->Release();
        p->tex = t;
    }

    // ------------------------------------------------ shaders
    Shader* shader(uint32_t id) {
        if (!id) return nullptr;
        auto it = shaders_.find(id);
        if (it != shaders_.end()) return &it->second;
        auto o = objs_.find(id);
        if (o == objs_.end() || o->second.size() < 8) return nullptr;
        Shader& sh = shaders_[id];
        sh.code.resize(o->second.size() / 4);
        memcpy(sh.code.data(), o->second.data(), sh.code.size() * 4);
        sh.pixel = (sh.code[0] >> 16) == 0xFFFF;
        for (size_t i = 1; i < sh.code.size();) {  // leading comments: CTAB, PRES
            uint32_t tok = sh.code[i];
            size_t len = (tok >> 16) & 0x7FFF;
            if ((tok & 0xFFFF) != 0xFFFE || !len || i + 1 + len > sh.code.size()) break;
            if (sh.code[i + 1] == MAKEFOURCC('C', 'T', 'A', 'B')) parseCtab((const uint8_t*)&sh.code[i + 2], (len - 1) * 4, sh.consts);
            else if (sh.code[i + 1] == MAKEFOURCC('P', 'R', 'E', 'S') && !parsePre((const uint32_t*)&sh.code[i + 2], len - 1, sh.pre))
                warn("unsupported preshader: constants it computes stay 0");
            i += 1 + len;
        }
        auto bind = [&](Const& c) {
            for (const std::string& s : skip_) if (s == c.name) return;
            c.p = byName(nullptr, c.name.c_str());
        };
        for (Const& c : sh.consts) bind(c);
        for (Const& c : sh.pre.inputs) bind(c);
        HRESULT hr = sh.pixel ? dev_->CreatePixelShader(sh.code.data(), &sh.ps) : dev_->CreateVertexShader(sh.code.data(), &sh.vs);
        if (FAILED(hr)) warn("the device rejected a %s", sh.pixel ? "pixel shader" : "vertex shader");
        return &sh;
    }
    static Param* src(State& s) { return s.ref ? s.ref : &s.value; }
    Shader* shaderOf(State& s) { return shader(src(s)->obj); }
    IDirect3DBaseTexture9* textureOf(State& s) {
        Param* p = src(s);
        return p->isTexture() ? p->tex : nullptr;
    }

    // ------------------------------------------------ applying
#define FX_CALL(call) (mgr_ && !rec_ ? mgr_->call : dev_->call)
    bool skipRec(DWORD flag) const { return rec_ && (flags_ & flag); }

    double runExpr(Preshader& e) {
        std::vector<double> tab[8];
        runPre(e, tab);
        return tab[4].empty() ? 0.0 : tab[4][0];
    }
    void runPre(Preshader& pr, std::vector<double> (&tab)[8]) {
        for (int t = 0; t < 8; t++) tab[t].assign(pr.need[t] + 4, 0.0);
        tab[1] = pr.lits;
        for (Const& c : pr.inputs) {
            if (!c.p) continue;
            std::vector<uint32_t> img(c.count * 4);
            image(c, img.data(), D3DXRS_FLOAT4);
            for (size_t k = 0; k < img.size() && c.reg * 4 + k < tab[2].size(); k++) tab[2][c.reg * 4 + k] = bitsf(img[k]);
        }
        execPre(pr, tab);
    }
    DWORD dword(State& s, bool asFloat) {
        if (s.expr) {
            double v = runExpr(*s.expr);
            return asFloat ? fbits((float)v) : (DWORD)(int32_t)v;
        }
        Param* p = src(s);
        if (!p->numeric() || !p->bytes) return 0;
        uint32_t raw = words(p)[0];
        return asFloat ? fbits(toF(p->type, raw)) : p->type == D3DXPT_FLOAT ? (DWORD)toI(p->type, raw) : raw;
    }
    void floats(State& s, float* out, UINT n) {
        Param* p = src(s);
        if (p->numeric())
            for (UINT k = 0; k < n && k < comps(p); k++) out[k] = toF(p->type, words(p)[k]);
    }

    // Register image of a CTAB constant in D3DX's layout: one register per scalar/vector element, one per row
    // (MATRIX_ROWS) or column (MATRIX_COLUMNS) of a matrix element; bool registers take one component each.
    void image(const Const& c, uint32_t* out, UINT set) {
        Param* p = c.p;
        if (!p->numeric()) return;
        UINT reg = 0;
        for (UINT e = 0; e < std::max(1u, p->elements) && reg < c.count; e++) {
            Param* leaf = element(p, e);
            auto put = [&](UINT r, UINT k, UINT idx) {
                if (r >= c.count || idx >= comps(leaf)) return;
                uint32_t raw = words(leaf)[idx];
                out[r * 4 + k] = set == D3DXRS_FLOAT4 ? fbits(toF(leaf->type, raw)) : set == D3DXRS_INT4 ? (uint32_t)toI(leaf->type, raw)
                                                                                     : (uint32_t)(toI(leaf->type, raw) != 0);
            };
            UINT R = leaf->rows, C = leaf->cols;
            if (set == D3DXRS_BOOL) {
                for (UINT k = 0; k < R * C; k++) put(reg++, 0, k);
            } else if (c.cls == D3DXPC_MATRIX_COLUMNS) {
                for (UINT col = 0; col < C; col++, reg++)
                    for (UINT r = 0; r < R; r++) put(reg, r, r * C + col);
            } else if (c.cls == D3DXPC_MATRIX_ROWS) {
                for (UINT r = 0; r < R; r++, reg++)
                    for (UINT col = 0; col < C; col++) put(reg, col, r * C + col);
            } else {
                for (UINT k = 0; k < R * C && k < 4; k++) put(reg, k, k);
                reg++;
            }
        }
    }
    void applySampler(Param* sp, DWORD unit) {
        if (skipRec(D3DXFX_DONOTSAVESAMPLERSTATE)) return;
        for (State& s : sp->samp) {
            if (s.op >= kNumStates) continue;
            const StateDef& d = kStates[s.op];
            if (d.kind == K_TEX) FX_CALL(SetTexture(unit, textureOf(s)));
            else if (d.kind == K_SAMP) FX_CALL(SetSamplerState(unit, (D3DSAMPLERSTATETYPE)d.id, dword(s, d.id == D3DSAMP_MIPMAPLODBIAS)));
        }
    }
    // Constants (CTAB), samplers and preshader outputs of one shader.
    void upload(Shader* sh) {
        if (!sh || skipRec(D3DXFX_DONOTSAVESHADERSTATE)) return;
        bool vs = !sh->pixel;
        for (Const& c : sh->consts) {
            if (!c.p || !c.count) continue;
            if (c.set == D3DXRS_SAMPLER) {
                for (UINT e = 0; e < c.count; e++)
                    if (Param* sp = element(c.p, e)) applySampler(sp, (vs ? D3DVERTEXTEXTURESAMPLER0 : 0) + c.reg + e);
                continue;
            }
            std::vector<uint32_t> img(c.count * 4);
            image(c, img.data(), c.set);
            if (c.set == D3DXRS_FLOAT4) {
                if (vs) FX_CALL(SetVertexShaderConstantF(c.reg, (const float*)img.data(), c.count));
                else FX_CALL(SetPixelShaderConstantF(c.reg, (const float*)img.data(), c.count));
            } else if (c.set == D3DXRS_INT4) {
                if (vs) FX_CALL(SetVertexShaderConstantI(c.reg, (const int*)img.data(), c.count));
                else FX_CALL(SetPixelShaderConstantI(c.reg, (const int*)img.data(), c.count));
            } else if (c.set == D3DXRS_BOOL) {
                std::vector<BOOL> b(c.count);
                for (UINT r = 0; r < c.count; r++) b[r] = img[r * 4];
                if (vs) FX_CALL(SetVertexShaderConstantB(c.reg, b.data(), c.count));
                else FX_CALL(SetPixelShaderConstantB(c.reg, b.data(), c.count));
            }
        }
        if (sh->pre.ok) {
            std::vector<double> tab[8];
            runPre(sh->pre, tab);
            for (auto& r : sh->pre.outs) {
                std::vector<float> f(r.second * 4);
                for (size_t k = 0; k < f.size(); k++) f[k] = (float)tab[4][r.first * 4 + k];
                if (vs) FX_CALL(SetVertexShaderConstantF(r.first, f.data(), r.second));
                else FX_CALL(SetPixelShaderConstantF(r.first, f.data(), r.second));
            }
        }
    }
    void apply(State& s) {
        if (s.op >= kNumStates) {
            char n[16];
            snprintf(n, sizeof(n), "%u", s.op);
            warn("unknown state operation %s ignored", n);
            return;
        }
        const StateDef& d = kStates[s.op];
        DWORD i = s.index;
        switch (d.kind) {
        case K_RS: case K_RSF: FX_CALL(SetRenderState((D3DRENDERSTATETYPE)d.id, dword(s, d.kind == K_RSF))); break;
        case K_TSS: case K_TSSF: FX_CALL(SetTextureStageState(i, (D3DTEXTURESTAGESTATETYPE)d.id, dword(s, d.kind == K_TSSF))); break;
        case K_NPATCH: FX_CALL(SetNPatchMode(bitsf(dword(s, true)))); break;
        case K_FVF: FX_CALL(SetFVF(dword(s, false))); break;
        case K_XFORM: {
            D3DXMATRIX m;
            D3DXMatrixIdentity(&m);
            Param* p = src(s);
            if (p->numeric() && p->rows && p->cols) matrixOf(p, &m, false);
            DWORD t = d.id == 256 ? 256 + i : d.id == D3DTS_TEXTURE0 ? D3DTS_TEXTURE0 + i : d.id;
            FX_CALL(SetTransform((D3DTRANSFORMSTATETYPE)t, &m));
            break;
        }
        case K_MAT: {
            D3DMATERIAL9 m = {};
            dev_->GetMaterial(&m);
            floats(s, (float*)((char*)&m + d.id), d.n);
            FX_CALL(SetMaterial(&m));
            break;
        }
        case K_LIGHT: {
            D3DLIGHT9 l = {};
            l.Type = D3DLIGHT_DIRECTIONAL;
            l.Direction.z = 1;
            dev_->GetLight(i, &l);
            if (d.id == offsetof(D3DLIGHT9, Type)) l.Type = (D3DLIGHTTYPE)dword(s, false);
            else floats(s, (float*)((char*)&l + d.id), d.n);
            FX_CALL(SetLight(i, &l));
            break;
        }
        case K_LIGHTON: FX_CALL(LightEnable(i, dword(s, false))); break;
        case K_VS: case K_PS: {
            if (skipRec(D3DXFX_DONOTSAVESHADERSTATE)) break;
            Shader* sh = shaderOf(s);
            if (d.kind == K_VS) { vs_ = sh; FX_CALL(SetVertexShader(sh ? sh->vs : NULL)); }
            else { ps_ = sh; FX_CALL(SetPixelShader(sh ? sh->ps : NULL)); }
            break;
        }
        case K_VSF: case K_VSI: case K_VSB: case K_PSF: case K_PSI: case K_PSB: {
            if (skipRec(D3DXFX_DONOTSAVESHADERSTATE)) break;
            Param* p = src(s);
            if (!p->numeric()) break;
            UINT n = comps(p), regs = (n + 3) / 4;
            std::vector<uint32_t> v(regs * 4 + 4);
            bool isF = d.kind == K_VSF || d.kind == K_PSF, isB = d.kind == K_VSB || d.kind == K_PSB;
            for (UINT k = 0; k < n; k++) v[k] = isF ? fbits(toF(p->type, words(p)[k])) : isB ? (toI(p->type, words(p)[k]) != 0) : (uint32_t)toI(p->type, words(p)[k]);
            if (d.kind == K_VSF) FX_CALL(SetVertexShaderConstantF(i, (const float*)v.data(), regs));
            else if (d.kind == K_PSF) FX_CALL(SetPixelShaderConstantF(i, (const float*)v.data(), regs));
            else if (d.kind == K_VSI) FX_CALL(SetVertexShaderConstantI(i, (const int*)v.data(), regs));
            else if (d.kind == K_PSI) FX_CALL(SetPixelShaderConstantI(i, (const int*)v.data(), regs));
            else if (d.kind == K_VSB) FX_CALL(SetVertexShaderConstantB(i, (const BOOL*)v.data(), n));
            else FX_CALL(SetPixelShaderConstantB(i, (const BOOL*)v.data(), n));
            break;
        }
        case K_TEX: if (!skipRec(D3DXFX_DONOTSAVESAMPLERSTATE)) FX_CALL(SetTexture(i, textureOf(s))); break;
        case K_SAMP:
            if (!skipRec(D3DXFX_DONOTSAVESAMPLERSTATE))
                FX_CALL(SetSamplerState(i, (D3DSAMPLERSTATETYPE)d.id, dword(s, d.id == D3DSAMP_MIPMAPLODBIAS)));
            break;
        case K_SAMPLER: {
            Param* p = src(s);
            if (!p->samp.empty()) applySampler(p, i);
            break;
        }
        }
    }
    // BeginPass: every state; CommitChanges: the parameter-dependent ones. Then the shaders' constants.
    // ponytail: every constant and preshader is re-sent on each call; add dirty tracking if it shows in a profile.
    void applyPass(Pass& p, bool commit) {
        if (!commit) vs_ = ps_ = nullptr;
        for (State& s : p.states)
            if (!commit || s.ref || s.expr) apply(s);
        upload(vs_);
        upload(ps_);
    }
    HRESULT validate(Tech* t) {
        if (!t) return D3DERR_INVALIDCALL;
        for (Pass& p : t->passes)
            for (State& s : p.states) {
                if (s.op >= kNumStates || (kStates[s.op].kind != K_VS && kStates[s.op].kind != K_PS)) continue;
                Shader* sh = shaderOf(s);
                if (src(s)->obj && (!sh || (!sh->vs && !sh->ps))) return D3DERR_INVALIDCALL;
            }
        return S_OK;
    }

    // ------------------------------------------------ IUnknown
    HRESULT WINAPI QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == IID_ID3DXBaseEffect || iid == IID_ID3DXEffect) {
            *out = this;
            AddRef();
            return S_OK;
        }
        *out = NULL;
        return E_NOINTERFACE;
    }
    ULONG WINAPI AddRef() override { return ++refs_; }
    ULONG WINAPI Release() override {
        ULONG r = --refs_;
        if (!r) delete this;
        return r;
    }

    // ------------------------------------------------ ID3DXBaseEffect
    HRESULT WINAPI GetDesc(D3DXEFFECT_DESC* d) override {
        if (!d) return D3DERR_INVALIDCALL;
        d->Creator = NULL;
        d->Parameters = (UINT)params_.size();
        d->Techniques = (UINT)techs_.size();
        d->Functions = 0;
        return S_OK;
    }
    HRESULT WINAPI GetParameterDesc(D3DXHANDLE h, D3DXPARAMETER_DESC* d) override {
        Param* p = P(h);
        if (!p || !d) return D3DERR_INVALIDCALL;
        d->Name = p->name.c_str();
        d->Semantic = p->semantic.empty() ? NULL : p->semantic.c_str();
        d->Class = p->cls;
        d->Type = p->type;
        d->Rows = p->rows;
        d->Columns = p->cols;
        d->Elements = p->elements;
        d->Annotations = (UINT)p->annots.size();
        d->StructMembers = p->cls != D3DXPC_STRUCT ? 0 : (UINT)(p->elements ? p->members[0].members.size() : p->members.size());
        d->Flags = p->flags;
        d->Bytes = p->cls == D3DXPC_OBJECT ? (UINT)sizeof(void*) * std::max(1u, p->elements) : (UINT)p->bytes;
        return S_OK;
    }
    HRESULT WINAPI GetTechniqueDesc(D3DXHANDLE h, D3DXTECHNIQUE_DESC* d) override {
        Tech* t = T(h);
        if (!t || !d) return D3DERR_INVALIDCALL;
        d->Name = t->name.c_str();
        d->Passes = (UINT)t->passes.size();
        d->Annotations = (UINT)t->annots.size();
        return S_OK;
    }
    HRESULT WINAPI GetPassDesc(D3DXHANDLE h, D3DXPASS_DESC* d) override {
        Pass* p = PS(h);
        if (!p || !d) return D3DERR_INVALIDCALL;
        d->Name = p->name.c_str();
        d->Annotations = (UINT)p->annots.size();
        d->pVertexShaderFunction = d->pPixelShaderFunction = NULL;
        for (State& s : p->states) {
            if (s.op >= kNumStates) continue;
            uint8_t k = kStates[s.op].kind;
            Shader* sh = k == K_VS || k == K_PS ? shaderOf(s) : nullptr;
            if (sh) (k == K_VS ? d->pVertexShaderFunction : d->pPixelShaderFunction) = sh->code.data();
        }
        return S_OK;
    }
    HRESULT WINAPI GetFunctionDesc(D3DXHANDLE, D3DXFUNCTION_DESC*) override { return E_NOTIMPL; }
    D3DXHANDLE WINAPI GetParameter(D3DXHANDLE parent, UINT i) override {
        if (!parent) return i < params_.size() ? (D3DXHANDLE)&params_[i] : NULL;
        Param* p = P(parent);
        return p && i < p->members.size() ? (D3DXHANDLE)&p->members[i] : NULL;
    }
    D3DXHANDLE WINAPI GetParameterByName(D3DXHANDLE parent, const char* name) override {
        Param* p = parent ? P(parent) : nullptr;
        if (parent && !p) return NULL;
        return (D3DXHANDLE)byName(p, name);
    }
    D3DXHANDLE WINAPI GetParameterBySemantic(D3DXHANDLE parent, const char* sem) override {
        Param* p = parent ? P(parent) : nullptr;
        if ((parent && !p) || !sem) return NULL;
        for (Param& x : p ? p->members : params_)
            if (!strcasecmp(x.semantic.c_str(), sem)) return (D3DXHANDLE)&x;
        return NULL;
    }
    D3DXHANDLE WINAPI GetParameterElement(D3DXHANDLE h, UINT i) override {
        Param* p = P(h);
        return p && p->elements && i < p->members.size() ? (D3DXHANDLE)&p->members[i] : NULL;
    }
    D3DXHANDLE WINAPI GetTechnique(UINT i) override { return i < techs_.size() ? (D3DXHANDLE)&techs_[i] : NULL; }
    D3DXHANDLE WINAPI GetTechniqueByName(const char* name) override {
        for (Tech& t : techs_) if (name && t.name == name) return (D3DXHANDLE)&t;
        return NULL;
    }
    D3DXHANDLE WINAPI GetPass(D3DXHANDLE h, UINT i) override {
        Tech* t = T(h);
        return t && i < t->passes.size() ? (D3DXHANDLE)&t->passes[i] : NULL;
    }
    D3DXHANDLE WINAPI GetPassByName(D3DXHANDLE h, const char* name) override {
        Tech* t = T(h);
        if (t && name) for (Pass& p : t->passes) if (p.name == name) return (D3DXHANDLE)&p;
        return NULL;
    }
    D3DXHANDLE WINAPI GetFunction(UINT) override { return NULL; }
    D3DXHANDLE WINAPI GetFunctionByName(const char*) override { return NULL; }
    D3DXHANDLE WINAPI GetAnnotation(D3DXHANDLE h, UINT i) override {
        std::vector<Param>* a = annotsOf(h);
        return a && i < a->size() ? (D3DXHANDLE)&(*a)[i] : NULL;
    }
    D3DXHANDLE WINAPI GetAnnotationByName(D3DXHANDLE h, const char* name) override {
        std::vector<Param>* a = annotsOf(h);
        if (a && name) for (Param& x : *a) if (x.name == name) return (D3DXHANDLE)&x;
        return NULL;
    }
    HRESULT WINAPI SetValue(D3DXHANDLE h, const void* data, UINT bytes) override {
        Param* p = W(h);
        if (!p || !data) return D3DERR_INVALIDCALL;
        if (p->cls != D3DXPC_OBJECT) {
            memcpy(blob_.data() + p->off, data, std::min<size_t>(bytes, p->bytes));
            return S_OK;
        }
        for (UINT e = 0; e < std::max(1u, p->elements) && (e + 1) * sizeof(void*) <= bytes; e++) {
            Param* x = element(p, e);
            if (x->isTexture()) setTex(x, ((IDirect3DBaseTexture9* const*)data)[e]);
            else if (x->type == D3DXPT_STRING) x->str = ((const char* const*)data)[e] ? ((const char* const*)data)[e] : "";
            else return D3DERR_INVALIDCALL;
        }
        return S_OK;
    }
    HRESULT WINAPI GetValue(D3DXHANDLE h, void* data, UINT bytes) override {
        Param* p = P(h);
        if (!p || !data) return D3DERR_INVALIDCALL;
        if (p->cls != D3DXPC_OBJECT) {
            memcpy(data, blob_.data() + p->off, std::min<size_t>(bytes, p->bytes));
            return S_OK;
        }
        for (UINT e = 0; e < std::max(1u, p->elements) && (e + 1) * sizeof(void*) <= bytes; e++) {
            Param* x = element(p, e);
            if (x->isTexture()) { if (x->tex) x->tex->AddRef(); ((IDirect3DBaseTexture9**)data)[e] = x->tex; }
            else if (x->type == D3DXPT_STRING) ((const char**)data)[e] = x->str.c_str();
            else return D3DERR_INVALIDCALL;
        }
        return S_OK;
    }
    HRESULT WINAPI SetBool(D3DXHANDLE h, WINBOOL b) override { return setComps(h, &b, S_BOOL, 1); }
    HRESULT WINAPI GetBool(D3DXHANDLE h, WINBOOL* b) override { return getComps(h, b, S_BOOL, 1); }
    HRESULT WINAPI SetBoolArray(D3DXHANDLE h, const WINBOOL* b, UINT n) override { return setComps(h, b, S_BOOL, n); }
    HRESULT WINAPI GetBoolArray(D3DXHANDLE h, WINBOOL* b, UINT n) override { return getComps(h, b, S_BOOL, n); }
    HRESULT WINAPI SetInt(D3DXHANDLE h, INT n) override { return setComps(h, &n, S_INT, 1); }
    HRESULT WINAPI GetInt(D3DXHANDLE h, INT* n) override { return getComps(h, n, S_INT, 1); }
    HRESULT WINAPI SetIntArray(D3DXHANDLE h, const INT* v, UINT n) override { return setComps(h, v, S_INT, n); }
    HRESULT WINAPI GetIntArray(D3DXHANDLE h, INT* v, UINT n) override { return getComps(h, v, S_INT, n); }
    HRESULT WINAPI SetFloat(D3DXHANDLE h, FLOAT f) override { return setComps(h, &f, S_FLOAT, 1); }
    HRESULT WINAPI GetFloat(D3DXHANDLE h, FLOAT* f) override { return getComps(h, f, S_FLOAT, 1); }
    HRESULT WINAPI SetFloatArray(D3DXHANDLE h, const FLOAT* f, UINT n) override { return setComps(h, f, S_FLOAT, n); }
    HRESULT WINAPI GetFloatArray(D3DXHANDLE h, FLOAT* f, UINT n) override { return getComps(h, f, S_FLOAT, n); }
    HRESULT WINAPI SetVector(D3DXHANDLE h, const D3DXVECTOR4* v) override { return setVecs(h, v, 1); }
    HRESULT WINAPI GetVector(D3DXHANDLE h, D3DXVECTOR4* v) override { return getVecs(h, v, 1); }
    HRESULT WINAPI SetVectorArray(D3DXHANDLE h, const D3DXVECTOR4* v, UINT n) override { return setVecs(h, v, n); }
    HRESULT WINAPI GetVectorArray(D3DXHANDLE h, D3DXVECTOR4* v, UINT n) override { return getVecs(h, v, n); }
    HRESULT WINAPI SetMatrix(D3DXHANDLE h, const D3DXMATRIX* m) override { return setMats(h, &m, 1, false); }
    HRESULT WINAPI GetMatrix(D3DXHANDLE h, D3DXMATRIX* m) override { return getMats(h, &m, 1, false); }
    HRESULT WINAPI SetMatrixArray(D3DXHANDLE h, const D3DXMATRIX* m, UINT n) override { return setMatArray(h, m, n, false); }
    HRESULT WINAPI GetMatrixArray(D3DXHANDLE h, D3DXMATRIX* m, UINT n) override { return getMatArray(h, m, n, false); }
    HRESULT WINAPI SetMatrixPointerArray(D3DXHANDLE h, const D3DXMATRIX** m, UINT n) override { return setMats(h, m, n, false); }
    HRESULT WINAPI GetMatrixPointerArray(D3DXHANDLE h, D3DXMATRIX** m, UINT n) override { return getMats(h, m, n, false); }
    HRESULT WINAPI SetMatrixTranspose(D3DXHANDLE h, const D3DXMATRIX* m) override { return setMats(h, &m, 1, true); }
    HRESULT WINAPI GetMatrixTranspose(D3DXHANDLE h, D3DXMATRIX* m) override { return getMats(h, &m, 1, true); }
    HRESULT WINAPI SetMatrixTransposeArray(D3DXHANDLE h, const D3DXMATRIX* m, UINT n) override { return setMatArray(h, m, n, true); }
    HRESULT WINAPI GetMatrixTransposeArray(D3DXHANDLE h, D3DXMATRIX* m, UINT n) override { return getMatArray(h, m, n, true); }
    HRESULT WINAPI SetMatrixTransposePointerArray(D3DXHANDLE h, const D3DXMATRIX** m, UINT n) override { return setMats(h, m, n, true); }
    HRESULT WINAPI GetMatrixTransposePointerArray(D3DXHANDLE h, D3DXMATRIX** m, UINT n) override { return getMats(h, m, n, true); }
    HRESULT WINAPI SetString(D3DXHANDLE h, const char* s) override {
        Param* p = W(h);
        if (!p || p->type != D3DXPT_STRING || p->elements || !s) return D3DERR_INVALIDCALL;
        p->str = s;
        return S_OK;
    }
    HRESULT WINAPI GetString(D3DXHANDLE h, const char** s) override {
        Param* p = P(h);
        if (!p || p->type != D3DXPT_STRING || p->elements || !s) return D3DERR_INVALIDCALL;
        *s = p->str.c_str();
        return S_OK;
    }
    HRESULT WINAPI SetTexture(D3DXHANDLE h, IDirect3DBaseTexture9* t) override {
        Param* p = W(h);
        if (!p || !p->isTexture() || p->elements) return D3DERR_INVALIDCALL;
        setTex(p, t);
        return S_OK;
    }
    HRESULT WINAPI GetTexture(D3DXHANDLE h, IDirect3DBaseTexture9** t) override {
        Param* p = P(h);
        if (!p || !p->isTexture() || p->elements || !t) return D3DERR_INVALIDCALL;
        if ((*t = p->tex)) p->tex->AddRef();
        return S_OK;
    }
    HRESULT WINAPI GetPixelShader(D3DXHANDLE h, IDirect3DPixelShader9** out) override {
        Param* p = P(h);
        if (!p || p->type != D3DXPT_PIXELSHADER || p->elements || !out) return D3DERR_INVALIDCALL;
        Shader* sh = shader(p->obj);
        if ((*out = sh ? sh->ps : NULL)) (*out)->AddRef();
        return S_OK;
    }
    HRESULT WINAPI GetVertexShader(D3DXHANDLE h, IDirect3DVertexShader9** out) override {
        Param* p = P(h);
        if (!p || p->type != D3DXPT_VERTEXSHADER || p->elements || !out) return D3DERR_INVALIDCALL;
        Shader* sh = shader(p->obj);
        if ((*out = sh ? sh->vs : NULL)) (*out)->AddRef();
        return S_OK;
    }
    HRESULT WINAPI SetArrayRange(D3DXHANDLE, UINT, UINT) override { return S_OK; }

    // ------------------------------------------------ ID3DXEffect
    HRESULT WINAPI GetPool(ID3DXEffectPool** pool) override {
        if (!pool) return D3DERR_INVALIDCALL;
        *pool = NULL;
        return S_OK;
    }
    HRESULT WINAPI SetTechnique(D3DXHANDLE h) override {
        Tech* t = T(h);
        if (!t) return D3DERR_INVALIDCALL;
        tech_ = t;
        return S_OK;
    }
    D3DXHANDLE WINAPI GetCurrentTechnique() override { return (D3DXHANDLE)tech_; }
    HRESULT WINAPI ValidateTechnique(D3DXHANDLE h) override { return validate(T(h)); }
    HRESULT WINAPI FindNextValidTechnique(D3DXHANDLE h, D3DXHANDLE* next) override {
        if (!next) return D3DERR_INVALIDCALL;
        size_t i = 0;
        if (h) {
            Tech* t = T(h);
            if (!t) return D3DERR_INVALIDCALL;
            i = t - techs_.data() + 1;
        }
        for (; i < techs_.size(); i++)
            if (SUCCEEDED(validate(&techs_[i]))) { *next = (D3DXHANDLE)&techs_[i]; return S_OK; }
        *next = NULL;
        return S_FALSE;
    }
    WINBOOL WINAPI IsParameterUsed(D3DXHANDLE h, D3DXHANDLE tech) override {
        Param* p = P(h);
        Tech* t = T(tech);
        if (!p || !t) return FALSE;
        auto uses = [&](Param* x) { return x && x->top == p->top; };
        std::function<bool(Param*)> sampUses = [&](Param* sp) {
            if (uses(sp)) return true;
            for (Param& e : sp->members) if (sampUses(&e)) return true;
            for (State& s : sp->samp) if (uses(s.ref)) return true;
            return false;
        };
        for (Pass& ps : t->passes)
            for (State& s : ps.states) {
                if (uses(s.ref) || (s.ref && sampUses(s.ref))) return TRUE;
                if (s.op >= kNumStates || (kStates[s.op].kind != K_VS && kStates[s.op].kind != K_PS)) continue;
                if (Shader* sh = shaderOf(s)) {
                    for (Const& c : sh->consts) if (c.p && (uses(c.p) || (c.set == D3DXRS_SAMPLER && sampUses(c.p)))) return TRUE;
                    for (Const& c : sh->pre.inputs) if (uses(c.p)) return TRUE;
                }
            }
        return FALSE;
    }
    HRESULT WINAPI Begin(UINT* passes, DWORD flags) override {
        if (!tech_) return D3DERR_INVALIDCALL;
        if (passes) *passes = (UINT)tech_->passes.size();
        if (sb_) { sb_->Release(); sb_ = nullptr; }
        flags_ = flags;
        if (!(flags & D3DXFX_DONOTSAVESTATE)) {
            // Record every state the technique sets into a state block, then capture the device's current values.
            validate(tech_);  // creates the shaders outside the recording
            if (SUCCEEDED(dev_->BeginStateBlock())) {
                rec_ = true;
                for (Pass& p : tech_->passes) applyPass(p, false);
                rec_ = false;
                if (SUCCEEDED(dev_->EndStateBlock(&sb_)) && sb_) sb_->Capture();
            }
        }
        active_ = true;
        pass_ = nullptr;
        return S_OK;
    }
    HRESULT WINAPI BeginPass(UINT i) override {
        if (!active_ || i >= tech_->passes.size()) return D3DERR_INVALIDCALL;
        pass_ = &tech_->passes[i];
        applyPass(*pass_, false);
        return S_OK;
    }
    HRESULT WINAPI CommitChanges() override {
        if (!pass_) return D3DERR_INVALIDCALL;
        applyPass(*pass_, true);
        return S_OK;
    }
    HRESULT WINAPI EndPass() override {
        if (!pass_) return D3DERR_INVALIDCALL;
        pass_ = nullptr;
        return S_OK;
    }
    HRESULT WINAPI End() override {
        if (!active_) return D3DERR_INVALIDCALL;
        if (sb_) { sb_->Apply(); sb_->Release(); sb_ = nullptr; }
        active_ = false;
        pass_ = nullptr;
        return S_OK;
    }
    HRESULT WINAPI GetDevice(IDirect3DDevice9** d) override {
        if (!d) return D3DERR_INVALIDCALL;
        *d = dev_;
        dev_->AddRef();
        return S_OK;
    }
    HRESULT WINAPI OnLostDevice() override {
        if (sb_) { sb_->Release(); sb_ = nullptr; }
        return S_OK;
    }
    HRESULT WINAPI OnResetDevice() override { return S_OK; }
    HRESULT WINAPI SetStateManager(ID3DXEffectStateManager* m) override {
        if (m) m->AddRef();
        if (mgr_) mgr_->Release();
        mgr_ = m;
        return S_OK;
    }
    HRESULT WINAPI GetStateManager(ID3DXEffectStateManager** m) override {
        if (!m) return D3DERR_INVALIDCALL;
        if ((*m = mgr_)) mgr_->AddRef();
        return S_OK;
    }
    HRESULT WINAPI BeginParameterBlock() override {
        if (block_) return D3DERR_INVALIDCALL;
        block_ = new Block;
        return S_OK;
    }
    void snap(Block& b, Param* p) {
        if (p->elements || p->cls == D3DXPC_STRUCT) {
            for (Param& m : p->members) snap(b, &m);
            return;
        }
        for (auto& s : b.snaps) if (s.p == p) return;
        b.snaps.push_back({p, std::vector<uint8_t>(blob_.begin() + p->off, blob_.begin() + p->off + p->bytes), p->tex, p->str});
        if (p->tex) p->tex->AddRef();
    }
    D3DXHANDLE WINAPI EndParameterBlock() override {
        if (!block_) return NULL;
        Block* b = block_;
        block_ = nullptr;
        for (Param* p : b->touched) snap(*b, p);
        blocks_.emplace_back(b);
        handles_[b] = H_BLOCK;
        return (D3DXHANDLE)b;
    }
    HRESULT WINAPI ApplyParameterBlock(D3DXHANDLE h) override {
        if (kind(h) != H_BLOCK) return D3DERR_INVALIDCALL;
        for (auto& s : ((Block*)h)->snaps) {
            if (!s.bytes.empty()) memcpy(blob_.data() + s.p->off, s.bytes.data(), s.bytes.size());
            if (s.p->isTexture()) setTex(s.p, s.tex);
            if (s.p->type == D3DXPT_STRING) s.p->str = s.str;
        }
        return S_OK;
    }
    HRESULT WINAPI DeleteParameterBlock(D3DXHANDLE h) override {
        if (kind(h) != H_BLOCK) return D3DERR_INVALIDCALL;
        handles_.erase(h);
        for (size_t i = 0; i < blocks_.size(); i++)
            if (blocks_[i].get() == (Block*)h) {
                for (auto& s : blocks_[i]->snaps) if (s.tex) s.tex->Release();
                blocks_.erase(blocks_.begin() + i);
                break;
            }
        return S_OK;
    }
    HRESULT WINAPI CloneEffect(IDirect3DDevice9*, ID3DXEffect** out) override {
        if (out) *out = NULL;
        return E_NOTIMPL;  // ponytail: no caller in the client; re-create from the file instead
    }
    HRESULT WINAPI SetRawValue(D3DXHANDLE h, const void* data, UINT off, UINT bytes) override {
        Param* p = W(h);
        if (!p || p->cls == D3DXPC_OBJECT || !data || (size_t)off + bytes > p->bytes) return D3DERR_INVALIDCALL;
        memcpy(blob_.data() + p->off + off, data, bytes);
        return S_OK;
    }
#undef FX_CALL

    // ------------------------------------------------ listing (ff_d3dx_effect_dump)
    void dumpValue(std::string& o, Param& p) {
        char b[64];
        if (p.numeric()) {
            o += " =";
            for (UINT k = 0; k < comps(&p) && k < 16; k++) {
                uint32_t raw = words(&p)[k];
                if (p.type == D3DXPT_FLOAT) snprintf(b, sizeof(b), " %g", bitsf(raw));
                else snprintf(b, sizeof(b), " %d", (int)raw);
                o += b;
            }
            if (comps(&p) > 16) o += " ...";
        } else if (p.type == D3DXPT_STRING) {
            o += " = \"" + p.str + "\"";
        }
    }
    void dumpState(std::string& o, State& s, const char* indent, bool inPass) {
        char b[160];
        const char* name = s.op < kNumStates ? kStates[s.op].name : "?";
        if (inPass) snprintf(b, sizeof(b), "%s%s[%u] (op %u)", indent, name, s.index, s.op);
        else snprintf(b, sizeof(b), "%s%s (op %u)", indent, name, s.op);  // sampler_state: the index field is unused
        o += b;
        if (s.ref) o += " = <" + s.refName + ">";
        else if (s.expr) o += " = <expression>";
        else if (s.op < kNumStates && (kStates[s.op].kind == K_VS || kStates[s.op].kind == K_PS)) {
            Shader* sh = shaderOf(s);
            if (sh) {
                snprintf(b, sizeof(b), " = %s_%u_%u, %zu bytes, %zu constants%s%s", sh->pixel ? "ps" : "vs", (sh->code[0] >> 8) & 0xFF,
                         sh->code[0] & 0xFF, sh->code.size() * 4, sh->consts.size(), sh->pre.ok ? ", preshader" : "",
                         (sh->vs || sh->ps) ? "" : " (NOT CREATED)");
                o += b;
                for (Const& c : sh->consts) {
                    static const char* sets[] = {"b", "i", "c", "s"};
                    snprintf(b, sizeof(b), "\n%s    %s%u..%u %s%s", indent, sets[c.set & 3], c.reg, c.reg + c.count - 1, c.name.c_str(),
                             c.p ? "" : " (no parameter)");
                    o += b;
                }
                if (sh->pre.ok) {
                    snprintf(b, sizeof(b), "\n%s    preshader: %zu inputs, %zu instructions ->", indent, sh->pre.inputs.size(), sh->pre.ins.size());
                    o += b;
                    for (auto& r : sh->pre.outs) { snprintf(b, sizeof(b), " c%u..%u", r.first, r.first + r.second - 1); o += b; }
                }
            } else {
                o += " = NULL";
            }
        } else {
            dumpValue(o, s.value);
        }
        o += "\n";
    }
    void dumpParam(std::string& o, Param& p, const char* indent) {
        char b[160];
        snprintf(b, sizeof(b), "%s%s", indent, typeName(p.type));
        o += b;
        if (p.cls == D3DXPC_VECTOR) o += std::to_string(p.cols);
        if (p.cls == D3DXPC_MATRIX_ROWS || p.cls == D3DXPC_MATRIX_COLUMNS) o += std::to_string(p.rows) + "x" + std::to_string(p.cols);
        o += " " + p.name;
        if (p.elements) o += "[" + std::to_string(p.elements) + "]";
        if (!p.semantic.empty()) o += " : " + p.semantic;
        if (!p.elements) dumpValue(o, p);
        o += "\n";
        std::string sub = std::string(indent) + "    ";
        for (Param& a : p.annots) { o += sub + "@"; dumpParam(o, a, ""); }
        for (State& s : p.samp) dumpState(o, s, sub.c_str(), false);
        if (p.cls == D3DXPC_STRUCT && !p.elements) for (Param& m : p.members) dumpParam(o, m, sub.c_str());
    }
    std::string dump() {
        std::string o = std::to_string(params_.size()) + " parameters, " + std::to_string(techs_.size()) + " techniques\n";
        for (Param& p : params_) dumpParam(o, p, "  ");
        for (Tech& t : techs_) {
            o += "technique " + t.name + "\n";
            for (Param& a : t.annots) dumpParam(o, a, "  @");
            for (Pass& ps : t.passes) {
                o += "  pass " + ps.name + "\n";
                for (Param& a : ps.annots) dumpParam(o, a, "    @");
                for (State& s : ps.states) dumpState(o, s, "    ", true);
            }
        }
        return o;
    }
};

ID3DXBuffer* textBuffer(const std::string& s) {
    ID3DXBuffer* b = NULL;
    if (FAILED(D3DXCreateBuffer((DWORD)s.size() + 1, &b))) return NULL;
    memcpy(b->GetBufferPointer(), s.c_str(), s.size() + 1);
    return b;
}

bool readFile(const char* name, std::vector<uint8_t>& data) {
    std::string path(name ? name : "");
    for (char& c : path) if (c == '\\') c = '/';
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t buf[65536];
    size_t k;
    while ((k = fread(buf, 1, sizeof(buf), f)) > 0) data.insert(data.end(), buf, buf + k);
    fclose(f);
    return true;
}

std::string utf8(const WCHAR* w) {
    std::string s;
    for (; w && *w; w++) {
        uint32_t c = (uint32_t)*w;
        if (c < 0x80) s += (char)c;
        else if (c < 0x800) { s += (char)(0xC0 | c >> 6); s += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += (char)(0xE0 | c >> 12); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
        else { s += (char)(0xF0 | c >> 18); s += (char)(0x80 | (c >> 12 & 63)); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
    }
    return s;
}

const char kNoHlsl[] = "HLSL effect compilation is not available on macOS; ship a precompiled .fxo";
} // namespace

// RCDATA resources of WinMain.rc (d3dx9_rcdata.cpp).
bool ff_d3dx_rcdata(unsigned id, const unsigned char** data, unsigned* size);

std::string ff_d3dx_effect_dump(ID3DXEffect* fx) { return fx ? static_cast<Effect*>(fx)->dump() : std::string(); }

HRESULT WINAPI D3DXCreateEffectEx(IDirect3DDevice9* dev, const void* data, UINT len, const D3DXMACRO* defines, ID3DXInclude* include,
                                  const char* skip, DWORD flags, ID3DXEffectPool* pool, ID3DXEffect** fx, ID3DXBuffer** errors) {
    (void)defines; (void)include; (void)flags; (void)pool;  // only meaningful for HLSL source / shared parameters
    if (fx) *fx = NULL;
    if (errors) *errors = NULL;
    if (!dev || !data || !len || !fx) return D3DERR_INVALIDCALL;
    if (len < 8 || rd32(data) != 0xFEFF0901) {
        warn("%s", kNoHlsl);
        if (errors) *errors = textBuffer(kNoHlsl);
        return E_FAIL;
    }
    Effect* e = new Effect(dev);
    for (const char* s = skip; s && *s;) {
        size_t n = strcspn(s, ";");
        if (n) e->skip_.emplace_back(s, n);
        s += n + (s[n] == ';');
    }
    std::string err;
    if (!e->parse((const uint8_t*)data, len, err)) {
        e->Release();
        warn("%s", err.c_str());
        if (errors) *errors = textBuffer(err);
        return D3DXERR_INVALIDDATA;
    }
    if (const char* d = getenv("FF_FX_DUMP"))
        if (*d && *d != '0') fprintf(stderr, "d3dx9_effect: %s", e->dump().c_str());
    *fx = e;
    return S_OK;
}

HRESULT WINAPI D3DXCreateEffect(IDirect3DDevice9* dev, const void* data, UINT len, const D3DXMACRO* defines, ID3DXInclude* include,
                                DWORD flags, ID3DXEffectPool* pool, ID3DXEffect** fx, ID3DXBuffer** errors) {
    return D3DXCreateEffectEx(dev, data, len, defines, include, NULL, flags, pool, fx, errors);
}

HRESULT WINAPI D3DXCreateEffectFromFileExA(IDirect3DDevice9* dev, const char* file, const D3DXMACRO* defines, ID3DXInclude* include,
                                           const char* skip, DWORD flags, ID3DXEffectPool* pool, ID3DXEffect** fx, ID3DXBuffer** errors) {
    std::vector<uint8_t> d;
    if (fx) *fx = NULL;
    if (errors) *errors = NULL;
    if (!file || !readFile(file, d) || d.empty()) {
        if (errors) *errors = textBuffer(std::string("cannot read effect file ") + (file ? file : "(null)"));
        return D3DXERR_INVALIDDATA;
    }
    return D3DXCreateEffectEx(dev, d.data(), (UINT)d.size(), defines, include, skip, flags, pool, fx, errors);
}

HRESULT WINAPI D3DXCreateEffectFromFileExW(IDirect3DDevice9* dev, const WCHAR* file, const D3DXMACRO* defines, ID3DXInclude* include,
                                           const char* skip, DWORD flags, ID3DXEffectPool* pool, ID3DXEffect** fx, ID3DXBuffer** errors) {
    return D3DXCreateEffectFromFileExA(dev, file ? utf8(file).c_str() : NULL, defines, include, skip, flags, pool, fx, errors);
}

HRESULT WINAPI D3DXCreateEffectFromFileA(IDirect3DDevice9* dev, const char* file, const D3DXMACRO* defines, ID3DXInclude* include,
                                         DWORD flags, ID3DXEffectPool* pool, ID3DXEffect** fx, ID3DXBuffer** errors) {
    return D3DXCreateEffectFromFileExA(dev, file, defines, include, NULL, flags, pool, fx, errors);
}

HRESULT WINAPI D3DXCreateEffectFromFileW(IDirect3DDevice9* dev, const WCHAR* file, const D3DXMACRO* defines, ID3DXInclude* include,
                                         DWORD flags, ID3DXEffectPool* pool, ID3DXEffect** fx, ID3DXBuffer** errors) {
    return D3DXCreateEffectFromFileExW(dev, file, defines, include, NULL, flags, pool, fx, errors);
}

// Integer resource ids of the game's resource script only (ff_d3dx_rcdata); named resources are not supported.
HRESULT WINAPI D3DXCreateEffectFromResourceExA(IDirect3DDevice9* dev, HMODULE module, const char* res, const D3DXMACRO* defines,
                                               ID3DXInclude* include, const char* skip, DWORD flags, ID3DXEffectPool* pool,
                                               ID3DXEffect** fx, ID3DXBuffer** errors) {
    (void)module;
    const unsigned char* d;
    unsigned n;
    if (fx) *fx = NULL;
    if (errors) *errors = NULL;
    if ((uintptr_t)res >> 16 || !ff_d3dx_rcdata((unsigned)(uintptr_t)res, &d, &n)) return D3DXERR_INVALIDDATA;
    return D3DXCreateEffectEx(dev, d, n, defines, include, skip, flags, pool, fx, errors);
}

HRESULT WINAPI D3DXCreateEffectFromResourceExW(IDirect3DDevice9* dev, HMODULE module, const WCHAR* res, const D3DXMACRO* defines,
                                               ID3DXInclude* include, const char* skip, DWORD flags, ID3DXEffectPool* pool,
                                               ID3DXEffect** fx, ID3DXBuffer** errors) {
    if ((uintptr_t)res >> 16) {
        if (fx) *fx = NULL;
        if (errors) *errors = NULL;
        return D3DXERR_INVALIDDATA;
    }
    return D3DXCreateEffectFromResourceExA(dev, module, (const char*)res, defines, include, skip, flags, pool, fx, errors);
}

HRESULT WINAPI D3DXCreateEffectFromResourceA(IDirect3DDevice9* dev, HMODULE module, const char* res, const D3DXMACRO* defines,
                                             ID3DXInclude* include, DWORD flags, ID3DXEffectPool* pool, ID3DXEffect** fx,
                                             ID3DXBuffer** errors) {
    return D3DXCreateEffectFromResourceExA(dev, module, res, defines, include, NULL, flags, pool, fx, errors);
}

HRESULT WINAPI D3DXCreateEffectFromResourceW(IDirect3DDevice9* dev, HMODULE module, const WCHAR* res, const D3DXMACRO* defines,
                                             ID3DXInclude* include, DWORD flags, ID3DXEffectPool* pool, ID3DXEffect** fx,
                                             ID3DXBuffer** errors) {
    return D3DXCreateEffectFromResourceExW(dev, module, res, defines, include, NULL, flags, pool, fx, errors);
}

D3DXFLOAT16* WINAPI D3DXFloat32To16Array(D3DXFLOAT16* out, const FLOAT* in, UINT n) {
    for (UINT i = 0; i < n; i++) {
        uint16_t h = toHalf(in[i]);
        memcpy(&out[i], &h, 2);
    }
    return out;
}
