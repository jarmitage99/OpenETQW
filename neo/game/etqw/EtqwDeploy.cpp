#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "framework/DeclEntityDef.h"
#include "renderer/ModelManager.h"
#include "Game_local.h"
#include "Entity.h"
#include "Player.h"

#include "etqw/EtqwDeploy.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwPathing.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwTeams.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/ui/UiMain.h"
#include "etqw/EtqwUiHooks.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgBool;
using etqwScript::EventArgEntity;
using etqwScript::EventArgVector;

idCVar pm_deployThirdPersonRange( "pm_deployThirdPersonRange", "200", CVAR_GAME | CVAR_FLOAT, "camera distance from player in 3rd person" );
idCVar pm_deployThirdPersonHeight( "pm_deployThirdPersonHeight", "100", CVAR_GAME | CVAR_FLOAT, "height of camera from normal view height in 3rd person" );
idCVar pm_deployThirdPersonAngle( "pm_deployThirdPersonAngle", "0", CVAR_GAME | CVAR_FLOAT, "direction of camera from player in 3rd person in degrees (0 = behind player, 180 = in front)" );
idCVar g_skipDeployChecks( "g_skipDeployChecks", "0", CVAR_GAME | CVAR_BOOL | CVAR_CHEAT, "Skips deployment territory checks, etc" );


struct etqwDeployRequest_t {
	bool						active;
	int							objectIndex;
	idEntityPtr< idPlayer >		owner;
	idVec3						position;
	float						rotation;
	etqwTeamInfo*				team;
	int							callTime;
	idBounds					bounds;
	renderEntity_t				renderEntity;
	qhandle_t					renderHandle;
};

static etqwDeployRequest_t		requests[ MAX_CLIENTS ];
static bool						deployActive[ MAX_CLIENTS ];
static int						activateTime[ MAX_CLIENTS ];
static int						deploymentObject = -1;
static int						deploymentState = DR_FAILED;
static bool						deploymentMode = false;
static float					deploymentRotation = 0.0f;
static renderEntity_t			previewEntity;
static qhandle_t				previewHandle = -1;
static int						previewObject = -1;

static const idDeclEtqwGeneric* DeployObject( int index ) {
	declType_t type = declManager->GetDeclTypeFromName( "deployObject" );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		return NULL;
	}
	return static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, index ) );
}

static const idDict* PlacementInfo( const idDeclEtqwGeneric* object ) {
	const char* name = object->dict.GetString( "str_placement" );
	if ( name[ 0 ] == '\0' ) {
		return NULL;
	}
	const idDecl* decl = declManager->FindType( DECL_ETQW_STRINGMAP, name, false );
	if ( decl == NULL ) {
		return NULL;
	}
	return &static_cast< const idDeclEtqwStringMap* >( decl )->dict;
}

static float ObjectSize( const idDeclEtqwGeneric* object ) {
	const idDict* placement = PlacementInfo( object );
	if ( placement == NULL ) {
		return 128.0f;
	}
	idRenderModel* model = renderModelManager->FindModel( placement->GetString( "model" ) );
	if ( model == NULL ) {
		return 128.0f;
	}
	idBounds bounds = model->Bounds();
	bounds[ 0 ].z = 0.0f;
	bounds[ 1 ].z = 0.0f;
	return bounds.GetRadius() * object->dict.GetFloat( "mdl_scale_factor", "1" );
}

static void DeployView( idPlayer* player, idVec3& origin, idMat3& axis ) {
	renderView_t* view = player->GetRenderView();
	if ( view == NULL ) {
		player->GetViewPos( origin, axis );
		return;
	}
	renderView_t saved = *view;
	player->OffsetThirdPersonView( pm_deployThirdPersonAngle.GetFloat(), pm_deployThirdPersonRange.GetFloat(), pm_deployThirdPersonHeight.GetFloat(), true );
	origin = view->vieworg;
	axis = view->viewaxis;
	*view = saved;
}

static bool DeployPosition( idPlayer* player, idVec3& point ) {
	idVec3 origin;
	idMat3 axis;
	DeployView( player, origin, axis );
	trace_t trace;
	gameLocal.clip.TracePoint( trace, origin, origin + axis[ 0 ] * 2048.0f, MASK_SOLID | MASK_OPAQUE, player );
	if ( trace.fraction == 1.0f ) {
		point.Zero();
		return false;
	}
	point = trace.endpos;
	return true;
}

static bool SkyCheck( const idVec3& location ) {
	trace_t trace;
	gameLocal.clip.TracePoint( trace, location, location + idVec3( 0.0f, 0.0f, 65535.0f ), MASK_SHOT_RENDERMODEL, NULL );
	return trace.c.material != NULL && ( trace.c.material->GetSurfaceFlags() & SURF_NOIMPACT ) != 0;
}

static int CheckRequestBlock( const idBounds& bounds ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( requests[ i ].active && requests[ i ].bounds.IntersectsBounds( bounds ) ) {
			return DR_WARNING;
		}
	}
	return DR_CLEAR;
}

static int CheckDeployPosition( idPlayer* player, const idVec3& point, const idDeclEtqwGeneric* object ) {
	if ( player->spectating || object == NULL ) {
		return DR_CONDITION_FAILED;
	}
	int mask = Etqw_GetDeploymentMaskHandle( object->dict.GetString( "mask" ) );
	if ( g_skipDeployChecks.GetBool() ) {
		return DR_CLEAR;
	}
	if ( !SkyCheck( point ) ) {
		return DR_CONDITION_FAILED;
	}
	if ( Etqw_TerritoryForPoint( point, player->etqwGameTeam, true, false ) == NULL ) {
		return DR_CONDITION_FAILED;
	}
	idBounds bounds( point );
	bounds.ExpandSelf( ObjectSize( object ) );
	if ( !Etqw_CheckDeployMask( bounds, mask ) ) {
		return DR_FAILED;
	}
	idBounds blockBounds = bounds;
	blockBounds[ 1 ].z += 128.0f;
	idEntity* entities[ MAX_GENTITIES ];
	int count = gameLocal.clip.EntitiesTouchingBounds( blockBounds, -1, entities, MAX_GENTITIES );
	for ( int i = 0; i < count; i++ ) {
		if ( entities[ i ]->spawnArgs.GetBool( "etqw_prevent_deployment" ) ) {
			return DR_WARNING;
		}
	}
	if ( requests[ player->entityNumber ].active ) {
		return DR_WARNING;
	}
	return CheckRequestBlock( bounds );
}

static int DeployResult( idPlayer* player, const idDeclEtqwGeneric* object, idVec3& point ) {
	if ( !DeployPosition( player, point ) ) {
		return DR_OUT_OF_RANGE;
	}
	return CheckDeployPosition( player, point, object );
}

static void FreeRequestModel( etqwDeployRequest_t& request ) {
	if ( request.renderHandle != -1 && gameRenderWorld != NULL ) {
		gameRenderWorld->FreeEntityDef( request.renderHandle );
	}
	request.renderHandle = -1;
}

static void ClearRequest( int index ) {
	if ( index < 0 || index >= MAX_CLIENTS ) {
		gameLocal.Warning( "idGameLocal::ClearDeployRequest Index out of Bounds '%i'", index );
		return;
	}
	FreeRequestModel( requests[ index ] );
	requests[ index ].active = false;
}

static bool RequestDeployment( idPlayer* player, int objectIndex, const idVec3& position, float rotation, int delayMS ) {
	const idDeclEtqwGeneric* object = DeployObject( objectIndex );
	etqwGameRules* rules = Etqw_GetRules();
	if ( player == NULL || object == NULL || player->etqwGameTeam == NULL || ( rules != NULL && rules->GetState() >= etqwGameRules::GS_GAMEREVIEW ) ) {
		return false;
	}
	etqwDeployRequest_t& request = requests[ player->entityNumber ];
	if ( request.active ) {
		return false;
	}
	idVec3 start = position;
	start.z += 64.0f;
	trace_t trace;
	gameLocal.clip.TracePoint( trace, start, start - idVec3( 0.0f, 0.0f, 2048.0f ), CONTENTS_SOLID | CONTENTS_BODY | CONTENTS_MONSTERCLIP, player );
	idVec3 ground = trace.endpos;
	if ( ground.z > position.z + 64.0f ) {
		ground = position;
	}
	request.active = true;
	request.objectIndex = objectIndex;
	request.owner = player;
	request.position = ground;
	request.rotation = rotation;
	request.team = player->etqwGameTeam;
	request.callTime = gameLocal.time + object->dict.GetInt( "wait_time", "10" ) + delayMS;
	request.bounds = idBounds( ground );
	request.bounds.ExpandSelf( ObjectSize( object ) );
	memset( &request.renderEntity, 0, sizeof( request.renderEntity ) );
	request.renderHandle = -1;
	const idDict* placement = PlacementInfo( object );
	if ( placement != NULL ) {
		gameEdit->ParseSpawnArgsToRenderEntity( placement, &request.renderEntity );
	}
	request.renderEntity.shaderParms[ SHADERPARM_TIMEOFFSET ] = -MS2SEC( gameLocal.time );
	gameLocal.Printf( "deploy request %s by %s at %s\n", object->GetName(), player->GetUserInfo()->GetString( "ui_name" ), ground.ToString( 0 ) );
	return true;
}

bool Etqw_BotRequestDeployment( idPlayer* player, const char* objectName, const idVec3& point, float rotation ) {
	declType_t type = declManager->GetDeclTypeFromName( "deployObject" );
	if ( type == DECL_MAX_TYPES ) {
		return false;
	}
	const idDecl* decl = declManager->FindType( type, objectName, false );
	if ( decl == NULL ) {
		gameLocal.DWarning( "Can't find deployable %s in \"RequestDeployableAtLocation\"!", objectName );
		return false;
	}
	if ( CheckDeployPosition( player, point, static_cast< const idDeclEtqwGeneric* >( decl ) ) != DR_CLEAR ) {
		return false;
	}
	return RequestDeployment( player, decl->Index(), point, rotation, 0 );
}

static bool CallForDropOff( etqwDeployRequest_t& request ) {
	idPlayer* owner = request.owner.GetEntity();
	const idDeclEtqwGeneric* object = DeployObject( request.objectIndex );
	if ( owner == NULL || object == NULL ) {
		gameLocal.Warning( "sdDeployRequest::CallForDropOff Owner No Longer Exists" );
		return false;
	}
	const idDeclEntityDef* carrier = gameLocal.FindEntityDef( object->dict.GetString( "def_deployable_carrier" ), false );
	const idDeclEntityDef* deployable = gameLocal.FindEntityDef( object->dict.GetString( "def_deployable" ), false );
	if ( carrier == NULL || deployable == NULL ) {
		gameLocal.Warning( "deploy object '%s' has no carrier or deployable", object->GetName() );
		return false;
	}
	idEntity* other = NULL;
	if ( !gameLocal.SpawnEntityDef( carrier->dict, &other ) || other == NULL ) {
		gameLocal.Warning( "could not spawn the deployable transport '%s'", carrier->GetName() );
		return false;
	}
	Etqw_SetEntityTeam( other, request.team );
	etqwScript::idScriptObject* script = other->GetEtqwScriptObject();
	if ( script != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( static_cast< float >( deployable->Index() ) );
		helper.Push( static_cast< float >( owner->entityNumber ) );
		helper.Push( request.position );
		helper.Push( request.rotation );
		script->CallNonBlockingScriptEvent( script->GetFunction( "OnSetDeploymentParms" ), helper );
	}
	gameLocal.Printf( "deploy carrier %s for %s\n", other->name.c_str(), object->GetName() );
	return true;
}

static void UpdatePreview( idPlayer* player ) {
	const idDeclEtqwGeneric* object = DeployObject( deploymentObject );
	const idDict* placement = object != NULL ? PlacementInfo( object ) : NULL;
	if ( player == NULL || !deployActive[ player->entityNumber ] || placement == NULL || gameRenderWorld == NULL ) {
		if ( previewHandle != -1 && gameRenderWorld != NULL ) {
			gameRenderWorld->FreeEntityDef( previewHandle );
		}
		previewHandle = -1;
		previewObject = -1;
		return;
	}
	if ( previewObject != deploymentObject ) {
		if ( previewHandle != -1 ) {
			gameRenderWorld->FreeEntityDef( previewHandle );
			previewHandle = -1;
		}
		memset( &previewEntity, 0, sizeof( previewEntity ) );
		gameEdit->ParseSpawnArgsToRenderEntity( placement, &previewEntity );
		previewObject = deploymentObject;
	}
	idVec3 point;
	int result = DeployResult( player, object, point );
	if ( result == DR_OUT_OF_RANGE || previewEntity.hModel == NULL ) {
		if ( previewHandle != -1 ) {
			gameRenderWorld->FreeEntityDef( previewHandle );
			previewHandle = -1;
		}
		return;
	}
	idVec4 color = result == DR_CLEAR ? colorGreen : ( result == DR_WARNING ? colorYellow : colorRed );
	previewEntity.shaderParms[ SHADERPARM_RED ] = color.x;
	previewEntity.shaderParms[ SHADERPARM_GREEN ] = color.y;
	previewEntity.shaderParms[ SHADERPARM_BLUE ] = color.z;
	previewEntity.origin = point;
	previewEntity.origin.z += 32.0f;
	previewEntity.axis = idAngles( 0.0f, deploymentRotation, 0.0f ).ToMat3();
	if ( previewHandle == -1 ) {
		previewHandle = gameRenderWorld->AddEntityDef( &previewEntity );
	} else {
		gameRenderWorld->UpdateEntityDef( previewHandle, &previewEntity );
	}
}

void Etqw_DeployThink( void ) {
	idPlayer* local = gameLocal.GetLocalPlayer();
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		etqwDeployRequest_t& request = requests[ i ];
		if ( !request.active ) {
			continue;
		}
		bool show = local != NULL && local->etqwGameTeam == request.team && request.renderEntity.hModel != NULL && gameRenderWorld != NULL;
		if ( show ) {
			request.renderEntity.shaderParms[ SHADERPARM_RED ] = colorLtGrey.x;
			request.renderEntity.shaderParms[ SHADERPARM_GREEN ] = colorLtGrey.y;
			request.renderEntity.shaderParms[ SHADERPARM_BLUE ] = colorLtGrey.z;
			request.renderEntity.origin = request.position;
			request.renderEntity.origin.z += 32.0f;
			request.renderEntity.axis = idAngles( 0.0f, request.rotation, 0.0f ).ToMat3();
			if ( request.renderHandle == -1 ) {
				request.renderHandle = gameRenderWorld->AddEntityDef( &request.renderEntity );
			} else {
				gameRenderWorld->UpdateEntityDef( request.renderHandle, &request.renderEntity );
			}
		} else {
			FreeRequestModel( request );
		}
		if ( request.callTime != -1 && gameLocal.time > request.callTime ) {
			if ( !CallForDropOff( request ) ) {
				ClearRequest( i );
				continue;
			}
			request.callTime = -1;
		}
	}
	if ( local != NULL && deploymentMode && DeployObject( deploymentObject ) != NULL && DeployObject( deploymentObject )->dict.GetBool( "allow_rotation", "1" ) ) {
		deploymentRotation = idMath::AngleNormalize360( local->viewAngles.yaw );
	}
	UpdatePreview( local );
}

void Etqw_DeployMapShutdown( void ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		requests[ i ].renderHandle = -1;
		requests[ i ].active = false;
		deployActive[ i ] = false;
		activateTime[ i ] = 0;
	}
	previewHandle = -1;
	previewObject = -1;
	deploymentObject = -1;
	deploymentMode = false;
	deploymentState = DR_FAILED;
	deploymentRotation = 0.0f;
}

bool Etqw_PlayerDeployActive( const idPlayer* player ) {
	return player->entityNumber >= 0 && player->entityNumber < MAX_CLIENTS && deployActive[ player->entityNumber ];
}

bool Etqw_PlayerHasDeployRequest( const idPlayer* player ) {
	return player->entityNumber >= 0 && player->entityNumber < MAX_CLIENTS && requests[ player->entityNumber ].active;
}

void Etqw_PlayerActivatePressed( const idPlayer* player ) {
	if ( player->entityNumber >= 0 && player->entityNumber < MAX_CLIENTS ) {
		activateTime[ player->entityNumber ] = gameLocal.time;
	}
}

ETQW_OBJECT_EVENT( idPlayer, enterDeploymentMode ) {
	deployActive[ self->entityNumber ] = true;
	UI_HookDeploymentMode( self, true );
}

ETQW_OBJECT_EVENT( idPlayer, exitDeploymentMode ) {
	deployActive[ self->entityNumber ] = false;
	UI_HookDeploymentMode( self, false );
}

ETQW_OBJECT_EVENT( idPlayer, getDeploymentActive ) {
	sdProgram::ReturnBoolean( deployActive[ self->entityNumber ] );
}

ETQW_OBJECT_EVENT( idPlayer, getDeploymentPosition ) {
	idVec3 point;
	DeployPosition( self, point );
	sdProgram::ReturnVector( point );
}

ETQW_OBJECT_EVENT( idPlayer, getDeployResult ) {
	const idDeclEtqwGeneric* object = DeployObject( EventArgInt( args, 0 ) );
	if ( object == NULL ) {
		gameLocal.Warning( "idPlayer::Event_GetDeployResult Invalid Deploy Object Index" );
		sdProgram::ReturnInteger( DR_FAILED );
		return;
	}
	idVec3 point;
	sdProgram::ReturnInteger( DeployResult( self, object, point ) );
}

ETQW_OBJECT_EVENT( idPlayer, getDeploymentRequest ) {
	sdProgram::ReturnInteger( requests[ self->entityNumber ].active ? self->entityNumber : -1 );
}

ETQW_OBJECT_EVENT( idPlayer, getButton ) {
	const usercmd_t& cmd = self->usercmd;
	bool value = false;
	switch ( EventArgInt( args, 0 ) ) {
		case 0:
			value = ( cmd.buttons & BUTTON_ATTACK ) != 0;
			break;
		case 1:
			value = ( cmd.buttons & BUTTON_RUN ) != 0;
			break;
		case 4:
			value = ( cmd.flags & UCF_SPRINT ) != 0;
			break;
		case 5:
			value = activateTime[ self->entityNumber ] == gameLocal.time;
			break;
		case 6:
			value = ( cmd.buttons & BUTTON_ZOOM ) != 0;
			break;
		default:
			break;
	}
	sdProgram::ReturnBoolean( value );
}

int Etqw_DeployPreview( idPlayer* player, const idDeclEtqwGeneric* object, idVec3& point ) {
	return DeployResult( player, object, point );
}

float Etqw_DeployRotation( void ) {
	return deploymentRotation;
}

ETQW_SYS_EVENT( setDeploymentObject ) {
	deploymentObject = EventArgInt( args, 0 );
	UI_DeploySetObject( DeployObject( deploymentObject ) );
}

ETQW_SYS_EVENT( setDeploymentState ) {
	deploymentState = EventArgInt( args, 0 );
	UI_DeploySetState( deploymentState );
}

ETQW_SYS_EVENT( setDeploymentMode ) {
	deploymentMode = EventArgBool( args, 0 );
	UI_DeploySetMode( deploymentMode );
}

ETQW_SYS_EVENT( getDeploymentMode ) {
	sdProgram::ReturnBoolean( deploymentMode );
}

ETQW_SYS_EVENT( getDeploymentRotation ) {
	sdProgram::ReturnFloat( deploymentRotation );
}

ETQW_SYS_EVENT( allowDeploymentRotation ) {
	const idDeclEtqwGeneric* object = DeployObject( deploymentObject );
	sdProgram::ReturnBoolean( object != NULL && object->dict.GetBool( "allow_rotation", "1" ) );
}

ETQW_SYS_EVENT( requestDeployment ) {
	idEntity* other = EventArgEntity( args, 0 );
	if ( DeployObject( EventArgInt( args, 1 ) ) == NULL ) {
		gameLocal.Warning( "sdSysCallThread::Event_RequestDeployment Deployment Object Index OOB" );
		sdProgram::ReturnBoolean( false );
		return;
	}
	if ( other == NULL || !other->IsType( idPlayer::Type ) ) {
		gameLocal.Warning( "sdSysCallThread::Event_RequestDeployment Entity Is Not a Player" );
		sdProgram::ReturnBoolean( true );
		return;
	}
	sdProgram::ReturnBoolean( RequestDeployment( static_cast< idPlayer* >( other ), EventArgInt( args, 1 ), EventArgVector( args, 2 ), EventArgFloat( args, 3 ), SEC2MS( EventArgFloat( args, 4 ) ) ) );
}

ETQW_SYS_EVENT( requestCheckedDeployment ) {
	idEntity* other = EventArgEntity( args, 0 );
	const idDeclEtqwGeneric* object = DeployObject( EventArgInt( args, 1 ) );
	if ( object == NULL || other == NULL || !other->IsType( idPlayer::Type ) ) {
		sdProgram::ReturnBoolean( false );
		return;
	}
	idPlayer* player = static_cast< idPlayer* >( other );
	idVec3 point;
	if ( DeployResult( player, object, point ) != DR_CLEAR ) {
		sdProgram::ReturnBoolean( false );
		return;
	}
	sdProgram::ReturnBoolean( RequestDeployment( player, EventArgInt( args, 1 ), point, EventArgFloat( args, 2 ), SEC2MS( EventArgFloat( args, 3 ) ) ) );
}

ETQW_SYS_EVENT( clearDeployRequest ) {
	ClearRequest( EventArgInt( args, 0 ) );
}

ETQW_SYS_EVENT( allocHudModule ) {
	sdProgram::ReturnInteger( UI_AllocHudModule( etqwScript::EventArgString( args, 0 ), EventArgInt( args, 1 ), etqwScript::EventArgBool( args, 2 ) ) );
}

ETQW_SYS_EVENT( freeHudModule ) {
	UI_FreeHudModule( EventArgInt( args, 0 ) );
}
