#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/PlayerProperties.h"
#include "etqw/ui/UIObject.h"
#include "etqw/ui/UiMain.h"
#include "etqw/ui/SDNetManager.h"
#include "etqw/EtqwHud.h"

class sdUIScopeParser {
public:
				sdUIScopeParser( const char* text );

	bool		IsLastEntry( void ) const { return entryIndex == entries.Num(); }
	const char* GetNextEntry( void );
	void		Revert( void ) { entryIndex--; }

private:
	char							entryText[ 256 ];
	idStaticList< const char*, 32 > entries;
	int								entryIndex;
};

sdUIScopeParser::sdUIScopeParser( const char* text ) {
	idStr::Copynz( entryText, text, sizeof( entryText ) );

	int len = idStr::Length( entryText );
	( *entries.Alloc() ) = entryText;
	int index = 0;
	while ( ( index = idStr::FindChar( entryText, '.', index, len - 1 ) ) != -1 ) {
		entryText[ index ] = '\0';
		index++;
		const char** entry = entries.Alloc();
		if ( entry == NULL ) {
			gameLocal.Error( "sdUIScopeParser: Max Entries Hit" );
		}
		*entry = &entryText[ index ];
	}

	entryIndex = 0;
}

const char* sdUIScopeParser::GetNextEntry( void ) {
	if ( entryIndex < entries.Num() ) {
		return entries[ entryIndex++ ];
	}
	return NULL;
}

static sdUserInterfaceScope* ParseScope( sdUserInterfaceScope& scope, sdUIScopeParser& src ) {
	sdUserInterfaceScope* altScope = &scope;

	const char* token = src.GetNextEntry();
	if ( src.IsLastEntry() ) {
		src.Revert();
		return altScope;
	}

	sdUserInterfaceScope* globalScope = uiGame.GetGlobalUserInterfaceScope( scope, token );
	if ( globalScope != NULL ) {
		altScope = globalScope;
		token = src.GetNextEntry();
	}

	while ( true ) {
		if ( src.IsLastEntry() ) {
			src.Revert();
			return altScope;
		}

		sdUserInterfaceScope* temp = altScope->GetSubScope( token );
		if ( temp == NULL ) {
			gameLocal.Warning( "idGameLocal::GetUserInterfaceScope Failed To Find Scope: '%s'", token );
			return altScope;
		}

		altScope = temp;
		token = src.GetNextEntry();
	}
}

static sdProperties::sdProperty* FindProperty( int handle, const char* name, sdProperties::ePropertyType type, const char* caller ) {
	if ( !Etqw_UIAvailable() ) {
		return NULL;
	}

	sdUserInterfaceScope* scope;
	if ( handle == UI_GUI_GLOBALS_HANDLE ) {
		scope = &uiGame.globalProperties;
	} else {
		sdUserInterfaceLocal* ui = uiGame.GetUserInterface( handle );
		if ( ui == NULL ) {
			gameLocal.Warning( "idGameLocal::%s: could not find GUI", caller );
			return NULL;
		}
		scope = &ui->GetState();
	}

	sdUIScopeParser parser( name );
	scope = ParseScope( *scope, parser );

	sdProperties::sdProperty* prop = NULL;
	const char* token = parser.GetNextEntry();
	if ( token != NULL ) {
		prop = scope->GetProperty( token, type );
	}
	if ( prop == NULL ) {
		gameLocal.Warning( "idGameLocal::%s: could not find property '%s'", caller, name );
	}
	return prop;
}

void UI_SetGUIFloat( int handle, const char* name, float value ) {
	sdProperties::sdProperty* prop = FindProperty( handle, name, sdProperties::PT_FLOAT, "SetGUIFloat" );
	if ( prop != NULL ) {
		*( prop->value.floatValue ) = value;
	}
}

float UI_GetGUIFloat( int handle, const char* name ) {
	sdProperties::sdProperty* prop = FindProperty( handle, name, sdProperties::PT_FLOAT, "GetGUIFloat" );
	if ( prop != NULL ) {
		return *( prop->value.floatValue );
	}
	return 0.0f;
}

void UI_SetGUIInt( int handle, const char* name, int value ) {
	sdProperties::sdProperty* prop = FindProperty( handle, name, sdProperties::PT_INT, "SetGUIInt" );
	if ( prop != NULL ) {
		*( prop->value.intValue ) = value;
	}
}

void UI_SetGUIVec2( int handle, const char* name, const idVec2& value ) {
	sdProperties::sdProperty* prop = FindProperty( handle, name, sdProperties::PT_VEC2, "SetGUIVec2" );
	if ( prop != NULL ) {
		*( prop->value.vec2Value ) = value;
	}
}

void UI_SetGUIVec3( int handle, const char* name, const idVec3& value ) {
	sdProperties::sdProperty* prop = FindProperty( handle, name, sdProperties::PT_VEC3, "SetGUIVec3" );
	if ( prop != NULL ) {
		*( prop->value.vec3Value ) = value;
	}
}

void UI_SetGUIVec4( int handle, const char* name, const idVec4& value ) {
	sdProperties::sdProperty* prop = FindProperty( handle, name, sdProperties::PT_VEC4, "SetGUIVec4" );
	if ( prop != NULL ) {
		*( prop->value.vec4Value ) = value;
	}
}

void UI_SetGUIString( int handle, const char* name, const char* value ) {
	sdProperties::sdProperty* prop = FindProperty( handle, name, sdProperties::PT_STRING, "SetGUIString" );
	if ( prop != NULL ) {
		*( prop->value.stringValue ) = value;
	}
}

void UI_SetGUIWString( int handle, const char* name, const wchar_t* value ) {
	sdProperties::sdProperty* prop = FindProperty( handle, name, sdProperties::PT_WSTRING, "SetGUIWString" );
	if ( prop != NULL ) {
		*( prop->value.wstringValue ) = value;
	}
}

void UI_SetGUITheme( int handle, const char* theme ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( handle );
	if ( ui == NULL ) {
		gameLocal.Warning( "idGameLocal::SetGUITheme : Could not find GUI." );
		return;
	}
	ui->SetTheme( theme );
}

void UI_GUIPostNamedEvent( int handle, const char* window, const char* name ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( handle );
	if ( ui == NULL ) {
		gameLocal.Warning( "idGameLocal::GUIPostNamedEvent: could not find GUI" );
		return;
	}
	sdUIObject* object = NULL;
	if ( idStr::Length( window ) ) {
		object = ui->GetWindow( window );
	}

	if ( object == NULL && idStr::Length( window ) ) {
		gameLocal.Warning( "idGameLocal::GUIPostNamedEvent: could not find window '%s'", window );
		return;
	}
	if ( object != NULL ) {
		object->PostNamedEvent( name, false );
	} else {
		ui->PostNamedEvent( name );
	}
}

void UI_SendEntityGuiCommand( idPlayer* player, idEntity* entity, const char* command, bool network ) {
	Etqw_SendEntityCommand( player, entity, command, network );
}

int UI_AllocHudModule( const char* name, int sort, bool allowInhibit ) {
	if ( !Etqw_UIAvailable() ) {
		return 0;
	}
	return uiGame.localPlayerProperties.AllocHudModule( name, sort, allowInhibit );
}

void UI_FreeHudModule( int handle ) {
	if ( !Etqw_UIAvailable() ) {
		return;
	}
	uiGame.localPlayerProperties.FreeHudModule( guiHandle_t( handle ) );
}

static void UI_ShowFireTeam_f( const idCmdArgs& args ) {
	uiGame.localPlayerProperties.SetShowFireTeam( true );
}

void UI_RegisterGuiCommands( void ) {
	cmdSystem->AddCommand( "_showFireTeam", UI_ShowFireTeam_f, CMD_FL_GAME, "shows the fireteam list on the HUD while the key is held" );
}
