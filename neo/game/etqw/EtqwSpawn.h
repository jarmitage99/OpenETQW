#ifndef __GAME_ETQW_SPAWN_H__
#define __GAME_ETQW_SPAWN_H__

class idPlayer;
class etqwTeamInfo;

void		Etqw_SpawnInit( void );
void		Etqw_SpawnMapStart( void );
void		Etqw_SpawnMapShutdown( void );
void		Etqw_SpawnThink( void );
bool		Etqw_SelectSpawnSpot( idPlayer* player, idVec3& origin, idAngles& angles );
bool		Etqw_PlayerParachuteActive( int clientNum );
void		Etqw_PlayerStartParachute( idPlayer* player, int deployStartTime );
void		Etqw_SetPlayerSpawnPoint( int clientNum, idEntity* other );
idEntity*	Etqw_GetPlayerSpawnPoint( int clientNum );
void		Etqw_SpawnPointUnRegistered( etqwTeamInfo* team, idEntity* other );

#endif
