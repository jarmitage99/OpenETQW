#ifndef __ETQW_UI_SDNETPROPERTIES_H__
#define __ETQW_UI_SDNETPROPERTIES_H__

#include "etqw/ui/UserInterfaceTypes.h"

class sdDeclLocStr;
class sdUIList;

enum sdNetErrorCode_e {
	SDNET_NO_ERROR = 0,
	SDNET_UNKNOWN_ERROR = 1,
	SDNET_BAD_PARAMETERS = 2,
	SDNET_CANCELLED = 3,
	SDNET_NOT_CONNECTED = 100
};

class sdNetProperties : public sdUIPropertyHolder {
public:
	enum serviceState_e {
		SS_DISABLED,
		SS_INITIALIZED,
		SS_CONNECTING,
		SS_ONLINE
	};

	enum disconnectReason_e {
		DR_NONE,
		DR_GRACEFUL,
		DR_CONNECTION_RESET,
		DR_DUPLICATE_AUTH,
		DR_ACCOUNT_DELETION
	};

	enum userState_e {
		US_INACTIVE,
		US_ACTIVE,
		US_ONLINE
	};

	enum blockState_e {
		BS_NO_BLOCK = 0,
		BS_FULL_BLOCK,
		BS_INVITES_BLOCK
	};

	enum memberStatus_e {
		MS_MEMBER,
		MS_ADMIN,
		MS_OWNER
	};

	enum statsRequestState_e {
		SR_EMPTY,
		SR_REQUESTING,
		SR_COMPLETED,
		SR_FAILED
	};

	enum friendContextAction_e {
		FCA_NONE,
		FCA_RESPOND_TO_PROPOSAL,
		FCA_SEND_IM,
		FCA_READ_IM,
		FCA_RESPOND_TO_INVITE,
		FCA_BLOCKED,
		FCA_UNBLOCKED,
		FCA_SESSION_INVITE
	};

	enum teamContextAction_e {
		TCA_NONE,
		TCA_SEND_IM,
		TCA_READ_IM,
		TCA_NOTIFY_ADMIN,
		TCA_NOTIFY_OWNER,
		TCA_SESSION_INVITE,
	};

	enum usernameValidation_e {
		UV_VALID,
		UV_EMPTY_NAME,
		UV_DUPLICATE_NAME,
		UV_INVALID_NAME,
	};

	enum emailValidation_e {
		EV_VALID,
		EV_EMPTY_MAIL,
		EV_INVALID_MAIL,
		EV_CONFIRM_MISMATCH,
	};

	enum messageHistorySource_e {
		MHS_MIN = -1,
		MHS_FRIEND,
		MHS_TEAM,
		MHS_MAX,
	};
												sdNetProperties() {}
												~sdNetProperties() {}

	virtual sdUIFunctionInstance*				GetFunction( const char* name );

	virtual sdProperties::sdProperty*			GetProperty( const char* name );
	virtual sdProperties::sdProperty*			GetProperty( const char* name, sdProperties::ePropertyType type );
	virtual sdProperties::sdPropertyHandler&	GetProperties() { return properties; }
	virtual const char*							FindPropertyName( sdProperties::sdProperty* property, sdUserInterfaceScope*& scope ) { scope = this; return properties.NameForProperty( property ); }

	virtual const char*							GetName() const { return "SDNetProperties"; }

	void										Init();
	void										Shutdown();
	void										UpdateProperties();

	void										SetTaskResult( sdNetErrorCode_e errorCode, const sdDeclLocStr* resultMessage );
	void										SetServerRefreshComplete( bool set ) { this->serverRefreshComplete = set ? 1.0f : 0.0f; }
	void										SetHotServersRefreshComplete( bool set ) { this->hotServersRefreshComplete = set ? 1.0f : 0.0f; }
	void										SetFindingServers( bool set ) { this->findingServers = set ? 1.0f : 0.0f; }
	void										SetNumAvailableLANServers( const int numAvailableServers ) { this->numAvailableLANServers = numAvailableServers; }

	static void									RegisterListEnumerators( void );

	static void									CreateUserList( sdUIList* list );

	static void									CreateServerList( sdUIList* list );
	static void									CreateHotServerList( sdUIList* list );
	static void									CreateServerClientsList( sdUIList* list );
	static void									UpdateServer( sdUIList* list );
	static void									CreateFriendsList( sdUIList* list );
	static void									CreateTeamList( sdUIList* list );
	static void									CreateTeamInvitesList( sdUIList* list );
	static void									CreateAchievementsList( sdUIList* list );
	static void									CreateAchievementTasksList( sdUIList* list );
	static void									CreateMessageHistoryList( sdUIList* list );
	static void									CreateRetrievedUserNameList( sdUIList* list );

private:
	sdFloatProperty					state;
	sdFloatProperty					disconnectReason;
	sdIntProperty					disconnectString;
	sdFloatProperty					serverRefreshComplete;
	sdFloatProperty					hotServersRefreshComplete;
	sdFloatProperty					findingServers;
	sdFloatProperty					initializingFriends;
	sdFloatProperty					initializingTeams;
	sdFloatProperty					hasActiveUser;
	sdFloatProperty					activeUserState;
	sdStringProperty				activeUsername;
	sdStringProperty				accountUsername;
	sdFloatProperty					taskActive;
	sdFloatProperty					taskErrorCode;
	sdIntProperty					taskResultMessage;
	sdFloatProperty					numAvailableDWServers;
	sdFloatProperty					numAvailableLANServers;
	sdFloatProperty					numAvailableHistoryServers;
	sdFloatProperty					numAvailableRepeaters;
	sdFloatProperty					numAvailableLANRepeaters;
	sdFloatProperty					numAvailableFavoritesServers;
	sdFloatProperty					numFriends;
	sdFloatProperty					numOnlineFriends;
	sdFloatProperty					numClanmates;
	sdFloatProperty					numOnlineClanmates;
	sdFloatProperty					steamActive;
	sdStringProperty				storedLicenseCode;
	sdStringProperty				storedLicenseCodeChecksum;
	sdFloatProperty					statsRequestState;
	sdFloatProperty					numPendingClanInvites;
	sdFloatProperty					hasPendingFriendEvents;
	sdFloatProperty					hasPendingTeamEvents;
	sdFloatProperty					teamMemberStatus;
	sdFloatProperty					hasAccount;
	sdStringProperty				teamName;
	sdWStringProperty				notificationText;
	sdFloatProperty					notifyExpireTime;
	sdFloatProperty					connectFailed;

	int								nextNotifyTime;
	idWStrList						systemNotifications;

	sdProperties::sdPropertyHandler	properties;
};

#endif
