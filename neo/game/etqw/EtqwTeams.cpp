#include "sys/platform.h"
#include "Game_local.h"
#include "Entity.h"

#include "etqw/EtqwTeams.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/EtqwSpawn.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"

CLASS_DECLARATION( idClass, etqwTeamInfo )
END_CLASS

static idList< etqwTeamInfo* > teams;

etqwTeamInfo::etqwTeamInfo( void ) {
	index = -1;
	decl = NULL;
	scriptObject = NULL;
}

etqwTeamInfo::~etqwTeamInfo( void ) {
	if ( scriptObject != NULL && etqwScript::gameProgram != NULL ) {
		etqwScript::gameProgram->FreeScriptObject( scriptObject );
	}
}

void etqwTeamInfo::Init( int _index, const idDeclEtqwGeneric* _decl ) {
	index = _index;
	decl = _decl;
	const char* typeName = decl->dict.GetString( "scriptObject", "default" );
	scriptObject = etqwScript::gameProgram->AllocScriptObject( this, typeName );
	etqwScript::sdScriptHelper h1;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetPreConstructor(), h1 );
	etqwScript::sdScriptHelper h2;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetSyncFunc(), h2 );
	const etqwScript::sdProgram::sdFunction* constructor = scriptObject->GetConstructor();
	if ( constructor != NULL ) {
		etqwScript::sdProgramThread* thread = etqwScript::gameProgram->CreateThread();
		thread->SetName( "etqwTeamInfo" );
		thread->ManualDelete();
		thread->CallFunction( scriptObject, constructor );
		thread->DelayedStart( 0 );
	}
}

const char* etqwTeamInfo::GetLookupName( void ) const {
	return decl->GetName();
}

const idDict& etqwTeamInfo::GetDict( void ) const {
	return decl->dict;
}

void Etqw_TeamsInit( void ) {
	Etqw_TeamsShutdown();
	declType_t type = declManager->GetDeclTypeFromName( "teamInfo" );
	int num = declManager->GetNumDecls( type );
	for ( int i = 0; i < num; i++ ) {
		const idDeclEtqwGeneric* decl = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, i ) );
		etqwTeamInfo* team = new etqwTeamInfo;
		teams.Append( team );
		team->Init( i, decl );
	}
}

void Etqw_TeamsShutdown( void ) {
	teams.DeleteContents( true );
}

void Etqw_TeamsMapStart( void ) {
	for ( int i = 0; i < teams.Num(); i++ ) {
		etqwScript::idScriptObject* object = teams[ i ]->GetEtqwScriptObject();
		etqwScript::sdScriptHelper h1;
		object->CallNonBlockingScriptEvent( object->GetFunction( "OnMapStart" ), h1 );
	}
}

void Etqw_TeamsMapShutdown( void ) {
	for ( int i = 0; i < teams.Num(); i++ ) {
		teams[ i ]->Reset();
	}
}

int Etqw_NumTeams( void ) {
	return teams.Num();
}

etqwTeamInfo* Etqw_GetTeam( int index ) {
	if ( index < 0 || index >= teams.Num() ) {
		return NULL;
	}
	return teams[ index ];
}

etqwTeamInfo* Etqw_FindTeam( const char* name ) {
	for ( int i = 0; i < teams.Num(); i++ ) {
		if ( idStr::Icmp( teams[ i ]->GetLookupName(), name ) == 0 ) {
			return teams[ i ];
		}
	}
	return NULL;
}

ETQW_SYS_EVENT( getTeam ) {
	etqwTeamInfo* team = Etqw_FindTeam( etqwScript::EventArgString( args, 0 ) );
	etqwScript::sdProgram::ReturnObject( team ? team->GetEtqwScriptObject() : NULL );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, getName ) {
	etqwScript::sdProgram::ReturnString( self->GetLookupName() );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, getTitle ) {
	etqwScript::sdProgram::ReturnHandle( Etqw_LocStrHandle( self->GetDict().GetString( "name" ) ) );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, getKey ) {
	etqwScript::sdProgram::ReturnString( self->GetDict().GetString( etqwScript::EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, getIntKey ) {
	etqwScript::sdProgram::ReturnInteger( self->GetDict().GetInt( etqwScript::EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, getFloatKey ) {
	etqwScript::sdProgram::ReturnFloat( self->GetDict().GetFloat( etqwScript::EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, getVectorKey ) {
	etqwScript::sdProgram::ReturnVector( self->GetDict().GetVector( etqwScript::EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, getKeyWithDefault ) {
	etqwScript::sdProgram::ReturnString( self->GetDict().GetString( etqwScript::EventArgString( args, 0 ), etqwScript::EventArgString( args, 1 ) ) );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, getIntKeyWithDefault ) {
	etqwScript::sdProgram::ReturnInteger( self->GetDict().GetInt( etqwScript::EventArgString( args, 0 ), va( "%i", etqwScript::EventArgInt( args, 1 ) ) ) );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, getFloatKeyWithDefault ) {
	etqwScript::sdProgram::ReturnFloat( self->GetDict().GetFloat( etqwScript::EventArgString( args, 0 ), va( "%f", etqwScript::EventArgFloat( args, 1 ) ) ) );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, syncBroadcast ) {
	etqwScript::idScriptObject* object = self->GetEtqwScriptObject();
	if ( object != NULL ) {
		object->SetSynced( etqwScript::EventArgString( args, 0 ) );
	}
}

ETQW_OBJECT_EVENT( etqwTeamInfo, syncCallback ) {
	etqwScript::idScriptObject* object = self->GetEtqwScriptObject();
	if ( object != NULL ) {
		object->SetSyncCallback( etqwScript::EventArgString( args, 0 ), etqwScript::EventArgString( args, 1 ) );
	}
}

static void AddUnique( idList< idEntityPtr< idEntity > >& list, idEntity* ent ) {
	for ( int i = 0; i < list.Num(); i++ ) {
		if ( list[ i ].GetEntity() == ent ) {
			return;
		}
	}
	list.Alloc() = ent;
}

static void RemoveEntity( idList< idEntityPtr< idEntity > >& list, idEntity* ent ) {
	for ( int i = list.Num() - 1; i >= 0; i-- ) {
		if ( list[ i ].GetEntity() == ent || list[ i ].GetEntity() == NULL ) {
			list.RemoveIndex( i );
		}
	}
}

void etqwTeamInfo::RegisterSpawnPoint( idEntity* other ) {
	idEntity* oldDefault = GetDefaultSpawn();
	idStr priorityName = va( "spawn_priority_%s", GetLookupName() );
	int otherPriority = other->spawnArgs.GetInt( priorityName );
	int i;
	for ( i = 0; i < spawnPoints.Num(); ) {
		idEntity* loc = spawnPoints[ i ].GetEntity();
		if ( loc == NULL ) {
			spawnPoints.RemoveIndex( i );
			continue;
		}
		if ( loc->spawnArgs.GetInt( priorityName ) < otherPriority ) {
			idEntityPtr< idEntity > temp;
			temp = other;
			spawnPoints.Insert( temp, i );
			break;
		}
		i++;
	}
	if ( i == spawnPoints.Num() ) {
		spawnPoints.Alloc() = other;
	}
	if ( oldDefault != GetDefaultSpawn() ) {
		UI_HookDefaultSpawnChanged( this, GetDefaultSpawn() );
	}
}

void etqwTeamInfo::UnRegisterSpawnPoint( idEntity* other ) {
	idEntity* oldDefault = GetDefaultSpawn();
	RemoveEntity( spawnPoints, other );
	Etqw_SpawnPointUnRegistered( this, other );
	if ( oldDefault != GetDefaultSpawn() ) {
		UI_HookDefaultSpawnChanged( this, GetDefaultSpawn() );
	}
}

bool etqwTeamInfo::AllowRespawn( idEntity* player ) {
	etqwScript::sdScriptHelper h1;
	h1.Push( player->GetEtqwScriptObject() );
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( "OnAllowRespawn" ), h1 );
	return etqwScript::gameProgram->GetReturnedInteger() != 0;
}

int etqwTeamInfo::GetTeamRespawnTime( void ) {
	etqwScript::sdScriptHelper h1;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( "GetNextRespawnTime" ), h1 );
	return idMath::Ftoi( etqwScript::gameProgram->GetReturnedFloat() );
}

idEntity* etqwTeamInfo::GetDefaultSpawn( void ) const {
	return spawnPoints.Num() ? spawnPoints[ 0 ].GetEntity() : NULL;
}

bool etqwTeamInfo::HasSpawnPoint( idEntity* other ) const {
	for ( int i = 0; i < spawnPoints.Num(); i++ ) {
		if ( spawnPoints[ i ].GetEntity() == other ) {
			return true;
		}
	}
	return false;
}

void etqwTeamInfo::Reset( void ) {
	deployables.Clear();
	spawnPoints.Clear();
}

ETQW_OBJECT_EVENT( etqwTeamInfo, registerSpawnPoint ) {
	if ( etqwScript::EventArgEntity( args, 0 ) != NULL ) {
		self->RegisterSpawnPoint( etqwScript::EventArgEntity( args, 0 ) );
	}
}

ETQW_OBJECT_EVENT( etqwTeamInfo, unRegisterSpawnPoint ) {
	self->UnRegisterSpawnPoint( etqwScript::EventArgEntity( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, registerDeployable ) {
	if ( etqwScript::EventArgEntity( args, 0 ) != NULL ) {
		AddUnique( self->deployables, etqwScript::EventArgEntity( args, 0 ) );
	}
}

ETQW_OBJECT_EVENT( etqwTeamInfo, unRegisterDeployable ) {
	RemoveEntity( self->deployables, etqwScript::EventArgEntity( args, 0 ) );
}
