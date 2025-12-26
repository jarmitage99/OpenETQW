#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "Game_local.h"
#include "Entity.h"
#include "Player.h"
#include "Weapon.h"

#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwMenus.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwClasses.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwRequirements.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgString;
using etqwScript::EventArgBool;
using etqwScript::EventArgEntity;

idCVar ui_postArmFindBestWeapon( "ui_postArmFindBestWeapon", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "if true, after arming players' best weapon will be selected" );

static const int ETQW_NUM_REPAIR_INDICATORS = 4;

idCVar g_damageIndicatorFadeTime( "g_damageIndicatorFadeTime", "2.0", CVAR_FLOAT | CVAR_GAME | CVAR_NOCHEAT, "number of seconds that a damage indicator stays visible" );
idCVar g_damageIndicatorWidth( "g_damageIndicatorWidth", "256", CVAR_FLOAT | CVAR_GAME | CVAR_NOCHEAT, "width of the damage indicators" );
idCVar g_damageIndicatorHeight( "g_damageIndicatorHeight", "128", CVAR_FLOAT | CVAR_GAME | CVAR_NOCHEAT, "height of the damage indicators" );
idCVar g_damageIndicatorColor( "g_damageIndicatorColor", "1 0 0", CVAR_GAME | CVAR_NOCHEAT, "color of the damage indicators" );
idCVar g_damageIndicatorAlphaScale( "g_damageIndicatorAlphaScale", "0.3", CVAR_FLOAT | CVAR_GAME | CVAR_NOCHEAT, "alpha of the damage indicators" );
idCVar g_repairIndicatorColor( "g_repairIndicatorColor", "0 1 0", CVAR_GAME | CVAR_NOCHEAT, "color of the repair indicators" );
idCVar g_repairIndicatorAlphaScale( "g_repairIndicatorAlphaScale", "0.3", CVAR_FLOAT | CVAR_GAME | CVAR_NOCHEAT, "alpha of the repair indicators" );

struct etqwPlayerEvents_t {
	float					armor;
	int						teamDamageDone;
	bool					carryingObjective;
	bool					noFallingDamage;
	bool					inhibitGuis;
	int						guiClipIndex;
	idStrList				ammoLimitNames;
	idList< int >			ammoLimitValues;
	etqwDamageEvent_t		damageEvents[ ETQW_MAX_DAMAGE_EVENTS ];
};

static etqwPlayerEvents_t	playerEvents[ MAX_CLIENTS ];

static etqwPlayerEvents_t& PlayerEvents( const idPlayer* player ) {
	return playerEvents[ idMath::ClampInt( 0, MAX_CLIENTS - 1, player->entityNumber ) ];
}

void Etqw_PlayerEventsReset( idPlayer* player ) {
	etqwPlayerEvents_t& state = PlayerEvents( player );
	state.armor = 0.0f;
	state.teamDamageDone = 0;
	state.carryingObjective = false;
	state.noFallingDamage = false;
	state.inhibitGuis = false;
	state.ammoLimitNames.Clear();
	state.ammoLimitValues.Clear();
	for ( int i = 0; i < ETQW_MAX_DAMAGE_EVENTS; i++ ) {
		state.damageEvents[ i ].hitTime = 0;
		state.damageEvents[ i ].hitAngle = 0.0f;
		state.damageEvents[ i ].hitDamage = 0.0f;
		state.damageEvents[ i ].updateDirection = false;
	}
}

bool Etqw_PlayerCarryingObjective( const idPlayer* player ) {
	return PlayerEvents( player ).carryingObjective;
}

bool Etqw_PlayerNoFallingDamage( const idPlayer* player ) {
	return PlayerEvents( player ).noFallingDamage;
}

static const char* AmmoName( int ammoType ) {
	declType_t type = declManager->GetDeclTypeFromName( "ammoDef" );
	if ( type == DECL_MAX_TYPES || ammoType < 0 || ammoType >= declManager->GetNumDecls( type ) ) {
		return NULL;
	}
	return declManager->DeclByIndex( type, ammoType, false )->GetName();
}

static int NumAmmoTypes( void ) {
	declType_t type = declManager->GetDeclTypeFromName( "ammoDef" );
	return type == DECL_MAX_TYPES ? 0 : declManager->GetNumDecls( type );
}

static int GetAmmo( const idPlayer* player, const char* name ) {
	return player->etqwAmmo.GetInt( name );
}

static const idDict& ClassAmmoLimits( const idDeclEtqwGeneric* playerClass ) {
	static idList< const idDeclEtqwGeneric* > classes;
	static idList< idDict* > limits;
	int index = classes.FindIndex( playerClass );
	if ( index >= 0 ) {
		return *limits[ index ];
	}
	classes.Append( playerClass );
	idDict* newLimits = new idDict;
	limits.Append( newLimits );
	idDict& dict = *newLimits;
	idStr text;
	text.Fill( ' ', playerClass->GetTextLength() + 1 );
	playerClass->GetText( &text[ 0 ] );
	idLexer src( text.c_str(), text.Length(), playerClass->GetName(), DECL_LEXER_FLAGS );
	idToken key, value;
	if ( src.SkipUntilString( "ammoLimits" ) && src.ExpectTokenString( "{" ) ) {
		while ( src.ReadToken( &key ) && key != "}" && src.ReadToken( &value ) ) {
			dict.Set( key, value );
		}
	}
	return dict;
}

static int GetMaxAmmo( const idPlayer* player, const char* name ) {
	const etqwPlayerEvents_t& state = PlayerEvents( player );
	int index = state.ammoLimitNames.FindIndex( name );
	if ( index >= 0 ) {
		return state.ammoLimitValues[ index ];
	}
	const idDeclEtqwGeneric* playerClass = Etqw_FindPlayerClass( player->spawnArgs.GetString( "etqw_class" ), player->spawnArgs.GetString( "etqw_team" ) );
	return playerClass != NULL ? ClassAmmoLimits( playerClass ).GetInt( name ) : 0;
}

int Etqw_PlayerMaxAmmo( const idPlayer* player, const char* name ) {
	return GetMaxAmmo( player, name );
}

static void SetAmmo( idPlayer* player, const char* name, int amount ) {
	player->etqwAmmo.SetInt( name, amount );
	idWeapon* weapon = player->weapon.GetEntity();
	if ( weapon != NULL ) {
		weapon->EtqwSetPoolAmmo( name, Max( 0, amount ) );
	}
}

ETQW_OBJECT_EVENT( idPlayer, getAmmo ) {
	const char* name = AmmoName( EventArgInt( args, 0 ) );
	sdProgram::ReturnInteger( name != NULL ? GetAmmo( self, name ) : 0 );
}

ETQW_OBJECT_EVENT( idPlayer, setAmmo ) {
	const char* name = AmmoName( EventArgInt( args, 0 ) );
	if ( name != NULL ) {
		SetAmmo( self, name, EventArgInt( args, 1 ) );
	}
}

ETQW_OBJECT_EVENT( idPlayer, getMaxAmmo ) {
	const char* name = AmmoName( EventArgInt( args, 0 ) );
	sdProgram::ReturnInteger( name != NULL ? GetMaxAmmo( self, name ) : 0 );
}

ETQW_OBJECT_EVENT( idPlayer, setMaxAmmo ) {
	const char* name = AmmoName( EventArgInt( args, 0 ) );
	if ( name != NULL ) {
		etqwPlayerEvents_t& state = PlayerEvents( self );
		int index = state.ammoLimitNames.FindIndex( name );
		if ( index < 0 ) {
			index = state.ammoLimitNames.Append( name );
			state.ammoLimitValues.Append( 0 );
		}
		state.ammoLimitValues[ index ] = EventArgInt( args, 1 );
	}
}

ETQW_OBJECT_EVENT( idPlayer, getAmmoFraction ) {
	if ( Etqw_FindPlayerClass( self->spawnArgs.GetString( "etqw_class" ), self->spawnArgs.GetString( "etqw_team" ) ) == NULL ) {
		sdProgram::ReturnFloat( 0.0f );
		return;
	}
	int ammoCount = 0;
	int max = 0;
	for ( int i = 0; i < NumAmmoTypes(); i++ ) {
		const char* name = AmmoName( i );
		ammoCount += GetAmmo( self, name );
		max += GetMaxAmmo( self, name );
	}
	sdProgram::ReturnFloat( max > 0 ? ammoCount / static_cast< float >( max ) : 0.0f );
}

bool Etqw_PlayerGivePackage( idPlayer* player, const char* package ) {
	if ( player->spectating ) {
		return false;
	}
	idDict ammo;
	int health;
	if ( !Etqw_GetPackageConsumables( package, player, ammo, health ) ) {
		return false;
	}
	bool given = false;
	for ( int i = 0; i < ammo.GetNumKeyVals(); i++ ) {
		const idKeyValue* kv = ammo.GetKeyVal( i );
		int maxAmmo = GetMaxAmmo( player, kv->GetKey() );
		int current = GetAmmo( player, kv->GetKey() );
		if ( current >= maxAmmo ) {
			continue;
		}
		SetAmmo( player, kv->GetKey(), Min( current + atoi( kv->GetValue() ), maxAmmo ) );
		given = true;
	}
	if ( health > 0 && player->health > 0 && player->health < player->inventory.maxHealth ) {
		player->health = Min( player->health + health, player->inventory.maxHealth );
		given = true;
	}
	return given;
}

ETQW_OBJECT_EVENT( idPlayer, givePackage ) {
	sdProgram::ReturnBoolean( Etqw_PlayerGivePackage( self, EventArgString( args, 0 ) ) );
}

static void CallItemPickupFunction( idEntity* item, idPlayer* player, const char* name ) {
	etqwScript::idScriptObject* object = item->GetEtqwScriptObject();
	if ( object == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( player->GetEtqwScriptObject() );
	object->CallNonBlockingScriptEvent( object->GetFunction( name ), helper );
}

bool Etqw_ItemGiveToPlayer( idEntity* item, idPlayer* player, const char* package ) {
	if ( player->spectating || player->health <= 0 || player->GetBindMaster() != NULL ) {
		return false;
	}
	if ( gameLocal.time < item->spawnArgs.GetInt( "etqw_pickup_time" ) && idStr::Cmp( item->spawnArgs.GetString( "etqw_owner" ), player->name ) == 0 ) {
		return false;
	}
	for ( const idKeyValue* kv = item->spawnArgs.MatchPrefix( "require_pickup" ); kv != NULL; kv = item->spawnArgs.MatchPrefix( "require_pickup", kv ) ) {
		if ( kv->GetValue().Length() > 0 && !Etqw_CheckRequirements( kv->GetValue(), player, item ) ) {
			return false;
		}
	}
	CallItemPickupFunction( item, player, "OnPrePickup" );
	return Etqw_PlayerGivePackage( player, package );
}

void Etqw_ItemOnPickup( idEntity* item, idPlayer* player ) {
	CallItemPickupFunction( item, player, "OnPickup" );
}

ETQW_OBJECT_EVENT( idPlayer, setArmor ) {
	PlayerEvents( self ).armor = idMath::ClampFloat( 0.0f, 1.0f, EventArgFloat( args, 0 ) );
}

ETQW_OBJECT_EVENT( idPlayer, getArmor ) {
	sdProgram::ReturnFloat( PlayerEvents( self ).armor );
}

ETQW_OBJECT_EVENT( idPlayer, unheal ) {
	if ( self->health <= 0 ) {
		sdProgram::ReturnInteger( 0 );
		return;
	}
	int take = Min( EventArgInt( args, 0 ), self->health - 1 );
	self->health -= take;
	sdProgram::ReturnInteger( take );
}

ETQW_OBJECT_EVENT( idPlayer, setCarryingObjective ) {
	PlayerEvents( self ).carryingObjective = EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( idPlayer, getTeamDamageDone ) {
	sdProgram::ReturnInteger( PlayerEvents( self ).teamDamageDone );
}

ETQW_OBJECT_EVENT( idPlayer, setTeamDamageDone ) {
	PlayerEvents( self ).teamDamageDone = Max( 0, EventArgInt( args, 0 ) );
}

ETQW_OBJECT_EVENT( idPlayer, getUserCmdAngles ) {
	sdProgram::ReturnVector( idVec3( SHORT2ANGLE( self->usercmd.angles[ 0 ] ), SHORT2ANGLE( self->usercmd.angles[ 1 ] ), SHORT2ANGLE( self->usercmd.angles[ 2 ] ) ) );
}

ETQW_OBJECT_EVENT( idPlayer, getCrosshairEndPos ) {
	sdProgram::ReturnVector( self->etqwCrosshairEndPos );
}

ETQW_OBJECT_EVENT( idPlayer, getPostArmFindBestWeapon ) {
	sdProgram::ReturnBoolean( !Etqw_IsBot( self->entityNumber ) && ui_postArmFindBestWeapon.GetBool() );
}

const etqwDamageEvent_t* Etqw_PlayerDamageEvents( idPlayer* player, int& count ) {
	count = ETQW_MAX_DAMAGE_EVENTS;
	return PlayerEvents( player ).damageEvents;
}

void Etqw_PlayerAddDamageEvent( idPlayer* player, int time, float angle, float damage, bool updateDirection ) {
	if ( idMath::Fabs( damage ) < idMath::FLT_EPSILON ) {
		return;
	}
	etqwDamageEvent_t* events = PlayerEvents( player ).damageEvents;
	int bestIndex = 0;
	int i = 0;
	int max = ETQW_MAX_DAMAGE_EVENTS - ETQW_NUM_REPAIR_INDICATORS;
	if ( damage <= 0 ) {
		bestIndex = max - ETQW_NUM_REPAIR_INDICATORS;
		i = bestIndex;
		max = ETQW_MAX_DAMAGE_EVENTS;
	}
	for ( ; i < max; i++ ) {
		if ( events[ i ].hitTime < events[ bestIndex ].hitTime ) {
			bestIndex = i;
		}
	}
	events[ bestIndex ].hitTime = time;
	events[ bestIndex ].hitAngle = angle;
	events[ bestIndex ].hitDamage = damage;
	events[ bestIndex ].updateDirection = updateDirection;
}

void Etqw_PlayerDamageFeedback( idPlayer* player, float damage, const idVec3& dir, bool noDirection ) {
	if ( player != gameLocal.GetLocalPlayer() ) {
		return;
	}
	if ( noDirection ) {
		Etqw_PlayerAddDamageEvent( player, gameLocal.time, 0.0f, damage, false );
		Etqw_PlayerAddDamageEvent( player, gameLocal.time, 90.0f, damage, false );
		Etqw_PlayerAddDamageEvent( player, gameLocal.time, 180.0f, damage, false );
		Etqw_PlayerAddDamageEvent( player, gameLocal.time, 270.0f, damage, false );
		return;
	}
	idVec3 from = -dir;
	from.Normalize();
	Etqw_PlayerAddDamageEvent( player, gameLocal.time, from.ToAngles().Normalize180().yaw, damage, true );
}

ETQW_OBJECT_EVENT( idPlayer, addDamageEvent ) {
	Etqw_PlayerAddDamageEvent( self, SEC2MS( EventArgInt( args, 0 ) ), EventArgFloat( args, 1 ), EventArgFloat( args, 2 ), EventArgBool( args, 3 ) );
}

ETQW_OBJECT_EVENT( idPlayer, disableFallingDamage ) {
	PlayerEvents( self ).noFallingDamage = EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( idPlayer, setGUIClipIndex ) {
	if ( self == gameLocal.GetLocalPlayer() ) {
		PlayerEvents( self ).guiClipIndex = EventArgInt( args, 0 );
	}
	UI_HookSetClipIndex( self, EventArgInt( args, 0 ) );
}

ETQW_OBJECT_EVENT( idPlayer, inhibitGuis ) {
	PlayerEvents( self ).inhibitGuis = EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( idPlayer, setProxyEntity ) {
	idEntity* proxy = EventArgEntity( args, 0 );
	idEntity* master = self->GetBindMaster();
	etqwVehicle* current = master != NULL && master->IsType( etqwVehicle::Type ) ? static_cast< etqwVehicle* >( master ) : NULL;
	if ( current == proxy ) {
		return;
	}
	if ( current != NULL ) {
		current->ExitPlayer( self, true );
	}
	if ( proxy == NULL ) {
		return;
	}
	if ( !proxy->IsType( etqwVehicle::Type ) || !static_cast< etqwVehicle* >( proxy )->EnterFromScript( self ) ) {
		gameLocal.Warning( "setProxyEntity: '%s' can't be used by '%s'", proxy->name.c_str(), self->name.c_str() );
	}
}

ETQW_SYS_EVENT( getContextEntity ) {
	sdProgram::ReturnEntity( UI_ContextEntity() );
}

ETQW_SYS_EVENT( getClimateSkin ) {
	const idDeclSkin* skin = Etqw_ClimateSkin( EventArgString( args, 0 ) );
	sdProgram::ReturnString( skin != NULL ? skin->GetName() : "" );
}

static bool playerHeadModels = false;

ETQW_SYS_EVENT( enablePlayerHeadModels ) {
	playerHeadModels = true;
}

ETQW_SYS_EVENT( disablePlayerHeadModels ) {
	playerHeadModels = false;
}

ETQW_SYS_EVENT( sendQuickChat ) {
	idEntity* sender = EventArgEntity( args, 0 );
	idEntity* recipient = EventArgEntity( args, 2 );
	if ( sender != NULL && !sender->IsType( idPlayer::Type ) ) {
		gameLocal.Warning( "idPlayer::Event_SendQuickChat sender is not a Player" );
		return;
	}
	if ( recipient != NULL && !recipient->IsType( idPlayer::Type ) ) {
		gameLocal.Warning( "idPlayer::Event_SendQuickChat recipient is not a Player" );
		return;
	}
	declType_t type = declManager->GetDeclTypeFromName( "quickChatDef" );
	int index = EventArgInt( args, 1 );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		return;
	}
	const idDeclEtqwGeneric* quickChat = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, index ) );
	Etqw_SendQuickChat( static_cast< idPlayer* >( sender ), quickChat, static_cast< idPlayer* >( recipient ), NULL );
}
