#include "sys/platform.h"
#include "idlib/containers/List.h"
#include "idlib/Str.h"
#include "idlib/Token.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/File.h"
#include "framework/Compressor.h"

#include "framework/DeclBinary.h"

static const int BINARY_DECL_FILE_ID	= 0x424C4344;
static const int BINARY_DECL_VERSION	= 3;
static const int BINARY_TOKEN_FILE_ID	= 0x48434244;
static const int BINARY_TOKEN_VERSION	= 2;

typedef struct binaryToken_s {
	idStr		text;
	int			type;
	int			linesCrossed;
	bool		whiteSpace;
} binaryToken_t;

static idList<binaryToken_t>	globalTokens;
static bool						globalTokensLoaded = false;

class idBinaryReader {
public:
					idBinaryReader( const byte *data, int length ) : data( data ), length( length ), pos( 0 ), error( false ) {}

	bool			Ok( void ) const { return !error; }
	int				Tell( void ) const { return pos; }
	int				Remaining( void ) const { return length - pos; }

	bool			Skip( int num ) {
						if ( num < 0 || pos + num > length ) {
							error = true;
							return false;
						}
						pos += num;
						return true;
					}
	int				ReadInt( void ) {
						if ( pos + 4 > length ) {
							error = true;
							return 0;
						}
						int v = data[pos] | ( data[pos+1] << 8 ) | ( data[pos+2] << 16 ) | ( data[pos+3] << 24 );
						pos += 4;
						return v;
					}
	unsigned short	ReadUShort( void ) {
						if ( pos + 2 > length ) {
							error = true;
							return 0;
						}
						unsigned short v = data[pos] | ( data[pos+1] << 8 );
						pos += 2;
						return v;
					}
	byte			ReadByte( void ) {
						if ( pos + 1 > length ) {
							error = true;
							return 0;
						}
						return data[pos++];
					}
	bool			ReadString( idStr &str ) {
						int len = ReadInt();
						if ( error || len < 0 || pos + len > length ) {
							error = true;
							str.Clear();
							return false;
						}
						str.Clear();
						str.Append( (const char *)data + pos, len );
						pos += len;
						return true;
					}

private:
	const byte *	data;
	int				length;
	int				pos;
	bool			error;
};

static bool ReadTokenCache( idBinaryReader &r, idList<binaryToken_t> *tokens ) {
	int numTokens = r.ReadInt();
	if ( !r.Ok() || numTokens < 0 || numTokens > 0x10000 ) {
		return false;
	}
	if ( tokens ) {
		tokens->SetNum( numTokens );
	}
	idStr text;
	for ( int i = 0; i < numTokens; i++ ) {
		r.ReadString( text );
		int type = r.ReadByte();
		r.ReadInt();
		int linesCrossed = r.ReadInt();
		r.ReadInt();
		int whiteSpace = r.ReadByte();
		if ( !r.Ok() ) {
			return false;
		}
		if ( tokens ) {
			binaryToken_t &t = (*tokens)[i];
			t.text = text;
			t.type = type;
			t.linesCrossed = linesCrossed;
			t.whiteSpace = whiteSpace != 0;
		}
	}

	int hashSize = r.ReadInt();
	if ( r.ReadByte() ) {
		r.Skip( hashSize * 2 );
	}
	int indexSize = r.ReadInt();
	if ( r.ReadByte() ) {
		r.Skip( indexSize * 2 );
	}
	r.ReadInt();
	r.ReadInt();
	return r.Ok();
}

static bool Decompress( const byte *src, int srcLength, byte *dst, int dstLength, int wordLength ) {
	idFile_Memory memFile( "declb", (const char *)src, srcLength );
	idCompressor *compressor = idCompressor::AllocHuffman();
	compressor->Init( &memFile, false, wordLength );
	int read = compressor->Read( dst, dstLength );
	delete compressor;
	return read == dstLength;
}

bool DeclBinary_Init( void ) {
	globalTokens.Clear();
	globalTokensLoaded = false;

	byte *buffer;
	int length = fileSystem->ReadFile( "generated/declb/globaltokens.cacheb", (void **)&buffer );
	if ( length <= 0 ) {
		return false;
	}

	idBinaryReader r( buffer, length );
	int ident = r.ReadInt();
	int version = r.ReadInt();
	int originalSize = r.ReadInt();
	int blockSize = r.ReadInt();
	if ( ident != BINARY_TOKEN_FILE_ID || version != BINARY_TOKEN_VERSION || blockSize > r.Remaining() || originalSize <= 0 ) {
		common->Warning( "globaltokens.cacheb: bad header" );
		fileSystem->FreeFile( buffer );
		return false;
	}

	byte *tokenData = (byte *)Mem_Alloc( originalSize );
	bool ok = Decompress( buffer + r.Tell(), blockSize, tokenData, originalSize, 8 );
	fileSystem->FreeFile( buffer );
	if ( ok ) {
		idBinaryReader tr( tokenData, originalSize );
		ok = ReadTokenCache( tr, &globalTokens );
	}
	Mem_Free( tokenData );

	if ( !ok ) {
		common->Warning( "globaltokens.cacheb: failed to decode token table" );
		globalTokens.Clear();
		return false;
	}

	common->Printf( "loaded %d binary decl tokens\n", globalTokens.Num() );
	globalTokensLoaded = true;
	return true;
}

bool DeclBinary_IsAvailable( void ) {
	return globalTokensLoaded;
}

bool declBinaryDebugTokens = false;

static void AppendToken( const binaryToken_t &t, const binaryToken_t *prev, idStr &text ) {
	if ( declBinaryDebugTokens ) {
		text += va( "[%s|t%d|l%d|w%d]", t.text.c_str(), t.type, t.linesCrossed, t.whiteSpace ? 1 : 0 );
		return;
	}
	if ( prev ) {
		if ( t.linesCrossed > 0 ) {
			text.Append( '\n' );
		} else if ( t.whiteSpace || ( t.type != TT_PUNCTUATION && prev->type != TT_PUNCTUATION ) ) {
			text.Append( ' ' );
		}
	}
	if ( t.type == TT_STRING ) {
		text.Append( '\"' );
		text.Append( t.text );
		text.Append( '\"' );
	} else if ( t.type == TT_LITERAL ) {
		text.Append( '\'' );
		text.Append( t.text );
		text.Append( '\'' );
	} else {
		text.Append( t.text );
	}
}

bool DeclBinary_TokensToText( const byte *data, int length, idStr &text ) {
	idBinaryReader r( data, length );
	idStr header;
	if ( !r.ReadString( header ) || header != "LEXB01" ) {
		return false;
	}
	if ( !ReadTokenCache( r, NULL ) ) {
		return false;
	}
	int numIndices = r.ReadInt();
	if ( !r.Ok() || numIndices < 0 || numIndices * 2 > r.Remaining() ) {
		return false;
	}
	text.Clear();
	const binaryToken_t *prev = NULL;
	for ( int i = 0; i < numIndices; i++ ) {
		int index = r.ReadUShort();
		if ( index >= globalTokens.Num() ) {
			return false;
		}
		AppendToken( globalTokens[index], prev, text );
		prev = &globalTokens[index];
	}
	return true;
}

bool DeclBinary_LoadFile( const char *binaryFileName, idList<declBinaryEntry_t> &entries, int &checksum ) {
	entries.Clear();
	checksum = 0;
	if ( !globalTokensLoaded ) {
		return false;
	}

	byte *buffer;
	int length = fileSystem->ReadFile( binaryFileName, (void **)&buffer );
	if ( length <= 0 ) {
		return false;
	}

	idBinaryReader r( buffer, length );
	int ident = r.ReadInt();
	int version = r.ReadInt();
	checksum = r.ReadInt();
	int count = r.ReadInt();
	if ( ident != BINARY_DECL_FILE_ID || version != BINARY_DECL_VERSION || count < 0 || count > 0x100000 ) {
		common->Warning( "%s: not a binary decl file", binaryFileName );
		fileSystem->FreeFile( buffer );
		return false;
	}

	idList<unsigned int> offsets;
	idList<bool> isText;
	entries.SetNum( count );
	offsets.SetNum( count );
	isText.SetNum( count );
	for ( int i = 0; i < count; i++ ) {
		r.ReadString( entries[i].type );
		r.ReadString( entries[i].name );
		isText[i] = r.ReadByte() != 0;
		offsets[i] = (unsigned int)r.ReadInt();
	}
	if ( !r.Ok() ) {
		common->Warning( "%s: truncated decl table", binaryFileName );
		fileSystem->FreeFile( buffer );
		entries.Clear();
		return false;
	}

	idList<declBinaryEntry_t> valid;
	for ( int i = 0; i < count; i++ ) {
		if ( offsets[i] > (unsigned int)( length - 8 ) ) {
			common->Warning( "%s: invalid offset for '%s'", binaryFileName, entries[i].name.c_str() );
			continue;
		}
		idBinaryReader er( buffer + offsets[i], length - offsets[i] );
		unsigned int originalSize = (unsigned int)er.ReadInt();
		unsigned int storedSize = (unsigned int)er.ReadInt();
		if ( storedSize > (unsigned int)er.Remaining() ) {
			common->Warning( "%s: invalid data block for '%s'", binaryFileName, entries[i].name.c_str() );
			continue;
		}
		const byte *stored = buffer + offsets[i] + 8;
		if ( isText[i] ) {
			entries[i].text.Clear();
			entries[i].text.Append( (const char *)stored, strnlen( (const char *)stored, storedSize ) );
		} else {
			byte *lexb = (byte *)Mem_Alloc( originalSize + 1 );
			bool ok = Decompress( stored, storedSize, lexb, originalSize, 16 ) && DeclBinary_TokensToText( lexb, originalSize, entries[i].text );
			Mem_Free( lexb );
			if ( !ok ) {
				common->Warning( "%s: failed to decode '%s'", binaryFileName, entries[i].name.c_str() );
				continue;
			}
		}
		valid.Append( entries[i] );
	}

	fileSystem->FreeFile( buffer );
	entries = valid;
	return true;
}
