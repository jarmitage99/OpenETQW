#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/UpdateProperties.h"
#include "etqw/ui/PropertiesImpl.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/DeclGUI.h"

idHashMap< sdUpdateManager::uiFunction_t* > sdUpdateManager::uiFunctions;

static sdUpdateManager updateManagerLocal;

sdUpdateManager::sdUpdateManager( void ) {
}

sdUpdateManager::~sdUpdateManager( void ) {
}

sdProperties::sdProperty* sdUpdateManager::GetProperty( const char* name ) {
	return properties.GetProperty( name, sdProperties::PT_INVALID, false );
}

sdProperties::sdProperty* sdUpdateManager::GetProperty( const char* name, sdProperties::ePropertyType type ) {
	sdProperties::sdProperty* prop = properties.GetProperty( name, sdProperties::PT_INVALID, false );
	if ( prop && prop->GetValueType() != type && type != sdProperties::PT_INVALID ) {
		gameLocal.Error( "sdUpdateManager::GetProperty: type mismatch for property '%s'", name );
	}
	return prop;
}

void sdUpdateManager::Init( void ) {
	properties.RegisterProperty( "availability",			availability );
	properties.RegisterProperty( "progress",				progress );
	properties.RegisterProperty( "state",					state );
	properties.RegisterProperty( "message",					message );
	properties.RegisterProperty( "fromserver",				fromServer );

	sdDeclGUI::AddDefine( va( "UPDATE_AVAIL_UNKNOWN %i",			UPDATE_AVAIL_UNKNOWN ) );
	sdDeclGUI::AddDefine( va( "UPDATE_AVAIL_NOREPLY %i",			UPDATE_AVAIL_NOREPLY ) );
	sdDeclGUI::AddDefine( va( "UPDATE_AVAIL_NONE %i",				UPDATE_AVAIL_NONE ) );
	sdDeclGUI::AddDefine( va( "UPDATE_AVAIL_WEB %i",				UPDATE_AVAIL_WEB ) );
	sdDeclGUI::AddDefine( va( "UPDATE_AVAIL_WEB_REQUIRED %i",		UPDATE_AVAIL_WEB_REQUIRED ) );
	sdDeclGUI::AddDefine( va( "UPDATE_AVAIL_SOFT %i",				UPDATE_AVAIL_SOFT ) );
	sdDeclGUI::AddDefine( va( "UPDATE_AVAIL_REQUIRED %i",			UPDATE_AVAIL_REQUIRED ) );

	sdDeclGUI::AddDefine( va( "UPDATE_GUI_NONE %i",					UPDATE_GUI_NONE ) );
	sdDeclGUI::AddDefine( va( "UPDATE_GUI_DOWNLOAD %i",				UPDATE_GUI_DOWNLOAD ) );
	sdDeclGUI::AddDefine( va( "UPDATE_GUI_WEBSITE %i",				UPDATE_GUI_WEBSITE ) );
	sdDeclGUI::AddDefine( va( "UPDATE_GUI_LATER %i",				UPDATE_GUI_LATER ) );
	sdDeclGUI::AddDefine( va( "UPDATE_GUI_YES %i",					UPDATE_GUI_YES ) );
	sdDeclGUI::AddDefine( va( "UPDATE_GUI_NO %i",					UPDATE_GUI_NO ) );
	sdDeclGUI::AddDefine( va( "UPDATE_GUI_CANCEL %i",				UPDATE_GUI_CANCEL ) );

	sdDeclGUI::AddDefine( va( "UPDATE_IDLE %i", 					UPDATE_IDLE ) );
	sdDeclGUI::AddDefine( va( "UPDATE_WAITING %i", 					UPDATE_WAITING ) );
	sdDeclGUI::AddDefine( va( "UPDATE_REMINDING %i", 				UPDATE_REMINDING ) );
	sdDeclGUI::AddDefine( va( "UPDATE_PROMPTING %i", 				UPDATE_PROMPTING ) );
	sdDeclGUI::AddDefine( va( "UPDATE_DOWNLOADING %i", 				UPDATE_DOWNLOADING ) );
	sdDeclGUI::AddDefine( va( "UPDATE_DOWNLOAD_FAILED %i", 			UPDATE_DOWNLOAD_FAILED ) );
	sdDeclGUI::AddDefine( va( "UPDATE_PROMPT_DL_FAILED %i",			UPDATE_PROMPT_DL_FAILED ) );
	sdDeclGUI::AddDefine( va( "UPDATE_PROMPT_READY %i",				UPDATE_PROMPT_READY ) );

	response = UPDATE_GUI_NONE;

	InitFunctions();
}

void sdUpdateManager::Shutdown( void ) {
	properties.Clear();
	ShutdownFunctions();
}

#define ALLOC_FUNC( name, returntype, parms, function ) uiFunctions.Set( name, new uiFunction_t( returntype, parms, function ) )
void sdUpdateManager::InitFunctions() {
	ALLOC_FUNC( "setResponse",				'v', "f",		&sdUpdateManager::Script_SetResponse );
}
#undef ALLOC_FUNC

void sdUpdateManager::ShutdownFunctions() {
	uiFunctions.DeleteContents();
}

sdUpdateManager::uiFunction_t* sdUpdateManager::FindFunction( const char* name ) {
	uiFunction_t** ptr;
	return uiFunctions.Get( name, &ptr ) ? *ptr : NULL;
}

sdUIFunctionInstance* sdUpdateManager::GetFunction( const char* name ) {
	uiFunction_t* function = FindFunction( name );
	if ( function == NULL ) {
		return NULL;
	}

	return new sdUITemplateFunctionInstance< sdUpdateManager, sdUITemplateFunctionInstance_Identifier >( this, function );
}

void sdUpdateManager::Script_SetResponse( sdUIFunctionStack& stack ) {
	int iResponse;
	stack.Pop( iResponse );

	response = UPDATE_GUI_NONE;
	if ( !sdIntToContinuousEnum( iResponse, UPDATE_GUI_MIN, UPDATE_GUI_MAX, response ) ) {
		gameLocal.Warning( "sdUpdateManager::SetResponse: invalid value '%i'", iResponse );
	}
}

sdUserInterfaceScope& UI_UpdatesScope( void ) {
	return updateManagerLocal;
}

void UI_UpdatePropertiesInit( void ) {
	updateManagerLocal.Init();
}

void UI_UpdatePropertiesShutdown( void ) {
	updateManagerLocal.Shutdown();
}
