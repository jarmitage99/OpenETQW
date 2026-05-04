#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "idlib/math/Quat.h"
#include "idlib/math/Polynomial.h"
#include "framework/FileSystem.h"
#include "Game_local.h"
#include "Entity.h"

#include "etqw/EtqwEntities.h"
#include "idlib/math/Lcp.h"
#include "Player.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwPathing.h"
#include "etqw/EtqwAAS.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/script/Script_Events.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgString;
using etqwScript::EventArgVector;
using etqwScript::EventArgBool;

const int ETQW_MAX_PATHPOINTS = 128;

class etqwVehiclePathGrid {
public:
							etqwVehiclePathGrid( const idDeclEtqwGeneric* decl, const idBounds& bounds );

	bool					IsValid( void ) const { return size > 0; }
	void					SetupPathPoints( const idVec3& position, idList< idVec3 >& points, int seed, float cornerX, float cornerY ) const;

private:
	int						GetSize( void ) const { return size; }
	void					GetPoint( int x, int y, idVec3& point ) const;
	void					GetPointInternal( int x, int y, idVec3& point ) const;
	void					GetEdgePoint( int x, int y, int& nx, int& ny, int seed, float cornerX, float cornerY ) const;
	float					GetCoordsForPoint( int& x, int& y, int& xmin, int& ymin, const idVec3& pos ) const;
	void					AdjustTargetForStart( const idVec3& start, const idVec3& target, int& x, int& y, const int& xmin, const int& ymin ) const;

	int						size;
	idList< float >			heights;
	idBounds				bounds;
	idVec3					cellSize;
};

struct etqwDeployMask_t {
	idStr					declName;
	int						width;
	int						height;
	idList< byte >			bits;
};

struct etqwPlayZone_t {
	idStr					name;
	idStr					title;
	idBounds				bounds;
	int						flags;
	int						priority;
	idStr					commandMap;
	idStr					target;
	idStrList				pathNames;
	idList< etqwVehiclePathGrid* >	paths;
	idList< const etqwDeployMask_t* >	masks;
};

static idList< etqwPlayZone_t* > playZones;
static idStrList playZoneAreaNames;
static idList< etqwDeployMask_t* > deployMasks;
static idStrList deployMaskNames;

static bool LoadMaskTGA( const char* fileName, etqwDeployMask_t& mask ) {
	byte* buffer = NULL;
	int length = fileSystem->ReadFile( fileName, reinterpret_cast< void** >( &buffer ) );
	if ( buffer == NULL || length < 18 ) {
		if ( buffer != NULL ) {
			fileSystem->FreeFile( buffer );
		}
		return false;
	}
	int idLength = buffer[ 0 ];
	int imageType = buffer[ 2 ];
	int width = buffer[ 12 ] | ( buffer[ 13 ] << 8 );
	int height = buffer[ 14 ] | ( buffer[ 15 ] << 8 );
	int bpp = buffer[ 16 ] / 8;
	bool topDown = ( buffer[ 17 ] & 0x20 ) != 0;
	if ( ( imageType != 2 && imageType != 3 && imageType != 10 && imageType != 11 ) || bpp < 1 || bpp > 4 || width <= 0 || height <= 0 ) {
		fileSystem->FreeFile( buffer );
		return false;
	}
	idList< byte > pixels;
	pixels.SetNum( width * height );
	const byte* src = buffer + 18 + idLength;
	const byte* end = buffer + length;
	int count = width * height;
	int pixel = 0;
	bool rle = imageType == 10 || imageType == 11;
	while ( pixel < count && src < end ) {
		int run = 1;
		bool packet = false;
		if ( rle ) {
			run = ( *src & 0x7f ) + 1;
			packet = ( *src & 0x80 ) != 0;
			src++;
		}
		for ( int i = 0; i < run && pixel < count; i++ ) {
			if ( src + bpp > end ) {
				break;
			}
			byte value = bpp >= 3 ? src[ 2 ] : src[ 0 ];
			pixels[ pixel++ ] = value;
			if ( !packet ) {
				src += bpp;
			}
		}
		if ( packet ) {
			src += bpp;
		}
	}
	fileSystem->FreeFile( buffer );
	mask.width = width;
	mask.height = height;
	mask.bits.SetNum( width * height );
	for ( int y = 0; y < height; y++ ) {
		int row = topDown ? ( height - 1 - y ) : y;
		for ( int x = 0; x < width; x++ ) {
			mask.bits[ x + y * width ] = pixels[ x + row * width ] > 0 ? 1 : 0;
		}
	}
	return true;
}

static const etqwDeployMask_t* FindDeployMask( const char* declName ) {
	for ( int i = 0; i < deployMasks.Num(); i++ ) {
		if ( deployMasks[ i ]->declName.Icmp( declName ) == 0 ) {
			return deployMasks[ i ];
		}
	}
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "deployMask", declName );
	if ( decl == NULL ) {
		gameLocal.Warning( "Invalid Deploy Mask '%s'", declName );
		return NULL;
	}
	idStr text;
	text.Fill( ' ', decl->GetTextLength() + 1 );
	decl->GetText( &text[ 0 ] );
	idLexer src( text.c_str(), text.Length(), decl->GetName(), DECL_LEXER_FLAGS );
	idToken token;
	etqwDeployMask_t* mask = new etqwDeployMask_t;
	mask->declName = declName;
	mask->width = 0;
	mask->height = 0;
	if ( src.SkipUntilString( "{" ) ) {
		while ( src.ReadToken( &token ) && token != "}" ) {
			if ( token.Icmp( "mask" ) == 0 && src.ReadToken( &token ) ) {
				if ( !LoadMaskTGA( token, *mask ) ) {
					gameLocal.Warning( "deploy mask '%s': couldn't load '%s'", declName, token.c_str() );
				}
			}
		}
	}
	deployMasks.Append( mask );
	return mask;
}

int Etqw_GetDeploymentMaskHandle( const char* name ) {
	for ( int i = 0; i < deployMaskNames.Num(); i++ ) {
		if ( deployMaskNames[ i ].Icmp( name ) == 0 ) {
			return i;
		}
	}
	deployMaskNames.Append( name );
	return deployMaskNames.Num() - 1;
}

static bool DeployMaskIsClear( const etqwDeployMask_t* mask, const idBounds& zoneBounds, const idBounds& bounds ) {
	if ( mask->width <= 1 || mask->height <= 1 ) {
		return false;
	}
	float boxWidth = ( zoneBounds[ 1 ].x - zoneBounds[ 0 ].x ) / mask->width;
	float boxHeight = ( zoneBounds[ 1 ].y - zoneBounds[ 0 ].y ) / mask->height;
	int minx = Max( 0, static_cast< int >( idMath::Floor( ( bounds[ 0 ].x - zoneBounds[ 0 ].x ) / boxWidth ) ) );
	int miny = Max( 0, static_cast< int >( idMath::Floor( ( bounds[ 0 ].y - zoneBounds[ 0 ].y ) / boxHeight ) ) );
	int maxx = Min( mask->width - 1, static_cast< int >( idMath::Floor( ( bounds[ 1 ].x - zoneBounds[ 0 ].x ) / boxWidth ) ) );
	int maxy = Min( mask->height - 1, static_cast< int >( idMath::Floor( ( bounds[ 1 ].y - zoneBounds[ 0 ].y ) / boxHeight ) ) );
	for ( int x = minx; x <= maxx; x++ ) {
		for ( int y = miny; y <= maxy; y++ ) {
			if ( !mask->bits[ x + y * mask->width ] ) {
				return false;
			}
		}
	}
	return true;
}

etqwVehiclePathGrid::etqwVehiclePathGrid( const idDeclEtqwGeneric* decl, const idBounds& _bounds ) {
	size = 0;
	bounds = _bounds;
	idStr text;
	text.Fill( ' ', decl->GetTextLength() + 1 );
	decl->GetText( &text[ 0 ] );
	idLexer src( text.c_str(), text.Length(), decl->GetName(), DECL_LEXER_FLAGS );
	idToken token;
	if ( !src.SkipUntilString( "{" ) || !src.ExpectTokenString( "numsamples" ) || !src.ExpectTokenType( TT_NUMBER, TT_INTEGER, &token ) ) {
		gameLocal.Warning( "bad vehicle path '%s'", decl->GetName() );
		return;
	}
	int numSamples = token.GetIntValue();
	heights.SetNum( numSamples * numSamples );
	if ( !src.Parse2DMatrix( numSamples, numSamples, heights.Ptr() ) ) {
		gameLocal.Warning( "bad vehicle path '%s'", decl->GetName() );
		return;
	}
	size = numSamples;
	cellSize = ( bounds[ 1 ] - bounds[ 0 ] ) * ( 1.0f / ( size + 1 ) );
}

void etqwVehiclePathGrid::GetPoint( int x, int y, idVec3& point ) const {
	if ( x < 0 || x > GetSize() || y < 0 || y > GetSize() ) {
		point = vec3_origin;
		return;
	}
	GetPointInternal( x, y, point );
}

void etqwVehiclePathGrid::GetPointInternal( int x, int y, idVec3& point ) const {
	point[ 0 ] = ( ( x + 0.5f ) * cellSize[ 0 ] ) + bounds[ 0 ][ 0 ];
	point[ 1 ] = bounds[ 1 ][ 1 ] - ( ( y + 0.5f ) * cellSize[ 1 ] );
	int cx = idMath::ClampInt( 0, size - 1, x );
	int cy = idMath::ClampInt( 0, size - 1, y );
	point[ 2 ] = heights[ cx * size + cy ];
}

void etqwVehiclePathGrid::GetEdgePoint( int x, int y, int& nx, int& ny, int seed, float cornerX, float cornerY ) const {
	nx = x;
	ny = y;
	idRandom random( seed );
	cornerX = cornerX > 0.0f ? 1.0f : cornerX;
	cornerX = cornerX < 0.0f ? -1.0f : cornerX;
	cornerY = cornerY > 0.0f ? 1.0f : cornerY;
	cornerY = cornerY < 0.0f ? -1.0f : cornerY;
	if ( cornerX == 0.0f && cornerY == 0.0f ) {
		bool xleft = x > ( GetSize() / 2 );
		bool ytop = y > ( GetSize() / 2 );
		if ( random.RandomFloat() > 0.5f ) {
			nx = xleft ? 0 : GetSize() - 1;
			ny += random.CRandomFloat() * 10;
			ny = idMath::ClampInt( 0, GetSize() - 1, ny );
		} else {
			ny = ytop ? 0 : GetSize() - 1;
			nx += random.CRandomFloat() * 10;
			nx = idMath::ClampInt( 0, GetSize() - 1, nx );
		}
		return;
	}
	int minX, maxX, minY, maxY;
	if ( cornerX == -1.0f ) {
		minX = 0;
		maxX = static_cast< int >( GetSize() * 0.4f );
	} else {
		minX = static_cast< int >( GetSize() * 0.6f );
		maxX = GetSize() - 1;
	}
	if ( cornerY == 1.0f ) {
		minY = 0;
		maxY = static_cast< int >( GetSize() * 0.4f );
	} else {
		minY = static_cast< int >( GetSize() * 0.6f );
		maxY = GetSize() - 1;
	}
	if ( random.RandomFloat() > 0.5f ) {
		nx = random.RandomInt( maxX - minX ) + minX;
		ny = cornerY == 1.0f ? minY : maxY;
	} else {
		nx = cornerX == -1.0f ? minX : maxX;
		ny = random.RandomInt( maxY - minY ) + minY;
	}
}

float etqwVehiclePathGrid::GetCoordsForPoint( int& _x, int& _y, int& xmin, int& ymin, const idVec3& pos ) const {
	float bestLen = -1.0f;
	float averageHeight = 0.0f;
	_x = 0;
	_y = 0;
	xmin = 0;
	ymin = 0;
	for ( int x = 0; x < GetSize() - 1; x++ ) {
		idVec3 point, point2;
		GetPointInternal( x, 0, point );
		GetPointInternal( x + 1, 0, point2 );
		if ( pos[ 0 ] >= point[ 0 ] && pos[ 0 ] <= point2[ 0 ] ) {
			xmin = x;
			break;
		}
	}
	for ( int y = GetSize() - 1; y > 0; y-- ) {
		idVec3 point, point2;
		GetPointInternal( 0, y, point );
		GetPointInternal( 0, y - 1, point2 );
		if ( pos[ 1 ] >= point[ 1 ] && pos[ 1 ] <= point2[ 1 ] ) {
			ymin = y - 1;
			break;
		}
	}
	for ( int x = xmin; x <= xmin + 1; x++ ) {
		for ( int y = ymin; y <= ymin + 1; y++ ) {
			idVec3 point;
			GetPointInternal( x, y, point );
			averageHeight += point[ 2 ];
			idVec3 dist = point - pos;
			dist[ 2 ] = 0.0f;
			float len = dist.LengthSqr();
			if ( bestLen == -1.0f || len < bestLen ) {
				bestLen = len;
				_x = x;
				_y = y;
			}
		}
	}
	return averageHeight * 0.25f;
}

void etqwVehiclePathGrid::AdjustTargetForStart( const idVec3& start, const idVec3& target, int& _x, int& _y, const int& xmin, const int& ymin ) const {
	float bestLen = -1.0f;
	idVec3 dist = target - start;
	dist[ 2 ] = 0.0f;
	dist.Normalize();
	for ( int x = xmin; x <= xmin + 1; x++ ) {
		for ( int y = ymin; y <= ymin + 1; y++ ) {
			idVec3 pos;
			GetPointInternal( x, y, pos );
			idVec3 temp = pos - start;
			temp[ 2 ] = 0.0f;
			temp = ( temp * dist ) * dist;
			float len = temp.LengthSqr();
			if ( bestLen == -1.0f || len < bestLen ) {
				bestLen = len;
				_x = x;
				_y = y;
			}
		}
	}
}

void etqwVehiclePathGrid::SetupPathPoints( const idVec3& position, idList< idVec3 >& points, int seed, float cornerX, float cornerY ) const {
	int x, y, xmin, ymin, nx, ny;
	GetCoordsForPoint( x, y, xmin, ymin, position );
	GetEdgePoint( x, y, nx, ny, seed, cornerX, cornerY );
	idVec3 edgePos;
	GetPointInternal( nx, ny, edgePos );
	AdjustTargetForStart( edgePos, position, x, y, xmin, ymin );
	bool ymainaxis = abs( ny - y ) > abs( nx - x );
	int loopPos, loopDir, loopStart, loopEnd;
	float loopLen;
	if ( ymainaxis ) {
		loopPos = ny;
		loopStart = ny;
		loopDir = ny > y ? -1 : 1;
		loopLen = ny - y;
		loopEnd = y;
	} else {
		loopPos = nx;
		loopStart = nx;
		loopDir = nx > x ? -1 : 1;
		loopLen = nx - x;
		loopEnd = x;
	}
	idVec3 lastPos;
	GetPoint( nx, ny, lastPos );
	points.Clear();
	while ( loopPos != loopEnd ) {
		int currentPos[ 2 ];
		loopPos += loopDir;
		float frac = ( loopPos - loopStart ) / loopLen;
		if ( ymainaxis ) {
			currentPos[ 0 ] = nx + ( ( nx - x ) * frac );
			currentPos[ 1 ] = loopPos;
		} else {
			currentPos[ 0 ] = loopPos;
			currentPos[ 1 ] = ny + ( ( ny - y ) * frac );
		}
		idVec3 newPos;
		GetPointInternal( currentPos[ 0 ], currentPos[ 1 ], newPos );
		points.Append( newPos );
		lastPos = newPos;
	}
	idVec3 hoverPos = position;
	hoverPos[ 2 ] = lastPos[ 2 ];
	points.Append( hoverPos );
}

void Etqw_CreatePlayZone( const idDict& info, const idBounds& bounds ) {
	etqwPlayZone_t* zone = new etqwPlayZone_t;
	zone->name = info.GetString( "name" );
	zone->title = info.GetString( "title" );
	zone->bounds = bounds;
	zone->priority = info.GetInt( "priority", "0" );
	zone->commandMap = info.GetString( "mtr_commandmap" );
	zone->target = info.GetString( "target" );
	zone->flags = 0;
	static const char* flagKeys[] = { "zone_commandmap", "zone_playzone", "zone_deployment", "zone_paths", "zone_heightmap", "zone_vehicle_route", "zone_world", "zone_choosable", NULL };
	for ( int i = 0; flagKeys[ i ] != NULL; i++ ) {
		if ( info.GetBool( flagKeys[ i ] ) ) {
			zone->flags |= BIT( i );
		}
	}
	const idKeyValue* kv = NULL;
	while ( ( kv = info.MatchPrefix( "path_", kv ) ) != NULL ) {
		const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "vehiclePath", kv->GetValue() );
		if ( decl == NULL ) {
			gameLocal.Warning( "Invalid Path '%s' on Playzone '%s'", kv->GetValue().c_str(), zone->name.c_str() );
			continue;
		}
		etqwVehiclePathGrid* grid = new etqwVehiclePathGrid( decl, bounds );
		if ( !grid->IsValid() ) {
			delete grid;
			continue;
		}
		zone->pathNames.Append( kv->GetKey().Right( kv->GetKey().Length() - 5 ) );
		zone->paths.Append( grid );
	}
	kv = NULL;
	while ( ( kv = info.MatchPrefix( "dm_", kv ) ) != NULL ) {
		int handle = Etqw_GetDeploymentMaskHandle( kv->GetKey() );
		while ( zone->masks.Num() <= handle ) {
			zone->masks.Append( NULL );
		}
		zone->masks[ handle ] = FindDeployMask( kv->GetValue() );
	}
	playZones.Append( zone );
}

void Etqw_ClearPlayZones( void ) {
	for ( int i = 0; i < playZones.Num(); i++ ) {
		playZones[ i ]->paths.DeleteContents( true );
	}
	playZones.DeleteContents( true );
	playZoneAreaNames.Clear();
	deployMasks.DeleteContents( true );
}

void Etqw_SetPlayZoneAreaName( int areaNum, const char* name ) {
	if ( areaNum < 0 ) {
		return;
	}
	while ( playZoneAreaNames.Num() <= areaNum ) {
		playZoneAreaNames.Append( "" );
	}
	playZoneAreaNames[ areaNum ] = name;
}

static const etqwPlayZone_t* AreaPlayZone( const idVec3& point ) {
	int areaNum = gameRenderWorld != NULL ? gameRenderWorld->PointInArea( point ) : -1;
	if ( areaNum < 0 || areaNum >= playZoneAreaNames.Num() || playZoneAreaNames[ areaNum ].IsEmpty() ) {
		return NULL;
	}
	for ( int i = 0; i < playZones.Num(); i++ ) {
		if ( playZones[ i ]->target.IsEmpty() || playZoneAreaNames[ areaNum ].Icmp( playZones[ i ]->target ) != 0 ) {
			continue;
		}
		return playZones[ i ];
	}
	return NULL;
}

static const etqwPlayZone_t* GetPlayZone( const idVec3& point, int flags ) {
	const etqwPlayZone_t* areaZone = AreaPlayZone( point );
	if ( areaZone != NULL && ( areaZone->flags & flags ) != 0 ) {
		return areaZone;
	}
	int bestPriority = -1;
	const etqwPlayZone_t* best = NULL;
	for ( int i = 0; i < playZones.Num(); i++ ) {
		const etqwPlayZone_t* zone = playZones[ i ];
		if ( ( zone->flags & flags ) == 0 || zone->priority < bestPriority ) {
			continue;
		}
		if ( point.x < zone->bounds[ 0 ].x || point.x > zone->bounds[ 1 ].x || point.y < zone->bounds[ 0 ].y || point.y > zone->bounds[ 1 ].y ) {
			continue;
		}
		bestPriority = zone->priority;
		best = zone;
	}
	return best;
}

int Etqw_NumChoosablePlayZones( void ) {
	int count = 0;
	for ( int i = 0; i < playZones.Num(); i++ ) {
		if ( playZones[ i ]->flags & ETQW_PZF_CHOOSABLE ) {
			count++;
		}
	}
	return count;
}

const char* Etqw_ChoosablePlayZoneTitle( int id ) {
	int count = 0;
	for ( int i = 0; i < playZones.Num(); i++ ) {
		if ( ( playZones[ i ]->flags & ETQW_PZF_CHOOSABLE ) == 0 ) {
			continue;
		}
		if ( count == id ) {
			return playZones[ i ]->title.c_str();
		}
		count++;
	}
	return "";
}

bool Etqw_GetPlayZoneCommandMap( const idVec3& point, int flags, idStr& material, idBounds& bounds ) {
	const etqwPlayZone_t* zone = GetPlayZone( point, flags );
	if ( zone == NULL ) {
		return false;
	}
	material = zone->commandMap;
	bounds = zone->bounds;
	return true;
}

bool Etqw_GetChoosablePlayZoneCommandMap( int id, idStr& material, idBounds& bounds ) {
	int count = 0;
	for ( int i = 0; i < playZones.Num(); i++ ) {
		if ( ( playZones[ i ]->flags & ETQW_PZF_CHOOSABLE ) == 0 ) {
			continue;
		}
		if ( count == id ) {
			material = playZones[ i ]->commandMap;
			bounds = playZones[ i ]->bounds;
			return true;
		}
		count++;
	}
	return false;
}

int Etqw_ChoosablePlayZoneIndex( const idVec3& point ) {
	const etqwPlayZone_t* zone = GetPlayZone( point, ETQW_PZF_COMMANDMAP );
	int count = 0;
	for ( int i = 0; i < playZones.Num(); i++ ) {
		if ( ( playZones[ i ]->flags & ETQW_PZF_CHOOSABLE ) == 0 ) {
			continue;
		}
		if ( playZones[ i ] == zone ) {
			return count;
		}
		count++;
	}
	return -1;
}

bool Etqw_CheckDeployMask( const idBounds& bounds, int handle ) {
	const etqwPlayZone_t* zone = GetPlayZone( bounds.GetCenter(), ETQW_PZF_DEPLOYMENT );
	if ( zone == NULL || handle < 0 || handle >= zone->masks.Num() || zone->masks[ handle ] == NULL ) {
		return false;
	}
	return DeployMaskIsClear( zone->masks[ handle ], zone->bounds, bounds );
}

ETQW_SYS_EVENT( getDeployMask ) {
	sdProgram::ReturnInteger( Etqw_GetDeploymentMaskHandle( EventArgString( args, 0 ) ) );
}

ETQW_SYS_EVENT( checkDeployMask ) {
	sdProgram::ReturnFloat( Etqw_CheckDeployMask( idBounds( EventArgVector( args, 0 ), EventArgVector( args, 1 ) ), EventArgInt( args, 2 ) ) ? 1.0f : 0.0f );
}

CLASS_DECLARATION( idEntity, etqwPlayZoneEntity )
END_CLASS

void etqwPlayZoneEntity::Spawn( void ) {
	idBounds absBounds;
	absBounds.FromTransformedBounds( GetPhysics()->GetBounds(), GetPhysics()->GetOrigin(), GetPhysics()->GetAxis() );
	Etqw_CreatePlayZone( spawnArgs, absBounds );
	PostEventMS( &EV_Remove, 0 );
}

CLASS_DECLARATION( idEntity, etqwPlayZoneMarker )
END_CLASS

void etqwPlayZoneMarker::Spawn( void ) {
	int areaNum = gameRenderWorld->PointInArea( GetPhysics()->GetOrigin() );
	if ( areaNum != -1 ) {
		idList< int > areas;
		gameRenderWorld->EtqwFloodAreas( areaNum, ETQW_PORTAL_PLAYZONE, areas );
		for ( int i = 0; i < areas.Num(); i++ ) {
			Etqw_SetPlayZoneAreaName( areas[ i ], GetName() );
		}
	}
	PostEventMS( &EV_Remove, 0 );
}

CLASS_DECLARATION( idEntity, etqwAASObstacle )
	EVENT( EV_Activate,		etqwAASObstacle::Event_Activate )
END_CLASS

void etqwAASObstacle::Spawn( void ) {
	enabled = !spawnArgs.GetBool( "start_on", "1" );
	team = spawnArgs.GetInt( "team", "2" );
	ChangeAreaState();
}

void etqwAASObstacle::Event_Activate( idEntity* activator ) {
	enabled = !enabled;
	ChangeAreaState();
}

void etqwAASObstacle::ChangeAreaState( void ) {
	Etqw_AASEnableArea( name.c_str(), GetPhysics()->GetAbsBounds(), team, enabled );
}

float etqwScriptEntity::PathGetLength( void ) const {
	float length = 0.0f;
	for ( int i = 1; i < pathPoints.Num(); i++ ) {
		length += ( pathPoints[ i - 1 ].origin - pathPoints[ i ].origin ).Length();
	}
	return length;
}

const idVec3& etqwScriptEntity::PathGetPoint( int index ) const {
	if ( index < 0 || index >= pathPoints.Num() ) {
		return vec3_origin;
	}
	return pathPoints[ index ].origin;
}

void etqwScriptEntity::PathGetPosition( float position, idVec3& result ) {
	if ( lastPathPosition > position ) {
		lastPathLength = 0.0f;
		lastPathPoint = 0;
	}
	lastPathPosition = position;
	float length = lastPathLength;
	int numPoints = pathPoints.Num();
	if ( numPoints == 0 ) {
		result = vec3_origin;
		return;
	}
	if ( lastPathPoint == numPoints - 1 ) {
		result = pathPoints[ lastPathPoint ].origin;
		return;
	}
	for ( int i = lastPathPoint + 1; i < numPoints; i++ ) {
		float oldLength = length;
		const idVec3& p1 = pathPoints[ i - 1 ].origin;
		const idVec3& p2 = pathPoints[ i ].origin;
		float distance = ( p1 - p2 ).Length();
		length += distance;
		lastPathLength = oldLength;
		lastPathPoint = i - 1;
		if ( length > position ) {
			float blendFactor = ( position - oldLength ) / distance;
			result = p1 + ( p2 - p1 ) * blendFactor;
			return;
		}
		if ( i == numPoints - 1 ) {
			result = p2;
			lastPathPoint = numPoints - 1;
			return;
		}
	}
	result = vec3_origin;
}

void etqwScriptEntity::PathGetDirection( float position, idVec3& result ) {
	if ( lastPathPosition != position ) {
		idVec3 temp;
		PathGetPosition( position, temp );
	}
	if ( pathPoints.Num() == 0 || lastPathPoint == pathPoints.Num() - 1 ) {
		result = vec3_origin;
		return;
	}
	idVec3 delta = pathPoints[ lastPathPoint + 1 ].origin - pathPoints[ lastPathPoint ].origin;
	delta.Normalize();
	result = delta;
}

void etqwScriptEntity::PathGetAxes( float position, idMat3& result ) {
	if ( lastPathPosition > position ) {
		lastPathLength = 0.0f;
		lastPathPoint = 0;
	}
	lastPathPosition = position;
	float length = lastPathLength;
	int numPoints = pathPoints.Num();
	if ( numPoints == 0 ) {
		result.Identity();
		return;
	}
	if ( lastPathPoint == numPoints - 1 ) {
		result = pathPoints[ lastPathPoint ].axis;
		return;
	}
	for ( int i = lastPathPoint + 1; i < numPoints; i++ ) {
		float oldLength = length;
		float distance = ( pathPoints[ i - 1 ].origin - pathPoints[ i ].origin ).Length();
		length += distance;
		lastPathLength = oldLength;
		lastPathPoint = i - 1;
		if ( length > position ) {
			float blendFactor = ( position - oldLength ) / distance;
			idQuat qi;
			qi.Slerp( pathPoints[ i - 1 ].axis.ToQuat(), pathPoints[ i ].axis.ToQuat(), blendFactor );
			result = qi.ToMat3();
			return;
		}
		if ( i == numPoints - 1 ) {
			result = pathPoints[ i ].axis;
			lastPathPoint = numPoints - 1;
			return;
		}
	}
	result.Identity();
}

void etqwScriptEntity::LevelPathSegment( float maxSlope, int startPoint, int endPoint, bool reverse ) {
	int iDelta = reverse ? -1 : 1;
	for ( int i = startPoint; i != endPoint; i += iDelta ) {
		if ( !reverse && i == endPoint - 1 ) {
			break;
		}
		idVec3& point = pathPoints[ i ].origin;
		idVec3& nextPoint = pathPoints[ i + iDelta ].origin;
		idVec3 segment = nextPoint - point;
		float segmentHeight = segment.z;
		segment.z = 0.0f;
		float segmentLength = segment.Length();
		if ( segmentLength == 0.0f ) {
			nextPoint.z = point.z - segmentLength * maxSlope;
			continue;
		}
		float slope = segmentHeight / segmentLength;
		if ( slope < -maxSlope ) {
			nextPoint.z = point.z - segmentLength * maxSlope;
		} else if ( slope > maxSlope ) {
			point.z = nextPoint.z - segmentLength * maxSlope;
			if ( i != startPoint ) {
				LevelPathSegment( maxSlope, i, startPoint, !reverse );
			}
		}
	}
}

ETQW_OBJECT_EVENT( etqwScriptEntity, pathFind ) {
	const char* pathName = EventArgString( args, 0 );
	const idVec3& target = EventArgVector( args, 1 );
	float startTime = EventArgFloat( args, 2 );
	float direction = EventArgFloat( args, 3 );
	float heightOffset = EventArgFloat( args, 6 );
	bool append = EventArgBool( args, 7 );
	const etqwPlayZone_t* zone = GetPlayZone( target, ETQW_PZF_PATH );
	if ( zone == NULL ) {
		gameLocal.Warning( "sdScriptEntity::Event_PathFind No Valid Playzone at Target" );
		return;
	}
	const etqwVehiclePathGrid* grid = NULL;
	for ( int i = 0; i < zone->pathNames.Num(); i++ ) {
		if ( zone->pathNames[ i ].Icmp( pathName ) == 0 ) {
			grid = zone->paths[ i ];
			break;
		}
	}
	if ( grid == NULL ) {
		gameLocal.Warning( "sdScriptEntity::Event_PathFind Invalid Path '%s'", pathName );
		return;
	}
	int oldNum = append ? self->pathPoints.Num() : 0;
	if ( !append ) {
		self->pathPoints.Clear();
	}
	idList< idVec3 > temp;
	grid->SetupPathPoints( target, temp, static_cast< int >( startTime * 1000 ), EventArgFloat( args, 4 ), EventArgFloat( args, 5 ) );
	if ( temp.Num() > ETQW_MAX_PATHPOINTS ) {
		gameLocal.Error( "sdScriptEntity::Event_PathFind() - too many points in path" );
	}
	if ( temp.Num() == 0 ) {
		return;
	}
	self->pathPoints.SetNum( oldNum + temp.Num() );
	int j = oldNum;
	if ( direction < 0.0f ) {
		int i = temp.Num() - 1;
		if ( append && oldNum > 0 ) {
			idVec3 diff = temp[ temp.Num() - 1 ] - self->pathPoints[ oldNum - 1 ].origin;
			diff.z = 0.0f;
			if ( diff.LengthSqr() < idMath::FLT_EPSILON ) {
				i--;
				self->pathPoints.SetNum( self->pathPoints.Num() - 1, false );
			}
		}
		for ( ; i >= 0; i-- ) {
			self->pathPoints[ j ].origin = temp[ i ];
			self->pathPoints[ j ].origin.z += heightOffset * 2.0f;
			self->pathPoints[ j ].axis.Identity();
			j++;
		}
	} else {
		int i = 0;
		if ( append && oldNum > 0 ) {
			idVec3 diff = temp[ 0 ] - self->pathPoints[ oldNum - 1 ].origin;
			diff.z = 0.0f;
			if ( diff.LengthSqr() < idMath::FLT_EPSILON ) {
				i++;
				self->pathPoints.SetNum( self->pathPoints.Num() - 1, false );
			}
		}
		for ( ; i < temp.Num(); i++ ) {
			self->pathPoints[ j ].origin = temp[ i ];
			self->pathPoints[ j ].origin.z += heightOffset;
			self->pathPoints[ j ].axis.Identity();
			j++;
		}
	}
	self->lastPathPosition = 0.0f;
	self->lastPathLength = 0.0f;
	self->lastPathPoint = 0;
}

ETQW_OBJECT_EVENT( etqwScriptEntity, pathLevel ) {
	float maxSlope = idMath::Fabs( idMath::Tan( RAD2DEG( EventArgFloat( args, 0 ) ) ) );
	int startIndex = EventArgInt( args, 1 );
	int endIndex = EventArgInt( args, 2 );
	int num = self->pathPoints.Num();
	if ( num == 0 ) {
		return;
	}
	if ( endIndex < startIndex ) {
		idSwap( startIndex, endIndex );
	}
	if ( endIndex < 0 ) {
		endIndex = num - 1;
	}
	startIndex = idMath::ClampInt( 0, num - 1, startIndex );
	endIndex = idMath::ClampInt( 0, num - 1, endIndex );
	if ( startIndex == endIndex ) {
		return;
	}
	float pathHeight = self->pathPoints[ endIndex ].origin.z - self->pathPoints[ startIndex ].origin.z;
	if ( pathHeight > 2000.0f ) {
		self->LevelPathSegment( maxSlope, endIndex, startIndex, true );
	} else {
		self->LevelPathSegment( maxSlope, startIndex, endIndex, false );
	}
}

ETQW_OBJECT_EVENT( etqwScriptEntity, pathStraighten ) {
	idList< etqwPathPoint_t >& points = self->pathPoints;
	if ( points.Num() <= 3 ) {
		return;
	}
	for ( int j = 0; j < 2; j++ ) {
		idVec3 startDirection = points[ j + 1 ].origin - points[ j ].origin;
		startDirection.Normalize();
		for ( int i = j; i < points.Num() - 3; i += 2 ) {
			const idVec3& startPoint = points[ i ].origin;
			idVec3& midPoint = points[ i + 1 ].origin;
			const idVec3& endPoint = points[ i + 2 ].origin;
			idVec3 endDirection = points[ i + 3 ].origin - endPoint;
			endDirection.Normalize();
			idVec3 x0 = startPoint;
			idVec3 x1 = endPoint;
			float distBetween = ( x0 - x1 ).Length();
			idVec3 dx0 = startDirection * distBetween * 0.25f;
			idVec3 dx1 = endDirection * distBetween * 0.25f;
			idVec3 D = x0;
			idVec3 C = dx0;
			idVec3 B = 3 * x1 - dx1 - 2 * C - 3 * D;
			idVec3 A = x1 - B - C - D;
			float oldZ = midPoint.z;
			midPoint = A * ( 0.5f * 0.5f * 0.5f ) + B * ( 0.5f * 0.5f ) + C * 0.5f + D;
			if ( midPoint.z < oldZ ) {
				midPoint.z = oldZ;
			}
			startDirection = endDirection;
		}
	}
}

ETQW_OBJECT_EVENT( etqwScriptEntity, pathGetNumPoints ) {
	sdProgram::ReturnInteger( self->pathPoints.Num() );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, pathGetPoint ) {
	sdProgram::ReturnVector( self->PathGetPoint( EventArgInt( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, pathGetLength ) {
	sdProgram::ReturnFloat( self->PathGetLength() );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, pathGetPosition ) {
	idVec3 temp;
	self->PathGetPosition( EventArgFloat( args, 0 ), temp );
	sdProgram::ReturnVector( temp );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, pathGetDirection ) {
	idVec3 temp;
	self->PathGetDirection( EventArgFloat( args, 0 ), temp );
	sdProgram::ReturnVector( temp );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, pathGetAngles ) {
	idMat3 temp;
	self->PathGetAxes( EventArgFloat( args, 0 ), temp );
	idAngles angles = temp.ToAngles();
	sdProgram::ReturnVector( idVec3( angles[ 0 ], angles[ 1 ], angles[ 2 ] ) );
}

const float ETQW_HOVER_HEIGHT_MIN = 400.0f;
const float ETQW_HOVER_HEIGHT_RESCUE = 2100.0f;
const float ETQW_HOVER_HEIGHT_AIM = 2300.0f;
const float ETQW_HOVER_DOWNCAST_LENGTH = 2500.0f;

const float ETQW_JOTUN_FLY_HEIGHT = 4096.0f;
const float ETQW_JOTUN_FLY_HEIGHT_MIN = 400.0f;
const float ETQW_JOTUN_FLY_HEIGHT_RESCUE = 2300.0f;

enum {
	ETQW_VMODE_NONE,
	ETQW_VMODE_JOTUN,
	ETQW_VMODE_MAGOG
};

enum {
	ETQW_DMODE_NONE = 0,
	ETQW_DMODE_DELIVER = 1,
	ETQW_DMODE_RETURN = 3
};

CLASS_DECLARATION( etqwScriptEntity, etqwDeliveryVehicle )
END_CLASS

void etqwDeliveryVehicle::Spawn( void ) {
	vehicleMode = ETQW_VMODE_NONE;
	lastRollAccel = 0.0f;
	deliveryMode = ETQW_DMODE_NONE;
	modeStartTime = 0;
	pathLength = 0.0f;
	pathSpeed = 0.0f;
	leadTime = 0.0f;
	itemRotation = 0.0f;
	endPoint.Zero();
	maxZAccel = spawnArgs.GetFloat( "max_thrust" );
	maxZVel = spawnArgs.GetFloat( "max_z_vel" );
	BecomeActive( TH_THINK );
}

void etqwDeliveryVehicle::Think( void ) {
	if ( vehicleMode == ETQW_VMODE_JOTUN ) {
		Jotun_Think();
	} else if ( vehicleMode == ETQW_VMODE_MAGOG ) {
		Magog_Think();
	}
	etqwScriptEntity::Think();
}

void etqwDeliveryVehicle::StartJotun( bool deliver, float startTime, float _pathSpeed, float _leadTime ) {
	vehicleMode = ETQW_VMODE_JOTUN;
	deliveryMode = deliver ? ETQW_DMODE_DELIVER : ETQW_DMODE_RETURN;
	modeStartTime = SEC2MS( startTime );
	pathSpeed = _pathSpeed;
	pathLength = PathGetLength();
	leadTime = _leadTime;
	endPoint = PathGetPoint( pathPoints.Num() - 1 );
	endPoint.z += ETQW_JOTUN_FLY_HEIGHT;
	BecomeActive( TH_THINK | TH_PHYSICS );
}

void etqwDeliveryVehicle::Jotun_Think( void ) {
	if ( deliveryMode == ETQW_DMODE_NONE || pathPoints.Num() < 2 || gameLocal.msec == 0 ) {
		return;
	}
	float time = MS2SEC( gameLocal.time - modeStartTime );
	float aheadPosition = ( time + leadTime ) * pathSpeed;
	idVec3 aheadPoint, aheadPointDir;
	PathGetPosition( aheadPosition, aheadPoint );
	PathGetDirection( aheadPosition, aheadPointDir );
	aheadPoint.z += ETQW_JOTUN_FLY_HEIGHT;
	if ( deliveryMode == ETQW_DMODE_DELIVER ) {
		Jotun_DoMove( aheadPoint, aheadPointDir, endPoint, aheadPosition > pathLength - 10000.0f, false, pathSpeed );
	} else if ( deliveryMode == ETQW_DMODE_RETURN ) {
		Jotun_DoMove( aheadPoint, aheadPointDir, endPoint, false, true, pathSpeed );
	}
}

void etqwDeliveryVehicle::Jotun_DoMove( const idVec3& aheadPointIdeal, const idVec3& aheadPointDirIdeal, const idVec3& endPoint, bool levelOut, bool leaving, float pathSpeed ) {
	float frameTime = MS2SEC( gameLocal.msec );
	idVec3 aheadPoint = aheadPointIdeal;
	idVec3 aheadPointDir = aheadPointDirIdeal;
	const idVec3 origin = GetPhysics()->GetOrigin();
	const idVec3 velocity = GetPhysics()->GetLinearVelocity();
	const idMat3 axis = GetPhysics()->GetAxis();
	const idAngles angles = axis.ToAngles();
	const idVec3 angVel = GetPhysics()->GetAngularVelocity();
	const idVec3& currentFwd = axis[ 0 ];
	const idVec3& currentRight = axis[ 1 ];
	const idVec3& currentUp = axis[ 2 ];
	float rollVel = angVel * currentFwd;
	float pitchVel = angVel * currentRight;
	float yawVel = angVel * currentUp;

	float aheadToEnd = ( aheadPoint - endPoint ).Length();
	if ( aheadToEnd < 4096.0f && !leaving ) {
		aheadPoint.z += 4096.0f;
	}

	float currentHeight = ETQW_JOTUN_FLY_HEIGHT_RESCUE;
	if ( velocity != vec3_origin ) {
		idVec3 futureSpot = velocity;
		futureSpot.z -= 4096.0f;
		futureSpot.Normalize();
		futureSpot *= 3500.0f;
		futureSpot += origin;
		trace_t trace;
		idClipModel box( idTraceModel( GetPhysics()->GetBounds() ) );
		gameLocal.clip.Translation( trace, origin, futureSpot, &box, axis, MASK_SOLID | MASK_OPAQUE, this );
		float futureDist = trace.fraction * 3500.0f;
		if ( futureDist < 3500.0f ) {
			int surfaceFlags = trace.c.material != NULL ? trace.c.material->GetSurfaceFlags() : 0;
			if ( !( surfaceFlags & SURF_NOIMPACT ) ) {
				float moveUp = idMath::Sqrt( ( 3500.0f - futureDist ) / 3500.0f );
				if ( aheadToEnd < 32.0f || leaving ) {
					aheadPoint = origin + currentFwd * 3500.0f;
					aheadPoint.z += moveUp * 4096.0f;
					aheadPointDir.z += moveUp * 10.0f;
				}
				aheadPoint.z += moveUp * 4096.0f;
				aheadPointDir.z += moveUp * 2.0f;
				aheadPointDir.Normalize();
			} else {
				futureDist = 3500.0f;
			}
		}
		currentHeight = futureDist;
	}

	idVec3 point;
	{
		idVec3 x0 = origin;
		idVec3 x1 = aheadPoint;
		idVec3 dx0 = velocity * 3.0f;
		idVec3 dx1 = aheadPointDir * pathSpeed;
		idVec3 D = x0;
		idVec3 C = dx0;
		idVec3 B = 3 * x1 - dx1 - 2 * C - 3 * D;
		idVec3 A = x1 - B - C - D;
		float distanceLeft = ( endPoint - origin ).Length();
		float lookaheadFactor = idMath::ClampFloat( 0.2f, 0.5f, ( distanceLeft / 4096.0f ) * 0.5f );
		point = ( A * lookaheadFactor + B ) * lookaheadFactor * lookaheadFactor + C * lookaheadFactor + D;
	}

	idVec3 delta = point - origin;
	idVec3 endDelta = endPoint - origin;
	endDelta.Normalize();
	endDelta.z = 0.0f;
	idAngles endAngles = endDelta.ToAngles().Normalize180();
	idVec3 localDelta = axis.Transpose() * delta;
	idVec3 newAngVel = angVel;

	float targetRoll = endAngles.roll;
	if ( !levelOut ) {
		targetRoll = idMath::ClampFloat( -30.0f, 30.0f, -( localDelta.y / 1024.0f ) * 45.0f );
	}
	float rollAmount = idMath::AngleNormalize180( targetRoll - angles.roll );
	float targetRollVel = idMath::ClampFloat( -30.0f, 30.0f, ( rollAmount / 15 ) * 30 );
	float maxRollAccel = levelOut ? 35.0f : 15.0f;
	float rollAccel = idMath::ClampFloat( -maxRollAccel, maxRollAccel, idMath::AngleNormalize180( targetRollVel - rollVel ) / frameTime );
	rollAccel = rollAccel * 0.2f + lastRollAccel * 0.8f;
	if ( idMath::Fabs( rollAccel ) < idMath::FLT_EPSILON ) {
		rollAccel = 0.0f;
	}
	newAngVel += rollAccel * frameTime * currentFwd;
	lastRollAccel = rollAccel;

	float targetPitch = idMath::ClampFloat( -25.0f, 15.0f, -( localDelta.z / 256.0f ) * 15.0f );
	if ( leaving && targetPitch > -15.0f ) {
		targetPitch = -15.0f;
	}
	float pitchAmount = idMath::AngleNormalize180( targetPitch - angles.pitch );
	float targetPitchVel = ( pitchAmount / 8 ) * 15;
	if ( !leaving ) {
		targetPitchVel = idMath::ClampFloat( -25.0f, 15.0f, targetPitchVel );
	} else {
		targetPitchVel = idMath::ClampFloat( -35.0f, 15.0f, targetPitchVel );
	}
	float pitchAccel = idMath::AngleNormalize180( targetPitchVel - pitchVel ) / frameTime;
	if ( !leaving ) {
		pitchAccel = idMath::ClampFloat( -12.0f, 12.0f, pitchAccel );
	} else {
		pitchAccel = idMath::ClampFloat( -36.0f, 12.0f, pitchAccel );
	}
	newAngVel += pitchAccel * frameTime * currentRight;

	float targetYaw = angles.yaw;
	if ( levelOut ) {
		targetYaw = endAngles.yaw;
	}
	float yawAmount = idMath::AngleNormalize180( targetYaw - angles.yaw );
	float targetYawVel = idMath::ClampFloat( -15.0f, 15.0f, ( yawAmount / 8 ) * 15 );
	float yawAccel = idMath::ClampFloat( -10.0f, 10.0f, idMath::AngleNormalize180( targetYawVel - yawVel ) / frameTime );
	newAngVel += yawAccel * frameTime * currentUp;

	idVec3 newVelocity = currentFwd * pathSpeed;
	if ( levelOut ) {
		newVelocity = newVelocity * 0.7f + endDelta * pathSpeed * 0.3f;
	}

	if ( currentHeight < ETQW_JOTUN_FLY_HEIGHT_MIN ) {
		idVec3 newOrigin = origin;
		newOrigin.z = newOrigin.z - currentHeight + ETQW_JOTUN_FLY_HEIGHT_MIN;
		GetPhysics()->SetOrigin( newOrigin );
	} else if ( currentHeight < ETQW_JOTUN_FLY_HEIGHT_RESCUE ) {
		float oldNewVelLength = newVelocity.Length();
		float scale = idMath::Sqrt( ( ETQW_JOTUN_FLY_HEIGHT_RESCUE - currentHeight ) / ( ETQW_JOTUN_FLY_HEIGHT_RESCUE - ETQW_JOTUN_FLY_HEIGHT_MIN ) );
		float rescueVelocity = scale * ( ETQW_JOTUN_FLY_HEIGHT_RESCUE - ETQW_JOTUN_FLY_HEIGHT_MIN ) / 0.5f;
		float rescueAcceleration = idMath::ClampFloat( 0.0f, 1800.0f, ( rescueVelocity - velocity.z ) / frameTime );
		rescueVelocity = velocity.z + rescueAcceleration * frameTime;
		if ( rescueVelocity > newVelocity.z ) {
			newVelocity.z = rescueVelocity;
		}
		newVelocity.Normalize();
		newVelocity *= oldNewVelLength;
	}

	GetPhysics()->SetLinearVelocity( newVelocity );
	GetPhysics()->SetAngularVelocity( newAngVel );
}

void etqwDeliveryVehicle::StartMagog( bool deliver, float startTime, float _pathSpeed, float _leadTime, const idVec3& _endPoint, float _itemRotation ) {
	vehicleMode = ETQW_VMODE_MAGOG;
	deliveryMode = deliver ? ETQW_DMODE_DELIVER : ETQW_DMODE_RETURN;
	modeStartTime = SEC2MS( startTime );
	pathSpeed = _pathSpeed;
	pathLength = PathGetLength();
	leadTime = _leadTime;
	endPoint = _endPoint;
	if ( deliver ) {
		itemRotation = _itemRotation;
	}
	BecomeActive( TH_THINK | TH_PHYSICS );
}

void etqwDeliveryVehicle::Magog_Think( void ) {
	if ( pathPoints.Num() < 2 || deliveryMode == ETQW_DMODE_NONE || gameLocal.msec == 0 ) {
		return;
	}
	float time = MS2SEC( gameLocal.time - modeStartTime );
	float position = time * pathSpeed;
	float aheadPosition = position + leadTime * pathSpeed;
	idVec3 aheadPoint, aheadPointDir;
	PathGetPosition( aheadPosition, aheadPoint );
	PathGetDirection( aheadPosition, aheadPointDir );
	bool approachingEnd = false;
	bool clampRoll = true;
	float yawScale = 1.0f;
	bool slowNearEnd = false;
	if ( deliveryMode == ETQW_DMODE_DELIVER ) {
		slowNearEnd = true;
		if ( position > pathLength - 6000.0f ) {
			approachingEnd = true;
			clampRoll = false;
			yawScale = ( pathLength - position ) / 4096.0f;
			yawScale = 5.0f - 5.0f * yawScale * yawScale * yawScale;
			yawScale = idMath::ClampFloat( 0.0f, 5.0f, yawScale );
		}
	} else {
		aheadPoint.z += ETQW_HOVER_HEIGHT_AIM;
		if ( position < 4096.0f ) {
			clampRoll = false;
			yawScale = ( 4096.0f - position ) / 4096.0f;
			yawScale = 5.0f - 5.0f * yawScale * yawScale * yawScale;
			yawScale = idMath::ClampFloat( 0.0f, 5.0f, yawScale );
		}
	}
	Magog_DoMove( aheadPoint, aheadPointDir, yawScale, approachingEnd, clampRoll, slowNearEnd );
}

void etqwDeliveryVehicle::Magog_DoMove( const idVec3& aheadPointIdeal, const idVec3& aheadPointDir, float maxYawScale, bool orientToEnd, bool clampRoll, bool slowNearEnd ) {
	float frameTime = MS2SEC( gameLocal.msec );
	idVec3 aheadPoint = aheadPointIdeal;
	const idVec3 origin = GetPhysics()->GetOrigin();
	const idVec3 velocity = GetPhysics()->GetLinearVelocity();
	const idMat3 axis = GetPhysics()->GetAxis();
	const idAngles angles = axis.ToAngles();
	const idVec3 angVel = GetPhysics()->GetAngularVelocity();
	const idVec3& currentFwd = axis[ 0 ];
	const idVec3& currentRight = axis[ 1 ];
	const idVec3& currentUp = axis[ 2 ];

	idVec3 futureContribution = velocity;
	futureContribution.z = 0.0f;
	float futureContributionLength = futureContribution.Length();
	if ( futureContributionLength > 2000.0f ) {
		futureContribution = futureContribution * ( 2000.0f / futureContributionLength );
	}
	idVec3 futureSpot = origin + futureContribution;
	futureSpot.z -= ETQW_HOVER_DOWNCAST_LENGTH;
	idList< int > savedContents;
	for ( idEntity* ent = GetNextTeamEntity(); ent != NULL; ent = ent->GetNextTeamEntity() ) {
		if ( !ent->IsType( etqwVehicle::Type ) ) {
			continue;
		}
		idPhysics* physics = ent->GetPhysics();
		for ( int i = 0; i < physics->GetNumClipModels(); i++ ) {
			savedContents.Append( physics->GetContents( i ) );
			physics->SetContents( 0, i );
		}
	}
	trace_t trace;
	idClipModel box( idTraceModel( GetPhysics()->GetBounds() ) );
	gameLocal.clip.Translation( trace, origin, futureSpot, &box, axis, MASK_SOLID | MASK_OPAQUE, this );
	int restore = 0;
	for ( idEntity* ent = GetNextTeamEntity(); ent != NULL; ent = ent->GetNextTeamEntity() ) {
		if ( !ent->IsType( etqwVehicle::Type ) ) {
			continue;
		}
		idPhysics* physics = ent->GetPhysics();
		for ( int i = 0; i < physics->GetNumClipModels(); i++ ) {
			physics->SetContents( savedContents[ restore++ ], i );
		}
	}
	futureSpot = trace.endpos;
	float currentHeight = origin.z - futureSpot.z;
	if ( currentHeight < ETQW_HOVER_DOWNCAST_LENGTH ) {
		aheadPoint.z = origin.z - currentHeight + ETQW_HOVER_HEIGHT_AIM;
	} else {
		aheadPoint.z = origin.z - ETQW_HOVER_DOWNCAST_LENGTH + ETQW_HOVER_HEIGHT_AIM;
	}

	idVec3 point;
	float lookaheadFactor;
	{
		idVec3 x0 = origin;
		idVec3 x1 = aheadPoint;
		idVec3 dx0 = velocity * 3.0f;
		idVec3 dx1 = aheadPointDir * pathSpeed;
		idVec3 D = x0;
		idVec3 C = dx0;
		idVec3 B = 3 * x1 - dx1 - 2 * C - 3 * D;
		idVec3 A = x1 - B - C - D;
		float distanceLeft = ( endPoint - origin ).Length();
		lookaheadFactor = ( distanceLeft / 6096.0f ) * 0.5f;
		lookaheadFactor = idMath::ClampFloat( 0.2f, 0.5f, lookaheadFactor );
		if ( !slowNearEnd ) {
			lookaheadFactor = 0.5f;
		}
		point = ( A * lookaheadFactor + B ) * lookaheadFactor * lookaheadFactor + C * lookaheadFactor + D;
	}

	idVec3 delta = point - origin;
	idVec3 aheadDelta = aheadPoint - origin;
	float Zvel = aheadDelta.z / frameTime;
	Zvel = idMath::ClampFloat( -maxZVel, maxZVel, Zvel );
	float ZAccel = ( Zvel - velocity.z ) / frameTime;
	ZAccel = idMath::ClampFloat( -maxZAccel, maxZAccel, ZAccel );
	if ( lookaheadFactor < 0.5f ) {
		ZAccel *= idMath::Sqrt( lookaheadFactor * 2.0f );
	}
	Zvel = velocity.z + ZAccel * frameTime;
	if ( aheadDelta.z > 0.0f && Zvel < 0.0f ) {
		Zvel *= 0.9f;
	}

	delta.z = 0.0f;
	aheadDelta.z = 0.0f;
	idVec3 flatVelocity = velocity;
	flatVelocity.z = 0.0f;
	float distance = delta.Length();
	idVec3 direction = distance > idMath::FLT_EPSILON ? delta / distance : vec3_origin;
	float vel = idMath::ClampFloat( -pathSpeed, pathSpeed, distance / 0.5f );
	idVec3 velDelta = vel * direction - flatVelocity;
	idVec3 velDeltaDir = velDelta;
	float velDeltaLength = velDeltaDir.Normalize();
	float accel = idMath::ClampFloat( -600.0f, 600.0f, velDeltaLength / frameTime );
	idVec3 newVelocity = flatVelocity + accel * frameTime * velDeltaDir;
	newVelocity.z = Zvel;

	idVec3 velDir = velocity;
	float velLength = velDir.Normalize();
	idVec3 velAccel = ( newVelocity - velocity ) / frameTime;
	float speed = velLength * 0.0254f;
	float sideArea = ( 650.0f * 0.0254f ) * ( 650.0f * 0.0254f );
	float dragForceMagnitude = ( 0.5f * 0.6f * sideArea * 1.2f * speed * speed ) / 0.0254f;
	idVec3 dragAccel = ( dragForceMagnitude / 10000.0f ) * velDir;
	idVec3 desiredAccel = ( velAccel + dragAccel ) * 0.4f;
	desiredAccel.z += 9.8f / 0.0254f;

	idVec3 forwards = endPoint - origin;
	forwards.z = 0.0f;
	forwards.Normalize();
	if ( orientToEnd ) {
		idAngles targetAngles = ang_zero;
		targetAngles.yaw = idMath::AngleNormalize180( itemRotation );
		forwards = targetAngles.ToForward();
	}
	idVec3 up = desiredAccel;
	up.Normalize();
	idVec3 right = up.Cross( forwards );
	right.Normalize();
	forwards = right.Cross( up );
	forwards.Normalize();
	idAngles desiredAngles = idMat3( forwards, right, up ).ToAngles();
	if ( clampRoll ) {
		desiredAngles.roll = idMath::ClampFloat( -9.0f, 9.0f, desiredAngles.roll );
	} else {
		desiredAngles.roll = idMath::ClampFloat( -30.0f, 30.0f, desiredAngles.roll );
	}
	desiredAngles.pitch = idMath::ClampFloat( -30.0f, 30.0f, desiredAngles.pitch );

	idAngles diffAngles = ( desiredAngles - angles ).Normalize180();
	diffAngles = diffAngles * 0.1f;
	diffAngles = diffAngles * ( 1.0f / frameTime );
	diffAngles *= 0.1f;
	idAngles oldDiffAngles;
	oldDiffAngles.pitch = angVel * currentRight;
	oldDiffAngles.yaw = angVel * currentUp;
	oldDiffAngles.roll = angVel * currentFwd;
	diffAngles = oldDiffAngles * 0.9f + diffAngles * 0.1f;
	idAngles angleAccel = diffAngles - oldDiffAngles;
	float maxAngleAccel = 45.0f * frameTime;
	float maxYawAccel = maxAngleAccel * maxYawScale;
	angleAccel.pitch = idMath::ClampFloat( -maxAngleAccel, maxAngleAccel, angleAccel.pitch );
	angleAccel.yaw = idMath::ClampFloat( -maxYawAccel, maxYawAccel, angleAccel.yaw );
	angleAccel.roll = idMath::ClampFloat( -maxAngleAccel, maxAngleAccel, angleAccel.roll );
	diffAngles = oldDiffAngles + angleAccel;
	idVec3 newAngVel = diffAngles.pitch * currentRight + diffAngles.yaw * currentUp + diffAngles.roll * currentFwd;

	if ( currentHeight < ETQW_HOVER_HEIGHT_MIN ) {
		idVec3 newOrigin = origin;
		newOrigin.z = origin.z - currentHeight + ETQW_HOVER_HEIGHT_MIN;
		GetPhysics()->SetOrigin( newOrigin );
	} else if ( currentHeight < ETQW_HOVER_HEIGHT_RESCUE ) {
		float oldNewVelLength = newVelocity.Length();
		float scale = idMath::Sqrt( ( ETQW_HOVER_HEIGHT_RESCUE - currentHeight ) / ( ETQW_HOVER_HEIGHT_RESCUE - ETQW_HOVER_HEIGHT_MIN ) );
		float rescueVelocity = scale * ( ETQW_HOVER_HEIGHT_RESCUE - ETQW_HOVER_HEIGHT_MIN ) / 0.5f;
		float rescueAcceleration = idMath::ClampFloat( 0.0f, 1800.0f, ( rescueVelocity - velocity.z ) / frameTime );
		rescueVelocity = velocity.z + rescueAcceleration * frameTime;
		if ( rescueVelocity > newVelocity.z ) {
			newVelocity.z = rescueVelocity;
		}
		newVelocity.Normalize();
		newVelocity *= oldNewVelLength;
	}

	GetPhysics()->SetLinearVelocity( newVelocity );
	GetPhysics()->SetAxis( angles.ToMat3() );
	GetPhysics()->SetAngularVelocity( newAngVel );
}

ETQW_OBJECT_EVENT( etqwDeliveryVehicle, startMagogDelivery ) {
	self->StartMagog( true, EventArgFloat( args, 0 ), EventArgFloat( args, 1 ), EventArgFloat( args, 2 ), EventArgVector( args, 3 ), EventArgFloat( args, 4 ) );
}

ETQW_OBJECT_EVENT( etqwDeliveryVehicle, startJotunDelivery ) {
	self->StartJotun( true, EventArgFloat( args, 0 ), EventArgFloat( args, 1 ), EventArgFloat( args, 2 ) );
}

ETQW_OBJECT_EVENT( etqwDeliveryVehicle, startJotunReturn ) {
	self->StartJotun( false, EventArgFloat( args, 0 ), EventArgFloat( args, 1 ), EventArgFloat( args, 2 ) );
}

ETQW_OBJECT_EVENT( etqwDeliveryVehicle, startMagogReturn ) {
	self->StartMagog( false, EventArgFloat( args, 0 ), EventArgFloat( args, 1 ), EventArgFloat( args, 2 ), EventArgVector( args, 3 ), 0.0f );
}

const int ETQW_PZF_HEIGHTMAP = BIT( 4 );
const int ETQW_PZF_WORLD = BIT( 6 );

int Etqw_WorldPlayZoneIndex( const idVec3& point ) {
	int index = 0;
	int best = -1;
	for ( int i = 0; i < playZones.Num(); i++ ) {
		const etqwPlayZone_t* zone = playZones[ i ];
		if ( ( zone->flags & ETQW_PZF_WORLD ) == 0 ) {
			continue;
		}
		if ( point.x >= zone->bounds[ 0 ].x && point.x <= zone->bounds[ 1 ].x && point.y >= zone->bounds[ 0 ].y && point.y <= zone->bounds[ 1 ].y ) {
			best = index;
		}
		index++;
	}
	return best;
}

ETQW_SYS_EVENT( getWorldPlayZoneIndex ) {
	sdProgram::ReturnInteger( Etqw_WorldPlayZoneIndex( EventArgVector( args, 0 ) ) );
}

static float GroundHeight( const idVec3& point ) {
	const idBounds& world = gameLocal.clip.GetWorldBounds();
	trace_t trace;
	gameLocal.clip.TracePoint( trace, idVec3( point.x, point.y, world[ 1 ].z ), idVec3( point.x, point.y, world[ 0 ].z ), MASK_SOLID, NULL );
	return trace.endpos.z;
}

static float HeightAlong( const idVec3& start, const idVec3& end ) {
	idVec3 delta = end - start;
	delta.z = 0.0f;
	int steps = Max( 1, idMath::FtoiFast( delta.Length() / 128.0f ) );
	float maxHeight = -idMath::INFINITY;
	for ( int i = 0; i <= steps; i++ ) {
		maxHeight = Max( maxHeight, GroundHeight( start + delta * ( i / static_cast< float >( steps ) ) ) );
	}
	return maxHeight;
}

static float HeightTrace( const idVec3& start, const idVec3& end, float heightOffset ) {
	trace_t trace;
	idVec3 offset( 0.0f, 0.0f, heightOffset );
	gameLocal.clip.TracePoint( trace, start - offset, end - offset, MASK_SOLID, NULL );
	return trace.fraction;
}

ETQW_SYS_EVENT( heightMapTrace ) {
	const idVec3& start = EventArgVector( args, 0 );
	if ( GetPlayZone( start, ETQW_PZF_HEIGHTMAP ) == NULL ) {
		sdProgram::ReturnFloat( 1.0f );
		return;
	}
	sdProgram::ReturnFloat( HeightTrace( start, EventArgVector( args, 1 ), 0.0f ) );
}

static const float ETQW_VAMPIRE_RUN_WIDTH = 512.0f;
static const float ETQW_VAMPIRE_RUN_HEIGHT = 512.0f;
static const float ETQW_VAMPIRE_RUN_END_LENGTH = 50000.0f;
static const float ETQW_VAMPIRE_ENTRY_ANGLE_MIN = 10.0f;
static const float ETQW_VAMPIRE_ENTRY_ANGLE_MAX = 88.0f;
static const int ETQW_VAMPIRE_ENTRY_ANGLE_STEPS = 8;
static const int ETQW_VAMPIRE_ENTRY_PATH_POINTS = 8;
static const float ETQW_VAMPIRE_EXIT_ANGLE_MIN = 20.0f;
static const float ETQW_VAMPIRE_EXIT_ANGLE_MAX = 88.0f;
static const int ETQW_VAMPIRE_EXIT_ANGLE_STEPS = 8;

static bool VampireArc( idList< etqwPathPoint_t >& points, const idVec3& runPoint, const idVec3& midRun, const idVec3& runDirection, const idVec3& runWidthOffset, const idVec3& pathOffset, float runLength, bool entry ) {
	float deltaL = ETQW_VAMPIRE_RUN_END_LENGTH;
	float angleMin = entry ? ETQW_VAMPIRE_ENTRY_ANGLE_MIN : ETQW_VAMPIRE_EXIT_ANGLE_MIN;
	float angleMax = entry ? ETQW_VAMPIRE_ENTRY_ANGLE_MAX : ETQW_VAMPIRE_EXIT_ANGLE_MAX;
	int angleSteps = entry ? ETQW_VAMPIRE_ENTRY_ANGLE_STEPS : ETQW_VAMPIRE_EXIT_ANGLE_STEPS;
	float side = entry ? -1.0f : 1.0f;
	float angleStep = DEG2RAD( angleMax - angleMin ) / angleSteps;
	float angle = DEG2RAD( angleMin );
	for ( int i = 0; i < angleSteps; i++, angle += angleStep ) {
		idVec3 endPoint = runPoint + side * deltaL * runDirection + pathOffset;
		endPoint.z += deltaL * idMath::Tan( angle );
		if ( HeightTrace( runPoint + runWidthOffset, endPoint + runWidthOffset, ETQW_VAMPIRE_RUN_HEIGHT ) == 1.0f && HeightTrace( runPoint - runWidthOffset, endPoint - runWidthOffset, ETQW_VAMPIRE_RUN_HEIGHT ) == 1.0f ) {
			break;
		}
	}
	idVec3 endPoint = runPoint + side * deltaL * runDirection + pathOffset;
	endPoint.z += deltaL * idMath::Tan( angle );
	idVec3 Adirection = side * runDirection;
	idVec3 Bdirection = endPoint - runPoint;
	Bdirection.Normalize();
	idVec3 mutualPerp = Bdirection.Cross( Adirection );
	if ( mutualPerp.Normalize() < idMath::FLT_EPSILON ) {
		return false;
	}
	idVec3 Aperp = Adirection.Cross( mutualPerp );
	angle = idMath::ACos( Adirection * Bdirection );
	float chordLength = 0.5f * runLength * idMath::Sin( idMath::PI - angle ) / idMath::Sin( angle / 2.0f );
	float radius = chordLength * idMath::Sin( ( idMath::PI - angle ) * 0.5f ) / idMath::Sin( angle );
	idVec3 center = midRun + Aperp * radius;
	float step = angle / ETQW_VAMPIRE_ENTRY_PATH_POINTS;
	if ( entry ) {
		points.Alloc().origin = endPoint;
	}
	float a = entry ? -angle : step;
	for ( ; entry ? a < step * 0.5f : a <= angle; a += step ) {
		float trueAngle = idMath::PI + idMath::HALF_PI - a;
		float pointL = side * -radius * idMath::Cos( trueAngle );
		float pointZ = radius * ( idMath::Sin( trueAngle ) + 1.0f );
		etqwPathPoint_t& entryPoint = points.Alloc();
		entryPoint.origin = pointL * Adirection + pointZ * Aperp + midRun;
		idMat3 pointAxis;
		pointAxis[ 2 ] = center - entryPoint.origin;
		pointAxis[ 2 ].Normalize();
		pointAxis[ 1 ] = side * mutualPerp;
		pointAxis[ 0 ] = pointAxis[ 1 ].Cross( pointAxis[ 2 ] );
		pointAxis[ 0 ].Normalize();
		entryPoint.axis = pointAxis;
	}
	if ( !entry ) {
		points.Alloc().origin = endPoint;
	}
	return true;
}

ETQW_OBJECT_EVENT( etqwScriptEntity, pathFindVampire ) {
	const idVec3& runStart = EventArgVector( args, 0 );
	const idVec3& runEnd = EventArgVector( args, 1 );
	float runHeightOffset = EventArgFloat( args, 2 );
	idList< etqwPathPoint_t >& points = self->pathPoints;
	points.Clear();
	self->lastPathPoint = 0;
	self->lastPathPosition = 0.0f;
	self->lastPathLength = 0.0f;
	idVec3 runDirection = runEnd - runStart;
	runDirection.z = 0.0f;
	float runLength = runDirection.Normalize();
	float runZ = runStart.z;
	sdProgram::ReturnFloat( runZ );
	bool gotHeightMap = GetPlayZone( runStart, ETQW_PZF_HEIGHTMAP ) != NULL;
	if ( gotHeightMap ) {
		idVec3 runSide = runDirection.Cross( idVec3( 0.0f, 0.0f, 1.0f ) );
		idVec3 runWidthOffset = runSide * ETQW_VAMPIRE_RUN_WIDTH * 0.5f;
		idVec3 midRun = ( runStart + runEnd ) * 0.5f;
		idVec3 trueRunStart = midRun - runLength * 0.5f * runDirection;
		idVec3 trueRunEnd = trueRunStart + runLength * runDirection;
		float heightL = HeightAlong( trueRunStart + runWidthOffset, trueRunEnd + runWidthOffset ) + runHeightOffset;
		float heightR = HeightAlong( trueRunStart - runWidthOffset, trueRunEnd - runWidthOffset ) + runHeightOffset;
		midRun.z = trueRunStart.z = trueRunEnd.z = Max( heightL, heightR );
		runZ = midRun.z;
		idVec3 pathOffset = ETQW_VAMPIRE_RUN_END_LENGTH * 0.1f * runSide;
		if ( !VampireArc( points, trueRunStart, midRun, runDirection, runWidthOffset, pathOffset, runLength, true ) ) {
			return;
		}
		if ( !VampireArc( points, trueRunEnd, midRun, runDirection, runWidthOffset, pathOffset * 5.0f, runLength, false ) ) {
			return;
		}
	} else {
		points.Alloc().origin = runStart - runDirection * 50000.0f;
		points.Alloc().origin = runEnd + runDirection * 50000.0f;
	}
	if ( points.Num() < 2 ) {
		return;
	}
	const idBounds& worldBounds = gameLocal.clip.GetWorldBounds();
	idVec3 startPoint = points[ 0 ].origin;
	idVec3 startDirection = points[ 1 ].origin - startPoint;
	startDirection.Normalize();
	idVec3 endPoint = points[ points.Num() - 1 ].origin;
	idVec3 endDirection = endPoint - points[ points.Num() - 2 ].origin;
	endDirection.Normalize();
	for ( int i = 0; i < 3; i++ ) {
		if ( startPoint[ i ] < worldBounds[ 0 ][ i ] ) {
			startPoint += ( ( worldBounds[ 0 ][ i ] - startPoint[ i ] ) / startDirection[ i ] ) * startDirection;
		}
		if ( startPoint[ i ] > worldBounds[ 1 ][ i ] ) {
			startPoint += ( ( worldBounds[ 1 ][ i ] - startPoint[ i ] ) / startDirection[ i ] ) * startDirection;
		}
		if ( endPoint[ i ] < worldBounds[ 0 ][ i ] ) {
			endPoint += ( ( worldBounds[ 0 ][ i ] - endPoint[ i ] ) / endDirection[ i ] ) * endDirection;
		}
		if ( endPoint[ i ] > worldBounds[ 1 ][ i ] ) {
			endPoint += ( ( worldBounds[ 1 ][ i ] - endPoint[ i ] ) / endDirection[ i ] ) * endDirection;
		}
	}
	points[ 0 ].origin = startPoint;
	points[ points.Num() - 1 ].origin = endPoint;
	points[ 0 ].axis = startDirection.ToMat3();
	points[ points.Num() - 1 ].axis = endDirection.ToMat3();
	sdProgram::ReturnFloat( runZ );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, getVampireBombPosition ) {
	const idVec3& targetPos = EventArgVector( args, 0 );
	float gravity = EventArgFloat( args, 1 );
	float pathSpeed = EventArgFloat( args, 2 );
	float stepDist = EventArgFloat( args, 3 );
	float pathLength = EventArgFloat( args, 4 );
	float bestPosition = -1.0f;
	float bestAcceleration = idMath::INFINITY;
	idVec3 accel( 0.0f, 0.0f, gravity );
	for ( float position = 0.0f; stepDist > 0.0f && position < pathLength; position += stepDist ) {
		idVec3 origin;
		idVec3 velocity;
		self->PathGetPosition( position, origin );
		self->PathGetDirection( position, velocity );
		velocity *= pathSpeed;
		float zRoots[ 2 ];
		int numZRoots = idPolynomial::GetRoots2( accel.z * 0.5f, velocity.z, origin.z - targetPos.z, zRoots );
		for ( int i = 0; i < numZRoots; i++ ) {
			if ( zRoots[ i ] < idMath::FLT_EPSILON ) {
				continue;
			}
			idVec3 accelerationNeeded = 2.0f * ( targetPos - origin - velocity * zRoots[ i ] );
			accelerationNeeded /= Square( zRoots[ i ] );
			float accelLength = accelerationNeeded.LengthSqr();
			if ( accelLength < bestAcceleration ) {
				bestAcceleration = accelLength;
				self->cachedBombAccel = accelerationNeeded;
				self->cachedBombFallTime = zRoots[ i ];
				bestPosition = position;
			}
		}
	}
	sdProgram::ReturnFloat( bestPosition );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, getVampireBombAcceleration ) {
	sdProgram::ReturnVector( self->cachedBombAccel );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, getVampireBombFallTime ) {
	sdProgram::ReturnFloat( self->cachedBombFallTime );
}

ETQW_OBJECT_EVENT( idEntity, getMass ) {
	sdProgram::ReturnFloat( self->GetPhysics()->GetMass() );
}

ETQW_OBJECT_EVENT( idEntity, getCenterOfMass ) {
	sdProgram::ReturnVector( self->GetPhysics()->GetBounds().GetCenter() );
}
