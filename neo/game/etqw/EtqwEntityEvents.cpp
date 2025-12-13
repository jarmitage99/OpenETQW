#include "sys/platform.h"
#include "Game_local.h"
#include "etqw/ui/UiMain.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwRules.h"
#include "renderer/ModelManager.h"
#include "Entity.h"
#include "Player.h"
#include "Misc.h"

#include "etqw/EtqwTeams.h"
#include "etqw/EtqwHud.h"
#include "framework/async/NetworkSystem.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwDecals.h"
#include "etqw/EtqwDamage.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwSpawn.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/EtqwScript.h"
#include "bse/BSE.h"
#include "Projectile.h"
#include "physics/Physics_RigidBody.h"
#include "physics/Physics_AF.h"
#include "physics/Physics_RigidBodyMultiple.h"
#include "physics/Physics_SimpleRigidBody.h"

#include "framework/DeclEntityDef.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Thread.h"
#include "etqw/script/Script_Helper.h"

using etqwScript::sdProgram;

using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgString;
using etqwScript::EventArgVector;
using etqwScript::EventArgObject;
using etqwScript::EventArgBool;
using etqwScript::EventArgEntity;

ETQW_OBJECT_EVENT( idEntity, getName ) {
	sdProgram::ReturnString( self->name.c_str() );
}

ETQW_OBJECT_EVENT( idEntity, getKey ) {
	sdProgram::ReturnString( self->spawnArgs.GetString( EventArgString( args, 0 ), "" ) );
}

ETQW_OBJECT_EVENT( idEntity, getIntKey ) {
	sdProgram::ReturnInteger( self->spawnArgs.GetInt( EventArgString( args, 0 ), "0" ) );
}

ETQW_OBJECT_EVENT( idEntity, getFloatKey ) {
	sdProgram::ReturnFloat( self->spawnArgs.GetFloat( EventArgString( args, 0 ), "0" ) );
}

ETQW_OBJECT_EVENT( idEntity, getVectorKey ) {
	sdProgram::ReturnVector( self->spawnArgs.GetVector( EventArgString( args, 0 ), "0 0 0" ) );
}

ETQW_OBJECT_EVENT( idEntity, getEntityKey ) {
	const char* entname;
	if ( !self->spawnArgs.GetString( EventArgString( args, 0 ), NULL, &entname ) ) {
		sdProgram::ReturnEntity( NULL );
		return;
	}
	idEntity* ent = gameLocal.FindEntity( entname );
	if ( ent == NULL ) {
		gameLocal.Warning( "Couldn't find entity '%s' specified in '%s' key in entity '%s'", entname, EventArgString( args, 0 ), self->name.c_str() );
	}
	sdProgram::ReturnEntity( ent );
}

ETQW_OBJECT_EVENT( idEntity, getKeyWithDefault ) {
	sdProgram::ReturnString( self->spawnArgs.GetString( EventArgString( args, 0 ), EventArgString( args, 1 ) ) );
}

ETQW_OBJECT_EVENT( idEntity, getIntKeyWithDefault ) {
	sdProgram::ReturnInteger( self->spawnArgs.GetInt( EventArgString( args, 0 ), va( "%i", EventArgInt( args, 1 ) ) ) );
}

ETQW_OBJECT_EVENT( idEntity, getFloatKeyWithDefault ) {
	sdProgram::ReturnFloat( self->spawnArgs.GetFloat( EventArgString( args, 0 ), va( "%f", EventArgFloat( args, 1 ) ) ) );
}

ETQW_OBJECT_EVENT( idEntity, getVectorKeyWithDefault ) {
	sdProgram::ReturnVector( self->spawnArgs.GetVector( EventArgString( args, 0 ), EventArgVector( args, 1 ).ToString() ) );
}

int Etqw_ScriptSurfaceFlags( const idMaterial* material ) {
	if ( material == NULL ) {
		return 0;
	}
	int flags = material->GetSurfaceFlags();
	int etqwFlags = ( flags >> NUM_SURFACE_BITS ) & 0x1FF;
	if ( flags & SURF_NOPLANT ) {
		etqwFlags |= BIT( 10 );
	}
	return etqwFlags;
}

int Etqw_ContentsFromScript( int etqwContents ) {
	const int sharedBits = CONTENTS_SOLID | CONTENTS_OPAQUE | CONTENTS_WATER | CONTENTS_PLAYERCLIP | CONTENTS_MONSTERCLIP |
		CONTENTS_MOVEABLECLIP | CONTENTS_IKCLIP | CONTENTS_BODY | CONTENTS_PROJECTILE | CONTENTS_CORPSE |
		CONTENTS_RENDERMODEL | CONTENTS_TRIGGER;
	const int etqwVehicleClip = BIT( 13 );
	const int etqwCrosshairSolid = BIT( 18 );
	int contents = etqwContents & sharedBits;
	if ( etqwContents & etqwVehicleClip ) {
		contents |= CONTENTS_VEHICLECLIP;
	}
	if ( etqwContents & etqwCrosshairSolid ) {
		contents |= CONTENTS_CROSSHAIRSOLID;
	}
	return contents;
}

ETQW_OBJECT_EVENT( idEntity, setContents ) {
	self->GetPhysics()->SetContents( Etqw_ContentsFromScript( EventArgInt( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( idEntity, getGameTeam ) {
	sdProgram::ReturnObject( self->etqwGameTeam ? self->etqwGameTeam->GetEtqwScriptObject() : NULL );
}

void Etqw_SetEntityTeam( idEntity* self, etqwTeamInfo* team ) {
	if ( team == self->etqwGameTeam ) {
		return;
	}
	etqwTeamInfo* oldTeam = self->etqwGameTeam;
	self->etqwGameTeam = team;
	UI_HookTeamChanged( self, oldTeam, team );
	etqwScript::idScriptObject* object = self->GetEtqwScriptObject();
	if ( object == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( oldTeam != NULL ? oldTeam->GetEtqwScriptObject() : NULL );
	helper.Push( team != NULL ? team->GetEtqwScriptObject() : NULL );
	object->CallNonBlockingScriptEvent( object->GetFunction( "OnSetTeam" ), helper );
}

static bool ArgTeamInfo( idEntity* self, const intptr_t* args, etqwTeamInfo*& team ) {
	etqwScript::idScriptObject* object = EventArgObject( args, 0 );
	idClass* cls = object != NULL ? object->GetClass() : NULL;
	if ( cls != NULL && !cls->IsType( etqwTeamInfo::Type ) ) {
		gameLocal.Warning( "setGameTeam: invalid team on entity '%s'", self->name.c_str() );
		return false;
	}
	team = static_cast< etqwTeamInfo* >( cls );
	return true;
}

ETQW_OBJECT_EVENT( idEntity, setGameTeam ) {
	etqwTeamInfo* team;
	if ( ArgTeamInfo( self, args, team ) ) {
		Etqw_SetEntityTeam( self, team );
	}
}

ETQW_OBJECT_EVENT( idEntity, getNextKey ) {
	const char* lastMatch = EventArgString( args, 1 );
	const idKeyValue* previous = lastMatch[ 0 ] ? self->spawnArgs.FindKey( lastMatch ) : NULL;
	const idKeyValue* kv = self->spawnArgs.MatchPrefix( EventArgString( args, 0 ), previous );
	sdProgram::ReturnString( kv != NULL ? kv->GetKey().c_str() : "" );
}

ETQW_OBJECT_EVENT( etqwVehicle, setGameTeam ) {
	etqwTeamInfo* team;
	if ( ArgTeamInfo( self, args, team ) ) {
		Etqw_SetEntityTeam( self, team );
		self->SetTeamName( team != NULL ? team->GetLookupName() : "" );
	}
}

ETQW_OBJECT_EVENT( idEntity, sync ) {
	etqwScript::idScriptObject* object = self->GetEtqwScriptObject();
	if ( object != NULL ) {
		object->SetSynced( EventArgString( args, 0 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, syncBroadcast ) {
	etqwScript::idScriptObject* object = self->GetEtqwScriptObject();
	if ( object != NULL ) {
		object->SetSynced( EventArgString( args, 0 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, syncCallback ) {
	etqwScript::idScriptObject* object = self->GetEtqwScriptObject();
	if ( object != NULL ) {
		object->SetSyncCallback( EventArgString( args, 0 ), EventArgString( args, 1 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, hide ) {
	self->Hide();
}

ETQW_OBJECT_EVENT( idEntity, show ) {
	self->Show();
}

ETQW_OBJECT_EVENT( idEntity, remove ) {
	self->PostEventMS( &EV_Remove, 0 );
}

ETQW_OBJECT_EVENT( idEntity, activate ) {
	self->ProcessEvent( &EV_Activate, EventArgEntity( args, 0 ) );
}

ETQW_OBJECT_EVENT( idEntity, forceDisableClip ) {
	self->etqwForceDisableClip = true;
	self->GetPhysics()->DisableClip();
}

ETQW_OBJECT_EVENT( idEntity, forceEnableClip ) {
	self->etqwForceDisableClip = false;
	self->GetPhysics()->EnableClip();
}

ETQW_OBJECT_EVENT( idEntity, hasForceDisableClip ) {
	sdProgram::ReturnBoolean( self->etqwForceDisableClip );
}

ETQW_OBJECT_EVENT( idEntity, setSkin ) {
	const char* skin = EventArgString( args, 0 );
	self->SetSkin( skin[ 0 ] ? declManager->FindSkin( skin ) : NULL );
}

ETQW_OBJECT_EVENT( idEntity, getHealth ) {
	sdProgram::ReturnInteger( self->health );
}

ETQW_OBJECT_EVENT( idEntity, setHealth ) {
	self->health = EventArgInt( args, 0 );
}

ETQW_OBJECT_EVENT( idEntity, getMaxHealth ) {
	sdProgram::ReturnInteger( self->spawnArgs.GetInt( "maxHealth", va( "%d", self->spawnArgs.GetInt( "health" ) ) ) );
}

ETQW_OBJECT_EVENT( idEntity, setTakesDamage ) {
	self->fl.takedamage = EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( idEntity, getWorldOrigin ) {
	sdProgram::ReturnVector( self->GetPhysics()->GetOrigin() );
}

ETQW_OBJECT_EVENT( idEntity, setWorldOrigin ) {
	self->SetOrigin( self->GetLocalCoordinates( EventArgVector( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( idEntity, getOrigin ) {
	sdProgram::ReturnVector( self->GetLocalCoordinates( self->GetPhysics()->GetOrigin() ) );
}

ETQW_OBJECT_EVENT( idEntity, setOrigin ) {
	self->SetOrigin( EventArgVector( args, 0 ) );
}

ETQW_OBJECT_EVENT( idEntity, getAngles ) {
	idAngles ang = self->GetPhysics()->GetAxis().ToAngles();
	sdProgram::ReturnVector( idVec3( ang[ 0 ], ang[ 1 ], ang[ 2 ] ) );
}

ETQW_OBJECT_EVENT( idEntity, setAngles ) {
	const idVec3& v = EventArgVector( args, 0 );
	self->SetAngles( idAngles( v[ 0 ], v[ 1 ], v[ 2 ] ) );
}

ETQW_OBJECT_EVENT( idEntity, getLinearVelocity ) {
	sdProgram::ReturnVector( self->GetPhysics()->GetLinearVelocity() );
}

ETQW_OBJECT_EVENT( idEntity, getMins ) {
	sdProgram::ReturnVector( self->GetPhysics()->GetBounds()[ 0 ] );
}

ETQW_OBJECT_EVENT( idEntity, getMaxs ) {
	sdProgram::ReturnVector( self->GetPhysics()->GetBounds()[ 1 ] );
}

ETQW_OBJECT_EVENT( idEntity, getAbsMins ) {
	sdProgram::ReturnVector( self->GetPhysics()->GetAbsBounds()[ 0 ] );
}

ETQW_OBJECT_EVENT( idEntity, getAbsMaxs ) {
	sdProgram::ReturnVector( self->GetPhysics()->GetAbsBounds()[ 1 ] );
}

ETQW_OBJECT_EVENT( idEntity, getEntityNumber ) {
	sdProgram::ReturnInteger( self->entityNumber );
}

ETQW_OBJECT_EVENT( idEntity, getSpawnID ) {
	sdProgram::ReturnString( va( "%i", gameLocal.GetSpawnId( self ) ) );
}

ETQW_OBJECT_EVENT( idEntity, getEntityContents ) {
	idPhysics* physics = self->GetPhysics();
	int contents = 0;
	for ( int i = 0; i < physics->GetNumClipModels(); i++ ) {
		contents |= gameLocal.clip.Contents( physics->GetOrigin( i ), physics->GetClipModel( i ), physics->GetAxis( i ), physics->GetClipMask( i ), self );
	}
	sdProgram::ReturnInteger( contents );
}

struct etqwBeam_t {
	idEntityPtr< idEntity >	owner;
	bool					inUse;
	renderEntity_t			renderEntity;
	qhandle_t				renderHandle;
};

static idList< etqwBeam_t >	beams;

static void FreeBeam( int index ) {
	if ( index < 0 || index >= beams.Num() || !beams[ index ].inUse ) {
		return;
	}
	if ( beams[ index ].renderHandle != -1 && gameRenderWorld != NULL ) {
		gameRenderWorld->FreeEntityDef( beams[ index ].renderHandle );
	}
	beams[ index ].renderHandle = -1;
	beams[ index ].inUse = false;
}

void Etqw_BeamsThink( void ) {
	for ( int i = 0; i < beams.Num(); i++ ) {
		if ( beams[ i ].inUse && beams[ i ].owner.GetEntity() == NULL ) {
			FreeBeam( i );
		}
	}
}

void Etqw_BeamsMapShutdown( void ) {
	beams.Clear();
}

ETQW_OBJECT_EVENT( idEntity, allocBeam ) {
	int index = 0;
	while ( index < beams.Num() && beams[ index ].inUse ) {
		index++;
	}
	if ( index == beams.Num() ) {
		beams.Alloc();
	}
	etqwBeam_t& beam = beams[ index ];
	beam.owner = self;
	beam.inUse = true;
	beam.renderHandle = -1;
	memset( &beam.renderEntity, 0, sizeof( beam.renderEntity ) );
	beam.renderEntity.axis.Identity();
	beam.renderEntity.hModel = renderModelManager->FindModel( "_beam" );
	beam.renderEntity.customShader = declManager->FindMaterial( EventArgString( args, 0 ) );
	beam.renderEntity.bounds.Clear();
	beam.renderEntity.bounds.AddPoint( idVec3( -MAX_WORLD_COORD, -MAX_WORLD_COORD, -MAX_WORLD_COORD ) );
	beam.renderEntity.bounds.AddPoint( idVec3( MAX_WORLD_COORD, MAX_WORLD_COORD, MAX_WORLD_COORD ) );
	sdProgram::ReturnInteger( index );
}

ETQW_OBJECT_EVENT( idEntity, updateBeam ) {
	int index = EventArgInt( args, 0 );
	if ( index < 0 || index >= beams.Num() || !beams[ index ].inUse || gameRenderWorld == NULL ) {
		return;
	}
	etqwBeam_t& beam = beams[ index ];
	idVec3 end = EventArgVector( args, 2 );
	idVec3 color = EventArgVector( args, 3 );
	beam.renderEntity.origin = EventArgVector( args, 1 );
	beam.renderEntity.shaderParms[ SHADERPARM_RED ] = color.x;
	beam.renderEntity.shaderParms[ SHADERPARM_GREEN ] = color.y;
	beam.renderEntity.shaderParms[ SHADERPARM_BLUE ] = color.z;
	beam.renderEntity.shaderParms[ SHADERPARM_ALPHA ] = EventArgFloat( args, 4 );
	beam.renderEntity.shaderParms[ SHADERPARM_BEAM_END_X ] = end.x;
	beam.renderEntity.shaderParms[ SHADERPARM_BEAM_END_Y ] = end.y;
	beam.renderEntity.shaderParms[ SHADERPARM_BEAM_END_Z ] = end.z;
	beam.renderEntity.shaderParms[ SHADERPARM_BEAM_WIDTH ] = EventArgFloat( args, 5 );
	if ( beam.renderHandle >= 0 ) {
		gameRenderWorld->UpdateEntityDef( beam.renderHandle, &beam.renderEntity );
	} else {
		beam.renderHandle = gameRenderWorld->AddEntityDef( &beam.renderEntity );
	}
}

ETQW_OBJECT_EVENT( idEntity, freeBeam ) {
	FreeBeam( EventArgInt( args, 0 ) );
}

ETQW_OBJECT_EVENT( idEntity, freeAllBeams ) {
	for ( int i = 0; i < beams.Num(); i++ ) {
		if ( beams[ i ].inUse && beams[ i ].owner.GetEntity() == self ) {
			FreeBeam( i );
		}
	}
}


ETQW_OBJECT_EVENT( idEntity, setNetworkSynced ) {
	if ( gameLocal.isClient ) {
		return;
	}
}

ETQW_OBJECT_EVENT( idEntity, setChannelPitchShift ) {
	idSoundEmitter* emitter = self->GetSoundEmitter();
	if ( emitter != NULL ) {
		emitter->SetPitchShift( static_cast< s_channelType >( EventArgInt( args, 0 ) ), EventArgFloat( args, 1 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, getMaskedEntityContents ) {
	int contents = 0;
	idPhysics* physics = self->GetPhysics();
	for ( int i = 0; i < physics->GetNumClipModels(); i++ ) {
		idClipModel* clipModel = physics->GetClipModel( i );
		if ( clipModel == NULL ) {
			continue;
		}
		contents |= gameLocal.clip.Contents( physics->GetOrigin( i ), clipModel, physics->GetAxis( i ), EventArgInt( args, 0 ), self );
	}
	sdProgram::ReturnInteger( contents );
}

ETQW_OBJECT_EVENT( idEntity, setKey ) {
	self->spawnArgs.Set( EventArgString( args, 0 ), EventArgString( args, 1 ) );
}

ETQW_OBJECT_EVENT( idEntity, touchesBounds ) {
	idEntity* ent = EventArgEntity( args, 0 );
	if ( ent == NULL ) {
		sdProgram::ReturnBoolean( false );
		return;
	}
	idBox a( self->GetPhysics()->GetBounds(), self->GetPhysics()->GetOrigin(), self->GetPhysics()->GetAxis() );
	idBox b( ent->GetPhysics()->GetBounds(), ent->GetPhysics()->GetOrigin(), ent->GetPhysics()->GetAxis() );
	sdProgram::ReturnBoolean( a.IntersectsBox( b ) );
}

ETQW_OBJECT_EVENT( idEntity, touches ) {
	idEntity* ent = EventArgEntity( args, 0 );
	if ( ent == NULL ) {
		sdProgram::ReturnBoolean( false );
		return;
	}
	idPhysics* myPhysics = self->GetPhysics();
	idPhysics* entPhysics = ent->GetPhysics();
	for ( int i = 0; i < myPhysics->GetNumClipModels(); i++ ) {
		idClipModel* myClip = myPhysics->GetClipModel( i );
		if ( myClip == NULL || !myClip->IsTraceModel() ) {
			continue;
		}
		for ( int j = 0; j < entPhysics->GetNumClipModels(); j++ ) {
			idClipModel* otherClip = entPhysics->GetClipModel( j );
			if ( otherClip == NULL ) {
				continue;
			}
			if ( gameLocal.clip.ContentsModel( myClip->GetOrigin(), myClip, myClip->GetAxis(), -1, otherClip->Handle(), otherClip->GetOrigin(), otherClip->GetAxis() ) != 0 ) {
				sdProgram::ReturnBoolean( true );
				return;
			}
		}
	}
	sdProgram::ReturnBoolean( false );
}

static const int ETQW_MAX_ENTITY_CACHE = 1024;
static const int ETQW_NUM_SAVED_CACHES = 32;

static idList< idEntityPtr< idEntity > >	scriptEntityCache;
static idList< idEntityPtr< idEntity > >	savedEntityCache[ ETQW_NUM_SAVED_CACHES ];
static bool									savedEntityCacheUsed[ ETQW_NUM_SAVED_CACHES ];

static void CacheEntityList( idEntity** list, int count ) {
	scriptEntityCache.SetNum( count );
	for ( int i = 0; i < count; i++ ) {
		scriptEntityCache[ i ] = list[ i ];
	}
}

ETQW_OBJECT_EVENT( idEntity, entitiesInBounds ) {
	idBounds bounds;
	bounds.Clear();
	bounds.AddPoint( EventArgVector( args, 0 ) );
	bounds.AddPoint( EventArgVector( args, 1 ) );
	if ( !EventArgBool( args, 3 ) ) {
		bounds.TranslateSelf( self->GetPhysics()->GetOrigin() );
	}
	idEntity* list[ ETQW_MAX_ENTITY_CACHE ];
	int count = gameLocal.clip.EntitiesTouchingBounds( bounds, Etqw_ContentsFromScript( EventArgInt( args, 2 ) ), list, ETQW_MAX_ENTITY_CACHE );
	CacheEntityList( list, count );
	sdProgram::ReturnInteger( count );
}

ETQW_OBJECT_EVENT( idEntity, entitiesInRadius ) {
	idVec3 center = EventArgVector( args, 0 );
	float radius = EventArgFloat( args, 1 );
	if ( !EventArgBool( args, 3 ) ) {
		center += self->GetPhysics()->GetOrigin();
	}
	idBounds bounds( center - idVec3( radius, radius, radius ), center + idVec3( radius, radius, radius ) );
	idEntity* list[ ETQW_MAX_ENTITY_CACHE ];
	int count = gameLocal.clip.EntitiesTouchingBounds( bounds, Etqw_ContentsFromScript( EventArgInt( args, 2 ) ), list, ETQW_MAX_ENTITY_CACHE );
	int kept = 0;
	for ( int i = 0; i < count; i++ ) {
		const idBounds& abs = list[ i ]->GetPhysics()->GetAbsBounds();
		idVec3 closest;
		for ( int k = 0; k < 3; k++ ) {
			closest[ k ] = idMath::ClampFloat( abs[ 0 ][ k ], abs[ 1 ][ k ], center[ k ] );
		}
		if ( ( closest - center ).LengthSqr() <= radius * radius ) {
			list[ kept++ ] = list[ i ];
		}
	}
	CacheEntityList( list, kept );
	sdProgram::ReturnInteger( kept );
}

static idHashTable< idList< idEntityPtr< idEntity > > >	collections;
static int												collectionsLastSpawnId = -1;
static int												collectionsFirstSpawnId = -1;

static void AddToCollections( idEntity* ent ) {
	const idKeyValue* kv = NULL;
	while ( ( kv = ent->spawnArgs.MatchPrefix( "collection", kv ) ) != NULL ) {
		idStr key = kv->GetValue();
		key.ToLower();
		idList< idEntityPtr< idEntity > >* list;
		if ( !collections.Get( key, &list ) ) {
			idList< idEntityPtr< idEntity > > empty;
			collections.Set( key, empty );
			collections.Get( key, &list );
		}
		list->Alloc() = ent;
	}
}

static void UpdateCollections( void ) {
	idEntity* first = gameLocal.spawnedEntities.Next();
	idEntity* last = gameLocal.spawnedEntities.Prev();
	int firstSpawnId = first != NULL ? gameLocal.spawnIds[ first->entityNumber ] : -1;
	int lastSpawnId = last != NULL ? gameLocal.spawnIds[ last->entityNumber ] : -1;
	if ( firstSpawnId != collectionsFirstSpawnId || lastSpawnId < collectionsLastSpawnId ) {
		collections.Clear();
		collectionsLastSpawnId = -1;
		collectionsFirstSpawnId = firstSpawnId;
	}
	if ( lastSpawnId == collectionsLastSpawnId ) {
		return;
	}
	idEntity* ent = last;
	while ( ent != NULL && gameLocal.spawnIds[ ent->entityNumber ] > collectionsLastSpawnId ) {
		ent = ent->spawnNode.Prev();
	}
	ent = ent != NULL ? ent->spawnNode.Next() : first;
	for ( ; ent != NULL; ent = ent->spawnNode.Next() ) {
		AddToCollections( ent );
	}
	collectionsLastSpawnId = lastSpawnId;
}

ETQW_OBJECT_EVENT( idEntity, entitiesOfCollection ) {
	idStr name = EventArgString( args, 0 );
	name.ToLower();
	scriptEntityCache.SetNum( 0 );
	UpdateCollections();
	idList< idEntityPtr< idEntity > >* list;
	if ( collections.Get( name, &list ) ) {
		for ( int i = 0; i < list->Num(); i++ ) {
			idEntity* ent = ( *list )[ i ].GetEntity();
			if ( ent == NULL ) {
				list->RemoveIndex( i );
				i--;
				continue;
			}
			if ( scriptEntityCache.Num() < ETQW_MAX_ENTITY_CACHE ) {
				scriptEntityCache.Alloc() = ent;
			}
		}
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, getBoundsCacheEntity ) {
	int index = EventArgInt( args, 0 );
	if ( index < 0 || index >= scriptEntityCache.Num() ) {
		sdProgram::ReturnEntity( NULL );
		return;
	}
	sdProgram::ReturnEntity( scriptEntityCache[ index ].GetEntity() );
}

ETQW_OBJECT_EVENT( idEntity, saveCachedEntities ) {
	for ( int i = 0; i < ETQW_NUM_SAVED_CACHES; i++ ) {
		if ( savedEntityCacheUsed[ i ] ) {
			continue;
		}
		savedEntityCacheUsed[ i ] = true;
		savedEntityCache[ i ] = scriptEntityCache;
		sdProgram::ReturnInteger( i );
		return;
	}
	sdProgram::ReturnInteger( -1 );
}

ETQW_OBJECT_EVENT( idEntity, getSavedCacheEntity ) {
	int cache = EventArgInt( args, 0 );
	int index = EventArgInt( args, 1 );
	if ( cache < 0 || cache >= ETQW_NUM_SAVED_CACHES || index < 0 || index >= savedEntityCache[ cache ].Num() ) {
		sdProgram::ReturnEntity( NULL );
		return;
	}
	sdProgram::ReturnEntity( savedEntityCache[ cache ][ index ].GetEntity() );
}

ETQW_OBJECT_EVENT( idEntity, freeSavedCache ) {
	int cache = EventArgInt( args, 0 );
	if ( cache < 0 || cache >= ETQW_NUM_SAVED_CACHES || !savedEntityCacheUsed[ cache ] ) {
		gameLocal.Warning( "freeSavedCache: invalid cache %d", cache );
		return;
	}
	savedEntityCacheUsed[ cache ] = false;
}

ETQW_OBJECT_EVENT( idEntity, filterEntitiesByAllegiance ) {
	int mask = EventArgInt( args, 0 );
	bool inclusive = EventArgBool( args, 1 );
	for ( int i = 0; i < scriptEntityCache.Num(); ) {
		int allegiance = Etqw_EntityAllegiance( self, scriptEntityCache[ i ].GetEntity() );
		bool match = ( mask & ( 1 << allegiance ) ) != 0;
		if ( match != inclusive ) {
			scriptEntityCache.RemoveIndex( i );
		} else {
			i++;
		}
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, filterEntitiesByDisguiseAllegiance ) {
	int mask = EventArgInt( args, 0 );
	bool inclusive = EventArgBool( args, 1 );
	for ( int i = 0; i < scriptEntityCache.Num(); ) {
		idEntity* ent = scriptEntityCache[ i ].GetEntity();
		int allegiance = Etqw_EntityAllegiance( self, Etqw_DisguiseEntity( ent ) );
		if ( Etqw_EntityAllegiance( self, ent ) == 0 ) {
			allegiance = 0;
		}
		bool match = ( mask & ( 1 << allegiance ) ) != 0;
		if ( match != inclusive ) {
			scriptEntityCache.RemoveIndex( i );
		} else {
			i++;
		}
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, filterEntitiesByFilter ) {
	declType_t type = declManager->GetDeclTypeFromName( "targetInfo" );
	int index = EventArgInt( args, 0 );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		sdProgram::ReturnInteger( scriptEntityCache.Num() );
		return;
	}
	const char* filter = declManager->DeclByIndex( type, index, false )->GetName();
	bool inclusive = EventArgBool( args, 1 );
	for ( int i = 0; i < scriptEntityCache.Num(); ) {
		idEntity* ent = scriptEntityCache[ i ].GetEntity();
		bool match = ent != NULL && Etqw_TargetFilterMatches( filter, ent );
		if ( match != inclusive ) {
			scriptEntityCache.RemoveIndex( i );
		} else {
			i++;
		}
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, entitiesOfType ) {
	scriptEntityCache.SetNum( 0 );
	int index = EventArgInt( args, 0 );
	if ( index >= 0 && index < declManager->GetNumDecls( DECL_ENTITYDEF ) ) {
		const char* defName = declManager->DeclByIndex( DECL_ENTITYDEF, index, false )->GetName();
		for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL && scriptEntityCache.Num() < ETQW_MAX_ENTITY_CACHE; ent = ent->spawnNode.Next() ) {
			if ( idStr::Icmp( ent->spawnArgs.GetString( "classname" ), defName ) == 0 ) {
				scriptEntityCache.Alloc() = ent;
			}
		}
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

struct etqwEntityFraction_t {
	idEntity*				ent;
	float					fraction;
};

static int SortByFraction( const etqwEntityFraction_t* a, const etqwEntityFraction_t* b ) {
	if ( a->fraction < b->fraction ) {
		return -1;
	}
	return a->fraction > b->fraction ? 1 : 0;
}

ETQW_OBJECT_EVENT( idEntity, entitiesInTranslation ) {
	const idVec3& start = EventArgVector( args, 0 );
	const idVec3& end = EventArgVector( args, 1 );
	int mask = Etqw_ContentsFromScript( EventArgInt( args, 2 ) );
	idEntity* pass = EventArgEntity( args, 3 );
	idBounds bounds;
	bounds.Clear();
	bounds.AddPoint( start );
	bounds.AddPoint( end );
	idClipModel* clipModels[ MAX_GENTITIES ];
	int num = gameLocal.clip.ClipModelsTouchingBounds( bounds, mask, clipModels, MAX_GENTITIES );
	idList< etqwEntityFraction_t > found;
	for ( int i = 0; i < num; i++ ) {
		idClipModel* cm = clipModels[ i ];
		idEntity* ent = cm->GetEntity();
		if ( ent == NULL || ent == pass || ( pass != NULL && cm->GetOwner() == pass ) || !cm->GetAbsBounds().LineIntersection( start, end ) ) {
			continue;
		}
		trace_t trace;
		gameLocal.clip.TranslationModel( trace, start, end, NULL, mat3_identity, mask, cm->Handle(), cm->GetOrigin(), cm->GetAxis() );
		int j;
		for ( j = 0; j < found.Num(); j++ ) {
			if ( found[ j ].ent == ent ) {
				found[ j ].fraction = Min( found[ j ].fraction, trace.fraction );
				break;
			}
		}
		if ( j == found.Num() ) {
			etqwEntityFraction_t& entry = found.Alloc();
			entry.ent = ent;
			entry.fraction = trace.fraction;
		}
	}
	found.Sort( SortByFraction );
	scriptEntityCache.SetNum( Min( found.Num(), ETQW_MAX_ENTITY_CACHE ) );
	for ( int i = 0; i < scriptEntityCache.Num(); i++ ) {
		scriptEntityCache[ i ] = found[ i ].ent;
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, getNextTeamEntity ) {
	sdProgram::ReturnEntity( self->GetNextTeamEntity() );
}

ETQW_SYS_EVENT( spawn ) {
	idDict temp;
	temp.Set( "classname", EventArgString( args, 0 ) );
	idEntity* ent = NULL;
	gameLocal.SpawnEntityDef( temp, &ent );
	sdProgram::ReturnEntity( ent );
}

ETQW_SYS_EVENT( spawnType ) {
	int index = EventArgInt( args, 0 );
	if ( index < 0 || index >= declManager->GetNumDecls( DECL_ENTITYDEF ) ) {
		sdProgram::ReturnEntity( NULL );
		return;
	}
	const idDeclEntityDef* def = static_cast< const idDeclEntityDef* >( declManager->DeclByIndex( DECL_ENTITYDEF, index ) );
	idEntity* ent = NULL;
	gameLocal.SpawnEntityDef( def->dict, &ent );
	sdProgram::ReturnEntity( ent );
}

ETQW_SYS_EVENT( getLocalViewPlayer ) {
	sdProgram::ReturnEntity( gameLocal.GetLocalPlayer() );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, setActive ) {
	self->SetActive( EventArgBool( args, 0 ) );
}

static etqwScriptEntity* TerritoryForPoint( const idVec3& point, etqwTeamInfo* team, bool requireTeam, bool requireActive ) {
	for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( etqwScriptEntity::Type ) ) {
			continue;
		}
		etqwScriptEntity* territory = static_cast< etqwScriptEntity* >( ent );
		if ( !territory->IsTerritory() ) {
			continue;
		}
		if ( requireTeam && territory->etqwGameTeam != team ) {
			continue;
		}
		if ( requireActive && !territory->IsActive() ) {
			continue;
		}
		idClipModel* clip = territory->GetPhysics()->GetClipModel();
		if ( clip == NULL ) {
			continue;
		}
		if ( !gameLocal.clip.ContentsModel( point, NULL, mat3_identity, -1, clip->Handle(), territory->GetPhysics()->GetOrigin(), territory->GetPhysics()->GetAxis() ) ) {
			continue;
		}
		return territory;
	}
	return NULL;
}

etqwScriptEntity* Etqw_TerritoryForPoint( const idVec3& point, etqwTeamInfo* team, bool requireTeam, bool requireActive ) {
	return TerritoryForPoint( point, team, requireTeam, requireActive );
}

ETQW_SYS_EVENT( getTerritoryForPoint ) {
	etqwScript::idScriptObject* object = EventArgObject( args, 1 );
	etqwTeamInfo* team = NULL;
	if ( object != NULL && object->GetClass() != NULL && object->GetClass()->IsType( etqwTeamInfo::Type ) ) {
		team = static_cast< etqwTeamInfo* >( object->GetClass() );
	}
	sdProgram::ReturnEntity( TerritoryForPoint( EventArgVector( args, 0 ), team, EventArgBool( args, 2 ), EventArgBool( args, 3 ) ) );
}

ETQW_SYS_EVENT( toWorldSpace ) {
	idEntity* ent = EventArgEntity( args, 1 );
	if ( ent == NULL ) {
		sdProgram::ReturnVector( EventArgVector( args, 0 ) );
		return;
	}
	sdProgram::ReturnVector( EventArgVector( args, 0 ) * ent->GetPhysics()->GetAxis() + ent->GetPhysics()->GetOrigin() );
}

ETQW_SYS_EVENT( toLocalSpace ) {
	idEntity* ent = EventArgEntity( args, 1 );
	if ( ent == NULL ) {
		sdProgram::ReturnVector( EventArgVector( args, 0 ) );
		return;
	}
	sdProgram::ReturnVector( ( EventArgVector( args, 0 ) - ent->GetPhysics()->GetOrigin() ) * ent->GetPhysics()->GetAxis().Transpose() );
}

ETQW_OBJECT_EVENT( idEntity, getJointHandle ) {
	idAnimator* animator = self->GetAnimator();
	sdProgram::ReturnInteger( animator != NULL ? animator->GetJointHandle( EventArgString( args, 0 ) ) : INVALID_JOINT );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, getJointPos ) {
	idVec3 offset;
	idMat3 axis;
	if ( !self->GetJointWorldTransform( static_cast< jointHandle_t >( EventArgInt( args, 0 ) ), gameLocal.time, offset, axis ) ) {
		offset.Zero();
		gameLocal.Warning( "Joint # %d out of range on entity '%s'", EventArgInt( args, 0 ), self->name.c_str() );
	}
	sdProgram::ReturnVector( offset );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, getLocalJointPos ) {
	idVec3 offset;
	idMat3 axis;
	if ( !self->GetAnimator()->GetJointTransform( static_cast< jointHandle_t >( EventArgInt( args, 0 ) ), gameLocal.time, offset, axis ) ) {
		offset.Zero();
		gameLocal.Warning( "Joint # %d out of range on entity '%s'", EventArgInt( args, 0 ), self->name.c_str() );
	}
	sdProgram::ReturnVector( offset );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, getJointAxis ) {
	idVec3 offset;
	idMat3 axis;
	if ( !self->GetJointWorldTransform( static_cast< jointHandle_t >( EventArgInt( args, 0 ) ), gameLocal.time, offset, axis ) ) {
		axis.Identity();
		gameLocal.Warning( "Joint # %d out of range on entity '%s'", EventArgInt( args, 0 ), self->name.c_str() );
	}
	int index = idMath::ClampInt( 0, 2, EventArgInt( args, 1 ) );
	sdProgram::ReturnVector( axis[ index ] );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, getJointAngle ) {
	idVec3 offset;
	idMat3 axis;
	if ( !self->GetJointWorldTransform( static_cast< jointHandle_t >( EventArgInt( args, 0 ) ), gameLocal.time, offset, axis ) ) {
		axis.Identity();
		gameLocal.Warning( "Joint # %d out of range on entity '%s'", EventArgInt( args, 0 ), self->name.c_str() );
	}
	idAngles ang = axis.ToAngles();
	sdProgram::ReturnVector( idVec3( ang[ 0 ], ang[ 1 ], ang[ 2 ] ) );
}

static void PlayEntityAnim( idAnimatedEntity* self, const intptr_t* args, bool cycle, int blendTime ) {
	idAnimator* animator = self->GetAnimator();
	int channel = EventArgInt( args, 0 );
	int anim = animator->GetAnim( EventArgString( args, 1 ) );
	if ( anim == 0 ) {
		animator->Clear( channel, gameLocal.time, 0 );
		sdProgram::ReturnFloat( 0.0f );
		return;
	}
	if ( cycle ) {
		animator->CycleAnim( channel, anim, gameLocal.time, blendTime );
	} else {
		animator->PlayAnim( channel, anim, gameLocal.time, blendTime );
	}
	self->BecomeActive( TH_ANIMATE );
	sdProgram::ReturnFloat( MS2SEC( animator->AnimLength( anim ) ) );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, playAnim ) {
	PlayEntityAnim( self, args, false, 0 );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, playCycle ) {
	PlayEntityAnim( self, args, true, 0 );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, playAnimBlended ) {
	PlayEntityAnim( self, args, false, SEC2MS( EventArgFloat( args, 2 ) ) );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, isAnimating ) {
	sdProgram::ReturnBoolean( self->GetAnimator()->IsAnimating( gameLocal.time ) );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, isAnimatingOnChannel ) {
	idAnimBlend* blend = self->GetAnimator()->CurrentAnim( EventArgInt( args, 0 ) );
	sdProgram::ReturnBoolean( blend != NULL && blend->AnimNum() != 0 && !blend->IsDone( gameLocal.time ) );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, setAnimFrame ) {
	idAnimator* animator = self->GetAnimator();
	int channel = EventArgInt( args, 1 );
	int anim = animator->GetAnim( EventArgString( args, 0 ) );
	if ( anim == 0 ) {
		animator->Clear( channel, gameLocal.time, 0 );
		return;
	}
	animator->SetFrame( channel, anim, static_cast< int >( EventArgFloat( args, 2 ) ), gameLocal.time, 0 );
	self->BecomeActive( TH_ANIMATE );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, getAnimLength ) {
	idAnimator* animator = self->GetAnimator();
	int anim = animator->GetAnim( EventArgString( args, 0 ) );
	sdProgram::ReturnFloat( anim != 0 ? MS2SEC( animator->AnimLength( anim ) ) : 0.0f );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, hasAnim ) {
	sdProgram::ReturnBoolean( self->GetAnimator()->GetAnim( EventArgString( args, 1 ) ) != 0 );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, stopAnim ) {
	self->GetAnimator()->Clear( EventArgInt( args, 0 ), gameLocal.time, FRAME2MS( EventArgInt( args, 1 ) ) );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, animDone ) {
	idAnimBlend* blend = self->GetAnimator()->CurrentAnim( EventArgInt( args, 0 ) );
	sdProgram::ReturnBoolean( blend == NULL || blend->IsDone( gameLocal.time + FRAME2MS( EventArgInt( args, 1 ) ) ) );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, forceAnimUpdate ) {
	if ( EventArgBool( args, 0 ) ) {
		self->BecomeActive( TH_ANIMATE );
	}
}

ETQW_OBJECT_EVENT( idAnimatedEntity, clearAllJoints ) {
	self->GetAnimator()->ClearAllJoints();
}

ETQW_OBJECT_EVENT( idAnimatedEntity, clearJoint ) {
	self->GetAnimator()->ClearJoint( static_cast< jointHandle_t >( EventArgInt( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, setJointPos ) {
	self->GetAnimator()->SetJointPos( static_cast< jointHandle_t >( EventArgInt( args, 0 ) ), static_cast< jointModTransform_t >( EventArgInt( args, 1 ) ), EventArgVector( args, 2 ) );
}

ETQW_OBJECT_EVENT( idAnimatedEntity, setJointAngle ) {
	const idVec3& v = EventArgVector( args, 2 );
	self->GetAnimator()->SetJointAxis( static_cast< jointHandle_t >( EventArgInt( args, 0 ) ), static_cast< jointModTransform_t >( EventArgInt( args, 1 ) ), idAngles( v[ 0 ], v[ 1 ], v[ 2 ] ).ToMat3() );
}

ETQW_OBJECT_EVENT( idEntity, getBoundsCacheCount ) {
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, filterEntitiesByRadius ) {
	const idVec3& origin = EventArgVector( args, 0 );
	float radius = EventArgFloat( args, 1 );
	bool inclusive = EventArgBool( args, 2 );
	radius *= radius;
	for ( int i = 0; i < scriptEntityCache.Num(); ) {
		idEntity* ent = scriptEntityCache[ i ].GetEntity();
		bool inside = ent != NULL && ( ent->GetPhysics()->GetOrigin() - origin ).LengthSqr() <= radius;
		if ( inside != inclusive ) {
			scriptEntityCache.RemoveIndex( i );
		} else {
			i++;
		}
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, bind ) {
	idEntity* master = EventArgEntity( args, 0 );
	if ( master != NULL ) {
		self->Bind( master, true );
	}
}

ETQW_OBJECT_EVENT( idEntity, bindToJoint ) {
	idEntity* master = EventArgEntity( args, 0 );
	if ( master != NULL ) {
		self->BindToJoint( master, EventArgString( args, 1 ), EventArgBool( args, 2 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, bindPosition ) {
	idEntity* master = EventArgEntity( args, 0 );
	if ( master != NULL ) {
		self->Bind( master, false );
	}
}

ETQW_OBJECT_EVENT( idEntity, isBound ) {
	sdProgram::ReturnBoolean( self->GetBindMaster() != NULL );
}

ETQW_OBJECT_EVENT( idEntity, unbind ) {
	self->Unbind();
}

ETQW_OBJECT_EVENT( idEntity, getBindMaster ) {
	sdProgram::ReturnEntity( self->GetBindMaster() );
}

ETQW_OBJECT_EVENT( idEntity, setOwner ) {
	idClipModel* clip = self->GetPhysics()->GetClipModel();
	if ( clip != NULL ) {
		clip->SetOwner( EventArgEntity( args, 0 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, setClipmask ) {
	self->GetPhysics()->SetClipMask( Etqw_ContentsFromScript( EventArgInt( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( idEntity, hideInLocalView ) {
	int viewId = gameLocal.localClientNum + 1;
	if ( self->GetRenderEntity()->suppressSurfaceInViewID != viewId ) {
		self->GetRenderEntity()->suppressSurfaceInViewID = viewId;
		self->UpdateVisuals();
	}
}

ETQW_OBJECT_EVENT( idEntity, showInLocalView ) {
	if ( self->GetRenderEntity()->suppressSurfaceInViewID != 0 ) {
		self->GetRenderEntity()->suppressSurfaceInViewID = 0;
		self->UpdateVisuals();
	}
}

ETQW_OBJECT_EVENT( idEntity, startSound ) {
	int length = 0;
	self->StartSound( EventArgString( args, 0 ), static_cast< s_channelType >( EventArgInt( args, 1 ) ), 0, false, &length );
	sdProgram::ReturnFloat( MS2SEC( length ) );
}

ETQW_OBJECT_EVENT( idEntity, stopSound ) {
	self->StopSound( static_cast< s_channelType >( EventArgInt( args, 0 ) ), false );
}

ETQW_OBJECT_EVENT( idEntity, fadeSound ) {
	idSoundEmitter* emitter = self->GetSoundEmitter();
	if ( emitter != NULL ) {
		emitter->FadeSound( static_cast< s_channelType >( EventArgInt( args, 0 ) ), EventArgFloat( args, 1 ), EventArgFloat( args, 2 ) );
	}
}

ETQW_SYS_EVENT( startSoundDirect ) {
	const char* shaderName = EventArgString( args, 0 );
	s_channelType channel = static_cast< s_channelType >( EventArgInt( args, 1 ) );
	if ( gameSoundWorld == NULL ) {
		return;
	}
	gameSoundWorld->PlayShaderDirectly( shaderName, channel );
}

static const char* EffectForKey( const idEntity* self, const char* key, const char* materialType ) {
	if ( materialType != NULL && materialType[ 0 ] != '\0' ) {
		const char* name = self->spawnArgs.GetString( va( "%s_%s", key, materialType ) );
		if ( name[ 0 ] != '\0' ) {
			return name;
		}
	}
	return self->spawnArgs.GetString( key );
}

static void PlayEntityEffect( idEntity* self, const char* key, const char* materialType, const char* jointName, const idVec3* origin, const idVec3* forward, bool loop, const idVec3* color = NULL ) {
	const char* name = EffectForKey( self, key, materialType );
	idAnimator* animator = self->GetAnimator();
	jointHandle_t joint = ( animator != NULL && jointName != NULL ) ? animator->GetJointHandle( jointName ) : INVALID_JOINT;
	idVec3 org = self->GetPhysics()->GetOrigin();
	idMat3 axis = self->GetPhysics()->GetAxis();
	if ( origin != NULL ) {
		org = *origin;
		axis = forward->ToMat3();
	} else if ( joint != INVALID_JOINT ) {
		static_cast< idAnimatedEntity* >( self )->GetJointWorldTransform( joint, gameLocal.time, org, axis );
	}
	rvEffect* fx = gameLocal.PlayEffect( name, org, axis, loop );
	if ( fx == NULL ) {
		sdProgram::ReturnHandle( 0 );
		return;
	}
	fx->spawnArgs.Set( "etqw_effect_key", key );
	if ( color != NULL ) {
		fx->SetEffectColor( idVec4( color->x, color->y, color->z, 1.0f ) );
	}
	if ( joint != INVALID_JOINT ) {
		fx->BindToJoint( self, joint, true );
	} else if ( origin == NULL ) {
		fx->Bind( self, true );
	}
	sdProgram::ReturnHandle( gameLocal.GetSpawnId( fx ) );
}

static void PlayJointEffect( idEntity* self, const char* key, int joint, bool loop ) {
	const char* name = EffectForKey( self, key, NULL );
	idAnimator* animator = self->GetAnimator();
	idVec3 org = self->GetPhysics()->GetOrigin();
	idMat3 axis = self->GetPhysics()->GetAxis();
	bool useJoint = animator != NULL && joint >= 0 && joint < animator->NumJoints();
	if ( useJoint ) {
		static_cast< idAnimatedEntity* >( self )->GetJointWorldTransform( static_cast< jointHandle_t >( joint ), gameLocal.time, org, axis );
	}
	rvEffect* fx = gameLocal.PlayEffect( name, org, axis, loop );
	if ( fx == NULL ) {
		sdProgram::ReturnHandle( 0 );
		return;
	}
	fx->spawnArgs.Set( "etqw_effect_key", key );
	if ( useJoint ) {
		fx->BindToJoint( self, static_cast< jointHandle_t >( joint ), true );
	} else {
		fx->Bind( self, true );
	}
	sdProgram::ReturnHandle( gameLocal.GetSpawnId( fx ) );
}

ETQW_OBJECT_EVENT( idEntity, playJointEffect ) {
	PlayJointEffect( self, EventArgString( args, 0 ), EventArgInt( args, 1 ), EventArgBool( args, 2 ) );
}

ETQW_OBJECT_EVENT( idEntity, playJointEffectViewSuppress ) {
	PlayJointEffect( self, EventArgString( args, 0 ), EventArgInt( args, 1 ), EventArgBool( args, 2 ) );
}

ETQW_OBJECT_EVENT( rvEffect, endEffect ) {
	self->Stop( true );
	if ( EventArgBool( args, 0 ) ) {
		self->PostEventMS( &EV_Remove, 0 );
	}
}

static idVec3 SpreadDirection( const idVec3& direction, float spread ) {
	idVec3 muzzleDir = direction;
	muzzleDir.Normalize();
	float ang = idMath::Sin( DEG2RAD( spread ) * gameLocal.random.RandomFloat() );
	float spin = idMath::TWO_PI * gameLocal.random.RandomFloat();
	idMat3 muzzleAxis = muzzleDir.ToMat3();
	idVec3 dir = muzzleAxis[ 0 ] + muzzleAxis[ 2 ] * ( ang * idMath::Sin( spin ) ) - muzzleAxis[ 1 ] * ( ang * idMath::Cos( spin ) );
	dir.Normalize();
	return dir;
}

bool Etqw_BulletWaterImpact( const idDict& dict, const idVec3& start, const idVec3& end, idEntity* ignore ) {
	trace_t water;
	gameLocal.clip.TracePoint( water, start, end, CONTENTS_WATER, ignore );
	if ( water.fraction >= 1.0f || ( water.c.contents & CONTENTS_WATER ) == 0 ) {
		return false;
	}
	const char* fx = dict.GetString( "fx_explode_water", NULL );
	if ( fx != NULL && fx[ 0 ] != '\0' ) {
		gameLocal.PlayEffect( fx, water.endpos, idVec3( 0.0f, 0.0f, 1.0f ).ToMat3() );
	}
	return true;
}

static void LaunchBullet( idEntity* self, idEntity* owner, idEntity* ignore, const idDict& dict, const idVec3& origin, const idVec3& dir, int forceTracer ) {
	trace_t tr;
	gameLocal.clip.TracePoint( tr, origin, origin + dir * dict.GetFloat( "range", "8192" ), MASK_SHOT_RENDERMODEL, ignore );
	const bool recordHitStats = Etqw_RecordsHitStats( dict, owner );
	if ( recordHitStats ) {
		Etqw_IncreaseStat( "total_shots_fired", owner->entityNumber, 1.0f );
	}
	self->etqwBulletTracerStart = origin;
	self->etqwBulletTracerEnd = tr.endpos;
	const char* tracer = dict.GetString( "fx_tracer" );
	if ( tracer[ 0 ] != '\0' && forceTracer != 2 && ( forceTracer == 1 || gameLocal.random.RandomFloat() < dict.GetFloat( "tracer_chance", "0.25" ) ) ) {
		gameLocal.PlayEffect( tracer, origin, dir.ToMat3(), false, &tr.endpos );
	}
	const bool hitWater = Etqw_BulletWaterImpact( dict, origin, tr.endpos, ignore );
	if ( tr.fraction >= 1.0f ) {
		return;
	}
	if ( !hitWater ) {
		BSE_PlayImpactEffect( dict, "fx_explode", tr );
	}
	idEntity* hit = gameLocal.entities[ tr.c.entityNum ];
	if ( !hitWater && ( hit == NULL || hit->entityNumber == ENTITYNUM_WORLD || hit->IsType( idStaticEntity::Type ) ) ) {
		const char* surfaceType = collisionModelManager->GetSurfaceType( tr.c );
		const char* decal = surfaceType[ 0 ] != '\0' ? dict.GetString( va( "dec_impact_%s", surfaceType ), NULL ) : NULL;
		Etqw_ProjectDecal( decal != NULL ? decal : dict.GetString( "dec_impact", NULL ), tr.c.point, tr.c.normal );
	}
	if ( hit != NULL && hit->fl.takedamage ) {
		int oldHealth = hit->health;
		Etqw_ApplyDamage( hit, self, owner, dir, Etqw_FindDamage( dict.GetString( "dmg_damage" ) ), Etqw_BulletRangeScale( dict, tr.fraction ), &tr );
		if ( recordHitStats && hit->health < oldHealth && Etqw_EntityAllegiance( hit, owner ) != ETQW_TA_FRIEND ) {
			Etqw_IncreaseStat( "total_shots_hit", owner->entityNumber, 1.0f );
		}
	}
}

ETQW_OBJECT_EVENT( idEntity, launchBullet ) {
	int index = EventArgInt( args, 2 );
	if ( index < 0 || index >= declManager->GetNumDecls( DECL_ENTITYDEF ) ) {
		return;
	}
	const idDict& dict = static_cast< const idDeclEntityDef* >( declManager->DeclByIndex( DECL_ENTITYDEF, index ) )->dict;
	idVec3 dir = SpreadDirection( EventArgVector( args, 5 ), EventArgFloat( args, 3 ) );
	LaunchBullet( self, EventArgEntity( args, 0 ), EventArgEntity( args, 1 ), dict, EventArgVector( args, 4 ), dir, EventArgInt( args, 6 ) );
}

ETQW_OBJECT_EVENT( idEntity, getSurfaceId ) {
	idRenderModel* model = self->GetRenderEntity()->hModel;
	sdProgram::ReturnFloat( model != NULL ? static_cast< float >( model->FindMesh( EventArgString( args, 0 ) ) ) : -1.0f );
}

static bool SurfaceIndexValid( idEntity* self, int index ) {
	return index >= 0 && index < 32 * ETQW_HIDDEN_MESH_WORDS && self->GetRenderEntity()->hModel != NULL;
}

ETQW_OBJECT_EVENT( idEntity, isSurfaceHidden ) {
	int index = EventArgInt( args, 0 );
	sdProgram::ReturnBoolean( SurfaceIndexValid( self, index ) && ( self->GetRenderEntity()->etqwHiddenMeshes[ index >> 5 ] & ( 1u << ( index & 31 ) ) ) != 0 );
}

ETQW_OBJECT_EVENT( idEntity, hideSurface ) {
	int index = EventArgInt( args, 0 );
	if ( SurfaceIndexValid( self, index ) ) {
		self->GetRenderEntity()->etqwHiddenMeshes[ index >> 5 ] |= 1u << ( index & 31 );
		self->UpdateVisuals();
	}
}

ETQW_OBJECT_EVENT( idEntity, showSurface ) {
	int index = EventArgInt( args, 0 );
	if ( SurfaceIndexValid( self, index ) ) {
		self->GetRenderEntity()->etqwHiddenMeshes[ index >> 5 ] &= ~( 1u << ( index & 31 ) );
		self->UpdateVisuals();
	}
}

ETQW_OBJECT_EVENT( idEntity, jointToWorldSpace ) {
	idAnimator* animator = self->GetAnimator();
	int joint = EventArgInt( args, 0 );
	idVec3 dir = EventArgVector( args, 1 );
	if ( animator == NULL || joint < 0 || joint >= animator->NumJoints() ) {
		sdProgram::ReturnVector( dir * self->GetPhysics()->GetAxis() );
		return;
	}
	idVec3 org;
	idMat3 axis;
	static_cast< idAnimatedEntity* >( self )->GetJointWorldTransform( static_cast< jointHandle_t >( joint ), gameLocal.time, org, axis );
	sdProgram::ReturnVector( dir * axis );
}

ETQW_OBJECT_EVENT( idEntity, applyImpulse ) {
	self->GetPhysics()->ApplyImpulse( 0, EventArgVector( args, 0 ), EventArgVector( args, 1 ) );
}

ETQW_OBJECT_EVENT( idEntity, turnTowards ) {
	idMat3 oldAxis = self->GetPhysics()->GetAxis();
	idMat3 change;
	TransposeMultiply( oldAxis, EventArgVector( args, 0 ).ToMat3(), change );
	idRotation rotation = change.ToRotation();
	float rate = EventArgFloat( args, 1 ) * MS2SEC( gameLocal.msec );
	rotation.SetAngle( idMath::ClampFloat( -rate, rate, rotation.GetAngle() ) );
	self->GetPhysics()->SetAxis( oldAxis * rotation.ToMat3() );
}

ETQW_OBJECT_EVENT( idEntity, isPlayerBanned ) {
	sdProgram::ReturnBoolean( false );
}

ETQW_OBJECT_EVENT( idEntity, playEffect ) {
	PlayEntityEffect( self, EventArgString( args, 0 ), NULL, EventArgString( args, 1 ), NULL, NULL, EventArgBool( args, 2 ) );
}

ETQW_OBJECT_EVENT( idEntity, playEffectMaxVisDist ) {
	PlayEntityEffect( self, EventArgString( args, 0 ), NULL, EventArgString( args, 1 ), NULL, NULL, EventArgBool( args, 2 ) );
}

ETQW_OBJECT_EVENT( idEntity, playOriginEffect ) {
	PlayEntityEffect( self, EventArgString( args, 0 ), EventArgString( args, 1 ), NULL, &EventArgVector( args, 2 ), &EventArgVector( args, 3 ), EventArgBool( args, 4 ) );
}

ETQW_OBJECT_EVENT( idEntity, playOriginEffectMaxVisDist ) {
	PlayEntityEffect( self, EventArgString( args, 0 ), EventArgString( args, 1 ), NULL, &EventArgVector( args, 2 ), &EventArgVector( args, 3 ), EventArgBool( args, 4 ) );
}

ETQW_OBJECT_EVENT( idEntity, playMaterialEffect ) {
	const char* jointName = EventArgString( args, 2 );
	idAnimator* animator = self->GetAnimator();
	if ( animator != NULL && animator->GetJointHandle( jointName ) != INVALID_JOINT ) {
		PlayEntityEffect( self, EventArgString( args, 0 ), EventArgString( args, 3 ), jointName, NULL, NULL, EventArgBool( args, 4 ), &EventArgVector( args, 1 ) );
		return;
	}
	idVec3 forward = self->GetRenderEntity()->axis[ 0 ];
	PlayEntityEffect( self, EventArgString( args, 0 ), EventArgString( args, 3 ), NULL, &self->GetRenderEntity()->origin, &forward, EventArgBool( args, 4 ), &EventArgVector( args, 1 ) );
}

static int EffectHandleArg( const intptr_t* args, int i ) {
	return *reinterpret_cast< const int* >( &args[ i ] );
}

static rvEffect* EffectForHandle( int handle ) {
	idEntityPtr< idEntity > ptr;
	ptr.SetSpawnId( handle );
	idEntity* ent = ptr.GetEntity();
	return ent != NULL && ent->IsType( rvEffect::Type ) ? static_cast< rvEffect* >( ent ) : NULL;
}

ETQW_OBJECT_EVENT( idEntity, setEffectAttenuation ) {
	rvEffect* fx = EffectForHandle( EffectHandleArg( args, 0 ) );
	if ( fx != NULL ) {
		fx->SetAttenuation( EventArgFloat( args, 1 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, setEffectColor ) {
	rvEffect* fx = EffectForHandle( EffectHandleArg( args, 0 ) );
	if ( fx != NULL ) {
		const idVec3& color = EventArgVector( args, 1 );
		fx->SetEffectColor( idVec4( color.x, color.y, color.z, EventArgFloat( args, 2 ) ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, setEffectOrigin ) {
	rvEffect* fx = EffectForHandle( EffectHandleArg( args, 0 ) );
	if ( fx != NULL ) {
		fx->SetOrigin( EventArgVector( args, 1 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, setEffectAngles ) {
	rvEffect* fx = EffectForHandle( EffectHandleArg( args, 0 ) );
	if ( fx != NULL ) {
		const idVec3& angles = EventArgVector( args, 1 );
		fx->SetWorldAxis( idAngles( angles.x, angles.y, angles.z ).ToMat3() );
	}
}

ETQW_OBJECT_EVENT( idEntity, unBindEffectHandle ) {
	rvEffect* fx = EffectForHandle( EffectHandleArg( args, 0 ) );
	if ( fx != NULL ) {
		fx->Unbind();
	}
}

ETQW_OBJECT_EVENT( idEntity, detachRotationBind ) {
	rvEffect* fx = EffectForHandle( EffectHandleArg( args, 0 ) );
	if ( fx != NULL ) {
		fx->DetachRotationBind();
	}
}

ETQW_OBJECT_EVENT( idEntity, getEffectOrigin ) {
	rvEffect* fx = EffectForHandle( EffectHandleArg( args, 0 ) );
	if ( fx != NULL ) {
		sdProgram::ReturnVector( fx->GetPhysics()->GetOrigin() );
	}
}

ETQW_OBJECT_EVENT( idEntity, getEffectEndOrigin ) {
	rvEffect* fx = EffectForHandle( EffectHandleArg( args, 0 ) );
	if ( fx != NULL ) {
		sdProgram::ReturnVector( fx->GetEndOrigin() );
	}
}

ETQW_OBJECT_EVENT( idEntity, playBeamEffect ) {
	rvEffect* fx = gameLocal.PlayEffect( EffectForKey( self, EventArgString( args, 0 ), EventArgString( args, 1 ) ), EventArgVector( args, 2 ), mat3_identity, EventArgBool( args, 4 ), &EventArgVector( args, 3 ) );
	if ( fx == NULL ) {
		sdProgram::ReturnHandle( 0 );
		return;
	}
	fx->spawnArgs.Set( "etqw_effect_key", EventArgString( args, 0 ) );
	sdProgram::ReturnHandle( gameLocal.GetSpawnId( fx ) );
}

ETQW_OBJECT_EVENT( rvEffect, setEffectLooping ) {
	self->SetLooping( EventArgBool( args, 0 ) );
}

ETQW_OBJECT_EVENT( rvEffect, setEffectEndOrigin ) {
	self->SetEndOrigin( EventArgVector( args, 0 ) );
}

static void PlayWorldEffect( const char* name, const idVec3& color, const idVec3& origin, const idMat3& axis ) {
	rvEffect* fx = gameLocal.PlayEffect( name, origin, axis );
	if ( fx != NULL ) {
		fx->SetEffectColor( idVec4( color.x, color.y, color.z, 1.0f ) );
	}
}

ETQW_SYS_EVENT( playWorldEffect ) {
	PlayWorldEffect( EventArgString( args, 0 ), EventArgVector( args, 1 ), EventArgVector( args, 2 ), EventArgVector( args, 3 ).ToMat3() );
}

ETQW_SYS_EVENT( playWorldEffectRotate ) {
	const idVec3& rotate = EventArgVector( args, 4 );
	PlayWorldEffect( EventArgString( args, 0 ), EventArgVector( args, 1 ), EventArgVector( args, 2 ), idAngles( rotate.x, rotate.y, rotate.z ).ToMat3() * EventArgVector( args, 3 ).ToMat3() );
}

ETQW_SYS_EVENT( playWorldBeamEffect ) {
	const idVec3& origin = EventArgVector( args, 2 );
	const idVec3& endOrigin = EventArgVector( args, 3 );
	idVec3 dir = endOrigin - origin;
	dir.NormalizeFast();
	rvEffect* fx = gameLocal.PlayEffect( EventArgString( args, 0 ), origin, dir.ToMat3(), false, &endOrigin );
	if ( fx != NULL ) {
		const idVec3& color = EventArgVector( args, 1 );
		fx->SetEffectColor( idVec4( color.x, color.y, color.z, 1.0f ) );
	}
}

ETQW_SYS_EVENT( playWorldEffectRotateAlign ) {
	idEntity* ent = EventArgEntity( args, 5 );
	const idVec3& rotate = EventArgVector( args, 4 );
	const idMat3& inaxis = ent != NULL ? ent->GetPhysics()->GetAxis() : mat3_identity;
	idMat3 axis;
	axis[ 0 ] = EventArgVector( args, 3 );
	axis[ 1 ] = inaxis[ 1 ];
	axis[ 2 ] = inaxis[ 2 ];
	axis.OrthoNormalizeSelf();
	PlayWorldEffect( EventArgString( args, 0 ), EventArgVector( args, 1 ), EventArgVector( args, 2 ), idAngles( rotate.x, rotate.y, rotate.z ).ToMat3() * axis );
}

ETQW_OBJECT_EVENT( idEntity, spawnClientCrawlEffect ) {
	idEntity* ent = EventArgEntity( args, 1 );
	const char* name = EffectForKey( self, EventArgString( args, 0 ), NULL );
	rvEffect* fx = ent != NULL && name[ 0 ] != '\0' ? gameLocal.PlayEffect( name, ent->GetPhysics()->GetOrigin(), ent->GetPhysics()->GetAxis(), true ) : NULL;
	if ( fx != NULL ) {
		fx->Bind( ent, true );
		fx->PostEventMS( &EV_Activate, SEC2MS( EventArgFloat( args, 2 ) ), fx );
	}
	sdProgram::ReturnEntity( fx );
}

static void StopEntityEffects( idEntity* self, const char* key, bool kill ) {
	idEntity* next;
	for ( idEntity* ent = self->GetNextTeamEntity(); ent != NULL; ent = next ) {
		next = ent->GetNextTeamEntity();
		if ( !ent->IsType( rvEffect::Type ) || ent->GetBindMaster() != self ) {
			continue;
		}
		if ( ent->spawnArgs.GetString( "etqw_effect_key" )[ 0 ] == '\0' || idStr::Icmp( ent->spawnArgs.GetString( "etqw_effect_key" ), key ) != 0 ) {
			continue;
		}
		static_cast< rvEffect* >( ent )->Stop( true );
		if ( kill ) {
			ent->PostEventMS( &EV_Remove, 0 );
		}
	}
}

ETQW_OBJECT_EVENT( idEntity, stopEffect ) {
	StopEntityEffects( self, EventArgString( args, 0 ), false );
}

ETQW_OBJECT_EVENT( idEntity, killEffect ) {
	StopEntityEffects( self, EventArgString( args, 0 ), true );
}

ETQW_OBJECT_EVENT( idEntity, stopEffectHandle ) {
	rvEffect* fx = EffectForHandle( EffectHandleArg( args, 0 ) );
	if ( fx != NULL ) {
		fx->Stop( true );
	}
}

static trace_t scriptTrace;

static idEntity* PassEntity( const intptr_t* args, int index ) {
	etqwScript::idScriptObject* object = EventArgObject( args, index );
	idClass* cls = object != NULL ? object->GetClass() : NULL;
	return cls != NULL && cls->IsType( idEntity::Type ) ? static_cast< idEntity* >( cls ) : NULL;
}

ETQW_SYS_EVENT( checkContents ) {
	const idVec3& start = EventArgVector( args, 0 );
	const idVec3& mins = EventArgVector( args, 1 );
	const idVec3& maxs = EventArgVector( args, 2 );
	int mask = Etqw_ContentsFromScript( EventArgInt( args, 3 ) );
	idEntity* pass = PassEntity( args, 4 );
	int contents;
	if ( mins != vec3_origin || maxs != vec3_origin ) {
		idClipModel box( idTraceModel( idBounds( mins, maxs ) ) );
		contents = gameLocal.clip.Contents( start, &box, mat3_identity, mask, pass );
	} else {
		contents = gameLocal.clip.Contents( start, NULL, mat3_identity, mask, pass );
	}
	sdProgram::ReturnFloat( static_cast< float >( contents ) );
}

ETQW_SYS_EVENT( tracePoint ) {
	gameLocal.clip.TracePoint( scriptTrace, EventArgVector( args, 0 ), EventArgVector( args, 1 ), Etqw_ContentsFromScript( EventArgInt( args, 2 ) ), PassEntity( args, 3 ) );
	sdProgram::ReturnFloat( scriptTrace.fraction );
}

ETQW_SYS_EVENT( trace ) {
	const idVec3& mins = EventArgVector( args, 2 );
	const idVec3& maxs = EventArgVector( args, 3 );
	int mask = Etqw_ContentsFromScript( EventArgInt( args, 4 ) );
	idEntity* pass = PassEntity( args, 5 );
	if ( mins == vec3_origin && maxs == vec3_origin ) {
		gameLocal.clip.TracePoint( scriptTrace, EventArgVector( args, 0 ), EventArgVector( args, 1 ), mask, pass );
	} else {
		gameLocal.clip.TraceBounds( scriptTrace, EventArgVector( args, 0 ), EventArgVector( args, 1 ), idBounds( mins, maxs ), mask, pass );
	}
	sdProgram::ReturnFloat( scriptTrace.fraction );
}

ETQW_SYS_EVENT( traceOriented ) {
	const idVec3& v = EventArgVector( args, 4 );
	idClipModel model( idTraceModel( idBounds( EventArgVector( args, 2 ), EventArgVector( args, 3 ) ) ) );
	gameLocal.clip.Translation( scriptTrace, EventArgVector( args, 0 ), EventArgVector( args, 1 ), &model, idAngles( v[ 0 ], v[ 1 ], v[ 2 ] ).ToMat3(), Etqw_ContentsFromScript( EventArgInt( args, 5 ) ), PassEntity( args, 6 ) );
	sdProgram::ReturnFloat( scriptTrace.fraction );
}

static void ReturnTraceEntity( const trace_t& trace ) {
	if ( trace.fraction >= 1.0f || trace.c.entityNum == ENTITYNUM_NONE ) {
		sdProgram::ReturnEntity( NULL );
		return;
	}
	sdProgram::ReturnEntity( gameLocal.entities[ trace.c.entityNum ] );
}

static void ReturnTraceSurfaceType( const trace_t& trace ) {
	if ( trace.fraction >= 1.0f || trace.c.material == NULL ) {
		sdProgram::ReturnString( "" );
		return;
	}
	sdProgram::ReturnString( gameLocal.sufaceTypeNames[ trace.c.material->GetSurfaceType() ] );
}

static void ReturnTraceJoint( const trace_t& trace ) {
	idEntity* ent = trace.fraction < 1.0f && trace.c.entityNum != ENTITYNUM_NONE ? gameLocal.entities[ trace.c.entityNum ] : NULL;
	idAnimator* animator = ent != NULL ? ent->GetAnimator() : NULL;
	if ( animator == NULL || CLIPMODEL_ID_TO_JOINT_HANDLE( trace.c.id ) < 0 ) {
		sdProgram::ReturnString( "" );
		return;
	}
	sdProgram::ReturnString( animator->GetJointName( CLIPMODEL_ID_TO_JOINT_HANDLE( trace.c.id ) ) );
}

etqwScript::idScriptObject* Etqw_RegisterLoggedTrace( const trace_t& trace );

ETQW_SYS_EVENT( saveTrace ) {
	sdProgram::ReturnObject( Etqw_RegisterLoggedTrace( scriptTrace ) );
}

ETQW_SYS_EVENT( getTraceFraction ) {
	sdProgram::ReturnFloat( scriptTrace.fraction );
}

ETQW_SYS_EVENT( getTraceEndPos ) {
	sdProgram::ReturnVector( scriptTrace.endpos );
}

ETQW_SYS_EVENT( getTracePoint ) {
	sdProgram::ReturnVector( scriptTrace.c.point );
}

ETQW_SYS_EVENT( getTraceNormal ) {
	sdProgram::ReturnVector( scriptTrace.fraction < 1.0f ? scriptTrace.c.normal : vec3_origin );
}

ETQW_SYS_EVENT( getTraceEntity ) {
	ReturnTraceEntity( scriptTrace );
}

ETQW_SYS_EVENT( getTraceSurfaceFlags ) {
	sdProgram::ReturnInteger( scriptTrace.fraction < 1.0f ? Etqw_ScriptSurfaceFlags( scriptTrace.c.material ) : 0 );
}

ETQW_SYS_EVENT( getTraceSurfaceType ) {
	ReturnTraceSurfaceType( scriptTrace );
}

ETQW_SYS_EVENT( getTraceJoint ) {
	ReturnTraceJoint( scriptTrace );
}

class etqwLoggedTrace : public idClass {
public:
	CLASS_PROTOTYPE( etqwLoggedTrace );

							etqwLoggedTrace( void ) { scriptObject = NULL; memset( &trace, 0, sizeof( trace ) ); }
	virtual					~etqwLoggedTrace( void );

	virtual etqwScript::idScriptObject*	GetEtqwScriptObject( void ) const { return scriptObject; }

	trace_t					trace;
	etqwScript::idScriptObject*	scriptObject;
};

CLASS_DECLARATION( idClass, etqwLoggedTrace )
END_CLASS

static idList< etqwLoggedTrace* >	loggedTraces;

etqwLoggedTrace::~etqwLoggedTrace( void ) {
	if ( etqwScript::gameProgram != NULL && scriptObject != NULL ) {
		etqwScript::gameProgram->FreeScriptObject( scriptObject );
	}
}

etqwScript::idScriptObject* Etqw_RegisterLoggedTrace( const trace_t& trace ) {
	etqwLoggedTrace* logged = new etqwLoggedTrace;
	logged->trace = trace;
	logged->scriptObject = etqwScript::gameProgram->AllocScriptObject( logged, "default" );
	loggedTraces.Append( logged );
	return logged->scriptObject;
}

const trace_t* Etqw_LoggedTrace( etqwScript::idScriptObject* object ) {
	for ( int i = 0; i < loggedTraces.Num(); i++ ) {
		if ( object != NULL && loggedTraces[ i ]->scriptObject == object ) {
			return &loggedTraces[ i ]->trace;
		}
	}
	return NULL;
}

void Etqw_LoggedTracesMapShutdown( void ) {
	loggedTraces.DeleteContents( true );
}

void Etqw_FreeLoggedTrace( etqwScript::idScriptObject* object ) {
	for ( int i = 0; i < loggedTraces.Num(); i++ ) {
		if ( object != NULL && loggedTraces[ i ]->scriptObject == object ) {
			delete loggedTraces[ i ];
			loggedTraces.RemoveIndex( i );
			return;
		}
	}
}

ETQW_SYS_EVENT( freeTrace ) {
	Etqw_FreeLoggedTrace( EventArgObject( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwLoggedTrace, getTraceFraction ) {
	sdProgram::ReturnFloat( self->trace.fraction );
}

ETQW_OBJECT_EVENT( etqwLoggedTrace, getTraceEndPos ) {
	sdProgram::ReturnVector( self->trace.endpos );
}

ETQW_OBJECT_EVENT( etqwLoggedTrace, getTracePoint ) {
	sdProgram::ReturnVector( self->trace.c.point );
}

ETQW_OBJECT_EVENT( etqwLoggedTrace, getTraceNormal ) {
	sdProgram::ReturnVector( self->trace.c.normal );
}

ETQW_OBJECT_EVENT( etqwLoggedTrace, getTraceEntity ) {
	ReturnTraceEntity( self->trace );
}

ETQW_OBJECT_EVENT( etqwLoggedTrace, getTraceSurfaceFlags ) {
	sdProgram::ReturnInteger( self->trace.fraction < 1.0f ? Etqw_ScriptSurfaceFlags( self->trace.c.material ) : 0 );
}

ETQW_OBJECT_EVENT( etqwLoggedTrace, getTraceSurfaceType ) {
	ReturnTraceSurfaceType( self->trace );
}

ETQW_OBJECT_EVENT( etqwLoggedTrace, getTraceSurfaceColor ) {
	sdProgram::ReturnVector( vec3_origin );
}

ETQW_OBJECT_EVENT( etqwLoggedTrace, getTraceJoint ) {
	ReturnTraceJoint( self->trace );
}

ETQW_OBJECT_EVENT( etqwLoggedTrace, getTraceBody ) {
	sdProgram::ReturnString( "" );
}

idTypeInfo* Etqw_ScriptClassType( const char* typeName );

static idTypeInfo* ScriptClassType( const char* typeName ) {
	return Etqw_ScriptClassType( typeName );
}

idTypeInfo* Etqw_ScriptClassType( const char* typeName ) {
	static const char* remap[][2] = {
		{ "sdTransport", "etqwVehicle" },
		{ "sdVehicle_RigidBody", "etqwVehicle" },
		{ "sdScriptEntity", "etqwScriptEntity" },
		{ "sdDefenceTurret", "etqwDefenceTurret" },
		{ "sdGeneralMover", "etqwGeneralMover" },
		{ "sdDeliveryVehicle", "etqwDeliveryVehicle" },
		{ NULL, NULL }
	};
	for ( int i = 0; remap[ i ][ 0 ] != NULL; i++ ) {
		if ( idStr::Icmp( typeName, remap[ i ][ 0 ] ) == 0 ) {
			return idClass::GetClass( remap[ i ][ 1 ] );
		}
	}
	return idClass::GetClass( typeName );
}

ETQW_OBJECT_EVENT( idEntity, entitiesOfClass ) {
	idTypeInfo* type = idClass::GetType( EventArgInt( args, 0 ) );
	if ( !EventArgBool( args, 1 ) ) {
		scriptEntityCache.SetNum( 0 );
	}
	for ( idEntity* ent = type != NULL ? gameLocal.spawnedEntities.Next() : NULL; ent != NULL && scriptEntityCache.Num() < ETQW_MAX_ENTITY_CACHE; ent = ent->spawnNode.Next() ) {
		if ( ent->IsType( *type ) ) {
			scriptEntityCache.Alloc() = ent;
		}
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, filterEntitiesByClass ) {
	idTypeInfo* type = ScriptClassType( EventArgString( args, 0 ) );
	if ( type == NULL ) {
		gameLocal.Error( "idEntity::Event_FilterEntitiesByClass Invalid Type '%s'", EventArgString( args, 0 ) );
	}
	bool inclusive = EventArgBool( args, 1 );
	for ( int i = 0; i < scriptEntityCache.Num(); ) {
		idEntity* ent = scriptEntityCache[ i ].GetEntity();
		if ( ent == NULL || ent->IsType( *type ) != inclusive ) {
			scriptEntityCache.RemoveIndex( i );
		} else {
			i++;
		}
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, filterEntitiesByTouching ) {
	idBounds bounds;
	bounds.FromTransformedBounds( self->GetPhysics()->GetBounds(), self->GetPhysics()->GetOrigin(), self->GetPhysics()->GetAxis() );
	bool inclusive = EventArgBool( args, 0 );
	for ( int i = 0; i < scriptEntityCache.Num(); ) {
		idEntity* ent = scriptEntityCache[ i ].GetEntity();
		if ( ent == NULL || ent->GetPhysics()->GetAbsBounds().IntersectsBounds( bounds ) != inclusive ) {
			scriptEntityCache.RemoveIndex( i );
		} else {
			i++;
		}
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, getSavedCacheCount ) {
	int cache = EventArgInt( args, 0 );
	if ( cache < 0 || cache >= ETQW_NUM_SAVED_CACHES ) {
		gameLocal.Warning( "idEntity::Event_GetSavedCacheCount Index out of Range '%d'", cache );
		sdProgram::ReturnInteger( 0 );
		return;
	}
	sdProgram::ReturnInteger( savedEntityCache[ cache ].Num() );
}

ETQW_OBJECT_EVENT( idEntity, worldToModelSpace ) {
	sdProgram::ReturnVector( EventArgVector( args, 0 ) * self->GetPhysics()->GetAxis().Transpose() );
}

ETQW_OBJECT_EVENT( idEntity, setCoverage ) {
	self->spawnArgs.SetFloat( "etqw_coverage", idMath::ClampFloat( 0.0f, 1.0f, EventArgFloat( args, 0 ) ) );
}

void Etqw_EntityNetworkEvent( idEntity* entity, const char* message ) {
	etqwScript::idScriptObject* object = entity->GetEtqwScriptObject();
	if ( object == NULL ) {
		return;
	}
	Etqw_SetActionCommand( message );
	etqwScript::sdScriptHelper helper;
	object->CallNonBlockingScriptEvent( object->GetFunction( "OnNetworkEvent" ), helper );
}

ETQW_OBJECT_EVENT( idEntity, sendNetworkEvent ) {
	if ( EventArgBool( args, 1 ) ) {
		return;
	}
	int clientIndex = EventArgInt( args, 0 );
	Etqw_SendNetworkEvent( self, clientIndex, EventArgString( args, 2 ) );
	idPlayer* local = gameLocal.GetLocalPlayer();
	if ( local == NULL || ( clientIndex != -1 && clientIndex != local->entityNumber ) ) {
		return;
	}
	Etqw_EntityNetworkEvent( self, EventArgString( args, 2 ) );
}

void Etqw_EntityNetworkMessage( idPlayer* player, idEntity* entity, const char* message ) {
	etqwScript::idScriptObject* object = entity->GetEtqwScriptObject();
	if ( object == NULL ) {
		return;
	}
	Etqw_SetActionCommand( message );
	etqwScript::sdScriptHelper helper;
	helper.Push( player != NULL ? player->GetEtqwScriptObject() : NULL );
	object->CallNonBlockingScriptEvent( object->GetFunction( "OnNetworkMessage" ), helper );
}

void Etqw_SendEntityCommand( idPlayer* player, idEntity* entity, const char* message, bool network ) {
	if ( gameLocal.isClient ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( network ? GAME_RELIABLE_MESSAGE_ETQW_NETWORKCOMMAND : GAME_RELIABLE_MESSAGE_ETQW_GUISCRIPT );
		msg.WriteInt( gameLocal.GetSpawnId( entity ) );
		msg.WriteString( message );
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}
	if ( network ) {
		Etqw_EntityNetworkMessage( player, entity, message );
	} else if ( player != NULL ) {
		Etqw_HudEntityGuiMessage( player, entity, message );
	}
}

ETQW_OBJECT_EVENT( idEntity, sendNetworkCommand ) {
	idEntity* sender = self->IsType( idWeapon::Type ) ? static_cast< idWeapon* >( self )->GetOwner() : gameLocal.GetLocalPlayer();
	idPlayer* player = sender != NULL && sender->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( sender ) : NULL;
	Etqw_SendEntityCommand( player, self, EventArgString( args, 0 ), true );
}

ETQW_OBJECT_EVENT( idEntity, preventDeployment ) {
	self->spawnArgs.SetBool( "etqw_prevent_deployment", EventArgBool( args, 0 ) );
}

ETQW_OBJECT_EVENT( idEntity, enableKnockback ) {
	self->fl.noknockback = false;
}

ETQW_OBJECT_EVENT( idEntity, disableKnockback ) {
	self->fl.noknockback = true;
}

ETQW_OBJECT_EVENT( idEntity, isInWater ) {
	const idBounds& bounds = self->GetPhysics()->GetAbsBounds();
	idVec3 bottom( bounds.GetCenter().x, bounds.GetCenter().y, bounds[ 0 ].z );
	float height = bounds[ 1 ].z - bounds[ 0 ].z;
	if ( height <= 0.0f || !( gameLocal.clip.Contents( bottom, NULL, mat3_identity, CONTENTS_WATER, self ) & CONTENTS_WATER ) ) {
		sdProgram::ReturnFloat( 0.0f );
		return;
	}
	float submerged = 0.0f;
	for ( int i = 1; i <= 8; i++ ) {
		idVec3 point = bottom;
		point.z += height * i / 8.0f;
		if ( gameLocal.clip.Contents( point, NULL, mat3_identity, CONTENTS_WATER, self ) & CONTENTS_WATER ) {
			submerged = i / 8.0f;
		}
	}
	sdProgram::ReturnFloat( Max( submerged, 0.125f ) );
}

ETQW_OBJECT_EVENT( idEntity, hasGroundContacts ) {
	sdProgram::ReturnBoolean( self->GetPhysics()->HasGroundContacts() );
}

ETQW_OBJECT_EVENT( idEntity, setLinearVelocity ) {
	self->GetPhysics()->SetLinearVelocity( EventArgVector( args, 0 ) );
}

ETQW_OBJECT_EVENT( idEntity, setAngularVelocity ) {
	self->GetPhysics()->SetAngularVelocity( EventArgVector( args, 0 ) );
}

ETQW_OBJECT_EVENT( idEntity, getAngularVelocity ) {
	sdProgram::ReturnVector( self->GetPhysics()->GetAngularVelocity() );
}

ETQW_OBJECT_EVENT( idEntity, entitiesInLocalBounds ) {
	idBounds bounds;
	bounds.Clear();
	bounds.AddPoint( EventArgVector( args, 0 ) );
	bounds.AddPoint( EventArgVector( args, 1 ) );
	idBounds worldBounds;
	worldBounds.FromTransformedBounds( bounds, self->GetPhysics()->GetOrigin(), self->GetPhysics()->GetAxis() );
	idEntity* list[ ETQW_MAX_ENTITY_CACHE ];
	int count = gameLocal.clip.EntitiesTouchingBounds( worldBounds, Etqw_ContentsFromScript( EventArgInt( args, 2 ) ), list, ETQW_MAX_ENTITY_CACHE );
	idBox a( bounds, self->GetPhysics()->GetOrigin(), self->GetPhysics()->GetAxis() );
	scriptEntityCache.SetNum( 0 );
	for ( int i = 0; i < count; i++ ) {
		idBox b( list[ i ]->GetPhysics()->GetBounds(), list[ i ]->GetPhysics()->GetOrigin(), list[ i ]->GetPhysics()->GetAxis() );
		if ( a.IntersectsBox( b ) ) {
			scriptEntityCache.Alloc() = list[ i ];
		}
	}
	sdProgram::ReturnInteger( scriptEntityCache.Num() );
}

ETQW_OBJECT_EVENT( idEntity, launchMissileSimple ) {
	idEntity* owner = EventArgEntity( args, 0 );
	int projectileDefIndex = EventArgInt( args, 3 );
	const idVec3& origin = EventArgVector( args, 6 );
	const idVec3& velocity = EventArgVector( args, 7 );
	if ( projectileDefIndex < 0 || projectileDefIndex >= declManager->GetNumDecls( DECL_ENTITYDEF ) ) {
		sdProgram::ReturnEntity( NULL );
		return;
	}
	const idDeclEntityDef* def = static_cast< const idDeclEntityDef* >( declManager->DeclByIndex( DECL_ENTITYDEF, projectileDefIndex ) );
	if ( def->dict.GetBool( "is_bullet" ) ) {
		LaunchBullet( self, owner, owner, def->dict, origin, SpreadDirection( velocity, EventArgFloat( args, 5 ) ), 0 );
		sdProgram::ReturnEntity( NULL );
		return;
	}
	idVec3 dir = SpreadDirection( velocity, EventArgFloat( args, 5 ) );
	idEntity* ent = NULL;
	gameLocal.SpawnEntityDef( def->dict, &ent );
	if ( ent == NULL || !ent->IsType( idProjectile::Type ) ) {
		gameLocal.Error( "'%s' is not an idProjectile", def->GetName() );
	}
	idEntity* owner2 = EventArgEntity( args, 1 );
	idProjectile* proj = static_cast< idProjectile* >( ent );
	proj->Create( owner != NULL ? owner : owner2, origin, dir );
	if ( proj->IsType( etqwProjectile::Type ) ) {
		static_cast< etqwProjectile* >( proj )->SetEnemy( EventArgEntity( args, 2 ) );
	}
	proj->Launch( origin, dir, vec3_origin, 0.0f, velocity.Length(), 1.0f );
	if ( owner2 != NULL && proj->GetPhysics()->GetClipModel() != NULL ) {
		proj->GetPhysics()->GetClipModel()->SetOwner( owner2 );
	}
	Etqw_EntityRunConstructor( proj );
	sdProgram::ReturnEntity( proj );
}

ETQW_OBJECT_EVENT( idProjectile, getLaunchTime ) {
	sdProgram::ReturnFloat( self->spawnArgs.GetFloat( "etqw_launch_time" ) );
}

ETQW_OBJECT_EVENT( idEntity, freeze ) {
	if ( EventArgBool( args, 0 ) ) {
		self->GetPhysics()->PutToRest();
		self->BecomeInactive( TH_PHYSICS );
	} else {
		self->BecomeActive( TH_PHYSICS );
		self->GetPhysics()->Activate();
	}
}

ETQW_OBJECT_EVENT( idEntity, putToRest ) {
	self->GetPhysics()->PutToRest();
}

ETQW_OBJECT_EVENT( idEntity, clearContacts ) {
	self->GetPhysics()->ClearContacts();
}

ETQW_OBJECT_EVENT( idEntity, stopAllEffects ) {
	BSE_StopBoundEffects( self );
}

ETQW_OBJECT_EVENT( idEntity, getOwner ) {
	const char* owner = self->spawnArgs.GetString( "etqw_owner" );
	sdProgram::ReturnEntity( owner[ 0 ] != '\0' ? gameLocal.FindEntity( owner ) : NULL );
}

ETQW_OBJECT_EVENT( idProjectile, getOwner ) {
	sdProgram::ReturnEntity( self->GetOwner() );
}

ETQW_OBJECT_EVENT( idProjectile, isOwner ) {
	idEntity* other = EventArgEntity( args, 0 );
	idClipModel* clip = self->GetPhysics()->GetClipModel();
	sdProgram::ReturnBoolean( other != NULL && ( self->GetOwner() == other || ( clip != NULL && clip->GetOwner() == other ) ) );
}

ETQW_OBJECT_EVENT( idProjectile, getDamagePower ) {
	sdProgram::ReturnFloat( 1.0f );
}

ETQW_OBJECT_EVENT( idEntity, forceNetworkUpdate ) {
}

ETQW_OBJECT_EVENT( idEntity, takesDamage ) {
	sdProgram::ReturnBoolean( self->fl.takedamage );
}

ETQW_OBJECT_EVENT( idEntity, enableCollisionPush ) {
	self->spawnArgs.SetBool( "option_no_collision_push", false );
}

ETQW_OBJECT_EVENT( idEntity, disableCollisionPush ) {
	self->spawnArgs.SetBool( "option_no_collision_push", true );
}

ETQW_OBJECT_EVENT( idEntity, setRenderBounds ) {
	self->GetRenderEntity()->bounds[ 0 ] = EventArgVector( args, 0 );
	self->GetRenderEntity()->bounds[ 1 ] = EventArgVector( args, 1 );
	self->UpdateVisuals();
}

ETQW_OBJECT_EVENT( idEntity, getRenderMins ) {
	sdProgram::ReturnVector( self->GetRenderEntity()->bounds[ 0 ] );
}

ETQW_OBJECT_EVENT( idEntity, getRenderMaxs ) {
	sdProgram::ReturnVector( self->GetRenderEntity()->bounds[ 1 ] );
}

ETQW_OBJECT_EVENT( idEntity, setShaderParm ) {
	int parm = EventArgInt( args, 0 );
	if ( parm >= 0 && parm < MAX_ENTITY_SHADER_PARMS ) {
		self->SetShaderParm( parm, EventArgFloat( args, 1 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, lookupEffect ) {
	sdProgram::ReturnString( EffectForKey( self, EventArgString( args, 0 ), EventArgString( args, 1 ) ) );
}

ETQW_OBJECT_EVENT( idEntity, spawnClientEffect ) {
	const char* name = EffectForKey( self, EventArgString( args, 0 ), NULL );
	rvEffect* fx = name[ 0 ] != '\0' ? gameLocal.PlayEffect( name, vec3_origin, mat3_identity, false ) : NULL;
	sdProgram::ReturnEntity( fx );
}

ETQW_OBJECT_EVENT( idEntity, setEffectRenderBounds ) {
}

ETQW_OBJECT_EVENT( idEntity, forceRunPhysics ) {
	for ( idEntity* ent = self; ent != NULL; ent = ent->GetNextTeamEntity() ) {
		if ( ent->GetPhysics()->Evaluate( gameLocal.time - gameLocal.previousTime, gameLocal.time ) ) {
			ent->UpdateVisuals();
			ent->Present();
		}
	}
}

ETQW_OBJECT_EVENT( idEntity, disableImpact ) {
	idPhysics* physics = self->GetPhysics();
	if ( physics->IsType( idPhysics_RigidBody::Type ) ) {
		static_cast< idPhysics_RigidBody* >( physics )->DisableImpact();
	} else if ( physics->IsType( sdPhysics_SimpleRigidBody::Type ) ) {
		static_cast< sdPhysics_SimpleRigidBody* >( physics )->DisableImpact();
	} else if ( physics->IsType( idPhysics_AF::Type ) ) {
		static_cast< idPhysics_AF* >( physics )->DisableImpact();
	} else {
		self->spawnArgs.SetBool( "etqw_impact_disabled", true );
	}
}

ETQW_OBJECT_EVENT( idEntity, setComeToRest ) {
	idPhysics* physics = self->GetPhysics();
	if ( physics->IsType( idPhysics_AF::Type ) ) {
		static_cast< idPhysics_AF* >( physics )->SetComeToRest( EventArgBool( args, 0 ) );
	} else if ( physics->IsType( sdPhysics_RigidBodyMultiple::Type ) ) {
		static_cast< sdPhysics_RigidBodyMultiple* >( physics )->SetComeToRest( EventArgBool( args, 0 ) );
	}
}

ETQW_OBJECT_EVENT( idEntity, setDeployStart ) {
	self->spawnArgs.SetFloat( "etqw_deploy_start", EventArgFloat( args, 0 ) );
	idEntity* master = self->GetBindMaster();
	if ( EventArgFloat( args, 0 ) >= 0.0f && master != NULL && master->IsType( idPlayer::Type ) ) {
		Etqw_PlayerStartParachute( static_cast< idPlayer* >( master ), SEC2MS( EventArgFloat( args, 0 ) ) );
	}
}

ETQW_SYS_EVENT( toGuiTime ) {
	sdProgram::ReturnFloat( EventArgFloat( args, 0 ) );
}

ETQW_SYS_EVENT( guiPostNamedEvent ) {
	UI_GUIPostNamedEvent( EventArgInt( args, 0 ), EventArgString( args, 1 ), EventArgString( args, 2 ) );
}
