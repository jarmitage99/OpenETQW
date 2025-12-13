#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwEntities.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwIK.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwVehicleView.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Program.h"

using etqwScript::sdProgram;
using etqwScript::EventArgEntity;
using etqwScript::EventArgInt;

extern const idEventDef EV_Player_DisableWeapon;
extern const idEventDef EV_Player_EnableWeapon;

bool Etqw_ClampAngle( idAngles &newAngles, const idAngles &oldAngles, const etqwAngleClamp_t &clamp, int index, float msec, float epsilon );

struct etqwUsablePosition_t {
	idEntityPtr< idPlayer >	player;
	jointHandle_t			attachJoint;
	idVec3					viewOffset;
	idMat3					viewAxis;
	bool					showPlayer;
	bool					takesDamage;
	float					fov;
	idStr					playerAnim;
	etqwAngleClamp_t		clampYaw;
	etqwAngleClamp_t		clampPitch;
};

struct etqwUsableInterface_s {
	idList< etqwUsablePosition_t >	positions;
	idVec3							originalPos;
};

static idLinkList< etqwScriptEntity >	postThinkEntities;

void etqwScriptEntity::AddToPostThink( void ) {
	postThinkNode.AddToEnd( postThinkEntities );
}

void Etqw_ScriptEntityPostThink( void ) {
	Etqw_UpdateScriptEntityHelpers( false );
	etqwScriptEntity* next;
	for ( etqwScriptEntity* ent = postThinkEntities.Next(); ent != NULL; ent = next ) {
		next = ent->postThinkNode.Next();
		ent->PostThink();
	}
	Etqw_UpdateScriptEntityHelpers( true );
}

void etqwScriptEntity::PostThink( void ) {
	if ( usable != NULL ) {
		for ( int i = 0; i < usable->positions.Num(); i++ ) {
			idPlayer* player = usable->positions[ i ].player.GetEntity();
			if ( player != NULL && ( player->health <= 0 || player->IsInLimbo() ) ) {
				ExitPlayer( player, true );
			}
		}
	}
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "OnPostThink" ) : NULL;
	if ( func != NULL ) {
		etqwScript::sdScriptHelper helper;
		object->CallNonBlockingScriptEvent( func, helper );
	}
	Present();
}

static void InitClamp( const idDict& info, const char* key, const char* rateKey, etqwAngleClamp_t& clamp ) {
	clamp.Clear();
	clamp.enabled = info.GetVec2( key, "0 0", clamp.extents );
	clamp.limitRate = info.GetFloat( rateKey, "0", clamp.rate[ 0 ] );
}

void etqwScriptEntity::InitUsableInterface( void ) {
	FreeUsableInterface();
	usable = new etqwUsableInterface_s;
	usable->originalPos.Zero();
	int count = spawnArgs.GetInt( "num_positions" );
	for ( int i = 0; i < count; i++ ) {
		const char* infoName = spawnArgs.GetString( va( "str_position%i", i ) );
		const idDeclEtqwStringMap* map = static_cast< const idDeclEtqwStringMap* >( declManager->FindType( DECL_ETQW_STRINGMAP, infoName, false ) );
		if ( map == NULL ) {
			gameLocal.Error( "sdScriptedUsableInterface::Init Invalid Info '%s'", infoName );
		}
		const idDict& info = map->dict;
		etqwUsablePosition_t& position = usable->positions.Alloc();
		position.showPlayer = info.GetBool( "show_player", "0" );
		position.takesDamage = info.GetBool( "take_damage", "0" );
		position.fov = info.GetFloat( "fov", "90" );
		position.playerAnim = info.GetString( "player_anim", "VehicleDefault" );
		position.viewOffset.Zero();
		position.viewAxis.Identity();
		const char* jointName = info.GetString( "joint_view" );
		if ( jointName[ 0 ] != '\0' ) {
			jointHandle_t cameraJoint = animator.GetJointHandle( jointName );
			if ( cameraJoint == INVALID_JOINT ) {
				gameLocal.Warning( "sdScriptedUsableInterface::sdPosition::Init Invalid Camera Joint '%s'", jointName );
			} else {
				animator.GetJointTransform( cameraJoint, gameLocal.time, position.viewOffset, position.viewAxis );
			}
		}
		InitClamp( info, "clamp_yaw", "clamp_yaw_rate", position.clampYaw );
		InitClamp( info, "clamp_pitch", "clamp_pitch_rate", position.clampPitch );
		position.attachJoint = animator.GetJointHandle( info.GetString( "attach_joint" ) );
	}
}

void etqwScriptEntity::FreeUsableInterface( void ) {
	if ( usable == NULL ) {
		return;
	}
	for ( int i = 0; i < usable->positions.Num(); i++ ) {
		idPlayer* player = usable->positions[ i ].player.GetEntity();
		if ( player != NULL ) {
			ExitPlayer( player, true );
		}
	}
	delete usable;
	usable = NULL;
}

idPlayer* etqwScriptEntity::GetBoundPlayer( int index ) const {
	if ( usable == NULL || index < 0 || index >= usable->positions.Num() ) {
		return NULL;
	}
	return usable->positions[ index ].player.GetEntity();
}

int etqwScriptEntity::GetPlayerPosition( const idPlayer* player ) const {
	if ( usable == NULL || player == NULL ) {
		return -1;
	}
	for ( int i = 0; i < usable->positions.Num(); i++ ) {
		if ( usable->positions[ i ].player.GetEntity() == player ) {
			return i;
		}
	}
	return -1;
}

etqwScriptEntity* Etqw_PlayerScriptProxy( const idPlayer* player ) {
	idEntity* master = player->GetBindMaster();
	if ( master == NULL || !master->IsType( etqwScriptEntity::Type ) ) {
		return NULL;
	}
	etqwScriptEntity* proxy = static_cast< etqwScriptEntity* >( master );
	return proxy->GetPlayerPosition( player ) >= 0 ? proxy : NULL;
}

static void CallPlayerFunction( etqwScriptEntity* self, const char* name, idPlayer* player ) {
	etqwScript::idScriptObject* object = self->GetEtqwScriptObject();
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( name ) : NULL;
	if ( func == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( player->GetEtqwScriptObject() );
	object->CallNonBlockingScriptEvent( func, helper );
}

bool etqwScriptEntity::FindPositionForPlayer( idPlayer* player ) {
	if ( usable == NULL || GetPlayerPosition( player ) >= 0 || player->GetBindMaster() != NULL ) {
		return false;
	}
	for ( int i = 0; i < usable->positions.Num(); i++ ) {
		etqwUsablePosition_t& position = usable->positions[ i ];
		if ( position.player.GetEntity() != NULL ) {
			continue;
		}
		idMat3 playerAxes = player->viewAngles.ToMat3() * GetPhysics()->GetAxis().Transpose();
		usable->originalPos = player->GetPhysics()->GetOrigin();
		position.player = player;
		idVec3 org = GetPhysics()->GetOrigin();
		idMat3 axis;
		if ( position.attachJoint != INVALID_JOINT ) {
			GetJointWorldTransform( position.attachJoint, gameLocal.time, org, axis );
		}
		player->GetPhysics()->SetOrigin( org );
		player->GetPhysics()->SetLinearVelocity( vec3_origin );
		if ( position.attachJoint != INVALID_JOINT ) {
			player->BindToJoint( this, position.attachJoint, false );
		} else {
			player->Bind( this, false );
		}
		player->GetPhysics()->DisableClip();
		player->ProcessEvent( &EV_Player_DisableWeapon );
		if ( position.showPlayer ) {
			player->Show();
			if ( player->weapon.GetEntity() != NULL ) {
				player->weapon.GetEntity()->HideWorldModel();
			}
		} else {
			player->Hide();
		}
		player->SetViewAngles( playerAxes.ToAngles() );
		const char* fsmName = position.playerAnim.Length() ? position.playerAnim.c_str() : "VehicleDefault";
		Etqw_PlayerSetAnimState( player, ANIMCHANNEL_LEGS, va( "Legs_%s", fsmName ), 4 );
		Etqw_PlayerSetAnimState( player, ANIMCHANNEL_TORSO, va( "Torso_%s", fsmName ), 4 );
		BecomeActive( TH_PHYSICS );
		OnPlayerEntered( player, i );
		CallPlayerFunction( this, "OnEnter", player );
		return true;
	}
	return false;
}

bool etqwScriptEntity::ExitPlayer( idPlayer* player, bool force ) {
	int index = GetPlayerPosition( player );
	if ( index < 0 ) {
		return true;
	}
	OnPlayerExited( player, index );
	CallPlayerFunction( this, "OnExit", player );
	usable->positions[ index ].player = NULL;
	idAngles angles = player->viewAngles;
	Etqw_ClearPlayerIKJoints( player );
	player->Unbind();
	player->GetPhysics()->EnableClip();
	player->GetPhysics()->SetOrigin( usable->originalPos );
	player->GetPhysics()->SetLinearVelocity( vec3_origin );
	player->SetViewAngles( angles );
	player->Show();
	player->ProcessEvent( &EV_Player_EnableWeapon );
	etqwScript::idScriptObject* playerObject = player->GetEtqwScriptObject();
	const sdProgram::sdFunction* idle = playerObject != NULL ? playerObject->GetFunction( "EnterAnimState_Idle" ) : NULL;
	if ( idle != NULL ) {
		etqwScript::sdScriptHelper helper;
		playerObject->CallNonBlockingScriptEvent( idle, helper );
	}
	return true;
}

bool etqwScriptEntity::OnUsed( idPlayer* player, float distance ) {
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "OnUsed" ) : NULL;
	if ( func == NULL || player->GetEtqwScriptObject() == NULL ) {
		return false;
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( player->GetEtqwScriptObject() );
	helper.Push( distance );
	object->CallNonBlockingScriptEvent( func, helper );
	return etqwScript::gameProgram->GetReturnedFloat() != 0.0f;
}

bool etqwScriptEntity::GetPlayerView( const idPlayer* player, idVec3& origin, idMat3& axis, float& fov ) const {
	int index = GetPlayerPosition( player );
	if ( index < 0 ) {
		return false;
	}
	const etqwUsablePosition_t& position = usable->positions[ index ];
	const idVec3& viewOrg = GetPhysics()->GetOrigin();
	const idMat3& viewAxis = GetPhysics()->GetAxis();
	idMat3 temp = idAngles( 0.0f, player->viewAngles.yaw, 0.0f ).ToMat3();
	origin = viewOrg + temp * ( viewAxis * position.viewOffset );
	axis = player->viewAngles.ToMat3() * ( viewAxis * position.viewAxis );
	fov = position.fov;
	return true;
}

void etqwScriptEntity::ClampPlayerViewAngles( idPlayer* player, const idAngles& oldViewAngles ) const {
	int index = GetPlayerPosition( player );
	if ( index < 0 ) {
		return;
	}
	const etqwUsablePosition_t& position = usable->positions[ index ];
	idAngles outputAngles = player->viewAngles;
	Etqw_ClampAngle( outputAngles, oldViewAngles, position.clampYaw, 1, gameLocal.msec, 0.0f );
	Etqw_ClampAngle( outputAngles, oldViewAngles, position.clampPitch, 0, gameLocal.msec, 0.0f );
	player->viewAngles = outputAngles;
}

ETQW_OBJECT_EVENT( idPlayer, setViewAngles ) {
	const idVec3& angles = etqwScript::EventArgVector( args, 0 );
	self->SetViewAngles( idAngles( angles.x, angles.y, angles.z ) );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, getBoundPlayer ) {
	sdProgram::ReturnEntity( self->GetBoundPlayer( EventArgInt( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, removeBoundPlayer ) {
	idEntity* other = EventArgEntity( args, 0 );
	if ( other == NULL || !other->IsType( idPlayer::Type ) ) {
		gameLocal.Warning( "sdScriptEntity::Event_RemoveBoundPlayer Object Passed was not a Player" );
		return;
	}
	self->ExitPlayer( static_cast< idPlayer* >( other ), true );
}
