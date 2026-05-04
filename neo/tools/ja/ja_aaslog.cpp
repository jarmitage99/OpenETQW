#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aaslog.h"
#include <time.h>

static idStr ja_aasLog;

static void JA_AASLogAppend( const char *text ) {
	for ( const char *c = text; *c; c++ ) {
		if ( *c == '\r' ) {
			if ( c[1] == '\n' || c[1] == '\r' ) {
				continue;
			}
			int n = ja_aasLog.Length();
			while ( n > 0 && ja_aasLog[n - 1] != '\n' ) {
				n--;
			}
			if ( n > 0 ) {
				ja_aasLog.CapLength( n );
			}
			continue;
		}
		if ( *c == '\n' ) {
			ja_aasLog.Append( '\r' );
		}
		ja_aasLog.Append( *c );
	}
}

void JA_AASLog( const char *fmt, ... ) {
	char text[2048];
	va_list argptr;
	va_start( argptr, fmt );
	idStr::vsnPrintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );
	idStr console = text;
	console.Replace( "\r", "" );
	common->Printf( "%s", console.c_str() );
	JA_AASLogAppend( text );
}

void JA_AASLogWrite( const char *dir, const char *stage ) {
	time_t now = time( NULL );
	const struct tm *t = localtime( &now );
	idStr path = va( "%s/compiler_log_%s_%04d_%02d_%02d_%02d_%02d_%02d.log", dir, stage, t->tm_year + 1900, t->tm_mon, t->tm_mday,
		t->tm_hour, t->tm_min, t->tm_sec );
	idFile *f = fileSystem->OpenFileWrite( path );
	if ( !f ) {
		return;
	}
	f->Write( ja_aasLog.c_str(), ja_aasLog.Length() );
	fileSystem->CloseFile( f );
}

void JA_AASLogClear() {
	ja_aasLog.Clear();
}

double JA_AASSeconds( int startMsec ) {
	return ( Sys_Milliseconds() - startMsec ) / 1000.0;
}
