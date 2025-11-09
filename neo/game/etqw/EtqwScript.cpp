#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "Game_local.h"
#include "renderer/Model.h"
#include "WorldSpawn.h"
#include "Entity.h"
#include "Player.h"

#include "etqw/EtqwDeploy.h"
#include "etqw/EtqwScript.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwTasks.h"
#include "etqw/EtqwSpawn.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwDamage.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwAAS.h"
#include "etqw/EtqwPathing.h"
#include "etqw/ui/UiMain.h"
#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/script/Script_Program.h"
#include "etqw/script/Script_Thread.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Events.h"

idCVar g_etqwScripts( "g_etqwScripts", "1", CVAR_GAME | CVAR_BOOL, "compile and run the ETQW game scripts (script/main.script)" );

static etqwScript::idProgram* etqwProgram = NULL;

static void Etqw_CompileScripts( void ) {
	int start = sys->GetMilliseconds();
	etqwProgram->Init();
	int msec = sys->GetMilliseconds() - start;
	int numEvents = etqwScript::idEventDef::NumEvents();
	int numSysHandlers = 0;
	for ( int i = 0; i < numEvents; i++ ) {
		if ( etqwScript::idEventDef::GetEvent( i )->HasSysHandler() ) {
			numSysHandlers++;
		}
	}
	gameLocal.Printf( "ETQW scripts compiled in %d ms: %d classes, %d events, %d sys handlers\n", msec, etqwProgram->GetNumClasses(), numEvents, numSysHandlers );

	const etqwScript::sdProgram::sdFunction* func = etqwProgram->FindFunction( "game_main" );
	if ( func == NULL ) {
		gameLocal.Warning( "ETQW scripts have no game_main" );
		return;
	}
	etqwScript::sdProgramThread* thread = etqwProgram->CreateThread();
	thread->ManualDelete();
	thread->SetName( "game_main" );
	thread->CallFunction( func );
	if ( !thread->Execute() ) {
		gameLocal.Warning( "ETQW game_main may not be blocking" );
		thread->EndThread();
	}
	etqwProgram->FreeThread( thread );

	Etqw_TeamsInit();
	Etqw_RulesInit();
	Etqw_TasksInit();
	Etqw_SpawnInit();
	Etqw_PlayerInit();
}

void Etqw_Events2MapShutdown( void );
void Etqw_FireTeamsInit( void );
void Etqw_FireTeamsMapShutdown( void );
void Etqw_VotesInit( void );
void Etqw_AdminInit( void );
void Etqw_VotesMapShutdown( void );
void Etqw_VotesThink( void );

void Etqw_ScriptInit( void ) {
	Etqw_BotsInit();
	Etqw_HudInit();
	Etqw_FireTeamsInit();
	Etqw_VotesInit();
	Etqw_AdminInit();
	if ( !g_etqwScripts.GetBool() ) {
		return;
	}
	etqwProgram = new etqwScript::idProgram;
	etqwScript::gameProgram = etqwProgram;
	Etqw_CompileScripts();
}

void Etqw_ScriptShutdown( void ) {
	if ( etqwProgram == NULL ) {
		return;
	}
	Etqw_TasksShutdown();
	Etqw_DamageShutdown();
	Etqw_RulesShutdown();
	Etqw_TeamsShutdown();
	Etqw_ScriptSysShutdown();
	etqwProgram->Shutdown();
	delete etqwProgram;
	etqwProgram = NULL;
	etqwScript::gameProgram = NULL;
	etqwScript::idEventDef::Shutdown();
}

void Etqw_ScriptMapLoad( void ) {
	if ( etqwProgram == NULL ) {
		return;
	}
	Etqw_RulesMapLoad();
}

void Etqw_ScriptMapStart( void ) {
	if ( etqwProgram == NULL ) {
		return;
	}
	for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		etqwScript::idScriptObject* object = ent->GetEtqwScriptObject();
		if ( object == NULL ) {
			continue;
		}
		etqwScript::sdScriptHelper h1;
		object->CallNonBlockingScriptEvent( object->GetFunction( "OnPostMapSpawn" ), h1 );
	}
	Etqw_SpawnMapStart();
	Etqw_RulesMapStart();
	Etqw_TeamsMapStart();
	if ( Etqw_UIAvailable() ) {
		Etqw_UIMapInit();
	}
}

void Etqw_LoggedTracesMapShutdown( void );
void Etqw_BeamsMapShutdown( void );
void Etqw_BeamsThink( void );

void Etqw_ScriptMapShutdown( void ) {
	if ( etqwProgram == NULL ) {
		return;
	}
	Etqw_UIMapShutdown();
	Etqw_RulesMapShutdown();
	Etqw_DisguiseMapShutdown();
	Etqw_VotesMapShutdown();
	Etqw_FireTeamsMapShutdown();
	Etqw_TasksMapShutdown();
	Etqw_SpawnMapShutdown();
	Etqw_DeployMapShutdown();
	Etqw_LoggedTracesMapShutdown();
	Etqw_Events2MapShutdown();
	Etqw_BeamsMapShutdown();
	Etqw_TeamsMapShutdown();
	etqwProgram->PruneThreads();
}

void Etqw_ScriptThink( void ) {
	if ( etqwProgram == NULL ) {
		return;
	}
	Etqw_ScriptSysThink();
	Etqw_RulesThink();
	Etqw_VotesThink();
	Etqw_TasksThink();
	etqwScript::idThread::ServiceThreads();
	Etqw_SpawnThink();
	Etqw_DeployThink();
	Etqw_BeamsThink();
	if ( Etqw_UIAvailable() ) {
		Etqw_UIRunFrame();
	}
}

void Etqw_ScriptClientThink( void ) {
	if ( etqwProgram == NULL ) {
		return;
	}
	etqwScript::idThread::ServiceThreads();
	if ( Etqw_UIAvailable() ) {
		Etqw_UIRunFrame();
	}
}

void Etqw_EntityConstructScriptObject( idEntity* ent ) {
	if ( etqwProgram == NULL || ent->spawnArgs.GetBool( "noscriptobject" ) ) {
		return;
	}
	const char* typeName = ent->spawnArgs.GetString( "scriptobject" );
	if ( typeName[ 0 ] == '\0' && ent->IsType( etqwPlayerBody::Type ) ) {
		typeName = "dead_body";
	}
	if ( typeName[ 0 ] == '\0' ) {
		typeName = "default";
	}
	const etqwScript::sdProgram::sdTypeInfo* type = etqwProgram->FindTypeInfo( typeName );
	if ( type == NULL ) {
		gameLocal.Warning( "ETQW script object '%s' of entity '%s' doesn't exist", typeName, ent->name.c_str() );
		return;
	}
	etqwScript::idScriptObject* object = etqwProgram->AllocScriptObject( ent, type );
	ent->etqwScriptObject = object;
	object->ClearObject();

	etqwScript::sdScriptHelper h1, h2;
	object->CallNonBlockingScriptEvent( object->GetSyncFunc(), h1 );
	object->CallNonBlockingScriptEvent( object->GetPreConstructor(), h2 );

	if ( idStr::Cmp( typeName, "default" ) == 0 ) {
		return;
	}
	const etqwScript::sdProgram::sdFunction* constructor = object->GetConstructor();
	if ( constructor == NULL ) {
		return;
	}
	etqwScript::sdProgramThread* thread = etqwProgram->CreateThread();
	thread->SetName( ent->name.c_str() );
	thread->CallFunction( object, constructor );
	thread->DelayedStart( 0 );
	ent->etqwStateThread = static_cast< etqwScript::idThread* >( thread )->GetThreadNum();
}

void Etqw_EntityRunConstructor( idEntity* ent ) {
	etqwScript::idThread* thread = ent->etqwStateThread != -1 ? etqwScript::idThread::GetThread( ent->etqwStateThread ) : NULL;
	if ( thread == NULL || idStr::Cmp( thread->GetThreadName(), ent->name.c_str() ) != 0 ) {
		return;
	}
	thread->Execute();
}

bool Etqw_EntityCallScriptFunction( idEntity* ent, const char* name ) {
	etqwScript::idScriptObject* object = ent->GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction* func = object != NULL ? object->GetFunction( name ) : NULL;
	if ( func == NULL ) {
		return false;
	}
	etqwScript::sdScriptHelper helper;
	object->CallNonBlockingScriptEvent( func, helper );
	return true;
}

ETQW_OBJECT_EVENT( idEntity, setState ) {
	etqwScript::idScriptObject* object = self->GetEtqwScriptObject();
	const char* stateName = etqwScript::EventArgString( args, 0 );
	const etqwScript::sdProgram::sdFunction* func = object != NULL ? object->GetFunction( stateName ) : NULL;
	if ( func == NULL ) {
		gameLocal.Warning( "setState: can't find function '%s' on entity '%s'", stateName, self->name.c_str() );
		return;
	}
	etqwScript::idThread* old = self->etqwStateThread != -1 ? etqwScript::idThread::GetThread( self->etqwStateThread ) : NULL;
	if ( old != NULL && idStr::Cmpn( old->GetThreadName(), self->name.c_str(), self->name.Length() ) == 0 ) {
		old->End();
	}
	etqwScript::sdProgramThread* thread = etqwProgram->CreateThread();
	thread->SetName( va( "%s_%s", self->name.c_str(), stateName ) );
	thread->CallFunction( object, func );
	thread->DelayedStart( 0 );
	self->etqwStateThread = static_cast< etqwScript::idThread* >( thread )->GetThreadNum();
}

void Etqw_EntityDestructScriptObject( idEntity* ent ) {
	if ( etqwProgram == NULL || ent->etqwScriptObject == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper h;
	ent->etqwScriptObject->CallNonBlockingScriptEvent( ent->etqwScriptObject->GetDestructor(), h );
	etqwScript::idThread* state = ent->etqwStateThread != -1 ? etqwScript::idThread::GetThread( ent->etqwStateThread ) : NULL;
	if ( state != NULL && idStr::Cmpn( state->GetThreadName(), ent->name.c_str(), ent->name.Length() ) == 0 ) {
		state->End();
	}
	ent->etqwStateThread = -1;
	etqwProgram->FreeScriptObject( ent->etqwScriptObject );
}
