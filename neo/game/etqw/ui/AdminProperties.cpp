#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/AdminProperties.h"
#include "etqw/ui/PropertiesImpl.h"
#include "etqw/ui/DeclGUI.h"
#include "etqw/EtqwAdmin.h"

static sdAdminProperties adminPropertiesLocal;

sdProperties::sdProperty* sdAdminProperties::GetProperty( const char* name ) {
	return properties.GetProperty( name, sdProperties::PT_INVALID, false );
}

sdProperties::sdProperty* sdAdminProperties::GetProperty( const char* name, sdProperties::ePropertyType type ) {
	sdProperties::sdProperty* prop = properties.GetProperty( name, sdProperties::PT_INVALID, false );
	if ( prop && type != sdProperties::PT_INVALID && prop->GetValueType() != type ) {
		gameLocal.Error( "sdAdminProperties::GetProperty: type mismatch for property '%s'", name );
	}
	return prop;
}

void sdAdminProperties::Update( void ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		return;
	}

	idPlayer* groupPlayer = gameLocal.isClient ? localPlayer : NULL;

	bool superUser = false;
	const char* groupName = Etqw_AdminPlayerGroupName( groupPlayer, superUser );

	isSuperUser			= superUser ? 1.0f : 0.0f;
	if ( isSuperUser != 0.0f ) {
		userGroup			= superUserString->GetText();
	} else {
		userGroup			= va( L"%hs", groupName );
	}

	commandState			= Etqw_AdminCommandState();
	commandStateTime		= Etqw_AdminCommandStateTime();

	canLogin				= Etqw_AdminCanLogin();
	canAdjustBots			= Etqw_AdminHasPermission( groupPlayer, "adminAdjustBots" );
	canAddBot				= Etqw_AdminHasPermission( groupPlayer, "adminAddBot" );
	canDisableProficiency	= Etqw_AdminHasPermission( groupPlayer, "adminDisableProficiency" );
	canKick					= Etqw_AdminHasPermission( groupPlayer, "adminKick" );
	canBan					= Etqw_AdminHasPermission( groupPlayer, "adminBan" );
	canSetTeam				= Etqw_AdminHasPermission( groupPlayer, "adminSetTeam" );
	canChangeCampaign		= Etqw_AdminHasPermission( groupPlayer, "adminChangeCampaign" );
	canChangeMap			= Etqw_AdminHasPermission( groupPlayer, "adminChangeMap" );
	canGlobalMute			= Etqw_AdminHasPermission( groupPlayer, "adminGlobalMute" );
	canGlobalMuteVoip		= Etqw_AdminHasPermission( groupPlayer, "adminGlobalVOIPMute" );
	canPlayerMute			= Etqw_AdminHasPermission( groupPlayer, "adminPlayerMute" );
	canPlayerMuteVoip		= Etqw_AdminHasPermission( groupPlayer, "adminPlayerVOIPMute" );
	canWarn					= Etqw_AdminHasPermission( groupPlayer, "adminWarn" );
	canRestartMap			= Etqw_AdminHasPermission( groupPlayer, "adminRestartMap" );
	canRestartCampaign		= Etqw_AdminHasPermission( groupPlayer, "adminRestartCampaign" );
	canStartMatch 			= Etqw_AdminHasPermission( groupPlayer, "adminStartMatch" );
	canExecConfig 			= Etqw_AdminHasPermission( groupPlayer, "adminExecConfig" );
	canShuffleTeams			= Etqw_AdminHasPermission( groupPlayer, "adminShuffleTeams" );
	canSetTimelimit			= Etqw_AdminHasPermission( groupPlayer, "adminSetTimeLimit" );
	canSetTeamDamage		= Etqw_AdminHasPermission( groupPlayer, "adminSetTeamDamage" );
	canSetTeamBalance		= Etqw_AdminHasPermission( groupPlayer, "adminSetTeamBalance" );
}

void sdAdminProperties::RegisterProperties( void ) {
	properties.RegisterProperty( "userGroup",				userGroup );
	properties.RegisterProperty( "isSuperUser",				isSuperUser );
	properties.RegisterProperty( "commandState",			commandState );
	properties.RegisterProperty( "commandStateTime",		commandStateTime );
	properties.RegisterProperty( "canLogin",				canLogin );

	properties.RegisterProperty( "canAddBot",				canAddBot );
	properties.RegisterProperty( "canAdjustBots",			canAdjustBots );
	properties.RegisterProperty( "canDisableProficiency",	canDisableProficiency );
	properties.RegisterProperty( "canKick",					canKick );
	properties.RegisterProperty( "canBan",					canBan );
	properties.RegisterProperty( "canSetTeam",				canSetTeam );
	properties.RegisterProperty( "canChangeCampaign",		canChangeCampaign );
	properties.RegisterProperty( "canChangeMap",			canChangeMap );
	properties.RegisterProperty( "canGlobalMute",			canGlobalMute );
	properties.RegisterProperty( "canGlobalMuteVoip",		canGlobalMuteVoip  );
	properties.RegisterProperty( "canPlayerMute",			canPlayerMute );
	properties.RegisterProperty( "canPlayerMuteVoip",		canPlayerMuteVoip );
	properties.RegisterProperty( "canWarn",					canWarn );
	properties.RegisterProperty( "canRestartMap",			canRestartMap );
	properties.RegisterProperty( "canRestartCampaign",		canRestartCampaign );
	properties.RegisterProperty( "canStartMatch",			canStartMatch );
	properties.RegisterProperty( "canExecConfig",			canExecConfig );
	properties.RegisterProperty( "canShuffleTeams",			canShuffleTeams );
	properties.RegisterProperty( "canSetTimelimit",			canSetTimelimit );
	properties.RegisterProperty( "canSetTeamDamage",		canSetTeamDamage );
	properties.RegisterProperty( "canSetTeamBalance",		canSetTeamBalance );

	superUserString = declHolder.declLocStrType.LocalFind( "guis/admin/superuser" );

	isSuperUser = 0.0f;
	commandState = 0.0f;
	commandStateTime = 0.0f;
	canLogin = 0.0f;

	canAddBot = 0.0f;
	canAdjustBots = 0.0f;
	canDisableProficiency = 0.0f;
	canKick = 0.0f;
	canBan = 0.0f;
	canSetTeam = 0.0f;
	canChangeCampaign = 0.0f;
	canChangeMap = 0.0f;
	canGlobalMute = 0.0f;
	canGlobalMuteVoip  = 0.0f;
	canPlayerMute = 0.0f;
	canPlayerMuteVoip = 0.0f;
	canWarn = 0.0f;
	canRestartMap = 0.0f;
	canRestartCampaign = 0.0f;
	canStartMatch = 0.0f;
	canExecConfig = 0.0f;
	canShuffleTeams = 0.0f;
	canSetTimelimit = 0.0f;
	canSetTeamDamage = 0.0f;
	canSetTeamBalance = 0.0f;

	sdDeclGUI::AddDefine( va( "CS_NOCOMMAND %i",	CS_NOCOMMAND ) );
	sdDeclGUI::AddDefine( va( "CS_SUCCESS %i",		CS_SUCCESS ) );
	sdDeclGUI::AddDefine( va( "CS_FAILED %i",		CS_FAILED ) );
}

void sdAdminProperties::Shutdown( void ) {
	properties.Clear();
}

sdUserInterfaceScope& UI_AdminScope( void ) {
	return adminPropertiesLocal;
}

void UI_AdminPropertiesInit( void ) {
	adminPropertiesLocal.RegisterProperties();
}

void UI_AdminPropertiesShutdown( void ) {
	adminPropertiesLocal.Shutdown();
}

void UI_AdminPropertiesUpdate( void ) {
	adminPropertiesLocal.Update();
}
