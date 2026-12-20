// Headless test of the DirectSound (dsutil.h) and Miles (Music.h) replacements on miniaudio's null backend.
// Generates WAV files, drives them through the game-facing classes and checks state plus the mixed output
// (frames produced, per-channel peaks). Exit code != 0 on failure. Run: tests/run_sound_test.sh
#include "StdAfx.h"
// One translation unit: some game headers define globals (2DRender.h Vertex::FVF, EditString.h pFont),
// so separately compiled game-flag objects cannot be linked together yet.
#include "../compat/src/sound_dsutil.cpp"
#include "../compat/src/sound_music.cpp"
#undef printf
#undef fprintf
#undef sprintf

// ---------------------------------------------------------------- symbols of other packages (test only)
COption::COption() { m_bVoice = TRUE; }
COption::~COption() {}
COption g_Option;
LPCTSTR Error( LPCTSTR str, ... ) { return str; }
void WriteLog( LPCTSTR, ... ) {}
int MessageBox( HWND, const char* text, const char* caption, UINT ) { fprintf( stderr, "MessageBox: %s: %s\n", caption, text ); return 1; }
void MakePath( TCHAR* out, LPCTSTR dir, LPCTSTR file ) { strcpy( out, dir ); strcat( out, file ); }
char* lstrcpyn( char* d, const char* s, int n ) { strncpy( d, s, n - 1 ); d[n - 1] = 0; return d; }
#undef fopen
FILE* ff_fopen( const char* name, const char* mode ) { return fopen( name, mode ); }
#undef rand
int ff_rand() { return rand() & 0x7fff; }
// referenced by inline helpers in CmnHdr.h
BOOL CloseHandle( HANDLE ) { return TRUE; }
HANDLE CreateToolhelp32Snapshot( DWORD, DWORD ) { return NULL; }
BOOL Process32First( HANDLE, PROCESSENTRY32* ) { return FALSE; }
BOOL Process32Next( HANDLE, PROCESSENTRY32* ) { return FALSE; }
HANDLE OpenProcess( DWORD, BOOL, DWORD ) { return NULL; }
BOOL GetExitCodeProcess( HANDLE, DWORD* ) { return FALSE; }
BOOL TerminateProcess( HANDLE, UINT ) { return FALSE; }
DWORD WaitForSingleObject( HANDLE, DWORD ) { return 0; }

// ---------------------------------------------------------------- helpers
static int g_fail;
#define CHECK( c ) do { if( c ) printf( "ok    %s\n", #c ); else { printf( "FAIL  %s  (line %d)\n", #c, __LINE__ ); g_fail++; } } while( 0 )

static void WriteWav( const char* path, int channels, int rate, float seconds, float amp, float hz )
{
	int frames = (int)( rate * seconds ), bytes = frames * channels * 2;
	FILE* f = fopen( path, "wb" );
	auto u32 = [f]( uint32_t v ) { fwrite( &v, 4, 1, f ); };
	auto u16 = [f]( uint16_t v ) { fwrite( &v, 2, 1, f ); };
	fwrite( "RIFF", 1, 4, f ); u32( 36 + bytes ); fwrite( "WAVEfmt ", 1, 8, f ); u32( 16 );
	u16( 1 ); u16( channels ); u32( rate ); u32( rate * channels * 2 ); u16( channels * 2 ); u16( 16 );
	fwrite( "data", 1, 4, f ); u32( bytes );
	for( int i = 0; i < frames; i++ )
		for( int c = 0; c < channels; c++ )
			u16( (uint16_t)(int16_t)( amp * 32767.0f * sinf( 2.0f * 3.14159265f * hz * i / rate ) ) );
	fclose( f );
}

static void Wait( int ms ) { usleep( ms * 1000 ); }
static void ResetPeaks() { Wait( 40 ); ffsnd_take_peak( 0 ); ffsnd_take_peak( 1 ); }
static void Peaks( float* l, float* r, int ms = 150 ) { ResetPeaks(); Wait( ms ); *l = ffsnd_take_peak( 0 ); *r = ffsnd_take_peak( 1 ); }

// Plays file at the listener-relative game position (NULL: at the listener) and measures both channels.
static BOOL PlayAt( CSound* pSound, LPCTSTR file, D3DXVECTOR3* pos, float* l, float* r )
{
	pSound->Stop(); pSound->Reset();
	ResetPeaks();
	BOOL b = g_SoundMng.Play( file, pos );
	// skip the first mix period: a reused voice's first output frame can still hold its previous last
	// sample at the previous pan (miniaudio resampler/gainer history; a one-sample artifact)
	Wait( 25 ); ffsnd_take_peak( 0 ); ffsnd_take_peak( 1 );
	Wait( 150 );
	*l = ffsnd_take_peak( 0 ); *r = ffsnd_take_peak( 1 );
	pSound->Stop(); pSound->Reset();
	return b;
}

int main( int argc, char** argv )
{
	const char* dir = argc > 1 ? argv[1] : "/tmp/ff_sound_test";
	mkdir( dir, 0755 );
	chdir( dir );
	mkdir( "Sound", 0755 );
	mkdir( "Music", 0755 );
	WriteWav( "Sound/beep.wav", 1, 44100, 0.5f, 0.5f, 440.0f );
	WriteWav( "Sound/stereo.wav", 2, 22050, 0.2f, 0.5f, 440.0f );
	WriteWav( "Music/theme.wav", 2, 44100, 0.4f, 0.8f, 220.0f );
	setenv( "FF_AUDIO_BACKEND", "null", 1 );

	// ---- DirectSound side (CSoundManager / CSound)
	CHECK( g_SoundMng.Initialize( NULL, DSSCL_PRIORITY, 2, 22050, 16 ) == S_OK );
	CHECK( ffsnd_sample_rate() > 0 );
	g_SoundMng.m_nSoundVolume = 0;
	g_SoundMng.SetListener( D3DXVECTOR3( 0, 0, 0 ), 0.0f );

	uint64_t f0 = ffsnd_frames_mixed();
	Wait( 200 );
	uint64_t f1 = ffsnd_frames_mixed();
	printf( "      frames mixed in 200 ms: %u at %u Hz\n", (unsigned)( f1 - f0 ), ffsnd_sample_rate() );
	CHECK( f1 - f0 > ffsnd_sample_rate() / 10 );

	char beep[] = "Sound\\beep.wav";		// game-style path
	CHECK( g_SoundMng.GetSound( (LPTSTR)"Sound\\missing.wav" ) == NULL );
	CHECK( g_SoundMng.GetSound( (LPTSTR)"Sound\\stereo.wav" ) == NULL );	// 3D buffers must be mono (as on Windows)
	CSound* pSound = g_SoundMng.GetSound( beep );
	CHECK( pSound != NULL );
	if( !pSound )
		return 1;
	CHECK( g_SoundMng.GetSound( beep ) == pSound );	// cached

	float l, r, l0, r0;
	CHECK( PlayAt( pSound, beep, NULL, &l0, &r0 ) );
	printf( "      at listener, 0 dB: L %.3f R %.3f\n", l0, r0 );
	CHECK( l0 > 0.3f && l0 < 0.6f && fabsf( l0 - r0 ) < 0.02f );

	// one-shot ends by itself
	ResetPeaks();
	CHECK( g_SoundMng.Play( beep ) );
	Wait( 50 );
	CHECK( pSound->IsSoundPlaying() );
	Wait( 700 );
	CHECK( !pSound->IsSoundPlaying() );

	// looping keeps going until Stop; Stop silences the output
	pSound->Reset();
	CHECK( pSound->Play( 0, DSBPLAY_LOOPING ) == S_OK );
	Wait( 800 );
	CHECK( pSound->IsSoundPlaying() );
	Peaks( &l, &r );
	CHECK( l > 0.3f );
	pSound->Stop();
	CHECK( !pSound->IsSoundPlaying() );
	Peaks( &l, &r );
	CHECK( l == 0.0f && r == 0.0f );

	// several voices of the same sound at once
	pSound->Reset();
	g_SoundMng.Play( beep ); g_SoundMng.Play( beep ); g_SoundMng.Play( beep );
	int nPlaying = 0;
	for( DWORD i = 0; i < 10; i++ )
		nPlaying += ffsnd_voice_playing( (ffsnd_voice*)pSound->GetBuffer( i ) );
	CHECK( nPlaying == 3 );
	pSound->Stop(); pSound->Reset();

	// volume: hundredths of a decibel; -2000 = -20 dB = x0.1; -5000 = the game's "off"
	g_SoundMng.m_nSoundVolume = -2000;
	PlayAt( pSound, beep, NULL, &l, &r );
	printf( "      at listener, -20 dB: L %.3f (ratio %.3f)\n", l, l / l0 );
	CHECK( l / l0 > 0.08f && l / l0 < 0.12f );
	g_SoundMng.m_nSoundVolume = -5000;
	CHECK( !g_SoundMng.Play( beep ) );
	g_SoundMng.m_nSoundVolume = 0;
	CHECK( PlayAt( pSound, beep, NULL, &l, &r ) && l > 0.3f );	// voice volume restored

	// 3D: game position relative to the listener (angle 0). DirectSound's listener faces -z, so +x is on the left.
	D3DXVECTOR3 vLeft( 10, 0, 0 ), vRight( -10, 0, 0 ), vNear( 0, 0, -8 ), vFar( 0, 0, -16 ), vMuted( 80, 0, 0 ), vCulled( 120, 0, 0 );
	CHECK( PlayAt( pSound, beep, &vLeft, &l, &r ) );
	printf( "      +x 10 units: L %.3f R %.3f\n", l, r );
	CHECK( fabsf( l - l0 * 0.4f ) < 0.02f && r < 0.01f );	// 90 deg left: left speaker only, 4/10
	CHECK( PlayAt( pSound, beep, &vRight, &l, &r ) );
	printf( "      -x 10 units: L %.3f R %.3f\n", l, r );
	CHECK( fabsf( r - l0 * 0.4f ) < 0.02f && l < 0.01f );
	float ln, rn, lf, rf;
	PlayAt( pSound, beep, &vNear, &ln, &rn );
	PlayAt( pSound, beep, &vFar, &lf, &rf );
	printf( "      front 8 / 16 units: %.3f / %.3f (ratio %.3f, inverse distance 0.5)\n", ln, lf, lf / ln );
	CHECK( fabsf( ln - rn ) < 0.02f && fabsf( ln - l0 * 0.5f ) < 0.02f && lf / ln > 0.45f && lf / ln < 0.55f );	// centre: both ears, 4/8
	CHECK( PlayAt( pSound, beep, &vMuted, &l, &r ) );	// beyond max distance 70: plays, but muted
	CHECK( l == 0.0f && r == 0.0f );
	CHECK( !g_SoundMng.Play( beep, &vCulled ) );		// beyond 100: the game does not play it at all
	g_SoundMng.SetListener( D3DXVECTOR3( 100, 0, 100 ), 90.0f );	// listener moved/turned: game rotates the source
	D3DXVECTOR3 vWorld( 100, 0, 90 );				// 10 units "north" of the listener
	CHECK( PlayAt( pSound, beep, &vWorld, &l, &r ) && fabsf( l - r ) > 0.05f );
	printf( "      listener turned 90 deg, source -z 10: L %.3f R %.3f\n", l, r );
	g_SoundMng.SetListener( D3DXVECTOR3( 0, 0, 0 ), 0.0f );

	// ---- Miles side (Music.h): stream from file, master volume 0..1, loop count 0 = forever
	InitCustomSound( TRUE );
	SetVolume( 0.5f );
	CHECK( GetVolume() == 0.5f );
	CHECK( IsStopMusic() && !IsPlayingMusic() );
	CHECK( !PlayMusic( "Music\\missing.ogg", 0 ) );
	CHECK( PlayMusic( "Music\\theme.wav", 0 ) );
	CHECK( IsPlayingMusic() );
	CHECK( !PlayMusic( "Music\\theme.wav", 0 ) );		// same file already playing: ignored
	Wait( 600 );
	CHECK( IsPlayingMusic() );					// looped past its 0.4 s
	Peaks( &l, &r );
	printf( "      music at 0.5: L %.3f R %.3f\n", l, r );
	CHECK( l > 0.35f && l < 0.45f && fabsf( l - r ) < 0.02f );
	SetVolume( 0.25f );
	Peaks( &l, &r );
	CHECK( l > 0.17f && l < 0.23f );
	StopMusic();
	CHECK( IsStopMusic() );
	Peaks( &l, &r );
	CHECK( l == 0.0f );
	// compressed formats (the client's Music folder holds .ogg/.mp3): encoded with ffmpeg when it is installed
	static const char* aszFmt[][2] = { { "ogg", "-c:a vorbis -strict -2" }, { "mp3", "-c:a libmp3lame" }, { "flac", "" } };
	BOOL bFfmpeg = system( "command -v ffmpeg >/dev/null 2>&1" ) == 0;
	for( int i = 0; i < 3; i++ )
	{
		char cmd[256], file[64];
		sprintf( file, "Music\\theme.%s", aszFmt[i][0] );
		sprintf( cmd, "ffmpeg -v error -y -i Music/theme.wav %s Music/theme.%s", aszFmt[i][1], aszFmt[i][0] );
		if( !bFfmpeg || system( cmd ) != 0 )
		{
			printf( "skip  %s (no ffmpeg encoder)\n", file );
			continue;
		}
		CHECK( PlayMusic( file, 0 ) && IsPlayingMusic() );
		Wait( 500 );
		Peaks( &l, &r );
		printf( "      %s at 0.25: L %.3f R %.3f, playing %d\n", file, l, r, IsPlayingMusic() );
		CHECK( IsPlayingMusic() && l > 0.15f && l < 0.25f );
		StopMusic();
	}
	CHECK( PlayMusic( "Music\\theme.wav", 1 ) );		// stopped -> plays again, once
	Wait( 100 );
	CHECK( IsPlayingMusic() );
	Wait( 700 );
	CHECK( IsStopMusic() );
	UnInitCustomSound();

	printf( "%s (%d failure%s)\n", g_fail ? "SOUND TEST FAILED" : "SOUND TEST PASSED", g_fail, g_fail == 1 ? "" : "s" );
	return g_fail ? 1 : 0;
}
