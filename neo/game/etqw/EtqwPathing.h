#ifndef __GAME_ETQW_PATHING_H__
#define __GAME_ETQW_PATHING_H__

const int	ETQW_PZF_COMMANDMAP = BIT( 0 );
const int	ETQW_PZF_DEPLOYMENT = BIT( 2 );
const int	ETQW_PZF_PATH = BIT( 3 );
const int	ETQW_PZF_CHOOSABLE = BIT( 7 );

void		Etqw_CreatePlayZone( const idDict& info, const idBounds& bounds );
void		Etqw_ClearPlayZones( void );
int			Etqw_WorldPlayZoneIndex( const idVec3& point );
int			Etqw_NumChoosablePlayZones( void );
const char*	Etqw_ChoosablePlayZoneTitle( int id );
int			Etqw_ChoosablePlayZoneIndex( const idVec3& point );
bool		Etqw_GetPlayZoneCommandMap( const idVec3& point, int flags, idStr& material, idBounds& bounds );
bool		Etqw_GetChoosablePlayZoneCommandMap( int id, idStr& material, idBounds& bounds );
int			Etqw_GetDeploymentMaskHandle( const char* name );
bool		Etqw_CheckDeployMask( const idBounds& bounds, int handle );

#endif
