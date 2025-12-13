#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "framework/DeclEntityDef.h"
#include "framework/async/NetworkSystem.h"
#include "renderer/ModelManager.h"
#include "renderer/Model.h"
#include "Game_local.h"
#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Player.h"
#include "Light.h"
#include "Sound.h"
#include "Mover.h"
#include "Projectile.h"
#include "physics/Physics_RigidBody.h"
#include "physics/Physics_SimpleRigidBody.h"

#include "etqw/EtqwEntities.h"
#include "etqw/EtqwPhysicsSimple.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwDecals.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/EtqwProficiency.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Program.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgString;
using etqwScript::EventArgBool;
using etqwScript::EventArgEntity;
using etqwScript::EventArgVector;
using etqwScript::EventArgObject;

ETQW_OBJECT_EVENT( idEntity, alignToAxis ) {
	const idVec3& vec = EventArgVector( args, 0 );
	idMat3 out;
	switch ( EventArgInt( args, 1 ) ) {
		case 2:
			out = vec.ToMat3();
			idSwap( out[ 0 ], out[ 2 ] );
			idSwap( out[ 0 ], out[ 1 ] );
			break;
		case 1:
			out = vec.ToMat3();
			idSwap( out[ 0 ], out[ 1 ] );
			idSwap( out[ 0 ], out[ 2 ] );
			break;
		case 0:
			out = vec.ToMat3();
			break;
		default:
			return;
	}
	self->SetAxis( out );
}

ETQW_OBJECT_EVENT( idEntity, getSize ) {
	const idBounds& bounds = self->GetPhysics()->GetBounds();
	sdProgram::ReturnVector( bounds[ 1 ] - bounds[ 0 ] );
}

ETQW_OBJECT_EVENT( idEntity, setModel ) {
	self->SetModel( EventArgString( args, 0 ) );
}

ETQW_OBJECT_EVENT( idEntity, setCanCollideWithTeam ) {
	self->etqwCanCollideWithTeam = EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( idEntity, isHidden ) {
	sdProgram::ReturnBoolean( self->IsHidden() );
}

ETQW_OBJECT_EVENT( idEntity, getMaster ) {
	idEntity* master = self->GetTeamMaster();
	sdProgram::ReturnEntity( master == self ? NULL : master );
}

ETQW_OBJECT_EVENT( idEntity, setWorldAxis ) {
	self->GetPhysics()->SetAxis( idMat3( EventArgVector( args, 0 ), EventArgVector( args, 1 ), EventArgVector( args, 2 ) ) );
}

ETQW_OBJECT_EVENT( idEntity, activatePhysics ) {
	self->GetPhysics()->Activate();
}

ETQW_OBJECT_EVENT( idEntity, disablePhysics ) {
	self->GetPhysics()->DisableClip();
}

ETQW_OBJECT_EVENT( idEntity, isAtRest ) {
	sdProgram::ReturnBoolean( self->GetPhysics()->IsAtRest() );
}

ETQW_OBJECT_EVENT( idEntity, setGravity ) {
	self->GetPhysics()->SetGravity( EventArgVector( args, 0 ) );
	if ( self->IsType( idProjectile::Type ) ) {
		self->spawnArgs.SetVector( "etqw_gravity", EventArgVector( args, 0 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, setShaderParms ) {
	renderEntity_t* re = self->GetRenderEntity();
	re->shaderParms[ SHADERPARM_RED ] = EventArgFloat( args, 0 );
	re->shaderParms[ SHADERPARM_GREEN ] = EventArgFloat( args, 1 );
	re->shaderParms[ SHADERPARM_BLUE ] = EventArgFloat( args, 2 );
	re->shaderParms[ SHADERPARM_ALPHA ] = EventArgFloat( args, 3 );
	self->UpdateVisuals();
}

ETQW_OBJECT_EVENT( idEntity, getDefaultSurfaceType ) {
	if ( self->IsType( idPlayer::Type ) ) {
		sdProgram::ReturnString( "flesh" );
		return;
	}
	if ( self->IsType( etqwVehicle::Type ) && idStr::Icmp( self->spawnArgs.GetString( "spawnclass" ), "sdJetPack" ) == 0 ) {
		sdProgram::ReturnString( "metal" );
		return;
	}
	sdProgram::ReturnString( "" );
}

ETQW_OBJECT_EVENT( idEntity, getDamageScale ) {
	if ( self->IsType( idPlayer::Type ) || self->IsType( etqwVehicle::Type ) ) {
		sdProgram::ReturnFloat( self->spawnArgs.GetFloat( "damage_xp_scale", "1" ) );
		return;
	}
	sdProgram::ReturnFloat( 1.0f );
}

ETQW_OBJECT_EVENT( idEntity, getParent ) {
	sdProgram::ReturnEntity( self->GetBindMaster() );
}

ETQW_OBJECT_EVENT( idEntity, getJoint ) {
	idEntity* parent = self->GetBindMaster();
	if ( parent == NULL || parent->GetAnimator() == NULL ) {
		sdProgram::ReturnString( "" );
		return;
	}
	sdProgram::ReturnString( self->spawnArgs.GetString( "joint" ) );
}

ETQW_OBJECT_EVENT( idEntity, setBoxClipModel ) {
	idPhysics* physics = self->GetPhysics();
	if ( !physics->IsType( idPhysics_RigidBody::Type ) && !physics->IsType( sdPhysics_SimpleRigidBody::Type ) && !physics->IsType( etqwPhysics_Simple::Type ) ) {
		return;
	}
	int contents = physics->GetContents();
	int clipMask = physics->GetClipMask();
	idVec3 velocity = physics->GetLinearVelocity();
	idVec3 angularVelocity = physics->GetAngularVelocity();
	idClipModel* newModel = new idClipModel( idTraceModel( idBounds( EventArgVector( args, 0 ), EventArgVector( args, 1 ) ) ) );
	physics->SetClipModel( newModel, 1.0f );
	physics->SetMass( EventArgFloat( args, 2 ) );
	physics->SetContents( contents );
	physics->SetClipMask( clipMask );
	physics->SetLinearVelocity( velocity );
	physics->SetAngularVelocity( angularVelocity );
	physics->LinkClip();
	if ( gameLocal.clip.Contents( physics->GetOrigin(), newModel, physics->GetAxis(), contents | clipMask, self ) ) {
		gameLocal.Warning( "sdScriptEntity::Event_SetBoxClipModel - This operation made the entity %s clip into something else!", self->GetName() );
	}
}

ETQW_OBJECT_EVENT( idEntity, setClipOriented ) {
	self->spawnArgs.SetBool( "etqw_clip_oriented", EventArgBool( args, 0 ) );
	if ( self->GetPhysics()->IsType( sdPhysics_SimpleRigidBody::Type ) ) {
		static_cast< sdPhysics_SimpleRigidBody* >( self->GetPhysics() )->SetClipOriented( EventArgBool( args, 0 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, isMovingTooSlow ) {
	idClipModel* clip = self->GetPhysics()->GetClipModel();
	idEntity* owner = clip != NULL ? clip->GetOwner() : NULL;
	if ( owner == NULL ) {
		owner = self->GetBindMaster();
	}
	if ( owner == NULL ) {
		sdProgram::ReturnBoolean( false );
		return;
	}
	float minSpeed = self->spawnArgs.GetFloat( "min_speed" );
	int tooSlowTime = self->spawnArgs.GetInt( "etqw_too_slow_time" );
	if ( owner->GetPhysics()->GetLinearVelocity().z * 0.0254f > -minSpeed ) {
		if ( tooSlowTime == 0 ) {
			tooSlowTime = gameLocal.time;
		}
	} else if ( owner->GetPhysics()->GetLinearVelocity().LengthSqr() * 0.0254f * 0.0254f > 0.01f ) {
		tooSlowTime = 0;
	}
	self->spawnArgs.SetInt( "etqw_too_slow_time", tooSlowTime );
	sdProgram::ReturnBoolean( tooSlowTime != 0 && gameLocal.time - tooSlowTime > SEC2MS( 0.1f ) );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, getNumFrames ) {
	idAnimator* animator = self->GetAnimator();
	sdProgram::ReturnInteger( animator->NumFrames( animator->GetAnim( EventArgString( args, 0 ) ) ) );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, getAnimatingOnChannel ) {
	int channel = EventArgInt( args, 0 );
	if ( channel < 0 || channel >= ANIM_NumAnimChannels ) {
		sdProgram::ReturnString( "" );
		return;
	}
	idAnimator* animator = self->GetAnimator();
	idAnimBlend* blend = animator->CurrentAnim( channel );
	const idAnim* anim = blend != NULL ? animator->GetAnim( blend->AnimNum() ) : NULL;
	sdProgram::ReturnString( anim != NULL ? anim->FullName() : "" );
}

ETQW_OBJECT_EVENT( idLight, turnOn ) {
	self->On();
}

ETQW_OBJECT_EVENT( idLight, turnOff ) {
	self->Off();
}

ETQW_OBJECT_EVENT( idSound, turnOn ) {
	self->ProcessEvent( ::idEventDef::FindEvent( "On" ) );
}

ETQW_OBJECT_EVENT( idSound, turnOff ) {
	self->ProcessEvent( ::idEventDef::FindEvent( "Off" ) );
}

ETQW_OBJECT_EVENT( idDoor, open ) {
	self->Open();
}

ETQW_OBJECT_EVENT( idProjectile, addOwner ) {
	idEntity* other = EventArgEntity( args, 0 );
	if ( other == NULL ) {
		return;
	}
	for ( int i = 0; i < self->etqwOwners.Num(); i++ ) {
		if ( self->etqwOwners[ i ].GetEntity() == other ) {
			return;
		}
	}
	self->etqwOwners.Alloc() = other;
}

ETQW_OBJECT_EVENT( idProjectile, launch ) {
	idVec3 velocity = EventArgVector( args, 0 );
	idVec3 origin = self->GetPhysics()->GetOrigin();
	idVec3 dir = velocity;
	dir.Normalize();
	idClipModel* clip = self->GetPhysics()->GetClipModel();
	idEntity* owner = clip != NULL && clip->GetOwner() != NULL ? clip->GetOwner() : self->GetOwner();
	self->Create( owner, origin, dir );
	self->Launch( origin, dir, velocity, 0.0f, 0.0f, 1.0f );
	idVec3 gravity;
	if ( self->spawnArgs.GetVector( "etqw_gravity", NULL, gravity ) ) {
		self->GetPhysics()->SetGravity( gravity );
	}
}

ETQW_OBJECT_EVENT( etqwScriptEntity, setGroundPosition ) {
	if ( self->GetPhysics()->IsType( etqwPhysics_Simple::Type ) ) {
		static_cast< etqwPhysics_Simple* >( self->GetPhysics() )->SetGroundPosition( EventArgVector( args, 0 ) );
	}
}

ETQW_OBJECT_EVENT( etqwScriptEntity, getTeamDamageDone ) {
	sdProgram::ReturnInteger( self->teamDamageDone );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, setTeamDamageDone ) {
	self->teamDamageDone = Max( 0, EventArgInt( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, enableTeam ) {
	etqwTeamInfo* team = Etqw_FindTeam( EventArgString( args, 0 ) );
	if ( team == NULL ) {
		gameLocal.Warning( "enableTeam: unknown team '%s'", EventArgString( args, 0 ) );
		return;
	}
	self->spawnArgs.SetBool( va( "etqw_teleporter_enabled_%s", team->GetLookupName() ), true );
}

ETQW_SYS_EVENT( getEntityByID ) {
	idEntityPtr< idEntity > ptr;
	ptr.SetSpawnId( atoi( EventArgString( args, 0 ) ) );
	sdProgram::ReturnEntity( ptr.GetEntity() );
}

ETQW_SYS_EVENT( spawnClient ) {
	idDict temp;
	temp.Set( "classname", EventArgString( args, 0 ) );
	idEntity* ent = NULL;
	gameLocal.SpawnEntityDef( temp, &ent );
	if ( ent != NULL && ent->GetEtqwScriptObject() == NULL ) {
		gameLocal.Error( "Cannot spawn unscripted client entities from scripts" );
	}
	sdProgram::ReturnEntity( ent );
}

static const char* CheapDecalName( const idDict& dict, const char* key, const char* surfaceType ) {
	if ( surfaceType != NULL && surfaceType[ 0 ] != '\0' ) {
		const char* result = dict.GetString( va( "%s_%s", key, surfaceType ) );
		if ( result[ 0 ] == '_' ) {
			return NULL;
		}
		if ( result[ 0 ] != '\0' ) {
			return result;
		}
	}
	const char* result = dict.GetString( key );
	return result[ 0 ] != '\0' && result[ 0 ] != '_' ? result : NULL;
}

ETQW_OBJECT_EVENT( idEntity, addCheapDecal ) {
	if ( !g_decals.GetBool() ) {
		return;
	}
	const char* name = CheapDecalName( self->spawnArgs, EventArgString( args, 3 ), EventArgString( args, 4 ) );
	if ( name != NULL ) {
		Etqw_ProjectDecal( name, EventArgVector( args, 1 ), EventArgVector( args, 2 ) );
	}
}

struct etqwLoggedDecal_t {
	bool					inUse;
	const idMaterial*		material;
	idList< idDrawVert >	verts;
	idList< int >			indexes;
	renderEntity_t			renderEntity;
	qhandle_t				renderHandle;
};

static idList< etqwLoggedDecal_t >	loggedDecals;

static etqwLoggedDecal_t* LoggedDecal( int handle ) {
	if ( handle < 0 || handle >= loggedDecals.Num() || !loggedDecals[ handle ].inUse ) {
		return NULL;
	}
	return &loggedDecals[ handle ];
}

static void FreeDecalModel( etqwLoggedDecal_t& decal ) {
	if ( decal.renderHandle != -1 && gameRenderWorld != NULL ) {
		gameRenderWorld->FreeEntityDef( decal.renderHandle );
	}
	decal.renderHandle = -1;
	if ( decal.renderEntity.hModel != NULL ) {
		renderModelManager->FreeModel( decal.renderEntity.hModel );
		decal.renderEntity.hModel = NULL;
	}
}

static void UpdateDecalModel( etqwLoggedDecal_t& decal, int handle ) {
	FreeDecalModel( decal );
	if ( decal.verts.Num() == 0 || gameRenderWorld == NULL || decal.material == NULL ) {
		return;
	}
	idRenderModel* model = renderModelManager->AllocModel();
	model->InitEmpty( va( "_etqwloggeddecal_%d", handle ) );
	srfTriangles_t* tri = model->AllocSurfaceTriangles( decal.verts.Num(), decal.indexes.Num() );
	tri->numVerts = decal.verts.Num();
	tri->numIndexes = decal.indexes.Num();
	tri->bounds.Clear();
	for ( int i = 0; i < tri->numVerts; i++ ) {
		tri->verts[ i ] = decal.verts[ i ];
		tri->bounds.AddPoint( decal.verts[ i ].xyz );
	}
	for ( int i = 0; i < tri->numIndexes; i++ ) {
		tri->indexes[ i ] = decal.indexes[ i ];
	}
	modelSurface_t surf;
	surf.id = 0;
	surf.shader = decal.material;
	surf.geometry = tri;
	model->AddSurface( surf );
	model->FinishSurfaces();
	memset( &decal.renderEntity, 0, sizeof( decal.renderEntity ) );
	decal.renderEntity.hModel = model;
	decal.renderEntity.customShader = decal.material;
	decal.renderEntity.axis.Identity();
	decal.renderEntity.bounds = tri->bounds;
	for ( int i = 0; i < 4; i++ ) {
		decal.renderEntity.shaderParms[ i ] = 1.0f;
	}
	decal.renderHandle = gameRenderWorld->AddEntityDef( &decal.renderEntity );
}

ETQW_SYS_EVENT( allocDecal ) {
	int index = 0;
	while ( index < loggedDecals.Num() && loggedDecals[ index ].inUse ) {
		index++;
	}
	if ( index == loggedDecals.Num() ) {
		loggedDecals.Alloc();
	}
	etqwLoggedDecal_t& decal = loggedDecals[ index ];
	decal.inUse = true;
	decal.material = declManager->FindMaterial( EventArgString( args, 0 ) );
	decal.verts.Clear();
	decal.indexes.Clear();
	memset( &decal.renderEntity, 0, sizeof( decal.renderEntity ) );
	decal.renderHandle = -1;
	sdProgram::ReturnInteger( index );
}

ETQW_SYS_EVENT( freeDecal ) {
	etqwLoggedDecal_t* decal = LoggedDecal( EventArgInt( args, 0 ) );
	if ( decal != NULL ) {
		FreeDecalModel( *decal );
		decal->verts.Clear();
		decal->indexes.Clear();
		decal->inUse = false;
	}
}

ETQW_SYS_EVENT( resetDecal ) {
	etqwLoggedDecal_t* decal = LoggedDecal( EventArgInt( args, 0 ) );
	if ( decal != NULL ) {
		decal->verts.Clear();
		decal->indexes.Clear();
		FreeDecalModel( *decal );
	}
}

ETQW_SYS_EVENT( projectDecal ) {
	int handle = EventArgInt( args, 0 );
	etqwLoggedDecal_t* decal = LoggedDecal( handle );
	if ( decal == NULL ) {
		gameLocal.Warning( "ProjectDecal: NULL decal info" );
		return;
	}
	const idVec3& origin = EventArgVector( args, 1 );
	float depth = EventArgFloat( args, 3 );
	bool parallel = EventArgBool( args, 4 );
	const idVec3& size = EventArgVector( args, 5 );
	float angle = EventArgFloat( args, 6 );
	const idVec3& color = EventArgVector( args, 7 );
	if ( size.x <= 0.0f || size.y <= 0.0f ) {
		gameLocal.Warning( "idGameLocal::CreateProjectedDecal Invalid Size %f x %f", size.x, size.y );
		return;
	}
	if ( gameRenderWorld == NULL || decal->material == NULL ) {
		return;
	}
	float width = size.x * 0.5f;
	float height = size.y * 0.5f;
	idVec3 decalWinding[ 4 ] = {
		idVec3( width, height, 0.0f ),
		idVec3( -width, height, 0.0f ),
		idVec3( -width, -height, 0.0f ),
		idVec3( width, -height, 0.0f )
	};
	float s, c;
	idMath::SinCos16( DEG2RAD( angle ), s, c );
	idMat3 axis, axistemp;
	axis[ 2 ] = EventArgVector( args, 2 );
	axis[ 2 ].Normalize();
	axis[ 2 ].NormalVectors( axistemp[ 0 ], axistemp[ 1 ] );
	axis[ 0 ] = axistemp[ 0 ] * c + axistemp[ 1 ] * -s;
	axis[ 1 ] = axistemp[ 0 ] * -s + axistemp[ 1 ] * -c;
	idVec3 windingOrigin = origin + depth * axis[ 2 ];
	idVec3 projectionOrigin = parallel ? origin - depth * axis[ 2 ] : origin;
	idFixedWinding winding;
	winding += idVec5( windingOrigin + ( axis * decalWinding[ 0 ] ), idVec2( 1, 1 ) );
	winding += idVec5( windingOrigin + ( axis * decalWinding[ 1 ] ), idVec2( 0, 1 ) );
	winding += idVec5( windingOrigin + ( axis * decalWinding[ 2 ] ), idVec2( 0, 0 ) );
	winding += idVec5( windingOrigin + ( axis * decalWinding[ 3 ] ), idVec2( 1, 0 ) );
	int firstVert = decal->verts.Num();
	gameRenderWorld->ProjectDecalTriangles( winding, projectionOrigin, parallel, decal->material, decal->verts, decal->indexes );
	for ( int i = firstVert; i < decal->verts.Num(); i++ ) {
		idDrawVert& vert = decal->verts[ i ];
		vert.color[ 0 ] = idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, color.x ) * 255.0f );
		vert.color[ 1 ] = idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, color.y ) * 255.0f );
		vert.color[ 2 ] = idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, color.z ) * 255.0f );
		vert.color[ 3 ] = 255;
	}
	if ( developer.GetBool() ) {
		gameLocal.Printf( "projectDecal %d: %d triangles\n", handle, decal->indexes.Num() / 3 );
	}
	UpdateDecalModel( *decal, handle );
}

struct etqwEndGameStat_t {
	idStr					name;
	float					value;
	int						rank;
	idStr					team;
	float					data[ MAX_CLIENTS ];
};

static idList< etqwEndGameStat_t >	endGameStats;
static const int MAX_ENDGAME_STATS = 64;
static bool							endGameStatsSent;

ETQW_SYS_EVENT( allocEndGameStat ) {
	int index = endGameStats.Num();
	etqwEndGameStat_t& stat = endGameStats.Alloc();
	stat.name = "";
	stat.value = 0.0f;
	stat.rank = -1;
	stat.team = "";
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		stat.data[ i ] = -1.0f;
	}
	sdProgram::ReturnInteger( index );
}

ETQW_SYS_EVENT( setEndGameStatValue ) {
	int index = EventArgInt( args, 0 );
	idEntity* ent = EventArgEntity( args, 1 );
	if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
		gameLocal.Warning( "sdSysCallThread::Event_SetEndGameStatValue Invalid Player" );
		return;
	}
	if ( index >= 0 && index < endGameStats.Num() && ent->entityNumber < MAX_CLIENTS ) {
		endGameStats[ index ].data[ ent->entityNumber ] = EventArgFloat( args, 2 );
	}
}

ETQW_SYS_EVENT( setEndGameStatWinner ) {
	int index = EventArgInt( args, 0 );
	idEntity* ent = EventArgEntity( args, 1 );
	if ( ent == NULL ) {
		return;
	}
	if ( !ent->IsType( idPlayer::Type ) ) {
		gameLocal.Warning( "sdSysCallThread::Event_SetEndGameStatWinner Invalid Player" );
		return;
	}
	if ( index < 0 || index >= endGameStats.Num() || ent->entityNumber >= MAX_CLIENTS ) {
		return;
	}
	etqwEndGameStat_t& stat = endGameStats[ index ];
	stat.name = Etqw_UserInfoName( ent->entityNumber, "player" );
	stat.value = stat.data[ ent->entityNumber ];
	stat.rank = Etqw_ProficiencyRank( ent->entityNumber );
	stat.team = ent->spawnArgs.GetString( "etqw_team" );
}

static void SendEndGameStats( int clientNum ) {
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	msg.Init( buffer, sizeof( buffer ) );
	msg.BeginWriting();
	msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_ENDGAMESTATS );
	msg.WriteInt( endGameStats.Num() );
	for ( int i = 0; i < endGameStats.Num(); i++ ) {
		const etqwEndGameStat_t& stat = endGameStats[ i ];
		msg.WriteInt( stat.rank );
		msg.WriteString( stat.name.c_str() );
		msg.WriteFloat( stat.value );
		msg.WriteFloat( stat.data[ clientNum ] );
	}
	networkSystem->ServerSendReliableMessage( clientNum, msg );
}

ETQW_SYS_EVENT( sendEndGameStats ) {
	if ( gameLocal.isClient ) {
		return;
	}
	for ( int i = 0; i < endGameStats.Num(); i++ ) {
		gameLocal.Printf( "end game stat %d: %s %s %g\n", i, endGameStats[ i ].name.c_str(), endGameStats[ i ].team.c_str(), endGameStats[ i ].value );
	}
	endGameStatsSent = true;
	UI_HookEndGameStatsReceived( endGameStats.Num() > 0 );
	if ( endGameStats.Num() == 0 || !gameLocal.isServer ) {
		return;
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( i != gameLocal.localClientNum && gameLocal.entities[ i ] != NULL ) {
			SendEndGameStats( i );
		}
	}
}

void Etqw_EndGameStatsSendState( int clientNum ) {
	if ( endGameStatsSent && endGameStats.Num() > 0 ) {
		SendEndGameStats( clientNum );
	}
}

void Etqw_ClearEndGameStats( void ) {
	if ( endGameStats.Num() == 0 ) {
		return;
	}
	endGameStats.Clear();
	endGameStatsSent = false;
	if ( gameLocal.isServer ) {
		SendEndGameStats( -1 );
	}
}

void Etqw_EndGameStatsClientLeft( int clientNum ) {
	for ( int i = 0; i < endGameStats.Num(); i++ ) {
		endGameStats[ i ].data[ clientNum ] = -1.0f;
	}
}

void Etqw_EndGameStatsClientMessage( const idBitMsg& msg ) {
	int count = msg.ReadInt();
	if ( count < 0 || count > MAX_ENDGAME_STATS ) {
		return;
	}
	endGameStats.SetNum( count );
	for ( int i = 0; i < count; i++ ) {
		etqwEndGameStat_t& stat = endGameStats[ i ];
		stat.rank = msg.ReadInt();
		char name[ 256 ];
		msg.ReadString( name, sizeof( name ) );
		stat.name = name;
		stat.value = msg.ReadFloat();
		stat.team = "";
		for ( int j = 0; j < MAX_CLIENTS; j++ ) {
			stat.data[ j ] = -1.0f;
		}
		float localValue = msg.ReadFloat();
		if ( gameLocal.localClientNum >= 0 && gameLocal.localClientNum < MAX_CLIENTS ) {
			stat.data[ gameLocal.localClientNum ] = localValue;
		}
	}
	endGameStatsSent = count > 0;
	UI_HookEndGameStatsReceived( count > 0 );
}

bool Etqw_EndGameStatAward( int index, int clientNum, idStr& name, float& value, float& clientValue, idStr& rankMaterial, idStr& team ) {
	if ( !endGameStatsSent || index < 0 || index >= endGameStats.Num() ) {
		return false;
	}
	const etqwEndGameStat_t& stat = endGameStats[ index ];
	name = stat.name;
	value = stat.value;
	clientValue = clientNum >= 0 && clientNum < MAX_CLIENTS ? stat.data[ clientNum ] : -1.0f;
	declType_t type = declManager->GetDeclTypeFromName( "rankDef" );
	if ( type != DECL_MAX_TYPES && stat.rank >= 0 && stat.rank < declManager->GetNumDecls( type ) ) {
		rankMaterial = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, stat.rank ) )->dict.GetString( "material" );
	} else {
		rankMaterial = "";
	}
	team = stat.team;
	return true;
}

void Etqw_Events2MapShutdown( void ) {
	for ( int i = 0; i < loggedDecals.Num(); i++ ) {
		FreeDecalModel( loggedDecals[ i ] );
	}
	loggedDecals.Clear();
	endGameStats.Clear();
	endGameStatsSent = false;
}

class etqwMaskEditSession : public idClass {
public:
	CLASS_PROTOTYPE( etqwMaskEditSession );
};

CLASS_DECLARATION( idClass, etqwMaskEditSession )
END_CLASS

ETQW_SYS_EVENT( createMaskEditSession ) {
	sdProgram::ReturnObject( NULL );
}

ETQW_OBJECT_EVENT( etqwMaskEditSession, setDecalMaterial ) {
}

ETQW_OBJECT_EVENT( etqwMaskEditSession, openMask ) {
}

ETQW_OBJECT_EVENT( etqwMaskEditSession, setStampSize ) {
}

ETQW_OBJECT_EVENT( etqwMaskEditSession, updateProjection ) {
}

ETQW_OBJECT_EVENT( etqwMaskEditSession, saveAll ) {
}

ETQW_OBJECT_EVENT( etqwMaskEditSession, stamp ) {
	sdProgram::ReturnBoolean( false );
}
