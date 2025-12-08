#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "Game_local.h"
#include "Entity.h"
#include "Player.h"
#include "physics/Physics_Player.h"

#include "etqw/EtqwRequirements.h"
#include "etqw/EtqwProficiency.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwClasses.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwPathing.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_ScriptObject.h"

using etqwScript::sdProgram;
using etqwScript::EventArgInt;
using etqwScript::EventArgFloat;
using etqwScript::EventArgVector;
using etqwScript::EventArgBool;
using etqwScript::EventArgEntity;

int Etqw_EntityAllegiance( const idEntity* self, const idEntity* other );

static const int RM_RADAR = 1;

struct etqwRadarLayer_t {
	idEntityPtr< idEntity >	owner;
	float					range;
	int						mask;
	bool					inUse;
	bool					jammer;
	float					maxAngle;
};

static idList< etqwRadarLayer_t >	radarLayers;

struct etqwRequirementCheck_t {
	idStr					type;
	idDict					parms;
};

static idHashIndex						checkHash;
static idList< idStr >					checkNames;
static idList< etqwRequirementCheck_t >	checks;

static const etqwRequirementCheck_t* FindCheck( const char* name ) {
	int key = checkHash.GenerateKey( name, false );
	for ( int i = checkHash.First( key ); i != -1; i = checkHash.Next( i ) ) {
		if ( !checkNames[ i ].Icmp( name ) ) {
			return &checks[ i ];
		}
	}
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "requirement", name );
	if ( decl == NULL ) {
		return NULL;
	}
	idStr text;
	text.Fill( ' ', decl->GetTextLength() + 1 );
	decl->GetText( &text[ 0 ] );
	idLexer src( text.c_str(), text.Length(), decl->GetName(), DECL_LEXER_FLAGS );
	etqwRequirementCheck_t check;
	idToken token;
	if ( !src.SkipUntilString( "{" ) || !src.ReadToken( &token ) ) {
		return NULL;
	}
	check.type = token;
	while ( src.ReadToken( &token ) && token != "}" ) {
		if ( !token.Icmp( "parms" ) && src.CheckTokenString( "{" ) ) {
			idToken key, value;
			while ( src.ReadToken( &key ) && key != "}" ) {
				if ( !src.ReadToken( &value ) ) {
					break;
				}
				check.parms.Set( key, value );
			}
		}
	}
	int index = checks.Append( check );
	checkNames.Append( name );
	checkHash.Add( key, index );
	return &checks[ index ];
}

static idPlayer* AsPlayer( idEntity* ent ) {
	return ent != NULL && ent->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( ent ) : NULL;
}

static etqwVehicle* PlayerVehicle( idPlayer* player ) {
	idEntity* master = player != NULL ? player->GetBindMaster() : NULL;
	return master != NULL && master->IsType( etqwVehicle::Type ) ? static_cast< etqwVehicle* >( master ) : NULL;
}

static bool HasAbility( idEntity* ent, const char* ability ) {
	idPlayer* player = AsPlayer( ent );
	if ( player == NULL ) {
		return false;
	}
	return Etqw_ClassHasAbility( Etqw_FindGenericDecl( "playerClass", player->spawnArgs.GetString( "etqw_class" ) ), ability );
}

static bool Compare( float value, const char* condition, float wanted ) {
	if ( !idStr::Icmp( condition, "==" ) ) {
		return value == wanted;
	}
	if ( !idStr::Icmp( condition, "!=" ) ) {
		return value != wanted;
	}
	if ( !idStr::Icmp( condition, ">" ) ) {
		return value > wanted;
	}
	if ( !idStr::Icmp( condition, "<" ) ) {
		return value < wanted;
	}
	if ( !idStr::Icmp( condition, ">=" ) ) {
		return value >= wanted;
	}
	if ( !idStr::Icmp( condition, "<=" ) ) {
		return value <= wanted;
	}
	return false;
}

static bool CheckProperty( const idDict& parms, idEntity* main, idEntity* other ) {
	if ( parms.GetBool( "use_other" ) ) {
		if ( other == NULL ) {
			return false;
		}
		idSwap( main, other );
	}
	if ( main == NULL ) {
		return false;
	}
	const char* property = parms.GetString( "property" );
	const char* subProperty = parms.GetString( "property_type" );
	float wanted = parms.GetFloat( "value" );
	const char* condition = parms.GetString( "condition", "==" );
	idPlayer* player = AsPlayer( main );
	float value = 0.0f;
	if ( !idStr::Icmp( property, "health" ) ) {
		value = main->health;
	} else if ( !idStr::Icmp( property, "range" ) ) {
		if ( other == NULL ) {
			return false;
		}
		value = ( main->GetPhysics()->GetOrigin() - other->GetPhysics()->GetOrigin() ).LengthSqr();
		wanted *= wanted;
	} else if ( !idStr::Icmp( property, "xp" ) ) {
		if ( player == NULL ) {
			return false;
		}
		value = Etqw_ProficiencyPoints( player->entityNumber, Etqw_ProficiencyTypeIndex( subProperty ) );
	} else if ( !idStr::Icmp( property, "total_xp" ) ) {
		if ( player == NULL ) {
			return false;
		}
		value = Etqw_ProficiencyXP( player->entityNumber );
	} else if ( !idStr::Icmp( property, "need_revive" ) ) {
		if ( player == NULL ) {
			return false;
		}
		value = player->IsEtqwDead() && !player->IsInLimbo() ? 1.0f : 0.0f;
	} else if ( !idStr::Icmp( property, "want_revive" ) ) {
		idPlayer* target = AsPlayer( other );
		if ( target == NULL ) {
			return false;
		}
		value = target->EtqwWantRespawn() ? 0.0f : 1.0f;
	} else if ( !idStr::Icmp( property, "same_entity" ) ) {
		value = main == other ? 1.0f : 0.0f;
	} else if ( !idStr::Icmp( property, "spectator" ) ) {
		if ( player == NULL ) {
			return false;
		}
		value = player->spectating ? 1.0f : 0.0f;
	} else if ( !idStr::Icmp( property, "prone" ) ) {
		if ( player == NULL ) {
			return false;
		}
		const idPhysics_Player* physics = static_cast< idPhysics_Player* >( player->GetPlayerPhysics() );
		value = physics->IsProne() || physics->GetProneChangeEndTime() > gameLocal.time ? 1.0f : 0.0f;
	} else if ( !idStr::Icmp( property, "crouch" ) ) {
		if ( player == NULL ) {
			return false;
		}
		value = static_cast< idPhysics_Player* >( player->GetPlayerPhysics() )->IsCrouching() ? 1.0f : 0.0f;
	} else if ( !idStr::Icmp( property, "need_repair" ) ) {
		int maxHealth = main->spawnArgs.GetInt( "maxHealth", main->spawnArgs.GetString( "health", "0" ) );
		value = maxHealth > 0 && main->health < maxHealth ? 1.0f : 0.0f;
	} else if ( !idStr::Icmp( property, "proficiency" ) ) {
		if ( player == NULL ) {
			return false;
		}
		value = Etqw_ProficiencyLevel( player->entityNumber, Etqw_ProficiencyTypeIndex( subProperty ) );
	} else if ( !idStr::Icmp( property, "spawn_proficiency" ) ) {
		if ( player == NULL ) {
			return false;
		}
		value = Etqw_ProficiencySpawnLevel( player->entityNumber, Etqw_ProficiencyTypeIndex( subProperty ) );
	} else if ( !idStr::Icmp( property, "driver" ) ) {
		idPlayer* passenger = AsPlayer( other );
		etqwVehicle* vehicle = PlayerVehicle( player );
		if ( player == NULL || passenger == NULL ) {
			return false;
		}
		value = vehicle != NULL && vehicle == PlayerVehicle( passenger ) && vehicle->GetDriver() == player ? 1.0f : 0.0f;
	} else if ( !idStr::Icmp( property, "disguised" ) ) {
		if ( player == NULL ) {
			return false;
		}
		value = 0.0f;
	} else if ( !idStr::Icmp( property, "vehicle_full" ) ) {
		etqwVehicle* vehicle = PlayerVehicle( player );
		if ( player == NULL ) {
			return false;
		}
		value = vehicle != NULL && vehicle->GetDriver() != NULL ? 1.0f : 0.0f;
	} else if ( !idStr::Icmp( property, "in_vehicle" ) ) {
		idPlayer* target = !idStr::Icmp( subProperty, "local_player" ) ? gameLocal.GetLocalPlayer() : player;
		if ( target == NULL ) {
			return false;
		}
		value = PlayerVehicle( target ) != NULL ? 1.0f : 0.0f;
	} else if ( !idStr::Icmp( property, "same_fireteam" ) ) {
		value = 0.0f;
	} else {
		return false;
	}
	return Compare( value, condition, wanted );
}

static bool LayersCover( etqwTeamInfo* team, const idVec3& point, int mask, bool jammer ) {
	if ( team == NULL ) {
		return false;
	}
	for ( int i = 0; i < radarLayers.Num(); i++ ) {
		const etqwRadarLayer_t& layer = radarLayers[ i ];
		idEntity* owner = layer.owner.GetEntity();
		if ( !layer.inUse || layer.jammer != jammer || owner == NULL || owner->etqwGameTeam != team || ( layer.mask & mask ) == 0 ) {
			continue;
		}
		idVec2 delta( point.x - owner->GetPhysics()->GetOrigin().x, point.y - owner->GetPhysics()->GetOrigin().y );
		if ( delta.LengthSqr() > layer.range * layer.range ) {
			continue;
		}
		if ( layer.maxAngle < idMath::PI ) {
			delta.NormalizeFast();
			idVec2 direction = owner->GetPhysics()->GetAxis()[ 0 ].ToVec2();
			if ( idMath::ACos( delta * direction ) > layer.maxAngle ) {
				continue;
			}
		}
		const idVec3& layerOrigin = owner->GetPhysics()->GetOrigin();
		return Etqw_WorldPlayZoneIndex( idVec3( layerOrigin.x, layerOrigin.y, 0.0f ) ) == Etqw_WorldPlayZoneIndex( point );
	}
	return false;
}

bool Etqw_RadarCovers( etqwTeamInfo* team, const idVec3& point, int mask ) {
	return LayersCover( team, point, mask, false );
}

bool Etqw_JammerCovers( etqwTeamInfo* team, const idVec3& point, int mask ) {
	return LayersCover( team, point, mask, true );
}

bool Etqw_IsSpotted( idEntity* ent ) {
	if ( ent == NULL || ent->etqwGameTeam == NULL ) {
		return false;
	}
	if ( ent->spawnArgs.GetBool( "etqw_spotted" ) ) {
		return true;
	}
	if ( Etqw_JammerCovers( ent->etqwGameTeam, ent->GetPhysics()->GetOrigin(), RM_RADAR ) ) {
		return false;
	}
	for ( int i = 0; i < radarLayers.Num(); i++ ) {
		const etqwRadarLayer_t& layer = radarLayers[ i ];
		idEntity* owner = layer.owner.GetEntity();
		if ( layer.inUse && owner != NULL && owner->etqwGameTeam != NULL && owner->etqwGameTeam != ent->etqwGameTeam && Etqw_RadarCovers( owner->etqwGameTeam, ent->GetPhysics()->GetOrigin(), RM_RADAR ) ) {
			return true;
		}
	}
	return false;
}

static bool CheckRequirement( const char* name, idEntity* main, idEntity* other ) {
	const etqwRequirementCheck_t* check = FindCheck( name );
	if ( check == NULL || main == NULL ) {
		return false;
	}
	const char* value = check->parms.GetString( "value" );
	if ( !check->type.Icmp( "allegiance" ) ) {
		if ( other == NULL ) {
			return false;
		}
		int wanted = !idStr::Icmp( value, "friend" ) ? 0 : ( !idStr::Icmp( value, "enemy" ) ? 2 : 1 );
		return Etqw_EntityAllegiance( main, other ) == wanted;
	}
	if ( !check->type.Icmp( "team" ) ) {
		if ( main->etqwGameTeam == NULL ) {
			return !idStr::Icmp( value, "none" );
		}
		return !idStr::Icmp( main->etqwGameTeam->GetLookupName(), value );
	}
	if ( !check->type.Icmp( "ability" ) ) {
		return HasAbility( main, value );
	}
	if ( !check->type.Icmp( "ability_other" ) ) {
		return HasAbility( other, value );
	}
	if ( !check->type.Icmp( "property" ) ) {
		return CheckProperty( check->parms, main, other );
	}
	if ( !check->type.Icmp( "radar" ) ) {
		return other != NULL && Etqw_RadarCovers( main->etqwGameTeam, other->GetPhysics()->GetOrigin(), RM_RADAR );
	}
	if ( !check->type.Icmp( "radar_other" ) ) {
		return other != NULL && Etqw_RadarCovers( other->etqwGameTeam, main->GetPhysics()->GetOrigin(), RM_RADAR );
	}
	if ( !check->type.Icmp( "entity_bin" ) ) {
		idPlayer* player = AsPlayer( main );
		const char* typeName = check->parms.GetString( "type" );
		if ( player == NULL ) {
			return false;
		}
		for ( int i = 0; i < player->etqwEntityBin.Num(); i++ ) {
			idEntity* ent = player->etqwEntityBin[ i ].GetEntity();
			if ( ent != NULL && !idStr::Icmp( ent->spawnArgs.GetString( "classname" ), typeName ) ) {
				return true;
			}
		}
		return false;
	}
	return false;
}

struct etqwRequirementCursor_t {
	const idStrList*	tokens;
	int					index;

	bool				Read( idStr& token ) {
		if ( index >= tokens->Num() ) {
			return false;
		}
		token = ( *tokens )[ index++ ];
		return true;
	}
	bool				Check( const char* text ) {
		if ( index < tokens->Num() && ( *tokens )[ index ] == text ) {
			index++;
			return true;
		}
		return false;
	}
};

static idHashTable< idStrList >	requirementTokens;

static bool EvalOr( etqwRequirementCursor_t& src, idEntity* main, idEntity* other );

static bool EvalTerm( etqwRequirementCursor_t& src, idEntity* main, idEntity* other ) {
	idStr token;
	if ( !src.Read( token ) ) {
		return false;
	}
	bool value;
	if ( token == "(" ) {
		value = EvalOr( src, main, other );
		src.Check( ")" );
	} else if ( token == "!" ) {
		value = !EvalTerm( src, main, other );
	} else if ( !token.Icmp( "true" ) ) {
		value = true;
	} else if ( !token.Icmp( "false" ) ) {
		value = false;
	} else {
		value = CheckRequirement( token, main, other );
	}
	bool equal = src.Check( "==" );
	if ( equal || src.Check( "!=" ) ) {
		idStr wanted;
		src.Read( wanted );
		bool target = !wanted.Icmp( "true" ) || !wanted.Icmp( "1" );
		return equal ? value == target : value != target;
	}
	return value;
}

static bool EvalAnd( etqwRequirementCursor_t& src, idEntity* main, idEntity* other ) {
	bool value = EvalTerm( src, main, other );
	while ( src.Check( "&&" ) ) {
		bool next = EvalTerm( src, main, other );
		value = value && next;
	}
	return value;
}

static bool EvalOr( etqwRequirementCursor_t& src, idEntity* main, idEntity* other ) {
	bool value = EvalAnd( src, main, other );
	while ( src.Check( "||" ) ) {
		bool next = EvalAnd( src, main, other );
		value = value || next;
	}
	return value;
}

static const idStrList* RequirementTokens( const char* expression ) {
	idStrList* tokens;
	if ( requirementTokens.Get( expression, &tokens ) ) {
		return tokens;
	}
	idStrList list;
	idLexer src( expression, idStr::Length( expression ), "requirement", LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_ALLOWPATHNAMES );
	idToken token;
	while ( src.ReadToken( &token ) ) {
		list.Append( token );
	}
	requirementTokens.Set( expression, list );
	requirementTokens.Get( expression, &tokens );
	return tokens;
}

bool Etqw_CheckRequirements( const char* expression, idEntity* main, idEntity* other ) {
	if ( expression == NULL || expression[ 0 ] == '\0' ) {
		return true;
	}
	etqwRequirementCursor_t src;
	src.tokens = RequirementTokens( expression );
	src.index = 0;
	return EvalOr( src, main, other );
}

static int AllocLayer( idEntity* self, bool jammer ) {
	etqwRadarLayer_t layer;
	layer.inUse = true;
	layer.owner = self;
	layer.range = 0.0f;
	layer.mask = 0;
	layer.jammer = jammer;
	layer.maxAngle = idMath::PI;
	for ( int i = 0; i < radarLayers.Num(); i++ ) {
		if ( !radarLayers[ i ].inUse ) {
			radarLayers[ i ] = layer;
			return i;
		}
	}
	return radarLayers.Append( layer );
}

ETQW_OBJECT_EVENT( idEntity, allocRadarLayer ) {
	sdProgram::ReturnInteger( AllocLayer( self, false ) );
}

ETQW_OBJECT_EVENT( idEntity, allocJammerLayer ) {
	if ( self->etqwGameTeam == NULL ) {
		sdProgram::ReturnInteger( -1 );
		return;
	}
	sdProgram::ReturnInteger( AllocLayer( self, true ) );
}

static etqwRadarLayer_t* Layer( idEntity* self, const intptr_t* args ) {
	int index = EventArgInt( args, 0 );
	if ( index < 0 || index >= radarLayers.Num() || !radarLayers[ index ].inUse || radarLayers[ index ].owner.GetEntity() != self ) {
		return NULL;
	}
	return &radarLayers[ index ];
}

ETQW_OBJECT_EVENT( idEntity, radarSetLayerRange ) {
	etqwRadarLayer_t* layer = Layer( self, args );
	if ( layer != NULL ) {
		layer->range = EventArgFloat( args, 1 );
	}
}

ETQW_OBJECT_EVENT( idEntity, radarSetLayerMaxAngle ) {
	etqwRadarLayer_t* layer = Layer( self, args );
	if ( layer != NULL ) {
		layer->maxAngle = DEG2RAD( EventArgFloat( args, 1 ) * 0.5f );
	}
}

ETQW_OBJECT_EVENT( idEntity, pointInRadar ) {
	etqwTeamInfo* team = self->etqwGameTeam;
	if ( team == NULL ) {
		sdProgram::ReturnBoolean( false );
		return;
	}
	const idVec3& point = EventArgVector( args, 0 );
	int mask = EventArgInt( args, 1 );
	if ( !EventArgBool( args, 2 ) ) {
		for ( int i = 0; i < radarLayers.Num(); i++ ) {
			idEntity* owner = radarLayers[ i ].owner.GetEntity();
			if ( radarLayers[ i ].inUse && radarLayers[ i ].jammer && owner != NULL && owner->etqwGameTeam != NULL && owner->etqwGameTeam != team && Etqw_JammerCovers( owner->etqwGameTeam, point, mask ) ) {
				sdProgram::ReturnBoolean( false );
				return;
			}
		}
	}
	sdProgram::ReturnBoolean( Etqw_RadarCovers( team, point, mask ) );
}

ETQW_OBJECT_EVENT( idEntity, setSpotted ) {
	if ( self->spawnArgs.GetBool( "etqw_spotted" ) ) {
		return;
	}
	self->spawnArgs.SetBool( "etqw_spotted", true );
	etqwScript::idScriptObject* object = self->GetEtqwScriptObject();
	idEntity* spotter = EventArgEntity( args, 0 );
	if ( object != NULL ) {
		etqwScript::sdScriptHelper h;
		h.Push( spotter != NULL ? spotter->GetEtqwScriptObject() : NULL );
		object->CallNonBlockingScriptEvent( object->GetFunction( "OnSpotted" ), h );
	}
}

ETQW_OBJECT_EVENT( idEntity, radarSetLayerMask ) {
	etqwRadarLayer_t* layer = Layer( self, args );
	if ( layer != NULL ) {
		layer->mask = EventArgInt( args, 1 );
	}
}

ETQW_OBJECT_EVENT( idEntity, freeLayers ) {
	for ( int i = 0; i < radarLayers.Num(); i++ ) {
		if ( radarLayers[ i ].inUse && radarLayers[ i ].owner.GetEntity() == self ) {
			radarLayers[ i ].inUse = false;
			radarLayers[ i ].owner = NULL;
		}
	}
}

ETQW_OBJECT_EVENT( idEntity, isSpotted ) {
	sdProgram::ReturnFloat( Etqw_IsSpotted( self ) ? 1.0f : 0.0f );
}

void Etqw_RequirementsMapShutdown( void ) {
	radarLayers.Clear();
	checkHash.Clear();
	checkNames.Clear();
	checks.Clear();
}
