#include "sys/platform.h"
#include "Game_local.h"

#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Program.h"
#include "etqw/script/Script_ScriptObject.h"

namespace etqwScript {

sdScriptHelper::sdScriptHelper( void ) {
	thread = NULL;
	Clear();
}

sdScriptHelper::~sdScriptHelper( void ) {
	Clear();
}

void sdScriptHelper::Clear( bool free ) {
	if ( thread != NULL && free ) {
		gameProgram->FreeThread( thread );
	}
	thread		= NULL;
	function	= NULL;
	object		= NULL;
	size		= type_object.Size();
	args.Clear();
}

bool sdScriptHelper::Init( idScriptObject* obj, const char* functionName ) {
	if ( thread != NULL ) {
		gameLocal.Warning( "sdScriptHelper::Init ScriptHelper reused without being cleared" );
		assert( false );
		return false;
	}

	if ( !obj || !functionName || !*functionName ) {
		return false;
	}

	object		= obj;

	function	= obj->GetFunction( functionName );
	if ( !function ) {
		return false;
	}

	return true;
}

bool sdScriptHelper::Init( idScriptObject* obj, const sdProgram::sdFunction* _function ) {
	if ( !obj || !_function ) {
		return false;
	}

	object		= obj;
	function	= _function;

	return true;
}

bool sdScriptHelper::Done( void ) const {
	return !thread || thread->IsDying();
}

void sdScriptHelper::Push( int value ) {
	float fvalue = static_cast< float >( value );
	Push( fvalue );
}

void sdScriptHelper::Push( const char* value ) {
	parms_t* arg	= args.Alloc();
	if ( arg == NULL ) {
		gameLocal.Error( "sdScriptHelper::Push - args.Alloc() returned NULL - number of arguments overflowed" );
		return;
	}

	arg->integer		= 0;
	arg->string		= value;

	size += MAX_STRING_LEN;
}

void sdScriptHelper::Push( float value ) {
	parms_t* arg	= args.Alloc();
	if ( arg == NULL ) {
		gameLocal.Error( "sdScriptHelper::Push - args.Alloc() returned NULL - number of arguments overflowed" );
		return;
	}

	arg->integer		= *reinterpret_cast< int* >( &value );
	arg->string		= NULL;

	size += sizeof( int );
}

void sdScriptHelper::Push( idScriptObject* obj ) {
	parms_t* arg	= args.Alloc();
	if ( arg == NULL ) {
		gameLocal.Error( "sdScriptHelper::Push - args.Alloc() returned NULL - number of arguments overflowed" );
		return;
	}

	arg->integer		= obj ? obj->GetHandle() : 0;
	arg->string		= NULL;

	size += sizeof( int );
}

void sdScriptHelper::Push( const idVec3& vec ) {
	Push( vec[ 0 ] );
	Push( vec[ 1 ] );
	Push( vec[ 2 ] );
}

void sdScriptHelper::Run( void ) {
	if ( !function ) {
		assert( false );
		return;
	}
	thread = gameProgram->CreateThread( *this );
	if ( thread == NULL ) {
		return;
	}
	assert( !thread->IsDying() );
	thread->ManualDelete();
	thread->Execute();
}

float sdScriptHelper::GetReturnedFloat( void ) {
	return gameProgram->GetReturnedFloat();
}

const char* sdScriptHelper::GetReturnedString( void ) {
	return gameProgram->GetReturnedString();
}

}
