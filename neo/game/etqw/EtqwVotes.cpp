#include "sys/platform.h"
#include <time.h>
#include "idlib/Lexer.h"
#include "framework/CmdSystem.h"
#include "framework/async/NetworkSystem.h"
#include "framework/FileSystem.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwVotes.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwDamage.h"
#include "etqw/EtqwAdmin.h"
#include "etqw/ui/UiMain.h"

idCVar g_votePassPercentage( "g_votePassPercentage", "51", CVAR_GAME | CVAR_FLOAT | CVAR_ARCHIVE, "Percentage of yes votes required for a vote to pass", 0.0f, 100.0f );
idCVar g_minAutoVotePlayers( "g_minAutoVotePlayers", "0", CVAR_GAME | CVAR_INTEGER | CVAR_ARCHIVE, "If this number of players has voted, then the vote will be considered valid even if the required % of yes/no votes has not been met" );
idCVar g_voteKeepVote( "g_voteKeepVote", "1", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE, "Keep vote on the HUD after having voted" );
idCVar g_voteWait( "g_voteWait", "2.5", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "Delay (in minutes) before player may perform a callvote again" );
idCVar si_disableVoting( "si_disableVoting", "0", CVAR_GAME | CVAR_SERVERINFO | CVAR_ARCHIVE | CVAR_BOOL, "disable/enable all voting" );
idCVar g_complaintLimit( "g_complaintLimit", "6", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER, "Total complaints at which a player will be kicked" );
idCVar g_kickBanLength( "g_kickBanLength", "2", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "length of time a kicked player will be banned for" );
idCVar g_allowComplaintFiresupport( "g_allowComplaint_firesupport", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "Allow complaints for teamkills with fire support" );
idCVar g_allowComplaintCharge( "g_allowComplaint_charge", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "Allow complaints for teamkills with charges" );
idCVar g_allowComplaintExplosives( "g_allowComplaint_explosives", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "Allow complaints for teamkills with explosive weapons and items" );
idCVar g_allowComplaintVehicles( "g_allowComplaint_vehicles", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "Allow complaints for teamkills with vehicle" );
idCVar ui_showComplaints( "ui_showComplaints", "1", CVAR_GAME | CVAR_USERINFO | CVAR_ARCHIVE | CVAR_BOOL, "if true, receive complaints popups for team kills" );

static const int ETQW_MAX_VOTES = 1024;

enum voteMessage_t {
	VM_CREATE,
	VM_FREE,
	VM_VOTE
};

static etqwPlayerVote*			votes[ ETQW_MAX_VOTES ];
static idList< etqwPlayerVote* >	activeVotes;
static int						nextCallVoteTime[ MAX_CLIENTS ];
static int						complaintCount[ MAX_CLIENTS ];
static bool						chatMuted[ MAX_CLIENTS ];
static idStr					clientAddresses[ MAX_CLIENTS ];
static idStr					pendingAddress;

struct etqwBan_t {
	idStr						address;
	idStr						name;
	time_t						expires;
};

static idList< etqwBan_t >		bans;

static idPlayer* VoteClient( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return NULL;
	}
	idEntity* ent = gameLocal.entities[ clientNum ];
	return ent != NULL && ent->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( ent ) : NULL;
}

static const char* ClientName( idPlayer* player ) {
	return va( "%s", Etqw_UserInfoName( player->entityNumber, player->name.c_str() ).c_str() );
}

static bool IsRemoteClient( int clientNum ) {
	return clientNum != gameLocal.localClientNum && !Etqw_IsBot( clientNum ) && VoteClient( clientNum ) != NULL;
}

static void InitVoteMessage( idBitMsg& msg, byte* buffer, int size, int type ) {
	msg.Init( buffer, size );
	msg.BeginWriting();
	msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_VOTE );
	msg.WriteByte( type );
}

static idStr FormatToolTip( const char* toolTip, const idStrList& parms ) {
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "toolTip", toolTip );
	idStr text = decl != NULL ? Etqw_Localize( decl->dict.GetString( "text" ) ) : toolTip;
	for ( int i = 0; i < parms.Num(); i++ ) {
		int pos = text.Find( va( "%%%c", 'a' + i ) );
		if ( pos < 0 ) {
			break;
		}
		text = text.Left( pos ) + parms[ i ] + text.Right( text.Length() - pos - 2 );
	}
	return text;
}

static int ToolTipLength( const char* toolTip ) {
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "toolTip", toolTip );
	if ( decl == NULL ) {
		return SEC2MS( 30.0f );
	}
	return SEC2MS( decl->dict.GetFloat( "length", "30" ) );
}

etqwPlayerVote::etqwPlayerVote( void ) {
	index = -1;
	mode = MODE_GLOBAL;
	modeTeam = NULL;
	finalizer = NULL;
	endTime = 0;
	yesCount = 0;
	noCount = 0;
	totalCount = 0;
	displayFinishedMessage = true;
	voteId = ETQW_VI_NONE;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		votes[ i ] = VS_CANNOT_VOTE;
	}
}

etqwPlayerVote::~etqwPlayerVote( void ) {
	delete finalizer;
}

void etqwPlayerVote::SetFinalizer( etqwVoteFinalizer* _finalizer ) {
	delete finalizer;
	finalizer = _finalizer;
}

void etqwPlayerVote::MakePrivateVote( idPlayer* client ) {
	mode = MODE_PRIVATE;
	modeClient = client;
	SetVoteFlags();
}

void etqwPlayerVote::MakeGlobalVote( void ) {
	mode = MODE_GLOBAL;
	SetVoteFlags();
}

bool etqwPlayerVote::CanVote( idPlayer* player ) const {
	if ( mode == MODE_TEAM ) {
		return player->etqwGameTeam == modeTeam;
	}
	if ( mode == MODE_PRIVATE ) {
		return modeClient.GetEntity() == player;
	}
	return true;
}

void etqwPlayerVote::SetVoteFlags( void ) {
	totalCount = 0;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = VoteClient( i );
		if ( player == NULL || Etqw_IsBot( i ) || !CanVote( player ) ) {
			votes[ i ] = VS_CANNOT_VOTE;
		} else {
			totalCount++;
			votes[ i ] = VS_NOT_VOTED;
		}
	}
}

void etqwPlayerVote::Tag( etqwVoteId_t id, idEntity* object ) {
	voteId = id;
	voteObject = object;
}

bool etqwPlayerVote::Match( etqwVoteId_t id, idEntity* object ) const {
	return voteId == id && voteObject.GetEntity() == object;
}

void etqwPlayerVote::SendToVoters( const idBitMsg& msg ) const {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( votes[ i ] == VS_CANNOT_VOTE || !IsRemoteClient( i ) ) {
			continue;
		}
		networkSystem->ServerSendReliableMessage( i, msg );
	}
}

void etqwPlayerVote::SendCreate( int clientNum ) const {
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	InitVoteMessage( msg, buffer, sizeof( buffer ), VM_CREATE );
	msg.WriteShort( index );
	msg.WriteByte( voteCaller.GetEntity() != NULL ? voteCaller.GetEntity()->entityNumber : 255 );
	msg.WriteInt( endTime );
	msg.WriteByte( yesCount );
	msg.WriteByte( noCount );
	msg.WriteByte( votes[ clientNum ] );
	msg.WriteString( finalText.c_str() );
	networkSystem->ServerSendReliableMessage( clientNum, msg );
}

void etqwPlayerVote::Start( idPlayer* player ) {
	endTime = gameLocal.time + ToolTipLength( text );
	activeVotes.Append( this );
	voteCaller = player;
	finalText.Clear();
	if ( player != NULL ) {
		idStrList parms;
		parms.Append( ClientName( player ) );
		finalText = Etqw_LocalizeArgs( "votes/playercalled", parms );
	}
	finalText += FormatToolTip( text, textParms );
	gameLocal.Printf( "vote %d started: %s\n", index, finalText.c_str() );
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( votes[ i ] != VS_CANNOT_VOTE && IsRemoteClient( i ) ) {
			SendCreate( i );
		}
	}
}

void etqwPlayerVote::CountVote( bool result ) {
	if ( result ) {
		yesCount++;
	} else {
		noCount++;
	}
}

void etqwPlayerVote::Vote( idPlayer* client, bool result ) {
	int clientIndex = client->entityNumber;
	if ( votes[ clientIndex ] != VS_NOT_VOTED ) {
		return;
	}
	votes[ clientIndex ] = result ? VS_YES : VS_NO;
	CountVote( result );
	gameLocal.Printf( "vote %d: %s voted %s, yes %d no %d of %d\n", index, ClientName( client ), result ? "yes" : "no", yesCount, noCount, totalCount );

	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	InitVoteMessage( msg, buffer, sizeof( buffer ), VM_VOTE );
	msg.WriteShort( index );
	msg.WriteBits( result ? 1 : 0, 1 );
	SendToVoters( msg );

	int votesLeft = totalCount - ( noCount + yesCount );
	float minYesPcnt = yesCount / static_cast< float >( totalCount );
	float maxYesPcnt = ( yesCount + votesLeft ) / static_cast< float >( totalCount );
	float passPcnt = g_votePassPercentage.GetFloat() / 100.0f;
	if ( minYesPcnt >= passPcnt || maxYesPcnt < passPcnt ) {
		endTime = 0;
	}
}

bool etqwPlayerVote::Complete( void ) {
	bool passed;
	if ( g_minAutoVotePlayers.GetInteger() > 0 && ( yesCount + noCount ) >= g_minAutoVotePlayers.GetInteger() ) {
		passed = yesCount > noCount;
	} else {
		passed = totalCount > 0 && yesCount / static_cast< float >( totalCount ) >= g_votePassPercentage.GetFloat() / 100.0f;
	}
	gameLocal.Printf( "vote %d %s: yes %d no %d of %d\n", index, passed ? "passed" : "failed", yesCount, noCount, totalCount );
	if ( displayFinishedMessage && gameLocal.localClientNum >= 0 && votes[ gameLocal.localClientNum ] != VS_CANNOT_VOTE ) {
		Etqw_HudAddChatLine( Etqw_Localize( passed ? "votes/finished/success" : "votes/finished/failed" ) );
		UI_AddChatLine( UI_CHAT_MODE_SAY, va( "Server: %s", Etqw_Localize( passed ? "votes/finished/success" : "votes/finished/failed" ) ) );
	}
	if ( finalizer != NULL ) {
		finalizer->OnVoteCompleted( passed );
	}
	return passed;
}

static void SendFree( const etqwPlayerVote* vote, int result ) {
	if ( gameLocal.isClient ) {
		return;
	}
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	InitVoteMessage( msg, buffer, sizeof( buffer ), VM_FREE );
	msg.WriteShort( vote->GetIndex() );
	msg.WriteByte( result );
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( vote->GetVoteState( i ) != etqwPlayerVote::VS_CANNOT_VOTE && IsRemoteClient( i ) ) {
			networkSystem->ServerSendReliableMessage( i, msg );
		}
	}
}

static void FreeVote( int index, int result ) {
	if ( index < 0 || index >= ETQW_MAX_VOTES || votes[ index ] == NULL ) {
		return;
	}
	etqwPlayerVote* vote = votes[ index ];
	SendFree( vote, result );
	activeVotes.Remove( vote );
	votes[ index ] = NULL;
	delete vote;
}

static etqwPlayerVote* AllocVoteAt( int index ) {
	FreeVote( index, 0 );
	votes[ index ] = new etqwPlayerVote;
	votes[ index ]->Init( index );
	return votes[ index ];
}

etqwPlayerVote* Etqw_AllocVote( void ) {
	if ( gameLocal.isClient ) {
		return NULL;
	}
	for ( int i = 0; i < ETQW_MAX_VOTES; i++ ) {
		if ( votes[ i ] == NULL ) {
			return AllocVoteAt( i );
		}
	}
	gameLocal.Warning( "Etqw_AllocVote: max votes hit" );
	return NULL;
}

etqwPlayerVote* Etqw_FindVote( etqwVoteId_t id, idEntity* object ) {
	for ( int i = 0; i < activeVotes.Num(); i++ ) {
		if ( activeVotes[ i ]->Match( id, object ) ) {
			return activeVotes[ i ];
		}
	}
	return NULL;
}

int Etqw_NumActiveVotes( etqwVoteId_t id, idEntity* object ) {
	int count = 0;
	for ( int i = 0; i < activeVotes.Num(); i++ ) {
		if ( activeVotes[ i ]->Match( id, object ) ) {
			count++;
		}
	}
	return count;
}

void Etqw_CancelVote( etqwVoteId_t id, idEntity* object ) {
	etqwPlayerVote* vote = Etqw_FindVote( id, object );
	while ( vote != NULL ) {
		FreeVote( vote->GetIndex(), 0 );
		vote = Etqw_FindVote( id, object );
	}
}

void Etqw_CancelFireTeamVotesForPlayer( idPlayer* player ) {
	Etqw_CancelVote( ETQW_VI_FIRETEAM_INVITE, player );
	Etqw_CancelVote( ETQW_VI_FIRETEAM_PROPOSE, player );
}

etqwPlayerVote* Etqw_GetActiveVote( idPlayer* player ) {
	if ( player == NULL ) {
		return NULL;
	}
	for ( int i = 0; i < activeVotes.Num(); i++ ) {
		if ( activeVotes[ i ]->GetPlayerCanVote( player->entityNumber ) ) {
			return activeVotes[ i ];
		}
	}
	if ( g_voteKeepVote.GetBool() ) {
		for ( int i = 0; i < activeVotes.Num(); i++ ) {
			if ( activeVotes[ i ]->GetVoteState( player->entityNumber ) != etqwPlayerVote::VS_CANNOT_VOTE ) {
				return activeVotes[ i ];
			}
		}
	}
	return NULL;
}

void Etqw_VotesThink( void ) {
	if ( gameLocal.isClient ) {
		return;
	}
	int i = 0;
	while ( i < activeVotes.Num() ) {
		etqwPlayerVote* vote = activeVotes[ i ];
		if ( gameLocal.time < vote->GetEndTime() ) {
			i++;
			continue;
		}
		activeVotes.RemoveIndex( i );
		votes[ vote->GetIndex() ] = NULL;
		bool passed = vote->Complete();
		SendFree( vote, vote->GetDisplayFinishedMessage() ? ( passed ? 1 : 2 ) : 0 );
		delete vote;
		i = 0;
	}
}

enum callVoteAction_t {
	CVA_MAP,
	CVA_STOPWATCH_MAP,
	CVA_CAMPAIGN,
	CVA_CAMPAIGN_RESET,
	CVA_SERVER_MODE,
	CVA_MUTE,
	CVA_SHUFFLE_XP,
	CVA_SHUFFLE_RANDOM,
	CVA_SWAP,
	CVA_CVAR,
	CVA_KICK,
	CVA_RESTART
};

struct callVoteValue_t {
	const char*	text;
	int			value;
};

static const callVoteValue_t onOffValues[] = {
	{ "votes/values/on", 1 },
	{ "votes/values/off", 0 },
	{ NULL, 0 }
};

static const callVoteValue_t timeLimitValues[] = {
	{ "votes/values/5", 5 },
	{ "votes/values/10", 10 },
	{ "votes/values/15", 15 },
	{ "votes/values/20", 20 },
	{ "votes/values/25", 25 },
	{ "votes/values/30", 30 },
	{ NULL, 0 }
};

struct callVote_t {
	const char*				command;
	const char*				title;
	const char*				textKey;
	callVoteAction_t		action;
	const char*				cvar;
	const callVoteValue_t*	values;
};

static const callVote_t callVotes[] = {
	{ "setobjectivemap", "votes/setobjectivemap", "votes/setobjectivemap/text", CVA_MAP, NULL, NULL },
	{ "setstopwatchmap", "votes/setstopwatchmap", "votes/setstopwatchmap/text", CVA_STOPWATCH_MAP, NULL, NULL },
	{ "setcampaign", "votes/setcampaign", "votes/setcampaign/text", CVA_CAMPAIGN, NULL, NULL },
	{ "shufflexp", "votes/shuffleXP", "votes/shuffleXP/text", CVA_SHUFFLE_XP, NULL, NULL },
	{ "shufflerandom", "votes/shuffleRandom", "votes/shuffleRandom/text", CVA_SHUFFLE_RANDOM, NULL, NULL },
	{ "swapteams", "votes/swapTeams", "votes/swapTeams/text", CVA_SWAP, NULL, NULL },
	{ "balancedteams", "votes/balancedTeams", "votes/balancedTeams/text", CVA_CVAR, "si_teamForceBalance", onOffValues },
	{ "teamdamage", "votes/teamDamage", "votes/teamDamage/text", CVA_CVAR, "si_teamDamage", onOffValues },
	{ "noxp", "votes/noXP", "votes/noXP/text", CVA_CVAR, "si_noProficiency", onOffValues },
	{ "timelimit", "votes/timelimit", "votes/timelimit/text", CVA_CVAR, "si_timeLimit", timeLimitValues },
	{ "servermode", "votes/serverMode", "votes/serverMode/text", CVA_SERVER_MODE, NULL, NULL },
	{ "kickplayer", "votes/kickplayer", "votes/kickplayer/text", CVA_KICK, NULL, NULL },
	{ "muteplayer", "votes/mute", "votes/mute/text", CVA_MUTE, NULL, NULL },
	{ "maprestart", "votes/restartMap", "votes/restartMap/text", CVA_RESTART, NULL, NULL },
	{ "campaignreset", "votes/campaignreset", "votes/campaignreset/text", CVA_CAMPAIGN_RESET, NULL, NULL }
};

static const int NUM_CALLVOTES = sizeof( callVotes ) / sizeof( callVotes[ 0 ] );

struct mapMetaData_t {
	idStr					name;
	idStr					prettyName;
	idStr					thumb;
};

static idList< mapMetaData_t >	mapMetaData;
static idList< mapMetaData_t >	campaignMetaData;
static idStrList				serverConfigNames;
static idStrList				serverConfigFiles;
static bool						mapMetaDataLoaded = false;

static void LoadMapMetaData( void ) {
	if ( mapMetaDataLoaded ) {
		return;
	}
	mapMetaDataLoaded = true;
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
		idDict dict;
		idToken key;
		idToken value;
		while ( src.ReadToken( &key ) && key != "}" ) {
			if ( !src.ReadToken( &value ) ) {
				break;
			}
			dict.Set( key, value );
		}
		idStr mapName = name;
		mapName.StripPath();
		if ( isCampaign ) {
			if ( dict.GetBool( "show_in_browser" ) && Etqw_FindGenericDecl( "campaignDef", mapName ) != NULL ) {
				mapMetaData_t& data = campaignMetaData.Alloc();
				data.name = mapName;
				data.prettyName = dict.GetString( "pretty_name", mapName );
				data.thumb = dict.GetString( "server_shot_thumb" );
			}
			continue;
		}
		if ( !dict.GetBool( "show_in_browser" ) || fileSystem->ReadFile( va( "maps/%s.entities", mapName.c_str() ), NULL ) < 0 ) {
			continue;
		}
		mapMetaData_t& data = mapMetaData.Alloc();
		data.name = mapName;
		data.prettyName = dict.GetString( "pretty_name", mapName );
		data.thumb = dict.GetString( "server_shot_thumb", "levelshots/thumbs/generic.tga" );
	}
	fileSystem->FreeFile( buffer );
	buffer = NULL;
	length = fileSystem->ReadFile( "usergroups.dat", reinterpret_cast< void** >( &buffer ) );
	if ( length < 0 || buffer == NULL ) {
		return;
	}
	idLexer groups( LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS | LEXFL_NOSTRINGESCAPECHARS );
	groups.LoadMemory( buffer, length, "usergroups.dat" );
	while ( groups.ReadToken( &token ) ) {
		if ( token.Icmp( "configs" ) != 0 || !groups.ExpectTokenString( "{" ) ) {
			continue;
		}
		idToken key;
		idToken value;
		while ( groups.ReadToken( &key ) && key != "}" && groups.ReadToken( &value ) ) {
			serverConfigNames.Append( key );
			serverConfigFiles.Append( value );
		}
	}
	fileSystem->FreeFile( buffer );
}

static const mapMetaData_t* FindMetaData( const idList< mapMetaData_t >& list, const char* name ) {
	LoadMapMetaData();
	idStr mapName = name;
	mapName.StripPath();
	for ( int i = 0; i < list.Num(); i++ ) {
		if ( list[ i ].name.Icmp( mapName ) == 0 ) {
			return &list[ i ];
		}
	}
	return NULL;
}

static const mapMetaData_t* FindMapMetaData( const char* name ) {
	return FindMetaData( mapMetaData, name );
}

static const char* BAN_FILE = "guidstates.dat";

static void SaveBans( void ) {
	idFile* file = fileSystem->OpenFileWrite( BAN_FILE, "fs_savepath" );
	if ( file == NULL ) {
		return;
	}
	for ( int i = 0; i < bans.Num(); i++ ) {
		file->Printf( "entry {\n" );
		file->Printf( "\t\"ip\"\t\"%s\"\n", bans[ i ].address.c_str() );
		if ( bans[ i ].name.Length() > 0 ) {
			file->Printf( "\t\"user_name\"\t\"%s\"\n", bans[ i ].name.c_str() );
		}
		if ( bans[ i ].expires == 0 ) {
			file->Printf( "\t\"ban_time\"\t\"forever\"\n" );
		} else {
			file->Printf( "\t\"ban_time\"\t\"%d\"\n", static_cast< int >( bans[ i ].expires ) );
		}
		file->Printf( "}\n\n" );
	}
	fileSystem->CloseFile( file );
}

static void LoadBans( void ) {
	bans.Clear();
	idParser src( LEXFL_NOSTRINGCONCAT | LEXFL_NOSTRINGESCAPECHARS | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS | LEXFL_NOERRORS );
	if ( !src.LoadFile( BAN_FILE ) ) {
		return;
	}
	idToken token;
	while ( src.ReadToken( &token ) ) {
		if ( token.Icmp( "entry" ) != 0 ) {
			break;
		}
		idDict data;
		if ( !data.Parse( src ) ) {
			break;
		}
		const char* banTime = data.GetString( "ban_time" );
		const char* ip = data.GetString( "ip" );
		if ( banTime[ 0 ] == '\0' || ip[ 0 ] == '\0' ) {
			continue;
		}
		etqwBan_t& ban = bans.Alloc();
		ban.address = ip;
		ban.name = data.GetString( "user_name" );
		ban.expires = idStr::Icmp( banTime, "forever" ) == 0 ? 0 : static_cast< time_t >( atoi( banTime ) );
	}
}

void Etqw_BanClient( idPlayer* player, int minutes ) {
	int clientNum = player->entityNumber;
	etqwBan_t& ban = bans.Alloc();
	ban.address = clientAddresses[ clientNum ];
	ban.name = ClientName( player );
	ban.expires = minutes < 0 ? 0 : time( NULL ) + static_cast< time_t >( minutes * 60 );
	SaveBans();
}

void Etqw_KickClient( idPlayer* player, bool kickBan ) {
	gameLocal.Printf( "kicking %s\n", ClientName( player ) );
	if ( Etqw_IsBot( player->entityNumber ) ) {
		Etqw_KickBot( player->entityNumber );
		return;
	}
	if ( kickBan ) {
		Etqw_BanClient( player, idMath::Ftoi( g_kickBanLength.GetFloat() ) );
	}
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "kick %d\n", player->entityNumber ) );
}

static void KickClient( idPlayer* player ) {
	Etqw_KickClient( player, true );
}

void Etqw_ListBans( void ) {
	time_t now = time( NULL );
	for ( int i = 0; i < bans.Num(); i++ ) {
		gameLocal.Printf( "ban %d %s %s %s\n", i, bans[ i ].name.c_str(), bans[ i ].address.c_str(), bans[ i ].expires == 0 ? "permanent" : va( "%d s left", static_cast< int >( bans[ i ].expires - now ) ) );
	}
}

bool Etqw_UnBan( int index ) {
	if ( index < 0 || index >= bans.Num() ) {
		return false;
	}
	bans.RemoveIndex( index );
	SaveBans();
	return true;
}

void Etqw_SetChatMuted( idPlayer* player, bool muted ) {
	chatMuted[ player->entityNumber ] = muted;
	const char* message = muted ? "rules/messages/textmuted" : "rules/messages/textunmuted";
	gameLocal.Printf( "%s: %s\n", ClientName( player ), Etqw_Localize( message ) );
	Etqw_HudAddMessage( player, Etqw_Localize( message ) );
}

bool Etqw_IsPlayableMap( const char* name ) {
	return FindMapMetaData( name ) != NULL;
}

const char* Etqw_ServerConfigFile( const char* name ) {
	LoadMapMetaData();
	for ( int i = 0; i < serverConfigNames.Num(); i++ ) {
		if ( serverConfigNames[ i ].Icmp( name ) == 0 ) {
			return serverConfigFiles[ i ].c_str();
		}
	}
	return "";
}

bool Etqw_IsClientBanned( const char* address ) {
	idStr host = address;
	int port = host.Find( ':' );
	if ( port >= 0 ) {
		host = host.Left( port );
	}
	time_t now = time( NULL );
	for ( int i = bans.Num() - 1; i >= 0; i-- ) {
		if ( bans[ i ].expires != 0 && bans[ i ].expires <= now ) {
			bans.RemoveIndex( i );
			continue;
		}
		if ( bans[ i ].address.Length() > 0 && bans[ i ].address.Cmp( host ) == 0 ) {
			return true;
		}
	}
	return false;
}

void Etqw_SetPendingClientAddress( const char* address ) {
	pendingAddress = address;
	int port = pendingAddress.Find( ':' );
	if ( port >= 0 ) {
		pendingAddress = pendingAddress.Left( port );
	}
}

void Etqw_ClientConnected( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	clientAddresses[ clientNum ] = pendingAddress;
	pendingAddress.Clear();
	chatMuted[ clientNum ] = false;
	Etqw_AdminClientConnected( clientNum );
}

bool Etqw_IsChatMuted( int clientNum ) {
	return clientNum >= 0 && clientNum < MAX_CLIENTS && chatMuted[ clientNum ];
}

class etqwCallVoteFinalizer : public etqwVoteFinalizer {
public:
	etqwCallVoteFinalizer( const callVote_t* _vote, const char* _arg, int _value, idPlayer* _player ) {
		vote = _vote;
		arg = _arg;
		value = _value;
		player = _player;
	}

	virtual void OnVoteCompleted( bool passed ) const {
		if ( !passed ) {
			return;
		}
		switch ( vote->action ) {
			case CVA_MAP:
				cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "set si_rules sdGameRulesObjective\nspawnServer %s\n", arg.c_str() ) );
				break;
			case CVA_STOPWATCH_MAP:
				cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "set si_rules sdGameRulesStopWatch\nspawnServer %s\n", arg.c_str() ) );
				break;
			case CVA_CAMPAIGN:
				if ( Etqw_SetCampaign( arg ) ) {
					cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "set si_rules sdGameRulesCampaign\nspawnServer %s\n", Etqw_CampaignMap( 0 ) ) );
				}
				break;
			case CVA_CAMPAIGN_RESET:
				Etqw_RestartCampaign();
				break;
			case CVA_SERVER_MODE:
				cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "exec %s\n", arg.c_str() ) );
				break;
			case CVA_MUTE: {
				idPlayer* other = player.GetEntity();
				if ( other == NULL || Etqw_AdminPlayerProtected( other, "noMute" ) ) {
					break;
				}
				Etqw_SetChatMuted( other, true );
				break;
			}
			case CVA_SHUFFLE_XP:
				Etqw_ShuffleTeams( ETQW_SHUFFLE_XP );
				break;
			case CVA_SHUFFLE_RANDOM:
				Etqw_ShuffleTeams( ETQW_SHUFFLE_RANDOM );
				break;
			case CVA_SWAP:
				Etqw_ShuffleTeams( ETQW_SHUFFLE_SWAP );
				break;
			case CVA_CVAR:
				cvarSystem->SetCVarInteger( vote->cvar, value );
				break;
			case CVA_KICK: {
				idPlayer* other = player.GetEntity();
				if ( other == NULL || other->entityNumber == gameLocal.localClientNum ) {
					break;
				}
				if ( Etqw_AdminPlayerProtected( other, "noBan" ) ) {
					break;
				}
				KickClient( other );
				break;
			}
			case CVA_RESTART:
				Etqw_RestartMap();
				break;
		}
	}

private:
	const callVote_t*		vote;
	idStr					arg;
	int						value;
	idEntityPtr< idPlayer >	player;
};

static int CountValues( const callVoteValue_t* values ) {
	int count = 0;
	while ( values[ count ].text != NULL ) {
		count++;
	}
	return count;
}

static etqwPlayerVote* ExecuteCallVote( const callVote_t& callVote, const idCmdArgs& args, idPlayer* player ) {
	idStrList parms;
	idStr arg;
	int value = 0;
	idPlayer* other = NULL;
	switch ( callVote.action ) {
		case CVA_CAMPAIGN: {
			const mapMetaData_t* data = FindMetaData( campaignMetaData, args.Argv( 2 ) );
			if ( args.Argc() < 3 || data == NULL ) {
				return NULL;
			}
			parms.Append( data->prettyName );
			arg = data->name;
			break;
		}
		case CVA_SERVER_MODE: {
			LoadMapMetaData();
			int config = -1;
			for ( int i = 0; i < serverConfigNames.Num(); i++ ) {
				if ( serverConfigNames[ i ].Icmp( args.Argv( 2 ) ) == 0 ) {
					config = i;
				}
			}
			if ( args.Argc() < 3 || config < 0 ) {
				return NULL;
			}
			parms.Append( serverConfigNames[ config ] );
			arg = serverConfigFiles[ config ];
			break;
		}
		case CVA_MAP:
		case CVA_STOPWATCH_MAP: {
			const mapMetaData_t* data = FindMapMetaData( args.Argv( 2 ) );
			if ( args.Argc() < 3 || data == NULL ) {
				return NULL;
			}
			parms.Append( data->prettyName );
			arg = data->name;
			break;
		}
		case CVA_CVAR: {
			value = atoi( args.Argv( 2 ) );
			if ( args.Argc() < 3 || value < 0 || value >= CountValues( callVote.values ) ) {
				return NULL;
			}
			parms.Append( Etqw_Localize( callVote.values[ value ].text ) );
			value = callVote.values[ value ].value;
			break;
		}
		case CVA_KICK:
		case CVA_MUTE: {
			if ( args.Argc() < 3 ) {
				return NULL;
			}
			idEntityPtr< idEntity > target;
			target.SetSpawnId( atoi( args.Argv( 2 ) ) );
			idEntity* ent = target.GetEntity();
			if ( ent == NULL || !ent->IsType( idPlayer::Type ) || ent == player ) {
				return NULL;
			}
			other = static_cast< idPlayer* >( ent );
			parms.Append( ClientName( other ) );
			break;
		}
		default:
			break;
	}
	etqwPlayerVote* vote = Etqw_AllocVote();
	if ( vote == NULL ) {
		return NULL;
	}
	vote->MakeGlobalVote();
	vote->SetText( callVote.textKey );
	for ( int i = 0; i < parms.Num(); i++ ) {
		vote->AddTextParm( parms[ i ] );
	}
	vote->SetFinalizer( new etqwCallVoteFinalizer( &callVote, arg, value, other ) );
	return vote;
}

static bool VoteAvailable( const callVote_t& callVote ) {
	return callVote.action != CVA_CAMPAIGN_RESET || Etqw_RulesIsCampaign();
}

static bool CanUseVote( idPlayer* player ) {
	if ( si_disableVoting.GetBool() || player == NULL ) {
		return false;
	}
	return gameLocal.time > nextCallVoteTime[ player->entityNumber ];
}

int Etqw_NextCallVoteTime( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return 0;
	}
	return nextCallVoteTime[ clientNum ];
}

static void PerformCallVote( const idCmdArgs& args, idPlayer* player ) {
	const callVote_t* callVote = NULL;
	for ( int i = 0; i < NUM_CALLVOTES; i++ ) {
		if ( idStr::Icmp( callVotes[ i ].command, args.Argv( 1 ) ) == 0 ) {
			callVote = &callVotes[ i ];
			break;
		}
	}
	if ( callVote == NULL || !VoteAvailable( *callVote ) ) {
		gameLocal.Printf( "unknown vote '%s'\n", args.Argv( 1 ) );
		return;
	}
	if ( !CanUseVote( player ) || !Etqw_AdminCanCallVote( player, callVote->command ) ) {
		gameLocal.Printf( "callvote %s: voting is not allowed now\n", callVote->command );
		return;
	}
	etqwPlayerVote* vote = ExecuteCallVote( *callVote, args, player );
	if ( vote == NULL ) {
		gameLocal.Printf( "callvote %s: invalid option '%s'\n", callVote->command, args.Argv( 2 ) );
		return;
	}
	nextCallVoteTime[ player->entityNumber ] = gameLocal.time + SEC2MS( g_voteWait.GetFloat() * 60.0f );
	vote->Start( player );
	vote->Vote( player, true );
}

int Etqw_NumCallVotes( void ) {
	return NUM_CALLVOTES;
}

bool Etqw_CanUseCallVote( int index, idPlayer* player ) {
	return index >= 0 && index < NUM_CALLVOTES && VoteAvailable( callVotes[ index ] ) && CanUseVote( player ) && Etqw_AdminCanCallVote( player, callVotes[ index ].command );
}

idStr Etqw_CallVoteTitle( int index ) {
	return Etqw_Localize( callVotes[ index ].title );
}

void Etqw_CallVoteOptions( int index, idStrList& titles, idStrList& values ) {
	titles.Clear();
	values.Clear();
	const callVote_t& callVote = callVotes[ index ];
	if ( callVote.action == CVA_MAP || callVote.action == CVA_STOPWATCH_MAP || callVote.action == CVA_CAMPAIGN ) {
		LoadMapMetaData();
		const idList< mapMetaData_t >& list = callVote.action == CVA_CAMPAIGN ? campaignMetaData : mapMetaData;
		for ( int i = 0; i < list.Num(); i++ ) {
			titles.Append( list[ i ].prettyName );
			values.Append( list[ i ].name );
		}
	} else if ( callVote.action == CVA_SERVER_MODE ) {
		LoadMapMetaData();
		for ( int i = 0; i < serverConfigNames.Num(); i++ ) {
			titles.Append( serverConfigNames[ i ] );
			values.Append( serverConfigNames[ i ] );
		}
	} else if ( callVote.action == CVA_CVAR ) {
		for ( int i = 0; callVote.values[ i ].text != NULL; i++ ) {
			titles.Append( Etqw_Localize( callVote.values[ i ].text ) );
			values.Append( va( "%d", i ) );
		}
	} else if ( callVote.action == CVA_KICK || callVote.action == CVA_MUTE ) {
		for ( int i = 0; i < MAX_CLIENTS; i++ ) {
			idPlayer* player = VoteClient( i );
			if ( player == NULL || i == gameLocal.localClientNum ) {
				continue;
			}
			titles.Append( ClientName( player ) );
			values.Append( va( "%d", gameLocal.GetSpawnId( player ) ) );
		}
	}
}

void Etqw_CallVoteOptionImages( int index, idStrList& images ) {
	images.Clear();
	const callVote_t& callVote = callVotes[ index ];
	if ( callVote.action != CVA_MAP && callVote.action != CVA_STOPWATCH_MAP && callVote.action != CVA_CAMPAIGN ) {
		return;
	}
	LoadMapMetaData();
	const idList< mapMetaData_t >& list = callVote.action == CVA_CAMPAIGN ? campaignMetaData : mapMetaData;
	for ( int i = 0; i < list.Num(); i++ ) {
		idStr thumb = list[ i ].thumb;
		thumb.StripFileExtension();
		images.Append( thumb );
	}
}

const char* Etqw_CallVoteCommand( int index ) {
	return callVotes[ index ].command;
}

void Etqw_ServerConfigNames( idStrList& names ) {
	LoadMapMetaData();
	names = serverConfigNames;
}

static void Etqw_Callvote_f( const idCmdArgs& args );

void Etqw_ExecCallVote( int index, const char* value ) {
	idCmdArgs args;
	args.AppendArg( "callvote" );
	args.AppendArg( callVotes[ index ].command );
	if ( value != NULL && value[ 0 ] != '\0' ) {
		args.AppendArg( value );
	}
	Etqw_Callvote_f( args );
}

static void Etqw_Callvote_f( const idCmdArgs& args ) {
	if ( args.Argc() < 2 ) {
		gameLocal.Printf( "usage: callvote <vote> [option], listVotes lists the votes\n" );
		return;
	}
	if ( gameLocal.isClient ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_CALLVOTE );
		msg.WriteByte( args.Argc() - 1 );
		for ( int i = 1; i < args.Argc(); i++ ) {
			msg.WriteString( args.Argv( i ) );
		}
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player == NULL ) {
		return;
	}
	PerformCallVote( args, player );
}

static void Etqw_Vote_f( const idCmdArgs& args ) {
	const char* message = args.Argv( 1 );
	bool result;
	if ( message[ 0 ] == 'y' ) {
		result = true;
	} else if ( message[ 0 ] == 'n' ) {
		result = false;
	} else {
		gameLocal.Warning( "Unknown vote '%s'", message );
		return;
	}
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player == NULL ) {
		return;
	}
	etqwPlayerVote* vote = Etqw_GetActiveVote( player );
	if ( vote == NULL ) {
		gameLocal.Printf( "No vote active\n" );
		return;
	}
	if ( gameLocal.isClient ) {
		vote->SetVoteState( gameLocal.localClientNum, result ? etqwPlayerVote::VS_YES : etqwPlayerVote::VS_NO );
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		InitVoteMessage( msg, buffer, sizeof( buffer ), VM_VOTE );
		msg.WriteShort( vote->GetIndex() );
		msg.WriteInt( vote->GetEndTime() );
		msg.WriteBits( result ? 1 : 0, 1 );
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}
	vote->Vote( player, result );
}

static void Etqw_ListVotes_f( const idCmdArgs& args ) {
	for ( int i = 0; i < NUM_CALLVOTES; i++ ) {
		if ( !VoteAvailable( callVotes[ i ] ) ) {
			continue;
		}
		gameLocal.Printf( "\"%s\"\t\"%d\"\n", callVotes[ i ].command, Etqw_AdminVoteLevel( callVotes[ i ].command ) );
	}
}

class etqwComplaintFinalizer : public etqwVoteFinalizer {
public:
	etqwComplaintFinalizer( idPlayer* _player, idPlayer* _attacker ) {
		player = _player;
		attacker = _attacker;
	}

	virtual void OnVoteCompleted( bool passed ) const {
		idPlayer* victim = player.GetEntity();
		idPlayer* killer = attacker.GetEntity();
		if ( victim == NULL || killer == NULL ) {
			return;
		}
		idStrList parms;
		parms.Append( ClientName( victim ) );
		if ( !passed ) {
			if ( !Etqw_IsBot( killer->entityNumber ) ) {
				Etqw_HudAddMessage( killer, Etqw_LocalizeArgs( "game/tkforgiven", parms ) );
			}
			return;
		}
		if ( killer->entityNumber == gameLocal.localClientNum ) {
			return;
		}
		Etqw_HudAddMessage( killer, Etqw_LocalizeArgs( "game/complaint", parms ) );
		int clientNum = killer->entityNumber;
		complaintCount[ clientNum ]++;
		gameLocal.Printf( "complaint against %s, %d of %d\n", ClientName( killer ), complaintCount[ clientNum ], g_complaintLimit.GetInteger() );
		if ( g_complaintLimit.GetInteger() <= 0 || complaintCount[ clientNum ] < g_complaintLimit.GetInteger() ) {
			return;
		}
		complaintCount[ clientNum ] = 0;
		gameLocal.Printf( "too many complaints against %s\n", ClientName( killer ) );
		KickClient( killer );
	}

private:
	idEntityPtr< idPlayer >	player;
	idEntityPtr< idPlayer >	attacker;
};

void Etqw_PlayerTeamKilled( idPlayer* victim, idEntity* attacker ) {
	etqwGameRules* rules = Etqw_GetRules();
	if ( gameLocal.isClient || rules == NULL || rules->GetState() != etqwGameRules::GS_GAMEON ) {
		return;
	}
	if ( attacker == NULL || attacker == victim || !attacker->IsType( idPlayer::Type ) || attacker->etqwGameTeam == NULL || attacker->etqwGameTeam != victim->etqwGameTeam ) {
		return;
	}
	if ( Etqw_IsBot( victim->entityNumber ) || !gameLocal.userInfo[ victim->entityNumber ].GetBool( "ui_showComplaints", "1" ) ) {
		return;
	}
	const idDeclEtqwGeneric* damage = Etqw_FindGenericDecl( "damageDef", Etqw_CurrentPlayerDamage() );
	if ( damage != NULL ) {
		if ( damage->dict.GetBool( "no_complaint" ) ) {
			return;
		}
		const char* cvar = damage->dict.GetString( "team_kill_cvar" );
		if ( cvar[ 0 ] != '\0' && cvarSystem->Find( cvar ) != NULL && !cvarSystem->GetCVarBool( cvar ) ) {
			return;
		}
	}
	etqwPlayerVote* vote = Etqw_AllocVote();
	if ( vote == NULL ) {
		return;
	}
	vote->DisableFinishMessage();
	vote->MakePrivateVote( victim );
	vote->Tag( ETQW_VI_TEAMKILL_COMPLAINT, victim );
	vote->SetText( "teamkill_complaint" );
	vote->SetFinalizer( new etqwComplaintFinalizer( victim, static_cast< idPlayer* >( attacker ) ) );
	vote->Start( NULL );
}

void Etqw_VotesServerMessage( int clientNum, int id, const idBitMsg& msg ) {
	idPlayer* player = VoteClient( clientNum );
	if ( player == NULL ) {
		return;
	}
	if ( id == GAME_RELIABLE_MESSAGE_ETQW_CALLVOTE ) {
		idCmdArgs args;
		args.AppendArg( "callvote" );
		int count = msg.ReadByte();
		for ( int i = 0; i < count; i++ ) {
			char buffer[ MAX_STRING_CHARS ];
			msg.ReadString( buffer, sizeof( buffer ) );
			args.AppendArg( buffer );
		}
		PerformCallVote( args, player );
		return;
	}
	if ( msg.ReadByte() != VM_VOTE ) {
		return;
	}
	int index = msg.ReadShort();
	int endTime = msg.ReadInt();
	bool result = msg.ReadBits( 1 ) != 0;
	if ( index < 0 || index >= ETQW_MAX_VOTES || votes[ index ] == NULL || votes[ index ]->GetEndTime() != endTime ) {
		return;
	}
	votes[ index ]->Vote( player, result );
}

void Etqw_VotesClientMessage( const idBitMsg& msg ) {
	int type = msg.ReadByte();
	int index = msg.ReadShort();
	if ( index < 0 || index >= ETQW_MAX_VOTES ) {
		return;
	}
	if ( type == VM_CREATE ) {
		int caller = msg.ReadByte();
		etqwPlayerVote* vote = AllocVoteAt( index );
		vote->SetEndTime( msg.ReadInt() );
		int yes = msg.ReadByte();
		int no = msg.ReadByte();
		for ( int i = 0; i < yes; i++ ) {
			vote->CountVote( true );
		}
		for ( int i = 0; i < no; i++ ) {
			vote->CountVote( false );
		}
		int state = msg.ReadByte();
		vote->SetVoteState( gameLocal.localClientNum, caller == gameLocal.localClientNum ? etqwPlayerVote::VS_YES : static_cast< etqwPlayerVote::voteState_t >( state ) );
		char buffer[ MAX_STRING_CHARS ];
		msg.ReadString( buffer, sizeof( buffer ) );
		vote->SetFinalText( buffer );
		activeVotes.Append( vote );
		gameLocal.Printf( "vote %d started by client %d: %s\n", index, caller, buffer );
	} else if ( type == VM_FREE ) {
		int result = msg.ReadByte();
		if ( result != 0 ) {
			Etqw_HudAddChatLine( Etqw_Localize( result == 1 ? "votes/finished/success" : "votes/finished/failed" ) );
			UI_AddChatLine( UI_CHAT_MODE_SAY, va( "Server: %s", Etqw_Localize( result == 1 ? "votes/finished/success" : "votes/finished/failed" ) ) );
		}
		FreeVote( index, 0 );
	} else if ( type == VM_VOTE && votes[ index ] != NULL ) {
		votes[ index ]->CountVote( msg.ReadBits( 1 ) != 0 );
	}
}

void Etqw_VotesClientLeft( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	nextCallVoteTime[ clientNum ] = 0;
	complaintCount[ clientNum ] = 0;
	chatMuted[ clientNum ] = false;
}

void Etqw_VotesMapShutdown( void ) {
	for ( int i = 0; i < ETQW_MAX_VOTES; i++ ) {
		FreeVote( i, 0 );
	}
	activeVotes.Clear();
}

void Etqw_VotesInit( void ) {
	LoadBans();
	cmdSystem->AddCommand( "callvote", Etqw_Callvote_f, CMD_FL_GAME, "calls a vote: callvote <vote> [option]" );
	cmdSystem->AddCommand( "vote", Etqw_Vote_f, CMD_FL_GAME, "send your vote response: vote y | n" );
	cmdSystem->AddCommand( "listVotes", Etqw_ListVotes_f, CMD_FL_GAME, "lists the votes callvote accepts" );
}
