#ifndef __GAME_ETQW_MENUS_H__
#define __GAME_ETQW_MENUS_H__

class idPlayer;
class idEntity;
class idUserInterface;
class idDeclEtqwGeneric;
class idBitMsg;

void		Etqw_MenusInit( void );
void		Etqw_MenusMapShutdown( void );
void		Etqw_MenusFilterUsercmd( idPlayer* player );
bool		Etqw_MenusViewFrozen( void );
void		Etqw_MenusServerInputMessage( int clientNum, const idBitMsg& msg );
void		Etqw_SendQuickChat( idPlayer* sender, const idDeclEtqwGeneric* quickChat, idPlayer* recipient, idEntity* target );
void		Etqw_QuickChatServerMessage( int clientNum, const idBitMsg& msg );
void		Etqw_QuickChatClientMessage( const idBitMsg& msg );
idStr		Etqw_ChatLocation( idPlayer* player );
idStr		Etqw_LocationText( const idVec3& position );

extern idCVar g_showChatLocation;
void		Etqw_SetQuickChatMuted( int clientNum, bool mute );

#endif
