// CDPSock + CClientSock for macOS: replaces _Network/Net/Src/dpsock.cpp and clientsock.cpp (IOCP).
//
// Original (Windows NT path, client side): JoinToServer starts ONE IoWorkerThread on a completion port;
// it posts the CREATEPLAYER system message, keeps one overlapped WSARecv pending, parses frames with
// CClientSock::Fetch into CBuffers and queues them on CDPSock::m_lspRecvBuffer (SetEvent(m_hRecv)).
// The game drains that queue with CDPMng::ReceiveMessage() from its main loop. Send() runs on the
// game thread: append to m_lspSendBuffer, start WSASend if idle; completions continue the queue.
//
// Here: the same, with one poll() thread per CDPSock on a non-blocking socket. Send() appends and
// writes what the socket takes right away; the rest is flushed by the I/O thread on POLLOUT.
// Frame parsing (Fetch), header building (CBufferQueue::AddData), system messages and buffer
// pooling are the original code paths, so the bytes and the delivery order are unchanged.
// Server / Win9x ("E") classes are never used by the client: CreateServer*/JoinToServerE fail.
#include "stdafx.h"
#include "dpsock.h"
#include <poll.h>
#include <sys/uio.h>

#ifndef __VM_0820
#ifndef __MEM_TRACE
MemPooler<CClientSock>*		CClientSock::m_pPool	= new MemPooler<CClientSock>( 4 );	// clientsock.cpp:32
MemPooler<CClientSockE>*	CClientSockE::m_pPool	= NULL;	// never instantiated on macOS; UninitializeNetLib deletes it
#endif
#endif

static int	WakeIo( int fd )	{	char c = 0;	return fd >= 0 ? (int)write( fd, &c, 1 ) : 0;	}

///////////////////////////////////////////////////////////////////////////////////////// CDPSock
CDPSock::CDPSock()
{
	m_fServer	= FALSE;
	m_pSock		= NULL;
	m_phCompletionPort	= NULL;
	m_lActiveIoWorker	= 0;
	m_hRecv		= CreateEvent( NULL, FALSE, FALSE, NULL );	// CDPMng's multi-threaded ReceiveThread waits on it
	m_hClose	= NULL;
	m_uIoWorker		= 0;
	m_uPort		= 0;
	memset( m_lpAddr, 0, sizeof(m_lpAddr) );
	m_pSockThreaded		= NULL;
	m_dwReadHeaderSize	= 0;
	m_dwDataSizeOffset	= 0;
	m_hProtocolId	= (HANDLE)0;
	m_bIoThread	= FALSE;
	m_bIoQuit	= m_bIoInvalidate	= FALSE;
	m_afdWake[0]	= m_afdWake[1]	= -1;
}

CDPSock::~CDPSock()
{
	Close();
	CLOSE_HANDLE( m_hRecv );
}

void CDPSock::StopIoThread( void )
{
	if( m_bIoThread )
	{
		m_bIoQuit	= TRUE;
		WakeIo( m_afdWake[1] );
		pthread_join( m_hIoThread, NULL );
		m_bIoThread	= FALSE;
	}
	for( int i = 0; i < 2; i++ )
		if( m_afdWake[i] >= 0 )	{	close( m_afdWake[i] );	m_afdWake[i]	= -1;	}
	m_bIoQuit	= m_bIoInvalidate	= FALSE;
}

BOOL CDPSock::Close( void )
{
	StopIoThread();
	CLOSE_HANDLE( m_hProtocolId );
	m_lockSock.Enter();
	if( m_pSock )
	{
		m_pSock->Close();
		SAFE_DELETE( m_pSock );
	}
	m_lockSock.Leave();
	m_lspRecvBuffer.Clear( TRUE );	// delete memory
	return TRUE;
}

BOOL CDPSock::InitializeConnection( LPVOID lpConnection, DWORD dwFlags )
{
	if( lpConnection )
		strcpy( m_lpAddr, (char*)lpConnection );
	m_uPort		= (u_short)dwFlags;
	return TRUE;
}

BOOL CDPSock::CreateIoWorker( u_long )	{	return FALSE;	}
BOOL CDPSock::CloseIoWorker( void )	{	StopIoThread();	return TRUE;	}
BOOL CDPSock::CreateEventWorker( CSock* )	{	return FALSE;	}
void CDPSock::RemoveThread( HANDLE )	{}
BOOL CDPSock::CreateServer( DWORD )	{	return FALSE;	}	// client never listens
BOOL CDPSock::CreateServerE( DWORD )	{	return FALSE;	}
BOOL CDPSock::JoinToServerE( DWORD, u_long )	{	return FALSE;	}	// chWindows9x() is FALSE on macOS

BOOL CDPSock::JoinToServer( DWORD dwcrc, u_long uWaitingTime )
{
	Close();

	if( CSock::crcRead & dwcrc )	// dpsock.cpp:288
	{
		m_dwReadHeaderSize	= HEADERSIZE13;
		m_dwDataSizeOffset	= sizeof(char) + sizeof(DWORD);
	}
	else
	{
		m_dwReadHeaderSize	= HEADERSIZE5;
		m_dwDataSizeOffset	= sizeof(char);
	}

	CClientSock* pSock	= new CClientSock( dwcrc );
	if( !pSock->Create() )
	{
		SAFE_DELETE( pSock );
		return FALSE;
	}
	m_fServer	= FALSE;
	m_pSock		= pSock;
	pSock->SetID( pSock->GetHandle() );
	pSock->SetPeerID( DPID_SERVERPLAYER );

	if( !pSock->Connect( m_lpAddr, m_uPort ) )	// blocking, like the original; m_pSock stays for GetDebugInfo
		return FALSE;

	// The original sets SO_SNDBUF/SO_RCVBUF to 0 (IOCP then uses the posted buffers directly).
	// With BSD sockets that would only shrink the kernel buffers, so it is left out.
	fcntl( pSock->GetHandle(), F_SETFL, fcntl( pSock->GetHandle(), F_GETFL ) | O_NONBLOCK );
	int one	= 1;
	setsockopt( pSock->GetHandle(), SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one) );

	m_hProtocolId	= CreateEvent( NULL, FALSE, FALSE, NULL );
	if( pipe( m_afdWake ) != 0 )
		return FALSE;
	fcntl( m_afdWake[0], F_SETFL, O_NONBLOCK );
	fcntl( m_afdWake[1], F_SETFL, O_NONBLOCK );
	pSock->m_fdWake		= m_afdWake[1];
	if( pthread_create( &m_hIoThread, NULL, IoThreadEntry, this ) != 0 )
		return FALSE;
	m_bIoThread	= TRUE;

	if( CSock::crcWrite & dwcrc )	// dpsock.cpp:337 - wait for the server's protocol id
	{
		if( WaitForSingleObject( m_hProtocolId, uWaitingTime ) == WAIT_TIMEOUT )
		{
			TRACE( "WAIT_TIMEOUT\n" );
			m_bIoInvalidate	= TRUE;		// INVALIDSOCKMSG: the I/O thread closes and reports DESTROYPLAYER
			WakeIo( m_afdWake[1] );
			return FALSE;
		}
	}
	return TRUE;
}

BOOL CDPSock::Send( char* lpData, DWORD dwDataSize, DPID dpidTo )
{
	CMclAutoLock	Lock( m_lockSock );
	if( m_pSock )
	{
		m_pSock->Send( lpData, dwDataSize, dpidTo );
		return TRUE;
	}
	return FALSE;
}

CBuffer* CDPSock::Receive( )
{
	CMclAutoLock	Lock( m_lspRecvBuffer.m_cs );
	CBuffer* pBuffer = m_lspRecvBuffer.GetHead();
	if( pBuffer )
		m_lspRecvBuffer.RemoveHead();
	return pBuffer;
}

void CDPSock::CloseConnection( DPID dpid )
{
	CMclAutoLock	Lock( m_lockSock );
	if( m_pSock )
	{
		if( m_pSock->CloseConnection( dpid ) )
		{
			CBuffer* pBuffer = CBufferFactory::GetInstance().CreateBuffer( BUFFER_TYPE_5BYTE );
			AddDestroyPlayerOrGroupMsg( dpid, pBuffer );
		}
		if( !m_fServer )
			SAFE_DELETE( m_pSock );
	}
}

BOOL CDPSock::Shutdown( DPID dpid )
{
	CMclAutoLock	Lock( m_lockSock );
	return ( m_pSock? m_pSock->Shutdown( dpid ): FALSE );
}

DWORD CDPSock::GetDebugInfo( DPID dpid )
{
	CMclAutoLock	Lock( m_lockSock );
	DWORD dwValue = 0;
	if( m_pSock )
	{
		if( dpid == DPID_UNKNOWN )
			dpid = m_pSock->GetID();
		dwValue = m_pSock->GetDebugInfo( dpid );
	}
	return dwValue;
}

// dpsock.cpp:484 - system messages are built in the frame layout the read side uses (__CRC branch)
static void AddSysMsg( CDPSock* pDPSock, CBuffer* pBuffer, const void* pMsg, DWORD dwSize )
{
	pBuffer->dpid	= DPID_SYSMSG;
	pBuffer->cb++;
	*pBuffer->m_pTail	= SYSHEADERMARK;
	pBuffer->m_pTail++;
	if( pDPSock->m_dwDataSizeOffset != sizeof(char) )
		pBuffer->m_pTail	+= sizeof(DWORD);
	*(UNALIGNED DWORD*)pBuffer->m_pTail	= dwSize;
	pBuffer->m_pTail	+= sizeof(DWORD);
	if( pDPSock->m_dwDataSizeOffset != sizeof(char) )
		pBuffer->m_pTail	+= sizeof(DWORD);
	memcpy( pBuffer->m_pTail, pMsg, dwSize );
	pBuffer->m_pTail	+= dwSize;
	pDPSock->m_lspRecvBuffer.AddTail( pBuffer );
	SetEvent( pDPSock->GetRecvHandle() );
}

void CDPSock::AddCreatePlayerOrGroupMsg( DPID dpid, CBuffer* pBuffer )
{
	DPMSG_CREATEPLAYERORGROUP createPlayer;
	ZeroMemory( (void*)&createPlayer, sizeof(DPMSG_CREATEPLAYERORGROUP) );
	createPlayer.dwType	= DPSYS_CREATEPLAYERORGROUP;
	createPlayer.dwPlayerType	= DPPLAYERTYPE_PLAYER;
	createPlayer.dpId	= dpid;
	createPlayer.dpIdParent	= DPID_SERVERPLAYER;
	AddSysMsg( this, pBuffer, &createPlayer, sizeof(createPlayer) );
}

void CDPSock::AddDestroyPlayerOrGroupMsg( DPID dpid, CBuffer* pBuffer )
{
	DPMSG_DESTROYPLAYERORGROUP destroyPlayer;
	ZeroMemory( (void*)&destroyPlayer, sizeof(DPMSG_DESTROYPLAYERORGROUP) );
	destroyPlayer.dwType	= DPSYS_DESTROYPLAYERORGROUP;
	destroyPlayer.dwPlayerType	= DPPLAYERTYPE_PLAYER;
	destroyPlayer.dpId	= dpid;
	destroyPlayer.dpIdParent	= DPID_SERVERPLAYER;
	destroyPlayer.dwFlags = GetDebugInfo( dpid );	// the game shows/hides the disconnect box on this
	AddSysMsg( this, pBuffer, &destroyPlayer, sizeof(destroyPlayer) );
}

void CDPSock::SetProtocolId( DWORD dwProtocolId )
{
	if( m_pSock )
	{
		m_pSock->SetProtocolId( dwProtocolId );
		SetEvent( m_hProtocolId );
	}
}

void* CDPSock::IoThreadEntry( void* p )
{
	pthread_setname_np( "FF net I/O" );
	( (CDPSock*)p )->IoLoop();
	return NULL;
}

// IoWorkerThread (dpsock.cpp:579) for the one client socket.
void CDPSock::IoLoop( void )
{
	CClientSock* pClientSock	= (CClientSock*)m_pSock;
	SOCKET hSocket	= pClientSock->GetHandle();

	// NEWSOCKETMSG
	AddCreatePlayerOrGroupMsg( hSocket, pClientSock->CreateBuffer() );

	while( !m_bIoQuit )
	{
		if( m_bIoInvalidate )	// INVALIDSOCKMSG
		{
			CloseConnection( hSocket );
			return;
		}
		struct pollfd fds[2];
		fds[0].fd	= hSocket;
		fds[0].events	= POLLIN | ( pClientSock->HasPendingSend()? POLLOUT: 0 );
		fds[1].fd	= m_afdWake[0];
		fds[1].events	= POLLIN;
		fds[0].revents	= fds[1].revents	= 0;
		if( poll( fds, 2, -1 ) < 0 )
		{
			if( errno == EINTR )
				continue;
			break;
		}
		if( fds[1].revents )
		{
			char tmp[64];
			while( read( m_afdWake[0], tmp, sizeof(tmp) ) > 0 )	{}
		}
		if( m_bIoQuit )
			break;

		if( fds[0].revents & POLLOUT )	// send i/o
		{
			pClientSock->m_AccessLock.Enter();
			pClientSock->SendRemnant( 0 );
			pClientSock->m_AccessLock.Leave();
		}
		if( pClientSock->m_bDoNotWrite )	// a send failed (on either thread): the connection is gone
		{
			CloseConnection( hSocket );
			return;
		}
		if( !( fds[0].revents & ( POLLIN | POLLHUP | POLLERR ) ) )
			continue;

		// receive i/o
		int n	= pClientSock->Recv();
		if( n < 0 )
			continue;	// EAGAIN
		if( n == 0 )	// closed by peer gracefully or because of error
		{
			CloseConnection( hSocket );
			return;
		}
		CBuffer* pBuffer	= pClientSock->Fetch( (DWORD)n );
		if( pBuffer )
		{
			if( pBuffer->cb > 0 ) {
				if( pClientSock->IsCrcWrite() && pClientSock->m_dwProtocolId == 0 )	// dpsock.cpp:728
				{
					LPBYTE ptr	= pBuffer->m_lpBufStart;
					if( *(UNALIGNED LPDWORD)( ptr + m_dwDataSizeOffset ) == 8 )
					{
						if( *(UNALIGNED LPDWORD)( &ptr[m_dwReadHeaderSize] ) == 0x00000000 )
							SetProtocolId( *(UNALIGNED LPDWORD)( &ptr[m_dwReadHeaderSize + 4] ) );
					}
				}
				pBuffer->dpid	= hSocket;
				m_lspRecvBuffer.AddTail( pBuffer );
				SetEvent( GetRecvHandle() );
			}
			else {
				SAFE_DELETE( pBuffer );
			}
		}
		else if( WSAGetLastError() == ERROR_BAD_NET_NAME )	// bad CRC
		{
			CloseConnection( hSocket );
			return;
		}
	}
}

///////////////////////////////////////////////////////////////////////////////////////// CClientSock
CClientSock::CClientSock( DWORD dwcrc )
{
	m_pRecvBuffer	= CBufferFactory::GetInstance().CreateBuffer( BUFFER_TYPE_5BYTE );
	if( CSock::crcRead & dwcrc )
		m_dwReadHeaderSize	= HEADERSIZE13;
	else
		m_dwReadHeaderSize	= HEADERSIZE5;
	m_dwProtocolId	= 0;
	if( CSock::crcWrite & dwcrc )
		m_lspSendBuffer.crc( &m_crcWrite, &m_dwProtocolId );
	m_nBufferType = BUFFER_TYPE_5BYTE;
	m_dwAddr	= 0;
	m_bDoNotWrite	= FALSE;
	m_nReference	= 0;
	m_dwDbgInfo		= 0;
	m_fdWake	= -1;
}

CClientSock::~CClientSock()
{
	Close();
}

void CClientSock::Close( void )
{
	CMclAutoLock	Lock( m_AccessLock );
	CLOSE_SOCKET( m_hSocket );
	SAFE_DELETE( m_pRecvBuffer );
}

BOOL CClientSock::CloseConnection( SOCKET hSocket )
{
	Close();
	return( TRUE );
}

BOOL CClientSock::Shutdown( SOCKET hSocket )
{
	return FALSE;
}

DWORD CClientSock::GetDebugInfo( SOCKET hSocket )
{
	return m_dwDbgInfo;
}

BOOL CClientSock::Connect( char* lpAddr, u_short uPort )
{
	if( m_hSocket == INVALID_SOCKET )
		return FALSE;

	SOCKADDR_IN sin;
	memset( &sin, 0, sizeof(sin) );
	sin.sin_family		= AF_INET;
	sin.sin_addr.s_addr	= inet_addr( lpAddr );
	if( sin.sin_addr.s_addr == INADDR_NONE )
	{
		LPHOSTENT lphost	= gethostbyname( lpAddr );
		if( lphost )
			sin.sin_addr.s_addr		= ((LPIN_ADDR)lphost->h_addr)->s_addr;
		else
		{
			m_dwDbgInfo = WSAEINVAL;
			WSASetLastError( WSAEINVAL );
			return FALSE;
		}
	}
	sin.sin_port = htons( uPort );

	if( connect( m_hSocket, (LPSOCKADDR) &sin, sizeof(sin) ) == SOCKET_ERROR )
	{
		int	err	= WSAGetLastError();
		m_dwDbgInfo = err;
		TRACE( "Can't connect with error %d: ip(%s)n", err, lpAddr );
		return FALSE;
	}
	m_dwAddr	= sin.sin_addr.s_addr;
	return TRUE;
}

BOOL CClientSock::HasPendingSend( void )
{
	CMclAutoLock	Lock( m_lspSendBuffer.m_cs );
	return !m_lspSendBuffer.IsEmpty();
}

void CClientSock::Send( char* lpData, DWORD dwDataSize, DPID dpidTo )
{
	if( m_hSocket == INVALID_SOCKET )
		return;
	CMclAutoLock	Lock1( m_AccessLock );
	if( m_bDoNotWrite )
		return;
	CMclAutoLock	Lock( m_lspSendBuffer.m_cs );
	BOOL bIdle	= m_lspSendBuffer.IsEmpty();
	m_lspSendBuffer.AddData( (LPBYTE)lpData, dwDataSize, m_nBufferType );
	if( bIdle )
		SendRemnant( 0 );
}

// Non-blocking receive into the free tail of m_pRecvBuffer (WSARecv, clientsock.cpp:203).
// Returns bytes read, 0 when the connection is gone (m_dwDbgInfo set), -1 for "try again".
int CClientSock::Recv( void )
{
	int nLen;
	LPBYTE ptr	= m_pRecvBuffer->GetWritableBuffer( &nLen );
	ssize_t n	= recv( m_hSocket, ptr, nLen, 0 );
	if( n > 0 )
		return (int)n;
	if( n < 0 && ( errno == EAGAIN || errno == EINTR ) )
		return -1;
	// IOCP reports a reset as ERROR_NETNAME_DELETED; a graceful close leaves the error at 0.
	m_dwDbgInfo		= ( n == 0 ? 0 : ERROR_NETNAME_DELETED );
	return 0;
}

// Write as much of the send queue as the socket accepts (caller holds m_AccessLock).
// The DWORD argument of the IOCP version (bytes completed) has no meaning here.
int CClientSock::SendRemnant( DWORD )
{
	CMclAutoLock	Lock( m_lspSendBuffer.m_cs );
	DWORD dwBufferCount;
	struct iovec iov[MAX_WSABUF];
	while( !m_lspSendBuffer.IsEmpty() )
	{
		m_lspSendBuffer.GetData( m_lpBuffers, &dwBufferCount );
		for( DWORD i = 0; i < dwBufferCount; i++ )
		{
			iov[i].iov_base	= m_lpBuffers[i].buf;
			iov[i].iov_len	= m_lpBuffers[i].len;
		}
		ssize_t n	= writev( m_hSocket, iov, (int)dwBufferCount );
		if( n < 0 )
		{
			if( errno == EINTR )
				continue;
			if( errno == EAGAIN )
			{
				WakeIo( m_fdWake );		// let the I/O thread wait for POLLOUT
				return 0;
			}
			m_dwDbgInfo		= WSAGetLastError();
			m_bDoNotWrite	= TRUE;
			WakeIo( m_fdWake );
			return (int)m_dwDbgInfo;
		}
		m_lspSendBuffer.RemoveData( (u_long)n );
	}
	return 0;
}

// clientsock.cpp:251, with the client's defines (__CRC; no __PACKET_REPLAY_R, __SO1014, __INFO_SOCKLIB0102).
CBuffer* CClientSock::Fetch( DWORD dwBytes )
{
	m_pRecvBuffer->m_pTail	+=	dwBytes;

	int nRemnant;
	LPBYTE ptr	= m_pRecvBuffer->GetReadableBuffer( &nRemnant );

	CBuffer* pOld	= NULL;
	u_long uPacketSize;
	DWORD dwCrc = 0, dwDataSize = 0;
	byte digest[4];

	while( 1 )
	{
		if( nRemnant < (int)( m_dwReadHeaderSize ) )
		{
			if( m_pRecvBuffer->cb > 0 ) {
				pOld	= m_pRecvBuffer;
				pOld->m_pTail	-= nRemnant;	// remove remnant from old buffer
				m_pRecvBuffer	= CBufferFactory::GetInstance().CreateBuffer( m_nBufferType );
				memcpy( m_pRecvBuffer->m_pTail, ptr, nRemnant );
				m_pRecvBuffer->m_pTail	+=	nRemnant;
			}
			return pOld;
		}
		else
		{
			if( m_dwReadHeaderSize == HEADERSIZE13 )
			{
				int nOffset	= sizeof(char);
				dwCrc	= *(UNALIGNED LPDWORD)( ptr + nOffset );
				nOffset	+= sizeof(DWORD);
				dwDataSize	= *(UNALIGNED LPDWORD)( ptr + nOffset );
				nOffset	+= sizeof(DWORD);
				m_crcRead.Restart();
				m_crcRead.Update( (const byte*)( &dwDataSize ), sizeof(DWORD) );
				m_crcRead.Final( digest );
				if( ~( *(UNALIGNED LPDWORD)digest ^ m_dwProtocolId ) != dwCrc )
				{
					WSASetLastError( ERROR_BAD_NET_NAME );
					return NULL;
				}
				dwCrc	= *(UNALIGNED LPDWORD)( ptr + nOffset );
				uPacketSize		= m_dwReadHeaderSize + dwDataSize;
			}
			else
			{
				uPacketSize	= m_dwReadHeaderSize + *(UNALIGNED LPDWORD)&ptr[1];
			}
			if( nRemnant < (int)( uPacketSize ) )
			{
				if( (int)( uPacketSize ) > m_pRecvBuffer->GetSize() || m_pRecvBuffer->cb > 0 )
				{
					pOld	= m_pRecvBuffer;
					m_pRecvBuffer	= CBufferFactory::GetInstance().CreateBuffer( m_nBufferType, uPacketSize );
					if( !m_pRecvBuffer->m_lpBufStart )
					{
						WSASetLastError( ERROR_BAD_NET_NAME );
						return NULL;
					}
				}
				if( pOld )
				{
					memcpy( m_pRecvBuffer->m_pTail, ptr, nRemnant );
					m_pRecvBuffer->m_pTail	+=	nRemnant;
				}
				return pOld;
			}
			else	// completion
			{
				if( m_dwReadHeaderSize == HEADERSIZE13 )
				{
					m_crcRead.Restart();
					m_crcRead.Update( (const byte*)( ptr + m_dwReadHeaderSize ), dwDataSize );
					m_crcRead.Final( digest );
					if( ~( *(UNALIGNED LPDWORD)digest ^ m_dwProtocolId ) != dwCrc )
					{
						WSASetLastError( ERROR_BAD_NET_NAME );
						return NULL;
					}
				}
				m_pRecvBuffer->cb++;
				nRemnant	-= ( uPacketSize );
				ptr		+= ( uPacketSize );
			}
		}
	}
	return NULL;
}

HRESULT CClientSock::GetPeerAddr( DPID dpidPlayer, LPVOID lpAddr, LPDWORD lpdwSize )
{
	SOCKADDR_IN sin;
	ZeroMemory( &sin, sizeof( SOCKADDR_IN) );
	socklen_t namelen	= sizeof(sin);
	if( getpeername( m_hSocket, (SOCKADDR *)&sin, &namelen ) == SOCKET_ERROR )
		return DPERR_GENERIC;
	strcpy( (char *)lpAddr, inet_ntoa( sin.sin_addr ) );
	return DP_OK;
}

CBuffer* CClientSock::CreateBuffer()
{
	return CBufferFactory::GetInstance().CreateBuffer( m_nBufferType );
}
