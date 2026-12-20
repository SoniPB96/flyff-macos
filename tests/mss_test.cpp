// Headless test of the Miles stream API (compat/ff_api_mss.h, compat/src/sound_mss.cpp) on miniaudio's null backend:
// first the AIL_* calls directly (status transitions, loop counts, pause/resume, master volume, formats; durations are
// measured in output frames mixed until SMP_DONE), then the unchanged game _Common/Music2.cpp - the v19 Miles music
// player, as DC compiles it - running on top of them. Exit code != 0 on failure. Run: tests/run_mss_test.sh
// Compiled like a game source with ff_api_mss.h force-included (as ff_win32.h would include it).
#include "StdAfx.h"
#include "Music2.cpp"	// $FF_SRC/_Common/Music2.cpp; its #include "mss.h" (RAD's 8.0b header) is a no-op after ff_api_mss.h
#undef printf
#undef fprintf
#undef sprintf
#undef fopen		// the port's ff_fopen (kernel package) is not linked here

// ---------------------------------------------------------------- symbols of other packages (test only)
LPCTSTR Error( LPCTSTR str, ... ) { return str; }
int MessageBox( HWND, const char* text, const char* caption, UINT ) { fprintf( stderr, "MessageBox: %s: %s\n", caption, text ); return 1; }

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

// Peak |sample| of the mixed output over the next `ms` milliseconds (both channels).
static float Peak( int ms = 150 )
{
	Wait( 40 ); ffsnd_take_peak( 0 ); ffsnd_take_peak( 1 );
	Wait( ms );
	float l = ffsnd_take_peak( 0 ), r = ffsnd_take_peak( 1 );
	return l > r ? l : r;
}

// Seconds of output mixed until the stream leaves SMP_PLAYING (polled every 2 ms, like a game loop would).
static double PlayedSeconds( HSTREAM s, BOOL bStart, double timeout = 3.0 )
{
	if( bStart )
		AIL_start_stream( s );
	uint64_t f0 = ffsnd_frames_mixed(), limit = (uint64_t)( timeout * ffsnd_sample_rate() );
	while( AIL_stream_status( s ) == SMP_PLAYING && ffsnd_frames_mixed() - f0 < limit )
		Wait( 2 );
	return (double)( ffsnd_frames_mixed() - f0 ) / ffsnd_sample_rate();
}

static BOOL Near( double v, double want, double tol ) { return v > want - tol && v < want + tol; }

int main( int argc, char** argv )
{
	const char* dir = argc > 1 ? argv[1] : "/tmp/ff_mss_test";
	const char* realOgg = argc > 2 ? argv[2] : "";	// optional: a real game .ogg (absolute path)
	mkdir( dir, 0755 );
	chdir( dir );
	mkdir( "Music", 0755 );
	WriteWav( "Music/tone.wav", 2, 44100, 0.25f, 0.8f, 220.0f );
	WriteWav( "Music/long.wav", 2, 44100, 0.6f, 0.8f, 220.0f );
	WriteWav( "Music/mono22k.wav", 1, 22050, 0.25f, 0.8f, 220.0f );
	setenv( "FF_AUDIO_BACKEND", "null", 1 );

	// ---- driver
	CHECK( AIL_startup() != 0 );
	CHECK( AIL_last_error() != NULL && AIL_last_error()[0] == 0 );
	HDIGDRIVER dig = AIL_open_digital_driver( 44100, 16, MSS_MC_USE_SYSTEM_CONFIG, 0 );
	CHECK( dig != NULL );
	if( !dig )
		return 1;
	printf( "      output: %u Hz (null backend)\n", ffsnd_sample_rate() );

	// ---- open: errors, initial status
	CHECK( AIL_open_stream( dig, "Music\\missing.ogg", 0 ) == NULL );
	printf( "      AIL_last_error: %s\n", AIL_last_error() );
	CHECK( strstr( AIL_last_error(), "missing.ogg" ) != NULL );
	HSTREAM s = AIL_open_stream( dig, "Music\\tone.wav", 0 );	// game-style relative path with '\'
	CHECK( s != NULL );
	if( !s )
		return 1;
	CHECK( AIL_stream_status( s ) == SMP_DONE );	// never started
	CHECK( Peak() == 0.0f );

	// ---- loop counts (default 1 = play once; n = n passes; 0 = forever)
	double t = PlayedSeconds( s, TRUE );
	printf( "      play once (0.25 s file): %.3f s mixed until SMP_DONE\n", t );
	CHECK( Near( t, 0.25, 0.04 ) && AIL_stream_status( s ) == SMP_DONE );
	t = PlayedSeconds( s, TRUE );		// start again after SMP_DONE: from the beginning
	CHECK( Near( t, 0.25, 0.04 ) );
	AIL_set_stream_loop_count( s, 3 );
	t = PlayedSeconds( s, TRUE );
	printf( "      loop count 3: %.3f s\n", t );
	CHECK( Near( t, 0.78, 0.07 ) );
	AIL_set_stream_loop_count( s, 0 );
	AIL_start_stream( s );
	CHECK( AIL_service_stream( s, 0 ) == 0 );
	Wait( 700 );
	CHECK( AIL_stream_status( s ) == SMP_PLAYING );	// looped past 0.25 s
	float p1 = Peak();
	printf( "      loop forever, master 1.0: peak %.3f\n", p1 );
	CHECK( p1 > 0.7f && p1 < 0.85f );

	// ---- master volume (F32 0..1, linear)
	AIL_set_digital_master_volume_level( dig, 0.5f );
	float p = Peak();
	printf( "      master 0.5: peak %.3f (ratio %.3f)\n", p, p / p1 );
	CHECK( Near( p / p1, 0.5, 0.03 ) );
	AIL_set_digital_master_volume_level( dig, 0.25f );
	p = Peak();
	CHECK( Near( p / p1, 0.25, 0.02 ) );
	AIL_set_digital_master_volume_level( dig, 2.0f );		// clamped to 1
	p = Peak();
	CHECK( Near( p / p1, 1.0, 0.04 ) );
	AIL_set_digital_master_volume_level( dig, 1.0f );

	// ---- loop count changed while playing: the current pass is the last one
	AIL_set_stream_loop_count( s, 1 );
	t = PlayedSeconds( s, FALSE );
	printf( "      loop count 0 -> 1 while playing: done after %.3f s\n", t );
	CHECK( t < 0.3 && AIL_stream_status( s ) == SMP_DONE );
	AIL_pause_stream( s, 1 );					// pause/resume of a finished stream: stays done
	CHECK( AIL_stream_status( s ) == SMP_DONE );
	AIL_pause_stream( s, 0 );
	CHECK( AIL_stream_status( s ) == SMP_DONE );
	AIL_close_stream( s );

	// ---- pause keeps the position; start restarts from the beginning
	s = AIL_open_stream( dig, "Music\\long.wav", 0 );	// 0.6 s
	CHECK( s != NULL );
	if( !s )
		return 1;
	AIL_start_stream( s );
	Wait( 300 );
	AIL_pause_stream( s, 1 );
	CHECK( AIL_stream_status( s ) == SMP_STOPPED );
	CHECK( Peak() == 0.0f );
	Wait( 300 );
	CHECK( AIL_stream_status( s ) == SMP_STOPPED );
	AIL_pause_stream( s, 0 );
	CHECK( AIL_stream_status( s ) == SMP_PLAYING );
	t = PlayedSeconds( s, FALSE );
	printf( "      resumed after 0.3 s of 0.6 s: %.3f s left\n", t );
	CHECK( Near( t, 0.3, 0.05 ) );
	AIL_start_stream( s );
	Wait( 300 );
	t = PlayedSeconds( s, TRUE );				// restart in mid-play
	printf( "      started again in mid-play: %.3f s\n", t );
	CHECK( t > 0.55 && t < 0.7 );	// all 0.6 s again (not the 0.3 s left), plus the streamed file's asynchronous seek


	// ---- formats: resampled mono WAV, and Ogg Vorbis / MP3 / FLAC encoded with ffmpeg when it is installed
	static const char* aszFmt[][2] = { { "ogg", "-c:a vorbis -strict -2 -ac 2" }, { "mp3", "-c:a libmp3lame" }, { "flac", "" } };
	BOOL bFfmpeg = system( "command -v ffmpeg >/dev/null 2>&1" ) == 0;
	for( int i = -1; i < 3; i++ )
	{
		char cmd[256], file[64];
		if( i < 0 )
			strcpy( file, "Music\\mono22k.wav" );
		else
		{
			sprintf( file, "Music\\tone.%s", aszFmt[i][0] );
			sprintf( cmd, "ffmpeg -v error -y -i Music/tone.wav %s Music/tone.%s", aszFmt[i][1], aszFmt[i][0] );
			if( !bFfmpeg || system( cmd ) != 0 )
			{
				printf( "skip  %s (no ffmpeg encoder)\n", file );
				continue;
			}
		}
		HSTREAM sf = AIL_open_stream( dig, file, 0 );
		CHECK( sf != NULL );
		if( !sf )
			continue;
		t = PlayedSeconds( sf, TRUE );
		AIL_set_stream_loop_count( sf, 0 );
		AIL_start_stream( sf );
		Wait( 400 );
		p = Peak();
		printf( "      %s: played once %.3f s, looping peak %.3f, status %d\n", file, t, p, AIL_stream_status( sf ) );
		CHECK( Near( t, 0.25, i == 1 ? 0.07 : 0.04 ) );	// mp3: encoder delay/padding
		CHECK( AIL_stream_status( sf ) == SMP_PLAYING && Near( p, p1, 0.08 ) );
		AIL_close_stream( sf );
	}
	if( realOgg[0] )
	{
		timeval t0, t1;
		gettimeofday( &t0, NULL );
		HSTREAM sr = AIL_open_stream( dig, realOgg, 0 );
		AIL_start_stream( sr );
		gettimeofday( &t1, NULL );
		double tOpen = ( t1.tv_sec - t0.tv_sec ) + ( t1.tv_usec - t0.tv_usec ) / 1e6;	// streamed: no full decode up front
		Wait( 300 );
		p = Peak( 300 );
		printf( "      %s: open+start %.3f s, peak %.3f, status %d\n", realOgg, tOpen, p, AIL_stream_status( sr ) );
		CHECK( sr != NULL && AIL_stream_status( sr ) == SMP_PLAYING && p > 0.01f );
		AIL_close_stream( sr );
	}
	else
		printf( "skip  real game .ogg (none found)\n" );

	// ---- NULL handles (Music2.cpp closes/sets volume without checks), closing the driver with an open stream
	AIL_close_stream( NULL );
	AIL_start_stream( NULL );
	AIL_pause_stream( NULL, 1 );
	AIL_set_stream_loop_count( NULL, 0 );
	AIL_set_digital_master_volume_level( NULL, 1.0f );
	CHECK( AIL_stream_status( NULL ) == -1 && AIL_service_stream( NULL, 0 ) == 0 );
	AIL_close_digital_driver( NULL );
	AIL_start_stream( s );					// still playing: the driver closes it
	AIL_close_digital_driver( dig );
	CHECK( ffsnd_sample_rate() == 0 );			// last user: audio output released
	AIL_shutdown();

	// ---- the unchanged game code (_Common/Music2.cpp) on top
	InitCustomSound( TRUE );
	CHECK( g_Dig != NULL );
	CHECK( IsStopMusic() && !IsPlayingMusic() );
	CHECK( !PlayMusic( "Music\\missing.ogg", 0 ) );
	CHECK( PlayMusic( "Music\\tone.wav", 0 ) && IsPlayingMusic() );
	CHECK( !PlayMusic( "Music\\tone.wav", 0 ) );		// same file already playing: ignored
	Wait( 600 );
	CHECK( IsPlayingMusic() );					// loops
	SetVolume( 0.5f );
	p = Peak();
	printf( "      Music2.cpp SetVolume( 0.5 ): peak %.3f\n", p );
	CHECK( Near( p / p1, 0.5, 0.03 ) );
	StopMusic();
	CHECK( IsStopMusic() && !IsPlayingMusic() );
	CHECK( Peak() == 0.0f );
	CHECK( PlayMusic( "Music\\tone.wav", 1 ) );		// stopped -> reopened, plays once
	Wait( 100 );
	CHECK( IsPlayingMusic() );
	Wait( 400 );
	CHECK( IsStopMusic() );
	UnInitCustomSound();
	CHECK( ffsnd_sample_rate() == 0 );

	printf( "%s (%d failure%s)\n", g_fail ? "MSS TEST FAILED" : "MSS TEST PASSED", g_fail, g_fail == 1 ? "" : "s" );
	return g_fail ? 1 : 0;
}
