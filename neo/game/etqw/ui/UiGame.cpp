#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/PlayerProperties.h"
#include "etqw/ui/LimboProperties.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UserInterfaceManagerLocal.h"
#include "etqw/ui/UiMain.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/ui/SDNetManager.h"
#include "etqw/ui/DemoProperties.h"
#include "etqw/ui/AdminProperties.h"
#include "etqw/ui/UpdateProperties.h"
#include "etqw/ui/WayPointManager.h"

#include "Player.h"

static sdPlayerProperties	localPlayerPropertiesLocal;
static sdLimboProperties	limboPropertiesLocal;
static sdGlobalProperties	globalPropertiesLocal;

sdUIGameLocal uiGame;

struct uiGameScope_t {
	const char*				name;
	sdUserInterfaceScope*	scope;
};

static idList< uiGameScope_t >	uiScopes;
static guiHandle_t				uiMainMenuHandle;
static guiHandle_t				uiSystemUIHandle;
static guiHandle_t				pureWaitHandle;
static guiHandle_t				uiLevelLoadHandle;

static idDict					uiCookies;
static bool						uiInitialized = false;

sdUIGameLocal::sdUIGameLocal( void ) :
	localPlayerProperties( localPlayerPropertiesLocal ),
	limboProperties( limboPropertiesLocal ),
	globalProperties( globalPropertiesLocal ) {
}

sdUserInterfaceScope* sdUIGameLocal::GetGlobalUserInterfaceScope( sdUserInterfaceScope& scope, const char* name ) {
	for( int i = 0; i < uiScopes.Num(); i++ ) {
		if( idStr::Icmp( name, uiScopes[ i ].name ) == 0 ) {
			return uiScopes[ i ].scope;
		}
	}
	return NULL;
}

sdUserInterfaceScope* sdUIGameLocal::GetUserInterfaceScope( sdUserInterfaceScope& scope, idLexer* src ) {
	idToken dot;
	idToken token;

	if ( !src->ReadToken( &token ) ) {
		return &scope;
	}

	if ( token.type != TT_NAME ) {
		src->UnreadToken( &token );
		return &scope;
	}

	sdUserInterfaceScope* altScope = &scope;

	sdUserInterfaceScope* globalScope = GetGlobalUserInterfaceScope( scope, token );
	if ( globalScope ) {
		if ( !src->ReadToken( &dot ) || dot != "." ) {
			src->UnreadToken( &dot );
			src->UnreadToken( &token );
			return &scope;
		}
		src->ReadToken( &token );
		altScope = globalScope;
	}

	while( true ) {
		sdUserInterfaceScope* temp;
		if ( !token.Cmp( "self" ) ) {
			temp = altScope;
		} else {
			temp = altScope->GetSubScope( token );
		}

		if ( !temp || !src->ReadToken( &dot ) ) {
			src->UnreadToken( &token );
			return altScope;
		}

		if ( dot != "." ) {
			src->UnreadToken( &dot );
			src->UnreadToken( &token );
			return altScope;
		}

		src->ReadToken( &token );
		altScope = temp;

		if ( token.type != TT_NAME ) {
			return altScope;
		}
	}
}

sdProperties::sdProperty* sdUIGameLocal::GetUserInterfaceProperty_r( const guiHandle_t handle, const char* propertyName, sdProperties::ePropertyType expectedType ) {
	sdUserInterfaceLocal* ui = GetUserInterface( handle );
	if ( ui == NULL ) {
		return NULL;
	}

	sdProperties::sdProperty* property = ui->GetState().GetProperty( propertyName, expectedType );
	if( property ) {
		return property;
	}

	idLexer parser( propertyName, idStr::Length( propertyName ), "GetUserInterfaceProperty_r", sdDeclGUI::LEXER_FLAGS | LEXFL_NOERRORS );
	sdUserInterfaceScope* scope = GetUserInterfaceScope( ui->GetState(), &parser );
	if( scope ) {
		idToken token;
		if( parser.ReadToken( &token ) ) {
			return scope->GetProperty( token, expectedType );
		}
	}
	return NULL;
}

sdBindContext* sdUIGameLocal::GetDefaultBindContext( void ) {
	return keyInputManager->GetDefaultBindContext();
}

guiHandle_t sdUIGameLocal::LoadUserInterface( const char* name, bool requireUnique, bool permanent, const char* theme, sdHudModule* module ) {
	return etqwUiManager->AllocUI( name, requireUnique, permanent, theme, module );
}

sdUserInterfaceLocal* sdUIGameLocal::GetUserInterface( const guiHandle_t handle ) {
	return static_cast< sdUserInterfaceLocal* >( etqwUiManager->GetUserInterface( handle ) );
}

void sdUIGameLocal::FreeUserInterface( guiHandle_t handle ) {
	etqwUiManager->FreeUserInterface( handle );
}

void sdUIGameLocal::SendEntityCommand( idEntity* entity, const char* command, bool network ) {
	if ( entity == NULL ) {
		return;
	}
	UI_SendEntityGuiCommand( gameLocal.GetLocalPlayer(), entity, command, network );
}

const char* sdUIGameLocal::GetCookieString( const char* key ) {
	return uiCookies.GetString( va( "cookie_%s", key ) );
}

int sdUIGameLocal::GetCookieInt( const char* key ) {
	return uiCookies.GetInt( va( "cookie_%s", key ) );
}

void sdUIGameLocal::SetCookieString( const char* key, const char* value ) {
	uiCookies.Set( va( "cookie_%s", key ), value );
}

void sdUIGameLocal::SetCookieInt( const char* key, int value ) {
	uiCookies.SetInt( va( "cookie_%s", key ), value );
}

idPlayer* sdUIGameLocal::GetClient( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return NULL;
	}
	idEntity* entity = gameLocal.entities[ clientNum ];
	if ( entity == NULL || !entity->IsType( idPlayer::Type ) ) {
		return NULL;
	}
	return static_cast< idPlayer* >( entity );
}

idPlayer* sdUIGameLocal::GetLocalViewPlayer( void ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		return NULL;
	}
	if ( localPlayer->spectating && localPlayer->spectator != localPlayer->entityNumber ) {
		idPlayer* followed = GetClient( localPlayer->spectator );
		if ( followed != NULL ) {
			return followed;
		}
	}
	return localPlayer;
}

const renderView_t& sdUIGameLocal::GetCurrentView( void ) {
	static renderView_t emptyView;
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL || localPlayer->GetRenderView() == NULL ) {
		memset( &emptyView, 0, sizeof( emptyView ) );
		emptyView.viewaxis.Identity();
		emptyView.fov_x = 90.0f;
		emptyView.fov_y = 90.0f;
		emptyView.width = SCREEN_WIDTH;
		emptyView.height = SCREEN_HEIGHT;
		return emptyView;
	}
	return *localPlayer->GetRenderView();
}

void sdUIGameLocal::CalcFov( float baseFov, float& fovX, float& fovY, const int width, const int height, const float correctYAspect ) const {
	float x = width / idMath::Tan( baseFov / 360.0f * idMath::PI );
	if ( correctYAspect > 0.0f ) {
		x /= correctYAspect;
	}
	float y = idMath::ATan( height, x );
	fovY = y * 360.0f / idMath::PI;

	const float screenWidth = static_cast< float >( renderSystem->GetScreenWidth() );
	const float screenHeight = static_cast< float >( renderSystem->GetScreenHeight() );
	if ( screenHeight <= 0.0f || idMath::Fabs( screenWidth / screenHeight - 4.0f / 3.0f ) < 0.01f ) {
		fovX = baseFov;
		return;
	}

	const float ratioX = screenWidth;
	const float ratioY = screenHeight;
	y = ratioY / idMath::Tan( fovY / 360.0f * idMath::PI );
	if ( correctYAspect > 0.0f ) {
		y *= ( height / static_cast< float >( width ) ) * ( SCREEN_WIDTH / static_cast< float >( SCREEN_HEIGHT ) );
	}
	fovX = idMath::ATan( ratioX, y ) * 360.0f / idMath::PI;

	if ( fovX < baseFov && correctYAspect == 0.0f ) {
		fovX = baseFov;
		x = ratioX / idMath::Tan( fovX / 360.0f * idMath::PI );
		fovY = idMath::ATan( ratioY, x ) * 360.0f / idMath::PI;
	}
}

void UI_RenderGuiWorld( idRenderWorld* world, const renderView_t& view, const sdDeclAtmosphere* atmosphere ) {
	if ( atmosphere != NULL && atmosphere->ambientCubeMap.Length() ) {
		int cube = Etqw_RegisterAmbientCube( atmosphere->ambientCubeMap );
		if ( cube > 0 ) {
			world->FloodAmbientCube( vec3_origin, cube );
		}
	}
	world->RenderScene( &view );
}

bool Etqw_UIAvailable( void ) {
	return cvarSystem->GetCVarInteger( "net_serverDedicated" ) == 0;
}

void Etqw_UIRegisterDecls( void ) {
	declManager->RegisterDeclType( "gui", DECL_ETQW_GUI, idDeclAllocator< sdDeclGUI > );
	declManager->RegisterDeclType( "guiTheme", DECL_ETQW_GUITHEME, idDeclAllocator< sdDeclGUITheme > );
	declManager->RegisterDeclType( "radialMenuDef", DECL_ETQW_RADIALMENU, idDeclAllocator< sdDeclRadialMenu > );
	declManager->RegisterDeclFolder( "guis", ".gui", DECL_ETQW_GUI );
	declManager->RegisterDeclFolder( "guis/themes", ".guitheme", DECL_ETQW_GUITHEME );
	declManager->RegisterDeclFolder( "menus", ".radialmenu", DECL_ETQW_RADIALMENU );
}

static void AddScope( const char* name, sdUserInterfaceScope* scope ) {
	uiGameScope_t& entry = uiScopes.Alloc();
	entry.name = name;
	entry.scope = scope;
}

void Etqw_UIInit( void ) {
	if ( uiInitialized ) {
		return;
	}
	uiInitialized = true;

	sdDeclGUI::InitDefines();
	sdDeclGUI::AddDefine( va( "MSG_OK %i", UI_MSG_OK ) );
	sdDeclGUI::AddDefine( va( "MSG_OKCANCEL %i", UI_MSG_OKCANCEL ) );
	sdDeclGUI::AddDefine( va( "MSG_YESNO %i", UI_MSG_YESNO ) );
	sdDeclGUI::AddDefine( va( "MSG_DOWNLOAD_YESNO %i", UI_MSG_DOWNLOAD_YESNO ) );
	sdDeclGUI::AddDefine( va( "MSG_NEED_PASSWORD %i", UI_MSG_NEED_PASSWORD ) );
	sdDeclGUI::AddDefine( va( "MSG_NEED_AUTH %i", UI_MSG_NEED_AUTH ) );
	sdDeclGUI::AddDefine( va( "MSG_ABORT %i", UI_MSG_ABORT ) );
	sdDeclGUI::AddDefine( va( "CHAT_MODE_MESSAGE %i", UI_CHAT_MODE_MESSAGE ) );
	sdDeclGUI::AddDefine( va( "CHAT_MODE_OBITUARY %i", UI_CHAT_MODE_OBITUARY ) );

	uiGame.globalProperties.Init();
	uiGame.limboProperties.Init();
	uiGame.localPlayerProperties.Init();
	UI_DemoPropertiesInit();
	UI_AdminPropertiesInit();
	UI_SDNetInit();
	UI_UpdatePropertiesInit();

	etqwUiManager->Init();

	uiScopes.Clear();
	AddScope( "player", &uiGame.localPlayerProperties );
	AddScope( "globals", &uiGame.globalProperties );
	AddScope( "limbo", &uiGame.limboProperties );
	AddScope( "demo", &UI_DemoScope() );
	AddScope( "admin", &UI_AdminScope() );
	AddScope( "sdnet", &UI_SDNetScope() );
	AddScope( "updates", &UI_UpdatesScope() );
	UI_SDNetRegisterListEnumerators();

	UI_RegisterListEnumerators();
	UI_RegisterGuiCommands();

	if ( Etqw_UIAvailable() ) {
		uiMainMenuHandle = uiGame.LoadUserInterface( "mainmenu", false, true );
		uiSystemUIHandle = uiGame.LoadUserInterface( "system", false, true );
		pureWaitHandle = uiGame.LoadUserInterface( "purewait", false, true );
		if ( sdUserInterfaceLocal* systemUI = uiGame.GetUserInterface( uiSystemUIHandle ) ) {
			systemUI->Activate();
		}
	}
}

bool Etqw_UIUsesGameMenus( void ) {
	return uiInitialized && Etqw_UIAvailable() && uiGame.GetUserInterface( uiMainMenuHandle ) != NULL;
}

void Etqw_UIShowMainMenu( void ) {
	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( uiMainMenuHandle );
	if ( ui == NULL ) {
		return;
	}
	ui->Activate();
}

bool Etqw_UIIsMainMenuActive( void ) {
	if ( sdUserInterfaceLocal* ui = uiGame.GetUserInterface( uiMainMenuHandle ) ) {
		return ui->IsActive();
	}
	return false;
}

static void FrontEndFrame( void ) {
	UI_CheckCVarCallbacks();
	etqwUiManager->Update( false );
	UI_SDNetRunFrame();
}

void Etqw_UIDrawMainMenu( void ) {
	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( uiMainMenuHandle );
	if ( ui == NULL ) {
		return;
	}
	FrontEndFrame();
	deviceContext->BeginEmitFullScreen();
	ui->Draw();
	if ( sdUserInterfaceLocal* systemUI = uiGame.GetUserInterface( uiSystemUIHandle ) ) {
		systemUI->Draw();
	}
	deviceContext->End();
}

static sdSysEvent ConvertEvent( int evType, int evValue, int evValue2 ) {
	if ( evType == SE_KEY ) {
		if ( evValue >= K_MOUSE1 && evValue <= K_MOUSE8 ) {
			return sdSysEvent( SDSE_MOUSE_BUTTON, M_MOUSE1 + ( evValue - K_MOUSE1 ), evValue2 );
		}
		if ( evValue == K_MWHEELUP ) {
			return sdSysEvent( SDSE_MOUSE_BUTTON, M_MWHEELUP, evValue2 );
		}
		if ( evValue == K_MWHEELDOWN ) {
			return sdSysEvent( SDSE_MOUSE_BUTTON, M_MWHEELDOWN, evValue2 );
		}
		return sdSysEvent( SDSE_KEY, evValue, evValue2 );
	}
	if ( evType == SE_CHAR ) {
		return sdSysEvent( SDSE_CHAR, evValue, evValue );
	}
	if ( evType == SE_MOUSE ) {
		return sdSysEvent( SDSE_MOUSE, evValue, evValue2 );
	}
	return sdSysEvent();
}

static int MenuAction( int key ) {
	if ( key == K_ENTER || key == K_KP_ENTER ) {
		return ULI_MENU_EVENT_ACCEPT;
	}
	if ( key == K_ESCAPE ) {
		return ULI_MENU_EVENT_CANCEL;
	}
	if ( key == K_TAB ) {
		return common->IsKeyDown( K_SHIFT ) ? ULI_MENU_EVENT_NAV_BACKWARD : ULI_MENU_EVENT_NAV_FORWARD;
	}
	return -1;
}

bool Etqw_UIHandleMainMenuEvent( int evType, int evValue, int evValue2 ) {
	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( uiMainMenuHandle );
	if ( ui == NULL || !ui->IsActive() ) {
		return false;
	}
	if ( evType == SE_KEY && evValue2 != 0 && MenuAction( evValue ) != -1 ) {
		sdSysEvent action( SDSE_GUI, MenuAction( evValue ), 1 );
		if ( ui->PostEvent( &action ) ) {
			return true;
		}
	}
	if ( evType == SE_MOUSE_ABS ) {
		ui->SetCursor( evValue * ui->GetScreenDimensions().x / renderSystem->GetScreenWidth(), evValue2 * ui->GetScreenDimensions().y / renderSystem->GetScreenHeight() );
		evType = SE_MOUSE;
		evValue = 0;
		evValue2 = 0;
	}
	sdSysEvent event = ConvertEvent( evType, evValue, evValue2 );
	if ( event.type == SDSE_NONE ) {
		return false;
	}
	return ui->PostEvent( &event );
}

void Etqw_UIMessageBox( int type, const char* title, const char* message, const char* arg ) {
	if ( !Etqw_UIUsesGameMenus() ) {
		return;
	}
	sdUserInterfaceScope* scope = uiGame.globalProperties.GetSubScope( "messageBox" );
	if ( scope == NULL ) {
		gameLocal.Warning( "idGameLocal::MessageBox: Couldn't find global 'messageBox' scope in guiGlobals." );
		return;
	}
	idWStr text;
	if ( message != NULL ) {
		idWStrList args;
		if ( arg != NULL ) {
			args.Append( va( L"%hs", arg ) );
		}
		text = UI_LocalizeText( message, args );
	} else {
		text = va( L"%hs", arg != NULL ? arg : "" );
	}
	gameLocal.Printf( "message box %d '%s': %ls\n", type, title, text.c_str() );
	if ( sdProperties::sdProperty* property = scope->GetProperty( "message", sdProperties::PT_WSTRING ) ) {
		*property->value.wstringValue = text;
	}
	if ( sdProperties::sdProperty* property = scope->GetProperty( "title", sdProperties::PT_INT ) ) {
		*property->value.intValue = declHolder.FindLocStr( title )->Index();
	}
	if ( sdProperties::sdProperty* property = scope->GetProperty( "type", sdProperties::PT_FLOAT ) ) {
		*property->value.floatValue = static_cast< float >( type );
	}
	if ( sdProperties::sdProperty* property = scope->GetProperty( "active", sdProperties::PT_FLOAT ) ) {
		*property->value.floatValue = 1.0f;
	}
}

void Etqw_UICloseMessageBox( void ) {
	if ( !uiInitialized || uiGame.IsDedicated() ) {
		return;
	}
	sdUserInterfaceScope* scope = uiGame.globalProperties.GetSubScope( "messageBox" );
	if ( scope == NULL ) {
		gameLocal.Warning( "idGameLocal::MessageBox: Couldn't find global 'messageBox' scope in guiGlobals." );
		return;
	}
	if ( sdProperties::sdProperty* property = scope->GetProperty( "active", sdProperties::PT_FLOAT ) ) {
		*property->value.floatValue = 0.0f;
	}
}

void Etqw_UIShowLevelLoadScreen( const char* mapName ) {
	if ( !uiInitialized || uiGame.IsDedicated() ) {
		return;
	}
	Etqw_UICloseMessageBox();
	if ( sdUserInterfaceLocal* ui = uiGame.GetUserInterface( pureWaitHandle ) ) {
		ui->Deactivate( false );
	}
	if ( !uiLevelLoadHandle.IsValid() ) {
		uiLevelLoadHandle = uiGame.LoadUserInterface( "loadscreen", false, true );
	}
	UI_HookUpdateCampaignStats( true );
	if ( sdUserInterfaceLocal* ui = uiGame.GetUserInterface( uiLevelLoadHandle ) ) {
		ui->SetCurrentTime( uiSys->Milliseconds() );
		ui->Activate();
	}
}

void Etqw_UILoadStatus( const char* locName, int percent ) {
	if ( !uiInitialized || !Etqw_UIAvailable() ) {
		return;
	}
	idWStrList args;
	if ( percent >= 0 ) {
		args.Append( va( L"%d", percent ) );
	}
	UI_SetGUIWString( UI_GUI_GLOBALS_HANDLE, "mapinfo.mapStatus", UI_LocalizeText( locName, args ).c_str() );
}

void Etqw_UIHideLevelLoadScreen( void ) {
	if ( sdUserInterfaceLocal* ui = uiGame.GetUserInterface( uiLevelLoadHandle ) ) {
		ui->Deactivate();
	}
}

void Etqw_UIDrawLoadScreen( void ) {
	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( uiLevelLoadHandle );
	if ( ui == NULL ) {
		return;
	}
	deviceContext->BeginEmitFullScreen();
	ui->Activate();
	ui->SetCurrentTime( uiSys->Milliseconds() );
	ui->Update();
	ui->Draw();
	deviceContext->End();
}

void Etqw_UIShutdown( void ) {
	if ( !uiInitialized ) {
		return;
	}
	uiInitialized = false;

	uiGame.localPlayerProperties.ShutdownGUIs();
	uiMainMenuHandle.Release();
	uiSystemUIHandle.Release();
	pureWaitHandle.Release();
	uiLevelLoadHandle.Release();
	etqwUiManager->Clear( true );
	etqwUiManager->Shutdown();
	UI_SDNetShutdown();
	UI_UpdatePropertiesShutdown();
	UI_AdminPropertiesShutdown();
	UI_DemoPropertiesShutdown();
	uiGame.localPlayerProperties.Shutdown();
	uiGame.limboProperties.Shutdown();
	uiGame.globalProperties.Shutdown();
	uiScopes.Clear();
	keyInputManager->Shutdown();
	UI_HookShutdown();
	uiCookies.Clear();
	idWStr::ShutdownMemory();
}

void Etqw_UIMapInit( void ) {
	if ( !uiInitialized || uiGame.IsDedicated() ) {
		return;
	}
	if ( sdUserInterfaceLocal* ui = uiGame.GetUserInterface( uiMainMenuHandle ) ) {
		ui->Deactivate( true );
	}
	const idDict* mapInfo = Etqw_RulesMapInfo();
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "mapinfo.numObjectives", mapInfo != NULL ? mapInfo->GetFloat( "numObjectives", "0" ) : 0.0f );
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "game.isRunning", 1.0f );
	uiGame.localPlayerProperties.InitGUIs();
	sdWayPointManager::GetInstance().Init();
}

void Etqw_UIMapShutdown( void ) {
	if ( !uiInitialized ) {
		return;
	}
	UI_ClearChat();
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "game.isRunning", 0.0f );
	uiGame.localPlayerProperties.ShutdownGUIs();
}

void Etqw_UIRunFrame( void ) {
	if ( !uiInitialized || uiGame.IsDedicated() ) {
		return;
	}
	UI_CheckCVarCallbacks();
	UI_SDNetRunFrame();
	UI_ChatThink();
	uiGame.localPlayerProperties.SetLocalPlayer( gameLocal.GetLocalPlayer() );
	idPlayer* viewPlayer = uiGame.GetLocalViewPlayer();
	idEntity* proxy = viewPlayer != NULL ? Etqw_PlayerProxy( viewPlayer ) : NULL;
	if ( UI_GetActiveViewProxy() != proxy ) {
		UI_SetActiveViewProxy( proxy );
	}
	uiGame.localPlayerProperties.UpdateHudModules();
	UI_UpdateTaskWayPoints();
	sdWayPointManager::GetInstance().Think();
	if ( !Etqw_UIIsMainMenuActive() ) {
		etqwUiManager->Update( false );
	}
}

static bool InhibitHud( idPlayer* localPlayer ) {
	if ( !g_showHud.GetBool() ) {
		return true;
	}
	sdHudModule* module = uiGame.localPlayerProperties.GetActiveHudModule();
	if ( module != NULL && module->GetGui() != NULL ) {
		return false;
	}
	return localPlayer->GuiActive();
}

static bool SkipWorldRender( void ) {
	for ( sdHudModule* module = uiGame.localPlayerProperties.GetDrawHudModule(); module != NULL; module = module->GetDrawNode().Next() ) {
		const sdUserInterfaceLocal* ui = module->GetGui();
		if ( ui != NULL && ui->TestGUIFlag( sdUserInterfaceLocal::GUI_INHIBIT_GAME_WORLD ) ) {
			return true;
		}
	}
	if ( sdUserInterfaceLocal* scoreboardUI = uiGame.GetUserInterface( uiGame.localPlayerProperties.GetScoreBoard() ) ) {
		return scoreboardUI->TestGUIFlag( sdUserInterfaceLocal::GUI_INHIBIT_GAME_WORLD );
	}
	return false;
}

static void DrawScoreBoard( idPlayer* player ) {
	sdUserInterfaceLocal* scoreboardUI = uiGame.GetUserInterface( uiGame.localPlayerProperties.GetScoreBoard() );
	if ( scoreboardUI == NULL ) {
		return;
	}

	bool skipWorldRender = SkipWorldRender();
	bool showScores = player != NULL && ( player->usercmd.buttons & BUTTON_SCORES ) != 0;

	if ( ( showScores && !skipWorldRender ) || uiGame.localPlayerProperties.ShouldShowEndGame() ) {
		if ( !scoreboardUI->IsActive() ) {
			scoreboardUI->Activate();
			if ( uiGame.localPlayerProperties.ShouldShowEndGame() ) {
				sdChatMenu* menu = uiGame.localPlayerProperties.GetChatMenu();
				if ( menu->Enabled() ) {
					menu->Enable( false );
				}
				sdLimboMenu* limboMenu = uiGame.localPlayerProperties.GetLimboMenu();
				if ( limboMenu->Enabled() ) {
					limboMenu->Enable( false );
				}
			}
		}
		scoreboardUI->Draw();
	} else if ( scoreboardUI->IsActive() ) {
		scoreboardUI->Deactivate();
	}
}

void Etqw_UIDrawHud( idPlayer* viewPlayer ) {
	if ( !uiInitialized || uiGame.IsDedicated() ) {
		return;
	}
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	uiGame.localPlayerProperties.Update( viewPlayer );
	uiGame.limboProperties.Update();
	UI_AdminPropertiesUpdate();

	deviceContext->BeginEmitFullScreen();

	uiGame.localPlayerProperties.GetPostProcess()->DrawPost();

	if ( localPlayer != NULL ) {
		bool drawHud = !InhibitHud( localPlayer );

		for ( sdHudModule* module = uiGame.localPlayerProperties.GetDrawHudModule(); module != NULL; module = module->GetDrawNode().Next() ) {
			if ( module->ManualDraw() ) {
				continue;
			}
			if ( drawHud || !module->AllowInhibit() ) {
				module->Draw();
			}
		}
		if ( drawHud ) {
			DrawScoreBoard( localPlayer );
		}
	}

	deviceContext->End();
}

static bool PostEvent( const sdSysEvent& event ) {
	if ( !uiInitialized ) {
		return false;
	}
	sdHudModule* module = uiGame.localPlayerProperties.GetActiveHudModule();
	if ( module != NULL && module->HandleGuiEvent( &event ) ) {
		return true;
	}
	if ( UI_RulesIsEndGame() ) {
		sdUserInterfaceLocal* scoreboardUI = uiGame.GetUserInterface( uiGame.localPlayerProperties.GetScoreBoard() );
		if ( scoreboardUI != NULL && scoreboardUI->PostEvent( &event ) ) {
			return true;
		}
	}
	return false;
}

static bool TranslateGuiBind( const idKey& key, sdKeyCommand** cmd ) {
	sdHudModule* module = uiGame.localPlayerProperties.GetActiveHudModule();
	if ( module != NULL ) {
		sdUserInterfaceLocal* ui = module->GetGui();
		if ( ui != NULL && ui->Translate( key, cmd ) ) {
			return true;
		}
	}
	if ( UI_RulesIsEndGame() ) {
		sdUserInterfaceLocal* scoreboardUI = uiGame.GetUserInterface( uiGame.localPlayerProperties.GetScoreBoard() );
		if ( scoreboardUI != NULL && scoreboardUI->Translate( key, cmd ) ) {
			return true;
		}
	}
	return false;
}

static idHashTable< idStr >	pressedTranslatedBinds;

static bool RunTranslatedBind( int keyNum, bool down ) {
	const char* keyName = va( "%d", keyNum );
	if ( !down ) {
		idStr* pressed = NULL;
		if ( pressedTranslatedBinds.Get( keyName, &pressed ) ) {
			if ( ( *pressed )[ 0 ] == '+' ) {
				cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "-%s %d\n", pressed->c_str() + 1, keyNum ) );
			}
			pressedTranslatedBinds.Remove( keyName );
			return true;
		}
		return false;
	}
	idKey* key = keyInputManager->GetKey( keyNum );
	if ( key == NULL ) {
		return false;
	}
	sdKeyCommand* cmd = NULL;
	if ( !TranslateGuiBind( *key, &cmd ) || cmd == NULL ) {
		return false;
	}
	idStr binding = cmd->GetBinding();
	pressedTranslatedBinds.Set( keyName, binding );
	if ( binding.IsEmpty() ) {
		return true;
	}
	if ( binding[ 0 ] == '+' ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "%s %d\n", binding.c_str(), keyNum ) );
	} else {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "%s\n", binding.c_str() ) );
	}
	return true;
}

bool Etqw_UIHandleKeyEvent( int key, bool down ) {
	bool handled;
	if ( key >= K_MOUSE1 && key <= K_MOUSE8 ) {
		handled = PostEvent( sdSysEvent( SDSE_MOUSE_BUTTON, M_MOUSE1 + ( key - K_MOUSE1 ), down ? 1 : 0 ) );
	} else if ( key == K_MWHEELUP ) {
		handled = PostEvent( sdSysEvent( SDSE_MOUSE_BUTTON, M_MWHEELUP, down ? 1 : 0 ) );
	} else if ( key == K_MWHEELDOWN ) {
		handled = PostEvent( sdSysEvent( SDSE_MOUSE_BUTTON, M_MWHEELDOWN, down ? 1 : 0 ) );
	} else if ( down && MenuAction( key ) != -1 && PostEvent( sdSysEvent( SDSE_GUI, MenuAction( key ), 1 ) ) ) {
		handled = true;
	} else {
		handled = PostEvent( sdSysEvent( SDSE_KEY, key, down ? 1 : 0 ) );
	}
	if ( handled ) {
		return true;
	}
	return RunTranslatedBind( key, down );
}

bool Etqw_UIHandleCharEvent( int ch ) {
	return PostEvent( sdSysEvent( SDSE_CHAR, ch, ch ) );
}

bool Etqw_UIHandleMouseEvent( int dx, int dy ) {
	return PostEvent( sdSysEvent( SDSE_MOUSE, dx, dy ) );
}

