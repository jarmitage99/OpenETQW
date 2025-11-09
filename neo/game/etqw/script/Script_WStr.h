#ifndef __GAME_ETQW_SCRIPT_WSTR_H__
#define __GAME_ETQW_SCRIPT_WSTR_H__

#include <wchar.h>
#include <stdarg.h>

namespace etqwScript {

class idWStr {
public:
	static void Copynz( wchar_t* dest, const wchar_t* src, int destSize ) {
		if ( src == NULL ) {
			src = L"";
		}
		wcsncpy( dest, src, destSize - 1 );
		dest[ destSize - 1 ] = L'\0';
	}

	static int Cmp( const wchar_t* a, const wchar_t* b ) {
		return wcscmp( a, b );
	}

	static int Length( const wchar_t* s ) {
		return static_cast< int >( wcslen( s ) );
	}

	static int snPrintf( wchar_t* dest, int size, const wchar_t* fmt, ... ) {
		va_list argptr;
		va_start( argptr, fmt );
		int len = vswprintf( dest, size, fmt, argptr );
		va_end( argptr );
		dest[ size - 1 ] = L'\0';
		return len;
	}

	static void FromStr( wchar_t* dest, const char* src, int destSize ) {
		int i = 0;
		for ( ; i < destSize - 1 && src[ i ] != '\0'; i++ ) {
			dest[ i ] = static_cast< unsigned char >( src[ i ] );
		}
		dest[ i ] = L'\0';
	}
};

}

#endif
