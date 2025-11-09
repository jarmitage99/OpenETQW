#ifndef __GAME_ETQW_SCRIPT_INTERFACE_H__
#define __GAME_ETQW_SCRIPT_INTERFACE_H__

#include "idlib/containers/LinkList.h"
#include "idlib/containers/StaticList.h"

class idEntity;
class idClass;
class idCmdArgs;

namespace etqwScript {

int			Script_GetSpawnId( idEntity* entity );
idEntity*	Script_EntityForSpawnId( int spawnId );

typedef enum {
	ev_error = -1, ev_void, ev_scriptevent, ev_namespace, ev_string, ev_wstring, ev_float, ev_vector, ev_field, ev_function, ev_virtualfunction, ev_pointer, ev_object, ev_jumpoffset, ev_argsize, ev_boolean, ev_internalscriptevent
} etype_t;

class idScriptObject;
class sdProgramThread;
class sdScriptHelper;

typedef idScriptObject* idScriptObjectPtr_t;

const int	SCRIPT_OBJECTNUM_BITS			= 11;
const int	MAX_SCRIPT_OBJECTS				= ( 1 << SCRIPT_OBJECTNUM_BITS );

class sdProgram {
public:
	class sdFunction {
	public:
		virtual const char*		GetName( void ) const = 0;
	};

	class sdTypeObject {
	public:
		virtual					~sdTypeObject( void ) { ; }
		virtual void			Clear( void ) = 0;
		virtual const char*		GetName( void ) const = 0;
		virtual etype_t 		GetVariable( const char *name, byte** data ) const = 0;
		virtual bool			ValidateCall( const sdFunction* func ) const = 0;
		virtual void			SetHandle( int handle ) = 0;
	};

	class sdTypeInfo {
	public:
		virtual const char*			GetName( void ) const = 0;
		virtual const sdTypeInfo*	GetSuperClass( void ) const = 0;
	};

								sdProgram( void );
	virtual						~sdProgram( void ) { ; }

	virtual void				ReturnStringInternal( const char* value ) = 0;
	virtual void				ReturnWStringInternal( const wchar_t* value ) = 0;
	virtual void				ReturnFloatInternal( float value ) = 0;
	virtual void				ReturnVectorInternal( const idVec3& value ) = 0;
	virtual void				ReturnEntityInternal( idEntity* value ) = 0;
	virtual void				ReturnIntegerInternal( int value ) = 0;
	virtual void				ReturnObjectInternal( idScriptObject* value ) = 0;

	static void					ReturnString( const char* value );
	static void					ReturnWString( const wchar_t* value );
	static void					ReturnFloat( float value );
	static void					ReturnVector( const idVec3& value );
	static void					ReturnEntity( idEntity* value );
	static void					ReturnInteger( int value );
	static void					ReturnBoolean( bool value );
	static void					ReturnObject( idScriptObject* value );
	static void					ReturnHandle( int value );

	virtual bool				Init( void ) = 0;
	virtual void				Restart( void ) = 0;
	virtual void				Disassemble( void ) const = 0;
	virtual void				Shutdown( void ) = 0;

	virtual bool				OnError( const char* text ) = 0;

	virtual const sdTypeInfo*	GetDefaultType( void ) const = 0;

	virtual sdProgramThread*	CreateThread( void ) = 0;
	virtual sdProgramThread*	CreateThread( const sdScriptHelper& h ) = 0;
	virtual void				FreeThread( sdProgramThread* thread ) = 0;

	virtual int					GetReturnedInteger( void ) = 0;
	virtual float				GetReturnedFloat( void ) = 0;
	virtual bool				GetReturnedBoolean( void ) = 0;
	virtual const char*			GetReturnedString( void ) = 0;
	virtual const wchar_t*		GetReturnedWString( void ) = 0;
	virtual idScriptObject*		GetReturnedObject( void ) = 0;
	virtual idVec3				GetReturnedVector( void ) = 0;

	virtual const sdFunction*	FindFunction( const char* name ) = 0;
	virtual const sdFunction*	FindFunction( const char* name, const sdTypeObject* object ) = 0;

	virtual const sdTypeInfo*	FindTypeInfo( const char* name ) = 0;

	virtual int					GetNumClasses( void ) const = 0;
	virtual const sdTypeInfo*	GetClass( int index ) const = 0;

	virtual sdTypeObject*		AllocType( sdTypeObject* oldType, const sdTypeInfo* type ) = 0;
	virtual sdTypeObject*		AllocType( sdTypeObject* oldType, const char* typeName ) = 0;
	virtual void				FreeType( sdTypeObject* oldType ) = 0;

	virtual void				KillThread( int number ) = 0;
	virtual void				KillThread( const char* name ) = 0;

	virtual sdProgramThread*	GetCurrentThread( void ) = 0;

	virtual bool				IsValid( void ) const = 0;

	virtual void				PruneThreads( void ) = 0;

	idScriptObject*				AllocScriptObject( idClass* cls, const sdTypeInfo* objectType );
	idScriptObject*				AllocScriptObject( idClass* cls, const char* objectType );
	void						FreeScriptObject( idScriptObjectPtr_t& object );
	void						FreeScriptObjects( void );
	void						ListScriptObjects( void );
	idScriptObject*				GetScriptObject( int handle );

private:
	idStaticList< idScriptObject*, MAX_SCRIPT_OBJECTS >	allocedObjects;
	idList< int >										freeObjectIndicies;
	int													nextScriptObjectIndex;
};

extern sdProgram*		gameProgram;

class sdProgramThread {
public:
							sdProgramThread( void ) { autoNode.SetOwner( this ); }
	virtual					~sdProgramThread( void ) { ; }

	virtual void			CallFunction( const sdProgram::sdFunction* function ) = 0;
	virtual void			CallFunction( idScriptObject* obj, const sdProgram::sdFunction* function ) = 0;
	virtual void			DelayedStart( int delay ) = 0;
	virtual bool			Execute( void ) = 0;
	virtual void			ManualDelete( void ) = 0;
	virtual void			ManualControl( void ) = 0;
	virtual void			EndThread( void ) = 0;
	virtual void			DoneProcessing( void ) = 0;
	virtual void			SetName( const char* name ) = 0;
	virtual void			Warning( const char* fmt, ... ) const = 0;
	virtual bool			IsWaiting( void ) const = 0;
	virtual bool			IsDying( void ) const = 0;
	virtual void			Wait( float time ) = 0;
	virtual void			WaitFrame( void ) = 0;
	virtual void			Assert( void ) = 0;

	virtual const char*		CurrentFile( void ) const = 0;
	virtual int				CurrentLine( void ) const = 0;
	virtual void			StackTrace( void ) const = 0;

	idLinkList< sdProgramThread >&	GetAutoNode( void ) { return autoNode; }
private:
	idLinkList< sdProgramThread > autoNode;
};

template<class type, etype_t etype, class returnType>
class idScriptVariable {
private:
	type				*data;

public:
						idScriptVariable();
	bool				IsLinked( void ) const;
	void				Unlink( void );
	void				LinkTo( idScriptObject &obj, const char *name, bool allowFailure = false );
	idScriptVariable	&operator=( const returnType &value );
						operator returnType() const;

	returnType			operator->( void ) const { return (returnType)(*this); }
};

template<class type, etype_t etype, class returnType>
ID_INLINE idScriptVariable<type, etype, returnType>::idScriptVariable() {
	data = NULL;
}

template<class type, etype_t etype, class returnType>
ID_INLINE bool idScriptVariable<type, etype, returnType>::IsLinked( void ) const {
	return ( data != NULL );
}

template<class type, etype_t etype, class returnType>
ID_INLINE void idScriptVariable<type, etype, returnType>::Unlink( void ) {
	data = NULL;
}

template<class type, etype_t etype, class returnType>
ID_INLINE idScriptVariable<type, etype, returnType> &idScriptVariable<type, etype, returnType>::operator=( const returnType &value ) {

	if ( data ) {
		*data = ( type )value;
	}
	return *this;
}

template<class type, etype_t etype, class returnType>
ID_INLINE idScriptVariable<type, etype, returnType>::operator returnType() const {

	if ( data ) {
		return ( const returnType )*data;
	}

	return ( const returnType )0;
}

typedef idScriptVariable<int, ev_boolean, int>					idScriptBool;
typedef idScriptVariable<float, ev_float, float>				idScriptFloat;
typedef idScriptVariable<float, ev_float, int>					idScriptInt;
typedef idScriptVariable<idVec3, ev_vector, idVec3>				idScriptVector;
typedef idScriptVariable<idStr, ev_string, const char *>		idScriptString;
typedef idScriptVariable<int, ev_object, idEntity* >			idScriptEntity;

typedef idEntity* idEntityPtr_t;

template<>
ID_INLINE idScriptVariable< int, ev_object, idEntity* >& idScriptVariable<int, ev_object, idEntity*>::operator=( const idEntityPtr_t& value ) {

	assert( data );

	if ( data ) {
		*data = Script_GetSpawnId( value );
	}
	return *this;
}

template<>
ID_INLINE idScriptVariable< int, ev_object, idEntity *>::operator idEntity*() const {

	if ( data ) {
		return Script_EntityForSpawnId( *data );
	}
	return NULL;
}

}

#endif
