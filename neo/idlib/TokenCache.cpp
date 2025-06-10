#include "sys/platform.h"
#include "idlib/TokenCache.h"

static const char tokenCacheWhiteSpace[] = " ";

unsigned short idTokenCache::FindToken( const idToken& token ) {
	int hashKey = uniqueTokenHash.GenerateKey( token.c_str(), true );
	bool whiteSpace = token.WhiteSpaceBeforeToken() > 0;
	for ( int i = uniqueTokenHash.First( hashKey ); i != -1; i = uniqueTokenHash.Next( i ) ) {
		const idToken& hashedToken = uniqueTokens[ i ];
		if ( hashedToken.type != token.type ) {
			continue;
		}
		if ( ( hashedToken.subtype & ~TT_VALUESVALID ) != ( token.subtype & ~TT_VALUESVALID ) ) {
			continue;
		}
		if ( hashedToken.linesCrossed != token.linesCrossed || hashedToken.flags != token.flags ) {
			continue;
		}
		if ( ( hashedToken.WhiteSpaceBeforeToken() > 0 ) != whiteSpace ) {
			continue;
		}
		if ( hashedToken.Cmp( token.c_str() ) == 0 ) {
			return i;
		}
	}
	idToken& stored = uniqueTokens.Alloc();
	stored = token;
	stored.line = 0;
	stored.next = NULL;
	stored.whiteSpaceStart_p = tokenCacheWhiteSpace;
	stored.whiteSpaceEnd_p = whiteSpace ? tokenCacheWhiteSpace + 1 : tokenCacheWhiteSpace;
	int index = uniqueTokens.Num() - 1;
	assert( index < 0xFFFF );
	uniqueTokenHash.Add( hashKey, index );
	return index;
}

void idTokenCache::Clear( void ) {
	uniqueTokens.Clear();
	uniqueTokenHash.Clear();
}
