#ifndef __ETQW_UI_UIMAIN_H__
#define __ETQW_UI_UIMAIN_H__

class idPlayer;
class idEntity;
class idUserInterface;
class idCmdArgs;
class idDeclEtqwGeneric;

enum {
	UI_CHAT_MODE_DEFAULT = 0,
	UI_CHAT_MODE_SAY,
	UI_CHAT_MODE_SAY_TEAM,
	UI_CHAT_MODE_SAY_FIRETEAM,
	UI_CHAT_MODE_QUICK,
	UI_CHAT_MODE_QUICK_TEAM,
	UI_CHAT_MODE_QUICK_FIRETEAM,
	UI_CHAT_MODE_MESSAGE,
	UI_CHAT_MODE_OBITUARY
};

static const int UI_GUI_GLOBALS_HANDLE = -999;

enum {
	UI_MSG_OK = 0,
	UI_MSG_OKCANCEL,
	UI_MSG_YESNO,
	UI_MSG_DOWNLOAD_YESNO,
	UI_MSG_NEED_PASSWORD,
	UI_MSG_ABORT,
	UI_MSG_NEED_AUTH
};

bool		Etqw_UIAvailable( void );

void		Etqw_UIRegisterDecls( void );
void		Etqw_UIInit( void );
void		Etqw_UIShutdown( void );
void		Etqw_UIMapInit( void );
void		Etqw_UIMapShutdown( void );
void		Etqw_UIRunFrame( void );
void		Etqw_UIDrawHud( idPlayer* viewPlayer );
bool		Etqw_UIHandleKeyEvent( int key, bool down );
bool		Etqw_UIHandleCharEvent( int ch );
bool		Etqw_UIHandleMouseEvent( int dx, int dy );
bool		Etqw_UIUsesGameMenus( void );
void		Etqw_UIShowMainMenu( void );
bool		Etqw_UIIsMainMenuActive( void );
void		Etqw_UIDrawMainMenu( void );
bool		Etqw_UIHandleMainMenuEvent( int evType, int evValue, int evValue2 );
void		Etqw_UIShowLevelLoadScreen( const char* mapName );
void		Etqw_UIMessageBox( int type, const char* title, const char* message, const char* arg );
void		Etqw_UICloseMessageBox( void );
void		Etqw_UILoadStatus( const char* locName, int percent );
void		Etqw_UIHideLevelLoadScreen( void );
void		Etqw_UIDrawLoadScreen( void );

bool				Etqw_UIIsRetailGui( const char* name );
idUserInterface*	Etqw_UIAllocSurfaceGui( idEntity* entity, int guiNum, const char* name, const char* theme );
void				Etqw_UISpawnSurfaceGuis( idEntity* entity );
void				Etqw_UIFreeSurfaceGuis( idEntity* entity );
int					Etqw_UISurfaceGuiHandle( const idEntity* entity, int guiNum );

void		UI_AddChatLine( int mode, const wchar_t* text );
void		UI_AddChatLine( int mode, const char* text );
void		UI_ChatThink( void );
void		UI_ClearChat( void );

void		UI_DeploySetObject( const idDeclEtqwGeneric* object );
void		UI_DeploySetState( int state );
void		UI_DeploySetMode( bool mode );

int			UI_AllocHudModule( const char* name, int sort, bool allowInhibit );
void		UI_FreeHudModule( int handle );

void		UI_RegisterGuiCommands( void );

void		UI_SetGUIFloat( int handle, const char* name, float value );
float		UI_GetGUIFloat( int handle, const char* name );
void		UI_SetGUIInt( int handle, const char* name, int value );
void		UI_SetGUIVec2( int handle, const char* name, const idVec2& value );
void		UI_SetGUIVec3( int handle, const char* name, const idVec3& value );
void		UI_SetGUIVec4( int handle, const char* name, const idVec4& value );
void		UI_SetGUIString( int handle, const char* name, const char* value );
void		UI_SetGUIWString( int handle, const char* name, const wchar_t* value );
void		UI_SetGUITheme( int handle, const char* theme );
void		UI_GUIPostNamedEvent( int handle, const char* window, const char* name );

#endif
