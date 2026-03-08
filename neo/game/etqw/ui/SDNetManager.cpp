#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/SDNetManager.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UIList.h"
#include "Player.h"
#include "framework/async/NetworkSystem.h"
#include "framework/Licensee.h"

bool Etqw_EndGameStatAward( int index, int clientNum, idStr& name, float& value, float& clientValue, idStr& rankMaterial, idStr& team );

idHashMap< sdNetManager::uiFunction_t* > sdNetManager::uiFunctions;

static sdNetManager sdnetLocal;

static bool IsValidEmailAddress( const char* address ) {
	int count = 0;
	const char* c;
	const char* domain;
	static const char* rfc822 = "()<>@,;:\\\"[]";

	for ( c = address; *c != '\0'; c++ ) {
		if ( *c == '\"' && ( c == address || *( c - 1 ) == '.' || *( c - 1 ) == '\"' ) ) {
			while ( *++c ) {
				if ( *c == '\"' ) {
					break;
				}
				if ( *c == '\\' && ( *++c == ' ' ) ) {
					continue;
				}
				if ( *c <= ' ' || *c >= 127 ) {
					return false;
				}
			}
			if ( *c++ == '\0' ) {
				return false;
			}
			if ( *c == '@' ) {
				break;
			}
			if ( *c == '.' ) {
				return false;
			}
			continue;
		}
		if ( *c == '@' ) {
			break;
		}
		if ( *c <= ' ' || *c >= 127 ) {
			return false;
		}
		if ( idStr::FindChar( rfc822, *c ) != -1 ) {
			return false;
		}
	}

	if ( c == address || *( c - 1 ) == '.' ) {
		return false;
	}

	if ( *( domain = ++c ) == '\0' ) {
		return false;
	}

	do {
		if ( *c == '.' ) {
			if ( c == domain || *( c - 1 ) == '.' ) {
				return false;
			}
			count++;
		}
		if ( *c <= ' ' || *c >= 127 ) {
			return false;
		}
		if ( idStr::FindChar( rfc822, *c ) != -1 ) {
			return false;
		}
	} while ( *++c );

	return ( count >= 1 );
}

sdNetManager::sdNetManager() :
	activeUser( -1 ),
	offlineString( NULL ),
	lastServerUpdateIndex( 0 ),
	findingLANServers( false ) {
}

void sdNetManager::Init() {
	properties.Init();

	offlineString = declHolder.declLocStrType.LocalFind( "guis/mainmenu/offline" );

	InitFunctions();

	LoadUsers();
}

void sdNetManager::Shutdown() {
	activeUser = -1;
	users.Clear();
	unfilteredSessions.Clear();
	hashedSessions.Clear();
	numericFilters.Clear();
	stringFilters.Clear();

	properties.Shutdown();
	ShutdownFunctions();
}

void sdNetManager::RunFrame() {
	properties.UpdateProperties();

	if ( findingLANServers ) {
		properties.SetNumAvailableLANServers( networkSystem->ClientGetNumScannedServers() );

		if ( !networkSystem->ClientIsScanningLAN() ) {
			findingLANServers = false;
		}
	}

	properties.SetFindingServers( findingLANServers );

	if ( !findingLANServers ) {
		lastServerUpdateIndex = 0;
	}
}

void sdNetManager::MakeRawUsername( const char* username, idStr& rawUsername ) {
	static const char* badFilenameChars = ":;&()|<>*?[]~+@!\\/ \t'\"";

	idStr clean = username;
	clean.RemoveColors();
	clean.ToLower();

	idStr result;
	for ( int i = 0; i < clean.Length(); i++ ) {
		char c = clean[ i ];
		if ( c == '.' ) {
			c = '#';
		}
		if ( idStr::FindChar( badFilenameChars, c ) != -1 ) {
			continue;
		}
		result.Append( c );
	}
	rawUsername = result;
}

void sdNetManager::ValidateSessionSource( float fSource ) {
	int iSource = idMath::Ftoi( fSource );
	if ( iSource < FS_LAN || iSource >= FS_MAX ) {
		gameLocal.Error( "GetSession: source '%i' out of range", iSource );
	}
}

void sdNetManager::LoadUsers() {
	users.Clear();
	activeUser = -1;

	idFileList* files = fileSystem->ListFiles( "sdnet", ".user", true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		idFile* file = fileSystem->OpenFileRead( va( "sdnet/%s", files->GetFile( i ) ) );
		if ( file == NULL ) {
			continue;
		}

		idDict info;
		localUser_t& user = users.Alloc();
		info.ReadFromFileHandle( file );
		user.profile.ReadFromFileHandle( file );
		fileSystem->CloseFile( file );

		user.rawUsername = files->GetFile( i );
		user.rawUsername.StripFileExtension();
		user.username = info.GetString( "username", user.rawUsername.c_str() );
		user.accountUsername = info.GetString( "accountUsername" );
	}
	fileSystem->FreeFileList( files );
}

bool sdNetManager::SaveUser( const localUser_t& user ) const {
	idFile* file = fileSystem->OpenFileWrite( va( "sdnet/%s.user", user.rawUsername.c_str() ) );
	if ( file == NULL ) {
		gameLocal.Warning( "sdNetManager::SaveUser: could not write user '%s'", user.rawUsername.c_str() );
		return false;
	}

	idDict info;
	info.Set( "username", user.username.c_str() );
	info.Set( "accountUsername", user.accountUsername.c_str() );
	info.WriteToFileHandle( file );
	user.profile.WriteToFileHandle( file );
	fileSystem->CloseFile( file );
	return true;
}

int sdNetManager::FindUser( const char* username ) const {
	for ( int i = 0; i < users.Num(); i++ ) {
		if ( !idStr::Icmp( username, users[ i ].rawUsername ) ) {
			return i;
		}
	}
	return -1;
}

void sdNetManager::OnlineTaskFailed( const char* taskName ) {
	gameLocal.Printf( "%s : failed (%d)\n", taskName, SDNET_NOT_CONNECTED );
	properties.SetTaskResult( SDNET_NOT_CONNECTED, declHolder.FindLocStr( va( "sdnet/error/%d", SDNET_NOT_CONNECTED ) ) );
}

#define ALLOC_FUNC( name, returntype, parms, function ) uiFunctions.Set( name, new uiFunction_t( returntype, parms, function ) )
void sdNetManager::InitFunctions() {
	ALLOC_FUNC( "connect",					'f', "",		&sdNetManager::Script_Connect );
	ALLOC_FUNC( "validateUsername",			'f', "s",		&sdNetManager::Script_ValidateUsername );
	ALLOC_FUNC( "makeRawUsername",			's', "s",		&sdNetManager::Script_MakeRawUsername );
	ALLOC_FUNC( "validateEmail",			'f', "ss",		&sdNetManager::Script_ValidateEmail );
	ALLOC_FUNC( "createUser",				'v', "s",		&sdNetManager::Script_CreateUser );
	ALLOC_FUNC( "deleteUser",				'v', "s",		&sdNetManager::Script_DeleteUser );
	ALLOC_FUNC( "activateUser",				'f', "s",		&sdNetManager::Script_ActivateUser );
	ALLOC_FUNC( "deactivateUser",			'v', "",		&sdNetManager::Script_DeactivateUser );
	ALLOC_FUNC( "saveUser",					'v', "",		&sdNetManager::Script_SaveUser );
	ALLOC_FUNC( "setDefaultUser",			'v', "sf",		&sdNetManager::Script_SetDefaultUser );
	ALLOC_FUNC( "getNumInterestedInServer",	'f', "fs",		&sdNetManager::Script_GetNumInterestedInServer );
	ALLOC_FUNC( "createAccount",			'f', "sss",		&sdNetManager::Script_CreateAccount );
	ALLOC_FUNC( "deleteAccount",			'v', "s",		&sdNetManager::Script_DeleteAccount );
	ALLOC_FUNC( "hasAccountImmediate",		'f', "",		&sdNetManager::Script_HasAccount );
	ALLOC_FUNC( "accountSetUsername",		'v', "s",		&sdNetManager::Script_AccountSetUsername );
	ALLOC_FUNC( "accountPasswordSet",		'f', "",		&sdNetManager::Script_AccountIsPasswordSet );
	ALLOC_FUNC( "accountSetPassword",		'v', "s",		&sdNetManager::Script_AccountSetPassword );
	ALLOC_FUNC( "accountResetPassword",		'v', "ss",		&sdNetManager::Script_AccountResetPassword );
	ALLOC_FUNC( "accountChangePassword",	'v', "ss",		&sdNetManager::Script_AccountChangePassword );
	ALLOC_FUNC( "signIn",					'v', "",		&sdNetManager::Script_SignIn );
	ALLOC_FUNC( "signOut",					'v', "",		&sdNetManager::Script_SignOut );
	ALLOC_FUNC( "getProfileString",			's', "ss",		&sdNetManager::Script_GetProfileString );
	ALLOC_FUNC( "setProfileString",			'v', "ss",		&sdNetManager::Script_SetProfileString );
	ALLOC_FUNC( "assureProfileExists",		'v', "",		&sdNetManager::Script_AssureProfileExists );
	ALLOC_FUNC( "storeProfile",				'v', "",		&sdNetManager::Script_StoreProfile );
	ALLOC_FUNC( "restoreProfile",			'v', "",		&sdNetManager::Script_RestoreProfile );
	ALLOC_FUNC( "validateProfile",			'f', "",		&sdNetManager::Script_ValidateProfile );
	ALLOC_FUNC( "findServers",				'f', "f",		&sdNetManager::Script_FindServers );
	ALLOC_FUNC( "addUnfilteredSession",		'v', "s",		&sdNetManager::Script_AddUnfilteredSession );
	ALLOC_FUNC( "clearUnfilteredSessions",	'v', "",		&sdNetManager::Script_ClearUnfilteredSessions );
	ALLOC_FUNC( "stopFindingServers",		'v', "f",		&sdNetManager::Script_StopFindingServers );
	ALLOC_FUNC( "refreshCurrentServers",	'f', "f",		&sdNetManager::Script_RefreshCurrentServers );
	ALLOC_FUNC( "refreshServer",			'f', "ffs",		&sdNetManager::Script_RefreshServer );
	ALLOC_FUNC( "refreshHotServers",		'f', "fs",		&sdNetManager::Script_RefreshHotServers );
	ALLOC_FUNC( "updateHotServers",			'v', "f",		&sdNetManager::Script_UpdateHotServers );
	ALLOC_FUNC( "joinBestServer",			'v', "f",		&sdNetManager::Script_JoinBestServer );
	ALLOC_FUNC( "getNumHotServers",			'f', "f",		&sdNetManager::Script_GetNumHotServers );
	ALLOC_FUNC( "joinServer",				'v', "ff",		&sdNetManager::Script_JoinServer );
	ALLOC_FUNC( "checkKey",					'f', "ss",		&sdNetManager::Script_CheckKey );
	ALLOC_FUNC( "initFriends",				'v', "",		&sdNetManager::Script_Friend_Init );
	ALLOC_FUNC( "proposeFriendship",		'v', "sw",		&sdNetManager::Script_Friend_ProposeFriendShip );
	ALLOC_FUNC( "acceptProposal",			'v', "s",		&sdNetManager::Script_Friend_AcceptProposal );
	ALLOC_FUNC( "rejectProposal",			'v', "s",		&sdNetManager::Script_Friend_RejectProposal );
	ALLOC_FUNC( "removeFriend",				'v', "s",		&sdNetManager::Script_Friend_RemoveFriend );
	ALLOC_FUNC( "setBlockedStatus",			'v', "si",		&sdNetManager::Script_Friend_SetBlockedStatus );
	ALLOC_FUNC( "getBlockedStatus",			'f', "s",		&sdNetManager::Script_Friend_GetBlockedStatus );
	ALLOC_FUNC( "sendIM",					'v', "sw",		&sdNetManager::Script_Friend_SendIM );
	ALLOC_FUNC( "getIMText",				'w', "s",		&sdNetManager::Script_Friend_GetIMText );
	ALLOC_FUNC( "getProposalText",			'w', "s",		&sdNetManager::Script_Friend_GetProposalText );
	ALLOC_FUNC( "inviteFriend",				'v', "s",		&sdNetManager::Script_Friend_InviteFriend );
	ALLOC_FUNC( "isFriend",					'f', "s",		&sdNetManager::Script_IsFriend );
	ALLOC_FUNC( "isPendingFriend",			'f', "s",		&sdNetManager::Script_IsPendingFriend );
	ALLOC_FUNC( "isInvitedFriend",			'f', "s",		&sdNetManager::Script_IsInvitedFriend );
	ALLOC_FUNC( "isFriendOnServer",			'f', "s",		&sdNetManager::Script_IsFriendOnServer );
	ALLOC_FUNC( "followFriendToServer",		'f', "s",		&sdNetManager::Script_FollowFriendToServer );
	ALLOC_FUNC( "isSelfOnServer",			'f', "",		&sdNetManager::Script_IsSelfOnServer );
	ALLOC_FUNC( "loadMessageHistory",		'f', "fs",		&sdNetManager::Script_LoadMessageHistory );
	ALLOC_FUNC( "unloadMessageHistory",		'f', "fs",		&sdNetManager::Script_UnloadMessageHistory );
	ALLOC_FUNC( "addToMessageHistory",		'f', "fssw",	&sdNetManager::Script_AddToMessageHistory );
	ALLOC_FUNC( "getUserNamesForKey",		'f', "s",		&sdNetManager::Script_GetUserNamesForKey );
	ALLOC_FUNC( "getPlayerCount",			'f', "f",		&sdNetManager::Script_GetPlayerCount );
	ALLOC_FUNC( "chooseContextActionForFriend",	'f', "s",	&sdNetManager::Script_Friend_ChooseContextAction );
	ALLOC_FUNC( "numAvailableIMs",			'f', "s",		&sdNetManager::Script_Friend_NumAvailableIMs );
	ALLOC_FUNC( "deleteActiveMessage",		'v', "",		&sdNetManager::Script_DeleteActiveMessage );
	ALLOC_FUNC( "clearActiveMessage",		'v', "",		&sdNetManager::Script_ClearActiveMessage );
	ALLOC_FUNC( "queryServerInfo",			's', "ffss",	&sdNetManager::Script_QueryServerInfo );
	ALLOC_FUNC( "queryMapInfo",				's', "ffss",	&sdNetManager::Script_QueryMapInfo );
	ALLOC_FUNC( "queryGameType",			'w', "ff",		&sdNetManager::Script_QueryGameType );
	ALLOC_FUNC( "requestStats",				'f', "f",		&sdNetManager::Script_RequestStats );
	ALLOC_FUNC( "getStat",					'f', "s",		&sdNetManager::Script_GetStat );
	ALLOC_FUNC( "getPlayerAward",			'w', "fff",		&sdNetManager::Script_GetPlayerAward );
	ALLOC_FUNC( "queryXPStats",				's', "sf",		&sdNetManager::Script_QueryXPStats );
	ALLOC_FUNC( "queryXPTotals",			's', "f",		&sdNetManager::Script_QueryXPTotals );
	ALLOC_FUNC( "initTeams",				'f', "",		&sdNetManager::Script_Team_Init );
	ALLOC_FUNC( "createTeam",				'v', "s",		&sdNetManager::Script_Team_CreateTeam );
	ALLOC_FUNC( "proposeMembership",		'v', "sw",		&sdNetManager::Script_Team_ProposeMembership );
	ALLOC_FUNC( "acceptMembership",			'f', "s",		&sdNetManager::Script_Team_AcceptMembership );
	ALLOC_FUNC( "rejectMembership",			'f', "s",		&sdNetManager::Script_Team_RejectMembership );
	ALLOC_FUNC( "removeMember",				'v', "s",		&sdNetManager::Script_Team_RemoveMember );
	ALLOC_FUNC( "sendTeamMessage",			'v', "sw",		&sdNetManager::Script_Team_SendMessage );
	ALLOC_FUNC( "broadcastTeamMessage",		'v', "w",		&sdNetManager::Script_Team_BroadcastMessage );
	ALLOC_FUNC( "inviteMember",				'v', "s",		&sdNetManager::Script_Team_Invite );
	ALLOC_FUNC( "promoteMember",			'v', "s",		&sdNetManager::Script_Team_PromoteMember );
	ALLOC_FUNC( "demoteMember",				'v', "s",		&sdNetManager::Script_Team_DemoteMember );
	ALLOC_FUNC( "transferOwnership",		'v', "s",		&sdNetManager::Script_Team_TransferOwnership );
	ALLOC_FUNC( "disbandTeam",				'v', "",		&sdNetManager::Script_Team_DisbandTeam );
	ALLOC_FUNC( "leaveTeam",				'v', "s",		&sdNetManager::Script_Team_LeaveTeam );
	ALLOC_FUNC( "chooseTeamContextAction",	'f', "s",		&sdNetManager::Script_Team_ChooseContextAction );
	ALLOC_FUNC( "isTeamMember",				'f', "s",		&sdNetManager::Script_Team_IsMember );
	ALLOC_FUNC( "isPendingTeamMember",		'f', "s",		&sdNetManager::Script_Team_IsPendingMember );
	ALLOC_FUNC( "getTeamIMText",			'w', "s",		&sdNetManager::Script_Team_GetIMText );
	ALLOC_FUNC( "numAvailableTeamIMs",		'f', "s",		&sdNetManager::Script_Team_NumAvailableIMs );
	ALLOC_FUNC( "getMemberStatus",			'f', "s",		&sdNetManager::Script_Team_GetMemberStatus );
	ALLOC_FUNC( "isMemberOnServer",			'f', "s",		&sdNetManager::Script_IsMemberOnServer );
	ALLOC_FUNC( "followMemberToServer",		'f', "s",		&sdNetManager::Script_FollowMemberToServer );
	ALLOC_FUNC( "clearFilters",				'v', "",		&sdNetManager::Script_ClearFilters );
	ALLOC_FUNC( "applyNumericFilter",		'v', "fffff",	&sdNetManager::Script_ApplyNumericFilter );
	ALLOC_FUNC( "applyStringFilter",		'v', "sfffs",	&sdNetManager::Script_ApplyStringFilter );
	ALLOC_FUNC( "saveFilters",				'v', "s",		&sdNetManager::Script_SaveFilters );
	ALLOC_FUNC( "loadFilters",				'v', "s",		&sdNetManager::Script_LoadFilters );
	ALLOC_FUNC( "queryNumericFilterValue",	'f', "f",		&sdNetManager::Script_QueryNumericFilterValue );
	ALLOC_FUNC( "queryNumericFilterState",	'f', "ff",		&sdNetManager::Script_QueryNumericFilterState );
	ALLOC_FUNC( "queryStringFilterState",	'f', "ss",		&sdNetManager::Script_QueryStringFilterState );
	ALLOC_FUNC( "queryStringFilterValue",	's', "s",		&sdNetManager::Script_QueryStringFilterValue );
	ALLOC_FUNC( "joinSession",				'v', "",		&sdNetManager::Script_JoinSession );
	ALLOC_FUNC( "getMotdString",			'w', "",		&sdNetManager::Script_GetMotdString );
	ALLOC_FUNC( "getServerStatusString",	'w', "ff",		&sdNetManager::Script_GetServerStatusString );
	ALLOC_FUNC( "toggleServerFavoriteState",'v', "s",		&sdNetManager::Script_ToggleServerFavoriteState );
	ALLOC_FUNC( "getFriendServerIP",		's', "s",		&sdNetManager::Script_GetFriendServerIP );
	ALLOC_FUNC( "getMemberServerIP",		's', "s",		&sdNetManager::Script_GetMemberServerIP );
	ALLOC_FUNC( "getMessageTimeStamp",		'w', "",		&sdNetManager::Script_GetMessageTimeStamp );
	ALLOC_FUNC( "getServerInviteIP",		's', "",		&sdNetManager::Script_GetServerInviteIP );
	ALLOC_FUNC( "cancelActiveTask",			'v', "",		&sdNetManager::Script_CancelActiveTask );
	ALLOC_FUNC( "formatSessionInfo",		'w', "s",		&sdNetManager::Script_FormatSessionInfo );
}
#undef ALLOC_FUNC

void sdNetManager::ShutdownFunctions() {
	uiFunctions.DeleteContents();
}

sdNetManager::uiFunction_t* sdNetManager::FindFunction( const char* name ) {
	uiFunction_t** ptr;
	return uiFunctions.Get( name, &ptr ) ? *ptr : NULL;
}

sdUIFunctionInstance* sdNetManager::GetFunction( const char* name ) {
	uiFunction_t* function = FindFunction( name );
	if ( function == NULL ) {
		return NULL;
	}

	return new sdUITemplateFunctionInstance< sdNetManager, sdUITemplateFunctionInstance_Identifier >( this, function );
}

void sdNetManager::CreateServerList( sdUIList* list, findServerSource_e source, findServerMode_e mode, bool flagOffline ) {
	if ( flagOffline ) {
		for ( int i = 0; i < list->GetNumItems(); i++ ) {
			if ( list->GetItemDataInt( i, 0 ) == -1 ) {
				sdUIList::SetItemText( list, va( L"(%ls) %ls", offlineString->GetText(), list->GetItemText( i, 0, true ) ), i, 4 );
			}
		}
		return;
	}

	if ( source == FS_CURRENT ) {
		return;
	}

	list->SetItemGranularity( 1024 );
	list->BeginBatch();

	if ( lastServerUpdateIndex == 0 ) {
		if ( mode == FSM_NEW ) {
			hashedSessions.Clear();
			hashedSessions.SetGranularity( 1024 );
			sdUIList::ClearItems( list );
		} else if ( mode == FSM_REFRESH ) {
			for ( int i = 0; i < list->GetNumItems(); i++ ) {
				list->SetItemDataInt( -1, i, 0 );
			}
		}
	}

	if ( source != FS_LAN ) {
		lastServerUpdateIndex = 0;
		list->EndBatch();
		return;
	}

	int numSessions = networkSystem->ClientGetNumScannedServers();
	idStr address;

	if ( mode == FSM_NEW ) {
		for ( int i = lastServerUpdateIndex; i < numSessions; i++ ) {
			address = networkSystem->ClientGetScannedServerAddress( i );

			sessionIndices_t& info = hashedSessions[ address.c_str() ];
			info.sessionListIndex = i;
			info.uiListIndex = -1;

			if ( DoFiltering( i ) && SessionIsFiltered( i ) ) {
				continue;
			}

			int index = sdUIList::InsertItem( list, va( L"%hs", address.c_str() ), -1, BC_IP );
			info.uiListIndex = index;

			UpdateSession( *list, i, index );
			list->SetItemDataInt( i, index, 0, true );
		}
	} else if ( mode == FSM_REFRESH ) {
		for ( int i = lastServerUpdateIndex; i < numSessions; i++ ) {
			sessionHash_t::Iterator iter = hashedSessions.Find( networkSystem->ClientGetScannedServerAddress( i ) );
			if ( iter == hashedSessions.End() ) {
				continue;
			}

			iter->second.sessionListIndex = i;

			if ( iter->second.uiListIndex != -1 ) {
				UpdateSession( *list, i, iter->second.uiListIndex );
				list->SetItemDataInt( i, iter->second.uiListIndex, BC_IP, true );
			}
		}
	}

	lastServerUpdateIndex = numSessions;

	list->EndBatch();
}

void sdNetManager::GetGameType( const char* siRules, idWStr& type ) {
	if ( siRules[ 0 ] == '\0' ) {
		type = L"";
		return;
	}

	const idDeclEtqwStringMap* gameTypeNames = static_cast< const idDeclEtqwStringMap* >( declManager->FindType( DECL_ETQW_STRINGMAP, "game/rules/names", false ) );
	const char* gameTypeLoc = gameTypeNames != NULL ? gameTypeNames->dict.GetString( siRules, "" ) : "";

	if ( gameTypeLoc[ 0 ] != '\0' ) {
		type = UI_LocalizeText( gameTypeLoc );
	} else {
		type = va( L"%hs", siRules );
	}
}

const idDict* sdNetManager::GetMapInfo( int session ) {
	return UI_FindMapMetaData( networkSystem->ClientGetScannedServerInfo( session )->GetString( "si_map" ) );
}

int sdNetManager::GetSession( float fSource, int index ) const {
	ValidateSessionSource( fSource );

	if ( idMath::Ftoi( fSource ) != FS_LAN ) {
		return -1;
	}

	if ( index < 0 || index >= networkSystem->ClientGetNumScannedServers() ) {
		return -1;
	}

	return index;
}

void sdNetManager::UpdateSession( sdUIList& list, int session, int index ) {
	if ( index < 0 ) {
		return;
	}

	idStr address = networkSystem->ClientGetScannedServerAddress( session );
	const idDict& serverInfo = *networkSystem->ClientGetScannedServerInfo( session );
	const idDict* mapInfo = GetMapInfo( session );

	bool favorite = activeUser != -1 && users[ activeUser ].profile.GetBool( va( "favorite_%s", address.c_str() ), "0" );
	sdUIList::SetItemText( &list, favorite ? L"<material = 'favorite_set'>f" : L"<material = 'favorite_unset'>", index, BC_FAVORITE );

	sdUIList::SetItemText( &list, va( L"%hs", serverInfo.GetBool( "si_needPass", "0" ) ? "<material = 'password'>p" : "" ), index, BC_PASSWORD );

	sdUIList::SetItemText( &list, L"", index, BC_RANKED );

	idWStr tempWStr;
	const char* serverName = serverInfo.GetString( "si_name" );
	if ( serverName[ 0 ] == '\0' ) {
		tempWStr = va( L"(%ls) %hs", offlineString->GetText(), address.c_str() );
	} else {
		tempWStr = va( L"%hs", serverName );
		sdUIList::CleanUserInput( tempWStr );
	}

	const wchar_t* nameStr = tempWStr.c_str();
	do {
		if ( *nameStr == L'\0' ) {
			break;
		}

		if ( *( nameStr + 1 ) != L'\0' && *( nameStr + 2 ) != L'\0' && idWStr::IsColor( nameStr ) && ( *( nameStr + 2 ) == L' ' || *( nameStr + 2 ) == L'\t' ) ) {
			nameStr += 2;
			continue;
		}

		if ( *nameStr != L' ' && *nameStr != L'\t' ) {
			break;
		}
		nameStr++;
	} while ( true );

	sdUIList::SetItemText( &list, nameStr, index, BC_NAME );

	if ( mapInfo == NULL ) {
		idStr mapName = serverInfo.GetString( "si_map" );
		mapName.StripFileExtension();
		mapName.StripPath();
		tempWStr = va( L"%hs", mapName.c_str() );
	} else {
		tempWStr = va( L"%hs", mapInfo->GetString( "pretty_name", serverInfo.GetString( "si_map" ) ) );
		tempWStr.StripFileExtension();
	}
	sdUIList::CleanUserInput( tempWStr );
	sdUIList::SetItemText( &list, tempWStr.c_str(), index, BC_MAP );

	const char* fsGame = serverInfo.GetString( "fs_game" );

	if ( *fsGame == '\0' || idStr::Icmp( fsGame, BASE_GAMEDIR ) == 0 ) {
		const char* siRules = serverInfo.GetString( "si_rules" );
		GetGameType( siRules, tempWStr );

		const char* mat = list.GetUI()->GetMaterial( siRules );
		if ( *mat ) {
			sdUIList::SetItemText( &list, va( L"<material = '%hs'>", siRules ), index, BC_GAMETYPE_ICON );
		} else {
			sdUIList::SetItemText( &list, L"", index, BC_GAMETYPE_ICON );
		}
	} else {
		sdUIList::SetItemText( &list, L"<material = '_unknownGameType'>", index, BC_GAMETYPE_ICON );
		tempWStr = va( L"%hs", fsGame );
	}

	sdUIList::SetItemText( &list, tempWStr.c_str(), index, BC_GAMETYPE );

	sdUIList::SetItemText( &list, L"", index, BC_TIMELEFT );
	list.SetItemDataInt( 0, index, BC_TIMELEFT, true );

	int numClients = networkSystem->ClientGetScannedServerNumClients( session );
	sdUIList::SetItemText( &list, va( L"%d/%d", numClients, serverInfo.GetInt( "si_maxPlayers" ) ), index, BC_PLAYERS );
	list.SetItemDataInt( numClients, index, BC_PLAYERS, true );

	int ping = networkSystem->ClientGetScannedServerPing( session );
	list.SetItemDataInt( ping, index, BC_PING, true );
	sdUIList::SetItemText( &list, va( L"%d", ping ), index, BC_PING );
}

bool sdNetManager::DoFiltering( int session ) const {
	const char* address = networkSystem->ClientGetScannedServerAddress( session );
	for ( int i = 0; i < unfilteredSessions.Num(); i++ ) {
		if ( unfilteredSessions[ i ].Icmp( address ) == 0 ) {
			return false;
		}
	}
	return true;
}

bool sdNetManager::SessionIsFiltered( int session ) const {
	if ( numericFilters.Num() == 0 && stringFilters.Num() == 0 ) {
		return false;
	}

	const idDict& serverInfo = *networkSystem->ClientGetScannedServerInfo( session );
	int numClients = networkSystem->ClientGetScannedServerNumClients( session );

	bool visible = true;
	bool orFilters = false;
	bool orSet = false;

	for ( int i = 0; i < numericFilters.Num() && visible; i++ ) {
		const serverNumericFilter_t& filter = numericFilters[ i ];
		if ( filter.state == SFS_DONTCARE ) {
			continue;
		}

		if ( filter.type == SF_BOTS ) {
			continue;
		}

		float value = 0.0f;
		switch ( filter.type ) {
			case SF_PASSWORDED:
				value = serverInfo.GetBool( "si_needPass", "0" ) ? 1.0f : 0.0f;
				break;
			case SF_PUNKBUSTER:
				value = serverInfo.GetBool( "net_serverPunkbusterEnabled", "0" ) ? 1.0f : 0.0f;
				break;
			case SF_FRIENDLYFIRE:
				value = serverInfo.GetBool( "si_teamDamage", "0" ) ? 1.0f : 0.0f;
				break;
			case SF_AUTOBALANCE:
				value = serverInfo.GetBool( "si_teamForceBalance", "0" ) ? 1.0f : 0.0f;
				break;
			case SF_PURE:
				value = serverInfo.GetBool( "si_pure", "0" ) ? 1.0f : 0.0f;
				break;
			case SF_LATEJOIN:
				value = serverInfo.GetBool( "si_allowLateJoin", "0" ) ? 1.0f : 0.0f;
				break;
			case SF_EMPTY:
				value = ( numClients == 0 ) ? 1.0f : 0.0f;
				break;
			case SF_FULL:
				value = ( numClients == serverInfo.GetInt( "si_maxPlayers" ) ) ? 1.0f : 0.0f;
				break;
			case SF_PING:
				value = networkSystem->ClientGetScannedServerPing( session );
				break;
			case SF_FAVORITE:
				value = ( activeUser != -1 && users[ activeUser ].profile.GetBool( va( "favorite_%s", networkSystem->ClientGetScannedServerAddress( session ) ), "0" ) ) ? 1.0f : 0.0f;
				break;
			case SF_PLAYERCOUNT:
				value = numClients;
				break;
			case SF_MODS:
				value = ( serverInfo.GetString( "fs_game", "" )[ 0 ] != '\0' ) ? 1.0f : 0.0f;
				break;
		}

		bool result = false;
		switch ( filter.op ) {
			case SFO_EQUAL:
				result = idMath::Fabs( value - filter.value ) < idMath::FLT_EPSILON;
				break;
			case SFO_NOT_EQUAL:
				result = idMath::Fabs( value - filter.value ) >= idMath::FLT_EPSILON;
				break;
			case SFO_LESS:
				result = value < filter.value;
				break;
			case SFO_GREATER:
				result = value > filter.value;
				break;
		}

		if ( filter.state == SFS_SHOWONLY && !result ) {
			visible = false;
			break;
		}

		if ( filter.resultBin == SFR_OR ) {
			orFilters |= result;
			orSet = true;
		} else if ( result && filter.state == SFS_HIDE ) {
			visible = false;
			break;
		}
	}

	for ( int i = 0; i < stringFilters.Num() && visible; i++ ) {
		const serverStringFilter_t& filter = stringFilters[ i ];
		if ( filter.state == SFS_DONTCARE ) {
			continue;
		}

		idStr value = serverInfo.GetString( filter.cvar.c_str() );

		if ( filter.cvar.Icmp( "si_map" ) == 0 ) {
			const idDict* mapInfo = GetMapInfo( session );
			if ( mapInfo != NULL ) {
				value = mapInfo->GetString( "pretty_name", value.c_str() );
			}
		}
		value.RemoveColors();

		bool result = false;
		switch ( filter.op ) {
			case SFO_EQUAL:
				result = idStr::IcmpNoColor( value.c_str(), filter.value.c_str() ) == 0;
				break;
			case SFO_NOT_EQUAL:
				result = idStr::IcmpNoColor( value.c_str(), filter.value.c_str() ) != 0;
				break;
			case SFO_CONTAINS:
				result = idStr::FindText( value.c_str(), filter.value.c_str(), false ) != -1;
				break;
			case SFO_NOT_CONTAINS:
				result = idStr::FindText( value.c_str(), filter.value.c_str(), false ) == -1;
				break;
		}

		if ( filter.state == SFS_SHOWONLY && !result ) {
			visible = false;
			break;
		}
		if ( result && filter.state != SFS_HIDE && filter.resultBin == SFR_OR ) {
			orFilters |= result;
			orSet = true;
		} else if ( result && filter.state == SFS_HIDE ) {
			visible = false;
			break;
		}
	}

	if ( orSet ) {
		visible &= orFilters;
	}

	return !visible;
}

void sdNetManager::Script_Connect( sdUIFunctionStack& stack ) {
	stack.Push( 0.0f );
}

void sdNetManager::Script_ValidateUsername( sdUIFunctionStack& stack ) {
	idStr username;
	stack.Pop( username );

	if ( username.IsEmpty() ) {
		stack.Push( sdNetProperties::UV_EMPTY_NAME );
		return;
	}

	if ( FindUser( username.c_str() ) != -1 ) {
		stack.Push( sdNetProperties::UV_DUPLICATE_NAME );
		return;
	}

	for ( int i = 0; i < username.Length(); i++ ) {
		if ( username[ i ] == '.' || username[ i ] == '_' || username[ i ] == '-' ) {
			continue;
		}
		if ( username[ i ] >= 'a' && username[ i ] <= 'z' ) {
			continue;
		}
		if ( username[ i ] >= 'A' && username[ i ] <= 'Z' ) {
			continue;
		}
		if ( username[ i ] >= '0' && username[ i ] <= '9' ) {
			continue;
		}
		stack.Push( sdNetProperties::UV_INVALID_NAME );
		return;
	}

	stack.Push( sdNetProperties::UV_VALID );
}

void sdNetManager::Script_MakeRawUsername( sdUIFunctionStack& stack ) {
	idStr username;
	stack.Pop( username );

	MakeRawUsername( username.c_str(), username );

	stack.Push( username.c_str() );
}

void sdNetManager::Script_ValidateEmail( sdUIFunctionStack& stack ) {
	idStr email;
	idStr confirmEmail;

	stack.Pop( email );
	stack.Pop( confirmEmail );

	if ( email.IsEmpty() || confirmEmail.IsEmpty() ) {
		stack.Push( sdNetProperties::EV_EMPTY_MAIL );
		return;
	}

	if ( !IsValidEmailAddress( email.c_str() ) ) {
		stack.Push( sdNetProperties::EV_INVALID_MAIL );
		return;
	}

	if ( email.Cmp( confirmEmail.c_str() ) != 0 ) {
		stack.Push( sdNetProperties::EV_CONFIRM_MISMATCH );
		return;
	}

	stack.Push( sdNetProperties::EV_VALID );
}

void sdNetManager::Script_CreateUser( sdUIFunctionStack& stack ) {
	idStr username;
	stack.Pop( username );

	idStr rawUsername;
	MakeRawUsername( username.c_str(), rawUsername );
	if ( rawUsername.IsEmpty() || FindUser( rawUsername.c_str() ) != -1 ) {
		return;
	}

	localUser_t& user = users.Alloc();
	user.username = username;
	user.rawUsername = rawUsername;
	user.profile.Set( "ui_name", username );
	SaveUser( user );
}

void sdNetManager::Script_DeleteUser( sdUIFunctionStack& stack ) {
	idStr username;
	stack.Pop( username );

	int index = FindUser( username.c_str() );
	if ( index == -1 ) {
		return;
	}

	fileSystem->RemoveFile( va( "sdnet/%s.user", users[ index ].rawUsername.c_str() ) );
	users.RemoveIndex( index );
	if ( activeUser == index ) {
		activeUser = -1;
	} else if ( activeUser > index ) {
		activeUser--;
	}
}

void sdNetManager::Script_ActivateUser( sdUIFunctionStack& stack ) {
	idStr username;
	stack.Pop( username );
	username.ToLower();

	int index = FindUser( username.c_str() );
	if ( index != -1 ) {
		activeUser = index;
		const char* name = users[ index ].profile.GetString( "ui_name" );
		if ( name[ 0 ] != '\0' ) {
			cvarSystem->SetCVarString( "ui_name", name );
		}
	}
	stack.Push( index != -1 );
}

void sdNetManager::Script_DeactivateUser( sdUIFunctionStack& stack ) {
	if ( activeUser == -1 ) {
		gameLocal.Warning( "Script_DeactivateUser: no active user" );
		return;
	}

	users[ activeUser ].profile.Set( "ui_name", cvarSystem->GetCVarString( "ui_name" ) );
	SaveUser( users[ activeUser ] );
	activeUser = -1;
}

void sdNetManager::Script_SaveUser( sdUIFunctionStack& stack ) {
	if ( activeUser == -1 ) {
		gameLocal.Warning( "Script_SaveUser: no active user" );
		return;
	}

	users[ activeUser ].profile.Set( "ui_name", cvarSystem->GetCVarString( "ui_name" ) );
	SaveUser( users[ activeUser ] );
}

void sdNetManager::Script_SetDefaultUser( sdUIFunctionStack& stack ) {
	idStr username;
	stack.Pop( username );

	int value;
	stack.Pop( value );

	bool set = false;
	for ( int i = 0; i < users.Num(); i++ ) {
		if ( !idStr::Cmp( username, users[ i ].rawUsername ) ) {
			set = true;
			users[ i ].profile.SetBool( "default", value != 0 );
			SaveUser( users[ i ] );
			break;
		}
	}

	if ( set ) {
		for ( int i = 0; i < users.Num(); i++ ) {
			if ( !idStr::Cmp( username, users[ i ].rawUsername ) ) {
				continue;
			}
			users[ i ].profile.SetBool( "default", false );
			SaveUser( users[ i ] );
		}
	}
}

void sdNetManager::Script_CreateAccount( sdUIFunctionStack& stack ) {
	idStr username, password, keyCode;
	stack.Pop( username );
	stack.Pop( password );
	stack.Pop( keyCode );

	if ( activeUser == -1 ) {
		gameLocal.Printf( "SDNet::CreateAccount : no active user\n" );
		stack.Push( 0.0f );
		return;
	}

	OnlineTaskFailed( "SDNet::CreateAccount" );
	stack.Push( 0.0f );
}

void sdNetManager::Script_DeleteAccount( sdUIFunctionStack& stack ) {
	idStr password;
	stack.Pop( password );

	if ( activeUser == -1 ) {
		return;
	}

	users[ activeUser ].accountPassword = password;
	OnlineTaskFailed( "SDNet::DeleteAccount" );
}

void sdNetManager::Script_HasAccount( sdUIFunctionStack& stack ) {
	if ( activeUser == -1 ) {
		stack.Push( 0.0f );
		return;
	}

	stack.Push( users[ activeUser ].accountUsername.IsEmpty() ? 0.0f : 1.0f );
}

void sdNetManager::Script_AccountSetUsername( sdUIFunctionStack& stack ) {
	idStr username;
	stack.Pop( username );

	if ( activeUser == -1 ) {
		return;
	}

	users[ activeUser ].accountUsername = username;
}

void sdNetManager::Script_AccountIsPasswordSet( sdUIFunctionStack& stack ) {
	if ( activeUser == -1 ) {
		stack.Push( 0.0f );
		return;
	}

	stack.Push( users[ activeUser ].accountPassword.IsEmpty() ? 0.0f : 1.0f );
}

void sdNetManager::Script_AccountSetPassword( sdUIFunctionStack& stack ) {
	idStr password;
	stack.Pop( password );

	if ( activeUser == -1 ) {
		return;
	}

	users[ activeUser ].accountPassword = password;
}

void sdNetManager::Script_AccountResetPassword( sdUIFunctionStack& stack ) {
	idStr key;
	stack.Pop( key );

	idStr password;
	stack.Pop( password );

	OnlineTaskFailed( "SDNet::AccountResetPassword" );
}

void sdNetManager::Script_AccountChangePassword( sdUIFunctionStack& stack ) {
	idStr password;
	idStr newPassword;

	stack.Pop( password );
	stack.Pop( newPassword );

	OnlineTaskFailed( "SDNet::AccountChangePassword" );
}

void sdNetManager::Script_SignIn( sdUIFunctionStack& stack ) {
	OnlineTaskFailed( "SDNet::SignIn" );
}

void sdNetManager::Script_SignOut( sdUIFunctionStack& stack ) {
	OnlineTaskFailed( "SDNet::SignOut" );
}

void sdNetManager::Script_GetProfileString( sdUIFunctionStack& stack ) {
	idStr key;
	stack.Pop( key );

	idStr defaultValue;
	stack.Pop( defaultValue );

	if ( activeUser == -1 ) {
		stack.Push( defaultValue.c_str() );
		return;
	}

	stack.Push( users[ activeUser ].profile.GetString( key.c_str(), defaultValue.c_str() ) );
}

void sdNetManager::Script_SetProfileString( sdUIFunctionStack& stack ) {
	idStr key, value;
	stack.Pop( key );
	stack.Pop( value );

	if ( activeUser == -1 ) {
		return;
	}

	users[ activeUser ].profile.Set( key.c_str(), value.c_str() );
	SaveUser( users[ activeUser ] );
}

void sdNetManager::Script_AssureProfileExists( sdUIFunctionStack& stack ) {
	OnlineTaskFailed( "SDNet::AssureProfileExists" );
}

void sdNetManager::Script_StoreProfile( sdUIFunctionStack& stack ) {
	OnlineTaskFailed( "SDNet::StoreProfile" );
}

void sdNetManager::Script_RestoreProfile( sdUIFunctionStack& stack ) {
	OnlineTaskFailed( "SDNet::RestoreProfile" );
}

void sdNetManager::Script_ValidateProfile( sdUIFunctionStack& stack ) {
	stack.Push( true );
}

void sdNetManager::Script_FindServers( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	findServerSource_e source;
	if ( !sdIntToContinuousEnum< findServerSource_e >( iSource, FS_MIN, FS_MAX, source ) ) {
		gameLocal.Error( "FindServers: source '%i' out of range", iSource );
		stack.Push( false );
		return;
	}

	if ( source == FS_INTERNET ) {
		gameLocal.Warning( "FindServers: cannot search for internet servers while offline\n" );
		stack.Push( false );
		return;
	}

	if ( source == FS_CURRENT ) {
		stack.Push( false );
		return;
	}

	if ( source == FS_LAN ) {
		if ( findingLANServers ) {
			gameLocal.Printf( "SDNet::FindServers : Already scanning for servers\n" );
			stack.Push( false );
			return;
		}

		lastServerUpdateIndex = 0;
		networkSystem->ClientStartLANScan();
		findingLANServers = true;
		properties.SetNumAvailableLANServers( 0 );
		stack.Push( true );
		return;
	}

	lastServerUpdateIndex = 0;

	OnlineTaskFailed( "SDNet::FindServers" );
	stack.Push( false );
}

void sdNetManager::Script_UpdateHotServers( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	findServerSource_e source;
	if ( !sdIntToContinuousEnum< findServerSource_e >( iSource, FS_MIN, FS_MAX, source ) ) {
		gameLocal.Warning( "UpdateHotServers: invalid enum '%i'", iSource );
		return;
	}
}

void sdNetManager::Script_RefreshHotServers( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	idStr ignore;
	stack.Pop( ignore );

	properties.SetHotServersRefreshComplete( true );
	stack.Push( 0.0f );
}

void sdNetManager::Script_RefreshServer( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	int sessionIndex;
	stack.Pop( sessionIndex );

	idStr sessionStr;
	stack.Pop( sessionStr );

	if ( sessionStr.IsEmpty() ) {
		if ( GetSession( iSource, sessionIndex ) == -1 ) {
			stack.Push( 0.0f );
			return;
		}

		properties.SetServerRefreshComplete( true );
		stack.Push( 1.0f );
		return;
	}

	properties.SetServerRefreshComplete( false );

	OnlineTaskFailed( "SDNet::RefreshServer" );
	stack.Push( 0.0f );
}

void sdNetManager::Script_JoinServer( sdUIFunctionStack& stack ) {
	float fSource;
	stack.Pop( fSource );

	float sessionIndexFloat;
	stack.Pop( sessionIndexFloat );

	int session = GetSession( fSource, idMath::FtoiFast( sessionIndexFloat ) );
	if ( session != -1 ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "connect %s\n", networkSystem->ClientGetScannedServerAddress( session ) ) );
	}
}

void sdNetManager::Script_CheckKey( sdUIFunctionStack& stack ) {
	idStr keyCode;
	idStr checksum;

	stack.Pop( keyCode );
	stack.Pop( checksum );

	stack.Push( 0.0f );
}

void sdNetManager::Script_Friend_Init( sdUIFunctionStack& stack ) {
	gameLocal.Printf( "SDNet::FriendInit : failed (%d)\n", SDNET_NOT_CONNECTED );
}

void sdNetManager::Script_Friend_ProposeFriendShip( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	idWStr reason;
	stack.Pop( reason );

	OnlineTaskFailed( "SDNet::ProposeFriendship" );
}

void sdNetManager::Script_Friend_AcceptProposal( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	OnlineTaskFailed( "SDNet::AcceptProposal" );
}

void sdNetManager::Script_Friend_RejectProposal( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	OnlineTaskFailed( "SDNet::RejectProposal" );
}

void sdNetManager::Script_Friend_RemoveFriend( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	OnlineTaskFailed( "SDNet::RemoveFriend" );
}

void sdNetManager::Script_Friend_SetBlockedStatus( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	int status;
	stack.Pop( status );

	OnlineTaskFailed( "SDNet::SetBlockedStatus" );
}

void sdNetManager::Script_Friend_SendIM( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	idWStr message;
	stack.Pop( message );

	OnlineTaskFailed( "SDNet::SendMessage" );
}

void sdNetManager::Script_Friend_GetIMText( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	stack.Push( L"" );
}

void sdNetManager::Script_Friend_GetProposalText( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	stack.Push( L"" );
}

void sdNetManager::Script_Friend_InviteFriend( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	OnlineTaskFailed( "SDNet::InviteFriend" );
}

void sdNetManager::Script_Friend_ChooseContextAction( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( sdNetProperties::FCA_NONE );
}

void sdNetManager::Script_Friend_NumAvailableIMs( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( 0 );
}

void sdNetManager::Script_DeleteActiveMessage( sdUIFunctionStack& stack ) {
}

void sdNetManager::Script_IsFriend( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( 0.0f );
}

void sdNetManager::Script_IsPendingFriend( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( false );
}

void sdNetManager::Script_IsInvitedFriend( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( false );
}

void sdNetManager::Script_Friend_GetBlockedStatus( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( sdNetProperties::BS_NO_BLOCK );
}

void sdNetManager::Script_QueryServerInfo( sdUIFunctionStack& stack ) {
	float fSource;
	stack.Pop( fSource );

	float sessionIndexFloat;
	stack.Pop( sessionIndexFloat );

	idStr key;
	stack.Pop( key );

	idStr defaultValue;
	stack.Pop( defaultValue );

	if ( fSource == FS_CURRENT ) {
		if ( key.Icmp( "_address" ) == 0 ) {
			stack.Push( defaultValue );
			return;
		}
		if ( key.Icmp( "_ranked" ) == 0 ) {
			stack.Push( "0" );
			return;
		}
		if ( key.Icmp( "_repeater" ) == 0 ) {
			stack.Push( uiGame.serverIsRepeater ? "1" : "0" );
			return;
		}
		if ( key.Icmp( "_time" ) == 0 ) {
			if ( Etqw_GetRules() != NULL ) {
				stack.Push( UI_MS2HMS( Etqw_GetRules()->GetGameTime() ) );
				return;
			}
		}
		stack.Push( gameLocal.serverInfo.GetString( key.c_str(), defaultValue.c_str() ) );
		return;
	}

	int session = GetSession( fSource, idMath::FtoiFast( sessionIndexFloat ) );

	if ( session == -1 ) {
		stack.Push( defaultValue.c_str() );
		return;
	}

	if ( key.Icmp( "_ranked" ) == 0 ) {
		stack.Push( "0" );
		return;
	}

	if ( key.Icmp( "_repeater" ) == 0 ) {
		stack.Push( "0" );
		return;
	}

	if ( key.Icmp( "_address" ) == 0 ) {
		stack.Push( networkSystem->ClientGetScannedServerAddress( session ) );
		return;
	}

	stack.Push( networkSystem->ClientGetScannedServerInfo( session )->GetString( key.c_str(), defaultValue.c_str() ) );
}

void sdNetManager::Script_QueryMapInfo( sdUIFunctionStack& stack ) {
	float fSource;
	stack.Pop( fSource );

	float sessionIndexFloat;
	stack.Pop( sessionIndexFloat );

	idStr key;
	stack.Pop( key );

	idStr defaultValue;
	stack.Pop( defaultValue );

	int session = GetSession( fSource, idMath::FtoiFast( sessionIndexFloat ) );

	if ( session == -1 ) {
		stack.Push( defaultValue.c_str() );
		return;
	}

	const idDict* mapInfo = GetMapInfo( session );

	if ( mapInfo == NULL ) {
		stack.Push( defaultValue.c_str() );
		return;
	}

	stack.Push( mapInfo->GetString( key.c_str(), defaultValue.c_str() ) );
}

void sdNetManager::Script_QueryGameType( sdUIFunctionStack& stack ) {
	float fSource;
	stack.Pop( fSource );

	float sessionIndexFloat;
	stack.Pop( sessionIndexFloat );

	int session = GetSession( fSource, idMath::FtoiFast( sessionIndexFloat ) );
	if ( session == -1 ) {
		stack.Push( L"" );
		return;
	}

	idWStr gameType;
	GetGameType( networkSystem->ClientGetScannedServerInfo( session )->GetString( "si_rules" ), gameType );

	stack.Push( gameType.c_str() );
}

void sdNetManager::Script_RequestStats( sdUIFunctionStack& stack ) {
	bool globalOnly;
	stack.Pop( globalOnly );

	stack.Push( false );
}

void sdNetManager::Script_GetStat( sdUIFunctionStack& stack ) {
	idStr key;
	stack.Pop( key );

	stack.Push( 0.0f );
}

void sdNetManager::Script_GetPlayerAward( sdUIFunctionStack& stack ) {
	int iReward;
	stack.Pop( iReward );

	int iStat;
	stack.Pop( iStat );

	bool self;
	stack.Pop( self );

	const idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL && self ) {
		stack.Push( L"" );
		return;
	}

	idStr name;
	float value;
	float localValue;
	idStr rankMaterial;
	idStr team;
	playerReward_e reward;
	if ( !sdIntToContinuousEnum< playerReward_e >( iReward, PR_MIN, PR_MAX, reward ) || !Etqw_EndGameStatAward( iReward, localPlayer != NULL ? localPlayer->entityNumber : -1, name, value, localValue, rankMaterial, team ) ) {
		stack.Push( L"" );
		return;
	}

	if ( name.IsEmpty() ) {
		stack.Push( L"" );
		return;
	}

	playerStat_e stat;
	if ( sdIntToContinuousEnum< playerStat_e >( iStat, PS_MIN, PS_MAX, stat ) ) {
		switch ( stat ) {
			case PS_NAME:
				stack.Push( va( L"%hs", name.c_str() ) );
				break;
			case PS_XP:
				if ( iReward == PR_LEAST_XP ) {
					stack.Push( L"" );
				} else {
					float shown = self ? localValue : value;
					if ( self && shown < 0.0f ) {
						stack.Push( L"" );
					}
					if ( shown >= 1000.0f ) {
						idWStrList parms;
						parms.Alloc() = va( L"%.1f", ( shown / 1000.0f ) );
						idWStr result = UI_LocalizeText( "guis/mainmenu/kilo", parms );
						if ( iReward == PR_ACCURACY_HIGH ) {
							result += L"%";
						}
						stack.Push( result.c_str() );
					} else {
						if ( iReward == PR_ACCURACY_HIGH ) {
							stack.Push( va( L"%i%%", idMath::Ftoi( shown ) ) );
						} else {
							stack.Push( va( L"%i", idMath::Ftoi( shown ) ) );
						}
					}
				}
				break;
			case PS_RANK:
				if ( !rankMaterial.IsEmpty() ) {
					stack.Push( va( L"%hs", rankMaterial.c_str() ) );
				} else {
					stack.Push( L"_default" );
				}
				break;
			case PS_TEAM:
				stack.Push( va( L"%hs", team.c_str() ) );
				break;
			default:
				break;
		}
	} else {
		stack.Push( L"" );
	}
}

void sdNetManager::Script_QueryXPStats( sdUIFunctionStack& stack ) {
	idStr profKey;
	stack.Pop( profKey );

	bool total;
	stack.Pop( total );

	if ( profKey.IsEmpty() ) {
		gameLocal.Warning( "sdNetManager::Script_QueryXPStats: empty proficiency key" );
		stack.Push( "" );
		return;
	}

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer != NULL ) {
		int index = Etqw_ProficiencyTypeIndex( profKey.c_str() );
		float xp;
		if ( index == -1 ) {
			xp = 0.f;
		} else {
			if ( total ) {
				xp = Etqw_ProficiencyPoints( localPlayer->entityNumber, index );
			} else {
				xp = Etqw_ProficiencyPoints( localPlayer->entityNumber, index ) - Etqw_ProficiencyBasePoints( localPlayer->entityNumber, index );
			}
		}

		stack.Push( va( "%i", idMath::Ftoi( xp ) ) );
		return;
	}
	stack.Push( "" );
}

void sdNetManager::Script_QueryXPTotals( sdUIFunctionStack& stack ) {
	bool total;
	stack.Pop( total );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer != NULL ) {
		float sum = 0;
		for ( int i = 0; i < Etqw_ProficiencyNumTypes(); i++ ) {
			if ( total ) {
				sum += Etqw_ProficiencyPoints( localPlayer->entityNumber, i );
			} else {
				sum += Etqw_ProficiencyPoints( localPlayer->entityNumber, i ) - Etqw_ProficiencyBasePoints( localPlayer->entityNumber, i );
			}
		}

		stack.Push( va( "%i", idMath::Ftoi( sum ) ) );
		return;
	}
	stack.Push( "" );
}

void sdNetManager::Script_Team_Init( sdUIFunctionStack& stack ) {
	gameLocal.Printf( "SDNet::TeamInit : failed (%d)\n", SDNET_NOT_CONNECTED );
}

void sdNetManager::Script_Team_CreateTeam( sdUIFunctionStack& stack ) {
	idStr teamName;
	stack.Pop( teamName );

	OnlineTaskFailed( "SDNet::TeamCreate" );
}

void sdNetManager::Script_Team_ProposeMembership( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	idWStr reason;
	stack.Pop( reason );

	OnlineTaskFailed( "SDNet::TeamProposeMembership" );
}

void sdNetManager::Script_Team_AcceptMembership( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	gameLocal.Printf( "SDNet::TeamAcceptMembership : couldn't find '%s'\n", userName.c_str() );
	stack.Push( false );
}

void sdNetManager::Script_Team_RejectMembership( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	gameLocal.Printf( "SDNet::TeamRejectMembership : couldn't find '%s'\n", userName.c_str() );
	stack.Push( 0 );
}

void sdNetManager::Script_Team_RemoveMember( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	OnlineTaskFailed( "SDNet::TeamRemoveMember" );
}

void sdNetManager::Script_Team_SendMessage( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	idWStr text;
	stack.Pop( text );

	OnlineTaskFailed( "SDNet::TeamSendMessage" );
}

void sdNetManager::Script_Team_BroadcastMessage( sdUIFunctionStack& stack ) {
	idWStr text;
	stack.Pop( text );

	OnlineTaskFailed( "SDNet::TeamBroadcastMessage" );
}

void sdNetManager::Script_Team_Invite( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	OnlineTaskFailed( "SDNet::TeamInvite" );
}

void sdNetManager::Script_Team_PromoteMember( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	OnlineTaskFailed( "SDNet::TeamPromoteMember" );
}

void sdNetManager::Script_Team_DemoteMember( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	OnlineTaskFailed( "SDNet::TeamDemoteMember" );
}

void sdNetManager::Script_Team_TransferOwnership( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	OnlineTaskFailed( "SDNet::TeamTransferOwnership" );
}

void sdNetManager::Script_Team_DisbandTeam( sdUIFunctionStack& stack ) {
	OnlineTaskFailed( "SDNet::TeamDisbandTeam" );
}

void sdNetManager::Script_Team_LeaveTeam( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	OnlineTaskFailed( "SDNet::TeamLeaveTeam" );
}

void sdNetManager::Script_ApplyNumericFilter( sdUIFunctionStack& stack ) {
	float type;
	stack.Pop( type );

	float state;
	stack.Pop( state );

	float op;
	stack.Pop( op );

	float bin;
	stack.Pop( bin );

	bool success = true;

	serverNumericFilter_t& filter = *numericFilters.Alloc();
	success &= sdFloatToContinuousEnum< serverFilter_e >( type, SF_MIN, SF_MAX, filter.type );
	success &= sdFloatToContinuousEnum< serverFilterState_e >( state, SFS_MIN, SFS_MAX, filter.state );
	success &= sdFloatToContinuousEnum< serverFilterOp_e >( op, SFO_MIN, SFO_MAX, filter.op );
	success &= sdFloatToContinuousEnum< serverFilterResult_e >( bin, SFR_MIN, SFR_MAX, filter.resultBin );
	stack.Pop( filter.value );

	if ( !success ) {
		gameLocal.Warning( "ApplyNumericFilter: invalid enum, filter not applied" );
		numericFilters.RemoveIndex( numericFilters.Num() - 1 );
	}
}

void sdNetManager::Script_ApplyStringFilter( sdUIFunctionStack& stack ) {
	idStr cvar;
	stack.Pop( cvar );

	float state;
	stack.Pop( state );

	float op;
	stack.Pop( op );

	float bin;
	stack.Pop( bin );

	bool success = true;

	serverStringFilter_t& filter = *stringFilters.Alloc();
	success &= sdFloatToContinuousEnum< serverFilterState_e >( state, SFS_MIN, SFS_MAX, filter.state );
	success &= sdFloatToContinuousEnum< serverFilterOp_e >( op, SFO_MIN, SFO_MAX, filter.op );
	success &= sdFloatToContinuousEnum< serverFilterResult_e >( bin, SFR_MIN, SFR_MAX, filter.resultBin );
	filter.cvar = cvar;
	stack.Pop( filter.value );

	if ( !success ) {
		gameLocal.Warning( "ApplyStringFilter: invalid enum, filter not applied" );
		stringFilters.RemoveIndex( stringFilters.Num() - 1 );
	}
}

void sdNetManager::Script_ClearFilters( sdUIFunctionStack& stack ) {
	numericFilters.Clear();
	stringFilters.Clear();
}

void sdNetManager::Script_SaveFilters( sdUIFunctionStack& stack ) {
	idStr prefix;
	stack.Pop( prefix );

	if ( activeUser == -1 ) {
		gameLocal.Warning( "Script_SaveUser: no active user" );
		return;
	}

	idDict& dict = users[ activeUser ].profile;

	idStr temp;
	for ( int i = 0; i < numericFilters.Num(); i++ ) {
		const serverNumericFilter_t& filter = numericFilters[ i ];
		temp = va( "%i %i %i %i %f", filter.type, filter.op, filter.state, filter.resultBin, filter.value );
		dict.Set( va( "filter_%s_numeric_%i", prefix.c_str(), i ), temp.c_str() );
	}

	for ( int i = 0; i < stringFilters.Num(); i++ ) {
		const serverStringFilter_t& filter = stringFilters[ i ];
		idStr buffer = filter.value.Left( 64 );
		temp = va( "%s %i %i %i %s", filter.cvar.c_str(), filter.op, filter.state, filter.resultBin, buffer.c_str() );
		dict.Set( va( "filter_%s_string_%i", prefix.c_str(), i ), temp.c_str() );
	}
}

void sdNetManager::Script_LoadFilters( sdUIFunctionStack& stack ) {
	idStr prefix;
	stack.Pop( prefix );

	if ( activeUser == -1 ) {
		gameLocal.Warning( "Script_SaveUser: no active user" );
		return;
	}

	numericFilters.Clear();
	stringFilters.Clear();

	idDict& dict = users[ activeUser ].profile;
	idToken token;

	int i = 0;
	const idKeyValue* kv = dict.MatchPrefix( va( "filter_%s_numeric_%i", prefix.c_str(), i ) );
	while ( kv != NULL ) {
		serverNumericFilter_t& filter = *numericFilters.Alloc();
		idLexer src( kv->GetValue().c_str(), kv->GetValue().Length(), "Script_LoadFilters", LEXFL_NOERRORS | LEXFL_ALLOWMULTICHARLITERALS );

		bool success = true;
		if ( src.ExpectTokenType( TT_NUMBER, TT_INTEGER, &token ) ) {
			success &= sdFloatToContinuousEnum< serverFilter_e >( token.GetIntValue(), SF_MIN, SF_MAX, filter.type );
		} else {
			success = false;
		}

		if ( success && src.ExpectTokenType( TT_NUMBER, TT_INTEGER, &token ) ) {
			success &= sdFloatToContinuousEnum< serverFilterOp_e >( token.GetIntValue(), SFO_MIN, SFO_MAX, filter.op );
		} else {
			success = false;
		}

		if ( success && src.ExpectTokenType( TT_NUMBER, TT_INTEGER, &token ) ) {
			success &= sdFloatToContinuousEnum< serverFilterState_e >( token.GetIntValue(), SFS_MIN, SFS_MAX, filter.state );
		} else {
			success = false;
		}

		if ( success && src.ExpectTokenType( TT_NUMBER, TT_INTEGER, &token ) ) {
			success &= sdFloatToContinuousEnum< serverFilterResult_e >( token.GetIntValue(), SFR_MIN, SFR_MAX, filter.resultBin );
		} else {
			success = false;
		}

		if ( success && src.ExpectTokenType( TT_NUMBER, TT_FLOAT, &token ) ) {
			filter.value = token.GetFloatValue();
		} else {
			success = false;
		}

		if ( !success ) {
			gameLocal.Warning( "LoadFilters: Invalid filter stream for '%s'", kv->GetKey().c_str() );
			numericFilters.RemoveIndex( numericFilters.Num() - 1 );
		}

		i++;
		kv = dict.MatchPrefix( va( "filter_%s_numeric_%i", prefix.c_str(), i ) );
	}

	i = 0;
	kv = dict.MatchPrefix( va( "filter_%s_string_%i", prefix.c_str(), i ) );
	while ( kv != NULL ) {
		serverStringFilter_t& filter = *stringFilters.Alloc();
		idLexer src( kv->GetValue().c_str(), kv->GetValue().Length(), "Script_LoadFilters", LEXFL_NOERRORS );

		bool success = true;
		if ( src.ExpectTokenType( TT_NAME, 0, &token ) ) {
			filter.cvar = token;
		}

		if ( success && src.ExpectTokenType( TT_NUMBER, TT_INTEGER, &token ) ) {
			success &= sdFloatToContinuousEnum< serverFilterOp_e >( token.GetIntValue(), SFO_MIN, SFO_MAX, filter.op );
		}

		if ( success && src.ExpectTokenType( TT_NUMBER, TT_INTEGER, &token ) ) {
			success &= sdFloatToContinuousEnum< serverFilterState_e >( token.GetIntValue(), SFS_MIN, SFS_MAX, filter.state );
		}

		if ( success && src.ExpectTokenType( TT_NUMBER, TT_INTEGER, &token ) ) {
			success &= sdFloatToContinuousEnum< serverFilterResult_e >( token.GetIntValue(), SFR_MIN, SFR_MAX, filter.resultBin );
		}

		if ( success ) {
			src.ParseRestOfLine( filter.value );
		}

		if ( !success ) {
			gameLocal.Warning( "LoadFilters: Invalid filter stream for '%s'", kv->GetKey().c_str() );
			stringFilters.RemoveIndex( stringFilters.Num() - 1 );
		}

		i++;
		kv = dict.MatchPrefix( va( "filter_%s_string_%i", prefix.c_str(), i ) );
	}
}

void sdNetManager::Script_QueryNumericFilterValue( sdUIFunctionStack& stack ) {
	float fType;
	stack.Pop( fType );

	serverFilter_e type = SF_MIN;
	if ( sdFloatToContinuousEnum< serverFilter_e >( fType, SF_MIN, SF_MAX, type ) ) {
		for ( int i = 0; i < numericFilters.Num(); i++ ) {
			const serverNumericFilter_t& filter = numericFilters[ i ];
			if ( filter.type == type ) {
				stack.Push( filter.value );
				return;
			}
		}
	}
	stack.Push( 0.0f );
}

void sdNetManager::Script_QueryNumericFilterState( sdUIFunctionStack& stack ) {
	float fType;
	stack.Pop( fType );

	float value;
	stack.Pop( value );

	serverFilter_e type = SF_MIN;
	if ( sdFloatToContinuousEnum< serverFilter_e >( fType, SF_MIN, SF_MAX, type ) ) {
		for ( int i = 0; i < numericFilters.Num(); i++ ) {
			const serverNumericFilter_t& filter = numericFilters[ i ];
			if ( filter.type == type ) {
				stack.Push( filter.state );
				return;
			}
		}
	}
	stack.Push( SFS_DONTCARE );
}

void sdNetManager::Script_QueryStringFilterState( sdUIFunctionStack& stack ) {
	idStr cvar;
	stack.Pop( cvar );

	idStr value;
	stack.Pop( value );

	bool testValue = !value.IsEmpty();

	for ( int i = 0; i < stringFilters.Num(); i++ ) {
		const serverStringFilter_t& filter = stringFilters[ i ];
		if ( filter.cvar.Icmp( cvar.c_str() ) == 0 && ( !testValue || filter.value.Icmp( value ) == 0 ) ) {
			stack.Push( filter.state );
			return;
		}
	}
	stack.Push( SFS_DONTCARE );
}

void sdNetManager::Script_QueryStringFilterValue( sdUIFunctionStack& stack ) {
	idStr cvar;
	stack.Pop( cvar );

	for ( int i = 0; i < stringFilters.Num(); i++ ) {
		const serverStringFilter_t& filter = stringFilters[ i ];
		if ( filter.cvar.Icmp( cvar.c_str() ) == 0 ) {
			stack.Push( filter.value.c_str() );
			return;
		}
	}
	stack.Push( "" );
}

void sdNetManager::Script_Team_ChooseContextAction( sdUIFunctionStack& stack ) {
	idStr memberName;
	stack.Pop( memberName );

	stack.Push( sdNetProperties::TCA_NONE );
}

void sdNetManager::Script_Team_IsMember( sdUIFunctionStack& stack ) {
	idStr memberName;
	stack.Pop( memberName );

	stack.Push( 0.0f );
}

void sdNetManager::Script_Team_IsPendingMember( sdUIFunctionStack& stack ) {
	idStr memberName;
	stack.Pop( memberName );

	stack.Push( 0.0f );
}

void sdNetManager::Script_Team_GetIMText( sdUIFunctionStack& stack ) {
	idStr userName;
	stack.Pop( userName );

	stack.Push( L"" );
}

void sdNetManager::Script_JoinSession( sdUIFunctionStack& stack ) {
}

void sdNetManager::Script_IsFriendOnServer( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( false );
}

void sdNetManager::Script_FollowFriendToServer( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( false );
}

void sdNetManager::Script_IsMemberOnServer( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( false );
}

void sdNetManager::Script_FollowMemberToServer( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( false );
}

void sdNetManager::Script_IsSelfOnServer( sdUIFunctionStack& stack ) {
	if ( activeUser == -1 ) {
		stack.Push( false );
		return;
	}

	const char* server = users[ activeUser ].profile.GetString( "currentServer", "0.0.0.0:0" );
	stack.Push( idStr::Cmp( server, "0.0.0.0:0" ) != 0 );
}

void sdNetManager::Script_GetMotdString( sdUIFunctionStack& stack ) {
	stack.Push( L"" );
}

void sdNetManager::Script_RefreshCurrentServers( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	findServerSource_e source;
	if ( !sdIntToContinuousEnum< findServerSource_e >( iSource, FS_MIN, FS_MAX, source ) ) {
		gameLocal.Error( "RefreshCurrentServers: source '%i' out of range", iSource );
		stack.Push( false );
		return;
	}

	StopFindingServers( source );

	if ( source == FS_CURRENT ) {
		stack.Push( false );
		return;
	}

	lastServerUpdateIndex = 0;

	if ( source == FS_LAN ) {
		networkSystem->ClientStartLANScan();
		findingLANServers = true;
		properties.SetNumAvailableLANServers( 0 );
		stack.Push( true );
		return;
	}

	OnlineTaskFailed( "SDNet::RefreshCurrentServers" );
	stack.Push( false );
}

void sdNetManager::StopFindingServers( findServerSource_e source ) {
	if ( source == FS_LAN ) {
		findingLANServers = false;
	}
	lastServerUpdateIndex = 0;
}

void sdNetManager::Script_StopFindingServers( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	findServerSource_e source = static_cast< findServerSource_e >( iSource );
	if ( !sdIntToContinuousEnum< findServerSource_e >( iSource, FS_MIN, FS_MAX, source ) ) {
		gameLocal.Error( "StopFindingServers: source '%i' out of range", iSource );
		return;
	}

	StopFindingServers( source );
}

void sdNetManager::Script_ToggleServerFavoriteState( sdUIFunctionStack& stack ) {
	idStr sessionName;
	stack.Pop( sessionName );

	if ( activeUser == -1 ) {
		return;
	}

	localUser_t& user = users[ activeUser ];

	idStr key = va( "favorite_%s", sessionName.c_str() );
	bool set = user.profile.GetBool( key.c_str(), "0" );
	set = !set;

	if ( !set ) {
		user.profile.Delete( key.c_str() );
		common->DPrintf( "Removed '%s' as a favorite\n", sessionName.c_str() ) ;
	} else {
		common->DPrintf( "Added '%s' as a favorite\n", sessionName.c_str() ) ;
		user.profile.SetBool( key.c_str(), true );
	}

	SaveUser( user );
}

void sdNetManager::UpdateServer( sdUIList& list, const char* sessionName, findServerSource_e source ) {
	if ( source != FS_LAN || findingLANServers ) {
		return;
	}

	sessionHash_t::Iterator iter = hashedSessions.Find( sessionName );
	if ( iter == hashedSessions.End() ) {
		return;
	}

	UpdateSession( list, iter->second.sessionListIndex, iter->second.uiListIndex );
}

void sdNetManager::Script_Team_NumAvailableIMs( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( 0 );
}

void sdNetManager::Script_Team_GetMemberStatus( sdUIFunctionStack& stack ) {
	idStr memberName;
	stack.Pop( memberName );

	stack.Push( sdNetProperties::MS_MEMBER );
}

void sdNetManager::Script_GetPlayerCount( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	findServerSource_e source;
	if ( !sdIntToContinuousEnum< findServerSource_e >( iSource, FS_MIN, FS_MAX, source ) ) {
		gameLocal.Error( "GetPlayerCount: source '%i' out of range", iSource );
		stack.Push( false );
		return;
	}

	int count = 0;
	if ( source == FS_LAN ) {
		for ( int i = 0; i < networkSystem->ClientGetNumScannedServers(); i++ ) {
			count += networkSystem->ClientGetScannedServerNumClients( i );
		}
	}
	stack.Push( count );
}

void sdNetManager::Script_GetServerStatusString( sdUIFunctionStack& stack ) {
	float fSource;
	stack.Pop( fSource );

	float sessionIndexFloat;
	stack.Pop( sessionIndexFloat );

	ValidateSessionSource( fSource );
	stack.Push( L"" );
}

void sdNetManager::Script_GetFriendServerIP( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( "" );
}

void sdNetManager::Script_GetMemberServerIP( sdUIFunctionStack& stack ) {
	idStr friendName;
	stack.Pop( friendName );

	stack.Push( "" );
}

void sdNetManager::Script_GetMessageTimeStamp( sdUIFunctionStack& stack ) {
	stack.Push( L"" );
}

void sdNetManager::Script_ClearActiveMessage( sdUIFunctionStack& stack ) {
}

void sdNetManager::Script_GetServerInviteIP( sdUIFunctionStack& stack ) {
	stack.Push( "" );
}

void sdNetManager::Script_AddUnfilteredSession( sdUIFunctionStack& stack ) {
	idStr address;
	stack.Pop( address );

	if ( !address.IsEmpty() ) {
		unfilteredSessions.AddUnique( address );
	}
}

void sdNetManager::Script_ClearUnfilteredSessions( sdUIFunctionStack& stack ) {
	unfilteredSessions.SetNum( 0, false );
}

void sdNetManager::Script_FormatSessionInfo( sdUIFunctionStack& stack ) {
	idStr addr;
	stack.Pop( addr );

	idWStrList args( 1 );
	args.Append( va( L"%hs", addr.c_str() ) );
	stack.Push( UI_LocalizeText( "guis/mainmenu/serveroffline", args ).c_str() );
}

void sdNetManager::Script_CancelActiveTask( sdUIFunctionStack& stack ) {
}

void sdNetManager::Script_UnloadMessageHistory( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	idStr username;
	stack.Pop( username );

	stack.Push( false );
}

void sdNetManager::Script_LoadMessageHistory( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	idStr username;
	stack.Pop( username );

	stack.Push( false );
}

void sdNetManager::Script_AddToMessageHistory( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	idStr username;
	stack.Pop( username );

	idStr fromUser;
	stack.Pop( fromUser );

	idWStr message;
	stack.Pop( message );

	sdNetProperties::messageHistorySource_e source;
	if ( sdIntToContinuousEnum< sdNetProperties::messageHistorySource_e >( iSource, sdNetProperties::MHS_MIN, sdNetProperties::MHS_MAX, source ) ) {
		gameLocal.Warning( "Script_AddToMessageHistory: Could not find '%s'", username.c_str() );
	}

	stack.Push( false );
}

void sdNetManager::Script_GetUserNamesForKey( sdUIFunctionStack& stack ) {
	idStr key;
	stack.Pop( key );

	OnlineTaskFailed( "SDNet::GetUserNamesForKey" );
	stack.Push( false );
}

void sdNetManager::Script_GetNumInterestedInServer( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	idStr address;
	stack.Pop( address );

	findServerSource_e source;
	if ( !sdIntToContinuousEnum< findServerSource_e >( iSource, FS_MIN, FS_MAX, source ) ) {
		gameLocal.Error( "GetNumInterestedInServer: source '%i' out of range", iSource );
		stack.Push( 0.0f );
		return;
	}

	stack.Push( 0 );
}

void sdNetManager::Script_JoinBestServer( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	findServerSource_e source;
	if ( !sdIntToContinuousEnum< findServerSource_e >( iSource, FS_MIN, FS_MAX, source ) ) {
		gameLocal.Error( "JoinBestServer: source '%i' out of range", iSource );
		return;
	}
}

void sdNetManager::Script_GetNumHotServers( sdUIFunctionStack& stack ) {
	int iSource;
	stack.Pop( iSource );

	findServerSource_e source;
	if ( !sdIntToContinuousEnum< findServerSource_e >( iSource, FS_MIN, FS_MAX, source ) ) {
		gameLocal.Error( "JoinBestServer: source '%i' out of range", iSource );
		stack.Push( 0.0f );
		return;
	}

	if ( source == FS_LAN || source == FS_INTERNET || source == FS_HISTORY || source == FS_FAVORITES ) {
		stack.Push( MAX_HOT_SERVERS );
		return;
	}
	stack.Push( 0 );
}

sdNetManager& UI_GetSDNet( void ) {
	return sdnetLocal;
}

sdUserInterfaceScope& UI_SDNetScope( void ) {
	return sdnetLocal.GetProperties();
}

void UI_SDNetInit( void ) {
	sdnetLocal.Init();
}

void UI_SDNetShutdown( void ) {
	sdnetLocal.Shutdown();
}

void UI_SDNetRunFrame( void ) {
	sdnetLocal.RunFrame();
}

void UI_SDNetRegisterListEnumerators( void ) {
	sdNetProperties::RegisterListEnumerators();
}
