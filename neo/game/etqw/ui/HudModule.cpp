#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/UserInterfaceTypes.h"
#include "etqw/ui/PlayerProperties.h"
#include "etqw/ui/CrosshairInfo.h"
#include "etqw/ui/HudModule.h"
#include "Player.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UIList.h"
#include "Weapon.h"




sdHudModule::sdHudModule( void ) :
	_manualDraw( false ),
	_allowInhibit( true ),
	_inhibitUserCommands( false ),
	_inhibitControllerMovement( false ),
	_inhibitGuiFocus( false ),
	_passive( false ),
	_hideWeapon( false ),
	_sort( 0 ),
	_enabled( false ),
	_activated( false ) {
	_node.SetOwner( this );
	_drawNode.SetOwner( this );
}

void sdHudModule::InitGui( const char* guiName, bool permanent ) {
	_guiHandle = uiGame.LoadUserInterface( guiName, false, permanent, "default", this );

	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( _guiHandle );
	if ( ui ) {
		ui->Deactivate();
	}
}

sdHudModule::~sdHudModule( void ) {
	uiGame.FreeUserInterface( _guiHandle );
}

void sdHudModule::Draw( void ) {
	sdUserInterfaceLocal* ui = GetGui();
	if ( ui ) {
		ui->Draw();
	}
}

sdProperties::sdProperty* sdHudModule::GetProperty( const char* name, sdProperties::ePropertyType type ) {
	sdProperties::sdProperty* prop = _properties.GetProperty( name, sdProperties::PT_INVALID, false );
	if ( prop && prop->GetValueType() != type ) {
		gameLocal.Error( "sdHudModule::GetProperty: type mismatch for property '%s'", name );
	}
	return prop;
}

sdProperties::sdProperty* sdHudModule::GetProperty( const char* name ) {
	return _properties.GetProperty( name, sdProperties::PT_INVALID, false );
}

void sdHudModule::Enable( bool enable, bool urgent, bool timedOut ) {
	if ( _enabled == enable ) {
		return;
	}

	_enabled = enable;

	if ( _enabled ) {
		_activated = false;
		if ( _passive ) {
			Activate();
			uiGame.localPlayerProperties.PushPassiveHudModule( *this );
		} else {
			if ( urgent ) {
				uiGame.localPlayerProperties.PushActiveHudModuleUrgent( *this );
			} else {
				uiGame.localPlayerProperties.PushActiveHudModule( *this );
			}
		}
		uiGame.localPlayerProperties.AddDrawHudModule( *this );
	} else {
		_activated = false;

		if( !timedOut ) {
			idPlayer* player = gameLocal.GetLocalPlayer();
			if ( player ) {
				if ( DoWeaponLock() ) {
					UI_SetClientWeaponLock( player, false );
				}
			}
		}

		OnCancel();
		sdUserInterfaceLocal* ui = uiGame.GetUserInterface( _guiHandle );
		if ( ui ) {
			ui->Deactivate();
		}
		_node.Remove();
		_drawNode.Remove();
	}
}

bool sdHudModule::HandleGuiEvent( const sdSysEvent* event ) {
	if ( ( event->IsKeyEvent() && event->IsKeyDown() && event->GetKey() == K_ESCAPE ) ||
			( event->IsGuiEvent() && event->GetGuiAction() == ULI_MENU_EVENT_CANCEL ) ) {
		Enable( false );
		return true;
	}
	return false;
}

sdUserInterfaceLocal* sdHudModule::GetGui( void ) const {
	return uiGame.GetUserInterface( _guiHandle );
}

void sdHudModule::Activate( void ) {
	if ( _activated ) {
		return;
	}

	_activated = true;
	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( _guiHandle );
	if ( ui ) {
		ui->Activate();
	}

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer != NULL ) {
		if ( DoWeaponLock() ) {
			UI_SetClientWeaponLock( localPlayer, false );
		}
	}

	OnActivate();
}

void sdHudModule::Update( void ) {
	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( _guiHandle );
	if ( ui && _enabled && !ui->IsActive() ) {
		Enable( false );
	}
}

sdLimboMenu::sdLimboMenu( void ) {
	_allowInhibit			= false;
	_inhibitUserCommands	= true;
	_inhibitGuiFocus		= true;
}

bool sdLimboMenu::HandleGuiEvent( const sdSysEvent* event ) {
	sdUserInterfaceLocal* ui = GetGui();
	bool retVal = ui ? ui->PostEvent( event ) : false;

	if( !retVal ) {
		retVal = sdHudModule::HandleGuiEvent( event );
	}

	return retVal;

}

void sdLimboMenu::OnActivate( void ) {
}

void sdLimboMenu::OnCancel( void ) {
}

void sdLimboMenu::Update( void ) {
	sdHudModule::Update();
}

sdDeployMenu::sdDeployMenu( void ) {
	modeToggle							= false;
	lockedAngles[ 0 ]					= 0;
	lockedAngles[ 1 ]					= 0;
	lockedAngles[ 2 ]					= 0;
	rotation							= 0.0f;
	deployableObject					= NULL;
	deployableState						= 0;
}

void sdDeployMenu::SetObject( const idDeclEtqwGeneric* object ) {
	if ( !object ) {
		return;
	}

	deployableObject = object;
}

void sdDeployMenu::OnActivate( void ) {
	modeToggle = false;
}

bool sdDeployMenu::HandleGuiEvent( const sdSysEvent* event ) {

	return sdHudModule::HandleGuiEvent( event );
}

void sdDeployMenu::FreeDecals( void ) {
	UI_DeployMenuFreeVisuals();
}

void sdDeployMenu::OnCancel( void ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer ) {
		UI_RaiseWeapon( localPlayer );
	}

	FreeDecals();
}

void sdDeployMenu::Update( void ) {
	sdHudModule::Update();

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();

	if ( !deployableObject || !localPlayer ) {
		return;
	}

	if ( !AllowRotation() ) {
		rotation = 0.0f;
	}

	UI_DeployMenuUpdateVisuals( localPlayer, deployableObject, deployableState, modeToggle, rotation, position );
}

void sdDeployMenu::UsercommandCallback( usercmd_t& cmd ) {
	if ( modeToggle ) {
		cmd.forwardmove = 0;
		cmd.rightmove = 0;
		cmd.upmove = 0;

		for ( int i = 0; i < 3; i++ ) {
			if ( !UI_IsGamePaused() ) {
				rotation += SHORT2ANGLE( cmd.angles[ i ] - lockedAngles[ i ] );
			}
			cmd.angles[ i ] = lockedAngles[ i ];
		}
	}
}

void sdDeployMenu::SetDeployMode( bool mode ) {
	if ( mode ) {
		idPlayer* localPlayer = gameLocal.GetLocalPlayer();

		for ( int i = 0; i < 3; i++ ) {
			lockedAngles[ i ] = localPlayer->usercmd.angles[ i ];
		}
	}

	modeToggle = mode;
}

bool sdDeployMenu::AllowRotation( void ) const {
	return deployableObject != NULL ? UI_DeployableAllowRotation( deployableObject ) : true;
}

void sdDeployMenu::HandleInput( void ) {
}


bool sdRadialMenuModule::HandleGuiEvent( const sdSysEvent* event ) {

	bool controllerMouse = event->IsControllerMouseEvent();
	if ( g_radialMenuMouseInput.GetInteger() == 0 &&
		!controllerMouse &&
		( event->IsMouseEvent() ||
		( event->IsMouseButtonEvent() ) ) ) {
		return false;
	}

	if ( g_radialMenuStyle.GetInteger() == 1 && event->IsMouseEvent() ) {
		return false;
	}

	sdUserInterfaceLocal* ui = GetGui();
	bool retVal = ui ? ui->PostEvent( event ) : false;

	if ( !retVal ) {
		retVal |= sdHudModule::HandleGuiEvent( event );
	}

	if( controllerMouse ) {
		return true;
	}

	return ( g_radialMenuMouseInput.GetInteger() == 2 && event->IsMouseEvent() ) ? false : retVal;
}

bool sdRadialMenuModule::DoWeaponLock( void ) const {
	return g_radialMenuMouseInput.GetInteger() != 0;
}

bool sdRadialMenuModule::GetSensitivity( float& x, float& y ) {
	if( g_radialMenuMouseInput.GetInteger() == 0 ) {
		return false;
	}

	if( g_radialMenuMouseInput.GetInteger() == 2 ) {
		return false;
	}

	x = 0.0f;
	y = 0.0f;
	return true;
}

void sdRadialMenuModule::UsercommandCallback( usercmd_t& cmd ) {

}

bool sdChatMenu::HandleGuiEvent( const sdSysEvent* event ) {
	if ( sdHudModule::HandleGuiEvent( event ) ) {
		return true;
	}

	sdUserInterfaceLocal* ui = GetGui();
	return ui ? ui->PostEvent( event ) : false;
}

bool sdTakeViewNoteMenu::HandleGuiEvent( const sdSysEvent* event ) {
	if ( sdHudModule::HandleGuiEvent( event ) ) {
		return true;
	}

	sdUserInterfaceLocal* ui = GetGui();
	return ui ? ui->PostEvent( event ) : false;
}

void sdWeaponSelectionMenu::UpdateGui( void ) {
}

void sdWeaponSelectionMenu::UsercommandCallback( usercmd_t& cmd ) {
	if( switchActive == AT_ENABLED ) {
		cmd.buttons &= ~( BUTTON_ATTACK | BUTTON_ZOOM );
	}
}

bool sdWeaponSelectionMenu::DoWeaponLock( void ) const {
	return switchActive == AT_ENABLED;
}

void sdWeaponSelectionMenu::SetSwitchActive( eActivationType set ) {
	if ( switchActive == set ) {
		return;
	}

	if( switchActive != AT_DIRECT_SELECTION && set == AT_DISABLED ) {
		idPlayer* player = gameLocal.GetLocalPlayer();
		UI_SetClientWeaponLock( player, true );
	}

	switchActive = set;
	UpdateGui();

}

void sdPostProcess::DrawPost( void ) {
	if ( g_skipPostProcess.GetBool() || !UI_HasAtmosphere() ) {
		return;
	}
	sdHudModule::Draw();
}

void sdQuickChatMenu::OnActivate( void ) {
	sdRadialMenuModule::OnActivate();
	idPlayer* player = gameLocal.GetLocalPlayer();
	if( player != NULL ) {
		const sdCrosshairInfo& info = UI_GetCrosshairInfo( player );
		if( info.IsValid() ) {
			uiGame.localPlayerProperties.SetContextEntity( info.GetEntity() );
		}
	}
}

void sdQuickChatMenu::OnCancel( void ) {
	sdRadialMenuModule::OnCancel();
	idPlayer* player = gameLocal.GetLocalPlayer();
	if( player != NULL ) {
		uiGame.localPlayerProperties.SetContextEntity( NULL );
	}
}

bool sdFireTeamMenu::HandleGuiEvent( const sdSysEvent* event ) {
	sdUserInterfaceLocal* ui = GetGui();
	if( ui && ui->PostEvent( event ) ) {
		return true;
	}

	return sdHudModule::HandleGuiEvent( event );
}
