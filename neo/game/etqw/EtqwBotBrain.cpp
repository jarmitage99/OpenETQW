#include "sys/platform.h"
#include "Game_local.h"
#include "framework/DeclEntityDef.h"
#include "gamesys/SysCvar.h"
#include "etqw/EtqwDisguise.h"
#include "Player.h"

#include "etqw/EtqwBotBrain.h"
#include "etqw/EtqwBotWorld.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwAAS.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwDeploy.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwSpawn.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/script/Script_ScriptObject.h"

extern idCVar bot_useSuicideWhenStuck;
extern idCVar bot_allowObstacleDecay;

enum {
	ETQW_BOT_ACTION_ROAM = 0,
	ETQW_BOT_ACTION_CAMP = 1,
	ETQW_BOT_ACTION_MAJOR_OBJ_BUILD = 3,
	ETQW_BOT_ACTION_MINOR_OBJ_BUILD = 4,
	ETQW_BOT_ACTION_HE_CHARGE = 6,
	ETQW_BOT_ACTION_HACK = 8,
	ETQW_BOT_ACTION_STEAL = 10,
	ETQW_BOT_ACTION_DELIVER = 13,
	ETQW_BOT_ACTION_MCP_OUTPOST = 22,
	ETQW_BOT_ACTION_DEFENSE_CAMP = 29,
	ETQW_BOT_ACTION_TELEPORTER_HINT = 24,
	ETQW_BOT_ACTION_FORWARD_SPAWN = 25,
	ETQW_BOT_ACTION_THIRDEYE_HINT = 32,
	ETQW_BOT_ACTION_FLYER_HIVE_LAUNCH = 35,
	ETQW_BOT_ACTION_FLYER_HIVE_TARGET = 36,
	ETQW_BOT_ACTION_FLYER_HIVE_HINT = 37
};

enum {
	FIGHT_MOVE_NONE,
	FIGHT_MOVE_STAND,
	FIGHT_MOVE_CROUCH,
	FIGHT_MOVE_RUSH,
	FIGHT_MOVE_JUMP,
	FIGHT_MOVE_WEAVE,
	FIGHT_MOVE_SIDE,
	FIGHT_MOVE_CIRCLE
};

const float ETQW_BOT_SIGHT_RANGE = 3000.0f;
const float ETQW_BOT_CAMP_MATE_RANGE = 150.0f;
const int ETQW_BOT_POSTURE_CROUCH = 1;
const int ETQW_BOT_POSTURE_RANDOM = 3;
const int ETQW_BOT_WEAPON_SMG = 2;
const int ETQW_BOT_WEAPON_ROCKET = 5;
const int ETQW_BOT_WEAPON_HEAVY_MG = 6;
const int ETQW_BOT_WEAPON_SHOTGUN = 11;
const int ETQW_BOT_WEAPON_SNIPERRIFLE = 15;
const int ETQW_BOT_SLOT_MELEE = 0;
const int ETQW_BOT_SLOT_SIDEARM = 1;
const int ETQW_BOT_SLOT_MAIN = 2;
const int ETQW_BOT_SLOT_GRENADE = 3;
const int ETQW_BOT_SLOT_TOOL = 4;
const int ETQW_BOT_SLOT_ITEM = 5;
const float ETQW_BOT_MELEE_DIST = 125.0f;
const float ETQW_BOT_LIGHTNING_GUN_DIST = 1900.0f;
const float ETQW_BOT_NEAR_ENEMY_DIST = 700.0f;
const float ETQW_BOT_GRENADE_ATTACK_DIST = 1700.0f;
const float ETQW_BOT_GRENADE_POWER = 300.0f;
const int ETQW_BOT_GRENADE_HOLD_TIME = 3000;
const int ETQW_BOT_GRENADE_IGNORE_TIME = 7000;
const int ETQW_BOT_VEHICLE_AIR = 8;

static int	teamFrame = -1;
static int	teamIndex[ MAX_CLIENTS ];

static int TeamIndex( const idPlayer* player ) {
	if ( teamFrame != gameLocal.framenum ) {
		teamFrame = gameLocal.framenum;
		memset( teamIndex, -1, sizeof( teamIndex ) );
	}
	int& team = teamIndex[ player->entityNumber ];
	if ( team < 0 ) {
		team = idStr::Icmp( player->spawnArgs.GetString( "etqw_team" ), "strogg" ) == 0 ? 1 : 0;
	}
	return team;
}

void etqwBotBrain::Reset( int _clientNum ) {
	clientNum = _clientNum;
	goalAction = -1;
	moveTarget.Zero();
	moveTargetValid = false;
	searchedEnemy = NULL;
	enemySearchTime = 0;
	spawnHostTarget = NULL;
	spawnHostEndTime = 0;
	spawnHostMode = 0;
	reviveTarget = NULL;
	reviveEndTime = 0;
	reviveReached = false;
	reviveIgnore = NULL;
	reviveIgnoreTime = 0;
	covertAction = -1;
	covertEndTime = 0;
	covertNextTime = 0;
	covertFireTime = 0;
	impulseToggle = false;
	lastImpulseTime = 0;
	lastCheckOrigin.Zero();
	lastCheckTime = 0;
	stuckTime = 0;
	strafe = 0.0f;
	state = "idle";
	path.Clear();
	pathIndex = 0;
	pathGoal.Zero();
	pathTime = 0;
	pathType = -1;
	route.Clear();
	routeBuilt = false;
	routeIndex = -1;
	progressTarget.Zero();
	followOrigin.Zero();
	pathAdvanceTime = 0;
	progressDistance = idMath::INFINITY;
	progressTime = 0;
	detourPoint.Zero();
	detourTime = 0;
	lastMoveTime = 0;
	dangerTarget.Zero();
	dangerEndTime = 0;
	escortClient = -1;
	escortEndTime = 0;
	repairEntity = NULL;
	repairEndTime = 0;
	packEntity = NULL;
	packEndTime = 0;
	packHealth = false;
	packCrate = false;
	supplySelfTime = 0;
	deployDelayTime = 0;
	mineTarget = NULL;
	mineEndTime = 0;
	mineAction = -1;
	mineActionEndTime = 0;
	mineIgnoreAction = -1;
	mineIgnoreTime = 0;
	vehicleTarget = NULL;
	vehicleBoardTime = 0;
	vehicleGrabDelayTime = 0;
	vehiclePath.Clear();
	vehiclePathIndex = 0;
	vehiclePathTime = 0;
	vehiclePathGoal.Zero();
	vehicleCheckTime = 0;
	vehicleCheckOrigin.Zero();
	vehicleStuckSince = 0;
	vehicleProgressTime = 0;
	vehicleProgressDist = 0.0f;
	vehicleGoalNode = -1;
	decayVehicle = NULL;
	decayVehicleTime = 0;
	mcpBoardTime = 0;
	vehicleNoDriverSince = 0;
	surrenderClient = -1;
	surrenderTime = 0;
	proneDelay = 0;
	fightSlot = ETQW_BOT_SLOT_MAIN;
	fightSlotTime = 0;
	grenadeTarget.Zero();
	grenadeCheckTime = 0;
	grenadeEndTime = 0;
	grenadeHoldTime = 0;
	campAction = -1;
	campLastAction = -1;
	campEndTime = 0;
	campRoam = false;
	campReached = false;
	campCrouch = false;
	campLook.Zero();
	fightMove = FIGHT_MOVE_NONE;
	fightMoveDir = 0;
	fightMoveTime = -1;
	fightMoveFails = 0;
	fightEnemy = -1;
	fightReachable = false;
	fightReachTime = 0;
}

static int teamDamageFrame = -1;
static bool teamDamage = false;

static bool TeamDamage( void ) {
	if ( teamDamageFrame != gameLocal.framenum ) {
		teamDamageFrame = gameLocal.framenum;
		teamDamage = gameLocal.serverInfo.GetBool( "si_teamDamage" );
	}
	return teamDamage;
}

static bool DangerFromClient( const idPlayer* player, int clientNum ) {
	idEntity* ent = gameLocal.entities[ clientNum ];
	if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
		return false;
	}
	if ( ent == player || TeamDamage() ) {
		return true;
	}
	return TeamIndex( static_cast< idPlayer* >( ent ) ) != TeamIndex( player );
}

static void CollectDangers( const idPlayer* player, int type, idList< idBounds >& dangers ) {
	dangers.Clear();
	int team = TeamIndex( player );
	if ( type == ETQW_AAS_VEHICLE ) {
		for ( int i = 0; i < etqwBotWorldState.nodes.Num(); i++ ) {
			const etqwBotNode_t& node = etqwBotWorldState.nodes[ i ];
			if ( !node.active || ( node.team >= 0 && node.team != team ) ) {
				dangers.Append( idBounds( node.origin ).Expand( node.radius ) );
			}
		}
		return;
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* owner = gameLocal.entities[ i ];
		if ( owner == NULL || !owner->IsType( idPlayer::Type ) || TeamIndex( static_cast< idPlayer* >( owner ) ) == team ) {
			continue;
		}
		const etqwBotClientState_t& state = etqwBotWorldState.clients[ i ];
		for ( int j = 0; j < ETQW_BOT_MAX_MINES; j++ ) {
			idEntity* mine = state.landMines[ j ].GetEntity();
			if ( mine != NULL && state.landMineArmed[ j ] && state.landMineSpotted[ j ] ) {
				dangers.Append( idBounds( mine->GetPhysics()->GetOrigin() ).Expand( 64.0f ) );
			}
		}
	}
}

bool etqwBotBrain::FollowPath( idPlayer* player, int type, const idVec3& from, const idVec3& target, idVec3& waypoint ) {
	int replanTime = type == ETQW_AAS_VEHICLE ? 15000 : 5000;
	bool replan = type != pathType || ( target - pathGoal ).LengthSqr() > 128.0f * 128.0f || gameLocal.time > pathTime + replanTime || ( path.Num() == 0 && gameLocal.time > pathTime + 1000 ) || ( gameLocal.time < stuckTime && gameLocal.time > pathTime + 2000 ) || ( from - followOrigin ).LengthSqr() > 256.0f * 256.0f;
	followOrigin = from;
	if ( replan ) {
		pathType = type;
		pathGoal = target;
		pathTime = gameLocal.time;
		pathIndex = 0;
		int travelFlags = Etqw_AASTravelFlags( player->spawnArgs.GetString( "etqw_team" ) );
		const char* routeMask = type == ETQW_AAS_VEHICLE ? "dm_mcp_route" : NULL;
		idList< idBounds > dangers;
		CollectDangers( player, type, dangers );
		bool found = dangers.Num() > 0 && Etqw_AASFindPath( type, from, target, travelFlags, path, routeMask, &dangers );
		if ( !found && !Etqw_AASFindPath( type, from, target, travelFlags, path, routeMask ) ) {
			path.Clear();
		}
	}
	float reached = type == ETQW_AAS_VEHICLE ? 150.0f : ( gameLocal.time < stuckTime ? 48.0f : ETQW_BOT_PATH_REACHED );
	while ( pathIndex < path.Num() - 1 ) {
		idVec3 delta = path[ pathIndex ] - from;
		delta.z = 0.0f;
		if ( delta.LengthSqr() > reached * reached ) {
			break;
		}
		pathIndex++;
		pathAdvanceTime = gameLocal.time;
	}
	if ( pathIndex >= path.Num() ) {
		waypoint = target;
		return false;
	}
	waypoint = path[ pathIndex ];
	if ( type == ETQW_AAS_PLAYER && pathIndex > 0 && gameLocal.time >= stuckTime ) {
		idVec3 segment = path[ pathIndex ] - path[ pathIndex - 1 ];
		segment.z = 0.0f;
		float length = segment.Normalize();
		if ( length > 1.0f ) {
			idVec3 offset = from - path[ pathIndex - 1 ];
			offset.z = 0.0f;
			float along = idMath::ClampFloat( 0.0f, length, offset * segment + ETQW_BOT_PATH_LOOKAHEAD );
			waypoint = path[ pathIndex - 1 ] + segment * along;
			waypoint.z = path[ pathIndex ].z;
		}
	}
	return true;
}

void etqwBotBrain::Aim( idPlayer* player, const idVec3& target, usercmd_t& cmd ) {
	idVec3 dir = target - player->GetEyePosition();
	idAngles desired = dir.ToAngles();
	desired.Normalize180();
	const idAngles& delta = player->GetDeltaViewAngles();
	for ( int i = 0; i < 3; i++ ) {
		cmd.angles[ i ] = ANGLE2SHORT( idMath::AngleNormalize180( desired[ i ] - delta[ i ] ) );
	}
}

void etqwBotBrain::SelectWeapon( idPlayer* player, int slot, usercmd_t& cmd ) {
	if ( slot == ETQW_BOT_SLOT_MAIN && !Etqw_PlayerSlotHasAmmo( player, ETQW_BOT_SLOT_MAIN ) ) {
		slot = Etqw_PlayerSlotHasAmmo( player, ETQW_BOT_SLOT_SIDEARM ) ? ETQW_BOT_SLOT_SIDEARM : ETQW_BOT_SLOT_MELEE;
	}
	if ( player->EtqwCurrentWeapon() == slot || gameLocal.time < lastImpulseTime + 500 ) {
		return;
	}
	if ( player->spawnArgs.GetString( va( "def_weapon%d", slot ) )[ 0 ] == '\0' ) {
		return;
	}
	lastImpulseTime = gameLocal.time;
	impulseToggle = !impulseToggle;
	cmd.impulse = IMPULSE_0 + slot;
}

static const float ETQW_BOT_COVERT_SIGHT_DIST = 512.0f;

static bool ObscuredBySmoke( const idVec3& start, const idVec3& end ) {
	const int smokeExplodeDelay = 6000;
	const float maxSmokeRadius = 320.0f;
	const float maxSmokeRadiusTime = 5000.0f;
	if ( ( end - start ).LengthSqr() < 450.0f * 450.0f ) {
		return false;
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		etqwBotSmokeGrenade_t& smoke = etqwBotWorldState.smokeGrenades[ i ];
		idEntity* ent = smoke.ent.GetEntity();
		if ( ent != NULL ) {
			smoke.origin = ent->GetPhysics()->GetOrigin();
			smoke.xySpeed = ent->GetPhysics()->GetLinearVelocity().ToVec2().Length();
		} else if ( smoke.birthTime + 30000 < gameLocal.time ) {
			continue;
		}
		if ( smoke.birthTime + smokeExplodeDelay > gameLocal.time || smoke.xySpeed > 50.0f ) {
			continue;
		}
		idVec3 point = smoke.origin;
		point.z += 32.0f;
		float smokeRadius = Min( maxSmokeRadius, maxSmokeRadius * ( ( gameLocal.time - ( smoke.birthTime + smokeExplodeDelay - 3000 ) ) / maxSmokeRadiusTime ) );
		idVec3 pVec = point - start;
		idVec3 vec = end - start;
		float f = idMath::ClampFloat( 0.0f, 1.0f, ( pVec * vec ) / vec.LengthSqr() );
		idVec3 vProj = pVec - f * vec;
		if ( vProj.LengthSqr() < smokeRadius * smokeRadius ) {
			return true;
		}
	}
	return false;
}

static bool MarkedForDeath( const idPlayer* player, const idEntity* target ) {
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) || Etqw_IsBot( i ) || TeamIndex( static_cast< idPlayer* >( ent ) ) != TeamIndex( player ) ) {
			continue;
		}
		const etqwBotClientState_t& state = etqwBotWorldState.clients[ i ];
		if ( state.killTarget.GetEntity() == target && state.killTargetUpdateTime + ETQW_BOT_MAX_TARGET_TIME >= gameLocal.time ) {
			return true;
		}
	}
	return false;
}

idPlayer* etqwBotBrain::FindEnemy( idPlayer* player ) const {
	idPlayer* best = NULL;
	float bestDist = idMath::INFINITY;
	float sightDist = etqwBotWorldState.goals.sightDist > 0.0f ? etqwBotWorldState.goals.sightDist : ETQW_BOT_SIGHT_RANGE;
	bool retreating = etqwBotWorldState.goals.retreatTime[ TeamIndex( player ) ] > gameLocal.time;
	if ( retreating ) {
		sightDist = 1000.0f;
	}
	idVec3 eye = player->GetEyePosition();
	idVec3 forward = player->viewAngles.ToForward();
	pvsHandle_t pvs = gameLocal.pvs.SetupCurrentPVS( eye );
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idPlayer* other = static_cast< idPlayer* >( ent );
		if ( other->health <= 0 || other->spectating || Etqw_EntityAllegiance( player, other ) != 2 ) {
			continue;
		}
		if ( !gameLocal.pvs.InCurrentPVS( pvs, other->GetPVSAreas(), other->GetNumPVSAreas() ) ) {
			continue;
		}
		idVec3 target = other->GetEyePosition();
		float dist = ( target - eye ).Length();
		if ( dist >= bestDist ) {
			continue;
		}
		if ( dist >= sightDist && ( retreating || dist >= sightDist * 2.0f || !MarkedForDeath( player, other ) ) ) {
			continue;
		}
		if ( Etqw_PlayerIsDisguised( other ) && ( Etqw_PlayerDisguiseClient( other ) != player || dist > ETQW_BOT_COVERT_SIGHT_DIST * 2.0f ) ) {
			continue;
		}
		if ( retreating && ( target - eye ) * forward < 0.0f ) {
			continue;
		}
		if ( ObscuredBySmoke( eye, target ) ) {
			continue;
		}
		trace_t trace;
		gameLocal.clip.TracePoint( trace, eye, target, MASK_SHOT_RENDERMODEL, player );
		if ( trace.fraction < 1.0f && gameLocal.entities[ trace.c.entityNum ] != other ) {
			continue;
		}
		best = other;
		bestDist = dist;
	}
	gameLocal.pvs.FreeCurrentPVS( pvs );
	return best;
}

idPlayer* etqwBotBrain::CurrentEnemy( idPlayer* player ) {
	idEntity* cached = searchedEnemy.GetEntity();
	if ( gameLocal.time >= enemySearchTime || gameLocal.time < enemySearchTime - 100 || ( cached != NULL && ( cached->health <= 0 || static_cast< idPlayer* >( cached )->spectating ) ) ) {
		enemySearchTime = gameLocal.time + 100;
		searchedEnemy = FindEnemy( player );
		cached = searchedEnemy.GetEntity();
	}
	return static_cast< idPlayer* >( cached );
}

int etqwBotBrain::FindGoal( idPlayer* player ) const {
	int team = TeamIndex( player );
	int primary = etqwBotWorldState.goals.primaryAction[ team ];
	if ( primary >= 0 && primary < etqwBotWorldState.actions.Num() && etqwBotWorldState.actions[ primary ].baseActionType == ETQW_BOT_BASE_ACTION && etqwBotWorldState.actions[ primary ].active ) {
		return primary;
	}
	int best = -1;
	float bestDist = idMath::INFINITY;
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		const etqwBotAction_t& action = etqwBotWorldState.actions[ i ];
		int goal = team == 0 ? action.humanGoal : action.stroggGoal;
		if ( action.baseActionType != ETQW_BOT_BASE_ACTION || !action.active || goal < 0 ) {
			continue;
		}
		float dist = ( action.origin - origin ).LengthSqr();
		if ( dist < bestDist ) {
			bestDist = dist;
			best = i;
		}
	}
	return best;
}

void etqwBotBrain::DetourAroundVehicle( idPlayer* player, const idVec3& origin, idVec3& waypoint ) {
	if ( gameLocal.time < detourTime ) {
		if ( ( detourPoint - origin ).ToVec2().LengthSqr() > 24.0f * 24.0f ) {
			waypoint = detourPoint;
			return;
		}
		detourTime = 0;
	}
	idPhysics* physics = player->GetPhysics();
	if ( physics->GetLinearVelocity().ToVec2().LengthSqr() > 100.0f * 100.0f ) {
		return;
	}
	idVec3 toWaypoint = waypoint - origin;
	toWaypoint.z = 0.0f;
	if ( toWaypoint.Normalize() < 1.0f ) {
		return;
	}
	trace_t trace;
	gameLocal.clip.Translation( trace, origin, origin + toWaypoint * 48.0f, physics->GetClipModel(), physics->GetAxis(), physics->GetClipMask(), player );
	idEntity* hit = trace.fraction < 1.0f ? gameLocal.entities[ trace.c.entityNum ] : NULL;
	if ( hit == NULL || !hit->IsType( etqwVehicle::Type ) ) {
		return;
	}
	idBounds bounds = hit->GetPhysics()->GetAbsBounds().Expand( physics->GetBounds()[ 1 ].x + 16.0f );
	while ( pathIndex < path.Num() - 1 && bounds.ContainsPoint( idVec3( waypoint.x, waypoint.y, bounds.GetCenter().z ) ) ) {
		pathIndex++;
		waypoint = path[ pathIndex ];
	}
	float bestCost = idMath::INFINITY;
	for ( int i = 0; i < 4; i++ ) {
		idVec3 corner( bounds[ i & 1 ].x, bounds[ i >> 1 ].y, origin.z );
		if ( ( corner - origin ).ToVec2().LengthSqr() < 24.0f * 24.0f ) {
			continue;
		}
		trace_t cornerTrace;
		gameLocal.clip.Translation( cornerTrace, origin, corner, physics->GetClipModel(), physics->GetAxis(), physics->GetClipMask(), player );
		if ( cornerTrace.fraction < 1.0f ) {
			continue;
		}
		float cost = ( corner - origin ).ToVec2().Length() + ( waypoint - corner ).ToVec2().Length();
		if ( cost < bestCost ) {
			bestCost = cost;
			detourPoint = corner;
		}
	}
	if ( bestCost < idMath::INFINITY ) {
		detourTime = gameLocal.time + 1500;
		waypoint = detourPoint;
	}
}

bool etqwBotBrain::MoveTo( idPlayer* player, const idVec3& target, float radius, usercmd_t& cmd ) {
	moveTarget = target;
	moveTargetValid = true;
	idVec3 origin = player->GetPhysics()->GetOrigin();
	idVec3 delta = target - origin;
	delta.z = 0.0f;
	if ( delta.LengthSqr() < radius * radius ) {
		return true;
	}
	idVec3 waypoint;
	FollowPath( player, ETQW_AAS_PLAYER, origin, target, waypoint );
	CheckObstacleDecay( player, origin );
	DetourAroundVehicle( player, origin, waypoint );
	idVec3 toWaypoint = waypoint - origin;
	toWaypoint.z = 0.0f;
	if ( toWaypoint.LengthSqr() > 1.0f ) {
		delta = toWaypoint;
	}
	idAngles yawOnly( 0.0f, delta.ToYaw(), 0.0f );
	const idAngles& deltaView = player->GetDeltaViewAngles();
	cmd.angles[ YAW ] = ANGLE2SHORT( idMath::AngleNormalize180( yawOnly.yaw - deltaView.yaw ) );
	cmd.angles[ PITCH ] = ANGLE2SHORT( idMath::AngleNormalize180( -deltaView.pitch ) );
	cmd.forwardmove = 127;
	if ( gameLocal.time > lastMoveTime + 1000 ) {
		progressTime = gameLocal.time;
		progressDistance = idMath::INFINITY;
	}
	lastMoveTime = gameLocal.time;
	if ( gameLocal.time > lastCheckTime + 1000 ) {
		if ( ( origin - lastCheckOrigin ).LengthSqr() < 32.0f * 32.0f ) {
			stuckTime = gameLocal.time + 1500;
			strafe = gameLocal.random.RandomFloat() < 0.5f ? -127.0f : 127.0f;
		}
		lastCheckOrigin = origin;
		lastCheckTime = gameLocal.time;
	}
	if ( gameLocal.time < stuckTime ) {
		cmd.upmove = 127;
		cmd.rightmove = static_cast< signed char >( strafe );
	}
	float distance = ( target - origin ).Length();
	if ( ( target - progressTarget ).LengthSqr() > 256.0f * 256.0f || distance < progressDistance - 128.0f || pathAdvanceTime > progressTime ) {
		progressTarget = target;
		progressDistance = distance;
		progressTime = gameLocal.time;
	} else if ( gameLocal.time > progressTime + 30000 && distance > 400.0f ) {
		trace_t blocker;
		idVec3 toWaypoint = waypoint - origin;
		toWaypoint.z = 0.0f;
		toWaypoint.Normalize();
		gameLocal.clip.Translation( blocker, origin, origin + toWaypoint * 64.0f, player->GetPhysics()->GetClipModel(), player->GetPhysics()->GetAxis(), player->GetPhysics()->GetClipMask(), player );
		idEntity* blockerEnt = blocker.fraction < 1.0f ? gameLocal.entities[ blocker.c.entityNum ] : NULL;
		gameLocal.Printf( "bot %d stuck at %.0f %.0f %.0f waypoint %.0f %.0f %.0f target %.0f %.0f %.0f blocked by %s %s\n", player->entityNumber, origin.x, origin.y, origin.z, waypoint.x, waypoint.y, waypoint.z, target.x, target.y, target.z,
			blockerEnt != NULL ? blockerEnt->GetEntityDefName() : "nothing", blocker.c.material != NULL ? blocker.c.material->GetName() : "" );
		Etqw_AASAddAvoid( origin );
		Etqw_AASAddAvoid( waypoint );
		Replan();
		progressTime = gameLocal.time;
		progressDistance = idMath::INFINITY;
		if ( bot_useSuicideWhenStuck.GetBool() ) {
			player->Kill( false, false );
		}
	}
	return false;
}

typedef struct {
	int								spawnCount;
	idList< idEntityPtr< idEntity > >	entities;
} etqwBotEntityCache_t;

static etqwBotEntityCache_t	botObjectiveCache[ 3 ];
static etqwBotEntityCache_t	botTeleporterCache;
static etqwBotEntityCache_t	botBodyCache;
static etqwBotEntityCache_t	botVehicleCache;
static etqwBotEntityCache_t	botMCPCache;
static int					undeployedMCPFrame = -1;
static idEntityPtr< idEntity >	undeployedMCP;

static void ClearEntityCache( etqwBotEntityCache_t& cache ) {
	cache.spawnCount = -1;
	cache.entities.Clear();
}

void Etqw_BotBrainMapShutdown( void ) {
	for ( int i = 0; i < 3; i++ ) {
		ClearEntityCache( botObjectiveCache[ i ] );
	}
	ClearEntityCache( botTeleporterCache );
	ClearEntityCache( botBodyCache );
	ClearEntityCache( botVehicleCache );
	ClearEntityCache( botMCPCache );
	undeployedMCPFrame = -1;
	undeployedMCP = NULL;
	teamDamageFrame = -1;
	teamFrame = -1;
}

static const idList< idEntityPtr< idEntity > >& CachedEntities( etqwBotEntityCache_t& cache, const idTypeInfo* type, const char* key, const char* value, bool prefix ) {
	if ( cache.spawnCount == gameLocal.GetSpawnCount() ) {
		return cache.entities;
	}
	for ( int i = cache.entities.Num() - 1; i >= 0; i-- ) {
		if ( cache.entities[ i ].GetEntity() == NULL ) {
			cache.entities.RemoveIndex( i );
		}
	}
	idEntity* first = NULL;
	for ( idEntity* ent = gameLocal.spawnedEntities.Prev(); ent != NULL && gameLocal.spawnIds[ ent->entityNumber ] >= cache.spawnCount; ent = ent->spawnNode.Prev() ) {
		first = ent;
	}
	cache.spawnCount = gameLocal.GetSpawnCount();
	for ( idEntity* ent = first; ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( type != NULL && !ent->IsType( *type ) ) {
			continue;
		}
		if ( key != NULL ) {
			const char* found = ent->spawnArgs.GetString( key );
			if ( prefix ? idStr::Icmpn( found, value, idStr::Length( value ) ) != 0 : idStr::Icmp( found, value ) != 0 ) {
				continue;
			}
		}
		idEntityPtr< idEntity > ptr;
		ptr = ent;
		cache.entities.Append( ptr );
	}
	return cache.entities;
}

static idEntity* FindObjectiveEntity( const idVec3& origin, int goal ) {
	const char* prefix = NULL;
	int kind = -1;
	if ( goal == ETQW_BOT_ACTION_MAJOR_OBJ_BUILD || goal == ETQW_BOT_ACTION_MINOR_OBJ_BUILD ) {
		prefix = "constructible_materials";
		kind = 0;
	} else if ( goal == ETQW_BOT_ACTION_HACK ) {
		prefix = "scud_trigger";
		kind = 1;
	} else if ( goal == ETQW_BOT_ACTION_HE_CHARGE ) {
		prefix = "destructible";
		kind = 2;
	}
	if ( prefix == NULL ) {
		return NULL;
	}
	idEntity* best = NULL;
	float bestDist = 1024.0f * 1024.0f;
	const idList< idEntityPtr< idEntity > >& candidates = CachedEntities( botObjectiveCache[ kind ], NULL, "scriptobject", prefix, kind != 1 );
	for ( int i = 0; i < candidates.Num(); i++ ) {
		idEntity* ent = candidates[ i ].GetEntity();
		if ( ent == NULL || ent->IsHidden() ) {
			continue;
		}
		float dist = ( ent->GetPhysics()->GetAbsBounds().GetCenter() - origin ).LengthSqr();
		if ( dist < bestDist ) {
			bestDist = dist;
			best = ent;
		}
	}
	return best;
}

static bool HasVisibleMedicNearby( idPlayer* player ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idPlayer* other = static_cast< idPlayer* >( ent );
		if ( other->spectating || other->IsInLimbo() || other->health <= 0 || other->GetBindMaster() != NULL ) {
			continue;
		}
		if ( other->etqwGameTeam != player->etqwGameTeam ) {
			continue;
		}
		const char* otherClass = other->spawnArgs.GetString( "etqw_class" );
		if ( idStr::Icmp( otherClass, "medic" ) != 0 && idStr::Icmp( otherClass, "technician" ) != 0 ) {
			continue;
		}
		if ( ( other->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin() ).LengthSqr() > Square( 1024.0f ) ) {
			continue;
		}
		trace_t trace;
		gameLocal.clip.TracePoint( trace, other->GetEyePosition(), player->GetEyePosition(), CONTENTS_SOLID, player );
		if ( trace.fraction >= 1.0f ) {
			return true;
		}
	}
	return false;
}

static bool WantTapOut( idPlayer* player ) {
	etqwGameRules* rules = Etqw_GetRules();
	if ( rules == NULL || rules->GetState() == etqwGameRules::GS_WARMUP || rules->GetState() == etqwGameRules::GS_COUNTDOWN ) {
		return true;
	}
	if ( player->etqwGameTeam == NULL ) {
		return true;
	}
	int respawnTime = player->etqwGameTeam->GetTeamRespawnTime() - gameLocal.time / 1000;
	return !HasVisibleMedicNearby( player ) && respawnTime <= 2;
}

bool etqwBotBrain::CanUseGoal( idPlayer* player, int actionIndex ) const {
	const etqwBotAction_t& action = etqwBotWorldState.actions[ actionIndex ];
	int goal = TeamIndex( player ) == 0 ? action.humanGoal : action.stroggGoal;
	const char* playerClass = player->spawnArgs.GetString( "etqw_class" );
	if ( goal == ETQW_BOT_ACTION_MAJOR_OBJ_BUILD || goal == ETQW_BOT_ACTION_MINOR_OBJ_BUILD ) {
		return idStr::Icmp( playerClass, "engineer" ) == 0 || idStr::Icmp( playerClass, "constructor" ) == 0;
	}
	if ( goal == ETQW_BOT_ACTION_HACK ) {
		return idStr::Icmp( playerClass, "covertops" ) == 0 || idStr::Icmp( playerClass, "infiltrator" ) == 0;
	}
	if ( goal == ETQW_BOT_ACTION_HE_CHARGE ) {
		return idStr::Icmp( playerClass, "soldier" ) == 0 || idStr::Icmp( playerClass, "aggressor" ) == 0;
	}
	return false;
}

void etqwBotBrain::UseObjective( idPlayer* player, int actionIndex, usercmd_t& cmd ) {
	const etqwBotAction_t& action = etqwBotWorldState.actions[ actionIndex ];
	int goal = TeamIndex( player ) == 0 ? action.humanGoal : action.stroggGoal;
	bool canUse = CanUseGoal( player, actionIndex );
	idEntity* target = canUse ? FindObjectiveEntity( action.origin, goal ) : NULL;
	if ( target == NULL ) {
		state = "guard";
		Aim( player, action.origin, cmd );
		SelectWeapon( player, ETQW_BOT_SLOT_MAIN, cmd );
		return;
	}
	idVec3 aimPoint = target->GetPhysics()->GetAbsBounds().GetCenter();
	Etqw_PlayerUpdateCrosshair( player );
	idEntity* inSight = player->etqwCrosshairEntity.GetEntity();
	bool onTarget = inSight != NULL && ( inSight == target || inSight->GetBindMaster() == target ) && player->etqwCrosshairDistance < 72.0f;
	if ( !onTarget ) {
		state = "approach";
		MoveTo( player, aimPoint, 24.0f, cmd );
		Aim( player, aimPoint, cmd );
		SelectWeapon( player, ETQW_BOT_SLOT_TOOL, cmd );
		return;
	}
	int slot = ETQW_BOT_SLOT_TOOL;
	if ( goal == ETQW_BOT_ACTION_HE_CHARGE ) {
		bool chargePlanted = idStr::Icmpn( inSight->spawnArgs.GetString( "classname" ), "projectiles/", 12 ) == 0;
		slot = chargePlanted ? ETQW_BOT_SLOT_TOOL : ETQW_BOT_SLOT_ITEM;
	}
	state = "use";
	Aim( player, aimPoint, cmd );
	SelectWeapon( player, slot, cmd );
	if ( player->EtqwCurrentWeapon() == slot ) {
		cmd.buttons |= BUTTON_ATTACK;
	}
}

static idEntity* FindUndeployedMCPInWorld( void ) {
	const idList< idEntityPtr< idEntity > >& mcps = CachedEntities( botMCPCache, NULL, "classname", "vehicle_mcp", false );
	for ( int i = 0; i < mcps.Num(); i++ ) {
		idEntity* ent = mcps[ i ].GetEntity();
		if ( ent == NULL || ent->health <= 0 || ent->GetBindMaster() != NULL ) {
			continue;
		}
		etqwScript::idScriptObject* object = ent->GetEtqwScriptObject();
		byte* deployed = object != NULL ? object->GetVariable( "isDeployed", etqwScript::ev_boolean ) : NULL;
		if ( deployed != NULL && *reinterpret_cast< int* >( deployed ) != 0 ) {
			continue;
		}
		return ent;
	}
	return NULL;
}

static idEntity* FindUndeployedMCP( void ) {
	if ( undeployedMCPFrame != gameLocal.framenum ) {
		undeployedMCPFrame = gameLocal.framenum;
		undeployedMCP = FindUndeployedMCPInWorld();
	}
	return undeployedMCP.GetEntity();
}

static bool MCPBoardAvailable( idPlayer* player ) {
	int boarding = 0;
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) || !Etqw_IsBot( i ) ) {
			continue;
		}
		idPlayer* other = static_cast< idPlayer* >( ent );
		if ( other->health <= 0 || other->spectating || TeamIndex( other ) != TeamIndex( player ) ) {
			continue;
		}
		if ( Etqw_BotMCPBoardTime( i ) + ETQW_BOT_MCP_BOARD_TIME > gameLocal.time ) {
			boarding++;
		}
	}
	return boarding < ETQW_BOT_MCP_BOARDERS;
}

static void BuildRoute( idList< idVec3 >& route ) {
	route.Clear();
	idList< idEntity* > markers;
	for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( idStr::Icmp( ent->spawnArgs.GetString( "classname" ), "vehicle_route_constraint_marker" ) == 0 ) {
			markers.Append( ent );
		}
	}
	idEntity* current = NULL;
	for ( int i = 0; i < markers.Num() && current == NULL; i++ ) {
		bool targeted = false;
		for ( int j = 0; j < markers.Num(); j++ ) {
			if ( idStr::Icmp( markers[ j ]->spawnArgs.GetString( "target" ), markers[ i ]->name ) == 0 ) {
				targeted = true;
			}
		}
		if ( !targeted ) {
			current = markers[ i ];
		}
	}
	while ( current != NULL && route.Num() < markers.Num() ) {
		route.Append( current->GetPhysics()->GetOrigin() );
		current = gameLocal.FindEntity( current->spawnArgs.GetString( "target" ) );
	}
}

idVec3 etqwBotBrain::RouteTarget( const idVec3& origin, const idVec3& target ) {
	if ( !routeBuilt ) {
		BuildRoute( route );
		routeBuilt = true;
		routeIndex = -1;
	}
	if ( route.Num() == 0 ) {
		return target;
	}
	if ( routeIndex < 0 ) {
		float best = idMath::INFINITY;
		for ( int i = 0; i < route.Num(); i++ ) {
			float distance = ( route[ i ] - origin ).LengthSqr();
			if ( distance < best ) {
				best = distance;
				routeIndex = i;
			}
		}
	}
	while ( routeIndex < route.Num() ) {
		idVec3 delta = route[ routeIndex ] - origin;
		delta.z = 0.0f;
		if ( delta.LengthSqr() > 500.0f * 500.0f ) {
			break;
		}
		routeIndex++;
	}
	return routeIndex < route.Num() ? route[ routeIndex ] : target;
}

static bool SweepClear( idEntity* vehicle, float yaw, float distance ) {
	static idClipModel* sweepModel = NULL;
	static idBounds sweepBounds;
	const idBounds& bounds = vehicle->GetPhysics()->GetBounds();
	idBounds wanted( idVec3( -60.0f, bounds[ 0 ].y, bounds[ 0 ].z + 24.0f ), idVec3( 60.0f, bounds[ 1 ].y, bounds[ 1 ].z - 16.0f ) );
	if ( sweepModel == NULL || sweepBounds != wanted ) {
		delete sweepModel;
		sweepModel = new idClipModel( idTraceModel( wanted ) );
		sweepBounds = wanted;
	}
	idMat3 axis = idAngles( 0.0f, yaw, 0.0f ).ToMat3();
	idVec3 start = vehicle->GetPhysics()->GetOrigin() + axis[ 0 ] * ( bounds[ 1 ].x - 60.0f );
	trace_t trace;
	gameLocal.clip.Translation( trace, start, start + axis[ 0 ] * distance, sweepModel, axis, CONTENTS_SOLID | CONTENTS_VEHICLECLIP, vehicle );
	return trace.fraction >= 1.0f;
}

static float ClearHeading( idEntity* vehicle, float desiredYaw, bool& blocked ) {
	for ( int i = 0; i <= 14; i++ ) {
		float offset = ( ( i + 1 ) / 2 ) * 10.0f * ( ( i & 1 ) ? 1.0f : -1.0f );
		if ( SweepClear( vehicle, desiredYaw + offset, 300.0f ) ) {
			blocked = false;
			return desiredYaw + offset;
		}
	}
	blocked = true;
	return desiredYaw;
}

static bool UseReaches( idPlayer* player, idEntity* vehicle ) {
	idVec3 start = player->GetEyePosition();
	idVec3 dir = vehicle->GetPhysics()->GetAbsBounds().GetCenter() - start;
	dir.Normalize();
	trace_t trace;
	gameLocal.clip.TracePoint( trace, start, start + dir * 100.0f, MASK_SHOT_RENDERMODEL | CONTENTS_BODY | CONTENTS_VEHICLECLIP, player );
	return trace.fraction < 1.0f && gameLocal.entities[ trace.c.entityNum ] == vehicle;
}

bool etqwBotBrain::DriveMCP( idPlayer* player, const idVec3& target, usercmd_t& cmd ) {
	idEntity* mcp = FindUndeployedMCP();
	if ( mcp == NULL ) {
		return false;
	}
	etqwVehicle* mcpVehicle = static_cast< etqwVehicle* >( mcp );
	bool disabled = mcpVehicle->immobilized && !mcpVehicle->IsEMPed();
	idPlayer* driver = mcpVehicle->GetDriver();
	if ( player->GetBindMaster() == mcp && driver != player ) {
		state = "ride mcp";
		if ( driver == NULL && gameLocal.time > lastImpulseTime + 1500 ) {
			state = "take the mcp wheel";
			lastImpulseTime = gameLocal.time;
			impulseToggle = !impulseToggle;
			cmd.impulse = IMPULSE_42;
		}
		return true;
	}
	if ( player->GetBindMaster() == mcp && disabled ) {
		state = "leave disabled mcp";
		PressUse( cmd );
		return true;
	}
	if ( disabled ) {
		return false;
	}
	if ( player->GetBindMaster() != mcp ) {
		if ( driver != NULL || ( mcpBoardTime + ETQW_BOT_MCP_BOARD_TIME <= gameLocal.time && !MCPBoardAvailable( player ) ) ) {
			return false;
		}
		mcpBoardTime = gameLocal.time;
		state = "board";
		if ( UseReaches( player, mcp ) ) {
			Aim( player, mcp->GetPhysics()->GetAbsBounds().GetCenter(), cmd );
			PressUse( cmd );
		} else {
			MoveTo( player, mcp->GetPhysics()->GetOrigin(), 16.0f, cmd );
		}
		return true;
	}
	state = "drive";
	idVec3 delta = target - mcp->GetPhysics()->GetOrigin();
	delta.z = 0.0f;
	if ( delta.LengthSqr() < 160.0f * 160.0f ) {
		return true;
	}
	idVec3 waypoint;
	FollowPath( player, ETQW_AAS_VEHICLE, mcp->GetPhysics()->GetOrigin(), RouteTarget( mcp->GetPhysics()->GetOrigin(), target ), waypoint );
	const idBounds& mcpBounds = mcp->GetPhysics()->GetBounds();
	float halfWidth = mcpBounds[ 1 ].y;
	idBounds sweep( idVec3( -halfWidth, -halfWidth, 24.0f ), idVec3( halfWidth, halfWidth, mcpBounds[ 1 ].z - mcpBounds[ 0 ].z - 16.0f ) );
	for ( int i = pathIndex + 1; i < path.Num(); i++ ) {
		idVec3 start = mcp->GetPhysics()->GetOrigin();
		if ( ( path[ i ] - start ).LengthSqr() > 1500.0f * 1500.0f ) {
			break;
		}
		trace_t trace;
		gameLocal.clip.TraceBounds( trace, start, path[ i ], sweep, CONTENTS_SOLID | CONTENTS_VEHICLECLIP, mcp );
		if ( trace.fraction < 1.0f ) {
			break;
		}
		waypoint = path[ i ];
	}
	idVec3 toWaypoint = waypoint - mcp->GetPhysics()->GetOrigin();
	toWaypoint.z = 0.0f;
	if ( toWaypoint.LengthSqr() > 1.0f ) {
		delta = toWaypoint;
	}
	float vehicleYaw = mcp->GetPhysics()->GetAxis()[ 0 ].ToYaw();
	bool blocked = false;
	float heading = ClearHeading( mcp, delta.ToYaw(), blocked );
	float turn = idMath::AngleDelta( heading, vehicleYaw );
	int steer = idMath::Ftoi( -turn * 4.0f );
	cmd.rightmove = static_cast< signed char >( idMath::ClampInt( -127, 127, steer ) );
	float speed = mcp->GetPhysics()->GetLinearVelocity().Length();
	bool aheadClear = SweepClear( mcp, vehicleYaw, Max( 200.0f, speed * 1.5f ) );
	state = va( "drive yaw %.0f heading %.0f want %.0f waypoint %.0f %.0f blocked %d ahead %d", vehicleYaw, heading, delta.ToYaw(), waypoint.x, waypoint.y, blocked ? 1 : 0, aheadClear ? 1 : 0 );
	if ( blocked || idMath::Fabs( turn ) > 100.0f ) {
		cmd.forwardmove = 40;
	} else if ( !aheadClear || idMath::Fabs( turn ) > 30.0f ) {
		cmd.forwardmove = speed > 150.0f ? 0 : 60;
	} else {
		cmd.forwardmove = 127;
	}
	idVec3 origin = mcp->GetPhysics()->GetOrigin();
	if ( gameLocal.time > lastCheckTime + 2000 ) {
		if ( ( origin - lastCheckOrigin ).LengthSqr() < 64.0f * 64.0f ) {
			stuckTime = gameLocal.time + 2000;
		}
		lastCheckOrigin = origin;
		lastCheckTime = gameLocal.time;
	}
	if ( gameLocal.time < stuckTime ) {
		cmd.forwardmove = -127;
		cmd.rightmove = -cmd.rightmove;
	}
	return true;
}

static bool OutsideUnderSky( const idVec3& origin, idEntity* skip ) {
	trace_t trace;
	gameLocal.clip.TracePoint( trace, origin, origin + idVec3( 0.0f, 0.0f, 8192.0f ), MASK_SOLID, skip );
	return trace.fraction >= 1.0f || ( trace.c.material != NULL && ( trace.c.material->GetSurfaceFlags() & SURF_NOIMPACT ) != 0 );
}

static bool IsEngineer( const idPlayer* player ) {
	const char* playerClass = player->spawnArgs.GetString( "etqw_class" );
	return idStr::Icmp( playerClass, "engineer" ) == 0 || idStr::Icmp( playerClass, "constructor" ) == 0;
}

static bool IsMedic( const idPlayer* player ) {
	const char* playerClass = player->spawnArgs.GetString( "etqw_class" );
	return idStr::Icmp( playerClass, "medic" ) == 0 || idStr::Icmp( playerClass, "technician" ) == 0;
}

static bool IsGDFFieldOps( const idPlayer* player ) {
	return TeamIndex( player ) == 0 && idStr::Icmp( player->spawnArgs.GetString( "etqw_class" ), "fieldops" ) == 0;
}

static bool PrimaryNeedsAmmo( idPlayer* player ) {
	const idDict* def = gameLocal.FindEntityDefDict( player->spawnArgs.GetString( va( "def_weapon%d", ETQW_BOT_SLOT_MAIN ) ), false );
	if ( def == NULL || def->GetInt( "ammoRequired" ) <= 0 ) {
		return false;
	}
	const char* type = def->GetString( "etqw_ammo_type" );
	const idKeyValue* pool = player->etqwAmmo.FindKey( type );
	int maxAmmo = Etqw_PlayerMaxAmmo( player, type );
	if ( pool == NULL || maxAmmo <= 0 ) {
		return false;
	}
	int weaponNum = def->GetInt( "player_weapon_num", "-1" );
	int fraction = 2;
	if ( TeamIndex( player ) == 0 ) {
		if ( idStr::Icmp( player->spawnArgs.GetString( "etqw_class" ), "soldier" ) == 0 && weaponNum == ETQW_BOT_WEAPON_SMG ) {
			fraction = 4;
		}
	} else if ( weaponNum != ETQW_BOT_WEAPON_ROCKET ) {
		fraction = 4;
	}
	return maxAmmo / fraction > atoi( pool->GetValue() );
}

static bool MatesNear( const idPlayer* player, const idVec3& point, float dist ) {
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idPlayer* mate = static_cast< idPlayer* >( ent );
		if ( mate->health <= 0 || mate->spectating || mate->GetBindMaster() != NULL || TeamIndex( mate ) != TeamIndex( player ) ) {
			continue;
		}
		if ( ( mate->GetPhysics()->GetOrigin() - point ).LengthSqr() < dist * dist ) {
			return true;
		}
	}
	return false;
}

static bool SupplyCharged( const idPlayer* player ) {
	const idDict* constants = gameLocal.FindEntityDefDict( "globalConstants", false );
	float supplyTime = constants != NULL ? constants->GetFloat( "energy_supply_time" ) : 0.0f;
	int remaining = Etqw_TargetTimerValue( "energy_supply", player->entityNumber ) - gameLocal.time;
	if ( remaining <= 0 || supplyTime <= 0.0f ) {
		return true;
	}
	return remaining / ( supplyTime * 10.0f ) < ETQW_BOT_SUPPLY_BASE_CHARGE;
}

static bool DangerVisible( idPlayer* player, const idVec3& point, int ignore ) {
	trace_t trace;
	gameLocal.clip.TracePoint( trace, player->GetEyePosition(), point, MASK_SOLID, player );
	return trace.fraction >= 1.0f || trace.c.entityNum == ignore;
}

bool etqwBotBrain::AvoidDanger( idPlayer* player, usercmd_t& cmd ) {
	if ( player->GetBindMaster() != NULL ) {
		return false;
	}
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	if ( gameLocal.time >= dangerEndTime ) {
		idVec3 forward = player->viewAngles.ToForward();
		bool found = false;
		idVec3 dangerOrigin;
		float dangerRadius = 0.0f;
		int dangerTime = 0;
		for ( int i = 0; i < MAX_CLIENTS && !found; i++ ) {
			if ( !DangerFromClient( player, i ) ) {
				continue;
			}
			etqwBotClientState_t& client = etqwBotWorldState.clients[ i ];
			for ( int j = 0; j < ETQW_BOT_MAX_GRENADES && !found; j++ ) {
				idEntity* grenade = client.grenades[ j ].GetEntity();
				if ( grenade == NULL || grenade->GetPhysics()->GetLinearVelocity().ToVec2().Length() > 150.0f ) {
					continue;
				}
				const idVec3& nade = grenade->GetPhysics()->GetOrigin();
				if ( ( nade - origin ).LengthSqr() > 350.0f * 350.0f || ( nade - origin ) * forward < 0.0f ) {
					continue;
				}
				if ( !DangerVisible( player, nade + idVec3( 0.0f, 0.0f, 8.0f ), grenade->entityNumber ) ) {
					continue;
				}
				found = true;
				dangerOrigin = nade;
				dangerRadius = 512.0f;
				dangerTime = 5000;
			}
			idEntity* marker = client.airstrike.GetEntity();
			if ( marker != NULL ) {
				client.airstrikeOrigin = marker->GetPhysics()->GetOrigin();
			}
			if ( !found && ( marker != NULL || client.airstrikeTime >= gameLocal.time ) && ( marker == NULL || marker->GetPhysics()->GetLinearVelocity().ToVec2().Length() <= 500.0f ) ) {
				float dist = ( client.airstrikeOrigin - origin ).LengthSqr();
				bool inSight = dist <= 512.0f * 512.0f || ( client.airstrikeOrigin - origin ) * forward >= 0.0f;
				if ( dist <= 1024.0f * 1024.0f && inSight && OutsideUnderSky( player->GetEyePosition(), player ) && DangerVisible( player, client.airstrikeOrigin + idVec3( 0.0f, 0.0f, 8.0f ), marker != NULL ? marker->entityNumber : ENTITYNUM_NONE ) ) {
					found = true;
					dangerOrigin = client.airstrikeOrigin;
					dangerRadius = 1500.0f;
					dangerTime = 15000;
				}
			}
			if ( found || client.artyDeathTime < gameLocal.time || ( client.artyOrigin - origin ).LengthSqr() > client.artyRadius * client.artyRadius ) {
				continue;
			}
			if ( !OutsideUnderSky( player->GetEyePosition(), player ) || !DangerVisible( player, client.artyOrigin + idVec3( 0.0f, 0.0f, 64.0f ), ENTITYNUM_NONE ) ) {
				continue;
			}
			found = true;
			dangerOrigin = client.artyOrigin;
			dangerRadius = client.artyRadius;
			dangerTime = Min( client.artyDeathTime - gameLocal.time, 8000 );
		}
		for ( int i = 0; i < ETQW_BOT_MAX_CHARGES && !found; i++ ) {
			const etqwBotCharge_t& charge = etqwBotWorldState.charges[ i ];
			idEntity* ent = charge.ent.GetEntity();
			if ( ent == NULL || !charge.armed || charge.explodeTime > gameLocal.time || charge.ownerNum < 0 || !DangerFromClient( player, charge.ownerNum ) ) {
				continue;
			}
			if ( IsEngineer( player ) && charge.team != TeamIndex( player ) ) {
				continue;
			}
			if ( ( ent->GetPhysics()->GetOrigin() - origin ).LengthSqr() > 1024.0f * 1024.0f || !DangerVisible( player, ent->GetPhysics()->GetOrigin(), ent->entityNumber ) ) {
				continue;
			}
			found = true;
			dangerOrigin = ent->GetPhysics()->GetOrigin();
			dangerRadius = 512.0f;
			dangerTime = 11000;
		}
		if ( !found ) {
			return false;
		}
		idVec3 away = origin - dangerOrigin;
		away.z = 0.0f;
		if ( away.Normalize() < 1.0f ) {
			away = -forward;
			away.z = 0.0f;
			away.Normalize();
		}
		dangerTarget = dangerOrigin + away * dangerRadius;
		dangerTarget.z = origin.z;
		dangerEndTime = gameLocal.time + dangerTime;
	}
	state = "avoid danger";
	SelectWeapon( player, ETQW_BOT_SLOT_MAIN, cmd );
	if ( MoveTo( player, dangerTarget, 48.0f, cmd ) ) {
		dangerEndTime = 0;
	}
	return true;
}

static int EntityMaxHealth( const idEntity* ent ) {
	return ent->spawnArgs.GetInt( "maxHealth", va( "%d", ent->spawnArgs.GetInt( "health" ) ) );
}

bool etqwBotBrain::HandleRequests( idPlayer* player, usercmd_t& cmd ) {
	if ( player->GetBindMaster() != NULL ) {
		return false;
	}
	int team = TeamIndex( player );
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) || Etqw_IsBot( i ) || TeamIndex( static_cast< idPlayer* >( ent ) ) != team ) {
			continue;
		}
		etqwBotClientState_t& client = etqwBotWorldState.clients[ i ];
		if ( client.escort.GetEntity() == player && client.escortRequestTime + ETQW_BOT_REQUEST_CONSIDER_TIME > gameLocal.time ) {
			client.escort = NULL;
			bool critical = goalAction >= 0 && CanUseGoal( player, goalAction ) && ( etqwBotWorldState.actions[ goalAction ].origin - origin ).LengthSqr() < ETQW_BOT_TOO_CLOSE_TO_GOAL_TO_FOLLOW_DIST * ETQW_BOT_TOO_CLOSE_TO_GOAL_TO_FOLLOW_DIST;
			if ( !critical ) {
				escortClient = i;
				escortEndTime = gameLocal.time + ETQW_BOT_FOLLOW_MATE_TIMELIMIT;
			}
		}
		idEntity* repair = client.repairTarget.GetEntity();
		if ( repairEntity.GetEntity() == NULL && repair != NULL && IsEngineer( player ) && client.repairTargetUpdateTime + ETQW_BOT_MAX_TARGET_TIME > gameLocal.time ) {
			if ( repair->health > 0 && repair->health < EntityMaxHealth( repair ) && ( repair->GetPhysics()->GetOrigin() - origin ).LengthSqr() < 6000.0f * 6000.0f ) {
				repairEntity = repair;
				repairEndTime = gameLocal.time + 30000;
			}
		}
	}
	idEntity* mcp = FindUndeployedMCP();
	if ( repairEntity.GetEntity() == NULL && mcp != NULL && team == 0 && IsEngineer( player ) && player->GetBindMaster() == NULL ) {
		if ( mcp->health > 0 && mcp->health < EntityMaxHealth( mcp ) / 2 && mcp->GetPhysics()->GetLinearVelocity().LengthSqr() < ETQW_BOT_WALKING_SPEED * ETQW_BOT_WALKING_SPEED ) {
			gameLocal.Printf( "bot %d fixes the mcp at %.0f %.0f %.0f health %d\n", player->entityNumber, mcp->GetPhysics()->GetOrigin().x, mcp->GetPhysics()->GetOrigin().y, mcp->GetPhysics()->GetOrigin().z, mcp->health );
			repairEntity = mcp;
			repairEndTime = gameLocal.time + ETQW_BOT_FIX_MCP_TIME;
		}
	}
	if ( escortClient >= 0 ) {
		idEntity* ent = gameLocal.entities[ escortClient ];
		idPlayer* other = ent != NULL && ent->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( ent ) : NULL;
		if ( other == NULL || gameLocal.time >= escortEndTime || other->health <= 0 || other->spectating || TeamIndex( other ) != team ) {
			escortClient = -1;
		} else {
			state = "escort";
			SelectWeapon( player, ETQW_BOT_SLOT_MAIN, cmd );
			MoveTo( player, other->GetPhysics()->GetOrigin(), 175.0f, cmd );
			return true;
		}
	}
	idEntity* repair = repairEntity.GetEntity();
	if ( repair != NULL ) {
		bool mcpReady = repair == mcp && ( repair->GetPhysics()->GetLinearVelocity().LengthSqr() > ETQW_BOT_WALKING_SPEED * ETQW_BOT_WALKING_SPEED || ( repair->health > EntityMaxHealth( repair ) / 2 && static_cast< etqwVehicle* >( repair )->GetDriver() == NULL ) );
		if ( gameLocal.time >= repairEndTime || repair->health <= 0 || repair->health >= EntityMaxHealth( repair ) || mcpReady ) {
			repairEntity = NULL;
		} else {
			state = UseToolOn( player, repair, cmd ) ? "repair" : "approach repair";
			return true;
		}
	}
	idEntity* pack = packEntity.GetEntity();
	bool needsHealth = player->inventory.maxHealth > 0 && player->health < player->inventory.maxHealth;
	bool needsAmmo = PrimaryNeedsAmmo( player );
	if ( pack != NULL ) {
		bool supplied = packCrate ? !needsHealth && !needsAmmo : ( packHealth ? !needsHealth : !needsAmmo );
		if ( gameLocal.time >= packEndTime || pack->IsHidden() || supplied ) {
			packEntity = NULL;
			pack = NULL;
		}
	}
	if ( pack == NULL ) {
		if ( !needsHealth && !needsAmmo ) {
			return false;
		}
		if ( goalAction >= 0 && CanUseGoal( player, goalAction ) && ( etqwBotWorldState.actions[ goalAction ].origin - origin ).LengthSqr() < 1500.0f * 1500.0f ) {
			return false;
		}
		if ( needsHealth ) {
			pack = FindSupplyPack( player, true );
			packHealth = true;
		}
		if ( pack == NULL && needsAmmo ) {
			pack = FindSupplyPack( player, false );
			packHealth = false;
		}
		if ( pack == NULL ) {
			return false;
		}
		packEntity = pack;
		packEndTime = gameLocal.time + 9000;
	}
	state = "get pack";
	MoveTo( player, pack->GetPhysics()->GetOrigin(), 16.0f, cmd );
	return true;
}

idEntity* etqwBotBrain::FindSupplyPack( idPlayer* player, bool health ) {
	int team = TeamIndex( player );
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	bool ownClassPacks = health ? IsMedic( player ) : IsGDFFieldOps( player );
	idVec3 forward = player->viewAngles.ToForward();
	float bestDist = ETQW_BOT_ITEM_RANGE * ETQW_BOT_ITEM_RANGE;
	idEntity* pack = NULL;
	packCrate = false;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* owner = gameLocal.entities[ i ];
		if ( owner == NULL || !owner->IsType( idPlayer::Type ) || TeamIndex( static_cast< idPlayer* >( owner ) ) != team ) {
			continue;
		}
		const etqwBotClientState_t& client = etqwBotWorldState.clients[ i ];
		idEntity* crate = client.supplyCrate.GetEntity();
		if ( crate != NULL && !crate->IsHidden() && ( crate->GetPhysics()->GetOrigin() - origin ).LengthSqr() < bestDist ) {
			bestDist = ( crate->GetPhysics()->GetOrigin() - origin ).LengthSqr();
			pack = crate;
			packCrate = true;
		}
		if ( team == 0 && ( health ? !IsMedic( static_cast< idPlayer* >( owner ) ) : !IsGDFFieldOps( static_cast< idPlayer* >( owner ) ) ) ) {
			continue;
		}
		for ( int j = 0; j < ETQW_BOT_MAX_ITEMS; j++ ) {
			idEntity* item = client.packs[ j ].GetEntity();
			if ( item == NULL || item->IsHidden() ) {
				continue;
			}
			if ( owner != player && item->GetPhysics()->GetLinearVelocity().ToVec2().LengthSqr() > 0.0f ) {
				continue;
			}
			idVec3 itemOrigin = item->GetPhysics()->GetOrigin();
			if ( ownClassPacks && MatesNear( player, itemOrigin, ETQW_BOT_SUPPLY_MATE_DIST ) ) {
				continue;
			}
			if ( ( owner != player || player->GetPhysics()->GetLinearVelocity().ToVec2().LengthSqr() > 0.0f ) && ( itemOrigin - origin ) * forward < 0.0f ) {
				continue;
			}
			if ( !DangerVisible( player, itemOrigin + idVec3( 0.0f, 0.0f, 24.0f ), item->entityNumber ) ) {
				continue;
			}
			float dist = ( itemOrigin - origin ).LengthSqr();
			if ( dist < bestDist ) {
				bestDist = dist;
				pack = item;
				packCrate = false;
			}
		}
	}
	return pack;
}

bool etqwBotBrain::SelfSupply( idPlayer* player, idPlayer* enemy, usercmd_t& cmd ) {
	bool medic = IsMedic( player );
	if ( !medic && !IsGDFFieldOps( player ) ) {
		return false;
	}
	if ( enemy != NULL || player->GetBindMaster() != NULL ) {
		supplySelfTime = 0;
		return false;
	}
	if ( static_cast< idPhysics_Player* >( player->GetPlayerPhysics() )->OnLadder() ) {
		return false;
	}
	bool shortTermGoal = state == "get pack" || state == "avoid danger";
	if ( !shortTermGoal && state != "move" && state != "idle" && state != "grab vehicle" && state != "escort" && state != "guard" ) {
		return false;
	}
	bool charged = SupplyCharged( player );
	if ( !charged && supplySelfTime < gameLocal.time ) {
		return false;
	}
	int idealHealth = shortTermGoal ? ETQW_BOT_SUPPLY_NBG_HEALTH : player->inventory.maxHealth;
	bool needed;
	if ( TeamIndex( player ) == 1 ) {
		needed = player->health < idealHealth || PrimaryNeedsAmmo( player );
	} else if ( medic ) {
		needed = player->health < idealHealth;
	} else {
		needed = PrimaryNeedsAmmo( player );
	}
	if ( !needed ) {
		supplySelfTime = 0;
		return false;
	}
	if ( !charged ) {
		return false;
	}
	supplySelfTime = gameLocal.time + ETQW_BOT_SUPPLY_SELF_TIME;
	if ( lastImpulseTime == gameLocal.time && cmd.impulse == IMPULSE_0 + ETQW_BOT_SLOT_MAIN ) {
		if ( player->EtqwCurrentWeapon() == ETQW_BOT_SLOT_ITEM ) {
			impulseToggle = !impulseToggle;
			cmd.impulse = 0;
		} else {
			cmd.impulse = IMPULSE_0 + ETQW_BOT_SLOT_ITEM;
		}
	} else {
		SelectWeapon( player, ETQW_BOT_SLOT_ITEM, cmd );
	}
	float pitch = player->GetPhysics()->GetLinearVelocity().ToVec2().LengthSqr() > 0.0f ? 45.0f : -89.0f;
	cmd.angles[ PITCH ] = ANGLE2SHORT( idMath::AngleNormalize180( pitch - player->GetDeltaViewAngles()[ PITCH ] ) );
	if ( player->EtqwCurrentWeapon() == ETQW_BOT_SLOT_ITEM && ( gameLocal.framenum & 1 ) ) {
		cmd.buttons |= BUTTON_ATTACK;
	}
	state += " supply self";
	return true;
}

static int WeaponNum( const idPlayer* player, int slot ) {
	const idDict* dict = gameLocal.FindEntityDefDict( player->spawnArgs.GetString( va( "def_weapon%d", slot ) ), false );
	return dict != NULL ? dict->GetInt( "player_weapon_num", "-1" ) : -1;
}

static bool HoldingSniperRifle( idPlayer* player ) {
	return WeaponNum( player, player->EtqwCurrentWeapon() ) == ETQW_BOT_WEAPON_SNIPERRIFLE;
}

static idVec3 ProjectileAimPoint( const idVec3& eye, const idVec3& target, const idDict& projectile, float launchPower ) {
	float speed = projectile.GetVector( "velocity" ).Length() + launchPower;
	float gravity = projectile.GetFloat( "gravity" );
	idVec3 delta = target - eye;
	float dist = delta.ToVec2().Length();
	if ( gravity <= 0.0f || dist < 1.0f ) {
		return target;
	}
	float discriminant = Square( Square( speed ) ) - gravity * ( gravity * Square( dist ) + 2.0f * delta.z * Square( speed ) );
	if ( discriminant < 0.0f ) {
		return target;
	}
	idVec3 aim = target;
	aim.z = eye.z + ( Square( speed ) - idMath::Sqrt( discriminant ) ) / gravity;
	return aim;
}

int etqwBotBrain::FightSlot( idPlayer* player, idPlayer* enemy ) {
	int weaponNum = WeaponNum( player, ETQW_BOT_SLOT_MAIN );
	if ( weaponNum != ETQW_BOT_WEAPON_ROCKET && weaponNum != ETQW_BOT_WEAPON_HEAVY_MG ) {
		return ETQW_BOT_SLOT_MAIN;
	}
	if ( gameLocal.time < fightSlotTime ) {
		return fightSlot;
	}
	fightSlotTime = gameLocal.time + 1500;
	const idVec3& target = enemy->GetPhysics()->GetOrigin();
	float dist = ( target - player->GetPhysics()->GetOrigin() ).Length();
	fightSlot = ETQW_BOT_SLOT_SIDEARM;
	if ( weaponNum == ETQW_BOT_WEAPON_HEAVY_MG ) {
		if ( dist < 2500.0f ) {
			fightSlot = ETQW_BOT_SLOT_MAIN;
		}
	} else if ( TeamIndex( player ) == 1 && dist > ETQW_BOT_LIGHTNING_GUN_DIST ) {
		fightSlot = ETQW_BOT_SLOT_MAIN;
	} else if ( !MatesNear( player, target, ETQW_BOT_NEAR_ENEMY_DIST ) && ( enemy->GetBindMaster() != NULL || ( dist > 500.0f && dist < 2500.0f ) ) ) {
		fightSlot = ETQW_BOT_SLOT_MAIN;
	}
	return fightSlot;
}

bool etqwBotBrain::WantGrenade( idPlayer* player, idPlayer* enemy ) {
	if ( gameLocal.time < grenadeCheckTime ) {
		return false;
	}
	grenadeCheckTime = gameLocal.time + 1500;
	int weaponNum = WeaponNum( player, ETQW_BOT_SLOT_MAIN );
	if ( weaponNum == ETQW_BOT_WEAPON_ROCKET || weaponNum == ETQW_BOT_WEAPON_HEAVY_MG || !Etqw_PlayerSlotHasAmmo( player, ETQW_BOT_SLOT_GRENADE ) ) {
		return false;
	}
	const idVec3& target = enemy->GetPhysics()->GetOrigin();
	idVec3 delta = target - player->GetPhysics()->GetOrigin();
	float dist = delta.Length();
	if ( dist <= 500.0f || dist >= ETQW_BOT_GRENADE_ATTACK_DIST || delta.z >= 100.0f ) {
		return false;
	}
	idEntity* vehicle = enemy->GetBindMaster();
	bool wanted = false;
	if ( vehicle != NULL ) {
		wanted = ( vehicle->spawnArgs.GetInt( "vehicle_flags" ) & ETQW_BOT_VEHICLE_AIR ) == 0 && vehicle->GetPhysics()->GetLinearVelocity().LengthSqr() < Square( 600.0f );
	}
	if ( !wanted ) {
		wanted = enemy->viewAngles.ToForward() * delta > 0.0f;
	}
	if ( !wanted ) {
		int numEnemies = 0;
		for ( int i = 0; i < gameLocal.numClients; i++ ) {
			idEntity* ent = gameLocal.entities[ i ];
			if ( ent != NULL && ent->IsType( idPlayer::Type ) && ent->health > 0 && Etqw_EntityAllegiance( player, ent ) == ETQW_TA_ENEMY && ( ent->GetPhysics()->GetOrigin() - target ).LengthSqr() < Square( ETQW_BOT_NEAR_ENEMY_DIST ) ) {
				numEnemies++;
			}
		}
		wanted = numEnemies > 2;
	}
	if ( wanted && vehicle == NULL && gameLocal.random.RandomInt( 100 ) > 50 ) {
		grenadeCheckTime = gameLocal.time + ETQW_BOT_GRENADE_IGNORE_TIME;
		return false;
	}
	return wanted;
}

bool etqwBotBrain::ThrowGrenade( idPlayer* player, idPlayer* enemy, usercmd_t& cmd ) {
	if ( gameLocal.time >= grenadeEndTime ) {
		if ( enemy == NULL || !WantGrenade( player, enemy ) ) {
			return false;
		}
		grenadeEndTime = gameLocal.time + ETQW_BOT_GRENADE_HOLD_TIME + 3000;
		grenadeHoldTime = 0;
	}
	const idDict* weapon = gameLocal.FindEntityDefDict( player->spawnArgs.GetString( va( "def_weapon%d", ETQW_BOT_SLOT_GRENADE ) ), false );
	const idDict* projectile = weapon != NULL ? gameLocal.FindEntityDefDict( weapon->GetString( "def_projectile" ), false ) : NULL;
	if ( projectile == NULL || player->GetBindMaster() != NULL ) {
		grenadeEndTime = 0;
		return false;
	}
	if ( enemy != NULL ) {
		grenadeTarget = enemy->GetPhysics()->GetOrigin();
	}
	state = "grenade";
	Aim( player, ProjectileAimPoint( player->GetEyePosition(), grenadeTarget, *projectile, ETQW_BOT_GRENADE_POWER ), cmd );
	SelectWeapon( player, ETQW_BOT_SLOT_GRENADE, cmd );
	if ( player->EtqwCurrentWeapon() != ETQW_BOT_SLOT_GRENADE ) {
		return true;
	}
	if ( grenadeHoldTime == 0 ) {
		grenadeHoldTime = gameLocal.time + ETQW_BOT_GRENADE_HOLD_TIME;
		grenadeEndTime = grenadeHoldTime + 1000;
		grenadeCheckTime = grenadeEndTime + ETQW_BOT_GRENADE_IGNORE_TIME;
	}
	if ( gameLocal.time < grenadeHoldTime ) {
		cmd.buttons |= BUTTON_ATTACK;
	}
	return true;
}

static int CampGoalType( const idPlayer* player, const etqwBotAction_t& action ) {
	bool strogg = ( TeamIndex( player ) == 1 ) != Etqw_PlayerIsDisguised( player );
	int goal = strogg ? action.stroggGoal : action.humanGoal;
	return goal == ETQW_BOT_ACTION_ROAM || goal == ETQW_BOT_ACTION_CAMP || goal == ETQW_BOT_ACTION_DEFENSE_CAMP ? goal : -1;
}

bool etqwBotBrain::NeedsGoal( idPlayer* player, int actionIndex ) const {
	if ( CanUseGoal( player, actionIndex ) ) {
		return true;
	}
	const etqwBotAction_t& action = etqwBotWorldState.actions[ actionIndex ];
	int goal = TeamIndex( player ) == 0 ? action.humanGoal : action.stroggGoal;
	if ( goal == ETQW_BOT_ACTION_STEAL || goal == ETQW_BOT_ACTION_DELIVER || goal == ETQW_BOT_ACTION_FORWARD_SPAWN ) {
		return true;
	}
	idEntity* mcp = goal == ETQW_BOT_ACTION_MCP_OUTPOST ? FindUndeployedMCP() : NULL;
	if ( mcp == NULL ) {
		return false;
	}
	if ( IsEngineer( player ) || player->GetBindMaster() == mcp || mcpBoardTime + ETQW_BOT_MCP_BOARD_TIME > gameLocal.time ) {
		return true;
	}
	return static_cast< etqwVehicle* >( mcp )->GetDriver() == NULL && MCPBoardAvailable( player );
}

bool etqwBotBrain::CampSpotFree( idPlayer* player, int actionIndex ) const {
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) || ent->health <= 0 ) {
			continue;
		}
		if ( TeamIndex( static_cast< idPlayer* >( ent ) ) == TeamIndex( player ) && Etqw_BotCampAction( i ) == actionIndex ) {
			return false;
		}
	}
	return !MatesNear( player, etqwBotWorldState.actions[ actionIndex ].origin, ETQW_BOT_CAMP_MATE_RANGE );
}

int etqwBotBrain::FindCampGoal( idPlayer* player, idPlayer* enemy, int primary ) {
	if ( player->GetBindMaster() != NULL ) {
		return campAction >= 0 ? campAction : primary;
	}
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	bool hasAmmo = Etqw_PlayerSlotHasAmmo( player, ETQW_BOT_SLOT_MAIN );
	if ( campAction >= 0 ) {
		const etqwBotAction_t& action = etqwBotWorldState.actions[ campAction ];
		bool reached = ( action.origin - origin ).LengthSqr() <= Square( action.radius );
		bool done = !action.active || CampGoalType( player, action ) < 0 || gameLocal.time >= campEndTime;
		if ( campRoam ) {
			done = done || reached;
		} else {
			bool shotAt = campReached && enemy == NULL && player->lastDmgTime + 100 < gameLocal.time && player->lastDmgTime + 1000 > gameLocal.time;
			done = done || !hasAmmo || shotAt || MatesNear( player, action.origin, ETQW_BOT_CAMP_MATE_RANGE );
			if ( reached && !campReached ) {
				campReached = true;
				campEndTime = gameLocal.time + action.actionTime * 1000;
				campCrouch = action.posture == ETQW_BOT_POSTURE_CROUCH || ( action.posture == ETQW_BOT_POSTURE_RANDOM && gameLocal.random.RandomInt( 100 ) > 50 );
				campLook.Zero();
			}
		}
		if ( !done ) {
			return campAction;
		}
		campLastAction = campAction;
		campAction = -1;
	}
	idList< int > defenseSpots;
	idList< int > campSpots;
	idList< int > roamSpots;
	idList< int > allSpots;
	const char* playerClass = player->spawnArgs.GetString( "etqw_class" );
	bool soldier = idStr::Icmp( playerClass, "soldier" ) == 0 || idStr::Icmp( playerClass, "aggressor" ) == 0;
	int weaponNum = WeaponNum( player, ETQW_BOT_SLOT_MAIN );
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		const etqwBotAction_t& action = etqwBotWorldState.actions[ i ];
		if ( action.baseActionType != ETQW_BOT_BASE_ACTION || !action.active ) {
			continue;
		}
		int goal = CampGoalType( player, action );
		if ( goal < 0 ) {
			continue;
		}
		allSpots.Append( i );
		if ( i == campLastAction || ( action.soldierOnly && !soldier ) ) {
			continue;
		}
		if ( goal == ETQW_BOT_ACTION_ROAM ) {
			roamSpots.Append( i );
			continue;
		}
		if ( ( action.weaponType == 0 && weaponNum != ETQW_BOT_WEAPON_HEAVY_MG ) || ( action.weaponType == 1 && weaponNum != ETQW_BOT_WEAPON_ROCKET ) ) {
			continue;
		}
		if ( !hasAmmo || !CampSpotFree( player, i ) ) {
			continue;
		}
		if ( goal == ETQW_BOT_ACTION_DEFENSE_CAMP ) {
			defenseSpots.Append( i );
		} else {
			campSpots.Append( i );
		}
	}
	const idList< int >* spots = &allSpots;
	campRoam = true;
	campEndTime = gameLocal.time + 30000;
	if ( defenseSpots.Num() > 0 && gameLocal.random.RandomInt( 100 ) > 50 ) {
		spots = &defenseSpots;
		campRoam = false;
		campEndTime = gameLocal.time + 60000;
	} else if ( campSpots.Num() > 0 && ( roamSpots.Num() == 0 || gameLocal.random.RandomInt( 100 ) <= 50 ) ) {
		spots = &campSpots;
		campRoam = false;
	} else if ( roamSpots.Num() > 0 ) {
		spots = &roamSpots;
	}
	if ( spots->Num() == 0 ) {
		return primary;
	}
	campReached = false;
	campAction = ( *spots )[ gameLocal.random.RandomInt( spots->Num() ) ];
	return campAction;
}

void etqwBotBrain::Camp( idPlayer* player, usercmd_t& cmd ) {
	const etqwBotAction_t& action = etqwBotWorldState.actions[ campAction ];
	state = "camp";
	SelectWeapon( player, ETQW_BOT_SLOT_MAIN, cmd );
	if ( campCrouch ) {
		cmd.upmove = -127;
	}
	if ( campLook == vec3_origin || gameLocal.random.RandomInt( 200 ) > 198 ) {
		if ( action.lookTargets.Num() > 0 ) {
			campLook = action.lookTargets[ gameLocal.random.RandomInt( action.lookTargets.Num() ) ];
		} else {
			float turn = gameLocal.random.RandomInt( 100 ) > 50 ? 45.0f : 90.0f;
			if ( gameLocal.random.RandomInt( 100 ) > 50 ) {
				turn = -turn;
			}
			campLook = player->GetEyePosition() + idAngles( 0.0f, player->viewAngles.yaw + turn, 0.0f ).ToForward() * 512.0f;
		}
	}
	Aim( player, campLook, cmd );
}

static bool CanShootFrom( idPlayer* player, idPlayer* enemy, float viewHeight ) {
	idVec3 selfView = player->GetPhysics()->GetOrigin();
	selfView.z += viewHeight;
	trace_t trace;
	gameLocal.clip.TracePoint( trace, selfView, enemy->GetEyePosition(), MASK_SHOT_RENDERMODEL, player );
	return trace.fraction >= 1.0f || trace.c.entityNum == enemy->entityNumber;
}

static bool CanWalk( idPlayer* player, const idVec3& dir, float distance ) {
	const float segment = 25.0f;
	idPhysics* physics = player->GetPhysics();
	float step = pm_stepsize.GetFloat();
	idVec3 point = physics->GetOrigin();
	for ( float walked = 0.0f; walked < distance; walked += segment ) {
		idVec3 start = point + idVec3( 0.0f, 0.0f, step );
		idVec3 end = start + dir * segment;
		trace_t trace;
		if ( gameLocal.clip.Translation( trace, start, end, physics->GetClipModel(), physics->GetClipModel()->GetAxis(), physics->GetClipMask(), player ) ) {
			return false;
		}
		if ( !gameLocal.clip.Translation( trace, end, end - idVec3( 0.0f, 0.0f, step * 3.0f ), physics->GetClipModel(), physics->GetClipModel()->GetAxis(), physics->GetClipMask(), player ) ) {
			return false;
		}
		point = trace.endpos;
	}
	return true;
}

bool etqwBotBrain::CanReachEnemy( idPlayer* player, idPlayer* enemy ) {
	if ( gameLocal.time < fightReachTime ) {
		return fightReachable;
	}
	fightReachTime = gameLocal.time + 1000;
	fightReachable = false;
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	const idVec3& target = enemy->GetPhysics()->GetOrigin();
	idList< idVec3 > points;
	if ( Etqw_AASFindPath( ETQW_AAS_PLAYER, origin, target, Etqw_AASTravelFlags( player->spawnArgs.GetString( "etqw_team" ) ), points ) ) {
		float length = 0.0f;
		idVec3 last = origin;
		for ( int i = 0; i < points.Num(); i++ ) {
			length += ( points[ i ] - last ).Length();
			last = points[ i ];
		}
		fightReachable = length <= ( target - origin ).Length() * 4.0f;
	}
	return fightReachable;
}

int etqwBotBrain::ChooseFightMove( idPlayer* player, idPlayer* enemy ) {
	idVec3 delta = enemy->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin();
	float dist = delta.Length();
	int weaponNum = WeaponNum( player, player->EtqwCurrentWeapon() );
	idWeapon* weapon = player->weapon.GetEntity();
	bool facing = enemy->viewAngles.ToForward() * delta < 0.0f;
	bool surprise = player->lastDmgTime + 3000 < gameLocal.time && !facing;
	int still = CanShootFrom( player, enemy, pm_crouchviewheight.GetFloat() ) ? FIGHT_MOVE_CROUCH : FIGHT_MOVE_STAND;
	int stillNoRocket = WeaponNum( player, ETQW_BOT_SLOT_MAIN ) != ETQW_BOT_WEAPON_ROCKET ? still : FIGHT_MOVE_STAND;
	int strafe = gameLocal.random.RandomInt( 2 ) == 0 ? FIGHT_MOVE_WEAVE : FIGHT_MOVE_SIDE;
	const int evade[ 4 ] = { FIGHT_MOVE_JUMP, FIGHT_MOVE_WEAVE, FIGHT_MOVE_SIDE, FIGHT_MOVE_CIRCLE };
	const int attack[ 4 ] = { FIGHT_MOVE_RUSH, FIGHT_MOVE_WEAVE, FIGHT_MOVE_SIDE, FIGHT_MOVE_CIRCLE };
	if ( static_cast< idPhysics_Player* >( player->GetPlayerPhysics() )->GetWaterLevel() > WATERLEVEL_NONE && static_cast< idPhysics_Player* >( enemy->GetPlayerPhysics() )->GetWaterLevel() == WATERLEVEL_NONE ) {
		return FIGHT_MOVE_RUSH;
	}
	if ( weaponNum == ETQW_BOT_WEAPON_SNIPERRIFLE ) {
		return dist > 900.0f || surprise ? still : strafe;
	}
	if ( enemy->GetBindMaster() != NULL && dist < 4000.0f ) {
		return evade[ gameLocal.random.RandomInt( 4 ) ];
	}
	if ( dist > 1000.0f && !CanReachEnemy( player, enemy ) ) {
		return stillNoRocket;
	}
	if ( delta.z < -150.0f && dist > 900.0f ) {
		idVec3 dir = delta;
		dir.z = 0.0f;
		float flatDist = dir.Normalize();
		if ( !CanWalk( player, dir, flatDist ) ) {
			return stillNoRocket;
		}
		if ( gameLocal.random.RandomInt( 3 ) != 2 ) {
			return strafe;
		}
		if ( stillNoRocket == FIGHT_MOVE_CROUCH ) {
			return FIGHT_MOVE_CROUCH;
		}
	}
	if ( weapon != NULL && weapon->IsReloading() && dist > 900.0f ) {
		return evade[ gameLocal.random.RandomInt( 4 ) ];
	}
	if ( weaponNum == ETQW_BOT_WEAPON_HEAVY_MG ) {
		if ( dist > 1000.0f ) {
			return gameLocal.random.RandomInt( 100 ) > 50 ? still : FIGHT_MOVE_STAND;
		}
		return surprise ? still : attack[ gameLocal.random.RandomInt( dist < 900.0f ? 4 : 3 ) ];
	}
	if ( weaponNum == ETQW_BOT_WEAPON_ROCKET ) {
		return attack[ gameLocal.random.RandomInt( dist < 700.0f ? 4 : 3 ) ];
	}
	if ( weaponNum == ETQW_BOT_WEAPON_SHOTGUN ) {
		if ( dist < 700.0f ) {
			return surprise ? still : attack[ 1 + gameLocal.random.RandomInt( 3 ) ];
		}
		return attack[ gameLocal.random.RandomInt( 3 ) ];
	}
	if ( dist > 2500.0f && !facing ) {
		if ( player->lastDmgTime + 5000 < gameLocal.time ) {
			return still;
		}
		int result = gameLocal.random.RandomInt( 3 );
		if ( result == 0 && still == FIGHT_MOVE_CROUCH ) {
			return FIGHT_MOVE_CROUCH;
		}
		if ( result == 0 ) {
			return gameLocal.random.RandomInt( 100 ) > 50 ? FIGHT_MOVE_STAND : FIGHT_MOVE_RUSH;
		}
		return result == 1 ? FIGHT_MOVE_STAND : FIGHT_MOVE_RUSH;
	}
	if ( surprise ) {
		return still;
	}
	return dist < 1500.0f ? evade[ gameLocal.random.RandomInt( 4 ) ] : attack[ gameLocal.random.RandomInt( 3 ) ];
}

void etqwBotBrain::ChaseEnemy( idPlayer* player, idPlayer* enemy, usercmd_t& cmd ) {
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	const idVec3& target = enemy->GetPhysics()->GetOrigin();
	idVec3 waypoint;
	if ( !FollowPath( player, ETQW_AAS_PLAYER, origin, target, waypoint ) ) {
		fightMove = FIGHT_MOVE_STAND;
		return;
	}
	float turn = DEG2RAD( idMath::AngleDelta( ( waypoint - origin ).ToYaw(), ( target - origin ).ToYaw() ) );
	cmd.forwardmove = static_cast< signed char >( idMath::Ftoi( idMath::Cos( turn ) * 127.0f ) );
	cmd.rightmove = static_cast< signed char >( idMath::Ftoi( -idMath::Sin( turn ) * 127.0f ) );
}

void etqwBotBrain::FightMove( idPlayer* player, idPlayer* enemy, usercmd_t& cmd ) {
	if ( enemy->entityNumber != fightEnemy ) {
		fightEnemy = enemy->entityNumber;
		fightMove = FIGHT_MOVE_NONE;
		fightReachTime = 0;
	}
	if ( fightMove == FIGHT_MOVE_NONE ) {
		fightMove = ChooseFightMove( player, enemy );
		fightMoveTime = -1;
		fightMoveFails = 0;
	}
	idVec3 delta = enemy->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin();
	float dist = delta.Length();
	idVec3 forward = delta;
	forward.z = 0.0f;
	forward.Normalize();
	idVec3 right( forward.y, -forward.x, 0.0f );
	int weaponNum = WeaponNum( player, player->EtqwCurrentWeapon() );
	bool rocket = weaponNum == ETQW_BOT_WEAPON_ROCKET;
	bool sniper = weaponNum == ETQW_BOT_WEAPON_SNIPERRIFLE;
	idWeapon* weapon = player->weapon.GetEntity();
	bool reloading = weapon != NULL && weapon->IsReloading();
	bool newMove = fightMoveTime < gameLocal.time;
	int randomDir = gameLocal.random.RandomInt( 100 ) > 50 ? 1 : -1;
	bool jump = gameLocal.random.RandomInt( 100 ) > 97;
	float closeDist = rocket ? 450.0f : ( fightMove == FIGHT_MOVE_RUSH ? 125.0f : 300.0f );
	if ( ( fightMove == FIGHT_MOVE_STAND || fightMove == FIGHT_MOVE_RUSH ) && reloading && !sniper ) {
		fightMove = FIGHT_MOVE_NONE;
		return;
	}
	if ( fightMove != FIGHT_MOVE_CIRCLE && dist < closeDist ) {
		if ( CanWalk( player, -forward, 100.0f ) ) {
			cmd.forwardmove = -127;
		} else if ( fightMove == FIGHT_MOVE_JUMP && fightMoveFails <= 20 && CanWalk( player, right * randomDir, 150.0f ) ) {
			cmd.rightmove = 127 * randomDir;
			fightMoveFails++;
		} else {
			fightMove = FIGHT_MOVE_NONE;
		}
		if ( fightMove == FIGHT_MOVE_JUMP && jump ) {
			cmd.upmove = 127;
		}
		return;
	}
	switch ( fightMove ) {
		case FIGHT_MOVE_STAND: {
			if ( newMove && fightMoveTime != -1 ) {
				fightMove = FIGHT_MOVE_NONE;
			} else if ( newMove ) {
				fightMoveTime = gameLocal.time + 3000;
			}
			break;
		}
		case FIGHT_MOVE_CROUCH: {
			if ( !CanShootFrom( player, enemy, pm_crouchviewheight.GetFloat() ) ) {
				fightMoveFails++;
			} else {
				fightMoveFails = 0;
			}
			if ( fightMoveFails > 300 || ( !sniper && dist < 1500.0f && player->lastDmgTime + 5000 > gameLocal.time ) ) {
				fightMove = FIGHT_MOVE_NONE;
				break;
			}
			if ( newMove ) {
				fightMoveDir = reloading ? randomDir : gameLocal.random.RandomInt( 3 ) - 1;
				fightMoveTime = gameLocal.time + ( reloading ? 5000 : 3000 );
			}
			cmd.upmove = -127;
			if ( sniper || fightMoveDir == 0 ) {
				break;
			}
			if ( CanWalk( player, right * fightMoveDir, 100.0f ) ) {
				cmd.rightmove = 127 * fightMoveDir;
			} else {
				fightMove = FIGHT_MOVE_NONE;
			}
			break;
		}
		case FIGHT_MOVE_RUSH: {
			if ( sniper ) {
				fightMove = FIGHT_MOVE_NONE;
			} else if ( dist > ( rocket ? 500.0f : 300.0f ) ) {
				ChaseEnemy( player, enemy, cmd );
				if ( gameLocal.random.RandomInt( 100 ) > 80 && jump ) {
					cmd.upmove = 127;
				}
			}
			break;
		}
		case FIGHT_MOVE_JUMP: {
			if ( fightMoveFails > 20 ) {
				fightMove = FIGHT_MOVE_NONE;
				break;
			}
			if ( newMove ) {
				fightMoveDir = randomDir;
				fightMoveTime = gameLocal.time + 1700;
			}
			if ( dist <= ( rocket ? 900.0f : 500.0f ) || !CanWalk( player, right * fightMoveDir, 150.0f ) ) {
				fightMoveTime = 1;
				fightMoveFails++;
				break;
			}
			ChaseEnemy( player, enemy, cmd );
			cmd.rightmove = 127 * fightMoveDir;
			if ( jump ) {
				cmd.upmove = 127;
			}
			break;
		}
		case FIGHT_MOVE_WEAVE: {
			if ( newMove ) {
				fightMoveDir = fightMoveDir == 0 ? randomDir : -fightMoveDir;
				fightMoveTime = gameLocal.time + 700;
			}
			if ( dist > ( rocket ? 2500.0f : 1500.0f ) || !CanWalk( player, right * fightMoveDir, 150.0f ) ) {
				fightMove = FIGHT_MOVE_NONE;
				break;
			}
			cmd.rightmove = 127 * fightMoveDir;
			break;
		}
		case FIGHT_MOVE_SIDE: {
			if ( newMove && fightMoveTime != -1 ) {
				fightMove = FIGHT_MOVE_NONE;
				break;
			}
			if ( newMove ) {
				fightMoveDir = randomDir;
				fightMoveTime = gameLocal.time + 5000;
			}
			if ( !CanWalk( player, right * fightMoveDir, 50.0f ) ) {
				fightMove = FIGHT_MOVE_NONE;
				break;
			}
			cmd.rightmove = 127 * fightMoveDir;
			if ( gameLocal.random.RandomInt( 100 ) > 60 && jump ) {
				cmd.upmove = 127;
			}
			break;
		}
		case FIGHT_MOVE_CIRCLE: {
			if ( newMove ) {
				fightMoveDir = randomDir;
				fightMoveTime = gameLocal.time + 15000;
			}
			if ( dist > 700.0f || !CanWalk( player, right * fightMoveDir, 100.0f ) ) {
				fightMove = FIGHT_MOVE_NONE;
				break;
			}
			cmd.rightmove = 127 * fightMoveDir;
			break;
		}
	}
}

bool etqwBotBrain::UseToolOn( idPlayer* player, idEntity* target, usercmd_t& cmd ) {
	idVec3 aimPoint = target->GetPhysics()->GetAbsBounds().GetCenter();
	Etqw_PlayerUpdateCrosshair( player );
	idEntity* inSight = player->etqwCrosshairEntity.GetEntity();
	bool onTarget = inSight != NULL && ( inSight == target || inSight->GetBindMaster() == target ) && player->etqwCrosshairDistance < 72.0f;
	if ( !onTarget ) {
		MoveTo( player, aimPoint, 24.0f, cmd );
	}
	Aim( player, aimPoint, cmd );
	SelectWeapon( player, ETQW_BOT_SLOT_TOOL, cmd );
	if ( onTarget && player->EtqwCurrentWeapon() == ETQW_BOT_SLOT_TOOL ) {
		cmd.buttons |= BUTTON_ATTACK;
	}
	return onTarget;
}

static int FindWeaponSlot( const idPlayer* player, const char* text ) {
	for ( int i = 0; i < MAX_WEAPONS; i++ ) {
		const char* def = player->spawnArgs.GetString( va( "def_weapon%d", i ) );
		if ( def[ 0 ] != '\0' && idStr::FindText( def, text, false ) >= 0 ) {
			return i;
		}
	}
	return -1;
}

static int DeployClassMask( const idPlayer* player ) {
	const char* playerClass = player->spawnArgs.GetString( "etqw_class" );
	if ( idStr::Icmp( playerClass, "fieldops" ) == 0 || idStr::Icmp( playerClass, "oppressor" ) == 0 ) {
		return ETQW_BOT_DEPLOY_ARTILLERY | ETQW_BOT_DEPLOY_ROCKET_ARTILLERY | ETQW_BOT_DEPLOY_NUKE;
	}
	if ( IsEngineer( player ) ) {
		return ETQW_BOT_DEPLOY_APT | ETQW_BOT_DEPLOY_AVT | ETQW_BOT_DEPLOY_AIT;
	}
	if ( idStr::Icmp( playerClass, "covertops" ) == 0 || idStr::Icmp( playerClass, "infiltrator" ) == 0 ) {
		return ETQW_BOT_DEPLOY_RADAR;
	}
	return 0;
}

static const char* DeployObjectName( int team, int type ) {
	static const char* names[ 7 ][ 2 ] = {
		{ "deployobject_artillery", "deployobject_railhowitzer" },
		{ "deployobject_rockets", "deployobject_plasmamortar" },
		{ "deployobject_ssm", "deployobject_ssg" },
		{ "deployobject_antipersonnel_gdf", "deployobject_antipersonnel_strogg" },
		{ "deployobject_antiarmour_gdf", "deployobject_antiarmour_strogg" },
		{ "deployobject_radar", "deployobject_psi" },
		{ "deployobject_amt_gdf", "deployobject_shield_generator" }
	};
	for ( int i = 0; i < 7; i++ ) {
		if ( type == ( 1 << i ) ) {
			return names[ i ][ team ];
		}
	}
	return NULL;
}

static bool TeamDeployableNear( const idPlayer* player, const idVec3& point, float range ) {
	etqwTeamInfo* team = player->etqwGameTeam;
	if ( team == NULL ) {
		return false;
	}
	for ( int i = 0; i < team->deployables.Num(); i++ ) {
		idEntity* deployable = team->deployables[ i ].GetEntity();
		if ( deployable != NULL && ( deployable->GetPhysics()->GetOrigin() - point ).LengthSqr() < range * range ) {
			return true;
		}
	}
	return false;
}

static bool TeamMineNear( int team, const idVec3& point, float range ) {
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* owner = gameLocal.entities[ i ];
		if ( owner == NULL || !owner->IsType( idPlayer::Type ) || TeamIndex( static_cast< idPlayer* >( owner ) ) != team ) {
			continue;
		}
		for ( int j = 0; j < ETQW_BOT_MAX_MINES; j++ ) {
			idEntity* mine = etqwBotWorldState.clients[ i ].landMines[ j ].GetEntity();
			if ( mine != NULL && ( mine->GetPhysics()->GetOrigin() - point ).LengthSqr() < range * range ) {
				return true;
			}
		}
	}
	return false;
}

static int FindWeaponSlot( const idPlayer* player, const char* text );

static int NearestTeamAction( int team, int goalType, const idVec3& origin, float range ) {
	int best = -1;
	float bestDist = Square( range );
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		const etqwBotAction_t& action = etqwBotWorldState.actions[ i ];
		int goal = team == 0 ? action.humanGoal : action.stroggGoal;
		if ( !action.active || goal != goalType ) {
			continue;
		}
		float dist = ( action.origin - origin ).LengthSqr();
		if ( dist < bestDist ) {
			bestDist = dist;
			best = i;
		}
	}
	return best;
}

bool etqwBotBrain::CovertTasks( idPlayer* player, usercmd_t& cmd ) {
	const char* playerClass = player->spawnArgs.GetString( "etqw_class" );
	bool gdfCovert = idStr::Icmp( playerClass, "covertops" ) == 0;
	bool infiltrator = idStr::Icmp( playerClass, "infiltrator" ) == 0;
	if ( ( !gdfCovert && !infiltrator ) || player->GetBindMaster() != NULL || Etqw_PlayerIsDisguised( player ) ) {
		return false;
	}
	int team = TeamIndex( player );
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	const etqwBotClientState_t& self = etqwBotWorldState.clients[ player->entityNumber ];
	idEntity* tool = self.covertTool.GetEntity();

	if ( infiltrator && tool != NULL && FindWeaponSlot( player, "hive" ) >= 0 ) {
		int target = NearestTeamAction( team, ETQW_BOT_ACTION_FLYER_HIVE_TARGET, tool->GetPhysics()->GetOrigin(), idMath::INFINITY );
		if ( target >= 0 ) {
			const etqwBotAction_t& action = etqwBotWorldState.actions[ target ];
			idVec3 toTarget = action.origin - tool->GetPhysics()->GetOrigin();
			bool reached = action.hasBBox ? action.actionBBox.ContainsPoint( tool->GetPhysics()->GetOrigin() ) : toTarget.LengthSqr() < Square( Max( 64.0f, action.radius ) );
			idAngles view = toTarget.ToAngles();
			const idAngles& delta = player->GetDeltaViewAngles();
			cmd.angles[ YAW ] = ANGLE2SHORT( idMath::AngleNormalize180( view.yaw - delta.yaw ) );
			cmd.angles[ PITCH ] = ANGLE2SHORT( idMath::AngleNormalize180( view.pitch - delta.pitch ) );
			cmd.forwardmove = 127;
			if ( reached || gameLocal.time > covertEndTime ) {
				cmd.buttons |= BUTTON_ATTACK;
			}
			state = "fly flyer hive";
			return true;
		}
	}

	if ( infiltrator && self.hasTeleporterInWorld && goalAction >= 0 ) {
		idEntity* beacon = NULL;
		const idList< idEntityPtr< idEntity > >& teleporters = CachedEntities( botTeleporterCache, NULL, "classname", "projectile_teleporter", false );
		for ( int i = 0; i < teleporters.Num(); i++ ) {
			idEntity* ent = teleporters[ i ].GetEntity();
			if ( ent != NULL && ent->GetPhysics()->GetClipModel() != NULL ) {
				idEntity* owner = ent->GetPhysics()->GetClipModel()->GetOwner();
				if ( owner == player || owner == NULL ) {
					beacon = ent;
					break;
				}
			}
		}
		const idVec3& goal = etqwBotWorldState.actions[ goalAction ].origin;
		int slot = FindWeaponSlot( player, "teleporter" );
		if ( beacon != NULL && slot >= 0 && ( goal - beacon->GetPhysics()->GetOrigin() ).LengthSqr() + Square( 1500.0f ) < ( goal - origin ).LengthSqr() ) {
			SelectWeapon( player, slot, cmd );
			if ( player->EtqwCurrentWeapon() == slot ) {
				cmd.buttons |= BUTTON_ATTACK;
			}
			state = "teleport";
			return true;
		}
	}

	if ( covertAction < 0 ) {
		if ( gameLocal.time < covertNextTime || ( goalAction >= 0 && CanUseGoal( player, goalAction ) ) ) {
			return false;
		}
		if ( gdfCovert && tool == NULL && FindWeaponSlot( player, "third" ) >= 0 ) {
			covertAction = NearestTeamAction( team, ETQW_BOT_ACTION_THIRDEYE_HINT, origin, 3000.0f );
		}
		if ( infiltrator && covertAction < 0 && !self.hasTeleporterInWorld && FindWeaponSlot( player, "teleporter" ) >= 0 ) {
			covertAction = NearestTeamAction( team, ETQW_BOT_ACTION_TELEPORTER_HINT, origin, 3000.0f );
		}
		if ( infiltrator && covertAction < 0 && tool == NULL && FindWeaponSlot( player, "hive" ) >= 0 ) {
			covertAction = NearestTeamAction( team, ETQW_BOT_ACTION_FLYER_HIVE_LAUNCH, origin, 3000.0f );
			if ( covertAction < 0 ) {
				covertAction = NearestTeamAction( team, ETQW_BOT_ACTION_FLYER_HIVE_HINT, origin, 3000.0f );
			}
		}
		if ( covertAction < 0 ) {
			covertNextTime = gameLocal.time + 5000;
			return false;
		}
		covertEndTime = gameLocal.time + 60000;
		covertFireTime = 0;
	}
	const etqwBotAction_t& action = etqwBotWorldState.actions[ covertAction ];
	int goal = team == 0 ? action.humanGoal : action.stroggGoal;
	if ( !action.active || gameLocal.time > covertEndTime || ( goal == ETQW_BOT_ACTION_THIRDEYE_HINT && tool != NULL ) || ( goal == ETQW_BOT_ACTION_TELEPORTER_HINT && self.hasTeleporterInWorld ) ) {
		covertAction = -1;
		covertNextTime = gameLocal.time + 30000;
		return false;
	}
	if ( ( goal == ETQW_BOT_ACTION_FLYER_HIVE_LAUNCH || goal == ETQW_BOT_ACTION_FLYER_HIVE_HINT ) && tool != NULL ) {
		covertAction = -1;
		covertNextTime = gameLocal.time + 30000;
		covertEndTime = gameLocal.time + 15000;
		return true;
	}
	if ( !MoveTo( player, action.origin, Max( 64.0f, Min( action.radius, 150.0f ) ), cmd ) ) {
		state = "go covert hint";
		SelectWeapon( player, ETQW_BOT_SLOT_MAIN, cmd );
		return true;
	}
	const char* toolName = goal == ETQW_BOT_ACTION_THIRDEYE_HINT ? "third" : ( goal == ETQW_BOT_ACTION_TELEPORTER_HINT ? "teleporter" : "hive" );
	int slot = FindWeaponSlot( player, toolName );
	idVec3 aimPoint = action.hasBBox ? action.actionBBox.GetCenter() : action.origin + player->viewAngles.ToForward() * 128.0f;
	if ( goal == ETQW_BOT_ACTION_FLYER_HIVE_LAUNCH ) {
		int target = NearestTeamAction( team, ETQW_BOT_ACTION_FLYER_HIVE_TARGET, action.origin, idMath::INFINITY );
		if ( target >= 0 ) {
			aimPoint = etqwBotWorldState.actions[ target ].origin;
		}
	}
	Aim( player, aimPoint, cmd );
	SelectWeapon( player, slot, cmd );
	if ( covertFireTime == 0 ) {
		covertFireTime = gameLocal.time + 1000;
	}
	if ( player->EtqwCurrentWeapon() == slot && gameLocal.time >= covertFireTime ) {
		cmd.buttons |= BUTTON_ATTACK;
	}
	state = va( "use %s", toolName );
	return true;
}

static const float ETQW_BOT_SPAWNHOST_RANGE = 1500.0f;
static const float ETQW_BOT_SPAWNHOST_RELEVANT_DIST = 6000.0f;
static const int ETQW_BOT_SPAWNHOST_TIME = 9000;

enum {
	SPAWNHOST_NONE,
	SPAWNHOST_CREATE,
	SPAWNHOST_GRAB,
	SPAWNHOST_DESTROY
};

static bool SpawnHostTracked( idEntity* ent ) {
	for ( int i = 0; i < ETQW_BOT_MAX_SPAWNHOSTS; i++ ) {
		if ( etqwBotWorldState.spawnHosts[ i ].GetEntity() == ent ) {
			return true;
		}
	}
	return false;
}

static bool SpawnHostUsed( idEntity* host ) {
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		if ( Etqw_GetPlayerSpawnPoint( i ) == host ) {
			return true;
		}
	}
	return false;
}

bool etqwBotBrain::SpawnHostTasks( idPlayer* player, usercmd_t& cmd ) {
	if ( player->GetBindMaster() != NULL ) {
		return false;
	}
	int team = TeamIndex( player );
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	bool critical = goalAction >= 0 && CanUseGoal( player, goalAction );
	idEntity* target = spawnHostTarget.GetEntity();
	if ( target != NULL && gameLocal.time >= spawnHostEndTime ) {
		target = NULL;
	}
	if ( spawnHostMode == SPAWNHOST_CREATE && target != NULL && SpawnHostTracked( target ) ) {
		target = NULL;
	}
	if ( spawnHostMode == SPAWNHOST_GRAB && target != NULL && ( Etqw_GetPlayerSpawnPoint( player->entityNumber ) == target || !SpawnHostTracked( target ) ) ) {
		target = NULL;
	}
	if ( spawnHostMode == SPAWNHOST_DESTROY && target != NULL && !SpawnHostTracked( target ) ) {
		target = NULL;
	}
	if ( target == NULL ) {
		spawnHostTarget = NULL;
		spawnHostMode = SPAWNHOST_NONE;
		if ( critical ) {
			return false;
		}
		const char* playerClass = player->spawnArgs.GetString( "etqw_class" );
		float bestDist = Square( ETQW_BOT_SPAWNHOST_RANGE );
		if ( team == 1 && idStr::Icmp( playerClass, "technician" ) == 0 ) {
			float createDist = Square( 1000.0f );
			const idList< idEntityPtr< idEntity > >& bodies = CachedEntities( botBodyCache, &etqwPlayerBody::Type, NULL, NULL, false );
			for ( int i = 0; i < bodies.Num(); i++ ) {
				idEntity* ent = bodies[ i ].GetEntity();
				if ( ent == NULL || ent->IsHidden() || SpawnHostTracked( ent ) ) {
					continue;
				}
				const etqwPlayerBody* body = static_cast< const etqwPlayerBody* >( ent );
				if ( body->GetTeam() == NULL || body->GetTeam() == player->etqwGameTeam ) {
					continue;
				}
				float dist = ( ent->GetPhysics()->GetOrigin() - origin ).LengthSqr();
				if ( dist < createDist ) {
					createDist = dist;
					target = ent;
					spawnHostMode = SPAWNHOST_CREATE;
				}
			}
		}
		if ( target == NULL && team == 1 && Etqw_GetPlayerSpawnPoint( player->entityNumber ) == NULL ) {
			int primary = etqwBotWorldState.goals.primaryAction[ 1 ];
			for ( int i = 0; i < ETQW_BOT_MAX_SPAWNHOSTS; i++ ) {
				idEntity* host = etqwBotWorldState.spawnHosts[ i ].GetEntity();
				if ( host == NULL || host->etqwGameTeam != player->etqwGameTeam || SpawnHostUsed( host ) ) {
					continue;
				}
				if ( primary >= 0 && primary < etqwBotWorldState.actions.Num() && ( host->GetPhysics()->GetOrigin() - etqwBotWorldState.actions[ primary ].origin ).LengthSqr() > Square( ETQW_BOT_SPAWNHOST_RELEVANT_DIST ) ) {
					continue;
				}
				float dist = ( host->GetPhysics()->GetOrigin() - origin ).LengthSqr();
				if ( dist < bestDist ) {
					bestDist = dist;
					target = host;
					spawnHostMode = SPAWNHOST_GRAB;
				}
			}
		}
		if ( target == NULL && team == 0 ) {
			for ( int i = 0; i < ETQW_BOT_MAX_SPAWNHOSTS; i++ ) {
				idEntity* host = etqwBotWorldState.spawnHosts[ i ].GetEntity();
				if ( host == NULL || host->etqwGameTeam == player->etqwGameTeam ) {
					continue;
				}
				float dist = ( host->GetPhysics()->GetOrigin() - origin ).LengthSqr();
				if ( dist < bestDist ) {
					bestDist = dist;
					target = host;
					spawnHostMode = SPAWNHOST_DESTROY;
				}
			}
		}
		if ( target == NULL ) {
			return false;
		}
		spawnHostTarget = target;
		spawnHostEndTime = gameLocal.time + ETQW_BOT_SPAWNHOST_TIME;
	}
	if ( spawnHostMode == SPAWNHOST_CREATE ) {
		state = UseToolOn( player, target, cmd ) ? "create spawn host" : "approach corpse";
		return true;
	}
	idVec3 hostOrigin = target->GetPhysics()->GetAbsBounds().GetCenter();
	if ( ( hostOrigin - origin ).LengthSqr() > Square( 65.0f ) ) {
		MoveTo( player, hostOrigin, 48.0f, cmd );
		state = spawnHostMode == SPAWNHOST_GRAB ? "go grab spawn host" : "go destroy spawn host";
		return true;
	}
	Aim( player, hostOrigin, cmd );
	PressUse( cmd );
	state = spawnHostMode == SPAWNHOST_GRAB ? "grab spawn host" : "destroy spawn host";
	return true;
}

static bool ReviveClaimed( const idPlayer* player, const idEntity* target ) {
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		if ( i != player->entityNumber && Etqw_BotReviveTarget( i ) == target ) {
			return true;
		}
	}
	return false;
}

void etqwBotBrain::UpdateReviveTarget( idPlayer* player ) {
	idEntity* target = reviveTarget.GetEntity();
	if ( target != NULL && gameLocal.time >= reviveEndTime ) {
		reviveIgnore = target;
		reviveIgnoreTime = gameLocal.time + ETQW_BOT_MEDIC_IGNORE_TIME;
		target = NULL;
	}
	if ( target != NULL ) {
		idPlayer* mate = static_cast< idPlayer* >( target );
		if ( mate->health > 0 || mate->IsInLimbo() || mate->spectating ) {
			target = NULL;
		}
	}
	if ( target != NULL ) {
		return;
	}
	reviveTarget = NULL;
	reviveReached = false;
	if ( player->GetBindMaster() != NULL || !IsMedic( player ) ) {
		return;
	}
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	float closest = idMath::INFINITY;
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idPlayer* mate = static_cast< idPlayer* >( ent );
		if ( mate->health > 0 || mate->IsInLimbo() || mate->spectating || TeamIndex( mate ) != TeamIndex( player ) ) {
			continue;
		}
		if ( reviveIgnore.GetEntity() == mate && gameLocal.time < reviveIgnoreTime ) {
			continue;
		}
		if ( ReviveClaimed( player, mate ) || mate->GetPhysics()->GetLinearVelocity().ToVec2().LengthSqr() > 0.0f ) {
			continue;
		}
		float dist = ( mate->GetPhysics()->GetOrigin() - origin ).LengthSqr();
		if ( dist > Square( ETQW_BOT_MEDIC_RANGE ) ) {
			continue;
		}
		int mateGoal = FindGoal( mate );
		if ( mateGoal >= 0 && CanUseGoal( mate, mateGoal ) && ( etqwBotWorldState.actions[ mateGoal ].origin - mate->GetPhysics()->GetOrigin() ).LengthSqr() < Square( 2500.0f ) ) {
			dist -= Square( 500.0f );
			if ( dist < 0.0f ) {
				dist = 1.0f;
			}
		} else if ( IsMedic( mate ) ) {
			dist -= Square( 500.0f );
			if ( dist < 0.0f ) {
				dist = 5.0f;
			}
		}
		if ( dist < closest ) {
			closest = dist;
			target = mate;
		}
	}
	if ( target != NULL ) {
		reviveTarget = target;
		reviveEndTime = gameLocal.time + ETQW_BOT_REVIVE_TIME;
	}
}

bool etqwBotBrain::ReviveTasks( idPlayer* player, usercmd_t& cmd ) {
	idEntity* target = reviveTarget.GetEntity();
	if ( target == NULL ) {
		return false;
	}
	idPlayer* body = static_cast< idPlayer* >( target );
	idClipModel* combat = body->GetCombatModel();
	idVec3 bodyOrigin = combat != NULL ? combat->GetAbsBounds().GetCenter() : body->GetPhysics()->GetOrigin();
	if ( ( bodyOrigin - player->GetPhysics()->GetOrigin() ).LengthSqr() < Square( ETQW_BOT_REVIVE_TOOL_DIST ) ) {
		SelectWeapon( player, ETQW_BOT_SLOT_TOOL, cmd );
	}
	if ( !MoveTo( player, bodyOrigin, ETQW_BOT_REVIVE_DIST, cmd ) ) {
		state = "go revive";
		return true;
	}
	if ( !reviveReached ) {
		reviveReached = true;
		reviveEndTime = gameLocal.time + ETQW_BOT_REVIVE_REACHED_TIME;
	}
	if ( bodyOrigin.z - player->GetPhysics()->GetOrigin().z <= 60.0f ) {
		cmd.upmove = -127;
	}
	Aim( player, bodyOrigin, cmd );
	if ( player->EtqwCurrentWeapon() == ETQW_BOT_SLOT_TOOL ) {
		cmd.buttons |= BUTTON_ATTACK;
	}
	state = "revive";
	return true;
}

bool etqwBotBrain::ClassTasks( idPlayer* player, usercmd_t& cmd ) {
	if ( player->GetBindMaster() != NULL ) {
		return false;
	}
	int team = TeamIndex( player );
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	bool critical = goalAction >= 0 && CanUseGoal( player, goalAction );
	if ( IsEngineer( player ) ) {
		idEntity* mine = mineTarget.GetEntity();
		if ( mine != NULL && gameLocal.time >= mineEndTime ) {
			mineTarget = NULL;
			mine = NULL;
		}
		if ( mine == NULL ) {
			float bestDist = 1000.0f * 1000.0f;
			for ( int i = 0; i < gameLocal.numClients; i++ ) {
				idEntity* owner = gameLocal.entities[ i ];
				if ( owner == NULL || !owner->IsType( idPlayer::Type ) || TeamIndex( static_cast< idPlayer* >( owner ) ) == team ) {
					continue;
				}
				const etqwBotClientState_t& client = etqwBotWorldState.clients[ i ];
				for ( int j = 0; j < ETQW_BOT_MAX_MINES; j++ ) {
					idEntity* enemyMine = client.landMines[ j ].GetEntity();
					if ( enemyMine == NULL || !client.landMineArmed[ j ] || !client.landMineSpotted[ j ] ) {
						continue;
					}
					float dist = ( enemyMine->GetPhysics()->GetOrigin() - origin ).LengthSqr();
					if ( dist < bestDist && DangerVisible( player, enemyMine->GetPhysics()->GetOrigin() + idVec3( 0.0f, 0.0f, 8.0f ), enemyMine->entityNumber ) ) {
						bestDist = dist;
						mine = enemyMine;
					}
				}
			}
			if ( mine != NULL ) {
				mineTarget = mine;
				mineEndTime = gameLocal.time + 20000;
			}
		}
		if ( mine != NULL ) {
			state = UseToolOn( player, mine, cmd ) ? "defuse mine" : "approach mine";
			return true;
		}
		const etqwBotClientState_t& self = etqwBotWorldState.clients[ player->entityNumber ];
		for ( int j = 0; j < ETQW_BOT_MAX_MINES; j++ ) {
			idEntity* ownMine = self.landMines[ j ].GetEntity();
			if ( ownMine != NULL && !self.landMineArmed[ j ] && ( ownMine->GetPhysics()->GetOrigin() - origin ).LengthSqr() < 300.0f * 300.0f ) {
				state = UseToolOn( player, ownMine, cmd ) ? "arm mine" : "approach own mine";
				return true;
			}
		}
		int mineSlot = FindWeaponSlot( player, "landmine" );
		bool mayPlant = mineSlot >= 0 && ( !critical || etqwBotWorldState.goals.minePlantIsPriority[ team ] );
		if ( mineAction >= 0 && ( gameLocal.time >= mineActionEndTime || !mayPlant ) ) {
			mineIgnoreAction = mineAction;
			mineIgnoreTime = gameLocal.time + 30000;
			mineAction = -1;
		}
		if ( mayPlant && mineAction < 0 ) {
			int numMines = 0;
			for ( int j = 0; j < ETQW_BOT_MAX_MINES; j++ ) {
				if ( self.landMines[ j ].GetEntity() != NULL ) {
					numMines++;
				}
			}
			float bestDist = 2500.0f * 2500.0f;
			for ( int i = 0; i < etqwBotWorldState.actions.Num() && numMines < ETQW_BOT_MAX_MINES; i++ ) {
				const etqwBotAction_t& action = etqwBotWorldState.actions[ i ];
				int goal = team == 0 ? action.humanGoal : action.stroggGoal;
				if ( action.baseActionType != ETQW_BOT_BASE_ACTION || !action.active || ( goal != ETQW_BOT_ACTION_LANDMINE && goal != ETQW_BOT_ACTION_DEFENSE_MINE ) ) {
					continue;
				}
				if ( i == mineIgnoreAction && gameLocal.time < mineIgnoreTime ) {
					continue;
				}
				float dist = ( action.origin - origin ).LengthSqr();
				if ( dist < bestDist && !TeamMineNear( team, action.origin, 256.0f ) ) {
					bestDist = dist;
					mineAction = i;
				}
			}
			if ( mineAction >= 0 ) {
				mineActionEndTime = gameLocal.time + 30000;
			}
		}
		if ( mineAction >= 0 ) {
			const idVec3& spot = etqwBotWorldState.actions[ mineAction ].origin;
			if ( TeamMineNear( team, spot, 256.0f ) ) {
				mineAction = -1;
			} else if ( !MoveTo( player, spot, 64.0f, cmd ) ) {
				state = "go plant mine";
				SelectWeapon( player, ETQW_BOT_SLOT_MAIN, cmd );
				return true;
			} else {
				state = "plant mine";
				idVec3 forward = player->viewAngles.ToForward();
				forward.z = 0.0f;
				forward.Normalize();
				Aim( player, origin + forward * 48.0f, cmd );
				SelectWeapon( player, mineSlot, cmd );
				if ( player->EtqwCurrentWeapon() == mineSlot ) {
					cmd.buttons |= BUTTON_ATTACK;
				}
				return true;
			}
		}
	}
	int classMask = DeployClassMask( player );
	if ( classMask == 0 || gameLocal.time < deployDelayTime || Etqw_BotOwnedDeployable( player ) != NULL ) {
		return false;
	}
	int best = -1;
	float bestDist = 3000.0f * 3000.0f;
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		const etqwBotAction_t& action = etqwBotWorldState.actions[ i ];
		int goal = team == 0 ? action.humanGoal : action.stroggGoal;
		if ( action.baseActionType != ETQW_BOT_BASE_ACTION || !action.active || ( goal != ETQW_BOT_ACTION_DROP_DEPLOYABLE && goal != ETQW_BOT_ACTION_DROP_PRIORITY_DEPLOYABLE ) ) {
			continue;
		}
		if ( ( action.deployableType & classMask ) == 0 || ( critical && goal != ETQW_BOT_ACTION_DROP_PRIORITY_DEPLOYABLE ) ) {
			continue;
		}
		float dist = ( action.origin - origin ).LengthSqr();
		if ( dist < bestDist && !TeamDeployableNear( player, action.origin, 512.0f ) ) {
			bestDist = dist;
			best = i;
		}
	}
	if ( best < 0 ) {
		return false;
	}
	const etqwBotAction_t& action = etqwBotWorldState.actions[ best ];
	if ( !MoveTo( player, action.origin, Max( 128.0f, action.radius ), cmd ) ) {
		state = "go deploy";
		SelectWeapon( player, ETQW_BOT_SLOT_MAIN, cmd );
		return true;
	}
	int types = action.deployableType & classMask;
	int type = types & -types;
	const char* name = DeployObjectName( team, type );
	idVec3 dir = origin - action.origin;
	if ( name != NULL && Etqw_BotRequestDeployment( player, name, action.origin, dir.ToYaw() ) ) {
		deployDelayTime = gameLocal.time + ETQW_BOT_DEPLOY_DELAY;
		state = va( "deploy %s", name );
	} else {
		deployDelayTime = gameLocal.time + 10000;
		state = "deploy failed";
	}
	return true;
}

static int VehicleNodeFlags( const idEntity* vehicle ) {
	const char* classname = vehicle->spawnArgs.GetString( "classname" );
	if ( idStr::Icmp( classname, "vehicle_husky" ) == 0 ) {
		return ETQW_BOT_NODE_PERSONAL | ETQW_BOT_NODE_GROUND;
	}
	if ( idStr::Icmp( classname, "vehicle_trojan" ) == 0 ) {
		return ETQW_BOT_NODE_GROUND | ETQW_BOT_NODE_WATER;
	}
	if ( idStr::Icmp( classname, "vehicle_badger" ) == 0 || idStr::Icmp( classname, "vehicle_titan" ) == 0 || idStr::Icmp( classname, "vehicle_hog" ) == 0 || idStr::Icmp( classname, "vehicle_desecrator" ) == 0 ) {
		return ETQW_BOT_NODE_GROUND;
	}
	return 0;
}

static int VehicleTeam( const etqwVehicle* vehicle ) {
	const char* team = vehicle->GetTeam();
	if ( idStr::Icmp( team, "strogg" ) == 0 ) {
		return 1;
	}
	if ( idStr::Icmp( team, "gdf" ) == 0 ) {
		return 0;
	}
	return -1;
}

static bool VehicleHasFreeSeat( const etqwVehicle* vehicle ) {
	for ( int i = 1; i < vehicle->GetNumPositions(); i++ ) {
		if ( vehicle->GetPositionPlayer( i ) == NULL ) {
			return true;
		}
	}
	return false;
}

void etqwBotBrain::PressUse( usercmd_t& cmd ) {
	if ( gameLocal.time > lastImpulseTime + 1500 ) {
		lastImpulseTime = gameLocal.time;
		impulseToggle = !impulseToggle;
		cmd.impulse = IMPULSE_40;
	}
}

void etqwBotBrain::CheckObstacleDecay( idPlayer* player, const idVec3& origin ) {
	if ( pathIndex < 0 || pathIndex >= path.Num() ) {
		return;
	}
	idVec3 dir = path[ pathIndex ] - origin;
	dir.z = 0.0f;
	float length = dir.Normalize();
	if ( length < 1.0f ) {
		return;
	}
	dir *= Min( length, ETQW_BOT_OBSTACLE_SEEK_DIST );
	float half = player->GetPhysics()->GetBounds()[ 1 ].x;
	etqwVehicle* first = NULL;
	float firstScale = idMath::INFINITY;
	const idList< idEntityPtr< idEntity > >& vehicles = CachedEntities( botVehicleCache, &etqwVehicle::Type, NULL, NULL, false );
	for ( int i = 0; i < vehicles.Num(); i++ ) {
		idEntity* ent = vehicles[ i ].GetEntity();
		if ( ent == NULL || ent == vehicleTarget.GetEntity() ) {
			continue;
		}
		if ( ( ent->GetPhysics()->GetOrigin() - origin ).LengthSqr() > ETQW_BOT_OBSTACLE_CULL_DIST * ETQW_BOT_OBSTACLE_CULL_DIST ) {
			continue;
		}
		idBounds bounds = ent->GetPhysics()->GetAbsBounds().Expand( half );
		idVec3 start( origin.x, origin.y, bounds.GetCenter().z );
		float scale;
		if ( !bounds.RayIntersection( start, dir, scale ) || scale > 1.0f || scale >= firstScale ) {
			continue;
		}
		first = static_cast< etqwVehicle* >( ent );
		firstScale = scale;
	}
	if ( first != NULL ) {
		DecayBlockingVehicle( player, first );
	}
}

void etqwBotBrain::DecayBlockingVehicle( idPlayer* player, etqwVehicle* vehicle ) {
	if ( !bot_allowObstacleDecay.GetBool() || vehicle->IsDecaying() || !vehicle->IsEmpty() || vehicle->GetLastOccupant() == NULL || idStr::Icmp( vehicle->spawnArgs.GetString( "classname" ), "vehicle_mcp" ) == 0 ) {
		return;
	}
	if ( vehicle->GetPhysics()->GetLinearVelocity().LengthSqr() > ETQW_BOT_WALKING_SPEED * ETQW_BOT_WALKING_SPEED ) {
		return;
	}
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	int team = VehicleTeam( vehicle );
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		if ( Etqw_IsBot( i ) ) {
			if ( Etqw_BotWantsVehicle( i, vehicle ) ) {
				return;
			}
			continue;
		}
		idPlayer* other = static_cast< idPlayer* >( ent );
		if ( other->health <= 0 || other->spectating || other->GetBindMaster() != NULL || TeamIndex( other ) != team ) {
			continue;
		}
		if ( ( other->GetPhysics()->GetOrigin() - origin ).LengthSqr() < ETQW_BOT_DECAY_HUMAN_RANGE * ETQW_BOT_DECAY_HUMAN_RANGE ) {
			return;
		}
	}
	if ( decayVehicle.GetEntity() != vehicle ) {
		decayVehicle = vehicle;
		decayVehicleTime = gameLocal.time;
		return;
	}
	if ( gameLocal.time > decayVehicleTime + ETQW_BOT_DECAY_BLOCK_TIME ) {
		gameLocal.Printf( "bot %d decays %s at %.0f %.0f %.0f blocking its path\n", player->entityNumber, vehicle->GetName(), vehicle->GetPhysics()->GetOrigin().x, vehicle->GetPhysics()->GetOrigin().y, vehicle->GetPhysics()->GetOrigin().z );
		vehicle->Decayed();
		decayVehicle = NULL;
	}
}

bool etqwBotBrain::GrabVehicle( idPlayer* player, const idVec3& target, usercmd_t& cmd ) {
	if ( player->GetBindMaster() != NULL || goalAction < 0 || CanUseGoal( player, goalAction ) ) {
		vehicleTarget = NULL;
		return false;
	}
	const idVec3& origin = player->GetPhysics()->GetOrigin();
	if ( ( target - origin ).LengthSqr() < ETQW_BOT_VEHICLE_GRAB_GOAL_DIST * ETQW_BOT_VEHICLE_GRAB_GOAL_DIST ) {
		vehicleTarget = NULL;
		return false;
	}
	int team = TeamIndex( player );
	idEntity* current = vehicleTarget.GetEntity();
	if ( current != NULL && gameLocal.time > vehicleBoardTime ) {
		vehicleGrabDelayTime = gameLocal.time + 60000;
		vehicleTarget = NULL;
		return false;
	}
	if ( current != NULL ) {
		const etqwVehicle* vehicle = static_cast< const etqwVehicle* >( current );
		bool usable = vehicle->health > 0 && ( vehicle->GetDriver() == NULL || ( vehicle->GetDriver()->health > 0 && VehicleHasFreeSeat( vehicle ) ) );
		if ( !usable ) {
			vehicleTarget = NULL;
			current = NULL;
		}
	}
	if ( current == NULL && gameLocal.time < vehicleGrabDelayTime ) {
		return false;
	}
	if ( current == NULL ) {
		float bestDist = ETQW_BOT_VEHICLE_GRAB_RANGE * ETQW_BOT_VEHICLE_GRAB_RANGE;
		const idList< idEntityPtr< idEntity > >& vehicles = CachedEntities( botVehicleCache, &etqwVehicle::Type, NULL, NULL, false );
		for ( int i = 0; i < vehicles.Num(); i++ ) {
			idEntity* ent = vehicles[ i ].GetEntity();
			if ( ent == NULL || ent->health <= 0 || VehicleNodeFlags( ent ) == 0 ) {
				continue;
			}
			const etqwVehicle* vehicle = static_cast< const etqwVehicle* >( ent );
			if ( VehicleTeam( vehicle ) != team ) {
				continue;
			}
			idPlayer* driver = vehicle->GetDriver();
			if ( driver != NULL && ( !VehicleHasFreeSeat( vehicle ) || TeamIndex( driver ) != team ) ) {
				continue;
			}
			if ( driver == NULL && !vehicle->IsEmpty() ) {
				continue;
			}
			float dist = ( ent->GetPhysics()->GetOrigin() - origin ).LengthSqr();
			if ( dist < bestDist ) {
				bestDist = dist;
				current = ent;
			}
		}
		if ( current == NULL ) {
			return false;
		}
		vehicleTarget = current;
		vehicleBoardTime = gameLocal.time + 15000;
	}
	state = "grab vehicle";
	const idBounds& vehicleBounds = current->GetPhysics()->GetAbsBounds();
	if ( vehicleBounds.Expand( 90.0f ).ContainsPoint( player->GetEyePosition() ) ) {
		Aim( player, vehicleBounds.GetCenter(), cmd );
		PressUse( cmd );
	} else {
		MoveTo( player, current->GetPhysics()->GetOrigin(), 32.0f, cmd );
	}
	return true;
}

bool etqwBotBrain::RideVehicle( idPlayer* player, usercmd_t& cmd ) {
	idEntity* master = player->GetBindMaster();
	if ( master == NULL || !master->IsType( etqwVehicle::Type ) || idStr::Icmp( master->spawnArgs.GetString( "classname" ), "vehicle_mcp" ) == 0 ) {
		vehicleNoDriverSince = 0;
		vehicleProgressTime = 0;
		vehicleGoalNode = -1;
		return false;
	}
	etqwVehicle* vehicle = static_cast< etqwVehicle* >( master );
	vehicleTarget = NULL;
	const idVec3& origin = vehicle->GetPhysics()->GetOrigin();
	bool hasGoal = goalAction >= 0 && goalAction < etqwBotWorldState.actions.Num();
	idVec3 target = hasGoal ? etqwBotWorldState.actions[ goalAction ].origin : origin;
	bool nearGoal = !hasGoal || ( target - origin ).LengthSqr() < ETQW_BOT_VEHICLE_LEAVE_GOAL_DIST * ETQW_BOT_VEHICLE_LEAVE_GOAL_DIST;
	if ( vehicle->GetPlayerPosition( player ) != 0 ) {
		idPlayer* driver = vehicle->GetDriver();
		if ( driver == NULL ) {
			if ( vehicleNoDriverSince == 0 ) {
				vehicleNoDriverSince = gameLocal.time;
			}
		} else {
			vehicleNoDriverSince = 0;
		}
		if ( nearGoal || ( vehicleNoDriverSince != 0 && gameLocal.time > vehicleNoDriverSince + 5000 ) ) {
			state = "leave vehicle";
			PressUse( cmd );
			return true;
		}
		idPlayer* enemy = CurrentEnemy( player );
		if ( enemy != NULL ) {
			state = "gunner fight";
			Aim( player, enemy->GetPhysics()->GetAbsBounds().GetCenter(), cmd );
			cmd.buttons |= BUTTON_ATTACK;
		} else {
			state = "gunner";
			Aim( player, player->GetEyePosition() + vehicle->GetPhysics()->GetAxis()[ 0 ] * 512.0f, cmd );
		}
		return true;
	}
	if ( gameLocal.time < surrenderTime ) {
		state = "wait for rider";
		idEntity* rider = surrenderClient >= 0 ? gameLocal.entities[ surrenderClient ] : NULL;
		if ( rider != NULL && vehicle->GetPlayerPosition( static_cast< idPlayer* >( rider ) ) >= 0 ) {
			surrenderTime = 0;
		}
		return true;
	}
	int team = TeamIndex( player );
	if ( VehicleHasFreeSeat( vehicle ) ) {
		for ( int i = 0; i < gameLocal.numClients; i++ ) {
			idEntity* ent = gameLocal.entities[ i ];
			if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) || Etqw_IsBot( i ) ) {
				continue;
			}
			idPlayer* other = static_cast< idPlayer* >( ent );
			const etqwBotClientState_t& client = etqwBotWorldState.clients[ i ];
			if ( TeamIndex( other ) != team || other->GetBindMaster() != NULL || client.pickupRequestTime + 5000 < gameLocal.time ) {
				continue;
			}
			if ( client.pickupTarget.GetEntity() != NULL && client.pickupTarget.GetEntity() != vehicle ) {
				continue;
			}
			if ( ( other->GetPhysics()->GetOrigin() - origin ).LengthSqr() > ETQW_BOT_MAX_RIDE_DIST * ETQW_BOT_MAX_RIDE_DIST ) {
				continue;
			}
			surrenderClient = i;
			surrenderTime = gameLocal.time + 10000;
			state = "wait for rider";
			return true;
		}
	}
	if ( nearGoal ) {
		state = "leave vehicle";
		vehicleGrabDelayTime = gameLocal.time + ETQW_BOT_VEHICLE_IGNORE_TIME;
		if ( hasGoal ) {
			gameLocal.Printf( "bot %d drove %s to %.0f %.0f %.0f for %s and leaves it near the goal\n", player->entityNumber, vehicle->GetEntityDefName(), origin.x, origin.y, origin.z, etqwBotWorldState.actions[ goalAction ].name.c_str() );
		}
		PressUse( cmd );
		return true;
	}
	if ( gameLocal.time > vehicleCheckTime + 1000 ) {
		if ( ( origin - vehicleCheckOrigin ).LengthSqr() < 64.0f * 64.0f ) {
			if ( vehicleStuckSince == 0 ) {
				vehicleStuckSince = gameLocal.time;
			}
		} else {
			vehicleStuckSince = 0;
		}
		vehicleCheckOrigin = origin;
		vehicleCheckTime = gameLocal.time;
	}
	float goalDist = ( target - origin ).Length();
	if ( vehicleProgressTime == 0 || goalDist < vehicleProgressDist - ETQW_BOT_VEHICLE_PROGRESS_DIST ) {
		vehicleProgressTime = gameLocal.time;
		vehicleProgressDist = goalDist;
	}
	if ( gameLocal.time > vehicleProgressTime + ETQW_BOT_VEHICLE_PROGRESS_TIME ) {
		state = "leave slow vehicle";
		vehicleGrabDelayTime = gameLocal.time + 60000;
		PressUse( cmd );
		return true;
	}
	if ( vehicleStuckSince != 0 && gameLocal.time > vehicleStuckSince + ETQW_BOT_VEHICLE_NODE_TIMEOUT ) {
		state = "leave stuck vehicle";
		vehicleGrabDelayTime = gameLocal.time + 60000;
		PressUse( cmd );
		return true;
	}
	if ( vehiclePath.Num() == 0 || gameLocal.time > vehiclePathTime + ETQW_BOT_VEHICLE_NODE_TIMEOUT || ( target - vehiclePathGoal ).LengthSqr() > 512.0f * 512.0f || vehiclePathIndex >= vehiclePath.Num() ) {
		vehiclePathGoal = target;
		vehiclePathTime = gameLocal.time;
		vehiclePathIndex = 0;
		vehicleGoalNode = -1;
		int travelFlags = Etqw_AASTravelFlags( player->spawnArgs.GetString( "etqw_team" ) );
		if ( etqwBotWorldState.NodePath( origin, target, team, VehicleNodeFlags( vehicle ), vehiclePath ) ) {
			vehicleGoalNode = etqwBotWorldState.NearestNode( target, team, VehicleNodeFlags( vehicle ) );
			idList< idVec3 > lead;
			if ( Etqw_AASFindPath( ETQW_AAS_VEHICLE, origin, vehiclePath[ 0 ], travelFlags, lead ) ) {
				lead.RemoveIndex( lead.Num() - 1 );
				lead.Append( vehiclePath );
				vehiclePath = lead;
			}
		} else if ( !Etqw_AASFindPath( ETQW_AAS_VEHICLE, origin, target, travelFlags, vehiclePath ) ) {
			vehiclePath.Clear();
			vehiclePath.Append( target );
		}
	}
	if ( vehicleGoalNode >= 0 ) {
		const etqwBotNode_t& goalNode = etqwBotWorldState.nodes[ vehicleGoalNode ];
		idVec3 toNode = goalNode.origin - origin;
		toNode.z = 0.0f;
		if ( toNode.LengthSqr() < goalNode.radius * goalNode.radius ) {
			state = "leave vehicle at goal node";
			vehicleGrabDelayTime = gameLocal.time + ETQW_BOT_VEHICLE_IGNORE_TIME;
			gameLocal.Printf( "bot %d drove %s to %.0f %.0f %.0f for %s and leaves it at the goal node %d\n", player->entityNumber, vehicle->GetEntityDefName(), origin.x, origin.y, origin.z, etqwBotWorldState.actions[ goalAction ].name.c_str(), vehicleGoalNode );
			PressUse( cmd );
			return true;
		}
	}
	while ( vehiclePathIndex < vehiclePath.Num() - 1 ) {
		idVec3 delta = vehiclePath[ vehiclePathIndex ] - origin;
		float height = idMath::Fabs( delta.z );
		delta.z = 0.0f;
		if ( delta.LengthSqr() > 300.0f * 300.0f || height > 256.0f ) {
			break;
		}
		vehiclePathIndex++;
	}
	idVec3 toWaypoint = vehiclePath[ vehiclePathIndex ] - origin;
	toWaypoint.z = 0.0f;
	float vehicleYaw = vehicle->GetPhysics()->GetAxis()[ 0 ].ToYaw();
	bool blocked = false;
	float heading = ClearHeading( vehicle, toWaypoint.ToYaw(), blocked );
	float turn = idMath::AngleDelta( heading, vehicleYaw );
	cmd.rightmove = static_cast< signed char >( idMath::ClampInt( -127, 127, idMath::Ftoi( -turn * 4.0f ) ) );
	float speed = vehicle->GetPhysics()->GetLinearVelocity().Length();
	bool aheadClear = SweepClear( vehicle, vehicleYaw, Max( 200.0f, speed * 1.5f ) );
	if ( blocked || idMath::Fabs( turn ) > 100.0f ) {
		cmd.forwardmove = 40;
	} else if ( !aheadClear || idMath::Fabs( turn ) > 30.0f ) {
		cmd.forwardmove = speed > 150.0f ? 0 : 60;
	} else {
		cmd.forwardmove = 127;
	}
	if ( vehicleStuckSince != 0 && gameLocal.time > vehicleStuckSince + 2000 ) {
		cmd.forwardmove = -127;
		cmd.rightmove = -cmd.rightmove;
	}
	state = va( "drive vehicle node %d/%d waypoint %.0f %.0f %.0f turn %.0f blocked %d clear %d", vehiclePathIndex, vehiclePath.Num(), vehiclePath[ vehiclePathIndex ].x, vehiclePath[ vehiclePathIndex ].y, vehiclePath[ vehiclePathIndex ].z, turn, blocked ? 1 : 0, aheadClear ? 1 : 0 );
	return true;
}

void etqwBotBrain::ApplySprint( idPlayer* player, usercmd_t& cmd ) const {
	if ( cmd.forwardmove <= 0 || cmd.rightmove >= 64 || cmd.rightmove <= -64 || ( cmd.buttons & BUTTON_ATTACK ) != 0 ) {
		return;
	}
	idEntity* master = player->GetBindMaster();
	if ( master != NULL ) {
		if ( master->IsType( etqwVehicle::Type ) && static_cast< etqwVehicle* >( master )->GetDriver() == player ) {
			cmd.flags |= UCF_SPRINT;
		}
		return;
	}
	idVec3 delta = moveTarget - player->GetPhysics()->GetOrigin();
	delta.z = 0.0f;
	if ( moveTargetValid && delta.LengthSqr() > Square( 500.0f ) ) {
		cmd.flags |= UCF_SPRINT;
	}
}

void etqwBotBrain::Think( idPlayer* player, usercmd_t& cmd ) {
	memset( &cmd, 0, sizeof( cmd ) );
	moveTargetValid = false;
	cmd.buttons = BUTTON_RUN;
	cmd.gameFrame = gameLocal.framenum;
	cmd.gameTime = gameLocal.time;
	const idAngles& delta = player->GetDeltaViewAngles();
	for ( int i = 0; i < 3; i++ ) {
		cmd.angles[ i ] = ANGLE2SHORT( idMath::AngleNormalize180( player->viewAngles[ i ] - delta[ i ] ) );
	}
	if ( player->spectating || player->IsInLimbo() ) {
		state = "limbo";
		cmd.flags = impulseToggle ? UCF_IMPULSE_SEQUENCE : 0;
		return;
	}
	if ( player->IsEtqwDead() ) {
		if ( WantTapOut( player ) ) {
			state = "tap out";
			cmd.upmove = 127;
		} else {
			state = "wait for medic";
			cmd.upmove = -127;
		}
		cmd.flags = impulseToggle ? UCF_IMPULSE_SEQUENCE : 0;
		return;
	}
	idPlayer* enemy = player->GetBindMaster() != NULL ? NULL : CurrentEnemy( player );
	goalAction = FindGoal( player );
	if ( goalAction >= 0 && !NeedsGoal( player, goalAction ) ) {
		goalAction = FindCampGoal( player, enemy, goalAction );
	} else {
		campAction = -1;
	}
	UpdateReviveTarget( player );
	if ( enemy != NULL && reviveTarget.GetEntity() != NULL && player->lastDmgTime + ETQW_BOT_REVIVE_UNDER_ATTACK_TIME < gameLocal.time ) {
		enemy = NULL;
	}
	if ( enemy != NULL && goalAction >= 0 && CanUseGoal( player, goalAction ) ) {
		const idVec3& origin = player->GetPhysics()->GetOrigin();
		bool nearGoal = ( etqwBotWorldState.actions[ goalAction ].origin - origin ).LengthSqr() < 800.0f * 800.0f;
		bool enemyClose = ( enemy->GetPhysics()->GetOrigin() - origin ).LengthSqr() < 300.0f * 300.0f;
		if ( nearGoal && !enemyClose ) {
			enemy = NULL;
		}
	}
	idEntity* mcpEntity = FindUndeployedMCP();
	if ( enemy != NULL && mcpEntity != NULL && ( static_cast< etqwVehicle* >( mcpEntity )->GetDriver() == player || mcpBoardTime + ETQW_BOT_MCP_BOARD_TIME > gameLocal.time ) ) {
		if ( ( enemy->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin() ).LengthSqr() > 300.0f * 300.0f ) {
			enemy = NULL;
		}
	}
	if ( enemy == NULL ) {
		fightMove = FIGHT_MOVE_NONE;
	}
	bool wantProne = false;
	idPhysics_Player* physics = static_cast< idPhysics_Player* >( player->GetPlayerPhysics() );
	bool throwing = ThrowGrenade( player, enemy, cmd );
	if ( !throwing && enemy != NULL ) {
		state = "fight";
		int slot = FightSlot( player, enemy );
		SelectWeapon( player, slot, cmd );
		float enemyDistSqr = ( enemy->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin() ).LengthSqr();
		bool melee = player->EtqwCurrentWeapon() == ETQW_BOT_SLOT_MELEE;
		if ( melee ) {
			state = "melee";
			MoveTo( player, enemy->GetPhysics()->GetOrigin(), 0.0f, cmd );
		}
		idVec3 aimPoint = enemy->GetPhysics()->GetAbsBounds().GetCenter();
		const idDict* weapon = gameLocal.FindEntityDefDict( player->spawnArgs.GetString( va( "def_weapon%d", player->EtqwCurrentWeapon() ) ), false );
		const idDict* arcing = weapon != NULL && weapon->GetInt( "player_weapon_num" ) == ETQW_BOT_WEAPON_ROCKET ? gameLocal.FindEntityDefDict( weapon->GetString( "def_alt_projectile" ), false ) : NULL;
		if ( arcing != NULL ) {
			aimPoint = ProjectileAimPoint( player->GetEyePosition(), aimPoint, *arcing, 0.0f );
		}
		Aim( player, aimPoint, cmd );
		if ( player->EtqwCurrentWeapon() != ETQW_BOT_SLOT_TOOL && player->EtqwCurrentWeapon() != ETQW_BOT_SLOT_ITEM && player->EtqwCurrentWeapon() != ETQW_BOT_SLOT_GRENADE && ( !melee || enemyDistSqr < Square( ETQW_BOT_MELEE_DIST ) ) ) {
			cmd.buttons |= BUTTON_ATTACK;
		}
		if ( !melee && HoldingSniperRifle( player ) && enemyDistSqr > Square( 900.0f ) && CanShootFrom( player, enemy, pm_proneviewheight.GetFloat() ) ) {
			state = "prone attack";
			wantProne = true;
			if ( !physics->IsProne() && proneDelay < gameLocal.time && lastImpulseTime != gameLocal.time ) {
				proneDelay = gameLocal.time + 700;
				lastImpulseTime = gameLocal.time;
				impulseToggle = !impulseToggle;
				cmd.impulse = IMPULSE_43;
			}
		} else if ( !melee ) {
			FightMove( player, enemy, cmd );
		}
	} else if ( throwing || AvoidDanger( player, cmd ) ) {
	} else if ( ReviveTasks( player, cmd ) ) {
	} else if ( HandleRequests( player, cmd ) ) {
	} else if ( RideVehicle( player, cmd ) ) {
	} else if ( goalAction >= 0 && ( TeamIndex( player ) == 0 ? etqwBotWorldState.actions[ goalAction ].humanGoal : etqwBotWorldState.actions[ goalAction ].stroggGoal ) == ETQW_BOT_ACTION_MCP_OUTPOST && DriveMCP( player, etqwBotWorldState.actions[ goalAction ].origin, cmd ) ) {
	} else if ( CovertTasks( player, cmd ) ) {
	} else if ( SpawnHostTasks( player, cmd ) ) {
	} else if ( ClassTasks( player, cmd ) ) {
	} else if ( goalAction >= 0 && ( campAction < 0 || etqwBotWorldState.actions[ campAction ].vehicleType != 0 ) && GrabVehicle( player, etqwBotWorldState.actions[ goalAction ].origin, cmd ) ) {
	} else if ( campAction >= 0 ) {
		const etqwBotAction_t& action = etqwBotWorldState.actions[ campAction ];
		if ( MoveTo( player, action.origin, action.radius, cmd ) ) {
			Camp( player, cmd );
		} else {
			state = campRoam ? "roam" : "go camp";
			SelectWeapon( player, ETQW_BOT_SLOT_MAIN, cmd );
			if ( path.Num() == 0 ) {
				campEndTime = Min( campEndTime, pathTime + 1000 );
			}
		}
	} else if ( goalAction >= 0 ) {
		const etqwBotAction_t& action = etqwBotWorldState.actions[ goalAction ];
		float radius = Max( 256.0f, action.radius );
		if ( MoveTo( player, action.origin, radius, cmd ) ) {
			UseObjective( player, goalAction, cmd );
		} else {
			state = "move";
			SelectWeapon( player, ETQW_BOT_SLOT_MAIN, cmd );
		}
	} else {
		state = "idle";
	}
	SelfSupply( player, enemy, cmd );
	if ( physics->IsProne() && !wantProne ) {
		cmd.upmove = 127;
	}
	cmd.flags = impulseToggle ? UCF_IMPULSE_SEQUENCE : 0;
}
