#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/PlayerProperties.h"
#include "etqw/ui/LimboProperties.h"
#include "etqw/ui/CrosshairInfo.h"
#include "Player.h"
#include "Weapon.h"

#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UserInterfaceTypes.h"
#include "etqw/ui/UIIconNotification.h"
#include "etqw/ui/UserInterfaceManager.h"



#include "etqw/ui/WorldToScreen.h"

typedef sdUIIconNotification::iconHandle_t iconHandle_t;

static bool ShowFireTeamKeyDown( void ) {
	for ( int i = 0; i < K_LAST_KEY; i++ ) {
		if ( common->IsKeyDown( i ) && idStr::Icmp( common->GetKeyBinding( i ), "_showFireTeam" ) == 0 ) {
			return true;
		}
	}
	return false;
}

sdPlayerProperties::sdPlayerProperties( void ) {
	localPlayer			= NULL;
	commandMapExpanding	= false;

	killedPlayerMessage			= NULL;
	killedByPlayerMessage		= NULL;
	killedPlayerTeamMessage		= NULL;
	killedByPlayerTeamMessage	= NULL;
}

void sdPlayerProperties::InitGUIs( void ) {
	if ( !UI_DoClientSideStuff() ) {
		return;
	}

	playerHud			.Reset( new sdPlayerHud() );
	playerHud->InitGui( "hud", false  );

	limboMenu			.Reset( new sdLimboMenu() );
	limboMenu->InitGui( "limbo", false );

	deployMenu			.Reset( new sdDeployMenu() );

	quickChatMenu		.Reset( new sdQuickChatMenu() );
	quickChatMenu->InitGui( "quickchat", false );

	fireTeamMenu		.Reset( new sdFireTeamMenu() );
	fireTeamMenu->InitGui( "fireteam", false );

	contextMenu		.Reset( new sdQuickChatMenu() );
	contextMenu->InitGui( "context", false );

	chatMenu			.Reset( new sdChatMenu() );
	chatMenu->InitGui( "chat", false );

	takeViewNoteMenu	.Reset( new sdTakeViewNoteMenu() );
	takeViewNoteMenu->InitGui( "takeViewNote", false );

	weaponSelectionMenu .Reset( new sdWeaponSelectionMenu() );
	weaponSelectionMenu->InitGui( "weaponSelection", false );

	postProcess			.Reset( new sdPostProcess() );
	postProcess->InitGui( "guis/postprocess" );

	uiGame.FreeUserInterface( scoreBoard );
	scoreBoard			= uiGame.LoadUserInterface( "scoreboard", false, false );

	InitGUIStates();
}

void sdPlayerProperties::InitGUIStates() {
	if ( !UI_DoClientSideStuff() ) {
		return;
	}

	deployMenu->Enable( false );
	deployMenu->SetSort( -1 );

	fireTeamMenu->SetSort( -2 );

	quickChatMenu->SetSort( -3 );
	contextMenu->SetSort( -3 );
	chatMenu->SetSort( -2 );

	limboMenu->SetSort( -100 );

	weaponSelectionMenu->SetSort( 0 );
	weaponSelectionMenu->Enable( true );

	playerHud->SetSort( 0 );
	playerHud->Enable( true );

	postProcess->Enable( true );
}

SD_UI_PUSH_CLASS_TAG( sdPlayerProperties )
void sdPlayerProperties::Init( void ) {
	properties.RegisterProperty( "health",					health );
	properties.RegisterProperty( "maxHealth",				maxHealth );
	properties.RegisterProperty( "speed",					speed );
	properties.RegisterProperty( "name",					name );
	properties.RegisterProperty( "role",					role );
	properties.RegisterProperty( "roleTitle",				roleTitle );
	properties.RegisterProperty( "xp",						xp );
	properties.RegisterProperty( "rank",					rank );
	properties.RegisterProperty( "rankMaterial",			rankMaterial );
	properties.RegisterProperty( "yaw",						yaw );
	properties.RegisterProperty( "vehicleYaw",				vehicleYaw );
	properties.RegisterProperty( "pitch",					pitch );
	properties.RegisterProperty( "spreadFraction",			spreadFraction );
	properties.RegisterProperty( "dead",					isDead );
	properties.RegisterProperty( "viewDead",				isViewDead );
	properties.RegisterProperty( "limbo",					isInLimbo );
	properties.RegisterProperty( "spawning",				isSpawning );
	properties.RegisterProperty( "spectateClient",			spectateClient );
	properties.RegisterProperty( "location",				location );
	properties.RegisterProperty( "serverInfoChanged",		serverInfoChanged );
	properties.RegisterProperty( "voiceSendMode",			voiceSendMode );

	properties.RegisterProperty( "nextVoteTime",			nextVoteTime );
	properties.RegisterProperty( "gdfCriticalClass",		gdfCriticalClass );
	properties.RegisterProperty( "stroggCriticalClass",		stroggCriticalClass );

	properties.RegisterProperty( "inProxy",					inProxy );
	properties.RegisterProperty( "vehicleValid",			vehicleValid );
	properties.RegisterProperty( "vehicleHealth",			vehicleHealth );
	properties.RegisterProperty( "vehiclePosition",			vehiclePosition );
	properties.RegisterProperty( "vehicleDestructTime",		vehicleDestructTime );
	properties.RegisterProperty( "vehicleWrongDirection",	vehicleWrongDirection );
	properties.RegisterProperty( "vehicleKickDistance",		vehicleKickDistance );
	properties.RegisterProperty( "vehicleEMPed",			vehicleEMPed );
	properties.RegisterProperty( "vehicleWeaponEMPed",		vehicleWeaponEMPed );
	properties.RegisterProperty( "vehicleSiegeMode",		vehicleSiegeMode );
	properties.RegisterProperty( "vehicleThirdPerson",		vehicleThirdPerson );

	properties.RegisterProperty( "weaponName",				weaponName );
	properties.RegisterProperty( "weaponLookupName",		weaponLookupName );
	properties.RegisterProperty( "weaponNeedsAmmo",			weaponNeedsAmmo );
	properties.RegisterProperty( "weaponClip",				weaponClip );
	properties.RegisterProperty( "weaponTotalClip",			weaponTotalClip );
	properties.RegisterProperty( "weaponShotsPerClip",		weaponShotsPerClip );
	properties.RegisterProperty( "weaponShotsAvailable",	weaponShotsAvailable );
	properties.RegisterProperty( "weaponSlot",				weaponSlot );

	properties.RegisterProperty( "showCrosshair",			showCrosshair );
	properties.RegisterProperty( "hideDecoyInfo",			hideDecoyInfo );
	properties.RegisterProperty( "showTargetingInfo",		showTargetingInfo );
	properties.RegisterProperty( "crosshairDistance",		crosshairDistance );

	properties.RegisterProperty( "lastDamageIntensity",		lastDamageIntensity );
	properties.RegisterProperty( "lastDamageTime",			lastDamageTime );

	properties.RegisterProperty( "matchTime",				matchTime );
	properties.RegisterProperty( "warmup",					warmup );
	properties.RegisterProperty( "matchStatus",				matchStatus );
	properties.RegisterProperty( "matchType",				matchType );

	properties.RegisterProperty( "toolTipText",				toolTipText );
	properties.RegisterProperty( "toolTipMaterial",			toolTipMaterial );
	properties.RegisterProperty( "toolTipLocation",			toolTipLocation );
	properties.RegisterProperty( "toolTipIsPriority",		toolTipIsPriority );

	properties.RegisterProperty( "position",				position );

	properties.RegisterProperty( "spectating",				spectating );
	properties.RegisterProperty( "spectator",				spectator );
	properties.RegisterProperty( "localView",				localView );

	properties.RegisterProperty( "voiceSending",			voiceSending );
	properties.RegisterProperty( "voiceReceiving",			voiceReceiving );

	properties.RegisterProperty( "isChatting",				isChatting );
	properties.RegisterProperty( "isLagged",				isLagged );

	properties.RegisterProperty( "fireTeamName",			fireTeamName );
	properties.RegisterProperty( "fireTeamActive",			fireTeamActive );
	properties.RegisterProperty( "fireTeamLeader",			fireTeamLeader );
	properties.RegisterProperty( "fireTeamShow",			fireTeamShow );

	properties.RegisterProperty( "taskAddedTime",			taskAddedTime );
	properties.RegisterProperty( "taskSelectedTime",		taskSelectedTime );
	properties.RegisterProperty( "taskCompletedTime",		taskCompletedTime );
	properties.RegisterProperty( "taskExpiredTime",			taskExpiredTime );
	properties.RegisterProperty( "taskStatus",				taskStatus );
	properties.RegisterProperty( "taskIndex",				taskIndex );
	properties.RegisterProperty( "hasTask",					hasTask );

	properties.RegisterProperty( "teamName",				teamName );
	properties.RegisterProperty( "teamNameView",			teamNameView );

	properties.RegisterProperty( "spawnSelected",			spawnSelected );

	properties.RegisterProperty( "winningTeam",				winningTeam );
	properties.RegisterProperty( "winningMusic",			winningMusic );
	properties.RegisterProperty( "winningTeamTitle",		winningTeamTitle );
	properties.RegisterProperty( "winningTeamString",		winningTeamString );
	properties.RegisterProperty( "winningTeamReason",		winningTeamReason );
	properties.RegisterProperty( "endGame",					endGame );
	properties.RegisterProperty( "endGameCamera",			endGameCamera );
	properties.RegisterProperty( "nextGameStateTime",		nextGameStateTime );

	properties.RegisterProperty( "targetingCenter",			targetingCenter );
	properties.RegisterProperty( "targetingColor",			targetingColor );
	properties.RegisterProperty( "targetingPercent",		targetingPercent );

	properties.RegisterProperty( "deploymentActive",		deploymentActive );
	properties.RegisterProperty( "deployRotation",			deployRotation );
	properties.RegisterProperty( "deployPosition",			deployPosition );
	properties.RegisterProperty( "deployIsRotating",		deployIsRotating );

	properties.RegisterProperty( "voteActive",				voteActive );
	properties.RegisterProperty( "votingAllowed",			votingAllowed );
	properties.RegisterProperty( "voteText",				voteText );
	properties.RegisterProperty( "voteYesCount",			voteYesCount );
	properties.RegisterProperty( "voteNoCount",				voteNoCount );

	properties.RegisterProperty( "hitFeedback",				hitFeedback );
	properties.RegisterProperty( "lastHitFeedbackType",		lastHitFeedbackType );

	properties.RegisterProperty( "commandMapState",			commandMapState );
	properties.RegisterProperty( "lagOMeter",				lagOMeter );

	properties.RegisterProperty( "taskInfo",				taskInfo );

	properties.RegisterProperty( "isReady",					isReady );
	properties.RegisterProperty( "needsReady",				needsReady );

	properties.RegisterProperty( "lastVoiceSender",			lastVoiceSender );

	properties.RegisterProperty( "lastKillMessage",			lastKillMessage );
	properties.RegisterProperty( "lastKillMessageTime",		lastKillMessageTime );

	properties.RegisterProperty( "scoreboardActive",		scoreboardActive );

	properties.RegisterProperty( "gameTime",				gameTime );
	properties.RegisterProperty( "showFireTeam",			showFireTeam );
	properties.RegisterProperty( "isPaused",				isPaused );
	properties.RegisterProperty( "isSinglePlayer",			singlePlayerGame );
	properties.RegisterProperty( "unpauseKeyString",		unpauseKeyString );

	properties.RegisterProperty( "serverIsRepeater",		serverIsRepeater );
	properties.RegisterProperty( "isServer",				isServer );
	properties.RegisterProperty( "inLetterBox",				inLetterBox );

	killedPlayerMessage			= declHolder.declLocStrType.LocalFind( "game/obit/local/killed" );
	killedByPlayerMessage		= declHolder.declLocStrType.LocalFind( "game/obit/local/killedby" );
	killedPlayerTeamMessage		= declHolder.declLocStrType.LocalFind( "game/obit/local/killed_team" );
	killedByPlayerTeamMessage	= declHolder.declLocStrType.LocalFind( "game/obit/local/killedby_team" );

	currentMission				= declHolder.declLocStrType.LocalFind( "guis/game/scoreboard/currentmission" );

	UpdateTeam( NULL );

	int numProficiency = UI_NumProficiencyTypes();

	proficiency.SetNum( numProficiency );
	proficiencyPercent.SetNum( numProficiency );

	for( int i = 0; i < numProficiency; i++ ) {
		properties.RegisterProperty( va( "proficiency%i", i ), proficiency[ i ] );
		properties.RegisterProperty( va( "proficiencyPercent%i", i ), proficiencyPercent[ i ] );
	}

	clipIndex = 0;

	SD_UI_PUSH_GROUP_TAG( "Team Allegiance" )

	SD_UI_ENUM_TAG( TA_FRIEND, "Friendly." )
	sdDeclGUI::AddDefine( va( "TA_FRIEND %i", ETQW_TA_FRIEND ) );

	SD_UI_ENUM_TAG( TA_ENEMY, "Enemy." )
	sdDeclGUI::AddDefine( va( "TA_ENEMY %i", ETQW_TA_ENEMY ) );

	SD_UI_ENUM_TAG( TA_NEUTRAL, "Neutral." )
	sdDeclGUI::AddDefine( va( "TA_NEUTRAL %i", ETQW_TA_NEUTRAL ) );

	SD_UI_POP_GROUP_TAG

	etqwUiManager->RegisterIconEnumerationCallback( "playerUpgrades", UpdatePlayerUpgradeIcons );
	etqwUiManager->RegisterIconEnumerationCallback( "playerAllUpgrades", PlayerUpgradeIcons );

	UI_SetupCommandMapZoom();

	voipChatTimes.SetNum( MAX_ASYNC_CLIENTS );

	activateEndGame = 0;
	serverInfoChanged = 0.0f;
	showFireTeam = false;
	isPaused = false;

	voiceSendMode = -1;
}
SD_UI_POP_CLASS_TAG

sdPlayerProperties::~sdPlayerProperties( void ) {
}

void sdPlayerProperties::ShutdownGUIs( void ) {
	limboMenu.Reset();
	deployMenu.Reset();
	quickChatMenu.Reset();
	contextMenu.Reset();
	fireTeamMenu.Reset();
	chatMenu.Reset();
	takeViewNoteMenu.Reset();
	weaponSelectionMenu.Reset();
	playerHud.Reset();
	postProcess.Reset();

	uiGame.FreeUserInterface( scoreBoard );
	scoreBoard.Release();
}

void sdPlayerProperties::Shutdown( void ) {
	properties.Clear();
}

sdProperties::sdProperty* sdPlayerProperties::GetProperty( const char* name, sdProperties::ePropertyType type ) {
	sdProperties::sdProperty* prop = properties.GetProperty( name, sdProperties::PT_INVALID, false );
	if ( prop && prop->GetValueType() != type && type != sdProperties::PT_INVALID ) {
		gameLocal.Error( "sdPlayerProperties::GetProperty: type mismatch for property '%s'", name );
	}
	return prop;
}

void sdPlayerProperties::UpdateTeam( sdTeamInfo* team ) {
	teamName = team ? team->GetLookupName() : "spectating";

	if ( teamNameView.GetValue().Length() <= 0 ) {
		teamNameView = teamName;
	}
}

void sdPlayerProperties::Update( idPlayer* player ) {
	using namespace sdProperties;

	gameTime						= gameLocal.time;
	serverIsRepeater				= 0.0f;

	if ( GetShowFireTeam() && !ShowFireTeamKeyDown() ) {
		SetShowFireTeam( false );
	}

	localView						= localPlayer == player ? 1.0f : 0.0f;

	if ( localPlayer != NULL ) {
		assert( player != NULL );

		spectator					= UI_IsSpectator( localPlayer ) ? 1.0f : 0.0f;
		spectating					= localPlayer->spectating ? 1.0f : 0.0f;

		isDead						= UI_IsDead( localPlayer ) ? 1.0f : 0.0f;
		isInLimbo					= localPlayer->IsInLimbo() ? 1.0f : 0.0f;
		isSpawning					= UI_WantRespawn( localPlayer ) ? 1.0f : 0.0f;
		isReady						= UI_IsReady( localPlayer ) ? 1.0f : 0.0f;
		needsReady					= UI_RulesNeedsReady() ? 1.0f : 0.0f;
		isLagged					= UI_IsLagged( localPlayer ) ? 1.0f : 0.0f;

		float distance = UI_GetCrosshairInfo( localPlayer ).GetDistance();
		crosshairDistance			= distance < UI_TargetIdRange( localPlayer ) ? va( "%.2fm",  InchesToMetres( distance ) ) : "-1";

		name						= UI_PlayerName( localPlayer );
		singlePlayerGame			= gameLocal.isServer ? 1.0f : 0.0f;

		toolTipIsPriority			= UI_IsSinglePlayerToolTipPlaying( localPlayer ) ? 1.0f : 0.0f;
	} else {
		spectator					= 1.f;
		spectating					= 1.f;

		isDead						= 0.f;

		isInLimbo					= 0.f;
		isSpawning					= 0.f;
		isReady						= 0.f;
		needsReady					= 0.f;

		crosshairDistance			= "";
		isLagged					= 0.0f;

		name						= "";

		singlePlayerGame			= 0.0f;
		toolTipIsPriority			= 0.0f;

		UpdateTeam( NULL );
	}

	const char* newViewTeamName = teamName.GetValue().c_str();
	if ( player != NULL ) {
		sdTeamInfo* spectateTeam = player->etqwGameTeam;
		if ( spectateTeam != NULL ) {
			newViewTeamName = spectateTeam->GetLookupName();
		}
		isViewDead					= UI_IsDead( player ) ? 1.f : 0.f;
	} else {
		isViewDead					= 0.f;
	}

	teamNameView					= newViewTeamName;

	isPaused = UI_IsGamePaused() ? 1.0f : 0.0f;
	isServer = gameLocal.isServer ? 1.0f : 0.0f;

	sdUserInterfaceLocal* scoreboardUI = uiGame.GetUserInterface( scoreBoard );
	if ( scoreboardUI != NULL ){
		scoreboardActive = scoreboardUI->IsActive() ? 1.0f : 0.0f;
	} else {
		scoreboardActive = 0.0f;
	}

	if ( player != NULL ) {
		if ( g_hitBeep.GetInteger() > 0 && g_hitBeep.GetInteger() != 2 ) {
			int damageType = 0;
			hitFeedback = UI_TakeDamageDealt( player, damageType ) ? 1.0f : 0.0f;
			lastHitFeedbackType = damageType;
		}

		int lastTime = 0;
		float lastDamage = 0.0f;
		UI_GetLastDamageEvent( player, lastTime, lastDamage );
		lastDamageTime = lastTime;
		lastDamageIntensity = lastDamage;
	}

	lagOMeter		= ( UI_LagOMeterEnabled() && gameLocal.isClient ) ? 1.0f : 0.0f;

	commandMapState	= GetCommandMapExpanding() ? 1.0f : 0.0f;

	idStr playerClass;

	if ( player != NULL ) {
		playerClass		= UI_PlayerClassName( player );

		spectateClient	= UI_PlayerName( player );
		health			= player->health;
		maxHealth		= UI_PlayerMaxHealth( player );

		role			= playerClass.Length() > 0 ? playerClass.c_str() : "spec";
		roleTitle		= declHolder.FindLocStr( playerClass.Length() > 0 ? UI_ClassTitle( playerClass ) : "spec" )->Index();

		location		= UI_LocationText( player->GetPhysics()->GetOrigin() );

		if( UI_PlayerProxyEntity( player ) == NULL && localPlayer && !( localPlayer->IsInLimbo() || UI_RulesIsEndGame() ) ) {
			spreadFraction = UI_WeaponSpreadFraction( player );
		} else {
			spreadFraction = 0.f;
		}
	} else {

		spectateClient	= "";
		health			= 0.f;
		maxHealth		= 0.f;

		role			= "spec";
		roleTitle		= declHolder.FindLocStr( "spec" )->Index();

		location		= L"";

		spreadFraction	= 0.f;
	}

	if( localPlayer != NULL ) {
		int time = UI_NextCallVoteTime( localPlayer );
		nextVoteTime	= time >= gameLocal.time ? time - gameLocal.time : 0.0f;
	}

	warmup			= UI_RulesIsWarmup() ? 1.0f : 0.0f;

	matchStatus		= UI_RulesStatusText();
	matchType		= UI_RulesTypeText();

	matchTime		= Etqw_GetRules() != NULL ? Etqw_GetRules()->GetGameTime() : 0;

	idEntity* proxy = player != NULL ? UI_PlayerProxyEntity( player ) : NULL;
	bool vehicle = proxy != NULL && UI_IsVehicle( proxy );

	uiVehicleHudInfo_t vehicleInfo;
	if ( proxy != NULL ) {
		UI_GetVehicleHudInfo( proxy, player, vehicleInfo );
	}

	float localSpeed = 0.0f;
	if ( proxy != NULL ) {
		localSpeed = vehicle ? vehicleInfo.speed : proxy->GetPhysics()->GetLinearVelocity().Length();
	} else if ( player != NULL ) {
		localSpeed = player->GetPhysics()->GetLinearVelocity().Length();
	}

	speed					= idMath::FtoiFast( UPSToMPH( localSpeed ) );
	vehicleEMPed			= vehicle ? vehicleInfo.empRemaining : 0.0f;
	vehicleWeaponEMPed		= vehicle ? vehicleInfo.weaponEmpRemaining : 0.0f;
	vehicleSiegeMode		= vehicle && vehicleInfo.siegeMode ? 1.0f : 0.0f;
	vehicleThirdPerson		= vehicle && vehicleInfo.thirdPerson ? 1.0f : 0.0f;

	if ( player != NULL ) {
		idAngles viewAngles = player->GetRenderView()->viewaxis.ToAngles();
		viewAngles.Normalize360();

		yaw			= viewAngles.yaw;
		pitch		= viewAngles.pitch;

		spawnSelected			= ( Etqw_GetPlayerSpawnPoint( player->entityNumber ) == NULL ) ? 0.f : 1.f;
	} else {
		yaw			= 0.0f;
		pitch		= 0.0f;

		spawnSelected			= 0.f;
	}

	bool showWeaponInfo = true;
	if ( vehicle ) {
		showWeaponInfo = vehicleInfo.allowWeapon;
	} else if( proxy != NULL || player == NULL ) {
		showWeaponInfo = false;
		vehicleYaw = 0.0f;
	} else {
		vehicleYaw = 0.0f;
	}

	uiWeaponHudInfo_t weaponInfo;
	bool hasWeaponInfo = player != NULL && UI_GetWeaponHudInfo( player, clipIndex, weaponInfo );

	if ( showWeaponInfo && hasWeaponInfo && playerClass.Length() > 0 ) {
		weaponClip				= weaponInfo.clip;
		weaponShotsPerClip		= weaponInfo.shotsPerClip != 0 ? weaponInfo.shotsPerClip : -1;
		weaponTotalClip			= weaponInfo.totalClip;
		weaponNeedsAmmo			= weaponInfo.needsAmmo ? 1.0f : 0.0f;
		weaponShotsAvailable	= weaponInfo.shotsAvailable;
		weaponSlot				= weaponInfo.slot + 1;
	}
	inProxy = proxy != NULL ? 1.0f : 0.0f;

	if ( proxy != NULL ) {
		vehicleHealth = vehicleInfo.health;
		vehicleDestructTime = vehicleInfo.destructTime;
		vehicleWrongDirection = vehicleInfo.wrongDirection ? 1.f : 0.f;
		vehicleKickDistance = vehicleInfo.kickDistance;

		showCrosshair = vehicleInfo.showCrosshair ? 1.f : 0.f;
		hideDecoyInfo = vehicleInfo.hideDecoyInfo ? 1.f : 0.f;
		showTargetingInfo = vehicleInfo.showTargetingInfo ? 1.f : 0.f;
		vehicleYaw = proxy->GetRenderEntity() != NULL ? proxy->GetRenderEntity()->axis.ToAngles().yaw : 0.0f;
		inLetterBox = 0.0f;
	} else {
		vehicleDestructTime = 0.0f;
		vehicleWrongDirection = 0.0f;
		vehicleKickDistance = -1;
		if ( player != NULL ) {
			showCrosshair = UI_IsBeingBriefed( player ) ? 0.0f : 1.0f;
			inLetterBox = UI_IsBeingBriefed( player ) ? 1.0f : 0.0f;
		} else {
			showCrosshair = 1.0f;
			inLetterBox = 0.0f;
		}
		hideDecoyInfo = 0.0f;
		showTargetingInfo = 0.0f;
	}

	if ( player == NULL || playerClass.Length() == 0 ) {
		weaponNeedsAmmo		= 0.f;
		weaponName			= -1;
		weaponLookupName.Set( "" );
	} else if ( proxy != NULL && !showWeaponInfo ) {
		weaponNeedsAmmo = 0.0f;
		weaponName = vehicleInfo.weaponTitle.Length() > 0 ? declHolder.FindLocStr( vehicleInfo.weaponTitle )->Index() : -1;
		weaponLookupName.Set( vehicleInfo.weaponLookupName );
	} else {
		weaponName = weaponInfo.title.Length() > 0 ? declHolder.FindLocStr( weaponInfo.title )->Index() : -1;
		weaponLookupName.Set( weaponInfo.lookupName );
	}

	idEntity* viewVehicle = activeObjectView;
	if ( viewVehicle != NULL && UI_IsVehicle( viewVehicle ) && localPlayer ) {
		if ( proxyOverlay.Get() != NULL ) {
			if( proxyOverlay->GetGuiHandle().IsValid() ) {
				UI_VehicleUpdateHud( viewVehicle, localPlayer, proxyOverlay->GetGuiHandle() );
			}
		}
	}

	vehicleValid			= vehicle ? 1.0f : 0.0f;

	UpdateFireTeam( player );

	if ( player != NULL ) {

		position = InchesToMetres( player->GetPhysics()->GetOrigin() );

		xp = idMath::Floor( Etqw_ProficiencyXP( player->entityNumber ) );

		idStr rankTitle;
		idStr rankMaterialName;
		if ( UI_PlayerRank( player->entityNumber, rankTitle, rankMaterialName ) ) {
			rank			= rankTitle.Length() > 0 ? declHolder.FindLocStr( rankTitle )->Index() : -1;
			rankMaterial	= rankMaterialName;
		} else {
			rank = -1;
			rankMaterial = "";
		}
	} else {
		position = vec3_origin;
		xp = 0.f;
		rank = -1;
		rankMaterial = "";
	}

	voiceSending	= 0.0f;
	voiceReceiving	= 0.0f;
	voiceSendMode	= sdUserInterfaceLocal::VOIPC_DISABLE;

	isChatting		= 0.0f;

	if( UI_RulesIsEndGame() ) {
		sdTeamInfo* winner	= Etqw_GetRules() != NULL ? Etqw_GetRules()->GetWinner() : NULL;
		idStr reason		= UI_RulesWinningReason();
		winningTeam			= ( winner != NULL ) ? winner->GetLookupName() : "";
		winningTeamTitle	= ( winner != NULL && UI_TeamTitle( winner )[ 0 ] != '\0' ) ? declHolder.FindLocStr( UI_TeamTitle( winner ) )->Index() : -1;
		winningTeamString	= ( winner != NULL && UI_TeamWinString( winner )[ 0 ] != '\0' ) ? declHolder.FindLocStr( UI_TeamWinString( winner ) )->Index() : -1;
		winningTeamReason	= reason.Length() > 0 ? declHolder.FindLocStr( reason )->Index() : -1;
		winningMusic		= ( winner != NULL ) ? UI_TeamWinMusic( winner ) : "";
		if( activateEndGame == 0 ) {
			activateEndGame = gameLocal.time + SEC2MS( UI_MapInfoFloat( va( "%s_endgame_pause", winningTeam.GetValue().c_str() ), 3.0f ) );
		}
	} else {
		winningTeam			= "";
		winningTeamTitle	= -1;
		winningTeamString	= -1;
		winningMusic		= "";
		activateEndGame = 0;
	}
	if( gameLocal.time >= activateEndGame && UI_RulesIsEndGame() ) {
		endGame	= 1.0f;
	} else {
		endGame = 0.0f;
	}

	endGameCamera = UI_RulesIsEndGame() ? 1.0f : 0.0f;

	nextGameStateTime	= UI_RulesNextStateTime();

	UpdateTargetingInfo( player );

	deploymentActive = UI_HasDeploymentRequest( player ) ? 1.0f : 0.0f;

	if( deployMenu.Get() ) {
		deployIsRotating = deployMenu->GetDeployMode() ? 1.0f : 0.0f;
		deployRotation = deployMenu->GetRotation();
		deployPosition = deployMenu->GetPosition();
	}

	votingAllowed = UI_VotingAllowed() ? 1.0f : 0.0f;
	idWStr activeVoteText;
	int yesCount = 0;
	int noCount = 0;
	if ( UI_GetActiveVote( player, activeVoteText, yesCount, noCount ) ) {
		voteActive		= 1.0f;
		voteText		= activeVoteText;
		voteYesCount	= yesCount;
		voteNoCount		= noCount;
	} else {
		voteActive		= 0.0f;
		voteText		= L"";
		voteYesCount	= 0.0f;
		voteNoCount		= 0.0f;
	}

	idList< int > categories;
	if ( player != NULL && playerClass.Length() > 0 && UI_ClassProficiencies( playerClass, categories ) ) {
		for( int i = 0; i < categories.Num() && i < proficiency.Num(); i++ ) {
			int profIndex = categories[ i ];
			proficiency[ i ] = static_cast< float >( Etqw_ProficiencyLevel( player->entityNumber, profIndex ) );
			proficiencyPercent[ i ] = UI_ProficiencyPercent( player->entityNumber, profIndex );
		}
	}
}

void sdPlayerProperties::SetToolTipInfo( const wchar_t* text, int index, const idMaterial* icon ) {
	toolTipText = text;
	toolTipLocation = index;
	toolTipMaterial = icon ? icon->GetName() : "";
}

static iconHandle_t FindItemWithData( sdUIIconNotification* icons, int data ) {
	iconHandle_t handle = icons->GetFirstItem();
	while( handle.IsValid() ) {
		int itemData = icons->GetItemDataInt( handle );
		if( data == itemData ) {
			break;
		}
		handle = icons->GetNextItem( handle );
	}
	return handle;
}

void sdPlayerProperties::UpdatePlayerUpgradeIcons( sdUIIconNotification* icons ) {
	int desiredCategory;
	icons->GetUI()->PopScriptVar( desiredCategory );

	idStr playerClassName;
	icons->GetUI()->PopScriptVar( playerClassName );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if( localPlayer == NULL ) {
		icons->Clear();
		return;
	}

	idList< uiProficiencyCategory_t > categories;
	if ( !UI_ClassProficiencyCategories( playerClassName, categories ) ) {
		icons->Clear();
		return;
	}

	idStaticList< iconHandle_t, 32 > iconsToRemove;
	iconHandle_t start = icons->GetFirstItem();
	while( start.IsValid() ) {
		iconsToRemove.Append( start );
		start = icons->GetNextItem( start );
	}

	for ( int i = 0; i < categories.Num(); i++ ) {
		const uiProficiencyCategory_t& category = categories[ i ];

		if( desiredCategory != -1 && category.index != desiredCategory ) {
			continue;
		}

		int profIndex = category.index;
		int playerLevel = Etqw_ProficiencyLevel( localPlayer->entityNumber, profIndex );

		for ( int level = 0; level < playerLevel && level < category.upgrades.Num(); level++ ) {
			const uiProficiencyUpgrade_t& upgrade = category.upgrades[ level ];
			iconHandle_t handle = FindItemWithData( icons, category.index + level );
			if( !handle.IsValid() ) {
				iconHandle_t newItem = icons->AddIcon( upgrade.materialInfo );
				icons->SetItemDataInt( newItem, category.index + level );
				icons->SetItemText( newItem, declHolder.FindLocStr( upgrade.text )->GetText() );
			} else {
				iconsToRemove.Remove( handle );
			}
		}
	}

	for( int i = 0; i < iconsToRemove.Num(); i++ ) {
		icons->RemoveIcon( iconsToRemove[ i ] );
	}
}

void sdPlayerProperties::PlayerUpgradeIcons( sdUIIconNotification* icons ) {
	int desiredCategory;
	icons->GetUI()->PopScriptVar( desiredCategory );

	idStr playerClassName;
	icons->GetUI()->PopScriptVar( playerClassName );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if( localPlayer == NULL ) {
		icons->Clear();
		return;
	}

	idList< uiProficiencyCategory_t > categories;
	if ( !UI_ClassProficiencyCategories( playerClassName, categories ) ) {
		icons->Clear();
		return;
	}

	for ( int i = categories.Num() - 1; i >= 0 ; i-- ) {
		const uiProficiencyCategory_t& category = categories[ i ];

		if( desiredCategory != -1 && category.index != desiredCategory ) {
			continue;
		}

		for ( int level = 0; level < category.upgrades.Num(); level++ ) {
			const uiProficiencyUpgrade_t& upgrade = category.upgrades[ level ];
			iconHandle_t newItem = icons->AddIcon( upgrade.materialInfo );
			icons->SetItemText( newItem, declHolder.FindLocStr( upgrade.text )->GetText() );
		}
	}
}

void sdPlayerProperties::UpdateHudModules( void ) {
	sdHudModule* module = GetActiveHudModule();
	if ( module ) {
		module->Activate();
		module->Update();
		sdUserInterfaceLocal* ui = module->GetGui();
		if ( ui && !ui->IsActive() ) {
			module->Enable( false );
		}
	}

	for ( module = GetPassiveHudModule(); module; module = module->GetNode().Next() ) {
		module->Update();
	}
}

void sdPlayerProperties::UpdateTargetingInfo( idPlayer* player ) {
	idEntity* targetEnt = NULL;
	float percent = 0.0f;

	if ( player != NULL ) {
		bool previous = false;
		bool locked = false;
		if ( UI_GetTargetingInfo( player, targetEnt, previous, locked, percent ) && targetEnt != NULL ) {
			if ( previous ) {
				targetingColor = idVec4( colorGreen.x, colorGreen.y, colorGreen.z, 0.5f );
			} else {
				targetingColor = locked ? colorRed : colorGreen;
			}
		}
	}

	if ( targetEnt ) {
		idVec2 point;
		sdWorldToScreenConverter converter( uiGame.GetCurrentView() );

		const idBounds* selectionBounds = UI_GetSelectionBounds( targetEnt );
		const renderEntity_t* renderEntity = targetEnt->GetRenderEntity();
		if ( selectionBounds != NULL && !selectionBounds->IsCleared() ) {
			converter.Transform( renderEntity->origin + ( selectionBounds->GetCenter() * renderEntity->axis ), point );
		} else {
			converter.Transform( renderEntity->origin + ( targetEnt->GetPhysics()->GetBounds().GetCenter() * renderEntity->axis ), point );
		}
		targetingCenter = point;
		targetingPercent = idMath::ClampFloat( 0.0f, 1.0f, percent );
	} else {
		targetingPercent = 0.0f;
	}
}

void sdPlayerProperties::UpdateFireTeam( idPlayer* player ) {
	idStr fireTeam;
	bool isLeader = false;
	if ( player != NULL && UI_PlayerFireTeam( player, fireTeam, isLeader ) ) {
		fireTeamName	= va( L"%hs", fireTeam.c_str() );
		fireTeamActive	= 1.f;
		fireTeamLeader	= isLeader ? 1.0f : 0.0f;
		fireTeamShow	= 1.f;
		return;
	}

	fireTeamActive	= 0.f;
	fireTeamLeader	= 0.f;
	fireTeamShow	= UI_NumObjectives() > 0 ? 1.0f : 0.0f;
	if( fireTeamShow > 0.0f ) {
		fireTeamName	= currentMission->GetText();
	} else {
		fireTeamName	= L"";
	}
}

sdProperties::sdProperty* sdPlayerProperties::GetProperty( const char* name ) {
	return properties.GetProperty( name, sdProperties::PT_INVALID, false );
}

void sdPlayerProperties::SetupVehiclePosition( idEntity* vehicle, int positionID, sdUserInterfaceLocal* ui ) {
	positionMode_t mode = PM_EMPTY;

	idPlayer* other = UI_VehiclePlayerAtPosition( vehicle, positionID );
	if ( other ) {
		if ( other == uiGame.GetLocalViewPlayer() ) {
			mode = PM_SELF;
		} else {
			mode = PM_OTHER;
		}
	} else {
		mode = PM_EMPTY;
	}

	SetupVehiclePosition( vehicle, positionID, mode, ui );
}

void sdPlayerProperties::SetupVehiclePosition( idEntity* vehicle, int positionID, positionMode_t mode, sdUserInterfaceLocal* ui ) {

	const char* eventName = "";
	switch ( mode ) {
		case PM_OTHER:
			eventName = va( "otherEnterPosition%i", positionID );
			break;
		case PM_SELF:
			eventName = va( "selfEnterPosition%i", positionID );
			vehiclePosition = declHolder.FindLocStr( UI_VehiclePositionTitle( vehicle, positionID ) )->Index();
			break;
		case PM_EMPTY:
			eventName = va( "exitPosition%i", positionID );
			break;
	}

	ui->PostNamedEvent( eventName, true );
}

void sdPlayerProperties::OnEntityDestroyed( idEntity* entity ) {
	if ( UI_GetActiveViewProxy() == entity ) {
		UI_SetActiveViewProxy( NULL );
	}

	if ( entity == currentSpawnPoint ) {
		OnSetActiveSpawn( NULL );
		uiGame.limboProperties.OnSetActiveSpawn( NULL );
	}
}

void sdPlayerProperties::OnNewTask( sdPlayerTask* task ) {
	taskStatus = UI_LocalizeText( "guis/game/new_tasks_available" );
	taskAddedTime = MS2SEC( uiGame.ToGuiTime( gameLocal.time ) );

	etqwScript::sdScriptHelper h1;
	h1.Push( UI_TaskScriptObject( task ) );
	h1.Push( UI_TaskIsMission( task ) ? 1.0f : 0.0f );
	UI_CallScriptFunction( localPlayer->GetEtqwScriptObject(), "OnNewTask", h1 );
}

void sdPlayerProperties::OnTaskSelected( sdPlayerTask* task ) {

	sdTeamInfo* team = localPlayer->etqwGameTeam;
	if ( team != NULL ) {
		sdPlayerTask* objectiveTask = UI_TeamObjectiveTask( team );
		if ( objectiveTask != NULL ) {
			if( task == NULL ) {
				UI_TaskSelectWayPoints( objectiveTask, gameLocal.time );
			} else {
				UI_TaskSelectWayPoints( objectiveTask, -1 );
			}
		}
	}

	taskSelectedTime = uiGame.ToGuiTime( gameLocal.time );

}

void sdPlayerProperties::ClearTask() {
	taskSelectedTime = 0;
	taskInfo = L"";
}

void sdPlayerProperties::OnObituary( idPlayer* self, idPlayer* other ) {
	if ( self == other || other == NULL || !UI_RulesIsGameOn() ) {
		return;
	}

	bool sameTeam = self->etqwGameTeam == other->etqwGameTeam;
	if ( self == localPlayer ) {
		idWStrList parms;
		parms.Append( UI_PlayerWideName( other ) );

		if ( sameTeam ) {
			lastKillMessage		= UI_LocalizeText( killedByPlayerTeamMessage->GetName(), parms );
		} else {
			lastKillMessage		= UI_LocalizeText( killedByPlayerMessage->GetName(), parms );
		}
		lastKillMessageTime = MS2SEC( uiGame.ToGuiTime( gameLocal.time ) );
	} else if ( other == localPlayer ) {
		idWStrList parms;
		parms.Append( UI_PlayerWideName( self ) );

		if ( sameTeam ) {
			lastKillMessage		= UI_LocalizeText( killedPlayerTeamMessage->GetName(), parms );
		} else {
			lastKillMessage		= UI_LocalizeText( killedPlayerMessage->GetName(), parms );
		}
		lastKillMessageTime = MS2SEC( uiGame.ToGuiTime( gameLocal.time ) );
	}
}

void sdPlayerProperties::OnActiveViewProxyChanged( idEntity* object ) {
	proxyOverlay.Reset();

	activeObjectView = object;
	if ( object != NULL && UI_IsVehicle( object ) ) {
		const char* gui = UI_VehicleOverlayGui( object );
		if ( gui != NULL && gui[ 0 ] != '\0' ) {
			proxyOverlay.Reset( new sdPassiveHudModule );
			proxyOverlay->InitGui( gui, false );
			proxyOverlay->SetSort( object->spawnArgs.GetInt( "hud_sort", "0" ) );
		}
	}

	if ( proxyOverlay.Get() != NULL && proxyOverlay->GetGuiHandle().IsValid() ) {
		sdUserInterfaceLocal* ui = proxyOverlay->GetGui();
		if ( ui != NULL ) {
			proxyOverlay->Enable( true );
			ui->Activate();

			for ( int i = 0; i < UI_VehicleNumPositions( object ); i++ ) {
				SetupVehiclePosition( object, i, ui );
			}
		}
	}
}

void sdPlayerProperties::EnteredObject( idPlayer* player, idEntity* object ) {
	if ( activeObjectView != object ) {
		return;
	}

	if ( proxyOverlay.Get() != NULL && proxyOverlay->GetGuiHandle().IsValid() ) {
		sdUserInterfaceLocal* ui = proxyOverlay->GetGui();
		if ( ui != NULL && UI_IsVehicle( object ) ) {
			SetupVehiclePosition( object, UI_PlayerProxyPositionId( player ), ui );
		}
	}
}

void sdPlayerProperties::ExitingObject( idPlayer* player, idEntity* object, int positionId ) {
	if ( activeObjectView != object ) {
		return;
	}

	if ( proxyOverlay.Get() != NULL && proxyOverlay->GetGuiHandle().IsValid() ) {
		sdUserInterfaceLocal* ui = proxyOverlay->GetGui();
		if ( ui != NULL && UI_IsVehicle( object ) ) {
			SetupVehiclePosition( object, positionId, ui );
		}
	}
}

guiHandle_t sdPlayerProperties::AllocHudModule( const char* name, int sort, bool allowInhibit ) {
	sdHudModule* module = new sdHudModule();
	module->SetSort( sort );
	module->InitGui( name, false );
	module->SetAllowInhibit( allowInhibit );
	sdUserInterfaceLocal* ui = module->GetGui();
	if ( ui != NULL ) {
		ui->Activate();
	}
	allocedHudModules.Alloc() = module;
	PushScriptHudModule( *module );
	AddDrawHudModule( *module );
	return module->GetGuiHandle();
}

void sdPlayerProperties::FreeHudModule( guiHandle_t handle ) {
	int i;
	for ( i = 0; i < allocedHudModules.Num(); i++ ) {
		if ( allocedHudModules[ i ]->GetGuiHandle() == handle ) {
			sdUserInterfaceLocal* ui = uiGame.GetUserInterface( handle );
			if ( ui ) {
				ui->Deactivate( true );
			}

			delete allocedHudModules[ i ];
			allocedHudModules.RemoveIndex( i );
			return;
		}
	}
}

void sdPlayerProperties::OnTeamChanged( sdTeamInfo* oldTeam, sdTeamInfo* newTeam ) {
	if ( GetQuickChatMenu() != NULL && quickChatMenu->Enabled() ) {
		quickChatMenu->Enable( false );
	}
	if ( fireTeamMenu.Get() != NULL && fireTeamMenu->Enabled() ) {
		fireTeamMenu->Enable( false );
	}
	UpdateTeam( newTeam );
	OnSpawnChanged();
}

void sdPlayerProperties::OnDefaultSpawnChanged( sdTeamInfo* team, idEntity* newSpawn ) {
	OnSpawnChanged();
}

void sdPlayerProperties::OnSetActiveSpawn( idEntity* newSpawn ) {
	if ( !localPlayer ) {
		return;
	}

	bool isDefault = false;
	if ( !newSpawn ) {
		isDefault = true;

		sdTeamInfo* team = localPlayer->etqwGameTeam;
		if ( team ) {
			newSpawn = team->GetDefaultSpawn();
		}
	}

	if ( newSpawn ) {
		currentSpawnPoint = newSpawn;

		etqwScript::sdScriptHelper h2;
		h2.Push( isDefault ? 1.f : 0.f );
		UI_CallScriptFunction( newSpawn->GetEtqwScriptObject(), "OnSpawnPointSelected", h2 );
	}
}

void sdPlayerProperties::OnSpawnChanged( void ) {
	idEntity* current = currentSpawnPoint;

	if ( current != NULL && localPlayer != NULL && current == Etqw_GetPlayerSpawnPoint( localPlayer->entityNumber ) ) {
		return;
	}

	if ( current ) {
		etqwScript::sdScriptHelper h1;
		UI_CallScriptFunction( current->GetEtqwScriptObject(), "OnSpawnPointDeselected", h1 );
	}

	currentSpawnPoint = NULL;

	if ( localPlayer ) {
		OnSetActiveSpawn( Etqw_GetPlayerSpawnPoint( localPlayer->entityNumber ) );
		uiGame.limboProperties.OnSetActiveSpawn( Etqw_GetPlayerSpawnPoint( localPlayer->entityNumber ) );
	}
}

void sdPlayerProperties::OnTaskExpired( sdPlayerTask* task ) {
	taskExpiredTime = MS2SEC( uiGame.ToGuiTime( gameLocal.time ) );

	idWStrList args( 1 );
	args.Append( UI_TaskTitle( task ) );

	taskStatus = UI_LocalizeText( "guis/game/task_removed", args );
}

void sdPlayerProperties::OnTaskCompleted( sdPlayerTask* task ) {
	taskCompletedTime = MS2SEC( uiGame.ToGuiTime( gameLocal.time ) );

	idWStrList args( 1 );
	args.Append( UI_TaskCompletedTitle( task ) );
	taskStatus = UI_LocalizeText( "guis/game/task_completed", args );
}

sdGlobalProperties::sdGlobalProperties( void ) {
}

sdGlobalProperties::~sdGlobalProperties( void ) {
}

void sdGlobalProperties::Init( void ) {
	const sdDeclStringMap* stringMap = declHolder.declStringMapType[ "guiGlobals" ];
	if ( !stringMap ) {
		return;
	}

	gameLocal.Printf( "Initializing global UI namespaces\n" );
	sdGlobalPropertiesNameSpace::Init( stringMap->dict );
	gameLocal.Printf( "...%i namespaces\n...%i properties\n", GetNumNamespaces(), GetNumProperties() );
}

void sdGlobalProperties::Shutdown() {
	sdGlobalPropertiesNameSpace::Shutdown();
}

sdGlobalPropertiesNameSpace::~sdGlobalPropertiesNameSpace( void ) {
	namespaces.DeleteContents();
	propertyValues.DeleteContents( true );
	properties.Clear();
}

void sdGlobalPropertiesNameSpace::Shutdown( void ) {
	int i;
	for ( i = 0; i < namespaces.Num(); i++ ) {
		sdGlobalPropertiesNameSpace* ns = *namespaces.GetIndex( i );
		ns->Shutdown();
	}
	propertyValues.DeleteContents( true );
	properties.Clear();
}

void sdGlobalPropertiesNameSpace::Init( const idDict& dict ) {
	int i;
	for ( i = 0; i < dict.GetNumKeyVals(); i++ ) {
		const idKeyValue* kv = dict.GetKeyVal( i );

		const char* typeName = kv->GetValue();

		if ( properties.GetProperty( kv->GetKey(), sdProperties::PT_INVALID, false ) ) {
			continue;
		}

		if ( !idStr::Icmpn( "namespace_", kv->GetKey(), 10 ) ) {
			const sdDeclStringMap* info = declHolder.declStringMapType[ kv->GetValue() ];
			if ( !info ) {
				gameLocal.Error( "sdGlobalPropertiesNameSpace::Init Invalid Namespace Data '%s'", kv->GetKey().c_str() );
			}

			sdGlobalPropertiesNameSpace* ns = new sdGlobalPropertiesNameSpace();
			ns->Init( info->dict );

			idStr name = kv->GetKey().Right( kv->GetKey().Length() - 10 );
			name.ToLower();
			namespaces.Set( name, ns );
			continue;
		}

		if ( !idStr::Icmp( typeName, "float" ) ) {
			sdFloatProperty* property = new sdFloatProperty;
			*property = 0.f;
			properties.RegisterProperty( kv->GetKey(), *property );
			propertyValues.Append( property );
		} else if ( !idStr::Icmp( typeName, "vec2" ) ) {
			sdVec2Property* property = new sdVec2Property;
			*property = vec2_origin;
			properties.RegisterProperty( kv->GetKey(), *property );
			propertyValues.Append( property );
		} else if ( !idStr::Icmp( typeName, "vec3" ) ) {
			sdVec3Property* property = new sdVec3Property;
			*property = vec3_origin;
			properties.RegisterProperty( kv->GetKey(), *property );
			propertyValues.Append( property );
		} else if ( !idStr::Icmp( typeName, "vec4" ) || !idStr::Icmp( typeName, "rect" ) || !idStr::Icmp( typeName, "color" ) ) {
			sdVec4Property* property = new sdVec4Property;
			*property = vec4_origin;
			properties.RegisterProperty( kv->GetKey(), *property );
			propertyValues.Append( property );
		} else if ( !idStr::Icmp( typeName, "string" ) ) {
			sdStringProperty* property = new sdStringProperty;
			*property = "";
			properties.RegisterProperty( kv->GetKey(), *property );
			propertyValues.Append( property );
		} else if ( !idStr::Icmp( typeName, "wstring" ) ) {
			sdWStringProperty* property = new sdWStringProperty;
			*property = L"";
			properties.RegisterProperty( kv->GetKey(), *property );
			propertyValues.Append( property );
		} else if ( !idStr::Icmp( typeName, "handle" ) ) {
			sdIntProperty* property = new sdIntProperty;
			*property = -1;
			properties.RegisterProperty( kv->GetKey(), *property );
			propertyValues.Append( property );
		} else {
			gameLocal.Error( "sdGlobalPropertiesNameSpace::Init Invalid Type '%s'", typeName );
		}
	}
}

sdProperties::sdProperty* sdGlobalPropertiesNameSpace::GetProperty( const char* name ) {
	return properties.GetProperty( name, sdProperties::PT_INVALID, false );
}

sdProperties::sdProperty* sdGlobalPropertiesNameSpace::GetProperty( const char* name, sdProperties::ePropertyType type ) {
	sdProperties::sdProperty* prop = properties.GetProperty( name, sdProperties::PT_INVALID, false );
	if ( prop && ( prop->GetValueType() != type && type != sdProperties::PT_INVALID ) ) {
		gameLocal.Error( "sdGlobalPropertiesNameSpace::GetProperty: type mismatch for property '%s'", name );
	}
	return prop;
}

sdUserInterfaceScope* sdGlobalPropertiesNameSpace::GetSubScope( const char* name ) {
	sdGlobalPropertiesNameSpace** ns;

	idStr lower = name;
	lower.ToLower();
	if ( !namespaces.Get( lower.c_str(), &ns ) ) {
		return NULL;
	}

	return *ns;
}

int	sdGlobalPropertiesNameSpace::GetNumProperties() const {
	int total = GetProperties().Num();
	for( int i = 0; i < namespaces.Num(); i++ ) {
		total += (*namespaces.GetIndex( i ))->GetNumProperties();
	}
	return total;
}

int sdGlobalPropertiesNameSpace::GetNumNamespaces() const {
	int total = 1;
	for( int i = 0; i < namespaces.Num(); i++ ) {
		total += (*namespaces.GetIndex( i ))->GetNumNamespaces();
	}
	return total;
}

void sdPlayerProperties::AddDrawHudModule( sdHudModule& module ) {
	int localSort = module.GetSort();

	sdHudModule* other;
	for ( other = GetDrawHudModule(); other; other = other->GetDrawNode().Next() ) {
		if ( localSort >= other->GetSort() ) {
			module.GetDrawNode().InsertBefore( other->GetDrawNode() );
			return;
		}
	}

	module.GetDrawNode().AddToEnd( drawHudModules );
}

bool sdPlayerProperties::ShouldShowEndGame() const {
	return activateEndGame != 0 && gameLocal.time >= activateEndGame;
}

void sdPlayerProperties::SetActiveCamera( idEntity* camera ) {
	if ( camera == activeCameraEntity ) {
		return;
	}

	idEntity* cam = activeCameraEntity;
	if ( cam != NULL ) {
		etqwScript::sdScriptHelper h1;
		UI_CallScriptFunction( cam->GetEtqwScriptObject(), "OnFinishRemoteCamera", h1 );
	}

	activeCameraEntity = camera;

	if ( camera != NULL ) {
		etqwScript::sdScriptHelper h1;
		UI_CallScriptFunction( camera->GetEtqwScriptObject(), "OnBecomeRemoteCamera", h1 );
	}
}

void sdPlayerProperties::SetActiveTask( sdPlayerTask* task ) {
	sdPlayerTask* currentTask = NULL;
	if ( activeTask.IsValid() ) {
		currentTask = UI_TaskForHandle( activeTask );
	}

	if ( currentTask == task ) {
		return;
	}

	if ( currentTask != NULL ) {
		if ( !UI_TaskIsObjective( currentTask ) ) {
			UI_TaskShowWayPoint( currentTask, false );
		}

		etqwScript::sdScriptHelper h1;
		UI_CallScriptFunction( UI_TaskScriptObject( currentTask ), "OnTaskDeselected", h1 );
		UI_TaskSelectWayPoints( currentTask, -1 );
	}

	if ( task == NULL ) {
		activeTask = taskHandle_t();
		return;
	}

	activeTask = UI_TaskHandle( task );

	UI_TaskShowWayPoint( task, true );

	etqwScript::sdScriptHelper h1;
	UI_CallScriptFunction( UI_TaskScriptObject( task ), "OnTaskSelected", h1 );
	UI_TaskSelectWayPoints( task, gameLocal.time );
}

void sdPlayerProperties::SetActiveWeapon( idWeapon* weapon ) {
	if ( weapon == activeWeaponEntity ) {
		return;
	}

	idWeapon* weap = activeWeaponEntity;
	if ( weap != NULL ) {
		etqwScript::sdScriptHelper h1;
		UI_CallScriptFunction( weap->GetEtqwScriptObject(), "OnFinishViewWeapon", h1 );

		idPlayer* viewPlayer = uiGame.GetLocalViewPlayer();
		if ( viewPlayer != NULL ) {
			idClass* vehicleWeap = UI_VehicleActiveWeaponEntity( viewPlayer );
			if ( vehicleWeap != NULL ) {
				etqwScript::sdScriptHelper h2;
				UI_CallScriptFunction( vehicleWeap->GetEtqwScriptObject(), "OnFinishViewWeapon", h2 );
			}
		}
	}

	activeWeaponEntity = weapon;

	if ( weapon != NULL ) {
		etqwScript::sdScriptHelper h1;
		UI_CallScriptFunction( weapon->GetEtqwScriptObject(), "OnBecomeViewWeapon", h1 );

		idPlayer* viewPlayer = uiGame.GetLocalViewPlayer();
		if ( viewPlayer != NULL ) {
			idClass* vehicleWeap = UI_VehicleActiveWeaponEntity( viewPlayer );
			if ( vehicleWeap != NULL ) {
				etqwScript::sdScriptHelper h2;
				UI_CallScriptFunction( vehicleWeap->GetEtqwScriptObject(), "OnBecomeViewWeapon", h2 );
			}
		}
	}
}

void sdPlayerProperties::SetActivePlayer( idPlayer* player ) {
	if ( player == activePlayerEntity ) {
		return;
	}

	idPlayer* p = activePlayerEntity;
	if ( p != NULL ) {
		etqwScript::sdScriptHelper h1;
		UI_CallScriptFunction( p->GetEtqwScriptObject(), "OnExitView", h1 );
	}

	activePlayerEntity = player;

	if ( activePlayerEntity != NULL ) {
		etqwScript::sdScriptHelper h1;
		UI_CallScriptFunction( player->GetEtqwScriptObject(), "OnEnterView", h1 );
	}
}

void sdPlayerProperties::SetCriticalClass( const char* teamName, const char* className ) {
	if ( idStr::Icmp( teamName, "gdf" ) == 0 ) {
		gdfCriticalClass = className;
	} else if ( idStr::Icmp( teamName, "strogg" ) == 0 ) {
		stroggCriticalClass = className;
	}
}
