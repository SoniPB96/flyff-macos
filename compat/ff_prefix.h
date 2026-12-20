// Force-included before every translation unit of the client (see Makefile: -include ff_prefix.h).
// Order matters:
//   1. every system / C++ library header the game may ever ask for
//   2. DXVK's Windows base types and Direct3D 9 headers (must be parsed exactly as the dylib was built)
//   3. `#define long int`  -> the game code is compiled with Windows' LLP64 integer model
//   4. the Win32 / MFC / D3DX compatibility declarations
#pragma once
#ifndef FF_PREFIX_H
#define FF_PREFIX_H

#define FF_MACPORT 1

// ---- 1. system headers (all of them up-front, because of step 3) ----
#include <cassert>
#include <cctype>
#include <cerrno>
#include <cfloat>
#include <climits>
#include <cmath>
#include <csetjmp>
#include <csignal>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <cwctype>
#include <locale.h>
#include <memory.h>
#include <strings.h>
#include <wchar.h>

#include <algorithm>
#include <deque>
#include <exception>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iosfwd>
#include <iostream>
#include <iterator>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <new>
#include <numeric>
#include <queue>
#include <set>
#include <sstream>
#include <stack>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <iconv.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <arm_neon.h>   // msvc package: SSE intrinsics through sse2neon (compat/immintrin.h)

// ---- 2. DXVK native headers ----
// DXVK declares a two-field MEMORYSTATUS; the game needs the full one (ff_win32.h).
#define MEMORYSTATUS DXVK_MEMORYSTATUS
#include <windows_base.h>
#undef MEMORYSTATUS
#include <unknwn.h>
#include <d3d9.h>

// ---- 3. Windows integer model ----
// ponytail: macro instead of rewriting every `long` in ~450k lines. Windows `long` is 32 bit, and
// packets, save files, hashes and CRCs in this code base depend on that. Ceiling: any system header
// first included *after* this point breaks - add it to the list above instead.
#define long int

// ---- 4. compatibility layer ----
#include "ff_win32.h"

#endif // FF_PREFIX_H
