// Headless loopback test of the client networking (_Network/Net on BSD sockets).
// Client side: the game's own CDPMng/CDPSock/CClientSock/CBufferQueue/CAr code, driven like Neuz does
// (ConnectToServer(..., TRUE = single threaded, CSock::crcWrite), ReceiveMessage() from the main loop).
// Server side: written here from serversock.cpp/clientsock.cpp - accept, send the protocol id
// (SendProtocolId: 5-byte frame { 0, id }), read 13-byte CRC frames, send 5-byte frames.
// Run: tests/run_net_test.sh
#include "stdafx.h"
#include "dpmng.h"
#include "tools.h"
#include <poll.h>
#undef printf
#undef fprintf
#undef sprintf
#undef vsnprintf

// ------------------------------------------------------------------ kernel stand-ins (weak)
// compat/src/kernel_*.cpp provides the real ones; these keep the test independent of that package.
#define WEAK __attribute__((weak))
namespace {
struct TEvent { pthread_mutex_t m; pthread_cond_t c; BOOL manual, set; };
int g_nHeapLive;	// outstanding HeapAlloc blocks (stub only)
bool g_bStubHeap;
}
WEAK HANDLE CreateEvent( SECURITY_ATTRIBUTES*, BOOL manual, BOOL initial, const char* )
{	TEvent* e = new TEvent; pthread_mutex_init( &e->m, NULL ); pthread_cond_init( &e->c, NULL ); e->manual = manual; e->set = initial; return e;	}
WEAK BOOL SetEvent( HANDLE h )
{	TEvent* e = (TEvent*)h; pthread_mutex_lock( &e->m ); e->set = TRUE; pthread_cond_broadcast( &e->c ); pthread_mutex_unlock( &e->m ); return TRUE;	}
WEAK DWORD WaitForSingleObject( HANDLE h, DWORD ms )
{
	TEvent* e = (TEvent*)h; struct timespec ts; clock_gettime( CLOCK_REALTIME, &ts );
	ts.tv_sec += ms / 1000; ts.tv_nsec += ( ms % 1000 ) * 1000000; if( ts.tv_nsec >= 1000000000 ) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
	pthread_mutex_lock( &e->m );
	while( !e->set )
		if( pthread_cond_timedwait( &e->c, &e->m, &ts ) == ETIMEDOUT ) break;
	DWORD r = e->set ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
	if( e->set && !e->manual ) e->set = FALSE;
	pthread_mutex_unlock( &e->m ); return r;
}
WEAK BOOL CloseHandle( HANDLE h )	{	delete (TEvent*)h;	return TRUE;	}
WEAK DWORD WaitForMultipleObjects( DWORD, const HANDLE*, BOOL, DWORD )	{	abort();	}	// multi-threaded CDPMng: unused by the client
WEAK uintptr_t _beginthreadex( void*, unsigned, unsigned (*)( void* ), void*, unsigned, unsigned* )	{	abort();	}
WEAK BOOL SetThreadPriority( HANDLE, int )	{	return TRUE;	}
WEAK void InitializeCriticalSection( CRITICAL_SECTION* cs )
{	pthread_mutexattr_t a; pthread_mutexattr_init( &a ); pthread_mutexattr_settype( &a, PTHREAD_MUTEX_RECURSIVE ); pthread_mutex_init( &cs->m, &a );	}
WEAK BOOL InitializeCriticalSectionAndSpinCount( CRITICAL_SECTION* cs, DWORD )	{	InitializeCriticalSection( cs );	return TRUE;	}
WEAK void DeleteCriticalSection( CRITICAL_SECTION* cs )	{	pthread_mutex_destroy( &cs->m );	}
WEAK void EnterCriticalSection( CRITICAL_SECTION* cs )	{	pthread_mutex_lock( &cs->m );	}
WEAK void LeaveCriticalSection( CRITICAL_SECTION* cs )	{	pthread_mutex_unlock( &cs->m );	}
WEAK HANDLE HeapCreate( DWORD, SIZE_T, SIZE_T )	{	g_bStubHeap = true;	return (HANDLE)1;	}
WEAK BOOL HeapDestroy( HANDLE )	{	return TRUE;	}
WEAK void* HeapAlloc( HANDLE, DWORD, SIZE_T n )	{	__sync_fetch_and_add( &g_nHeapLive, 1 );	return malloc( n );	}
WEAK void* HeapReAlloc( HANDLE, DWORD, void* p, SIZE_T n )	{	return realloc( p, n );	}
WEAK BOOL HeapFree( HANDLE, DWORD, void* p )	{	__sync_fetch_and_sub( &g_nHeapLive, 1 );	free( p );	return TRUE;	}
WEAK void* VirtualAlloc( void*, SIZE_T n, DWORD, DWORD )	{	return calloc( 1, n );	}
WEAK BOOL VirtualFree( void* p, SIZE_T, DWORD )	{	free( p );	return TRUE;	}
WEAK void GetSystemInfo( SYSTEM_INFO* si )	{	memset( si, 0, sizeof(*si) );	si->dwPageSize = 16384;	si->dwNumberOfProcessors = 4;	}
WEAK DWORD GetTickCount()	{	return 0;	}
WEAK int ff_sprintf( char* buf, const char* fmt, ... )	{	va_list ap; va_start( ap, fmt ); int n = vsnprintf( buf, 1 << 20, fmt, ap ); va_end( ap ); return n;	}
WEAK int lstrlen( const char* s )	{	return (int)strlen( s );	}
WEAK LPCTSTR Error( LPCTSTR, ... )	{	abort();	}

// ------------------------------------------------------------------ test plumbing
static int g_nFail;
#define CHECK( c )	do { if( !( c ) ) { fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c ); g_nFail++; } } while( 0 )
#define REQUIRE( c )	do { if( !( c ) ) { fprintf( stderr, "FATAL %s:%d: %s\n", __FILE__, __LINE__, #c ); exit( 1 ); } } while( 0 )

static const DWORD PROTO	= 0x1234ABCD;

struct TEv	{ int type; DPID dpid, idFrom; DWORD dwFlags; std::string data; };	// type: DPSYS_* or -1 (user)

class CTestDP : public CDPMng
{
public:
	std::vector<TEv>	m_ev;
	void SysMessageHandler( LPDPMSG_GENERIC lpMsg, DWORD dwMsgSize, DPID idFrom )
	{
		TEv e;	e.type = (int)lpMsg->dwType;	e.idFrom = idFrom;	e.dwFlags = 0;
		if( lpMsg->dwType == DPSYS_CREATEPLAYERORGROUP )
		{	CHECK( dwMsgSize == sizeof(DPMSG_CREATEPLAYERORGROUP) );	e.dpid = ( (LPDPMSG_CREATEPLAYERORGROUP)lpMsg )->dpId;	}
		else
		{	CHECK( dwMsgSize == sizeof(DPMSG_DESTROYPLAYERORGROUP) );	e.dpid = ( (LPDPMSG_DESTROYPLAYERORGROUP)lpMsg )->dpId;	e.dwFlags = ( (LPDPMSG_DESTROYPLAYERORGROUP)lpMsg )->dwFlags;	}
		m_ev.push_back( e );
	}
	void UserMessageHandler( LPDPMSG_GENERIC lpMsg, DWORD dwMsgSize, DPID idFrom )
	{
		TEv e;	e.type = -1;	e.dpid = e.idFrom = idFrom;	e.dwFlags = 0;	e.data.assign( (const char*)lpMsg, dwMsgSize );
		m_ev.push_back( e );
	}
	// main-loop pump (Neuz.cpp:1123 calls ReceiveMessage once per frame)
	bool Pump( size_t n, int ms = 5000 )
	{
		for( int t = 0; t < ms && m_ev.size() < n; t++ )
		{	ReceiveMessage();	if( m_ev.size() < n ) usleep( 1000 );	}
		ReceiveMessage();
		return m_ev.size() >= n;
	}
};

// ---- the server peer
static int g_lsn;
static u_short g_port;
static int g_srv	= -1;		// accepted socket
static bool g_bSendProtocolId;

static void* AcceptThread( void* )
{
	g_srv	= accept( g_lsn, NULL, NULL );
	int one	= 1;
	setsockopt( g_srv, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one) );
	if( g_bSendProtocolId )	// CClientSock::SendProtocolId through a server CClientSock( crcRead ): 5-byte frame
	{
		BYTE f[13]	= { '1', 8, 0, 0, 0,  0, 0, 0, 0 };
		memcpy( f + 9, &PROTO, 4 );
		send( g_srv, f, sizeof(f), 0 );
	}
	return NULL;
}

static pthread_t StartAccept( bool bProtocolId )
{
	g_srv	= -1;	g_bSendProtocolId	= bProtocolId;
	pthread_t t;	pthread_create( &t, NULL, AcceptThread, NULL );
	return t;
}

static bool ReadN( int fd, void* p, size_t n, int ms = 5000 )
{
	size_t got	= 0;
	while( got < n )
	{
		struct pollfd pfd	= { fd, POLLIN, 0 };
		if( poll( &pfd, 1, ms ) <= 0 ) return false;
		ssize_t r	= recv( fd, (char*)p + got, n - got, 0 );
		if( r <= 0 ) return false;
		got	+= r;
	}
	return true;
}

static bool PeerSeesEof( int fd )
{
	char c;	struct pollfd pfd	= { fd, POLLIN, 0 };
	return poll( &pfd, 1, 5000 ) == 1 && recv( fd, &c, 1, 0 ) == 0;
}

static DWORD Crc( const void* p, DWORD n )	// the server uses the same CRC32 class (crc.cpp)
{
	CRC32 crc;	byte d[4];	crc.Restart();	crc.Update( (const byte*)p, n );	crc.Final( d );
	DWORD dw;	memcpy( &dw, d, 4 );	return dw;
}

// Server reading a client frame (CClientSock::Fetch with m_dwReadHeaderSize == HEADERSIZE13).
static bool RecvFrame13( int fd, std::string& data, std::string* raw = NULL )
{
	BYTE h[13];
	if( !ReadN( fd, h, 13 ) ) return false;
	DWORD dwHdrCrc, dwLen, dwDataCrc;
	memcpy( &dwHdrCrc, h + 1, 4 );	memcpy( &dwLen, h + 5, 4 );	memcpy( &dwDataCrc, h + 9, 4 );
	CHECK( h[0] == HEADERMARK );
	CHECK( ~( Crc( &dwLen, 4 ) ^ PROTO ) == dwHdrCrc );
	data.resize( dwLen );
	if( dwLen && !ReadN( fd, &data[0], dwLen ) ) return false;
	CHECK( ~( Crc( data.data(), dwLen ) ^ PROTO ) == dwDataCrc );
	if( raw )	raw->assign( (const char*)h, 13 ), raw->append( data );
	return true;
}

static std::string Frame5( const std::string& data )	// server CBufferQueue::AddData without crc
{
	DWORD n	= (DWORD)data.size();
	std::string f( 1, HEADERMARK );	f.append( (const char*)&n, 4 );	f += data;	return f;
}

static std::string Frame13( const std::string& data, DWORD dwProtocolId )	// with crc (crcWrite)
{
	DWORD n	= (DWORD)data.size(), c1 = ~( Crc( &n, 4 ) ^ dwProtocolId ), c2 = ~( Crc( data.data(), n ) ^ dwProtocolId );
	std::string f( 1, HEADERMARK );	f.append( (const char*)&c1, 4 );	f.append( (const char*)&n, 4 );	f.append( (const char*)&c2, 4 );	f += data;	return f;
}

static void SendAll( int fd, const std::string& s )
{
	size_t off	= 0;
	while( off < s.size() )	{	ssize_t r = send( fd, s.data() + off, s.size() - off, 0 );	REQUIRE( r > 0 );	off += r;	}
}

static std::string Pattern( size_t n, int seed )
{
	std::string s( n, '\0' );
	for( size_t i = 0; i < n; i++ ) s[i] = (char)( ( i * 131 + seed * 7 ) ^ ( i >> 8 ) );
	return s;
}

static int PoolCount( void* pPool )	// MemPooler::m_nAllocCount (protected)
{
	struct Peek : MemPooler<CBuffer>	{	static int Get( void* p ) { return ( (Peek*)p )->m_nAllocCount; }	};
	return Peek::Get( pPool );
}

int main()
{
	setvbuf( stdout, NULL, _IONBF, 0 );
	REQUIRE( InitializeNetLib() );

	// ---- CAr: size_t and time_t on the wire (Win32 VS2010 build: 4 and 8 bytes; FF_WIRE_TIME32: 4 and 4)
	{
#ifdef FF_WIRE_TIME32
		const int nTime	= 4;
#else
		const int nTime	= 8;
#endif
		CAr ar;
		ar << (size_t)0xDEADBEEF;
		int n;	ar.GetBuffer( &n );	CHECK( n == 4 );
		ar << (time_t)-5;
		LPBYTE p	= ar.GetBuffer( &n );	CHECK( n == 4 + nTime );
		CAr in( p, n );
		size_t s = 0;	time_t t = 0;
		in >> s >> t;
		CHECK( s == 0xDEADBEEF );	CHECK( t == -5 );
	}

	// ---- tools.cpp md5 (CryptoAPI -> CommonCrypto): used for the login password hash
	{
		char out[33];
		md5( out, "abc" );
		CHECK( strcmp( out, "900150983cd24fb0d6963f7d28e17f72" ) == 0 );
	}

	g_lsn	= socket( AF_INET, SOCK_STREAM, 0 );
	SOCKADDR_IN sin;	memset( &sin, 0, sizeof(sin) );
	sin.sin_family	= AF_INET;	sin.sin_addr.s_addr	= htonl( INADDR_LOOPBACK );
	REQUIRE( ::bind( g_lsn, (SOCKADDR*)&sin, sizeof(sin) ) == 0 && listen( g_lsn, 4 ) == 0 );
	socklen_t len	= sizeof(sin);	getsockname( g_lsn, (SOCKADDR*)&sin, &len );
	g_port	= ntohs( sin.sin_port );

	// ================================================================ 1. handshake, data both ways, server close
	{
		CTestDP dp;
		pthread_t t	= StartAccept( true );
		REQUIRE( dp.ConnectToServer( "127.0.0.1", g_port, TRUE, CSock::crcWrite ) );	// returns once the protocol id arrived
		pthread_join( t, NULL );
		REQUIRE( dp.Pump( 2 ) );
		CHECK( dp.m_ev[0].type == DPSYS_CREATEPLAYERORGROUP && dp.m_ev[0].idFrom == DPID_SYSMSG );
		DPID dpidMe	= dp.m_ev[0].dpid;
		// the protocol-id packet itself is also handed to the game as a user message (type 0)
		CHECK( dp.m_ev[1].type == -1 && dp.m_ev[1].data.size() == 8 && dp.m_ev[1].idFrom == dpidMe );
		CHECK( memcmp( dp.m_ev[1].data.data() + 4, &PROTO, 4 ) == 0 );
		printf( "connect + protocol id: ok (dpid %u)\n", dpidMe );

		// byte-exact frame of a CAr packet (expected bytes computed independently, see report)
		{
			CAr ar;
			ar << (DWORD)0x00FF0011 << (BYTE)0x7f << (short)-2 << 1.5f;
			ar.WriteString( "FlyFF" );
			ar << (__int64)0x0102030405060708LL;
			int nBufSize;	LPBYTE lpBuf	= ar.GetBuffer( &nBufSize );
			CHECK( dp.Send( lpBuf, nBufSize, DPID_SERVERPLAYER ) );
			static const BYTE expected[]	= {
				0x31, 0xaa, 0xd5, 0x54, 0x99, 0x1c, 0x00, 0x00, 0x00, 0x04, 0x25, 0xa1, 0x39, 0x11, 0x00, 0xff,
				0x00, 0x7f, 0xfe, 0xff, 0x00, 0x00, 0xc0, 0x3f, 0x05, 0x00, 0x00, 0x00, 0x46, 0x6c, 0x79, 0x46,
				0x46, 0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01 };
			BYTE got[sizeof(expected)];
			REQUIRE( ReadN( g_srv, got, sizeof(got) ) );
			CHECK( memcmp( got, expected, sizeof(expected) ) == 0 );
			// empty payload: crc(empty) == 0, so the data crc is ~PROTO
			dp.Send( lpBuf, 0, DPID_SERVERPLAYER );
			static const BYTE empty[]	= { 0x31, 0xab, 0x75, 0xc9, 0xae, 0x00, 0x00, 0x00, 0x00, 0x32, 0x54, 0xcb, 0xed };
			BYTE got2[13];
			REQUIRE( ReadN( g_srv, got2, 13 ) );
			CHECK( memcmp( got2, empty, 13 ) == 0 );
			printf( "byte-exact CAr frame + empty frame: ok\n" );
		}

		// client -> server: 1 byte, 3000, 20000 and 3 MB (more than MAX_WSABUF buffers, socket fills up -> POLLOUT)
		size_t aSize[]	= { 1, 3000, 20000, 3u << 20 };
		for( int i = 0; i < 4; i++ )
		{	std::string s = Pattern( aSize[i], i );	CHECK( dp.Send( &s[0], (DWORD)s.size(), DPID_SERVERPLAYER ) );	}
		for( int i = 0; i < 4; i++ )
		{
			std::string got;
			REQUIRE( RecvFrame13( g_srv, got ) );
			CHECK( got == Pattern( aSize[i], i ) );
		}
		printf( "client -> server 1/3000/20000/3M bytes: ok\n" );

		// server -> client: empty, 1, 5000, 100000 (> MAX_BUFFER, many reads); three coalesced; one split
		std::vector<std::string> sent;
		size_t aSrv[]	= { 0, 1, 5000, 100000 };
		for( int i = 0; i < 4; i++ )	{	sent.push_back( Pattern( aSrv[i], 10 + i ) );	SendAll( g_srv, Frame5( sent.back() ) );	}
		std::string co;
		for( int i = 0; i < 3; i++ )	{	sent.push_back( Pattern( 7 + i * 300, 20 + i ) );	co += Frame5( sent.back() );	}
		SendAll( g_srv, co );	// one send() -> one segment on loopback
		sent.push_back( Pattern( 9000, 30 ) );
		std::string sp	= Frame5( sent.back() );
		size_t cut[]	= { 0, 2, 5, 100, 8193, sp.size() };
		for( int i = 0; i < 5; i++ )	{	SendAll( g_srv, sp.substr( cut[i], cut[i + 1] - cut[i] ) );	usleep( 20000 );	}
		size_t base	= dp.m_ev.size();
		REQUIRE( dp.Pump( base + sent.size() ) );
		for( size_t i = 0; i < sent.size(); i++ )
		{
			CHECK( dp.m_ev[base + i].type == -1 );
			CHECK( dp.m_ev[base + i].data == sent[i] );
			CHECK( dp.m_ev[base + i].idFrom == dpidMe );
		}
		printf( "server -> client empty/1/5000/100000, coalesced, split: ok\n" );

		// server-initiated disconnect
		close( g_srv );
		base	= dp.m_ev.size();
		REQUIRE( dp.Pump( base + 1 ) );
		CHECK( dp.m_ev[base].type == DPSYS_DESTROYPLAYERORGROUP );
		CHECK( dp.m_ev[base].dpid == dpidMe && dp.m_ev[base].dwFlags == 0 );
		CHECK( !dp.Send( &co[0], 4, DPID_SERVERPLAYER ) );	// socket object is gone, like on Windows
		CHECK( dp.GetDebugInfo( DPID_UNKNOWN ) == 0 );
		dp.DeleteDPObject();
		printf( "server disconnect -> DESTROYPLAYER: ok\n" );
	}

	// ================================================================ 2. client-initiated disconnect
	{
		CTestDP dp;
		pthread_t t	= StartAccept( true );
		REQUIRE( dp.ConnectToServer( "127.0.0.1", g_port, TRUE, CSock::crcWrite ) );
		pthread_join( t, NULL );
		REQUIRE( dp.Pump( 2 ) );
		dp.DeleteDPObject();	// what the game does (WndTitle.cpp, Neuz.cpp)
		CHECK( PeerSeesEof( g_srv ) );
		CHECK( !dp.ReceiveMessage() );	// no DPSock any more, no notification: the game asked for it
		CHECK( dp.m_ev.size() == 2 );
		close( g_srv );
		printf( "client disconnect -> server sees EOF, no message: ok\n" );
	}

	// ================================================================ 3. protocol id never arrives (INVALIDSOCKMSG)
	{
		CTestDP dp;
		pthread_t t	= StartAccept( false );
		CHECK( !dp.ConnectToServer( "127.0.0.1", g_port, TRUE, CSock::crcWrite, 300 ) );
		pthread_join( t, NULL );
		REQUIRE( dp.Pump( 2 ) );
		CHECK( dp.m_ev[0].type == DPSYS_CREATEPLAYERORGROUP && dp.m_ev[1].type == DPSYS_DESTROYPLAYERORGROUP );
		CHECK( PeerSeesEof( g_srv ) );
		close( g_srv );
		dp.DeleteDPObject();
		printf( "protocol-id timeout -> FALSE + CREATE/DESTROY: ok\n" );
	}

	// ================================================================ 4. corrupted CRC (client reading with crcRead)
	{
		CTestDP dp;
		pthread_t t	= StartAccept( false );
		REQUIRE( dp.ConnectToServer( "127.0.0.1", g_port, TRUE, CSock::crcRead ) );
		pthread_join( t, NULL );
		REQUIRE( dp.Pump( 1 ) );
		std::string good	= Pattern( 50, 40 );
		SendAll( g_srv, Frame13( good, 0 ) );	// read side checks against m_dwProtocolId, still 0
		REQUIRE( dp.Pump( 2 ) );
		CHECK( dp.m_ev[1].type == -1 && dp.m_ev[1].data == good );
		std::string bad	= Frame13( good, 0 );
		bad[20]	^= 1;	// payload byte -> data crc mismatch
		SendAll( g_srv, bad + Frame13( good, 0 ) );
		REQUIRE( dp.Pump( 3 ) );
		CHECK( dp.m_ev[2].type == DPSYS_DESTROYPLAYERORGROUP );	// Fetch -> ERROR_BAD_NET_NAME -> CloseConnection
		CHECK( PeerSeesEof( g_srv ) );
		usleep( 50000 );	dp.ReceiveMessage();
		CHECK( dp.m_ev.size() == 3 );	// nothing after the bad frame is delivered
		close( g_srv );
		dp.DeleteDPObject();
		printf( "corrupted CRC -> connection dropped: ok\n" );
	}

	// ================================================================ 5. connection refused
	{
		CTestDP dp;
		close( g_lsn );
		CHECK( !dp.ConnectToServer( "127.0.0.1", g_port, TRUE, CSock::crcWrite ) );
		CHECK( dp.GetDebugInfo( DPID_UNKNOWN ) == WSAECONNREFUSED );
		dp.Pump( 1, 100 );
		CHECK( dp.m_ev.empty() );
		dp.DeleteDPObject();
		printf( "connect refused -> FALSE, GetDebugInfo %d: ok\n", WSAECONNREFUSED );
	}

	// ================================================================ pools after shutdown
	CHECK( PoolCount( CBuffer::m_pPool ) == 0 );
	CHECK( PoolCount( CClientSock::m_pPool ) == 0 );
	if( g_bStubHeap )
		CHECK( g_nHeapLive == 0 );	// large CBuffers / CAr buffers from CHeapMng
	printf( "pools: CBuffer %d, CClientSock %d, heap blocks %d\n", PoolCount( CBuffer::m_pPool ), PoolCount( CClientSock::m_pPool ), g_nHeapLive );
	UninitializeNetLib();

	if( g_nFail )	{	printf( "net_test: %d check(s) FAILED\n", g_nFail );	return 1;	}
	printf( "net_test: all checks passed\n" );
	return 0;
}
