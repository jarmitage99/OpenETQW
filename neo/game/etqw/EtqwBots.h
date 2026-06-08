#ifndef __GAME_ETQW_BOTS_H__
#define __GAME_ETQW_BOTS_H__

class idEntity;

bool			Etqw_IsBot( int clientNum );
const char*		Etqw_BotClass( int clientNum );
bool			Etqw_BotWantsVehicle( int clientNum, const idEntity* vehicle );
int				Etqw_BotMCPBoardTime( int clientNum );
int				Etqw_BotCampAction( int clientNum );
const idEntity*	Etqw_BotReviveTarget( int clientNum );
const char*		Etqw_ClientTeam( int clientNum );
void			Etqw_StoreClientTeam( int clientNum, const char* team, const char* playerClass );
void			Etqw_ClearClientTeam( int clientNum );
bool			Etqw_HasClientTeam( int clientNum );
void			Etqw_KickBot( int clientNum );
void			Etqw_BotsInit( void );
void			Etqw_BotsMapShutdown( void );
void			Etqw_BotsFrame( usercmd_t* usercmds );
int				Etqw_BotClassOption( int clientNum );
void			Etqw_BotsSetTeamNeededClass( int team, int neededClass, int sampleClass, int minNeeded, bool priority );
void			Etqw_BotsSwitchTeamWeapons( int team, int playerClass, int desiredWeapon, bool randomly );
void			Etqw_BotsReplan( int team, int playerClass );

#endif
