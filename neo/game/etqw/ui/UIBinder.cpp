#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/UIWindow.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UIBinder.h"


SD_UI_IMPLEMENT_CLASS( sdUIBinder, sdUIWindow )

SD_UI_PUSH_CLASS_TAG( sdUIBinder )
const char* const sdUIBinder::eventNames[ BE_NUM_EVENTS - WE_NUM_EVENTS ] = {
	SD_UI_EVENT_TAG( "onBindComplete",	"",		"When a new key was bound to the bind command." ),
};
SD_UI_POP_CLASS_TAG

idHashMap< sdUITemplateFunction< sdUIBinder >* >	sdUIBinder::binderFunctions;
const char sdUITemplateFunctionInstance_IdentifierBinder[] = "sdUIBinderFunction";

sdUIBinder::sdUIBinder() :
	bindIndex( 0.0f ),
	currentKey( NULL ) {
	scriptState.GetProperties().RegisterProperty( "bindCommand", bindCommand );
	scriptState.GetProperties().RegisterProperty( "bindIndex", bindIndex );
	scriptState.GetProperties().RegisterProperty( "bindMessage", bindMessage );
}

bool sdUIBinder::PostEvent( const sdSysEvent* event ) {
	if ( bindCommand.GetValue().Length() == 0 || !IsVisible() || !ParentsAllowEventPosting() ) {
		return false;
	}

	bool consoleKey = uiSys->Keyboard().IsConsoleKey( *event );
	if ( consoleKey ) {
		return false;
	}

	if ( event->IsMouseEvent() ) {
		return false;
	}

	bool down;
	idKey* key = keyInputManager->GetKeyForEvent( *event, down );
	if ( !down || key == NULL ) {
		return false;
	}

#ifndef __linux__
	if ( event->GetKey() == K_LWIN || event->GetKey() == K_RWIN ) {
		return false;
	}
#endif

	currentKey = key;

	idStr binding = keyInputManager->GetBinding( uiGame.GetDefaultBindContext(), *currentKey, NULL );
	if( !binding.IsEmpty() ) {
		idWStrList args( 2 );
		args.SetNum( 2 );
		currentKey->GetLocalizedText( args[ 0 ] );
		args[ 1 ] = va( L"%hs", binding.c_str() );
		bindMessage = UI_LocalizeText( "guis/mainmenu/bindmessage", args );
	} else {
		idWStrList args( 1 );
		args.SetNum( 1 );
		currentKey->GetLocalizedText( args[ 0 ] );
		bindMessage = UI_LocalizeText( "guis/mainmenu/unboundmessage", args );
	}

	return true;
}

void sdUIBinder::EnumerateEvents( const char* name, const idList<unsigned short>& flags, idList< sdUIEventInfo >& events, const idTokenCache& tokenCache ) {
	if ( !idStr::Icmp( name, "onBindComplete" ) ) {
		events.Append( sdUIEventInfo( BE_BIND_COMPLETE, 0 ) );
		return;
	}

	sdUIWindow::EnumerateEvents( name, flags, events, tokenCache );
}

SD_UI_PUSH_CLASS_TAG( sdUIBinder )
void sdUIBinder::InitFunctions() {
	SD_UI_FUNC_TAG( applyBinding, "Apply the current key registered with the binder window." )
	SD_UI_END_FUNC_TAG
	binderFunctions.Set( "applyBinding", new sdUITemplateFunction< sdUIBinder >( 'v', "", &sdUIBinder::Script_ApplyBinding ) );

	SD_UI_FUNC_TAG( unbindBinding, "Unbind all keys bound to the bind command." )
	SD_UI_END_FUNC_TAG
	binderFunctions.Set( "unbindBinding", new sdUITemplateFunction< sdUIBinder >( 'v', "", &sdUIBinder::Script_UnbindBinding ) );
}
SD_UI_POP_CLASS_TAG

const sdUITemplateFunction< sdUIBinder >* sdUIBinder::FindFunction( const char* name ) {
	sdUITemplateFunction< sdUIBinder >** ptr;
	return binderFunctions.Get( name, &ptr ) ? *ptr : NULL;
}

sdUIFunctionInstance* sdUIBinder::GetFunction( const char* name ) {
	const sdUITemplateFunction< sdUIBinder >* function = sdUIBinder::FindFunction( name );
	if ( !function ) {
		return sdUIWindow::GetFunction( name );
	}

	return new sdUITemplateFunctionInstance< sdUIBinder, sdUITemplateFunctionInstance_IdentifierBinder >( this, function );
}

bool sdUIBinder::RunNamedMethod( const char* name, sdUIFunctionStack& stack ) {
	const sdUITemplateFunction< sdUIBinder >* func = sdUIBinder::FindFunction( name );
	if ( !func ) {
		return sdUIWindow::RunNamedMethod( name, stack );
	}

	CALL_MEMBER_FN_PTR( this, func->GetFunction() )( stack );
	return true;
}

void sdUIBinder::Script_ApplyBinding( sdUIFunctionStack& stack ) {
	if( currentKey == NULL ) {
		return;
	}
	idStr binding( va( "%ls", bindCommand.GetValue().c_str() ) );

	int numKeys = 0;
	keyInputManager->KeysFromBinding( uiGame.GetDefaultBindContext(), binding.c_str(), numKeys, NULL );

	if( numKeys > 0 ) {
		idKey** keys = static_cast< idKey** >( _alloca( numKeys * sizeof( idKey* ) ) );
		keyInputManager->KeysFromBinding( uiGame.GetDefaultBindContext(), binding.c_str(), numKeys, keys );
		int index = idMath::Ftoi( bindIndex );
		if( index >= 0 && index < numKeys ) {
			keyInputManager->UnbindKey( uiGame.GetDefaultBindContext(), *keys[ index ], NULL );
		}
	}

	keyInputManager->SetBinding( uiGame.GetDefaultBindContext(), *currentKey, binding.c_str(), NULL );

	RunEvent( sdUIEventInfo( BE_BIND_COMPLETE, 0 ) );
	currentKey = NULL;
}

void sdUIBinder::Script_UnbindBinding( sdUIFunctionStack& stack ) {
	if( bindCommand.GetValue().IsEmpty() ) {
		return;
	}
	idStr binding( va( "%ls", bindCommand.GetValue().c_str() ) );

	int numKeys = 0;
	keyInputManager->KeysFromBinding( uiGame.GetDefaultBindContext(), binding.c_str(), numKeys, NULL );

	if( numKeys > 0 ) {
		idKey** keys = static_cast< idKey** >( _alloca( numKeys * sizeof( idKey* ) ) );

		keyInputManager->KeysFromBinding( uiGame.GetDefaultBindContext(), binding.c_str(), numKeys, keys );
		int index = idMath::Ftoi( bindIndex );
		if( index >= 0 && index < numKeys ) {
			keyInputManager->UnbindKey( uiGame.GetDefaultBindContext(), *keys[ index ], NULL );
		}
	}
}
