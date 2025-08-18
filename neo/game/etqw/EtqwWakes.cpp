#include "sys/platform.h"
#include "idlib/math/Lcp.h"

#include "renderer/ModelManager.h"
#include "renderer/Model.h"
#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwVehicle.h"

static idCVar g_debugWakes( "g_debugWakes", "0", CVAR_GAME | CVAR_BOOL, "Debug the vehicle wakes" );

static const float WAKE_NODE_DELTA = 10.0f;
static const int WAKE_MAX_NODES = 64;
static const int WAKE_MAX_WAKES = 50;
static const int WAKE_LAYER_VERTS = WAKE_MAX_NODES * 2 + 2;

void etqwWakeParms::ParseFromDict( const idDict &args ) {
	noWake = false;
	centerMat = declManager->FindMaterial( args.GetString( "mtr_wake_center", "_default" ) );
	edgeMat = declManager->FindMaterial( args.GetString( "mtr_wake_edge", "_default" ) );
	centerWidths = args.GetVec2( "wake_center_width", "0 0" );
	edgeWidths = args.GetVec2( "wake_edge_width", "0 0" );
	centerScales = args.GetVec2( "wake_center_scale", "0.0001 0.0001" );
	edgeScales = args.GetVec2( "wake_edge_scale", "0.0001 0.0001" );
	centerTexCoord = args.GetVec2( "wake_center_texcoord", "0 1" );
	edgeTexCoord = args.GetVec2( "wake_edge_texcoord", "0 1" );
	maxVisDist = args.GetInt( "maxVisDist", "2048" );

	numPoints = 0;
	idVec3 temp;
	while ( args.GetVector( va( "wake_point_%i", numPoints ), "0 0 0", temp ) ) {
		if ( numPoints >= MAX_POINTS ) {
			gameLocal.Warning( "Too many wake points" );
			break;
		}
		points[ numPoints ] = temp;
		numPoints++;
	}
	idVec3 mid = vec3_origin;
	for ( int i = 0; i < numPoints; i++ ) {
		mid += points[ i ];
	}
	if ( numPoints ) {
		mid /= static_cast< float >( numPoints );
	}
	for ( int i = 0; i < numPoints; i++ ) {
		normals[ i ] = points[ i ] - mid;
		normals[ i ].Normalize();
	}
	if ( centerWidths.x == 0.0f && centerWidths.y == 0.0f && edgeWidths.x == 0.0f && edgeWidths.y == 0.0f ) {
		noWake = true;
	}
}

typedef struct etqwWakeNode_s {
	int						spawnTime;
	bool					breakWake;
	float					alpha;
} etqwWakeNode_t;

class etqwWakeLayer {
public:
							etqwWakeLayer( void );

	void					Init( idDrawVert *verts, int firstVertex );
	void					AddNode( const idVec3 &origin, const idVec3 &emitLeft, float alpha );
	void					Update( idDrawVert *verts, idList<glIndex_t> &indexes, idBounds &bounds );
	int						NumNodes( void ) const { return numNodes; }
	void					SetWidths( float neg, float pos ) { posWidth = pos; negWidth = neg; }
	void					SetTexCoords( float neg, float pos ) { texNeg = neg; texPos = pos; }
	void					SetCurvatureScales( float neg, float pos ) { posCurScale = pos; negCurScale = neg; }

private:
	int						AddToBack( const etqwWakeNode_t &node );
	void					PopFront( void );
	int						RemapIndex( int index ) const { return ( firstNode + index ) % WAKE_MAX_NODES; }

	idDrawVert *			triangleVerts;
	int						firstVert;
	int						numNodes;
	int						firstNode;
	etqwWakeNode_t			nodes[ WAKE_MAX_NODES ];
	float					lifeTime;
	float					posWidth;
	float					negWidth;
	float					posCurScale;
	float					negCurScale;
	float					texNeg;
	float					texPos;
	float					texOfs;
	float					negScale;
	float					posScale;
	idVec3					lastOrigin;
	idVec3					lastDeriv;
};

etqwWakeLayer::etqwWakeLayer( void ) {
	triangleVerts = NULL;
	firstVert = 0;
	numNodes = 0;
	firstNode = 0;
	lifeTime = 3000.0f;
	posWidth = 60.0f;
	negWidth = 0.0f;
	posCurScale = 0.0001f;
	negCurScale = 0.0001f;
	texNeg = 0.0f;
	texPos = 1.0f;
	texOfs = 0.0f;
	negScale = 1.0f;
	posScale = 1.0f;
	lastOrigin = vec3_origin;
	lastDeriv = vec3_origin;
}

void etqwWakeLayer::Init( idDrawVert *verts, int firstVertex ) {
	triangleVerts = verts;
	firstVert = firstVertex;
	numNodes = 0;
	firstNode = 0;
	texOfs = 0.0f;
	negScale = 1.0f;
	posScale = 1.0f;
	lastOrigin = vec3_origin;
	lastDeriv = vec3_origin;
}

int etqwWakeLayer::AddToBack( const etqwWakeNode_t &node ) {
	int index = ( firstNode + numNodes ) % WAKE_MAX_NODES;
	nodes[ index ] = node;
	numNodes++;
	return index;
}

void etqwWakeLayer::PopFront( void ) {
	firstNode = ( firstNode + 1 ) % WAKE_MAX_NODES;
	numNodes--;
}

void etqwWakeLayer::AddNode( const idVec3 &origin, const idVec3 &emitLeft, float alpha ) {
	const idVec3 up( 0.0f, 0.0f, 1.0f );
	if ( !numNodes ) {
		lastOrigin = origin;
	}
	idVec3 dp = origin - lastOrigin;
	if ( !numNodes ) {
		lastDeriv = dp;
	}
	idVec3 ddp = dp - lastDeriv;
	float delta = dp.Length();
	if ( numNodes && delta < WAKE_NODE_DELTA ) {
		return;
	}

	idVec3 leftL;
	leftL.Cross( dp, up );
	leftL.Normalize();

	float curv;
	float temp = dp.x * dp.x + dp.y * dp.y;
	if ( temp != 0.0f ) {
		float dv = idMath::Pow( temp, -1.5f );
		curv = ( dp.x * ddp.y - dp.y * ddp.x ) * dv;
	} else {
		curv = 0.00001f;
	}

	float posNewScale = ( 1.0f / curv ) * posCurScale;
	float negNewScale = ( 1.0f / curv ) * negCurScale;
	if ( posNewScale < 0.0f ) {
		posNewScale = 1.0f;
	}
	if ( negNewScale < 0.0f ) {
		negNewScale = 1.0f;
	}
	posNewScale = static_cast< float >( abs( static_cast< int >( posNewScale ) ) );
	negNewScale = static_cast< float >( abs( static_cast< int >( negNewScale ) ) );
	posNewScale = idMath::ClampFloat( 0.0f, 1.0f, posNewScale );
	negNewScale = idMath::ClampFloat( 0.0f, 1.0f, negNewScale );

	negScale = negScale * 0.95f + 0.05f * negNewScale;
	posScale = posScale * 0.95f + 0.05f * posNewScale;

	if ( numNodes >= WAKE_MAX_NODES ) {
		PopFront();
	}
	texOfs += delta * 0.005f;

	etqwWakeNode_t node;
	node.spawnTime = gameLocal.time;
	node.breakWake = false;
	node.alpha = alpha;
	int index = AddToBack( node ) * 2 + firstVert;

	idDrawVert &v0 = triangleVerts[ index + 0 ];
	idDrawVert &v1 = triangleVerts[ index + 1 ];
	v0.Clear();
	v1.Clear();
	v0.xyz = origin + leftL * negWidth * posScale;
	v1.xyz = origin - leftL * negWidth * negScale;
	v0.st.Set( texOfs, texNeg );
	v1.st.Set( texOfs, texPos );
	v0.color[ 0 ] = v0.color[ 1 ] = v0.color[ 2 ] = v0.color[ 3 ] = 255;
	v1.color[ 0 ] = v1.color[ 1 ] = v1.color[ 2 ] = v1.color[ 3 ] = 255;
	v0.tangents[ 0 ] = leftL;
	v1.tangents[ 0 ] = leftL;
	v0.tangents[ 1 ] = up.Cross( leftL );
	v1.tangents[ 1 ] = up.Cross( leftL );
	v0.normal = up;
	v1.normal = up;

	lastOrigin = origin;
	lastDeriv = dp;
}

void etqwWakeLayer::Update( idDrawVert *verts, idList<glIndex_t> &indexes, idBounds &bounds ) {
	while ( numNodes && ( gameLocal.time - nodes[ RemapIndex( 0 ) ].spawnTime ) > lifeTime ) {
		PopFront();
	}
	for ( int i = 1; i < numNodes; i++ ) {
		int curIndex = RemapIndex( i );
		if ( nodes[ curIndex ].breakWake ) {
			continue;
		}
		int lastIndex = RemapIndex( i - 1 );
		int curVertIndex = curIndex * 2 + firstVert;
		int lastVertIndex = lastIndex * 2 + firstVert;
		if ( nodes[ lastIndex ].breakWake ) {
			verts[ curVertIndex + 0 ].color[ 3 ] = 0;
			verts[ curVertIndex + 1 ].color[ 3 ] = 0;
		} else {
			byte alpha = static_cast< byte >( ( 1.0f - ( ( gameLocal.time - nodes[ curIndex ].spawnTime ) / lifeTime ) ) * 255 * nodes[ curIndex ].alpha );
			verts[ curVertIndex + 0 ].color[ 3 ] = alpha;
			verts[ curVertIndex + 1 ].color[ 3 ] = alpha;
		}
		bounds.AddPoint( verts[ curVertIndex + 0 ].xyz );
		bounds.AddPoint( verts[ curVertIndex + 1 ].xyz );
		indexes.Append( curVertIndex + 0 );
		indexes.Append( curVertIndex + 1 );
		indexes.Append( lastVertIndex + 1 );
		indexes.Append( curVertIndex + 0 );
		indexes.Append( lastVertIndex + 1 );
		indexes.Append( lastVertIndex + 0 );
	}
	if ( numNodes ) {
		verts[ firstVert + RemapIndex( 0 ) * 2 + 0 ].color[ 3 ] = 0;
		verts[ firstVert + RemapIndex( 0 ) * 2 + 1 ].color[ 3 ] = 0;
		verts[ firstVert + RemapIndex( numNodes - 1 ) * 2 + 0 ].color[ 3 ] = 0;
		verts[ firstVert + RemapIndex( numNodes - 1 ) * 2 + 1 ].color[ 3 ] = 0;
	}
}

class etqwWake {
public:
							etqwWake( void );
							~etqwWake( void );

	void					Init( const etqwWakeParms &parms, int ticket );
	void					Update( const idVec3 &forward, const idVec3 &origin, const idMat3 &axis );
	void					Think( void );
	void					FreeRenderEntity( void );
	bool					HasStopped( void ) const { return stopped; }
	int						GetTicket( void ) const { return ticket; }

	static bool				ModelCallback( renderEntity_t *renderEntity, const renderView_t *renderView );

private:
	enum { MAX_POINTS = etqwWakeParms::MAX_POINTS };

	void					BuildModel( idRenderModel *model );

	idVec3					minPoint;
	idVec3					maxPoint;
	idList<idDrawVert>		triangleVerts[ 2 ];
	idList<glIndex_t>		triangleIndexes[ 2 ];
	idBounds				triangleBounds[ 2 ];
	const idMaterial *		materials[ 2 ];
	etqwWakeLayer			layer[ MAX_POINTS ];
	etqwWakeLayer			layer3;
	int						numPoints;
	idVec3					points[ MAX_POINTS ];
	idVec3					normals[ MAX_POINTS ];
	bool					stopped;
	int						ticket;
	bool					geometryDirty;
	renderEntity_t			renderEntity;
	qhandle_t				renderEntityHandle;
	idRenderModel *			renderModel;
};

static etqwWake *			wakes = NULL;
static int					wakeTicket = 1;

etqwWake::etqwWake( void ) {
	minPoint = vec3_origin;
	maxPoint = vec3_origin;
	numPoints = 0;
	stopped = true;
	ticket = -1;
	geometryDirty = false;
	renderEntityHandle = -1;
	renderModel = NULL;
	materials[ 0 ] = NULL;
	materials[ 1 ] = NULL;
	memset( &renderEntity, 0, sizeof( renderEntity ) );
}

etqwWake::~etqwWake( void ) {
	FreeRenderEntity();
}

void etqwWake::FreeRenderEntity( void ) {
	if ( renderEntityHandle != -1 && gameRenderWorld != NULL ) {
		gameRenderWorld->FreeEntityDef( renderEntityHandle );
	}
	renderEntityHandle = -1;
	if ( renderModel != NULL ) {
		renderModelManager->FreeModel( renderModel );
		renderModel = NULL;
	}
}

void etqwWake::Init( const etqwWakeParms &parms, int _ticket ) {
	minPoint = vec3_origin;
	maxPoint = vec3_origin;
	ticket = _ticket;
	if ( renderModel == NULL ) {
		renderModel = renderModelManager->AllocModel();
		renderModel->InitEmpty( "_etqwWake_" );
	}
	memset( &renderEntity, 0, sizeof( renderEntity ) );
	renderEntity.hModel = renderModel;
	renderEntity.callback = ModelCallback;
	renderEntity.axis = mat3_identity;
	renderEntity.noShadow = true;
	renderEntity.noSelfShadow = true;
	renderEntity.noDynamicInteractions = true;
	renderEntity.maxVisDist = parms.maxVisDist;
	for ( int i = 0; i < 4; i++ ) {
		renderEntity.shaderParms[ i ] = 1.0f;
	}
	triangleVerts[ 0 ].SetNum( WAKE_LAYER_VERTS );
	triangleVerts[ 1 ].SetNum( WAKE_LAYER_VERTS * MAX_POINTS );
	materials[ 0 ] = parms.centerMat;
	materials[ 1 ] = parms.edgeMat;
	numPoints = parms.numPoints;
	for ( int i = 0; i < numPoints; i++ ) {
		points[ i ] = parms.points[ i ];
		normals[ i ] = parms.normals[ i ];
	}
	for ( int i = 0; i < MAX_POINTS; i++ ) {
		layer[ i ].Init( triangleVerts[ 1 ].Ptr(), WAKE_MAX_NODES * 2 * i );
		layer[ i ].SetWidths( parms.edgeWidths[ 0 ], parms.edgeWidths[ 1 ] );
		layer[ i ].SetCurvatureScales( parms.edgeScales[ 0 ], parms.edgeScales[ 1 ] );
		layer[ i ].SetTexCoords( parms.edgeTexCoord[ 0 ], parms.edgeTexCoord[ 1 ] );
	}
	layer3.Init( triangleVerts[ 0 ].Ptr(), 0 );
	layer3.SetWidths( parms.centerWidths[ 0 ], parms.centerWidths[ 1 ] );
	layer3.SetCurvatureScales( parms.centerScales[ 0 ], parms.centerScales[ 1 ] );
	layer3.SetTexCoords( parms.centerTexCoord[ 0 ], parms.centerTexCoord[ 1 ] );
	stopped = false;
}

void etqwWake::Update( const idVec3 &forward, const idVec3 &origin, const idMat3 &axis ) {
	const idVec3 up( 0.0f, 0.0f, 1.0f );
	idVec3 flat = forward;
	flat.z = 0.0f;
	flat.Normalize();
	idVec3 left;
	left.Cross( flat, up );
	left.Normalize();

	float min = idMath::INFINITY;
	float max = -idMath::INFINITY;
	idVec3 newMinPoint = vec3_origin;
	idVec3 newMaxPoint = vec3_origin;
	float tpvalue[ MAX_POINTS ];
	for ( int i = 0; i < numPoints; i++ ) {
		float tp = ( points[ i ] * axis ) * left;
		tpvalue[ i ] = tp;
		if ( tp < min ) {
			min = tp;
			newMinPoint = points[ i ];
		}
		if ( tp > max ) {
			max = tp;
			newMaxPoint = points[ i ];
		}
	}
	float avg = ( min + max ) * 0.5f;
	float alpha[ MAX_POINTS ];
	for ( int i = 0; i < numPoints; i++ ) {
		if ( tpvalue[ i ] < avg ) {
			alpha[ i ] = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - ( ( tpvalue[ i ] - min ) / 25.0f ) );
		} else {
			alpha[ i ] = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - ( ( max - tpvalue[ i ] ) / 25.0f ) );
		}
	}

	maxPoint = maxPoint * 0.95f + newMaxPoint * 0.05f;
	minPoint = minPoint * 0.95f + newMinPoint * 0.05f;
	idVec3 worldMinPoint = minPoint * axis + origin;
	idVec3 worldMaxPoint = maxPoint * axis + origin;
	worldMinPoint.z = origin.z;
	worldMaxPoint.z = origin.z;

	if ( g_debugWakes.GetBool() ) {
		gameRenderWorld->DebugSphere( idVec4( 1.0f, 0.0f, 0.0f, 0.0f ), idSphere( worldMinPoint, 10.0f ) );
		gameRenderWorld->DebugSphere( idVec4( 0.0f, 1.0f, 0.0f, 0.0f ), idSphere( worldMaxPoint, 10.0f ) );
	}

	idVec3 mid = ( worldMinPoint + worldMaxPoint ) * 0.5f;
	for ( int i = 0; i < numPoints; i++ ) {
		idVec3 wp = points[ i ] * axis + origin;
		wp.z = origin.z;
		layer[ i ].AddNode( wp, normals[ i ] * axis, alpha[ i ] );
	}
	layer3.AddNode( mid + idVec3( 0.0f, 0.0f, -1.0f ), axis[ 1 ], 1.0f );
}

void etqwWake::Think( void ) {
	for ( int i = 0; i < 2; i++ ) {
		triangleIndexes[ i ].SetNum( 0, false );
		triangleBounds[ i ].Clear();
	}
	for ( int i = 0; i < numPoints; i++ ) {
		layer[ i ].Update( triangleVerts[ 1 ].Ptr(), triangleIndexes[ 1 ], triangleBounds[ 1 ] );
	}
	layer3.Update( triangleVerts[ 0 ].Ptr(), triangleIndexes[ 0 ], triangleBounds[ 0 ] );
	geometryDirty = true;

	idBounds bounds = triangleBounds[ 0 ];
	bounds.AddBounds( triangleBounds[ 1 ] );
	if ( bounds.IsCleared() ) {
		if ( renderEntityHandle != -1 ) {
			gameRenderWorld->FreeEntityDef( renderEntityHandle );
			renderEntityHandle = -1;
		}
	} else {
		renderEntity.bounds = bounds.Expand( 1.0f );
		if ( renderEntityHandle == -1 ) {
			renderEntityHandle = gameRenderWorld->AddEntityDef( &renderEntity );
		} else {
			gameRenderWorld->UpdateEntityDef( renderEntityHandle, &renderEntity );
		}
	}

	bool allStopped = layer3.NumNodes() == 0;
	for ( int i = 0; i < numPoints; i++ ) {
		allStopped &= layer[ i ].NumNodes() == 0;
	}
	if ( allStopped ) {
		if ( g_debugWakes.GetBool() ) {
			gameLocal.Printf( "Wake stopped (%i)\n", gameLocal.time );
		}
		stopped = true;
		ticket = -1;
		if ( renderEntityHandle != -1 ) {
			gameRenderWorld->FreeEntityDef( renderEntityHandle );
			renderEntityHandle = -1;
		}
	}
}

void etqwWake::BuildModel( idRenderModel *model ) {
	model->InitEmpty( "_etqwWake_" );
	for ( int i = 0; i < 2; i++ ) {
		if ( !triangleIndexes[ i ].Num() || materials[ i ] == NULL ) {
			continue;
		}
		srfTriangles_t *tri = model->AllocSurfaceTriangles( triangleVerts[ i ].Num(), triangleIndexes[ i ].Num() );
		memcpy( tri->verts, triangleVerts[ i ].Ptr(), triangleVerts[ i ].Num() * sizeof( idDrawVert ) );
		memcpy( tri->indexes, triangleIndexes[ i ].Ptr(), triangleIndexes[ i ].Num() * sizeof( glIndex_t ) );
		tri->numVerts = triangleVerts[ i ].Num();
		tri->numIndexes = triangleIndexes[ i ].Num();
		tri->tangentsCalculated = true;
		tri->bounds = triangleBounds[ i ];
		modelSurface_t surf;
		memset( &surf, 0, sizeof( surf ) );
		surf.id = i;
		surf.shader = materials[ i ];
		surf.geometry = tri;
		model->AddSurface( surf );
	}
}

bool etqwWake::ModelCallback( renderEntity_t *renderEntity, const renderView_t *renderView ) {
	if ( renderView == NULL || wakes == NULL ) {
		return false;
	}
	for ( int i = 0; i < WAKE_MAX_WAKES; i++ ) {
		etqwWake &wake = wakes[ i ];
		if ( wake.renderModel == renderEntity->hModel ) {
			if ( !wake.geometryDirty ) {
				return false;
			}
			wake.geometryDirty = false;
			wake.BuildModel( renderEntity->hModel );
			return true;
		}
	}
	return false;
}

unsigned int Etqw_AllocateWake( const etqwWakeParms &parms ) {
	if ( parms.noWake ) {
		return 0;
	}
	if ( wakes == NULL ) {
		wakes = new etqwWake[ WAKE_MAX_WAKES ];
		wakeTicket = 1;
	}
	for ( int i = 0; i < WAKE_MAX_WAKES; i++ ) {
		if ( wakes[ i ].HasStopped() ) {
			if ( g_debugWakes.GetBool() ) {
				gameLocal.Printf( "Initializing wake %i-%i (%s) (%i)\n", i, wakeTicket, parms.centerMat != NULL ? parms.centerMat->GetName() : "", gameLocal.time );
			}
			wakes[ i ].Init( parms, wakeTicket );
			wakeTicket++;
			return ( i + 1 ) | ( ( wakeTicket - 1 ) << 16 );
		}
	}
	if ( g_debugWakes.GetBool() ) {
		gameLocal.Printf( "Could not allocate wake, ran out of free wakes\n" );
	}
	return 0;
}

bool Etqw_UpdateWake( unsigned int handle, const idVec3 &forward, const idVec3 &origin, const idMat3 &axis ) {
	if ( handle == 0 || wakes == NULL ) {
		return true;
	}
	int ticket = handle >> 16;
	int index = ( handle & 0xFFFF ) - 1;
	if ( wakes[ index ].GetTicket() != ticket ) {
		return false;
	}
	wakes[ index ].Update( forward, origin, axis );
	return true;
}

void Etqw_WakesThink( void ) {
	if ( wakes == NULL ) {
		return;
	}
	for ( int i = 0; i < WAKE_MAX_WAKES; i++ ) {
		if ( !wakes[ i ].HasStopped() ) {
			wakes[ i ].Think();
		}
	}
}

void Etqw_WakesShutdown( void ) {
	delete[] wakes;
	wakes = NULL;
}
