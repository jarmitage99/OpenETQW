#ifndef __GAME_ETQW_DEPLOY_H__
#define __GAME_ETQW_DEPLOY_H__

class idPlayer;
class idDeclEtqwGeneric;

enum {
	DR_CLEAR = 0,
	DR_WARNING = 1,
	DR_FAILED = 2,
	DR_CONDITION_FAILED = 3,
	DR_OUT_OF_RANGE = 4
};

void		Etqw_DeployThink( void );
void		Etqw_DeployMapShutdown( void );
int			Etqw_DeployPreview( idPlayer* player, const idDeclEtqwGeneric* object, idVec3& point );
float		Etqw_DeployRotation( void );
bool		Etqw_PlayerDeployActive( const idPlayer* player );
bool		Etqw_PlayerHasDeployRequest( const idPlayer* player );
void		Etqw_PlayerActivatePressed( const idPlayer* player );
bool		Etqw_BotRequestDeployment( idPlayer* player, const char* objectName, const idVec3& point, float rotation );

#endif
