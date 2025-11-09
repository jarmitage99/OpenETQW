#ifndef __GAME_ETQW_SCRIPT_SCRIPTOBJECT_H__
#define __GAME_ETQW_SCRIPT_SCRIPTOBJECT_H__

#include "idlib/BitMsg.h"
#include "etqw/script/Script_Interface.h"

namespace etqwScript {

class idScriptObject {
private:
	struct syncField_t {
		byte*							data;
		etype_t							type;
		const sdProgram::sdFunction*	callback;
	};

	sdProgram::sdTypeObject*		typeObject;
	sdProgram*						program;
	int								_handle;
	idClass*						_object;

	idLinkList< sdProgramThread >	autoThreads;
	idList< syncField_t >			syncFields;

public:
									idScriptObject( int handle, idClass* object, sdProgram* program );
									~idScriptObject();


	idClass*						GetClass( void ) const { return _object; }
	int								GetHandle( void ) const { return _handle; }


	void							Free( void );

	bool							SetType( const sdProgram::sdTypeInfo* newtype );

	sdProgram::sdTypeObject*		GetObject( void ) { return typeObject; }

	void							ShutdownAutoThreads( void );
	idLinkList< sdProgramThread >&	GetAutoThreads( void ) { return autoThreads; }

	void							ClearObject( void );

	bool							HasObject( void ) const { return typeObject != NULL; }

	const char*						GetTypeName( void ) const;
	const sdProgram::sdFunction*	GetSyncFunc( void ) const;
	const sdProgram::sdFunction*	GetConstructor( void ) const;
	const sdProgram::sdFunction*	GetPreConstructor( void ) const;
	const sdProgram::sdFunction*	GetDestructor( void ) const;
	const sdProgram::sdFunction*	GetFunction( const char *name ) const;

	void							CallEvent( const char* name );


	byte*							GetVariable( const char *name, etype_t etype ) const;

	void							CallNonBlockingScriptEvent( const sdProgram::sdFunction* function, sdScriptHelper& helper );

	void							SetSynced( const char* name );
	void							SetSyncCallback( const char* name, const char* functionName );
	void							WriteSyncFields( idBitMsgDelta& msg ) const;
	static void						ReadSyncFields( idScriptObject* object, const idBitMsgDelta& msg, idList< const sdProgram::sdFunction* >& changed );
};

template<class type, etype_t etype, class returnType>
ID_INLINE void idScriptVariable<type, etype, returnType>::LinkTo( idScriptObject &obj, const char *name, bool allowFailure ) {
	data = ( type * )obj.GetVariable( name, etype );
	if ( !data && !allowFailure ) {
		gameLocal.Error( "Missing '%s' field in script object '%s'", name, obj.GetTypeName() );
	}
}

}

#endif
