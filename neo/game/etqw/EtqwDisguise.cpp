#include "sys/platform.h"
#include "Game_local.h"
#include "gamesys/SysCvar.h"
#include "Player.h"
#include "renderer/Model.h"

#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwClasses.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwTeams.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Program.h"

using etqwScript::sdProgram;
using etqwScript::EventArgEntity;

static const int ETQW_MAX_PLAYERBODIES = 32;

struct etqwDisguise_t {
	int						spawnId;
	idEntityPtr< idPlayer >	client;
	idStr					className;
	etqwTeamInfo*			team;
	idStr					userName;
};

static etqwDisguise_t disguises[ MAX_CLIENTS ];

static etqwDisguise_t* DisguiseFor( const idPlayer* player ) {
	if ( player == NULL || player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return NULL;
	}
	return &disguises[ player->entityNumber ];
}

bool Etqw_PlayerIsDisguised( const idPlayer* player ) {
	const etqwDisguise_t* disguise = DisguiseFor( player );
	return disguise != NULL && disguise->spawnId != 0;
}

idPlayer* Etqw_PlayerDisguiseClient( const idPlayer* player ) {
	const etqwDisguise_t* disguise = DisguiseFor( player );
	if ( disguise == NULL || disguise->spawnId == 0 ) {
		return NULL;
	}
	return disguise->client.GetEntity();
}

const idEntity* Etqw_DisguiseEntity( const idEntity* ent ) {
	if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
		return ent;
	}
	idPlayer* other = Etqw_PlayerDisguiseClient( static_cast< const idPlayer* >( ent ) );
	return other != NULL ? other : ent;
}

const char* Etqw_PlayerDisguiseClass( const idPlayer* player ) {
	const etqwDisguise_t* disguise = DisguiseFor( player );
	return disguise != NULL && disguise->spawnId != 0 ? disguise->className.c_str() : "";
}

etqwTeamInfo* Etqw_PlayerDisguiseTeam( const idPlayer* player ) {
	const etqwDisguise_t* disguise = DisguiseFor( player );
	return disguise != NULL && disguise->spawnId != 0 ? disguise->team : NULL;
}

const char* Etqw_PlayerDisguiseName( const idPlayer* player ) {
	const etqwDisguise_t* disguise = DisguiseFor( player );
	return disguise != NULL && disguise->spawnId != 0 ? disguise->userName.c_str() : "";
}

static void SetDisguised( idPlayer* player, idPlayer* other, const char* className, etqwTeamInfo* team ) {
	etqwDisguise_t* disguise = DisguiseFor( player );
	if ( disguise == NULL ) {
		return;
	}
	if ( other == NULL ) {
		disguise->spawnId = 0;
		disguise->client = NULL;
		disguise->className.Clear();
		disguise->team = NULL;
		disguise->userName.Clear();
	} else {
		disguise->spawnId = gameLocal.GetSpawnId( other );
		disguise->client = other;
		disguise->className = className;
		disguise->team = team;
		disguise->userName = gameLocal.userInfo[ other->entityNumber ].GetString( "ui_name", other->name.c_str() );
	}
	if ( player->weapon.GetEntity() != NULL ) {
		player->weapon.GetEntity()->EndAttack();
	}
	etqwScript::idScriptObject* object = player->GetEtqwScriptObject();
	if ( object != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( other != NULL ? other->GetEtqwScriptObject() : NULL );
		object->CallNonBlockingScriptEvent( object->GetFunction( "OnDisguised" ), helper );
	}
	player->EtqwUpdateForDisguise();
}

void Etqw_PlayerDropDisguise( idPlayer* player ) {
	if ( !Etqw_PlayerIsDisguised( player ) ) {
		return;
	}
	SetDisguised( player, NULL, NULL, NULL );
}

static bool CheckDetected( idPlayer* player, float detectionRange ) {
	const float detectionRangeSqr = Square( detectionRange );
	const idVec3& myOrigin = player->GetPhysics()->GetOrigin();
	idBox box( player->GetPhysics()->GetBounds(), myOrigin, player->GetPhysics()->GetAxis() );
	idVec3 myViewOrigin;
	idMat3 myViewAxis;
	player->GetViewPos( myViewOrigin, myViewAxis );
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || ent == player || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idPlayer* other = static_cast< idPlayer* >( ent );
		if ( player->etqwGameTeam == NULL || other->etqwGameTeam == NULL || player->etqwGameTeam == other->etqwGameTeam ) {
			continue;
		}
		if ( other->health <= 0 || other->IsInLimbo() || other->spectating ) {
			continue;
		}
		idVec3 offset = myOrigin - other->GetPhysics()->GetOrigin();
		if ( offset.LengthSqr() > detectionRangeSqr ) {
			continue;
		}
		idVec3 viewOrigin;
		idMat3 viewAxis;
		other->GetViewPos( viewOrigin, viewAxis );
		float fovX, fovY;
		gameLocal.CalcFov( other->CalcFov( true ), fovX, fovY );
		idFrustum frustum;
		frustum.SetOrigin( viewOrigin );
		frustum.SetAxis( viewAxis );
		frustum.SetSize( 0.0f, detectionRange, idMath::Tan( DEG2RAD( fovX * 0.5f ) ) * detectionRange, idMath::Tan( DEG2RAD( fovY * 0.5f ) ) * detectionRange );
		if ( frustum.CullBox( box ) ) {
			continue;
		}
		idVec3 temp;
		if ( player->CanDamage( myViewOrigin, temp ) ) {
			return true;
		}
	}
	return false;
}

void Etqw_PlayerMeleeDamageDealt( idPlayer* player ) {
	if ( gameLocal.isClient || !Etqw_PlayerIsDisguised( player ) ) {
		return;
	}
	if ( !CheckDetected( player, 750.0f ) ) {
		return;
	}
	Etqw_PlayerDropDisguise( player );
	player->SelectWeapon( 0, true );
}

void Etqw_DisguiseMapShutdown( void ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		disguises[ i ].spawnId = 0;
		disguises[ i ].client = NULL;
		disguises[ i ].className.Clear();
		disguises[ i ].team = NULL;
		disguises[ i ].userName.Clear();
	}
}

CLASS_DECLARATION( idAnimatedEntity, etqwPlayerBody )
END_CLASS

etqwPlayerBody::etqwPlayerBody( void ) {
	creationTime = gameLocal.time;
	viewYaw = 0.0f;
	viewAxis.Identity();
	team = NULL;
	combatModel = NULL;
	torsoAnimNum = 0;
	torsoAnimStartTime = 0;
	legsAnimNum = 0;
	legsAnimStartTime = 0;
	netTeamIndex = 0;
	netSetupPending = false;
}

etqwPlayerBody::~etqwPlayerBody( void ) {
	delete combatModel;
	combatModel = NULL;
	SetPhysics( NULL );
}

idPlayer* etqwPlayerBody::GetClient( void ) const {
	return client.GetEntity();
}

void etqwPlayerBody::Spawn( void ) {
	animator.RemoveOriginOffset( true );
	idList< etqwPlayerBody* > bodies;
	for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent != this && ent->IsType( etqwPlayerBody::Type ) && static_cast< etqwPlayerBody* >( ent )->creationTime != 0 ) {
			bodies.Append( static_cast< etqwPlayerBody* >( ent ) );
		}
	}
	if ( bodies.Num() >= ETQW_MAX_PLAYERBODIES ) {
		etqwPlayerBody* oldest = bodies[ 0 ];
		for ( int i = 1; i < bodies.Num(); i++ ) {
			if ( bodies[ i ]->creationTime < oldest->creationTime ) {
				oldest = bodies[ i ];
			}
		}
		oldest->PostEventMS( &EV_Remove, 0 );
		oldest->creationTime = 0;
	}
	idBounds bounds;
	bounds[ 0 ].Set( -pm_bboxwidth.GetFloat() * 0.5f, -pm_bboxwidth.GetFloat() * 0.5f, 0.0f );
	bounds[ 1 ].Set( pm_bboxwidth.GetFloat() * 0.5f, pm_bboxwidth.GetFloat() * 0.5f, pm_normalheight.GetFloat() );
	physicsObj.SetSelf( this );
	physicsObj.SetClipModel( new idClipModel( idTraceModel( bounds ) ), 1.0f );
	physicsObj.SetMass( spawnArgs.GetFloat( "mass", "100" ) );
	physicsObj.SetClipMask( MASK_PLAYERSOLID );
	physicsObj.DisableImpact();
	physicsObj.SetGravity( spawnArgs.GetVector( "gravityDir", "0 0 -1" ) * g_gravity.GetFloat() );
	physicsObj.SetMaxStepHeight( 0.0f );
	physicsObj.SetContents( 0 );
	physicsObj.SetOrigin( GetPhysics()->GetOrigin() );
	physicsObj.SetAxis( GetPhysics()->GetAxis() );
	SetPhysics( &physicsObj );
	BecomeActive( TH_THINK );
	fl.networkSync = true;
}

void etqwPlayerBody::SetupBody( void ) {
	viewAxis = idAngles( 0.0f, viewYaw, 0.0f ).ToMat3();
	const idDeclEtqwGeneric* playerClass = Etqw_FindPlayerClass( className, team != NULL ? team->GetLookupName() : "" );
	const idDict* info = playerClass != NULL ? playerClass->FindBlock( "info" ) : NULL;
	const char* modelName = info != NULL ? info->GetString( "model" ) : "";
	if ( modelName[ 0 ] == '\0' && client.GetEntity() != NULL ) {
		modelName = client.GetEntity()->spawnArgs.GetString( "model" );
	}
	SetModel( modelName );
	renderEntity.customSkin = Etqw_ClimateSkin( info != NULL ? info->GetString( "climate_skin_key" ) : "" );
	renderEntity.maxVisDist = 5144;
	if ( torsoAnimNum > 0 ) {
		animator.PlayAnim( ANIMCHANNEL_TORSO, torsoAnimNum, torsoAnimStartTime, 0 );
	}
	if ( legsAnimNum > 0 ) {
		animator.PlayAnim( ANIMCHANNEL_LEGS, legsAnimNum, legsAnimStartTime, 0 );
	}
	animator.CreateFrame( gameLocal.time, true );
	if ( !animator.GetBounds( gameLocal.time, renderEntity.bounds ) && renderEntity.hModel != NULL ) {
		renderEntity.bounds = renderEntity.hModel->Bounds( &renderEntity );
	}
}

void etqwPlayerBody::Init( idPlayer* player ) {
	client = player;
	className = player->spawnArgs.GetString( "etqw_class" );
	team = player->etqwGameTeam;
	Etqw_SetEntityTeam( this, team );
	viewYaw = player->viewAxis.ToAngles().yaw;

	GetPhysics()->SetOrigin( player->GetPhysics()->GetOrigin() );
	GetPhysics()->SetAxis( player->GetPhysics()->GetAxis() );
	if ( player->GetPhysics()->GetLinearVelocity().LengthSqr() < idMath::FLT_EPSILON && player->GetPhysics()->GetNumContacts() > 0 ) {
		GetPhysics()->PutToRest();
	}

	idAnimator* playerAnimator = player->GetAnimator();
	idAnimBlend* torso = playerAnimator->CurrentAnim( ANIMCHANNEL_TORSO );
	idAnimBlend* legs = playerAnimator->CurrentAnim( ANIMCHANNEL_LEGS );
	if ( torso != NULL ) {
		torsoAnimNum = torso->AnimNum();
		torsoAnimStartTime = torso->GetStartTime();
	}
	if ( legs != NULL ) {
		legsAnimNum = legs->AnimNum();
		legsAnimStartTime = legs->GetStartTime();
	}
	SetupBody();

	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "PrePlayerFullyKilled" ) : NULL;
	if ( func != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( player->GetEtqwScriptObject() );
		object->CallNonBlockingScriptEvent( func, helper );
	}

	UpdateVisuals();
	Present();
	LinkCombat();
}

void etqwPlayerBody::WriteToSnapshot( idBitMsgDelta &msg ) const {
	const idPlayer* owner = client.GetEntity();
	msg.WriteByte( owner != NULL ? owner->entityNumber + 1 : 0 );
	msg.WriteString( className.c_str() );
	msg.WriteByte( team != NULL ? team->GetIndex() + 1 : 0 );
	msg.WriteFloat( viewYaw );
	msg.WriteShort( torsoAnimNum );
	msg.WriteInt( torsoAnimStartTime );
	msg.WriteShort( legsAnimNum );
	msg.WriteInt( legsAnimStartTime );
	msg.WriteBits( IsHidden() ? 1 : 0, 1 );
	idPhysics* physics = const_cast< etqwPlayerBody* >( this )->GetPhysics();
	const idVec3& origin = physics->GetOrigin();
	for ( int i = 0; i < 3; i++ ) {
		msg.WriteFloat( origin[ i ] );
	}
	Etqw_WriteSyncedScriptFields( this, msg );
}

void etqwPlayerBody::ReadFromSnapshot( const idBitMsgDelta &msg ) {
	const int ownerNum = msg.ReadByte() - 1;
	idEntity* owner = ownerNum >= 0 && ownerNum < MAX_CLIENTS ? gameLocal.entities[ ownerNum ] : NULL;
	client = owner != NULL && owner->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( owner ) : NULL;
	char name[ MAX_STRING_CHARS ];
	msg.ReadString( name, sizeof( name ) );
	const int teamIndex = msg.ReadByte();
	const float yaw = msg.ReadFloat();
	const int tAnimNum = msg.ReadShort();
	const int tAnimStartTime = msg.ReadInt();
	const int lAnimNum = msg.ReadShort();
	const int lAnimStartTime = msg.ReadInt();
	if ( className.Cmp( name ) || teamIndex != netTeamIndex || yaw != viewYaw || tAnimNum != torsoAnimNum || tAnimStartTime != torsoAnimStartTime || lAnimNum != legsAnimNum || lAnimStartTime != legsAnimStartTime ) {
		className = name;
		netTeamIndex = teamIndex;
		viewYaw = yaw;
		torsoAnimNum = tAnimNum;
		torsoAnimStartTime = tAnimStartTime;
		legsAnimNum = lAnimNum;
		legsAnimStartTime = lAnimStartTime;
		netSetupPending = true;
	}
	const bool hidden = msg.ReadBits( 1 ) != 0;
	if ( hidden != IsHidden() ) {
		if ( hidden ) {
			Hide();
		} else {
			Show();
		}
	}
	idVec3 origin;
	for ( int i = 0; i < 3; i++ ) {
		origin[ i ] = msg.ReadFloat();
	}
	if ( origin != GetPhysics()->GetOrigin() ) {
		GetPhysics()->SetOrigin( origin );
		UpdateVisuals();
	}
	Etqw_ReadSyncedScriptFields( this, msg );
}

void etqwPlayerBody::ClientPredictionThink( void ) {
	if ( netSetupPending ) {
		netSetupPending = false;
		team = netTeamIndex > 0 ? Etqw_GetTeam( netTeamIndex - 1 ) : NULL;
		Etqw_SetEntityTeam( this, team );
		SetupBody();
		UpdateVisuals();
	}
	UpdateAnimation();
	Present();
	LinkCombat();
}

void etqwPlayerBody::LinkCombat( void ) {
	if ( modelDefHandle == -1 ) {
		return;
	}
	if ( combatModel == NULL ) {
		combatModel = new idClipModel( modelDefHandle );
	} else {
		combatModel->LoadModel( modelDefHandle );
	}
	combatModel->Link( gameLocal.clip, this, 0, renderEntity.origin, renderEntity.axis, modelDefHandle );
}

void etqwPlayerBody::Think( void ) {
	idAnimatedEntity::Think();
	LinkCombat();
}

bool etqwPlayerBody::GetPhysicsToVisualTransform( idVec3& origin, idMat3& axis ) {
	origin = vec3_origin;
	axis = viewAxis;
	return true;
}

void Etqw_PlayerCreateBody( idPlayer* player ) {
	if ( gameLocal.isClient || player->etqwGameTeam == NULL ) {
		return;
	}
	const idDeclEtqwGeneric* playerClass = Etqw_FindPlayerClass( player->spawnArgs.GetString( "etqw_class" ), player->spawnArgs.GetString( "etqw_team" ) );
	const idDict* info = playerClass != NULL ? playerClass->FindBlock( "info" ) : NULL;
	const char* bodyName = info != NULL ? info->GetString( "def_dead_body" ) : "";
	const idDict* bodyDef = gameLocal.FindEntityDefDict( bodyName, false );
	if ( bodyDef == NULL ) {
		gameLocal.Warning( "idPlayer::CreateBody No Body on Class '%s'", player->spawnArgs.GetString( "etqw_class" ) );
		return;
	}
	idDict args = *bodyDef;
	args.Set( "classname", bodyName );
	args.SetVector( "origin", player->GetPhysics()->GetOrigin() );
	idEntity* ent = NULL;
	gameLocal.SpawnEntityDef( args, &ent );
	if ( ent == NULL || !ent->IsType( etqwPlayerBody::Type ) ) {
		gameLocal.Warning( "idPlayer::CreateBody Failed to Spawn Body for Class '%s'", player->spawnArgs.GetString( "etqw_class" ) );
		return;
	}
	static_cast< etqwPlayerBody* >( ent )->Init( player );
}

ETQW_OBJECT_EVENT( etqwPlayerBody, getOwner ) {
	sdProgram::ReturnEntity( self->GetClient() );
}

ETQW_OBJECT_EVENT( etqwPlayerBody, getRenderViewAngles ) {
	idAngles angles = self->GetViewAxis().ToAngles();
	sdProgram::ReturnVector( idVec3( angles[ 0 ], angles[ 1 ], angles[ 2 ] ) );
}

ETQW_OBJECT_EVENT( idPlayer, disguise ) {
	if ( gameLocal.isClient ) {
		return;
	}
	idEntity* other = EventArgEntity( args, 0 );
	if ( other == NULL ) {
		SetDisguised( self, NULL, NULL, NULL );
		return;
	}
	if ( other->IsType( etqwPlayerBody::Type ) ) {
		etqwPlayerBody* body = static_cast< etqwPlayerBody* >( other );
		idPlayer* player = body->GetClient();
		if ( player != NULL ) {
			SetDisguised( self, player, body->GetClassName(), body->GetTeam() );
		}
		return;
	}
	gameLocal.Warning( "idPlayer::Event_Disguise Invalid Entity!" );
}

ETQW_OBJECT_EVENT( idPlayer, isDisguised ) {
	sdProgram::ReturnBoolean( Etqw_PlayerIsDisguised( self ) );
}

ETQW_OBJECT_EVENT( idPlayer, getDisguiseClient ) {
	sdProgram::ReturnEntity( Etqw_PlayerDisguiseClient( self ) );
}
