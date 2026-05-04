#ifndef __GAME_ETQW_AAS_H__
#define __GAME_ETQW_AAS_H__

enum {
	ETQW_AAS_PLAYER,
	ETQW_AAS_VEHICLE,
	ETQW_AAS_NUM_TYPES
};

void		Etqw_AASLoad( const char* mapName );
void		Etqw_AASClear( void );
int			Etqw_AASTravelFlags( const char* team );
void		Etqw_AASAddAvoid( const idVec3& point );
bool		Etqw_AASFindPath( int type, const idVec3& start, const idVec3& goal, int travelFlags, idList< idVec3 >& points, const char* routeMaskName = NULL, const idList< idBounds >* dangers = NULL );
void		Etqw_AASEnableReachability( const char* name, int team, bool enable );
void		Etqw_AASEnableArea( const char* name, const idBounds& bounds, int team, bool enable );
void		Etqw_AASDisableAreaInLocation( int type, const idVec3& location );

#endif
