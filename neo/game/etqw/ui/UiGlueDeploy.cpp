#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/PlayerProperties.h"
#include "etqw/ui/HudModule.h"
#include "etqw/ui/UiMain.h"
#include "etqw/EtqwDeploy.h"

static sdDeployMenu* DeployMenu( void ) {
	if ( !Etqw_UIAvailable() ) {
		return NULL;
	}
	return uiGame.localPlayerProperties.GetDeployMenu();
}

void UI_DeploySetObject( const idDeclEtqwGeneric* object ) {
	sdDeployMenu* menu = DeployMenu();
	if ( menu == NULL ) {
		return;
	}
	menu->SetObject( object );
}

void UI_DeploySetState( int state ) {
	sdDeployMenu* menu = DeployMenu();
	if ( menu == NULL ) {
		return;
	}
	menu->SetState( state );
}

void UI_DeploySetMode( bool mode ) {
	sdDeployMenu* menu = DeployMenu();
	if ( menu == NULL || gameLocal.GetLocalPlayer() == NULL ) {
		return;
	}
	menu->SetDeployMode( mode );
}

void UI_DeployMenuUpdateVisuals( idPlayer* player, const idDeclEtqwGeneric* object, int state, bool rotateMode, float& rotation, idVec3& position ) {
	idVec3 point;
	if ( Etqw_DeployPreview( player, object, point ) != DR_OUT_OF_RANGE ) {
		position = point;
	}
	if ( UI_DeployableAllowRotation( object ) ) {
		rotation = Etqw_DeployRotation();
	}
}

void UI_DeployMenuFreeVisuals( void ) {
}
