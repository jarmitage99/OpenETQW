#include "sys/platform.h"
#include "framework/DeclManager.h"
#include "sound/sound.h"
#include "renderer/RenderWorld.h"
#include "Game_local.h"
#include "Entity.h"
#include "AFEntity.h"
#include "Player.h"
#include "Weapon.h"
#include "Mover.h"
#include "Moveable.h"
#include "Misc.h"
#include "Trigger.h"
#include "physics/Physics_RigidBody.h"
#include "physics/Physics_RigidBodyMultiple.h"
#include "physics/Physics_SimpleRigidBody.h"
#include "physics/Physics_Parametric.h"
#include "bse/BSE.h"

#include "etqw/EtqwEntities.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwClasses.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwDamage.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwBotWorld.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Thread.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgString;
using etqwScript::EventArgBool;
using etqwScript::EventArgEntity;
using etqwScript::EventArgVector;
using etqwScript::EventArgObject;

static const float ETQW_MAX_WORLD_SIZE = 128 * 1024;

ETQW_OBJECT_EVENT( idClass, isClass ) {
	idTypeInfo* type = idClass::GetType( EventArgInt( args, 0 ) );
	sdProgram::ReturnInteger( type != NULL && self->IsType( *type ) ? 1 : 0 );
}

ETQW_OBJECT_EVENT( idEntity, addForce ) {
	idPhysics* physics = self->GetPhysics();
	physics->AddForce( 0, physics->GetOrigin(), EventArgVector( args, 0 ) );
}

ETQW_OBJECT_EVENT( idEntity, addForceAt ) {
	self->GetPhysics()->AddForce( 0, EventArgVector( args, 1 ), EventArgVector( args, 0 ) );
}

ETQW_OBJECT_EVENT( idEntity, addTorque ) {
	const idVec3& torque = EventArgVector( args, 0 );
	idPhysics* physics = self->GetPhysics();
	if ( physics->IsType( sdPhysics_RigidBodyMultiple::Type ) ) {
		static_cast< sdPhysics_RigidBodyMultiple* >( physics )->AddTorque( torque );
		return;
	}
	float length = torque.Length();
	if ( length < idMath::FLT_EPSILON ) {
		return;
	}
	idVec3 lever, unused;
	( torque / length ).NormalVectors( lever, unused );
	idVec3 force = torque.Cross( lever );
	const idVec3& origin = physics->GetOrigin();
	physics->AddForce( 0, origin + lever, force * 0.5f );
	physics->AddForce( 0, origin - lever, -force * 0.5f );
}

ETQW_OBJECT_EVENT( idEntity, disableGravity ) {
	if ( EventArgBool( args, 0 ) ) {
		self->GetPhysics()->SetGravity( vec3_origin );
	} else {
		self->GetPhysics()->SetGravity( gameLocal.GetGravity() );
	}
}

ETQW_OBJECT_EVENT( idEntity, enableImpact ) {
	idPhysics* physics = self->GetPhysics();
	if ( physics->IsType( idPhysics_RigidBody::Type ) ) {
		static_cast< idPhysics_RigidBody* >( physics )->EnableImpact();
	} else if ( physics->IsType( sdPhysics_SimpleRigidBody::Type ) ) {
		static_cast< sdPhysics_SimpleRigidBody* >( physics )->EnableImpact();
	}
}

ETQW_OBJECT_EVENT( idEntity, enablePhysics ) {
	self->GetPhysics()->EnableClip();
}

ETQW_OBJECT_EVENT( idEntity, getGravityNormal ) {
	sdProgram::ReturnVector( self->GetPhysics()->GetGravityNormal() );
}

ETQW_OBJECT_EVENT( idEntity, setSize ) {
	self->GetPhysics()->SetClipBox( idBounds( EventArgVector( args, 0 ), EventArgVector( args, 1 ) ), 1.0f );
}

ETQW_OBJECT_EVENT( idEntity, getShaderParm ) {
	int parm = EventArgInt( args, 0 );
	if ( parm < 0 || parm >= MAX_ENTITY_SHADER_PARMS ) {
		gameLocal.Warning( "shader parm index (%d) out of range", parm );
		sdProgram::ReturnFloat( 0.0f );
		return;
	}
	sdProgram::ReturnFloat( self->GetRenderEntity()->shaderParms[ parm ] );
}

ETQW_OBJECT_EVENT( idEntity, setColor ) {
	self->SetColor( EventArgFloat( args, 0 ), EventArgFloat( args, 1 ), EventArgFloat( args, 2 ) );
}

ETQW_OBJECT_EVENT( idEntity, getColor ) {
	idVec3 color;
	self->GetColor( color );
	sdProgram::ReturnVector( color );
}

ETQW_OBJECT_EVENT( idEntity, setChannelFlags ) {
	idSoundEmitter* emitter = self->GetSoundEmitter();
	if ( emitter == NULL ) {
		return;
	}
	soundShaderParms_t parms;
	memset( &parms, 0, sizeof( parms ) );
	parms.soundShaderFlags = EventArgInt( args, 1 );
	emitter->ModifySound( static_cast< s_channelType >( EventArgInt( args, 0 ) ), &parms );
}

ETQW_OBJECT_EVENT( idEntity, distanceTo ) {
	idEntity* other = EventArgEntity( args, 0 );
	if ( other == NULL ) {
		sdProgram::ReturnFloat( ETQW_MAX_WORLD_SIZE );
		return;
	}
	sdProgram::ReturnFloat( ( self->GetPhysics()->GetOrigin() - other->GetPhysics()->GetOrigin() ).LengthFast() );
}

ETQW_OBJECT_EVENT( idEntity, distanceToPoint ) {
	sdProgram::ReturnFloat( ( self->GetPhysics()->GetOrigin() - EventArgVector( args, 0 ) ).LengthFast() );
}

static idList< int >	crosshairIgnored;
static idList< int >	crosshairDisabled;

static idEntity* EntityForSpawnId( int spawnId ) {
	idEntityPtr< idEntity > ptr;
	ptr.SetSpawnId( spawnId );
	return ptr.GetEntity();
}

ETQW_OBJECT_EVENT( idEntity, disableCrosshairTrace ) {
	int spawnId = gameLocal.GetSpawnId( self );
	if ( EventArgBool( args, 0 ) ) {
		crosshairIgnored.AddUnique( spawnId );
	} else {
		crosshairIgnored.Remove( spawnId );
	}
}

void Etqw_CrosshairTraceIgnore( bool ignore ) {
	if ( !ignore ) {
		for ( int i = 0; i < crosshairDisabled.Num(); i++ ) {
			idEntity* ent = EntityForSpawnId( crosshairDisabled[ i ] );
			if ( ent != NULL ) {
				ent->GetPhysics()->EnableClip();
			}
		}
		crosshairDisabled.SetNum( 0, false );
		return;
	}
	for ( int i = 0; i < crosshairIgnored.Num(); ) {
		idEntity* ent = EntityForSpawnId( crosshairIgnored[ i ] );
		if ( ent == NULL ) {
			crosshairIgnored.RemoveIndex( i );
			continue;
		}
		idClipModel* clip = ent->GetPhysics()->GetClipModel();
		if ( clip != NULL && clip->IsEnabled() ) {
			ent->GetPhysics()->DisableClip();
			crosshairDisabled.Append( crosshairIgnored[ i ] );
		}
		i++;
	}
}

ETQW_OBJECT_EVENT( idEntity, dispose ) {
	self->Hide();
	self->GetPhysics()->DisableClip();
	self->PostEventMS( &EV_Remove, 0 );
}

ETQW_OBJECT_EVENT( idEntity, enableAxisBind ) {
	bool enabled = EventArgBool( args, 0 );
	if ( self->IsType( rvEffect::Type ) ) {
		if ( !enabled ) {
			static_cast< rvEffect* >( self )->DetachRotationBind();
		}
		return;
	}
	idEntity* master = self->GetBindMaster();
	if ( master == NULL || self->fl.bindOrientated == enabled ) {
		return;
	}
	self->fl.bindOrientated = enabled;
	self->GetPhysics()->SetMaster( master, enabled );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, animationName ) {
	const idAnim* anim = self->GetAnimator()->GetAnim( EventArgInt( args, 0 ) );
	sdProgram::ReturnString( anim != NULL ? anim->Name() : "" );
}

static void ProcessDoomEvent( idEntity* self, const char* name ) {
	const idEventDef* ev = idEventDef::FindEvent( name );
	if ( ev != NULL && self->RespondsTo( *ev ) ) {
		self->ProcessEvent( ev );
	}
}

ETQW_OBJECT_EVENT( idEntity, removeBinds ) {
	ProcessDoomEvent( self, "removeBinds" );
}

ETQW_OBJECT_EVENT( idMoveable, becomeNonSolid ) {
	ProcessDoomEvent( self, "becomeNonSolid" );
}

ETQW_OBJECT_EVENT( idMoveable, enableDamage ) {
	const idEventDef* ev = idEventDef::FindEvent( "enableDamage" );
	if ( ev != NULL ) {
		self->ProcessEvent( ev, EventArgBool( args, 0 ) ? 1.0f : 0.0f );
	}
}

ETQW_OBJECT_EVENT( idForceField, toggle ) {
	ProcessDoomEvent( self, "Toggle" );
}

ETQW_OBJECT_EVENT( idAnimated, startRagdoll ) {
	self->StartRagdoll();
}

ETQW_OBJECT_EVENT( idTrigger, enable ) {
	self->Enable();
}

ETQW_OBJECT_EVENT( idMover_Binary, enable ) {
	for ( idMover_Binary* slave = self->GetMoveMaster(); slave != NULL; slave = slave->GetActivateChain() ) {
		slave->Enable( true );
	}
}

ETQW_OBJECT_EVENT( idMover_Binary, getMoveMaster ) {
	sdProgram::ReturnEntity( self->GetMoveMaster() );
}

ETQW_OBJECT_EVENT( idMover_Binary, getNextSlave ) {
	sdProgram::ReturnEntity( self->GetActivateChain() );
}

ETQW_OBJECT_EVENT( idMover_Binary, setToggle ) {
	self->spawnArgs.SetBool( "toggle", EventArgBool( args, 0 ) );
}

ETQW_OBJECT_EVENT( idDoor, close ) {
	self->Close();
}

ETQW_OBJECT_EVENT( idDoor, isOpen ) {
	sdProgram::ReturnBoolean( self->IsOpen() );
}

ETQW_OBJECT_EVENT( idDoor, isClosed ) {
	sdProgram::ReturnBoolean( self->EtqwMoverState() == MOVER_POS1 );
}

ETQW_OBJECT_EVENT( idDoor, isOpening ) {
	sdProgram::ReturnBoolean( self->EtqwMoverState() == MOVER_1TO2 );
}

ETQW_OBJECT_EVENT( idDoor, isClosing ) {
	sdProgram::ReturnBoolean( self->EtqwMoverState() == MOVER_2TO1 );
}

ETQW_OBJECT_EVENT( idWeapon, disableClamp ) {
	self->etqwClampEnabled = false;
}

ETQW_OBJECT_EVENT( idPlayer, syncAnim ) {
	self->GetAnimator()->SyncAnimChannels( EventArgInt( args, 0 ), EventArgInt( args, 1 ), gameLocal.time, FRAME2MS( EventArgInt( args, 2 ) ) );
}

ETQW_OBJECT_EVENT( idPlayer, getState ) {
	etqwScript::idThread* thread = self->etqwStateThread != -1 ? etqwScript::idThread::GetThread( self->etqwStateThread ) : NULL;
	idStr prefix = self->name + "_";
	if ( thread == NULL || idStr::Cmpn( thread->GetThreadName(), prefix.c_str(), prefix.Length() ) != 0 ) {
		sdProgram::ReturnString( "" );
		return;
	}
	sdProgram::ReturnString( thread->GetThreadName() + prefix.Length() );
}

void Etqw_GivenPlayerClass( idPlayer* player, idStr& className, int& option ) {
	idDict& args = player->spawnArgs;
	const char* given = args.GetString( "etqw_given_class" );
	if ( given[ 0 ] == '\0' ) {
		return;
	}
	bool choiceKept = idStr::Icmp( args.GetString( "etqw_given_choice" ), className ) == 0 && args.GetInt( "etqw_given_choice_option" ) == option;
	if ( !choiceKept || Etqw_FindPlayerClass( given, args.GetString( "etqw_team" ) ) == NULL ) {
		args.Delete( "etqw_given_class" );
		return;
	}
	className = given;
	option = args.GetInt( "etqw_given_option" );
}

static void ApplyPlayerClass( idPlayer* player, const char* className, int option ) {
	idDict& args = player->spawnArgs;
	if ( args.GetString( "etqw_given_class" )[ 0 ] == '\0' ) {
		args.Set( "etqw_given_choice", Etqw_ClientClass( player->entityNumber ) );
		args.SetInt( "etqw_given_choice_option", Etqw_ClientClassOption( player->entityNumber ) );
	}
	args.Set( "etqw_given_class", className );
	args.SetInt( "etqw_given_option", option );
	idStr oldModel = player->spawnArgs.GetString( "model" );
	Etqw_SetPlayerClassArgs( player->spawnArgs, className, option );
	if ( oldModel.Icmp( player->spawnArgs.GetString( "model" ) ) != 0 ) {
		player->SetModel( player->spawnArgs.GetString( "model" ) );
	}
	Etqw_SetupPlayerWeapons( player->spawnArgs, player->etqwAmmo, player );
	player->inventory.weapons = 0;
	for ( int i = 0; i < MAX_WEAPONS; i++ ) {
		player->inventory.clip[ i ] = -1;
	}
	player->inventory.Give( player, player->spawnArgs, "weapon", player->spawnArgs.GetString( "weapon" ), NULL, false );
	player->SelectWeapon( player->spawnArgs.GetInt( "current_weapon" ), true );
	Etqw_SendClientTeam( player->entityNumber, -1 );
}

void Etqw_GivePlayerClass( idPlayer* player, const char* className, int option ) {
	const idDict& args = player->spawnArgs;
	if ( Etqw_FindPlayerClass( className, args.GetString( "etqw_team" ) ) == NULL ) {
		return;
	}
	if ( idStr::Icmp( args.GetString( "etqw_class" ), className ) != 0 || args.GetInt( "etqw_class_option" ) != option ) {
		ApplyPlayerClass( player, className, option );
	}
}

ETQW_OBJECT_EVENT( idPlayer, giveClass ) {
	if ( self->spectating ) {
		return;
	}
	const idDeclEtqwGeneric* playerClass = Etqw_FindPlayerClass( EventArgString( args, 0 ), self->spawnArgs.GetString( "etqw_team" ) );
	if ( playerClass == NULL ) {
		gameLocal.Warning( "giveClass: player '%s' can't get class '%s'", self->name.c_str(), EventArgString( args, 0 ) );
		return;
	}
	if ( idStr::Icmp( self->spawnArgs.GetString( "etqw_class" ), playerClass->GetName() ) == 0 ) {
		return;
	}
	ApplyPlayerClass( self, playerClass->GetName(), 0 );
}

ETQW_OBJECT_EVENT( idPlayer, setClassOption ) {
	int slot = EventArgInt( args, 0 );
	int option = EventArgInt( args, 1 );
	idDict& spawnArgs = self->spawnArgs;
	idStr className = spawnArgs.GetString( "etqw_class" );
	if ( slot < 0 ) {
		return;
	}
	if ( slot == 0 ) {
		if ( option == spawnArgs.GetInt( "etqw_class_option" ) ) {
			return;
		}
		ApplyPlayerClass( self, className, option );
		return;
	}
	if ( className.Icmp( spawnArgs.GetString( "etqw_class_options_for" ) ) != 0 ) {
		const idKeyValue* kv;
		while ( ( kv = spawnArgs.MatchPrefix( "etqw_class_option_" ) ) != NULL ) {
			spawnArgs.Delete( kv->GetKey() );
		}
		spawnArgs.Set( "etqw_class_options_for", className );
	}
	const char* key = va( "etqw_class_option_%d", slot );
	if ( spawnArgs.GetInt( key ) == option ) {
		return;
	}
	spawnArgs.SetInt( key, option );
	ApplyPlayerClass( self, className, spawnArgs.GetInt( "etqw_class_option" ) );
}

ETQW_OBJECT_EVENT( idPlayer, setSpectateClient ) {
	idEntity* other = EventArgEntity( args, 0 );
	if ( other == NULL ) {
		self->spectator = self->entityNumber;
		return;
	}
	if ( !other->IsType( idPlayer::Type ) ) {
		gameLocal.Warning( "idPlayer::Event_SetSpectateClient Can Only Spectate Another Player!" );
		return;
	}
	self->spectator = other->entityNumber;
}

ETQW_OBJECT_EVENT( idPlayer, setViewSkin ) {
	const idDeclSkin* skin = declManager->FindSkin( EventArgString( args, 0 ), false );
	self->spawnArgs.Set( "etqw_view_skin", skin != NULL ? skin->GetName() : "" );
}

ETQW_OBJECT_EVENT( idPlayer, getViewSkin ) {
	sdProgram::ReturnString( self->spawnArgs.GetString( "etqw_view_skin" ) );
}

ETQW_OBJECT_EVENT( idPlayer, disableShadows ) {
	self->spawnArgs.SetBool( "etqw_no_shadow", EventArgBool( args, 0 ) );
	self->GetRenderEntity()->noShadow = EventArgBool( args, 0 ) || self->health <= 0;
	self->UpdateVisuals();
}

ETQW_SYS_EVENT( debugLine ) {
	const idVec3& color = EventArgVector( args, 0 );
	gameRenderWorld->DebugLine( idVec4( color.x, color.y, color.z, 0.0f ), EventArgVector( args, 1 ), EventArgVector( args, 2 ), SEC2MS( EventArgFloat( args, 3 ) ) );
}

ETQW_SYS_EVENT( debugArrow ) {
	const idVec3& color = EventArgVector( args, 0 );
	gameRenderWorld->DebugArrow( idVec4( color.x, color.y, color.z, 0.0f ), EventArgVector( args, 1 ), EventArgVector( args, 2 ), EventArgInt( args, 3 ), SEC2MS( EventArgFloat( args, 4 ) ) );
}

ETQW_SYS_EVENT( debugCircle ) {
	const idVec3& color = EventArgVector( args, 0 );
	gameRenderWorld->DebugCircle( idVec4( color.x, color.y, color.z, 0.0f ), EventArgVector( args, 1 ), EventArgVector( args, 2 ), EventArgFloat( args, 3 ), EventArgInt( args, 4 ), SEC2MS( EventArgFloat( args, 5 ) ) );
}

ETQW_SYS_EVENT( debugBounds ) {
	const idVec3& color = EventArgVector( args, 0 );
	gameRenderWorld->DebugBounds( idVec4( color.x, color.y, color.z, 0.0f ), idBounds( EventArgVector( args, 1 ), EventArgVector( args, 2 ) ), vec3_origin, SEC2MS( EventArgFloat( args, 3 ) ) );
}

ETQW_SYS_EVENT( drawText ) {
	idPlayer* player = gameLocal.GetLocalPlayer();
	const idVec3& color = EventArgVector( args, 3 );
	idMat3 axis = player != NULL ? player->viewAngles.ToMat3() : mat3_identity;
	gameRenderWorld->DrawText( EventArgString( args, 0 ), EventArgVector( args, 1 ), EventArgFloat( args, 2 ), idVec4( color.x, color.y, color.z, 0.0f ), axis, EventArgInt( args, 4 ), SEC2MS( EventArgFloat( args, 5 ) ) );
}

ETQW_SYS_EVENT( music ) {
	gameSoundWorld->PlayShaderDirectly( EventArgString( args, 0 ) );
}

ETQW_SYS_EVENT( filterEntity ) {
	int index = EventArgInt( args, 0 );
	idEntity* ent = EventArgEntity( args, 1 );
	declType_t type = declManager->GetDeclTypeFromName( "targetInfo" );
	if ( index == -1 || ent == NULL || type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		sdProgram::ReturnBoolean( true );
		return;
	}
	sdProgram::ReturnBoolean( Etqw_TargetFilterMatches( declManager->DeclByIndex( type, index, false )->GetName(), ent ) );
}

static bool BotActionIndexValid( int index, const char* event ) {
	if ( index < 0 || index >= etqwBotWorldState.actions.Num() ) {
		gameLocal.Warning( "sdSysCallThread::Event_%s Index out of Range", event );
		return false;
	}
	return true;
}

ETQW_SYS_EVENT( getNextBotActionIndex ) {
	int type = EventArgInt( args, 1 );
	for ( int i = Max( EventArgInt( args, 0 ), 0 ); i < etqwBotWorldState.actions.Num(); i++ ) {
		if ( etqwBotWorldState.actions[ i ].baseActionType == type ) {
			sdProgram::ReturnInteger( i );
			return;
		}
	}
	sdProgram::ReturnInteger( -1 );
}

ETQW_SYS_EVENT( getBotActionOrigin ) {
	int index = EventArgInt( args, 0 );
	if ( !BotActionIndexValid( index, "GetBotActionOrigin" ) ) {
		sdProgram::ReturnVector( vec3_origin );
		return;
	}
	sdProgram::ReturnVector( etqwBotWorldState.actions[ index ].origin );
}

ETQW_SYS_EVENT( getBotActionDeployableType ) {
	int index = EventArgInt( args, 0 );
	if ( !BotActionIndexValid( index, "GetBotActionDeployableType" ) ) {
		sdProgram::ReturnInteger( 0 );
		return;
	}
	sdProgram::ReturnInteger( etqwBotWorldState.actions[ index ].deployableType );
}

ETQW_SYS_EVENT( getBotActionBaseGoalType ) {
	int index = EventArgInt( args, 0 );
	etqwScript::idScriptObject* object = EventArgObject( args, 1 );
	idClass* cls = object != NULL ? object->GetClass() : NULL;
	if ( cls == NULL || !cls->IsType( etqwTeamInfo::Type ) ) {
		gameLocal.Warning( "sdSysCallThread::Event_GetBotActionBaseGoalType Invalid Team" );
		sdProgram::ReturnInteger( -1 );
		return;
	}
	if ( !BotActionIndexValid( index, "GetBotActionBaseGoalType" ) ) {
		sdProgram::ReturnInteger( -1 );
		return;
	}
	const etqwBotAction_t& action = etqwBotWorldState.actions[ index ];
	bool strogg = idStr::Icmp( static_cast< etqwTeamInfo* >( cls )->GetLookupName(), "strogg" ) == 0;
	sdProgram::ReturnInteger( strogg ? action.baseStroggGoal : action.baseHumanGoal );
}

const char* etqwVehicle::GetSurfaceTypeName( void ) const {
	for ( int i = 0; i < wheels.Num(); i++ ) {
		if ( !wheels[ i ]->IsGrounded() ) {
			continue;
		}
		const char* surfaceType = collisionModelManager->GetSurfaceType( wheels[ i ]->GetGroundTrace().c );
		if ( surfaceType[ 0 ] != '\0' ) {
			return surfaceType;
		}
	}
	return "";
}

etqwScript::idScriptObject* etqwVehicle::GetDriveObjectScript( const char* name ) const {
	if ( vehicleScript == NULL ) {
		return NULL;
	}
	for ( int i = 0; i < partStates.Num() && i < vehicleScript->parts.Num(); i++ ) {
		const idDeclEtqwVehicleScript::part_t& part = vehicleScript->parts[ i ];
		if ( idStr::Icmp( part.data.GetString( "name", part.name ), name ) != 0 ) {
			continue;
		}
		return partStates[ i ].scripted != NULL ? partStates[ i ].scripted->GetEtqwScriptObject() : NULL;
	}
	return NULL;
}

ETQW_OBJECT_EVENT( etqwVehicle, directionWarning ) {
	sdProgram::ReturnBoolean( self->GetRoutePositionWarning() );
}

ETQW_OBJECT_EVENT( etqwVehicle, getLandingGearDown ) {
	etqwVehicleMotor* motor = self->GetMotor();
	sdProgram::ReturnBoolean( motor != NULL ? motor->GetLandingGearDown() : true );
}

ETQW_OBJECT_EVENT( etqwVehicle, getSurfaceType ) {
	sdProgram::ReturnString( self->GetSurfaceTypeName() );
}

ETQW_OBJECT_EVENT( etqwVehicle, getObject ) {
	sdProgram::ReturnObject( self->GetDriveObjectScript( EventArgString( args, 0 ) ) );
}

class etqwGeneralMover : public etqwScriptEntity {
public:
	CLASS_PROTOTYPE( etqwGeneralMover );

							etqwGeneralMover( void );

	void					Spawn( void );
	virtual void			Think( void );

	int						AddPosition( const idVec3& pos, const idAngles& angles );
	void					StartTimedMove( int from, int to, int ms, int startTime );
	int						NumPositions( void ) const { return positionOrigins.Num(); }
	bool					IsMoving( void ) const { return !physicsObj.IsAtRest(); }

	bool					killBlocked;

private:
	void					Event_PostSpawn( void );

	idPhysics_Parametric	physicsObj;
	idList< idVec3 >		positionOrigins;
	idList< idAngles >		positionAngles;
};

CLASS_DECLARATION( etqwScriptEntity, etqwGeneralMover )
	EVENT( EV_PostSpawn,	etqwGeneralMover::Event_PostSpawn )
END_CLASS

etqwGeneralMover::etqwGeneralMover( void ) {
	killBlocked = false;
}

void etqwGeneralMover::Spawn( void ) {
	idPhysics* old = GetPhysics();
	idVec3 origin = old->GetOrigin();
	idMat3 axis = old->GetAxis();
	int contents = old->GetContents();
	physicsObj.SetSelf( this );
	if ( old->GetClipModel() != NULL ) {
		physicsObj.SetClipModel( new idClipModel( old->GetClipModel() ), 1.0f );
	}
	physicsObj.SetContents( contents );
	physicsObj.SetClipMask( MASK_PLAYERSOLID );
	physicsObj.SetOrigin( origin );
	physicsObj.SetAxis( axis );
	physicsObj.SetPusher( 0 );
	physicsObj.SetLinearInterpolation( 0, 0, 0, 0, origin, origin );
	physicsObj.SetAngularInterpolation( 0, 0, 0, 0, axis.ToAngles(), axis.ToAngles() );
	SetPhysics( &physicsObj );
	PostEventMS( &EV_PostSpawn, 0 );
}

void etqwGeneralMover::Event_PostSpawn( void ) {
	const idKeyValue* kv = NULL;
	while ( ( kv = spawnArgs.MatchPrefix( "position_", kv ) ) != NULL ) {
		idEntity* other = gameLocal.FindEntity( kv->GetValue() );
		if ( other == NULL ) {
			gameLocal.Warning( "sdGeneralMover::PostMapSpawn Couldn't Find Entity '%s'", kv->GetValue().c_str() );
			continue;
		}
		AddPosition( other->GetPhysics()->GetOrigin(), other->GetPhysics()->GetAxis().ToAngles() );
	}
}

void etqwGeneralMover::Think( void ) {
	etqwScriptEntity::Think();
	const trace_t* blocked = physicsObj.GetBlockingInfo();
	if ( !killBlocked || blocked == NULL || blocked->c.entityNum == ENTITYNUM_NONE ) {
		return;
	}
	idEntity* blocking = gameLocal.entities[ blocked->c.entityNum ];
	if ( blocking != NULL && blocking->fl.takedamage ) {
		Etqw_ApplyDamage( blocking, NULL, NULL, vec3_zero, Etqw_FindDamage( "damage_mover_crush" ), 1.0f, NULL );
	}
}

int etqwGeneralMover::AddPosition( const idVec3& pos, const idAngles& angles ) {
	positionOrigins.Append( pos );
	return positionAngles.Append( angles );
}

void etqwGeneralMover::StartTimedMove( int from, int to, int ms, int startTime ) {
	if ( from < 0 || from >= positionOrigins.Num() || to < 0 || to >= positionOrigins.Num() ) {
		gameLocal.Warning( "sdGeneralMover: one or more index out of range: from = %d, to = %d", from, to );
		return;
	}
	physicsObj.SetLinearInterpolation( startTime, 0, 0, ms, positionOrigins[ from ], positionOrigins[ to ] );
	physicsObj.SetAngularInterpolation( startTime, 0, 0, ms, positionAngles[ from ], positionAngles[ to ] );
	BecomeActive( TH_PHYSICS );
	UpdateVisuals();
}

static const int ETQW_GMS_MOVING = 0;
static const int ETQW_GMS_WAITING = 1;

ETQW_OBJECT_EVENT( etqwGeneralMover, addPosition ) {
	const idVec3& angles = EventArgVector( args, 1 );
	sdProgram::ReturnInteger( self->AddPosition( EventArgVector( args, 0 ), idAngles( angles.x, angles.y, angles.z ) ) );
}

ETQW_OBJECT_EVENT( etqwGeneralMover, getMoverState ) {
	sdProgram::ReturnFloat( static_cast< float >( self->IsMoving() ? ETQW_GMS_MOVING : ETQW_GMS_WAITING ) );
}

ETQW_OBJECT_EVENT( etqwGeneralMover, startTimedMove ) {
	self->StartTimedMove( EventArgInt( args, 0 ), EventArgInt( args, 1 ), SEC2MS( EventArgFloat( args, 2 ) ), gameLocal.time );
}

ETQW_OBJECT_EVENT( etqwGeneralMover, setPosition ) {
	int index = EventArgInt( args, 0 );
	if ( index < 0 || index >= self->NumPositions() ) {
		gameLocal.Warning( "sdGeneralMover::Event_SetPosition: index out of range: %d", index );
		return;
	}
	self->StartTimedMove( index, index, 0, gameLocal.time );
}

ETQW_OBJECT_EVENT( etqwGeneralMover, killBlockingEntity ) {
	self->killBlocked = EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( etqwGeneralMover, getNumPositions ) {
	sdProgram::ReturnInteger( self->NumPositions() );
}
