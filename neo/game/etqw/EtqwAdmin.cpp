#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/CmdSystem.h"
#include "framework/async/NetworkSystem.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwAdmin.h"
#include "etqw/EtqwVotes.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwHud.h"

idCVar si_disableGlobalChat( "si_disableGlobalChat", "0", CVAR_GAME | CVAR_SERVERINFO | CVAR_ARCHIVE | CVAR_BOOL, "disable global text communication" );
idCVar g_maxPlayerWarnings( "g_maxPlayerWarnings", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER, "maximum warnings before player is kicked" );
extern idCVar bot_minClients;

static const char* permissionNames[] = {
	"adminKick",
	"adminBan",
	"adminSetTeam",
	"adminChangeCampaign",
	"adminChangeMap",
	"adminGlobalMute",
	"adminGlobalVOIPMute",
	"adminPlayerMute",
	"adminPlayerVOIPMute",
	"adminWarn",
	"adminRestartMap",
	"adminRestartCampaign",
	"adminStartMatch",
	"adminExecConfig",
	"adminShuffleTeams",
	"adminAddBot",
	"adminAdjustBots",
	"adminDisableProficiency",
	"adminSetTimeLimit",
	"adminSetTeamDamage",
	"adminSetTeamBalance",
	"noBan",
	"noKick",
	"noMute",
	"noMuteVOIP",
	"noWarn",
	"quietLogin",
	NULL
};

struct etqwUserGroup_t {
	idStr				name;
	idStr				password;
	int					voteLevel;
	bool				superUser;
	idStrList			permissions;
	idStrList			control;
};

static idList< etqwUserGroup_t >	userGroups;
static etqwUserGroup_t				consoleGroup;
static int							defaultGroup = 0;
static idStrList					voteNames;
static idList< int >				voteLevels;
static bool							groupsLoaded = false;
static int							clientGroups[ MAX_CLIENTS ];
static int							nextLoginTime[ MAX_CLIENTS ];
static int							numWarnings[ MAX_CLIENTS ];
static int							commandState = 0;
static int							commandStateTime = 0;

static int FindGroup( const char* name ) {
	for ( int i = 0; i < userGroups.Num(); i++ ) {
		if ( userGroups[ i ].name.Icmp( name ) == 0 ) {
			return i;
		}
	}
	return -1;
}

static bool ParseGroup( idLexer& src, etqwUserGroup_t& group ) {
	idToken token;
	if ( !src.ReadToken( &token ) ) {
		return false;
	}
	group.name = token;
	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		if ( token.Icmp( "password" ) == 0 ) {
			if ( !src.ReadToken( &token ) ) {
				return false;
			}
			if ( token.Icmp( "password" ) != 0 ) {
				group.password = token;
			}
			continue;
		}
		if ( token.Icmp( "control" ) == 0 ) {
			if ( !src.ExpectTokenString( "{" ) ) {
				return false;
			}
			while ( src.ReadToken( &token ) && token != "}" ) {
				group.control.Append( token );
			}
			continue;
		}
		if ( token.Icmp( "voteLevel" ) == 0 ) {
			if ( !src.ReadToken( &token ) ) {
				return false;
			}
			group.voteLevel = atoi( token );
			continue;
		}
		int i;
		for ( i = 0; permissionNames[ i ] != NULL; i++ ) {
			if ( token.Icmp( permissionNames[ i ] ) == 0 ) {
				group.permissions.Append( permissionNames[ i ] );
				break;
			}
		}
		if ( permissionNames[ i ] == NULL ) {
			src.Warning( "Unexpected token '%s'", token.c_str() );
			return false;
		}
	}
	return false;
}

static void LoadGroups( void ) {
	if ( groupsLoaded ) {
		return;
	}
	groupsLoaded = true;
	userGroups.Clear();
	voteNames.Clear();
	voteLevels.Clear();
	etqwUserGroup_t& base = userGroups.Alloc();
	base.name = "<DEFAULT>";
	base.voteLevel = -1;
	base.superUser = false;
	consoleGroup.name = "<CONSOLE>";
	consoleGroup.voteLevel = -1;
	consoleGroup.superUser = true;
	idLexer src( LEXFL_NOSTRINGCONCAT | LEXFL_NOSTRINGESCAPECHARS | LEXFL_ALLOWPATHNAMES | LEXFL_ALLOWMULTICHARLITERALS | LEXFL_ALLOWBACKSLASHSTRINGCONCAT | LEXFL_NOFATALERRORS );
	src.LoadFile( "usergroups.dat" );
	idToken token;
	while ( src.IsLoaded() && src.ReadToken( &token ) ) {
		if ( token.Icmp( "group" ) == 0 ) {
			etqwUserGroup_t& group = userGroups.Alloc();
			group.voteLevel = -1;
			group.superUser = false;
			if ( !ParseGroup( src, group ) ) {
				src.Warning( "Error Parsing Group" );
				break;
			}
		} else if ( token.Icmp( "votes" ) == 0 ) {
			if ( !src.ExpectTokenString( "{" ) ) {
				break;
			}
			idToken key;
			idToken value;
			while ( src.ReadToken( &key ) && key != "}" && src.ReadToken( &value ) ) {
				voteNames.Append( key );
				voteLevels.Append( atoi( value ) );
			}
		} else if ( token == "{" ) {
			src.UnreadToken( &token );
			src.SkipBracedSection();
		}
	}
	defaultGroup = FindGroup( "default" );
	if ( defaultGroup == -1 ) {
		defaultGroup = 0;
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		clientGroups[ i ] = defaultGroup;
	}
}

static const etqwUserGroup_t& PlayerGroup( idPlayer* player ) {
	LoadGroups();
	if ( player == NULL ) {
		return consoleGroup;
	}
	int index = clientGroups[ player->entityNumber ];
	return userGroups[ index >= 0 && index < userGroups.Num() ? index : defaultGroup ];
}

static bool HasPermission( const etqwUserGroup_t& group, const char* permission ) {
	return group.superUser || group.permissions.FindIndex( permission ) >= 0;
}

static bool CanControl( const etqwUserGroup_t& group, const etqwUserGroup_t& other ) {
	return group.superUser || group.control.FindIndex( other.name ) >= 0;
}

const char* Etqw_AdminPlayerGroupName( idPlayer* player, bool& superUser ) {
	const etqwUserGroup_t& group = PlayerGroup( player );
	superUser = group.superUser;
	return group.name.c_str();
}

int Etqw_AdminNumUserGroups( void ) {
	LoadGroups();
	return userGroups.Num();
}

const char* Etqw_AdminUserGroupName( int index ) {
	LoadGroups();
	return userGroups[ index ].name.c_str();
}

bool Etqw_AdminCanControlGroup( idPlayer* player, int index ) {
	return CanControl( PlayerGroup( player ), userGroups[ index ] );
}

bool Etqw_AdminHasPermission( idPlayer* player, const char* permission ) {
	return HasPermission( PlayerGroup( player ), permission );
}

bool Etqw_AdminCanLogin( void ) {
	LoadGroups();
	for ( int i = 0; i < userGroups.Num(); i++ ) {
		if ( userGroups[ i ].password.Length() > 0 ) {
			return true;
		}
	}
	return false;
}

int Etqw_AdminCommandState( void ) {
	return commandState;
}

int Etqw_AdminCommandStateTime( void ) {
	return commandStateTime;
}

int Etqw_AdminVoteLevel( const char* voteName ) {
	LoadGroups();
	for ( int i = 0; i < voteNames.Num(); i++ ) {
		if ( voteNames[ i ].Icmp( voteName ) == 0 ) {
			return voteLevels[ i ];
		}
	}
	return -1;
}

bool Etqw_AdminCanCallVote( idPlayer* player, const char* voteName ) {
	const etqwUserGroup_t& group = PlayerGroup( player );
	return group.superUser || group.voteLevel >= Etqw_AdminVoteLevel( voteName );
}

bool Etqw_AdminPlayerProtected( idPlayer* player, const char* permission ) {
	return player->entityNumber == gameLocal.localClientNum || HasPermission( PlayerGroup( player ), permission );
}

static void Print( idPlayer* player, const char* name ) {
	gameLocal.Printf( "%s\n", Etqw_Localize( name ) );
	if ( player != NULL ) {
		Etqw_HudAddMessage( player, Etqw_Localize( name ) );
	}
}

bool Etqw_AdminChatBlocked( int clientNum, bool team ) {
	idEntity* ent = clientNum >= 0 && clientNum < MAX_CLIENTS ? gameLocal.entities[ clientNum ] : NULL;
	if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
		return false;
	}
	idPlayer* player = static_cast< idPlayer* >( ent );
	if ( HasPermission( PlayerGroup( player ), "noMute" ) ) {
		return false;
	}
	if ( Etqw_IsChatMuted( clientNum ) ) {
		Print( player, "rules/messages/muted" );
		return true;
	}
	if ( !team && si_disableGlobalChat.GetBool() ) {
		Print( player, "rules/messages/globalchatdisabled" );
		return true;
	}
	return false;
}

static idPlayer* FindPlayer( idPlayer* player, const char* name ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idStr clean = gameLocal.userInfo[ i ].GetString( "ui_name" );
		clean.RemoveColors();
		if ( clean.Icmp( name ) == 0 ) {
			return static_cast< idPlayer* >( ent );
		}
	}
	gameLocal.Printf( "%s: %s\n", Etqw_Localize( "guis/admin/system/cannotfindplayer" ), name );
	if ( player != NULL ) {
		Etqw_HudAddMessage( player, Etqw_Localize( "guis/admin/system/cannotfindplayer" ) );
	}
	return NULL;
}

static bool OnOff( idPlayer* player, const char* value, const char* cvar ) {
	if ( idStr::Icmp( value, "on" ) == 0 ) {
		cvarSystem->SetCVarBool( cvar, true );
		return true;
	}
	if ( idStr::Icmp( value, "off" ) == 0 ) {
		cvarSystem->SetCVarBool( cvar, false );
		return true;
	}
	Print( player, "guis/admin/system/specifyonoff" );
	return false;
}

static bool Login( idPlayer* player, const char* password ) {
	LoadGroups();
	if ( player == NULL ) {
		player = gameLocal.GetLocalPlayer();
	}
	if ( player == NULL ) {
		gameLocal.Printf( "Server Cannot Log In\n" );
		return false;
	}
	int now = gameLocal.time;
	if ( now < nextLoginTime[ player->entityNumber ] ) {
		return false;
	}
	nextLoginTime[ player->entityNumber ] = now + 5000;
	for ( int i = 0; i < userGroups.Num(); i++ ) {
		if ( userGroups[ i ].password.Length() > 0 && userGroups[ i ].password.Icmp( password ) == 0 ) {
			clientGroups[ player->entityNumber ] = i;
			gameLocal.Printf( "%s logged in as %s\n", gameLocal.userInfo[ player->entityNumber ].GetString( "ui_name" ), userGroups[ i ].name.c_str() );
			return true;
		}
	}
	return false;
}

static bool PerformCommand( const idCmdArgs& cmd, idPlayer* player ) {
	const etqwUserGroup_t& group = PlayerGroup( player );
	const char* command = cmd.Argv( 1 );
	if ( idStr::Icmp( command, "login" ) == 0 ) {
		return Login( player, cmd.Argv( 2 ) );
	}
	if ( idStr::Icmp( command, "kick" ) == 0 || idStr::Icmp( command, "ban" ) == 0 ) {
		bool ban = idStr::Icmp( command, "ban" ) == 0;
		if ( !HasPermission( group, ban ? "adminBan" : "adminKick" ) ) {
			Print( player, ban ? "guis/admin/system/cannotban" : "guis/admin/system/nopermkickplayer" );
			return false;
		}
		idPlayer* other = FindPlayer( player, cmd.Argv( 2 ) );
		if ( other == NULL ) {
			return false;
		}
		if ( Etqw_AdminPlayerProtected( other, "noBan" ) || ( ban && Etqw_IsBot( other->entityNumber ) ) ) {
			Print( player, ban ? "guis/admin/system/cannotbanplayer" : "guis/admin/system/cannotkickplayer" );
			return false;
		}
		if ( ban ) {
			Etqw_BanClient( other, cmd.Argc() >= 4 ? atoi( cmd.Argv( 3 ) ) : -1 );
		}
		Etqw_KickClient( other, !ban );
		return true;
	}
	if ( idStr::Icmp( command, "kickAllBots" ) == 0 ) {
		if ( !HasPermission( group, "adminKick" ) ) {
			Print( player, "guis/admin/system/nopermkickplayer" );
			return false;
		}
		for ( int i = 0; i < MAX_CLIENTS; i++ ) {
			Etqw_KickBot( i );
		}
		return true;
	}
	if ( idStr::Icmp( command, "listBans" ) == 0 ) {
		Etqw_ListBans();
		return true;
	}
	if ( idStr::Icmp( command, "unBan" ) == 0 ) {
		if ( !HasPermission( group, "adminBan" ) ) {
			Print( player, "guis/admin/system/cannotban" );
			return false;
		}
		return Etqw_UnBan( atoi( cmd.Argv( 2 ) ) );
	}
	if ( idStr::Icmp( command, "setTeam" ) == 0 ) {
		if ( !HasPermission( group, "adminSetTeam" ) ) {
			Print( player, "guis/admin/system/nopermsetteam" );
			return false;
		}
		idPlayer* other = FindPlayer( player, cmd.Argv( 2 ) );
		if ( other != NULL && idStr::Icmp( cmd.Argv( 3 ), "spectator" ) == 0 ) {
			return Etqw_SetClientSpectator( other ) || other->spectating;
		}
		etqwTeamInfo* team = Etqw_FindTeam( cmd.Argv( 3 ) );
		if ( other == NULL || team == NULL ) {
			return false;
		}
		return Etqw_SetClientTeam( other, team, true ) || other->etqwGameTeam == team;
	}
	if ( idStr::Icmp( command, "setCampaign" ) == 0 ) {
		if ( !HasPermission( group, "adminChangeCampaign" ) ) {
			Print( player, "guis/admin/system/nopermchangecampaign" );
			return false;
		}
		if ( !Etqw_SetCampaign( cmd.Argv( 2 ) ) ) {
			return false;
		}
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "set si_rules sdGameRulesCampaign\nspawnServer %s\n", Etqw_CampaignMap( 0 ) ) );
		return true;
	}
	if ( idStr::Icmp( command, "setObjectiveMap" ) == 0 || idStr::Icmp( command, "setStopWatchMap" ) == 0 ) {
		if ( !HasPermission( group, "adminChangeMap" ) ) {
			Print( player, "guis/admin/system/nopermchangemap" );
			return false;
		}
		idStr mapName = cmd.Argv( 2 );
		mapName.StripPath();
		mapName.StripFileExtension();
		if ( !Etqw_IsPlayableMap( mapName ) ) {
			Print( player, "guis/admin/system/cannotchangethatmap" );
			return false;
		}
		bool stopWatch = idStr::Icmp( command, "setStopWatchMap" ) == 0;
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "set si_rules %s\nspawnServer %s\n", stopWatch ? "sdGameRulesStopWatch" : "sdGameRulesObjective", mapName.c_str() ) );
		return true;
	}
	if ( idStr::Icmp( command, "globalMute" ) == 0 ) {
		if ( !HasPermission( group, "adminGlobalMute" ) ) {
			Print( player, "guis/admin/system/nopermglobalchatmute" );
			return false;
		}
		return OnOff( player, cmd.Argv( 2 ), "si_disableGlobalChat" );
	}
	if ( idStr::Icmp( command, "playerMute" ) == 0 ) {
		if ( !HasPermission( group, "adminPlayerMute" ) ) {
			Print( player, "guis/admin/system/nopermchangeplayermute" );
			return false;
		}
		idPlayer* other = FindPlayer( player, cmd.Argv( 2 ) );
		if ( other == NULL ) {
			return false;
		}
		if ( idStr::Icmp( cmd.Argv( 3 ), "on" ) == 0 ) {
			if ( Etqw_AdminPlayerProtected( other, "noMute" ) ) {
				Print( player, "guis/admin/system/cannotmuteplayer" );
				return false;
			}
			Etqw_SetChatMuted( other, true );
			return true;
		}
		if ( idStr::Icmp( cmd.Argv( 3 ), "off" ) == 0 ) {
			Etqw_SetChatMuted( other, false );
			return true;
		}
		Print( player, "guis/admin/system/specifyonoff" );
		return false;
	}
	if ( idStr::Icmp( command, "warn" ) == 0 ) {
		if ( !HasPermission( group, "adminWarn" ) ) {
			Print( player, "guis/admin/system/nopermwarn" );
			return false;
		}
		idPlayer* other = FindPlayer( player, cmd.Argv( 2 ) );
		if ( other == NULL ) {
			return false;
		}
		if ( Etqw_AdminPlayerProtected( other, "noWarn" ) ) {
			Print( player, "guis/admin/system/cannotwarnplayer" );
			return false;
		}
		numWarnings[ other->entityNumber ]++;
		int maxWarnings = g_maxPlayerWarnings.GetInteger();
		if ( maxWarnings > 0 && numWarnings[ other->entityNumber ] >= maxWarnings ) {
			Etqw_KickClient( other, true );
			return true;
		}
		if ( maxWarnings > 0 ) {
			idStrList parms;
			parms.Append( va( "%d", maxWarnings - numWarnings[ other->entityNumber ] ) );
			idStr text = Etqw_LocalizeArgs( "rules/messages/warning/xleft", parms );
			gameLocal.Printf( "%s: %s\n", gameLocal.userInfo[ other->entityNumber ].GetString( "ui_name" ), text.c_str() );
			Etqw_HudAddMessage( other, text );
			return true;
		}
		gameLocal.Printf( "%s: %s\n", gameLocal.userInfo[ other->entityNumber ].GetString( "ui_name" ), Etqw_Localize( "rules/messages/warning" ) );
		Etqw_HudAddMessage( other, Etqw_Localize( "rules/messages/warning" ) );
		return true;
	}
	if ( idStr::Icmp( command, "restartMap" ) == 0 ) {
		if ( !HasPermission( group, "adminRestartMap" ) ) {
			Print( player, "guis/admin/system/nopermrestartmap" );
			return false;
		}
		Etqw_RestartMap();
		return true;
	}
	if ( idStr::Icmp( command, "restartCampaign" ) == 0 ) {
		if ( !HasPermission( group, "adminRestartCampaign" ) ) {
			Print( player, "guis/admin/system/nopermrestartcampaign" );
			return false;
		}
		Etqw_RestartCampaign();
		return true;
	}
	if ( idStr::Icmp( command, "changeUserGroup" ) == 0 ) {
		idPlayer* other = FindPlayer( player, cmd.Argv( 2 ) );
		if ( other == NULL ) {
			return false;
		}
		if ( !CanControl( group, PlayerGroup( other ) ) ) {
			Print( player, "guis/admin/system/cannotchangeplayergroup" );
			return false;
		}
		int index = FindGroup( cmd.Argv( 3 ) );
		if ( index == -1 ) {
			Print( player, "guis/admin/system/cannotfindgroup" );
			return false;
		}
		if ( !CanControl( group, userGroups[ index ] ) ) {
			Print( player, "guis/admin/system/cannotplaceplayergroup" );
			return false;
		}
		clientGroups[ other->entityNumber ] = index;
		return true;
	}
	if ( idStr::Icmp( command, "startMatch" ) == 0 ) {
		if ( !HasPermission( group, "adminStartMatch" ) ) {
			Print( player, "guis/admin/system/nopermstartmatch" );
			return false;
		}
		Etqw_AdminStartMatch();
		return true;
	}
	if ( idStr::Icmp( command, "execConfig" ) == 0 ) {
		if ( !HasPermission( group, "adminExecConfig" ) ) {
			Print( player, "guis/admin/system/nopermexecconfig" );
			return false;
		}
		const char* file = Etqw_ServerConfigFile( cmd.Argv( 2 ) );
		if ( file[ 0 ] == '\0' ) {
			return false;
		}
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "exec %s\n", file ) );
		return true;
	}
	if ( idStr::Icmp( command, "shuffleTeams" ) == 0 ) {
		if ( !HasPermission( group, "adminShuffleTeams" ) ) {
			Print( player, "guis/admin/system/nopermshuffleteams" );
			return false;
		}
		const char* mode = cmd.Argv( 2 );
		if ( idStr::Icmp( mode, "xp" ) == 0 ) {
			Etqw_ShuffleTeams( ETQW_SHUFFLE_XP );
		} else if ( idStr::Icmp( mode, "random" ) == 0 ) {
			Etqw_ShuffleTeams( ETQW_SHUFFLE_RANDOM );
		} else if ( idStr::Icmp( mode, "swap" ) == 0 ) {
			Etqw_ShuffleTeams( ETQW_SHUFFLE_SWAP );
		} else {
			Print( player, "guis/admin/system/unknownshufflemode" );
			return false;
		}
		return true;
	}
	if ( idStr::Icmp( command, "addbot" ) == 0 ) {
		if ( !HasPermission( group, "adminAddBot" ) ) {
			Print( player, "guis/admin/system/nopermaddbot" );
			return false;
		}
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "addBot %s\n", cmd.Args( 2 ) ) );
		return true;
	}
	if ( idStr::Icmp( command, "adjustBots" ) == 0 ) {
		if ( !HasPermission( group, "adminAdjustBots" ) ) {
			Print( player, "guis/admin/system/nopermadjustbots" );
			return false;
		}
		if ( cmd.Argc() < 4 || idStr::Icmp( cmd.Argv( 2 ), "minClients" ) != 0 ) {
			return false;
		}
		bot_minClients.SetInteger( Min( Max( -1, atoi( cmd.Argv( 3 ) ) ), MAX_CLIENTS ) );
		return true;
	}
	if ( idStr::Icmp( command, "disableProficiency" ) == 0 ) {
		if ( !HasPermission( group, "adminDisableProficiency" ) ) {
			Print( player, "guis/admin/system/nopermdisableproficiency" );
			return false;
		}
		return OnOff( player, cmd.Argv( 2 ), "si_noProficiency" );
	}
	if ( idStr::Icmp( command, "setTimeLimit" ) == 0 ) {
		if ( !HasPermission( group, "adminSetTimeLimit" ) ) {
			Print( player, "guis/admin/system/nopermsettimelimit" );
			return false;
		}
		cvarSystem->SetCVarInteger( "si_timeLimit", atoi( cmd.Argv( 2 ) ) );
		return true;
	}
	if ( idStr::Icmp( command, "setTeamDamage" ) == 0 ) {
		if ( !HasPermission( group, "adminSetTeamDamage" ) ) {
			Print( player, "guis/admin/system/nopermsetteamdamage" );
			return false;
		}
		return OnOff( player, cmd.Argv( 2 ), "si_teamDamage" );
	}
	if ( idStr::Icmp( command, "setTeamBalance" ) == 0 ) {
		if ( !HasPermission( group, "adminSetTeamBalance" ) ) {
			Print( player, "guis/admin/system/nopermsetteambalance" );
			return false;
		}
		return OnOff( player, cmd.Argv( 2 ), "si_teamForceBalance" );
	}
	gameLocal.Printf( "unknown admin command '%s'\n", command );
	return false;
}

static void Perform( const idCmdArgs& cmd, idPlayer* player ) {
	bool success = PerformCommand( cmd, player );
	gameLocal.Printf( "admin %s %s\n", cmd.Argv( 1 ), success ? "succeeded" : "failed" );
	if ( player == NULL || player == gameLocal.GetLocalPlayer() ) {
		commandState = success ? 1 : 2;
		commandStateTime = gameLocal.time;
	}
}

static void Etqw_Admin_f( const idCmdArgs& args ) {
	if ( gameLocal.isClient ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_ADMIN );
		msg.WriteByte( args.Argc() - 1 );
		for ( int i = 1; i < args.Argc(); i++ ) {
			msg.WriteString( args.Argv( i ) );
		}
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}
	Perform( args, NULL );
}

void Etqw_AdminServerMessage( int clientNum, const idBitMsg& msg ) {
	idEntity* ent = clientNum >= 0 && clientNum < MAX_CLIENTS ? gameLocal.entities[ clientNum ] : NULL;
	if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
		return;
	}
	idCmdArgs args;
	args.AppendArg( "admin" );
	int count = msg.ReadByte();
	for ( int i = 0; i < count; i++ ) {
		char buffer[ MAX_STRING_CHARS ];
		msg.ReadString( buffer, sizeof( buffer ) );
		args.AppendArg( buffer );
	}
	Perform( args, static_cast< idPlayer* >( ent ) );
}

void Etqw_AdminClientConnected( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	LoadGroups();
	clientGroups[ clientNum ] = defaultGroup;
	nextLoginTime[ clientNum ] = 0;
	numWarnings[ clientNum ] = 0;
}

void Etqw_AdminInit( void ) {
	cmdSystem->AddCommand( "admin", Etqw_Admin_f, CMD_FL_GAME, "perform administration commands: admin login <password>, kick, ban, setTeam, restartMap, ..." );
}
