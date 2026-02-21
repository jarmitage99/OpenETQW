#ifndef __GAME_ETQW_RULES_H__
#define __GAME_ETQW_RULES_H__

#include "gamesys/Class.h"
#include "etqw/script/Script_Interface.h"

class etqwTeamInfo;
class idPlayer;
class idBitMsg;
class idBitMsgDelta;

class etqwGameRules : public idClass {
public:
	CLASS_PROTOTYPE( etqwGameRules );

	enum gameState_t {
		GS_INACTIVE = 0,
		GS_WARMUP,
		GS_COUNTDOWN,
		GS_GAMEON,
		GS_GAMEREVIEW,
		GS_NEXTGAME,
		GS_NEXTMAP
	};

								etqwGameRules( void );
	virtual						~etqwGameRules( void );

	void						Init( void );
	void						NewMap( void );
	void						Run( void );
	void						EndGame( void );
	void						SetWinner( etqwTeamInfo* team ) { winningTeam = team; }
	etqwTeamInfo*				GetWinner( void ) const { return winningTeam; }
	void						SetAttacker( etqwTeamInfo* team ) { attackingTeam = team; }
	void						SetDefender( etqwTeamInfo* team ) { defendingTeam = team; }
	int							GetState( void ) const { return gameState; }
	int							GetGameTime( void ) const;
	void						OnNetworkEvent( const char* message );
	void						OnConnect( idEntity* player );
	void						RestartMap( void );
	void						AdminStart( void ) { adminStarted = true; }
	void						PostFrame( void );
	void						NextMap( void );
	void						StopWatchTimeLimitHit( void );
	void						UpdateReviewResults( void );
	void						WriteToSnapshot( idBitMsgDelta& msg ) const;
	void						ReadFromSnapshot( const idBitMsgDelta& msg );
	int							GetMatchStartedTime( void ) const { return matchStartedTime; }
	int							GetNextStateTime( void ) const { return nextStateSwitch; }
	const char*					GetWarmupStatus( void ) const;

	virtual etqwScript::idScriptObject*	GetEtqwScriptObject( void ) const { return scriptObject; }

private:
	idStr						reviewResults;

	void						NewState( gameState_t state );
	void						NextStateDelayed( gameState_t state, int delay );
	bool						CanStartMatch( void ) const;
	int							NumClients( void ) const;
	int							GetTimeLimit( void ) const;
	void						CallScript( const char* name );
	void						CheckRespawns( bool force );
	int							ArePlayersReady( bool checkMin ) const;

	etqwScript::idScriptObject*	scriptObject;
	gameState_t					gameState;
	gameState_t					nextState;
	int							nextStateSwitch;
	int							matchStartedTime;
	int							clientTimeLimit;
	etqwTeamInfo*				winningTeam;
	etqwTeamInfo*				attackingTeam;
	etqwTeamInfo*				defendingTeam;
	mutable int					autoReadyStartTime;
	bool						restartPending;
	bool						adminStarted;
};

class etqwObjectiveManager : public idClass {
public:
	CLASS_PROTOTYPE( etqwObjectiveManager );

	static const int			MAX_OBJECTIVES = 8;
	static const int			MAX_TEAMS = 4;

								etqwObjectiveManager( void );
	virtual						~etqwObjectiveManager( void );

	void						Init( const char* scriptObjectName );
	void						OnMapStart( void );
	void						OnMapShutdown( void );
	void						OnGameStateChange( int newState );
	void						OnNetworkEvent( const char* message );

	int							GetObjectiveState( int objective, int team ) const { return objectiveState[ objective ][ team ]; }
	void						SetObjectiveState( int objective, int team, int state ) { objectiveState[ objective ][ team ] = state; }
	int							GetDescription( int objective, int team ) const { return objectiveDescription[ objective ][ team ]; }
	void						SetDescription( int objective, int team, int description ) { objectiveDescription[ objective ][ team ] = description; }
	int							GetNextObjective( int team ) const { return nextObjective[ team ]; }
	void						SetNextObjective( etqwTeamInfo* team, int objective );
	void						SendState( int clientNum );
	void						WriteToSnapshot( idBitMsgDelta& msg ) const;
	void						ReadFromSnapshot( const idBitMsgDelta& msg );

	virtual etqwScript::idScriptObject*	GetEtqwScriptObject( void ) const { return scriptObject; }

private:
	etqwScript::idScriptObject*	scriptObject;
	int							objectiveState[ MAX_OBJECTIVES ][ MAX_TEAMS ];
	int							objectiveDescription[ MAX_OBJECTIVES ][ MAX_TEAMS ];
	int							nextObjective[ MAX_TEAMS ];
};

enum etqwShuffleMode_t {
	ETQW_SHUFFLE_XP,
	ETQW_SHUFFLE_RANDOM,
	ETQW_SHUFFLE_SWAP
};

etqwGameRules*			Etqw_GetRules( void );
bool					Etqw_IsPlayerReady( int clientNum );
void					Etqw_TogglePlayerReady( idPlayer* player );
bool					Etqw_SetClientTeam( idPlayer* player, etqwTeamInfo* team, bool force );
bool					Etqw_SetClientSpectator( idPlayer* player );
void					Etqw_ShuffleTeams( etqwShuffleMode_t mode );
void					Etqw_RestartMap( void );
void					Etqw_SendClientTeam( int clientNum, int to );
void					Etqw_TeamServerMessage( int clientNum, const idBitMsg& msg );
void					Etqw_TeamClientMessage( const idBitMsg& msg );
void					Etqw_RulesClientLeft( int clientNum );
void					Etqw_ClientUserInfoChanged( int clientNum );
etqwObjectiveManager*	Etqw_GetObjectiveManager( void );
const idDict*			Etqw_RulesMapInfo( void );
void					Etqw_RulesInit( void );
void					Etqw_RulesShutdown( void );
void					Etqw_RulesMapLoad( void );
void					Etqw_RulesMapStart( void );
int						Etqw_RulesTimeToBeat( void );
void					Etqw_RulesMapShutdown( void );
void					Etqw_RulesThink( void );
void					Etqw_RulesPostFrame( void );
void					Etqw_RulesSendState( int clientNum );
void					Etqw_WriteRulesToSnapshot( idBitMsgDelta& msg );
void					Etqw_ReadRulesFromSnapshot( const idBitMsgDelta& msg );
void					Etqw_SendNetworkEvent( const idClass* target, int clientIndex, const char* message );
void					Etqw_NetworkEventClientMessage( const idBitMsg& msg );
void					Etqw_AdminStartMatch( void );
void					Etqw_RestartCampaign( void );
bool					Etqw_RulesIsCampaign( void );
bool					Etqw_RulesKeepProficiency( void );
bool					Etqw_SetCampaign( const char* name );
const char*				Etqw_CampaignMap( int index );
void					Etqw_RequestClientTeam( const char* name );

idStr			Etqw_EquivalentClass( const char* className, etqwTeamInfo* oldTeam, etqwTeamInfo* newTeam );

#endif
