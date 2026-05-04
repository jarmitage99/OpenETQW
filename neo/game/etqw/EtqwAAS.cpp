#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/CmdSystem.h"
#include "Game_local.h"
#include "Entity.h"

#include "etqw/EtqwAAS.h"
#include "etqw/EtqwPathing.h"

const int ETQW_TFL_INVALID = BIT( 0 );
const int ETQW_TFL_INVALID_GDF = BIT( 1 );
const int ETQW_TFL_INVALID_STROGG = BIT( 2 );
const int ETQW_AAS_AREA_REACHABLE_WALK = BIT( 1 );
const int ETQW_AAS_AREA_CONTENTS_OBSTACLE = BIT( 11 );
const float ETQW_AAS_POINT_SEARCH_HEIGHT = 64.0f;
const float ETQW_AAS_POINT_SEARCH_UP = 32.0f;
const float ETQW_AAS_WALK_TIME_PER_UNIT = 100.0f / 300.0f;
const float ETQW_AAS_BLOCK_RADIUS = 16.0f;
const float ETQW_AAS_BLOCK_HEIGHT = 72.0f;

struct etqwAASReach_t {
	unsigned short			travelFlags;
	unsigned short			travelTime;
	unsigned short			fromAreaNum;
	unsigned short			toAreaNum;
	short					start[ 3 ];
	short					end[ 3 ];
	int						areaTTOfsAndNumber;
	int						next;
	int						revNext;
};

struct etqwAASArea_t {
	unsigned short			travelFlags;
	unsigned short			flags;
	int						numEdges;
	int						firstEdge;
	short					cluster;
	unsigned short			clusterAreaNum;
	int						obstaclePVSOffset;
	int						reach;
	int						revReach;
};

struct etqwAASNode_t {
	unsigned short			planeNum;
	unsigned short			flags;
	int						children[ 2 ];
};

struct etqwAASEdge_t {
	int						verts[ 2 ];
	int						flags;
};

class etqwAASFile {
public:
	bool					Load( const char* fileName );
	void					Clear( void );
	bool					IsLoaded( void ) const { return areas.Num() > 0; }

	int						PointAreaNum( const idVec3& point ) const;
	int						PointReachableAreaNum( const idVec3& point, float searchHeight ) const;
	int						PointFloorAreaNum( const idVec3& point, float searchHeight ) const;
	int						FloorAreaNum( const idVec3& point, float searchHeight ) const;
	int						NearbyFloorAreaNum( const idVec3& point, float searchHeight ) const;
	bool					AreaContainsXY( int areaNum, const idVec3& point ) const;
	bool					FindPath( int startArea, const idVec3& startPoint, int goalArea, int travelFlags, idList< idVec3 >& points, idList< bool >& closed, const idList< bool >* allowed = NULL, const idList< idBounds >* obstacles = NULL, const idList< bool >* blocked = NULL ) const;
	int						ChangeAreaTravelFlags( int nodeNum, const idBounds& bounds, int areaFlags, int travelFlag, bool set );

	idBounds				boundingBox;
	idList< idPlane >		planes;
	idList< idVec3 >		vertices;
	idList< etqwAASEdge_t >	edges;
	idList< int >			edgeIndex;
	idList< etqwAASReach_t >	reach;
	idList< etqwAASArea_t >	areas;
	idList< etqwAASNode_t >	nodes;
	idList< idVec3 >		areaCenters;
	idList< idBounds >		areaBounds;
	idStrList				reachNames;
	idList< int >			reachNameIndex;
	idStr					name;
};

static etqwAASFile aasFiles[ ETQW_AAS_NUM_TYPES ];
static idList< bool >	routeAreas;

struct etqwAASEntityBlock_t {
	int						type;
	int						entityNum;
	int						spawnId;
	idList< int >			areas;
};

static idList< etqwAASEntityBlock_t >	entityBlocks;
static idStr			routeMask;

class etqwAASReader {
public:
							etqwAASReader( const byte* _data, int _length ) : data( _data ), length( _length ), pos( 0 ), error( false ) {}

	int						ReadInt( void ) {
								int value = 0;
								Read( &value, 4 );
								return value;
							}
	void					Read( void* out, int size ) {
								if ( size < 0 || pos + size > length ) {
									error = true;
									memset( out, 0, Max( 0, size ) );
									return;
								}
								memcpy( out, data + pos, size );
								pos += size;
							}
	idStr					ReadString( void ) {
								int len = ReadInt();
								if ( len < 0 || pos + len > length ) {
									error = true;
									return "";
								}
								idStr s;
								s.Fill( ' ', len );
								memcpy( &s[ 0 ], data + pos, len );
								pos += len;
								return s;
							}
	template< class type >
	void					ReadList( idList< type >& list, int elementSize ) {
								int count = ReadInt();
								if ( count < 0 || pos + count * elementSize > length ) {
									error = true;
									return;
								}
								list.SetNum( count );
								for ( int i = 0; i < count; i++ ) {
									Read( &list[ i ], elementSize );
								}
							}
	void					SkipList( int elementSize ) {
								int count = ReadInt();
								if ( count < 0 || pos + count * elementSize > length ) {
									error = true;
									return;
								}
								pos += count * elementSize;
							}
	bool					Error( void ) const { return error; }

private:
	const byte*				data;
	int						length;
	int						pos;
	bool					error;
};

static int ReachIndex( int pointer, unsigned int base, int numReach ) {
	if ( pointer == 0 ) {
		return 0;
	}
	unsigned int offset = static_cast< unsigned int >( pointer ) - base;
	int index = static_cast< int >( offset / 32 ) + 1;
	if ( offset % 32 != 0 || index > numReach ) {
		return 0;
	}
	return index;
}

void etqwAASFile::Clear( void ) {
	planes.Clear();
	vertices.Clear();
	edges.Clear();
	edgeIndex.Clear();
	reach.Clear();
	areas.Clear();
	nodes.Clear();
	boundingBox.Zero();
	areaCenters.Clear();
	areaBounds.Clear();
	reachNames.Clear();
	reachNameIndex.Clear();
	name.Clear();
}

bool etqwAASFile::Load( const char* fileName ) {
	Clear();
	byte* buffer = NULL;
	int length = fileSystem->ReadFile( fileName, reinterpret_cast< void** >( &buffer ) );
	if ( buffer == NULL ) {
		return false;
	}
	etqwAASReader src( buffer, length );
	idStr id = src.ReadString();
	idStr version = src.ReadString();
	if ( id != "ETQWAASB" || version != "2.2" ) {
		gameLocal.Warning( "%s: not an ETQW binary AAS file", fileName );
		fileSystem->FreeFile( buffer );
		return false;
	}
	src.ReadInt();
	src.ReadInt();
	src.ReadString();
	byte settings[ 24 + 16 + 12 + 12 + 12 + 48 + 16 ];
	src.Read( settings, sizeof( settings ) );
	float box[ 6 ];
	memcpy( box, settings, sizeof( box ) );
	boundingBox[ 0 ].Set( box[ 0 ], box[ 1 ], box[ 2 ] );
	boundingBox[ 1 ].Set( box[ 3 ], box[ 4 ], box[ 5 ] );
	src.ReadList( planes, 16 );
	src.ReadList( vertices, 12 );
	src.ReadList( edges, 12 );
	src.ReadList( edgeIndex, 4 );
	src.ReadList( reach, 32 );
	src.ReadList( areas, 28 );
	src.ReadList( nodes, 12 );
	if ( src.Error() ) {
		fileSystem->FreeFile( buffer );
		gameLocal.Warning( "%s: truncated AAS file", fileName );
		Clear();
		return false;
	}
	src.SkipList( 12 );
	src.SkipList( 4 );
	src.SkipList( 16 );
	src.SkipList( 1 );
	int numNames = src.ReadInt();
	for ( int i = 0; i < numNames && !src.Error(); i++ ) {
		char reachName[ 128 ];
		src.Read( reachName, sizeof( reachName ) );
		reachName[ sizeof( reachName ) - 1 ] = '\0';
		int reachIndex = src.ReadInt();
		if ( !src.Error() ) {
			reachNames.Append( reachName );
			reachNameIndex.Append( reachIndex );
		}
	}
	fileSystem->FreeFile( buffer );
	unsigned int base = 0xFFFFFFFF;
	for ( int i = 0; i < areas.Num(); i++ ) {
		if ( areas[ i ].reach != 0 ) {
			base = Min( base, static_cast< unsigned int >( areas[ i ].reach ) );
		}
		if ( areas[ i ].revReach != 0 ) {
			base = Min( base, static_cast< unsigned int >( areas[ i ].revReach ) );
		}
	}
	for ( int i = 0; i < reach.Num(); i++ ) {
		if ( reach[ i ].next != 0 ) {
			base = Min( base, static_cast< unsigned int >( reach[ i ].next ) );
		}
		if ( reach[ i ].revNext != 0 ) {
			base = Min( base, static_cast< unsigned int >( reach[ i ].revNext ) );
		}
	}
	for ( int i = 0; i < areas.Num(); i++ ) {
		areas[ i ].reach = ReachIndex( areas[ i ].reach, base, reach.Num() );
		areas[ i ].revReach = ReachIndex( areas[ i ].revReach, base, reach.Num() );
	}
	for ( int i = 0; i < reach.Num(); i++ ) {
		reach[ i ].next = ReachIndex( reach[ i ].next, base, reach.Num() );
		reach[ i ].revNext = ReachIndex( reach[ i ].revNext, base, reach.Num() );
	}
	name = fileName;
	areaCenters.SetNum( areas.Num() );
	areaBounds.SetNum( areas.Num() );
	for ( int i = 0; i < areas.Num(); i++ ) {
		idVec3 center = vec3_origin;
		int count = 0;
		areaBounds[ i ].Clear();
		for ( int j = 0; j < areas[ i ].numEdges; j++ ) {
			int index = areas[ i ].firstEdge + j;
			if ( index < 0 || index >= edgeIndex.Num() ) {
				break;
			}
			int edgeNum = abs( edgeIndex[ index ] );
			if ( edgeNum >= edges.Num() ) {
				continue;
			}
			int vertex = edges[ edgeNum ].verts[ edgeIndex[ index ] < 0 ? 1 : 0 ];
			if ( vertex >= 0 && vertex < vertices.Num() ) {
				center += vertices[ vertex ];
				areaBounds[ i ].AddPoint( vertices[ vertex ] );
				count++;
			}
		}
		areaCenters[ i ] = count > 0 ? center / static_cast< float >( count ) : vec3_origin;
	}
	return true;
}

int etqwAASFile::ChangeAreaTravelFlags( int nodeNum, const idBounds& bounds, int areaFlags, int travelFlag, bool set ) {
	int changed = 0;
	while ( nodeNum != 0 ) {
		if ( nodeNum < 0 ) {
			int areaNum = -nodeNum;
			if ( areaNum < areas.Num() && ( areas[ areaNum ].flags & areaFlags ) ) {
				if ( set ) {
					areas[ areaNum ].travelFlags |= travelFlag;
				} else {
					areas[ areaNum ].travelFlags &= ~travelFlag;
				}
				changed++;
			}
			break;
		}
		if ( nodeNum >= nodes.Num() || nodes[ nodeNum ].planeNum >= planes.Num() ) {
			break;
		}
		const etqwAASNode_t& node = nodes[ nodeNum ];
		int side = bounds.PlaneSide( planes[ node.planeNum ] );
		if ( side == PLANESIDE_BACK ) {
			nodeNum = node.children[ 1 ];
		} else if ( side == PLANESIDE_FRONT ) {
			nodeNum = node.children[ 0 ];
		} else {
			changed += ChangeAreaTravelFlags( node.children[ 1 ], bounds, areaFlags, travelFlag, set );
			nodeNum = node.children[ 0 ];
		}
	}
	return changed;
}

int etqwAASFile::PointAreaNum( const idVec3& point ) const {
	if ( nodes.Num() < 2 ) {
		return 0;
	}
	int nodeNum = 1;
	int depth = 0;
	while ( nodeNum > 0 && depth++ < 256 ) {
		if ( nodeNum >= nodes.Num() ) {
			return 0;
		}
		const etqwAASNode_t& node = nodes[ nodeNum ];
		if ( node.planeNum >= planes.Num() ) {
			return 0;
		}
		nodeNum = planes[ node.planeNum ].Distance( point ) > 0.0f ? node.children[ 0 ] : node.children[ 1 ];
	}
	return nodeNum < 0 ? -nodeNum : 0;
}

int etqwAASFile::PointReachableAreaNum( const idVec3& point, float searchHeight ) const {
	for ( float dz = 0.0f; dz <= searchHeight; dz += 16.0f ) {
		int areaNum = PointAreaNum( point - idVec3( 0.0f, 0.0f, dz ) );
		if ( areaNum > 0 && areaNum < areas.Num() && ( areas[ areaNum ].flags & ETQW_AAS_AREA_REACHABLE_WALK ) ) {
			return areaNum;
		}
		if ( dz > ETQW_AAS_POINT_SEARCH_UP ) {
			continue;
		}
		areaNum = PointAreaNum( point + idVec3( 0.0f, 0.0f, dz ) );
		if ( areaNum > 0 && areaNum < areas.Num() && ( areas[ areaNum ].flags & ETQW_AAS_AREA_REACHABLE_WALK ) ) {
			return areaNum;
		}
	}
	return 0;
}

bool etqwAASFile::AreaContainsXY( int areaNum, const idVec3& point ) const {
	const etqwAASArea_t& area = areas[ areaNum ];
	bool inside = false;
	for ( int j = 0; j < area.numEdges; j++ ) {
		int index = area.firstEdge + j;
		if ( index < 0 || index >= edgeIndex.Num() ) {
			return false;
		}
		int edgeNum = abs( edgeIndex[ index ] );
		if ( edgeNum >= edges.Num() ) {
			return false;
		}
		const idVec3& a = vertices[ edges[ edgeNum ].verts[ 0 ] ];
		const idVec3& b = vertices[ edges[ edgeNum ].verts[ 1 ] ];
		if ( ( a.y > point.y ) != ( b.y > point.y ) ) {
			float x = a.x + ( point.y - a.y ) * ( b.x - a.x ) / ( b.y - a.y );
			if ( point.x < x ) {
				inside = !inside;
			}
		}
	}
	return inside;
}

int etqwAASFile::PointFloorAreaNum( const idVec3& point, float searchHeight ) const {
	int best = FloorAreaNum( point, searchHeight );
	return best != 0 ? best : PointReachableAreaNum( point, searchHeight );
}

int etqwAASFile::NearbyFloorAreaNum( const idVec3& point, float searchHeight ) const {
	int pointArea = PointReachableAreaNum( point, ETQW_AAS_POINT_SEARCH_HEIGHT );
	if ( pointArea != 0 ) {
		return pointArea;
	}
	for ( int ring = 0; ring < 5; ring++ ) {
		int count = ring == 0 ? 1 : 8;
		for ( int i = 0; i < count; i++ ) {
			float angle = idMath::TWO_PI * i / count;
			idVec3 candidate = point + idVec3( idMath::Cos( angle ), idMath::Sin( angle ), 0.0f ) * ( 48.0f * ring );
			int areaNum = FloorAreaNum( candidate, searchHeight );
			if ( areaNum == 0 ) {
				areaNum = PointReachableAreaNum( candidate, ETQW_AAS_POINT_SEARCH_HEIGHT );
			}
			if ( areaNum != 0 ) {
				return areaNum;
			}
		}
	}
	return PointReachableAreaNum( point, searchHeight );
}

int etqwAASFile::FloorAreaNum( const idVec3& point, float searchHeight ) const {
	int best = 0;
	float bestZ = -idMath::INFINITY;
	for ( int i = 1; i < areas.Num(); i++ ) {
		if ( !( areas[ i ].flags & ETQW_AAS_AREA_REACHABLE_WALK ) ) {
			continue;
		}
		const idBounds& bounds = areaBounds[ i ];
		if ( point.x < bounds[ 0 ].x || point.x > bounds[ 1 ].x || point.y < bounds[ 0 ].y || point.y > bounds[ 1 ].y ) {
			continue;
		}
		float floorZ = bounds[ 0 ].z;
		if ( floorZ > point.z + ETQW_AAS_POINT_SEARCH_UP || floorZ < point.z - searchHeight || floorZ <= bestZ ) {
			continue;
		}
		if ( !AreaContainsXY( i, point ) ) {
			continue;
		}
		best = i;
		bestZ = floorZ;
	}
	return best;
}

struct etqwOpenEntry_t {
	int						area;
	float					score;
};

static void HeapPush( idList< etqwOpenEntry_t >& heap, const etqwOpenEntry_t& entry ) {
	int i = heap.Append( entry );
	while ( i > 0 ) {
		int parent = ( i - 1 ) / 2;
		if ( heap[ parent ].score <= heap[ i ].score ) {
			break;
		}
		idSwap( heap[ parent ], heap[ i ] );
		i = parent;
	}
}

static etqwOpenEntry_t HeapPop( idList< etqwOpenEntry_t >& heap ) {
	etqwOpenEntry_t top = heap[ 0 ];
	heap[ 0 ] = heap[ heap.Num() - 1 ];
	heap.SetNum( heap.Num() - 1, false );
	int i = 0;
	while ( true ) {
		int left = i * 2 + 1;
		int right = left + 1;
		int smallest = i;
		if ( left < heap.Num() && heap[ left ].score < heap[ smallest ].score ) {
			smallest = left;
		}
		if ( right < heap.Num() && heap[ right ].score < heap[ smallest ].score ) {
			smallest = right;
		}
		if ( smallest == i ) {
			break;
		}
		idSwap( heap[ smallest ], heap[ i ] );
		i = smallest;
	}
	return top;
}

static bool AreaBlocked( const idBounds& bounds, const idList< idBounds >& obstacles ) {
	for ( int i = 0; i < obstacles.Num(); i++ ) {
		if ( bounds.IntersectsBounds( obstacles[ i ] ) ) {
			return true;
		}
	}
	return false;
}

bool etqwAASFile::FindPath( int startArea, const idVec3& startPoint, int goalArea, int travelFlags, idList< idVec3 >& points, idList< bool >& closed, const idList< bool >* allowed, const idList< idBounds >* obstacles, const idList< bool >* blocked ) const {
	points.Clear();
	if ( startArea <= 0 || goalArea <= 0 || startArea >= areas.Num() || goalArea >= areas.Num() ) {
		return false;
	}
	if ( startArea == goalArea ) {
		return true;
	}
	int numAreas = areas.Num();
	idList< int > cost;
	idList< int > cameFrom;
	cost.SetNum( numAreas );
	cameFrom.SetNum( numAreas );
	closed.SetNum( numAreas );
	for ( int i = 0; i < numAreas; i++ ) {
		cost[ i ] = INT_MAX;
		cameFrom[ i ] = 0;
		closed[ i ] = false;
	}
	idList< etqwOpenEntry_t > open;
	cost[ startArea ] = 0;
	const idVec3& goalCenter = areaCenters[ goalArea ];
	etqwOpenEntry_t first;
	first.area = startArea;
	first.score = ( areaCenters[ startArea ] - goalCenter ).Length() * 0.3f;
	HeapPush( open, first );
	int visited = 0;
	while ( open.Num() > 0 && visited < 100000 ) {
		int current = HeapPop( open ).area;
		if ( closed[ current ] ) {
			continue;
		}
		closed[ current ] = true;
		visited++;
		if ( current == goalArea ) {
			break;
		}
		idVec3 entry = startPoint;
		if ( current != startArea ) {
			const etqwAASReach_t& in = reach[ cameFrom[ current ] - 1 ];
			entry.Set( in.end[ 0 ], in.end[ 1 ], in.end[ 2 ] );
		}
		for ( int r = areas[ current ].reach; r > 0 && r <= reach.Num(); r = reach[ r - 1 ].next ) {
			const etqwAASReach_t& link = reach[ r - 1 ];
			if ( link.travelFlags & ~travelFlags ) {
				continue;
			}
			int next = link.toAreaNum;
			if ( next <= 0 || next >= numAreas || closed[ next ] ) {
				continue;
			}
			if ( areas[ next ].travelFlags & ~travelFlags ) {
				continue;
			}
			if ( obstacles != NULL && next != goalArea && AreaBlocked( areaBounds[ next ], *obstacles ) ) {
				continue;
			}
			if ( blocked != NULL && next != goalArea && ( *blocked )[ next ] ) {
				continue;
			}

			idVec3 linkStart( link.start[ 0 ], link.start[ 1 ], link.start[ 2 ] );
			int travel = Max( 1, static_cast< int >( link.travelTime ) ) + static_cast< int >( ( linkStart - entry ).Length() * ETQW_AAS_WALK_TIME_PER_UNIT );
			if ( allowed != NULL && next < allowed->Num() && !( *allowed )[ next ] ) {
				travel *= 20;
			}
			int newCost = cost[ current ] + travel;
			if ( newCost < cost[ next ] ) {
				cost[ next ] = newCost;
				cameFrom[ next ] = r;
				etqwOpenEntry_t entry;
				entry.area = next;
				entry.score = newCost + ( areaCenters[ next ] - goalCenter ).Length() * 0.3f;
				HeapPush( open, entry );
			}
		}
	}
	if ( !closed[ goalArea ] ) {
		return false;
	}
	idList< int > chain;
	for ( int area = goalArea; area != startArea; ) {
		int r = cameFrom[ area ];
		if ( r <= 0 ) {
			return false;
		}
		chain.Append( r );
		area = reach[ r - 1 ].fromAreaNum;
		if ( chain.Num() > numAreas ) {
			return false;
		}
	}
	for ( int i = chain.Num() - 1; i >= 0; i-- ) {
		const etqwAASReach_t& link = reach[ chain[ i ] - 1 ];
		points.Append( idVec3( link.start[ 0 ], link.start[ 1 ], link.start[ 2 ] ) );
		points.Append( idVec3( link.end[ 0 ], link.end[ 1 ], link.end[ 2 ] ) );
	}
	return true;
}

void Etqw_AASLoad( const char* mapName ) {
	idStr base = mapName;
	base.StripFileExtension();
	static const char* extensions[ ETQW_AAS_NUM_TYPES ] = { "aas_playerb", "aas_vehicleb" };
	for ( int i = 0; i < ETQW_AAS_NUM_TYPES; i++ ) {
		idStr fileName = va( "%s.%s", base.c_str(), extensions[ i ] );
		if ( aasFiles[ i ].Load( fileName ) ) {
			gameLocal.Printf( "%s: %d areas, %d reachabilities\n", fileName.c_str(), aasFiles[ i ].areas.Num(), aasFiles[ i ].reach.Num() );
		}
	}
}

static idList< idBounds > avoidBounds;
static idList< int > avoidExpire;

void Etqw_AASClear( void ) {
	avoidBounds.Clear();
	avoidExpire.Clear();
	routeAreas.Clear();
	routeMask.Clear();
	entityBlocks.Clear();
	for ( int i = 0; i < ETQW_AAS_NUM_TYPES; i++ ) {
		aasFiles[ i ].Clear();
	}
}

int Etqw_AASTravelFlags( const char* team ) {
	int invalid = ETQW_TFL_INVALID | ( idStr::Icmp( team, "strogg" ) == 0 ? ETQW_TFL_INVALID_STROGG : ETQW_TFL_INVALID_GDF );
	return 0xFFFF & ~invalid;
}

static const idList< bool >* RouteAreas( int type, const char* maskName ) {
	if ( maskName == NULL || maskName[ 0 ] == '\0' || type != ETQW_AAS_VEHICLE ) {
		return NULL;
	}
	const etqwAASFile& file = aasFiles[ type ];
	if ( routeMask.Icmp( maskName ) == 0 && routeAreas.Num() == file.areas.Num() ) {
		return &routeAreas;
	}
	routeMask = maskName;
	routeAreas.SetNum( file.areas.Num() );
	int handle = Etqw_GetDeploymentMaskHandle( maskName );
	int numAllowed = 0;
	for ( int i = 0; i < file.areas.Num(); i++ ) {
		const idVec3& center = file.areaCenters[ i ];
		routeAreas[ i ] = Etqw_CheckDeployMask( idBounds( center ).Expand( 32.0f ), handle );
		if ( routeAreas[ i ] ) {
			numAllowed++;
		}
	}
	if ( numAllowed == 0 ) {
		routeAreas.Clear();
		return NULL;
	}
	return &routeAreas;
}

void Etqw_AASAddAvoid( const idVec3& point ) {
	avoidBounds.Append( idBounds( point ).Expand( 64.0f ) );
	avoidExpire.Append( gameLocal.time + 60000 );
}

static void CollectObstacles( int type, idList< idBounds >& obstacles ) {
	obstacles.Clear();
	for ( int i = avoidBounds.Num() - 1; i >= 0; i-- ) {
		if ( gameLocal.time > avoidExpire[ i ] ) {
			avoidBounds.RemoveIndex( i );
			avoidExpire.RemoveIndex( i );
		}
	}
	if ( type == ETQW_AAS_PLAYER ) {
		obstacles.Append( avoidBounds );
	}
}

static const idList< int >& EntityBlockedAreas( int type, idEntity* ent ) {
	for ( int i = 0; i < entityBlocks.Num(); i++ ) {
		const etqwAASEntityBlock_t& block = entityBlocks[ i ];
		if ( block.type == type && block.entityNum == ent->entityNumber && block.spawnId == gameLocal.spawnIds[ ent->entityNumber ] ) {
			return block.areas;
		}
	}
	etqwAASEntityBlock_t& block = entityBlocks.Alloc();
	block.type = type;
	block.entityNum = ent->entityNumber;
	block.spawnId = gameLocal.spawnIds[ ent->entityNumber ];
	const etqwAASFile& file = aasFiles[ type ];
	idClipModel* clip = ent->GetPhysics()->GetClipModel();
	if ( clip == NULL ) {
		return block.areas;
	}
	const idBounds entityBounds = ent->GetPhysics()->GetAbsBounds().Expand( ETQW_AAS_BLOCK_RADIUS );
	for ( int i = 1; i < file.areas.Num(); i++ ) {
		const idBounds& areaBounds = file.areaBounds[ i ];
		if ( !areaBounds.IntersectsBounds( entityBounds ) ) {
			continue;
		}
		idBounds box( areaBounds[ 0 ] - idVec3( ETQW_AAS_BLOCK_RADIUS, ETQW_AAS_BLOCK_RADIUS, 0.0f ), areaBounds[ 1 ] + idVec3( ETQW_AAS_BLOCK_RADIUS, ETQW_AAS_BLOCK_RADIUS, ETQW_AAS_BLOCK_HEIGHT ) );
		idVec3 center = box.GetCenter();
		idClipModel boxModel( idTraceModel( box.Translate( -center ) ) );
		if ( gameLocal.clip.ContentsModel( center, &boxModel, mat3_identity, -1, clip->Handle(), clip->GetOrigin(), clip->GetAxis() ) != 0 ) {
			block.areas.Append( i );
		}
	}
	gameLocal.Printf( "aas %s: %s blocks %d areas\n", file.name.c_str(), ent->name.c_str(), block.areas.Num() );
	return block.areas;
}

static void CollectBlockedAreas( int type, idList< bool >& blocked ) {
	blocked.Clear();
	for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent->IsHidden() || idStr::Icmp( ent->spawnArgs.GetString( "scriptobject" ), "destructible_objective" ) != 0 ) {
			continue;
		}
		if ( idStr::FindText( ent->spawnArgs.GetString( "classname" ), "secondary", false ) < 0 ) {
			continue;
		}
		if ( !( ent->GetPhysics()->GetContents() & ( CONTENTS_SOLID | CONTENTS_PLAYERCLIP ) ) ) {
			continue;
		}
		const idList< int >& areas = EntityBlockedAreas( type, ent );
		if ( areas.Num() > 0 && blocked.Num() == 0 ) {
			blocked.AssureSize( aasFiles[ type ].areas.Num(), false );
		}
		for ( int i = 0; i < areas.Num(); i++ ) {
			blocked[ areas[ i ] ] = true;
		}
	}
}

bool Etqw_AASFindPath( int type, const idVec3& start, const idVec3& goal, int travelFlags, idList< idVec3 >& points, const char* routeMaskName, const idList< idBounds >* dangers ) {
	const etqwAASFile& file = aasFiles[ type ];
	idList< idBounds > obstacles;
	CollectObstacles( type, obstacles );
	if ( dangers != NULL ) {
		obstacles.Append( *dangers );
	}
	idList< bool > blocked;
	CollectBlockedAreas( type, blocked );
	const idList< bool >* allowed = RouteAreas( type, routeMaskName );
	if ( !file.IsLoaded() ) {
		return false;
	}
	idList< int > failed;
	idList< bool > closed;
	int startArea = file.NearbyFloorAreaNum( start + idVec3( 0.0f, 0.0f, 16.0f ), 256.0f );
	if ( startArea == 0 ) {
		return false;
	}
	for ( int ring = 0; ring < 3; ring++ ) {
		int count = ring == 0 ? 1 : 8;
		for ( int i = 0; i < count; i++ ) {
			float angle = idMath::TWO_PI * i / count;
			idVec3 candidate = goal + idVec3( idMath::Cos( angle ), idMath::Sin( angle ), 0.0f ) * ( 96.0f * ring );
			int goalArea = file.PointFloorAreaNum( candidate, 512.0f );
			if ( goalArea == 0 || failed.FindIndex( goalArea ) >= 0 ) {
				continue;
			}
			bool obstructed = AreaBlocked( file.areaBounds[ goalArea ], obstacles ) || ( blocked.Num() > 0 && blocked[ goalArea ] );
			if ( closed.Num() > 0 && !closed[ goalArea ] && !obstructed ) {
				continue;
			}
			if ( file.FindPath( startArea, start, goalArea, travelFlags, points, closed, allowed, &obstacles, blocked.Num() > 0 ? &blocked : NULL ) ) {
				points.Append( goal );
				return true;
			}
			failed.Append( goalArea );
		}
	}
	return false;
}

void Etqw_AASEnableReachability( const char* name, int team, bool enable ) {
	int travelFlag = team == 0 ? ETQW_TFL_INVALID_GDF : ( team == 1 ? ETQW_TFL_INVALID_STROGG : ETQW_TFL_INVALID );
	for ( int i = 0; i < ETQW_AAS_NUM_TYPES; i++ ) {
		etqwAASFile& file = aasFiles[ i ];
		int index = file.reachNames.FindIndex( name );
		if ( index < 0 || file.reachNameIndex[ index ] < 0 || file.reachNameIndex[ index ] >= file.reach.Num() ) {
			continue;
		}
		etqwAASReach_t& link = file.reach[ file.reachNameIndex[ index ] ];
		if ( enable ) {
			link.travelFlags &= ~travelFlag;
		} else {
			link.travelFlags |= travelFlag;
		}
	}
}

void Etqw_AASEnableArea( const char* name, const idBounds& bounds, int team, bool enable ) {
	int travelFlag = team == 0 ? ETQW_TFL_INVALID_GDF : ( team == 1 ? ETQW_TFL_INVALID_STROGG : ETQW_TFL_INVALID );
	for ( int i = 0; i < ETQW_AAS_NUM_TYPES; i++ ) {
		etqwAASFile& file = aasFiles[ i ];
		if ( !file.IsLoaded() ) {
			continue;
		}
		idBounds expanded( bounds[ 0 ] - file.boundingBox[ 1 ], bounds[ 1 ] - file.boundingBox[ 0 ] );
		int changed = file.ChangeAreaTravelFlags( 1, expanded, ETQW_AAS_AREA_CONTENTS_OBSTACLE, travelFlag, !enable );
		gameLocal.Printf( "aas %s: obstacle %s team %d %s %d areas\n", file.name.c_str(), name, team, enable ? "enables" : "disables", changed );
	}
}

void Etqw_AASDisableAreaInLocation( int type, const idVec3& location ) {
	if ( type < ETQW_AAS_PLAYER || type > ETQW_AAS_VEHICLE ) {
		gameLocal.DWarning( "Invalid AAS type passed to \"disableAASAreaInLocation\"\nValid values are 0 = player aas, 1 = vehicle aas" );
		return;
	}
	etqwAASFile& file = aasFiles[ type ];
	if ( !file.IsLoaded() ) {
		gameLocal.DWarning( "AAS type %i can't be found in call to \"disableAASAreaInLocation\"", type );
		return;
	}
	int areaNum = file.PointReachableAreaNum( location, 64.0f );
	if ( areaNum <= 0 || areaNum >= file.areas.Num() ) {
		gameLocal.DWarning( "No aas area found at location X: %.0f Y: %.0f Z: %.0f in call to \"disableAASAreaInLocation\"", location.x, location.y, location.z );
		return;
	}
	file.areas[ areaNum ].travelFlags |= ETQW_TFL_INVALID;
	gameLocal.DPrintf( "Disabled areaNum %i at location X: %.0f Y: %.0f Z: %.0f\n", areaNum, location.x, location.y, location.z );
}
