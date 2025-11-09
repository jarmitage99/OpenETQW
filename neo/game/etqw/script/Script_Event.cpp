#include "sys/platform.h"
#include "Game_local.h"

#include "etqw/script/Script_Event.h"
#include "etqw/script/Script_Interface.h"

namespace etqwScript {

sdEventHandlerReg* sdEventHandlerReg::list = NULL;

static idList< idEventDef* >	eventDefs;
static idHashIndex				eventHash;

sdEventHandlerReg::sdEventHandlerReg( const char* _name, const idTypeInfo* _type, eventHandler_t _func ) {
	name = _name;
	type = _type;
	func = _func;
	sysFunc = NULL;
	next = list;
	list = this;
}

sdEventHandlerReg::sdEventHandlerReg( const char* _name, sysEventHandler_t _func ) {
	name = _name;
	type = NULL;
	func = NULL;
	sysFunc = _func;
	next = list;
	list = this;
}

const idEventDef* idEventDef::FindEvent( const char* name ) {
	int hash = eventHash.GenerateKey( name, true );
	for ( int i = eventHash.First( hash ); i != -1; i = eventHash.Next( i ) ) {
		if ( eventDefs[ i ]->name.Cmp( name ) == 0 ) {
			return eventDefs[ i ];
		}
	}
	return NULL;
}

static bool ValidEventFormat( char c ) {
	switch ( c ) {
		case D_EVENT_FLOAT:
		case D_EVENT_INTEGER:
		case D_EVENT_BOOLEAN:
		case D_EVENT_HANDLE:
		case D_EVENT_VECTOR:
		case D_EVENT_STRING:
		case D_EVENT_WSTRING:
		case D_EVENT_ENTITY:
		case D_EVENT_ENTITY_NULL:
		case D_EVENT_OBJECT:
			return true;
	}
	return false;
}

const idEventDef* idEventDef::Declare( const char* name, const char* formatspec, char returnType, idStr& error ) {
	const idEventDef* existing = FindEvent( name );
	if ( existing ) {
		if ( existing->formatspec.Cmp( formatspec ) != 0 || existing->returnType != returnType ) {
			error = va( "event '%s' declared twice with different types", name );
			return NULL;
		}
		return existing;
	}

	int numArgs = idStr::Length( formatspec );
	if ( numArgs > D_EVENT_MAXARGS ) {
		error = va( "too many args for event '%s'", name );
		return NULL;
	}
	for ( int i = 0; i < numArgs; i++ ) {
		if ( !ValidEventFormat( formatspec[ i ] ) ) {
			error = va( "invalid arg type '%c' for event '%s'", formatspec[ i ], name );
			return NULL;
		}
	}
	if ( returnType != D_EVENT_VOID && !ValidEventFormat( returnType ) ) {
		error = va( "invalid return type '%c' for event '%s'", returnType, name );
		return NULL;
	}

	idEventDef* ev = new idEventDef;
	ev->name = name;
	ev->formatspec = formatspec;
	ev->returnType = returnType;
	ev->eventnum = eventDefs.Num();
	ev->sysHandler = NULL;
	for ( sdEventHandlerReg* reg = sdEventHandlerReg::list; reg != NULL; reg = reg->next ) {
		if ( idStr::Cmp( reg->name, name ) != 0 ) {
			continue;
		}
		if ( reg->sysFunc != NULL ) {
			ev->sysHandler = reg->sysFunc;
		} else {
			handler_t& h = ev->handlers.Alloc();
			h.type = reg->type;
			h.func = reg->func;
		}
	}
	eventHash.Add( eventHash.GenerateKey( name, true ), eventDefs.Append( ev ) );
	return ev;
}

int idEventDef::NumEvents( void ) {
	return eventDefs.Num();
}

const idEventDef* idEventDef::GetEvent( int num ) {
	return eventDefs[ num ];
}

void idEventDef::Shutdown( void ) {
	eventDefs.DeleteContents( true );
	eventHash.Free();
}

static int TypeDepth( const idTypeInfo* type ) {
	int depth = 0;
	while ( type != NULL ) {
		depth++;
		type = type->super;
	}
	return depth;
}

const idEventDef::handler_t* idEventDef::FindHandler( const idClass* self ) const {
	if ( self == NULL ) {
		return NULL;
	}
	const handler_t* best = NULL;
	int bestDepth = -1;
	for ( int i = 0; i < handlers.Num(); i++ ) {
		if ( !self->IsType( *handlers[ i ].type ) ) {
			continue;
		}
		int depth = TypeDepth( handlers[ i ].type );
		if ( depth > bestDepth ) {
			best = &handlers[ i ];
			bestDepth = depth;
		}
	}
	return best;
}

bool idEventDef::RespondsTo( const idClass* self ) const {
	return FindHandler( self ) != NULL;
}

bool idEventDef::Dispatch( idClass* self, const intptr_t* args ) const {
	const handler_t* h = FindHandler( self );
	if ( h == NULL ) {
		return false;
	}
	h->func( self, args );
	return true;
}

bool idEventDef::DispatchSys( idThread* thread, const intptr_t* args ) const {
	if ( sysHandler == NULL ) {
		return false;
	}
	sysHandler( thread, args );
	return true;
}

float EventArgFloat( const intptr_t* args, int i ) {
	return *reinterpret_cast< const float* >( &args[ i ] );
}

int EventArgInt( const intptr_t* args, int i ) {
	return static_cast< int >( *reinterpret_cast< const float* >( &args[ i ] ) );
}

bool EventArgBool( const intptr_t* args, int i ) {
	return *reinterpret_cast< const int* >( &args[ i ] ) != 0;
}

const char* EventArgString( const intptr_t* args, int i ) {
	return reinterpret_cast< const char* >( args[ i ] );
}

const wchar_t* EventArgWString( const intptr_t* args, int i ) {
	return reinterpret_cast< const wchar_t* >( args[ i ] );
}

const idVec3& EventArgVector( const intptr_t* args, int i ) {
	return *reinterpret_cast< const idVec3* >( args[ i ] );
}

idEntity* EventArgEntity( const intptr_t* args, int i ) {
	return reinterpret_cast< idEntity* >( args[ i ] );
}

idScriptObject* EventArgObject( const intptr_t* args, int i ) {
	return reinterpret_cast< idScriptObject* >( args[ i ] );
}

}
