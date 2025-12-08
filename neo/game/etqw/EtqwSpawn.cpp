#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "framework/async/NetworkSystem.h"
#include "Game_local.h"
#include "Entity.h"
#include "Misc.h"
#include "Player.h"
#include "gamesys/SysCvar.h"
#include "physics/Physics_Player.h"

#include "etqw/EtqwSpawn.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/EtqwBots.h"
#include "etqw/script/Script_Interface.h"

struct etqwSpawnSpot_t {
	idEntityPtr< idEntity >	owner;
	idVec3					offset;
	idAngles				angles;
	bool					relative;
	bool					parachute;
	int						lastUsedTime;
};

static idList< etqwSpawnSpot_t >	spawnSpots;
static idEntityPtr< idEntity >		selectedSpawnPoints[ MAX_CLIENTS ];
static bool							pendingSpawns[ MAX_CLIENTS ];
static int							playerSpawnTime = 0;

struct etqwParachute_t {
	bool		active;
	int			deployStartTime;
	int			deployTime;
	float		maxSpeed;
	float		radius;
	float		height;
	float		dragUp;
	float		dragSide;
	float		airDensity;
	float		maxSideDrag;
};

static etqwParachute_t				parachutes[ MAX_CLIENTS ];

static const float ETQW_METRES_PER_INCH = 0.0254f;
static const int ETQW_RESPAWN_CHUTE_DELAY = 800;

static int SortSpawnsByAge( const void* a, const void* b ) {
	const etqwSpawnSpot_t* spotA = *( const etqwSpawnSpot_t** )( a );
	const etqwSpawnSpot_t* spotB = *( const etqwSpawnSpot_t** )( b );
	if ( spotA->lastUsedTime > spotB->lastUsedTime ) {
		return 1;
	}
	if ( spotB->lastUsedTime > spotA->lastUsedTime ) {
		return -1;
	}
	return 0;
}

static idVec3 SpotOrigin( const etqwSpawnSpot_t& spot ) {
	idEntity* owner = spot.owner.GetEntity();
	if ( owner != NULL && spot.relative ) {
		return owner->GetPhysics()->GetOrigin() + owner->GetPhysics()->GetAxis() * spot.offset;
	}
	return spot.offset;
}

static bool SpotBlocked( const idVec3& origin ) {
	float width = pm_bboxwidth.GetFloat() * 0.5f;
	idBounds playerBounds( idVec3( -width, -width, 0.0f ), idVec3( width, width, pm_normalheight.GetFloat() ) );
	idBox spawnBox( playerBounds, origin, mat3_identity );
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idBox playerBox( ent->GetPhysics()->GetBounds(), ent->GetPhysics()->GetOrigin(), mat3_identity );
		if ( playerBox.IntersectsBox( spawnBox ) ) {
			return true;
		}
	}
	for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( etqwVehicle::Type ) ) {
			continue;
		}
		idBox vehicleBox( ent->GetPhysics()->GetBounds(), ent->GetPhysics()->GetOrigin(), ent->GetPhysics()->GetAxis() );
		if ( vehicleBox.IntersectsBox( spawnBox ) ) {
			return true;
		}
	}
	return false;
}

static void StartParachute( idPlayer* player, int deployStartTime ) {
	const idDict* def = gameLocal.FindEntityDefDict( player->etqwGameTeam->GetDict().GetString( "def_parachute" ), false );
	if ( def == NULL ) {
		return;
	}
	etqwParachute_t& chute = parachutes[ player->entityNumber ];
	chute.active = true;
	chute.deployStartTime = deployStartTime;
	chute.deployTime = SEC2MS( def->GetFloat( "deploy_time", "1" ) );
	chute.maxSpeed = def->GetFloat( "min_speed" );
	chute.radius = def->GetFloat( "chute_diameter" ) * 0.5f * ETQW_METRES_PER_INCH;
	chute.height = def->GetFloat( "chute_height" ) * 0.5f * ETQW_METRES_PER_INCH;
	chute.dragUp = def->GetFloat( "drag_coefficient_up" );
	chute.dragSide = def->GetFloat( "drag_coefficient_side" );
	chute.airDensity = def->GetFloat( "air_density" );
	chute.maxSideDrag = def->GetFloat( "drag_side_max", "600" );
}

static bool ParachuteFinished( idPlayer* player ) {
	if ( player->health <= 0 || player->etqwGameTeam == NULL || !player->GetPhysics()->IsType( idPhysics_Player::Type ) ) {
		return true;
	}
	const idPhysics_Player* physics = static_cast< const idPhysics_Player* >( player->GetPhysics() );
	return physics->OnLadder() || physics->GetWaterLevel() >= WATERLEVEL_WAIST || physics->HasGroundContacts();
}

static void ApplyParachute( idPlayer* player, etqwParachute_t& chute ) {
	idPhysics* physics = player->GetPhysics();
	idVec3 velocity = physics->GetLinearVelocity() * ETQW_METRES_PER_INCH;
	if ( velocity.z > -chute.maxSpeed || velocity.LengthSqr() <= 0.01f ) {
		return;
	}
	float canopyScale = 1.0f;
	int time = gameLocal.time - chute.deployStartTime;
	if ( time < chute.deployTime ) {
		canopyScale = static_cast< float >( time ) / chute.deployTime;
	}
	if ( physics->GetMass() > 0.0f ) {
		canopyScale *= idMath::Sqrt( physics->GetMass() / 100.0f );
	}
	const idVec3 forceUp( 0.0f, 0.0f, 1.0f );
	float upSpeed = velocity * forceUp;
	idVec3 sideVel = velocity - upSpeed * forceUp;
	float sideSpeedSq = sideVel.LengthSqr();
	idVec3 sideDragDirection = velocity;
	sideDragDirection.Normalize();
	float upComponent = -( forceUp * sideDragDirection );
	sideDragDirection += upComponent * forceUp;
	if ( upComponent < 0.0f ) {
		upComponent = 0.0f;
	}
	float currentRadius = chute.radius * canopyScale;
	float canopyArea = idMath::PI * currentRadius * currentRadius * upComponent;
	float upDragMagnitude = 0.5f * chute.dragUp * canopyArea * chute.airDensity * upSpeed * upSpeed;
	idVec3 dragForce = upDragMagnitude * forceUp;
	float sideArea = 2.0f * currentRadius * chute.height * canopyScale * canopyScale;
	float sideDragMagnitude = 0.5f * chute.dragSide * sideArea * chute.airDensity * sideSpeedSq;
	if ( sideDragMagnitude > chute.maxSideDrag ) {
		sideDragMagnitude = chute.maxSideDrag;
	}
	dragForce += sideDragMagnitude * sideDragDirection;
	idVec3 dragImpulse = dragForce * MS2SEC( gameLocal.msec ) / ETQW_METRES_PER_INCH;
	physics->ApplyImpulse( 0, physics->GetOrigin(), dragImpulse );
}

bool Etqw_SelectSpawnSpot( idPlayer* player, idVec3& origin, idAngles& angles ) {
	if ( etqwScript::gameProgram == NULL || spawnSpots.Num() == 0 ) {
		return false;
	}
	const int MAX_AVAILABLE_SPAWN_POINTS = 256;
	etqwSpawnSpot_t* spots[ MAX_AVAILABLE_SPAWN_POINTS ];
	etqwSpawnSpot_t* blockedSpots[ MAX_AVAILABLE_SPAWN_POINTS ];
	int availableSpots = 0;
	int numBlockedSpots = 0;

	idEntity* chosenSpawnPoint = Etqw_GetPlayerSpawnPoint( player->entityNumber );
	idEntity* teamSpawnPoint = NULL;
	etqwTeamInfo* team = player->etqwGameTeam;
	if ( team != NULL ) {
		teamSpawnPoint = team->GetDefaultSpawn();
	}
	if ( chosenSpawnPoint == NULL ) {
		chosenSpawnPoint = teamSpawnPoint;
	}
	pendingSpawns[ player->entityNumber ] = team != NULL && gameLocal.time <= playerSpawnTime;
	if ( pendingSpawns[ player->entityNumber ] ) {
		return false;
	}

	while ( true ) {
		for ( int i = 0; i < spawnSpots.Num() && availableSpots < MAX_AVAILABLE_SPAWN_POINTS; i++ ) {
			etqwSpawnSpot_t& spot = spawnSpots[ i ];
			if ( chosenSpawnPoint != NULL && chosenSpawnPoint != spot.owner.GetEntity() ) {
				continue;
			}
			if ( SpotBlocked( SpotOrigin( spot ) ) ) {
				blockedSpots[ numBlockedSpots++ ] = &spot;
				continue;
			}
			spots[ availableSpots++ ] = &spot;
		}
		if ( availableSpots == 0 && chosenSpawnPoint != NULL && chosenSpawnPoint != teamSpawnPoint ) {
			chosenSpawnPoint = teamSpawnPoint;
			continue;
		}
		break;
	}

	if ( availableSpots == 0 && numBlockedSpots == 0 ) {
		return false;
	}
	if ( availableSpots == 0 ) {
		for ( int i = 0; i < numBlockedSpots; i++ ) {
			spots[ i ] = blockedSpots[ i ];
		}
		availableSpots = numBlockedSpots;
	}

	qsort( spots, availableSpots, sizeof( spots[ 0 ] ), SortSpawnsByAge );

	etqwSpawnSpot_t* spot = spots[ 0 ];
	if ( availableSpots > 2 ) {
		int totalLastUsedTime = 0;
		const int halfSpots = availableSpots / 2;
		for ( int i = 0; i < halfSpots; i++ ) {
			totalLastUsedTime += spots[ i ]->lastUsedTime;
		}
		float totalInverseUsedTime = static_cast< float >( ( halfSpots - 1 ) * totalLastUsedTime );
		if ( totalInverseUsedTime == 0.0f ) {
			totalInverseUsedTime = 1.0f;
		}
		const float randomSelection = idMath::Pow( gameLocal.random.RandomFloat(), 0.4f );
		float cutoffUpto = 0.0f;
		for ( int i = halfSpots - 1; i >= 0; i-- ) {
			const float lastUsed = static_cast< float >( totalLastUsedTime - spots[ i ]->lastUsedTime );
			const float cutoff = lastUsed / totalInverseUsedTime + cutoffUpto;
			cutoffUpto = cutoff;
			if ( randomSelection < cutoff || i == 0 ) {
				spot = spots[ i ];
				break;
			}
		}
	}

	origin = SpotOrigin( *spot );
	origin.z += 4.0f + CM_BOX_EPSILON;
	angles = spot->angles;
	spot->lastUsedTime = gameLocal.time;
	parachutes[ player->entityNumber ].active = false;
	if ( spot->parachute ) {
		StartParachute( player, gameLocal.time + ETQW_RESPAWN_CHUTE_DELAY );
	}
	return true;
}

bool Etqw_PlayerParachuteActive( int clientNum ) {
	return parachutes[ clientNum ].active;
}

void Etqw_PlayerStartParachute( idPlayer* player, int deployStartTime ) {
	if ( parachutes[ player->entityNumber ].active ) {
		return;
	}
	StartParachute( player, deployStartTime );
}

void Etqw_SetPlayerSpawnPoint( int clientNum, idEntity* other ) {
	if ( selectedSpawnPoints[ clientNum ].GetEntity() == other ) {
		return;
	}
	selectedSpawnPoints[ clientNum ] = other;
	if ( gameLocal.isServer && clientNum != gameLocal.localClientNum && !Etqw_IsBot( clientNum ) ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_SPAWNPOINT );
		msg.WriteInt( other != NULL ? gameLocal.GetSpawnId( other ) : 0 );
		networkSystem->ServerSendReliableMessage( clientNum, msg );
	}
	UI_HookSpawnPointChanged( clientNum );
}

void Etqw_SpawnPointClientMessage( const idBitMsg& msg ) {
	int spawnId = msg.ReadInt();
	idEntityPtr< idEntity > spawn;
	if ( spawnId != 0 ) {
		spawn.SetSpawnId( spawnId );
	}
	if ( gameLocal.localClientNum >= 0 && gameLocal.localClientNum < MAX_CLIENTS ) {
		Etqw_SetPlayerSpawnPoint( gameLocal.localClientNum, spawn.GetEntity() );
	}
}

void Etqw_SpawnPointServerMessage( int clientNum, const idBitMsg& msg ) {
	const int spawnId = msg.ReadInt();
	if ( spawnId != -1 || clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	Etqw_SetPlayerSpawnPoint( clientNum, NULL );
}

idEntity* Etqw_GetPlayerSpawnPoint( int clientNum ) {
	return selectedSpawnPoints[ clientNum ].GetEntity();
}

void Etqw_SpawnPointUnRegistered( etqwTeamInfo* team, idEntity* other ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent->etqwGameTeam != team ) {
			continue;
		}
		if ( selectedSpawnPoints[ i ].GetEntity() == other ) {
			Etqw_SetPlayerSpawnPoint( i, NULL );
		}
	}
}

void Etqw_SpawnMapStart( void ) {
	spawnSpots.Clear();
	playerSpawnTime = gameLocal.time + 500;
	for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idPlayerStart::Type ) ) {
			continue;
		}
		etqwSpawnSpot_t& spot = spawnSpots.Alloc();
		idEntity* owner = NULL;
		const char* ownerName = ent->spawnArgs.GetString( "owner" );
		if ( ownerName[ 0 ] != '\0' ) {
			owner = gameLocal.FindEntity( ownerName );
			if ( owner == NULL ) {
				gameLocal.Error( "Etqw_SpawnMapStart Could not find owner '%s'", ownerName );
			}
		}
		idVec3 origin = ent->GetPhysics()->GetOrigin();
		if ( ent->spawnArgs.GetBool( "parachute" ) ) {
			origin.z += ent->spawnArgs.GetFloat( "parachute_height", "2048" );
		}
		idEntity* target = gameLocal.FindEntity( ent->spawnArgs.GetString( "target" ) );
		spot.owner = owner;
		spot.relative = owner != NULL;
		spot.parachute = ent->spawnArgs.GetBool( "parachute" );
		spot.lastUsedTime = 0;
		if ( owner != NULL ) {
			spot.offset = ( origin - owner->GetPhysics()->GetOrigin() ) * owner->GetPhysics()->GetAxis().Transpose();
		} else {
			spot.offset = origin;
		}
		if ( target != NULL ) {
			idVec3 vec = target->GetPhysics()->GetOrigin() - spot.offset;
			vec.Normalize();
			spot.angles = vec.ToMat3().ToAngles();
		} else {
			spot.angles = ent->GetPhysics()->GetAxis().ToAngles();
		}
	}
}

void Etqw_SpawnMapShutdown( void ) {
	spawnSpots.Clear();
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		selectedSpawnPoints[ i ] = NULL;
		pendingSpawns[ i ] = false;
		parachutes[ i ].active = false;
	}
}

void Etqw_SpawnThink( void ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
			pendingSpawns[ i ] = false;
			parachutes[ i ].active = false;
			continue;
		}
		idPlayer* player = static_cast< idPlayer* >( ent );
		if ( pendingSpawns[ i ] && gameLocal.time > playerSpawnTime ) {
			player->SpawnFromSpawnSpot();
		}
		etqwParachute_t& chute = parachutes[ i ];
		if ( !chute.active || gameLocal.time < chute.deployStartTime ) {
			continue;
		}
		if ( ParachuteFinished( player ) ) {
			chute.active = false;
			continue;
		}
		ApplyParachute( player, chute );
	}
}

static void Etqw_SetSpawn_f( const idCmdArgs& args ) {
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player == NULL || args.Argc() < 2 ) {
		gameLocal.Printf( "usage: etqwSetSpawn <spawn master name | default>\n" );
		return;
	}
	if ( idStr::Icmp( args.Argv( 1 ), "default" ) == 0 ) {
		if ( gameLocal.isClient ) {
			UI_SetLocalSpawnPoint( NULL );
			return;
		}
		Etqw_SetPlayerSpawnPoint( player->entityNumber, NULL );
		return;
	}
	idEntity* ent = gameLocal.FindEntity( args.Argv( 1 ) );
	etqwTeamInfo* team = player->etqwGameTeam;
	if ( ent == NULL || team == NULL || !team->HasSpawnPoint( ent ) ) {
		gameLocal.Printf( "'%s' is not a spawn point of the player's team\n", args.Argv( 1 ) );
		return;
	}
	if ( gameLocal.isClient ) {
		UI_SetLocalSpawnPoint( ent );
		return;
	}
	Etqw_SetPlayerSpawnPoint( player->entityNumber, ent );
}

void Etqw_SpawnInit( void ) {
	cmdSystem->AddCommand( "etqwSetSpawn", Etqw_SetSpawn_f, CMD_FL_GAME, "selects the spawn point of the local player: a spawn master of its team, or default" );
}
