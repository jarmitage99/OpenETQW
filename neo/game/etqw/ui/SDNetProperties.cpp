#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/SDNetProperties.h"
#include "etqw/ui/SDNetManager.h"
#include "etqw/ui/PropertiesImpl.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UserInterfaceManager.h"
#include "etqw/ui/UIList.h"
#include "etqw/ui/DeclGUI.h"
#include "framework/async/NetworkSystem.h"

sdUIFunctionInstance* sdNetProperties::GetFunction( const char* name ) {
	return UI_GetSDNet().GetFunction( name );
}

sdProperties::sdProperty* sdNetProperties::GetProperty( const char* name ) {
	return properties.GetProperty( name, sdProperties::PT_INVALID, false );
}

sdProperties::sdProperty* sdNetProperties::GetProperty( const char* name, sdProperties::ePropertyType type ) {
	sdProperties::sdProperty* prop = properties.GetProperty( name, sdProperties::PT_INVALID, false );
	if ( prop != NULL && prop->GetValueType() != type && type != sdProperties::PT_INVALID ) {
		gameLocal.Error( "sdNetProperties::GetProperty: type mismatch for property '%s'", name );
	}
	return prop;
}

idCVar gui_notificationTime( "gui_notificationTime", "8", CVAR_GAME | CVAR_FLOAT | CVAR_ARCHIVE | CVAR_PROFILE, "length of time a user notification is on screen, in seconds" );
idCVar gui_notificationPause( "gui_notificationPause", "5", CVAR_GAME | CVAR_FLOAT | CVAR_ARCHIVE | CVAR_PROFILE, "length of time between successive notifications, in seconds" );

void sdNetProperties::Init() {
	properties.RegisterProperty( "state",						state );
	properties.RegisterProperty( "disconnectReason",			disconnectReason );
	properties.RegisterProperty( "disconnectString",			disconnectString );
	properties.RegisterProperty( "connectFailed",				connectFailed );

	properties.RegisterProperty( "serverRefreshComplete",		serverRefreshComplete );
	properties.RegisterProperty( "hotServersRefreshComplete",	hotServersRefreshComplete );
	properties.RegisterProperty( "findingServers",				findingServers );
	properties.RegisterProperty( "initializingTeams",			initializingTeams );
	properties.RegisterProperty( "initializingFriends",			initializingFriends );

	properties.RegisterProperty( "hasActiveUser",				hasActiveUser );
	properties.RegisterProperty( "activeUserState",				activeUserState );
	properties.RegisterProperty( "activeUsername",				activeUsername );
	properties.RegisterProperty( "accountUsername",				accountUsername );

	properties.RegisterProperty( "taskActive",					taskActive );
	properties.RegisterProperty( "taskErrorCode",				taskErrorCode );
	properties.RegisterProperty( "taskResultMessage",			taskResultMessage );

	properties.RegisterProperty( "numAvailableDWServers",		numAvailableDWServers );
	properties.RegisterProperty( "numAvailableLANServers",		numAvailableLANServers );
	properties.RegisterProperty( "numAvailableHistoryServers",	numAvailableHistoryServers );
	properties.RegisterProperty( "numAvailableFavoritesServers",numAvailableFavoritesServers );

	properties.RegisterProperty( "numAvailableRepeaters",		numAvailableRepeaters );
	properties.RegisterProperty( "numAvailableLANRepeaters",	numAvailableLANRepeaters );

	properties.RegisterProperty( "numPendingClanInvites",		numPendingClanInvites );
	properties.RegisterProperty( "numFriends",					numFriends );
	properties.RegisterProperty( "numOnlineFriends",			numOnlineFriends );
	properties.RegisterProperty( "numClanmates",				numClanmates );
	properties.RegisterProperty( "numOnlineClanmates",			numOnlineClanmates );

	properties.RegisterProperty( "statsRequestState",			statsRequestState );
	properties.RegisterProperty( "teamName",					teamName );
	properties.RegisterProperty( "teamMemberStatus",			teamMemberStatus );

	properties.RegisterProperty( "hasAccount",					hasAccount );
	properties.RegisterProperty( "notificationText",			notificationText );
	properties.RegisterProperty( "notifyExpireTime",			notifyExpireTime );

	properties.RegisterProperty( "hasPendingFriendEvents",		hasPendingFriendEvents );
	properties.RegisterProperty( "hasPendingTeamEvents",		hasPendingTeamEvents );

	properties.RegisterProperty( "steamActive",					steamActive );
	properties.RegisterProperty( "storedLicenseCode",			storedLicenseCode );
	properties.RegisterProperty( "storedLicenseCodeChecksum",	storedLicenseCodeChecksum );

#define SDNET_DEFINE( definition, enumeration ) sdDeclGUI::AddDefine( va( #definition " %i", enumeration ) );

	SDNET_DEFINE( SS_DISABLED,			sdNetProperties::SS_DISABLED );
	SDNET_DEFINE( SS_INITIALIZED,		sdNetProperties::SS_INITIALIZED );
	SDNET_DEFINE( SS_CONNECTING,		sdNetProperties::SS_CONNECTING );
	SDNET_DEFINE( SS_ONLINE,			sdNetProperties::SS_ONLINE );

	SDNET_DEFINE( US_INACTIVE,			sdNetProperties::US_INACTIVE );
	SDNET_DEFINE( US_ACTIVE, 			sdNetProperties::US_ACTIVE );
	SDNET_DEFINE( US_ONLINE, 			sdNetProperties::US_ONLINE );

	SDNET_DEFINE( BS_NO_BLOCK,			sdNetProperties::BS_NO_BLOCK );
	SDNET_DEFINE( BS_FULL_BLOCK,		sdNetProperties::BS_FULL_BLOCK );
	SDNET_DEFINE( BS_INVITES_BLOCK,		sdNetProperties::BS_INVITES_BLOCK );

	SDNET_DEFINE( FS_LAN,				sdNetManager::FS_LAN )
	SDNET_DEFINE( FS_INTERNET,			sdNetManager::FS_INTERNET )
	SDNET_DEFINE( FS_LAN_REPEATER,		sdNetManager::FS_LAN_REPEATER )
	SDNET_DEFINE( FS_INTERNET_REPEATER,	sdNetManager::FS_INTERNET_REPEATER )
	SDNET_DEFINE( FS_HISTORY,			sdNetManager::FS_HISTORY )
	SDNET_DEFINE( FS_CURRENT,			sdNetManager::FS_CURRENT )
	SDNET_DEFINE( FS_FAVORITES,			sdNetManager::FS_FAVORITES )

	SDNET_DEFINE( SFS_MIN,				sdNetManager::SFS_MIN )
	SDNET_DEFINE( SFS_DONTCARE,			sdNetManager::SFS_DONTCARE )
	SDNET_DEFINE( SFS_HIDE, 			sdNetManager::SFS_HIDE )
	SDNET_DEFINE( SFS_SHOWONLY, 		sdNetManager::SFS_SHOWONLY )
	SDNET_DEFINE( SFS_MAX,				sdNetManager::SFS_MAX )

	SDNET_DEFINE( SFO_EQUAL,			sdNetManager::SFO_EQUAL )
	SDNET_DEFINE( SFO_NOT_EQUAL,		sdNetManager::SFO_NOT_EQUAL )
	SDNET_DEFINE( SFO_LESS,				sdNetManager::SFO_LESS )
	SDNET_DEFINE( SFO_GREATER, 			sdNetManager::SFO_GREATER )
	SDNET_DEFINE( SFO_CONTAINS,			sdNetManager::SFO_CONTAINS )
	SDNET_DEFINE( SFO_NOT_CONTAINS,		sdNetManager::SFO_NOT_CONTAINS )
	SDNET_DEFINE( SFO_NOOP,				sdNetManager::SFO_NOOP )

	SDNET_DEFINE( SFR_OR,				sdNetManager::SFR_OR )
	SDNET_DEFINE( SFR_AND,				sdNetManager::SFR_AND )

	SDNET_DEFINE( SF_PASSWORDED,		sdNetManager::SF_PASSWORDED )
	SDNET_DEFINE( SF_PUNKBUSTER,		sdNetManager::SF_PUNKBUSTER )
	SDNET_DEFINE( SF_FRIENDLYFIRE,		sdNetManager::SF_FRIENDLYFIRE )
	SDNET_DEFINE( SF_AUTOBALANCE,		sdNetManager::SF_AUTOBALANCE )
	SDNET_DEFINE( SF_EMPTY,				sdNetManager::SF_EMPTY )
	SDNET_DEFINE( SF_FULL,				sdNetManager::SF_FULL )
	SDNET_DEFINE( SF_PING,				sdNetManager::SF_PING )
	SDNET_DEFINE( SF_MAXBOTS,			sdNetManager::SF_MAXBOTS )
	SDNET_DEFINE( SF_MODS,				sdNetManager::SF_MODS )
	SDNET_DEFINE( SF_PURE,				sdNetManager::SF_PURE )
	SDNET_DEFINE( SF_LATEJOIN,			sdNetManager::SF_LATEJOIN )
	SDNET_DEFINE( SF_FAVORITE,			sdNetManager::SF_FAVORITE )
	SDNET_DEFINE( SF_RANKED,			sdNetManager::SF_RANKED )
	SDNET_DEFINE( SF_FRIENDS,			sdNetManager::SF_FRIENDS )
	SDNET_DEFINE( SF_PLAYERCOUNT,		sdNetManager::SF_PLAYERCOUNT )

	SDNET_DEFINE( MS_ADMIN,				sdNetProperties::MS_ADMIN )
	SDNET_DEFINE( MS_MEMBER,			sdNetProperties::MS_MEMBER )
	SDNET_DEFINE( MS_OWNER,				sdNetProperties::MS_OWNER )

	SDNET_DEFINE( PS_NAME,				sdNetManager::PS_NAME )
	SDNET_DEFINE( PS_XP,				sdNetManager::PS_XP )
	SDNET_DEFINE( PS_RANK,				sdNetManager::PS_RANK )
	SDNET_DEFINE( PS_TEAM,				sdNetManager::PS_TEAM )

	SDNET_DEFINE( PR_MOST_XP,			sdNetManager::PR_MOST_XP )
	SDNET_DEFINE( PR_LEAST_XP,			sdNetManager::PR_LEAST_XP )
	SDNET_DEFINE( PR_BEST_SOLDIER,		sdNetManager::PR_BEST_SOLDIER )
	SDNET_DEFINE( PR_BEST_MEDIC,		sdNetManager::PR_BEST_MEDIC )
	SDNET_DEFINE( PR_BEST_ENGINEER,		sdNetManager::PR_BEST_ENGINEER )
	SDNET_DEFINE( PR_BEST_FIELDOPS,		sdNetManager::PR_BEST_FIELDOPS )
	SDNET_DEFINE( PR_BEST_COVERTOPS,	sdNetManager::PR_BEST_COVERTOPS )
	SDNET_DEFINE( PR_BEST_LIGHTWEAPONS,	sdNetManager::PR_BEST_LIGHTWEAPONS )
	SDNET_DEFINE( PR_BEST_BATTLESENSE,	sdNetManager::PR_BEST_BATTLESENSE )
	SDNET_DEFINE( PR_BEST_VEHICLE,		sdNetManager::PR_BEST_VEHICLE )
	SDNET_DEFINE( PR_ACCURACY_HIGH,		sdNetManager::PR_ACCURACY_HIGH )
	SDNET_DEFINE( PR_MOST_OBJECTIVES,	sdNetManager::PR_MOST_OBJECTIVES )
	SDNET_DEFINE( PR_PROFICIENCY,		sdNetManager::PR_PROFICIENCY )
	SDNET_DEFINE( PR_MOST_KILLS,		sdNetManager::PR_MOST_KILLS )
	SDNET_DEFINE( PR_MOST_DAMAGE,		sdNetManager::PR_MOST_DAMAGE )
	SDNET_DEFINE( PR_MOST_TEAMKILLS,	sdNetManager::PR_MOST_TEAMKILLS )

	SDNET_DEFINE( FSM_NEW,				sdNetManager::FSM_NEW )
	SDNET_DEFINE( FSM_REFRESH,			sdNetManager::FSM_REFRESH )

	SDNET_DEFINE( BC_IP,				sdNetManager::BC_IP )
	SDNET_DEFINE( BC_FAVORITE,			sdNetManager::BC_FAVORITE )
	SDNET_DEFINE( BC_PASSWORD,			sdNetManager::BC_PASSWORD )
	SDNET_DEFINE( BC_RANKED,			sdNetManager::BC_RANKED )
	SDNET_DEFINE( BC_NAME,				sdNetManager::BC_NAME )
	SDNET_DEFINE( BC_MAP,				sdNetManager::BC_MAP )
	SDNET_DEFINE( BC_GAMETYPE_ICON,		sdNetManager::BC_GAMETYPE_ICON )
	SDNET_DEFINE( BC_GAMETYPE,			sdNetManager::BC_GAMETYPE )
	SDNET_DEFINE( BC_TIMELEFT,			sdNetManager::BC_TIMELEFT )
	SDNET_DEFINE( BC_PLAYERS,			sdNetManager::BC_PLAYERS )
	SDNET_DEFINE( BC_PING,				sdNetManager::BC_PING )

#undef SDNET_DEFINE

#define SDNET_DEFINE( enumeration ) sdDeclGUI::AddDefine( va( #enumeration " %i", enumeration ) );

	SDNET_DEFINE( SDNET_NO_ERROR )
	SDNET_DEFINE( SDNET_UNKNOWN_ERROR )
	SDNET_DEFINE( SDNET_BAD_PARAMETERS )
	SDNET_DEFINE( SDNET_CANCELLED )

	SDNET_DEFINE( FCA_NONE )
	SDNET_DEFINE( FCA_RESPOND_TO_PROPOSAL )
	SDNET_DEFINE( FCA_SEND_IM )
	SDNET_DEFINE( FCA_READ_IM )
	SDNET_DEFINE( FCA_RESPOND_TO_INVITE )
	SDNET_DEFINE( FCA_BLOCKED )
	SDNET_DEFINE( FCA_UNBLOCKED )
	SDNET_DEFINE( FCA_SESSION_INVITE )

	SDNET_DEFINE( TCA_NONE )
	SDNET_DEFINE( TCA_SEND_IM )
	SDNET_DEFINE( TCA_READ_IM )
	SDNET_DEFINE( TCA_NOTIFY_OWNER )
	SDNET_DEFINE( TCA_NOTIFY_ADMIN )
	SDNET_DEFINE( TCA_SESSION_INVITE )

	SDNET_DEFINE( UV_VALID )
	SDNET_DEFINE( UV_DUPLICATE_NAME )
	SDNET_DEFINE( UV_EMPTY_NAME )
	SDNET_DEFINE( UV_INVALID_NAME )

	SDNET_DEFINE( EV_VALID )
	SDNET_DEFINE( EV_EMPTY_MAIL )
	SDNET_DEFINE( EV_INVALID_MAIL )
	SDNET_DEFINE( EV_CONFIRM_MISMATCH )

	SDNET_DEFINE( SR_EMPTY );
	SDNET_DEFINE( SR_REQUESTING );
	SDNET_DEFINE( SR_COMPLETED );
	SDNET_DEFINE( SR_FAILED );

	SDNET_DEFINE( MHS_FRIEND );
	SDNET_DEFINE( MHS_TEAM );

#undef SDNET_DEFINE

	notifyExpireTime = 0.0f;
	nextNotifyTime = 0;
	connectFailed = 0.0f;
	steamActive = 0.0f;
}

void sdNetProperties::Shutdown() {
	properties.Clear();
}

void sdNetProperties::UpdateProperties() {
	const sdNetManager::localUser_t* activeUser = UI_GetSDNet().GetActiveUser();

	if ( activeUser != NULL ) {
		hasActiveUser = 1.0f;

		activeUserState = US_ACTIVE;
		activeUsername = activeUser->username;

		accountUsername = activeUser->accountUsername;
		hasAccount = accountUsername.GetValue().IsEmpty() == false;

		numFriends = 0.0f;
		hasPendingFriendEvents = 0.0f;
		numOnlineFriends = 0.0f;
		numClanmates = 0.0f;
		hasPendingTeamEvents = 0.0f;
		numOnlineClanmates = 0.0f;
	} else {
		hasActiveUser = 0.0f;
		hasAccount = 0.0f;
		numFriends = 0.0f;
		hasPendingTeamEvents = 0.0f;
		hasPendingFriendEvents = 0.0f;

		activeUserState = US_INACTIVE;
	}

	disconnectReason = DR_NONE;
	disconnectString = -1;
	state = SS_INITIALIZED;
	statsRequestState = SR_EMPTY;

	serverRefreshComplete = 0.0f;

	int now = etqwUiManager->GetLastNonGameTime();
	int totalPause = SEC2MS( gui_notificationPause.GetFloat() + gui_notificationTime.GetFloat() );

	if ( ( now >= nextNotifyTime || nextNotifyTime == 0 ) && systemNotifications.Num() > 0 ) {
		notifyExpireTime = now + SEC2MS( gui_notificationTime.GetFloat() );
		nextNotifyTime = now + totalPause;
		notificationText = systemNotifications[ 0 ];
	}
	systemNotifications.SetNum( 0 );
}

void sdNetProperties::SetTaskResult( sdNetErrorCode_e errorCode, const sdDeclLocStr* resultMessage ) {
	taskErrorCode = errorCode;
	taskResultMessage = resultMessage->Index();
}

void sdNetProperties::RegisterListEnumerators( void ) {
	etqwUiManager->RegisterListEnumerationCallback( "sdnetUsers",				CreateUserList );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetServers",				CreateServerList );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetHotServers",			CreateHotServerList );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetServerClients",		CreateServerClientsList );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetUpdateServer",		UpdateServer );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetFriends",				CreateFriendsList );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetTeam",				CreateTeamList );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetTeamInvites",			CreateTeamInvitesList );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetAchievements",		CreateAchievementsList );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetAchievementTasks",	CreateAchievementTasksList );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetMessageHistory",		CreateMessageHistoryList );
	etqwUiManager->RegisterListEnumerationCallback( "sdnetRetrievedUserNames",	CreateRetrievedUserNameList );
}

void sdNetProperties::CreateUserList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	sdNetManager& manager = UI_GetSDNet();
	for ( int i = 0; i < manager.NumUsers(); i++ ) {
		const sdNetManager::localUser_t& user = manager.GetUser( i );
		int defaultUser = user.profile.GetBool( "default", "0" ) ? 1 : 0;

		bool hasAccount = user.accountUsername.Length() > 0;
		sdUIList::InsertItem( list, va( L"%hs\t<material = '%hs'>%i\t%hs\t%i", user.rawUsername.c_str(), hasAccount ? "friends/online" : "friends/offline", hasAccount ? 1 : 0, user.username.c_str(), defaultUser ), -1, 0 );
	}
}

void sdNetProperties::CreateServerList( sdUIList* list ) {
	int iMode;
	list->GetUI()->PopScriptVar( iMode );

	int iSource;
	list->GetUI()->PopScriptVar( iSource );

	bool flagOffline;
	list->GetUI()->PopScriptVar( flagOffline );

	sdNetManager::findServerSource_e source;
	if ( !sdIntToContinuousEnum< sdNetManager::findServerSource_e >( iSource, sdNetManager::FS_MIN, sdNetManager::FS_MAX, source ) ) {
		gameLocal.Error( "CreateServerList: source '%i' out of range", iSource );
		return;
	}

	sdNetManager::findServerMode_e mode;
	if ( !sdIntToContinuousEnum< sdNetManager::findServerMode_e >( iMode, sdNetManager::FSM_MIN, sdNetManager::FSM_MAX, mode ) ) {
		gameLocal.Error( "CreateServerList: mode '%i' out of range", iMode );
		return;
	}

	UI_GetSDNet().CreateServerList( list, source, mode, flagOffline );
}

void sdNetProperties::CreateHotServerList( sdUIList* list ) {
	int iSource;
	list->GetUI()->PopScriptVar( iSource );

	sdNetManager::findServerSource_e source;
	if ( !sdIntToContinuousEnum< sdNetManager::findServerSource_e >( iSource, sdNetManager::FS_MIN, sdNetManager::FS_MAX, source ) ) {
		gameLocal.Error( "CreateServerList: source '%i' out of range", iSource );
		return;
	}

	sdUIList::ClearItems( list );
}

void sdNetProperties::UpdateServer( sdUIList* list ) {
	int iSource;
	list->GetUI()->PopScriptVar( iSource );

	sdNetManager::findServerSource_e source;
	if ( !sdIntToContinuousEnum< sdNetManager::findServerSource_e >( iSource, sdNetManager::FS_MIN, sdNetManager::FS_MAX, source ) ) {
		gameLocal.Error( "CreateServerList: source '%i' out of range", iSource );
		return;
	}

	idStr sessionName;
	list->GetUI()->PopScriptVar( sessionName );

	UI_GetSDNet().UpdateServer( *list, sessionName, source );
}

void sdNetProperties::CreateServerClientsList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	float fIndex;
	list->GetUI()->PopScriptVar( fIndex );
	float fSource;
	list->GetUI()->PopScriptVar( fSource );

	int session = UI_GetSDNet().GetSession( fSource, idMath::Ftoi( fIndex ) );
	if ( session == -1 ) {
		return;
	}

	idWStr cleaned;
	for ( int i = 0; i < networkSystem->ClientGetScannedServerNumClients( session ); i++ ) {
		cleaned = va( L"%hs", networkSystem->ClientGetScannedServerClientName( session, i ) );
		sdUIList::CleanUserInput( cleaned );
		sdUIList::InsertItem( list, va( L"%hs\t%ls\t%d", "<material = 'friends/onserver'>0", cleaned.c_str(), networkSystem->ClientGetScannedServerClientPing( session, i ) ), -1, 0 );
	}
}

void sdNetProperties::CreateFriendsList( sdUIList* list ) {
	sdUIList::ClearItems( list );
}

void sdNetProperties::CreateTeamList( sdUIList* list ) {
	sdUIList::ClearItems( list );
}

void sdNetProperties::CreateTeamInvitesList( sdUIList* list ) {
	sdUIList::ClearItems( list );
}

void sdNetProperties::CreateAchievementsList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	idStr playerCategory;
	list->GetUI()->PopScriptVar( playerCategory );
}

void sdNetProperties::CreateAchievementTasksList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	idStr category;
	list->GetUI()->PopScriptVar( category );

	int level;
	list->GetUI()->PopScriptVar( level );
}

void sdNetProperties::CreateMessageHistoryList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	int iSource;
	list->GetUI()->PopScriptVar( iSource );

	idStr name;
	list->GetUI()->PopScriptVar( name );

	messageHistorySource_e source;
	if ( !sdIntToContinuousEnum< messageHistorySource_e >( iSource, MHS_MIN, MHS_MAX, source ) ) {
		gameLocal.Warning( "CreateMessageHistoryList: unknown source '%i'\n", iSource );
		return;
	}
}

void sdNetProperties::CreateRetrievedUserNameList( sdUIList* list ) {
	sdUIList::ClearItems( list );
}
