#include "sys/platform.h"
#include "Game_local.h"

#include "etqw/script/Script_Interface.h"
#include "etqw/script/Script_ScriptObject.h"

namespace etqwScript {

sdProgram* gameProgram = NULL;

sdProgram::sdProgram( void ) {
	nextScriptObjectIndex = 1;
	allocedObjects.SetNum( allocedObjects.Max() );
	for ( int i = 0; i < allocedObjects.Num(); i++ ) {
		allocedObjects[ i ] = NULL;
	}
}

idScriptObject* sdProgram::GetScriptObject( int objectId ) {
	int objectNum = objectId & ( ( 1 << SCRIPT_OBJECTNUM_BITS ) - 1 );
	return ( allocedObjects[ objectNum ] && allocedObjects[ objectNum ]->GetHandle() == objectId ) ? allocedObjects[ objectNum ] : NULL;
}

idScriptObject* sdProgram::AllocScriptObject( idClass* cls, const sdTypeInfo* objectType ) {
	if ( !objectType ) {
		return NULL;
	}

	int numFree = freeObjectIndicies.Num();

	if ( numFree == 0 ) {
		ListScriptObjects();
		gameLocal.Error( "sdProgram::AllocScriptObject No Free Objects" );
	}

	int freeIndex = freeObjectIndicies[ numFree - 1 ];
	freeObjectIndicies.SetNum( numFree - 1, false );

	int handle = freeIndex + ( nextScriptObjectIndex << SCRIPT_OBJECTNUM_BITS );
	nextScriptObjectIndex++;
	allocedObjects[ freeIndex ] = new idScriptObject( handle, cls, this );
	if ( !allocedObjects[ freeIndex ]->SetType( objectType ) ) {
		gameLocal.Error( "sdProgram::AllocScriptObject Invalid Object Type '%s'", objectType->GetName() );
	}

	return allocedObjects[ freeIndex ];
}

idScriptObject* sdProgram::AllocScriptObject( idClass* cls, const char* objectType ) {
	const sdTypeInfo* objectTypeDef = FindTypeInfo( objectType );
	if ( !objectTypeDef ) {
		gameLocal.Error( "sdProgram::AllocScriptObject Couldn't find typeDef for type '%s'", objectType );
	}
	return AllocScriptObject( cls, objectTypeDef );
}

void sdProgram::FreeScriptObject( idScriptObjectPtr_t& object ) {
	if ( object == NULL ) {
		return;
	}

	int objectNum = object->GetHandle() & ( ( 1 << SCRIPT_OBJECTNUM_BITS ) - 1 );
	if ( allocedObjects[ objectNum ] != object ) {
		gameLocal.Warning( "sdProgram::FreeScriptObject Invalid Free of Object" );

		return;
	}
	delete allocedObjects[ objectNum ];
	allocedObjects[ objectNum ] = NULL;
	object = NULL;
	freeObjectIndicies.Alloc() = objectNum;
}

void sdProgram::FreeScriptObjects( void ) {
	nextScriptObjectIndex = 1;
	allocedObjects.DeleteContents( false );
	freeObjectIndicies.SetNum( allocedObjects.Num() );
	for ( int i = 0; i < freeObjectIndicies.Num(); i++ ) {
		freeObjectIndicies[ i ] = i;
	}
}

void sdProgram::ListScriptObjects( void ) {
	int count = 0;
	for ( int i = 0; i < MAX_SCRIPT_OBJECTS; i++ ) {
		gameLocal.Printf( "%i:\t", i );
		idScriptObject* obj = allocedObjects[ i ];
		if ( !obj ) {
			gameLocal.Printf( "Empty\n" );
			continue;
		}

		count++;
		gameLocal.Printf( "%s\n", obj->GetTypeName() );
	}
	gameLocal.Printf( "%i script objects in use\n", count );
}

void sdProgram::ReturnString( const char* value ) {
	gameProgram->ReturnStringInternal( value );
}

void sdProgram::ReturnWString( const wchar_t* value ) {
	gameProgram->ReturnWStringInternal( value );
}

void sdProgram::ReturnFloat( float value ) {
	gameProgram->ReturnFloatInternal( value );
}

void sdProgram::ReturnVector( const idVec3& value ) {
	gameProgram->ReturnVectorInternal( value );
}

void sdProgram::ReturnEntity( idEntity* value ) {
	gameProgram->ReturnEntityInternal( value );
}

void sdProgram::ReturnInteger( int value ) {
	gameProgram->ReturnFloatInternal( static_cast< float >( value ) );
}

void sdProgram::ReturnBoolean( bool value ) {
	gameProgram->ReturnIntegerInternal( value ? 1 : 0 );
}

void sdProgram::ReturnObject( idScriptObject* value ) {
	gameProgram->ReturnObjectInternal( value );
}

void sdProgram::ReturnHandle( int value ) {
	gameProgram->ReturnIntegerInternal( value );
}
}
