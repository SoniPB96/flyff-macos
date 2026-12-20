// D3DX9 shader side: ID3DXBuffer, a D3D9 shader assembler for vs_1_x / ps_1_0..1_3 (what the client's
// .vsh/.vs/.ps files and the skinning resource use), D3DXDeclaratorFromFVF.
#include <d3dx9.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
// Self-contained: plain libc, not the kernel package's fopen/printf redirections (ff_api_kernel.h); this code
// translates '\\' itself and prints nothing MSVC-specific.
#undef fopen
#undef printf
#undef fprintf
#undef sprintf
#undef snprintf
#undef vsnprintf

// ---------------------------------------------------------------- ID3DXBuffer
namespace {
struct Buffer final : ID3DXBuffer {
    ULONG refs = 1;
    std::vector<unsigned char> data;
    explicit Buffer(DWORD n) : data(n) {}
    HRESULT WINAPI QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == IID_ID3DXBuffer) { *out = this; AddRef(); return S_OK; }
        *out = NULL;
        return E_NOINTERFACE;
    }
    ULONG WINAPI AddRef() override { return ++refs; }
    ULONG WINAPI Release() override { ULONG r = --refs; if (!r) delete this; return r; }
    void* WINAPI GetBufferPointer() override { return data.data(); }
    DWORD WINAPI GetBufferSize() override { return (DWORD)data.size(); }
};
} // namespace

HRESULT WINAPI D3DXCreateBuffer(DWORD size, ID3DXBuffer** out) {
    if (!out) return D3DERR_INVALIDCALL;
    *out = new Buffer(size);
    return S_OK;
}

static ID3DXBuffer* makeBuffer(const void* p, size_t n) {
    ID3DXBuffer* b;
    D3DXCreateBuffer((DWORD)n, &b);
    memcpy(b->GetBufferPointer(), p, n);
    return b;
}

// ---------------------------------------------------------------- assembler
namespace {
enum { T_TEMP = 0, T_INPUT = 1, T_CONST = 2, T_ADDR = 3, T_TEXTURE = 3, T_RASTOUT = 4, T_ATTROUT = 5, T_TEXCRDOUT = 6 };

// where: 0 = vs and ps, 1 = vs only, 2 = ps only (ps_1_x instruction set)
struct Op { const char* name; DWORD code; int nsrc; int where; };
const Op kOps[] = {
    {"nop", 0, 0, 0}, {"mov", 1, 1, 0}, {"add", 2, 2, 0}, {"sub", 3, 2, 0}, {"mad", 4, 3, 0}, {"mul", 5, 2, 0},
    {"rcp", 6, 1, 1}, {"rsq", 7, 1, 1}, {"dp3", 8, 2, 0}, {"dp4", 9, 2, 0}, {"min", 10, 2, 1}, {"max", 11, 2, 1},
    {"slt", 12, 2, 1}, {"sge", 13, 2, 1}, {"exp", 14, 1, 1}, {"log", 15, 1, 1}, {"lit", 16, 1, 1}, {"dst", 17, 2, 1},
    {"lrp", 18, 3, 2}, {"frc", 19, 1, 1}, {"m4x4", 20, 2, 1}, {"m4x3", 21, 2, 1}, {"m3x4", 22, 2, 1},
    {"m3x3", 23, 2, 1}, {"m3x2", 24, 2, 1}, {"texcoord", 64, 0, 2}, {"texkill", 65, 0, 2}, {"tex", 66, 0, 2},
    {"texbem", 67, 1, 2}, {"texbeml", 68, 1, 2}, {"texreg2ar", 69, 1, 2}, {"texreg2gb", 70, 1, 2},
    {"texm3x2pad", 71, 1, 2}, {"texm3x2tex", 72, 1, 2}, {"texm3x3pad", 73, 1, 2}, {"texm3x3tex", 74, 1, 2},
    {"texm3x3spec", 76, 2, 2}, {"texm3x3vspec", 77, 1, 2}, {"expp", 78, 1, 1}, {"logp", 79, 1, 1}, {"cnd", 80, 3, 2},
    {"texreg2rgb", 82, 1, 2}, {"texdp3tex", 83, 1, 2}, {"texm3x2depth", 84, 1, 2}, {"texdp3", 85, 1, 2},
    {"texm3x3", 86, 1, 2}, {"texdepth", 87, 0, 2}, {"cmp", 88, 3, 2},
};
const char* kUsages[] = {"position", "blendweight", "blendindices", "normal", "psize", "texcoord", "tangent",
                         "binormal", "tessfactor", "positiont", "color", "fog", "depth", "sample"};

struct Assembler {
    std::vector<DWORD> out;
    std::string err;
    int line = 0;
    bool ps = false;

    bool fail(const std::string& m) {
        if (err.empty()) err = "line " + std::to_string(line) + ": " + m;
        return false;
    }

    static DWORD typeBits(int type) { return ((DWORD)(type & 7) << 28) | ((DWORD)((type >> 3) & 3) << 11); }

    // "r3", "oPos", "c[a0.x + 5]" -> type/number/relative. s is lower-case.
    bool parseReg(std::string s, int& type, int& num, bool& rel) {
        rel = false;
        size_t lb = s.find('[');
        if (lb != std::string::npos) {
            size_t rb = s.find(']', lb);
            if (s.substr(0, lb) != "c" || rb == std::string::npos) return fail("bad register '" + s + "'");
            std::string in = s.substr(lb + 1, rb - lb - 1), num_s;
            for (size_t i = 0; i < in.size(); i++) {
                if (in.compare(i, 4, "a0.x") == 0) { rel = true; i += 3; }
                else if (isdigit((unsigned char)in[i])) num_s += in[i];
                else if (in[i] != ' ' && in[i] != '\t' && in[i] != '+') return fail("bad relative address '" + s + "'");
            }
            if (rel && ps) return fail("relative addressing in a pixel shader");
            type = T_CONST;
            num = num_s.empty() ? 0 : atoi(num_s.c_str());
            return true;
        }
        struct { const char* p; int type; int fixed; } names[] = {
            {"opos", T_RASTOUT, 0}, {"ofog", T_RASTOUT, 1}, {"opts", T_RASTOUT, 2}, {"od", T_ATTROUT, -1},
            {"ot", T_TEXCRDOUT, -1}, {"r", T_TEMP, -1}, {"v", T_INPUT, -1}, {"c", T_CONST, -1},
            {"a", T_ADDR, -1}, {"t", T_TEXTURE, -1},
        };
        for (auto& n : names) {
            size_t l = strlen(n.p);
            if (s.compare(0, l, n.p) != 0) continue;
            std::string rest = s.substr(l);
            if (n.fixed >= 0) {
                if (!rest.empty()) continue;
                type = n.type; num = n.fixed;
                return true;
            }
            if (rest.empty() || rest.find_first_not_of("0123456789") != std::string::npos) continue;
            if (ps && (n.type == T_RASTOUT || n.type == T_ATTROUT || n.type == T_TEXCRDOUT)) break;
            if (!ps && n.p[0] == 't') break;
            type = n.type; num = atoi(rest.c_str());
            return true;
        }
        return fail("unknown register '" + s + "'");
    }

    static int comp(char c) {
        switch (c) { case 'x': case 'r': return 0; case 'y': case 'g': return 1; case 'z': case 'b': return 2;
                     case 'w': case 'a': return 3; }
        return -1;
    }

    bool parseDst(std::string s, DWORD mods, DWORD shift, DWORD& tok) {
        DWORD mask = 0xF;
        size_t dot = s.find('.');
        if (dot != std::string::npos) {
            mask = 0;
            int last = -1;
            for (char c : s.substr(dot + 1)) {
                int k = comp(c);
                if (k <= last) return fail("bad write mask '" + s + "'");
                mask |= 1u << k;
                last = k;
            }
            s.resize(dot);
        }
        int type, num;
        bool rel;
        if (!parseReg(s, type, num, rel)) return false;
        if (rel) return fail("relative destination");
        tok = 0x80000000u | (DWORD)num | typeBits(type) | (mask << 16) | (mods << 20) | ((shift & 0xF) << 24);
        return true;
    }

    bool parseSrc(std::string s, DWORD& tok) {
        DWORD mod = 0;  // D3DSPSM_*
        bool neg = false, compl1 = false;
        if (!s.empty() && s[0] == '-') { neg = true; s.erase(0, 1); }
        if (s.compare(0, 2, "1-") == 0) { compl1 = true; s.erase(0, 2); }
        // ps 1.x suffix modifiers, accepted before or after the swizzle
        std::string suffix;
        size_t us = s.find('_');
        if (us != std::string::npos) {
            size_t dot = s.find('.', us);
            suffix = s.substr(us + 1, dot == std::string::npos ? std::string::npos : dot - us - 1);
            s.erase(us, suffix.size() + 1);
        }
        std::string swz = "xyzw";
        size_t rb = s.rfind(']'), dot = s.find('.', rb == std::string::npos ? 0 : rb);
        if (dot != std::string::npos) { swz = s.substr(dot + 1); s.resize(dot); }
        if (swz.empty() || swz.size() > 4) return fail("bad swizzle");
        while (swz.size() < 4) swz += swz.back();
        DWORD sw = 0;
        for (int i = 0; i < 4; i++) {
            int k = comp(swz[i]);
            if (k < 0) return fail("bad swizzle '" + swz + "'");
            sw |= (DWORD)k << (2 * i);
        }
        if (compl1) { if (neg || !suffix.empty()) return fail("bad source modifier"); mod = 6; }
        else if (suffix.empty()) mod = neg ? 1 : 0;
        else if (suffix == "bias") mod = neg ? 3 : 2;
        else if (suffix == "bx2") mod = neg ? 5 : 4;
        else if (suffix == "x2") mod = neg ? 8 : 7;
        else if ((suffix == "dz" || suffix == "db") && !neg) mod = 9;
        else if ((suffix == "dw" || suffix == "da") && !neg) mod = 10;
        else return fail("bad source modifier '_" + suffix + "'");
        int type, num;
        bool rel;
        if (!parseReg(s, type, num, rel)) return false;
        tok = 0x80000000u | (DWORD)num | typeBits(type) | (sw << 16) | (mod << 24) | (rel ? 0x2000u : 0u);
        return true;
    }

    static std::vector<std::string> splitOperands(const std::string& s) {
        std::vector<std::string> v;
        std::string cur;
        int depth = 0;
        for (char c : s) {
            if (c == '[') depth++;
            if (c == ']') depth--;
            if (c == ',' && depth == 0) { v.push_back(cur); cur.clear(); continue; }
            if (c != ' ' && c != '\t') cur += c;
        }
        if (!cur.empty() || !v.empty()) v.push_back(cur);
        return v;
    }

    bool version(const std::string& s) {
        char kind[3] = {};
        int maj, min;
        if (sscanf(s.c_str(), "%2[vsp]%*1[._]%d%*1[._]%d", kind, &maj, &min) != 3) return fail("expected a version token");
        ps = !strcmp(kind, "ps");
        if (!ps && strcmp(kind, "vs")) return fail("expected vs or ps");
        if (maj != 1 || min < 0 || min > (ps ? 3 : 1))
            return fail("only vs_1_0/1_1 and ps_1_0..1_3 are supported");  // ponytail: the client uses nothing newer
        out.push_back((ps ? 0xFFFF0000u : 0xFFFE0000u) | (maj << 8) | min);
        return true;
    }

    bool instruction(std::string s) {
        bool coissue = false;
        if (s[0] == '+') { coissue = true; s.erase(0, 1); while (s[0] == ' ' || s[0] == '\t') s.erase(0, 1); }
        size_t sp = s.find_first_of(" \t");
        std::string mn = s.substr(0, sp), rest = sp == std::string::npos ? "" : s.substr(sp);
        std::vector<std::string> ops = splitOperands(rest);

        if (mn.compare(0, 4, "dcl_") == 0) {
            if (ps) return fail("dcl in a ps_1_x shader");
            std::string u = mn.substr(4);
            size_t d = u.find_first_of("0123456789");
            int idx = d == std::string::npos ? 0 : atoi(u.c_str() + d);
            if (d != std::string::npos) u.resize(d);
            int usage = -1;
            for (int i = 0; i < (int)(sizeof(kUsages) / sizeof(*kUsages)); i++)
                if (u == kUsages[i]) usage = i;
            if (usage < 0 || ops.size() != 1) return fail("bad dcl '" + mn + "'");
            DWORD dst;
            if (!parseDst(ops[0], 0, 0, dst)) return false;
            out.push_back(31);
            out.push_back(0x80000000u | (DWORD)usage | ((DWORD)idx << 16));
            out.push_back(dst);
            return true;
        }
        if (mn == "def") {
            DWORD dst;
            if (ops.size() != 5) return fail("def needs a register and 4 values");
            if (!parseDst(ops[0], 0, 0, dst)) return false;
            out.push_back(81);
            out.push_back(dst);
            for (int i = 1; i < 5; i++) {
                char* end;
                float f = strtof(ops[i].c_str(), &end);
                if (end == ops[i].c_str() || (*end && strcmp(end, "f"))) return fail("bad number '" + ops[i] + "'");
                DWORD bits;
                memcpy(&bits, &f, 4);
                out.push_back(bits);
            }
            return true;
        }
        // mnemonic[_modifier...]
        DWORD mods = 0, shift = 0;
        std::string base = mn;
        size_t us = mn.find('_');
        if (us != std::string::npos) {
            base = mn.substr(0, us);
            std::string m = mn.substr(us);
            while (!m.empty()) {
                size_t n = m.find('_', 1);
                std::string one = m.substr(1, n == std::string::npos ? std::string::npos : n - 1);
                m = n == std::string::npos ? "" : m.substr(n);
                if (one == "sat") mods |= 1;
                else if (one == "pp") mods |= 2;
                else if (one == "x2") shift = 1;
                else if (one == "x4") shift = 2;
                else if (one == "x8") shift = 3;
                else if (one == "d2") shift = 0xF;
                else if (one == "d4") shift = 0xE;
                else if (one == "d8") shift = 0xD;
                else return fail("unknown instruction modifier '_" + one + "'");
            }
        }
        const Op* op = NULL;
        for (auto& o : kOps)
            if (base == o.name) op = &o;
        if (!op) return fail("unknown instruction '" + mn + "'");
        if (op->where == (ps ? 1 : 2)) return fail("'" + base + "' is not valid in this shader type");
        bool hasDst = op->code != 0;
        if ((int)ops.size() != op->nsrc + (hasDst ? 1 : 0)) return fail("wrong operand count for '" + base + "'");
        out.push_back(op->code | (coissue ? 0x40000000u : 0u));
        for (size_t i = 0; i < ops.size(); i++) {
            DWORD t;
            if (i == 0 ? !parseDst(ops[i], mods, shift, t) : !parseSrc(ops[i], t)) return false;
            out.push_back(t);
        }
        return true;
    }

    bool run(const char* src, size_t n) {
        std::string text(src, n);
        bool inBlock = false, haveVersion = false;
        size_t pos = 0;
        while (pos <= text.size()) {
            size_t eol = text.find('\n', pos);
            if (eol == std::string::npos) eol = text.size();
            std::string ln = text.substr(pos, eol - pos), clean;
            pos = eol + 1;
            line++;
            for (size_t i = 0; i < ln.size(); i++) {  // strip comments, lower-case
                if (inBlock) { if (ln.compare(i, 2, "*/") == 0) { inBlock = false; i++; } continue; }
                if (ln.compare(i, 2, "/*") == 0) { inBlock = true; i++; continue; }
                if (ln[i] == ';' || ln.compare(i, 2, "//") == 0) break;
                clean += (char)tolower((unsigned char)ln[i]);
            }
            size_t b = clean.find_first_not_of(" \t\r"), e = clean.find_last_not_of(" \t\r");
            if (b == std::string::npos) continue;
            clean = clean.substr(b, e - b + 1);
            if (clean[0] == '#') return fail("preprocessor directives are not supported");
            if (!haveVersion) { if (!version(clean)) return false; haveVersion = true; continue; }
            if (!instruction(clean)) return false;
        }
        if (!haveVersion) return fail("empty shader");
        out.push_back(0x0000FFFF);
        return true;
    }
};
} // namespace

HRESULT WINAPI D3DXAssembleShader(const char* data, UINT len, const D3DXMACRO* defines, ID3DXInclude* include, DWORD flags,
                                  ID3DXBuffer** shader, ID3DXBuffer** errors) {
    (void)defines; (void)include; (void)flags;  // no preprocessor: none of the client's shaders uses one
    if (shader) *shader = NULL;
    if (errors) *errors = NULL;
    if (!data) return D3DERR_INVALIDCALL;
    Assembler a;
    if (!a.run(data, len)) {
        if (errors) *errors = makeBuffer(a.err.c_str(), a.err.size() + 1);
        return D3DXERR_INVALIDDATA;
    }
    if (shader) *shader = makeBuffer(a.out.data(), a.out.size() * 4);
    return S_OK;
}

static bool readFile(const char* name, std::vector<char>& data) {
    std::string path(name ? name : "");
    for (char& c : path) if (c == '\\') c = '/';
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) data.insert(data.end(), buf, buf + n);
    fclose(f);
    return true;
}

HRESULT WINAPI D3DXAssembleShaderFromFileA(const char* file, const D3DXMACRO* defines, ID3DXInclude* include, DWORD flags,
                                           ID3DXBuffer** shader, ID3DXBuffer** errors) {
    std::vector<char> d;
    if (!readFile(file, d)) {
        if (shader) *shader = NULL;
        if (errors) *errors = NULL;
        return D3DXERR_INVALIDDATA;
    }
    return D3DXAssembleShader(d.data(), (UINT)d.size(), defines, include, flags, shader, errors);
}

// RCDATA resources of WinMain.rc (generated table, d3dx9_rcdata.cpp).
bool ff_d3dx_rcdata(unsigned id, const unsigned char** data, unsigned* size);

HRESULT WINAPI D3DXAssembleShaderFromResourceA(HMODULE module, const char* resource, const D3DXMACRO* defines,
                                               ID3DXInclude* include, DWORD flags, ID3DXBuffer** shader, ID3DXBuffer** errors) {
    (void)module;
    const unsigned char* d;
    unsigned n;
    if ((uintptr_t)resource >> 16 || !ff_d3dx_rcdata((unsigned)(uintptr_t)resource, &d, &n)) {
        if (shader) *shader = NULL;
        if (errors) *errors = NULL;
        return D3DXERR_INVALIDDATA;
    }
    return D3DXAssembleShader((const char*)d, n, defines, include, flags, shader, errors);
}

// ---------------------------------------------------------------- FVF -> declaration
HRESULT WINAPI D3DXDeclaratorFromFVF(DWORD fvf, D3DVERTEXELEMENT9 decl[MAX_FVF_DECL_SIZE]) {
    int n = 0;
    WORD off = 0;
    auto add = [&](BYTE type, BYTE usage, BYTE index, WORD size) {
        decl[n++] = {0, off, type, D3DDECLMETHOD_DEFAULT, usage, index};
        off += size;
    };
    static const BYTE ftype[] = {0, D3DDECLTYPE_FLOAT1, D3DDECLTYPE_FLOAT2, D3DDECLTYPE_FLOAT3, D3DDECLTYPE_FLOAT4};
    DWORD pos = fvf & D3DFVF_POSITION_MASK;
    if (pos == D3DFVF_XYZRHW) add(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_POSITIONT, 0, 16);
    else if (pos == D3DFVF_XYZW) add(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_POSITION, 0, 16);
    else if (pos) {
        add(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0, 12);
        if (pos >= D3DFVF_XYZB1 && pos <= D3DFVF_XYZB5) {
            int betas = (pos - D3DFVF_XYZRHW) / 2;  // XYZB1 = 6 ... XYZB5 = 14
            BYTE idx = (fvf & D3DFVF_LASTBETA_UBYTE4) ? D3DDECLTYPE_UBYTE4 : (fvf & D3DFVF_LASTBETA_D3DCOLOR) ? D3DDECLTYPE_D3DCOLOR : 0;
            int weights = idx ? betas - 1 : betas;
            if (weights > 4) return D3DERR_INVALIDCALL;
            if (weights) add(ftype[weights], D3DDECLUSAGE_BLENDWEIGHT, 0, (WORD)(4 * weights));
            if (idx) add(idx, D3DDECLUSAGE_BLENDINDICES, 0, 4);
        }
    }
    if (fvf & D3DFVF_NORMAL) add(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_NORMAL, 0, 12);
    if (fvf & D3DFVF_PSIZE) add(D3DDECLTYPE_FLOAT1, D3DDECLUSAGE_PSIZE, 0, 4);
    if (fvf & D3DFVF_DIFFUSE) add(D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, 0, 4);
    if (fvf & D3DFVF_SPECULAR) add(D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, 1, 4);
    int tex = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    if (tex > 8) return D3DERR_INVALIDCALL;
    for (int i = 0; i < tex; i++) {
        static const int dims[] = {2, 3, 4, 1};
        int d = dims[(fvf >> (16 + 2 * i)) & 3];
        add(ftype[d], D3DDECLUSAGE_TEXCOORD, (BYTE)i, (WORD)(4 * d));
    }
    decl[n] = D3DDECL_END();
    return S_OK;
}
