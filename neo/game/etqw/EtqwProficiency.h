#ifndef __GAME_ETQW_PROFICIENCY_H__
#define __GAME_ETQW_PROFICIENCY_H__

class idPlayer;

int				Etqw_ProficiencyTypeIndex( const char* name );
int				Etqw_ProficiencyNumTypes( void );
int				Etqw_ProficiencyNumLevels( int typeIndex );
int				Etqw_ProficiencyLevelCost( int typeIndex, int level );
float			Etqw_ProficiencyPoints( int clientNum, int typeIndex );
float			Etqw_ProficiencyBasePoints( int clientNum, int typeIndex );
int				Etqw_ProficiencyLevel( int clientNum, int typeIndex );
int				Etqw_ProficiencySpawnLevel( int clientNum, int typeIndex );
float			Etqw_ProficiencyXP( int clientNum );
int				Etqw_ProficiencyRank( int clientNum );
const char*		Etqw_ProficiencyRankTitle( int clientNum, bool shortTitle );
void			Etqw_ProficiencyGive( idPlayer* player, int typeIndex, float count, const char* reason );
void			Etqw_ProficiencyGiveClass( idPlayer* player, float count, const char* reason );
void			Etqw_ProficiencySetSpawnLevels( idPlayer* player );
void			Etqw_ProficiencyClear( int clientNum );
void			Etqw_ProficiencyMapShutdown( void );
void			Etqw_ProficiencyStoreBasePoints( int clientNum );
void			Etqw_ProficiencyResetToBasePoints( void );
void			Etqw_ProficiencyWriteSnapshot( const idPlayer* player, idBitMsgDelta& msg );
void			Etqw_ProficiencyReadSnapshot( idPlayer* player, const idBitMsgDelta& msg );

#endif
