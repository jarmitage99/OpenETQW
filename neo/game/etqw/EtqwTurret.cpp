#include "sys/platform.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwTurret.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwTeams.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Program.h"

using etqwScript::sdProgram;
using etqwScript::EventArgEntity;
using etqwScript::EventArgFloat;
using etqwScript::EventArgBool;

CLASS_DECLARATION( etqwScriptEntity, etqwDefenceTurret )
END_CLASS

etqwDefenceTurret::etqwDefenceTurret( void ) {
	disabled = false;
	hasTarget = false;
	attacking = false;
	acquireWaitTime = SEC2MS( 0.5f );
	startTurn = 0;
	nextTargetAcquireTime = 0;
	netTargetSpawnId = 0;
}

etqwDefenceTurret::~etqwDefenceTurret( void ) {
	target = NULL;
}

static void InitAngleInfo( const char* name, etqwAngleClamp_t& info, const idDeclEtqwStringMap* map ) {
	const idDict& dict = map->dict;
	info.Clear();
	const char* soundName = dict.GetString( va( "snd_%s_turn", name ) );
	info.sound = soundName[ 0 ] != '\0' ? declManager->FindSound( soundName, false ) : NULL;
	bool minRate = dict.GetFloat( va( "min_%s_turn", name ), "", info.rate[ 0 ] );
	bool maxRate = dict.GetFloat( va( "max_%s_turn", name ), "", info.rate[ 1 ] );
	if ( minRate ) {
		if ( maxRate ) {
			info.limitRate = true;
		} else {
			gameLocal.Error( "sdDefenceTurret::InitAngleInfo Min rate set with no Max rate set in '%s'", map->GetName() );
		}
	} else if ( maxRate ) {
		gameLocal.Error( "sdDefenceTurret::InitAngleInfo Max rate set with no Min rate set in '%s'", map->GetName() );
	}
	bool minLimit = dict.GetFloat( va( "min_%s", name ), "0", info.extents[ 0 ] );
	bool maxLimit = dict.GetFloat( va( "max_%s", name ), "0", info.extents[ 1 ] );
	if ( minLimit ) {
		if ( maxLimit ) {
			info.enabled = true;
		} else {
			gameLocal.Error( "sdDefenceTurret::InitAngleInfo Min limit set with no Max limit set in '%s'", map->GetName() );
		}
	} else if ( maxLimit ) {
		gameLocal.Error( "sdDefenceTurret::InitAngleInfo Max limit set with no Min limit set in '%s'", map->GetName() );
	}
}

void etqwDefenceTurret::Spawn( void ) {
	const char* aimDataName = spawnArgs.GetString( "str_aim_data" );
	const idDeclEtqwStringMap* aimData = static_cast< const idDeclEtqwStringMap* >( declManager->FindType( DECL_ETQW_STRINGMAP, aimDataName, false ) );
	if ( aimData == NULL ) {
		gameLocal.Error( "sdDefenceTurret::Spawn No Aim Data" );
	}
	etqwAngleClamp_t yawInfo;
	etqwAngleClamp_t pitchInfo;
	InitAngleInfo( "yaw", yawInfo, aimData );
	InitAngleInfo( "pitch", pitchInfo, aimData );
	const idDict& dict = aimData->dict;
	int anim = 1;
	const char* deployedAnim = dict.GetString( "deployed_anim" );
	if ( deployedAnim[ 0 ] != '\0' ) {
		anim = animator.GetAnim( deployedAnim );
	}
	jointHandle_t yawJoint = animator.GetJointHandle( dict.GetString( "joint_yaw" ) );
	jointHandle_t pitchJoint = animator.GetJointHandle( dict.GetString( "joint_pitch" ) );
	jointHandle_t barrelJoint = animator.GetJointHandle( dict.GetString( "joint_barrel" ) );
	aimer.Init( this, dict.GetBool( "fix_barrel" ), dict.GetBool( "invert_pitch" ), anim, yawJoint, pitchJoint, barrelJoint, INVALID_JOINT, yawInfo, pitchInfo );
	if ( !postThinkNode.InList() ) {
		AddToPostThink();
	}
}

void etqwDefenceTurret::PostThink( void ) {
	if ( !disabled ) {
		UpdateTarget();
		if ( gameLocal.time >= startTurn ) {
			aimer.Update( gameLocal.msec );
		}
	}
	etqwScriptEntity::PostThink();
}

void etqwDefenceTurret::WriteToSnapshot( idBitMsgDelta &msg ) const {
	etqwScriptEntity::WriteToSnapshot( msg );
	idEntity* targetEntity = target.GetEntity();
	msg.WriteBits( targetEntity != NULL ? gameLocal.GetSpawnId( targetEntity ) : 0, 32 );
}

void etqwDefenceTurret::ReadFromSnapshot( const idBitMsgDelta &msg ) {
	etqwScriptEntity::ReadFromSnapshot( msg );
	netTargetSpawnId = msg.ReadBits( 32 );
}

void etqwDefenceTurret::ClientPredictionThink( void ) {
	idEntityPtr< idEntity > targetEntity;
	targetEntity.SetSpawnId( netTargetSpawnId );
	SetTargetEntity( targetEntity.GetEntity() );
	if ( gameLocal.isNewFrame && !disabled ) {
		UpdateTarget();
		aimer.Update( gameLocal.msec );
	}
	etqwScriptEntity::ClientPredictionThink();
}

void etqwDefenceTurret::UpdatePlayerTarget( idPlayer* player ) {
	const renderView_t* view = player->GetRenderView();
	idVec3 start;
	idMat3 axis;
	float fov;
	if ( !GetPlayerView( player, start, axis, fov ) ) {
		if ( view != NULL ) {
			start = view->vieworg;
			axis = view->viewaxis;
		} else {
			player->GetViewPos( start, axis );
		}
	}
	idVec3 targetPos = start + axis[ 0 ] * 4096.0f;
	trace_t trace;
	gameLocal.clip.TracePoint( trace, start, targetPos, MASK_SHOT_RENDERMODEL, this );
	aimer.SetTarget( trace.endpos );
	aimer.LockTarget( gameLocal.msec );
	if ( gameLocal.usercmds[ player->entityNumber ].buttons & BUTTON_ATTACK ) {
		BeginAttack();
	} else {
		EndAttack();
	}
}

bool etqwDefenceTurret::ValidateTarget( void ) {
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "OnValidateTarget" ) : NULL;
	if ( func == NULL ) {
		return false;
	}
	etqwScript::sdScriptHelper helper;
	object->CallNonBlockingScriptEvent( func, helper );
	return etqwScript::gameProgram->GetReturnedFloat() != 0.0f;
}

bool etqwDefenceTurret::InFiringRange( const idVec3& targetPos ) {
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "InFiringRange" ) : NULL;
	if ( func == NULL ) {
		return false;
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( targetPos );
	object->CallNonBlockingScriptEvent( func, helper );
	return etqwScript::gameProgram->GetReturnedBoolean();
}

void etqwDefenceTurret::UpdateTarget( void ) {
	etqwGameRules* rules = Etqw_GetRules();
	if ( rules != NULL && rules->GetState() == etqwGameRules::GS_GAMEREVIEW ) {
		SetTargetEntity( NULL );
		return;
	}
	idPlayer* controller = GetBoundPlayer( 0 );
	if ( controller != NULL ) {
		UpdatePlayerTarget( controller );
		return;
	}
	if ( hasTarget ) {
		idEntity* targetEntity = target.GetEntity();
		if ( targetEntity == NULL ) {
			SetTargetEntity( NULL );
			return;
		}
		idVec3 targetPos = GetTargetPosition( targetEntity );
		aimer.SetTarget( targetPos );
		bool inFireRange = InFiringRange( targetPos );
		if ( inFireRange && aimer.TargetClose() ) {
			BeginAttack();
		} else {
			EndAttack();
		}
		if ( !gameLocal.isClient && gameLocal.time >= nextTargetAcquireTime ) {
			if ( !ValidateTarget() ) {
				SetTargetEntity( NULL );
				return;
			}
			if ( !inFireRange ) {
				AcquireTarget();
			}
			nextTargetAcquireTime = gameLocal.time + acquireWaitTime;
		}
		return;
	}
	if ( gameLocal.time < nextTargetAcquireTime ) {
		return;
	}
	AcquireTarget();
	nextTargetAcquireTime = gameLocal.time + acquireWaitTime;
}

void etqwDefenceTurret::SetTargetEntity( idEntity* entity ) {
	idEntity* oldEntity = target.GetEntity();
	if ( oldEntity == entity ) {
		return;
	}
	target = entity;
	if ( entity != NULL ) {
		hasTarget = true;
	} else {
		hasTarget = false;
		aimer.ClearTarget();
		EndAttack();
	}
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	if ( object == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( oldEntity != NULL ? oldEntity->GetEtqwScriptObject() : NULL );
	helper.Push( entity != NULL ? entity->GetEtqwScriptObject() : NULL );
	object->CallNonBlockingScriptEvent( object->GetFunction( "OnSetTarget" ), helper );
}

void etqwDefenceTurret::OnPlayerEntered( idPlayer* player, int index ) {
	if ( index != 0 ) {
		return;
	}
	SetTargetEntity( NULL );
}

void etqwDefenceTurret::OnPlayerExited( idPlayer* player, int index ) {
	if ( index != 0 ) {
		return;
	}
	aimer.ClearTarget();
	EndAttack();
}

void etqwDefenceTurret::AcquireTarget( void ) {
	if ( gameLocal.isClient ) {
		return;
	}
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "OnAcquireTarget" ) : NULL;
	if ( func == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper helper;
	object->CallNonBlockingScriptEvent( func, helper );
	etqwScript::idScriptObject* result = etqwScript::gameProgram->GetReturnedObject();
	idClass* cls = result != NULL ? result->GetClass() : NULL;
	if ( cls == NULL || !cls->IsType( idEntity::Type ) ) {
		return;
	}
	SetTargetEntity( static_cast< idEntity* >( cls ) );
}

void etqwDefenceTurret::EndAttack( void ) {
	if ( !attacking ) {
		return;
	}
	attacking = false;
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	if ( object != NULL ) {
		object->CallEvent( "OnEndAttack" );
	}
}

void etqwDefenceTurret::BeginAttack( void ) {
	if ( attacking ) {
		return;
	}
	attacking = true;
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	if ( object != NULL ) {
		object->CallEvent( "OnBeginAttack" );
	}
}

void etqwDefenceTurret::SetDisabled( bool value ) {
	if ( value == disabled ) {
		return;
	}
	disabled = value;
	if ( disabled ) {
		EndAttack();
		SetTargetEntity( NULL );
	}
}

idVec3 etqwDefenceTurret::GetTargetPosition( idEntity* entity ) {
	idPhysics* physics = entity->GetPhysics();
	return physics->GetOrigin() + ( physics->GetBounds().GetCenter() * physics->GetAxis() );
}

ETQW_OBJECT_EVENT( etqwDefenceTurret, setDisabled ) {
	self->SetDisabled( EventArgBool( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwDefenceTurret, isDisabled ) {
	sdProgram::ReturnBoolean( self->IsDisabled() );
}

ETQW_OBJECT_EVENT( etqwDefenceTurret, getTargetPosition ) {
	idEntity* other = EventArgEntity( args, 0 );
	if ( other == NULL ) {
		sdProgram::ReturnVector( vec3_origin );
		return;
	}
	sdProgram::ReturnVector( etqwDefenceTurret::GetTargetPosition( other ) );
}

ETQW_OBJECT_EVENT( etqwDefenceTurret, getEnemy ) {
	sdProgram::ReturnEntity( self->GetTargetEntity() );
}

ETQW_OBJECT_EVENT( etqwDefenceTurret, setTurretEnemy ) {
	if ( gameLocal.isClient ) {
		return;
	}
	self->SetStartTurn( gameLocal.time + SEC2MS( EventArgFloat( args, 1 ) ) );
	self->SetTargetEntity( EventArgEntity( args, 0 ) );
}
