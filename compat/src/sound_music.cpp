// Background music (declared in _Common/Music.h) on miniaudio. Replaces _Common/Music2.cpp, which drove the
// Miles Sound System (AIL_* streams; only a Windows DLL exists) - and _Common/Music.cpp, its pre-v15 variant.
// Same logic as Music2.cpp, Miles calls mapped 1:1:
//   AIL_open_digital_driver / AIL_close_digital_driver  -> ffsnd_init / ffsnd_shutdown
//   AIL_open_stream / AIL_close_stream                  -> ffsnd_voice_open_stream / ffsnd_voice_destroy
//   AIL_set_stream_loop_count(n) + AIL_start_stream     -> ffsnd_voice_play(loop = n == 0)
//   AIL_pause_stream(1)                                  -> ffsnd_voice_stop
//   AIL_stream_status == SMP_PLAYING                     -> ffsnd_voice_playing
//   AIL_set_digital_master_volume_level(F32 0..1 linear) -> ffsnd_voice_set_volume (kept for later streams)
#include "StdAfx.h"

CMusicMng g_MusicMng;

static BOOL g_bEnableMusic = TRUE;
static TCHAR g_filename[128];
static ffsnd_voice* g_Stream = NULL;
static BOOL g_Dig = FALSE;
static float g_fMusicVolume = 1.0f;

static BOOL PlayMusic_( LPCTSTR lpszFileName, int nLoopCount )
{
	if( !g_Dig )
		return FALSE;
	if( g_bEnableMusic == FALSE )		// no sound card, or switched off
		return FALSE;
	if( _tcscmp( lpszFileName, g_filename ) == 0 && IsPlayingMusic() )
		return FALSE;

	if( g_Stream )
		ffsnd_voice_destroy( g_Stream );
	strcpy( g_filename, lpszFileName );
	g_Stream = ffsnd_voice_open_stream( g_filename );
	if( !g_Stream )
	{
		Error( "oh my god... AIL_open_stream error" );
		return FALSE;
	}
	if( nLoopCount < 0 )
		nLoopCount = 0;
	// Miles: 0 = loop forever, n = play n times. ponytail: n > 1 plays once; the client only passes 0 and 1.
	ffsnd_voice_play( g_Stream, nLoopCount == 0 );
	SetVolume( g_fMusicVolume );
	return TRUE;
}

void ProcessFadeMusic()
{
	// the fade-out in Music2.cpp is commented out
}

BOOL PlayMusic( LPCTSTR lpszFileName, int nLoopCount )
{
	return PlayMusic_( lpszFileName, nLoopCount );
}

BOOL PlayMusic( DWORD dwIdMusic, int nLoopCount )
{
	if( dwIdMusic == NULL_ID || dwIdMusic == 0 )
		return FALSE;
	LPTSTR lpFileName = g_MusicMng.GetFileName( dwIdMusic );
	if( lpFileName[ 0 ] )
	{
		if( PlayMusic( lpFileName, nLoopCount ) )
			return TRUE;
	}
	return FALSE;
}

BOOL PlayBGM( DWORD dwIdMusic )
{
	if( dwIdMusic == NULL_ID || dwIdMusic == 0 )
		return FALSE;
	LPTSTR lpFileName = g_MusicMng.GetFileName( dwIdMusic );
	if( lpFileName[ 0 ] )
		return PlayMusic( lpFileName, 1 );
	return FALSE;
}

void LockMusic()
{
}

void StopMusic()
{
	if( !g_Stream )
		return;
	ffsnd_voice_stop( g_Stream );	// AIL_pause_stream( 1 )
}

void SetVolume( FLOAT fVolume )
{
	g_fMusicVolume = fVolume;
	ffsnd_voice_set_volume( g_Stream, g_fMusicVolume );
}

FLOAT GetVolume()
{
	return g_fMusicVolume;
}

BOOL IsPlayingMusic()
{
	if( !g_Stream )
		return FALSE;
	return ffsnd_voice_playing( g_Stream );
}

BOOL IsStopMusic()
{
	if( !g_Stream )
		return TRUE;
	return !ffsnd_voice_playing( g_Stream );
}

void InitCustomSound( BOOL bEnable )
{
	g_bEnableMusic = bEnable;
	if( g_Dig )
		return;
	g_Dig = ffsnd_init() == 0;
	if( !g_Dig )
	{
		MessageBox( 0, "audio output could not be opened", "Music initialize error", MB_OK );
		Error( "AIL_open_digital_driver error, Music init error" );
	}
}

void UnInitCustomSound()
{
	ffsnd_voice_destroy( g_Stream );
	g_Stream = NULL;
	g_filename[0] = 0;
	if( g_Dig )
		ffsnd_shutdown();
	g_Dig = FALSE;
}

LPTSTR CMusicMng::GetFileName( DWORD dwId )
{
	MUSIC* pMusic = m_aMusic.GetAt( dwId );
	if( pMusic )
		return (LPTSTR)pMusic->szMusicFileName;
	return "";
}
