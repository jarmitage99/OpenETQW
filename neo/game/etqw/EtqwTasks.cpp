#include "sys/platform.h"
#include "Game_local.h"
#include "Entity.h"

#include "framework/async/NetworkSystem.h"
#include "etqw/EtqwTasks.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"

using etqwScript::sdProgram;
using etqwScript::EventArgInt;
using etqwScript::EventArgFloat;
using etqwScript::EventArgBool;
using etqwScript::EventArgString;
using etqwScript::EventArgVector;
using etqwScript::EventArgEntity;

static etqwTaskManager* taskManager = NULL;

static void WriteTaskVec3( idBitMsg& msg, const idVec3& v ) {
	msg.WriteFloat( v.x );
	msg.WriteFloat( v.y );
	msg.WriteFloat( v.z );
}

static idVec3 ReadTaskVec3( const idBitMsg& msg ) {
	idVec3 v;
	v.x = msg.ReadFloat();
	v.y = msg.ReadFloat();
	v.z = msg.ReadFloat();
	return v;
}

enum {
	TASK_MSG_CREATE,
	TASK_MSG_REMOVE,
	TASK_MSG_COMPLETE,
	TASK_MSG_USERCREATED,
	TASK_MSG_WAYPOINT
};

static void BeginTaskMessage( idBitMsg& msg, byte* buffer, int size, int type, int handle ) {
	msg.Init( buffer, size );
	msg.BeginWriting();
	msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_TASK );
	msg.WriteByte( type );
	msg.WriteShort( handle );
}

static void BroadcastTaskMessage( int type, int handle ) {
	if ( !gameLocal.isServer ) {
		return;
	}
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	BeginTaskMessage( msg, buffer, sizeof( buffer ), type, handle );
	networkSystem->ServerSendReliableMessage( -1, msg );
}

static void SendTaskState( const etqwPlayerTask* task, int to ) {
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	BeginTaskMessage( msg, buffer, sizeof( buffer ), TASK_MSG_CREATE, task->GetHandle() );
	task->WriteState( msg );
	networkSystem->ServerSendReliableMessage( to, msg );
}

static void BroadcastWayPoint( const etqwPlayerTask* task, const etqwPlayerTask::wayPoint_t& w ) {
	if ( !gameLocal.isServer ) {
		return;
	}
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	BeginTaskMessage( msg, buffer, sizeof( buffer ), TASK_MSG_WAYPOINT, task->GetHandle() );
	msg.WriteShort( w.index );
	msg.WriteBits( w.enabled ? 1 : 0, 1 );
	msg.WriteBits( w.fixed ? 1 : 0, 1 );
	WriteTaskVec3( msg, w.position );
	networkSystem->ServerSendReliableMessage( -1, msg );
}

CLASS_DECLARATION( idClass, etqwPlayerTask )
END_CLASS

etqwPlayerTask::etqwPlayerTask( void ) {
	handle = -1;
	decl = NULL;
	scriptObject = NULL;
	complete = false;
	userCreated = false;
	creationTime = 0;
	endTime = -1;
	wayPointsShown = false;
}

etqwPlayerTask::~etqwPlayerTask( void ) {
	if ( scriptObject != NULL && etqwScript::gameProgram != NULL ) {
		etqwScript::sdScriptHelper h1;
		scriptObject->CallNonBlockingScriptEvent( scriptObject->GetDestructor(), h1 );
		etqwScript::gameProgram->FreeScriptObject( scriptObject );
	}
	UI_TaskShowWayPoint( this, false );
}

void etqwPlayerTask::Create( int _handle, const idDeclEtqwGeneric* _decl, int entitySpawnId ) {
	handle = _handle;
	decl = _decl;
	entity.SetSpawnId( entitySpawnId );
	creationTime = gameLocal.time;
	userCreated = GetDict().GetBool( "task" );
	scriptObject = etqwScript::gameProgram->AllocScriptObject( this, GetDict().GetString( "scriptobject", "task" ) );
	etqwScript::sdScriptHelper h1;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetPreConstructor(), h1 );
}

const idDict& etqwPlayerTask::GetDict( void ) const {
	const idDict* data = decl->FindBlock( "data" );
	return data != NULL ? *data : decl->dict;
}

bool etqwPlayerTask::IsObjective( void ) const {
	return !GetDict().GetBool( "task" ) && GetDict().GetBool( "objective" );
}

bool etqwPlayerTask::IsMission( void ) const {
	return !GetDict().GetBool( "task" ) && !GetDict().GetBool( "objective" );
}

bool etqwPlayerTask::HasTimedOut( void ) const {
	if ( IsObjective() || IsMission() ) {
		return false;
	}
	if ( endTime >= 0 && gameLocal.time > endTime ) {
		return true;
	}
	float timeLimit = GetDict().GetFloat( "time_limit" );
	return timeLimit > 0.0f && gameLocal.time > creationTime + SEC2MS( timeLimit );
}

etqwPlayerTask::wayPoint_t& etqwPlayerTask::GetWayPoint( int index ) {
	for ( int i = 0; i < wayPoints.Num(); i++ ) {
		if ( wayPoints[ i ].index == index ) {
			return wayPoints[ i ];
		}
	}
	wayPoint_t& w = wayPoints.Alloc();
	w.index = index;
	w.enabled = true;
	w.fixed = false;
	w.position.Zero();
	w.wayPoint = NULL;
	return w;
}

int etqwPlayerTask::NumWayPoints( void ) const {
	return Min( decl->NumBlockInstances( "waypoint" ), MAX_WAYPOINTS );
}

void etqwPlayerTask::SetComplete( void ) {
	if ( complete ) {
		return;
	}
	UI_HookTaskCompleted( this );
	complete = true;
	BroadcastTaskMessage( TASK_MSG_COMPLETE, handle );
}

void etqwPlayerTask::SetUserCreated( void ) {
	if ( userCreated ) {
		return;
	}
	userCreated = true;
	BroadcastTaskMessage( TASK_MSG_USERCREATED, handle );
}

void etqwPlayerTask::WriteState( idBitMsg& msg ) const {
	msg.WriteString( decl->GetName() );
	msg.WriteInt( entity.GetSpawnId() );
	msg.WriteBits( complete ? 1 : 0, 1 );
	msg.WriteBits( userCreated ? 1 : 0, 1 );
	msg.WriteShort( wayPoints.Num() );
	for ( int i = 0; i < wayPoints.Num(); i++ ) {
		msg.WriteShort( wayPoints[ i ].index );
		msg.WriteBits( wayPoints[ i ].enabled ? 1 : 0, 1 );
		msg.WriteBits( wayPoints[ i ].fixed ? 1 : 0, 1 );
		WriteTaskVec3( msg, wayPoints[ i ].position );
	}
}

void etqwPlayerTask::ReadState( const idBitMsg& msg ) {
	complete = msg.ReadBits( 1 ) != 0;
	userCreated = msg.ReadBits( 1 ) != 0;
	const int count = msg.ReadShort();
	if ( count < 0 || count > MAX_WAYPOINTS ) {
		return;
	}
	for ( int i = 0; i < count; i++ ) {
		const int index = msg.ReadShort();
		const bool enabled = msg.ReadBits( 1 ) != 0;
		const bool fixed = msg.ReadBits( 1 ) != 0;
		const idVec3 position = ReadTaskVec3( msg );
		if ( index < 0 || index >= NumWayPoints() ) {
			continue;
		}
		wayPoint_t& w = GetWayPoint( index );
		w.enabled = enabled;
		w.fixed = fixed;
		w.position = position;
	}
}

void etqwPlayerTask::FlashIcon( int time ) {
	UI_TaskFlashWayPoints( this, time );
}

CLASS_DECLARATION( idClass, etqwTaskManager )
END_CLASS

etqwTaskManager::etqwTaskManager( void ) {
	scriptObject = NULL;
	memset( tasks, 0, sizeof( tasks ) );
}

etqwTaskManager::~etqwTaskManager( void ) {
	FreeAllTasks();
	if ( scriptObject != NULL && etqwScript::gameProgram != NULL ) {
		etqwScript::gameProgram->FreeScriptObject( scriptObject );
	}
}

void etqwTaskManager::Init( void ) {
	scriptObject = etqwScript::gameProgram->AllocScriptObject( this, "taskManagerType" );
	etqwScript::sdScriptHelper h1;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetPreConstructor(), h1 );
	const sdProgram::sdFunction* constructor = scriptObject->GetConstructor();
	if ( constructor != NULL ) {
		etqwScript::sdProgramThread* thread = etqwScript::gameProgram->CreateThread();
		thread->SetName( "etqwTaskManager" );
		thread->CallFunction( scriptObject, constructor );
		thread->DelayedStart( 0 );
		thread->GetAutoNode().AddToEnd( scriptObject->GetAutoThreads() );
	}
}

etqwPlayerTask* etqwTaskManager::AllocTask( const idDeclEtqwGeneric* decl, idEntity* entity ) {
	for ( int i = 0; i < MAX_TASKS; i++ ) {
		if ( tasks[ i ] != NULL ) {
			continue;
		}
		tasks[ i ] = new etqwPlayerTask;
		tasks[ i ]->Create( i, decl, entity != NULL ? gameLocal.GetSpawnId( entity ) : 0 );
		UI_HookNewTask( tasks[ i ] );
		if ( gameLocal.isServer ) {
			SendTaskState( tasks[ i ], -1 );
		}
		return tasks[ i ];
	}
	gameLocal.Warning( "etqwTaskManager::AllocTask no free tasks" );
	return NULL;
}

etqwPlayerTask* etqwTaskManager::AllocTask( int handle, const idDeclEtqwGeneric* decl, int entitySpawnId ) {
	if ( handle < 0 || handle >= MAX_TASKS ) {
		return NULL;
	}
	FreeTask( handle );
	tasks[ handle ] = new etqwPlayerTask;
	tasks[ handle ]->Create( handle, decl, entitySpawnId );
	UI_HookNewTask( tasks[ handle ] );
	return tasks[ handle ];
}

void etqwTaskManager::FreeTask( int handle ) {
	if ( handle < 0 || handle >= MAX_TASKS || tasks[ handle ] == NULL ) {
		return;
	}
	etqwPlayerTask* task = tasks[ handle ];
	UI_HookTaskExpired( task );
	tasks[ handle ] = NULL;
	delete task;
}

void etqwTaskManager::RemoveTask( int handle ) {
	if ( handle < 0 || handle >= MAX_TASKS || tasks[ handle ] == NULL ) {
		return;
	}
	FreeTask( handle );
	BroadcastTaskMessage( TASK_MSG_REMOVE, handle );
}

void etqwTaskManager::FreeAllTasks( void ) {
	for ( int i = 0; i < MAX_TASKS; i++ ) {
		FreeTask( i );
	}
}

void etqwTaskManager::Think( void ) {
	for ( int i = 0; i < MAX_TASKS; i++ ) {
		if ( tasks[ i ] != NULL && tasks[ i ]->HasTimedOut() ) {
			RemoveTask( i );
		}
	}
}

ETQW_OBJECT_EVENT( etqwTaskManager, allocEntityTask ) {
	if ( gameLocal.isClient ) {
		sdProgram::ReturnObject( NULL );
		return;
	}
	declType_t type = declManager->GetDeclTypeFromName( "task" );
	int index = EventArgInt( args, 0 );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		sdProgram::ReturnObject( NULL );
		return;
	}
	const idDeclEtqwGeneric* decl = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, index ) );
	etqwPlayerTask* task = self->AllocTask( decl, EventArgEntity( args, 1 ) );
	sdProgram::ReturnObject( task != NULL ? task->GetEtqwScriptObject() : NULL );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, complete ) {
	if ( gameLocal.isClient ) {
		return;
	}
	self->SetComplete();
}

ETQW_OBJECT_EVENT( etqwPlayerTask, setTimeout ) {
	if ( gameLocal.isClient ) {
		return;
	}
	self->SetTimeout( SEC2MS( EventArgFloat( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, free ) {
	if ( gameLocal.isClient ) {
		return;
	}
	taskManager->RemoveTask( self->GetHandle() );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, setUserCreated ) {
	if ( gameLocal.isClient ) {
		return;
	}
	self->SetUserCreated();
}

ETQW_OBJECT_EVENT( etqwPlayerTask, isUserCreated ) {
	sdProgram::ReturnBoolean( self->IsUserCreated() );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, getTaskEntity ) {
	sdProgram::ReturnEntity( self->GetEntity() );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, flashWorldIcon ) {
	self->FlashIcon( EventArgInt( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, setLocation ) {
	if ( gameLocal.isClient ) {
		return;
	}
	const int index = EventArgInt( args, 0 );
	if ( index < 0 || index >= self->NumWayPoints() ) {
		return;
	}
	etqwPlayerTask::wayPoint_t& w = self->GetWayPoint( index );
	w.fixed = true;
	w.position = EventArgVector( args, 1 );
	UI_TaskUpdateWayPoint( self, w.index );
	BroadcastWayPoint( self, w );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, setWayPointState ) {
	if ( gameLocal.isClient ) {
		return;
	}
	const int index = EventArgInt( args, 0 );
	if ( index < 0 || index >= self->NumWayPoints() ) {
		return;
	}
	etqwPlayerTask::wayPoint_t& w = self->GetWayPoint( index );
	w.enabled = EventArgBool( args, 1 );
	UI_TaskUpdateWayPoint( self, w.index );
	BroadcastWayPoint( self, w );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, getKey ) {
	sdProgram::ReturnString( self->GetDict().GetString( EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, getIntKey ) {
	sdProgram::ReturnInteger( self->GetDict().GetInt( EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, getFloatKey ) {
	sdProgram::ReturnFloat( self->GetDict().GetFloat( EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, getVectorKey ) {
	sdProgram::ReturnVector( self->GetDict().GetVector( EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, getKeyWithDefault ) {
	sdProgram::ReturnString( self->GetDict().GetString( EventArgString( args, 0 ), EventArgString( args, 1 ) ) );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, getIntKeyWithDefault ) {
	sdProgram::ReturnInteger( self->GetDict().GetInt( EventArgString( args, 0 ), va( "%i", EventArgInt( args, 1 ) ) ) );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, getFloatKeyWithDefault ) {
	sdProgram::ReturnFloat( self->GetDict().GetFloat( EventArgString( args, 0 ), va( "%f", EventArgFloat( args, 1 ) ) ) );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, getVectorKeyWithDefault ) {
	sdProgram::ReturnVector( self->GetDict().GetVector( EventArgString( args, 0 ), EventArgVector( args, 1 ).ToString() ) );
}

void Etqw_TasksInit( void ) {
	Etqw_TasksShutdown();
	taskManager = new etqwTaskManager;
	taskManager->Init();
}

void Etqw_TasksShutdown( void ) {
	delete taskManager;
	taskManager = NULL;
}

void Etqw_TasksMapShutdown( void ) {
	if ( taskManager != NULL ) {
		taskManager->FreeAllTasks();
	}
}

void Etqw_TasksThink( void ) {
	if ( taskManager != NULL ) {
		taskManager->Think();
	}
}

etqwTaskManager* Etqw_GetTaskManager( void ) {
	return taskManager;
}

void Etqw_TasksSendState( int clientNum ) {
	if ( taskManager == NULL ) {
		return;
	}
	for ( int i = 0; i < etqwTaskManager::MAX_TASKS; i++ ) {
		const etqwPlayerTask* task = taskManager->GetTask( i );
		if ( task != NULL ) {
			SendTaskState( task, clientNum );
		}
	}
}

void Etqw_TasksClientMessage( const idBitMsg& msg ) {
	const int type = msg.ReadByte();
	const int handle = msg.ReadShort();
	if ( taskManager == NULL || handle < 0 || handle >= etqwTaskManager::MAX_TASKS ) {
		return;
	}
	if ( type == TASK_MSG_CREATE ) {
		char name[ MAX_STRING_CHARS ];
		msg.ReadString( name, sizeof( name ) );
		const int spawnId = msg.ReadInt();
		const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "task", name );
		if ( decl == NULL ) {
			return;
		}
		etqwPlayerTask* task = taskManager->AllocTask( handle, decl, spawnId );
		task->ReadState( msg );
		return;
	}
	if ( type == TASK_MSG_REMOVE ) {
		taskManager->FreeTask( handle );
		return;
	}
	etqwPlayerTask* task = taskManager->GetTask( handle );
	if ( task == NULL ) {
		gameLocal.Warning( "Etqw_TasksClientMessage: message %d for the unallocated task %d", type, handle );
		return;
	}
	if ( type == TASK_MSG_COMPLETE ) {
		task->SetComplete();
	} else if ( type == TASK_MSG_USERCREATED ) {
		task->SetUserCreated();
	} else if ( type == TASK_MSG_WAYPOINT ) {
		const int index = msg.ReadShort();
		const bool enabled = msg.ReadBits( 1 ) != 0;
		const bool fixed = msg.ReadBits( 1 ) != 0;
		const idVec3 position = ReadTaskVec3( msg );
		if ( index < 0 || index >= task->NumWayPoints() ) {
			return;
		}
		etqwPlayerTask::wayPoint_t& w = task->GetWayPoint( index );
		w.enabled = enabled;
		w.fixed = fixed;
		w.position = position;
		UI_TaskUpdateWayPoint( task, w.index );
	}
}
