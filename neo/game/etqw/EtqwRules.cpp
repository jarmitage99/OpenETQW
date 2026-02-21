#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/CmdSystem.h"
#include "framework/async/NetworkSystem.h"
#include "Game_local.h"
#include "Entity.h"
#include "Player.h"
#include "gamesys/SysCvar.h"

#include "etqw/EtqwRules.h"
#include "etqw/EtqwAAS.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwBotWorld.h"
#include "etqw/EtqwTasks.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwSpawn.h"
#include "etqw/EtqwVotes.h"
#include "etqw/EtqwProficiency.h"
#include "etqw/EtqwClasses.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Thread.h"

using etqwScript::sdProgram;
using etqwScript::sdScriptHelper;
using etqwScript::EventArgInt;
using etqwScript::EventArgFloat;
using etqwScript::EventArgBool;
using etqwScript::EventArgString;
using etqwScript::EventArgEntity;
using etqwScript::EventArgObject;

void Etqw_ClearEndGameStats( void );
void Etqw_EndGameStatsClientLeft( int clientNum );

idCVar g_warmup( "g_warmup", "0.5", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "length (in minutes) of the countdown before an ETQW match" );
idCVar g_nextMap( "g_nextMap", "", CVAR_GAME, "commands to run when the game review ends, the map restarts when it is empty" );
idCVar g_etqwGameReviewPause( "g_etqwGameReviewPause", "0.5", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "time (in minutes) of the score review after an ETQW match" );
idCVar si_minPlayers( "si_minPlayers", "6", CVAR_GAME | CVAR_SERVERINFO | CVAR_ARCHIVE | CVAR_INTEGER, "minimum players before an ETQW match starts" );
idCVar si_readyPercent( "si_readyPercent", "51", CVAR_GAME | CVAR_SERVERINFO | CVAR_ARCHIVE | CVAR_INTEGER, "percentage of players that need to ready up to start a match" );
idCVar si_adminStart( "si_adminStart", "0", CVAR_GAME | CVAR_SERVERINFO | CVAR_ARCHIVE | CVAR_BOOL, "admin required to start the match" );
idCVar g_autoReadyPercent( "g_autoReadyPercent", "50", CVAR_GAME | CVAR_FLOAT | CVAR_ARCHIVE, "Percentage of a full server that must be in game for auto ready to start" );
idCVar g_autoReadyWait( "g_autoReadyWait", "1", CVAR_GAME | CVAR_FLOAT | CVAR_ARCHIVE, "Length of time in minutes auto ready will wait before starting the countdown" );
idCVar si_teamForceBalance( "si_teamForceBalance", "1", CVAR_GAME | CVAR_SERVERINFO | CVAR_ARCHIVE | CVAR_BOOL, "Stop players from unbalancing teams" );
idCVar si_allowLateJoin( "si_allowLateJoin", "1", CVAR_GAME | CVAR_SERVERINFO | CVAR_ARCHIVE | CVAR_BOOL, "Enable/disable players joining a match in progress" );
idCVar g_teamSwitchDelay( "g_teamSwitchDelay", "5", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER, "Delay (in seconds) before player can change teams again" );

idCVar si_rules( "si_rules", "sdGameRulesObjective", CVAR_GAME | CVAR_SERVERINFO | CVAR_ARCHIVE, "ruleset for game: sdGameRulesObjective, sdGameRulesStopWatch or sdGameRulesCampaign" );
idCVar si_campaign( "si_campaign", "", CVAR_GAME | CVAR_SERVERINFO, "current active campaign" );
idCVar si_campaignInfo( "si_campaignInfo", "", CVAR_GAME | CVAR_SERVERINFO, "current campaign map info" );
idCVar g_stopWatchMode( "g_stopWatchMode", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER, "0 = the teams swap sides for the return match, 1 = they stay" );

enum rulesMode_t {
	RULES_OBJECTIVE,
	RULES_STOPWATCH,
	RULES_CAMPAIGN
};

static const int ETQW_MAX_RULES_TEAMS = 2;

struct etqwStopWatch_t {
	int					progression;
	int					timeToBeat;
	int					firstMatchWinner;
	int					attackers[ 2 ];
	int					defenders[ 2 ];
	float				attackerXP[ 2 ];
	idList< int >		objectiveTimes[ 2 ];
	bool				roundRestart;
};

struct etqwCampaign_t {
	idStr				name;
	idStrList			maps;
	int					mapIndex;
	int					wins[ ETQW_MAX_RULES_TEAMS ];
	idList< int >		mapWinners;
};

static rulesMode_t		rulesMode = RULES_OBJECTIVE;
static idStr			rulesMapName;
static etqwStopWatch_t	stopWatch;
static etqwCampaign_t	campaign;

static rulesMode_t RulesModeFromCvar( void ) {
	if ( idStr::Icmp( si_rules.GetString(), "sdGameRulesStopWatch" ) == 0 ) {
		return RULES_STOPWATCH;
	}
	if ( idStr::Icmp( si_rules.GetString(), "sdGameRulesCampaign" ) == 0 ) {
		return RULES_CAMPAIGN;
	}
	return RULES_OBJECTIVE;
}

static void ResetStopWatch( void ) {
	stopWatch.progression = 0;
	stopWatch.timeToBeat = 0;
	stopWatch.firstMatchWinner = -1;
	stopWatch.roundRestart = false;
	for ( int i = 0; i < 2; i++ ) {
		stopWatch.attackers[ i ] = -1;
		stopWatch.defenders[ i ] = -1;
		stopWatch.attackerXP[ i ] = -1.0f;
		stopWatch.objectiveTimes[ i ].Clear();
	}
}

static int TeamIndex( etqwTeamInfo* team ) {
	return team != NULL ? team->GetIndex() : -1;
}

static float TeamXP( int team ) {
	float xp = 0.0f;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent != NULL && ent->IsType( idPlayer::Type ) && TeamIndex( ent->etqwGameTeam ) == team && team >= 0 ) {
			xp += Etqw_ProficiencyXP( i );
		}
	}
	return xp;
}

bool Etqw_SetCampaign( const char* name ) {
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "campaignDef", name );
	if ( decl == NULL ) {
		return false;
	}
	idStrList maps;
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
			idStr mapName = token;
			mapName.StripPath();
			maps.Append( mapName );
		}
	}
	Mem_Free( text );
	if ( maps.Num() == 0 ) {
		return false;
	}
	campaign.name = decl->GetName();
	campaign.maps = maps;
	campaign.mapIndex = 0;
	campaign.mapWinners.Clear();
	for ( int i = 0; i < ETQW_MAX_RULES_TEAMS; i++ ) {
		campaign.wins[ i ] = 0;
	}
	si_campaign.SetString( campaign.name );
	si_campaignInfo.SetString( "" );
	UI_HookCampaignSet();
	return true;
}

const char* Etqw_CampaignMap( int index ) {
	return index >= 0 && index < campaign.maps.Num() ? campaign.maps[ index ].c_str() : "";
}

bool Etqw_RulesKeepProficiency( void ) {
	return rulesMode == RULES_CAMPAIGN && campaign.maps.Num() > 0;
}

enum readyState_t {
	RS_READY,
	RS_NOT_ENOUGH_CLIENTS,
	RS_NOT_ENOUGH_READY
};

static bool		playerReady[ MAX_CLIENTS ];
static int		nextReadyToggleTime[ MAX_CLIENTS ];
static int		nextTeamSwitchTime[ MAX_CLIENTS ];

extern idCVar si_maxPlayers;
extern idCVar g_etqwClass;

void Etqw_FireTeamsPlayerLeft( int clientNum );

static etqwGameRules*			gameRules = NULL;
static etqwObjectiveManager*	objectiveManager = NULL;
static idDict*					mapInfoData = NULL;

static etqwTeamInfo* ObjectTeam( etqwScript::idScriptObject* object ) {
	if ( object == NULL || object->GetClass() == NULL || !object->GetClass()->IsType( etqwTeamInfo::Type ) ) {
		return NULL;
	}
	return static_cast< etqwTeamInfo* >( object->GetClass() );
}

static void StartObjectThread( etqwScript::idScriptObject* object, const sdProgram::sdFunction* function, const char* name ) {
	if ( function == NULL ) {
		return;
	}
	etqwScript::sdProgramThread* thread = etqwScript::gameProgram->CreateThread();
	thread->SetName( name );
	thread->CallFunction( object, function );
	thread->DelayedStart( 0 );
	thread->GetAutoNode().AddToEnd( object->GetAutoThreads() );
}

CLASS_DECLARATION( idClass, etqwGameRules )
END_CLASS

etqwGameRules::etqwGameRules( void ) {
	scriptObject = NULL;
	gameState = GS_INACTIVE;
	nextState = GS_INACTIVE;
	nextStateSwitch = 0;
	matchStartedTime = 0;
	clientTimeLimit = 0;
	winningTeam = NULL;
	attackingTeam = NULL;
	defendingTeam = NULL;
	autoReadyStartTime = -1;
	restartPending = false;
	adminStarted = false;
}

etqwGameRules::~etqwGameRules( void ) {
	if ( scriptObject != NULL && etqwScript::gameProgram != NULL ) {
		etqwScript::gameProgram->FreeScriptObject( scriptObject );
	}
}

void etqwGameRules::Init( void ) {
	scriptObject = etqwScript::gameProgram->AllocScriptObject( this, "rules" );
	sdScriptHelper h1;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetPreConstructor(), h1 );
	StartObjectThread( scriptObject, scriptObject->GetConstructor(), "etqwGameRules" );
}

void etqwGameRules::NewMap( void ) {
	gameState = GS_INACTIVE;
	nextState = GS_INACTIVE;
	nextStateSwitch = 0;
	matchStartedTime = 0;
	clientTimeLimit = 0;
	winningTeam = NULL;
	attackingTeam = NULL;
	defendingTeam = NULL;
	restartPending = false;
}

void etqwGameRules::CallScript( const char* name ) {
	sdScriptHelper h1;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( name ), h1 );
}

void etqwGameRules::OnNetworkEvent( const char* message ) {
	Etqw_SetActionCommand( message );
	sdScriptHelper h1;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( "OnNetworkEvent" ), h1 );
}

void etqwGameRules::OnConnect( idEntity* player ) {
	sdScriptHelper h1;
	h1.Push( player->GetEtqwScriptObject() );
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( "OnConnect" ), h1 );
}

int etqwGameRules::NumClients( void ) const {
	int count = 0;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( gameLocal.entities[ i ] != NULL && gameLocal.entities[ i ]->IsType( idPlayer::Type ) ) {
			count++;
		}
	}
	return count;
}

int etqwGameRules::ArePlayersReady( bool checkMin ) const {
	if ( checkMin && NumClients() < si_minPlayers.GetInteger() ) {
		return RS_NOT_ENOUGH_CLIENTS;
	}
	float readyFrac = idMath::ClampFloat( 0.0f, 1.0f, si_readyPercent.GetInteger() / 100.0f );
	int total = 0;
	int ready = 0;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || !ent->IsType( idPlayer::Type ) || ent->etqwGameTeam == NULL || Etqw_IsBot( i ) ) {
			continue;
		}
		total++;
		if ( playerReady[ i ] ) {
			ready++;
		}
	}
	float amountReady = total == 0 ? 0.0f : ready / static_cast< float >( total );
	return amountReady < readyFrac ? RS_NOT_ENOUGH_READY : RS_READY;
}

bool etqwGameRules::CanStartMatch( void ) const {
	if ( adminStarted ) {
		return true;
	}
	if ( si_adminStart.GetBool() ) {
		return false;
	}
	switch ( ArePlayersReady( true ) ) {
		case RS_READY:
			return true;
		case RS_NOT_ENOUGH_READY: {
			if ( g_autoReadyPercent.GetFloat() == 0.0f ) {
				return false;
			}
			int totalPlaying = 0;
			for ( int i = 0; i < MAX_CLIENTS; i++ ) {
				if ( gameLocal.entities[ i ] != NULL && gameLocal.entities[ i ]->IsType( idPlayer::Type ) && !Etqw_IsBot( i ) ) {
					totalPlaying++;
				}
			}
			int playersRequired = si_maxPlayers.GetInteger() * g_autoReadyPercent.GetFloat() / 100.0f;
			if ( autoReadyStartTime == -1 ) {
				if ( totalPlaying >= playersRequired ) {
					autoReadyStartTime = gameLocal.time;
				}
			} else if ( totalPlaying < playersRequired ) {
				autoReadyStartTime = -1;
			} else if ( gameLocal.time - autoReadyStartTime > SEC2MS( g_autoReadyWait.GetFloat() * 60.0f ) ) {
				return true;
			}
			return false;
		}
		default:
			return false;
	}
}

const char* etqwGameRules::GetWarmupStatus( void ) const {
	if ( si_adminStart.GetBool() ) {
		return "game/waitingforadmin";
	}
	switch ( ArePlayersReady( true ) ) {
		case RS_NOT_ENOUGH_CLIENTS:
			return "game/waitingforplayers";
		case RS_NOT_ENOUGH_READY:
			return "game/waitingforreadyplayers";
		default:
			return "game/warmup";
	}
}

void etqwGameRules::RestartMap( void ) {
	restartPending = true;
}

void etqwGameRules::PostFrame( void ) {
	if ( !restartPending ) {
		return;
	}
	restartPending = false;
	gameLocal.MapRestart();
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		Etqw_ProficiencyClear( i );
	}
	Etqw_HudClearScores();
}

int etqwGameRules::GetTimeLimit( void ) const {
	if ( gameLocal.isClient ) {
		return clientTimeLimit;
	}
	if ( rulesMode == RULES_STOPWATCH && stopWatch.progression == 1 ) {
		return stopWatch.timeToBeat;
	}
	return SEC2MS( si_timeLimit.GetFloat() * 60.0f );
}

void etqwGameRules::StopWatchTimeLimitHit( void ) {
	if ( rulesMode != RULES_STOPWATCH || stopWatch.progression != 1 ) {
		return;
	}
	stopWatch.attackers[ 1 ] = TeamIndex( attackingTeam );
	stopWatch.defenders[ 1 ] = TeamIndex( defendingTeam );
	stopWatch.attackerXP[ 1 ] = TeamXP( stopWatch.attackers[ 1 ] );
	etqwTeamInfo* firstRoundAttackTeam = Etqw_GetTeam( stopWatch.defenders[ 1 ] );
	etqwTeamInfo* returnRoundAttackTeam = Etqw_GetTeam( stopWatch.attackers[ 1 ] );
	if ( firstRoundAttackTeam == NULL || returnRoundAttackTeam == NULL ) {
		return;
	}
	int firstMatchNum = stopWatch.objectiveTimes[ 0 ].Num();
	int returnMatchNum = stopWatch.objectiveTimes[ 1 ].Num();
	if ( firstMatchNum != returnMatchNum ) {
		winningTeam = firstMatchNum > returnMatchNum ? firstRoundAttackTeam : returnRoundAttackTeam;
		return;
	}
	for ( int i = firstMatchNum - 1; i >= 0; i-- ) {
		if ( stopWatch.objectiveTimes[ 0 ][ i ] != stopWatch.objectiveTimes[ 1 ][ i ] ) {
			winningTeam = stopWatch.objectiveTimes[ 0 ][ i ] < stopWatch.objectiveTimes[ 1 ][ i ] ? firstRoundAttackTeam : returnRoundAttackTeam;
			return;
		}
	}
	winningTeam = stopWatch.attackerXP[ 0 ] >= stopWatch.attackerXP[ 1 ] ? firstRoundAttackTeam : returnRoundAttackTeam;
}

void Etqw_RulesObjectiveCompleted( int objective ) {
	if ( gameRules == NULL || rulesMode != RULES_STOPWATCH || objective < 0 ) {
		return;
	}
	idList< int >& times = stopWatch.objectiveTimes[ stopWatch.progression ];
	while ( times.Num() <= objective ) {
		times.Append( 0 );
	}
	times[ objective ] = gameLocal.time - gameRules->GetMatchStartedTime();
}

int etqwGameRules::GetGameTime( void ) const {
	if ( gameState == GS_WARMUP ) {
		return 0;
	}
	if ( gameState == GS_COUNTDOWN ) {
		return nextStateSwitch - gameLocal.time;
	}
	int ms = GetTimeLimit() - ( gameLocal.time - matchStartedTime );
	return ms < 0 ? 0 : ms;
}

void etqwGameRules::NextStateDelayed( gameState_t state, int delay ) {
	nextState = state;
	nextStateSwitch = gameLocal.time + delay;
}

void etqwGameRules::NewState( gameState_t news ) {
	switch ( news ) {
		case GS_WARMUP:
			Etqw_ClearEndGameStats();
			autoReadyStartTime = -1;
			adminStarted = false;
			reviewResults.Clear();
			for ( int i = 0; i < MAX_CLIENTS; i++ ) {
				playerReady[ i ] = false;
			}
			break;
		case GS_COUNTDOWN:
			Etqw_ClearEndGameStats();
			break;
		case GS_GAMEON:
			Etqw_ClearAllStats();
			matchStartedTime = gameLocal.time;
			break;
		case GS_GAMEREVIEW:
			nextState = GS_INACTIVE;
			for ( int i = 0; i < MAX_CLIENTS; i++ ) {
				idEntity* ent = gameLocal.entities[ i ];
				if ( ent != NULL && ent->IsType( idPlayer::Type ) ) {
					Etqw_CalcLifeStats( static_cast< idPlayer* >( ent ) );
				}
			}
			break;
		default:
			break;
	}
	gameState = news;
	if ( objectiveManager != NULL ) {
		objectiveManager->OnGameStateChange( gameState );
	}
}

void etqwGameRules::WriteToSnapshot( idBitMsgDelta& msg ) const {
	msg.WriteByte( gameState );
	msg.WriteInt( nextStateSwitch );
	msg.WriteInt( matchStartedTime );
	msg.WriteInt( GetTimeLimit() );
	msg.WriteByte( winningTeam != NULL ? winningTeam->GetIndex() + 1 : 0 );
}

void etqwGameRules::ReadFromSnapshot( const idBitMsgDelta& msg ) {
	gameState_t state = static_cast< gameState_t >( msg.ReadByte() );
	nextStateSwitch = msg.ReadInt();
	matchStartedTime = msg.ReadInt();
	clientTimeLimit = msg.ReadInt();
	int winner = msg.ReadByte();
	etqwTeamInfo* team = winner > 0 && winner <= Etqw_NumTeams() ? Etqw_GetTeam( winner - 1 ) : NULL;
	if ( team != winningTeam ) {
		winningTeam = team;
		UI_HookUpdateCampaignStats( false );
	}
	if ( state != gameState ) {
		gameState = state;
		objectiveManager->OnGameStateChange( gameState );
	}
}

void etqwGameRules::EndGame( void ) {
	if ( gameState == GS_WARMUP || gameState == GS_COUNTDOWN ) {
		return;
	}
	NextStateDelayed( GS_GAMEREVIEW, 1000 );
	if ( rulesMode == RULES_STOPWATCH ) {
		if ( stopWatch.progression == 0 ) {
			stopWatch.timeToBeat = gameLocal.time - matchStartedTime;
			stopWatch.attackers[ 0 ] = TeamIndex( attackingTeam );
			stopWatch.defenders[ 0 ] = TeamIndex( defendingTeam );
			stopWatch.attackerXP[ 0 ] = TeamXP( stopWatch.attackers[ 0 ] );
			stopWatch.firstMatchWinner = TeamIndex( winningTeam );
			gameLocal.Printf( "stopwatch: first match won by %s, time to beat %d s\n", winningTeam != NULL ? winningTeam->GetLookupName() : "none", stopWatch.timeToBeat / 1000 );
		} else {
			if ( TeamIndex( winningTeam ) != stopWatch.firstMatchWinner ) {
				winningTeam = NULL;
			}
			gameLocal.Printf( "stopwatch: return match, winner %s\n", winningTeam != NULL ? winningTeam->GetLookupName() : "none" );
		}
	} else if ( rulesMode == RULES_CAMPAIGN && campaign.maps.Num() > 0 ) {
		int index = TeamIndex( winningTeam );
		if ( index >= 0 && index < ETQW_MAX_RULES_TEAMS ) {
			campaign.wins[ index ]++;
		}
		campaign.mapWinners.Append( index );
		idStr info = si_campaignInfo.GetString();
		si_campaignInfo.SetString( info.Length() > 0 ? va( "%s %d", info.c_str(), index + 1 ) : va( "%d", index + 1 ) );
		gameLocal.Printf( "campaign %s map %d of %d won by %s, wins gdf %d strogg %d\n", campaign.name.c_str(), campaign.mapIndex + 1, campaign.maps.Num(), winningTeam != NULL ? winningTeam->GetLookupName() : "none", campaign.wins[ 0 ], campaign.wins[ 1 ] );
	}
	UpdateReviewResults();
	CallScript( "OnGameEnd" );
}

static idStr ResultsTime( int msec ) {
	int seconds = Max( 0, msec / 1000 );
	return va( "%d:%02d", seconds / 60, seconds % 60 );
}

static const char* ResultsTeamName( int index ) {
	etqwTeamInfo* team = index >= 0 ? Etqw_GetTeam( index ) : NULL;
	if ( team == NULL ) {
		return "-";
	}
	const char* name = team->GetDict().GetString( "name" );
	return name[ 0 ] != '\0' ? Etqw_Localize( name ) : team->GetLookupName();
}

void etqwGameRules::UpdateReviewResults( void ) {
	idStr text;
	if ( rulesMode == RULES_STOPWATCH ) {
		text = va( "%s: %s\n", stopWatch.progression == 0 ? "First match" : "Return match", ResultsTeamName( TeamIndex( attackingTeam ) ) );
		text += va( "Time to beat: %s\n", ResultsTime( stopWatch.timeToBeat ).c_str() );
		if ( stopWatch.progression == 0 ) {
			text += va( "Winner: %s\n", ResultsTeamName( stopWatch.firstMatchWinner ) );
		} else {
			text += va( "Return match time: %s\n", ResultsTime( gameLocal.time - matchStartedTime ).c_str() );
			text += va( "Winner: %s\n", winningTeam != NULL ? ResultsTeamName( TeamIndex( winningTeam ) ) : "Draw" );
		}
		reviewResults = va( "Stopwatch: %s", text.c_str() );
		return;
	}
	if ( rulesMode == RULES_CAMPAIGN && campaign.maps.Num() > 0 ) {
		text = va( "%s\n", campaign.name.c_str() );
		for ( int i = 0; i < campaign.maps.Num(); i++ ) {
			const char* winner = i < campaign.mapWinners.Num() ? ResultsTeamName( campaign.mapWinners[ i ] ) : "";
			text += va( "%s  %s\n", campaign.maps[ i ].c_str(), winner );
		}
		text += va( "%s %d   %s %d\n", ResultsTeamName( 0 ), campaign.wins[ 0 ], ResultsTeamName( 1 ), campaign.wins[ 1 ] );
		reviewResults = va( "Campaign: %s", text.c_str() );
		return;
	}
	reviewResults.Clear();
}

void etqwGameRules::NextMap( void ) {
	if ( rulesMode == RULES_STOPWATCH && stopWatch.progression == 0 ) {
		stopWatch.progression = 1;
		if ( g_stopWatchMode.GetInteger() == 0 ) {
			Etqw_ShuffleTeams( ETQW_SHUFFLE_SWAP );
		}
		stopWatch.roundRestart = true;
		restartPending = true;
		return;
	}
	if ( rulesMode == RULES_STOPWATCH ) {
		ResetStopWatch();
	}
	idStr next = g_nextMap.GetString();
	g_nextMap.SetString( "" );
	if ( rulesMode == RULES_CAMPAIGN && campaign.maps.Num() > 0 ) {
		campaign.mapIndex++;
		if ( campaign.mapIndex >= campaign.maps.Num() ) {
			Etqw_SetCampaign( campaign.name );
		}
		next = va( "spawnServer %s", campaign.maps[ campaign.mapIndex ].c_str() );
	}
	if ( next.Length() ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "%s\n", next.c_str() ) );
	} else {
		restartPending = true;
	}
}

void etqwGameRules::Run( void ) {
	if ( gameState == GS_INACTIVE ) {
		NewState( GS_WARMUP );
	}
	CheckRespawns( false );
	if ( nextState != GS_INACTIVE && gameLocal.time > nextStateSwitch ) {
		gameState_t state = nextState;
		nextState = GS_INACTIVE;
		NewState( state );
	}
	switch ( gameState ) {
		case GS_WARMUP:
			if ( CanStartMatch() ) {
				int warmupTime = Max( 0, static_cast< int >( SEC2MS( g_warmup.GetFloat() * 60.0f ) ) );
				if ( warmupTime == 0 ) {
					NewState( GS_GAMEON );
				} else {
					NewState( GS_COUNTDOWN );
					NextStateDelayed( GS_GAMEON, warmupTime );
				}
			}
			break;
		case GS_GAMEON:
			if ( nextState == GS_INACTIVE && GetTimeLimit() != 0 && gameLocal.time - matchStartedTime >= GetTimeLimit() ) {
				CallScript( "OnTimeLimitHit" );
				StopWatchTimeLimitHit();
				EndGame();
			}
			break;
		case GS_GAMEREVIEW:
			if ( nextState == GS_INACTIVE ) {
				NextStateDelayed( GS_NEXTMAP, SEC2MS( g_etqwGameReviewPause.GetFloat() * 60.0f ) );
			}
			break;
		case GS_NEXTMAP: {
			winningTeam = NULL;
			NextMap();
			NewState( GS_NEXTGAME );
			break;
		}
		case GS_NEXTGAME:
			if ( nextState == GS_INACTIVE ) {
				NewState( GS_WARMUP );
				CheckRespawns( true );
			}
			break;
		default:
			break;
	}
}

ETQW_OBJECT_EVENT( etqwGameRules, sendNetworkEvent ) {
	if ( EventArgBool( args, 1 ) ) {
		return;
	}
	int clientIndex = EventArgInt( args, 0 );
	Etqw_SendNetworkEvent( self, clientIndex, EventArgString( args, 2 ) );
	if ( clientIndex == -1 || ( clientIndex >= 0 && clientIndex < MAX_CLIENTS && gameLocal.entities[ clientIndex ] == gameLocal.GetLocalPlayer() ) ) {
		self->OnNetworkEvent( EventArgString( args, 2 ) );
	}
}

ETQW_OBJECT_EVENT( etqwGameRules, setEndGameCamera ) {
}

ETQW_OBJECT_EVENT( etqwGameRules, endGame ) {
	self->EndGame();
}

ETQW_OBJECT_EVENT( etqwGameRules, setWinningTeam ) {
	etqwTeamInfo* team = ObjectTeam( EventArgObject( args, 0 ) );
	if ( self->GetWinner() == team ) {
		return;
	}
	self->SetWinner( team );
	UI_HookUpdateCampaignStats( false );
}

ETQW_OBJECT_EVENT( etqwGameRules, getKeySuffix ) {
	sdProgram::ReturnString( "" );
}

ETQW_SYS_EVENT( getMatchState ) {
	sdProgram::ReturnInteger( gameRules != NULL ? gameRules->GetState() : etqwGameRules::GS_INACTIVE );
}

ETQW_SYS_EVENT( getMatchTimeRemaining ) {
	sdProgram::ReturnFloat( gameRules != NULL ? MS2SEC( gameRules->GetGameTime() ) : 0.0f );
}

CLASS_DECLARATION( idClass, etqwObjectiveManager )
END_CLASS

etqwObjectiveManager::etqwObjectiveManager( void ) {
	scriptObject = NULL;
	for ( int i = 0; i < MAX_OBJECTIVES; i++ ) {
		for ( int j = 0; j < MAX_TEAMS; j++ ) {
			objectiveState[ i ][ j ] = 0;
			objectiveDescription[ i ][ j ] = -1;
		}
	}
	for ( int j = 0; j < MAX_TEAMS; j++ ) {
		nextObjective[ j ] = -1;
	}
}

etqwObjectiveManager::~etqwObjectiveManager( void ) {
	if ( scriptObject != NULL && etqwScript::gameProgram != NULL ) {
		sdScriptHelper h1;
		scriptObject->CallNonBlockingScriptEvent( scriptObject->GetDestructor(), h1 );
		etqwScript::gameProgram->FreeScriptObject( scriptObject );
	}
}

void etqwObjectiveManager::Init( const char* scriptObjectName ) {
	scriptObject = etqwScript::gameProgram->AllocScriptObject( this, scriptObjectName );
	sdScriptHelper h1;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetPreConstructor(), h1 );
	StartObjectThread( scriptObject, scriptObject->GetConstructor(), "etqwObjectiveManager" );
}

void etqwObjectiveManager::OnMapStart( void ) {
	StartObjectThread( scriptObject, scriptObject->GetFunction( "OnMapStart" ), "etqwObjectiveManager" );
}

void etqwObjectiveManager::OnMapShutdown( void ) {
	sdScriptHelper h1;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( "OnMapShutdown" ), h1 );
}

void etqwObjectiveManager::OnGameStateChange( int newState ) {
	sdScriptHelper h1;
	h1.Push( static_cast< float >( newState ) );
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( "OnGameStateChange" ), h1 );
}

void etqwObjectiveManager::SendState( int clientNum ) {
	sdScriptHelper h1;
	h1.Push( static_cast< float >( clientNum ) );
	h1.Push( 0.0f );
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( "OnWriteInitialReliableMessages" ), h1 );
}

void etqwObjectiveManager::WriteToSnapshot( idBitMsgDelta& msg ) const {
	for ( int t = 0; t < MAX_TEAMS; t++ ) {
		msg.WriteChar( nextObjective[ t ] );
		for ( int i = 0; i < MAX_OBJECTIVES; i++ ) {
			msg.WriteChar( objectiveState[ i ][ t ] );
		}
	}
}

void etqwObjectiveManager::ReadFromSnapshot( const idBitMsgDelta& msg ) {
	for ( int t = 0; t < MAX_TEAMS; t++ ) {
		int next = msg.ReadChar();
		if ( next != nextObjective[ t ] && t < Etqw_NumTeams() ) {
			SetNextObjective( Etqw_GetTeam( t ), next );
		}
		for ( int i = 0; i < MAX_OBJECTIVES; i++ ) {
			objectiveState[ i ][ t ] = msg.ReadChar();
		}
	}
}

void etqwObjectiveManager::OnNetworkEvent( const char* message ) {
	Etqw_SetActionCommand( message );
	sdScriptHelper h1;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( "OnNetworkEvent" ), h1 );
}

void etqwObjectiveManager::SetNextObjective( etqwTeamInfo* team, int objective ) {
	nextObjective[ team->GetIndex() ] = objective;
	sdScriptHelper h1;
	h1.Push( team->GetEtqwScriptObject() );
	h1.Push( static_cast< float >( objective ) );
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( "OnNextObjectiveSet" ), h1 );
}

static bool ObjectiveArgs( const intptr_t* args, int& objective, int& team ) {
	objective = EventArgInt( args, 1 );
	etqwTeamInfo* info = ObjectTeam( EventArgObject( args, 0 ) );
	if ( info == NULL || objective < 0 || objective >= etqwObjectiveManager::MAX_OBJECTIVES || info->GetIndex() >= etqwObjectiveManager::MAX_TEAMS ) {
		return false;
	}
	team = info->GetIndex();
	return true;
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setObjectiveState ) {
	int objective, team;
	if ( ObjectiveArgs( args, objective, team ) ) {
		self->SetObjectiveState( objective, team, EventArgInt( args, 2 ) );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, getObjectiveState ) {
	int objective, team;
	sdProgram::ReturnInteger( ObjectiveArgs( args, objective, team ) ? self->GetObjectiveState( objective, team ) : -1 );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setObjectiveIcon ) {
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setShortDescription ) {
	int objective, team;
	if ( ObjectiveArgs( args, objective, team ) ) {
		self->SetDescription( objective, team, *reinterpret_cast< const int* >( &args[ 2 ] ) );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, getShortDescription ) {
	int objective, team;
	sdProgram::ReturnHandle( ObjectiveArgs( args, objective, team ) ? self->GetDescription( objective, team ) : -1 );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setNextObjective ) {
	etqwTeamInfo* team = ObjectTeam( EventArgObject( args, 0 ) );
	int objective = EventArgInt( args, 1 );
	if ( team == NULL || objective < -1 || objective >= etqwObjectiveManager::MAX_OBJECTIVES || team->GetIndex() >= etqwObjectiveManager::MAX_TEAMS ) {
		return;
	}
	self->SetNextObjective( team, objective );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, getNextObjective ) {
	etqwTeamInfo* team = ObjectTeam( EventArgObject( args, 0 ) );
	sdProgram::ReturnInteger( team != NULL && team->GetIndex() < etqwObjectiveManager::MAX_TEAMS ? self->GetNextObjective( team->GetIndex() ) : -1 );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, sendNetworkEvent ) {
	if ( EventArgBool( args, 1 ) ) {
		return;
	}
	int clientIndex = EventArgInt( args, 0 );
	Etqw_SendNetworkEvent( self, clientIndex, EventArgString( args, 2 ) );
	if ( clientIndex == -1 || ( clientIndex >= 0 && clientIndex < MAX_CLIENTS && gameLocal.entities[ clientIndex ] == gameLocal.GetLocalPlayer() ) ) {
		self->OnNetworkEvent( EventArgString( args, 2 ) );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, createMapScript ) {
	const char* entryPoint = mapInfoData->GetString( "script_entrypoint", "Default_MapScript" );
	const sdProgram::sdFunction* function = etqwScript::gameProgram->FindFunction( entryPoint );
	if ( function == NULL ) {
		gameLocal.Warning( "createMapScript: no script entry point '%s'", entryPoint );
		sdProgram::ReturnObject( NULL );
		return;
	}
	etqwScript::sdProgramThread* thread = etqwScript::gameProgram->CreateThread();
	thread->ManualDelete();
	thread->SetName( entryPoint );
	thread->CallFunction( function );
	if ( !thread->Execute() ) {
		gameLocal.Warning( "createMapScript: '%s' may not be blocking", entryPoint );
		thread->EndThread();
	}
	etqwScript::idScriptObject* mapObject = etqwScript::gameProgram->GetReturnedObject();
	etqwScript::gameProgram->FreeThread( thread );
	sdProgram::ReturnObject( mapObject );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, logObjectiveCompletion ) {
	Etqw_RulesObjectiveCompleted( EventArgInt( args, 0 ) );
}

void etqwGameRules::CheckRespawns( bool force ) {
	if ( gameState != GS_WARMUP && gameState != GS_COUNTDOWN && gameState != GS_GAMEON ) {
		return;
	}
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idPlayer* player = static_cast< idPlayer* >( ent );
		if ( !player->EtqwWantRespawn() && !force ) {
			continue;
		}
		if ( gameState == GS_GAMEON && !force ) {
			if ( player->etqwGameTeam == NULL || !player->etqwGameTeam->AllowRespawn( player ) ) {
				continue;
			}
		}
		if ( !player->spectating ) {
			player->EtqwForceRespawn( false );
		}
		player->SpawnFromSpawnSpot();
	}
}

etqwGameRules* Etqw_GetRules( void ) {
	return gameRules;
}

etqwObjectiveManager* Etqw_GetObjectiveManager( void ) {
	return objectiveManager;
}

static void Etqw_ClientTeam_f( const idCmdArgs& args );
static void Etqw_ClientClass_f( const idCmdArgs& args );
static void Etqw_Ready_f( const idCmdArgs& args );

void Etqw_RulesInit( void ) {
	cmdSystem->AddCommand( "clientTeam", Etqw_ClientTeam_f, CMD_FL_GAME, "joins a team: clientTeam gdf | strogg | spectator" );
	cmdSystem->AddCommand( "clientClass", Etqw_ClientClass_f, CMD_FL_GAME, "change your class: clientClass <class> [option]" );
	cmdSystem->AddCommand( "_ready", Etqw_Ready_f, CMD_FL_GAME, "toggles the ready state of the local player" );
	Etqw_RulesShutdown();
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		Etqw_ProficiencyClear( i );
	}
	mapInfoData = new idDict;
	gameRules = new etqwGameRules;
	gameRules->Init();
}

void Etqw_RulesShutdown( void ) {
	delete objectiveManager;
	objectiveManager = NULL;
	delete gameRules;
	gameRules = NULL;
	delete mapInfoData;
	mapInfoData = NULL;
}

const idDict* Etqw_RulesMapInfo( void ) {
	return mapInfoData;
}

void Etqw_RulesMapLoad( void ) {
	if ( gameRules == NULL ) {
		return;
	}
	idStr mapName = gameLocal.GetMapName();
	mapName.StripPath();
	mapName.StripFileExtension();
	mapInfoData->Clear();
	const idDeclEtqwGeneric* mapInfo = Etqw_FindGenericDecl( "mapInfoDef", mapName );
	if ( mapInfo != NULL && mapInfo->FindBlock( "data" ) != NULL ) {
		*mapInfoData = *mapInfo->FindBlock( "data" );
	} else {
		gameLocal.Warning( "no mapInfoDef data for map '%s'", mapName.c_str() );
	}

	etqwBotWorldState.LoadMap( gameLocal.GetMapName() );
	Etqw_AASLoad( gameLocal.GetMapName() );

	rulesMode_t mode = RulesModeFromCvar();
	if ( mode != rulesMode || ( mapName.Icmp( rulesMapName ) != 0 && !stopWatch.roundRestart ) ) {
		ResetStopWatch();
	}
	stopWatch.roundRestart = false;
	rulesMode = mode;
	rulesMapName = mapName;
	if ( rulesMode == RULES_CAMPAIGN && ( campaign.maps.Num() == 0 || campaign.name.Icmp( si_campaign.GetString() ) != 0 ) ) {
		Etqw_SetCampaign( si_campaign.GetString() );
	}
	if ( rulesMode == RULES_CAMPAIGN ) {
		int index = campaign.maps.FindIndex( mapName );
		if ( index >= 0 ) {
			campaign.mapIndex = index;
		}
	}

	gameRules->NewMap();
	delete objectiveManager;
	objectiveManager = new etqwObjectiveManager;
	objectiveManager->Init( mapInfoData->GetString( "script_objective_manager", "objectiveManager" ) );
}

void Etqw_RulesMapStart( void ) {
	if ( objectiveManager != NULL ) {
		objectiveManager->OnMapStart();
	}
	UI_HookSetCriticalClass( 0, -1 );
	UI_HookSetCriticalClass( 1, -1 );
	UI_HookUpdateCampaignStats( true );
}

int Etqw_RulesTimeToBeat( void ) {
	return stopWatch.timeToBeat;
}

void Etqw_RulesMapShutdown( void ) {
	if ( objectiveManager != NULL ) {
		objectiveManager->OnMapShutdown();
		delete objectiveManager;
		objectiveManager = NULL;
	}
	etqwBotWorldState.Clear();
	Etqw_AASClear();
}

void Etqw_AdminStartMatch( void ) {
	if ( gameRules != NULL ) {
		gameRules->AdminStart();
	}
}

void Etqw_RulesSendState( int clientNum ) {
	if ( objectiveManager != NULL ) {
		objectiveManager->SendState( clientNum );
	}
}

void Etqw_WriteRulesToSnapshot( idBitMsgDelta& msg ) {
	gameRules->WriteToSnapshot( msg );
	objectiveManager->WriteToSnapshot( msg );
	for ( int i = 0; i < 2; i++ ) {
		msg.WriteChar( etqwBotWorldState.goals.criticalClass[ i ] );
	}
}

void Etqw_ReadRulesFromSnapshot( const idBitMsgDelta& msg ) {
	gameRules->ReadFromSnapshot( msg );
	objectiveManager->ReadFromSnapshot( msg );
	for ( int i = 0; i < 2; i++ ) {
		int criticalClass = msg.ReadChar();
		if ( criticalClass != etqwBotWorldState.goals.criticalClass[ i ] ) {
			etqwBotWorldState.goals.criticalClass[ i ] = criticalClass;
			UI_HookSetCriticalClass( i, criticalClass );
		}
	}
}

enum networkEventTarget_t {
	NETWORK_EVENT_RULES,
	NETWORK_EVENT_OBJECTIVES,
	NETWORK_EVENT_ENTITY
};

void Etqw_SendNetworkEvent( const idClass* target, int clientIndex, const char* message ) {
	if ( !gameLocal.isServer || ( clientIndex != -1 && ( clientIndex == gameLocal.localClientNum || Etqw_IsBot( clientIndex ) ) ) ) {
		return;
	}
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	msg.Init( buffer, sizeof( buffer ) );
	msg.BeginWriting();
	msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_NETWORKEVENT );
	if ( target == gameRules ) {
		msg.WriteByte( NETWORK_EVENT_RULES );
	} else if ( target == objectiveManager ) {
		msg.WriteByte( NETWORK_EVENT_OBJECTIVES );
	} else {
		msg.WriteByte( NETWORK_EVENT_ENTITY );
		msg.WriteInt( gameLocal.GetSpawnId( static_cast< const idEntity* >( target ) ) );
	}
	bool sound = target == objectiveManager && idStr::Cmpn( message, "s ", 2 ) == 0;
	msg.WriteBits( sound ? 1 : 0, 1 );
	msg.WriteString( sound ? declManager->SoundByIndex( atoi( message + 2 ) )->GetName() : message );
	networkSystem->ServerSendReliableMessage( clientIndex, msg );
}

void Etqw_NetworkEventClientMessage( const idBitMsg& msg ) {
	int target = msg.ReadByte();
	int spawnId = target == NETWORK_EVENT_ENTITY ? msg.ReadInt() : 0;
	bool sound = msg.ReadBits( 1 ) != 0;
	char text[ MAX_STRING_CHARS ];
	msg.ReadString( text, sizeof( text ) );
	idStr message = sound ? va( "s %d", declManager->FindSound( text )->Index() ) : text;
	if ( target == NETWORK_EVENT_RULES ) {
		gameRules->OnNetworkEvent( message );
	} else if ( target == NETWORK_EVENT_OBJECTIVES ) {
		objectiveManager->OnNetworkEvent( message );
	} else {
		idEntityPtr< idEntity > entity;
		entity.SetSpawnId( spawnId );
		if ( entity.GetEntity() != NULL ) {
			Etqw_EntityNetworkEvent( entity.GetEntity(), message );
		}
	}
}

void Etqw_RulesPostFrame( void ) {
	if ( gameRules != NULL && !gameLocal.isClient ) {
		gameRules->PostFrame();
	}
}

void Etqw_RulesThink( void ) {
	if ( gameRules != NULL && gameLocal.GameState() == GAMESTATE_ACTIVE ) {
		gameRules->Run();
	}
}

static idPlayer* RulesClient( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return NULL;
	}
	idEntity* ent = gameLocal.entities[ clientNum ];
	return ent != NULL && ent->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( ent ) : NULL;
}

static const char* RulesClientName( idPlayer* player ) {
	return va( "%s", Etqw_UserInfoName( player->entityNumber, player->name.c_str() ).c_str() );
}

static void TeamMessage( idPlayer* player, const char* name ) {
	gameLocal.Printf( "%s: %s\n", RulesClientName( player ), Etqw_Localize( name ) );
	Etqw_HudAddMessage( player, Etqw_Localize( name ) );
}

bool Etqw_IsPlayerReady( int clientNum ) {
	return clientNum >= 0 && clientNum < MAX_CLIENTS && playerReady[ clientNum ];
}

static void SetPlayerReady( idPlayer* player, bool value, bool force ) {
	int clientNum = player->entityNumber;
	if ( playerReady[ clientNum ] == value ) {
		return;
	}
	if ( !force ) {
		if ( gameLocal.time < nextReadyToggleTime[ clientNum ] ) {
			return;
		}
		nextReadyToggleTime[ clientNum ] = gameLocal.time + SEC2MS( 5.0f );
	}
	playerReady[ clientNum ] = value;
	gameLocal.Printf( "%s is %s\n", RulesClientName( player ), value ? "ready" : "not ready" );
	Etqw_SendClientTeam( clientNum, -1 );
}

void Etqw_TogglePlayerReady( idPlayer* player ) {
	if ( gameLocal.isClient || player->etqwGameTeam == NULL ) {
		return;
	}
	SetPlayerReady( player, !playerReady[ player->entityNumber ], false );
}

static void Etqw_Ready_f( const idCmdArgs& args ) {
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player != NULL ) {
		player->PerformImpulse( IMPULSE_17 );
	}
}

static int TeamPlayerCount( etqwTeamInfo* team, idPlayer* ignore ) {
	int count = 0;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = RulesClient( i );
		if ( player != NULL && player != ignore && player->etqwGameTeam == team ) {
			count++;
		}
	}
	return count;
}

static etqwTeamInfo* FindNeedyTeam( idPlayer* ignore ) {
	etqwTeamInfo* bestTeam = NULL;
	int bestCount = -1;
	for ( int i = 0; i < Etqw_NumTeams(); i++ ) {
		etqwTeamInfo* team = Etqw_GetTeam( i );
		int count = TeamPlayerCount( team, ignore );
		if ( bestTeam == NULL || count < bestCount ) {
			bestTeam = team;
			bestCount = count;
		}
	}
	return bestTeam;
}

idStr Etqw_EquivalentClass( const char* className, etqwTeamInfo* oldTeam, etqwTeamInfo* newTeam ) {
	if ( oldTeam == NULL || newTeam == NULL || oldTeam == newTeam ) {
		return className;
	}
	const char* remapped = newTeam->GetDict().GetString( va( "pc_team_remap_%s_%s", oldTeam->GetLookupName(), className ), "" );
	return remapped[ 0 ] != '\0' ? remapped : className;
}

static void ApplyPlayerTeam( idPlayer* player, etqwTeamInfo* team ) {
	const idDict* playerDef = gameLocal.FindEntityDefDict( va( "player_etqw_%s", team->GetLookupName() ), false );
	player->spawnArgs.Set( "etqw_team", team->GetLookupName() );
	if ( playerDef != NULL ) {
		player->spawnArgs.Set( "etqw_default_class", playerDef->GetString( "etqw_default_class" ) );
	}
	Etqw_SetEntityTeam( player, team );
}

static void SwitchTeam( idPlayer* player, etqwTeamInfo* team ) {
	int clientNum = player->entityNumber;
	etqwTeamInfo* oldTeam = player->etqwGameTeam;
	if ( !player->spectating && !player->IsInLimbo() ) {
		if ( player->health > 0 ) {
			player->Kill( false, false );
		} else {
			player->EtqwForceRespawn( false );
		}
	}
	Etqw_FireTeamsPlayerLeft( clientNum );
	Etqw_CancelFireTeamVotesForPlayer( player );
	idStr playerClass = Etqw_EquivalentClass( player->spawnArgs.GetString( "etqw_class" ), oldTeam, team );
	Etqw_StoreClientTeam( clientNum, team->GetLookupName(), playerClass );
	ApplyPlayerTeam( player, team );
	Etqw_SetPlayerSpawnPoint( clientNum, NULL );
	playerReady[ clientNum ] = false;
	nextTeamSwitchTime[ clientNum ] = gameLocal.time + SEC2MS( g_teamSwitchDelay.GetInteger() );
	gameLocal.Printf( "%s switched from %s to %s as %s\n", RulesClientName( player ), oldTeam != NULL ? oldTeam->GetLookupName() : "none", team->GetLookupName(), playerClass.c_str() );
	Etqw_SendClientTeam( clientNum, -1 );
	if ( player->spectating ) {
		player->ServerSpectate( false );
		player->EtqwForceRespawn( false );
	}
}

bool Etqw_SetClientSpectator( idPlayer* player ) {
	if ( gameLocal.isClient || player == NULL || player->spectating ) {
		return false;
	}
	int clientNum = player->entityNumber;
	etqwTeamInfo* oldTeam = player->etqwGameTeam;
	Etqw_FireTeamsPlayerLeft( clientNum );
	Etqw_CancelFireTeamVotesForPlayer( player );
	Etqw_StoreClientTeam( clientNum, "spectator", "" );
	player->spawnArgs.Set( "etqw_team", "" );
	Etqw_SetEntityTeam( player, NULL );
	Etqw_SetPlayerSpawnPoint( clientNum, NULL );
	playerReady[ clientNum ] = false;
	player->ServerSpectate( true );
	gameLocal.Printf( "%s switched from %s to spectator\n", RulesClientName( player ), oldTeam != NULL ? oldTeam->GetLookupName() : "none" );
	Etqw_SendClientTeam( clientNum, -1 );
	return true;
}

bool Etqw_SetClientTeam( idPlayer* player, etqwTeamInfo* team, bool force ) {
	if ( gameLocal.isClient || player == NULL || team == NULL || team == player->etqwGameTeam ) {
		return false;
	}
	idPlayer* botPlayer = NULL;
	if ( !force ) {
		if ( si_teamForceBalance.GetBool() ) {
			int low = -1;
			for ( int i = 0; i < Etqw_NumTeams(); i++ ) {
				int count = TeamPlayerCount( Etqw_GetTeam( i ), player );
				if ( low == -1 || count < low ) {
					low = count;
				}
			}
			if ( TeamPlayerCount( team, player ) != low ) {
				for ( int i = 0; i < MAX_CLIENTS; i++ ) {
					idPlayer* other = RulesClient( i );
					if ( other != NULL && other->etqwGameTeam == team && Etqw_IsBot( i ) ) {
						botPlayer = other;
						break;
					}
				}
				if ( botPlayer == NULL ) {
					TeamMessage( player, "teams/messages/toomanyplayers" );
					return false;
				}
			}
		}
		if ( gameRules != NULL && gameRules->GetState() == etqwGameRules::GS_GAMEON && !si_allowLateJoin.GetBool() ) {
			TeamMessage( player, "teams/messages/nojoin" );
			return false;
		}
		if ( nextTeamSwitchTime[ player->entityNumber ] > gameLocal.time ) {
			TeamMessage( player, "teams/messages/switchwait" );
			return false;
		}
	}
	SwitchTeam( player, team );
	if ( botPlayer != NULL ) {
		SwitchTeam( botPlayer, FindNeedyTeam( botPlayer ) );
	}
	return true;
}

struct shuffleData_t {
	int			key;
	idPlayer*	player;
};

static int SortShuffle( const shuffleData_t* a, const shuffleData_t* b ) {
	return b->key - a->key;
}

void Etqw_ShuffleTeams( etqwShuffleMode_t mode ) {
	idList< shuffleData_t > players;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = RulesClient( i );
		if ( player == NULL || player->etqwGameTeam == NULL ) {
			continue;
		}
		shuffleData_t& data = players.Alloc();
		data.player = player;
		data.key = 0;
		if ( mode == ETQW_SHUFFLE_RANDOM ) {
			data.key = gameLocal.random.RandomInt( 999999 );
		} else if ( mode == ETQW_SHUFFLE_XP ) {
			data.key = idMath::Ftoi( Etqw_ProficiencyXP( i ) );
		}
	}
	if ( mode != ETQW_SHUFFLE_SWAP ) {
		players.Sort( SortShuffle );
	}
	int numTeams = Etqw_NumTeams();
	if ( numTeams == 0 ) {
		return;
	}
	int cycle = 0;
	for ( int i = 0; i < players.Num(); i++ ) {
		idPlayer* player = players[ i ].player;
		if ( mode == ETQW_SHUFFLE_SWAP ) {
			Etqw_SetClientTeam( player, Etqw_GetTeam( ( player->etqwGameTeam->GetIndex() + 1 ) % numTeams ), true );
			continue;
		}
		Etqw_SetClientTeam( player, Etqw_GetTeam( cycle ), true );
		cycle = ( cycle + 1 ) % numTeams;
	}
}

void Etqw_RestartMap( void ) {
	if ( gameRules != NULL && gameLocal.GameState() == GAMESTATE_ACTIVE ) {
		Etqw_ProficiencyResetToBasePoints();
		gameRules->RestartMap();
	}
}

void Etqw_RestartCampaign( void ) {
	if ( gameRules == NULL || rulesMode != RULES_CAMPAIGN || !Etqw_SetCampaign( campaign.name ) ) {
		return;
	}
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "spawnServer %s\n", campaign.maps[ 0 ].c_str() ) );
}

bool Etqw_RulesIsCampaign( void ) {
	return rulesMode == RULES_CAMPAIGN && campaign.maps.Num() > 0;
}

void Etqw_SendClientTeam( int clientNum, int to ) {
	if ( !gameLocal.isMultiplayer || gameLocal.isClient ) {
		return;
	}
	if ( clientNum != gameLocal.localClientNum && !Etqw_IsBot( clientNum ) && !Etqw_HasClientTeam( clientNum ) ) {
		return;
	}
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	msg.Init( buffer, sizeof( buffer ) );
	msg.BeginWriting();
	msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_PLAYERSTATE );
	msg.WriteByte( clientNum );
	msg.WriteString( Etqw_ClientTeam( clientNum ) );
	msg.WriteBits( playerReady[ clientNum ] ? 1 : 0, 1 );
	idPlayer* player = RulesClient( clientNum );
	msg.WriteString( player != NULL ? player->spawnArgs.GetString( "etqw_class" ) : "" );
	msg.WriteByte( player != NULL ? player->spawnArgs.GetInt( "etqw_class_option" ) : 0 );
	networkSystem->ServerSendReliableMessage( to, msg );
}

void Etqw_TeamServerMessage( int clientNum, const idBitMsg& msg ) {
	char name[ MAX_STRING_CHARS ];
	msg.ReadString( name, sizeof( name ) );
	if ( idStr::Icmp( name, "spectator" ) == 0 ) {
		Etqw_SetClientSpectator( RulesClient( clientNum ) );
		return;
	}
	Etqw_SetClientTeam( RulesClient( clientNum ), Etqw_FindTeam( name ), false );
}

void Etqw_TeamClientMessage( const idBitMsg& msg ) {
	int clientNum = msg.ReadByte();
	char name[ MAX_STRING_CHARS ];
	msg.ReadString( name, sizeof( name ) );
	bool ready = msg.ReadBits( 1 ) != 0;
	char className[ MAX_STRING_CHARS ];
	msg.ReadString( className, sizeof( className ) );
	int classOption = msg.ReadByte();
	etqwTeamInfo* team = Etqw_FindTeam( name );
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	if ( team == NULL ) {
		if ( idStr::Icmp( name, "spectator" ) == 0 ) {
			playerReady[ clientNum ] = false;
			Etqw_StoreClientTeam( clientNum, "spectator", "" );
			idPlayer* spectator = RulesClient( clientNum );
			if ( spectator != NULL ) {
				spectator->spawnArgs.Set( "etqw_team", "" );
				Etqw_SetEntityTeam( spectator, NULL );
			}
		}
		return;
	}
	playerReady[ clientNum ] = ready;
	idStr playerClass;
	if ( clientNum == gameLocal.localClientNum ) {
		playerClass = Etqw_EquivalentClass( g_etqwClass.GetString(), Etqw_FindTeam( Etqw_ClientTeam( clientNum ) ), team );
	}
	Etqw_StoreClientTeam( clientNum, team->GetLookupName(), playerClass );
	idPlayer* player = RulesClient( clientNum );
	if ( player == NULL ) {
		return;
	}
	if ( player->etqwGameTeam != team ) {
		ApplyPlayerTeam( player, team );
	}
	Etqw_GivePlayerClass( player, className, classOption );
}

void Etqw_ClientUserInfoChanged( int clientNum ) {
	if ( gameLocal.isClient || gameRules == NULL || clientNum == gameLocal.localClientNum || Etqw_IsBot( clientNum ) || Etqw_HasClientTeam( clientNum ) ) {
		return;
	}
	idPlayer* player = RulesClient( clientNum );
	etqwTeamInfo* team = Etqw_FindTeam( Etqw_ClientTeam( clientNum ) );
	if ( player == NULL || team == NULL ) {
		return;
	}
	Etqw_StoreClientTeam( clientNum, team->GetLookupName(), "" );
	bool changed = team != player->etqwGameTeam;
	if ( changed ) {
		ApplyPlayerTeam( player, team );
		Etqw_SetPlayerSpawnPoint( clientNum, NULL );
	}
	Etqw_SendClientTeam( clientNum, -1 );
	const idDeclEtqwGeneric* playerClass = Etqw_SelectPlayerClass( player->spawnArgs, Etqw_ClientClass( clientNum ) );
	if ( playerClass != NULL && idStr::Icmp( playerClass->GetName(), player->spawnArgs.GetString( "etqw_class" ) ) != 0 ) {
		changed = true;
	}
	if ( changed && !player->IsInLimbo() && !player->spectating ) {
		player->EtqwForceRespawn( true );
	}
	gameLocal.Printf( "%s joined %s as %s\n", RulesClientName( player ), team->GetLookupName(), playerClass != NULL ? playerClass->GetName() : "" );
}

void Etqw_RulesClientLeft( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	playerReady[ clientNum ] = false;
	nextReadyToggleTime[ clientNum ] = 0;
	Etqw_EndGameStatsClientLeft( clientNum );
	nextTeamSwitchTime[ clientNum ] = 0;
	Etqw_ClearClientTeam( clientNum );
	Etqw_ProficiencyClear( clientNum );
	Etqw_ClearStats( clientNum );
}

static void Etqw_ClientTeam_f( const idCmdArgs& args ) {
	Etqw_RequestClientTeam( args.Argv( 1 ) );
}

static void Etqw_ClientClass_f( const idCmdArgs& args ) {
	const char* className = args.Argv( 1 );
	if ( Etqw_FindGenericDecl( "playerClass", className ) == NULL ) {
		gameLocal.Warning( "sdGameRules::SetClass_f Invalid Class '%s'", className );
		return;
	}
	int classOption = 0;
	if ( args.Argc() > 2 ) {
		classOption = atoi( args.Argv( 2 ) );
	}
	cvarSystem->SetCVarString( "g_etqwClass", className );
	cvarSystem->SetCVarInteger( "g_etqwClassOption", classOption );
}

void Etqw_RequestClientTeam( const char* name ) {
	bool spectator = idStr::Icmp( name, "spectator" ) == 0;
	if ( Etqw_FindTeam( name ) == NULL && !spectator ) {
		gameLocal.Printf( "usage: clientTeam gdf | strogg | spectator\n" );
		return;
	}
	if ( gameLocal.isClient ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_TEAM );
		msg.WriteString( name );
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}
	if ( spectator ) {
		Etqw_SetClientSpectator( gameLocal.GetLocalPlayer() );
		return;
	}
	Etqw_SetClientTeam( gameLocal.GetLocalPlayer(), Etqw_FindTeam( name ), false );
}
