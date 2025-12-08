#ifndef __GAME_ETQW_REQUIREMENTS_H__
#define __GAME_ETQW_REQUIREMENTS_H__

class idEntity;
class etqwTeamInfo;

bool			Etqw_CheckRequirements( const char* expression, idEntity* main, idEntity* other );
bool			Etqw_RadarCovers( etqwTeamInfo* team, const idVec3& point, int mask );
bool			Etqw_JammerCovers( etqwTeamInfo* team, const idVec3& point, int mask );
bool			Etqw_IsSpotted( idEntity* ent );
void			Etqw_RequirementsMapShutdown( void );

#endif
