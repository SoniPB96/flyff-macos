// The sound.inc / default.bgm readers of CSoundManager and CMusicMng, unchanged from dsutil.cpp / Music2.cpp.
// Separate from sound_dsutil.cpp / sound_music.cpp only so tests/sound_test.cpp can link those without CScript.
#include "StdAfx.h"

BOOL CSoundManager::LoadScript( LPCTSTR lpszFileName )
{
	if( !m_bSuccess )
		return FALSE;
	CScript script;
	if( script.Load( lpszFileName ) == FALSE )
		return FALSE;
	MUSIC music;
	int id = script.GetNumber();
	do
	{
		script.GetToken(); // fileName
		_tcscpy( music.szMusicFileName, script.token );
		m_aMusic.SetAtGrow( id, &music );
		id = script.GetNumber();
	} while( script.tok != FINISHED );
	m_aMusic.Optimize();
	return TRUE;
}

BOOL CMusicMng::LoadScript( LPCTSTR lpszFileName )
{
	CScript script;
	if( script.Load( lpszFileName ) == FALSE )
		return FALSE;
	MUSIC music;
	int id = script.GetNumber();
	do
	{
		script.GetToken(); // fileName
		_tcscpy( music.szMusicFileName, script.token );
		m_aMusic.SetAtGrow( id, &music );
		id = script.GetNumber();
	} while( script.tok != FINISHED );
	m_aMusic.Optimize();
	return TRUE;
}

