#ifndef __TOKENCACHE_H__
#define __TOKENCACHE_H__

#include "idlib/Token.h"
#include "idlib/containers/List.h"
#include "idlib/containers/HashIndex.h"

class idTokenCache {
public:
	unsigned short			FindToken( const idToken& token );
	void					Clear( void );
	int						Num( void ) const { return uniqueTokens.Num(); }
	const idToken&			operator[]( int index ) const { return uniqueTokens[ index ]; }

private:
	idList<idToken>			uniqueTokens;
	idHashIndex				uniqueTokenHash;
};

#endif
