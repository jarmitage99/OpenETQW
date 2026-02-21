#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "Game_local.h"
#include "Player.h"
#include "framework/async/NetworkSystem.h"

#include "etqw/EtqwTeams.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwVotes.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Program.h"

using etqwScript::sdProgram;
using etqwScript::EventArgEntity;

static const int ETQW_MAX_FIRETEAMS = 8;
static const int ETQW_MAX_FIRETEAM_TEAMS = 2;
static const int ETQW_MAX_MISSION_TEAM_PLAYERS = 8;

static const char* fireTeamNames[ ETQW_MAX_FIRETEAMS ] = {
	"Alpha",
	"Beta",
	"Gamma",
	"Delta",
	"Epsilon",
	"Zeta",
	"Eta",
	"Theta"
};

struct etqwFireTeam_t {
	idList< int >			members;
	bool					isPrivate;
	idStr					name;
	idStr					defaultName;
};

static etqwFireTeam_t		fireTeams[ ETQW_MAX_FIRETEAM_TEAMS ][ ETQW_MAX_FIRETEAMS ];
static etqwFireTeam_t*		playerFireTeams[ MAX_CLIENTS ];

static idPlayer* FireTeamClient( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return NULL;
	}
	idEntity* ent = gameLocal.entities[ clientNum ];
	return ent != NULL && ent->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( ent ) : NULL;
}

static idPlayer* FireTeamCommander( const etqwFireTeam_t& fireTeam ) {
	return fireTeam.members.Num() > 0 ? FireTeamClient( fireTeam.members[ 0 ] ) : NULL;
}

static void CallPlayerFunction( idPlayer* player, const char* name ) {
	etqwScript::idScriptObject* object = player != NULL ? player->GetEtqwScriptObject() : NULL;
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( name ) : NULL;
	if ( func == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper helper;
	object->CallNonBlockingScriptEvent( func, helper );
}

static void SetPlayerFireTeam( int clientNum, etqwFireTeam_t* fireTeam ) {
	playerFireTeams[ clientNum ] = fireTeam;
	CallPlayerFunction( FireTeamClient( clientNum ), "OnFireTeamJoined" );
}

etqwFireTeam_t* Etqw_PlayerFireTeam( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return NULL;
	}
	return playerFireTeams[ clientNum ];
}

static etqwFireTeam_t* TeamFireTeam( idPlayer* player, int index ) {
	etqwTeamInfo* team = player->etqwGameTeam;
	if ( team == NULL || team->GetIndex() < 0 || team->GetIndex() >= ETQW_MAX_FIRETEAM_TEAMS || index < 0 || index >= ETQW_MAX_FIRETEAMS ) {
		return NULL;
	}
	return &fireTeams[ team->GetIndex() ][ index ];
}

static void WriteFireTeam( int team, int index, int to ) {
	const etqwFireTeam_t& fireTeam = fireTeams[ team ][ index ];
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	msg.Init( buffer, sizeof( buffer ) );
	msg.BeginWriting();
	msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_FIRETEAM );
	msg.WriteByte( team );
	msg.WriteByte( index );
	msg.WriteBits( fireTeam.isPrivate ? 1 : 0, 1 );
	msg.WriteString( fireTeam.name.c_str() );
	msg.WriteByte( fireTeam.members.Num() );
	for ( int i = 0; i < fireTeam.members.Num(); i++ ) {
		msg.WriteByte( fireTeam.members[ i ] );
	}
	networkSystem->ServerSendReliableMessage( to, msg );
}

static void SendFireTeam( const etqwFireTeam_t& fireTeam ) {
	if ( !gameLocal.isServer ) {
		return;
	}
	int offset = static_cast< int >( &fireTeam - &fireTeams[ 0 ][ 0 ] );
	WriteFireTeam( offset / ETQW_MAX_FIRETEAMS, offset % ETQW_MAX_FIRETEAMS, -1 );
}

void Etqw_FireTeamsSendState( int clientNum ) {
	for ( int t = 0; t < ETQW_MAX_FIRETEAM_TEAMS; t++ ) {
		for ( int i = 0; i < ETQW_MAX_FIRETEAMS; i++ ) {
			WriteFireTeam( t, i, clientNum );
		}
	}
}

void Etqw_FireTeamClientMessage( const idBitMsg& msg ) {
	int team = msg.ReadByte();
	int index = msg.ReadByte();
	bool isPrivate = msg.ReadBits( 1 ) != 0;
	char name[ MAX_STRING_CHARS ];
	msg.ReadString( name, sizeof( name ) );
	idList< int > members;
	int count = msg.ReadByte();
	for ( int i = 0; i < count; i++ ) {
		members.Append( msg.ReadByte() );
	}
	if ( team >= ETQW_MAX_FIRETEAM_TEAMS || index >= ETQW_MAX_FIRETEAMS ) {
		return;
	}
	etqwFireTeam_t& fireTeam = fireTeams[ team ][ index ];
	idPlayer* oldLeader = FireTeamCommander( fireTeam );
	idList< int > oldMembers = fireTeam.members;
	fireTeam.isPrivate = isPrivate;
	fireTeam.name = name;
	fireTeam.members = members;
	for ( int i = 0; i < oldMembers.Num(); i++ ) {
		if ( members.FindIndex( oldMembers[ i ] ) == -1 && oldMembers[ i ] < MAX_CLIENTS && playerFireTeams[ oldMembers[ i ] ] == &fireTeam ) {
			SetPlayerFireTeam( oldMembers[ i ], NULL );
		}
	}
	for ( int i = 0; i < members.Num(); i++ ) {
		if ( members[ i ] < MAX_CLIENTS && playerFireTeams[ members[ i ] ] != &fireTeam ) {
			SetPlayerFireTeam( members[ i ], &fireTeam );
		}
	}
	idPlayer* newLeader = FireTeamCommander( fireTeam );
	if ( newLeader != NULL && newLeader != oldLeader && oldLeader != NULL ) {
		CallPlayerFunction( newLeader, "OnFireTeamBecomeLeader" );
	}
}

static void FireTeamCommand( idPlayer* player, const idCmdArgs& args );

void Etqw_FireTeamServerMessage( int clientNum, const idBitMsg& msg ) {
	char text[ MAX_STRING_CHARS ];
	msg.ReadString( text, sizeof( text ) );
	idPlayer* player = FireTeamClient( clientNum );
	if ( player == NULL ) {
		return;
	}
	idCmdArgs command;
	command.TokenizeString( va( "fireteam %s", text ), false );
	FireTeamCommand( player, command );
}

static void SetFireTeamPrivate( etqwFireTeam_t& fireTeam, bool isPrivate ) {
	fireTeam.isPrivate = isPrivate;
	SendFireTeam( fireTeam );
}

static void AddMember( etqwFireTeam_t& fireTeam, int clientNum ) {
	if ( fireTeam.members.FindIndex( clientNum ) != -1 ) {
		return;
	}
	if ( fireTeam.members.Num() == ETQW_MAX_MISSION_TEAM_PLAYERS ) {
		gameLocal.Printf( "fireteam %s is full\n", fireTeam.name.c_str() );
		return;
	}
	fireTeam.members.Append( clientNum );
	SetPlayerFireTeam( clientNum, &fireTeam );
	SendFireTeam( fireTeam );
}

static void Disband( etqwFireTeam_t& fireTeam );

static void RemoveMember( etqwFireTeam_t& fireTeam, int clientNum ) {
	idPlayer* oldLeader = FireTeamCommander( fireTeam );
	fireTeam.members.Remove( clientNum );
	SetPlayerFireTeam( clientNum, NULL );
	idPlayer* newLeader = FireTeamCommander( fireTeam );
	bool leaderValid = true;
	if ( newLeader != NULL && newLeader != oldLeader ) {
		if ( Etqw_IsBot( newLeader->entityNumber ) ) {
			leaderValid = false;
			for ( int i = 1; i < fireTeam.members.Num(); i++ ) {
				idPlayer* member = FireTeamClient( fireTeam.members[ i ] );
				if ( member != NULL && !Etqw_IsBot( member->entityNumber ) ) {
					idSwap( fireTeam.members[ 0 ], fireTeam.members[ i ] );
					newLeader = member;
					leaderValid = true;
					break;
				}
			}
		}
		if ( leaderValid ) {
			CallPlayerFunction( newLeader, "OnFireTeamBecomeLeader" );
		}
	}
	if ( !leaderValid || fireTeam.members.Num() == 0 ) {
		Disband( fireTeam );
	}
	if ( fireTeam.members.Num() == 0 ) {
		fireTeam.name = fireTeam.defaultName;
	}
	SendFireTeam( fireTeam );
}

class etqwFireTeamInviteFinalizer : public etqwVoteFinalizer {
public:
	etqwFireTeamInviteFinalizer( idPlayer* _player, etqwFireTeam_t* _fireTeam ) {
		player = _player;
		fireTeam = _fireTeam;
	}

	virtual void OnVoteCompleted( bool passed ) const {
		idPlayer* other = player.GetEntity();
		if ( !passed || other == NULL || other->etqwGameTeam == NULL || fireTeam->members.Num() == 0 || Etqw_PlayerFireTeam( other->entityNumber ) != NULL ) {
			gameLocal.Printf( "fireteam invite declined\n" );
			return;
		}
		AddMember( *fireTeam, other->entityNumber );
		gameLocal.Printf( "fireteam invite accepted: %s joined %s\n", other->name.c_str(), fireTeam->name.c_str() );
	}

	etqwFireTeam_t* GetFireTeam( void ) const { return fireTeam; }

private:
	idEntityPtr< idPlayer >	player;
	etqwFireTeam_t*			fireTeam;
};

static void CancelInvites( etqwFireTeam_t& fireTeam ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = FireTeamClient( i );
		etqwPlayerVote* vote = player != NULL ? Etqw_FindVote( ETQW_VI_FIRETEAM_INVITE, player ) : NULL;
		if ( vote != NULL && static_cast< etqwFireTeamInviteFinalizer* >( vote->GetFinalizer() )->GetFireTeam() == &fireTeam ) {
			Etqw_CancelVote( ETQW_VI_FIRETEAM_INVITE, player );
		}
	}
}

static void Disband( etqwFireTeam_t& fireTeam ) {
	CancelInvites( fireTeam );
	while ( fireTeam.members.Num() > 0 ) {
		RemoveMember( fireTeam, fireTeam.members[ fireTeam.members.Num() > 1 ? 1 : 0 ] );
	}
}

static void PromoteMember( etqwFireTeam_t& fireTeam, int clientNum ) {
	if ( Etqw_IsBot( clientNum ) ) {
		return;
	}
	int index = fireTeam.members.FindIndex( clientNum );
	if ( index == -1 ) {
		return;
	}
	idPlayer* oldLeader = FireTeamCommander( fireTeam );
	fireTeam.members.RemoveIndex( index );
	fireTeam.members.Insert( clientNum );
	idPlayer* newLeader = FireTeamCommander( fireTeam );
	if ( newLeader != NULL && oldLeader != NULL && newLeader != oldLeader ) {
		CallPlayerFunction( newLeader, "OnFireTeamBecomeLeader" );
	}
	SendFireTeam( fireTeam );
}

static idPlayer* ClientByName( const char* name ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = FireTeamClient( i );
		if ( player == NULL ) {
			continue;
		}
		idStr userName = Etqw_UserInfoName( i, "" );
		userName.RemoveColors();
		if ( userName.Icmp( name ) == 0 || player->name.Icmp( name ) == 0 ) {
			return player;
		}
	}
	return NULL;
}

static void Invite( etqwFireTeam_t& fireTeam, idPlayer* other ) {
	idPlayer* leader = FireTeamCommander( fireTeam );
	if ( leader == NULL ) {
		return;
	}
	if ( Etqw_PlayerFireTeam( other->entityNumber ) != NULL ) {
		gameLocal.Printf( "%s is already in a fireteam\n", other->name.c_str() );
		return;
	}
	if ( leader->etqwGameTeam != other->etqwGameTeam ) {
		gameLocal.Printf( "%s is on the other team\n", other->name.c_str() );
		return;
	}
	if ( fireTeam.members.Num() >= ETQW_MAX_MISSION_TEAM_PLAYERS ) {
		gameLocal.Printf( "fireteam %s is full\n", fireTeam.name.c_str() );
		return;
	}
	if ( Etqw_IsBot( other->entityNumber ) ) {
		AddMember( fireTeam, other->entityNumber );
		return;
	}
	etqwPlayerVote* vote = Etqw_AllocVote();
	if ( vote == NULL ) {
		return;
	}
	vote->DisableFinishMessage();
	vote->MakePrivateVote( other );
	vote->Tag( ETQW_VI_FIRETEAM_INVITE, other );
	vote->SetText( "fireteam_invite" );
	vote->AddTextParm( Etqw_UserInfoName( leader->entityNumber, "player" ) );
	vote->SetFinalizer( new etqwFireTeamInviteFinalizer( other, &fireTeam ) );
	vote->Start( NULL );
	gameLocal.Printf( "fireteam invite: %s invited %s to %s\n", leader->name.c_str(), other->name.c_str(), fireTeam.name.c_str() );
}

static bool IsCommander( const etqwFireTeam_t* fireTeam, const idPlayer* player ) {
	return fireTeam != NULL && FireTeamCommander( *fireTeam ) == player;
}

class etqwFireTeamProposeFinalizer : public etqwVoteFinalizer {
public:
	etqwFireTeamProposeFinalizer( idPlayer* _player, etqwFireTeam_t* _fireTeam, idPlayer* _leader ) {
		player = _player;
		fireTeam = _fireTeam;
		leader = _leader;
	}

	virtual void OnVoteCompleted( bool passed ) const {
		idPlayer* other = player.GetEntity();
		idPlayer* commander = leader.GetEntity();
		if ( !passed || other == NULL || commander == NULL || fireTeam->members.Num() == 0 || !IsCommander( fireTeam, commander ) ) {
			return;
		}
		Invite( *fireTeam, other );
	}

private:
	idEntityPtr< idPlayer >	player;
	etqwFireTeam_t*			fireTeam;
	idEntityPtr< idPlayer >	leader;
};

static void Propose( etqwFireTeam_t& fireTeam, idPlayer* other, idPlayer* member ) {
	idPlayer* leader = FireTeamCommander( fireTeam );
	if ( leader == NULL ) {
		return;
	}
	if ( leader == member ) {
		Invite( fireTeam, other );
		return;
	}
	if ( Etqw_PlayerFireTeam( other->entityNumber ) != NULL || leader->etqwGameTeam != other->etqwGameTeam || fireTeam.members.Num() >= ETQW_MAX_MISSION_TEAM_PLAYERS ) {
		return;
	}
	etqwPlayerVote* vote = Etqw_AllocVote();
	if ( vote == NULL ) {
		return;
	}
	vote->DisableFinishMessage();
	vote->MakePrivateVote( leader );
	vote->Tag( ETQW_VI_FIRETEAM_PROPOSE, other );
	vote->SetText( "fireteam_propose" );
	vote->AddTextParm( Etqw_UserInfoName( member->entityNumber, "player" ) );
	vote->AddTextParm( Etqw_UserInfoName( other->entityNumber, "player" ) );
	vote->SetFinalizer( new etqwFireTeamProposeFinalizer( other, &fireTeam, leader ) );
	vote->Start( member );
	gameLocal.Printf( "fireteam propose: %s proposed %s to %s\n", member->name.c_str(), other->name.c_str(), leader->name.c_str() );
}

static void FireTeamCommand( idPlayer* player, const idCmdArgs& args ) {
	const char* command = args.Argv( 1 );
	etqwFireTeam_t* fireTeam = Etqw_PlayerFireTeam( player->entityNumber );
	if ( idStr::Icmp( command, "create" ) == 0 ) {
		if ( fireTeam != NULL ) {
			return;
		}
		for ( int i = 0; i < ETQW_MAX_FIRETEAMS; i++ ) {
			etqwFireTeam_t* other = TeamFireTeam( player, i );
			if ( other == NULL || other->members.Num() > 0 ) {
				continue;
			}
			AddMember( *other, player->entityNumber );
			SetFireTeamPrivate( *other, true );
			return;
		}
	} else if ( idStr::Icmp( command, "join" ) == 0 ) {
		if ( fireTeam != NULL || args.Argc() < 3 ) {
			return;
		}
		etqwFireTeam_t* other = TeamFireTeam( player, atoi( args.Argv( 2 ) ) );
		if ( other == NULL ) {
			return;
		}
		if ( other->isPrivate ) {
			gameLocal.Printf( "fireteam %s is private\n", other->name.c_str() );
			return;
		}
		AddMember( *other, player->entityNumber );
	} else if ( idStr::Icmp( command, "leave" ) == 0 ) {
		if ( fireTeam != NULL ) {
			RemoveMember( *fireTeam, player->entityNumber );
		}
	} else if ( idStr::Icmp( command, "invite" ) == 0 ) {
		if ( fireTeam == NULL || !IsCommander( fireTeam, player ) ) {
			return;
		}
		idPlayer* other = ClientByName( args.Argv( 2 ) );
		if ( other != NULL ) {
			Invite( *fireTeam, other );
		}
	} else if ( idStr::Icmp( command, "propose" ) == 0 ) {
		if ( fireTeam == NULL ) {
			return;
		}
		idPlayer* other = ClientByName( args.Argv( 2 ) );
		if ( other == NULL ) {
			return;
		}
		if ( !IsCommander( fireTeam, player ) && Etqw_NumActiveVotes( ETQW_VI_FIRETEAM_PROPOSE, player ) > 3 ) {
			Etqw_HudAddMessage( player, Etqw_Localize( "fireteam/messages/proposethrottle" ) );
			return;
		}
		Propose( *fireTeam, other, player );
	} else if ( idStr::Icmp( command, "kick" ) == 0 ) {
		if ( !IsCommander( fireTeam, player ) ) {
			return;
		}
		idPlayer* other = ClientByName( args.Argv( 2 ) );
		if ( other == NULL || other == player || Etqw_PlayerFireTeam( other->entityNumber ) != fireTeam ) {
			return;
		}
		RemoveMember( *fireTeam, other->entityNumber );
	} else if ( idStr::Icmp( command, "disband" ) == 0 ) {
		if ( IsCommander( fireTeam, player ) ) {
			Disband( *fireTeam );
		}
	} else if ( idStr::Icmp( command, "promote" ) == 0 ) {
		if ( !IsCommander( fireTeam, player ) ) {
			return;
		}
		idPlayer* other = ClientByName( args.Argv( 2 ) );
		if ( other != NULL && Etqw_PlayerFireTeam( other->entityNumber ) == fireTeam ) {
			PromoteMember( *fireTeam, other->entityNumber );
		}
	} else if ( idStr::Icmp( command, "name" ) == 0 ) {
		if ( !IsCommander( fireTeam, player ) || args.Argc() < 3 ) {
			return;
		}
		idStr name = args.Argv( 2 );
		idStr baseName = name;
		name.RemoveColors();
		name.StripTrailingWhitespace();
		name.StripLeading( ' ' );
		if ( name.Length() == 0 ) {
			return;
		}
		for ( int i = 0; i < ETQW_MAX_FIRETEAMS; i++ ) {
			etqwFireTeam_t* other = TeamFireTeam( player, i );
			idStr otherName = other->name;
			otherName.RemoveColors();
			otherName.StripTrailingWhitespace();
			otherName.StripLeading( ' ' );
			if ( name.Icmp( otherName ) == 0 ) {
				return;
			}
			if ( other != fireTeam && name.Icmp( fireTeamNames[ i ] ) == 0 ) {
				return;
			}
		}
		fireTeam->name = baseName;
		SendFireTeam( *fireTeam );
	} else if ( idStr::Icmp( command, "private" ) == 0 || idStr::Icmp( command, "public" ) == 0 ) {
		if ( IsCommander( fireTeam, player ) ) {
			SetFireTeamPrivate( *fireTeam, idStr::Icmp( command, "private" ) == 0 );
		}
	} else {
		gameLocal.Printf( "usage: fireteam create | join <index> | leave | invite <name> | propose <name> | kick <name> | disband | promote <name> | name <name> | private | public\n" );
	}
}

static void Etqw_FireTeam_f( const idCmdArgs& args ) {
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player == NULL ) {
		return;
	}
	if ( gameLocal.isClient ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_FIRETEAM );
		msg.WriteString( args.Args( 1 ) );
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}
	FireTeamCommand( player, args );
}

void Etqw_FireTeamsMapShutdown( void ) {
	for ( int t = 0; t < ETQW_MAX_FIRETEAM_TEAMS; t++ ) {
		for ( int i = 0; i < ETQW_MAX_FIRETEAMS; i++ ) {
			fireTeams[ t ][ i ].members.Clear();
			fireTeams[ t ][ i ].isPrivate = false;
			fireTeams[ t ][ i ].name = fireTeamNames[ i ];
			fireTeams[ t ][ i ].defaultName = fireTeamNames[ i ];
		}
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		playerFireTeams[ i ] = NULL;
	}
}

bool Etqw_FireTeamInfo( int team, int index, idStr& name, bool& isPrivate, idList< int >& members ) {
	if ( team < 0 || team >= ETQW_MAX_FIRETEAM_TEAMS || index < 0 || index >= ETQW_MAX_FIRETEAMS ) {
		return false;
	}
	const etqwFireTeam_t& fireTeam = fireTeams[ team ][ index ];
	name = fireTeam.name;
	isPrivate = fireTeam.isPrivate;
	members = fireTeam.members;
	return true;
}

void Etqw_FireTeamsPlayerLeft( int clientNum ) {
	idPlayer* player = FireTeamClient( clientNum );
	if ( player != NULL ) {
		Etqw_CancelFireTeamVotesForPlayer( player );
	}
	etqwFireTeam_t* fireTeam = Etqw_PlayerFireTeam( clientNum );
	if ( fireTeam != NULL ) {
		RemoveMember( *fireTeam, clientNum );
	}
}

void Etqw_FireTeamsInit( void ) {
	Etqw_FireTeamsMapShutdown();
	cmdSystem->AddCommand( "fireteam", Etqw_FireTeam_f, CMD_FL_GAME, "perform fireteam related commands" );
}

ETQW_OBJECT_EVENT( idPlayer, isFireTeamLeader ) {
	sdProgram::ReturnBoolean( IsCommander( Etqw_PlayerFireTeam( self->entityNumber ), self ) );
}

ETQW_OBJECT_EVENT( idPlayer, sameFireTeam ) {
	idEntity* other = EventArgEntity( args, 0 );
	if ( other == NULL ) {
		sdProgram::ReturnBoolean( false );
		return;
	}
	etqwFireTeam_t* fireTeam = Etqw_PlayerFireTeam( self->entityNumber );
	sdProgram::ReturnBoolean( fireTeam != NULL && fireTeam == Etqw_PlayerFireTeam( other->entityNumber ) );
}
