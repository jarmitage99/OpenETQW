#ifndef __DECLBINARY_H__
#define __DECLBINARY_H__

typedef struct declBinaryEntry_s {
	idStr		type;
	idStr		name;
	idStr		text;
} declBinaryEntry_t;

bool		DeclBinary_Init( void );
bool		DeclBinary_IsAvailable( void );

bool		DeclBinary_LoadFile( const char *binaryFileName, idList<declBinaryEntry_t> &entries, int &checksum );

bool		DeclBinary_TokensToText( const byte *data, int length, idStr &text );

#endif
