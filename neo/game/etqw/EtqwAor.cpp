#include "sys/platform.h"
#include "framework/CVarSystem.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwAor.h"
#include "etqw/EtqwGenericDecl.h"

idCVar net_useAOR( "net_useAOR", "1", CVAR_GAME | CVAR_BOOL, "Enable/Disable Area of Relevance" );
idCVar net_aorPVSScale( "net_aorPVSScale", "4", CVAR_GAME | CVAR_FLOAT, "AoR scale for outside of PVS" );

typedef struct etqwAorLayout_s {
	int						spawnId;
	float					spreadStart;
	float					spreadDistance;
	float					spreadScale;
	float					userCommandCutoffSqr;
} etqwAorLayout_t;

static etqwAorLayout_t		etqwAorLayouts[ MAX_GENTITIES ];
static int					etqwAorMarker[ MAX_CLIENTS ][ MAX_GENTITIES ];
static int					etqwAorMarkerSpawnId[ MAX_CLIENTS ][ MAX_GENTITIES ];
static int					etqwAorDeferred[ MAX_GENTITIES ];
static int					etqwAorDeferredSpawnId[ MAX_GENTITIES ];
static idVec2				etqwAorViewOrigin;

static const etqwAorLayout_t &Etqw_AorLayout( const idEntity *ent ) {
	etqwAorLayout_t &layout = etqwAorLayouts[ ent->entityNumber ];
	if ( layout.spawnId == gameLocal.spawnIds[ ent->entityNumber ] ) {
		return layout;
	}
	layout.spawnId = gameLocal.spawnIds[ ent->entityNumber ];
	layout.spreadStart = 0.0f;
	layout.spreadDistance = 0.0f;
	layout.spreadScale = 1.0f;
	layout.userCommandCutoffSqr = idMath::INFINITY;
	const idDeclEtqwGeneric *decl = Etqw_FindGenericDecl( "areaOfRelevance", ent->spawnArgs.GetString( "aor_layout", "default" ) );
	if ( decl == NULL ) {
		return layout;
	}
	layout.spreadStart = decl->dict.GetFloat( "spreadStart" );
	layout.spreadDistance = decl->dict.GetFloat( "spreadEnd" ) - layout.spreadStart;
	if ( layout.spreadDistance < idMath::FLT_EPSILON ) {
		layout.spreadDistance = 0.0f;
	}
	layout.spreadScale = decl->dict.GetFloat( "spreadScale", "1" );
	if ( decl->dict.FindKey( "userCommandCutoff" ) != NULL ) {
		layout.userCommandCutoffSqr = Square( decl->dict.GetFloat( "userCommandCutoff" ) );
	}
	return layout;
}

static float Etqw_AorDistanceSqr( const idVec3 &origin, bool inPVS ) {
	float distanceSqr = ( etqwAorViewOrigin - origin.ToVec2() ).LengthSqr();
	if ( !inPVS ) {
		distanceSqr *= Square( net_aorPVSScale.GetFloat() );
	}
	return distanceSqr;
}

static int Etqw_AorSpread( const etqwAorLayout_t &layout, float distanceSqr ) {
	if ( layout.spreadDistance == 0.0f ) {
		return gameLocal.msec;
	}
	const float A = 1.2092303f;
	const float B = -3.2394898f;
	const float C = 3.0424027f;
	const float D = -0.0031071f;
	const float distFraction = ( idMath::Sqrt( distanceSqr ) - layout.spreadStart ) / layout.spreadDistance;
	float spreadValue = ( ( A * distFraction + B ) * distFraction + C ) * distFraction + D;
	spreadValue = idMath::ClampFloat( 0.0f, 0.5f, spreadValue * layout.spreadScale );
	return Max( gameLocal.msec, (int)SEC2MS( spreadValue ) );
}

void Etqw_AorSetClient( const idPlayer *viewer ) {
	etqwAorViewOrigin = viewer->GetPhysics()->GetOrigin().ToVec2();
}

bool Etqw_AorCheckEntity( int clientNum, const idEntity *ent, bool inPVS ) {
	if ( !net_useAOR.GetBool() || ent->entityNumber == clientNum ) {
		return true;
	}
	if ( etqwAorMarkerSpawnId[ clientNum ][ ent->entityNumber ] != gameLocal.spawnIds[ ent->entityNumber ] || etqwAorMarker[ clientNum ][ ent->entityNumber ] > gameLocal.time ) {
		return true;
	}
	const int spread = Etqw_AorSpread( Etqw_AorLayout( ent ), Etqw_AorDistanceSqr( ent->GetPhysics()->GetOrigin(), inPVS ) );
	return gameLocal.time - etqwAorMarker[ clientNum ][ ent->entityNumber ] > spread;
}

bool Etqw_AorRelayUserCmds( const idPlayer *other ) {
	if ( !net_useAOR.GetBool() ) {
		return true;
	}
	const idEntity *proxy = other->GetBindMaster() != NULL ? other->GetBindMaster() : other;
	return Etqw_AorDistanceSqr( proxy->GetPhysics()->GetOrigin(), true ) <= Etqw_AorLayout( proxy ).userCommandCutoffSqr;
}

void Etqw_AorMark( int clientNum, int entityNum, int time ) {
	etqwAorMarker[ clientNum ][ entityNum ] = time;
	etqwAorMarkerSpawnId[ clientNum ][ entityNum ] = gameLocal.spawnIds[ entityNum ];
}

void Etqw_AorClearClient( int clientNum ) {
	memset( etqwAorMarkerSpawnId[ clientNum ], 0, sizeof( etqwAorMarkerSpawnId[ clientNum ] ) );
}

void Etqw_AorSetDeferred( const idEntity *ent, int sequence ) {
	etqwAorDeferred[ ent->entityNumber ] = sequence;
	etqwAorDeferredSpawnId[ ent->entityNumber ] = gameLocal.spawnIds[ ent->entityNumber ];
}

bool Etqw_AorDeferred( const idEntity *ent ) {
	return etqwAorDeferredSpawnId[ ent->entityNumber ] == gameLocal.spawnIds[ ent->entityNumber ] && etqwAorDeferred[ ent->entityNumber ] == ent->snapshotSequence;
}
