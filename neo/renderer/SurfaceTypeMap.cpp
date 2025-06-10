#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/Common.h"
#include "idlib/math/Math.h"

#include "renderer/SurfaceTypeMap.h"

static const int STM_IDENT = ( 'I' ) | ( 'S' << 8 ) | ( 'T' << 16 ) | ( 'M' << 24 );

static idList<idSurfaceTypeMap *>	stmMaps;
static idStrList					stmMissing;

const idSurfaceTypeMap *idSurfaceTypeMap::Find( const char *mapName ) {
	if ( !mapName || !mapName[0] ) {
		return NULL;
	}
	idStr canonical = mapName;
	canonical.ToLower();
	canonical.BackSlashesToSlashes();
	canonical.SetFileExtension( ".stm" );
	for ( int i = 0; i < stmMaps.Num(); i++ ) {
		if ( stmMaps[i]->name == canonical ) {
			return stmMaps[i];
		}
	}
	if ( stmMissing.FindIndex( canonical ) >= 0 ) {
		return NULL;
	}
	idSurfaceTypeMap *stm = new idSurfaceTypeMap;
	if ( !stm->Load( canonical ) ) {
		delete stm;
		stmMissing.Append( canonical );
		return NULL;
	}
	stmMaps.Append( stm );
	return stm;
}

bool idSurfaceTypeMap::Load( const char *fileName ) {
	name = fileName;
	idFile *f = fileSystem->OpenFileRead( fileName );
	if ( !f ) {
		return false;
	}
	int header[8];
	bool ok = f->Read( header, 2 * sizeof( int ) ) == 2 * (int)sizeof( int );
	for ( int i = 0; ok && i < 2; i++ ) {
		header[i] = LittleInt( header[i] );
	}
	if ( !ok || header[0] != STM_IDENT || ( header[1] != 1 && header[1] != 2 ) ) {
		common->Warning( "idSurfaceTypeMap: %s is not a version 1 or 2 surface type map", fileName );
		fileSystem->CloseFile( f );
		return false;
	}
	ok = f->Read( &header[2], 6 * sizeof( int ) ) == 6 * (int)sizeof( int );
	for ( int i = 2; ok && i < 8; i++ ) {
		header[i] = LittleInt( header[i] );
	}
	width = header[2];
	height = header[3];
	const int numTypes = header[4], namesOffset = header[5], mapOffset = header[6], colorOffset = header[7];
	if ( !ok || width <= 0 || height <= 0 || width > 16384 || height > 16384 || numTypes <= 0 ||
			namesOffset < 8 * (int)sizeof( int ) || mapOffset < namesOffset || colorOffset < mapOffset ) {
		common->Warning( "idSurfaceTypeMap: invalid header in %s", fileName );
		fileSystem->CloseFile( f );
		return false;
	}
	const int numPixels = width * height;

	idList<char> names;
	names.SetNum( mapOffset - namesOffset + 1 );
	f->Seek( namesOffset, FS_SEEK_SET );
	ok = f->Read( names.Ptr(), names.Num() - 1 ) == names.Num() - 1;
	names[ names.Num() - 1 ] = '\0';
	const char *cursor = names.Ptr(), *end = names.Ptr() + names.Num() - 1;
	for ( int i = 0; ok && i < numTypes; i++ ) {
		if ( cursor >= end ) {
			ok = false;
			break;
		}
		surfaceTypes.Append( cursor );
		cursor += strlen( cursor ) + 1;
	}

	map.SetNum( numPixels );
	f->Seek( mapOffset, FS_SEEK_SET );
	ok = ok && f->Read( map.Ptr(), numPixels ) == numPixels;
	if ( ok ) {
		for ( int i = 0; i < numPixels; i++ ) {
			if ( map[i] >= numTypes ) {
				map[i] = 0;
			}
		}
	}
	if ( ok && header[1] == 2 ) {
		colors.SetNum( numPixels * 3 );
		f->Seek( colorOffset, FS_SEEK_SET );
		ok = f->Read( colors.Ptr(), numPixels * 3 ) == numPixels * 3;
	} else if ( ok ) {
		colors.SetNum( numPixels * 3 );
		memset( colors.Ptr(), 255, colors.Num() );
	}
	fileSystem->CloseFile( f );
	if ( !ok ) {
		common->Warning( "idSurfaceTypeMap: %s is truncated", fileName );
		return false;
	}
	return true;
}

const char *idSurfaceTypeMap::GetSurfaceType( const idVec2 &tc, idVec3 *color ) const {
	const float u = tc.x - idMath::Floor( tc.x );
	const float v = tc.y - idMath::Floor( tc.y );
	int x = idMath::ClampInt( 0, width - 1, (int)( width * u ) );
	int y = idMath::ClampInt( 0, height - 1, (int)( height * v ) );
	const int index = x + y * width;
	if ( color ) {
		color->x = colors[ index * 3 + 2 ] * ( 1.0f / 255.0f );
		color->y = colors[ index * 3 + 1 ] * ( 1.0f / 255.0f );
		color->z = colors[ index * 3 + 0 ] * ( 1.0f / 255.0f );
	}
	const int type = map[index];
	return type < surfaceTypes.Num() ? surfaceTypes[type].c_str() : NULL;
}
