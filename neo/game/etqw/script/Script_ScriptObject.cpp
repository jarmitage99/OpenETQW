#include "sys/platform.h"
#include "Game_local.h"
#include "Entity.h"

#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"

namespace etqwScript {

idScriptObject::idScriptObject( int handle, idClass* object, sdProgram* _program ) {
	typeObject			= NULL;
	program				= _program;
	_handle				= handle;
	_object				= object;
}

idScriptObject::~idScriptObject() {
	Free();
}

void idScriptObject::Free( void ) {
	gameProgram->FreeType( typeObject );
	typeObject = NULL;
	syncFields.Clear();

	ShutdownAutoThreads();
}

bool idScriptObject::SetType( const sdProgram::sdTypeInfo* newtype ) {
	syncFields.Clear();
	typeObject = program->AllocType( typeObject, newtype );
	if ( typeObject == NULL ) {
		return false;
	}
	typeObject->SetHandle( _handle );
	return true;
}

void idScriptObject::CallEvent( const char* name ) {
	const sdProgram::sdFunction* function = GetFunction( name );
	if ( function == NULL ) {
		return;
	}

	sdScriptHelper h1;
	CallNonBlockingScriptEvent( function, h1 );
}

void idScriptObject::ClearObject( void ) {
	if ( typeObject != NULL ) {
		typeObject->Clear();
	}
}

const char* idScriptObject::GetTypeName( void ) const {
	return typeObject->GetName();
}

const sdProgram::sdFunction* idScriptObject::GetSyncFunc( void ) const {
	return GetFunction( "syncFields" );
}

const sdProgram::sdFunction* idScriptObject::GetPreConstructor( void ) const {
	return GetFunction( "preinit" );
}

const sdProgram::sdFunction* idScriptObject::GetConstructor( void ) const {
	return GetFunction( "init" );
}

const sdProgram::sdFunction* idScriptObject::GetDestructor( void ) const {
	return GetFunction( "destroy" );
}

const sdProgram::sdFunction* idScriptObject::GetFunction( const char *name ) const {
	if ( !HasObject() ) {
		return NULL;
	}

	return program->FindFunction( name, typeObject );
}

byte *idScriptObject::GetVariable( const char *name, etype_t etype ) const {
	if ( typeObject == NULL ) {
		return NULL;
	}

	byte* data = NULL;
	etype_t varEType = typeObject->GetVariable( name, &data );
	if ( varEType != etype ) {
		return NULL;
	}
	return data;
}

void idScriptObject::CallNonBlockingScriptEvent( const sdProgram::sdFunction* function, sdScriptHelper& helper ) {
	if ( !function ) {
		return;
	}

	if ( helper.Init( this, function ) ) {
		helper.Run();
		if ( !helper.Done() ) {
			gameLocal.Error( "idScriptObject::CallNonBlockingScriptEvent '%s' Cannot be Blocking", function->GetName() );
		}
	}
}

void idScriptObject::SetSynced( const char* name ) {
	if ( typeObject == NULL ) {
		gameLocal.Warning( "idScriptObject::SetSynced No ScriptObject" );
		return;
	}
	byte* data = NULL;
	etype_t etype = typeObject->GetVariable( name, &data );
	if ( data == NULL ) {
		gameLocal.Warning( "idScriptObject::SetSynced Unknown Field '%s'", name );
		return;
	}
	if ( etype != ev_object && etype != ev_vector && etype != ev_boolean && etype != ev_float ) {
		gameLocal.Warning( "idScriptObject::SetSynced Cannot Sync Field '%s'", name );
		return;
	}
	syncField_t& field = syncFields.Alloc();
	field.data = data;
	field.type = etype;
	field.callback = NULL;
}

void idScriptObject::SetSyncCallback( const char* name, const char* functionName ) {
	const sdProgram::sdFunction* function = GetFunction( functionName );
	if ( function == NULL ) {
		gameLocal.Warning( "idScriptObject::SetSyncCallback Unknown Function '%s'", functionName );
		return;
	}
	byte* data = NULL;
	typeObject->GetVariable( name, &data );
	for ( int i = 0; i < syncFields.Num(); i++ ) {
		if ( syncFields[ i ].data == data ) {
			syncFields[ i ].callback = function;
			return;
		}
	}
	gameLocal.Warning( "idScriptObject::SetSyncCallback No Synced Field Named '%s' Found", name );
}

static const etype_t syncFieldTypes[ 4 ] = { ev_object, ev_vector, ev_boolean, ev_float };

void idScriptObject::WriteSyncFields( idBitMsgDelta& msg ) const {
	msg.WriteByte( syncFields.Num() );
	for ( int i = 0; i < syncFields.Num(); i++ ) {
		const syncField_t& field = syncFields[ i ];
		int tag = 0;
		while ( syncFieldTypes[ tag ] != field.type ) {
			tag++;
		}
		msg.WriteBits( tag, 2 );
		switch ( field.type ) {
			case ev_object: {
				idEntity* ent = Script_EntityForSpawnId( *reinterpret_cast< int* >( field.data ) );
				msg.WriteBits( ent != NULL ? gameLocal.GetSpawnId( ent ) : 0, 32 );
				break;
			}
			case ev_vector: {
				const idVec3& v = *reinterpret_cast< idVec3* >( field.data );
				msg.WriteFloat( v.x );
				msg.WriteFloat( v.y );
				msg.WriteFloat( v.z );
				break;
			}
			case ev_boolean:
				msg.WriteBits( *reinterpret_cast< int* >( field.data ) != 0 ? 1 : 0, 1 );
				break;
			default:
				msg.WriteFloat( *reinterpret_cast< float* >( field.data ) );
				break;
		}
	}
}

void idScriptObject::ReadSyncFields( idScriptObject* object, const idBitMsgDelta& msg, idList< const sdProgram::sdFunction* >& changed ) {
	const int count = msg.ReadByte();
	for ( int i = 0; i < count; i++ ) {
		const etype_t type = syncFieldTypes[ msg.ReadBits( 2 ) ];
		int intValue = 0;
		float floatValue = 0.0f;
		idVec3 vectorValue;
		switch ( type ) {
			case ev_object: {
				idEntityPtr< idEntity > ent;
				ent.SetSpawnId( msg.ReadBits( 32 ) );
				intValue = Script_GetSpawnId( ent.GetEntity() );
				break;
			}
			case ev_vector:
				vectorValue.x = msg.ReadFloat();
				vectorValue.y = msg.ReadFloat();
				vectorValue.z = msg.ReadFloat();
				break;
			case ev_boolean:
				intValue = msg.ReadBits( 1 );
				break;
			default:
				floatValue = msg.ReadFloat();
				break;
		}
		if ( object == NULL || i >= object->syncFields.Num() || object->syncFields[ i ].type != type ) {
			continue;
		}
		const syncField_t& field = object->syncFields[ i ];
		bool modified;
		if ( type == ev_vector ) {
			idVec3& current = *reinterpret_cast< idVec3* >( field.data );
			modified = current != vectorValue;
			current = vectorValue;
		} else if ( type == ev_float ) {
			float& current = *reinterpret_cast< float* >( field.data );
			modified = current != floatValue;
			current = floatValue;
		} else if ( type == ev_boolean ) {
			int& current = *reinterpret_cast< int* >( field.data );
			modified = ( current != 0 ) != ( intValue != 0 );
			current = intValue;
		} else {
			int& current = *reinterpret_cast< int* >( field.data );
			modified = current != intValue;
			current = intValue;
		}
		if ( modified && field.callback != NULL ) {
			changed.AddUnique( field.callback );
		}
	}
}

void idScriptObject::ShutdownAutoThreads( void ) {
	sdProgramThread* nextThread;
	for ( sdProgramThread* thread = autoThreads.Next(); thread != NULL; thread = nextThread ) {
		nextThread = thread->GetAutoNode().Next();

		if ( thread->IsDying() ) {
			continue;
		}

		if ( thread == gameProgram->GetCurrentThread() ) {
			gameLocal.Warning( "idScriptObject::ShutdownAutoThreads Killing A Scriptobject Within its own Auto Thread" );
			continue;
		}

		thread->EndThread();
	}
}

int Script_GetSpawnId( idEntity* entity ) {
	if ( entity == NULL ) {
		return 0;
	}
	idScriptObject* object = entity->GetEtqwScriptObject();
	return object ? object->GetHandle() : 0;
}

idEntity* Script_EntityForSpawnId( int handle ) {
	idScriptObject* object = gameProgram->GetScriptObject( handle );
	if ( object == NULL || object->GetClass() == NULL || !object->GetClass()->IsType( idEntity::Type ) ) {
		return NULL;
	}
	return static_cast< idEntity* >( object->GetClass() );
}

}
