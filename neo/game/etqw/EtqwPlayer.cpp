#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "Game_local.h"
#include "Entity.h"
#include "Player.h"
#include "gamesys/SysCvar.h"
#include "physics/Physics_Player.h"
#include "renderer/Material.h"
#include "renderer/ModelManager.h"
#include "renderer/RenderSystem.h"
#include "framework/DeclEntityDef.h"
#include "Weapon.h"

#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwVotes.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwClasses.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwSpawn.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwDamage.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Thread.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgString;
using etqwScript::EventArgBool;
using etqwScript::EventArgEntity;
using etqwScript::EventArgVector;

static void CallPlayerScript( idPlayer* player, const char* name, etqwScript::sdScriptHelper& helper ) {
	etqwScript::idScriptObject* object = player->GetEtqwScriptObject();
	if ( object == NULL ) {
		return;
	}
	object->CallNonBlockingScriptEvent( object->GetFunction( name ), helper );
}

static etqwScript::idScriptObject* EntityObject( idEntity* ent ) {
	return ent != NULL ? ent->GetEtqwScriptObject() : NULL;
}

static const idDeclEtqwGeneric* PlayerClass( const idPlayer* player ) {
	return Etqw_FindPlayerClass( player->spawnArgs.GetString( "etqw_class" ), player->spawnArgs.GetString( "etqw_team" ) );
}

static idEntity* PlayerProxy( const idPlayer* player ) {
	idEntity* master = player->GetBindMaster();
	if ( master != NULL && master->IsType( etqwVehicle::Type ) ) {
		return master;
	}
	return Etqw_PlayerScriptProxy( player );
}

idEntity* Etqw_PlayerProxy( const idPlayer* player ) {
	return PlayerProxy( player );
}

struct etqwPlayerMove_t {
	bool					sprintDisabled;
	bool					runDisabled;
	float					speedModifier;
	float					sprintScale;
	bool					sprinting;
	int						lastReviveTime;
	bool					turningFrozen;
	idEntityPtr< idEntity >	remoteCamera;
	idVec3					remoteCameraOffset;
	int						nextPushTime;
};

static etqwPlayerMove_t	playerMoves[ MAX_CLIENTS ];

static etqwPlayerMove_t* PlayerMove( const idPlayer* player ) {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return NULL;
	}
	return &playerMoves[ player->entityNumber ];
}

void Etqw_PlayerWriteMoveSnapshot( const idPlayer* player, idBitMsgDelta& msg ) {
	const etqwPlayerMove_t* move = PlayerMove( player );
	msg.WriteFloat( move != NULL ? move->speedModifier : 1.0f );
	msg.WriteFloat( move != NULL ? move->sprintScale : 1.0f );
	msg.WriteBits( move != NULL && move->sprintDisabled ? 1 : 0, 1 );
	msg.WriteBits( move != NULL && move->runDisabled ? 1 : 0, 1 );
	msg.WriteInt( move != NULL ? move->lastReviveTime : 0 );
	idEntity* victim = UI_DamageDealtVictim( player );
	msg.WriteInt( victim != NULL ? gameLocal.GetSpawnId( victim ) : 0 );
}

bool Etqw_PlayerReadMoveSnapshot( const idPlayer* player, const idBitMsgDelta& msg ) {
	etqwPlayerMove_t* move = PlayerMove( player );
	float speedModifier = msg.ReadFloat();
	float sprintScale = msg.ReadFloat();
	bool sprintDisabled = msg.ReadBits( 1 ) != 0;
	bool runDisabled = msg.ReadBits( 1 ) != 0;
	int lastReviveTime = msg.ReadInt();
	int victimSpawnId = msg.ReadInt();
	idEntityPtr< idEntity > victim;
	if ( victimSpawnId != 0 ) {
		victim.SetSpawnId( victimSpawnId );
	}
	UI_HookDamageDealt( const_cast< idPlayer* >( player ), victim.GetEntity() );
	if ( move == NULL ) {
		return false;
	}
	const bool revived = lastReviveTime > move->lastReviveTime;
	move->speedModifier = speedModifier;
	move->sprintScale = sprintScale;
	move->sprintDisabled = sprintDisabled;
	move->runDisabled = runDisabled;
	move->lastReviveTime = lastReviveTime;
	return revived;
}

void Etqw_PlayerCallAnimScript( idPlayer* player, const char* name ) {
	etqwScript::sdScriptHelper helper;
	CallPlayerScript( player, name, helper );
}

bool Etqw_PlayerIsSprinting( const idPlayer* player ) {
	const etqwPlayerMove_t* move = PlayerMove( player );
	return move != NULL && move->sprinting;
}

void Etqw_PlayerDisableSprint( const idPlayer* player, bool disable ) {
	etqwPlayerMove_t* move = PlayerMove( player );
	if ( move != NULL ) {
		move->sprintDisabled = disable;
	}
}

idEntity* Etqw_PlayerRemoteCamera( const idPlayer* player ) {
	const etqwPlayerMove_t* move = PlayerMove( player );
	return move != NULL ? move->remoteCamera.GetEntity() : NULL;
}

bool Etqw_PlayerRemoteCameraView( const idPlayer* player, idVec3& origin, idMat3& axis ) {
	const etqwPlayerMove_t* move = PlayerMove( player );
	idEntity* camera = move != NULL ? move->remoteCamera.GetEntity() : NULL;
	if ( camera == NULL ) {
		return false;
	}
	origin = camera->GetRenderEntity()->origin + move->remoteCameraOffset;
	if ( camera->IsType( etqwScriptEntity::Type ) ) {
		const etqwScriptEntity* scriptEnt = static_cast< const etqwScriptEntity* >( camera );
		idAngles angles;
		for ( int i = 0; i < 3; i++ ) {
			angles[ i ] = idMath::AngleNormalize180( scriptEnt->remoteDeltaAngles[ i ] + SHORT2ANGLE( player->usercmd.angles[ i ] ) );
		}
		axis = angles.ToMat3();
	} else {
		axis = player->viewAngles.ToMat3();
	}
	return true;
}

struct etqwTargetLock_t {
	idEntityPtr< idEntity >	target;
	idEntityPtr< idEntity >	previous;
	bool					locked;
	int						lockEndTime;
	int						lockDuration;
	int						lastTime;
	int						safeTime;
	int						updateTime;
	float					timeScale;
};

static etqwTargetLock_t	targetLocks[ MAX_CLIENTS ];

static const int ETQW_SND_PLAYER_TARGETLOCK = 57;

static void PlayTargetLockSound( idPlayer* player, const char* sound ) {
	if ( player != gameLocal.GetLocalPlayer() || gameSoundWorld == NULL ) {
		return;
	}
	gameSoundWorld->PlayShaderDirectly( sound, ETQW_SND_PLAYER_TARGETLOCK );
}

static const idDict* TargetLockInfo( idPlayer* player ) {
	if ( player->health <= 0 ) {
		return NULL;
	}
	idEntity* proxy = PlayerProxy( player );
	if ( proxy != NULL && !proxy->IsType( etqwVehicle::Type ) ) {
		return NULL;
	}
	if ( proxy != NULL ) {
		etqwVehicleWeapon* weapon = static_cast< etqwVehicle* >( proxy )->GetActiveWeapon( player );
		return weapon != NULL && weapon->GetParms().GetBool( "lock_enabled" ) ? &weapon->GetParms() : NULL;
	}
	idWeapon* weapon = player->weapon.GetEntity();
	if ( weapon == NULL ) {
		return NULL;
	}
	const idDict& dict = weapon->spawnArgs;
	bool enabled;
	if ( weapon->etqwScript != NULL ) {
		enabled = dict.GetBool( "etqw_target_lock", dict.GetString( "lock_enabled", "0" ) );
	} else {
		enabled = dict.GetBool( "lock_enabled" ) || dict.GetBool( "etqw_target_lock" ) || ( weapon->EtqwIsZoomed() && dict.FindKey( "lock_distance" ) != NULL );
	}
	return enabled ? &dict : NULL;
}

static bool TargetLockCandidate( idPlayer* player, idEntity* ent ) {
	if ( ent == player ) {
		return false;
	}
	if ( ent->IsType( idPlayer::Type ) ) {
		return ent->etqwGameTeam != NULL && !static_cast< idPlayer* >( ent )->spectating;
	}
	return ent->spawnArgs.GetBool( "option_crosshair_interface" );
}

static bool LockDirectionValid( idPlayer* player, const idDict& info ) {
	idEntity* proxy = PlayerProxy( player );
	if ( proxy == NULL ) {
		return true;
	}
	const renderView_t* view = player->GetRenderView();
	if ( view == NULL ) {
		return true;
	}
	const idMat3& axis = proxy->GetPhysics()->GetAxis();
	const idVec3& dir = view->viewaxis[ 0 ];
	idAngles angles = idVec3( dir * axis[ 0 ], dir * axis[ 1 ], dir * axis[ 2 ] ).ToAngles();
	angles.Normalize180();
	float minValue;
	float maxValue;
	bool yawClamp = info.GetFloat( "lock_clamp_yaw_min", "0", minValue ) | info.GetFloat( "lock_clamp_yaw_max", "0", maxValue );
	if ( yawClamp && ( angles.yaw < minValue || angles.yaw > maxValue ) ) {
		return false;
	}
	bool pitchClamp = info.GetFloat( "lock_clamp_pitch_min", "0", minValue ) | info.GetFloat( "lock_clamp_pitch_max", "0", maxValue );
	if ( pitchClamp && ( angles.pitch < minValue || angles.pitch > maxValue ) ) {
		return false;
	}
	return true;
}

static bool TargetLockValid( idPlayer* player, idEntity* ent, const idDict& info ) {
	if ( ent->health <= 0 || !ent->fl.takedamage ) {
		return false;
	}
	int allegiance = Etqw_EntityAllegiance( player, ent );
	if ( info.GetBool( "lock_friendly" ) ? allegiance == ETQW_TA_ENEMY : allegiance == ETQW_TA_FRIEND ) {
		return false;
	}
	if ( !Etqw_TargetFilterMatches( info.GetString( "lock_filter" ), ent ) ) {
		return false;
	}
	return LockDirectionValid( player, info );
}

static void TargetSelectionBounds( idEntity* ent, idBounds& bounds, idVec3& origin, idMat3& axis ) {
	if ( ent->spawnArgs.GetVector( "selection_mins", "0 0 0", bounds[ 0 ] ) && ent->spawnArgs.GetVector( "selection_maxs", "0 0 0", bounds[ 1 ] ) ) {
		origin = ent->GetRenderEntity()->origin;
		axis = ent->GetRenderEntity()->axis;
	} else {
		bounds = ent->GetPhysics()->GetBounds();
		origin = ent->GetPhysics()->GetOrigin();
		axis = ent->GetPhysics()->GetAxis();
	}
}

static float BotLockBoundsScale( idPlayer* player ) {
	if ( !Etqw_IsBot( player->entityNumber ) ) {
		return 1.0f;
	}
	idCVar* skill = cvarSystem->Find( "bot_skill" );
	idCVar* aimSkill = cvarSystem->Find( "bot_aimSkill" );
	if ( ( aimSkill != NULL ? aimSkill->GetInteger() : 1 ) < 1 || ( skill != NULL ? skill->GetInteger() : 3 ) < 1 ) {
		return 1.0f;
	}
	idEntity* proxy = PlayerProxy( player );
	if ( proxy == NULL ) {
		return 2.0f;
	}
	if ( !proxy->IsType( etqwVehicle::Type ) ) {
		return 1.0f;
	}
	return idStr::Icmp( proxy->spawnArgs.GetString( "classname" ), "vehicle_anansi" ) == 0 ? 4.0f : 2.0f;
}

static bool TargetCanLock( idPlayer* player, idEntity* ent, float boundsScale, float lockDistance, float& offset ) {
	const renderView_t* view = player->GetRenderView();
	if ( view == NULL ) {
		return false;
	}
	idBounds bounds;
	idVec3 origin;
	idMat3 axis;
	TargetSelectionBounds( ent, bounds, origin, axis );
	idVec3 size = bounds[ 1 ] - bounds[ 0 ];
	float radius = Min( size.x, Min( size.y, size.z ) );
	idFrustum frustum;
	frustum.SetOrigin( view->vieworg );
	frustum.SetAxis( view->viewaxis );
	float tanX = idMath::Tan( DEG2RAD( view->fov_x * 0.5f ) );
	float tanY = idMath::Tan( DEG2RAD( view->fov_y * 0.5f ) );
	frustum.SetSize( 0.0f, lockDistance, tanX * lockDistance, tanY * lockDistance );
	if ( frustum.CullSphere( idSphere( origin, radius ) ) ) {
		return false;
	}
	idVec3 corners[ 8 ];
	bounds.ToPoints( corners );
	idBounds screen;
	screen.Clear();
	for ( int i = 0; i < 8; i++ ) {
		idVec3 delta = origin + corners[ i ] * axis - view->vieworg;
		idVec3 local( delta * view->viewaxis[ 0 ], delta * view->viewaxis[ 1 ], delta * view->viewaxis[ 2 ] );
		float depth = Max( local.x, 1.0f );
		float x = 320.0f * ( 1.0f - local.y / ( depth * tanX ) );
		float y = 240.0f * ( 1.0f - local.z / ( depth * tanY ) );
		screen.AddPoint( idVec3( idMath::ClampFloat( 0.0f, 640.0f, x ), idMath::ClampFloat( 0.0f, 480.0f, y ), 0.0f ) );
	}
	idVec2 center( ( screen[ 0 ].x + screen[ 1 ].x ) * 0.5f, ( screen[ 0 ].y + screen[ 1 ].y ) * 0.5f );
	float radiusSqr = ( idVec2( screen[ 0 ].x, screen[ 0 ].y ) - center ).LengthSqr() * Square( boundsScale );
	float distSqr = ( idVec2( 320.0f, 240.0f ) - center ).LengthSqr();
	if ( distSqr > radiusSqr ) {
		return false;
	}
	if ( view->viewaxis[ 0 ] * ( origin + bounds.GetCenter() - view->vieworg ) < 0.0f ) {
		return false;
	}
	offset = distSqr;
	return true;
}

static void CallTargetLockScript( idEntity* ent, const char* name ) {
	etqwScript::idScriptObject* object = ent != NULL ? ent->GetEtqwScriptObject() : NULL;
	if ( object == NULL ) {
		return;
	}
	const sdProgram::sdFunction* func = object->GetFunction( name );
	if ( func == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper helper;
	object->CallNonBlockingScriptEvent( func, helper );
}

static bool TargetVisible( idPlayer* player, idEntity* ent ) {
	idEntity* pass = PlayerProxy( player );
	if ( pass == NULL ) {
		pass = player;
	}
	const idVec3& start = player->GetRenderView()->vieworg;
	const idBounds& abs = ent->GetPhysics()->GetAbsBounds();
	idVec3 midpoint = ( abs[ 0 ] + abs[ 1 ] ) * 0.5f;
	static const float offsets[ 5 ][ 2 ] = { { 0.0f, 0.0f }, { 15.0f, 15.0f }, { 15.0f, -15.0f }, { -15.0f, 15.0f }, { -15.0f, -15.0f } };
	for ( int i = 0; i < 5; i++ ) {
		idVec3 dest = midpoint;
		dest.x += offsets[ i ][ 0 ];
		dest.y += offsets[ i ][ 1 ];
		trace_t trace;
		gameLocal.clip.TracePoint( trace, start, dest, MASK_SHOT_RENDERMODEL, pass );
		if ( trace.fraction == 1.0f || gameLocal.GetTraceEntity( trace ) == ent ) {
			return true;
		}
	}
	return false;
}

static void SetTargetEntity( idPlayer* player, etqwTargetLock_t& lock, idEntity* ent, const idDict* info ) {
	idEntity* current = lock.target.GetEntity();
	if ( current == ent ) {
		return;
	}
	CallTargetLockScript( current, "OnEndPlayerTargetLock" );
	CallTargetLockScript( ent, "OnBeginPlayerTargetLock" );
	lock.target = ent;
	if ( ent == NULL || info == NULL ) {
		PlayTargetLockSound( player, NULL );
		return;
	}
	PlayTargetLockSound( player, info->GetString( "snd_target_locking" ) );
	lock.lockDuration = SEC2MS( info->GetFloat( "lock_duration", "1" ) );
	lock.lockDuration /= lock.timeScale > 0.0f ? lock.timeScale : 1.0f;
	lock.lockEndTime = gameLocal.time + lock.lockDuration;
	lock.safeTime = 0;
	lock.lastTime = 0;
}

static void ClearTargetLock( idPlayer* player, etqwTargetLock_t& lock ) {
	lock.lastTime = gameLocal.time;
	lock.lockEndTime = 0;
	lock.safeTime = 0;
	lock.locked = false;
	SetTargetEntity( player, lock, NULL, NULL );
	PlayTargetLockSound( player, NULL );
}

void Etqw_PlayerUpdateTargetLock( idPlayer* player ) {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return;
	}
	etqwTargetLock_t& lock = targetLocks[ player->entityNumber ];
	if ( gameLocal.time - lock.updateTime <= 150 && gameLocal.time >= lock.updateTime ) {
		return;
	}
	lock.updateTime = gameLocal.time;
	const idDict* info = TargetLockInfo( player );
	if ( info == NULL ) {
		if ( lock.target.GetEntity() != NULL || lock.lockEndTime != 0 || lock.locked ) {
			ClearTargetLock( player, lock );
		}
		return;
	}
	float lockDistance = info->GetFloat( "lock_distance", "2048" );
	if ( lock.locked ) {
		idEntity* target = lock.target.GetEntity();
		float offset;
		if ( target == NULL || !TargetLockValid( player, target, *info ) || !TargetCanLock( player, target, 1.25f, lockDistance, offset ) ) {
			ClearTargetLock( player, lock );
		}
	}
	idEntity* other = lock.target.GetEntity();
	if ( !lock.locked ) {
		idEntity* best = NULL;
		float bestOffset = idMath::INFINITY;
		float boundsScale = BotLockBoundsScale( player );
		for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
			float offset;
			if ( !TargetLockCandidate( player, ent ) || !TargetLockValid( player, ent, *info ) ) {
				continue;
			}
			if ( TargetCanLock( player, ent, boundsScale, lockDistance, offset ) && offset < bestOffset ) {
				bestOffset = offset;
				best = ent;
			}
		}
		other = best;
	}
	if ( other != NULL && !TargetVisible( player, other ) ) {
		other = NULL;
	}
	idEntity* current = lock.target.GetEntity();
	if ( other != current ) {
		if ( gameLocal.time > lock.safeTime ) {
			if ( other == NULL ) {
				if ( !info->GetBool( "lock_sticky" ) ) {
					ClearTargetLock( player, lock );
				}
			} else {
				SetTargetEntity( player, lock, other, info );
				lock.locked = false;
				lock.previous = other;
			}
		}
	} else if ( current != NULL ) {
		if ( gameLocal.time > lock.lockEndTime && !lock.locked ) {
			lock.locked = true;
			PlayTargetLockSound( player, info->GetString( "snd_target_locked" ) );
		}
		if ( lock.locked ) {
			lock.safeTime = gameLocal.time + SEC2MS( 1 );
		}
	}
}

bool Etqw_PlayerTargetingInfo( const idPlayer* player, idEntity*& target, bool& previous, bool& locked, float& percent ) {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return false;
	}
	const etqwTargetLock_t& lock = targetLocks[ player->entityNumber ];
	target = lock.target.GetEntity();
	previous = false;
	locked = lock.locked;
	if ( target == NULL ) {
		target = lock.previous.GetEntity();
		previous = target != NULL;
	}
	percent = 0.0f;
	if ( lock.lockEndTime != 0 ) {
		percent = 1.0f - static_cast< float >( lock.lockEndTime - gameLocal.time ) / Max( lock.lockDuration, 1 );
	} else if ( lock.lastTime != 0 ) {
		percent = static_cast< float >( lock.lastTime - gameLocal.time ) / 1000.0f;
	}
	return true;
}

void Etqw_PlayerClearTargetLock( idPlayer* player ) {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return;
	}
	ClearTargetLock( player, targetLocks[ player->entityNumber ] );
}

idEntity* Etqw_PlayerLockedTarget( const idPlayer* player ) {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return NULL;
	}
	const etqwTargetLock_t& lock = targetLocks[ player->entityNumber ];
	return lock.locked ? lock.target.GetEntity() : NULL;
}

ETQW_OBJECT_EVENT( idPlayer, getEnemy ) {
	sdProgram::ReturnEntity( Etqw_PlayerLockedTarget( self ) );
}

ETQW_OBJECT_EVENT( idPlayer, isLocking ) {
	sdProgram::ReturnBoolean( targetLocks[ self->entityNumber ].lockEndTime != 0 );
}

ETQW_OBJECT_EVENT( idPlayer, setTargetTimeScale ) {
	targetLocks[ self->entityNumber ].timeScale = EventArgFloat( args, 0 );
}

ETQW_OBJECT_EVENT( idPlayer, resetTargetLock ) {
	if ( !gameLocal.isClient ) {
		ClearTargetLock( self, targetLocks[ self->entityNumber ] );
	}
}

bool Etqw_PlayerTurningFrozen( const idPlayer* player ) {
	const etqwPlayerMove_t* move = PlayerMove( player );
	return ( move != NULL && move->turningFrozen ) || Etqw_PlayerTeleporting( player );
}

static bool InhibitSprint( idPlayer* player, const etqwPlayerMove_t* move ) {
	const idPhysics_Player* physics = static_cast< const idPhysics_Player* >( player->GetPlayerPhysics() );
	if ( physics->IsProne() || physics->IsCrouching() ) {
		return true;
	}
	if ( PlayerProxy( player ) != NULL ) {
		return true;
	}
	if ( player->usercmd.forwardmove <= 0 ) {
		return true;
	}
	if ( move->sprintDisabled || move->runDisabled ) {
		return true;
	}
	if ( physics->OnLadder() ) {
		return true;
	}
	return physics->GetWaterLevel() >= WATERLEVEL_WAIST;
}

void Etqw_PlayerAdjustSpeed( idPlayer* player, float& speedFwd, float& speedBack, float& speedSide, float& crouchSpeed, float& bobFrac ) {
	etqwPlayerMove_t* move = PlayerMove( player );
	const idPhysics_Player* physics = static_cast< const idPhysics_Player* >( player->GetPlayerPhysics() );
	const usercmd_t& cmd = player->usercmd;
	bool sprintButton = ( cmd.flags & UCF_SPRINT ) != 0;
	bool sprint = false;
	bool run = false;
	if ( gameLocal.time - move->lastReviveTime > SEC2MS( 2.0f ) ) {
		sprint = sprintButton && !InhibitSprint( player, move );
		if ( !sprint ) {
			run = !move->runDisabled && ( ( cmd.buttons & BUTTON_RUN ) != 0 || sprintButton );
		}
	}
	if ( sprint ) {
		speedFwd = pm_sprintspeedforward.GetFloat() * move->sprintScale;
		speedBack = 0.0f;
		speedSide = pm_sprintspeedstrafe.GetFloat() * move->sprintScale;
		bobFrac = 1.0f;
	} else if ( run || physics->IsCrouching() || physics->IsProne() ) {
		speedFwd = pm_runspeedforward.GetFloat();
		speedBack = pm_runspeedback.GetFloat();
		speedSide = pm_runspeedstrafe.GetFloat();
		bobFrac = 1.0f;
	} else {
		speedFwd = speedBack = speedSide = pm_walkspeed.GetFloat();
		bobFrac = 0.0f;
	}
	move->sprinting = sprint;
	speedFwd *= move->speedModifier;
	speedBack *= move->speedModifier;
	speedSide *= move->speedModifier;
	crouchSpeed *= move->speedModifier;
}

void Etqw_PlayerSpawned( idPlayer* player, bool revived, bool parachute ) {
	etqwPlayerMove_t* move = PlayerMove( player );
	Etqw_UiCrosshairInvalidate( player, true );
	Etqw_PlayerStanceSpawned( player );
	if ( !revived ) {
		Etqw_PlayerEventsReset( player );
		if ( player->entityNumber >= 0 && player->entityNumber < MAX_CLIENTS ) {
			targetLocks[ player->entityNumber ].timeScale = 1.0f;
		}
	}
	if ( move != NULL && revived ) {
		move->lastReviveTime = gameLocal.time;
	}
	if ( move != NULL && !revived ) {
		move->lastReviveTime = 0;
		move->sprintDisabled = false;
		move->runDisabled = false;
		move->speedModifier = 1.0f;
		move->sprintScale = 1.0f;
		move->turningFrozen = false;
		move->remoteCamera = NULL;
		move->remoteCameraOffset.Zero();
		move->nextPushTime = 0;
	}
	if ( !revived ) {
		etqwScript::sdScriptHelper modelHelper;
		CallPlayerScript( player, "OnNewModel", modelHelper );
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( revived ? 1.0f : 0.0f );
	helper.Push( parachute ? 1.0f : 0.0f );
	CallPlayerScript( player, "OnSpawn", helper );
	if ( revived ) {
		etqwScript::sdScriptHelper animHelper;
		CallPlayerScript( player, "EnterAnimState_Revive", animHelper );
	}
	UI_HookPlayerRespawned( player );
}

void Etqw_PlayerKilled( idPlayer* player, idEntity* inflictor, idEntity* attacker, int damage, const idVec3& dir, int location ) {
	Etqw_PlayerDropDisguise( player );
	Etqw_PlayerTeleportKilled( player );
	idEntity* master = player->GetBindMaster();
	if ( master != NULL && master->IsType( etqwVehicle::Type ) ) {
		static_cast< etqwVehicle* >( master )->ExitPlayer( player, true );
	}
	etqwScriptEntity* scriptProxy = Etqw_PlayerScriptProxy( player );
	if ( scriptProxy != NULL ) {
		scriptProxy->ExitPlayer( player, true );
	}
	etqwScript::sdScriptHelper animHelper;
	CallPlayerScript( player, "EnterAnimState_Death", animHelper );
	Etqw_PlayerClearTargetLock( player );
	player->etqwKilledTime = gameLocal.time;
	player->etqwWantSpawn = false;
	Etqw_DamageStats( player, inflictor, attacker, Min( player->health + damage, player->inventory.maxHealth ), player->health );
	Etqw_HudPlayerKilled( player, attacker );
	Etqw_PlayerTeamKilled( player, attacker );
	etqwScript::sdScriptHelper helper;
	helper.Push( EntityObject( inflictor ) );
	helper.Push( EntityObject( attacker ) );
	helper.Push( static_cast< float >( damage ) );
	helper.Push( dir );
	helper.Push( static_cast< float >( location ) );
	CallPlayerScript( player, "OnKilled", helper );
	Etqw_CalcLifeStats( player );
}

void Etqw_PlayerPain( idPlayer* player, idEntity* inflictor, idEntity* attacker, int damage, const idVec3& dir, int location, const idDict& damageDict ) {
	Etqw_DamageStats( player, inflictor, attacker, player->health + damage, player->health );
	if ( !damageDict.GetBool( "noPain" ) ) {
		Etqw_PlayerDamageFeedback( player, static_cast< float >( damage ), dir, damageDict.GetBool( "noDirection" ) );
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( EntityObject( inflictor ) );
	helper.Push( EntityObject( attacker ) );
	helper.Push( static_cast< float >( damage ) );
	helper.Push( dir );
	helper.Push( static_cast< float >( location ) );
	CallPlayerScript( player, "OnPain", helper );
}

void Etqw_PlayerFullyKilled( idPlayer* player ) {
	etqwScript::sdScriptHelper helper;
	CallPlayerScript( player, "OnFullyKilled", helper );
}

void Etqw_PlayerEvaluateRespawn( idPlayer* player ) {
	if ( player->spectating || player->IsInLimbo() ) {
		return;
	}
	if ( player->health < ETQW_LIMBO_FORCE_HEALTH ) {
		player->EtqwForceRespawn( false );
		return;
	}
	if ( !player->IsEtqwDead() ) {
		return;
	}
	idPhysics_Player* physics = static_cast< idPhysics_Player* >( player->GetPlayerPhysics() );
	bool allowRevive = player->etqwGameTeam != NULL && player->etqwGameTeam->GetDict().GetBool( "allow_revive" );
	if ( !allowRevive || physics->GetWaterLevel() >= WATERLEVEL_HEAD ) {
		player->EtqwForceRespawn( false );
		return;
	}
	if ( player->usercmd.upmove > 0 ) {
		player->etqwWantSpawn = true;
	} else if ( player->usercmd.upmove < 0 ) {
		player->etqwWantSpawn = false;
	}
}

void Etqw_PlayerUpdateCrosshair( idPlayer* player ) {
	if ( player->etqwCrosshairUpdateTime == gameLocal.time ) {
		return;
	}
	player->etqwCrosshairUpdateTime = gameLocal.time;
	static idClipModel* crosshairModel = NULL;
	if ( crosshairModel == NULL ) {
		crosshairModel = new idClipModel( idTraceModel( idBounds( idVec3( -8.0f, -8.0f, -8.0f ), idVec3( 8.0f, 8.0f, 8.0f ) ) ) );
	}
	idEntity* proxy = PlayerProxy( player );
	if ( proxy != NULL ) {
		proxy->GetPhysics()->DisableClip();
	}
	float range = player->spawnArgs.GetFloat( "target_id_range", "8192" );
	idVec3 start = player->GetEyePosition();
	idVec3 forward = player->viewAngles.ToForward();
	int mask = MASK_SHOT_RENDERMODEL | CONTENTS_BODY | CONTENTS_PROJECTILE | CONTENTS_CROSSHAIRSOLID;
	float boxRange = Min( range, CM_MAX_TRACE_DIST - 1.0f );
	trace_t trace;
	Etqw_CrosshairTraceIgnore( true );
	gameLocal.clip.Translation( trace, start, start + forward * boxRange, crosshairModel, mat3_identity, mask, player );
	trace.fraction *= boxRange / range;
	if ( trace.fraction * range >= boxRange && range > boxRange ) {
		gameLocal.clip.TracePoint( trace, start + forward * boxRange, start + forward * range, mask, player );
		trace.fraction = ( boxRange + trace.fraction * ( range - boxRange ) ) / range;
	}
	Etqw_CrosshairTraceIgnore( false );
	if ( proxy != NULL ) {
		proxy->GetPhysics()->EnableClip();
	}
	player->etqwCrosshairEndPos = trace.endpos;
	if ( trace.c.material != NULL && ( trace.c.material->GetSurfaceFlags() & SURF_NOIMPACT ) ) {
		player->etqwCrosshairDistance = range;
	} else {
		player->etqwCrosshairDistance = range * trace.fraction;
	}
	Etqw_UiCrosshairTrace( player, trace, player->etqwCrosshairDistance );
	if ( trace.fraction >= 1.0f || trace.c.entityNum == ENTITYNUM_NONE ) {
		player->etqwCrosshairEntity = NULL;
		return;
	}
	idEntity* traceEnt = gameLocal.entities[ trace.c.entityNum ];
	if ( player->etqwCrosshairEntity.GetEntity() != traceEnt || player->etqwCrosshairUseTime < gameLocal.time - USERCMD_MSEC ) {
		player->etqwCrosshairEntity = traceEnt;
		player->etqwCrosshairStartTime = gameLocal.time;
	}
	if ( traceEnt == NULL || traceEnt->entityNumber == ENTITYNUM_WORLD ) {
		return;
	}
	etqwScript::idScriptObject* object = traceEnt->GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "OnUpdateCrosshairInfo" ) : NULL;
	if ( func == NULL ) {
		return;
	}
	Etqw_HudCrosshairBegin( player->etqwCrosshairDistance );
	Etqw_UiCrosshairBegin( player );
	etqwScript::sdScriptHelper helper;
	helper.Push( player->GetEtqwScriptObject() );
	object->CallNonBlockingScriptEvent( func, helper );
	bool valid = etqwScript::gameProgram->GetReturnedFloat() != 0.0f;
	Etqw_UiCrosshairEnd( player, valid );
	if ( valid ) {
		player->etqwCrosshairUseTime = gameLocal.time;
	}
}

static bool CrosshairUseValid( idPlayer* player ) {
	Etqw_PlayerUpdateCrosshair( player );
	return player->etqwCrosshairUseTime >= gameLocal.time;
}

idEntity* Etqw_PlayerCrosshairUseEntity( idPlayer* player, float& distance ) {
	if ( !CrosshairUseValid( player ) ) {
		return NULL;
	}
	distance = player->etqwCrosshairDistance;
	return player->etqwCrosshairEntity.GetEntity();
}

static bool CallInteractFunction( idEntity* ent, const char* name, idPlayer* player, float distance ) {
	etqwScript::idScriptObject* object = EntityObject( ent );
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( name ) : NULL;
	if ( func == NULL || player->GetEtqwScriptObject() == NULL ) {
		return false;
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( player->GetEtqwScriptObject() );
	helper.Push( distance );
	object->CallNonBlockingScriptEvent( func, helper );
	return etqwScript::gameProgram->GetReturnedFloat() != 0.0f;
}

static bool ActivateInhibited( idPlayer* player ) {
	const etqwPlayerMove_t* move = PlayerMove( player );
	if ( move != NULL && gameLocal.time - move->lastReviveTime < SEC2MS( 1.5f ) ) {
		return true;
	}
	const idPhysics_Player* physics = static_cast< const idPhysics_Player* >( player->GetPlayerPhysics() );
	if ( physics->IsProne() && ( player->usercmd.forwardmove != 0 || player->usercmd.rightmove != 0 ) ) {
		return true;
	}
	if ( physics->OnLadder() ) {
		return true;
	}
	return physics->GetWaterLevel() >= WATERLEVEL_WAIST;
}

static bool ActivateTargets( idPlayer* player, const char* name ) {
	if ( CallInteractFunction( PlayerProxy( player ), name, player, 0.0f ) ) {
		return true;
	}
	if ( CallInteractFunction( player->weapon.GetEntity(), name, player, 0.0f ) ) {
		return true;
	}
	float distance;
	idEntity* target = Etqw_PlayerCrosshairUseEntity( player, distance );
	return CallInteractFunction( target, name, player, distance );
}

void Etqw_PlayerActivate( idPlayer* player ) {
	if ( ActivateInhibited( player ) ) {
		return;
	}
	if ( ActivateTargets( player, "OnActivate" ) ) {
		return;
	}
	etqwScript::sdScriptHelper helper;
	CallPlayerScript( player, "OnHitActivate", helper );
}

void Etqw_PlayerActivateHeld( idPlayer* player ) {
	if ( ActivateInhibited( player ) ) {
		return;
	}
	ActivateTargets( player, "OnActivateHeld" );
}

void Etqw_PlayerJumpHeld( idPlayer* player ) {
	etqwScript::sdScriptHelper helper;
	CallPlayerScript( player, "OnJumpHeld", helper );
}

bool Etqw_PlayerWeaponUsed( idPlayer* player ) {
	return CallInteractFunction( player->weapon.GetEntity(), "OnUsed", player, 0.0f );
}

bool Etqw_PlayerWeaponWheel( idPlayer* player, bool next ) {
	etqwScript::idScriptObject* object = EntityObject( player->weapon.GetEntity() );
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( next ? "OnWeapNext" : "OnWeapPrev" ) : NULL;
	if ( func == NULL ) {
		return false;
	}
	etqwScript::sdScriptHelper helper;
	object->CallNonBlockingScriptEvent( func, helper );
	return etqwScript::gameProgram->GetReturnedBoolean();
}

idCVar g_playerPushForce( "g_playerPushForce", "200", CVAR_GAME | CVAR_FLOAT, "force players can be pushed by other players" );

bool Etqw_PlayerPushPlayer( idPlayer* player, idPlayer* other, float distance ) {
	if ( distance > 32.0f ) {
		return false;
	}
	if ( player->spectating || player->health <= 0 ) {
		return false;
	}
	const idPhysics_Player* physics = static_cast< const idPhysics_Player* >( other->GetPlayerPhysics() );
	if ( physics->IsProne() ) {
		return true;
	}
	etqwPlayerMove_t* move = PlayerMove( other );
	if ( move == NULL || gameLocal.time < move->nextPushTime ) {
		return true;
	}
	move->nextPushTime = gameLocal.time + SEC2MS( 1 );
	float force = g_playerPushForce.GetFloat();
	if ( physics->IsCrouching() ) {
		force *= 0.5f;
	}
	other->GetPhysics()->ApplyImpulse( -1, vec3_origin, player->viewAngles.ToForward() * force * other->GetPhysics()->GetMass() );
	return true;
}

static void Etqw_UseWeapon_f( const idCmdArgs& args ) {
	if ( args.Argc() < 2 ) {
		gameLocal.Printf( "useWeapon: missing weapon name" );
		return;
	}
	idPlayer* player = gameLocal.GetLocalPlayer();
	const idDeclEtqwGeneric* playerClass = player != NULL ? PlayerClass( player ) : NULL;
	if ( playerClass == NULL || playerClass->FindBlock( "info" ) == NULL ) {
		return;
	}
	const char* item = playerClass->FindBlock( "info" )->GetString( args.Argv( 1 ) );
	const char* def = item[ 0 ] != '\0' ? Etqw_WeaponDefForInvItem( item ) : NULL;
	if ( def == NULL ) {
		return;
	}
	for ( int i = 0; i < MAX_WEAPONS; i++ ) {
		if ( idStr::Icmp( player->spawnArgs.GetString( va( "def_weapon%d", i ) ), def ) != 0 ) {
			continue;
		}
		if ( ( player->inventory.weapons & ( 1 << i ) ) == 0 ) {
			return;
		}
		if ( gameLocal.isClient ) {
			if ( i <= IMPULSE_12 ) {
				player->PerformImpulse( IMPULSE_0 + i );
			}
			return;
		}
		player->SelectWeapon( i, false );
		return;
	}
}

ETQW_OBJECT_EVENT( idPlayer, getCrosshairEntity ) {
	sdProgram::ReturnEntity( CrosshairUseValid( self ) ? self->etqwCrosshairEntity.GetEntity() : NULL );
}

ETQW_OBJECT_EVENT( idPlayer, getCrosshairDistance ) {
	if ( EventArgBool( args, 0 ) && !CrosshairUseValid( self ) ) {
		sdProgram::ReturnFloat( idMath::INFINITY );
		return;
	}
	Etqw_PlayerUpdateCrosshair( self );
	sdProgram::ReturnFloat( self->etqwCrosshairDistance );
}

ETQW_OBJECT_EVENT( idPlayer, getCrosshairStartTime ) {
	Etqw_PlayerUpdateCrosshair( self );
	sdProgram::ReturnFloat( MS2SEC( self->etqwCrosshairStartTime ) );
}

static void SetScriptBool( etqwScript::idScriptObject* object, const char* name, bool value ) {
	byte* data = object->GetVariable( name, etqwScript::ev_boolean );
	if ( data != NULL ) {
		*reinterpret_cast< int* >( data ) = value ? 1 : 0;
	}
}

static void SetScriptFloat( etqwScript::idScriptObject* object, const char* name, float value ) {
	byte* data = object->GetVariable( name, etqwScript::ev_float );
	if ( data != NULL ) {
		*reinterpret_cast< float* >( data ) = value;
	}
}

void Etqw_PlayerUpdateReload( idPlayer* player, bool reloading ) {
	etqwScript::idScriptObject* object = player->GetEtqwScriptObject();
	byte* value = object != NULL ? object->GetVariable( "AI_RELOAD", etqwScript::ev_boolean ) : NULL;
	if ( value == NULL ) {
		return;
	}
	bool started = reloading && *reinterpret_cast< int* >( value ) == 0;
	*reinterpret_cast< int* >( value ) = reloading ? 1 : 0;
	if ( started ) {
		Etqw_PlayerCallAnimScript( player, "ReloadWeapon" );
	}
}

void Etqw_PlayerUpdateConditions( idPlayer* player ) {
	Etqw_PlayerUpdateTargetLock( player );
	etqwScript::idScriptObject* object = player->GetEtqwScriptObject();
	if ( object == NULL ) {
		return;
	}
	idPhysics_Player* physics = static_cast< idPhysics_Player* >( player->GetPlayerPhysics() );
	if ( PlayerProxy( player ) != NULL ) {
		SetScriptBool( object, "AI_FORWARD", false );
		SetScriptBool( object, "AI_BACKWARD", false );
		SetScriptBool( object, "AI_STRAFE_LEFT", false );
		SetScriptBool( object, "AI_STRAFE_RIGHT", false );
		SetScriptBool( object, "AI_RUN", false );
		SetScriptBool( object, "AI_DEAD", false );
		SetScriptBool( object, "AI_SPRINT", false );
		SetScriptFloat( object, "AI_LEAN", 0.0f );
		SetScriptBool( object, "AI_PRONE", false );
		SetScriptBool( object, "AI_ONGROUND", true );
		SetScriptFloat( object, "AI_INWATER", 0.0f );
		return;
	}
	const usercmd_t& cmd = player->usercmd;
	bool onGround = physics->HasGroundContacts();
	bool inWater = physics->GetWaterLevel() >= WATERLEVEL_WAIST;
	bool allowMovement = onGround || inWater;
	SetScriptBool( object, "AI_ONGROUND", onGround );
	SetScriptFloat( object, "AI_INWATER", inWater ? 1.0f : 0.0f );
	SetScriptBool( object, "AI_ONLADDER", physics->OnLadder() );
	SetScriptBool( object, "AI_JUMP", physics->HasJumped() );
	SetScriptBool( object, "AI_CROUCH", physics->IsCrouching() );
	SetScriptBool( object, "AI_PRONE", physics->IsProne() );
	SetScriptFloat( object, "AI_LEAN", physics->GetLeanOffset() );
	SetScriptBool( object, "AI_DEAD", player->health <= 0 );
	bool sprinting = PlayerMove( player )->sprinting;
	SetScriptBool( object, "AI_SPRINT", sprinting );
	SetScriptBool( object, "AI_RUN", ( cmd.buttons & BUTTON_RUN ) != 0 && !sprinting );
	SetScriptBool( object, "AI_FORWARD", allowMovement && cmd.forwardmove > 0 );
	SetScriptBool( object, "AI_BACKWARD", allowMovement && cmd.forwardmove < 0 );
	SetScriptBool( object, "AI_STRAFE_LEFT", allowMovement && cmd.rightmove < 0 );
	SetScriptBool( object, "AI_STRAFE_RIGHT", allowMovement && cmd.rightmove > 0 );
}

bool Etqw_PlayerIsInvulnerable( const idPlayer* player ) {
	return gameLocal.time < player->etqwInvulnerableEndTime;
}

int Etqw_EntityAllegiance( const idEntity* self, const idEntity* other ) {
	etqwTeamInfo* myTeam = self != NULL ? self->etqwGameTeam : NULL;
	etqwTeamInfo* otherTeam = other != NULL ? other->etqwGameTeam : NULL;
	if ( myTeam == NULL || otherTeam == NULL ) {
		return ETQW_TA_NEUTRAL;
	}
	return myTeam != otherTeam ? ETQW_TA_ENEMY : ETQW_TA_FRIEND;
}

void idPlayer::EtqwForceRespawn( bool noBody ) {
	if ( forceRespawn ) {
		return;
	}
	forceRespawn = true;
	etqwWantSpawn = false;
	etqwScript::sdScriptHelper animHelper;
	CallPlayerScript( this, "EnterAnimState_TapOut", animHelper );
	if ( !noBody ) {
		Etqw_PlayerCreateBody( this );
	}
	Etqw_PlayerFullyKilled( this );
	Hide();
}

void idPlayer::EtqwRevive( idPlayer* other, float healthScale ) {
	idVec3 org = physicsObj.GetOrigin();
	idAngles ang = viewAngles;
	ang.pitch = 0.0f;
	ang.roll = 0.0f;
	float halfWidth = pm_bboxwidth.GetFloat() * 0.5f;
	idClipModel clipModel( idTraceModel( idBounds( idVec3( -halfWidth, -halfWidth, 0.0f ), idVec3( halfWidth, halfWidth, pm_normalheight.GetFloat() ) ) ) );
	idVec3 offset = vec3_origin;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* client = gameLocal.entities[ i ];
		if ( client == NULL || client == this || !client->IsType( idPlayer::Type ) || !( client->GetPhysics()->GetContents() & MASK_PLAYERSOLID ) ) {
			continue;
		}
		if ( ( client->GetPhysics()->GetOrigin() - org ).LengthSqr() < 0.01f ) {
			float direction = gameLocal.random.RandomFloat() * idMath::TWO_PI;
			offset.Set( 0.1f * idMath::Sin( direction ), 0.1f * idMath::Cos( direction ), 0.0f );
		}
	}
	if ( gameLocal.clip.Contents( org + offset, &clipModel, mat3_identity, MASK_PLAYERSOLID, this ) ) {
		float sweepWidth = pm_bboxwidth.GetFloat() * idMath::SQRT_TWO * 0.5f;
		idVec3 reachableOffset( 0.0f, 0.0f, pm_normalheight.GetFloat() * 0.5f );
		float startAngle = other != NULL ? other->viewAngles.yaw : 0.0f;
		bool found = false;
		for ( float angle = startAngle; angle < startAngle + 360.0f && !found; angle += 45.0f ) {
			idVec3 direction;
			idAngles( 0.0f, angle, 0.0f ).ToVectors( &direction, NULL, NULL );
			for ( float radius = sweepWidth; radius <= sweepWidth * 4.0f; radius += sweepWidth ) {
				idVec3 sweepOffset = direction * radius + offset;
				if ( gameLocal.clip.Contents( org + sweepOffset, &clipModel, mat3_identity, MASK_PLAYERSOLID, this ) ) {
					continue;
				}
				trace_t trace;
				gameLocal.clip.TracePoint( trace, org + reachableOffset, org + sweepOffset + reachableOffset, MASK_PLAYERSOLID, this );
				if ( trace.fraction < 1.0f ) {
					continue;
				}
				org += sweepOffset;
				found = true;
				break;
			}
		}
	} else {
		org += offset;
	}
	etqwReviving = true;
	SpawnToPoint( org, ang );
	etqwReviving = false;
	health = idMath::Ftoi( inventory.maxHealth * healthScale );
}

ETQW_OBJECT_EVENT( idPlayer, disableSprint ) {
	PlayerMove( self )->sprintDisabled = EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( idPlayer, disableRun ) {
	PlayerMove( self )->runDisabled = EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( idPlayer, setSpeedModifier ) {
	PlayerMove( self )->speedModifier = EventArgFloat( args, 0 );
}

ETQW_OBJECT_EVENT( idPlayer, setSprintScale ) {
	PlayerMove( self )->sprintScale = EventArgFloat( args, 0 );
}

ETQW_OBJECT_EVENT( idPlayer, setSniperAOR ) {
}

ETQW_OBJECT_EVENT( idPlayer, setRepairDroneState ) {
}

ETQW_OBJECT_EVENT( idPlayer, setForceShieldState ) {
}

ETQW_OBJECT_EVENT( idPlayer, getViewOrigin ) {
	idVec3 origin;
	idMat3 axis;
	float fov;
	etqwScriptEntity* scriptProxy = Etqw_PlayerScriptProxy( self );
	if ( scriptProxy == NULL || !scriptProxy->GetPlayerView( self, origin, axis, fov ) ) {
		self->GetViewPos( origin, axis );
	}
	sdProgram::ReturnVector( origin );
}

ETQW_OBJECT_EVENT( idPlayer, hasWeapon ) {
	const char* def = Etqw_WeaponDefForInvItem( EventArgString( args, 0 ) );
	if ( def == NULL ) {
		sdProgram::ReturnBoolean( false );
		return;
	}
	for ( int i = 0; i < MAX_WEAPONS; i++ ) {
		if ( ( self->inventory.weapons & ( 1 << i ) ) && idStr::Icmp( def, self->spawnArgs.GetString( va( "def_weapon%d", i ) ) ) == 0 ) {
			sdProgram::ReturnBoolean( true );
			return;
		}
	}
	sdProgram::ReturnBoolean( false );
}

ETQW_OBJECT_EVENT( idPlayer, setRemoteCamera ) {
	PlayerMove( self )->remoteCamera = EventArgEntity( args, 0 );
}

ETQW_OBJECT_EVENT( idPlayer, setRemoteCameraViewOffset ) {
	PlayerMove( self )->remoteCameraOffset = EventArgVector( args, 0 );
}

ETQW_OBJECT_EVENT( idPlayer, getRemoteCamera ) {
	sdProgram::ReturnEntity( PlayerMove( self )->remoteCamera.GetEntity() );
}

ETQW_OBJECT_EVENT( idPlayer, getCameraViewAngles ) {
	idVec3 origin;
	idMat3 axis;
	idAngles angles = self->viewAngles;
	if ( Etqw_PlayerRemoteCameraView( self, origin, axis ) ) {
		angles = axis.ToAngles();
	}
	sdProgram::ReturnVector( idVec3( angles.pitch, angles.yaw, angles.roll ) );
}

ETQW_OBJECT_EVENT( idPlayer, freezeTurning ) {
	PlayerMove( self )->turningFrozen = EventArgBool( args, 0 );
}

static idStr	scriptSights[ MAX_CLIENTS ];

ETQW_OBJECT_EVENT( idPlayer, disableClientModelSights ) {
	scriptSights[ self->entityNumber ].Clear();
}

ETQW_OBJECT_EVENT( idPlayer, enableClientModelSights ) {
	const char* name = EventArgString( args, 0 );
	if ( gameLocal.FindEntityDef( name, false ) == NULL ) {
		return;
	}
	scriptSights[ self->entityNumber ] = name;
}

ETQW_OBJECT_EVENT( idPlayer, isGunHidden ) {
	sdProgram::ReturnBoolean( !self->GetUserInfo()->GetBool( "ui_showGun", "1" ) );
}

ETQW_OBJECT_EVENT( idPlayer, revive ) {
	idEntity* other = EventArgEntity( args, 0 );
	self->EtqwRevive( other != NULL && other->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( other ) : NULL, EventArgFloat( args, 1 ) );
}

static void BinCleanup( idPlayer* player ) {
	for ( int i = player->etqwEntityBin.Num() - 1; i >= 0; i-- ) {
		if ( player->etqwEntityBin[ i ].GetEntity() == NULL ) {
			player->etqwEntityBin.RemoveIndex( i );
		}
	}
}

ETQW_OBJECT_EVENT( idPlayer, binAdd ) {
	if ( gameLocal.isClient ) {
		return;
	}
	idEntity* other = EventArgEntity( args, 0 );
	if ( other == NULL ) {
		return;
	}
	for ( int i = 0; i < self->etqwEntityBin.Num(); i++ ) {
		if ( self->etqwEntityBin[ i ].GetEntity() == other ) {
			return;
		}
	}
	idEntityPtr< idEntity >& entry = self->etqwEntityBin.Alloc();
	entry = other;
}

ETQW_OBJECT_EVENT( idPlayer, binRemove ) {
	if ( gameLocal.isClient ) {
		return;
	}
	idEntity* other = EventArgEntity( args, 0 );
	for ( int i = 0; i < self->etqwEntityBin.Num(); i++ ) {
		if ( self->etqwEntityBin[ i ].GetEntity() == other ) {
			self->etqwEntityBin.RemoveIndex( i );
			return;
		}
	}
}

ETQW_OBJECT_EVENT( idPlayer, binGet ) {
	int index = EventArgInt( args, 0 );
	if ( index < 0 || index >= self->etqwEntityBin.Num() ) {
		sdProgram::ReturnEntity( NULL );
		return;
	}
	sdProgram::ReturnEntity( self->etqwEntityBin[ index ].GetEntity() );
}

ETQW_OBJECT_EVENT( idPlayer, binGetSize ) {
	BinCleanup( self );
	sdProgram::ReturnInteger( self->etqwEntityBin.Num() );
}

ETQW_OBJECT_EVENT( idPlayer, getProxyEntity ) {
	sdProgram::ReturnEntity( PlayerProxy( self ) );
}

ETQW_OBJECT_EVENT( idPlayer, getVehicle ) {
	idEntity* proxy = PlayerProxy( self );
	sdProgram::ReturnEntity( proxy != NULL && proxy->IsType( etqwVehicle::Type ) ? proxy : NULL );
}

ETQW_OBJECT_EVENT( idPlayer, isInLimbo ) {
	sdProgram::ReturnBoolean( self->IsInLimbo() );
}

ETQW_OBJECT_EVENT( idPlayer, needsRevive ) {
	sdProgram::ReturnBoolean( self->IsEtqwDead() );
}

ETQW_OBJECT_EVENT( idPlayer, forceRespawn ) {
	self->EtqwForceRespawn( false );
}

ETQW_OBJECT_EVENT( idPlayer, isLocalPlayer ) {
	sdProgram::ReturnBoolean( gameLocal.GetLocalPlayer() == self );
}

ETQW_OBJECT_EVENT( idPlayer, isBot ) {
	sdProgram::ReturnBoolean( false );
}

ETQW_OBJECT_EVENT( idPlayer, getClassName ) {
	const idDeclEtqwGeneric* playerClass = PlayerClass( self );
	sdProgram::ReturnString( playerClass != NULL ? playerClass->GetName() : "spec" );
}

ETQW_OBJECT_EVENT( idPlayer, getCachedClassName ) {
	const idDeclEtqwGeneric* playerClass = PlayerClass( self );
	sdProgram::ReturnString( playerClass != NULL ? playerClass->GetName() : "spec" );
}

ETQW_OBJECT_EVENT( idPlayer, getPlayerClass ) {
	const idDeclEtqwGeneric* playerClass = PlayerClass( self );
	sdProgram::ReturnInteger( playerClass != NULL ? playerClass->Index() : -1 );
}

ETQW_OBJECT_EVENT( idPlayer, makeInvulnerable ) {
	if ( gameLocal.isClient ) {
		return;
	}
	self->etqwInvulnerableEndTime = gameLocal.time + SEC2MS( EventArgFloat( args, 0 ) );
}

ETQW_OBJECT_EVENT( idPlayer, isInvulnerable ) {
	sdProgram::ReturnBoolean( Etqw_PlayerIsInvulnerable( self ) );
}

idStr Etqw_UserInfoName( int clientNum, const char* defaultName ) {
	const idDict& info = gameLocal.userInfo[ clientNum ];
	idStr name = info.GetString( "ui_name", defaultName );
	const char* tag = info.GetString( "ui_clanTag" );
	idStr clanTag;
	int visible = 0;
	for ( int i = 0; tag[ i ] != '\0' && visible < 16; i++ ) {
		if ( tag[ i ] == '^' && tag[ i + 1 ] != '\0' && tag[ i + 1 ] != ' ' ) {
			clanTag += tag[ i ];
			i++;
		} else {
			visible++;
		}
		clanTag += tag[ i ];
	}
	if ( clanTag.LengthWithoutColors() <= 0 ) {
		return name;
	}
	clanTag.Insert( "^0", 0 );
	if ( clanTag[ clanTag.Length() - 1 ] == '^' ) {
		clanTag += "0";
	}
	clanTag += "^0";
	if ( info.GetInt( "ui_clanTagPosition" ) == 0 ) {
		return clanTag + name;
	}
	return name + clanTag;
}

ETQW_OBJECT_EVENT( idPlayer, getUserName ) {
	sdProgram::ReturnString( Etqw_UserInfoName( self->entityNumber, "player" ) );
}

ETQW_OBJECT_EVENT( idPlayer, getCleanUserName ) {
	idStr name = Etqw_UserInfoName( self->entityNumber, "player" );
	name.RemoveColors();
	sdProgram::ReturnString( name.c_str() );
}

ETQW_OBJECT_EVENT( idPlayer, getKilledTime ) {
	sdProgram::ReturnFloat( MS2SEC( self->etqwKilledTime ) );
}

ETQW_OBJECT_EVENT( idPlayer, isSinglePlayerToolTipPlaying ) {
	sdProgram::ReturnBoolean( false );
}

ETQW_OBJECT_EVENT( idPlayer, getViewAngles ) {
	sdProgram::ReturnVector( idVec3( self->viewAngles.pitch, self->viewAngles.yaw, self->viewAngles.roll ) );
}

ETQW_OBJECT_EVENT( idPlayer, getRenderViewAngles ) {
	const renderView_t* view = self->GetRenderView();
	idAngles angles = view != NULL ? view->viewaxis.ToAngles() : self->viewAngles;
	idVec3 proxyOrigin;
	idMat3 proxyAxis;
	float proxyFov;
	etqwScriptEntity* scriptProxy = Etqw_PlayerScriptProxy( self );
	if ( scriptProxy != NULL && scriptProxy->GetPlayerView( self, proxyOrigin, proxyAxis, proxyFov ) ) {
		angles = proxyAxis.ToAngles();
	}
	sdProgram::ReturnVector( idVec3( angles.pitch, angles.yaw, angles.roll ) );
}

ETQW_OBJECT_EVENT( idPlayer, getSpawnPoint ) {
	sdProgram::ReturnEntity( Etqw_GetPlayerSpawnPoint( self->entityNumber ) );
}

ETQW_OBJECT_EVENT( idPlayer, setSpawnPoint ) {
	if ( gameLocal.isClient ) {
		return;
	}
	Etqw_SetPlayerSpawnPoint( self->entityNumber, EventArgEntity( args, 0 ) );
}

ETQW_OBJECT_EVENT( idPlayer, getWeaponEntity ) {
	sdProgram::ReturnEntity( self->weapon.GetEntity() );
}

ETQW_OBJECT_EVENT( idPlayer, getCurrentWeapon ) {
	idWeapon* weapon = self->weapon.GetEntity();
	sdProgram::ReturnString( weapon != NULL ? weapon->spawnArgs.GetString( "etqw_item" ) : "" );
}

ETQW_OBJECT_EVENT( idPlayer, setWeapon ) {
	if ( gameLocal.isClient ) {
		return;
	}
	const char* def = Etqw_WeaponDefForInvItem( EventArgString( args, 0 ) );
	if ( def != NULL ) {
		for ( int i = 0; i < MAX_WEAPONS; i++ ) {
			if ( idStr::Icmp( self->spawnArgs.GetString( va( "def_weapon%d", i ) ), def ) == 0 ) {
				self->SelectWeapon( i, true );
				break;
			}
		}
	}
	idWeapon* weapon = self->weapon.GetEntity();
	if ( EventArgBool( args, 1 ) && weapon != NULL ) {
		weapon->EtqwInstantSwitch();
	}
}

ETQW_OBJECT_EVENT( idPlayer, selectBestWeapon ) {
	if ( gameLocal.isClient ) {
		return;
	}
	int best = Etqw_PlayerFindBestWeapon( self, EventArgBool( args, 0 ) );
	if ( best != -1 ) {
		self->SelectWeapon( best, true );
	}
}

ETQW_OBJECT_EVENT( idPlayer, setMaxHealth ) {
	self->inventory.maxHealth = EventArgInt( args, 0 );
	self->spawnArgs.SetInt( "maxHealth", self->inventory.maxHealth );
}

ETQW_OBJECT_EVENT( idPlayer, getMaxHealth ) {
	sdProgram::ReturnInteger( self->inventory.maxHealth );
}

ETQW_OBJECT_EVENT( idPlayer, heal ) {
	int old = self->health;
	self->health = Min( self->health + EventArgInt( args, 0 ), self->inventory.maxHealth );
	sdProgram::ReturnInteger( self->health - old );
}

ETQW_OBJECT_EVENT( idEntity, hasAbility ) {
	if ( !self->IsType( idPlayer::Type ) ) {
		sdProgram::ReturnFloat( 0.0f );
		return;
	}
	sdProgram::ReturnFloat( Etqw_ClassHasAbility( PlayerClass( static_cast< idPlayer* >( self ) ), EventArgString( args, 0 ) ) ? 1.0f : 0.0f );
}

ETQW_OBJECT_EVENT( idEntity, getEntityAllegiance ) {
	sdProgram::ReturnInteger( Etqw_EntityAllegiance( self, EventArgEntity( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( idEntity, inCollection ) {
	const char* name = EventArgString( args, 0 );
	const idKeyValue* kv = NULL;
	while ( ( kv = self->spawnArgs.MatchPrefix( "collection", kv ) ) != NULL ) {
		if ( kv->GetValue().Icmp( name ) == 0 ) {
			sdProgram::ReturnBoolean( true );
			return;
		}
	}
	sdProgram::ReturnBoolean( false );
}

ETQW_OBJECT_EVENT( idPlayer, getClassKey ) {
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "playerClass", self->spawnArgs.GetString( "etqw_class" ) );
	const idDict* info = decl != NULL ? decl->FindBlock( "info" ) : NULL;
	sdProgram::ReturnString( info != NULL ? info->GetString( EventArgString( args, 0 ) ) : "" );
}

ETQW_OBJECT_EVENT( idPlayer, getViewingEntity ) {
	sdProgram::ReturnEntity( self );
}

ETQW_OBJECT_EVENT( idEntity, getWorldAxis ) {
	int index = EventArgInt( args, 0 );
	if ( index < 0 || index > 2 ) {
		sdProgram::ReturnVector( vec3_zero );
		return;
	}
	sdProgram::ReturnVector( self->GetPhysics()->GetAxis()[ index ] );
}

void Etqw_PlayerInit( void ) {
	cmdSystem->AddCommand( "useWeapon", Etqw_UseWeapon_f, CMD_FL_GAME, "switch to the named inventory item. this is looked up from the player's team def" );
}

static renderEntity_t	sightEntity;
static qhandle_t		sightHandle = -1;
static idStr			sightName;
static float			sightFov;

static void FreeSight( void ) {
	if ( sightHandle != -1 && gameRenderWorld != NULL ) {
		gameRenderWorld->FreeEntityDef( sightHandle );
	}
	sightHandle = -1;
	sightName.Clear();
}

void Etqw_PlayerUpdateSight( idPlayer* player, const renderView_t* view ) {
	if ( player != gameLocal.GetLocalPlayer() ) {
		return;
	}
	idWeapon* weapon = player->weapon.GetEntity();
	const char* scope;
	bool scoped;
	if ( scriptSights[ player->entityNumber ].Length() > 0 || ( weapon != NULL && weapon->etqwScript != NULL ) ) {
		scope = scriptSights[ player->entityNumber ].c_str();
		scoped = scope[ 0 ] != '\0';
	} else {
		scope = weapon != NULL ? weapon->EtqwScopeModel() : "";
		scoped = weapon != NULL && scope[ 0 ] != '\0' && weapon->EtqwIsZoomed() && ( player->usercmd.buttons & BUTTON_ZOOM ) && PlayerProxy( player ) == NULL;
		if ( weapon != NULL ) {
			weapon->EtqwSetViewHidden( scoped );
		}
	}
	if ( !scoped ) {
		FreeSight();
		return;
	}
	if ( sightName.Icmp( scope ) ) {
		FreeSight();
		const idDeclEntityDef* def = gameLocal.FindEntityDef( scope, false );
		if ( def == NULL ) {
			return;
		}
		memset( &sightEntity, 0, sizeof( sightEntity ) );
		sightEntity.hModel = renderModelManager->FindModel( def->dict.GetString( "model" ) );
		if ( sightEntity.hModel == NULL ) {
			return;
		}
		sightEntity.bounds = sightEntity.hModel->Bounds( &sightEntity );
		sightEntity.customSkin = declManager->FindSkin( "etqwport/scope_sight", false );
		sightEntity.noShadow = true;
		sightEntity.noSelfShadow = true;
		sightEntity.weaponDepthHack = true;
		sightEntity.shaderParms[ SHADERPARM_RED ] = 1.0f;
		sightEntity.shaderParms[ SHADERPARM_GREEN ] = 1.0f;
		sightEntity.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
		sightEntity.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
		sightFov = def->dict.GetFloat( "fov", "90" );
		sightName = scope;
	}
	if ( sightName.Length() == 0 ) {
		return;
	}
	float fovX, fovY;
	gameLocal.CalcFov( sightFov, fovX, fovY );
	float scaleY = idMath::Tan( DEG2RAD( view->fov_x * 0.5f ) ) / idMath::Tan( DEG2RAD( fovX * 0.5f ) );
	float scaleZ = idMath::Tan( DEG2RAD( view->fov_y * 0.5f ) ) / idMath::Tan( DEG2RAD( fovY * 0.5f ) );
	sightEntity.origin = view->vieworg;
	sightEntity.axis = view->viewaxis;
	sightEntity.axis[ 1 ] *= scaleY;
	sightEntity.axis[ 2 ] *= scaleZ;
	sightEntity.allowSurfaceInViewID = player->entityNumber + 1;
	if ( sightHandle == -1 ) {
		sightHandle = gameRenderWorld->AddEntityDef( &sightEntity );
	} else {
		gameRenderWorld->UpdateEntityDef( sightHandle, &sightEntity );
	}
}

void Etqw_PlayerSightMapShutdown( void ) {
	FreeSight();
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		scriptSights[ i ].Clear();
	}
}

static const int ETQW_ANIM_CHANNELS = 3;
static const int ETQW_ANIM_PREFIXES = 5;

struct etqwPlayerAnim_t {
	idStr					prefixes[ ETQW_ANIM_CHANNELS ][ ETQW_ANIM_PREFIXES ];
	idStr					state[ ETQW_ANIM_CHANNELS ];
	int						blendFrames[ ETQW_ANIM_CHANNELS ];
	int						lastBlendFrames[ ETQW_ANIM_CHANNELS ];
	int						thread[ ETQW_ANIM_CHANNELS ];
	bool					disabled[ ETQW_ANIM_CHANNELS ];
	bool					noFootsteps;
	idStr					weaponPrefix;
};

static etqwPlayerAnim_t		playerAnims[ MAX_CLIENTS ];

static etqwPlayerAnim_t* PlayerAnim( idPlayer* player ) {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return NULL;
	}
	return &playerAnims[ player->entityNumber ];
}

static int AnimChannel( const intptr_t* args ) {
	int channel = EventArgInt( args, 0 );
	return channel >= 0 && channel < ETQW_ANIM_CHANNELS ? channel : -1;
}

static void SetAnimPrefix( etqwPlayerAnim_t* anim, int channel, int prefix, const char* value ) {
	if ( prefix < 0 || prefix >= ETQW_ANIM_PREFIXES ) {
		return;
	}
	for ( int i = 1; i < ETQW_ANIM_CHANNELS; i++ ) {
		if ( channel == 0 || channel == i ) {
			anim->prefixes[ i ][ prefix ] = value;
		}
	}
}

static int FindPlayerAnim( idPlayer* player, etqwPlayerAnim_t* anim, int channel, const char* name ) {
	static const int AP_WEAPON = 1, AP_WEAPON_CLASS = 2, AP_STANCE = 4, AP_STANCE_ACTION = 8, AP_CHANNEL = 16;
	static const int combinations[] = {
		AP_WEAPON | AP_STANCE | AP_CHANNEL, AP_WEAPON | AP_STANCE | AP_STANCE_ACTION, AP_WEAPON | AP_STANCE_ACTION, AP_WEAPON | AP_STANCE, AP_WEAPON | AP_CHANNEL,
		AP_WEAPON_CLASS | AP_STANCE | AP_CHANNEL, AP_WEAPON_CLASS | AP_STANCE | AP_STANCE_ACTION, AP_WEAPON_CLASS | AP_STANCE_ACTION, AP_WEAPON_CLASS | AP_STANCE, AP_WEAPON_CLASS | AP_CHANNEL,
		AP_WEAPON, AP_WEAPON_CLASS, AP_CHANNEL, AP_STANCE | AP_CHANNEL, AP_STANCE | AP_STANCE_ACTION, AP_STANCE, 0
	};
	const idStr* prefixes = anim->prefixes[ channel ];
	for ( int i = 0; i < sizeof( combinations ) / sizeof( combinations[ 0 ] ); i++ ) {
		int flags = combinations[ i ];
		idStr full;
		if ( ( flags & AP_WEAPON_CLASS ) && prefixes[ 1 ].Length() ) {
			full += prefixes[ 1 ] + "_";
		}
		if ( ( flags & AP_WEAPON ) && prefixes[ 0 ].Length() ) {
			full += prefixes[ 0 ] + "_";
		}
		if ( ( flags & AP_STANCE ) && prefixes[ 2 ].Length() ) {
			full += prefixes[ 2 ] + "_";
		}
		if ( ( flags & AP_STANCE_ACTION ) && prefixes[ 3 ].Length() ) {
			full += prefixes[ 3 ] + "_";
		}
		if ( ( flags & AP_CHANNEL ) && prefixes[ 4 ].Length() ) {
			full += prefixes[ 4 ] + "_";
		}
		full += name;
		int handle = player->GetAnimator()->GetAnim( full );
		if ( handle ) {
			return handle;
		}
	}
	return 0;
}

static etqwScript::idThread* ChannelThread( idPlayer* player, etqwPlayerAnim_t* anim, int channel );
static void StartAnimState( idPlayer* player, etqwPlayerAnim_t* anim, int channel, const char* stateName, int blendFrames );

void Etqw_PlayerUpdateAnimPrefixes( idPlayer* player ) {
	etqwPlayerAnim_t* anim = PlayerAnim( player );
	if ( anim == NULL ) {
		return;
	}
	for ( int i = 1; i < ETQW_ANIM_CHANNELS; i++ ) {
		if ( anim->state[ i ].Length() && ChannelThread( player, anim, i ) == NULL ) {
			idStr stateName = anim->state[ i ];
			StartAnimState( player, anim, i, stateName, 0 );
		}
	}
	idWeapon* weapon = player->weapon.GetEntity();
	if ( weapon == NULL ) {
		return;
	}
	const char* key = weapon->spawnArgs.GetString( "etqw_anim_class_key", "anim_prefix" );
	idStr prefix = weapon->spawnArgs.GetString( key );
	idStr prefixClass = weapon->spawnArgs.GetString( va( "%s_class", key ) );
	if ( anim->weaponPrefix.Cmp( prefix + "|" + prefixClass ) ) {
		anim->weaponPrefix = prefix + "|" + prefixClass;
		SetAnimPrefix( anim, 0, 0, prefix );
		SetAnimPrefix( anim, 0, 1, prefixClass );
	}
}

bool Etqw_PlayerFootstepsDisabled( const idPlayer* player ) {
	return player->entityNumber >= 0 && player->entityNumber < MAX_CLIENTS && playerAnims[ player->entityNumber ].noFootsteps;
}

ETQW_OBJECT_EVENT( idPlayer, setPrefix ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	int channel = AnimChannel( args );
	if ( anim != NULL && channel >= 0 ) {
		SetAnimPrefix( anim, channel, EventArgInt( args, 1 ), EventArgString( args, 2 ) );
	}
}

static etqwScript::idThread* ChannelThread( idPlayer* player, etqwPlayerAnim_t* anim, int channel ) {
	etqwScript::idThread* thread = anim->thread[ channel ] > 0 ? etqwScript::idThread::GetThread( anim->thread[ channel ] ) : NULL;
	if ( thread == NULL || idStr::Cmp( thread->GetThreadName(), va( "%s_channel_%d", player->name.c_str(), channel ) ) ) {
		return NULL;
	}
	return thread;
}

static void StartAnimState( idPlayer* player, etqwPlayerAnim_t* anim, int channel, const char* stateName, int blendFrames ) {
	etqwScript::idScriptObject* object = player->GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction* func = object != NULL ? object->GetFunction( stateName ) : NULL;
	if ( func == NULL ) {
		return;
	}
	etqwScript::idThread* old = ChannelThread( player, anim, channel );
	if ( old != NULL ) {
		old->End();
	}
	anim->state[ channel ] = stateName;
	anim->blendFrames[ channel ] = blendFrames;
	anim->lastBlendFrames[ channel ] = blendFrames;
	etqwScript::sdProgramThread* thread = etqwScript::gameProgram->CreateThread();
	thread->SetName( va( "%s_channel_%d", player->name.c_str(), channel ) );
	thread->CallFunction( object, func );
	thread->DelayedStart( 0 );
	thread->GetAutoNode().AddToEnd( object->GetAutoThreads() );
	anim->thread[ channel ] = static_cast< etqwScript::idThread* >( thread )->GetThreadNum();
}

void Etqw_PlayerSetAnimState( idPlayer* player, int channel, const char* stateName, int blendFrames ) {
	etqwPlayerAnim_t* anim = PlayerAnim( player );
	if ( anim == NULL ) {
		return;
	}
	StartAnimState( player, anim, channel, stateName, blendFrames );
}

ETQW_OBJECT_EVENT( idPlayer, animState ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	int channel = AnimChannel( args );
	if ( anim == NULL || channel <= 0 ) {
		return;
	}
	idStr stateName = EventArgString( args, 1 );
	StartAnimState( self, anim, channel, stateName, EventArgInt( args, 2 ) );
}

static void PlayPlayerAnim( idPlayer* self, const intptr_t* args, bool cycle ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	int channel = AnimChannel( args );
	if ( anim == NULL || channel <= 0 ) {
		sdProgram::ReturnFloat( 0.0f );
		return;
	}
	int handle = FindPlayerAnim( self, anim, channel, EventArgString( args, 1 ) );
	if ( handle == 0 ) {
		sdProgram::ReturnFloat( 0.0f );
		return;
	}
	idAnimator* animator = self->GetAnimator();
	idAnimBlend* current = animator->CurrentAnim( channel );
	if ( current != NULL && current->AnimNum() == handle && current->GetEndTime() < 0 ) {
		sdProgram::ReturnFloat( 1.0f );
		return;
	}
	if ( cycle ) {
		animator->CycleAnim( channel, handle, gameLocal.time, FRAME2MS( anim->blendFrames[ channel ] ) );
	} else {
		animator->PlayAnim( channel, handle, gameLocal.time, FRAME2MS( anim->blendFrames[ channel ] ) );
	}
	anim->blendFrames[ channel ] = 0;
	sdProgram::ReturnFloat( 1.0f );
}

ETQW_OBJECT_EVENT( idPlayer, playAnim ) {
	PlayPlayerAnim( self, args, false );
}

ETQW_OBJECT_EVENT( idPlayer, playCycle ) {
	PlayPlayerAnim( self, args, true );
}

ETQW_OBJECT_EVENT( idPlayer, setBlendFrames ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	int channel = AnimChannel( args );
	if ( anim != NULL && channel > 0 ) {
		anim->blendFrames[ channel ] = EventArgInt( args, 1 );
		anim->lastBlendFrames[ channel ] = anim->blendFrames[ channel ];
	}
}

ETQW_OBJECT_EVENT( idPlayer, animDone ) {
	int channel = AnimChannel( args );
	if ( channel <= 0 ) {
		sdProgram::ReturnBoolean( true );
		return;
	}
	int endTime = self->GetAnimator()->CurrentAnim( channel )->GetEndTime();
	sdProgram::ReturnBoolean( endTime >= 0 && endTime - FRAME2MS( EventArgInt( args, 1 ) ) <= gameLocal.time );
}

ETQW_OBJECT_EVENT( idPlayer, disableFootsteps ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	if ( anim != NULL ) {
		anim->noFootsteps = EventArgBool( args, 0 );
	}
}

ETQW_OBJECT_EVENT( idPlayer, idleAnim ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	int channel = AnimChannel( args );
	if ( anim == NULL || channel <= 0 ) {
		sdProgram::ReturnBoolean( false );
		return;
	}
	int handle = FindPlayerAnim( self, anim, channel, EventArgString( args, 1 ) );
	idAnimator* animator = self->GetAnimator();
	idAnimBlend* current = animator->CurrentAnim( channel );
	if ( handle != 0 && current != NULL && current->AnimNum() == handle && current->GetEndTime() < 0 ) {
		sdProgram::ReturnBoolean( true );
		return;
	}
	if ( handle == 0 ) {
		sdProgram::ReturnBoolean( false );
		return;
	}
	animator->CycleAnim( channel, handle, gameLocal.time, FRAME2MS( anim->blendFrames[ channel ] ) );
	anim->blendFrames[ channel ] = 0;
	sdProgram::ReturnBoolean( true );
}

ETQW_OBJECT_EVENT( idPlayer, hasAnim ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	int channel = AnimChannel( args );
	sdProgram::ReturnBoolean( anim != NULL && channel > 0 && FindPlayerAnim( self, anim, channel, EventArgString( args, 1 ) ) != 0 );
}

ETQW_OBJECT_EVENT( idPlayer, overrideAnim ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	int channel = AnimChannel( args );
	if ( anim == NULL || channel <= 0 ) {
		return;
	}
	int other = channel == 1 ? 2 : 1;
	anim->disabled[ channel ] = true;
	self->GetAnimator()->SyncAnimChannels( channel, other, gameLocal.time, FRAME2MS( anim->lastBlendFrames[ other ] ) );
}

ETQW_OBJECT_EVENT( idPlayer, enableAnim ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	int channel = AnimChannel( args );
	if ( anim == NULL || channel <= 0 || !anim->disabled[ channel ] ) {
		return;
	}
	anim->disabled[ channel ] = false;
	int blendFrames = EventArgInt( args, 1 );
	anim->blendFrames[ channel ] = blendFrames;
	anim->lastBlendFrames[ channel ] = blendFrames;
	if ( anim->state[ channel ].Length() ) {
		idStr stateName = anim->state[ channel ];
		StartAnimState( self, anim, channel, stateName, blendFrames );
	}
}

ETQW_OBJECT_EVENT( idPlayer, getAnimState ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	int channel = AnimChannel( args );
	sdProgram::ReturnString( anim != NULL && channel > 0 ? anim->state[ channel ].c_str() : "" );
}

ETQW_OBJECT_EVENT( idPlayer, inAnimState ) {
	etqwPlayerAnim_t* anim = PlayerAnim( self );
	int channel = AnimChannel( args );
	sdProgram::ReturnBoolean( anim != NULL && channel > 0 && !anim->state[ channel ].Icmp( EventArgString( args, 1 ) ) );
}

ETQW_OBJECT_EVENT( idPlayer, adjustDeathYaw ) {
	self->viewAxis = idAngles( 0.0f, EventArgFloat( args, 0 ), 0.0f ).ToMat3() * self->viewAxis;
}

ETQW_OBJECT_EVENT( idPlayer, getProxyAllowWeapon ) {
	sdProgram::ReturnBoolean( false );
}

ETQW_OBJECT_EVENT( idPlayer, getMove ) {
	const usercmd_t& cmd = self->usercmd;
	sdProgram::ReturnVector( idVec3( cmd.forwardmove, cmd.rightmove, cmd.upmove ) * ( 1.0f / 127.0f ) );
}
