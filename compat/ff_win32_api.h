// Win32 constants, structures and functions the client calls. Grown from compiler diagnostics:
// only what the game actually references is declared here.
#pragma once

// ================================================================= CRT (MSVC names)
#define _stricmp strcasecmp
#define stricmp strcasecmp
#define strcmpi strcasecmp
#define _strcmpi strcasecmp
#define _strnicmp strncasecmp
#define strnicmp strncasecmp
#define _snprintf snprintf
#define _vsnprintf vsnprintf
#define _strdup strdup
#define _unlink unlink
#define _getcwd getcwd
#define _chdir chdir
#define _access access
#define _fileno fileno
#define _isnan isnan
#define _finite isfinite
#define _hypot hypot
#define _alloca alloca
#define _atoi64 atoll
#define _stat stat
#define _fstat fstat
#define _open open
#define _close close
#define _read read
#define _write write
#define _lseek lseek
#define _O_RDONLY O_RDONLY
#define _O_BINARY 0
#define O_BINARY 0
#define _MAX_INT INT_MAX
char* _strlwr(char* s);
char* _strupr(char* s);
char* _strrev(char* s);
char* _itoa(int v, char* buf, int radix);
char* _ltoa(int v, char* buf, int radix);
char* _ultoa(unsigned v, char* buf, int radix);
char* _i64toa(int64_t v, char* buf, int radix);
char* _ui64toa(uint64_t v, char* buf, int radix);
char* _strtime(char* buf);
char* _strdate(char* buf);
int _mkdir(const char* path);
int _rmdir(const char* path);
void _splitpath(const char* path, char* drive, char* dir, char* fname, char* ext);
void _makepath(char* path, const char* drive, const char* dir, const char* fname, const char* ext);
char* _fullpath(char* abs, const char* rel, size_t max);
int _filelength(int fd);
int _kbhit();
int _getch();
#define strlwr _strlwr
#define strupr _strupr
#define strrev _strrev
#define itoa _itoa
#define ltoa _ltoa
#define ultoa _ultoa
#define mkdir_win _mkdir
#define _rotl(v, s) ((unsigned)(((unsigned)(v) << (s)) | ((unsigned)(v) >> (32 - (s)))))
#define _rotr(v, s) ((unsigned)(((unsigned)(v) >> (s)) | ((unsigned)(v) << (32 - (s)))))

struct _finddata_t {
    unsigned attrib;
    time_t time_create, time_access, time_write;
    unsigned size;
    char name[260];
};
#define _A_NORMAL 0x00
#define _A_RDONLY 0x01
#define _A_HIDDEN 0x02
#define _A_SYSTEM 0x04
#define _A_SUBDIR 0x10
#define _A_ARCH 0x20
intptr_t _findfirst(const char* pattern, struct _finddata_t* out);
int _findnext(intptr_t h, struct _finddata_t* out);
int _findclose(intptr_t h);

uintptr_t _beginthread(void (*fn)(void*), unsigned stack, void* arg);
uintptr_t _beginthreadex(void* sec, unsigned stack, unsigned (*fn)(void*), void* arg, unsigned flags, unsigned* id);
void _endthread();
void _endthreadex(unsigned code);

// tchar.h (MBCS build: TCHAR == char)
#define _tcscpy strcpy
#define _tcsncpy strncpy
#define _tcscat strcat
#define _tcsncat strncat
#define _tcslen strlen
#define _tcscmp strcmp
#define _tcsncmp strncmp
#define _tcsicmp strcasecmp
#define _tcsnicmp strncasecmp
#define _tcschr strchr
#define _tcsrchr strrchr
#define _tcsstr strstr
#define _tcstok strtok
#define _tcsdup strdup
#define _tcslwr _strlwr
#define _tcsupr _strupr
#define _tcsftime strftime
#define _tcstol strtol
#define _tcstoul strtoul
#define _tcstod strtod
#define _stprintf sprintf
#define _sntprintf snprintf
#define _vstprintf vsprintf
#define _vsntprintf vsnprintf
#define _stscanf sscanf
#define _tprintf printf
#define _ftprintf fprintf
#define _ttoi atoi
#define _ttol atol
#define _ttoi64 atoll
#define _tfopen fopen
#define _fgetts fgets
#define _fputts fputs
#define _tsplitpath _splitpath
#define _tmakepath _makepath
#define _tfullpath _fullpath
#define _tgetcwd getcwd
#define _tchdir chdir
#define _tmkdir _mkdir
#define _taccess access
#define _tremove remove
#define _trename rename
#define _tunlink unlink
#define _istdigit(c) isdigit((unsigned char)(c))
#define _istalpha(c) isalpha((unsigned char)(c))
#define _istalnum(c) isalnum((unsigned char)(c))
#define _istspace(c) isspace((unsigned char)(c))
#define _istupper(c) isupper((unsigned char)(c))
#define _istlower(c) islower((unsigned char)(c))
#define _totupper(c) toupper((unsigned char)(c))
#define _totlower(c) tolower((unsigned char)(c))
#define _tcsinc(p) ((char*)CharNext(p))
#define _tcsdec(start, p) ((char*)CharPrev(start, p))
#define _tclen(p) (IsDBCSLeadByte((BYTE)*(p)) ? 2 : 1)
#define _tcsclen(p) strlen(p)
#define _tWinMain WinMain
#define _tmain main

// CRT debug heap: no-ops
#define _CRTDBG_ALLOC_MEM_DF 0x01
#define _CRTDBG_LEAK_CHECK_DF 0x20
#define _CRTDBG_REPORT_FLAG -1
#define _CRT_WARN 0
#define _CRT_ERROR 1
#define _CRT_ASSERT 2
#define _CrtSetDbgFlag(f) (0)
#define _CrtSetReportMode(t, m) (0)
#define _CrtDumpMemoryLeaks() (0)
#define _CrtCheckMemory() (1)
#define _CrtSetBreakAlloc(n) (0)
#define _CrtIsValidHeapPointer(p) (1)
#define _CrtDbgBreak() ((void)0)
#define _RPT0(t, m) ((void)0)
#define _RPT1(t, m, a) ((void)0)

// ================================================================= strings / code pages
#define CP_ACP 0
#define CP_OEMCP 1
#define CP_UTF8 65001
#define MB_PRECOMPOSED 0x01
int lstrlen(const char* s);
char* lstrcpy(char* d, const char* s);
char* lstrcpyn(char* d, const char* s, int max);
char* lstrcat(char* d, const char* s);
int lstrcmp(const char* a, const char* b);
int lstrcmpi(const char* a, const char* b);
#define lstrlenA lstrlen
#define lstrcpyA lstrcpy
#define lstrcpynA lstrcpyn
#define lstrcatA lstrcat
#define lstrcmpA lstrcmp
#define lstrcmpiA lstrcmpi
int lstrlenW(const WCHAR* s);
WCHAR* lstrcpyW(WCHAR* d, const WCHAR* s);
int wsprintf(char* buf, const char* fmt, ...);
int wvsprintf(char* buf, const char* fmt, va_list ap);
#define wsprintfA wsprintf
#define wvsprintfA wvsprintf
BOOL IsDBCSLeadByte(BYTE c);
BOOL IsDBCSLeadByteEx(UINT cp, BYTE c);
char* CharNext(const char* p);
char* CharPrev(const char* start, const char* p);
char* CharNextExA(WORD cp, const char* p, DWORD flags);
char* CharPrevExA(WORD cp, const char* start, const char* p, DWORD flags);
char* CharLower(char* s);
char* CharUpper(char* s);
DWORD CharLowerBuff(char* s, DWORD n);
DWORD CharUpperBuff(char* s, DWORD n);
int MultiByteToWideChar(UINT cp, DWORD flags, const char* src, int srcLen, WCHAR* dst, int dstLen);
int WideCharToMultiByte(UINT cp, DWORD flags, const WCHAR* src, int srcLen, char* dst, int dstLen, const char* def, BOOL* usedDef);
UINT GetACP();
UINT GetOEMCP();

// ================================================================= time
DWORD GetTickCount();
DWORD timeGetTime();
UINT timeBeginPeriod(UINT ms);
UINT timeEndPeriod(UINT ms);
BOOL QueryPerformanceCounter(LARGE_INTEGER* out);
BOOL QueryPerformanceFrequency(LARGE_INTEGER* out);
void Sleep(DWORD ms);
void GetLocalTime(SYSTEMTIME* st);
void GetSystemTime(SYSTEMTIME* st);
void GetSystemTimeAsFileTime(FILETIME* ft);
BOOL FileTimeToSystemTime(const FILETIME* ft, SYSTEMTIME* st);
BOOL SystemTimeToFileTime(const SYSTEMTIME* st, FILETIME* ft);
BOOL FileTimeToLocalFileTime(const FILETIME* in, FILETIME* out);
LONG CompareFileTime(const FILETIME* a, const FILETIME* b);

// ================================================================= errors / debug
DWORD GetLastError();
void SetLastError(DWORD e);
void OutputDebugString(const char* s);
#define OutputDebugStringA OutputDebugString
void DebugBreak();
BOOL IsDebuggerPresent();
BOOL IsBadReadPtr(const void* p, UINT_PTR n);
BOOL IsBadWritePtr(void* p, UINT_PTR n);
BOOL IsBadStringPtr(const char* p, UINT_PTR n);
BOOL IsBadCodePtr(void* p);
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_PATH_NOT_FOUND 3
#define ERROR_ACCESS_DENIED 5
#define ERROR_INVALID_HANDLE 6
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_NO_MORE_FILES 18
#define ERROR_ALREADY_EXISTS 183
#define ERROR_IO_PENDING 997
#define ERROR_INSUFFICIENT_BUFFER 122
#define ERROR_INVALID_PARAMETER 87

// ================================================================= kernel objects / threads
BOOL CloseHandle(HANDLE h);
void InitializeCriticalSection(CRITICAL_SECTION* cs);
BOOL InitializeCriticalSectionAndSpinCount(CRITICAL_SECTION* cs, DWORD spin);
void DeleteCriticalSection(CRITICAL_SECTION* cs);
void EnterCriticalSection(CRITICAL_SECTION* cs);
BOOL TryEnterCriticalSection(CRITICAL_SECTION* cs);
void LeaveCriticalSection(CRITICAL_SECTION* cs);
LONG InterlockedIncrement(LONG volatile* p);
LONG InterlockedDecrement(LONG volatile* p);
LONG InterlockedExchange(LONG volatile* p, LONG v);
LONG InterlockedExchangeAdd(LONG volatile* p, LONG v);
LONG InterlockedCompareExchange(LONG volatile* p, LONG exch, LONG cmp);
HANDLE CreateEvent(SECURITY_ATTRIBUTES* sa, BOOL manualReset, BOOL initial, const char* name);
BOOL SetEvent(HANDLE h);
BOOL ResetEvent(HANDLE h);
BOOL PulseEvent(HANDLE h);
HANDLE CreateMutex(SECURITY_ATTRIBUTES* sa, BOOL owned, const char* name);
BOOL ReleaseMutex(HANDLE h);
HANDLE CreateSemaphore(SECURITY_ATTRIBUTES* sa, LONG initial, LONG maximum, const char* name);
BOOL ReleaseSemaphore(HANDLE h, LONG count, LONG* prev);
DWORD WaitForSingleObject(HANDLE h, DWORD ms);
DWORD WaitForMultipleObjects(DWORD n, const HANDLE* h, BOOL all, DWORD ms);
HANDLE CreateThread(SECURITY_ATTRIBUTES* sa, SIZE_T stack, LPTHREAD_START_ROUTINE fn, void* arg, DWORD flags, DWORD* id);
BOOL TerminateThread(HANDLE h, DWORD code);
BOOL GetExitCodeThread(HANDLE h, DWORD* code);
void ExitThread(DWORD code);
DWORD ResumeThread(HANDLE h);
DWORD SuspendThread(HANDLE h);
BOOL SetThreadPriority(HANDLE h, int prio);
HANDLE GetCurrentThread();
DWORD GetCurrentThreadId();
HANDLE GetCurrentProcess();
DWORD GetCurrentProcessId();
BOOL TerminateProcess(HANDLE h, UINT code);
void ExitProcess(UINT code);
BOOL SetPriorityClass(HANDLE h, DWORD cls);
#define THREAD_PRIORITY_LOWEST -2
#define THREAD_PRIORITY_BELOW_NORMAL -1
#define THREAD_PRIORITY_NORMAL 0
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define THREAD_PRIORITY_HIGHEST 2
#define THREAD_PRIORITY_TIME_CRITICAL 15
#define THREAD_PRIORITY_IDLE -15
#define CREATE_SUSPENDED 0x4
#define STILL_ACTIVE 259
#define NORMAL_PRIORITY_CLASS 0x20
#define HIGH_PRIORITY_CLASS 0x80
#define IDLE_PRIORITY_CLASS 0x40
#define REALTIME_PRIORITY_CLASS 0x100

// ================================================================= memory
#define GMEM_FIXED 0x0000
#define GMEM_MOVEABLE 0x0002
#define GMEM_ZEROINIT 0x0040
#define GPTR 0x0040
#define GHND 0x0042
#define GMEM_DDESHARE 0x2000
#define GMEM_SHARE 0x2000
#define LMEM_FIXED 0
#define LMEM_ZEROINIT 0x40
#define LPTR 0x40
#define HEAP_ZERO_MEMORY 0x08
#define MEM_COMMIT 0x1000
#define MEM_RESERVE 0x2000
#define MEM_DECOMMIT 0x4000
#define MEM_RELEASE 0x8000
#define PAGE_NOACCESS 0x01
#define PAGE_READONLY 0x02
#define PAGE_READWRITE 0x04
#define PAGE_EXECUTE_READWRITE 0x40
HGLOBAL GlobalAlloc(UINT flags, SIZE_T n);
HGLOBAL GlobalReAlloc(HGLOBAL h, SIZE_T n, UINT flags);
HGLOBAL GlobalFree(HGLOBAL h);
void* GlobalLock(HGLOBAL h);
BOOL GlobalUnlock(HGLOBAL h);
SIZE_T GlobalSize(HGLOBAL h);
void GlobalMemoryStatus(MEMORYSTATUS* ms);
HLOCAL LocalAlloc(UINT flags, SIZE_T n);
HLOCAL LocalFree(HLOCAL h);
HANDLE GetProcessHeap();
HANDLE HeapCreate(DWORD opts, SIZE_T initial, SIZE_T maximum);
BOOL HeapDestroy(HANDLE heap);
void* HeapAlloc(HANDLE heap, DWORD flags, SIZE_T n);
void* HeapReAlloc(HANDLE heap, DWORD flags, void* p, SIZE_T n);
BOOL HeapFree(HANDLE heap, DWORD flags, void* p);
SIZE_T HeapSize(HANDLE heap, DWORD flags, const void* p);
void* VirtualAlloc(void* addr, SIZE_T n, DWORD type, DWORD protect);
BOOL VirtualFree(void* addr, SIZE_T n, DWORD type);

// ================================================================= files
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 0x1
#define FILE_SHARE_WRITE 0x2
#define FILE_SHARE_DELETE 0x4
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_ATTRIBUTE_READONLY 0x01
#define FILE_ATTRIBUTE_HIDDEN 0x02
#define FILE_ATTRIBUTE_SYSTEM 0x04
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_ARCHIVE 0x20
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_ATTRIBUTE_TEMPORARY 0x100
#define FILE_FLAG_OVERLAPPED 0x40000000
#define FILE_FLAG_SEQUENTIAL_SCAN 0x08000000
#define FILE_FLAG_RANDOM_ACCESS 0x10000000
#define FILE_FLAG_WRITE_THROUGH 0x80000000u
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2
#define INVALID_FILE_SIZE 0xFFFFFFFFu
#define INVALID_SET_FILE_POINTER 0xFFFFFFFFu
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#define HFILE_ERROR (-1)
HANDLE CreateFile(const char* name, DWORD access, DWORD share, SECURITY_ATTRIBUTES* sa, DWORD disp, DWORD flags, HANDLE tmpl);
#define CreateFileA CreateFile
BOOL ReadFile(HANDLE h, void* buf, DWORD n, DWORD* read, OVERLAPPED* ov);
BOOL WriteFile(HANDLE h, const void* buf, DWORD n, DWORD* written, OVERLAPPED* ov);
DWORD SetFilePointer(HANDLE h, LONG dist, LONG* distHigh, DWORD method);
DWORD GetFileSize(HANDLE h, DWORD* high);
BOOL SetEndOfFile(HANDLE h);
BOOL FlushFileBuffers(HANDLE h);
BOOL GetFileTime(HANDLE h, FILETIME* c, FILETIME* a, FILETIME* w);
BOOL SetFileTime(HANDLE h, const FILETIME* c, const FILETIME* a, const FILETIME* w);
HANDLE FindFirstFile(const char* pattern, WIN32_FIND_DATA* fd);
BOOL FindNextFile(HANDLE h, WIN32_FIND_DATA* fd);
BOOL FindClose(HANDLE h);
DWORD GetFileAttributes(const char* name);
BOOL SetFileAttributes(const char* name, DWORD attr);
BOOL DeleteFile(const char* name);
BOOL CopyFile(const char* from, const char* to, BOOL failIfExists);
BOOL MoveFile(const char* from, const char* to);
BOOL CreateDirectory(const char* path, SECURITY_ATTRIBUTES* sa);
BOOL RemoveDirectory(const char* path);
DWORD GetCurrentDirectory(DWORD n, char* buf);
BOOL SetCurrentDirectory(const char* path);
DWORD GetModuleFileName(HMODULE mod, char* buf, DWORD n);
HMODULE GetModuleHandle(const char* name);
DWORD GetFullPathName(const char* name, DWORD n, char* buf, char** filePart);
DWORD GetTempPath(DWORD n, char* buf);
UINT GetWindowsDirectory(char* buf, UINT n);
UINT GetSystemDirectory(char* buf, UINT n);
DWORD GetPrivateProfileString(const char* app, const char* key, const char* def, char* out, DWORD n, const char* file);
UINT GetPrivateProfileInt(const char* app, const char* key, int def, const char* file);
BOOL WritePrivateProfileString(const char* app, const char* key, const char* value, const char* file);
HMODULE LoadLibrary(const char* name);
BOOL FreeLibrary(HMODULE mod);
void* GetProcAddress(HMODULE mod, const char* name);

// ================================================================= COM bits
#define STDAPI HRESULT
#define STDAPI_(t) t
#define STDMETHODIMP HRESULT
#define STDMETHODIMP_(t) t
#define STDAPICALLTYPE
typedef GUID *LPGUID;
typedef GUID CLSID;
typedef const GUID *LPCGUID;
typedef CLSID *LPCLSID;
struct IStream;
typedef IStream *LPSTREAM;
#define CLSCTX_INPROC_SERVER 0x1
#define CLSCTX_ALL 0x17
#define COINIT_APARTMENTTHREADED 0x2
#define COINIT_MULTITHREADED 0x0
HRESULT CoInitialize(void* reserved);
HRESULT CoInitializeEx(void* reserved, DWORD flags);
void CoUninitialize();
HRESULT CoCreateInstance(REFCLSID clsid, IUnknown* outer, DWORD ctx, REFIID iid, void** out);
#define SAFE_RELEASE_COM(p) { if (p) { (p)->Release(); (p) = NULL; } }
#define E_UNEXPECTED ((HRESULT)0x8000FFFF)
#define E_ACCESSDENIED ((HRESULT)0x80070005)
#define E_HANDLE ((HRESULT)0x80070006)
#define E_PENDING ((HRESULT)0x8000000A)
#define HRESULT_FROM_WIN32(x) ((HRESULT)(x) <= 0 ? ((HRESULT)(x)) : ((HRESULT)(((x)&0x0000FFFF) | (7 << 16) | 0x80000000)))
#define HRESULT_CODE(hr) ((hr)&0xFFFF)

// ================================================================= GDI structures (font rendering, bitmaps)
#define LF_FACESIZE 32
#define LF_FULLFACESIZE 64
typedef struct tagLOGFONTA {
    LONG lfHeight, lfWidth, lfEscapement, lfOrientation, lfWeight;
    BYTE lfItalic, lfUnderline, lfStrikeOut, lfCharSet, lfOutPrecision, lfClipPrecision, lfQuality, lfPitchAndFamily;
    CHAR lfFaceName[LF_FACESIZE];
} LOGFONT, LOGFONTA, *PLOGFONT, *LPLOGFONT;
typedef struct tagLOGFONTW {
    LONG lfHeight, lfWidth, lfEscapement, lfOrientation, lfWeight;
    BYTE lfItalic, lfUnderline, lfStrikeOut, lfCharSet, lfOutPrecision, lfClipPrecision, lfQuality, lfPitchAndFamily;
    WCHAR lfFaceName[LF_FACESIZE];
} LOGFONTW;
typedef struct tagTEXTMETRICA {
    LONG tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading, tmAveCharWidth, tmMaxCharWidth, tmWeight,
        tmOverhang, tmDigitizedAspectX, tmDigitizedAspectY;
    BYTE tmFirstChar, tmLastChar, tmDefaultChar, tmBreakChar, tmItalic, tmUnderlined, tmStruckOut, tmPitchAndFamily, tmCharSet;
} TEXTMETRIC, TEXTMETRICA, *LPTEXTMETRIC;
typedef struct tagTEXTMETRICW {
    LONG tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading, tmAveCharWidth, tmMaxCharWidth, tmWeight,
        tmOverhang, tmDigitizedAspectX, tmDigitizedAspectY;
    WCHAR tmFirstChar, tmLastChar, tmDefaultChar, tmBreakChar;
    BYTE tmItalic, tmUnderlined, tmStruckOut, tmPitchAndFamily, tmCharSet;
} TEXTMETRICW;
typedef struct _POINTFLOAT { FLOAT x, y; } POINTFLOAT;
typedef struct _GLYPHMETRICSFLOAT { FLOAT gmfBlackBoxX, gmfBlackBoxY; POINTFLOAT gmfptGlyphOrigin; FLOAT gmfCellIncX, gmfCellIncY; } GLYPHMETRICSFLOAT, *LPGLYPHMETRICSFLOAT;
typedef struct _devicemodeA {
    BYTE dmDeviceName[32];
    WORD dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra;
    DWORD dmFields;
    POINT dmPosition;
    DWORD dmDisplayOrientation, dmDisplayFixedOutput;
    SHORT dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate;
    BYTE dmFormName[32];
    WORD dmLogPixels;
    DWORD dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency;
} DEVMODE, DEVMODEA, *LPDEVMODE;
#pragma pack(push, 2)
typedef struct tagBITMAPFILEHEADER { WORD bfType; DWORD bfSize; WORD bfReserved1, bfReserved2; DWORD bfOffBits; } BITMAPFILEHEADER, *LPBITMAPFILEHEADER;
#pragma pack(pop)
typedef struct tagBITMAPINFOHEADER {
    DWORD biSize; LONG biWidth, biHeight; WORD biPlanes, biBitCount;
    DWORD biCompression, biSizeImage; LONG biXPelsPerMeter, biYPelsPerMeter; DWORD biClrUsed, biClrImportant;
} BITMAPINFOHEADER, *LPBITMAPINFOHEADER, *PBITMAPINFOHEADER;
typedef struct tagRGBQUAD { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; } RGBQUAD;
typedef struct tagRGBTRIPLE { BYTE rgbtBlue, rgbtGreen, rgbtRed; } RGBTRIPLE;
typedef struct tagBITMAPINFO { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[1]; } BITMAPINFO, *LPBITMAPINFO, *PBITMAPINFO;
typedef struct tagBITMAP { LONG bmType, bmWidth, bmHeight, bmWidthBytes; WORD bmPlanes, bmBitsPixel; LPVOID bmBits; } BITMAP, *LPBITMAP;
#define BI_RGB 0
#define BI_RLE8 1
#define BI_RLE4 2
#define BI_BITFIELDS 3
#define DIB_RGB_COLORS 0

// ================================================================= audio structures (types only; sound is reimplemented)
#pragma pack(push, 1)
typedef struct tWAVEFORMATEX {
    WORD wFormatTag, nChannels; DWORD nSamplesPerSec, nAvgBytesPerSec; WORD nBlockAlign, wBitsPerSample, cbSize;
} WAVEFORMATEX, *PWAVEFORMATEX, *LPWAVEFORMATEX;
typedef struct pcmwaveformat_tag {
    struct { WORD wFormatTag, nChannels; DWORD nSamplesPerSec, nAvgBytesPerSec; WORD nBlockAlign; } wf; WORD wBitsPerSample;
} PCMWAVEFORMAT;
#pragma pack(pop)
typedef const WAVEFORMATEX *LPCWAVEFORMATEX;
#define WAVE_FORMAT_PCM 1
typedef DWORD FOURCC;
typedef DWORD MMRESULT;
typedef struct _MMCKINFO { FOURCC ckid; DWORD cksize; FOURCC fccType; DWORD dwDataOffset, dwFlags; } MMCKINFO, *LPMMCKINFO;
typedef struct _MMIOINFO { DWORD dwFlags; FOURCC fccIOProc; void* pIOProc; UINT wErrorRet; HANDLE htask; LONG cchBuffer; char *pchBuffer, *pchNext, *pchEndRead, *pchEndWrite; LONG lBufOffset, lDiskOffset; DWORD adwInfo[3], dwReserved1, dwReserved2; HMMIO hmmio; } MMIOINFO, *LPMMIOINFO;
#define mmioFOURCC(a, b, c, d) ((DWORD)(BYTE)(a) | ((DWORD)(BYTE)(b) << 8) | ((DWORD)(BYTE)(c) << 16) | ((DWORD)(BYTE)(d) << 24))
#define MAKEFOURCC(a, b, c, d) mmioFOURCC(a, b, c, d)
struct IDirectSound8; struct IDirectSoundBuffer; struct IDirectSound3DListener; struct IDirectSound3DBuffer;
struct IDirectSoundNotify; struct IGraphBuilder; struct IMediaControl; struct IMediaSeeking; struct IMediaEventEx; struct IBasicAudio;
typedef IDirectSound8 *LPDIRECTSOUND8, *LPDIRECTSOUND;
typedef IDirectSoundBuffer *LPDIRECTSOUNDBUFFER;
typedef IDirectSound3DListener *LPDIRECTSOUND3DLISTENER;
typedef IDirectSound3DBuffer *LPDIRECTSOUND3DBUFFER;
typedef IDirectSoundNotify *LPDIRECTSOUNDNOTIFY;

// ================================================================= USER: messages
#define WM_NULL 0x0000
#define WM_CREATE 0x0001
#define WM_DESTROY 0x0002
#define WM_MOVE 0x0003
#define WM_SIZE 0x0005
#define WM_ACTIVATE 0x0006
#define WM_SETFOCUS 0x0007
#define WM_KILLFOCUS 0x0008
#define WM_ENABLE 0x000A
#define WM_SETTEXT 0x000C
#define WM_GETTEXT 0x000D
#define WM_GETTEXTLENGTH 0x000E
#define WM_PAINT 0x000F
#define WM_CLOSE 0x0010
#define WM_QUIT 0x0012
#define WM_ERASEBKGND 0x0014
#define WM_SHOWWINDOW 0x0018
#define WM_ACTIVATEAPP 0x001C
#define WM_SETCURSOR 0x0020
#define WM_MOUSEACTIVATE 0x0021
#define WM_GETMINMAXINFO 0x0024
#define WM_WINDOWPOSCHANGING 0x0046
#define WM_WINDOWPOSCHANGED 0x0047
#define WM_COPYDATA 0x004A
#define WM_NOTIFY 0x004E
#define WM_INPUTLANGCHANGEREQUEST 0x0050
#define WM_INPUTLANGCHANGE 0x0051
#define WM_CONTEXTMENU 0x007B
#define WM_DISPLAYCHANGE 0x007E
#define WM_NCCREATE 0x0081
#define WM_NCDESTROY 0x0082
#define WM_NCCALCSIZE 0x0083
#define WM_NCHITTEST 0x0084
#define WM_NCPAINT 0x0085
#define WM_NCACTIVATE 0x0086
#define WM_GETDLGCODE 0x0087
#define WM_NCMOUSEMOVE 0x00A0
#define WM_NCLBUTTONDOWN 0x00A1
#define WM_NCLBUTTONUP 0x00A2
#define WM_NCLBUTTONDBLCLK 0x00A3
#define WM_KEYFIRST 0x0100
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_CHAR 0x0102
#define WM_DEADCHAR 0x0103
#define WM_SYSKEYDOWN 0x0104
#define WM_SYSKEYUP 0x0105
#define WM_SYSCHAR 0x0106
#define WM_KEYLAST 0x0108
#define WM_IME_STARTCOMPOSITION 0x010D
#define WM_IME_ENDCOMPOSITION 0x010E
#define WM_IME_COMPOSITION 0x010F
#define WM_INITDIALOG 0x0110
#define WM_COMMAND 0x0111
#define WM_SYSCOMMAND 0x0112
#define WM_TIMER 0x0113
#define WM_HSCROLL 0x0114
#define WM_VSCROLL 0x0115
#define WM_INITMENU 0x0116
#define WM_INITMENUPOPUP 0x0117
#define WM_MENUSELECT 0x011F
#define WM_MENUCHAR 0x0120
#define WM_ENTERIDLE 0x0121
#define WM_MOUSEFIRST 0x0200
#define WM_MOUSEMOVE 0x0200
#define WM_LBUTTONDOWN 0x0201
#define WM_LBUTTONUP 0x0202
#define WM_LBUTTONDBLCLK 0x0203
#define WM_RBUTTONDOWN 0x0204
#define WM_RBUTTONUP 0x0205
#define WM_RBUTTONDBLCLK 0x0206
#define WM_MBUTTONDOWN 0x0207
#define WM_MBUTTONUP 0x0208
#define WM_MBUTTONDBLCLK 0x0209
#define WM_MOUSEWHEEL 0x020A
#define WM_XBUTTONDOWN 0x020B
#define WM_XBUTTONUP 0x020C
#define WM_MOUSELAST 0x020D
#define WM_PARENTNOTIFY 0x0210
#define WM_ENTERMENULOOP 0x0211
#define WM_EXITMENULOOP 0x0212
#define WM_SIZING 0x0214
#define WM_CAPTURECHANGED 0x0215
#define WM_MOVING 0x0216
#define WM_POWERBROADCAST 0x0218
#define WM_ENTERSIZEMOVE 0x0231
#define WM_EXITSIZEMOVE 0x0232
#define WM_IME_SETCONTEXT 0x0281
#define WM_IME_NOTIFY 0x0282
#define WM_IME_CONTROL 0x0283
#define WM_IME_COMPOSITIONFULL 0x0284
#define WM_IME_SELECT 0x0285
#define WM_IME_CHAR 0x0286
#define WM_IME_REQUEST 0x0288
#define WM_IME_KEYDOWN 0x0290
#define WM_IME_KEYUP 0x0291
#define WM_MOUSEHOVER 0x02A1
#define WM_MOUSELEAVE 0x02A3
#define WM_CUT 0x0300
#define WM_COPY 0x0301
#define WM_PASTE 0x0302
#define WM_CLEAR 0x0303
#define WM_UNDO 0x0304
#define WM_HOTKEY 0x0312
#define WM_USER 0x0400
#define WM_APP 0x8000
#define WHEEL_DELTA 120
#define GET_WHEEL_DELTA_WPARAM(w) ((short)HIWORD(w))
#define MK_LBUTTON 0x0001
#define MK_RBUTTON 0x0002
#define MK_SHIFT 0x0004
#define MK_CONTROL 0x0008
#define MK_MBUTTON 0x0010
#define WA_INACTIVE 0
#define WA_ACTIVE 1
#define WA_CLICKACTIVE 2
#define SIZE_RESTORED 0
#define SIZE_MINIMIZED 1
#define SIZE_MAXIMIZED 2
#define SIZE_MAXSHOW 3
#define SIZE_MAXHIDE 4
#define SC_SIZE 0xF000
#define SC_MOVE 0xF010
#define SC_MINIMIZE 0xF020
#define SC_MAXIMIZE 0xF030
#define SC_CLOSE 0xF060
#define SC_KEYMENU 0xF100
#define SC_RESTORE 0xF120
#define SC_SCREENSAVE 0xF140
#define SC_MONITORPOWER 0xF170
#define HTERROR (-2)
#define HTTRANSPARENT (-1)
#define HTNOWHERE 0
#define HTCLIENT 1
#define HTCAPTION 2
#define PBT_APMQUERYSUSPEND 0x0000
#define PBT_APMRESUMESUSPEND 0x0007
#define BROADCAST_QUERY_DENY 0x424D5144
#define MA_ACTIVATE 1
#define MA_ACTIVATEANDEAT 2
#define MNC_CLOSE 1
#define PM_NOREMOVE 0x0000
#define PM_REMOVE 0x0001

// ================================================================= USER: virtual keys (real Win32 values)
#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#define VK_CANCEL 0x03
#define VK_MBUTTON 0x04
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_CLEAR 0x0C
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_PAUSE 0x13
#define VK_CAPITAL 0x14
#define VK_KANA 0x15
#define VK_HANGUL 0x15
#define VK_HANGEUL 0x15
#define VK_JUNJA 0x17
#define VK_FINAL 0x18
#define VK_HANJA 0x19
#define VK_KANJI 0x19
#define VK_ESCAPE 0x1B
#define VK_CONVERT 0x1C
#define VK_NONCONVERT 0x1D
#define VK_ACCEPT 0x1E
#define VK_MODECHANGE 0x1F
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_SELECT 0x29
#define VK_PRINT 0x2A
#define VK_EXECUTE 0x2B
#define VK_SNAPSHOT 0x2C
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_HELP 0x2F
#define VK_LWIN 0x5B
#define VK_RWIN 0x5C
#define VK_APPS 0x5D
#define VK_NUMPAD0 0x60
#define VK_NUMPAD1 0x61
#define VK_NUMPAD2 0x62
#define VK_NUMPAD3 0x63
#define VK_NUMPAD4 0x64
#define VK_NUMPAD5 0x65
#define VK_NUMPAD6 0x66
#define VK_NUMPAD7 0x67
#define VK_NUMPAD8 0x68
#define VK_NUMPAD9 0x69
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SEPARATOR 0x6C
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_NUMLOCK 0x90
#define VK_SCROLL 0x91
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE
#define VK_OEM_8 0xDF
#define VK_OEM_102 0xE2
#define VK_PROCESSKEY 0xE5

// ================================================================= USER: message boxes, windows, cursor
#define MB_OK 0x00000000
#define MB_OKCANCEL 0x00000001
#define MB_ABORTRETRYIGNORE 0x00000002
#define MB_YESNOCANCEL 0x00000003
#define MB_YESNO 0x00000004
#define MB_RETRYCANCEL 0x00000005
#define MB_ICONHAND 0x00000010
#define MB_ICONERROR 0x00000010
#define MB_ICONSTOP 0x00000010
#define MB_ICONQUESTION 0x00000020
#define MB_ICONEXCLAMATION 0x00000030
#define MB_ICONWARNING 0x00000030
#define MB_ICONASTERISK 0x00000040
#define MB_ICONINFORMATION 0x00000040
#define MB_DEFBUTTON1 0x00000000
#define MB_DEFBUTTON2 0x00000100
#define MB_APPLMODAL 0x00000000
#define MB_SYSTEMMODAL 0x00001000
#define MB_TASKMODAL 0x00002000
#define MB_SETFOREGROUND 0x00010000
#define MB_TOPMOST 0x00040000
#define MB_SERVICE_NOTIFICATION 0x00200000
#define IDOK 1
#define IDCANCEL 2
#define IDABORT 3
#define IDRETRY 4
#define IDIGNORE 5
#define IDYES 6
#define IDNO 7
#define IDCLOSE 8
int MessageBox(HWND wnd, const char* text, const char* caption, UINT type);
#define MessageBoxA MessageBox
BOOL MessageBeep(UINT type);

#define WS_OVERLAPPED 0x00000000u
#define WS_POPUP 0x80000000u
#define WS_CHILD 0x40000000u
#define WS_MINIMIZE 0x20000000u
#define WS_VISIBLE 0x10000000u
#define WS_DISABLED 0x08000000u
#define WS_CLIPSIBLINGS 0x04000000u
#define WS_CLIPCHILDREN 0x02000000u
#define WS_MAXIMIZE 0x01000000u
#define WS_CAPTION 0x00C00000u
#define WS_BORDER 0x00800000u
#define WS_DLGFRAME 0x00400000u
#define WS_VSCROLL 0x00200000u
#define WS_HSCROLL 0x00100000u
#define WS_SYSMENU 0x00080000u
#define WS_THICKFRAME 0x00040000u
#define WS_GROUP 0x00020000u
#define WS_TABSTOP 0x00010000u
#define WS_MINIMIZEBOX 0x00020000u
#define WS_MAXIMIZEBOX 0x00010000u
#define WS_OVERLAPPEDWINDOW (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)
#define WS_POPUPWINDOW (WS_POPUP | WS_BORDER | WS_SYSMENU)
#define WS_CHILDWINDOW WS_CHILD
#define WS_EX_TOPMOST 0x00000008
#define WS_EX_TOOLWINDOW 0x00000080
#define WS_EX_APPWINDOW 0x00040000
#define WS_EX_LAYERED 0x00080000
#define SW_HIDE 0
#define SW_SHOWNORMAL 1
#define SW_NORMAL 1
#define SW_SHOWMINIMIZED 2
#define SW_SHOWMAXIMIZED 3
#define SW_MAXIMIZE 3
#define SW_SHOWNOACTIVATE 4
#define SW_SHOW 5
#define SW_MINIMIZE 6
#define SW_RESTORE 9
#define SW_SHOWDEFAULT 10
#define SWP_NOSIZE 0x0001
#define SWP_NOMOVE 0x0002
#define SWP_NOZORDER 0x0004
#define SWP_NOREDRAW 0x0008
#define SWP_NOACTIVATE 0x0010
#define SWP_FRAMECHANGED 0x0020
#define SWP_SHOWWINDOW 0x0040
#define SWP_HIDEWINDOW 0x0080
#define HWND_TOP ((HWND)0)
#define HWND_BOTTOM ((HWND)1)
#define HWND_TOPMOST ((HWND)-1)
#define HWND_NOTOPMOST ((HWND)-2)
#define HWND_DESKTOP ((HWND)0)
#define GWL_WNDPROC (-4)
#define GWL_HINSTANCE (-6)
#define GWL_STYLE (-16)
#define GWL_EXSTYLE (-20)
#define GWL_USERDATA (-21)
#define GWLP_WNDPROC (-4)
#define GWLP_USERDATA (-21)
#define CS_VREDRAW 0x0001
#define CS_HREDRAW 0x0002
#define CS_DBLCLKS 0x0008
#define CS_OWNDC 0x0020
#define CS_CLASSDC 0x0040
#define CW_USEDEFAULT ((int)0x80000000)
#define COLOR_WINDOW 5
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define SM_CYCAPTION 4
#define SM_CXBORDER 5
#define SM_CYBORDER 6
#define SM_CXDLGFRAME 7
#define SM_CYDLGFRAME 8
#define SM_CXFIXEDFRAME 7
#define SM_CYFIXEDFRAME 8
#define SM_CYMENU 15
#define SM_CXFRAME 32
#define SM_CYFRAME 33
#define SM_CXSIZEFRAME 32
#define SM_CYSIZEFRAME 33
#define SM_CXDOUBLECLK 36
#define SM_CYDOUBLECLK 37
#define SPI_GETWORKAREA 0x0030
#define SPI_SETSCREENSAVEACTIVE 0x0011
#define SPI_GETSCREENSAVEACTIVE 0x0010
#define IDC_ARROW ((const char*)32512)
#define IDC_IBEAM ((const char*)32513)
#define IDC_WAIT ((const char*)32514)
#define IDC_CROSS ((const char*)32515)
#define IDC_SIZEALL ((const char*)32646)
#define IDC_HAND ((const char*)32649)
#define IDI_APPLICATION ((const char*)32512)
#define MAKEINTRESOURCE(i) ((char*)(uintptr_t)((WORD)(i)))
#define MAKEINTRESOURCEA MAKEINTRESOURCE
#define RT_RCDATA MAKEINTRESOURCE(10)
#define WH_KEYBOARD_LL 13
#define HC_ACTION 0
#define LLKHF_ALTDOWN 0x20
#define CF_TEXT 1
#define CF_BITMAP 2
#define CF_UNICODETEXT 13

typedef struct tagWNDCLASSA {
    UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor;
    HBRUSH hbrBackground; const char* lpszMenuName; const char* lpszClassName;
} WNDCLASS, WNDCLASSA;
typedef struct tagWNDCLASSEXA {
    UINT cbSize, style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor;
    HBRUSH hbrBackground; const char* lpszMenuName; const char* lpszClassName; HICON hIconSm;
} WNDCLASSEX, WNDCLASSEXA;
typedef struct tagMINMAXINFO { POINT ptReserved, ptMaxSize, ptMaxPosition, ptMinTrackSize, ptMaxTrackSize; } MINMAXINFO, *LPMINMAXINFO;
typedef struct tagWINDOWPLACEMENT { UINT length, flags, showCmd; POINT ptMinPosition, ptMaxPosition; RECT rcNormalPosition; } WINDOWPLACEMENT;
typedef struct tagCREATESTRUCTA {
    LPVOID lpCreateParams; HINSTANCE hInstance; HMENU hMenu; HWND hwndParent; int cy, cx, y, x; LONG style;
    const char* lpszName; const char* lpszClass; DWORD dwExStyle;
} CREATESTRUCT, *LPCREATESTRUCT;
typedef struct tagPAINTSTRUCT { HDC hdc; BOOL fErase; RECT rcPaint; BOOL fRestore, fIncUpdate; BYTE rgbReserved[32]; } PAINTSTRUCT, *LPPAINTSTRUCT;
typedef struct tagKBDLLHOOKSTRUCT { DWORD vkCode, scanCode, flags, time; ULONG_PTR dwExtraInfo; } KBDLLHOOKSTRUCT, *LPKBDLLHOOKSTRUCT, *PKBDLLHOOKSTRUCT;
typedef struct tagCOPYDATASTRUCT { ULONG_PTR dwData; DWORD cbData; PVOID lpData; } COPYDATASTRUCT, *PCOPYDATASTRUCT;
typedef struct tagNMHDR { HWND hwndFrom; UINT_PTR idFrom; UINT code; } NMHDR, *LPNMHDR;
typedef struct tagSCROLLINFO { UINT cbSize, fMask; int nMin, nMax; UINT nPage; int nPos, nTrackPos; } SCROLLINFO, *LPSCROLLINFO;
typedef const SCROLLINFO *LPCSCROLLINFO;
typedef struct _OSVERSIONINFOA { DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId; CHAR szCSDVersion[128]; } OSVERSIONINFO, OSVERSIONINFOA, *LPOSVERSIONINFO;
typedef struct _SYSTEM_INFO {
    union { DWORD dwOemId; struct { WORD wProcessorArchitecture, wReserved; }; };
    DWORD dwPageSize; LPVOID lpMinimumApplicationAddress, lpMaximumApplicationAddress; DWORD_PTR dwActiveProcessorMask;
    DWORD dwNumberOfProcessors, dwProcessorType, dwAllocationGranularity; WORD wProcessorLevel, wProcessorRevision;
} SYSTEM_INFO, *LPSYSTEM_INFO;
#define VER_PLATFORM_WIN32s 0
#define VER_PLATFORM_WIN32_WINDOWS 1
#define VER_PLATFORM_WIN32_NT 2
BOOL GetVersionEx(OSVERSIONINFO* vi);
DWORD GetVersion();
void GetSystemInfo(SYSTEM_INFO* si);
BOOL GetComputerName(char* buf, DWORD* n);
BOOL GetUserName(char* buf, DWORD* n);

typedef LRESULT (*HOOKPROC)(int code, WPARAM w, LPARAM l);
typedef void (*TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);
typedef BOOL (*WNDENUMPROC)(HWND, LPARAM);
typedef INT_PTR (*DLGPROC)(HWND, UINT, WPARAM, LPARAM);
ATOM RegisterClass(const WNDCLASS* wc);
ATOM RegisterClassEx(const WNDCLASSEX* wc);
BOOL UnregisterClass(const char* name, HINSTANCE inst);
HWND CreateWindow(const char* cls, const char* title, DWORD style, int x, int y, int w, int h, HWND parent, HMENU menu, HINSTANCE inst, void* param);
HWND CreateWindowEx(DWORD exStyle, const char* cls, const char* title, DWORD style, int x, int y, int w, int h, HWND parent, HMENU menu, HINSTANCE inst, void* param);
BOOL DestroyWindow(HWND w);
BOOL ShowWindow(HWND w, int cmd);
BOOL UpdateWindow(HWND w);
BOOL IsWindow(HWND w);
BOOL IsWindowVisible(HWND w);
BOOL IsIconic(HWND w);
BOOL IsZoomed(HWND w);
BOOL EnableWindow(HWND w, BOOL enable);
BOOL MoveWindow(HWND w, int x, int y, int cx, int cy, BOOL repaint);
BOOL SetWindowPos(HWND w, HWND after, int x, int y, int cx, int cy, UINT flags);
BOOL GetWindowRect(HWND w, RECT* r);
BOOL GetClientRect(HWND w, RECT* r);
BOOL AdjustWindowRect(RECT* r, DWORD style, BOOL menu);
BOOL AdjustWindowRectEx(RECT* r, DWORD style, BOOL menu, DWORD exStyle);
BOOL ClientToScreen(HWND w, POINT* p);
BOOL ScreenToClient(HWND w, POINT* p);
BOOL GetWindowPlacement(HWND w, WINDOWPLACEMENT* wp);
BOOL SetWindowPlacement(HWND w, const WINDOWPLACEMENT* wp);
LONG GetWindowLong(HWND w, int index);
LONG SetWindowLong(HWND w, int index, LONG value);
LONG_PTR GetWindowLongPtr(HWND w, int index);
LONG_PTR SetWindowLongPtr(HWND w, int index, LONG_PTR value);
BOOL SetWindowText(HWND w, const char* text);
int GetWindowText(HWND w, char* buf, int max);
HWND GetActiveWindow();
HWND SetActiveWindow(HWND w);
HWND GetForegroundWindow();
BOOL SetForegroundWindow(HWND w);
HWND GetFocus();
HWND SetFocus(HWND w);
HWND GetCapture();
HWND SetCapture(HWND w);
BOOL ReleaseCapture();
HWND GetDesktopWindow();
HWND GetParent(HWND w);
HWND FindWindow(const char* cls, const char* title);
HMENU GetMenu(HWND w);
BOOL SetMenu(HWND w, HMENU m);
BOOL InvalidateRect(HWND w, const RECT* r, BOOL erase);
BOOL ValidateRect(HWND w, const RECT* r);
HDC BeginPaint(HWND w, PAINTSTRUCT* ps);
BOOL EndPaint(HWND w, const PAINTSTRUCT* ps);
LRESULT DefWindowProc(HWND w, UINT msg, WPARAM wp, LPARAM lp);
LRESULT CallWindowProc(WNDPROC proc, HWND w, UINT msg, WPARAM wp, LPARAM lp);
LRESULT SendMessage(HWND w, UINT msg, WPARAM wp, LPARAM lp);
BOOL PostMessage(HWND w, UINT msg, WPARAM wp, LPARAM lp);
void PostQuitMessage(int code);
BOOL PeekMessage(MSG* msg, HWND w, UINT min, UINT max, UINT remove);
BOOL GetMessage(MSG* msg, HWND w, UINT min, UINT max);
BOOL TranslateMessage(const MSG* msg);
LRESULT DispatchMessage(const MSG* msg);
int TranslateAccelerator(HWND w, HACCEL acc, MSG* msg);
HACCEL LoadAccelerators(HINSTANCE inst, const char* name);
BOOL WaitMessage();
UINT_PTR SetTimer(HWND w, UINT_PTR id, UINT ms, TIMERPROC proc);
BOOL KillTimer(HWND w, UINT_PTR id);
HHOOK SetWindowsHookEx(int id, HOOKPROC proc, HINSTANCE inst, DWORD thread);
BOOL UnhookWindowsHookEx(HHOOK h);
LRESULT CallNextHookEx(HHOOK h, int code, WPARAM wp, LPARAM lp);
int GetSystemMetrics(int index);
BOOL SystemParametersInfo(UINT action, UINT param, void* pv, UINT winIni);
SHORT GetAsyncKeyState(int vk);
SHORT GetKeyState(int vk);
BOOL GetKeyboardState(BYTE* state);
UINT MapVirtualKey(UINT code, UINT type);
HKL GetKeyboardLayout(DWORD thread);
HCURSOR LoadCursor(HINSTANCE inst, const char* name);
HCURSOR LoadCursorFromFile(const char* file);
HCURSOR SetCursor(HCURSOR c);
HCURSOR GetCursor();
int ShowCursor(BOOL show);
BOOL GetCursorPos(POINT* p);
BOOL SetCursorPos(int x, int y);
BOOL ClipCursor(const RECT* r);
BOOL DestroyCursor(HCURSOR c);
HICON LoadIcon(HINSTANCE inst, const char* name);
BOOL DestroyIcon(HICON i);
HANDLE LoadImage(HINSTANCE inst, const char* name, UINT type, int cx, int cy, UINT flags);
int LoadString(HINSTANCE inst, UINT id, char* buf, int max);
#define LoadStringA LoadString
HRSRC FindResource(HMODULE mod, const char* name, const char* type);
HGLOBAL LoadResource(HMODULE mod, HRSRC res);
void* LockResource(HGLOBAL res);
DWORD SizeofResource(HMODULE mod, HRSRC res);
BOOL OpenClipboard(HWND w);
BOOL CloseClipboard();
BOOL EmptyClipboard();
HANDLE GetClipboardData(UINT fmt);
HANDLE SetClipboardData(UINT fmt, HANDLE data);
BOOL IsClipboardFormatAvailable(UINT fmt);
HINSTANCE ShellExecute(HWND w, const char* op, const char* file, const char* params, const char* dir, int show);
UINT WinExec(const char* cmd, UINT show);
BOOL SetRect(RECT* r, int l, int t, int rr, int b);
BOOL SetRectEmpty(RECT* r);
BOOL CopyRect(RECT* d, const RECT* s);
BOOL IsRectEmpty(const RECT* r);
BOOL PtInRect(const RECT* r, POINT p);
BOOL OffsetRect(RECT* r, int dx, int dy);
BOOL InflateRect(RECT* r, int dx, int dy);
BOOL IntersectRect(RECT* d, const RECT* a, const RECT* b);
BOOL UnionRect(RECT* d, const RECT* a, const RECT* b);
BOOL EqualRect(const RECT* a, const RECT* b);

// ================================================================= sockets (BSD underneath)
typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
typedef struct sockaddr SOCKADDR, *PSOCKADDR, *LPSOCKADDR;
typedef struct sockaddr_in SOCKADDR_IN, *PSOCKADDR_IN, *LPSOCKADDR_IN;
typedef struct hostent HOSTENT, *PHOSTENT, *LPHOSTENT;
typedef struct in_addr IN_ADDR, *PIN_ADDR, *LPIN_ADDR;
typedef struct linger LINGER;
typedef struct WSAData { WORD wVersion, wHighVersion; char szDescription[257], szSystemStatus[129]; unsigned short iMaxSockets, iMaxUdpDg; char* lpVendorInfo; } WSADATA, *LPWSADATA;
typedef struct _WSABUF { ULONG len; CHAR* buf; } WSABUF, *LPWSABUF;
typedef OVERLAPPED WSAOVERLAPPED, *LPWSAOVERLAPPED;
typedef HANDLE WSAEVENT;
typedef struct _WSANETWORKEVENTS { LONG lNetworkEvents; int iErrorCode[10]; } WSANETWORKEVENTS, *LPWSANETWORKEVENTS;
int WSAStartup(WORD version, WSADATA* data);
int WSACleanup();
int WSAGetLastError();
void WSASetLastError(int e);
int closesocket(SOCKET s);
int ioctlsocket(SOCKET s, int cmd, unsigned* arg);
#define WSAEWOULDBLOCK 10035
#define WSAEINPROGRESS 10036
#define WSAECONNRESET 10054
#define WSAENOTCONN 10057
#define WSAETIMEDOUT 10060
#define WSAECONNREFUSED 10061
#define WSA_IO_PENDING 997
#define WSAEINTR 10004
#define WSAENOBUFS 10055
#define SD_RECEIVE 0
#define SD_SEND 1
#define SD_BOTH 2
#define FD_READ 0x01
#define FD_WRITE 0x02
#define FD_OOB 0x04
#define FD_ACCEPT 0x08
#define FD_CONNECT 0x10
#define FD_CLOSE 0x20

// ================================================================= rvalue -> lvalue helper
// MSVC lets a temporary bind to a non-const reference parameter; standard C++ does not.
// Wrap such arguments: Foo( FF_LV( D3DXVECTOR3(0,0,0) ) ). On Windows FF_LV(x) is just x.
template <class T> inline T& ff_lvalue(T&& t) { return t; }
#define FF_LV(x) ff_lvalue(x)

// ================================================================= misc kernel / toolhelp / console (used by CmnHdr.h helpers)
#define STD_INPUT_HANDLE ((DWORD)-10)
#define STD_OUTPUT_HANDLE ((DWORD)-11)
#define STD_ERROR_HANDLE ((DWORD)-12)
#define TH32CS_SNAPPROCESS 0x00000002
#define PROCESS_ALL_ACCESS 0x1F0FFF
#define PROCESS_TERMINATE 0x0001
typedef struct tagPROCESSENTRY32 {
    DWORD dwSize, cntUsage, th32ProcessID; ULONG_PTR th32DefaultHeapID; DWORD th32ModuleID, cntThreads, th32ParentProcessID;
    LONG pcPriClassBase; DWORD dwFlags; CHAR szExeFile[MAX_PATH];
} PROCESSENTRY32, *LPPROCESSENTRY32;
typedef struct _COORD { SHORT X, Y; } COORD;
HANDLE GetStdHandle(DWORD which);
BOOL WriteConsole(HANDLE h, const void* buf, DWORD n, DWORD* written, void* reserved);
BOOL SetConsoleTextAttribute(HANDLE h, WORD attr);
BOOL SetConsoleTitle(const char* title);
BOOL AllocConsole();
BOOL FreeConsole();
HANDLE CreateToolhelp32Snapshot(DWORD flags, DWORD pid);
BOOL Process32First(HANDLE snap, PROCESSENTRY32* pe);
BOOL Process32Next(HANDLE snap, PROCESSENTRY32* pe);
HANDLE OpenProcess(DWORD access, BOOL inherit, DWORD pid);
BOOL GetExitCodeProcess(HANDLE h, DWORD* code);
HANDLE CreateIoCompletionPort(HANDLE file, HANDLE port, ULONG_PTR key, DWORD threads);
BOOL GetQueuedCompletionStatus(HANDLE port, DWORD* bytes, ULONG_PTR* key, OVERLAPPED** ov, DWORD ms);
BOOL PostQueuedCompletionStatus(HANDLE port, DWORD bytes, ULONG_PTR key, OVERLAPPED* ov);
#define GetModuleFileNameA GetModuleFileName
#define GetModuleHandleA GetModuleHandle

// ================================================================= common-control data structures (the game's own list controls reuse them)
typedef struct tagLVITEMA { UINT mask; int iItem, iSubItem; UINT state, stateMask; LPSTR pszText; int cchTextMax, iImage; LPARAM lParam; int iIndent; } LVITEM, LVITEMA, LV_ITEM, *LPLVITEM;
typedef struct tagLVCOLUMNA { UINT mask; int fmt, cx; LPSTR pszText; int cchTextMax, iSubItem, iImage, iOrder; } LVCOLUMN, LVCOLUMNA, LV_COLUMN, *LPLVCOLUMN;
typedef struct tagLVBKIMAGEA { ULONG ulFlags; HBITMAP hbm; LPSTR pszImage; UINT cchImageMax; int xOffsetPercent, yOffsetPercent; } LVBKIMAGE, *LPLVBKIMAGE;
typedef struct tagLVHITTESTINFO { POINT pt; UINT flags; int iItem, iSubItem; } LVHITTESTINFO, *LPLVHITTESTINFO;
typedef struct tagLVFINDINFOA { UINT flags; LPCSTR psz; LPARAM lParam; POINT pt; UINT vkDirection; } LVFINDINFO, *LPLVFINDINFO;
#define LVIF_TEXT 0x0001
#define LVIF_IMAGE 0x0002
#define LVIF_PARAM 0x0004
#define LVIF_STATE 0x0008
#define LVIF_INDENT 0x0010
#define LVIS_FOCUSED 0x0001
#define LVIS_SELECTED 0x0002
#define LVIS_CUT 0x0004
#define LVIS_DROPHILITED 0x0008
#define LVCF_FMT 0x0001
#define LVCF_WIDTH 0x0002
#define LVCF_TEXT 0x0004
#define LVCF_SUBITEM 0x0008
#define LVCF_IMAGE 0x0010
#define LVCF_ORDER 0x0020
#define LVCFMT_LEFT 0x0000
#define LVCFMT_RIGHT 0x0001
#define LVCFMT_CENTER 0x0002
#define LVSICF_NOINVALIDATEALL 0x00000001
#define LVSICF_NOSCROLL 0x00000002
#define LVHT_NOWHERE 0x0001
#define LVHT_ONITEMICON 0x0002
#define LVHT_ONITEMLABEL 0x0004
#define LVHT_ONITEMSTATEICON 0x0008
#define LVHT_ONITEM (LVHT_ONITEMICON | LVHT_ONITEMLABEL | LVHT_ONITEMSTATEICON)
#define LVNI_ALL 0x0000
#define LVNI_FOCUSED 0x0001
#define LVNI_SELECTED 0x0002
#define LVIR_BOUNDS 0
#define LVIR_ICON 1
#define LVIR_LABEL 2
#define LVS_ICON 0x0000
#define LVS_REPORT 0x0001
#define LVS_SMALLICON 0x0002
#define LVS_LIST 0x0003
#define LVS_SINGLESEL 0x0004
#define LVS_SHOWSELALWAYS 0x0008
#define LVS_SORTASCENDING 0x0010
#define LVS_SORTDESCENDING 0x0020
#define LVS_NOCOLUMNHEADER 0x4000
#define LVS_NOSORTHEADER 0x8000
#define SB_HORZ 0
#define SB_VERT 1
#define SB_CTL 2
#define SB_BOTH 3
#define SB_LINEUP 0
#define SB_LINEDOWN 1
#define SB_PAGEUP 2
#define SB_PAGEDOWN 3
#define SB_THUMBPOSITION 4
#define SB_THUMBTRACK 5
#define SB_TOP 6
#define SB_BOTTOM 7
#define SB_ENDSCROLL 8
#define SIF_RANGE 0x0001
#define SIF_PAGE 0x0002
#define SIF_POS 0x0004
#define SIF_DISABLENOSCROLL 0x0008
#define SIF_TRACKPOS 0x0010
#define SIF_ALL (SIF_RANGE | SIF_PAGE | SIF_POS | SIF_TRACKPOS)
#define ESB_ENABLE_BOTH 0x0000
#define ESB_DISABLE_BOTH 0x0003

// ================================================================= IME (structures only; ponytail: IME is stubbed, text input goes through WM_CHAR)
typedef struct tagCANDIDATELIST { DWORD dwSize, dwStyle, dwCount, dwSelection, dwPageStart, dwPageSize; DWORD dwOffset[1]; } CANDIDATELIST, *PCANDIDATELIST, *LPCANDIDATELIST;
typedef struct tagCOMPOSITIONFORM { DWORD dwStyle; POINT ptCurrentPos; RECT rcArea; } COMPOSITIONFORM, *LPCOMPOSITIONFORM;
typedef struct tagCANDIDATEFORM { DWORD dwIndex, dwStyle; POINT ptCurrentPos; RECT rcArea; } CANDIDATEFORM, *LPCANDIDATEFORM;
typedef struct tagINPUTCONTEXT {
    HWND hWnd; BOOL fOpen; POINT ptStatusWndPos, ptSoftKbdPos; DWORD fdwConversion, fdwSentence;
    union { LOGFONTA A; LOGFONTW W; } lfFont;
    COMPOSITIONFORM cfCompForm; CANDIDATEFORM cfCandForm[4];
    HIMCC hCompStr, hCandInfo, hGuideLine, hPrivate; DWORD dwNumMsgBuf; HIMCC hMsgBuf; DWORD fdwInit, dwReserve[3];
} INPUTCONTEXT, *PINPUTCONTEXT, *LPINPUTCONTEXT;

// ================================================================= DirectSound / DirectShow opaque types (sound is reimplemented)
struct IBaseFilter; struct IMediaEvent; struct IVideoWindow; struct IPin;
typedef struct _DS3DLISTENER { DWORD dwSize; D3DVECTOR vPosition, vVelocity, vOrientFront, vOrientTop; FLOAT flDistanceFactor, flRolloffFactor, flDopplerFactor; DWORD dwApply; } DS3DLISTENER, *LPDS3DLISTENER;
typedef struct _DS3DBUFFER { DWORD dwSize; D3DVECTOR vPosition, vVelocity; DWORD dwInsideConeAngle, dwOutsideConeAngle; D3DVECTOR vConeOrientation; LONG lConeOutsideVolume; FLOAT flMinDistance, flMaxDistance; DWORD dwMode; } DS3DBUFFER, *LPDS3DBUFFER;
DEFINE_GUID(GUID_NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)

// ================================================================= A-suffixed aliases the game uses directly
#define GetSystemDirectoryA GetSystemDirectory
#define GetWindowsDirectoryA GetWindowsDirectory
#define LoadLibraryA LoadLibrary
#define GetVersionExA GetVersionEx
#define FindWindowA FindWindow

// ================================================================= processes (launching Windows programs: always fails here)
typedef struct _STARTUPINFOA {
    DWORD cb; LPSTR lpReserved, lpDesktop, lpTitle; DWORD dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
    WORD wShowWindow, cbReserved2; LPBYTE lpReserved2; HANDLE hStdInput, hStdOutput, hStdError;
} STARTUPINFO, STARTUPINFOA, *LPSTARTUPINFO;
typedef struct _PROCESS_INFORMATION { HANDLE hProcess, hThread; DWORD dwProcessId, dwThreadId; } PROCESS_INFORMATION, *LPPROCESS_INFORMATION;
BOOL CreateProcess(const char* app, char* cmdline, SECURITY_ATTRIBUTES* pa, SECURITY_ATTRIBUTES* ta, BOOL inherit, DWORD flags,
                   void* env, const char* dir, STARTUPINFO* si, PROCESS_INFORMATION* pi);
#define CreateProcessA CreateProcess

// ================================================================= national language support
#ifndef LOCALE_USER_DEFAULT
#define LOCALE_SYSTEM_DEFAULT 0x0800
#define LOCALE_USER_DEFAULT 0x0400
#endif
#ifndef MAKELCID
#define MAKELCID(lgid, srtid) ((DWORD)((((DWORD)((WORD)(srtid))) << 16) | ((DWORD)((WORD)(lgid)))))
#endif
#ifndef SORT_DEFAULT
#define SORT_DEFAULT 0x0
#endif
#define LOCALE_ILANGUAGE 0x0001
#define LOCALE_SLANGUAGE 0x0002
#define LOCALE_SABBREVLANGNAME 0x0003
#define LOCALE_IDEFAULTANSICODEPAGE 0x1004
#define NORM_IGNORECASE 0x00000001
#define CSTR_LESS_THAN 1
#define CSTR_EQUAL 2
#define CSTR_GREATER_THAN 3
#define DATE_SHORTDATE 0x1
#define DATE_LONGDATE 0x2
int CompareString(LCID lcid, DWORD flags, const char* a, int na, const char* b, int nb);
int GetLocaleInfo(LCID lcid, LCTYPE type, char* buf, int n);
int GetDateFormat(LCID lcid, DWORD flags, const SYSTEMTIME* st, const char* fmt, char* out, int n);
int GetTimeFormat(LCID lcid, DWORD flags, const SYSTEMTIME* st, const char* fmt, char* out, int n);
LANGID GetUserDefaultLangID();
LANGID GetSystemDefaultLangID();
LCID GetUserDefaultLCID();
LCID GetSystemDefaultLCID();
#define CompareStringA CompareString
#define GetLocaleInfoA GetLocaleInfo
#define GetDateFormatA GetDateFormat
#define GetTimeFormatA GetTimeFormat

// ================================================================= misc requested by game sources
#define ERROR_USER_EXISTS 1316
#define ERROR_NO_SUCH_GROUP 1319
#ifndef SPI_SCREENSAVERRUNNING
#define SPI_SCREENSAVERRUNNING 0x0061
#endif
#define MUTEX_ALL_ACCESS 0x1F0001
HANDLE OpenMutex(DWORD access, BOOL inherit, const char* name);
// MSVC <float.h> floating-point control. arm64: exceptions stay masked, the call is a no-op.
#define EM_INEXACT 0x00000001
#define EM_UNDERFLOW 0x00000002
#define EM_OVERFLOW 0x00000004
#define EM_ZERODIVIDE 0x00000008
#define EM_INVALID 0x00000010
#define EM_DENORMAL 0x00080000
#define MCW_EM 0x0008001F
#define _EM_INEXACT EM_INEXACT
#define _EM_UNDERFLOW EM_UNDERFLOW
#define _EM_OVERFLOW EM_OVERFLOW
#define _EM_ZERODIVIDE EM_ZERODIVIDE
#define _EM_INVALID EM_INVALID
#define _EM_DENORMAL EM_DENORMAL
#define _MCW_EM MCW_EM
unsigned int _controlfp(unsigned int newval, unsigned int mask);
#define _control87 _controlfp
unsigned int _clearfp();
typedef struct timecaps_tag { UINT wPeriodMin; UINT wPeriodMax; } TIMECAPS, *LPTIMECAPS;
#define TIMERR_NOERROR 0
MMRESULT timeGetDevCaps(TIMECAPS* caps, UINT size);

// ================================================================= pointers in 32-bit fields
// The game keeps pointers in DWORD/int fields and parameters (shortcut data, list item data, message
// parameters). Widening those fields would change struct layouts that are also written to packets and
// files, so the casts go through a table instead:   (DWORD)FF_P2D(ptr)   ...   (T*)FF_D2P(dw)
// A value below 4 GB is not a real address on this platform and passes through unchanged, so integers
// that the code parks in pointers keep working. The same pointer always maps to the same number.
uint32_t ff_p2d(const void* p);
void* ff_d2p(uint32_t d);
template <class T> inline uint32_t FF_P2D(T* p) { return ff_p2d((const void*)p); }
inline uint32_t FF_P2D(std::nullptr_t) { return 0; }
inline void* FF_D2P(uint32_t d) { return ff_d2p(d); }

// ================================================================= Windows data widths that differ here
// Raw UTF-16LE text (resource files with a FF FE mark) as a wide string; WCHAR is 32 bit on this platform.
std::wstring ff_Utf16ToWide(const void* utf16le);
#define FF_UTF16(p) (ff_Utf16ToWide(p).c_str())
// Width of the time stamp in a .res archive index: 4 (packer built with VC6/VS2003) or 8 (VS2005+).
// Detected by checking which width makes the index parse consistently.
int ff_ResTimeSize(const char* header, int headerSize, int fileCount, int pos);
#define FF_RES_TIMESIZE(header, headerSize, fileCount, pos) ff_ResTimeSize(header, headerSize, fileCount, pos)

// IME composition attributes (imm.h); values as on Windows.
#ifndef ATTR_INPUT
#define ATTR_INPUT 0x00
#define ATTR_TARGET_CONVERTED 0x01
#define ATTR_CONVERTED 0x02
#define ATTR_TARGET_NOTCONVERTED 0x03
#define ATTR_INPUT_ERROR 0x04
#define ATTR_FIXEDCONVERTED 0x05
#endif
