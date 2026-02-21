#ifndef __GAME_ETQW_ADMIN_H__
#define __GAME_ETQW_ADMIN_H__

class idPlayer;
class idBitMsg;

bool			Etqw_AdminCanCallVote( idPlayer* player, const char* voteName );
int				Etqw_AdminVoteLevel( const char* voteName );
bool			Etqw_AdminPlayerProtected( idPlayer* player, const char* permission );
bool			Etqw_AdminChatBlocked( int clientNum, bool team );
void			Etqw_AdminServerMessage( int clientNum, const idBitMsg& msg );
void			Etqw_AdminClientConnected( int clientNum );
void			Etqw_AdminInit( void );
const char*		Etqw_AdminPlayerGroupName( idPlayer* player, bool& superUser );
int				Etqw_AdminNumUserGroups( void );
const char*		Etqw_AdminUserGroupName( int index );
bool			Etqw_AdminCanControlGroup( idPlayer* player, int index );
bool			Etqw_AdminHasPermission( idPlayer* player, const char* permission );
bool			Etqw_AdminCanLogin( void );
int				Etqw_AdminCommandState( void );
int				Etqw_AdminCommandStateTime( void );

#endif
