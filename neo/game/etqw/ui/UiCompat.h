#ifndef __ETQW_UI_UICOMPAT_H__
#define __ETQW_UI_UICOMPAT_H__

#include "idlib/TokenCache.h"
#include "framework/DeclManager.h"
#include "framework/DeclTable.h"
#include "framework/FileSystem.h"
#include "framework/File.h"
#include "framework/DeclEntityDef.h"
#include "renderer/Material.h"
#include "renderer/ModelManager.h"
#include "sound/sound.h"
#include "framework/KeyInput.h"
#include "etqw/EtqwAtmosphere.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwInventory.h"

idTokenCache&		UI_TokenCache( void );
bool				UI_ParseDict( idLexer& src, idDict& dict );
const char*			UI_ParseBracedSection( idLexer& src, idStr& out, int tabs, bool parseFirstBrace, char intro, char outro );

ID_INLINE unsigned short UI_TokenIndex( const idToken& token ) {
	return UI_TokenCache().FindToken( token );
}

class sdDeclLocStr {
public:
	const wchar_t*		GetText( void ) const { return text.c_str(); }
	const char*			GetName( void ) const { return name.c_str(); }
	int					Index( void ) const { return index; }
	declState_t			GetState( void ) const { return state; }

	idStr				name;
	declState_t			state;
	idWStr				text;
	int					index;
};

class sdUIDeclLocStrType {
public:
	const sdDeclLocStr*	operator[]( const char* name ) const { return LocalFind( name, false ); }
	const sdDeclLocStr*	LocalFind( const char* name, bool makeDefault = true ) const;
	const sdDeclLocStr*	LocalFindByIndex( int index, bool forceParse = true ) const;
	int					Num( void ) const;
};

template< class T >
class sdUIDeclType {
public:
						sdUIDeclType( const char* typeName_ ) : typeName( typeName_ ) {}

	const T*			operator[]( const char* name ) const { return LocalFind( name, false ); }
	const T*			LocalFind( const char* name, bool makeDefault = true ) const {
							return static_cast< const T* >( declManager->FindType( Type(), name, makeDefault ) );
						}
	const T*			LocalFindByIndex( int index, bool forceParse = true ) const {
							return static_cast< const T* >( declManager->DeclByIndex( Type(), index, forceParse ) );
						}
	int					Num( void ) const { return declManager->GetNumDecls( Type() ); }
	declType_t			Type( void ) const { return declManager->GetDeclTypeFromName( typeName ); }

private:
	const char*			typeName;
};

class sdDeclGUI;
class sdDeclGUITheme;
class etqwTeamInfo;
class etqwPlayerTask;
class etqwVehicle;
typedef etqwTeamInfo sdTeamInfo;
typedef etqwPlayerTask sdPlayerTask;
typedef etqwVehicle sdTransport;
typedef etqwVehicle sdUsableInterface;
typedef int ammoType_t;
typedef int playerTeamTypes_t;
typedef int playerClassTypes_t;
class idDeclEtqwGeneric;
class idDeclEtqwAtmosphere;
class idDeclEtqwStringMap;
typedef idDeclEtqwGeneric sdDeclPlayerClass;
typedef idDeclEtqwGeneric sdDeclInvSlot;
class sdDeclRadialMenu;
typedef idDeclEtqwStringMap sdDeclStringMap;
typedef idDeclEtqwAtmosphere sdDeclAtmosphere;

class sdUIDeclHolder {
public:
										sdUIDeclHolder( void );

	const idMaterial*					FindMaterial( const char* name, bool makeDefault = true ) const { return declManager->FindMaterial( name, makeDefault ); }
	const idSoundShader*				FindSoundShader( const char* name, bool makeDefault = true ) const { return declManager->FindSound( name, makeDefault ); }
	const idDeclTable*					FindTable( const char* name, bool makeDefault = true ) const { return declTableType.LocalFind( name, makeDefault ); }
	const sdDeclAtmosphere*				FindAtmosphere( const char* name, bool makeDefault = true ) const { return declAtmosphereType.LocalFind( name, makeDefault ); }
	const sdDeclLocStr*					FindLocStr( const char* name ) const { return declLocStrType.LocalFind( name, true ); }
	const sdDeclLocStr*					FindLocStrByIndex( int index ) const { return declLocStrType.LocalFindByIndex( index, true ); }

	sdUIDeclLocStrType					declLocStrType;
	sdUIDeclType< idMaterial >			declMaterialType;
	sdUIDeclType< idSoundShader >		declSoundShaderType;
	sdUIDeclType< idDeclTable >			declTableType;
	sdUIDeclType< sdDeclGUI >			declGUIType;
	sdUIDeclType< sdDeclGUITheme >		declGUIThemeType;
	sdUIDeclType< sdDeclAtmosphere >	declAtmosphereType;
	sdUIDeclType< sdDeclPlayerClass >	declPlayerClassType;
	sdUIDeclType< sdDeclInvSlot >		declInvSlotType;
	sdUIDeclType< sdDeclRadialMenu >	declRadialMenuType;
	sdUIDeclType< sdDeclStringMap >		declStringMapType;
	sdUIDeclType< idDeclModelDef >		declModelDefType;
	sdUIDeclType< idDeclEntityDef >		declEntityDefType;
};

extern sdUIDeclHolder declHolder;

class sdUserInterface {
public:
	virtual					~sdUserInterface( void ) {}
	virtual void			Draw( void ) = 0;
	virtual void			Activate( void ) = 0;
	virtual void			OnInputInit( void ) = 0;
	virtual void			OnInputShutdown( void ) = 0;
};

class idCVarCallback {
public:
	virtual					~idCVarCallback( void ) {}
	virtual void			OnChanged( void ) = 0;
};

void				UI_RegisterCVarCallback( idCVar& cvar, idCVarCallback* callback );
void				UI_UnRegisterCVarCallback( idCVar& cvar, idCVarCallback* callback );
void				UI_CheckCVarCallbacks( void );

typedef keyNum_t keyNum_e;
const keyNum_t K_INVALID = static_cast< keyNum_t >( -1 );
const keyNum_t K_0 = static_cast< keyNum_t >( '0' );
const keyNum_t K_1 = static_cast< keyNum_t >( '1' );

enum usercmdLocalImpulse_t {
	ULI_ADMIN_MENU = 0,
	ULI_QUICKCHAT = 1,
	ULI_LIMBO_MENU = 2,
	ULI_COMMAND_MAP = 3,
	ULI_TASK_MENU = 4,
	ULI_FIRETEAM = 5,
	ULI_MENU_EVENT_CLICK = 6,
	ULI_MENU_EVENT_GENERAL1 = 7,
	ULI_MENU_EVENT_GENERAL2 = 8,
	ULI_MENU_EVENT_GENERAL3 = 9,
	ULI_MENU_EVENT_GENERAL4 = 10,
	ULI_MENU_EVENT_GENERAL5 = 11,
	ULI_MENU_EVENT_GENERAL6 = 12,
	ULI_MENU_EVENT_NAV_FORWARD = 13,
	ULI_MENU_EVENT_NAV_BACKWARD = 14,
	ULI_MENU_EVENT_ACCEPT = 15,
	ULI_MENU_EVENT_CANCEL = 16,
	ULI_SHOWLOCATIONS = 17,
	ULI_CONTEXT = 18,
	ULI_VOTE_MENU = 19,
	ULI_SHOW_WAYPOINTS = 20,
	ULI_MENU_NEWLINE = 21,
	ULI_MENU_EVENT_CONTEXT = 22,
	ULI_SHOW_FIRETEAM = 23,
	ULI_NUM_IMPULSES = 24
};

class sdFilePtr {
public:
							sdFilePtr( idFile* file_ ) : file( file_ ) {}
							~sdFilePtr( void ) {
								if ( file != NULL ) {
									fileSystem->CloseFile( file );
								}
							}
	idFile*					Get( void ) const { return file; }
	idFile*					operator->( void ) const { return file; }
	bool					IsValid( void ) const { return file != NULL; }
	void					Release( void ) {
								if ( file != NULL ) {
									fileSystem->CloseFile( file );
									file = NULL;
								}
							}

private:
	idFile*					file;
};

const int SND_ANY = 0;
const int SND_MUSIC = 1;
const int SND_PLAYER_VO = 2;

ID_INLINE bool UI_ContainsPoint( const idVec4& rect, const idVec2& point ) {
	return !( ( point.x < rect.x ) || ( point.x > rect.x + rect.z ) || ( point.y < rect.y ) || ( point.y > rect.y + rect.w ) );
}

ID_INLINE void UI_EraseRange( idStr& text, int start, int count ) {
	int length = text.Length();
	if ( length == 0 || count == 0 ) {
		return;
	}
	if ( start < 0 ) {
		start = 0;
	}
	if ( start >= length ) {
		return;
	}
	if ( count < 0 || start + count > length ) {
		count = length - start;
	}
	text = text.Left( start ) + text.Right( length - start - count );
}

ID_INLINE void UI_EraseRange( idWStr& text, int start, int count ) {
	text.EraseRange( start, count );
}

void				idSplitStringIntoList( idStrList& list, const char* string, const char* separator = "|" );
void				idSplitStringIntoList( idWStrList& list, const wchar_t* string, const wchar_t* separator = L"|" );
void				UI_CollapseColors( idStr& text );
void				UI_RenderGuiWorld( idRenderWorld* world, const renderView_t& view, const sdDeclAtmosphere* atmosphere );
bool				UI_QuerySpeakers( int numSpeakers );
idWStr				UI_LocalizeText( const char* name );
idWStr				UI_LocalizeText( const char* name, const idWStrList& args );
const char*			UI_MS2HMS( double ms );
char*				va_floatstring( const char* fmt, ... );
bool				UI_Parse1DMatrix( idLexer& src, int x, float* m, bool expectCommas );

typedef enum mouseButton_e {
	M_INVALID = 0,
	M_MOUSE1 = 1,
	M_MOUSE2,
	M_MOUSE3,
	M_MOUSE4,
	M_MOUSE5,
	M_MOUSE6,
	M_MOUSE7,
	M_MOUSE8,
	M_MOUSE9,
	M_MOUSE10,
	M_MOUSE11,
	M_MOUSE12,
	M_MWHEELDOWN,
	M_MWHEELUP,
	M_NUM_MOUSEBUTTONS
} mouseButton_t;

typedef enum imeEvent_e {
	IMEV_COMPOSITION_START,
	IMEV_COMPOSITION_END,
	IMEV_COMPOSITION_UPDATE,
	IMEV_COMPOSITION_COMMIT
} imeEvent_t;

typedef enum {
	SDSE_NONE,
	SDSE_KEY,
	SDSE_CHAR,
	SDSE_MOUSE,
	SDSE_MOUSE_BUTTON,
	SDSE_CONTROLLER_MOUSE,
	SDSE_CONTROLLER_AXIS,
	SDSE_CONTROLLER_BUTTON,
	SDSE_CONSOLE,
	SDSE_GUI,
	SDSE_IME
} sdSysEventType_t;

class sdSysEvent {
public:
							sdSysEvent( void ) : type( SDSE_NONE ), value( 0 ), value2( 0 ), ptr( NULL ) {}
							sdSysEvent( sdSysEventType_t type_, int value_, int value2_, const void* ptr_ = NULL ) : type( type_ ), value( value_ ), value2( value2_ ), ptr( ptr_ ) {}

	bool					IsKeyEvent( void ) const { return type == SDSE_KEY; }
	bool					IsCharEvent( void ) const { return type == SDSE_CHAR; }
	bool					IsRealMouseEvent( void ) const { return type == SDSE_MOUSE; }
	bool					IsMouseEvent( void ) const { return type == SDSE_MOUSE || type == SDSE_CONTROLLER_MOUSE; }
	bool					IsControllerMouseEvent( void ) const { return type == SDSE_CONTROLLER_MOUSE; }
	bool					IsMouseButtonEvent( void ) const { return type == SDSE_MOUSE_BUTTON; }
	bool					IsConsoleEvent( void ) const { return type == SDSE_CONSOLE; }
	bool					IsControllerButtonEvent( void ) const { return type == SDSE_CONTROLLER_BUTTON; }
	bool					IsGuiEvent( void ) const { return type == SDSE_GUI; }
	bool					IsIMEEvent( void ) const { return type == SDSE_IME; }

	float					GetXCoord( void ) const { return static_cast< float >( value ); }
	float					GetYCoord( void ) const { return static_cast< float >( value2 ); }
	const char*				GetCommand( void ) const { return reinterpret_cast< const char* >( ptr ); }
	bool					IsKeyDown( void ) const { return ( value2 & 0x1 ) != 0; }
	unsigned int			GetScanCode( void ) const { return static_cast< unsigned int >( value ); }
	keyNum_e				GetKey( void ) const { return static_cast< keyNum_e >( value ); }
	wchar_t					GetChar( void ) const { return value2; }
	bool					IsKeyRepeat( void ) const { return ( value2 & 0x2 ) != 0; }
	mouseButton_t			GetMouseButton( void ) const { return static_cast< mouseButton_t >( value ); }
	int						GetGuiAction( void ) const { return value; }
	bool					IsButtonDown( void ) const { return ( value2 & 0x1 ) != 0; }
	int						GetControllerHash( void ) const { return value2 >> 1; }
	int						GetButton( void ) const { return value; }
	imeEvent_t				GetIMEEvent( void ) const { return static_cast< imeEvent_t >( value ); }
	const wchar_t*			GetCompositionString( void ) const { return reinterpret_cast< const wchar_t* >( ptr ); }

	sdSysEventType_t		type;
	int						value;
	int						value2;
	const void*				ptr;
};

class sdIME {
public:
	static const int MAX_CANDLIST = 9;
	static const int MAX_CANDIDATE_LENGTH = 256;

	enum state_e {
		IME_STATE_OFF,
		IME_STATE_ON,
		IME_STATE_ENGLISH
	};

	enum lang_e {
		IME_LANG_NEUTRAL,
		IME_LANG_CHINESE,
		IME_LANG_CHINESE_SIMPLIFIED,
		IME_LANG_CHINESE_TRADITIONAL,
		IME_LANG_KOREAN,
		IME_LANG_JAPANESE
	};

	bool					LangSupportsIME( void ) const { return false; }
	void					Enable( bool enable ) {}
	bool					IsEnabled( void ) const { return false; }
	void					FinalizeString( bool send = false ) {}
	int						GetCursorChars( void ) const { return 0; }
	bool					IsReadingWindowActive( void ) const { return false; }
	bool					IsHorizontalReading( void ) const { return false; }
	bool					VerticalCandidateLine( void ) const { return false; }
	state_e					GetState( void ) const { return IME_STATE_OFF; }
	const wchar_t*			GetIndicator( void ) const { return L""; }
	bool					IsCandidateListActive( void ) const { return false; }
	const wchar_t*			GetCandidate( const unsigned int index ) const { return L""; }
	int						GetCandidateCount( void ) const { return 0; }
	int						GetCandidateSelection( void ) const { return 0; }
	const wchar_t*			GetCompositionString( void ) const { return L""; }
	const byte*				GetCompositionStringAttributes( void ) const { return NULL; }
	lang_e					GetLanguage( void ) const { return IME_LANG_NEUTRAL; }
	lang_e					GetPrimaryLanguage( void ) const { return IME_LANG_NEUTRAL; }
};

class sdUIKeyboard {
public:
	bool					IsConsoleKey( const sdSysEvent& event ) const;
	keyNum_e				ConvertCharToKey( wchar_t ch ) const;
};

class sdUISys {
public:
	sdIME&					IME( void ) { return ime; }
	sdUIKeyboard&			Keyboard( void ) { return keyboard; }
	int						Milliseconds( void ) const;
	void					SetClipboardData( const wchar_t* text );
	idWStr					GetClipboardData( void );
	void					OpenURL( const char* url, bool quit );

private:
	sdIME					ime;
	sdUIKeyboard			keyboard;
};

extern sdUISys* uiSys;

#include "etqw/ui/UiKeys.h"
#include "etqw/ui/DeviceContext.h"
#include "etqw/ui/DeviceContextHelper.h"

#include "etqw/ui/DeclGUI.h"
#include "etqw/ui/DeclGUITheme.h"
#include "etqw/ui/DeclRadialMenu.h"
#include "etqw/ui/WorldToScreen.h"

#endif
