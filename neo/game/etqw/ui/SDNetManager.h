#ifndef __ETQW_UI_SDNETMANAGER_H__
#define __ETQW_UI_SDNETMANAGER_H__

#include "etqw/ui/SDNetProperties.h"

class sdNetManager {
public:
	typedef sdUITemplateFunction< sdNetManager > uiFunction_t;
	enum findServerSource_e {
		FS_MIN = -1,
		FS_LAN = 0,
		FS_INTERNET,
		FS_HISTORY,
		FS_FAVORITES,
		FS_LAN_REPEATER,
		FS_INTERNET_REPEATER,
		FS_CURRENT,
		FS_MAX
	};

	enum serverFilterState_e {
		SFS_MIN = -1,
		SFS_DONTCARE = 0,
		SFS_SHOWONLY,
		SFS_HIDE,
		SFS_MAX
	};

	enum serverFilter_e {
		SF_MIN = -1,
		SF_PASSWORDED = 0,
		SF_PUNKBUSTER,
		SF_FRIENDLYFIRE,
		SF_AUTOBALANCE,
		SF_EMPTY,
		SF_FULL,
		SF_PING,
		SF_BOTS,
		SF_PURE,
		SF_LATEJOIN,
		SF_FAVORITE,
		SF_RANKED,
		SF_FRIENDS,
		SF_PLAYERCOUNT,
		SF_MODS,
		SF_MAXBOTS,
		SF_MAX
	};

	enum findServerMode_e {
		FSM_MIN = -1,
		FSM_NEW = 0,
		FSM_REFRESH,
		FSM_MAX
	};

	enum serverFilterOp_e {
		SFO_MIN = -1,
		SFO_EQUAL = 0,
		SFO_NOT_EQUAL,
		SFO_LESS,
		SFO_GREATER,
		SFO_NOOP,
		SFO_CONTAINS,
		SFO_NOT_CONTAINS,
		SFO_MAX
	};

	enum serverFilterResult_e {
		SFR_MIN = -1,
		SFR_OR = 0,
		SFR_AND,
		SFR_MAX
	};

	enum playerStat_e {
		PS_MIN = -1,
		PS_NAME = 0,
		PS_RANK,
		PS_XP,
		PS_TEAM,
		PS_MAX
	};

	enum playerReward_e {
		PR_MIN = -1,
		PR_MOST_XP = 0,
		PR_LEAST_XP,
		PR_BEST_SOLDIER,
		PR_BEST_MEDIC,
		PR_BEST_ENGINEER,
		PR_BEST_FIELDOPS,
		PR_BEST_COVERTOPS,
		PR_BEST_LIGHTWEAPONS,
		PR_BEST_BATTLESENSE,
		PR_BEST_VEHICLE,
		PR_ACCURACY_HIGH,
		PR_MOST_OBJECTIVES,
		PR_PROFICIENCY,
		PR_MOST_KILLS,
		PR_MOST_DAMAGE,
		PR_MOST_TEAMKILLS,
		PR_MAX
	};

	enum browserColumn_e {
		BC_IP			= 0,
		BC_FAVORITE,
		BC_PASSWORD,
		BC_RANKED,
		BC_NAME,
		BC_MAP,
		BC_GAMETYPE_ICON,
		BC_GAMETYPE,
		BC_TIMELEFT,
		BC_PLAYERS,
		BC_PING,
	};

	struct serverNumericFilter_t {
		serverFilter_e			type;
		serverFilterState_e		state;
		serverFilterOp_e		op;
		serverFilterResult_e	resultBin;
		float					value;
	};

	struct serverStringFilter_t {
		idStr					value;
		idStr					cvar;
		serverFilterOp_e		op;
		serverFilterState_e 	state;
		serverFilterResult_e	resultBin;
	};

	struct localUser_t {
		idStr					username;
		idStr					rawUsername;
		idStr					accountUsername;
		idStr					accountPassword;
		idDict					profile;
	};

	static const int				MAX_HOT_SERVERS = 3;

									sdNetManager();
									~sdNetManager() {}

	void							Init();
	void							Shutdown();

	void							RunFrame();

	sdNetProperties&				GetProperties() { return properties; }
	sdUIFunctionInstance*			GetFunction( const char* name );

	const char*						GetName() const { return "sdnet"; }

	void							CreateServerList( sdUIList* list, findServerSource_e source, findServerMode_e mode, bool flagOffline );
	void							UpdateServer( sdUIList& list, const char* sessionName, findServerSource_e source );
	int								GetSession( float fSource, int index ) const;

	int								NumUsers() const { return users.Num(); }
	const localUser_t&				GetUser( int index ) const { return users[ index ]; }
	const localUser_t*				GetActiveUser() const { return activeUser >= 0 ? &users[ activeUser ] : NULL; }

	static void						MakeRawUsername( const char* username, idStr& rawUsername );
	static void						ValidateSessionSource( float fSource );

private:
	static void						InitFunctions();
	static void						ShutdownFunctions();
	static uiFunction_t*			FindFunction( const char* name );

	void							LoadUsers();
	bool							SaveUser( const localUser_t& user ) const;
	int								FindUser( const char* user ) const;
	void							OnlineTaskFailed( const char* taskName );

	void							UpdateSession( sdUIList& list, int session, int index );
	static void						GetGameType( const char* siRules, idWStr& type );
	static const idDict*			GetMapInfo( int session );
	bool							DoFiltering( int session ) const;
	bool							SessionIsFiltered( int session ) const;

	void							Script_Connect( sdUIFunctionStack& stack );

	void							Script_ValidateUsername( sdUIFunctionStack& stack );
	void							Script_MakeRawUsername( sdUIFunctionStack& stack );

	void							Script_ValidateEmail( sdUIFunctionStack& stack );

	void							Script_CreateUser( sdUIFunctionStack& stack );
	void							Script_DeleteUser( sdUIFunctionStack& stack );
	void							Script_ActivateUser( sdUIFunctionStack& stack );
	void							Script_DeactivateUser( sdUIFunctionStack& stack );
	void							Script_SaveUser( sdUIFunctionStack& stack );
	void							Script_SetDefaultUser( sdUIFunctionStack& stack );

	void							Script_CreateAccount( sdUIFunctionStack& stack );
	void							Script_DeleteAccount( sdUIFunctionStack& stack );
	void							Script_HasAccount( sdUIFunctionStack& stack );

	void							Script_AccountSetUsername( sdUIFunctionStack& stack );
	void							Script_AccountIsPasswordSet( sdUIFunctionStack& stack );
	void							Script_AccountSetPassword( sdUIFunctionStack& stack );
	void							Script_AccountChangePassword( sdUIFunctionStack& stack );
	void							Script_AccountResetPassword( sdUIFunctionStack& stack );

	void							Script_SignIn( sdUIFunctionStack& stack );
	void							Script_SignOut( sdUIFunctionStack& stack );

	void							Script_GetProfileString( sdUIFunctionStack& stack );
	void							Script_SetProfileString( sdUIFunctionStack& stack );
	void							Script_AssureProfileExists( sdUIFunctionStack& stack );
	void							Script_StoreProfile( sdUIFunctionStack& stack );
	void							Script_RestoreProfile( sdUIFunctionStack& stack );
	void							Script_ValidateProfile( sdUIFunctionStack& stack );

	void							Script_IsFriend( sdUIFunctionStack& stack );
	void							Script_IsPendingFriend( sdUIFunctionStack& stack );
	void							Script_IsInvitedFriend( sdUIFunctionStack& stack );
	void							Script_IsFriendOnServer( sdUIFunctionStack& stack );
	void							Script_FollowFriendToServer( sdUIFunctionStack& stack );
	void							Script_GetFriendServerIP( sdUIFunctionStack& stack );
	void							Script_IsSelfOnServer( sdUIFunctionStack& stack );
	void							Script_JoinBestServer( sdUIFunctionStack& stack );
	void							Script_GetNumHotServers( sdUIFunctionStack& stack );

	void							Script_FormatSessionInfo( sdUIFunctionStack& stack );

	void							Script_FindServers( sdUIFunctionStack& stack );
	void							Script_RefreshHotServers( sdUIFunctionStack& stack );
	void							Script_UpdateHotServers( sdUIFunctionStack& stack );
	void							Script_GetNumInterestedInServer( sdUIFunctionStack& stack );
	void							Script_RefreshServer( sdUIFunctionStack& stack );
	void							Script_RefreshCurrentServers( sdUIFunctionStack& stack );
	void							Script_StopFindingServers( sdUIFunctionStack& stack );
	void							Script_AddUnfilteredSession( sdUIFunctionStack& stack );
	void							Script_ClearUnfilteredSessions( sdUIFunctionStack& stack );
	void							Script_JoinServer( sdUIFunctionStack& stack );
	void							Script_QueryServerInfo( sdUIFunctionStack& stack );
	void							Script_QueryMapInfo( sdUIFunctionStack& stack );
	void							Script_QueryGameType( sdUIFunctionStack& stack );
	void							Script_QueryXPStats( sdUIFunctionStack& stack );
	void							Script_QueryXPTotals( sdUIFunctionStack& stack );

	void							Script_CheckKey( sdUIFunctionStack& stack );

	void							Script_Friend_Init( sdUIFunctionStack& stack );
	void							Script_Friend_ProposeFriendShip( sdUIFunctionStack& stack );
	void							Script_Friend_AcceptProposal( sdUIFunctionStack& stack );
	void							Script_Friend_RejectProposal( sdUIFunctionStack& stack );
	void							Script_Friend_RemoveFriend( sdUIFunctionStack& stack );
	void							Script_Friend_SetBlockedStatus( sdUIFunctionStack& stack );
	void							Script_Friend_GetBlockedStatus( sdUIFunctionStack& stack );
	void							Script_Friend_SendIM( sdUIFunctionStack& stack );
	void							Script_Friend_ChooseContextAction( sdUIFunctionStack& stack );
	void							Script_Friend_NumAvailableIMs( sdUIFunctionStack& stack );
	void							Script_DeleteActiveMessage( sdUIFunctionStack& stack );
	void							Script_Friend_GetIMText( sdUIFunctionStack& stack );
	void							Script_Friend_GetProposalText( sdUIFunctionStack& stack );
	void							Script_Friend_InviteFriend( sdUIFunctionStack& stack );
	void							Script_ClearActiveMessage( sdUIFunctionStack& stack );
	void							Script_GetServerInviteIP( sdUIFunctionStack& stack );

	void							Script_Team_Init( sdUIFunctionStack& stack );

	void							Script_Team_CreateTeam( sdUIFunctionStack& stack );
	void							Script_Team_ProposeMembership( sdUIFunctionStack& stack );
	void							Script_Team_AcceptMembership( sdUIFunctionStack& stack );
	void							Script_Team_RejectMembership( sdUIFunctionStack& stack );
	void							Script_Team_RemoveMember( sdUIFunctionStack& stack );
	void							Script_Team_SendMessage( sdUIFunctionStack& stack );
	void							Script_Team_BroadcastMessage( sdUIFunctionStack& stack );
	void							Script_Team_Invite( sdUIFunctionStack& stack );
	void							Script_Team_PromoteMember( sdUIFunctionStack& stack );
	void							Script_Team_DemoteMember( sdUIFunctionStack& stack );
	void							Script_Team_TransferOwnership( sdUIFunctionStack& stack );
	void							Script_Team_DisbandTeam( sdUIFunctionStack& stack );
	void							Script_Team_LeaveTeam( sdUIFunctionStack& stack );
	void							Script_Team_ChooseContextAction( sdUIFunctionStack& stack );
	void							Script_Team_IsMember( sdUIFunctionStack& stack );
	void							Script_Team_IsPendingMember( sdUIFunctionStack& stack );
	void							Script_Team_GetIMText ( sdUIFunctionStack& stack );
	void							Script_Team_NumAvailableIMs( sdUIFunctionStack& stack );
	void							Script_Team_GetMemberStatus( sdUIFunctionStack& stack );
	void							Script_IsMemberOnServer( sdUIFunctionStack& stack );
	void							Script_FollowMemberToServer( sdUIFunctionStack& stack );
	void							Script_GetMemberServerIP( sdUIFunctionStack& stack );

	void							Script_RequestStats( sdUIFunctionStack& stack );
	void							Script_GetStat( sdUIFunctionStack& stack );
	void							Script_GetPlayerAward( sdUIFunctionStack& stack );

	void							Script_ApplyNumericFilter( sdUIFunctionStack& stack );
	void							Script_ApplyStringFilter( sdUIFunctionStack& stack );

	void							Script_ClearFilters( sdUIFunctionStack& stack );

	void							Script_SaveFilters( sdUIFunctionStack& stack );
	void							Script_LoadFilters( sdUIFunctionStack& stack );

	void							Script_QueryNumericFilterValue( sdUIFunctionStack& stack );
	void							Script_QueryNumericFilterState( sdUIFunctionStack& stack );
	void							Script_QueryStringFilterState( sdUIFunctionStack& stack );
	void							Script_QueryStringFilterValue( sdUIFunctionStack& stack );
	void							Script_JoinSession( sdUIFunctionStack& stack );
	void							Script_GetMotdString( sdUIFunctionStack& stack );

	void							Script_GetPlayerCount( sdUIFunctionStack& stack );
	void							Script_GetServerStatusString( sdUIFunctionStack& stack );

	void							Script_ToggleServerFavoriteState( sdUIFunctionStack& stack );
	void							Script_GetMessageTimeStamp( sdUIFunctionStack& stack );
	void							Script_CancelActiveTask( sdUIFunctionStack& stack );

	void							Script_AddToMessageHistory( sdUIFunctionStack& stack );
	void							Script_LoadMessageHistory( sdUIFunctionStack& stack );
	void							Script_UnloadMessageHistory( sdUIFunctionStack& stack );
	void							Script_GetUserNamesForKey( sdUIFunctionStack& stack );

	void							StopFindingServers( findServerSource_e source );

private:
	static idHashMap< uiFunction_t* >	uiFunctions;

	sdNetProperties						properties;

	idList< localUser_t >				users;
	int									activeUser;

	const sdDeclLocStr*					offlineString;

	idStaticList< serverNumericFilter_t, 16 >	numericFilters;
	idStaticList< serverStringFilter_t, 8 >		stringFilters;

	int									lastServerUpdateIndex;

	bool								findingLANServers;

	struct sessionIndices_t {
		int								sessionListIndex;
		int								uiListIndex;
	};
	typedef sdHashMapGeneric< idStr, sessionIndices_t, sdHashCompareStrIcmp, sdHashGeneratorIHash > sessionHash_t;
	sessionHash_t						hashedSessions;

	idStrList							unfilteredSessions;
};

sdNetManager&			UI_GetSDNet( void );
sdUserInterfaceScope&	UI_SDNetScope( void );
void					UI_SDNetInit( void );
void					UI_SDNetShutdown( void );
void					UI_SDNetRunFrame( void );
void					UI_SDNetRegisterListEnumerators( void );

#endif
