#ifndef __GAME_ETQW_SCRIPT_EVENT_H__
#define __GAME_ETQW_SCRIPT_EVENT_H__

#include "gamesys/Event.h"

#define D_EVENT_BOOLEAN				'b'
#define D_EVENT_HANDLE				'h'
#define D_EVENT_WSTRING				'w'
#define D_EVENT_OBJECT				'o'

class idClass;
class idTypeInfo;

namespace etqwScript {

class idThread;
class idScriptObject;

typedef void ( *eventHandler_t )( idClass* self, const intptr_t* args );
typedef void ( *sysEventHandler_t )( idThread* thread, const intptr_t* args );

class idEventDef {
public:
	const char*					GetName( void ) const { return name.c_str(); }
	const char*					GetArgFormat( void ) const { return formatspec.c_str(); }
	char						GetReturnType( void ) const { return returnType; }
	int							GetEventNum( void ) const { return eventnum; }
	int							GetNumArgs( void ) const { return formatspec.Length(); }
	bool						GetAllowFromScript( void ) const { return true; }

	static const idEventDef*	FindEvent( const char* name );
	static const idEventDef*	Declare( const char* name, const char* formatspec, char returnType, idStr& error );
	static int					NumEvents( void );
	static const idEventDef*	GetEvent( int num );
	static void					Shutdown( void );

	bool						Dispatch( idClass* self, const intptr_t* args ) const;
	bool						DispatchSys( idThread* thread, const intptr_t* args ) const;
	bool						RespondsTo( const idClass* self ) const;
	bool						HasSysHandler( void ) const { return sysHandler != NULL; }

private:
	struct handler_t {
		const idTypeInfo*		type;
		eventHandler_t			func;
	};

	idStr						name;
	idStr						formatspec;
	char						returnType;
	int							eventnum;
	idList< handler_t >			handlers;
	sysEventHandler_t			sysHandler;

	const handler_t*			FindHandler( const idClass* self ) const;
};

class sdEventHandlerReg {
public:
								sdEventHandlerReg( const char* name, const idTypeInfo* type, eventHandler_t func );
								sdEventHandlerReg( const char* name, sysEventHandler_t func );

	const char*					name;
	const idTypeInfo*			type;
	eventHandler_t				func;
	sysEventHandler_t			sysFunc;
	sdEventHandlerReg*			next;

	static sdEventHandlerReg*	list;
};

float							EventArgFloat( const intptr_t* args, int i );
int								EventArgInt( const intptr_t* args, int i );
bool							EventArgBool( const intptr_t* args, int i );
const char*						EventArgString( const intptr_t* args, int i );
const wchar_t*					EventArgWString( const intptr_t* args, int i );
const idVec3&					EventArgVector( const intptr_t* args, int i );
idEntity*						EventArgEntity( const intptr_t* args, int i );
idScriptObject*					EventArgObject( const intptr_t* args, int i );

}

#endif
