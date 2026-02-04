#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/DeclEntityDef.h"
#include "Game_local.h"
#include "Entity.h"
#include "Player.h"
#include "Projectile.h"
#include "gamesys/SysCvar.h"

#include "etqw/EtqwDamage.h"
#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgVector;
using etqwScript::EventArgEntity;

enum {
	ETQW_TARGET_CLASS,
	ETQW_TARGET_COLLECTION,
	ETQW_TARGET_REFERENCE
};

struct etqwTargetFilter_t {
	bool					include;
	int						type;
	idStr					value;
};

struct etqwDamageFilter_t {
	idStr					target;
	float					damage;
	bool					percent;
	bool					noScale;
};

struct etqwDamage_s {
	idStr					name;
	idStr					filter;
	float					radius;
	float					push;
	float					knockback;
	bool					noTrace;
	bool					noTeam;
	bool					noGod;
	bool					noArmor;
	bool					melee;
	bool					noPain;
	bool					noDirection;
	bool					recordHitStats;
	bool					noHeadshot;
	idStr					playerDef;
};

struct etqwTargetInfo_t {
	idStr								name;
	idList< etqwTargetFilter_t >		filters;
};

struct etqwFilterInfo_t {
	idStr								name;
	idList< etqwDamageFilter_t >		types;
};

static const float ETQW_RETAIL_FRAME_MSEC = 33.0f;

static idList< etqwDamage_t* >		damages;
static idList< etqwTargetInfo_t* >	targetInfos;
static idList< etqwFilterInfo_t* >	filterInfos;

static bool DeclSource( const char* type, const char* name, idStr& text ) {
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( type, name );
	if ( decl == NULL ) {
		return false;
	}
	text.Fill( ' ', decl->GetTextLength() + 1 );
	decl->GetText( &text[ 0 ] );
	return true;
}

static const etqwTargetInfo_t* FindTargetInfo( const char* name ) {
	for ( int i = 0; i < targetInfos.Num(); i++ ) {
		if ( targetInfos[ i ]->name.Icmp( name ) == 0 ) {
			return targetInfos[ i ];
		}
	}
	etqwTargetInfo_t* info = new etqwTargetInfo_t;
	info->name = name;
	targetInfos.Append( info );
	idStr text;
	if ( !DeclSource( "targetInfo", name, text ) ) {
		gameLocal.Warning( "unknown targetInfo '%s'", name );
		return info;
	}
	idLexer src( text.c_str(), text.Length(), name, DECL_LEXER_FLAGS );
	idToken token, type, value;
	if ( !src.SkipUntilString( "{" ) ) {
		return info;
	}
	while ( src.ReadToken( &token ) && token != "}" ) {
		if ( token.Icmp( "require" ) == 0 ) {
			src.ReadToken( &value );
			continue;
		}
		bool include = token.Icmp( "include" ) == 0;
		if ( !include && token.Icmp( "exclude" ) != 0 ) {
			continue;
		}
		if ( !src.ReadToken( &type ) || !src.ReadToken( &value ) ) {
			break;
		}
		etqwTargetFilter_t& filter = info->filters.Alloc();
		filter.include = include;
		filter.value = value;
		if ( type.Icmp( "class" ) == 0 ) {
			filter.type = ETQW_TARGET_CLASS;
		} else if ( type.Icmp( "reference" ) == 0 ) {
			filter.type = ETQW_TARGET_REFERENCE;
		} else {
			filter.type = ETQW_TARGET_COLLECTION;
		}
	}
	return info;
}

static const etqwFilterInfo_t* FindFilterInfo( const char* name ) {
	for ( int i = 0; i < filterInfos.Num(); i++ ) {
		if ( filterInfos[ i ]->name.Icmp( name ) == 0 ) {
			return filterInfos[ i ];
		}
	}
	etqwFilterInfo_t* info = new etqwFilterInfo_t;
	info->name = name;
	filterInfos.Append( info );
	idStr text;
	if ( !DeclSource( "damageFilter", name, text ) ) {
		gameLocal.Warning( "unknown damageFilter '%s'", name );
		return info;
	}
	idLexer src( text.c_str(), text.Length(), name, DECL_LEXER_FLAGS );
	idToken token, value;
	if ( !src.SkipUntilString( "{" ) ) {
		return info;
	}
	while ( src.ReadToken( &token ) && token != "}" ) {
		if ( token.Icmp( "type" ) != 0 || !src.ExpectTokenString( "{" ) ) {
			continue;
		}
		etqwDamageFilter_t& filter = info->types.Alloc();
		filter.damage = 0.0f;
		filter.percent = false;
		filter.noScale = false;
		while ( src.ReadToken( &token ) && token != "}" ) {
			if ( token.Icmp( "damage" ) == 0 ) {
				filter.damage = src.ParseFloat();
				if ( src.CheckTokenString( "%" ) ) {
					filter.percent = true;
				}
			} else if ( token.Icmp( "target" ) == 0 ) {
				src.ReadToken( &value );
				filter.target = value;
			} else if ( token.Icmp( "noScale" ) == 0 ) {
				filter.noScale = true;
			}
		}
	}
	return info;
}

static bool InCollection( const idEntity* ent, const char* name ) {
	const idKeyValue* kv = NULL;
	while ( ( kv = ent->spawnArgs.MatchPrefix( "collection", kv ) ) != NULL ) {
		if ( kv->GetValue().Icmp( name ) == 0 ) {
			return true;
		}
	}
	return false;
}

static idTypeInfo* TargetClass( const char* name ) {
	if ( idStr::Icmp( name, "sdTransport" ) == 0 || idStr::Icmp( name, "sdVehicle_RigidBody" ) == 0 ) {
		return idClass::GetClass( "etqwVehicle" );
	}
	if ( idStr::Icmp( name, "sdScriptEntity" ) == 0 ) {
		return idClass::GetClass( "etqwScriptEntity" );
	}
	return idClass::GetClass( name );
}

static bool TargetMatches( const char* name, const idEntity* ent ) {
	const etqwTargetInfo_t* info = FindTargetInfo( name );
	bool keep = false;
	for ( int i = 0; i < info->filters.Num(); i++ ) {
		const etqwTargetFilter_t& filter = info->filters[ i ];
		if ( filter.type == ETQW_TARGET_CLASS ) {
			idTypeInfo* type = TargetClass( filter.value );
			if ( type != NULL && ent->IsType( *type ) ) {
				keep = filter.include;
			}
		} else if ( filter.type == ETQW_TARGET_REFERENCE ) {
			keep = ( filter.include == TargetMatches( filter.value, ent ) );
		} else if ( InCollection( ent, filter.value ) ) {
			keep = filter.include;
		}
	}
	return keep;
}

const etqwDamage_t* Etqw_FindDamage( const char* name ) {
	if ( name == NULL || name[ 0 ] == '\0' ) {
		return NULL;
	}
	for ( int i = 0; i < damages.Num(); i++ ) {
		if ( damages[ i ]->name.Icmp( name ) == 0 ) {
			return damages[ i ];
		}
	}
	idStr text;
	if ( !DeclSource( "damageDef", name, text ) ) {
		return NULL;
	}
	etqwDamage_t* damage = new etqwDamage_t;
	damage->name = name;
	damage->radius = 0.0f;
	damage->push = 0.0f;
	damage->knockback = 0.0f;
	damage->noTrace = false;
	damage->noTeam = false;
	damage->noGod = false;
	damage->noArmor = false;
	damage->melee = false;
	damage->noPain = false;
	damage->noDirection = false;
	damage->recordHitStats = false;
	damage->noHeadshot = false;
	damages.Append( damage );
	idLexer src( text.c_str(), text.Length(), name, DECL_LEXER_FLAGS );
	idToken token, value;
	if ( src.SkipUntilString( "{" ) ) {
		while ( src.ReadToken( &token ) && token != "}" ) {
			if ( token == "{" ) {
				src.UnreadToken( &token );
				src.SkipBracedSection();
			} else if ( token.Icmp( "damage" ) == 0 ) {
				src.ReadToken( &value );
				damage->filter = value;
			} else if ( token.Icmp( "radius" ) == 0 ) {
				damage->radius = src.ParseFloat();
			} else if ( token.Icmp( "push" ) == 0 ) {
				damage->push = src.ParseFloat();
			} else if ( token.Icmp( "knockback" ) == 0 ) {
				damage->knockback = src.ParseFloat();
			} else if ( token.Icmp( "noTrace" ) == 0 ) {
				damage->noTrace = true;
			} else if ( token.Icmp( "noTeam" ) == 0 ) {
				damage->noTeam = true;
			} else if ( token.Icmp( "noGod" ) == 0 ) {
				damage->noGod = true;
			} else if ( token.Icmp( "noArmor" ) == 0 ) {
				damage->noArmor = true;
			} else if ( token.Icmp( "melee" ) == 0 ) {
				damage->melee = true;
			} else if ( token.Icmp( "noPain" ) == 0 ) {
				damage->noPain = true;
			} else if ( token.Icmp( "noDirection" ) == 0 ) {
				damage->noDirection = true;
			} else if ( token.Icmp( "record_hit_stats" ) == 0 ) {
				damage->recordHitStats = true;
			} else if ( token.Icmp( "noHeadShot" ) == 0 ) {
				damage->noHeadshot = true;
			}
		}
	}
	damage->playerDef = va( "etqwdamage/%s", name );
	idStr def = va( "entityDef %s {\n\t\"damage\"\t\"1\"\n\t\"knockback\"\t\"%g\"\n\t\"kickDir\"\t\"1 0 0\"\n\t\"attackerPushScale\"\t\"1\"\n\t\"selfDamageScale\"\t\"1\"\n%s%s%s%s}\n", damage->playerDef.c_str(), damage->knockback, damage->noGod ? "\t\"noGod\"\t\"1\"\n" : "", damage->noArmor ? "\t\"noArmor\"\t\"1\"\n" : "", damage->noPain ? "\t\"noPain\"\t\"1\"\n" : "", damage->noDirection ? "\t\"noDirection\"\t\"1\"\n" : "" );
	idDecl* decl = declManager->CreateNewDecl( DECL_ENTITYDEF, damage->playerDef, "def/etqwport_generated.def" );
	decl->SetText( def );
	decl->Invalidate();
	return damage;
}

const etqwDamage_t* Etqw_DamageByIndex( int index ) {
	declType_t type = declManager->GetDeclTypeFromName( "damageDef" );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		return NULL;
	}
	return Etqw_FindDamage( declManager->DeclByIndex( type, index, false )->GetName() );
}

float Etqw_DamageAmount( const etqwDamage_t* damage, const idEntity* ent, bool& noScale ) {
	noScale = false;
	if ( damage == NULL || damage->filter.IsEmpty() ) {
		return 0.0f;
	}
	const etqwFilterInfo_t* filter = FindFilterInfo( damage->filter );
	for ( int i = 0; i < filter->types.Num(); i++ ) {
		const etqwDamageFilter_t& type = filter->types[ i ];
		if ( type.target.IsEmpty() || !TargetMatches( type.target, ent ) ) {
			continue;
		}
		noScale = type.noScale;
		if ( type.percent ) {
			return type.damage * 0.01f * ent->spawnArgs.GetInt( "maxHealth", va( "%d", ent->spawnArgs.GetInt( "health" ) ) );
		}
		return type.damage;
	}
	return 0.0f;
}

static void CallScript( idEntity* ent, const char* name, etqwScript::sdScriptHelper& helper ) {
	etqwScript::idScriptObject* object = ent->GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction* func = object != NULL ? object->GetFunction( name ) : NULL;
	if ( func != NULL ) {
		object->CallNonBlockingScriptEvent( func, helper );
	}
}

static const etqwDamage_t* currentEntityDamage = NULL;

static etqwScript::idScriptObject* ScriptOf( idEntity* ent ) {
	return ent != NULL ? ent->GetEtqwScriptObject() : NULL;
}

static const etqwDamage_t* currentPlayerDamage = NULL;

static const float PLAYER_HEAD_BOX_SIZE = 6.0f;
static const float PLAYER_LOCATION_BLEND_DIST = 8.0f;

enum {
	ETQW_LOCATION_LEGS,
	ETQW_LOCATION_TORSO,
	ETQW_LOCATION_HEAD,
	ETQW_LOCATION_NECK,
	ETQW_LOCATION_COUNT
};

static const char* const playerLocationNames[ ETQW_LOCATION_COUNT ] = { "legs", "torso", "head", "neck" };

static float PlayerLocationScale( idPlayer* player, const trace_t& collision, const idVec3& dir ) {
	const idDeclEtqwGeneric* playerClass = Etqw_FindGenericDecl( "playerClass", player->spawnArgs.GetString( "etqw_class" ) );
	const idDict* modelData = playerClass != NULL ? playerClass->FindBlock( "modelData" ) : NULL;
	if ( modelData == NULL ) {
		return 1.0f;
	}
	idAnimator* animator = player->GetAnimator();
	const renderEntity_t* renderEntity = player->GetRenderEntity();
	idVec3 jointPos;
	idMat3 jointAxis;
	if ( animator->GetJointTransform( animator->GetJointHandle( modelData->GetString( "bone_head_model" ) ), gameLocal.time, jointPos, jointAxis ) ) {
		idVec3 headCenter = renderEntity->origin + ( jointPos + modelData->GetVector( "head_offset" ) * jointAxis ) * renderEntity->axis;
		idVec3 start = collision.c.point - dir * 256.0f;
		float distance;
		if ( idBounds( headCenter ).Expand( PLAYER_HEAD_BOX_SIZE ).RayIntersection( start, dir, distance ) ) {
			idVec3 hitDelta = start + dir * distance - collision.c.point;
			if ( hitDelta.ToVec2().LengthSqr() <= Square( pm_bboxwidth.GetFloat() ) && idMath::Fabs( hitDelta.z ) < pm_bboxwidth.GetFloat() * 0.5f ) {
				return player->spawnArgs.GetFloat( "loc_damage_area_damage_headbox", "2" );
			}
		}
	}
	idVec3 target = ( collision.c.point - renderEntity->origin ) * renderEntity->axis.Transpose();
	float distances[ ETQW_LOCATION_COUNT ] = { idMath::INFINITY, idMath::INFINITY, idMath::INFINITY, idMath::INFINITY };
	int numJoints = modelData->GetInt( "loc_damage_joint_num", "6" );
	for ( int i = 0; i < numJoints; i++ ) {
		if ( !animator->GetJointTransform( animator->GetJointHandle( modelData->GetString( va( "loc_damage_joint_%d", i ) ) ), gameLocal.time, jointPos, jointAxis ) ) {
			continue;
		}
		const char* areaName = modelData->GetString( va( "loc_damage_area_%d", i ) );
		for ( int j = 0; j < ETQW_LOCATION_COUNT; j++ ) {
			if ( idStr::Icmp( areaName, playerLocationNames[ j ] ) == 0 ) {
				distances[ j ] = Min( distances[ j ], ( target - jointPos ).Length() );
			}
		}
	}
	int best = 0;
	for ( int i = 1; i < ETQW_LOCATION_COUNT; i++ ) {
		if ( distances[ i ] < distances[ best ] ) {
			best = i;
		}
	}
	if ( distances[ best ] == idMath::INFINITY ) {
		return 1.0f;
	}
	int second = best == 0 ? 1 : 0;
	for ( int i = 0; i < ETQW_LOCATION_COUNT; i++ ) {
		if ( i != best && distances[ i ] < distances[ second ] ) {
			second = i;
		}
	}
	float bestScale = player->spawnArgs.GetFloat( va( "loc_damage_area_damage_%s", playerLocationNames[ best ] ), "1" );
	float diff = distances[ second ] - distances[ best ];
	if ( diff > PLAYER_LOCATION_BLEND_DIST ) {
		return bestScale;
	}
	float secondScale = player->spawnArgs.GetFloat( va( "loc_damage_area_damage_%s", playerLocationNames[ second ] ), "1" );
	float blend = ( PLAYER_LOCATION_BLEND_DIST - diff ) / PLAYER_LOCATION_BLEND_DIST;
	return bestScale + ( secondScale - bestScale ) * 0.5f * blend;
}

float Etqw_BulletRangeScale( const idDict& projectileDict, float fraction ) {
	float cutoff = projectileDict.GetFloat( "min_damage_percent", "100" ) * 0.01f;
	if ( cutoff <= 0.0f || cutoff >= 1.0f || fraction <= cutoff ) {
		return 1.0f;
	}
	return idMath::Cos( idMath::PI * ( fraction - cutoff ) / ( 2.0f * ( 1.0f - cutoff ) ) );
}

void Etqw_ApplyDamage( idEntity* ent, idEntity* inflictor, idEntity* attacker, const idVec3& dir, const etqwDamage_t* damage, float damageScale, const trace_t* collision ) {
	if ( ent == NULL || damage == NULL || !ent->fl.takedamage ) {
		return;
	}
	if ( inflictor == NULL ) {
		inflictor = gameLocal.entities[ ENTITYNUM_WORLD ];
	}
	if ( attacker == NULL ) {
		attacker = gameLocal.entities[ ENTITYNUM_WORLD ];
	}
	if ( attacker != ent && inflictor != ent && !damage->noTeam && !gameLocal.serverInfo.GetBool( "si_teamDamage" ) ) {
		etqwGameRules* rules = Etqw_GetRules();
		bool warmup = rules != NULL && rules->GetState() == etqwGameRules::GS_WARMUP;
		if ( !warmup && Etqw_EntityAllegiance( ent, inflictor ) == 0 ) {
			return;
		}
	}
	bool noScale;
	float amount = Etqw_DamageAmount( damage, ent, noScale );
	if ( !noScale ) {
		amount *= damageScale;
		if ( collision != NULL && !damage->noHeadshot && ent->IsType( idPlayer::Type ) ) {
			amount *= PlayerLocationScale( static_cast< idPlayer* >( ent ), *collision, dir );
		}
	}
	if ( amount < idMath::FLT_EPSILON ) {
		return;
	}
	if ( collision != NULL ) {
		Etqw_DamageVehicleParts( ent, attacker, amount, noScale, false, *collision );
	}
	if ( !noScale ) {
		amount *= Etqw_VehicleArmorScale( ent );
	}
	int location = collision != NULL ? CLIPMODEL_ID_TO_JOINT_HANDLE( collision->c.id ) : INVALID_JOINT;
	int oldHealth = ent->health;
	if ( ent->IsType( idPlayer::Type ) ) {
		const etqwDamage_t* oldDamage = currentPlayerDamage;
		currentPlayerDamage = damage;
		ent->Damage( inflictor, attacker, dir, damage->playerDef, amount, location );
		currentPlayerDamage = oldDamage;
	} else {
		const etqwDamage_t* oldDamage = currentEntityDamage;
		currentEntityDamage = damage;
		Etqw_ApplyDamageAmount( ent, inflictor, attacker, dir, amount, location );
		currentEntityDamage = oldDamage;
	}
	if ( damage->melee && ent->health < oldHealth && attacker->IsType( idPlayer::Type ) ) {
		Etqw_PlayerMeleeDamageDealt( static_cast< idPlayer* >( attacker ) );
	}
}

void Etqw_ApplyFatalDamage( idEntity* ent, idEntity* inflictor, idEntity* attacker, const idVec3& dir, const etqwDamage_t* damage ) {
	float amount = static_cast< float >( ent->health + 1000 );
	if ( damage == NULL || !ent->IsType( idPlayer::Type ) ) {
		Etqw_ApplyDamageAmount( ent, inflictor, attacker, dir, amount, INVALID_JOINT );
		return;
	}
	const etqwDamage_t* oldDamage = currentPlayerDamage;
	currentPlayerDamage = damage;
	ent->Damage( inflictor, attacker, dir, damage->playerDef, amount, INVALID_JOINT );
	currentPlayerDamage = oldDamage;
}

const char* Etqw_CurrentPlayerDamage( void ) {
	return currentPlayerDamage != NULL ? currentPlayerDamage->name.c_str() : "";
}

void Etqw_ApplyDamageAmount( idEntity* ent, idEntity* inflictor, idEntity* attacker, const idVec3& dir, float amount, int location ) {
	if ( inflictor == NULL ) {
		inflictor = gameLocal.entities[ ENTITYNUM_WORLD ];
	}
	if ( attacker == NULL ) {
		attacker = gameLocal.entities[ ENTITYNUM_WORLD ];
	}
	etqwVehicle* vehicle = ent->IsType( etqwVehicle::Type ) ? static_cast< etqwVehicle* >( ent ) : NULL;
	if ( vehicle != NULL ) {
		vehicle->lastDamageDir = dir;
		vehicle->lastDamageDir.Normalize();
	}
	etqwScript::idScriptObject* object = ent->GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction* preDamage = object != NULL ? object->GetFunction( "OnPreDamage" ) : NULL;
	if ( preDamage != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( ScriptOf( inflictor ) );
		helper.Push( ScriptOf( attacker ) );
		object->CallNonBlockingScriptEvent( preDamage, helper );
		if ( etqwScript::gameProgram->GetReturnedInteger() == 0 ) {
			return;
		}
	}
	int oldHealth = ent->health;
	int newHealth = oldHealth - static_cast< int >( amount );
	ent->health = Max( newHealth, -999 );
	Etqw_DamageStats( ent, inflictor, attacker, oldHealth, newHealth );
	if ( newHealth <= 0 ) {
		if ( oldHealth > 0 ) {
			etqwScript::sdScriptHelper helper;
			helper.Push( ScriptOf( inflictor ) );
			helper.Push( ScriptOf( attacker ) );
			helper.Push( amount );
			helper.Push( dir );
			helper.Push( static_cast< float >( location ) );
			if ( object != NULL ) {
				CallScript( ent, "OnKilled", helper );
			} else {
				ent->Killed( inflictor, attacker, static_cast< int >( amount ), dir, location );
			}
		}
	} else if ( object == NULL ) {
		ent->Pain( inflictor, attacker, static_cast< int >( amount ), dir, location );
	} else if ( vehicle != NULL && ( currentEntityDamage == NULL || !currentEntityDamage->noPain ) ) {
		vehicle->OnPain( static_cast< int >( amount ), dir, currentEntityDamage != NULL && currentEntityDamage->noDirection );
	}
	if ( object != NULL && oldHealth != ent->health ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( ScriptOf( attacker ) );
		helper.Push( static_cast< float >( oldHealth ) );
		helper.Push( static_cast< float >( ent->health ) );
		CallScript( ent, "OnPostDamage", helper );
	}
}

void Etqw_ClientHealthChanged( idEntity* ent, int oldHealth, int newHealth ) {
	if ( ent->GetEtqwScriptObject() == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper postHelper;
	postHelper.Push( static_cast< etqwScript::idScriptObject* >( NULL ) );
	postHelper.Push( static_cast< float >( oldHealth ) );
	postHelper.Push( static_cast< float >( newHealth ) );
	CallScript( ent, "OnPostDamage", postHelper );
	if ( newHealth >= oldHealth || oldHealth <= 0 ) {
		return;
	}
	if ( newHealth <= 0 ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( static_cast< etqwScript::idScriptObject* >( NULL ) );
		helper.Push( static_cast< etqwScript::idScriptObject* >( NULL ) );
		helper.Push( static_cast< float >( oldHealth - newHealth ) );
		helper.Push( vec3_origin );
		helper.Push( static_cast< float >( INVALID_JOINT ) );
		CallScript( ent, "OnKilled", helper );
		return;
	}
	if ( ent->IsType( etqwVehicle::Type ) ) {
		etqwVehicle* vehicle = static_cast< etqwVehicle* >( ent );
		vehicle->OnPain( oldHealth - newHealth, vehicle->lastDamageDir, false );
	}
}

static void RadiusPush( const idVec3& origin, float radius, const etqwDamage_t* damage, float pushScale, const idEntity* ignore ) {
	idEntity* entityList[ MAX_GENTITIES ];
	int num = gameLocal.clip.EntitiesTouchingBounds( idBounds( origin ).Expand( radius ), -1, entityList, MAX_GENTITIES );
	for ( int i = 0; i < num; i++ ) {
		idEntity* ent = entityList[ i ];
		if ( ent == ignore || ent->fl.noknockback || ent->IsType( idProjectile::Type ) ) {
			continue;
		}
		idVec3 center = ent->GetPhysics()->GetAbsBounds().GetCenter();
		modelTrace_t trace;
		if ( gameRenderWorld->FastWorldTrace( trace, origin, center ) ) {
			continue;
		}
		idVec3 dir = center - origin;
		float dist = dir.Normalize();
		if ( dist > radius ) {
			continue;
		}
		float scale = Square( 1.0f - dist / radius ) * pushScale;
		if ( ent->IsType( idPlayer::Type ) ) {
			if ( damage->knockback != 0.0f ) {
				idPhysics_Player* physics = static_cast< idPhysics_Player* >( ent->GetPhysics() );
				physics->SetLinearVelocity( physics->GetLinearVelocity() + dir * ( scale * g_knockback.GetFloat() * damage->knockback ) );
				physics->SetKnockBack( 100 );
			}
			continue;
		}
		scale *= damage->push * ent->spawnArgs.GetFloat( "push_scale", "1" );
		if ( scale < idMath::FLT_EPSILON ) {
			continue;
		}
		dir.z += 1.0f;
		ent->GetPhysics()->AddForce( 0, ( origin + center ) * 0.5f, dir * ( scale * ETQW_RETAIL_FRAME_MSEC / gameLocal.msec ) );
	}
}

void Etqw_RadiusDamage( const idVec3& origin, idEntity* inflictor, idEntity* attacker, idEntity* ignoreDamage, idEntity* ignorePush, const etqwDamage_t* damage, float dmgPower, float radiusScale ) {
	if ( damage == NULL || gameLocal.isClient ) {
		return;
	}
	float radius = Max( 1.0f, damage->radius * radiusScale );
	idBounds bounds = idBounds( origin ).Expand( radius );
	idEntity* entityList[ MAX_GENTITIES ];
	int num = gameLocal.clip.EntitiesTouchingBounds( bounds, -1, entityList, MAX_GENTITIES );
	idList< idBounds > entityBounds;
	entityBounds.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		entityBounds[ i ] = entityList[ i ]->GetPhysics()->GetAbsBounds();
	}
	for ( int pass = 0; pass < 2; pass++ ) {
		for ( int e = 0; e < num; e++ ) {
			idEntity* ent = entityList[ e ];
			if ( ent->IsType( idPlayer::Type ) != ( pass == 1 ) ) {
				continue;
			}
			if ( !ent->fl.takedamage || ent == ignoreDamage ) {
				continue;
			}
			const idBounds& abs = entityBounds[ e ];
			idVec3 v;
			for ( int i = 0; i < 3; i++ ) {
				if ( origin[ i ] < abs[ 0 ][ i ] ) {
					v[ i ] = abs[ 0 ][ i ] - origin[ i ];
				} else if ( origin[ i ] > abs[ 1 ][ i ] ) {
					v[ i ] = origin[ i ] - abs[ 1 ][ i ];
				} else {
					v[ i ] = 0.0f;
				}
			}
			float dist = v.Length();
			if ( dist >= radius ) {
				continue;
			}
			idVec3 damagePoint;
			if ( !damage->noTrace && !ent->CanDamage( origin, damagePoint ) ) {
				continue;
			}
			idVec3 dir = ent->GetPhysics()->GetOrigin() - ( inflictor != NULL ? inflictor->GetPhysics()->GetOrigin() : origin );
			dir.Normalize();
			Etqw_ApplyDamage( ent, inflictor, attacker, dir, damage, dmgPower * ( 1.0f - dist / radius ), NULL );
		}
	}
	RadiusPush( origin, radius, damage, dmgPower, ignorePush );
}

void Etqw_DamageStats( idEntity* victim, idEntity* inflictor, idEntity* attacker, int oldHealth, int newHealth ) {
	if ( gameLocal.isClient || victim == NULL || attacker == NULL || !attacker->IsType( idPlayer::Type ) ) {
		return;
	}
	if ( victim != attacker && victim != inflictor ) {
		if ( inflictor == NULL || !inflictor->spawnArgs.GetBool( "no_damage_feedback" ) ) {
			UI_HookDamageDealt( static_cast< idPlayer* >( attacker ), victim );
			static_cast< idPlayer* >( attacker )->SetLastHitTime( gameLocal.time );
		}
		if ( Etqw_EntityAllegiance( victim, inflictor ) != ETQW_TA_FRIEND && Etqw_EntityAllegiance( attacker, victim ) == ETQW_TA_ENEMY ) {
			int diff = oldHealth - Max( 0, newHealth );
			if ( diff > 0 ) {
				Etqw_IncreaseStat( "total_damage", attacker->entityNumber, static_cast< float >( diff ) );
			}
		}
	}
	if ( oldHealth <= 0 || newHealth > 0 || !victim->IsType( idPlayer::Type ) ) {
		return;
	}
	int allegiance = Etqw_EntityAllegiance( victim, attacker );
	if ( allegiance == ETQW_TA_ENEMY ) {
		Etqw_IncreaseStat( "total_deaths", victim->entityNumber, 1.0f );
		Etqw_IncreaseStat( "total_kills", attacker->entityNumber, 1.0f );
	} else if ( allegiance == ETQW_TA_FRIEND && victim != attacker ) {
		Etqw_IncreaseStat( "total_team_kills", attacker->entityNumber, 1.0f );
	}
}

bool Etqw_RecordsHitStats( const idDict& projectileDict, const idEntity* owner ) {
	if ( gameLocal.isClient || owner == NULL || !owner->IsType( idPlayer::Type ) ) {
		return false;
	}
	const etqwDamage_t* damage = Etqw_FindDamage( projectileDict.GetString( "dmg_damage" ) );
	return damage != NULL && damage->recordHitStats;
}

void Etqw_DamageShutdown( void ) {
	damages.DeleteContents( true );
	targetInfos.DeleteContents( true );
	filterInfos.DeleteContents( true );
}

const trace_t* Etqw_LoggedTrace( etqwScript::idScriptObject* object );

ETQW_OBJECT_EVENT( idEntity, applyDamage ) {
	Etqw_ApplyDamage( self, EventArgEntity( args, 0 ), EventArgEntity( args, 1 ), EventArgVector( args, 2 ), Etqw_DamageByIndex( EventArgInt( args, 3 ) ), EventArgFloat( args, 4 ), Etqw_LoggedTrace( etqwScript::EventArgObject( args, 5 ) ) );
}

ETQW_SYS_EVENT( applyRadiusDamage ) {
	Etqw_RadiusDamage( EventArgVector( args, 0 ), EventArgEntity( args, 1 ), EventArgEntity( args, 2 ), EventArgEntity( args, 3 ), EventArgEntity( args, 4 ), Etqw_DamageByIndex( EventArgInt( args, 5 ) ), EventArgFloat( args, 6 ), EventArgFloat( args, 7 ) );
}

bool Etqw_TargetFilterMatches( const char* name, const idEntity* ent ) {
	if ( name == NULL || name[ 0 ] == '\0' || FindTargetInfo( name ) == NULL ) {
		return true;
	}
	return TargetMatches( name, ent );
}
