// Declarations owned by the "net" work package. Guard every struct/typedef so duplicates are harmless:
//   #ifndef FF_HAVE_FOO
//   #define FF_HAVE_FOO
//   typedef struct ... FOO;
//   #endif
#pragma once

// ---------------------------------------------------------------- DirectPlay subset (dplay.h)
// Only the IDs, constants and system-message structs _Network uses. The system messages never go on
// the wire (CDPSock builds them locally), so pointer members may be 8 bytes here.
#ifndef FF_HAVE_DPID
#define FF_HAVE_DPID
typedef DWORD DPID, *LPDPID;
#endif
#define DPID_SYSMSG 0
#define DPID_ALLPLAYERS 0
#define DPID_SERVERPLAYER 1
#define DPID_RESERVEDRANGE 100
#define DPID_UNKNOWN 0xFFFFFFFF
#define DPSYS_CREATEPLAYERORGROUP 0x0003
#define DPSYS_DESTROYPLAYERORGROUP 0x0005
#define DPPLAYERTYPE_GROUP 0x00000000
#define DPPLAYERTYPE_PLAYER 0x00000001
#define DP_OK S_OK
#define DPERR_GENERIC E_FAIL
#define DPERR_INVALIDPARAM E_INVALIDARG
#define DPERR_NOSESSIONS MAKE_HRESULT(1, 0x877, 220)
#ifndef FF_HAVE_DPNAME
#define FF_HAVE_DPNAME
typedef struct DPNAME { DWORD dwSize, dwFlags; union { LPWSTR lpszShortName; LPSTR lpszShortNameA; }; union { LPWSTR lpszLongName; LPSTR lpszLongNameA; }; } DPNAME, *LPDPNAME;
#endif
#ifndef FF_HAVE_DPMSG_GENERIC
#define FF_HAVE_DPMSG_GENERIC
typedef struct { DWORD dwType; } DPMSG_GENERIC, *LPDPMSG_GENERIC;
typedef struct {
    DWORD dwType, dwPlayerType; DPID dpId; DWORD dwCurrentPlayers; LPVOID lpData; DWORD dwDataSize;
    DPNAME dpnName; DPID dpIdParent; DWORD dwFlags;
} DPMSG_CREATEPLAYERORGROUP, *LPDPMSG_CREATEPLAYERORGROUP;
typedef struct {
    DWORD dwType, dwPlayerType; DPID dpId; LPVOID lpLocalData; DWORD dwLocalDataSize; LPVOID lpRemoteData;
    DWORD dwRemoteDataSize; DPNAME dpnName; DPID dpIdParent; DWORD dwFlags;
} DPMSG_DESTROYPLAYERORGROUP, *LPDPMSG_DESTROYPLAYERORGROUP;
#endif

// ---------------------------------------------------------------- Winsock extras (compat/src/net_winsock.cpp)
#define WSABASEERR 10000
#define WSAEBADF 10009
#define WSAEINVAL 10022
#define WSAENOTSOCK 10038
#define WSAEADDRINUSE 10048
#define WSAENETUNREACH 10051
#define WSAEHOSTUNREACH 10065
#define WSA_FLAG_OVERLAPPED 0x01
#define WSA_INVALID_EVENT ((WSAEVENT)NULL)
#define ERROR_NETNAME_DELETED 64
#define ERROR_BAD_NET_NAME 67
#define ERROR_OPERATION_ABORTED 995
#ifndef FF_HAVE_WSAPROTOCOL_INFO
#define FF_HAVE_WSAPROTOCOL_INFO
typedef struct _WSAPROTOCOL_INFOA* LPWSAPROTOCOL_INFO;
typedef unsigned int GROUP;
#endif
// WSAGetLastError() = WSABASEERR + errno after a failed BSD call (Winsock's WSAExxx numbers are the
// BSD errno values macOS uses), otherwise the value last given to WSASetLastError().
SOCKET WSASocket(int af, int type, int protocol, LPWSAPROTOCOL_INFO info, GROUP g, DWORD flags);
