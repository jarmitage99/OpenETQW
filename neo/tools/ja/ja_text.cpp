#include "tools/ja/ja_common.h"
#include "tools/ja/ja_text.h"

const jaStatement *jaStatement::Find( const char *keyword ) const {
	for ( int i = 0; i < block.Num(); i++ ) {
		if ( block[i]->Is( keyword ) ) {
			return block[i];
		}
	}
	return NULL;
}

const char *jaStatement::GetString( const char *keyword, const char *def ) const {
	const jaStatement *s = Find( keyword );
	return ( s && s->NumTokens() > 1 ) ? s->Token( 1 ) : def;
}

float jaStatement::GetFloat( const char *keyword, float def ) const {
	const jaStatement *s = Find( keyword );
	return ( s && s->NumTokens() > 1 ) ? s->FloatAt( 1 ) : def;
}

int jaStatement::GetInt( const char *keyword, int def ) const {
	const jaStatement *s = Find( keyword );
	return ( s && s->NumTokens() > 1 ) ? atoi( s->Token( 1 ) ) : def;
}

bool jaStatement::GetBool( const char *keyword, bool def ) const {
	const jaStatement *s = Find( keyword );
	if ( !s ) {
		return def;
	}
	return s->NumTokens() > 1 ? atoi( s->Token( 1 ) ) != 0 : true;
}

bool jaStatement::GetVec( const char *keyword, float *out, int n ) const {
	const jaStatement *s = Find( keyword );
	if ( !s ) {
		return false;
	}
	int pos = 1;
	return s->ReadFloats( &pos, out, n );
}

bool jaStatement::ReadFloats( int *pos, float *out, int n ) const {
	int got = 0;
	while ( got < n && *pos < tokens.Num() ) {
		const idToken &t = tokens[ (*pos)++ ];
		if ( t.type == TT_PUNCTUATION && ( t == "(" || t == ")" ) ) {
			continue;
		}
		out[ got++ ] = atof( t.c_str() );
	}
	while ( *pos < tokens.Num() && tokens[ *pos ].type == TT_PUNCTUATION && tokens[ *pos ] == ")" ) {
		(*pos)++;
	}
	return got == n;
}

void jaStatement::ReadDict( idDict &dict ) const {
	for ( int i = 0; i < block.Num(); i++ ) {
		const jaStatement *s = block[i];
		if ( s->NumTokens() >= 2 ) {
			if ( s->NumTokens() == 2 ) {
				dict.Set( s->Token( 0 ), s->Token( 1 ) );
			} else {
				idStr v;
				for ( int j = 1; j < s->NumTokens(); j++ ) {
					if ( s->tokens[j] == "(" || s->tokens[j] == ")" ) {
						continue;
					}
					if ( v.Length() ) {
						v += " ";
					}
					v += s->tokens[j];
				}
				dict.Set( s->Token( 0 ), v );
			}
		}
	}
}

bool jaDocument::LoadFile( const char *path, bool quiet ) {
	void *buffer;
	int len = fileSystem->ReadFile( path, &buffer );
	if ( len < 0 ) {
		error = va( "couldn't read %s", path );
		if ( !quiet ) {
			common->Warning( "ja: %s", error.c_str() );
		}
		return false;
	}
	bool ok = LoadMemory( (const char *)buffer, len, path );
	fileSystem->FreeFile( buffer );
	return ok;
}

bool jaDocument::LoadMemory( const char *text, int length, const char *name ) {
	root.block.DeleteContents( true );
	fileName = name;
	idLexer src( LEXFL_NOSTRINGCONCAT | LEXFL_NOSTRINGESCAPECHARS | LEXFL_ALLOWPATHNAMES | LEXFL_ALLOWNUMBERNAMES |
		LEXFL_ALLOWFLOATEXCEPTIONS | LEXFL_NOFATALERRORS | LEXFL_NODOLLARPRECOMPILE );
	if ( !src.LoadMemory( text, length, name ) ) {
		error = "couldn't load";
		return false;
	}
	root.hasBlock = true;
	return ParseBlock( src, root, true );
}

bool jaDocument::ParseBlock( idLexer &src, jaStatement &parent, bool topLevel ) {
	jaStatement *cur = NULL;
	idToken token;
	while ( src.ReadToken( &token ) ) {
		if ( token.type == TT_PUNCTUATION && token == "}" ) {
			if ( topLevel ) {
				error = va( "%s line %d: unexpected }", fileName.c_str(), token.line );
				return false;
			}
			return true;
		}
		if ( cur && token.linesCrossed > 0 ) {
			cur = NULL;
		}
		if ( token.type == TT_PUNCTUATION && token == "{" ) {
			if ( !cur || cur->hasBlock ) {
				cur = new jaStatement;
				cur->line = token.line;
				parent.block.Append( cur );
			}
			cur->hasBlock = true;
			if ( !ParseBlock( src, *cur, false ) ) {
				if ( error.IsEmpty() ) {
					error = va( "%s line %d: missing }", fileName.c_str(), token.line );
				}
				return false;
			}
			cur = NULL;
			continue;
		}
		if ( token.type == TT_PUNCTUATION && token == "-" ) {
			idToken next;
			if ( src.ReadToken( &next ) ) {
				if ( next.type == TT_NUMBER && next.linesCrossed == 0 ) {
					next.Insert( '-', 0 );
					next.linesCrossed = token.linesCrossed;
					next.line = token.line;
					token = next;
				} else {
					src.UnreadToken( &next );
				}
			}
		}
		if ( !cur ) {
			cur = new jaStatement;
			cur->line = token.line;
			parent.block.Append( cur );
		}
		cur->tokens.Append( token );
	}
	if ( !topLevel ) {
		error = va( "%s: unexpected end of file", fileName.c_str() );
		return false;
	}
	return true;
}
