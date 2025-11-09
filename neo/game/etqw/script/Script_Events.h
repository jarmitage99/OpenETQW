#ifndef __GAME_ETQW_SCRIPT_EVENTS_H__
#define __GAME_ETQW_SCRIPT_EVENTS_H__

#include "etqw/script/Script_Event.h"
#include "etqw/script/Script_Interface.h"

#define ETQW_SYS_EVENT( name ) \
	static void SysEvent_##name( etqwScript::idThread* thread, const intptr_t* args ); \
	static etqwScript::sdEventHandlerReg sysEventReg_##name( #name, SysEvent_##name ); \
	static void SysEvent_##name( etqwScript::idThread* thread, const intptr_t* args )

#define ETQW_OBJECT_EVENT( className, name ) \
	static void ObjectEvent_##className##_##name( className* self, const intptr_t* args ); \
	static void ObjectEventThunk_##className##_##name( idClass* self, const intptr_t* args ) { ObjectEvent_##className##_##name( static_cast< className* >( self ), args ); } \
	static etqwScript::sdEventHandlerReg objectEventReg_##className##_##name( #name, &className::Type, ObjectEventThunk_##className##_##name ); \
	static void ObjectEvent_##className##_##name( className* self, const intptr_t* args )

#endif
