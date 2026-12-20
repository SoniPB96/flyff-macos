// Winsock entry points the client calls, on BSD sockets (declared in ff_win32_api.h / ff_api_net.h).
// SOCKET is the file descriptor. Winsock's WSAExxx codes are WSABASEERR + the BSD errno numbers that
// macOS still uses (EWOULDBLOCK 35 -> 10035, ECONNRESET 54 -> 10054, ...), so errno maps 1:1.

static __thread int	t_nWsaError;

int WSAStartup( WORD version, WSADATA* data )
{
	signal( SIGPIPE, SIG_IGN );		// Winsock never raises signals; a write to a dead peer must just fail
	if( data )
	{
		memset( data, 0, sizeof(*data) );
		data->wVersion	= data->wHighVersion	= 0x0202;
		strcpy( data->szDescription, "BSD sockets" );
		data->iMaxSockets	= 1024;
	}
	return 0;
}

int WSACleanup()	{	return 0;	}

// Last error = the most recent failing BSD call (errno) or WSASetLastError, whichever came last.
int WSAGetLastError()	{	return errno ? WSABASEERR + errno : t_nWsaError;	}
void WSASetLastError( int e )	{	t_nWsaError	= e;	errno	= 0;	}

int closesocket( SOCKET s )	{	return close( s );	}

int ioctlsocket( SOCKET s, int cmd, unsigned* arg )	// FIONBIO / FIONREAD have the same values as on Windows
{
	return ioctl( s, (unsigned int)cmd, arg );
}

SOCKET WSASocket( int af, int type, int protocol, LPWSAPROTOCOL_INFO, GROUP, DWORD )
{
	SOCKET s	= socket( af, type, protocol );
	if( s != INVALID_SOCKET )
	{
		int one	= 1;
		setsockopt( s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one) );
	}
	return s;
}
