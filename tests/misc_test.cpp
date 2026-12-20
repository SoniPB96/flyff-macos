// Test of the "misc" replacements: wincrypt MD5 known answers, registry, version info, crash notes, ff_open_url.
// Build/run (prints PASSED/FAILED, exit code != 0 on failure):
//   B=build/sound/test; mkdir -p $B
//   for f in compat/src/misc_win32.cpp compat/src/misc_game.cpp tests/misc_test.cpp; do tools/cc.sh $f -c -o $PWD/$B/$(basename ${f%.*}).o; done
//   xcrun clang++ $B/misc_win32.o $B/misc_game.o $B/misc_test.o -o $B/misc_test && $B/misc_test
// (tests/run_sound_test.sh runs it too.)
#undef printf
#undef sprintf

void _AddErrorMsg( LPCTSTR str, LPCTSTR strHead );
void InitEH( void );

static int g_fail;
#define CHECK( c ) do { if( c ) printf( "ok    %s\n", #c ); else { printf( "FAIL  %s  (line %d)\n", #c, __LINE__ ); g_fail++; } } while( 0 )

// _Network/tools.cpp md5(), Windows branch, verbatim
static void md5( char* out, const BYTE* pbContent, DWORD cbContent )
{
	HCRYPTPROV hCryptProv;
	HCRYPTHASH hHash;
	BYTE bHash[0x7f];
	DWORD dwHashLen	= 16;	// The MD5 algorithm always returns 16 bytes.
	*out	= '\0';
	if( CryptAcquireContext( &hCryptProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT | CRYPT_MACHINE_KEYSET ) )
	{
		if( CryptCreateHash( hCryptProv, CALG_MD5, 0, 0, &hHash ) )
		{
			if( CryptHashData( hHash, pbContent, cbContent, 0 ) )
			{
				if( CryptGetHashParam( hHash, HP_HASHVAL, bHash, &dwHashLen, 0 ) )
				{
					char tmp[4];
					for( int i = 0; i < 16; i++ )
					{
						sprintf( tmp, "%02x", bHash[i] );
						strcat( out, tmp );
					}
				}
			}
		}
	}
	CryptDestroyHash( hHash );
	CryptReleaseContext( hCryptProv, 0 );
}
static const char* md5( const char* in ) { static char out[64]; md5( out, (const BYTE*)in, (DWORD)strlen( in ) ); return out; }

int main()
{
	// RFC 1321 test suite + a WebBox-style input ("%s%d%d<salt>", user, player id, server)
	CHECK( strcmp( md5( "" ), "d41d8cd98f00b204e9800998ecf8427e" ) == 0 );
	CHECK( strcmp( md5( "abc" ), "900150983cd24fb0d6963f7d28e17f72" ) == 0 );
	CHECK( strcmp( md5( "message digest" ), "f96b697d7cb7938d525a2f31aaf161d0" ) == 0 );
	CHECK( strcmp( md5( "12345678901234567890123456789012345678901234567890123456789012345678901234567890" ), "57edf4a22be3c955ac49da2e2107b67a" ) == 0 );
	printf( "      md5(\"user123Blzq88rBc\") = %s\n", md5( "user123Blzq88rBc" ) );
	HCRYPTPROV prov; HCRYPTHASH h; DWORD n = 0, size = 0;
	CHECK( CryptAcquireContext( &prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT ) && CryptCreateHash( prov, CALG_MD5, 0, 0, &h ) );
	HCRYPTHASH h2;
	CHECK( !CryptCreateHash( prov, 0x8004 /* CALG_SHA1: not provided */, 0, 0, &h2 ) );
	CryptHashData( h, (const BYTE*)"ab", 2, 0 );
	CryptHashData( h, (const BYTE*)"c", 1, 0 );	// incremental
	BYTE dig[16]; n = 16;
	CHECK( CryptGetHashParam( h, HP_HASHVAL, dig, &n, 0 ) && n == 16 && dig[0] == 0x90 && dig[15] == 0x72 );
	n = 4;
	CHECK( CryptGetHashParam( h, HP_HASHSIZE, (BYTE*)&size, &n, 0 ) && size == 16 );
	n = 8;
	CHECK( !CryptGetHashParam( h, HP_HASHVAL, dig, &n, 0 ) && n == 16 );	// buffer too small
	CryptDestroyHash( h );

	// registry
	HKEY hKey = (HKEY)0x1234;
	CHECK( RegOpenKeyEx( HKEY_LOCAL_MACHINE, "Software\\Microsoft\\DirectX SDK", 0, KEY_READ, &hKey ) == ERROR_FILE_NOT_FOUND );
	CHECK( RegCloseKey( hKey ) == ERROR_SUCCESS );	// the game closes keys it failed to open
	CHECK( RegOpenKeyEx( HKEY_LOCAL_MACHINE, "Hardware\\Description\\System\\CentralProcessor\\0", 0, KEY_READ, &hKey ) == ERROR_SUCCESS );
	char cpu[256]; DWORD cb = sizeof( cpu ), type = 0;
	CHECK( RegQueryValueEx( hKey, "ProcessorNameString", NULL, &type, (LPBYTE)cpu, &cb ) == ERROR_SUCCESS && type == REG_SZ && cb == strlen( cpu ) + 1 );
	printf( "      ProcessorNameString = \"%s\"\n", cpu );
	cb = 3;
	CHECK( RegQueryValueEx( hKey, "Identifier", NULL, NULL, (LPBYTE)cpu, &cb ) == ERROR_MORE_DATA && cb > 3 );
	CHECK( RegQueryValueEx( hKey, "~MHz", NULL, NULL, (LPBYTE)cpu, &cb ) == ERROR_FILE_NOT_FOUND );
	CHECK( RegSetValueEx( hKey, "x", 0, REG_SZ, (const BYTE*)"y", 2 ) != ERROR_SUCCESS );
	RegCloseKey( hKey );
	{ CRegKey rg; CHECK( rg.m_hKey == NULL ); }

	// version info: no version resources
	DWORD dwHandle = 1;
	CHECK( GetFileVersionInfoSize( "C:\\Windows\\System32\\msime.ime", &dwHandle ) == 0 && dwHandle == 0 );
	LPVOID p = (LPVOID)1; UINT len = 1;
	CHECK( !VerQueryValue( cpu, "\\", &p, &len ) && p == NULL );

	// crash notes are bounded
	InitEH();
	static char big[5000];
	memset( big, 'x', sizeof( big ) - 1 );
	for( int i = 0; i < 20; i++ )
		_AddErrorMsg( big, "lux-" );	// 100 kB into a 32 kB buffer
	CHECK( true );

	// system browser
	CHECK( !ff_open_url( "about:blank" ) && !ff_open_url( "file:///etc/passwd" ) && !ff_open_url( NULL ) );
	setenv( "FF_URL_OPENER", "/usr/bin/true", 1 );
	CHECK( ff_open_url( "http://billing.gpotato.com/Charge/FlyffItemList.asp" ) );
	setenv( "FF_URL_OPENER", "/usr/bin/false", 1 );
	CHECK( !ff_open_url( "https://example.com/" ) );

	printf( "%s (%d failure%s)\n", g_fail ? "MISC TEST FAILED" : "MISC TEST PASSED", g_fail, g_fail == 1 ? "" : "s" );
	return g_fail ? 1 : 0;
}
