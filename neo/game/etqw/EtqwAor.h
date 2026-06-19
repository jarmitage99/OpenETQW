#ifndef __GAME_ETQW_AOR_H__
#define __GAME_ETQW_AOR_H__

class idEntity;
class idPlayer;

void					Etqw_AorSetClient( const idPlayer *viewer );
bool					Etqw_AorCheckEntity( int clientNum, const idEntity *ent, bool inPVS );
bool					Etqw_AorRelayUserCmds( const idPlayer *other );
void					Etqw_AorMark( int clientNum, int entityNum, int time );
void					Etqw_AorClearClient( int clientNum );
void					Etqw_AorSetDeferred( const idEntity *ent, int sequence );
bool					Etqw_AorDeferred( const idEntity *ent );

#endif
