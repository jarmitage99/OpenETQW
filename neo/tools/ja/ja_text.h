#ifndef __JA_TEXT_H__
#define __JA_TEXT_H__

#include "sys/platform.h"
#include "idlib/Lib.h"
#include "idlib/Str.h"
#include "idlib/Lexer.h"
#include "idlib/Dict.h"
#include "idlib/containers/List.h"
#include "idlib/math/Vector.h"
#include "idlib/math/Matrix.h"
#include "idlib/math/Plane.h"
#include "idlib/geometry/DrawVert.h"

class jaStatement {
public:
	idList<idToken>			tokens;
	idList<jaStatement *>	block;
	bool					hasBlock;
	int						line;

							jaStatement() : hasBlock( false ), line( 0 ) {}
							~jaStatement() { block.DeleteContents( true ); }

	int						NumTokens() const { return tokens.Num(); }
	const char *			Token( int i ) const { return i < tokens.Num() ? tokens[i].c_str() : ""; }
	bool					Is( const char *keyword ) const { return tokens.Num() && !tokens[0].Icmp( keyword ); }

	const jaStatement *		Find( const char *keyword ) const;
	const char *			GetString( const char *keyword, const char *def = "" ) const;
	float					GetFloat( const char *keyword, float def = 0.0f ) const;
	int						GetInt( const char *keyword, int def = 0 ) const;
	bool					GetBool( const char *keyword, bool def = false ) const;
	bool					GetVec( const char *keyword, float *out, int n ) const;

	bool					ReadFloats( int *pos, float *out, int n ) const;
	float					FloatAt( int i ) const { return i < tokens.Num() ? atof( tokens[i].c_str() ) : 0.0f; }

	void					ReadDict( idDict &dict ) const;
};

class jaDocument {
public:
							jaDocument() {}
							~jaDocument() { root.block.DeleteContents( true ); }

	bool					LoadFile( const char *path, bool quiet = false );
	bool					LoadMemory( const char *text, int length, const char *name );

	jaStatement				root;
	idStr					fileName;
	idStr					error;
private:
	bool					ParseBlock( idLexer &src, jaStatement &parent, bool topLevel );
};

#endif
