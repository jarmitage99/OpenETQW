#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/CrosshairInfo.h"
#include "etqw/ui/PlayerIcon.h"
#include "etqw/ui/WorldToScreen.h"
#include "etqw/ui/PlayerProperties.h"
#include "etqw/ui/UiGame.h"
#include "etqw/ui/WayPointManager.h"
#include "Player.h"
#include "Weapon.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwBotWorld.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/ui/UiMain.h"

struct etqwFireTeam_t;
etqwFireTeam_t*	Etqw_PlayerFireTeam( int clientNum );
bool			Etqw_FireTeamInfo( int team, int index, idStr& name, bool& isPrivate, idList< int >& members );

extern idCVar g_friendlyColor;
extern idCVar g_neutralColor;
extern idCVar g_enemyColor;
extern idCVar net_clientLagOMeter;

idCVar g_drawPlayerIcons( "g_drawPlayerIcons", "1", CVAR_BOOL | CVAR_GAME | CVAR_ARCHIVE | CVAR_PROFILE, "Enables/Disables player icons" );
idCVar g_playerIconSize( "g_playerIconSize", "20", CVAR_FLOAT | CVAR_GAME | CVAR_ARCHIVE | CVAR_PROFILE, "Size of the screen space player icons" );
idCVar g_playerArrowIconSize( "g_playerArrowIconSize", "10", CVAR_FLOAT | CVAR_GAME | CVAR_ARCHIVE | CVAR_PROFILE, "Size of the screen space player arrow icons" );
idCVar g_playerIconAlphaScale( "g_playerIconAlphaScale", "0.5", CVAR_GAME | CVAR_FLOAT | CVAR_ARCHIVE | CVAR_PROFILE, "alpha to apply to world-based objective icons" );
idCVar g_showPlayerArrows( "g_showPlayerArrows", "1", CVAR_GAME | CVAR_INTEGER | CVAR_NETWORKSYNC, "enable/disable arrows above the heads of players (0=off,1=all,2=friendly only)" );
idCVar g_showPlayerClassIcon( "g_showPlayerClassIcon", "0", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE, "Force drawing of player class icon above players in the fireteam." );
idCVar g_keepFireTeamList( "g_keepFireTeamList", "0", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE | CVAR_PROFILE, "Always show the fireteam list on the HUD." );
idCVar g_fireteamColor( "g_fireteamColor", "1 1 1 1", CVAR_GAME | CVAR_ARCHIVE | CVAR_PROFILE, "color of fireteam units" );
idCVar g_fireteamLeaderColor( "g_fireteamLeaderColor", "1 1 0 1", CVAR_GAME | CVAR_ARCHIVE | CVAR_PROFILE, "color of fireteam leader" );

static sdCrosshairInfo			crosshairInfos[ MAX_CLIENTS ];
static sdCrosshairInfo*			activeCrosshairInfo = NULL;
static idEntityPtr< idEntity >	crosshairProxies[ MAX_CLIENTS ];
static int						crosshairProxyPositions[ MAX_CLIENTS ];
static idEntityPtr< idEntity >	crosshairCameras[ MAX_CLIENTS ];
static int						damageDealtSeen[ MAX_CLIENTS ];
static int						damageDealtViewClient = -1;
static idEntityPtr< idEntity >	damageDealtVictims[ MAX_CLIENTS ];
static idEntityPtr< idEntity >	activeViewProxy;

static etqwVehicle* AsVehicle( idEntity* entity ) {
	if ( entity == NULL || !entity->IsType( etqwVehicle::Type ) ) {
		return NULL;
	}
	return static_cast< etqwVehicle* >( entity );
}

static const idDict* VehiclePositionData( etqwVehicle* vehicle, int position ) {
	const idDeclEtqwVehicleScript* script = vehicle->GetVehicleScript();
	if ( script == NULL || position < 0 || position >= script->positions.Num() ) {
		return NULL;
	}
	return &script->positions[ position ].data;
}

static const idDict* UsablePositionInfo( idEntity* entity, int position ) {
	if ( entity == NULL || !entity->IsType( etqwScriptEntity::Type ) || position < 0 || position >= entity->spawnArgs.GetInt( "num_positions" ) ) {
		return NULL;
	}
	const idDeclEtqwStringMap* map = static_cast< const idDeclEtqwStringMap* >( declManager->FindType( DECL_ETQW_STRINGMAP, entity->spawnArgs.GetString( va( "str_position%i", position ) ), false ) );
	return map != NULL ? &map->dict : NULL;
}

static const idVec4& CvarColor( const idCVar& cvar ) {
	static idVec4 color;
	color.w = 1.0f;
	sdProperties::sdFromString( color.ToVec3(), cvar.GetString() );
	return color;
}

static bool CrosshairInfoEnabled( idPlayer* player ) {
	return g_showCrosshairInfo.GetInteger() != 0 && !UI_IsBeingBriefed( player );
}

static chInfoLine_t* ActiveCrosshairLine( int index ) {
	if ( activeCrosshairInfo == NULL || index < 0 || index >= activeCrosshairInfo->GetNumLines() ) {
		return NULL;
	}
	return &activeCrosshairInfo->GetLine( index );
}

void Etqw_UiCrosshairTrace( idPlayer* player, const trace_t& trace, float distance ) {
	if ( !CrosshairInfoEnabled( player ) ) {
		return;
	}
	int clientNum = player->entityNumber;
	sdCrosshairInfo& info = crosshairInfos[ clientNum ];
	idEntity* proxy = Etqw_PlayerProxy( player );
	int position = UI_PlayerProxyPositionId( player );
	idEntity* camera = Etqw_PlayerRemoteCamera( player );
	if ( crosshairProxies[ clientNum ].GetEntity() != proxy || crosshairProxyPositions[ clientNum ] != position || crosshairCameras[ clientNum ].GetEntity() != camera ) {
		crosshairProxies[ clientNum ] = proxy;
		crosshairProxyPositions[ clientNum ] = position;
		crosshairCameras[ clientNum ] = camera;
		info.Invalidate();
	}
	info.SetDistance( distance );
	if ( trace.fraction < 1.0f && trace.c.entityNum != ENTITYNUM_NONE ) {
		idEntity* traceEnt = gameLocal.entities[ trace.c.entityNum ];
		if ( info.GetEntity() != traceEnt || !info.IsValid() ) {
			info.SetEntity( traceEnt );
			info.SetStartTime( gameLocal.time );
		}
	}
	info.SetTrace( trace );
}

void Etqw_UiCrosshairBegin( idPlayer* player ) {
	activeCrosshairInfo = CrosshairInfoEnabled( player ) ? &crosshairInfos[ player->entityNumber ] : NULL;
}

void Etqw_UiCrosshairEnd( idPlayer* player, bool valid ) {
	if ( activeCrosshairInfo != NULL && valid ) {
		activeCrosshairInfo->Validate();
	}
	activeCrosshairInfo = NULL;
}

void Etqw_UiCrosshairInvalidate( idPlayer* player, bool clearEntity ) {
	sdCrosshairInfo& info = crosshairInfos[ player->entityNumber ];
	info.Invalidate();
	if ( clearEntity ) {
		info.SetEntity( NULL );
	}
}

void Etqw_UiCrosshairSetNumLines( int count ) {
	if ( activeCrosshairInfo != NULL ) {
		activeCrosshairInfo->SetNumLines( Max( 0, count ) );
	}
}

void Etqw_UiCrosshairAddLine( void ) {
	if ( activeCrosshairInfo != NULL ) {
		activeCrosshairInfo->SetNumLines( activeCrosshairInfo->GetNumLines() + 1 );
	}
}

void Etqw_UiCrosshairSetLineText( int index, const wchar_t* text ) {
	chInfoLine_t* line = ActiveCrosshairLine( index );
	if ( line != NULL ) {
		line->text = text;
	}
}

void Etqw_UiCrosshairSetLineTextIndex( int index, int handle ) {
	chInfoLine_t* line = ActiveCrosshairLine( index );
	const sdDeclLocStr* locStr = declHolder.FindLocStrByIndex( handle );
	if ( line != NULL && locStr != NULL ) {
		line->text = locStr->GetText();
	}
}

void Etqw_UiCrosshairSetLineMaterial( int index, const char* material ) {
	chInfoLine_t* line = ActiveCrosshairLine( index );
	if ( line != NULL ) {
		line->material = declHolder.FindMaterial( material );
	}
}

void Etqw_UiCrosshairSetLineColor( int index, const idVec3& color, float alpha ) {
	chInfoLine_t* line = ActiveCrosshairLine( index );
	if ( line != NULL ) {
		line->foreColor.ToVec3() = color;
		line->foreColor.w = alpha;
	}
}

void Etqw_UiCrosshairSetLineSize( int index, float x, float y ) {
	chInfoLine_t* line = ActiveCrosshairLine( index );
	if ( line != NULL ) {
		line->xy.x = x;
		line->xy.y = y;
	}
}

void Etqw_UiCrosshairSetLineFraction( int index, float fraction ) {
	chInfoLine_t* line = ActiveCrosshairLine( index );
	if ( line != NULL ) {
		line->frac = fraction;
	}
}

void Etqw_UiCrosshairSetLineType( int index, int type ) {
	chInfoLine_t* line = ActiveCrosshairLine( index );
	if ( line != NULL ) {
		line->type = static_cast< chInfoLineType_t >( type );
	}
}

sdCrosshairInfo& UI_GetCrosshairInfo( idPlayer* player ) {
	Etqw_PlayerUpdateCrosshair( player );
	return crosshairInfos[ player->entityNumber ];
}

static const int OCCLUSION_TRACE_FRAMES = 6;

struct uiOcclusionCache_t {
	int		spawnId;
	int		viewer;
	int		frame;
	bool	visible;
};

static uiOcclusionCache_t		occlusionCache[ MAX_GENTITIES ];

static bool TraceOcclusionBox( idEntity* entity, idPlayer* viewer, const idVec3& start ) {
	idBounds bounds = entity->GetPhysics()->GetBounds();
	idVec3 grow = ( bounds[ 1 ] - bounds[ 0 ] ) * entity->spawnArgs.GetFloat( "occlusion_query_bb_scale", "-0.125" );
	bounds[ 0 ] -= grow;
	bounds[ 1 ] += grow;
	const idVec3& origin = entity->GetRenderEntity()->origin;
	const idMat3& axis = entity->GetRenderEntity()->axis;
	idVec3 points[ 9 ];
	points[ 0 ] = bounds.GetCenter();
	bounds.ToPoints( &points[ 1 ] );
	idEntity* proxy = Etqw_PlayerProxy( viewer );
	idEntity* pass = proxy != NULL ? proxy : viewer;
	for ( int i = 0; i < 9; i++ ) {
		trace_t trace;
		gameLocal.clip.TracePoint( trace, start, origin + points[ i ] * axis, MASK_OPAQUE, pass );
		if ( trace.fraction >= 1.0f || trace.c.entityNum == entity->entityNumber ) {
			return true;
		}
	}
	return false;
}

bool UI_IsVisibleOcclusionTest( idEntity* entity ) {
	if ( !entity->spawnArgs.GetBool( "occlusion_query" ) ) {
		return true;
	}
	idPlayer* viewer = uiGame.GetLocalViewPlayer();
	if ( viewer == NULL || viewer->GetRenderView() == NULL ) {
		return true;
	}
	uiOcclusionCache_t& cache = occlusionCache[ entity->entityNumber ];
	int spawnId = gameLocal.GetSpawnId( entity );
	bool due = cache.spawnId != spawnId || cache.viewer != viewer->entityNumber || gameLocal.framenum < cache.frame || gameLocal.framenum - cache.frame >= OCCLUSION_TRACE_FRAMES;
	if ( !due && cache.frame != gameLocal.framenum && ( gameLocal.framenum + entity->entityNumber ) % OCCLUSION_TRACE_FRAMES == 0 ) {
		due = true;
	}
	if ( due ) {
		cache.spawnId = spawnId;
		cache.viewer = viewer->entityNumber;
		cache.frame = gameLocal.framenum;
		cache.visible = TraceOcclusionBox( entity, viewer, viewer->GetRenderView()->vieworg );
	}
	return cache.visible;
}

const idVec4& UI_ColorForAllegiance( int allegiance ) {
	switch ( allegiance ) {
		case ETQW_TA_FRIEND:
			return CvarColor( g_friendlyColor );
		case ETQW_TA_ENEMY:
			return CvarColor( g_enemyColor );
		default:
			return CvarColor( g_neutralColor );
	}
}

void UI_GetEntityDisplayIcons( idPlayer* viewPlayer, sdWorldToScreenConverter& converter, idList< sdEntityDisplayIconInfo >& icons ) {
	const renderView_t* view = viewPlayer->GetRenderView();
	if ( view == NULL ) {
		return;
	}
	for ( int i = 0; i < Etqw_HudNumWorldIcons(); i++ ) {
		idEntity* owner;
		sdEntityDisplayIconInfo info;
		bool above;
		bool teamColor;
		float cutoff;
		float alphaScale;
		if ( !Etqw_HudWorldIcon( i, owner, info.material, info.size, above, teamColor, cutoff, alphaScale ) ) {
			continue;
		}
		if ( !UI_IsVisibleOcclusionTest( owner ) ) {
			continue;
		}
		const idVec3& ownerOrigin = owner->GetRenderEntity()->origin;
		const idMat3& ownerAxis = owner->GetRenderEntity()->axis;
		idBounds ownerBounds = owner->GetPhysics()->GetBounds();
		idVec3 origin = ownerOrigin + ( ownerBounds.GetCenter() * ownerAxis );
		idVec3 delta = origin - view->vieworg;
		if ( delta * view->viewaxis[ 0 ] <= 0.0f ) {
			continue;
		}
		info.distance = delta.Length();
		if ( cutoff > 0.0f && info.distance > cutoff ) {
			continue;
		}
		if ( above ) {
			idBounds transformedBounds = ownerBounds;
			transformedBounds.RotateSelf( ownerAxis );
			float verticalOffset = ( transformedBounds[ 1 ].z - transformedBounds[ 0 ].z ) * 0.5f;
			origin.z += verticalOffset;
			if ( verticalOffset > 64.0f ) {
				origin.z += 64.0f;
			} else {
				origin.z += verticalOffset;
			}
		}
		converter.Transform( origin, info.origin );
		info.origin.y += info.size.y * 0.5f;
		info.color.Set( 1.0f, 1.0f, 1.0f, 1.0f );
		if ( teamColor ) {
			int allegiance = Etqw_EntityAllegiance( owner, viewPlayer );
			if ( allegiance != ETQW_TA_NEUTRAL ) {
				info.color = UI_ColorForAllegiance( allegiance );
			}
		}
		info.color.w *= alphaScale;
		icons.Append( info );
	}
}

static bool IsObscuredBySmoke( idPlayer* player, idPlayer* viewer ) {
	const int smokeExplodeDelay = 6000;
	const float maxSmokeRadius = 360.0f;
	const float maxSmokeRadiusTime = 5000.0f;
	idVec3 start = viewer->firstPersonViewOrigin;
	idVec3 end = player->firstPersonViewOrigin;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		const etqwBotSmokeGrenade_t& smoke = etqwBotWorldState.smokeGrenades[ i ];
		idEntity* ent = smoke.ent.GetEntity();
		if ( ent == NULL && smoke.birthTime + ETQW_BOT_SMOKE_GRENADE_LIFETIME < gameLocal.time ) {
			continue;
		}
		if ( smoke.birthTime + smokeExplodeDelay > gameLocal.time ) {
			continue;
		}
		idVec3 point = ent != NULL ? ent->GetPhysics()->GetOrigin() : smoke.origin;
		float xySpeed = ent != NULL ? ent->GetPhysics()->GetLinearVelocity().ToVec2().Length() : smoke.xySpeed;
		if ( xySpeed > 50.0f ) {
			continue;
		}
		point.z += 32.0f;
		float smokeRadius = maxSmokeRadius * ( ( gameLocal.time - ( smoke.birthTime + smokeExplodeDelay - 3000 ) ) / maxSmokeRadiusTime );
		if ( smokeRadius > maxSmokeRadius ) {
			smokeRadius = maxSmokeRadius;
		}
		idVec3 pVec = point - start;
		idVec3 vec = end - start;
		float f = idMath::ClampFloat( 0.0f, 1.0f, ( pVec * vec ) / vec.LengthSqr() );
		idVec3 vProj = pVec - ( f * vec );
		if ( vProj.LengthSqr() < Square( smokeRadius ) ) {
			return true;
		}
	}
	return false;
}

static int FireTeamCommander( idPlayer* member ) {
	etqwTeamInfo* team = member->etqwGameTeam;
	if ( team == NULL ) {
		return -1;
	}
	idStr name;
	bool isPrivate;
	idList< int > members;
	for ( int i = 0; Etqw_FireTeamInfo( team->GetIndex(), i, name, isPrivate, members ); i++ ) {
		if ( members.FindIndex( member->entityNumber ) != -1 ) {
			return members[ 0 ];
		}
	}
	return -1;
}

static const idMaterial* ClassMaterial( const idDict* classInfo, const char* key ) {
	const char* name = classInfo != NULL ? classInfo->GetString( key ) : "";
	if ( name[ 0 ] == '\0' ) {
		return NULL;
	}
	return declHolder.FindMaterial( name );
}

bool UI_GetPlayerIcon( idPlayer* player, idPlayer* viewer, sdPlayerDisplayIcon& icon, const sdWorldToScreenConverter& converter ) {
	if ( !g_drawPlayerIcons.GetBool() ) {
		return false;
	}

	if ( UI_IsSpectator( viewer ) || Etqw_PlayerTeleporting( viewer ) ) {
		return false;
	}

	if ( Etqw_WorldPlayZoneIndex( player->GetPhysics()->GetOrigin() ) != Etqw_WorldPlayZoneIndex( viewer->GetPhysics()->GetOrigin() ) ) {
		return false;
	}

	etqwTeamInfo* myTeam = player->etqwGameTeam;
	idPlayer* myPlayer = player;
	const idDeclEtqwGeneric* myClass = Etqw_FindPlayerClass( player->spawnArgs.GetString( "etqw_class" ), player->spawnArgs.GetString( "etqw_team" ) );

	if ( Etqw_EntityAllegiance( viewer, player ) != ETQW_TA_FRIEND && Etqw_PlayerIsDisguised( player ) ) {
		myTeam = Etqw_PlayerDisguiseTeam( player );
		myClass = Etqw_FindPlayerClass( Etqw_PlayerDisguiseClass( player ), myTeam != NULL ? myTeam->GetLookupName() : "" );
		myPlayer = Etqw_PlayerDisguiseClient( player );
		if ( myPlayer == NULL ) {
			myPlayer = player;
		}
	}

	if ( myClass == NULL ) {
		return false;
	}
	const idDict* classInfo = myClass->FindBlock( "info" );

	bool isFriendly = false;
	bool isSquad = false;
	bool squadLeader = false;

	icon.distance = ( player->GetPhysics()->GetOrigin() - viewer->GetRenderView()->vieworg ).LengthSqr();

	etqwVehicle* vehicle = AsVehicle( Etqw_PlayerProxy( player ) );

	if ( viewer->etqwGameTeam == myTeam ) {
		isFriendly = true;

		if ( vehicle != NULL ) {
			if ( Etqw_PlayerProxy( viewer ) == vehicle ) {
				return false;
			}
		}

		etqwFireTeam_t* ft1 = Etqw_PlayerFireTeam( viewer->entityNumber );
		etqwFireTeam_t* ft2 = Etqw_PlayerFireTeam( myPlayer->entityNumber );

		if ( ft1 != NULL || ft2 != NULL ) {
			if ( ft1 == ft2 ) {
				isSquad = true;

				if ( FireTeamCommander( myPlayer ) == player->entityNumber ) {
					squadLeader = true;
				}
			}
		} else {
			if ( Etqw_HudPlayerActiveTask( viewer ) == Etqw_HudPlayerActiveTask( myPlayer ) ) {
				isSquad = true;
			}
		}
	} else {
		if ( icon.distance > Square( 2048.0f ) ) {
			return false;
		}

		if ( vehicle == NULL ) {
			if ( !UI_IsVisibleOcclusionTest( player ) ) {
				return false;
			}

			if ( IsObscuredBySmoke( player, viewer ) ) {
				return false;
			}
		} else {
			if ( !UI_IsVisibleOcclusionTest( vehicle ) ) {
				return false;
			}
		}
	}

	float iconSize = g_playerIconSize.GetFloat();
	float arrowIconSize = g_playerArrowIconSize.GetFloat();
	bool showClassIcons = g_keepFireTeamList.GetBool() || g_showPlayerClassIcon.GetBool() || uiGame.localPlayerProperties.GetShowFireTeam();

	icon.player = player;

	if ( isSquad && showClassIcons ) {
		icon.offScreenIcon.material = ClassMaterial( classInfo, "mtr_icon_offscreen" );
		icon.offScreenIcon.color = colorWhite;
		icon.offScreenIcon.size = idVec2( arrowIconSize, arrowIconSize );
	} else {
		icon.offScreenIcon.material = NULL;
	}

	icon.arrowIcon.material = NULL;
	if ( g_showPlayerArrows.GetInteger() != 0 ) {
		if ( isFriendly ) {
			icon.arrowIcon.material = ClassMaterial( classInfo, "mtr_icon_friendly_arrow" );
		} else {
			if ( g_showPlayerArrows.GetInteger() == 1 ) {
				icon.arrowIcon.material = ClassMaterial( classInfo, "mtr_icon_enemy_arrow" );
			}
		}
		icon.arrowIcon.size = idVec2( arrowIconSize, arrowIconSize );

		if ( squadLeader ) {
			icon.arrowIcon.color = CvarColor( g_fireteamLeaderColor );
		} else if ( isSquad ) {
			icon.arrowIcon.color = CvarColor( g_fireteamColor );
		} else {
			icon.arrowIcon.color = UI_ColorForAllegiance( isFriendly ? ETQW_TA_FRIEND : ETQW_TA_ENEMY );
		}
	}

	icon.icon.material = Etqw_HudActivePlayerIcon( player->entityNumber );

	if ( icon.icon.material == NULL ) {
		if ( isSquad && showClassIcons ) {
			icon.icon.material = ClassMaterial( classInfo, "mtr_icon_class" );
		}
	}
	icon.icon.size = idVec2( iconSize, iconSize );
	icon.icon.color = UI_ColorForAllegiance( isFriendly ? ETQW_TA_FRIEND : ETQW_TA_ENEMY );
	icon.icon.color.w *= g_playerIconAlphaScale.GetFloat();

	idVec3 origin;
	jointHandle_t headJoint = player->GetAnimator()->GetJointHandle( player->spawnArgs.GetString( "bone_head" ) );
	sdPlayerIconSet::GetPosition( player, headJoint, 16.0f, origin );
	converter.Transform( origin, icon.origin );

	return true;
}

bool UI_GetPlayerIconProxyPosition( idPlayer* player, idVec3& origin ) {
	etqwVehicle* vehicle = AsVehicle( Etqw_PlayerProxy( player ) );
	if ( vehicle == NULL || idStr::Icmp( vehicle->spawnArgs.GetString( "spawnclass" ), "sdJetPack" ) == 0 ) {
		return false;
	}
	const idDict* data = VehiclePositionData( vehicle, vehicle->GetPlayerPosition( player ) );
	const char* jointName = data != NULL ? data->GetString( "joint_icon" ) : "";
	jointHandle_t joint = jointName[ 0 ] != '\0' ? vehicle->GetAnimator()->GetJointHandle( jointName ) : INVALID_JOINT;
	if ( joint == INVALID_JOINT ) {
		return false;
	}
	idMat3 jointAxis;
	vehicle->GetAnimator()->GetJointTransform( joint, gameLocal.time, origin, jointAxis );
	origin = vehicle->GetRenderEntity()->origin + ( origin * vehicle->GetRenderEntity()->axis );
	return true;
}

bool UI_IsBeingBriefed( idPlayer* player ) {
	return false;
}

const idBounds& UI_GetWayPointBounds( idEntity* entity ) {
	return entity->GetPhysics()->GetBounds();
}

const idVec3& UI_GetWayPointOrigin( idEntity* entity ) {
	return entity->GetPhysics()->GetOrigin();
}

const idMat3& UI_GetWayPointAxis( idEntity* entity ) {
	return entity->GetPhysics()->GetAxis();
}

void UI_SetClientWeaponLock( idPlayer* player, bool altAttack ) {
	player->buttonMask |= BUTTON_ATTACK | BUTTON_ZOOM;
}

void UI_RaiseWeapon( idPlayer* player ) {
	idWeapon* weapon = player->weapon.GetEntity();
	if ( weapon != NULL && weapon->IsHidden() ) {
		weapon->RaiseWeapon();
	}
}

bool UI_IsSpectator( idPlayer* player ) {
	return player->etqwGameTeam == NULL;
}

bool UI_IsDead( idPlayer* player ) {
	bool wantSpectate = !gameLocal.isClient && player->wantSpectate;
	return player->health <= 0 && !player->IsInLimbo() && !wantSpectate && !UI_IsSpectator( player );
}

bool UI_WantRespawn( idPlayer* player ) {
	return player->EtqwWantRespawn();
}

bool UI_IsReady( idPlayer* player ) {
	return Etqw_IsPlayerReady( player->entityNumber );
}

bool UI_IsLagged( idPlayer* player ) {
	return player->isLagged;
}

float UI_TargetIdRange( idPlayer* player ) {
	return player->spawnArgs.GetFloat( "target_id_range", "8192" );
}

bool UI_IsSinglePlayerToolTipPlaying( idPlayer* player ) {
	if ( player != gameLocal.GetLocalPlayer() ) {
		return false;
	}
	int index = Etqw_HudCurrentToolTip();
	declType_t type = declManager->GetDeclTypeFromName( "toolTip" );
	if ( index < 0 || type == DECL_MAX_TYPES || index >= declManager->GetNumDecls( type ) ) {
		return false;
	}
	const idDeclEtqwGeneric* toolTip = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, index ) );
	return toolTip->dict.GetBool( "singlePlayerToolTip" );
}

bool UI_TakeDamageDealt( idPlayer* player, int& damageType ) {
	int clientNum = player->entityNumber;
	if ( damageDealtViewClient != clientNum ) {
		damageDealtViewClient = clientNum;
		damageDealtSeen[ clientNum ] = player->lastHitTime;
	}
	bool newDamage = player->lastHitTime != 0 && player->lastHitTime != damageDealtSeen[ clientNum ];
	damageDealtSeen[ clientNum ] = player->lastHitTime;
	idEntity* victim = damageDealtVictims[ clientNum ].GetEntity();
	damageType = victim != NULL ? Etqw_EntityAllegiance( player, victim ) : ETQW_TA_NEUTRAL;
	return newDamage;
}

void UI_HookDamageDealt( idPlayer* attacker, idEntity* victim ) {
	damageDealtVictims[ attacker->entityNumber ] = victim;
}

idEntity* UI_DamageDealtVictim( const idPlayer* attacker ) {
	return damageDealtVictims[ attacker->entityNumber ].GetEntity();
}

void UI_HookVehicleOverDrive( idPlayer* driver, float fraction ) {
	if ( driver == NULL || driver != gameLocal.GetLocalPlayer() ) {
		return;
	}
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "vehicles.overDriveFraction", fraction );
}

void UI_GetLastDamageEvent( idPlayer* player, int& time, float& damage ) {
	int count = 0;
	const etqwDamageEvent_t* events = Etqw_PlayerDamageEvents( player, count );
	time = 0;
	damage = 0.0f;
	if ( events == NULL || count <= 0 ) {
		return;
	}
	int bestIndex = 0;
	for ( int i = 0; i < count; i++ ) {
		if ( events[ i ].hitTime > events[ bestIndex ].hitTime ) {
			bestIndex = i;
		}
	}
	time = events[ bestIndex ].hitTime;
	damage = events[ bestIndex ].hitDamage;
}

bool UI_LagOMeterEnabled( void ) {
	return net_clientLagOMeter.GetBool();
}

int UI_PlayerMaxHealth( idPlayer* player ) {
	return player->inventory.maxHealth;
}

idEntity* UI_PlayerProxyEntity( idPlayer* player ) {
	return Etqw_PlayerProxy( player );
}

int UI_PlayerProxyPositionId( idPlayer* player ) {
	idEntity* proxy = Etqw_PlayerProxy( player );
	etqwVehicle* vehicle = AsVehicle( proxy );
	if ( vehicle != NULL ) {
		return vehicle->GetPlayerPosition( player );
	}
	if ( proxy != NULL && proxy->IsType( etqwScriptEntity::Type ) ) {
		return static_cast< etqwScriptEntity* >( proxy )->GetPlayerPosition( player );
	}
	return -1;
}

float UI_WeaponSpreadFraction( idPlayer* player ) {
	idWeapon* weapon = player->weapon.GetEntity();
	if ( weapon == NULL ) {
		return 0.0f;
	}
	float fraction = idMath::Sqrt( weapon->EtqwSpreadNormalized() );
	float min = weapon->spawnArgs.GetFloat( "crosshair_spread_min", "0" );
	float max = weapon->spawnArgs.GetFloat( "crosshair_spread_max", "1" );
	float scale = weapon->spawnArgs.GetFloat( "crosshair_spread_scale", "1" );

	fraction = min + fraction * scale;
	if ( fraction > max ) {
		fraction = max;
	}
	return fraction;
}

bool UI_IsVehicle( idEntity* entity ) {
	return AsVehicle( entity ) != NULL;
}

static float VehicleHudSpeed( etqwVehicle* vehicle ) {
	static const char* wheeledControls[] = { "wheeled", "titan", "trojan", "hog", "husky", "platypus", "mcp", NULL };
	const char* control = vehicle->spawnArgs.GetString( "vehicle_control", "script" );
	const idVec3& velocity = vehicle->GetPhysics()->GetLinearVelocity();
	for ( int i = 0; wheeledControls[ i ] != NULL; i++ ) {
		if ( idStr::Cmp( control, wheeledControls[ i ] ) == 0 ) {
			return idMath::Fabs( velocity * vehicle->GetPhysics()->GetAxis()[ 0 ] );
		}
	}
	return velocity.Length();
}

static float RemainingTime( int endTime ) {
	if ( gameLocal.time > endTime ) {
		return 0.0f;
	}
	return MS2SEC( endTime - gameLocal.time );
}

void UI_GetVehicleHudInfo( idEntity* proxy, idPlayer* player, uiVehicleHudInfo_t& info ) {
	etqwVehicle* vehicle = AsVehicle( proxy );
	int position = UI_PlayerProxyPositionId( player );
	int minDisplayHealth = 0;
	int destructionEndTime = 0;

	if ( vehicle != NULL ) {
		etqwVehicleWeapon* weapon = vehicle->GetActiveWeapon( player );
		const etqwViewParms_t* view = vehicle->GetPositionViewParms( position );
		const idDict* data = VehiclePositionData( vehicle, position );

		info.empRemaining = RemainingTime( vehicle->empEndTime );
		if ( weapon != NULL ) {
			info.weaponEmpRemaining = RemainingTime( vehicle->weaponEmpEndTime );
		}
		info.speed = VehicleHudSpeed( vehicle );
		info.siegeMode = vehicle->GetMover() != NULL && vehicle->GetMover()->InSiegeMode();
		info.thirdPerson = view != NULL && view->thirdPerson;
		info.allowWeapon = data != NULL && data->GetBool( "allow_weapon" );

		minDisplayHealth = vehicle->GetDeathThroeHealth();
		destructionEndTime = vehicle->GetRouteWarningEndTime();
		info.wrongDirection = vehicle->GetRoutePositionWarning();
		info.kickDistance = vehicle->GetRouteKickDistance();

		info.showCrosshair = !( view != NULL && view->thirdPerson && !view->showCrosshairInThirdPerson );
		info.hideDecoyInfo = view != NULL && view->hideDecoyInfo;
		info.showTargetingInfo = view != NULL && view->showTargetingInfo;

		if ( weapon != NULL ) {
			info.weaponTitle = weapon->GetParms().GetString( "gunName" );
			info.weaponLookupName = weapon->GetName();
		}
	} else {
		const idDict* positionInfo = UsablePositionInfo( proxy, position );
		if ( positionInfo != NULL ) {
			info.hideDecoyInfo = positionInfo->GetBool( "hide_decoy_info", "0" );
			info.showTargetingInfo = positionInfo->GetBool( "show_targeting_info", "0" );
			info.weaponTitle = positionInfo->GetString( "gunName" );
			info.weaponLookupName = positionInfo->GetString( "weapon_name" );
		}
	}

	int maxHealth = proxy->spawnArgs.GetInt( "maxHealth", va( "%d", proxy->spawnArgs.GetInt( "health" ) ) );
	info.health = ( proxy->health - minDisplayHealth ) / static_cast< float >( maxHealth - minDisplayHealth );
	info.destructTime = destructionEndTime != 0 ? RemainingTime( destructionEndTime ) : 0.0f;
}

bool UI_GetWeaponHudInfo( idPlayer* player, int clipIndex, uiWeaponHudInfo_t& info ) {
	idWeapon* weapon = player->weapon.GetEntity();
	if ( weapon == NULL ) {
		return false;
	}

	bool clipBased = weapon->spawnArgs.GetBool( "clip_based", "1" );
	int available = weapon->AmmoAvailable();
	if ( clipIndex == 0 ) {
		const char* ammoType = weapon->spawnArgs.GetString( "etqw_ammo_type" );
		if ( clipBased ) {
			info.clip = weapon->AmmoInClip();
			info.shotsPerClip = weapon->ClipSize();
		} else if ( ammoType[ 0 ] != '\0' ) {
			info.clip = Max( 0, available );
			info.shotsPerClip = Etqw_PlayerMaxAmmo( player, ammoType );
		} else {
			info.clip = -1;
			info.shotsPerClip = -1;
		}
		info.totalClip = Max( 0, available );
		info.needsAmmo = weapon->AmmoRequired() != 0;
		info.shotsAvailable = weapon->EtqwScriptAmmoAvailable();
	} else {
		info.clip = clipBased ? 0 : -1;
		info.shotsPerClip = clipBased ? 0 : -1;
		info.totalClip = 0;
		info.needsAmmo = false;
		info.shotsAvailable = -1;
	}

	info.slot = -1;
	const idDeclEntityDef* def = gameLocal.FindEntityDef( player->spawnArgs.GetString( va( "def_weapon%d", player->EtqwIdealWeapon() ) ), false );
	if ( def != NULL ) {
		info.title = def->dict.GetString( "etqw_item_name" );
		info.lookupName = def->dict.GetString( "etqw_item" );
		const idDeclEtqwGeneric* slot = Etqw_FindGenericDecl( "invSlotDef", def->dict.GetString( "etqw_item_slot" ) );
		if ( slot != NULL ) {
			info.slot = slot->dict.GetInt( "bank" ) - 1;
		}
	}
	return true;
}

void UI_VehicleUpdateHud( idEntity* vehicle, idPlayer* player, guiHandle_t handle ) {
	if ( AsVehicle( vehicle ) == NULL ) {
		return;
	}
	etqwScript::idScriptObject* object = vehicle->GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "OnUpdateHud" ) : NULL;
	if ( func == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( player->GetEtqwScriptObject() );
	helper.Push( static_cast< int >( handle ) );
	object->CallNonBlockingScriptEvent( func, helper );
}

const char* UI_VehicleOverlayGui( idEntity* vehicle ) {
	if ( AsVehicle( vehicle ) != NULL ) {
		return vehicle->spawnArgs.GetString( "gui_vehicle" );
	}
	return vehicle->spawnArgs.GetString( "gui_usable_overlay" );
}

int UI_VehicleNumPositions( idEntity* vehicle ) {
	etqwVehicle* transport = AsVehicle( vehicle );
	if ( transport != NULL ) {
		return transport->GetNumPositions();
	}
	if ( vehicle->IsType( etqwScriptEntity::Type ) ) {
		return vehicle->spawnArgs.GetInt( "num_positions" );
	}
	return 0;
}

idPlayer* UI_VehiclePlayerAtPosition( idEntity* vehicle, int position ) {
	etqwVehicle* transport = AsVehicle( vehicle );
	if ( transport != NULL ) {
		return transport->GetPositionPlayer( position );
	}
	if ( vehicle->IsType( etqwScriptEntity::Type ) ) {
		return static_cast< etqwScriptEntity* >( vehicle )->GetBoundPlayer( position );
	}
	return NULL;
}

const char* UI_VehiclePositionTitle( idEntity* vehicle, int position ) {
	etqwVehicle* transport = AsVehicle( vehicle );
	if ( transport != NULL ) {
		const idDeclEtqwVehicleScript* script = transport->GetVehicleScript();
		if ( script == NULL || position < 0 || position >= script->positions.Num() ) {
			return "";
		}
		return script->positions[ position ].hudName.c_str();
	}
	const idDict* positionInfo = UsablePositionInfo( vehicle, position );
	return positionInfo != NULL ? positionInfo->GetString( "gunName" ) : "";
}

bool UI_GetTargetingInfo( idPlayer* player, idEntity*& target, bool& previous, bool& locked, float& percent ) {
	return Etqw_PlayerTargetingInfo( player, target, previous, locked, percent );
}

const idBounds* UI_GetSelectionBounds( idEntity* entity ) {
	static idBounds selectionBounds;
	if ( entity->IsType( idPlayer::Type ) ) {
		selectionBounds = entity->GetRenderEntity()->bounds.Expand( 64.0f );
		return &selectionBounds;
	}
	if ( !entity->IsType( etqwScriptEntity::Type ) && !entity->IsType( etqwVehicle::Type ) ) {
		return NULL;
	}
	if ( entity->IsType( etqwScriptEntity::Type ) && entity->spawnArgs.GetBool( "option_selection_combat_model" ) ) {
		selectionBounds = entity->GetRenderEntity()->bounds.Expand( 64.0f );
		return &selectionBounds;
	}
	if ( !entity->spawnArgs.GetVector( "selection_mins", "0 0 0", selectionBounds[ 0 ] ) || !entity->spawnArgs.GetVector( "selection_maxs", "0 0 0", selectionBounds[ 1 ] ) ) {
		return NULL;
	}
	return &selectionBounds;
}

idClass* UI_VehicleActiveWeaponEntity( idPlayer* player ) {
	idEntity* proxy = Etqw_PlayerProxy( player );
	if ( proxy == NULL || !proxy->IsType( etqwVehicle::Type ) ) {
		return NULL;
	}
	return static_cast< etqwVehicle* >( proxy )->GetActiveWeapon( player );
}

idEntity* UI_GetActiveViewProxy( void ) {
	return activeViewProxy.GetEntity();
}

void UI_SetActiveViewProxy( idEntity* entity ) {
	if ( activeViewProxy.GetEntity() != NULL ) {
		activeViewProxy = NULL;
		uiGame.localPlayerProperties.OnActiveViewProxyChanged( NULL );
	}

	if ( entity != NULL ) {
		activeViewProxy = entity;
		uiGame.localPlayerProperties.OnActiveViewProxyChanged( entity );
	}
}
