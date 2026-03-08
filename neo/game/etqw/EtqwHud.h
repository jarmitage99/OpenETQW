#ifndef __GAME_ETQW_HUD_H__
#define __GAME_ETQW_HUD_H__

class idPlayer;
class idUserInterface;
class idBitMsg;
class etqwPlayerTask;

const char*		Etqw_Localize( const char* name );
idStr			Etqw_LocalizeArgs( const char* name, const idStrList& values );
idStr			Etqw_LocalizeRaw( const char* name, bool& found );
const char*		Etqw_LocalizeHandle( int handle );
void			Etqw_HudCrosshairBegin( float distance );
void			Etqw_HudObituaryClientMessage( const idBitMsg& msg );
void			Etqw_HudWriteScore( int clientNum, idBitMsgDelta& msg );
void			Etqw_HudClearScores( void );
void			Etqw_HudReadScore( int clientNum, const idBitMsgDelta& msg );
void			Etqw_HudAddMessage( idPlayer* player, const char* text, bool fromServer = true );
void			Etqw_HudAddChatLine( const char* text );
void			Etqw_HudSayFireteam( idPlayer* player, const char* text );
void			Etqw_HudFireteamChatServerMessage( int clientNum, const idBitMsg& msg );
void			Etqw_HudSendToolTip( idPlayer* player, int index );
void			Etqw_HudPlayerKilled( idPlayer* victim, idEntity* attacker );
void			Etqw_HudEntityGuiMessage( idPlayer* player, idEntity* entity, const char* guiMessage );
void			Etqw_HudEntityGuiScriptServerMessage( int clientNum, const idBitMsg& msg, bool network );
void			Etqw_EntityNetworkMessage( idPlayer* player, idEntity* entity, const char* message );
void			Etqw_EntityNetworkEvent( idEntity* entity, const char* message );
void			Etqw_SendEntityCommand( idPlayer* player, idEntity* entity, const char* message, bool network );
void			Etqw_HudCommandMapGuiMessage( idPlayer* player, idEntity* owner, const char* guiMessage );
void			Etqw_HudMapShutdown( void );
void			Etqw_HudInit( void );
const idMaterial*	Etqw_HudActivePlayerIcon( int clientNum );
int				Etqw_HudNumWorldIcons( void );
bool			Etqw_HudWorldIcon( int index, idEntity*& owner, const idMaterial*& material, idVec2& size, bool& above, bool& teamColor, float& cutoff, float& alphaScale );
int				Etqw_HudCurrentToolTip( void );
const etqwPlayerTask*	Etqw_HudPlayerActiveTask( idPlayer* player );
void			Etqw_HudBuildTaskList( idPlayer* player, idList< const etqwPlayerTask* >& list );
idPlayer*		Etqw_HudTaskFireTeamLeader( idPlayer* player );
bool			Etqw_HudTaskAvailable( const etqwPlayerTask* task, idPlayer* player );
void			Etqw_HudRetailThink( idPlayer* player );

void			Etqw_UiCrosshairTrace( idPlayer* player, const trace_t& trace, float distance );
void			Etqw_UiCrosshairBegin( idPlayer* player );
void			Etqw_UiCrosshairEnd( idPlayer* player, bool valid );
void			Etqw_UiCrosshairInvalidate( idPlayer* player, bool clearEntity );
void			Etqw_UiCrosshairSetNumLines( int count );
void			Etqw_UiCrosshairAddLine( void );
void			Etqw_UiCrosshairSetLineText( int index, const wchar_t* text );
void			Etqw_UiCrosshairSetLineTextIndex( int index, int handle );
void			Etqw_UiCrosshairSetLineMaterial( int index, const char* material );
void			Etqw_UiCrosshairSetLineColor( int index, const idVec3& color, float alpha );
void			Etqw_UiCrosshairSetLineSize( int index, float x, float y );
void			Etqw_UiCrosshairSetLineFraction( int index, float fraction );
void			Etqw_UiCrosshairSetLineType( int index, int type );
bool			Etqw_TaskEligible( const etqwPlayerTask* task, idPlayer* player );

#endif
