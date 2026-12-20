// Replacements for Windows-only game modules (declarations: the game headers named below, compat/ff_api_misc.h).
//   _UnhandledException/exceptionhandler.cpp  InitEH, _AddErrorMsg (ExceptionHandler.h)
//   Neuz/WebCtrl.cpp                          InitWebCtrl, UninitWebCtrl (WebCtrl.h) - the IE control
//   ff_open_url                               system browser, used by Neuz/WebBox.cpp under FF_MACPORT
#include <spawn.h>
extern char** environ;

// ---------------------------------------------------------------- crash notes
// Windows: an unhandled-exception filter wrote a minidump/report including these notes (GPU, CPU, last
// errors) and sent the text to the error collector. Here macOS' crash reporter writes the stack trace;
// the notes go to stderr when the process dies on a fatal signal.
static char s_szErrorAdd[0x7fff];

void _AddErrorMsg(LPCTSTR str, LPCTSTR strHead) {
    if (str == NULL || str[0] == 0) return;
    size_t room = sizeof(s_szErrorAdd) - 1 - strlen(s_szErrorAdd);
    const char* parts[] = {strHead ? strHead : "", str, "\n"};
    for (const char* p : parts) {
        size_t n = strlen(p) < room ? strlen(p) : room;
        strncat(s_szErrorAdd, p, n);
        room -= n;
    }
}

static void CrashSignal(int sig) {
    static const char head[] = "\n*** FlyFF client crashed (fatal signal); notes:\n";
    write(2, head, sizeof(head) - 1);
    write(2, s_szErrorAdd, strlen(s_szErrorAdd));
    signal(sig, SIG_DFL);  // let the default action produce the system crash report
    raise(sig);
}

void InitEH(void) {
    const int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
    for (int s : sigs) signal(s, CrashSignal);
    memset(s_szErrorAdd, 0, sizeof(s_szErrorAdd));
}

// ---------------------------------------------------------------- embedded browser
// WebCtrl.cpp registered the "WebCtrl32" window class hosting Internet Explorer. Without it
// CreateWindow(WC_WEBCTRL) fails; WebBox.cpp opens the item-shop page in the system browser instead.
bool InitWebCtrl() { return true; }
bool UninitWebCtrl() { return true; }

BOOL ff_open_url(const char* url) {
    if (url == NULL || (strncasecmp(url, "http://", 7) != 0 && strncasecmp(url, "https://", 8) != 0)) return FALSE;
    const char* opener = getenv("FF_URL_OPENER");
    if (opener == NULL || !*opener) opener = "/usr/bin/open";
    char* argv[] = {(char*)opener, (char*)url, NULL};
    pid_t pid;
    if (posix_spawn(&pid, opener, NULL, NULL, argv, environ) != 0) return FALSE;
    int status;
    waitpid(pid, &status, 0);  // `open` returns immediately
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
