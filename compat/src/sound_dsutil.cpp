// CSoundManager / CSound / CStreamingSound / CWaveFile (declared in _DirectX/dsutil.h) on miniaudio.
// Replaces _DirectX/dsutil.cpp. Game-facing behaviour is kept line by line where the original did more
// than talk to DirectSound (Play's listener-relative position math, the 10-voice pool, the mono/PCM rule).
// The LPDIRECTSOUNDBUFFER slots in CSound hold ffsnd_voice* handles; the 3D-buffer slots stay NULL.
#include "StdAfx.h"

CSoundManager g_SoundMng;

static bool s_bOpen;  // Initialize succeeded (the original tested m_pDS)

static inline ffsnd_voice* V(LPDIRECTSOUNDBUFFER p) { return reinterpret_cast<ffsnd_voice*>(p); }

// DirectSound volume is attenuation in hundredths of a decibel (0 = full, -10000 = silent).
static float DsVolumeToLinear(LONG v) { return v <= DSBVOLUME_MIN ? 0.0f : powf(10.0f, (float)v / 2000.0f); }

//------------------------------------------------------------------------------ CSoundManager (game logic: unchanged)
BOOL CSoundManager::Play( int nId, D3DXVECTOR3* pvPosition, D3DXVECTOR3* pvVelocity, BOOL bIsAutoplay, BOOL bIsVoice )
{
	if( !m_bSuccess )
		return FALSE;
	if( nId <= 0 )	return FALSE;
	LPTSTR lpszFileName = GetFileName( nId );
	if( lpszFileName )
	{
		TCHAR szFileName[ MAX_PATH ];
		MakePath( szFileName, DIR_SOUND, GetFileName( nId ) );
		return Play( szFileName, pvPosition, pvVelocity, bIsAutoplay, bIsVoice );
	}
	return FALSE;
}

LPTSTR CSoundManager::GetFileName( int nId )
{
	if( !m_bSuccess )
		return NULL;
	if( nId == -1 )
		return NULL;
	if( nId >= m_aMusic.GetSize() )
		return NULL;
	MUSIC* pMusic = m_aMusic.GetAt( nId );
	if( pMusic && pMusic->szMusicFileName[0] )
		return (LPTSTR)pMusic->szMusicFileName;
	return NULL;
}

void CSoundManager::SetListener( D3DXVECTOR3 vecPos, FLOAT fAngle )
{
	if( !m_bSuccess )
		return;
	FLOAT fTheta = D3DXToRadian( fAngle );
	m_fTheta = fTheta;
	m_vOrientFront.x = sinf( fTheta );
	m_vOrientFront.y = 0.0f;
	m_vOrientFront.z = -cosf( fTheta );
	m_vOrientTop.x = 0.0f;
	m_vOrientTop.y = 1.0f;
	m_vOrientTop.z = 0.0f;
	m_vPosListener = vecPos;
	// The DirectSound listener itself was never moved (those calls are commented out in the original):
	// Play() rotates source positions into the fixed listener's frame instead.
}

void CSoundManager::Stop()
{
}

BOOL CSoundManager::Play( LPTSTR pszFileName, D3DXVECTOR3* pvPosition, D3DXVECTOR3* pvVelocity, BOOL bIsAutoplay, BOOL bIsVoice )
{
	if( !m_bSuccess )
		return FALSE;
	if( m_nSoundVolume == -5000 )
		return FALSE;

	FLOAT fVolume = (FLOAT)( m_nSoundVolume );
	if( bIsVoice )
	{
#ifdef __CLIENT
		if( g_Option.m_bVoice == FALSE )
			return FALSE;
#endif
		fVolume = 0.0f;
	}

	CSound* pSound = GetSound( pszFileName );
	if( pSound == NULL )
		return FALSE;
	DWORD dwIndex = pSound->GetFreeBufferIndex();

	if( pvPosition )
	{
		D3DXVECTOR3 vPos = *pvPosition - m_vPosListener;
		FLOAT fRadian = sqrt( fabs( vPos.x ) * fabs( vPos.x ) + fabs( vPos.z ) * fabs( vPos.z ) );
		if( fRadian > 100.0f )
			return FALSE;

		D3DXVECTOR3 Line1 = D3DXVECTOR3( 0.0f, 0.0f, -1.0f );
		D3DXVECTOR3 Line2 = -vPos;
		FLOAT vlength = sqrt( ( Line2.x * Line2.x ) + ( Line2.z * Line2.z ) );
		Line2 = Line2 / vlength;
		FLOAT a = acos( D3DXVec3Dot( &Line1, &Line2 ) );
		if( vPos.x < 0 )
			a = ( D3DX_PI * 2.0f ) - a;
		a += -m_fTheta;

		vPos.x = (float)( (int)( sin( a ) * fRadian ) );
		vPos.z = (float)( (int)( cos( a ) * fRadian ) );
		vPos.y = (float)( (int)vPos.y );
		pSound->m_pBufferParams[dwIndex].vPosition.x = vPos.x;
		pSound->m_pBufferParams[dwIndex].vPosition.y = vPos.y;
		pSound->m_pBufferParams[dwIndex].vPosition.z = vPos.z;
	}
	else
	{
		// the listener sits at the origin
		pSound->m_pBufferParams[dwIndex].vPosition.x = pSound->m_pBufferParams[dwIndex].vPosition.y = pSound->m_pBufferParams[dwIndex].vPosition.z = 0.0f;
	}
	if( pvVelocity )
	{
		pSound->m_pBufferParams[dwIndex].vVelocity.x = pvVelocity->x;
		pSound->m_pBufferParams[dwIndex].vVelocity.y = pvVelocity->y;
		pSound->m_pBufferParams[dwIndex].vVelocity.z = pvVelocity->z;
	}
	else
	{
		pSound->m_pBufferParams[dwIndex].vVelocity.x = pSound->m_pBufferParams[dwIndex].vVelocity.y = pSound->m_pBufferParams[dwIndex].vVelocity.z = 0.0f;
	}
	pSound->m_pBufferParams[dwIndex].flMinDistance = 4.0f;
	pSound->m_pBufferParams[dwIndex].flMaxDistance = 70.0f;

	DS3DBUFFER& p = pSound->m_pBufferParams[dwIndex];
	ffsnd_voice_set_3d( V( pSound->GetBuffer( dwIndex ) ), pvPosition ? &p.vPosition.x : NULL, p.flMinDistance, p.flMaxDistance );

	// (sic) the original sets the volume on a freshly chosen free buffer, not necessarily dwIndex
	ffsnd_voice_set_volume( V( pSound->GetBuffer( pSound->GetFreeBufferIndex() ) ), DsVolumeToLinear( (LONG)fVolume ) );

	if( bIsAutoplay )
	{
		if( FAILED( pSound->Play( 0, 0, &dwIndex ) ) )
			return FALSE;
	}
	return TRUE;
}

CSound* CSoundManager::GetSound( LPTSTR pszFileName )
{
	if( !m_bSuccess )
		return NULL;
	CSound* pSound;
	if( m_map.Lookup( pszFileName, (void*&)pSound ) )
		return pSound;

	CWaveFile waveFile;
	waveFile.Open( pszFileName, NULL, WAVEFILE_READ );
	WAVEFORMATEX* pwfx = waveFile.GetFormat();
	if( pwfx == NULL )
		return NULL;
	if( pwfx->nChannels > 1 )				// DSBCAPS_CTRL3D buffers must be mono
		return NULL;
	if( pwfx->wFormatTag != WAVE_FORMAT_PCM )	// ... and PCM
		return NULL;

	if( FAILED( Create( &pSound, pszFileName, 0, GUID_NULL, 10 ) ) )
		return NULL;
	m_map.SetAt( pszFileName, pSound );
	pSound->Get3DBufferInterface();
	return pSound;
}

CSoundManager::CSoundManager()
{
	m_pDS = NULL;
	m_pDSListener = NULL;
	m_nOldSoundVolume = m_nSoundVolume = 0;
	m_bSuccess = TRUE;
	m_pMediaControl = NULL;
	m_pMediaSeeking = NULL;
	m_pSourceCurrent = m_pSourceNext = NULL;
}

CSoundManager::~CSoundManager()
{
	POSITION pos = m_map.GetStartPosition();
	CString string;
	CSound* pSound;
	while( pos )
	{
		m_map.GetNextAssoc( pos, string, (void*&)pSound );
		SAFE_DELETE( pSound );
	}
	m_map.RemoveAll();
	if( s_bOpen )
	{
		s_bOpen = false;
		ffsnd_shutdown();
	}
}

HRESULT CSoundManager::Initialize( HWND hWnd, DWORD dwCoopLevel, DWORD dwPrimaryChannels, DWORD dwPrimaryFreq, DWORD dwPrimaryBitRate )
{
	if( s_bOpen )
		return S_OK;
	if( ffsnd_init() != 0 )
	{
		m_bSuccess = FALSE;
		MessageBox( hWnd, "DirectSound init failed", "DirectSound", MB_OK );
		return E_FAIL;
	}
	s_bOpen = true;
	ZeroMemory( &m_dsListenerParams, sizeof( DS3DLISTENER ) );
	m_dsListenerParams.dwSize = sizeof( DS3DLISTENER );
	m_dsListenerParams.flDopplerFactor = 1.0f;
	m_dsListenerParams.flRolloffFactor = 1.0f;
	m_dsListenerParams.flDistanceFactor = 1.0f;
	m_dsListenerParams.vOrientFront.z = -1.0f;
	m_dsListenerParams.vOrientTop.y = 1.0f;
	return S_OK;
}

HRESULT CSoundManager::SetPrimaryBufferFormat( DWORD, DWORD, DWORD )
{
	return S_OK;	// miniaudio mixes at the device's rate
}

HRESULT CSoundManager::Get3DListenerInterface( LPDIRECTSOUND3DLISTENER* ppDSListener )
{
	if( ppDSListener )
		*ppDSListener = NULL;
	return E_NOTIMPL;	// no COM objects; the listener is fixed (see ffsnd_voice_set_3d)
}

// Creates dwNumBuffers voices that share the wave file's PCM data (DuplicateSoundBuffer).
static HRESULT CreateVoices( CWaveFile* pWaveFile, DWORD dwNumBuffers, LPDIRECTSOUNDBUFFER* apDSBuffer )
{
	WAVEFORMATEX* pwfx = pWaveFile->GetFormat();
	if( pwfx == NULL || pwfx->wFormatTag != WAVE_FORMAT_PCM )
		return E_FAIL;
	for( DWORD i = 0; i < dwNumBuffers; i++ )
	{
		apDSBuffer[i] = (LPDIRECTSOUNDBUFFER)ffsnd_voice_create_pcm( pWaveFile->m_pbData, pWaveFile->m_ulDataSize, pwfx->wBitsPerSample, pwfx->nChannels, pwfx->nSamplesPerSec );
		if( apDSBuffer[i] == NULL )
		{
			while( i-- )
				ffsnd_voice_destroy( V( apDSBuffer[i] ) );
			return E_FAIL;
		}
	}
	return S_OK;
}

HRESULT CSoundManager::Create( CSound** ppSound, LPTSTR strWaveFileName, DWORD, GUID, DWORD dwNumBuffers )
{
	if( !m_bSuccess )
		return S_FALSE;
	if( !s_bOpen )
		return E_FAIL;
	if( strWaveFileName == NULL || ppSound == NULL || dwNumBuffers < 1 )
		return E_INVALIDARG;

	CWaveFile* pWaveFile = new CWaveFile();
	pWaveFile->Open( strWaveFileName, NULL, WAVEFILE_READ );
	LPDIRECTSOUNDBUFFER* apDSBuffer = new LPDIRECTSOUNDBUFFER[dwNumBuffers];
	if( pWaveFile->GetSize() == 0 || FAILED( CreateVoices( pWaveFile, dwNumBuffers, apDSBuffer ) ) )
	{
		delete[] apDSBuffer;
		delete pWaveFile;
		return E_FAIL;
	}
	*ppSound = new CSound( apDSBuffer, pWaveFile->GetSize(), dwNumBuffers, pWaveFile );
	delete[] apDSBuffer;
	return S_OK;
}

HRESULT CSoundManager::CreateFromMemory( CSound** ppSound, BYTE* pbData, ULONG ulDataSize, LPWAVEFORMATEX pwfx, DWORD, GUID, DWORD dwNumBuffers )
{
	if( !m_bSuccess )
		return S_FALSE;
	if( !s_bOpen )
		return E_FAIL;
	if( pbData == NULL || ppSound == NULL || pwfx == NULL || dwNumBuffers < 1 )
		return E_INVALIDARG;

	// DirectSound copied the data into its buffer, so the caller may free pbData afterwards: copy as well.
	CWaveFile* pWaveFile = new CWaveFile();
	pWaveFile->m_pResourceBuffer = new CHAR[ ulDataSize ? ulDataSize : 1 ];
	memcpy( pWaveFile->m_pResourceBuffer, pbData, ulDataSize );
	WAVEFORMATEX* pwfxCopy = (WAVEFORMATEX*)new CHAR[ sizeof( WAVEFORMATEX ) + pwfx->cbSize ];
	memcpy( pwfxCopy, pwfx, sizeof( WAVEFORMATEX ) + pwfx->cbSize );
	pWaveFile->OpenFromMemory( (BYTE*)pWaveFile->m_pResourceBuffer, ulDataSize, pwfxCopy, WAVEFILE_READ );
	pWaveFile->m_bIsReadingFromMemory = FALSE;	// owns the copies: freed by ~CWaveFile / Close
	LPDIRECTSOUNDBUFFER* apDSBuffer = new LPDIRECTSOUNDBUFFER[dwNumBuffers];
	if( FAILED( CreateVoices( pWaveFile, dwNumBuffers, apDSBuffer ) ) )
	{
		delete[] apDSBuffer;
		delete pWaveFile;
		return E_FAIL;
	}
	*ppSound = new CSound( apDSBuffer, ulDataSize, dwNumBuffers, pWaveFile );
	delete[] apDSBuffer;
	return S_OK;
}

// ponytail: no ring buffer - miniaudio pulls the whole (already loaded) file, so the notification event is
// never signalled and HandleWaveStreamNotification has nothing to do. The client has no streaming caller.
HRESULT CSoundManager::CreateStreaming( CStreamingSound** ppStreamingSound, LPTSTR strWaveFileName, DWORD, GUID, DWORD, DWORD dwNotifySize, HANDLE hNotifyEvent )
{
	if( !m_bSuccess )
		return S_FALSE;
	if( !s_bOpen )
		return E_FAIL;
	if( strWaveFileName == NULL || ppStreamingSound == NULL || hNotifyEvent == NULL )
		return E_INVALIDARG;

	CWaveFile* pWaveFile = new CWaveFile();
	pWaveFile->Open( strWaveFileName, NULL, WAVEFILE_READ );
	LPDIRECTSOUNDBUFFER pDSBuffer = NULL;
	if( pWaveFile->GetSize() == 0 || FAILED( CreateVoices( pWaveFile, 1, &pDSBuffer ) ) )
	{
		delete pWaveFile;
		return E_FAIL;
	}
	*ppStreamingSound = new CStreamingSound( pDSBuffer, pWaveFile->GetSize(), pWaveFile, dwNotifySize );
	return S_OK;
}

//------------------------------------------------------------------------------ CSound
CSound::CSound( LPDIRECTSOUNDBUFFER* apDSBuffer, DWORD dwDSBufferSize, DWORD dwNumBuffers, CWaveFile* pWaveFile )
{
	m_apDSBuffer = new LPDIRECTSOUNDBUFFER[dwNumBuffers];
	m_pBufferParams = new DS3DBUFFER[dwNumBuffers];
	m_apDS3DBuffer = new LPDIRECTSOUND3DBUFFER[dwNumBuffers];
	for( DWORD i = 0; i < dwNumBuffers; i++ )
	{
		m_apDSBuffer[i] = apDSBuffer[i];
		m_apDS3DBuffer[i] = NULL;
		ZeroMemory( &m_pBufferParams[i], sizeof( DS3DBUFFER ) );
	}
	m_dwDSBufferSize = dwDSBufferSize;
	m_dwNumBuffers = dwNumBuffers;
	m_pWaveFile = pWaveFile;
}

CSound::~CSound()
{
	for( DWORD i = 0; i < m_dwNumBuffers; i++ )
		ffsnd_voice_destroy( V( m_apDSBuffer[i] ) );
	SAFE_DELETE_ARRAY( m_apDSBuffer );
	SAFE_DELETE_ARRAY( m_apDS3DBuffer );
	SAFE_DELETE_ARRAY( m_pBufferParams );
	SAFE_DELETE( m_pWaveFile );	// after the voices: they point into its data
}

HRESULT CSound::FillBufferWithSound( LPDIRECTSOUNDBUFFER pDSB, BOOL )
{
	return pDSB ? S_OK : E_FAIL;	// voices read the wave data in place
}

HRESULT CSound::RestoreBuffer( LPDIRECTSOUNDBUFFER pDSB, BOOL* pbWasRestored )
{
	if( pbWasRestored )
		*pbWasRestored = FALSE;
	return pDSB ? S_FALSE : E_FAIL;	// buffers are never lost
}

LPDIRECTSOUNDBUFFER CSound::GetFreeBuffer()
{
	return m_apDSBuffer[ GetFreeBufferIndex() ];
}

DWORD CSound::GetFreeBufferIndex()
{
	if( m_apDSBuffer == NULL )
		return FALSE;
	DWORD i;
	for( i = 0; i < m_dwNumBuffers; i++ )
		if( m_apDSBuffer[i] && !ffsnd_voice_playing( V( m_apDSBuffer[i] ) ) )
			break;
	if( i != m_dwNumBuffers )
		return i;
	return rand() % m_dwNumBuffers;
}

LPDIRECTSOUNDBUFFER CSound::GetBuffer( DWORD dwIndex )
{
	if( m_apDSBuffer == NULL || dwIndex >= m_dwNumBuffers )
		return NULL;
	return m_apDSBuffer[dwIndex];
}

HRESULT CSound::Get3DBufferInterface( DWORD dwIndex, LPDIRECTSOUND3DBUFFER* ppDS3DBuffer )
{
	if( ppDS3DBuffer )
		*ppDS3DBuffer = NULL;
	return E_NOTIMPL;
}

HRESULT CSound::Get3DBufferInterface( DWORD )
{
	return 0;
}

HRESULT CSound::Get3DBufferInterface()
{
	if( m_apDSBuffer == NULL )
		return E_FAIL;
	for( DWORD i = 0; i < m_dwNumBuffers; i++ )
	{
		// DirectSound's default 3D buffer parameters, mode DS3DMODE_NORMAL (0)
		ZeroMemory( &m_pBufferParams[i], sizeof( DS3DBUFFER ) );
		m_pBufferParams[i].dwSize = sizeof( DS3DBUFFER );
		m_pBufferParams[i].dwInsideConeAngle = m_pBufferParams[i].dwOutsideConeAngle = 360;
		m_pBufferParams[i].vConeOrientation.z = 1.0f;
		m_pBufferParams[i].flMinDistance = 1.0f;
		m_pBufferParams[i].flMaxDistance = 1000000000.0f;
	}
	return 0;
}

HRESULT CSound::Play( DWORD dwPriority, DWORD dwFlags, DWORD* pdwIndex )
{
	if( m_apDSBuffer == NULL )
		return E_FAIL;
	DWORD dwIndex = pdwIndex ? *pdwIndex : GetFreeBufferIndex();
	if( pdwIndex )
		*pdwIndex = dwIndex;
	if( dwIndex >= m_dwNumBuffers || m_apDSBuffer[dwIndex] == NULL )
		return E_FAIL;
	return ffsnd_voice_play( V( m_apDSBuffer[dwIndex] ), ( dwFlags & DSBPLAY_LOOPING ) != 0 ) == 0 ? S_OK : E_FAIL;
}

HRESULT CSound::Stop()
{
	if( m_apDSBuffer == NULL )
		return E_FAIL;
	for( DWORD i = 0; i < m_dwNumBuffers; i++ )
		ffsnd_voice_stop( V( m_apDSBuffer[i] ) );
	return S_OK;
}

HRESULT CSound::Reset()
{
	if( m_apDSBuffer == NULL )
		return E_FAIL;
	for( DWORD i = 0; i < m_dwNumBuffers; i++ )
		ffsnd_voice_rewind( V( m_apDSBuffer[i] ) );
	return S_OK;
}

BOOL CSound::IsSoundPlaying()
{
	if( m_apDSBuffer == NULL )
		return FALSE;
	for( DWORD i = 0; i < m_dwNumBuffers; i++ )
		if( ffsnd_voice_playing( V( m_apDSBuffer[i] ) ) )
			return TRUE;
	return FALSE;
}

//------------------------------------------------------------------------------ CStreamingSound
CStreamingSound::CStreamingSound( LPDIRECTSOUNDBUFFER pDSBuffer, DWORD dwDSBufferSize, CWaveFile* pWaveFile, DWORD dwNotifySize )
	: CSound( &pDSBuffer, dwDSBufferSize, 1, pWaveFile )
{
	m_dwLastPlayPos = 0;
	m_dwPlayProgress = 0;
	m_dwNotifySize = dwNotifySize;
	m_dwNextWriteOffset = 0;
	m_bFillNextNotificationWithSilence = FALSE;
}

CStreamingSound::~CStreamingSound()
{
}

HRESULT CStreamingSound::HandleWaveStreamNotification( BOOL )
{
	return S_OK;
}

HRESULT CStreamingSound::Reset()
{
	m_dwLastPlayPos = m_dwPlayProgress = m_dwNextWriteOffset = 0;
	m_bFillNextNotificationWithSilence = FALSE;
	return CSound::Reset();
}

//------------------------------------------------------------------------------ CWaveFile (RIFF reader; whole file in memory)
static DWORD RdDw( const BYTE* p ) { return p[0] | ( p[1] << 8 ) | ( p[2] << 16 ) | ( (DWORD)p[3] << 24 ); }

CWaveFile::CWaveFile()
{
	m_pwfx = NULL;
	m_hmmio = NULL;
	m_pResourceBuffer = NULL;
	m_dwSize = 0;
	m_dwFlags = 0;
	m_bIsReadingFromMemory = FALSE;
	m_pbData = m_pbDataCur = NULL;
	m_ulDataSize = 0;
	ZeroMemory( &m_ck, sizeof( m_ck ) );
	ZeroMemory( &m_ckRiff, sizeof( m_ckRiff ) );
}

CWaveFile::~CWaveFile()
{
	Close();
	if( !m_bIsReadingFromMemory )
		SAFE_DELETE_ARRAY( m_pwfx );
}

HRESULT CWaveFile::Open( LPTSTR strFileName, WAVEFORMATEX*, DWORD dwFlags )
{
	m_dwFlags = dwFlags;
	m_bIsReadingFromMemory = FALSE;
	if( dwFlags != WAVEFILE_READ )
		return E_NOTIMPL;	// the client never writes wave files
	if( strFileName == NULL )
		return E_INVALIDARG;
	Close();
	SAFE_DELETE_ARRAY( m_pwfx );

	char szPath[ MAX_PATH ];
	lstrcpyn( szPath, strFileName, MAX_PATH );
	for( char* c = szPath; *c; c++ )
		if( *c == '\\' )
			*c = '/';
	FILE* f = fopen( szPath, "rb" );
	if( f == NULL )
		return E_FAIL;
	fseek( f, 0, SEEK_END );
	int nSize = (int)ftell( f );
	fseek( f, 0, SEEK_SET );
	m_pResourceBuffer = new CHAR[ nSize > 0 ? nSize : 1 ];
	BOOL bRead = nSize > 0 && fread( m_pResourceBuffer, 1, nSize, f ) == (size_t)nSize;
	fclose( f );
	m_ckRiff.cksize = nSize;
	if( bRead )
		bRead = SUCCEEDED( ReadMMIO() );
	if( !bRead )
	{
		Close();
		return E_FAIL;
	}
	m_dwSize = m_ulDataSize;
	return ResetFile();
}

// Parses the RIFF image in m_pResourceBuffer (m_ckRiff.cksize bytes): m_pwfx from 'fmt ', m_pbData/m_ulDataSize from 'data'.
HRESULT CWaveFile::ReadMMIO()
{
	const BYTE* p = (const BYTE*)m_pResourceBuffer;
	DWORD n = m_ckRiff.cksize;
	if( n < 12 || memcmp( p, "RIFF", 4 ) != 0 || memcmp( p + 8, "WAVE", 4 ) != 0 )
		return E_FAIL;
	if( RdDw( p + 4 ) + 8 < n )
		n = RdDw( p + 4 ) + 8;
	const BYTE* pFmt = NULL;
	DWORD cbFmt = 0;
	m_pbData = NULL;
	for( DWORD off = 12; off + 8 <= n; )
	{
		DWORD id = RdDw( p + off ), cb = RdDw( p + off + 4 );
		if( cb > n - off - 8 )
			cb = n - off - 8;	// truncated file
		if( id == mmioFOURCC( 'f', 'm', 't', ' ' ) )
		{
			pFmt = p + off + 8;
			cbFmt = cb;
		}
		else if( id == mmioFOURCC( 'd', 'a', 't', 'a' ) )
		{
			m_pbData = (BYTE*)p + off + 8;
			m_ulDataSize = cb;
			break;
		}
		off += 8 + cb + ( cb & 1 );
	}
	if( pFmt == NULL || cbFmt < sizeof( PCMWAVEFORMAT ) || m_pbData == NULL )
		return E_FAIL;
	WORD cbExtra = 0;
	if( ( pFmt[0] | ( pFmt[1] << 8 ) ) != WAVE_FORMAT_PCM )
	{
		if( cbFmt < sizeof( WAVEFORMATEX ) )
			return E_FAIL;
		cbExtra = (WORD)( pFmt[16] | ( pFmt[17] << 8 ) );
		if( sizeof( WAVEFORMATEX ) + cbExtra > cbFmt )
			return E_FAIL;
	}
	m_pwfx = (WAVEFORMATEX*)new CHAR[ sizeof( WAVEFORMATEX ) + cbExtra ];
	memcpy( m_pwfx, pFmt, sizeof( PCMWAVEFORMAT ) );
	m_pwfx->cbSize = cbExtra;
	memcpy( (BYTE*)m_pwfx + sizeof( WAVEFORMATEX ), pFmt + sizeof( WAVEFORMATEX ), cbExtra );
	return S_OK;
}

HRESULT CWaveFile::OpenFromMemory( BYTE* pbData, ULONG ulDataSize, WAVEFORMATEX* pwfx, DWORD dwFlags )
{
	m_pwfx = pwfx;
	m_ulDataSize = ulDataSize;
	m_pbData = pbData;
	m_pbDataCur = m_pbData;
	m_dwSize = ulDataSize;
	m_bIsReadingFromMemory = TRUE;
	if( dwFlags != WAVEFILE_READ )
		return E_NOTIMPL;
	return S_OK;
}

DWORD CWaveFile::GetSize()
{
	return m_dwSize;
}

HRESULT CWaveFile::ResetFile()
{
	if( m_pbData == NULL )
		return E_FAIL;
	m_pbDataCur = m_pbData;
	return S_OK;
}

HRESULT CWaveFile::Read( BYTE* pBuffer, DWORD dwSizeToRead, DWORD* pdwSizeRead )
{
	if( pdwSizeRead )
		*pdwSizeRead = 0;
	if( m_pbDataCur == NULL )
		return E_FAIL;
	DWORD dwLeft = m_ulDataSize - (DWORD)( m_pbDataCur - m_pbData );
	if( dwSizeToRead > dwLeft )
		dwSizeToRead = dwLeft;
	memcpy( pBuffer, m_pbDataCur, dwSizeToRead );
	m_pbDataCur += dwSizeToRead;
	if( pdwSizeRead )
		*pdwSizeRead = dwSizeToRead;
	return S_OK;
}

HRESULT CWaveFile::Close()
{
	SAFE_DELETE_ARRAY( m_pResourceBuffer );
	m_pbData = m_pbDataCur = NULL;
	return S_OK;
}

HRESULT CWaveFile::WriteMMIO( WAVEFORMATEX* )
{
	return E_NOTIMPL;
}

HRESULT CWaveFile::Write( UINT, BYTE*, UINT* pnSizeWrote )
{
	if( pnSizeWrote )
		*pnSizeWrote = 0;
	return E_NOTIMPL;
}
