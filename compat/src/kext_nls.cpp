// kext package: national language support - code page info, locale names and data, wide comparison,
// mapping and character types, the W date/time formats. Compiled with the game's flags: never write `long`.
// Rules: compat/ff_api_kext.h. Test: tests/run_kext_test.sh.
#include "kext_internal.h"

// ================================================================= code pages
BOOL IsValidCodePage(UINT cp) {
    if (cp <= 3) return FALSE; // CP_ACP, CP_OEMCP, CP_MACCP, CP_THREAD_ACP are not code pages
    WCHAR w[4];
    return MultiByteToWideChar(cp, 0, "\xA4", 1, w, 4) == 1; // fails when iconv does not know the code page
}
BOOL GetCPInfo(UINT cp, LPCPINFO info) {
    UINT c = cp == CP_OEMCP ? GetOEMCP() : cp <= 3 ? GetACP() : cp;
    if (!info || !IsValidCodePage(c)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    memset(info, 0, sizeof *info);
    info->DefaultChar[0] = '?';
    static const BYTE sjis[] = { 0x81, 0x9F, 0xE0, 0xFC }, dbcs[] = { 0x81, 0xFE };
    switch (c) {
    case 932: info->MaxCharSize = 2; memcpy(info->LeadByte, sjis, sizeof sjis); break;
    case 936: case 949: case 950: info->MaxCharSize = 2; memcpy(info->LeadByte, dbcs, sizeof dbcs); break;
    case CP_UTF8: info->MaxCharSize = 4; break;
    default: info->MaxCharSize = 1; break;
    }
    return TRUE;
}

// ================================================================= locales
struct Loc {
    LCID lcid;
    const char *name, *lang, *country, *engLang, *engCountry, *abbrev;
    UINT acp, oemcp;
    const char *decimal, *thousand, *list;
};
static const Loc kInvariant = { 0x007F, "", "iv", "IV", "Invariant Language", "Invariant Country", "IVL", 1252, 437, ".", ",", "," };
static const Loc kLocales[] = {
    { 0x0409, "en-US", "en", "US", "English", "United States", "ENU", 1252, 437, ".", ",", "," },
    { 0x0412, "ko-KR", "ko", "KR", "Korean", "Korea", "KOR", 949, 949, ".", ",", "," },
    { 0x0411, "ja-JP", "ja", "JP", "Japanese", "Japan", "JPN", 932, 932, ".", ",", "," },
    { 0x0804, "zh-CN", "zh", "CN", "Chinese", "China", "CHS", 936, 936, ".", ",", "," },
    { 0x0404, "zh-TW", "zh", "TW", "Chinese", "Taiwan", "CHT", 950, 950, ".", ",", "," },
    { 0x0407, "de-DE", "de", "DE", "German", "Germany", "DEU", 1252, 850, ",", ".", ";" },
    { 0x040C, "fr-FR", "fr", "FR", "French", "France", "FRA", 1252, 850, ",", " ", ";" },
    { 0x0C0A, "es-ES", "es", "ES", "Spanish", "Spain", "ESN", 1252, 850, ",", ".", ";" },
    { 0x0410, "it-IT", "it", "IT", "Italian", "Italy", "ITA", 1252, 850, ",", ".", ";" },
    { 0x0416, "pt-BR", "pt", "BR", "Portuguese", "Brazil", "PTB", 1252, 850, ",", ".", ";" },
    { 0x0419, "ru-RU", "ru", "RU", "Russian", "Russia", "RUS", 1251, 866, ",", " ", ";" },
    { 0x0415, "pl-PL", "pl", "PL", "Polish", "Poland", "PLK", 1250, 852, ",", " ", ";" },
    { 0x041E, "th-TH", "th", "TH", "Thai", "Thailand", "THA", 874, 874, ".", ",", "," },
    { 0x042A, "vi-VN", "vi", "VN", "Vietnamese", "Vietnam", "VIT", 1258, 1258, ",", ".", ";" },
    { 0x041F, "tr-TR", "tr", "TR", "Turkish", "Turkey", "TRK", 1254, 857, ",", ".", ";" },
    { 0x0421, "id-ID", "id", "ID", "Indonesian", "Indonesia", "IND", 1252, 850, ",", ".", ";" },
};
static const Loc* byLcid(LCID lcid, bool exact) {
    if (lcid == LOCALE_USER_DEFAULT || lcid == LOCALE_SYSTEM_DEFAULT || lcid == LOCALE_NEUTRAL) lcid = GetUserDefaultLCID();
    if ((lcid & 0xFFFF) == LOCALE_INVARIANT) return &kInvariant;
    for (const Loc& l : kLocales) if (l.lcid == (lcid & 0xFFFF)) return &l;
    if (!exact) for (const Loc& l : kLocales) if ((l.lcid & 0x3FF) == (lcid & 0x3FF)) return &l; // same primary language
    return NULL;
}
static const Loc* byName(LPCWSTR name) {
    if (!name) return byLcid(LOCALE_USER_DEFAULT, false);
    std::string n = ff_kx_u8(name);
    if (n.empty()) return &kInvariant;
    if (n == "!x-sys-default-locale") return byLcid(LOCALE_SYSTEM_DEFAULT, false);
    for (const Loc& l : kLocales) if (strcasecmp(l.name, n.c_str()) == 0) return &l;
    for (const Loc& l : kLocales) if (strcasecmp(l.lang, n.c_str()) == 0) return &l; // neutral name ("de")
    return NULL;
}
static int putW(const std::wstring& s, LPWSTR buf, int n) { // chars including the terminator
    int need = (int)s.size() + 1;
    if (n == 0) return need;
    if (!buf || n < need) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    wmemcpy(buf, s.c_str(), (size_t)need);
    return need;
}
static int localeInfo(const Loc* l, LCTYPE type, LPWSTR buf, int n) {
    if (!l || n < 0) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    bool asNumber = (type & LOCALE_RETURN_NUMBER) != 0;
    type &= ~(LCTYPE)(LOCALE_NOUSEROVERRIDE | LOCALE_USE_CP_ACP | LOCALE_RETURN_NUMBER);
    std::string s;
    DWORD num = 0;
    bool isNum = false;
    char tmp[16];
    switch (type) {
    case LOCALE_ILANGUAGE: num = l->lcid; isNum = true; snprintf(tmp, sizeof tmp, "%04x", num); s = tmp; break;
    case LOCALE_SNAME: s = l->name; break;
    case LOCALE_SISO639LANGNAME: s = l->lang; break;
    case LOCALE_SISO3166CTRYNAME: s = l->country; break;
    case LOCALE_SENGLISHLANGUAGENAME: s = l->engLang; break;
    case LOCALE_SENGLISHCOUNTRYNAME: s = l->engCountry; break;
    case LOCALE_SABBREVLANGNAME: s = l->abbrev; break;
    case LOCALE_IDEFAULTANSICODEPAGE: num = l->acp; isNum = true; s = std::to_string(num); break;
    case LOCALE_IDEFAULTCODEPAGE: num = l->oemcp; isNum = true; s = std::to_string(num); break;
    case LOCALE_SDECIMAL: s = l->decimal; break;
    case LOCALE_STHOUSAND: s = l->thousand; break;
    case LOCALE_SGROUPING: s = "3;0"; break;
    case LOCALE_SLIST: s = l->list; break;
    default: SetLastError(ERROR_INVALID_FLAGS); return 0;
    }
    if (!asNumber) return putW(ff_kx_w(s.c_str()), buf, n);
    if (!isNum) { SetLastError(ERROR_INVALID_FLAGS); return 0; }
    const int need = (int)((sizeof(DWORD) + sizeof(WCHAR) - 1) / sizeof(WCHAR)); // the DWORD itself, in WCHARs
    if (n == 0) return need;
    if (!buf || n < need) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    memcpy(buf, &num, sizeof num);
    return need;
}
int GetLocaleInfoW(LCID lcid, LCTYPE type, LPWSTR buf, int n) { return localeInfo(byLcid(lcid, false), type, buf, n); }
int GetLocaleInfoEx(LPCWSTR name, LCTYPE type, LPWSTR buf, int n) { return localeInfo(byName(name), type, buf, n); }
BOOL IsValidLocale(LCID lcid, DWORD) { return byLcid(lcid, true) != NULL && lcid != LOCALE_USER_DEFAULT && lcid != LOCALE_SYSTEM_DEFAULT; }
BOOL EnumSystemLocalesW(LOCALE_ENUMPROCW proc, DWORD) {
    if (!proc) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    for (const Loc& l : kLocales) {
        WCHAR id[16];
        swprintf(id, 16, L"%08X", l.lcid);
        if (!proc(id)) break;
    }
    return TRUE;
}
LCID GetThreadLocale(void) { return GetUserDefaultLCID(); }
LANGID GetUserDefaultUILanguage(void) { return GetUserDefaultLangID(); }
LANGID GetSystemDefaultUILanguage(void) { return GetUserDefaultLangID(); }

// ================================================================= comparison and mapping
static locale_t utf8() {
    static locale_t l = [] {
        locale_t x = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", (locale_t)0);
        return x ? x : newlocale(LC_CTYPE_MASK, "UTF-8", (locale_t)0);
    }();
    return l;
}
static wchar_t lowerW(wchar_t c) { return (wchar_t)towlower_l((wint_t)c, utf8()); }
static wchar_t upperW(wchar_t c) { return (wchar_t)towupper_l((wint_t)c, utf8()); }
static wchar_t halfW(wchar_t c) { return c >= 0xFF01 && c <= 0xFF5E ? (wchar_t)(c - 0xFEE0) : c == 0x3000 ? L' ' : c; }
static wchar_t fullW(wchar_t c) { return c >= 0x21 && c <= 0x7E ? (wchar_t)(c + 0xFEE0) : c == L' ' ? (wchar_t)0x3000 : c; }
static wchar_t hiraganaW(wchar_t c) { return c >= 0x30A1 && c <= 0x30F6 ? (wchar_t)(c - 0x60) : c; }
static wchar_t katakanaW(wchar_t c) { return c >= 0x3041 && c <= 0x3096 ? (wchar_t)(c + 0x60) : c; }

static std::wstring normalized(DWORD flags, const WCHAR* s, int n) {
    std::wstring o;
    size_t len = n < 0 ? wcslen(s) : (size_t)n;
    for (size_t i = 0; i < len; i++) {
        wchar_t c = s[i];
        if ((flags & NORM_IGNORESYMBOLS) && (iswpunct_l((wint_t)c, utf8()) || iswspace_l((wint_t)c, utf8()))) continue;
        if (flags & NORM_IGNOREWIDTH) c = halfW(c);
        if (flags & NORM_IGNOREKANATYPE) c = hiraganaW(c);
        if (flags & (NORM_IGNORECASE | LINGUISTIC_IGNORECASE)) c = lowerW(c);
        o += c;
    }
    return o;
}
static int naturalCompare(const std::wstring& a, const std::wstring& b) { // digit runs compare by value
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (iswdigit(a[i]) && iswdigit(b[j])) {
            size_t si = i, sj = j;
            while (si < a.size() && a[si] == L'0') si++;
            while (sj < b.size() && b[sj] == L'0') sj++;
            size_t ei = si, ej = sj;
            while (ei < a.size() && iswdigit(a[ei])) ei++;
            while (ej < b.size() && iswdigit(b[ej])) ej++;
            if (ei - si != ej - sj) return ei - si < ej - sj ? -1 : 1;
            int r = a.compare(si, ei - si, b, sj, ej - sj);
            if (r) return r;
            i = ei;
            j = ej;
        } else {
            if (a[i] != b[j]) return a[i] < b[j] ? -1 : 1;
            i++;
            j++;
        }
    }
    return i < a.size() ? 1 : j < b.size() ? -1 : 0;
}
static int compareW(DWORD flags, const WCHAR* a, int na, const WCHAR* b, int nb) {
    if (!a || !b) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    std::wstring x = normalized(flags, a, na), y = normalized(flags, b, nb);
    int r = (flags & SORT_DIGITSASNUMBERS) ? naturalCompare(x, y) : x.compare(y);
    return r < 0 ? CSTR_LESS_THAN : r > 0 ? CSTR_GREATER_THAN : CSTR_EQUAL;
}
int CompareStringW(LCID, DWORD flags, PCNZWCH a, int na, PCNZWCH b, int nb) { return compareW(flags, a, na, b, nb); }
int CompareStringEx(LPCWSTR, DWORD flags, LPCWCH a, int na, LPCWCH b, int nb, LPNLSVERSIONINFO, LPVOID, LPARAM) {
    return compareW(flags, a, na, b, nb);
}
int lstrcmpW(LPCWSTR a, LPCWSTR b) { return compareW(0, a ? a : L"", -1, b ? b : L"", -1) - 2; }

static int lcmap(DWORD flags, const WCHAR* src, int ns, WCHAR* dst, int nd) {
    if (!src || ns == 0 || nd < 0 || (nd && !dst)) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    size_t len = ns < 0 ? wcslen(src) + 1 : (size_t)ns; // -1: the terminator is mapped and counted too
    if (flags & LCMAP_SORTKEY) {
        // Each code point as three bytes 1..255 (base 255, +1): strcmp/memcmp order = code point order, no
        // zero byte before the terminator. NORM_IGNORECASE etc. fold first. nd counts bytes.
        std::wstring s = normalized(flags, src, ns < 0 ? -1 : ns);
        std::string key;
        for (wchar_t c : s) {
            uint32_t v = (uint32_t)c;
            key += (char)(1 + v / (255 * 255));
            key += (char)(1 + v / 255 % 255);
            key += (char)(1 + v % 255);
        }
        key += '\0';
        if (nd == 0) return (int)key.size();
        if ((int)key.size() > nd) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
        memcpy(dst, key.data(), key.size());
        return (int)key.size();
    }
    std::wstring out;
    bool wordStart = true;
    for (size_t i = 0; i < len; i++) {
        wchar_t c = src[i];
        if ((flags & LCMAP_TITLECASE) == LCMAP_TITLECASE) c = wordStart ? upperW(c) : lowerW(c);
        else if (flags & LCMAP_LOWERCASE) c = lowerW(c);
        else if (flags & LCMAP_UPPERCASE) c = upperW(c);
        wordStart = !iswalnum_l((wint_t)src[i], utf8());
        if (flags & LCMAP_HIRAGANA) c = hiraganaW(c);
        if (flags & LCMAP_KATAKANA) c = katakanaW(c);
        if (flags & LCMAP_HALFWIDTH) c = halfW(c);
        if (flags & LCMAP_FULLWIDTH) c = fullW(c);
        if (flags & LCMAP_BYTEREV) c = (wchar_t)(((uint32_t)c & ~0xFFFFu) | (((uint32_t)c & 0xFF) << 8) | (((uint32_t)c >> 8) & 0xFF));
        out += c;
    }
    if (nd == 0) return (int)out.size();
    if ((int)out.size() > nd) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    wmemcpy(dst, out.data(), out.size());
    return (int)out.size();
}
int LCMapStringW(LCID, DWORD flags, LPCWSTR src, int ns, LPWSTR dst, int nd) { return lcmap(flags, src, ns, dst, nd); }
int LCMapStringEx(LPCWSTR, DWORD flags, LPCWSTR src, int ns, LPWSTR dst, int nd, LPNLSVERSIONINFO, LPVOID, LPARAM) {
    return lcmap(flags, src, ns, dst, nd);
}

// ================================================================= character types
static WORD ctype1(wchar_t c) {
    locale_t L = utf8();
    wint_t w = (wint_t)c;
    WORD t = 0;
    if (iswupper_l(w, L)) t |= C1_UPPER;
    if (iswlower_l(w, L)) t |= C1_LOWER;
    if (iswdigit_l(w, L)) t |= C1_DIGIT;
    if (iswspace_l(w, L)) t |= C1_SPACE;
    if (iswpunct_l(w, L)) t |= C1_PUNCT;
    if (iswcntrl_l(w, L)) t |= C1_CNTRL;
    if (c == L' ' || c == L'\t' || c == 0xA0 || c == 0x3000) t |= C1_BLANK;
    if (iswxdigit_l(w, L)) t |= C1_XDIGIT;
    if (iswalpha_l(w, L)) t |= C1_ALPHA;
    if (t || iswprint_l(w, L)) t |= C1_DEFINED;
    return t;
}
static WORD ctype2(wchar_t c) {
    if (iswdigit(c)) return C2_EUROPENUMBER;
    if (c >= 0x0590 && c <= 0x08FF) return C2_RIGHTTOLEFT; // Hebrew, Arabic, Syriac, Thaana, ...
    if (iswalpha_l((wint_t)c, utf8())) return C2_LEFTTORIGHT;
    if (c == L'\n' || c == L'\r') return C2_BLOCKSEPARATOR;
    if (c == L'\t') return C2_SEGMENTSEPARATOR;
    if (iswspace_l((wint_t)c, utf8())) return C2_WHITESPACE;
    if (c == L'+' || c == L'-') return C2_EUROPESEPARATOR;
    if (c == L'#' || c == L'$' || c == L'%') return C2_EUROPETERMINATOR;
    if (c == L',' || c == L'.' || c == L':' || c == L'/') return C2_COMMONSEPARATOR;
    if (iswpunct_l((wint_t)c, utf8())) return C2_OTHERNEUTRAL;
    return C2_NOTAPPLICABLE;
}
static WORD ctype3(wchar_t c) {
    uint32_t u = (uint32_t)c;
    WORD t = 0;
    bool alpha = iswalpha_l((wint_t)c, utf8());
    if (alpha) t |= C3_ALPHA;
    if (u >= 0x0300 && u <= 0x036F) t |= C3_NONSPACING | C3_DIACRITIC;
    if (u >= 0x3041 && u <= 0x309F) t |= C3_HIRAGANA | C3_FULLWIDTH;
    if (u >= 0x30A0 && u <= 0x30FF) t |= C3_KATAKANA | C3_FULLWIDTH;
    if (u >= 0xFF66 && u <= 0xFF9F) t |= C3_KATAKANA | C3_HALFWIDTH;
    if ((u >= 0x4E00 && u <= 0x9FFF) || (u >= 0x3400 && u <= 0x4DBF) || (u >= 0xF900 && u <= 0xFAFF) || (u >= 0x20000 && u <= 0x2FFFF))
        t |= C3_IDEOGRAPH | C3_FULLWIDTH;
    if ((u >= 0xAC00 && u <= 0xD7A3) || (u >= 0xFF01 && u <= 0xFF5E) || u == 0x3000) t |= C3_FULLWIDTH;
    if ((u >= 0x20 && u <= 0x7E) || (u >= 0xFF61 && u <= 0xFFDC)) t |= C3_HALFWIDTH;
    if (!alpha && iswpunct_l((wint_t)c, utf8())) t |= C3_SYMBOL;
    if (u >= 0xD800 && u <= 0xDBFF) t |= C3_HIGHSURROGATE;
    if (u >= 0xDC00 && u <= 0xDFFF) t |= C3_LOWSURROGATE;
    return t;
}
static WORD (*ctypeFn(DWORD type))(wchar_t) {
    return type == CT_CTYPE1 ? ctype1 : type == CT_CTYPE2 ? ctype2 : type == CT_CTYPE3 ? ctype3 : NULL;
}
BOOL GetStringTypeW(DWORD type, LPCWCH src, int n, LPWORD out) {
    WORD (*fn)(wchar_t) = ctypeFn(type);
    if (!fn || !src || !out || n == 0) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    size_t len = n < 0 ? wcslen(src) + 1 : (size_t)n;
    for (size_t i = 0; i < len; i++) out[i] = fn(src[i]);
    return TRUE;
}
BOOL GetStringTypeExA(LCID lcid, DWORD type, LPCSTR src, int n, LPWORD out) {
    WORD (*fn)(wchar_t) = ctypeFn(type);
    if (!fn || !src || !out || n == 0) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    const Loc* l = byLcid(lcid, false);
    UINT cp = l && lcid != LOCALE_USER_DEFAULT && lcid != LOCALE_SYSTEM_DEFAULT ? l->acp : GetACP();
    size_t len = n < 0 ? strlen(src) + 1 : (size_t)n;
    for (size_t i = 0; i < len;) {
        int k = IsDBCSLeadByteEx(cp, (BYTE)src[i]) && i + 1 < len ? 2 : 1;
        WCHAR w = 0;
        MultiByteToWideChar(cp, 0, src + i, k, &w, 1);
        WORD t = fn(w);
        for (int j = 0; j < k; j++) out[i++] = t; // both bytes of a double-byte character get its type
    }
    return TRUE;
}

// ================================================================= W date/time formats (the kernel's A versions)
int GetDateFormatW(LCID lcid, DWORD flags, const SYSTEMTIME* st, LPCWSTR fmt, LPWSTR out, int n) {
    std::string f = ff_kx_u8(fmt);
    char a[256];
    if (!GetDateFormat(lcid, flags, st, fmt ? f.c_str() : NULL, a, sizeof a)) return 0;
    return putW(ff_kx_w(a), out, n);
}
int GetTimeFormatW(LCID lcid, DWORD flags, const SYSTEMTIME* st, LPCWSTR fmt, LPWSTR out, int n) {
    std::string f = ff_kx_u8(fmt);
    char a[256];
    if (!GetTimeFormat(lcid, flags, st, fmt ? f.c_str() : NULL, a, sizeof a)) return 0;
    return putW(ff_kx_w(a), out, n);
}
