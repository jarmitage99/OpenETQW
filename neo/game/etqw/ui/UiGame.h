#ifndef __ETQW_UI_UIGAME_H__
#define __ETQW_UI_UIGAME_H__

class sdUserInterfaceScope;
class sdUserInterfaceManager;
class sdUIScopeParser;
class sdUserInterfaceLocal;
class sdHudModule;
class sdPlayerProperties;
class sdLimboProperties;
class sdGlobalProperties;

class sdUIGameLocal {
public:
								sdUIGameLocal( void );

	sdUserInterfaceScope*		GetGlobalUserInterfaceScope( sdUserInterfaceScope& scope, const char* name );
	sdUserInterfaceScope*		GetUserInterfaceScope( sdUserInterfaceScope& scope, idLexer* src );
	sdProperties::sdProperty*	GetUserInterfaceProperty_r( const guiHandle_t handle, const char* propertyName, sdProperties::ePropertyType expectedType );
	sdBindContext*				GetDefaultBindContext( void );
	guiHandle_t					LoadUserInterface( const char* name, bool requireUnique, bool permanent, const char* theme = "default", sdHudModule* module = NULL );
	sdUserInterfaceLocal*		GetUserInterface( const guiHandle_t handle );
	void						FreeUserInterface( guiHandle_t handle );
	int							ToGuiTime( int time ) const { return time + timeOffset; }
	void						SendEntityCommand( idEntity* entity, const char* command, bool network );
	const char*					GetCookieString( const char* key );
	int							GetCookieInt( const char* key );
	void						SetCookieString( const char* key, const char* value );
	void						SetCookieInt( const char* key, int value );

	const renderView_t&			GetCurrentView( void );
	idPlayer*					GetLocalViewPlayer( void );
	idPlayer*					GetClient( int clientNum );
	bool						IsDedicated( void ) const { return gameLocal.isServer && gameLocal.localClientNum < 0; }
	void						CalcFov( float baseFov, float& fovX, float& fovY, const int width, const int height, const float correctYAspect ) const;

	sdPlayerProperties&			localPlayerProperties;
	sdLimboProperties&			limboProperties;
	sdGlobalProperties&			globalProperties;
	int							timeOffset = 0;
	bool						serverIsRepeater = false;
};

extern sdUIGameLocal uiGame;

#endif
