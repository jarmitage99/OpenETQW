#ifndef __GAME_ETQW_IK_H__
#define __GAME_ETQW_IK_H__

class idPlayer;
class idAnimatedEntity;

void					Etqw_UpdateScriptEntityHelpers( bool postThink );
void					Etqw_ClearPlayerIKJoints( idPlayer* player );
void					Etqw_PlayerArmIK( idPlayer* player, idAnimatedEntity* target, int left, int right );

#endif
