#ifndef __GAME_ETQW_SCRIPT_HELPER_H__
#define __GAME_ETQW_SCRIPT_HELPER_H__

#include "etqw/script/Script_Interface.h"

class idEntity;

namespace etqwScript {

class sdScriptHelper {
public:
	typedef struct parms_s {
		const char*		string;
		int				integer;
	} parms_t;

	typedef idStaticList< parms_t, 12 > parmsList_t;

public:
									sdScriptHelper( void );
									~sdScriptHelper( void );

	bool							Init( idScriptObject* obj, const char* functionName );
	bool							Init( idScriptObject* obj, const sdProgram::sdFunction*  _function );
	bool							Done( void ) const;

	void							Push( int value );
	void							Push( float value );
	void							Push( idScriptObject* obj );
	void							Push( const idVec3& vec );
	void							Push( const char* value );

	void							Run( void );

	float							GetReturnedFloat( void );
	const char*						GetReturnedString( void );

	void							Clear( bool free = true );

	idScriptObject*					GetObject( void ) const { return object; }
	const parmsList_t				GetArgs( void ) const { return args; }
	const sdProgram::sdFunction*	GetFunction( void ) const { return function; }
	int								GetSize( void ) const { return size; }

private:
	sdProgramThread*				thread;
	parmsList_t						args;
	idScriptObject*					object;
	const sdProgram::sdFunction*	function;
	int								size;
};

}

#endif
