#include "sys/platform.h"
#include "framework/async/NetworkSystem.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwMenus.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwAdmin.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwRequirements.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/ui/UiMain.h"
#include "etqw/EtqwUiHooks.h"

using etqwScript::sdProgram;

idCVar g_radialMenuUseNumberShortcuts( "g_radialMenuUseNumberShortcuts", "1", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE, "Use numbers instead of alpha-numeric shortcuts" );
idCVar g_radialMenuMouseSensitivity( "g_radialMenuMouseSensitivity", "0.5", CVAR_GAME | CVAR_FLOAT | CVAR_ARCHIVE, "Mouse input scale" );
idCVar g_radialMenuStyle( "g_radialMenuStyle", "0", CVAR_GAME | CVAR_INTEGER | CVAR_ARCHIVE, "Sets the style of the quick chat menu: 0 = radial, 1 = vertical" );
idCVar g_radialMenuMouseInput( "g_radialMenuMouseInput", "2", CVAR_GAME | CVAR_INTEGER | CVAR_ARCHIVE, "0 - no mouse input\n1 - mouse input, no view movement\n2 - mouse input, view movement" );
idCVar g_maxVoiceChats( "g_maxVoiceChats", "4", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER, "maximum number of voice chats a player may do in a period of time" );
idCVar g_maxVoiceChatsOver( "g_maxVoiceChatsOver", "30", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER, "time over which the maximum number of voice chat limit is applied" );
idCVar g_noQuickChats( "g_noQuickChats", "0", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE, "disables sound and text of quickchats" );
idCVar g_showChatLocation( "g_showChatLocation", "1", CVAR_BOOL | CVAR_GAME, "show/hide locations in chat text" );

struct etqwLocation_t {
	idVec3	origin;
	idStr	name;
	float	minRange;
	float	maxRange;
	bool	interior;
	int		area;
};

static int								voiceChatLimit[ MAX_CLIENTS ];
static idStrList						quickChatMuted;
static idList< etqwLocation_t >			locations;
static bool								locationsLoaded = false;

static const char* PlayerTeamName( idPlayer* player ) {
	return player != NULL && player->etqwGameTeam != NULL ? player->etqwGameTeam->GetLookupName() : "";
}

static idPlayer* MenuClient( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return NULL;
	}
	idEntity* ent = gameLocal.entities[ clientNum ];
	return ent != NULL && ent->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( ent ) : NULL;
}

static idStr CleanName( int clientNum ) {
	idStr name = Etqw_UserInfoName( clientNum, "player" );
	name.RemoveColors();
	return name;
}

static idPlayer* AdminClientByName( const char* name ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = MenuClient( i );
		if ( player != NULL && CleanName( i ).Icmp( name ) == 0 ) {
			return player;
		}
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = MenuClient( i );
		if ( player != NULL && idStr::Icmp( gameLocal.userInfo[ i ].GetString( "ui_name" ), name ) == 0 ) {
			return player;
		}
	}
	return NULL;
}

static void SetQuickChatMuted( const char* name, bool mute ) {
	idPlayer* other = AdminClientByName( name );
	if ( other == NULL || other->entityNumber == gameLocal.localClientNum ) {
		return;
	}
	idStr clean = CleanName( other->entityNumber );
	int index = -1;
	for ( int i = 0; i < quickChatMuted.Num(); i++ ) {
		if ( quickChatMuted[ i ].Icmp( clean ) == 0 ) {
			index = i;
		}
	}
	if ( mute && index == -1 ) {
		quickChatMuted.Append( clean );
	} else if ( !mute && index != -1 ) {
		quickChatMuted.RemoveIndex( index );
	}
}

static bool IsQuickChatMuted( idPlayer* sender ) {
	if ( sender == NULL || sender->entityNumber == gameLocal.localClientNum ) {
		return false;
	}
	idStr clean = CleanName( sender->entityNumber );
	for ( int i = 0; i < quickChatMuted.Num(); i++ ) {
		if ( quickChatMuted[ i ].Icmp( clean ) == 0 ) {
			return true;
		}
	}
	return false;
}

void Etqw_SetQuickChatMuted( int clientNum, bool mute ) {
	if ( MenuClient( clientNum ) == NULL ) {
		return;
	}
	SetQuickChatMuted( CleanName( clientNum ), mute );
}

static void Etqw_MutePlayerQuickChat_f( const idCmdArgs& args ) {
	if ( args.Argc() < 2 ) {
		gameLocal.Printf( "usage: mutePlayerQuickChat <player> [0|1]\n" );
		return;
	}
	SetQuickChatMuted( args.Argv( 1 ), args.Argc() < 3 || atoi( args.Argv( 2 ) ) != 0 );
}

static void Etqw_QuickChatMenu_f( const idCmdArgs& args ) {
	UI_HookQuickChatMenu();
}

static void Etqw_ContextMenu_f( const idCmdArgs& args ) {
	UI_HookContextMenu();
}

static void Etqw_FireTeamMenu_f( const idCmdArgs& args ) {
	UI_HookFireTeamMenu();
}

static void Etqw_AdminMenu_f( const idCmdArgs& args ) {
	UI_HookLimboMenu( "wantAdmin" );
}

static void Etqw_VoteMenu_f( const idCmdArgs& args ) {
	UI_HookLimboMenu( "wantVote" );
}

static void Etqw_LimboMenu_f( const idCmdArgs& args ) {
	UI_HookLimboMenu( "" );
}

static void LoadLocations( void ) {
	if ( locationsLoaded ) {
		return;
	}
	locationsLoaded = true;
	locations.Clear();
	idMapFile* mapFile = gameLocal.GetLevelMap();
	if ( mapFile == NULL ) {
		return;
	}
	for ( int i = 0; i < mapFile->GetNumEntities(); i++ ) {
		const idDict& args = mapFile->GetEntity( i )->epairs;
		if ( idStr::Icmp( args.GetString( "classname" ), "info_location" ) != 0 ) {
			continue;
		}
		etqwLocation_t& location = locations.Alloc();
		location.origin = args.GetVector( "origin" );
		location.name = args.GetString( "location_name" );
		location.minRange = args.GetFloat( "range_min" );
		location.maxRange = args.GetFloat( "range_max" );
		location.interior = args.GetBool( "interior" );
		location.area = gameRenderWorld != NULL ? gameRenderWorld->PointInArea( location.origin ) : -1;
	}
}

static const etqwLocation_t* LocationForPosition( const idVec3& position ) {
	LoadLocations();
	int area = gameRenderWorld != NULL ? gameRenderWorld->PointInArea( position ) : -1;
	const etqwLocation_t* best = NULL;
	float bestDist = -1.0f;
	for ( int pass = 0; pass < 2 && best == NULL; pass++ ) {
		for ( int i = 0; i < locations.Num(); i++ ) {
			const etqwLocation_t& location = locations[ i ];
			if ( location.interior != ( pass == 0 ) || ( location.interior && ( area == -1 || location.area != area ) ) ) {
				continue;
			}
			float dist = ( location.origin - position ).LengthSqr();
			if ( dist > Square( location.maxRange ) ) {
				continue;
			}
			if ( best == NULL || dist < bestDist ) {
				best = &location;
				bestDist = dist;
			}
		}
	}
	return best;
}

static idStr LocationText( const idVec3& position ) {
	const etqwLocation_t* location = LocationForPosition( position );
	if ( location == NULL ) {
		return Etqw_Localize( "game/location/missing" );
	}
	idVec3 diff = position - location->origin;
	if ( diff.LengthFast() < location->minRange ) {
		return Etqw_Localize( location->name );
	}
	static const char* directions[ 8 ] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
	float angle = idMath::Sqrt( 0.5f );
	const idVec2 dirs[ 8 ] = { idVec2( 0.0f, 1.0f ), idVec2( angle, angle ), idVec2( 1.0f, 0.0f ), idVec2( angle, -angle ), idVec2( 0.0f, -1.0f ), idVec2( -angle, -angle ), idVec2( -1.0f, 0.0f ), idVec2( -angle, angle ) };
	idVec2 diff2D = diff.ToVec2();
	int best = -1;
	float bestDist = 0.0f;
	for ( int i = 0; i < 8; i++ ) {
		float temp = diff2D * dirs[ i ];
		if ( temp > bestDist || best == -1 ) {
			bestDist = temp;
			best = i;
		}
	}
	idStrList values;
	values.Append( va( "%d", static_cast< int >( bestDist * 0.0254f ) ) );
	values.Append( Etqw_Localize( va( "game/location/direction/%s", directions[ best ] ) ) );
	values.Append( Etqw_Localize( location->name ) );
	return Etqw_LocalizeArgs( "game/location/range", values );
}

idStr Etqw_LocationText( const idVec3& position ) {
	return LocationText( position );
}

idStr Etqw_ChatLocation( idPlayer* player ) {
	if ( !g_showChatLocation.GetBool() || player == NULL ) {
		return "";
	}
	return va( "^8, %s", LocationText( player->GetPhysics()->GetOrigin() ).c_str() );
}

static bool VoiceChatAllowed( idPlayer* player ) {
	int value = g_maxVoiceChats.GetInteger();
	if ( value == 0 ) {
		Etqw_HudAddMessage( player, Etqw_Localize( "game/voicechat/disabled" ) );
		return false;
	}
	int msOver = SEC2MS( g_maxVoiceChatsOver.GetInteger() );
	int additionalOffset = static_cast< int >( msOver / static_cast< float >( value ) );
	int now = gameLocal.time;
	int& limit = voiceChatLimit[ player->entityNumber ];
	if ( limit < now ) {
		limit = now;
	}
	int newOffset = limit + additionalOffset;
	if ( newOffset - now > msOver ) {
		Etqw_HudAddMessage( player, Etqw_Localize( "game/voicechat/throttled" ) );
		return false;
	}
	limit = newOffset;
	return true;
}

static void Etqw_ClientQuickChat_f( const idCmdArgs& args ) {
	if ( args.Argc() < 2 || args.Argc() > 3 ) {
		gameLocal.Printf( "Usage: clientQuickChat [quickchatname] [target spawnID]\n" );
		return;
	}
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player == NULL ) {
		return;
	}
	idStr name = args.Argv( 1 );
	if ( player->etqwGameTeam != NULL ) {
		name = va( "%s/%s", PlayerTeamName( player ), args.Argv( 1 ) );
	}
	const idDeclEtqwGeneric* quickChat = Etqw_FindGenericDecl( "quickChatDef", name );
	if ( quickChat == NULL ) {
		gameLocal.Warning( "Could not find quickchat: %s (%s)", name.c_str(), args.Argv( 1 ) );
		return;
	}
	idEntity* target = NULL;
	if ( args.Argc() == 3 && idStr::Icmp( args.Argv( 2 ), "invalid" ) != 0 ) {
		int spawnId = atoi( args.Argv( 2 ) );
		idEntity* ent = gameLocal.entities[ spawnId & ( ( 1 << GENTITYNUM_BITS ) - 1 ) ];
		if ( ent != NULL && gameLocal.GetSpawnId( ent ) == spawnId ) {
			target = ent;
		}
	}
	if ( !VoiceChatAllowed( player ) ) {
		return;
	}
	if ( gameLocal.isClient ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_QUICKCHAT );
		msg.WriteString( quickChat->GetName() );
		msg.WriteInt( target != NULL ? gameLocal.GetSpawnId( target ) : -1 );
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}
	Etqw_SendQuickChat( player, quickChat, NULL, target );
}

static idEntity* QuickChatTarget( int spawnId ) {
	if ( spawnId == -1 ) {
		return NULL;
	}
	idEntity* ent = gameLocal.entities[ spawnId & ( ( 1 << GENTITYNUM_BITS ) - 1 ) ];
	return ent != NULL && gameLocal.GetSpawnId( ent ) == spawnId ? ent : NULL;
}

void Etqw_QuickChatServerMessage( int clientNum, const idBitMsg& msg ) {
	char name[ MAX_STRING_CHARS ];
	msg.ReadString( name, sizeof( name ) );
	idEntity* target = QuickChatTarget( msg.ReadInt() );
	idPlayer* sender = MenuClient( clientNum );
	const idDeclEtqwGeneric* quickChat = Etqw_FindGenericDecl( "quickChatDef", name );
	if ( sender == NULL || quickChat == NULL ) {
		return;
	}
	Etqw_SendQuickChat( sender, quickChat, NULL, target );
}

static void PlayQuickChat( idPlayer* sender, const idDeclEtqwGeneric* quickChat ) {
	idPlayer* local = gameLocal.GetLocalPlayer();
	bool team = quickChat->dict.FindKey( "team" ) != NULL;
	bool mute = g_noQuickChats.GetBool() || IsQuickChatMuted( sender );
	if ( mute && sender != local ) {
		return;
	}
	idStr text = Etqw_Localize( quickChat->dict.GetString( "text" ) );
	if ( text.Length() ) {
		bool fireTeam = quickChat->dict.FindKey( "fireteam" ) != NULL;
		int uiMode = team ? UI_CHAT_MODE_QUICK_TEAM : ( fireTeam ? UI_CHAT_MODE_QUICK_FIRETEAM : UI_CHAT_MODE_QUICK );
		idStr uiName;
		idStr uiLocation;
		if ( sender != NULL ) {
			uiName = Etqw_UserInfoName( sender->entityNumber, "player" );
			if ( ( team || fireTeam ) && g_showChatLocation.GetBool() ) {
				uiLocation = va( ", ^L%s^0", LocationText( sender->GetPhysics()->GetOrigin() ).c_str() );
			}
		} else if ( local != NULL && local->etqwGameTeam != NULL ) {
			uiName = Etqw_Localize( local->etqwGameTeam->GetDict().GetString( "high_command_name" ) );
		} else {
			uiName = "Server";
		}
		UI_AddChatLine( uiMode, va( "%s%s: %s", uiName.c_str(), uiLocation.c_str(), text.c_str() ) );
		if ( sender == NULL ) {
			gameLocal.mpGame.AddChatLine( "%s", text.c_str() );
		} else if ( team ) {
			idStr location = Etqw_ChatLocation( sender );
			gameLocal.mpGame.AddChatLine( "^3%s%s^3: %s", Etqw_UserInfoName( sender->entityNumber, "player" ).c_str(), location.c_str(), text.c_str() );
		} else {
			gameLocal.mpGame.AddChatLine( "%s^0: %s", Etqw_UserInfoName( sender->entityNumber, "player" ).c_str(), text.c_str() );
		}
	}
	const char* audio = quickChat->dict.GetString( "audio" );
	if ( audio[ 0 ] != '\0' && gameSoundWorld != NULL && declManager->FindSound( audio, false ) != NULL ) {
		gameSoundWorld->PlayShaderDirectly( audio, SND_CHANNEL_ANY );
	}
}

void Etqw_QuickChatClientMessage( const idBitMsg& msg ) {
	int senderNum = msg.ReadChar();
	char name[ MAX_STRING_CHARS ];
	msg.ReadString( name, sizeof( name ) );
	msg.ReadInt();
	const idDeclEtqwGeneric* quickChat = Etqw_FindGenericDecl( "quickChatDef", name );
	if ( quickChat == NULL || gameLocal.GetLocalPlayer() == NULL ) {
		return;
	}
	PlayQuickChat( senderNum >= 0 ? MenuClient( senderNum ) : NULL, quickChat );
}

static void SendQuickChatToClients( idPlayer* sender, const idDeclEtqwGeneric* quickChat, idPlayer* recipient, idEntity* target ) {
	bool team = quickChat->dict.FindKey( "team" ) != NULL;
	const char* requirements = quickChat->dict.GetString( "requirements" );
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* other = MenuClient( i );
		if ( other == NULL || i == gameLocal.localClientNum || Etqw_IsBot( i ) ) {
			continue;
		}
		if ( recipient != NULL && other != recipient ) {
			continue;
		}
		if ( requirements[ 0 ] != '\0' && !Etqw_CheckRequirements( requirements, other, sender ) ) {
			continue;
		}
		if ( team && sender != NULL && Etqw_EntityAllegiance( sender, other ) != 0 ) {
			continue;
		}
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_QUICKCHAT );
		msg.WriteChar( sender != NULL ? sender->entityNumber : -1 );
		msg.WriteString( quickChat->GetName() );
		msg.WriteInt( target != NULL ? gameLocal.GetSpawnId( target ) : -1 );
		networkSystem->ServerSendReliableMessage( i, msg );
	}
}

void Etqw_SendQuickChat( idPlayer* sender, const idDeclEtqwGeneric* quickChat, idPlayer* recipient, idEntity* target ) {
	const char* callback = quickChat->dict.GetString( "callback" );
	if ( sender != NULL && callback[ 0 ] != '\0' && sender->GetEtqwScriptObject() != NULL ) {
		etqwScript::sdScriptHelper helper;
		if ( target != NULL && target->GetEtqwScriptObject() != NULL ) {
			helper.Push( target->GetEtqwScriptObject() );
		}
		sender->GetEtqwScriptObject()->CallNonBlockingScriptEvent( sender->GetEtqwScriptObject()->GetFunction( callback ), helper );
	}
	bool team = quickChat->dict.FindKey( "team" ) != NULL;
	if ( sender != NULL && recipient == NULL ) {
		if ( Etqw_AdminChatBlocked( sender->entityNumber, team ) ) {
			return;
		}
	}
	if ( gameLocal.isServer ) {
		SendQuickChatToClients( sender, quickChat, recipient, target );
	}
	idPlayer* local = gameLocal.GetLocalPlayer();
	if ( local == NULL || ( recipient != NULL && recipient != local ) ) {
		return;
	}
	const char* requirements = quickChat->dict.GetString( "requirements" );
	if ( requirements[ 0 ] != '\0' && !Etqw_CheckRequirements( requirements, local, sender ) ) {
		return;
	}
	if ( team && sender != NULL && Etqw_EntityAllegiance( sender, local ) != 0 ) {
		return;
	}
	PlayQuickChat( sender, quickChat );
}

ETQW_OBJECT_EVENT( idEntity, getSpawnID ) {
	sdProgram::ReturnString( va( "%d", gameLocal.GetSpawnId( self ) ) );
}

enum {
	MENU_INPUT_NONE,
	MENU_INPUT_BUTTONS,
	MENU_INPUT_BUTTONS_VIEW,
	MENU_INPUT_INHIBIT
};

static int		menuInputState[ MAX_CLIENTS ];
static int		menuInputSent = MENU_INPUT_NONE;

static int LocalMenuInputState( void ) {
	switch ( UI_HookMenuInput() ) {
		case UI_HOOK_INPUT_BUTTONS:
			return MENU_INPUT_BUTTONS;
		case UI_HOOK_INPUT_BUTTONS_VIEW:
			return MENU_INPUT_BUTTONS_VIEW;
		case UI_HOOK_INPUT_INHIBIT:
			return MENU_INPUT_INHIBIT;
	}
	return MENU_INPUT_NONE;
}

bool Etqw_MenusViewFrozen( void ) {
	int state = LocalMenuInputState();
	return state == MENU_INPUT_BUTTONS_VIEW || state == MENU_INPUT_INHIBIT;
}

void Etqw_MenusServerInputMessage( int clientNum, const idBitMsg& msg ) {
	int state = msg.ReadByte();
	if ( clientNum >= 0 && clientNum < MAX_CLIENTS ) {
		menuInputState[ clientNum ] = state;
	}
}

void Etqw_MenusFilterUsercmd( idPlayer* player ) {
	int clientNum = player->entityNumber;
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	int state;
	if ( clientNum == gameLocal.localClientNum ) {
		state = LocalMenuInputState();
		if ( gameLocal.isClient && state != menuInputSent ) {
			idBitMsg msg;
			byte buffer[ MAX_GAME_MESSAGE_SIZE ];
			msg.Init( buffer, sizeof( buffer ) );
			msg.BeginWriting();
			msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_MENUINPUT );
			msg.WriteByte( state );
			networkSystem->ClientSendReliableMessage( msg );
			menuInputSent = state;
		}
	} else if ( !gameLocal.isClient ) {
		state = menuInputState[ clientNum ];
	} else {
		return;
	}
	if ( state == MENU_INPUT_NONE ) {
		return;
	}
	if ( state == MENU_INPUT_INHIBIT ) {
		player->usercmd.forwardmove = 0;
		player->usercmd.rightmove = 0;
		player->usercmd.upmove = 0;
		player->usercmd.buttons &= ~( BUTTON_ATTACK | BUTTON_ZOOM | BUTTON_5 | BUTTON_6 );
		player->usercmd.flags &= ~( UCF_MODESWITCH | UCF_ACTIVATE );
	} else {
		int mask = player->usercmd.buttons & ( BUTTON_ATTACK | BUTTON_ZOOM );
		player->buttonMask |= mask;
		player->usercmd.buttons &= ~mask;
	}
	if ( state != MENU_INPUT_BUTTONS_VIEW && state != MENU_INPUT_INHIBIT ) {
		return;
	}
	idAngles cmdAngles;
	for ( int i = 0; i < 3; i++ ) {
		cmdAngles[ i ] = SHORT2ANGLE( player->usercmd.angles[ i ] );
	}
	player->SetDeltaViewAngles( player->viewAngles - cmdAngles );
}

void Etqw_MenusInit( void ) {
	cmdSystem->AddCommand( "_quickchat", Etqw_QuickChatMenu_f, CMD_FL_GAME, "toggles the quick chat menu" );
	cmdSystem->AddCommand( "_context", Etqw_ContextMenu_f, CMD_FL_GAME, "toggles the context menu" );
	cmdSystem->AddCommand( "_fireteam", Etqw_FireTeamMenu_f, CMD_FL_GAME, "toggles the fireteam menu" );
	cmdSystem->AddCommand( "_adminmenu", Etqw_AdminMenu_f, CMD_FL_GAME, "opens the admin page of the limbo menu" );
	cmdSystem->AddCommand( "_votemenu", Etqw_VoteMenu_f, CMD_FL_GAME, "opens the vote page of the limbo menu" );
	cmdSystem->AddCommand( "_limbomenu", Etqw_LimboMenu_f, CMD_FL_GAME, "opens or closes the limbo menu" );
	cmdSystem->AddCommand( "clientQuickChat", Etqw_ClientQuickChat_f, CMD_FL_GAME, "plays a quickchat declaration" );
	cmdSystem->AddCommand( "mutePlayerQuickChat", Etqw_MutePlayerQuickChat_f, CMD_FL_GAME, "mutes the quick chats of a player locally: mutePlayerQuickChat <player> [0|1]" );
}

void Etqw_MenusMapShutdown( void ) {
	memset( menuInputState, 0, sizeof( menuInputState ) );
	menuInputSent = MENU_INPUT_NONE;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		voiceChatLimit[ i ] = 0;
	}
	locations.Clear();
	locationsLoaded = false;
}
