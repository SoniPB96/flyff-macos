// The subset of MFC the FlyFF client uses: utility classes only (strings, geometry, collections,
// files, time). The game draws its own UI, so no MFC windowing is implemented.
// ponytail: CString is single-byte. DBCS code pages (Korean/Japanese/Chinese) would need lead-byte
// aware Find/MakeLower/Trim like MFC's _mbs* calls; add when a CJK client is wanted.
#pragma once

// ------------------------------------------------------------------ diagnostics / RTTI macros
void FFTrace(const char* fmt, ...);
#define TRACE(...) ((void)0)
#define TRACE0(s) ((void)0)
#define TRACE1(s, a) ((void)0)
#define TRACE2(s, a, b) ((void)0)
#define TRACE3(s, a, b, c) ((void)0)
#define ASSERT(x) ((void)0)
#define ASSERT_VALID(x) ((void)0)
#define VERIFY(x) ((void)(x))
#define UNUSED_ALWAYS(x) (void)(x)
#define UNUSED(x) (void)(x)
#define _ASSERT(x) ((void)0)
#define _ASSERTE(x) ((void)0)
#define DEBUG_NEW new
#define THIS_FILE __FILE__
#define DECLARE_DYNAMIC(c)
#define DECLARE_DYNCREATE(c)
#define DECLARE_SERIAL(c)
#define IMPLEMENT_DYNAMIC(c, b)
#define IMPLEMENT_DYNCREATE(c, b)
#define IMPLEMENT_SERIAL(c, b, s)
#define DECLARE_MESSAGE_MAP()
#define afx_msg
#define AFX_DATA
#define AFX_EXT_CLASS
#define AFX_NOVTABLE

struct __POSITION {};
typedef __POSITION* POSITION;
#define BEFORE_START_POSITION ((POSITION)(intptr_t)-1)

class CObject {
public:
    virtual ~CObject() {}
};

// ------------------------------------------------------------------ CString
class CString {
    char* m_p;
    int m_len, m_cap; // m_cap == 0 -> m_p is the shared empty buffer
    static char* Nil() { static char nil[1] = {0}; return nil; }
    void Reserve(int n, bool keep) {
        if (n <= m_cap) return;
        int cap = n < 15 ? 15 : (n > m_cap * 2 ? n : m_cap * 2);
        char* p = (char*)malloc((size_t)cap + 1);
        if (keep && m_len) memcpy(p, m_p, (size_t)m_len);
        p[keep ? m_len : 0] = 0;
        if (m_cap) free(m_p);
        m_p = p; m_cap = cap;
        if (!keep) m_len = 0;
    }
    void Assign(const char* s, int n) {
        if (n <= 0) { Empty(); return; }
        if (s >= m_p && s <= m_p + m_len) { CString t; t.Assign2(s, n); Swap(t); return; } // aliasing
        Assign2(s, n);
    }
    void Assign2(const char* s, int n) { Reserve(n, false); memcpy(m_p, s, (size_t)n); m_p[n] = 0; m_len = n; }
    void Append(const char* s, int n) {
        if (n <= 0) return;
        if (s >= m_p && s <= m_p + m_len) { CString t(s, n); Append(t.m_p, t.m_len); return; }
        Reserve(m_len + n, true); memcpy(m_p + m_len, s, (size_t)n); m_len += n; m_p[m_len] = 0;
    }
    void Swap(CString& o) { std::swap(m_p, o.m_p); std::swap(m_len, o.m_len); std::swap(m_cap, o.m_cap); }
    static int SLen(const char* s) { return s ? (int)strlen(s) : 0; }

public:
    CString() : m_p(Nil()), m_len(0), m_cap(0) {}
    CString(const CString& o) : m_p(Nil()), m_len(0), m_cap(0) { Assign2(o.m_p, o.m_len); }
    CString(const char* s) : m_p(Nil()), m_len(0), m_cap(0) { Assign(s, SLen(s)); }
    CString(const char* s, int n) : m_p(Nil()), m_len(0), m_cap(0) { Assign(s, n); }
    CString(const unsigned char* s) : m_p(Nil()), m_len(0), m_cap(0) { Assign((const char*)s, SLen((const char*)s)); }
    CString(const wchar_t* ws);
    CString(char ch, int repeat = 1) : m_p(Nil()), m_len(0), m_cap(0) {
        if (repeat > 0) { Reserve(repeat, false); memset(m_p, ch, (size_t)repeat); m_p[repeat] = 0; m_len = repeat; }
    }
    ~CString() { if (m_cap) free(m_p); }

    CString& operator=(const CString& o) { if (this != &o) Assign(o.m_p, o.m_len); return *this; }
    CString& operator=(const char* s) { Assign(s, SLen(s)); return *this; }
    CString& operator=(const unsigned char* s) { return operator=((const char*)s); }
    CString& operator=(char ch) { Assign(&ch, 1); return *this; }
    CString& operator=(const wchar_t* ws) { CString t(ws); Swap(t); return *this; }

    operator const char*() const { return m_p; }
    typedef const char* PCXSTR;
    typedef char* PXSTR;
    const char* GetString() const { return m_p; }
    int GetLength() const { return m_len; }
    BOOL IsEmpty() const { return m_len == 0; }
    void Empty() { if (m_cap) free(m_p); m_p = Nil(); m_len = m_cap = 0; }
    char GetAt(int i) const { return m_p[i]; }
    char operator[](int i) const { return m_p[i]; }
    void SetAt(int i, char ch) { if (i >= 0 && i < m_len) m_p[i] = ch; }

    CString& operator+=(const CString& o) { Append(o.m_p, o.m_len); return *this; }
    CString& operator+=(const char* s) { Append(s, SLen(s)); return *this; }
    CString& operator+=(char ch) { Append(&ch, 1); return *this; }
    friend CString operator+(const CString& a, const CString& b) { CString r(a); r += b; return r; }
    friend CString operator+(const CString& a, const char* b) { CString r(a); r += b; return r; }
    friend CString operator+(const char* a, const CString& b) { CString r(a); r += b; return r; }
    friend CString operator+(const CString& a, char b) { CString r(a); r += b; return r; }
    friend CString operator+(char a, const CString& b) { CString r(a, 1); r += b; return r; }

    int Compare(const char* s) const { return strcmp(m_p, s ? s : ""); }
    int CompareNoCase(const char* s) const { return strcasecmp(m_p, s ? s : ""); }
    int Collate(const char* s) const { return strcoll(m_p, s ? s : ""); }
#define FF_CSTR_CMP(op)                                                                              \
    friend bool operator op(const CString& a, const CString& b) { return strcmp(a.m_p, b.m_p) op 0; } \
    friend bool operator op(const CString& a, const char* b) { return a.Compare(b) op 0; }           \
    friend bool operator op(const char* a, const CString& b) { return 0 op b.Compare(a); }
    FF_CSTR_CMP(==) FF_CSTR_CMP(!=) FF_CSTR_CMP(<) FF_CSTR_CMP(>) FF_CSTR_CMP(<=) FF_CSTR_CMP(>=)
#undef FF_CSTR_CMP

    CString Mid(int first) const { return Mid(first, m_len - first); }
    CString Mid(int first, int count) const {
        if (first < 0) first = 0;
        if (count < 0) count = 0;
        if (first > m_len) return CString();
        if (first + count > m_len) count = m_len - first;
        return CString(m_p + first, count);
    }
    CString Left(int n) const { return Mid(0, n); }
    CString Right(int n) const { if (n < 0) n = 0; return n >= m_len ? *this : CString(m_p + m_len - n, n); }
    CString SpanIncluding(const char* set) const { return Left((int)strspn(m_p, set)); }
    CString SpanExcluding(const char* set) const { return Left((int)strcspn(m_p, set)); }

    void MakeUpper() { for (int i = 0; i < m_len; i++) m_p[i] = (char)toupper((unsigned char)m_p[i]); }
    void MakeLower() { for (int i = 0; i < m_len; i++) m_p[i] = (char)tolower((unsigned char)m_p[i]); }
    void MakeReverse() { std::reverse(m_p, m_p + m_len); }

    void TrimRight() { while (m_len && isspace((unsigned char)m_p[m_len - 1])) m_len--; if (m_cap) m_p[m_len] = 0; }
    void TrimLeft() { int i = 0; while (i < m_len && isspace((unsigned char)m_p[i])) i++; Delete(0, i); }
    void TrimRight(char c) { while (m_len && m_p[m_len - 1] == c) m_len--; if (m_cap) m_p[m_len] = 0; }
    void TrimLeft(char c) { int i = 0; while (i < m_len && m_p[i] == c) i++; Delete(0, i); }
    void TrimRight(const char* set) { while (m_len && strchr(set, m_p[m_len - 1])) m_len--; if (m_cap) m_p[m_len] = 0; }
    void TrimLeft(const char* set) { int i = 0; while (i < m_len && strchr(set, m_p[i])) i++; Delete(0, i); }
    void Trim() { TrimRight(); TrimLeft(); }

    int Find(char ch, int start = 0) const {
        if (start < 0 || start >= m_len) return -1;
        const char* p = strchr(m_p + start, ch); return p ? (int)(p - m_p) : -1;
    }
    int Find(const char* sub, int start = 0) const {
        if (!sub || start < 0 || start > m_len) return -1;
        const char* p = strstr(m_p + start, sub); return p ? (int)(p - m_p) : -1;
    }
    int ReverseFind(char ch) const { const char* p = strrchr(m_p, ch); return p ? (int)(p - m_p) : -1; }
    int FindOneOf(const char* set) const { const char* p = strpbrk(m_p, set); return p ? (int)(p - m_p) : -1; }

    int Delete(int index, int count = 1) {
        if (index < 0) index = 0;
        if (count > 0 && index < m_len) {
            if (index + count > m_len) count = m_len - index;
            memmove(m_p + index, m_p + index + count, (size_t)(m_len - index - count) + 1);
            m_len -= count;
        }
        return m_len;
    }
    int Insert(int index, const char* s) {
        if (index < 0) index = 0;
        if (index > m_len) index = m_len;
        CString t(m_p, index); t += s; t.Append(m_p + index, m_len - index); Swap(t); return m_len;
    }
    int Insert(int index, char ch) { char b[2] = {ch, 0}; return Insert(index, b); }
    int Remove(char ch) {
        int j = 0;
        for (int i = 0; i < m_len; i++) if (m_p[i] != ch) m_p[j++] = m_p[i];
        int removed = m_len - j; m_len = j; if (m_cap) m_p[j] = 0; return removed;
    }
    int Replace(char from, char to) {
        int n = 0;
        for (int i = 0; i < m_len; i++) if (m_p[i] == from) { m_p[i] = to; n++; }
        return n;
    }
    int Replace(const char* from, const char* to) {
        int fl = SLen(from), n = 0;
        if (!fl) return 0;
        CString r; const char* s = m_p;
        for (const char* hit; (hit = strstr(s, from)); s = hit + fl, n++) { r.Append(s, (int)(hit - s)); r += to; }
        if (n) { r += s; Swap(r); }
        return n;
    }

    void FormatV(const char* fmt, va_list ap);
    void Format(const char* fmt, ...) { va_list ap; va_start(ap, fmt); FormatV(fmt, ap); va_end(ap); }
    void AppendFormat(const char* fmt, ...) {
        CString t; va_list ap; va_start(ap, fmt); t.FormatV(fmt, ap); va_end(ap); *this += t;
    }
    BOOL LoadString(UINT id);

    // MFC contract: GetBuffer keeps the content, guarantees room for minLen chars; length is fixed up
    // by ReleaseBuffer.
    char* GetBuffer(int minLen = 0) { Reserve(minLen > m_len ? minLen : m_len, true); if (!m_cap) Reserve(1, true); return m_p; }
    char* GetBufferSetLength(int n) { GetBuffer(n); m_len = n; m_p[n] = 0; return m_p; }
    void ReleaseBuffer(int n = -1) { if (!m_cap) return; if (n < 0) { m_p[m_cap] = 0; n = (int)strlen(m_p); } m_len = n; m_p[n] = 0; }
    char* LockBuffer() { return GetBuffer(0); }
    void UnlockBuffer() {}
    void FreeExtra() {}
};

// ------------------------------------------------------------------ CSize / CPoint / CRect
class CSize;
class CPoint;
class CRect;

class CSize : public SIZE {
public:
    CSize() { cx = cy = 0; }
    CSize(int x, int y) { cx = x; cy = y; }
    CSize(SIZE s) { cx = s.cx; cy = s.cy; }
    CSize(POINT p) { cx = p.x; cy = p.y; }
    CSize(DWORD dw) { cx = (short)LOWORD(dw); cy = (short)HIWORD(dw); }
    BOOL operator==(SIZE s) const { return cx == s.cx && cy == s.cy; }
    BOOL operator!=(SIZE s) const { return !(*this == s); }
    void operator+=(SIZE s) { cx += s.cx; cy += s.cy; }
    void operator-=(SIZE s) { cx -= s.cx; cy -= s.cy; }
    void SetSize(int x, int y) { cx = x; cy = y; }
    CSize operator+(SIZE s) const { return CSize(cx + s.cx, cy + s.cy); }
    CSize operator-(SIZE s) const { return CSize(cx - s.cx, cy - s.cy); }
    CSize operator-() const { return CSize(-cx, -cy); }
    inline CPoint operator+(POINT p) const;
    inline CPoint operator-(POINT p) const;
};

class CPoint : public POINT {
public:
    CPoint() { x = y = 0; }
    CPoint(int ix, int iy) { x = ix; y = iy; }
    CPoint(POINT p) { x = p.x; y = p.y; }
    CPoint(SIZE s) { x = s.cx; y = s.cy; }
    CPoint(LPARAM lp) { x = (short)LOWORD(lp); y = (short)HIWORD(lp); }
    void Offset(int dx, int dy) { x += dx; y += dy; }
    void Offset(POINT p) { x += p.x; y += p.y; }
    void Offset(SIZE s) { x += s.cx; y += s.cy; }
    void SetPoint(int ix, int iy) { x = ix; y = iy; }
    BOOL operator==(POINT p) const { return x == p.x && y == p.y; }
    BOOL operator!=(POINT p) const { return !(*this == p); }
    void operator+=(SIZE s) { x += s.cx; y += s.cy; }
    void operator-=(SIZE s) { x -= s.cx; y -= s.cy; }
    void operator+=(POINT p) { x += p.x; y += p.y; }
    void operator-=(POINT p) { x -= p.x; y -= p.y; }
    CPoint operator+(SIZE s) const { return CPoint(x + s.cx, y + s.cy); }
    CPoint operator-(SIZE s) const { return CPoint(x - s.cx, y - s.cy); }
    CPoint operator-() const { return CPoint(-x, -y); }
    CPoint operator+(POINT p) const { return CPoint(x + p.x, y + p.y); }
    CSize operator-(POINT p) const { return CSize(x - p.x, y - p.y); }
    inline CRect operator+(const RECT* r) const;
    inline CRect operator-(const RECT* r) const;
};
inline CPoint CSize::operator+(POINT p) const { return CPoint(cx + p.x, cy + p.y); }
inline CPoint CSize::operator-(POINT p) const { return CPoint(cx - p.x, cy - p.y); }

class CRect : public RECT {
public:
    CRect() { left = top = right = bottom = 0; }
    CRect(int l, int t, int r, int b) { left = l; top = t; right = r; bottom = b; }
    CRect(const RECT& r) { left = r.left; top = r.top; right = r.right; bottom = r.bottom; }
    CRect(const RECT* r) { left = r->left; top = r->top; right = r->right; bottom = r->bottom; }
    CRect(POINT p, SIZE s) { left = p.x; top = p.y; right = p.x + s.cx; bottom = p.y + s.cy; }
    CRect(POINT tl, POINT br) { left = tl.x; top = tl.y; right = br.x; bottom = br.y; }
    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
    CSize Size() const { return CSize(right - left, bottom - top); }
    CPoint& TopLeft() { return *((CPoint*)this); }
    CPoint& BottomRight() { return *((CPoint*)this + 1); }
    const CPoint& TopLeft() const { return *((const CPoint*)this); }
    const CPoint& BottomRight() const { return *((const CPoint*)this + 1); }
    CPoint CenterPoint() const { return CPoint((left + right) / 2, (top + bottom) / 2); }
    operator RECT*() { return this; }
    operator const RECT*() const { return this; }
    BOOL IsRectEmpty() const { return right <= left || bottom <= top; }
    BOOL IsRectNull() const { return left == 0 && right == 0 && top == 0 && bottom == 0; }
    BOOL PtInRect(POINT p) const { return p.x >= left && p.x < right && p.y >= top && p.y < bottom; }
    void SetRect(int l, int t, int r, int b) { left = l; top = t; right = r; bottom = b; }
    void SetRect(POINT tl, POINT br) { SetRect(tl.x, tl.y, br.x, br.y); }
    void SetRectEmpty() { left = top = right = bottom = 0; }
    void CopyRect(const RECT* r) { *(RECT*)this = *r; }
    BOOL EqualRect(const RECT* r) const { return left == r->left && top == r->top && right == r->right && bottom == r->bottom; }
    void InflateRect(int x, int y) { left -= x; top -= y; right += x; bottom += y; }
    void InflateRect(SIZE s) { InflateRect(s.cx, s.cy); }
    void InflateRect(const RECT* r) { left -= r->left; top -= r->top; right += r->right; bottom += r->bottom; }
    void InflateRect(int l, int t, int r, int b) { left -= l; top -= t; right += r; bottom += b; }
    void DeflateRect(int x, int y) { InflateRect(-x, -y); }
    void DeflateRect(SIZE s) { InflateRect(-s.cx, -s.cy); }
    void DeflateRect(const RECT* r) { left += r->left; top += r->top; right -= r->right; bottom -= r->bottom; }
    void DeflateRect(int l, int t, int r, int b) { left += l; top += t; right -= r; bottom -= b; }
    void OffsetRect(int x, int y) { left += x; right += x; top += y; bottom += y; }
    void OffsetRect(POINT p) { OffsetRect(p.x, p.y); }
    void OffsetRect(SIZE s) { OffsetRect(s.cx, s.cy); }
    void MoveToX(int x) { right = Width() + x; left = x; }
    void MoveToY(int y) { bottom = Height() + y; top = y; }
    void MoveToXY(int x, int y) { MoveToX(x); MoveToY(y); }
    void MoveToXY(POINT p) { MoveToXY(p.x, p.y); }
    void NormalizeRect() { if (left > right) std::swap(left, right); if (top > bottom) std::swap(top, bottom); }
    BOOL IntersectRect(const RECT* a, const RECT* b) {
        left = max(a->left, b->left); top = max(a->top, b->top);
        right = min(a->right, b->right); bottom = min(a->bottom, b->bottom);
        if (IsRectEmpty()) { SetRectEmpty(); return FALSE; }
        return TRUE;
    }
    BOOL UnionRect(const RECT* a, const RECT* b) {
        CRect ra(a), rb(b);
        if (ra.IsRectEmpty()) { *this = rb; return !rb.IsRectEmpty(); }
        if (rb.IsRectEmpty()) { *this = ra; return TRUE; }
        left = min(a->left, b->left); top = min(a->top, b->top);
        right = max(a->right, b->right); bottom = max(a->bottom, b->bottom);
        return TRUE;
    }
    void operator=(const RECT& r) { CopyRect(&r); }
    BOOL operator==(const RECT& r) const { return EqualRect(&r); }
    BOOL operator!=(const RECT& r) const { return !EqualRect(&r); }
    void operator+=(POINT p) { OffsetRect(p.x, p.y); }
    void operator+=(SIZE s) { OffsetRect(s.cx, s.cy); }
    void operator+=(const RECT* r) { InflateRect(r); }
    void operator-=(POINT p) { OffsetRect(-p.x, -p.y); }
    void operator-=(SIZE s) { OffsetRect(-s.cx, -s.cy); }
    void operator-=(const RECT* r) { DeflateRect(r); }
    void operator&=(const RECT& r) { CRect t(*this); IntersectRect(&t, &r); }
    void operator|=(const RECT& r) { CRect t(*this); UnionRect(&t, &r); }
    CRect operator+(POINT p) const { CRect r(*this); r.OffsetRect(p.x, p.y); return r; }
    CRect operator-(POINT p) const { CRect r(*this); r.OffsetRect(-p.x, -p.y); return r; }
    CRect operator+(SIZE s) const { CRect r(*this); r.OffsetRect(s.cx, s.cy); return r; }
    CRect operator-(SIZE s) const { CRect r(*this); r.OffsetRect(-s.cx, -s.cy); return r; }
    CRect operator+(const RECT* p) const { CRect r(*this); r.InflateRect(p); return r; }
    CRect operator-(const RECT* p) const { CRect r(*this); r.DeflateRect(p); return r; }
    CRect operator&(const RECT& o) const { CRect r; r.IntersectRect(this, &o); return r; }
    CRect operator|(const RECT& o) const { CRect r; r.UnionRect(this, &o); return r; }
};
inline CRect CPoint::operator+(const RECT* r) const { return CRect(r) + *this; }
inline CRect CPoint::operator-(const RECT* r) const { return CRect(r) - *this; }

// ------------------------------------------------------------------ CArray family (over std::vector)
template <class TYPE, class ARG_TYPE = const TYPE&>
class CArray : public CObject {
protected:
    std::vector<TYPE> m_v;

public:
    int GetSize() const { return (int)m_v.size(); }
    int GetCount() const { return (int)m_v.size(); }
    int GetUpperBound() const { return (int)m_v.size() - 1; }
    BOOL IsEmpty() const { return m_v.empty(); }
    void SetSize(int n, int growBy = -1) { m_v.resize((size_t)(n < 0 ? 0 : n)); }
    void FreeExtra() {}
    void RemoveAll() { m_v.clear(); }
    TYPE GetAt(int i) const { return m_v[(size_t)i]; }
    TYPE& ElementAt(int i) { return m_v[(size_t)i]; }
    void SetAt(int i, ARG_TYPE e) { m_v[(size_t)i] = e; }
    void SetAtGrow(int i, ARG_TYPE e) { if (i >= (int)m_v.size()) m_v.resize((size_t)i + 1); m_v[(size_t)i] = e; }
    const TYPE* GetData() const { return m_v.empty() ? NULL : &m_v[0]; }
    TYPE* GetData() { return m_v.empty() ? NULL : &m_v[0]; }
    int Add(ARG_TYPE e) { m_v.push_back(e); return (int)m_v.size() - 1; }
    int Append(const CArray& src) { int n = GetSize(); m_v.insert(m_v.end(), src.m_v.begin(), src.m_v.end()); return n; }
    void Copy(const CArray& src) { m_v = src.m_v; }
    TYPE operator[](int i) const { return m_v[(size_t)i]; }
    TYPE& operator[](int i) { return m_v[(size_t)i]; }
    void InsertAt(int i, ARG_TYPE e, int count = 1) {
        if (i > (int)m_v.size()) m_v.resize((size_t)i);
        m_v.insert(m_v.begin() + i, (size_t)count, e);
    }
    void InsertAt(int i, CArray* src) { m_v.insert(m_v.begin() + i, src->m_v.begin(), src->m_v.end()); }
    void RemoveAt(int i, int count = 1) { m_v.erase(m_v.begin() + i, m_v.begin() + i + count); }
};
typedef CArray<void*, void*> CPtrArray;
typedef CArray<CObject*, CObject*> CObArray;
typedef CArray<DWORD, DWORD> CDWordArray;
typedef CArray<UINT, UINT> CUIntArray;
typedef CArray<WORD, WORD> CWordArray;
typedef CArray<BYTE, BYTE> CByteArray;
typedef CArray<CString, const char*> CStringArray;
template <class BASE, class TYPE>
class CTypedPtrArray : public BASE {
public:
    TYPE GetAt(int i) const { return (TYPE)BASE::GetAt(i); }
    TYPE& ElementAt(int i) { return (TYPE&)BASE::ElementAt(i); }
    TYPE operator[](int i) const { return (TYPE)BASE::GetAt(i); }
    TYPE& operator[](int i) { return (TYPE&)BASE::ElementAt(i); }
};

// ------------------------------------------------------------------ CList family
template <class TYPE, class ARG_TYPE = const TYPE&>
class CList : public CObject {
protected:
    struct Node { Node *next, *prev; TYPE data; Node(ARG_TYPE d) : next(NULL), prev(NULL), data(d) {} };
    Node *m_head, *m_tail;
    int m_count;
    void Unlink(Node* n) {
        (n->prev ? n->prev->next : m_head) = n->next;
        (n->next ? n->next->prev : m_tail) = n->prev;
        delete n; m_count--;
    }

public:
    CList(int = 10) : m_head(NULL), m_tail(NULL), m_count(0) {}
    ~CList() { RemoveAll(); }
    CList(const CList&) = delete;
    int GetCount() const { return m_count; }
    int GetSize() const { return m_count; }
    BOOL IsEmpty() const { return m_count == 0; }
    TYPE& GetHead() { return m_head->data; }
    TYPE& GetTail() { return m_tail->data; }
    TYPE GetHead() const { return m_head->data; }
    TYPE GetTail() const { return m_tail->data; }
    TYPE RemoveHead() { TYPE d = m_head->data; Unlink(m_head); return d; }
    TYPE RemoveTail() { TYPE d = m_tail->data; Unlink(m_tail); return d; }
    POSITION AddHead(ARG_TYPE e) {
        Node* n = new Node(e); n->next = m_head;
        (m_head ? m_head->prev : m_tail) = n; m_head = n; m_count++; return (POSITION)n;
    }
    POSITION AddTail(ARG_TYPE e) {
        Node* n = new Node(e); n->prev = m_tail;
        (m_tail ? m_tail->next : m_head) = n; m_tail = n; m_count++; return (POSITION)n;
    }
    void RemoveAll() { while (m_head) Unlink(m_head); }
    POSITION GetHeadPosition() const { return (POSITION)m_head; }
    POSITION GetTailPosition() const { return (POSITION)m_tail; }
    TYPE& GetNext(POSITION& pos) { Node* n = (Node*)pos; pos = (POSITION)n->next; return n->data; }
    TYPE GetNext(POSITION& pos) const { Node* n = (Node*)pos; pos = (POSITION)n->next; return n->data; }
    TYPE& GetPrev(POSITION& pos) { Node* n = (Node*)pos; pos = (POSITION)n->prev; return n->data; }
    TYPE GetPrev(POSITION& pos) const { Node* n = (Node*)pos; pos = (POSITION)n->prev; return n->data; }
    TYPE& GetAt(POSITION pos) { return ((Node*)pos)->data; }
    TYPE GetAt(POSITION pos) const { return ((Node*)pos)->data; }
    void SetAt(POSITION pos, ARG_TYPE e) { ((Node*)pos)->data = e; }
    void RemoveAt(POSITION pos) { Unlink((Node*)pos); }
    POSITION InsertBefore(POSITION pos, ARG_TYPE e) {
        if (!pos) return AddHead(e);
        Node *at = (Node*)pos, *n = new Node(e);
        n->prev = at->prev; n->next = at;
        (at->prev ? at->prev->next : m_head) = n; at->prev = n; m_count++; return (POSITION)n;
    }
    POSITION InsertAfter(POSITION pos, ARG_TYPE e) {
        if (!pos) return AddTail(e);
        Node *at = (Node*)pos, *n = new Node(e);
        n->next = at->next; n->prev = at;
        (at->next ? at->next->prev : m_tail) = n; at->next = n; m_count++; return (POSITION)n;
    }
    POSITION Find(ARG_TYPE v, POSITION startAfter = NULL) const {
        for (Node* n = startAfter ? ((Node*)startAfter)->next : m_head; n; n = n->next)
            if (n->data == v) return (POSITION)n;
        return NULL;
    }
    POSITION FindIndex(int i) const {
        if (i < 0 || i >= m_count) return NULL;
        Node* n = m_head; while (i--) n = n->next; return (POSITION)n;
    }
};
typedef CList<void*, void*> CPtrList;
typedef CList<CObject*, CObject*> CObList;
typedef CList<CString, const char*> CStringList;
template <class BASE, class TYPE>
class CTypedPtrList : public BASE {
public:
    TYPE& GetHead() { return (TYPE&)BASE::GetHead(); }
    TYPE& GetTail() { return (TYPE&)BASE::GetTail(); }
    TYPE RemoveHead() { return (TYPE)BASE::RemoveHead(); }
    TYPE RemoveTail() { return (TYPE)BASE::RemoveTail(); }
    TYPE& GetNext(POSITION& p) { return (TYPE&)BASE::GetNext(p); }
    TYPE& GetPrev(POSITION& p) { return (TYPE&)BASE::GetPrev(p); }
    TYPE& GetAt(POSITION p) { return (TYPE&)BASE::GetAt(p); }
};

// ------------------------------------------------------------------ CMap family
// Same bucket layout, hash functions and insertion order as MFC, so iteration order matches Windows.
template <class KEY> inline UINT FFHashKey(KEY key) { return (UINT)((uintptr_t)key >> 4); }
inline UINT FFHashKey(const char* key) { UINT h = 0; while (*key) h = (h << 5) + h + (UINT)(unsigned char)*key++; return h; }
inline UINT FFHashKey(const CString& key) { return FFHashKey((const char*)key); }
template <class A, class B> inline bool FFKeyEq(const A& a, const B& b) { return a == b; }

template <class KEY, class ARG_KEY, class VALUE, class ARG_VALUE>
class CMap : public CObject {
protected:
    struct Assoc { Assoc* next; UINT hash; KEY key; VALUE value; Assoc(ARG_KEY k) : next(NULL), hash(0), key(k), value() {} };
    Assoc** m_table;
    UINT m_size;
    int m_count;
    Assoc* FindAssoc(ARG_KEY key, UINT& bucket, UINT& hash) const {
        hash = FFHashKey(key); bucket = hash % m_size;
        if (!m_table) return NULL;
        for (Assoc* a = m_table[bucket]; a; a = a->next) if (a->hash == hash && FFKeyEq(a->key, key)) return a;
        return NULL;
    }

public:
    CMap(int = 10) : m_table(NULL), m_size(17), m_count(0) {}
    ~CMap() { RemoveAll(); }
    CMap(const CMap&) = delete;
    int GetCount() const { return m_count; }
    int GetSize() const { return m_count; }
    BOOL IsEmpty() const { return m_count == 0; }
    UINT GetHashTableSize() const { return m_size; }
    void InitHashTable(UINT n, BOOL alloc = TRUE) {
        RemoveAll(); m_size = n ? n : 17;
        if (alloc) m_table = (Assoc**)calloc(m_size, sizeof(Assoc*));
    }
    BOOL Lookup(ARG_KEY key, VALUE& value) const {
        UINT b, h; Assoc* a = FindAssoc(key, b, h);
        if (!a) return FALSE;
        value = a->value; return TRUE;
    }
    VALUE& operator[](ARG_KEY key) {
        UINT b, h; Assoc* a = FindAssoc(key, b, h);
        if (!a) {
            if (!m_table) m_table = (Assoc**)calloc(m_size, sizeof(Assoc*));
            a = new Assoc(key); a->hash = h; a->next = m_table[b]; m_table[b] = a; m_count++;
        }
        return a->value;
    }
    void SetAt(ARG_KEY key, ARG_VALUE value) { (*this)[key] = value; }
    BOOL RemoveKey(ARG_KEY key) {
        if (!m_table) return FALSE;
        UINT h = FFHashKey(key);
        for (Assoc** pp = &m_table[h % m_size]; *pp; pp = &(*pp)->next)
            if ((*pp)->hash == h && FFKeyEq((*pp)->key, key)) { Assoc* a = *pp; *pp = a->next; delete a; m_count--; return TRUE; }
        return FALSE;
    }
    void RemoveAll() {
        if (m_table) {
            for (UINT i = 0; i < m_size; i++)
                for (Assoc* a = m_table[i]; a;) { Assoc* n = a->next; delete a; a = n; }
            free(m_table); m_table = NULL;
        }
        m_count = 0;
    }
    POSITION GetStartPosition() const { return m_count ? BEFORE_START_POSITION : NULL; }
    void GetNextAssoc(POSITION& pos, KEY& key, VALUE& value) const {
        Assoc* a = (Assoc*)pos;
        if (pos == BEFORE_START_POSITION) {
            a = NULL;
            for (UINT i = 0; i < m_size && !a; i++) a = m_table[i];
        }
        Assoc* next = a->next;
        for (UINT i = a->hash % m_size + 1; !next && i < m_size; i++) next = m_table[i];
        pos = (POSITION)next; key = a->key; value = a->value;
    }
};
typedef CMap<CString, const char*, void*, void*> CMapStringToPtr;
typedef CMap<CString, const char*, CObject*, CObject*> CMapStringToOb;
typedef CMap<CString, const char*, CString, const char*> CMapStringToString;
typedef CMap<WORD, WORD, void*, void*> CMapWordToPtr;
typedef CMap<void*, void*, void*, void*> CMapPtrToPtr;
typedef CMap<void*, void*, WORD, WORD> CMapPtrToWord;

// ------------------------------------------------------------------ CTime / CTimeSpan
class CTimeSpan {
    int64_t m_span;

public:
    CTimeSpan() : m_span(0) {}
    CTimeSpan(int64_t t) : m_span(t) {}
    CTimeSpan(int days, int hours, int mins, int secs) : m_span(secs + 60 * (mins + 60 * (hours + (int64_t)24 * days))) {}
    int64_t GetDays() const { return m_span / 86400; }
    int64_t GetTotalHours() const { return m_span / 3600; }
    int GetHours() const { return (int)(GetTotalHours() - GetDays() * 24); }
    int64_t GetTotalMinutes() const { return m_span / 60; }
    int GetMinutes() const { return (int)(GetTotalMinutes() - GetTotalHours() * 60); }
    int64_t GetTotalSeconds() const { return m_span; }
    int GetSeconds() const { return (int)(m_span - GetTotalMinutes() * 60); }
    int64_t GetTimeSpan() const { return m_span; }
    CTimeSpan operator+(CTimeSpan s) const { return CTimeSpan(m_span + s.m_span); }
    CTimeSpan operator-(CTimeSpan s) const { return CTimeSpan(m_span - s.m_span); }
    CTimeSpan& operator+=(CTimeSpan s) { m_span += s.m_span; return *this; }
    CTimeSpan& operator-=(CTimeSpan s) { m_span -= s.m_span; return *this; }
    bool operator==(CTimeSpan s) const { return m_span == s.m_span; }
    bool operator!=(CTimeSpan s) const { return m_span != s.m_span; }
    bool operator<(CTimeSpan s) const { return m_span < s.m_span; }
    bool operator>(CTimeSpan s) const { return m_span > s.m_span; }
    bool operator<=(CTimeSpan s) const { return m_span <= s.m_span; }
    bool operator>=(CTimeSpan s) const { return m_span >= s.m_span; }
    CString Format(const char* fmt) const;
};

class CTime {
    time_t m_time;

public:
    CTime() : m_time(0) {}
    CTime(time_t t) : m_time(t) {}
    CTime(int y, int mo, int d, int h, int mi, int s, int dst = -1);
    CTime(const SYSTEMTIME& st, int dst = -1);
    CTime(const FILETIME& ft, int dst = -1);
    static CTime GetCurrentTime() { return CTime(::time(NULL)); }
    time_t GetTime() const { return m_time; }
    struct tm* GetLocalTm(struct tm* out = NULL) const;
    struct tm* GetGmtTm(struct tm* out = NULL) const;
    int GetYear() const;
    int GetMonth() const;
    int GetDay() const;
    int GetHour() const;
    int GetMinute() const;
    int GetSecond() const;
    int GetDayOfWeek() const; // 1 = Sunday
    BOOL GetAsSystemTime(SYSTEMTIME& st) const;
    CTimeSpan operator-(CTime t) const { return CTimeSpan((int64_t)m_time - (int64_t)t.m_time); }
    CTime operator-(CTimeSpan s) const { return CTime((time_t)(m_time - s.GetTimeSpan())); }
    CTime operator+(CTimeSpan s) const { return CTime((time_t)(m_time + s.GetTimeSpan())); }
    CTime& operator+=(CTimeSpan s) { m_time += (time_t)s.GetTimeSpan(); return *this; }
    CTime& operator-=(CTimeSpan s) { m_time -= (time_t)s.GetTimeSpan(); return *this; }
    CTime& operator=(time_t t) { m_time = t; return *this; }
    bool operator==(CTime t) const { return m_time == t.m_time; }
    bool operator!=(CTime t) const { return m_time != t.m_time; }
    bool operator<(CTime t) const { return m_time < t.m_time; }
    bool operator>(CTime t) const { return m_time > t.m_time; }
    bool operator<=(CTime t) const { return m_time <= t.m_time; }
    bool operator>=(CTime t) const { return m_time >= t.m_time; }
    CString Format(const char* fmt) const;
    CString FormatGmt(const char* fmt) const;
};

// ------------------------------------------------------------------ CFile
class CFileException : public CObject {
public:
    int m_cause;
    CFileException(int cause = 0) : m_cause(cause) {}
    BOOL GetErrorMessage(char* buf, UINT max, UINT* = NULL) { if (max) buf[0] = 0; return FALSE; }
    void Delete() { delete this; }
};
typedef CFileException CException;

class CFile : public CObject {
public:
    enum OpenFlags {
        modeRead = 0x0000, modeWrite = 0x0001, modeReadWrite = 0x0002,
        shareCompat = 0x0000, shareExclusive = 0x0010, shareDenyWrite = 0x0020, shareDenyRead = 0x0030, shareDenyNone = 0x0040,
        modeNoInherit = 0x0080, modeCreate = 0x1000, modeNoTruncate = 0x2000, typeText = 0x4000, typeBinary = 0x8000
    };
    enum SeekPosition { begin = 0, current = 1, end = 2 };
    enum { hFileNull = -1 };
    FILE* m_fp;
    UINT_PTR m_hFile; // non-zero while open (MFC code tests it against hFileNull)
    CString m_strFileName;

    CFile() : m_fp(NULL), m_hFile((UINT_PTR)hFileNull) {}
    CFile(const char* name, UINT flags) : m_fp(NULL), m_hFile((UINT_PTR)hFileNull) { Open(name, flags); }
    virtual ~CFile() { Close(); }
    virtual BOOL Open(const char* name, UINT flags, CFileException* = NULL);
    virtual void Close();
    virtual UINT Read(void* buf, UINT n);
    virtual void Write(const void* buf, UINT n);
    virtual LONG Seek(LONG off, UINT from);
    virtual DWORD GetLength() const;
    virtual DWORD GetPosition() const;
    virtual void Flush();
    DWORD SeekToEnd() { return (DWORD)Seek(0, end); }
    void SeekToBegin() { Seek(0, begin); }
    CString GetFileName() const { return m_strFileName; }
    CString GetFilePath() const { return m_strFileName; }
    static void Remove(const char* name);
    static void Rename(const char* from, const char* to);
    static BOOL GetStatus(const char* name, struct CFileStatus& status);
};
struct CFileStatus {
    CTime m_ctime, m_mtime, m_atime;
    int64_t m_size;
    BYTE m_attribute;
    char m_szFullName[MAX_PATH];
};

class CStdioFile : public CFile {
public:
    CStdioFile() {}
    CStdioFile(const char* name, UINT flags) : CFile(name, flags) {}
    virtual BOOL ReadString(CString& line);
    virtual char* ReadString(char* buf, UINT max);
    virtual void WriteString(const char* s);
};

// ------------------------------------------------------------------ misc
class CCriticalSection {
public:
    CRITICAL_SECTION m_sect;
    CCriticalSection();
    ~CCriticalSection();
    BOOL Lock();
    BOOL Lock(DWORD) { return Lock(); }
    BOOL Unlock();
};

int AfxMessageBox(const char* text, UINT type = 0, UINT helpId = 0);

// MFC window classes that only appear as unused members in the game's headers.
class CWnd : public CObject { public: HWND m_hWnd; CWnd() : m_hWnd(NULL) {} virtual ~CWnd() {} };
class CEdit : public CWnd {};

// ------------------------------------------------------------------ CWinThread / AfxBeginThread (user2 package: compat/src/user2_win.cpp)
// On the port's threads (CreateThread). MFC behaviour: AfxBeginThread starts the thread suspended, sets the priority
// and resumes it unless CREATE_SUSPENDED; when the thread ends and m_bAutoDelete is TRUE (the default), the object is
// deleted and m_hThread closed. A derived class without a thread function runs InitInstance() and then Run().
// ponytail: no CRuntimeClass overload (RUNTIME_CLASS/DECLARE_DYNCREATE are empty here) and no per-thread message
// queue - the base Run() just returns ExitInstance(). SuspendThread only holds a thread that has not started yet.
#ifndef FF_HAVE_CWINTHREAD
#define FF_HAVE_CWINTHREAD
typedef UINT (*AFX_THREADPROC)(LPVOID);
class CWinThread : public CObject {
public:
    CWinThread();
    CWinThread(AFX_THREADPROC pfnThreadProc, LPVOID pParam);
    virtual ~CWinThread();
    BOOL CreateThread(DWORD dwCreateFlags = 0, UINT nStackSize = 0, LPSECURITY_ATTRIBUTES lpSecurityAttrs = NULL);
    operator HANDLE() const { return m_hThread; }
    int GetThreadPriority();
    BOOL SetThreadPriority(int nPriority);
    DWORD SuspendThread();
    DWORD ResumeThread();
    virtual BOOL InitInstance();
    virtual int Run();
    virtual int ExitInstance();
    virtual void Delete();

    BOOL m_bAutoDelete;
    HANDLE m_hThread;
    DWORD m_nThreadID;
    LPVOID m_pThreadParams;
    AFX_THREADPROC m_pfnThreadProc;
private:
    int m_nFFPriority;
};
CWinThread* AfxBeginThread(AFX_THREADPROC pfnThreadProc, LPVOID pParam, int nPriority = THREAD_PRIORITY_NORMAL,
                           UINT nStackSize = 0, DWORD dwCreateFlags = 0, LPSECURITY_ATTRIBUTES lpSecurityAttrs = NULL);
void AfxEndThread(UINT nExitCode, BOOL bDelete = TRUE);   // from inside the thread: ends it (deletes per m_bAutoDelete)
#endif

// MFC replaces winbase.h's GetCurrentTime() macro with this inline, so it coexists with CTime::GetCurrentTime().
inline DWORD GetCurrentTime() { return GetTickCount(); }

// ------------------------------------------------------------------ COleDateTime / COleDateTimeSpan
// OLE automation date: days since 1899-12-30 as a double. Only the members the game uses.
class COleDateTimeSpan {
public:
    double m_span; // days
    COleDateTimeSpan() : m_span(0) {}
    COleDateTimeSpan(double days) : m_span(days) {}
    COleDateTimeSpan(int days, int hours, int mins, int secs) { SetDateTimeSpan(days, hours, mins, secs); }
    void SetDateTimeSpan(int days, int hours, int mins, int secs) { m_span = days + hours / 24.0 + mins / 1440.0 + secs / 86400.0; }
    double GetTotalDays() const { return m_span; }
    double GetTotalHours() const { return m_span * 24; }
    double GetTotalMinutes() const { return m_span * 1440; }
    double GetTotalSeconds() const { return m_span * 86400; }
    int GetDays() const { return (int)m_span; }
    int GetHours() const { return (int)((int64_t)(m_span * 24) % 24); }
    int GetMinutes() const { return (int)((int64_t)(m_span * 1440) % 60); }
    int GetSeconds() const { return (int)((int64_t)(m_span * 86400 + (m_span < 0 ? -0.5 : 0.5)) % 60); }
    COleDateTimeSpan operator+(const COleDateTimeSpan& o) const { return COleDateTimeSpan(m_span + o.m_span); }
    COleDateTimeSpan operator-(const COleDateTimeSpan& o) const { return COleDateTimeSpan(m_span - o.m_span); }
    bool operator==(const COleDateTimeSpan& o) const { return m_span == o.m_span; }
    bool operator<(const COleDateTimeSpan& o) const { return m_span < o.m_span; }
    bool operator>(const COleDateTimeSpan& o) const { return m_span > o.m_span; }
};
class COleDateTime {
public:
    double m_dt;
    COleDateTime() : m_dt(0) {}
    COleDateTime(time_t t) { *this = t; }
    COleDateTime(int y, int mo, int d, int h, int mi, int s) { SetDateTime(y, mo, d, h, mi, s); }
    static COleDateTime GetCurrentTime() { return COleDateTime(::time(NULL)); }
    COleDateTime& operator=(time_t t); // local time, like MFC
    int SetDateTime(int y, int mo, int d, int h, int mi, int s);
    int SetDate(int y, int mo, int d) { return SetDateTime(y, mo, d, 0, 0, 0); }
    void GetParts(int& y, int& mo, int& d, int& h, int& mi, int& s) const;
    int GetYear() const { int y, mo, d, h, mi, s; GetParts(y, mo, d, h, mi, s); return y; }
    int GetMonth() const { int y, mo, d, h, mi, s; GetParts(y, mo, d, h, mi, s); return mo; }
    int GetDay() const { int y, mo, d, h, mi, s; GetParts(y, mo, d, h, mi, s); return d; }
    int GetHour() const { int y, mo, d, h, mi, s; GetParts(y, mo, d, h, mi, s); return h; }
    int GetMinute() const { int y, mo, d, h, mi, s; GetParts(y, mo, d, h, mi, s); return mi; }
    int GetSecond() const { int y, mo, d, h, mi, s; GetParts(y, mo, d, h, mi, s); return s; }
    CString Format(const char* fmt = NULL) const; // NULL: date and time in the C locale's default form
    COleDateTimeSpan operator-(const COleDateTime& o) const { return COleDateTimeSpan(m_dt - o.m_dt); }
    COleDateTime operator+(const COleDateTimeSpan& s) const { COleDateTime r; r.m_dt = m_dt + s.m_span; return r; }
    COleDateTime operator-(const COleDateTimeSpan& s) const { COleDateTime r; r.m_dt = m_dt - s.m_span; return r; }
    bool operator==(const COleDateTime& o) const { return m_dt == o.m_dt; }
    bool operator!=(const COleDateTime& o) const { return m_dt != o.m_dt; }
    bool operator<(const COleDateTime& o) const { return m_dt < o.m_dt; }
    bool operator>(const COleDateTime& o) const { return m_dt > o.m_dt; }
    bool operator<=(const COleDateTime& o) const { return m_dt <= o.m_dt; }
    bool operator>=(const COleDateTime& o) const { return m_dt >= o.m_dt; }
};

// Copies the iSubString-th field (0-based) of a chSep-separated string; FALSE when there is no such field.
BOOL AfxExtractSubString(CString& rString, const char* lpszFullString, int iSubString, char chSep = '\n');
