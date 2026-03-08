#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/PlayerProperties.h"
#include "etqw/ui/HudModule.h"
#include "etqw/ui/UiGame.h"
#include "etqw/ui/UiLists.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UIList.h"
#include "etqw/ui/UiMain.h"
#include "Player.h"
#include "Weapon.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwUiHooks.h"

extern idCVar g_commandMapZoom;

idCVar g_weaponSwitchTimeout( "g_weaponSwitchTimeout", "1.5", CVAR_GAME | CVAR_PROFILE | CVAR_ARCHIVE | CVAR_FLOAT, "" );

static int						weaponSwitchTimeout = 0;
static bool						enableWeaponSwitchTimeout = true;
static int						switchingWeapon = -1;
static bool						acceptingWeaponSwitch = false;
static int						oldWeaponButtons = 0;
static idEntityPtr< idPlayer >	lastViewPlayer;
static bool						lastViewPlayerValid = false;
static float					lastCommandMapZoom = -1.0f;

struct uiMetaData_t {
	idStr		name;
	idStr		fullName;
	idDict		dict;
};

static idList< uiMetaData_t >	mapMetaData;
static idList< uiMetaData_t >	campaignMetaData;
static bool						metaDataLoaded = false;
static idDict					defaultMetaData;

void UI_HookShutdown( void ) {
	mapMetaData.Clear();
	campaignMetaData.Clear();
	defaultMetaData.Clear();
	metaDataLoaded = false;
}

static bool UIReady( void ) {
	return Etqw_UIAvailable() && uiGame.localPlayerProperties.GetLimboMenu() != NULL;
}

static idPlayer* SyncLocalPlayer( void ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	uiGame.localPlayerProperties.SetLocalPlayer( localPlayer );
	return localPlayer;
}

bool UI_HookPlayerIsLocal( const idPlayer* player ) {
	return player != NULL && gameLocal.localClientNum >= 0 && player->entityNumber == gameLocal.localClientNum;
}

static sdUserInterfaceScope* GlobalScope( const char* name ) {
	sdUserInterfaceScope* scope = uiGame.globalProperties.GetSubScope( name );
	if ( scope == NULL ) {
		gameLocal.Warning( "Couldn't find global '%s' scope in guiGlobals.", name );
	}
	return scope;
}

static void SetScopeFloat( sdUserInterfaceScope* scope, const char* name, float value ) {
	sdProperties::sdProperty* property = scope->GetProperty( name, sdProperties::PT_FLOAT );
	if ( property != NULL ) {
		*property->value.floatValue = value;
	}
}

static void SetScopeInt( sdUserInterfaceScope* scope, const char* name, int value ) {
	sdProperties::sdProperty* property = scope->GetProperty( name, sdProperties::PT_INT );
	if ( property != NULL ) {
		*property->value.intValue = value;
	}
}

static void SetScopeString( sdUserInterfaceScope* scope, const char* name, const char* value ) {
	sdProperties::sdProperty* property = scope->GetProperty( name, sdProperties::PT_STRING );
	if ( property != NULL ) {
		*property->value.stringValue = value;
	}
}

static void SetScopeWString( sdUserInterfaceScope* scope, const char* name, const wchar_t* value ) {
	sdProperties::sdProperty* property = scope->GetProperty( name, sdProperties::PT_WSTRING );
	if ( property != NULL ) {
		*property->value.wstringValue = value;
	}
}

static void SetScopeVec2( sdUserInterfaceScope* scope, const char* name, const idVec2& value ) {
	sdProperties::sdProperty* property = scope->GetProperty( name, sdProperties::PT_VEC2 );
	if ( property != NULL ) {
		*property->value.vec2Value = value;
	}
}

static int LocStrIndex( const char* name ) {
	const sdDeclLocStr* locStr = declHolder.declLocStrType.LocalFind( name, false );
	return locStr != NULL ? locStr->Index() : -1;
}

static void CloseMenu( sdHudModule* module ) {
	if ( module != NULL && module->Enabled() ) {
		module->Enable( false );
	}
}

void UI_HookPlayerInit( idPlayer* player ) {
	if ( !UIReady() || !UI_HookPlayerIsLocal( player ) ) {
		return;
	}
	uiGame.localPlayerProperties.InitGUIStates();
	uiGame.localPlayerProperties.SetLocalPlayer( player );
}

void UI_HookPlayerSpawn( idPlayer* player ) {
	if ( !UIReady() || !UI_HookPlayerIsLocal( player ) ) {
		return;
	}
	uiGame.localPlayerProperties.UpdateTeam( player->etqwGameTeam );
	uiGame.localPlayerProperties.SetClipIndex( 0 );
	uiGame.localPlayerProperties.GetLimboMenu()->Enable( true, true );
}

void UI_HookPlayerDestroyed( idPlayer* player ) {
	if ( !UI_HookPlayerIsLocal( player ) ) {
		return;
	}
	weaponSwitchTimeout = 0;
	enableWeaponSwitchTimeout = true;
	switchingWeapon = -1;
	oldWeaponButtons = 0;
	lastViewPlayer = NULL;
	lastViewPlayerValid = false;
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	uiGame.localPlayerProperties.SetLocalPlayer( NULL );
}

void UI_HookPlayerRespawned( idPlayer* player ) {
	if ( !UIReady() || !UI_HookPlayerIsLocal( player ) ) {
		return;
	}
	uiGame.localPlayerProperties.SetContextEntity( NULL );
	uiGame.localPlayerProperties.ForceCommandMap( false );
}

static bool AcceptWeaponSwitch( idPlayer* player, bool hideWeaponMenu );

static void ShowWeaponMenu( idPlayer* player, sdWeaponSelectionMenu::eActivationType show, bool noTimeout ) {
	if ( !UI_HookPlayerIsLocal( player ) ) {
		return;
	}

	int now = uiGame.ToGuiTime( gameLocal.time );
	enableWeaponSwitchTimeout = !noTimeout;

	if ( show == sdWeaponSelectionMenu::AT_DIRECT_SELECTION ) {
		weaponSwitchTimeout = now + SEC2MS( g_weaponSwitchTimeout.GetFloat() );
	}

	if ( show != sdWeaponSelectionMenu::AT_DISABLED && UI_HookSwitchingWeapon( player ) == -1 ) {
		return;
	}

	if ( player->spectating || UI_WantRespawn( player ) ) {
		show = sdWeaponSelectionMenu::AT_DISABLED;
	}

	sdPlayerProperties& properties = uiGame.localPlayerProperties;
	sdWeaponSelectionMenu* weaponMenu = properties.GetWeaponSelectionMenu();
	weaponMenu->SetSwitchActive( show );

	if ( show == sdWeaponSelectionMenu::AT_DISABLED ) {
		weaponSwitchTimeout = 0;
	} else {
		weaponSwitchTimeout = now + SEC2MS( g_weaponSwitchTimeout.GetFloat() );
		if ( !noTimeout && weaponSwitchTimeout == now ) {
			AcceptWeaponSwitch( player, false );
			return;
		}
		CloseMenu( properties.GetContextMenu() );
		CloseMenu( properties.GetQuickChatMenu() );
		if ( !weaponMenu->Enabled() ) {
			weaponMenu->Enable( true );
		}
		CloseMenu( properties.GetFireTeamMenu() );
	}

	sdUserInterfaceScope* scope = GlobalScope( "weapons" );
	if ( scope == NULL ) {
		return;
	}
	SetScopeFloat( scope, "menuExpireTime", weaponSwitchTimeout );
}

static void SwitchWeapon( idPlayer* player ) {
	int weapon = switchingWeapon;
	switchingWeapon = -1;
	if ( weapon < IMPULSE_0 || weapon > IMPULSE_12 || weapon == player->EtqwIdealWeapon() ) {
		return;
	}
	acceptingWeaponSwitch = true;
	player->PerformImpulse( IMPULSE_0 + weapon );
	acceptingWeaponSwitch = false;
}

static bool AcceptWeaponSwitch( idPlayer* player, bool hideWeaponMenu ) {
	if ( !UI_HookPlayerIsLocal( player ) || player->spectating || UI_WantRespawn( player ) ) {
		return false;
	}

	bool retVal = false;
	sdWeaponSelectionMenu* weaponMenu = uiGame.localPlayerProperties.GetWeaponSelectionMenu();
	if ( weaponMenu->IsMenuVisible() ) {
		if ( UI_HookSwitchingWeapon( player ) != player->EtqwCurrentWeapon() ) {
			retVal = true;
			sdUserInterfaceScope* scope = GlobalScope( "weapons" );
			if ( scope != NULL && UI_GetWeaponSelectionItemIndex() != -1 ) {
				SetScopeFloat( scope, "weaponSelected", UI_GetWeaponSelectionItemIndex() );
			}
		}

		SwitchWeapon( player );
		if ( hideWeaponMenu ) {
			ShowWeaponMenu( player, sdWeaponSelectionMenu::AT_DISABLED, false );
		}
	}

	return retVal;
}

bool UI_HookPassiveWeaponSwitch( idPlayer* player ) {
	return UIReady() && UI_HookPlayerIsLocal( player ) && Etqw_PlayerProxy( player ) == NULL;
}

int UI_HookSwitchingWeapon( idPlayer* player ) {
	if ( UI_HookPlayerIsLocal( player ) && switchingWeapon != -1 ) {
		return switchingWeapon;
	}
	return player->EtqwIdealWeapon();
}

void UI_HookCycleWeapon( idPlayer* player, int weapon ) {
	if ( !UI_HookPassiveWeaponSwitch( player ) ) {
		return;
	}
	switchingWeapon = weapon;
	ShowWeaponMenu( player, sdWeaponSelectionMenu::AT_ENABLED, false );
}

void UI_HookDirectWeaponSelect( idPlayer* player ) {
	if ( acceptingWeaponSwitch || !UI_HookPassiveWeaponSwitch( player ) ) {
		return;
	}
	switchingWeapon = -1;
	ShowWeaponMenu( player, sdWeaponSelectionMenu::AT_DIRECT_SELECTION, false );
}

void UI_HookPlayerDamaged( idPlayer* player ) {
	if ( !UIReady() || !UI_HookPlayerIsLocal( player ) ) {
		return;
	}
	uiGame.localPlayerProperties.GetWeaponSelectionMenu()->SetSwitchActive( sdWeaponSelectionMenu::AT_DISABLED );
}

static void UpdateWeaponMenu( idPlayer* player ) {
	sdWeaponSelectionMenu* weaponMenu = uiGame.localPlayerProperties.GetWeaponSelectionMenu();
	int now = uiGame.ToGuiTime( gameLocal.time );

	if ( ( enableWeaponSwitchTimeout && weaponSwitchTimeout != 0 && now >= weaponSwitchTimeout ) || player->health <= 0 ) {
		switchingWeapon = -1;
		ShowWeaponMenu( player, sdWeaponSelectionMenu::AT_DISABLED, false );
	}

	int buttons = gameLocal.usercmds[ player->entityNumber ].buttons;
	if ( weaponMenu->IsPassiveSwitchActive() ) {
		if ( ( buttons & ~oldWeaponButtons & ( BUTTON_ATTACK | BUTTON_ZOOM ) ) != 0 ) {
			AcceptWeaponSwitch( player, true );
		}
	}
	oldWeaponButtons = buttons;
}

static void UpdateViewPlayer( void ) {
	sdPlayerProperties& properties = uiGame.localPlayerProperties;
	idPlayer* viewPlayer = uiGame.GetLocalViewPlayer();
	if ( !lastViewPlayerValid || lastViewPlayer.GetEntity() != viewPlayer ) {
		properties.SetActiveWeapon( NULL );
		properties.SetActivePlayer( NULL );
		lastViewPlayer = viewPlayer;
		lastViewPlayerValid = true;
	}
	if ( viewPlayer != NULL ) {
		properties.SetActiveCamera( Etqw_PlayerRemoteCamera( viewPlayer ) );
		properties.SetActivePlayer( viewPlayer );
		properties.SetActiveWeapon( viewPlayer->weapon.GetEntity() );
	} else {
		properties.SetActiveCamera( NULL );
		properties.SetActivePlayer( NULL );
		properties.SetActiveWeapon( NULL );
	}
}

static void UpdateActiveTask( idPlayer* player ) {
	idPlayer* taskPlayer = Etqw_HudTaskFireTeamLeader( player );
	if ( taskPlayer == NULL ) {
		taskPlayer = player;
	}
	uiGame.localPlayerProperties.SetActiveTask( const_cast< etqwPlayerTask* >( Etqw_HudPlayerActiveTask( taskPlayer ) ) );
}

void UI_HookPlayerThink( idPlayer* player ) {
	if ( !UIReady() || !UI_HookPlayerIsLocal( player ) ) {
		return;
	}
	if ( gameLocal.isClient && !gameLocal.isNewFrame ) {
		return;
	}

	SyncLocalPlayer();
	UpdateViewPlayer();

	sdHudModule* module = uiGame.localPlayerProperties.GetActiveHudModule();
	if ( module != NULL && module->Active() ) {
		module->HandleInput();
	}

	UpdateWeaponMenu( player );

	Etqw_HudRetailThink( player );
	UpdateActiveTask( player );

	if ( g_commandMapZoom.GetFloat() != lastCommandMapZoom ) {
		lastCommandMapZoom = g_commandMapZoom.GetFloat();
		UI_SetupCommandMapZoom();
	}
}

void UI_HookTeamChanged( idEntity* entity, etqwTeamInfo* oldTeam, etqwTeamInfo* newTeam ) {
	if ( !UIReady() || entity == NULL || !entity->IsType( idPlayer::Type ) ) {
		return;
	}
	idPlayer* player = static_cast< idPlayer* >( entity );
	if ( !UI_HookPlayerIsLocal( player ) ) {
		return;
	}
	uiGame.localPlayerProperties.SetLocalPlayer( player );
	uiGame.localPlayerProperties.OnTeamChanged( oldTeam, newTeam );
}

void UI_HookSpawnPointChanged( int clientNum ) {
	if ( !UIReady() || clientNum < 0 || clientNum != gameLocal.localClientNum ) {
		return;
	}
	SyncLocalPlayer();
	uiGame.localPlayerProperties.OnSpawnChanged();
}

void UI_HookDefaultSpawnChanged( etqwTeamInfo* team, idEntity* newSpawn ) {
	if ( !UIReady() ) {
		return;
	}
	SyncLocalPlayer();
	uiGame.localPlayerProperties.OnDefaultSpawnChanged( team, newSpawn );
}

void UI_HookObituary( idPlayer* self, idEntity* killer ) {
	if ( !UIReady() || self == NULL ) {
		return;
	}
	idPlayer* killerPlayer = NULL;
	if ( killer != NULL && killer->IsType( idPlayer::Type ) ) {
		killerPlayer = static_cast< idPlayer* >( killer );
	}
	SyncLocalPlayer();
	uiGame.localPlayerProperties.OnObituary( self, killerPlayer );
}

void UI_HookSetClipIndex( idPlayer* player, int index ) {
	if ( !UIReady() || player == NULL || uiGame.GetLocalViewPlayer() != player ) {
		return;
	}
	uiGame.localPlayerProperties.SetClipIndex( index );
}

bool UI_HookModuleFov( idPlayer* player, float& fov ) {
	if ( !UIReady() || !UI_HookPlayerIsLocal( player ) ) {
		return false;
	}
	sdHudModule* module = uiGame.localPlayerProperties.GetActiveHudModule();
	if ( module == NULL ) {
		return false;
	}
	return module->GetFov( fov );
}

bool UI_HookInhibitGuiFocus( idPlayer* player ) {
	if ( !UIReady() || !UI_HookPlayerIsLocal( player ) ) {
		return false;
	}
	sdHudModule* module = uiGame.localPlayerProperties.GetActiveHudModule();
	return module != NULL && module->InhibitGuiFocus();
}

int UI_HookMenuInput( void ) {
	if ( !UIReady() ) {
		return UI_HOOK_INPUT_NONE;
	}
	sdPlayerProperties& properties = uiGame.localPlayerProperties;
	sdHudModule* module = properties.GetActiveHudModule();
	if ( module != NULL ) {
		if ( module->InhibitUserCommands() ) {
			return UI_HOOK_INPUT_INHIBIT;
		}
		float scaleX = 1.0f;
		float scaleY = 1.0f;
		if ( module->GetSensitivity( scaleX, scaleY ) && scaleX == 0.0f && scaleY == 0.0f ) {
			return UI_HOOK_INPUT_BUTTONS_VIEW;
		}
		if ( ( module == properties.GetQuickChatMenu() || module == properties.GetContextMenu() ) && module->DoWeaponLock() ) {
			return UI_HOOK_INPUT_BUTTONS;
		}
	}
	if ( properties.GetWeaponSelectionMenu()->IsPassiveSwitchActive() ) {
		return UI_HOOK_INPUT_BUTTONS;
	}
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer != NULL && ( localPlayer->buttonMask & ( BUTTON_ATTACK | BUTTON_ZOOM ) ) != 0 ) {
		return UI_HOOK_INPUT_BUTTONS;
	}
	return UI_HOOK_INPUT_NONE;
}

void UI_HookDeploymentMode( idPlayer* player, bool enable ) {
	if ( !UIReady() || !UI_HookPlayerIsLocal( player ) ) {
		return;
	}
	uiGame.localPlayerProperties.GetDeployMenu()->Enable( enable );
}

void UI_HookEnteredVehicle( idPlayer* player, idEntity* vehicle ) {
	if ( !UIReady() ) {
		return;
	}
	uiGame.localPlayerProperties.EnteredObject( player, vehicle );
}

void UI_HookExitingVehicle( idPlayer* player, idEntity* vehicle, int position ) {
	if ( !UIReady() ) {
		return;
	}
	uiGame.localPlayerProperties.ExitingObject( player, vehicle, position );
}

void UI_HookToolTip( int index, const char* text ) {
	if ( !UIReady() ) {
		return;
	}
	sdPlayerProperties& properties = uiGame.localPlayerProperties;
	declType_t type = declManager->GetDeclTypeFromName( "toolTip" );
	if ( index < 0 || text == NULL || type == DECL_MAX_TYPES || index >= declManager->GetNumDecls( type ) ) {
		properties.SetToolTipInfo( L"", -1, NULL );
		return;
	}
	const idDeclEtqwGeneric* decl = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, index ) );
	const char* iconName = decl->dict.GetString( "icon" );
	const idMaterial* icon = iconName[ 0 ] != '\0' ? declManager->FindMaterial( iconName, false ) : NULL;
	idWStr wideText = va( L"%hs", text );
	properties.SetToolTipInfo( wideText.c_str(), decl->dict.GetInt( "locationIndex", "-1" ), icon );
	properties.SetUnpauseKeyString( L"" );
}

void UI_HookNewTask( etqwPlayerTask* task ) {
	if ( !UIReady() || task == NULL ) {
		return;
	}
	idPlayer* localPlayer = SyncLocalPlayer();
	if ( localPlayer == NULL || !Etqw_HudTaskAvailable( task, localPlayer ) ) {
		return;
	}
	uiGame.localPlayerProperties.OnNewTask( task );
}

void UI_HookTaskExpired( etqwPlayerTask* task ) {
	if ( !UIReady() || task == NULL || task->IsComplete() ) {
		return;
	}
	idPlayer* localPlayer = SyncLocalPlayer();
	if ( localPlayer == NULL || Etqw_HudPlayerActiveTask( localPlayer ) != task ) {
		return;
	}
	uiGame.localPlayerProperties.OnTaskExpired( task );
}

void UI_HookTaskCompleted( etqwPlayerTask* task ) {
	if ( !UIReady() || task == NULL || task->IsComplete() ) {
		return;
	}
	idPlayer* localPlayer = SyncLocalPlayer();
	if ( localPlayer == NULL ) {
		return;
	}
	if ( Etqw_HudPlayerActiveTask( localPlayer ) == task ) {
		uiGame.localPlayerProperties.OnTaskCompleted( task );
	} else if ( task->IsObjective() && localPlayer->etqwGameTeam != NULL && idStr::Icmp( task->GetDict().GetString( "team" ), localPlayer->etqwGameTeam->GetLookupName() ) == 0 ) {
		uiGame.localPlayerProperties.OnTaskCompleted( task );
	}
}

void UI_HookTaskSelected( int oldHandle, const etqwPlayerTask* task ) {
	if ( !UIReady() ) {
		return;
	}
	idPlayer* localPlayer = SyncLocalPlayer();
	if ( localPlayer == NULL ) {
		return;
	}
	int handle = task != NULL ? task->GetHandle() : -1;
	if ( handle == oldHandle ) {
		if ( handle < 0 ) {
			uiGame.localPlayerProperties.ClearTask();
		}
		return;
	}
	uiGame.localPlayerProperties.OnTaskSelected( const_cast< etqwPlayerTask* >( task ) );
}

void UI_HookTaskIndex( int index, int num ) {
	if ( !UIReady() ) {
		return;
	}
	uiGame.localPlayerProperties.SetTaskIndex( va( L"%i/%i", index + 1, num ) );
}

void UI_HookSetCriticalClass( int team, int criticalClass ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	static const char* gdfClasses[] = { "medic", "soldier", "engineer", "fieldops", "covertops" };
	static const char* stroggClasses[] = { "technician", "aggressor", "constructor", "oppressor", "infiltrator" };
	const char* className = "";
	if ( criticalClass >= 0 && criticalClass < 5 ) {
		className = team == 0 ? gdfClasses[ criticalClass ] : stroggClasses[ criticalClass ];
	}
	uiGame.localPlayerProperties.SetCriticalClass( team == 0 ? "gdf" : "strogg", className );
}

void UI_HookLifeStat( idPlayer* player, const char* text, float oldValue, float newValue ) {
	if ( !UIReady() || !UI_HookPlayerIsLocal( player ) ) {
		return;
	}
	sdUserInterfaceScope* scope = GlobalScope( "gameHud" );
	if ( scope == NULL ) {
		return;
	}
	idWStrList args;
	args.Append( va( L"%i", idMath::Ftoi( idMath::Ceil( oldValue ) ) ) );
	args.Append( va( L"%i", idMath::Ftoi( idMath::Ceil( newValue ) ) ) );
	SetScopeWString( scope, "lifeStatsString", UI_LocalizeText( text, args ).c_str() );
	SetScopeInt( scope, "lifeStatsTitle", player->etqwGameTeam != NULL ? LocStrIndex( player->etqwGameTeam->GetDict().GetString( "lifestat_title" ) ) : -1 );
}

void UI_HookProficiencyLevelGain( idPlayer* player, int typeIndex, const char* text, const char* icon, const char* sound ) {
	if ( !UIReady() || !UI_HookPlayerIsLocal( player ) ) {
		return;
	}
	sdUserInterfaceScope* scope = GlobalScope( "gameHud" );
	if ( scope == NULL ) {
		return;
	}
	if ( text != NULL && text[ 0 ] != '\0' ) {
		SetScopeWString( scope, "proficiencyText", UI_LocalizeText( text ).c_str() );
	} else {
		SetScopeWString( scope, "proficiencyText", L"" );
		gameLocal.Warning( "idPlayer::OnProficiencyLevelGain: NULL upgrade message" );
	}
	declType_t type = declManager->GetDeclTypeFromName( "proficiencyType" );
	if ( type != DECL_MAX_TYPES && typeIndex >= 0 && typeIndex < declManager->GetNumDecls( type ) ) {
		const idDeclEtqwGeneric* decl = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, typeIndex ) );
		const char* categoryText = decl->dict.GetString( "text" );
		if ( categoryText[ 0 ] != '\0' ) {
			SetScopeWString( scope, "proficiencyCategoryText", UI_LocalizeText( categoryText ).c_str() );
		}
	}
	SetScopeFloat( scope, "proficiencyCategoryTime", MS2SEC( uiGame.ToGuiTime( gameLocal.time ) ) );
	SetScopeString( scope, "proficiencySound", sound != NULL ? sound : "" );
	SetScopeString( scope, "proficiencyIcon", icon != NULL ? icon : "" );
}

static idPlayer* MenuPlayer( void ) {
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player == NULL || UI_IsSpectator( player ) ) {
		return NULL;
	}
	return player;
}

static void SetGameHudFloat( const char* name, float value ) {
	sdUserInterfaceScope* scope = uiGame.globalProperties.GetSubScope( "gameHud" );
	if ( scope == NULL ) {
		gameLocal.Warning( "idGameLocal::HandleLocalImpulse: Couldn't find global 'gameHud' scope in guiGlobals." );
		return;
	}
	sdProperties::sdProperty* property = scope->GetProperty( name, sdProperties::PT_FLOAT );
	if ( property != NULL ) {
		*property->value.floatValue = value;
	}
}

void UI_HookLimboMenu( const char* want ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	if ( !UIReady() || gameLocal.GetLocalPlayer() == NULL ) {
		return;
	}
	sdPlayerProperties& properties = uiGame.localPlayerProperties;
	sdLimboMenu* limboMenu = properties.GetLimboMenu();
	if ( want[ 0 ] != '\0' ) {
		SetGameHudFloat( want, 1.0f );
		if ( !limboMenu->Enabled() ) {
			limboMenu->Enable( true, true );
		}
		return;
	}
	SetGameHudFloat( "wantAdmin", 0.0f );
	SetGameHudFloat( "wantVote", 0.0f );
	if ( limboMenu->Enabled() ) {
		limboMenu->Enable( false );
	} else {
		limboMenu->Enable( true, true );
	}
	CloseMenu( properties.GetContextMenu() );
	CloseMenu( properties.GetQuickChatMenu() );
}

void UI_HookQuickChatMenu( void ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	if ( !UIReady() || MenuPlayer() == NULL ) {
		return;
	}
	sdPlayerProperties& properties = uiGame.localPlayerProperties;
	CloseMenu( properties.GetContextMenu() );
	CloseMenu( properties.GetWeaponSelectionMenu() );
	CloseMenu( properties.GetChatMenu() );
	CloseMenu( properties.GetFireTeamMenu() );
	sdQuickChatMenu* quickChatMenu = properties.GetQuickChatMenu();
	if ( quickChatMenu->Enabled() ) {
		quickChatMenu->Enable( false );
	} else {
		quickChatMenu->Enable( true, true );
	}
}

idEntity* UI_ContextEntity( void ) {
	return uiGame.localPlayerProperties.GetContextEntity();
}

void UI_HookContextMenu( void ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	if ( !UIReady() || MenuPlayer() == NULL ) {
		return;
	}
	sdPlayerProperties& properties = uiGame.localPlayerProperties;
	CloseMenu( properties.GetQuickChatMenu() );
	CloseMenu( properties.GetWeaponSelectionMenu() );
	CloseMenu( properties.GetChatMenu() );
	CloseMenu( properties.GetFireTeamMenu() );
	sdQuickChatMenu* contextMenu = properties.GetContextMenu();
	if ( contextMenu->Enabled() ) {
		contextMenu->Enable( false );
	} else {
		contextMenu->Enable( true, true );
	}
}

void UI_HookFireTeamMenu( void ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	if ( !UIReady() ) {
		return;
	}
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player == NULL ) {
		return;
	}
	sdPlayerProperties& properties = uiGame.localPlayerProperties;
	if ( !UI_IsSpectator( player ) ) {
		sdFireTeamMenu* fireTeamMenu = properties.GetFireTeamMenu();
		if ( fireTeamMenu->Enabled() ) {
			fireTeamMenu->Enable( false );
		} else {
			fireTeamMenu->Enable( true, true );
		}
	}
	CloseMenu( properties.GetQuickChatMenu() );
	CloseMenu( properties.GetContextMenu() );
	CloseMenu( properties.GetWeaponSelectionMenu() );
}

void UI_HookMessageMode( const idCmdArgs& args ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	if ( !UIReady() ) {
		return;
	}

	int imode;
	const char* mode = args.Argv( 1 );
	if ( !mode[ 0 ] ) {
		imode = 0;
	} else {
		imode = atoi( mode );
	}

	sdPlayerProperties& properties = uiGame.localPlayerProperties;
	CloseMenu( properties.GetQuickChatMenu() );
	CloseMenu( properties.GetWeaponSelectionMenu() );
	CloseMenu( properties.GetContextMenu() );
	CloseMenu( properties.GetFireTeamMenu() );

	sdChatMenu* menu = properties.GetChatMenu();
	menu->Enable( true, true );

	sdUserInterfaceLocal* chatUI = menu->GetGui();
	if ( chatUI != NULL ) {
		if ( imode == 1 ) {
			chatUI->PostNamedEvent( "teamChat" );
		} else if ( imode == 2 ) {
			chatUI->PostNamedEvent( "fireteamChat" );
		} else {
			chatUI->PostNamedEvent( "globalChat" );
		}
	}
}

void UI_HookToggleCommandMap( void ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	uiGame.localPlayerProperties.ToggleCommandMap();
}

void UI_HookServerInfoChanged( void ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	uiGame.localPlayerProperties.OnServerInfoChanged();
	UI_HookUpdateCampaignStats( false );
}

void UI_HookCampaignSet( void ) {
	if ( !Etqw_UIAvailable() || gameLocal.GetLocalPlayer() == NULL ) {
		return;
	}
	sdUserInterfaceScope* scope = GlobalScope( "campaignInfo" );
	if ( scope == NULL ) {
		return;
	}
	SetScopeFloat( scope, "statsReady", 0.0f );
}

void UI_HookEndGameStatsReceived( bool ready ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	sdUserInterfaceScope* scope = GlobalScope( "mapInfo" );
	if ( scope == NULL ) {
		return;
	}
	SetScopeFloat( scope, "statsReady", 0.0f );
	if ( ready ) {
		SetScopeFloat( scope, "statsReady", 1.0f );
	}
}

static void LoadMetaData( void ) {
	if ( metaDataLoaded ) {
		return;
	}
	metaDataLoaded = true;
	char* buffer = NULL;
	int length = fileSystem->ReadFile( "pakmeta.conf", reinterpret_cast< void** >( &buffer ) );
	if ( length < 0 || buffer == NULL ) {
		return;
	}
	idLexer src( LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS | LEXFL_NOSTRINGESCAPECHARS );
	src.LoadMemory( buffer, length, "pakmeta.conf" );
	idToken token;
	while ( src.ReadToken( &token ) ) {
		bool isCampaign = token.Icmp( "campaignMetaData" ) == 0;
		if ( token.Icmp( "mapMetaData" ) != 0 && !isCampaign ) {
			continue;
		}
		idToken name;
		if ( !src.ReadToken( &name ) || !src.ExpectTokenString( "{" ) ) {
			break;
		}
		uiMetaData_t& data = isCampaign ? campaignMetaData.Alloc() : mapMetaData.Alloc();
		data.name = name;
		data.fullName = name;
		data.name.StripPath();
		data.name.StripFileExtension();
		idToken key;
		idToken value;
		while ( src.ReadToken( &key ) && key != "}" ) {
			if ( !src.ReadToken( &value ) ) {
				break;
			}
			data.dict.Set( key, value );
		}
	}
	fileSystem->FreeFile( buffer );
}

static void CreateMetaDataList( sdUIList* list, const idList< uiMetaData_t >& metaData, const char* defaultThumb ) {
	sdUIList::ClearItems( list );
	LoadMetaData();
	for ( int i = 0; i < metaData.Num(); i++ ) {
		const idDict& dict = metaData[ i ].dict;
		if ( !dict.GetBool( "show_in_browser" ) ) {
			continue;
		}
		const char* materialName = dict.GetString( "server_shot_thumb", defaultThumb );
		const char* prettyName = dict.GetString( "pretty_name" );
		sdUIList::InsertItem( list, va( L"%hs\t%hs\t%hs", prettyName, metaData[ i ].fullName.c_str(), materialName ), -1, 0 );
	}
}

void UI_CreateCampaignList( sdUIList* list ) {
	CreateMetaDataList( list, campaignMetaData, "" );
}

void UI_CreateMapList( sdUIList* list ) {
	CreateMetaDataList( list, mapMetaData, "levelshots/thumbs/generic.tga" );
}

static const idDict* FindMetaData( const idList< uiMetaData_t >& list, const char* name ) {
	LoadMetaData();
	idStr shortName = name;
	shortName.StripPath();
	shortName.StripFileExtension();
	for ( int i = 0; i < list.Num(); i++ ) {
		if ( list[ i ].name.Icmp( shortName ) == 0 ) {
			return &list[ i ].dict;
		}
	}
	return &defaultMetaData;
}

const idDict* UI_FindMapMetaData( const char* mapName ) {
	const idDict* metaData = FindMetaData( mapMetaData, mapName );
	return metaData != &defaultMetaData ? metaData : NULL;
}

static const idDict* MapInfoData( const idDict& metaData ) {
	const idDeclEtqwGeneric* mapInfo = Etqw_FindGenericDecl( "mapInfoDef", metaData.GetString( "mapinfo", "_default" ) );
	if ( mapInfo == NULL ) {
		return NULL;
	}
	return mapInfo->FindBlock( "data" );
}

static void CampaignMaps( const idDeclEtqwGeneric* decl, idStrList& maps ) {
	maps.Clear();
	if ( decl == NULL ) {
		return;
	}
	int length = decl->GetTextLength();
	char* text = static_cast< char* >( Mem_Alloc( length + 1 ) );
	decl->GetText( text );
	idLexer src( LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS );
	src.LoadMemory( text, length, decl->GetName() );
	idToken token;
	int depth = 0;
	while ( src.ReadToken( &token ) ) {
		if ( token == "{" ) {
			depth++;
		} else if ( token == "}" ) {
			depth--;
		} else if ( depth == 1 && token.Icmp( "map" ) == 0 && src.ReadToken( &token ) ) {
			maps.Append( token );
		}
	}
	Mem_Free( text );
}

static void SetupLoadScreenUI( sdUserInterfaceScope& scope, const char* status, bool currentMap, int mapIndex, const idDict& metaData, const idDict* mapInfo ) {
	SetScopeString( &scope, va( "status%d", mapIndex ), status );
	SetScopeWString( &scope, va( "title%d", mapIndex ), va( L"%hs", metaData.GetString( "pretty_name" ) ) );

	if ( currentMap ) {
		SetScopeWString( &scope, "mapName", va( L"%hs", metaData.GetString( "pretty_name" ) ) );
	}

	if ( mapInfo == NULL ) {
		return;
	}

	idStr defaultPosition = va( "%i %i", SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2 );
	SetScopeVec2( &scope, va( "position%d", mapIndex ), mapInfo->GetVec2( "mapPosition", defaultPosition.c_str() ) );

	if ( currentMap ) {
		SetScopeString( &scope, "mapShot", mapInfo->GetString( "mtr_serverShot", "levelshots/generic" ) );
		SetScopeInt( &scope, "mapLocation", LocStrIndex( mapInfo->GetString( "mapLocation", "guis/mainmenu/nointel" ) ) );
		SetScopeInt( &scope, "mapBriefing", LocStrIndex( mapInfo->GetString( "mapBriefing", "guis/mainmenu/nointel" ) ) );
		SetScopeString( &scope, "mapMusic", mapInfo->GetString( "snd_music" ) );
	}
}

static const char* WinnerStatus( void ) {
	etqwGameRules* rules = Etqw_GetRules();
	if ( rules != NULL && rules->GetWinner() != NULL ) {
		return rules->GetWinner()->GetLookupName();
	}
	return "current";
}

static void UpdateCampaign( sdUserInterfaceScope& scope, const idDict& serverInfo, bool allowMedia ) {
	idList< int > teamWins;
	teamWins.SetNum( Etqw_NumTeams() );
	for ( int i = 0; i < teamWins.Num(); i++ ) {
		teamWins[ i ] = 0;
	}

	const char* campaignName = serverInfo.GetString( "si_campaign" );
	const idDict* campaignMeta = FindMetaData( campaignMetaData, campaignName );
	const idDeclEtqwGeneric* campaign = Etqw_FindGenericDecl( "campaignDef", campaignName );

	idStrList maps;
	CampaignMaps( campaign, maps );

	if ( allowMedia && campaign != NULL ) {
		const idDict* campaignData = campaign->FindBlock( "data" );
		SetScopeString( &scope, "backdrop", campaignData != NULL ? campaignData->GetString( "mtr_backdrop", "guis/assets/black" ) : "guis/assets/black" );
	}

	SetScopeWString( &scope, "name", va( L"%hs", campaignMeta->GetString( "pretty_name" ) ) );

	idStr campaignState = serverInfo.GetString( "si_campaignInfo" );
	idLexer src( campaignState.c_str(), campaignState.Length(), "UpdateCampaignStats", LEXFL_NOERRORS );
	idToken token;

	bool firstUnplayed = true;
	bool showCurrentOnly = campaignMeta->GetBool( "show_current_map_only", "0" );

	SetScopeFloat( &scope, "numMaps", showCurrentOnly ? Min( maps.Num(), 1 ) : maps.Num() );

	int mapIndex = 1;
	int numRead = 1;
	bool readAny = false;
	for ( int i = 0; i < maps.Num(); i++ ) {
		idStr status = "unplayed";
		bool current = false;
		if ( src.ReadToken( &token ) ) {
			int winner = token.GetIntValue();
			etqwTeamInfo* team = winner > 0 ? Etqw_GetTeam( winner - 1 ) : NULL;
			if ( team != NULL ) {
				status = team->GetLookupName();
				teamWins[ winner - 1 ]++;
			} else {
				status = "tied";
			}
			readAny = true;
			numRead++;
		} else if ( firstUnplayed ) {
			status = "current";
			firstUnplayed = false;
			current = true;
		}

		if ( showCurrentOnly && !current ) {
			continue;
		}

		const idDict* metaData = FindMetaData( mapMetaData, maps[ i ] );
		SetupLoadScreenUI( scope, status.c_str(), current, mapIndex, *metaData, allowMedia ? MapInfoData( *metaData ) : NULL );
		mapIndex++;
	}

	if ( readAny ) {
		numRead--;
	}
	SetScopeFloat( &scope, "currentMap", numRead );

	for ( int i = 0; i < teamWins.Num(); i++ ) {
		etqwTeamInfo* team = Etqw_GetTeam( i );
		if ( team != NULL ) {
			SetScopeFloat( &scope, va( "%sWins", team->GetLookupName() ), teamWins[ i ] );
		}
	}
}

static void UpdateSingleMap( sdUserInterfaceScope& scope, const char* mapName, bool allowMedia, const wchar_t* ruleStatus ) {
	const idDict* metaData = FindMetaData( mapMetaData, mapName );

	if ( allowMedia ) {
		const idDict* mapInfo = MapInfoData( *metaData );
		SetScopeString( &scope, "backdrop", mapInfo != NULL ? mapInfo->GetString( "mtr_backdrop", "guis/assets/black" ) : "guis/assets/black" );
		SetupLoadScreenUI( scope, WinnerStatus(), true, 1, *metaData, mapInfo );
	}

	SetScopeWString( &scope, "name", va( L"%hs", metaData->GetString( "pretty_name" ) ) );
	SetScopeFloat( &scope, "numMaps", 1.0f );
	SetScopeFloat( &scope, "currentMap", 1.0f );
	SetScopeWString( &scope, "ruleStatus", ruleStatus );
}

void UI_HookUpdateCampaignStats( bool allowMedia ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}

	const idDict& serverInfo = gameLocal.serverInfo;
	idStr mapName = serverInfo.GetString( "si_map" );
	if ( mapName.IsEmpty() ) {
		return;
	}
	mapName.StripFileExtension();

	sdUserInterfaceScope* scope = GlobalScope( "campaignInfo" );
	if ( scope == NULL ) {
		return;
	}

	const char* rules = serverInfo.GetString( "si_rules" );
	if ( idStr::Icmp( rules, "sdGameRulesCampaign" ) == 0 ) {
		UpdateCampaign( *scope, serverInfo, allowMedia );
		return;
	}

	if ( idStr::Icmp( rules, "sdGameRulesStopWatch" ) == 0 ) {
		idWStr text;
		int timeToBeat = Etqw_RulesTimeToBeat();
		if ( timeToBeat > 0 ) {
			idWStrList args( 1 );
			args.Append( va( L"%hs", UI_MS2HMS( timeToBeat ) ) );
			text = UI_LocalizeText( "guis/mainmenu/timetobeat", args );
		}
		UpdateSingleMap( *scope, mapName, allowMedia, text.c_str() );
		return;
	}

	UpdateSingleMap( *scope, mapName, allowMedia, L"" );
}
