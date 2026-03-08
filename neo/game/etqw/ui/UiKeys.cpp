#include "etqw/ui/UiPrecompiled.h"

static sdKeyInputManager keyInputManagerLocal;
sdKeyInputManager* keyInputManager = &keyInputManagerLocal;

void idKey::GetLocalizedText( idWStr& text ) {
	idStr lower = name;
	lower.ToLower();
	const sdDeclLocStr* locStr = declHolder.declLocStrType.LocalFind( va( "engine/keys/%s", lower.c_str() ), false );
	if ( locStr != NULL ) {
		text = locStr->GetText();
		return;
	}
	text.Clear();
	for ( int i = 0; i < name.Length(); i++ ) {
		text.Append( static_cast< wchar_t >( name[ i ] ) );
	}
}

sdKeyCommand* sdBindContext::GetCommand( int key, int modifier ) {
	for ( int i = 0; i < binds.Num(); i++ ) {
		if ( binds[ i ].key == key && binds[ i ].modifier == modifier ) {
			return &binds[ i ].command;
		}
	}
	return NULL;
}

void sdBindContext::Bind( int key, int modifier, const char* binding ) {
	sdKeyCommand* command = GetCommand( key, modifier );
	if ( command == NULL ) {
		bind_t& bind = binds.Alloc();
		bind.key = key;
		bind.modifier = modifier;
		command = &bind.command;
	}
	command->Set( binding );
}

void sdBindContext::UnBind( int key, int modifier ) {
	for ( int i = 0; i < binds.Num(); i++ ) {
		if ( binds[ i ].key == key && binds[ i ].modifier == modifier ) {
			binds.RemoveIndex( i );
			return;
		}
	}
}

void sdBindContext::UnBindAll( void ) {
	binds.Clear();
}

int sdBindContext::FindKeys( const char* binding, idList< int >& keys, idList< int >& modifiers ) const {
	for ( int i = 0; i < binds.Num(); i++ ) {
		if ( idStr::Icmp( binds[ i ].command.GetBinding(), binding ) == 0 ) {
			keys.Append( binds[ i ].key );
			modifiers.Append( binds[ i ].modifier );
		}
	}
	return keys.Num();
}

sdKeyInputManager::~sdKeyInputManager( void ) {
	Shutdown();
}

void sdKeyInputManager::Shutdown( void ) {
	keys.DeleteContents( true );
	contexts.DeleteContents( true );
}

static bool IsDefaultContext( sdBindContext* context ) {
	return context == NULL || idStr::Icmp( context->GetName(), "default" ) == 0;
}

idKey* sdKeyInputManager::GetKey( int keyNum ) {
	if ( keyNum < 0 || keyNum >= K_LAST_KEY ) {
		return NULL;
	}
	if ( keyNum >= keys.Num() ) {
		int oldNum = keys.Num();
		keys.SetNum( keyNum + 1 );
		for ( int i = oldNum; i < keys.Num(); i++ ) {
			keys[ i ] = NULL;
		}
	}
	if ( keys[ keyNum ] == NULL ) {
		keys[ keyNum ] = new idKey( keyNum, common->KeyNumToString( keyNum, false ) );
	}
	return keys[ keyNum ];
}

idKey* sdKeyInputManager::GetKey( const char* name ) {
	int keyNum = common->StringToKeyNum( name );
	if ( keyNum < 0 ) {
		return NULL;
	}
	return GetKey( keyNum );
}

idKey* sdKeyInputManager::GetKeyForEvent( const sdSysEvent& evt, bool& down ) {
	if ( evt.IsKeyEvent() ) {
		down = evt.IsKeyDown();
		return GetKey( evt.GetKey() );
	}
	if ( evt.IsMouseButtonEvent() ) {
		down = evt.IsButtonDown();
		mouseButton_t button = evt.GetMouseButton();
		if ( button == M_MWHEELUP ) {
			return GetKey( K_MWHEELUP );
		}
		if ( button == M_MWHEELDOWN ) {
			return GetKey( K_MWHEELDOWN );
		}
		if ( button >= M_MOUSE1 && button <= M_MOUSE8 ) {
			return GetKey( K_MOUSE1 + ( button - M_MOUSE1 ) );
		}
	}
	down = false;
	return NULL;
}

bool sdKeyInputManager::IsDown( int key ) {
	return common->IsKeyDown( key );
}

sdBindContext* sdKeyInputManager::AllocBindContext( const char* context ) {
	for ( int i = 0; i < contexts.Num(); i++ ) {
		if ( idStr::Icmp( contexts[ i ]->GetName(), context ) == 0 ) {
			return contexts[ i ];
		}
	}
	sdBindContext* bindContext = new sdBindContext( context );
	contexts.Append( bindContext );
	return bindContext;
}

void sdKeyInputManager::SetBinding( sdBindContext* context, idKey& key, const char* binding, idKey* modifierKey ) {
	if ( IsDefaultContext( context ) && modifierKey == NULL ) {
		common->SetKeyBinding( key.GetId(), binding );
		return;
	}
	context->Bind( key.GetId(), modifierKey != NULL ? modifierKey->GetId() : -1, binding );
}

const char* sdKeyInputManager::GetBinding( sdBindContext* context, idKey& key, idKey* modifierKey ) {
	if ( IsDefaultContext( context ) && modifierKey == NULL ) {
		return common->GetKeyBinding( key.GetId() );
	}
	sdKeyCommand* command = context->GetCommand( key.GetId(), modifierKey != NULL ? modifierKey->GetId() : -1 );
	return command != NULL ? command->GetBinding() : "";
}

void sdKeyInputManager::UnbindKey( sdBindContext* context, idKey& key, idKey* modifier ) {
	if ( IsDefaultContext( context ) && modifier == NULL ) {
		common->SetKeyBinding( key.GetId(), "" );
		return;
	}
	context->UnBind( key.GetId(), modifier != NULL ? modifier->GetId() : -1 );
}

static void FindBoundKeys( sdBindContext* context, const char* binding, idList< int >& keyNums ) {
	if ( IsDefaultContext( context ) ) {
		for ( int i = 0; i < K_LAST_KEY; i++ ) {
			if ( idStr::Icmp( common->GetKeyBinding( i ), binding ) == 0 ) {
				keyNums.Append( i );
			}
		}
		return;
	}
	idList< int > modifiers;
	context->FindKeys( binding, keyNums, modifiers );
}

void sdKeyInputManager::KeysFromBinding( sdBindContext* context, const char* binding, int& numKeys, idKey** keyList ) {
	idList< int > keyNums;
	FindBoundKeys( context, binding, keyNums );
	numKeys = keyNums.Num();
	if ( keyList == NULL ) {
		return;
	}
	for ( int i = 0; i < keyNums.Num(); i++ ) {
		keyList[ i ] = GetKey( keyNums[ i ] );
	}
}

void sdKeyInputManager::KeysFromBinding( sdBindContext* context, const char* binding, bool useBindStrWhenEmpty, idWStr& keyName ) {
	idList< int > keyNums;
	FindBoundKeys( context, binding, keyNums );

	if ( keyNums.Num() == 0 ) {
		if ( useBindStrWhenEmpty ) {
			keyName = va( L"<%hs>", binding );
		} else {
			keyName = UI_LocalizeText( "engine/keys/emptykey" );
		}
		return;
	}

	idWStr first;
	GetKey( keyNums[ 0 ] )->GetLocalizedText( first );
	if ( keyNums.Num() == 1 ) {
		keyName = first;
		return;
	}

	idWStr second;
	GetKey( keyNums[ 1 ] )->GetLocalizedText( second );
	idWStrList args;
	args.Append( first );
	args.Append( second );
	keyName = UI_LocalizeText( "engine/keys/dualbind", args );
}

sdKeyCommand* sdKeyInputManager::GetCommand( sdBindContext* context, const idKey& key ) {
	if ( IsDefaultContext( context ) ) {
		engineCommand.Set( common->GetKeyBinding( key.GetId() ) );
		return engineCommand.GetBinding()[ 0 ] != '\0' ? &engineCommand : NULL;
	}
	return context->GetCommand( key.GetId(), -1 );
}

bool sdKeyInputManager::AnyKeysDown( void ) {
	for ( int i = 0; i < K_LAST_KEY; i++ ) {
		if ( common->IsKeyDown( i ) ) {
			return true;
		}
	}
	return false;
}
