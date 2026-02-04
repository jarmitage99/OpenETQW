#include "sys/platform.h"
#include "framework/DeclEntityDef.h"
#include "Player.h"
#include "Projectile.h"
#include "Game_local.h"
#include "Item.h"
#include "gamesys/SysCvar.h"
#include "Weapon.h"
#include "physics/Physics_Player.h"
#include "bse/BSE.h"

#include "etqw/EtqwScript.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwDamage.h"
#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_Program.h"
#include "etqw/script/Script_Thread.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgString;
using etqwScript::EventArgVector;
using etqwScript::EventArgBool;

idCVar g_etqwScriptWeapons( "g_etqwScriptWeapons", "1", CVAR_GAME | CVAR_INTEGER, "run the ETQW weapon scripts (weapon_scriptobject): 0 never, 1 for grenades, tools and items, 2 for every weapon; the others use the native weapon logic" );

static const char* scriptFlagNames[] = { "WEAPON_ATTACK", "WEAPON_ALTFIRE", "WEAPON_MODESWITCH", "WEAPON_RELOAD", "WEAPON_RAISEWEAPON", "WEAPON_LOWERWEAPON", "WEAPON_HIDE", NULL };
static const int ETQW_NUM_WEAPON_FLAGS = 7;

struct etqwWeaponScript_s {
	etqwScript::idScriptObject*		object;
	etqwScript::sdProgramThread*	thread;
	idStr							state;
	idStr							idealState;
	etqwScript::idScriptBool		flags[ ETQW_NUM_WEAPON_FLAGS ];
	idEntityPtr< idEntity >			projectile;
};

static int FlagIndex( const char* name ) {
	for ( int i = 0; scriptFlagNames[ i ] != NULL; i++ ) {
		if ( idStr::Cmp( scriptFlagNames[ i ], name ) == 0 ) {
			return i;
		}
	}
	return -1;
}

static void AllocDefaultObject( idEntity* ent ) {
	const etqwScript::sdProgram::sdTypeInfo* type = etqwScript::gameProgram->FindTypeInfo( "default" );
	if ( type == NULL ) {
		return;
	}
	ent->etqwScriptObject = etqwScript::gameProgram->AllocScriptObject( ent, type );
	ent->etqwScriptObject->ClearObject();
}

bool idWeapon::EtqwScriptInit( void ) {
	if ( etqwScript::gameProgram == NULL || g_etqwScriptWeapons.GetInteger() <= 0 || owner == NULL ) {
		return false;
	}
	const idDeclEtqwGeneric* slot = Etqw_FindGenericDecl( "invSlotDef", spawnArgs.GetString( "etqw_item_slot" ) );
	int bank = slot != NULL ? slot->dict.GetInt( "bank" ) : 0;
	bool isGun = bank >= 1 && bank <= 4;
	const char* typeName = spawnArgs.GetString( "weapon_scriptobject" );
	bool scriptOnly = idStr::Icmp( typeName, "weapon_dummy" ) == 0;
	bool isGrenade = idStr::Icmp( typeName, "weapon_grenade" ) == 0;
	if ( isGun && !scriptOnly && !isGrenade && g_etqwScriptWeapons.GetInteger() < 2 ) {
		return false;
	}
	const etqwScript::sdProgram::sdTypeInfo* type = etqwScript::gameProgram->FindTypeInfo( typeName );
	if ( type == NULL ) {
		return false;
	}
	if ( etqwScriptObject != NULL ) {
		etqwScript::gameProgram->FreeScriptObject( etqwScriptObject );
	}
	etqwGameTeam = owner->etqwGameTeam;
	etqwScript = new etqwWeaponScript_s;
	etqwScript->object = etqwScript::gameProgram->AllocScriptObject( this, type );
	etqwScriptObject = etqwScript->object;
	etqwScript->object->ClearObject();
	for ( int i = 0; i < ETQW_NUM_WEAPON_FLAGS; i++ ) {
		etqwScript->flags[ i ].LinkTo( *etqwScript->object, scriptFlagNames[ i ], true );
	}
	etqwScript->thread = etqwScript::gameProgram->CreateThread();
	etqwScript->thread->SetName( va( "weapon_%s", typeName ) );
	etqwScript->thread->ManualDelete();
	static_cast< etqwScript::idThread* >( etqwScript->thread )->ManualControl();

	etqwScript::sdScriptHelper h1, h2;
	etqwScript->object->CallNonBlockingScriptEvent( etqwScript->object->GetSyncFunc(), h1 );
	etqwScript->object->CallNonBlockingScriptEvent( etqwScript->object->GetPreConstructor(), h2 );
	const etqwScript::sdProgram::sdFunction* constructor = etqwScript->object->GetConstructor();
	if ( constructor != NULL ) {
		etqwScript->thread->CallFunction( etqwScript->object, constructor );
		etqwScript->thread->Execute();
	}
	return true;
}

void idWeapon::EtqwScriptCleanup( void ) {
	if ( etqwScript == NULL ) {
		return;
	}
	if ( etqwScript::gameProgram != NULL ) {
		etqwScript::sdScriptHelper h1, h2;
		const etqwScript::sdProgram::sdFunction* cleanup = etqwScript->object->GetFunction( "Cleanup" );
		if ( cleanup != NULL ) {
			etqwScript->object->CallNonBlockingScriptEvent( cleanup, h1 );
		}
		etqwScript->thread->EndThread();
		etqwScript->object->CallNonBlockingScriptEvent( etqwScript->object->GetDestructor(), h2 );
		etqwScript::gameProgram->FreeThread( etqwScript->thread );
		etqwScript::gameProgram->FreeScriptObject( etqwScript->object );
		etqwScriptObject = NULL;
		AllocDefaultObject( this );
	}
	idEntity* projectile = etqwScript->projectile.GetEntity();
	if ( projectile != NULL ) {
		projectile->PostEventMS( &EV_Remove, 0 );
	}
	delete etqwScript;
	etqwScript = NULL;
}

void idWeapon::EtqwScriptOwnerDied( void ) {
	if ( etqwScript == NULL ) {
		return;
	}
	const etqwScript::sdProgram::sdFunction* ownerDied = etqwScript->object->GetFunction( "OwnerDied" );
	if ( ownerDied != NULL ) {
		etqwScript::sdScriptHelper helper;
		etqwScript->object->CallNonBlockingScriptEvent( ownerDied, helper );
	}
}

void idWeapon::EtqwScriptSetFlag( const char* name, bool value ) {
	if ( etqwScript == NULL ) {
		return;
	}
	int index = FlagIndex( name );
	if ( index >= 0 ) {
		etqwScript->flags[ index ] = value ? 1 : 0;
	}
}

static void EnterIdealState( etqwWeaponScript_s* script ) {
	const etqwScript::sdProgram::sdFunction* func = script->object->GetFunction( script->idealState );
	if ( func == NULL ) {
		gameLocal.Error( "Can't find function '%s' in object '%s'", script->idealState.c_str(), script->object->GetTypeName() );
	}
	script->thread->CallFunction( script->object, func );
	script->state = script->idealState;
	script->idealState = "";
}

void idWeapon::EtqwScriptUpdate( void ) {
	if ( etqwScript == NULL ) {
		return;
	}
	etqwGameTeam = owner != NULL ? owner->etqwGameTeam : NULL;
	EtqwScriptSetFlag( "WEAPON_HIDE", hide );
	EtqwScriptSetFlag( "WEAPON_ALTFIRE", owner != NULL && ( owner->usercmd.buttons & BUTTON_ZOOM ) != 0 );
	if ( etqwScript->idealState.Length() ) {
		EnterIdealState( etqwScript );
	}
	int count = 10;
	while ( ( etqwScript->thread->Execute() || etqwScript->idealState.Length() ) && count-- ) {
		if ( !etqwScript->idealState.Length() ) {
			etqwScript->state = "";
			break;
		}
		EnterIdealState( etqwScript );
	}
	if ( etqwScript != NULL ) {
		EtqwScriptSetFlag( "WEAPON_RELOAD", false );
	}
}

void idWeapon::EtqwScriptSetIdealState( const char* stateName, int blendFrames ) {
	if ( etqwScript == NULL ) {
		return;
	}
	if ( etqwScript->object->GetFunction( stateName ) == NULL ) {
		gameLocal.Error( "Can't find function '%s' in object '%s'", stateName, etqwScript->object->GetTypeName() );
	}
	etqwScript->idealState = stateName;
	animBlendFrames = blendFrames;
	etqwScript->thread->DoneProcessing();
}

void idWeapon::EtqwScriptSetStatus( int newStatus ) {
	status = static_cast< weaponStatus_t >( newStatus );
	if ( newStatus == WP_READY ) {
		EtqwScriptSetFlag( "WEAPON_RAISEWEAPON", false );
	} else if ( newStatus == WP_HOLSTERED ) {
		EtqwScriptSetFlag( "WEAPON_LOWERWEAPON", false );
	} else if ( newStatus == WP_RISING ) {
		EtqwScriptSetFlag( "WEAPON_LOWERWEAPON", false );
		owner->WeaponRisingCallback();
	} else if ( newStatus == WP_LOWERING ) {
		EtqwScriptSetFlag( "WEAPON_RAISEWEAPON", false );
		owner->WeaponLoweringCallback();
	}
}

float idWeapon::EtqwScriptPlayAnim( int channel, const char* name, bool cycle ) {
	int anim = animator.GetAnim( name );
	if ( anim == 0 ) {
		animator.Clear( channel, gameLocal.time, FRAME2MS( animBlendFrames ) );
		animDoneTime = 0;
	} else {
		if ( cycle ) {
			animator.CycleAnim( channel, anim, gameLocal.time, FRAME2MS( animBlendFrames ) );
		} else {
			animator.PlayAnim( channel, anim, gameLocal.time, FRAME2MS( animBlendFrames ) );
		}
		animDoneTime = animator.CurrentAnim( channel )->GetEndTime();
		idEntity* world = worldModel.GetEntity();
		if ( world != NULL && world->GetAnimator() != NULL ) {
			int worldAnim = world->GetAnimator()->GetAnim( name );
			if ( worldAnim != 0 ) {
				if ( cycle ) {
					world->GetAnimator()->CycleAnim( channel, worldAnim, gameLocal.time, FRAME2MS( animBlendFrames ) );
				} else {
					world->GetAnimator()->PlayAnim( channel, worldAnim, gameLocal.time, FRAME2MS( animBlendFrames ) );
				}
			}
		}
	}
	animBlendFrames = 0;
	return 0.0f;
}

bool idWeapon::EtqwScriptAnimDone( int blendFrames ) const {
	return animDoneTime - FRAME2MS( blendFrames ) <= gameLocal.time;
}

void idWeapon::EtqwScriptAddToClip( int amount ) {
	if ( clipSize <= 0 ) {
		return;
	}
	int clip = Min( ammoClip + amount, clipSize );
	int available = AmmoAvailable();
	if ( available >= 0 ) {
		clip = Min( clip, available );
	}
	ammoClip = clip;
	if ( etqwReserve >= 0 ) {
		etqwReserve = Max( 0, available - ammoClip );
	}
}

int idWeapon::EtqwScriptAmmoAvailable( void ) const {
	if ( ammoRequired <= 0 ) {
		return -1;
	}
	int available = AmmoAvailable();
	if ( available < 0 ) {
		return -1;
	}
	return Max( 0, available / ammoRequired );
}

void idWeapon::EtqwScriptUseAmmo( int amount ) {
	if ( clipSize > 0 ) {
		ammoClip = Max( 0, ammoClip - amount );
	} else if ( etqwReserve > 0 ) {
		etqwReserve = Max( 0, etqwReserve - amount );
	}
}

void idWeapon::EtqwScriptTracer( const idVec3& end ) {
	const char* tracer = spawnArgs.GetString( "fx_tracer" );
	if ( tracer[ 0 ] == '\0' ) {
		return;
	}
	idVec3 origin;
	idMat3 axis;
	EtqwMuzzle( origin, axis );
	idVec3 dir = end - origin;
	dir.Normalize();
	etqwLastTracer = gameLocal.PlayEffect( tracer, origin, dir.ToMat3(), false, &end );
}

void idWeapon::EtqwSetPoolAmmo( const char* pool, int total ) {
	if ( etqwReserve < 0 || idStr::Icmp( spawnArgs.GetString( "etqw_ammo_type" ), pool ) != 0 ) {
		return;
	}
	if ( clipSize > 0 ) {
		ammoClip = Min( ammoClip, total );
		etqwReserve = total - ammoClip;
	} else {
		etqwReserve = total;
	}
}

void idWeapon::EtqwScriptLaunchProjectiles( int numProjectiles, float spread, float fuseOffset, float launchPower, float dmgPower ) {
	if ( !projectileDict.GetNumKeyVals() ) {
		return;
	}
	bool isBullet = projectileDict.GetBool( "is_bullet" ) || !projectileDict.GetString( "model" )[ 0 ];
	float spreadRad = DEG2RAD( spread );
	for ( int i = 0; i < numProjectiles; i++ ) {
		float ang = idMath::Sin( spreadRad * gameLocal.random.RandomFloat() );
		float spin = DEG2RAD( 360.0f ) * gameLocal.random.RandomFloat();
		idVec3 dir = playerViewAxis[ 0 ] + playerViewAxis[ 2 ] * ( ang * idMath::Sin( spin ) ) - playerViewAxis[ 1 ] * ( ang * idMath::Cos( spin ) );
		dir.Normalize();
		if ( isBullet ) {
			EtqwHitscan( playerViewOrigin, dir, projectileDict.GetFloat( "range", "8192" ), dmgPower );
			continue;
		}
		idEntity* ent = etqwScript != NULL ? etqwScript->projectile.GetEntity() : NULL;
		if ( ent != NULL ) {
			etqwScript->projectile = NULL;
			ent->Unbind();
			ent->Show();
		} else {
			gameLocal.SpawnEntityDef( projectileDict, &ent, false );
		}
		if ( ent == NULL ) {
			continue;
		}
		idVec3 start = playerViewOrigin + playerViewAxis[ 0 ] * 2.0f;
		if ( ent->IsType( idProjectile::Type ) ) {
			idProjectile* proj = static_cast< idProjectile* >( ent );
			proj->Create( owner, start, dir );
			if ( proj->IsType( etqwProjectile::Type ) ) {
				static_cast< etqwProjectile* >( proj )->SetEnemy( Etqw_PlayerLockedTarget( owner ) );
			}
			bool scriptProjectile = idStr::Icmp( proj->spawnArgs.GetString( "spawnclass" ), "sdScriptEntity_Projectile" ) == 0;
			proj->Launch( start, dir, vec3_origin, fuseOffset, scriptProjectile ? 0.0f : launchPower, dmgPower );
			Etqw_EntityRunConstructor( proj );
			continue;
		}
		ent->SetOrigin( start );
		idAngles angles = playerViewAxis.ToAngles();
		angles.pitch = 0.0f;
		angles.roll = 0.0f;
		ent->SetAxis( angles.ToMat3() );
		ent->GetPhysics()->SetLinearVelocity( dir * ent->spawnArgs.GetFloat( "speed", "250" ) );
		ent->etqwGameTeam = owner->etqwGameTeam;
		ent->spawnArgs.Set( "etqw_owner", owner->name );
		if ( ent->IsType( idItem::Type ) ) {
			ent->spawnArgs.SetInt( "etqw_pickup_time", gameLocal.time + SEC2MS( ent->spawnArgs.GetFloat( "wait_time", "1" ) ) );
			ent->PostEventMS( &EV_Remove, ent->spawnArgs.GetInt( "life_time" ) );
		}
	}
	owner->WeaponFireFeedback( &weaponDef->dict );
}

idEntity* idWeapon::EtqwScriptCreateProjectile( int clipIndex ) {
	if ( etqwScript == NULL || !projectileDict.GetNumKeyVals() || projectileDict.GetBool( "is_bullet" ) || !projectileDict.GetString( "model" )[ 0 ] ) {
		return NULL;
	}
	idEntity* old = etqwScript->projectile.GetEntity();
	if ( old != NULL ) {
		old->PostEventMS( &EV_Remove, 0 );
	}
	const idDict* altDict = clipIndex == 1 ? gameLocal.FindEntityDefDict( spawnArgs.GetString( "def_alt_projectile" ), false ) : NULL;
	idEntity* ent = NULL;
	gameLocal.SpawnEntityDef( altDict != NULL ? *altDict : projectileDict, &ent, false );
	if ( ent == NULL ) {
		return NULL;
	}
	ent->SetOrigin( GetPhysics()->GetOrigin() );
	ent->Bind( owner, false );
	ent->Hide();
	etqwScript->projectile = ent;
	return ent;
}

bool idWeapon::EtqwScriptMelee( int contentMask, float distance, bool ignoreOwner ) {
	etqwMeleeTrace.fraction = 1.0f;
	idVec3 start = playerViewOrigin;
	idVec3 end = start + playerViewAxis[ 0 ] * distance;
	gameLocal.clip.TracePoint( etqwMeleeTrace, start, end, contentMask, ignoreOwner ? owner : NULL );
	return etqwMeleeTrace.fraction < 1.0f;
}

bool idWeapon::EtqwScriptMeleeAttack( float damageScale ) {
	owner->WeaponFireFeedback( &weaponDef->dict );
	if ( etqwMeleeTrace.fraction >= 1.0f ) {
		return false;
	}
	idEntity* ent = gameLocal.entities[ etqwMeleeTrace.c.entityNum ];
	if ( ent == NULL || !ent->fl.takedamage ) {
		return false;
	}
	const char* damageDef = spawnArgs.GetString( damageScale < 0.0f ? "dmg_melee_special" : "dmg_melee" );
	Etqw_ApplyDamage( ent, owner, owner, playerViewAxis[ 0 ], Etqw_FindDamage( damageDef ), idMath::Fabs( damageScale ), &etqwMeleeTrace );
	return true;
}

const trace_t& idWeapon::EtqwScriptMeleeTrace( void ) const {
	return etqwMeleeTrace;
}

void idWeapon::EtqwScriptHide( bool hidden ) {
	if ( hidden ) {
		Hide();
	} else {
		Show();
	}
}

ETQW_OBJECT_EVENT( idWeapon, getOwner ) {
	sdProgram::ReturnEntity( self->GetOwner() );
}

ETQW_OBJECT_EVENT( idWeapon, nextWeapon ) {
	if ( self->GetOwner() != NULL ) {
		self->GetOwner()->NextWeapon();
	}
}

ETQW_OBJECT_EVENT( idWeapon, weaponState ) {
	self->EtqwScriptSetIdealState( EventArgString( args, 0 ), EventArgInt( args, 1 ) );
}

ETQW_OBJECT_EVENT( idWeapon, getWeaponState ) {
	if ( self->etqwScript == NULL ) {
		sdProgram::ReturnString( "" );
		return;
	}
	sdProgram::ReturnString( self->etqwScript->idealState.Length() ? self->etqwScript->idealState.c_str() : self->etqwScript->state.c_str() );
}

ETQW_OBJECT_EVENT( idWeapon, weaponReady ) {
	self->EtqwScriptSetStatus( WP_READY );
}

ETQW_OBJECT_EVENT( idWeapon, weaponReloading ) {
	self->EtqwScriptSetStatus( WP_RELOAD );
}

ETQW_OBJECT_EVENT( idWeapon, weaponHolstered ) {
	self->EtqwScriptSetStatus( WP_HOLSTERED );
}

ETQW_OBJECT_EVENT( idWeapon, weaponRising ) {
	self->EtqwScriptSetStatus( WP_RISING );
}

ETQW_OBJECT_EVENT( idWeapon, weaponLowering ) {
	self->EtqwScriptSetStatus( WP_LOWERING );
}

ETQW_OBJECT_EVENT( idWeapon, addToClip ) {
	if ( EventArgInt( args, 0 ) == 0 ) {
		self->EtqwScriptAddToClip( EventArgInt( args, 1 ) );
	}
}

ETQW_OBJECT_EVENT( idWeapon, ammoInClip ) {
	sdProgram::ReturnInteger( EventArgInt( args, 0 ) == 0 ? self->EtqwScriptAmmoInClip() : 0 );
}

ETQW_OBJECT_EVENT( idWeapon, ammoAvailable ) {
	sdProgram::ReturnInteger( EventArgInt( args, 0 ) == 0 ? self->EtqwScriptAmmoAvailable() : -1 );
}

ETQW_OBJECT_EVENT( idWeapon, clipSize ) {
	sdProgram::ReturnInteger( EventArgInt( args, 0 ) == 0 ? self->EtqwScriptClipSize() : 0 );
}

ETQW_OBJECT_EVENT( idWeapon, ammoRequired ) {
	sdProgram::ReturnInteger( EventArgInt( args, 0 ) == 0 ? self->EtqwScriptAmmoRequired() : 0 );
}

ETQW_OBJECT_EVENT( idWeapon, ammoType ) {
	sdProgram::ReturnInteger( EventArgInt( args, 0 ) == 0 ? 0 : -1 );
}

ETQW_OBJECT_EVENT( idWeapon, useAmmo ) {
	if ( EventArgInt( args, 0 ) == -1 ) {
		gameLocal.Warning( "idWeapon::Event_UseAmmo Invalid Ammo Type" );
		return;
	}
	self->EtqwScriptUseAmmo( EventArgInt( args, 1 ) );
}

ETQW_OBJECT_EVENT( idWeapon, fired ) {
}

ETQW_OBJECT_EVENT( idWeapon, playAnim ) {
	sdProgram::ReturnFloat( self->EtqwScriptPlayAnim( EventArgInt( args, 0 ), EventArgString( args, 1 ), false ) );
}

ETQW_OBJECT_EVENT( idWeapon, playCycle ) {
	sdProgram::ReturnFloat( self->EtqwScriptPlayAnim( EventArgInt( args, 0 ), EventArgString( args, 1 ), true ) );
}

ETQW_OBJECT_EVENT( idWeapon, animDone ) {
	sdProgram::ReturnBoolean( self->EtqwScriptAnimDone( EventArgInt( args, 1 ) ) );
}

ETQW_OBJECT_EVENT( idWeapon, setBlendFrames ) {
	self->EtqwScriptSetBlendFrames( EventArgInt( args, 1 ) );
}

ETQW_OBJECT_EVENT( idWeapon, getBlendFrames ) {
	sdProgram::ReturnInteger( self->EtqwScriptGetBlendFrames() );
}

ETQW_OBJECT_EVENT( idWeapon, hasWeaponAnim ) {
	sdProgram::ReturnBoolean( self->GetAnimator()->HasAnim( EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( idWeapon, launchProjectiles ) {
	self->EtqwScriptLaunchProjectiles( EventArgInt( args, 0 ), EventArgFloat( args, 2 ), EventArgFloat( args, 3 ), EventArgFloat( args, 4 ), EventArgFloat( args, 5 ) );
}

ETQW_OBJECT_EVENT( idWeapon, melee ) {
	sdProgram::ReturnBoolean( self->EtqwScriptMelee( Etqw_ContentsFromScript( EventArgInt( args, 0 ) ), EventArgFloat( args, 1 ), EventArgBool( args, 2 ) ) );
}

ETQW_OBJECT_EVENT( idWeapon, meleeAttack ) {
	sdProgram::ReturnBoolean( self->EtqwScriptMeleeAttack( EventArgFloat( args, 0 ) ) );
}

etqwScript::idScriptObject* Etqw_RegisterLoggedTrace( const trace_t& trace );

ETQW_OBJECT_EVENT( idWeapon, setFov ) {
	self->etqwScriptFov.Init( MS2SEC( gameLocal.time ), EventArgFloat( args, 2 ), EventArgFloat( args, 0 ), EventArgFloat( args, 1 ) );
}

ETQW_OBJECT_EVENT( idWeapon, setFovStart ) {
	self->etqwScriptFov.Init( MS2SEC( gameLocal.time ) + EventArgFloat( args, 2 ), EventArgFloat( args, 3 ), EventArgFloat( args, 0 ), EventArgFloat( args, 1 ) );
}

ETQW_OBJECT_EVENT( idWeapon, clearFov ) {
	self->etqwScriptFov.Init( 0.0f, 0.0f, 0.0f, 0.0f );
}

ETQW_OBJECT_EVENT( idWeapon, enableTargetLock ) {
	self->spawnArgs.SetBool( "etqw_target_lock", EventArgBool( args, 0 ) );
}

ETQW_OBJECT_EVENT( idWeapon, setSpreadModifier ) {
	self->spawnArgs.SetFloat( "etqw_spread_modifier", EventArgFloat( args, 0 ) );
}

ETQW_SYS_EVENT( getDefaultFov ) {
	sdProgram::ReturnFloat( g_fov.GetFloat() );
}

ETQW_OBJECT_EVENT( idWeapon, setupAnimClass ) {
	self->spawnArgs.Set( "etqw_anim_class_key", EventArgString( args, 0 ) );
}

ETQW_OBJECT_EVENT( idWeapon, createProjectile ) {
	sdProgram::ReturnEntity( self->EtqwScriptCreateProjectile( EventArgInt( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( idWeapon, saveMeleeTrace ) {
	sdProgram::ReturnObject( Etqw_RegisterLoggedTrace( self->EtqwScriptMeleeTrace() ) );
}

ETQW_OBJECT_EVENT( idWeapon, getMeleeFraction ) {
	sdProgram::ReturnFloat( self->EtqwScriptMeleeTrace().fraction );
}

ETQW_OBJECT_EVENT( idWeapon, getMeleeEndPos ) {
	sdProgram::ReturnVector( self->EtqwScriptMeleeTrace().endpos );
}

ETQW_OBJECT_EVENT( idWeapon, getMeleePoint ) {
	sdProgram::ReturnVector( self->EtqwScriptMeleeTrace().c.point );
}

ETQW_OBJECT_EVENT( idWeapon, getMeleeNormal ) {
	const trace_t& trace = self->EtqwScriptMeleeTrace();
	sdProgram::ReturnVector( trace.fraction < 1.0f ? trace.c.normal : vec3_origin );
}

ETQW_OBJECT_EVENT( idWeapon, getMeleeEntity ) {
	const trace_t& trace = self->EtqwScriptMeleeTrace();
	sdProgram::ReturnEntity( trace.fraction < 1.0f ? gameLocal.entities[ trace.c.entityNum ] : NULL );
}

ETQW_OBJECT_EVENT( idWeapon, getMeleeSurfaceFlags ) {
	const trace_t& trace = self->EtqwScriptMeleeTrace();
	sdProgram::ReturnInteger( trace.fraction < 1.0f ? Etqw_ScriptSurfaceFlags( trace.c.material ) : 0 );
}

ETQW_OBJECT_EVENT( idWeapon, getMeleeSurfaceType ) {
	const trace_t& trace = self->EtqwScriptMeleeTrace();
	if ( trace.fraction >= 1.0f || trace.c.material == NULL ) {
		sdProgram::ReturnString( "" );
		return;
	}
	sdProgram::ReturnString( gameLocal.sufaceTypeNames[ trace.c.material->GetSurfaceType() ] );
}

ETQW_OBJECT_EVENT( idWeapon, getMeleeSurfaceColor ) {
	sdProgram::ReturnVector( vec3_origin );
}

ETQW_OBJECT_EVENT( idWeapon, getMeleeJoint ) {
	const trace_t& trace = self->EtqwScriptMeleeTrace();
	idEntity* ent = trace.fraction < 1.0f ? gameLocal.entities[ trace.c.entityNum ] : NULL;
	if ( ent != NULL && trace.c.id < 0 && ent->GetAnimator() != NULL ) {
		sdProgram::ReturnString( ent->GetAnimator()->GetJointName( CLIPMODEL_ID_TO_JOINT_HANDLE( trace.c.id ) ) );
		return;
	}
	sdProgram::ReturnString( "" );
}

ETQW_OBJECT_EVENT( idWeapon, getMeleeBody ) {
	sdProgram::ReturnString( "" );
}

ETQW_OBJECT_EVENT( idWeapon, hide ) {
	self->EtqwScriptHide( true );
}

ETQW_OBJECT_EVENT( idWeapon, show ) {
	self->EtqwScriptHide( false );
}

ETQW_OBJECT_EVENT( idWeapon, getWorldModel ) {
	idEntity* world = EventArgInt( args, 0 ) == 0 ? self->EtqwScriptWorldModel() : NULL;
	sdProgram::ReturnObject( world != NULL ? world->GetEtqwScriptObject() : NULL );
}

ETQW_OBJECT_EVENT( idWeapon, getFov ) {
	sdProgram::ReturnFloat( 0.0f );
}

struct etqwSpreadValue_t {
	float					min;
	float					max;
	float					inc;
	float					maxSettleTime;
	float					viewRateMin;
	float					viewRateMax;
	float					viewRateInc;
};

static void SpreadValues( idWeapon* weapon, etqwSpreadValue_t& out ) {
	static const char* prefixes[ 4 ] = { "spread_", "spread_crouch_", "spread_prone_", "spread_jump_" };
	static const char* defaults[ 4 ][ 7 ] = {
		{ "0.5", "10", "1", "1000", "30", "150", "10" },
		{ "0.5", "6", "1", "750", "15", "75", "8" },
		{ "0.5", "5", "1", "500", "7.5", "37.5", "6" },
		{ "10", "15", "1", "5000", "60", "300", "10" }
	};
	int stance = 0;
	idPlayer* owner = weapon->GetOwner();
	if ( owner != NULL && owner->GetPhysics()->IsType( idPhysics_Player::Type ) ) {
		const idPhysics_Player* physics = static_cast< const idPhysics_Player* >( owner->GetPhysics() );
		if ( !physics->HasGroundContacts() ) {
			stance = 3;
		} else if ( physics->IsCrouching() ) {
			stance = 1;
		} else if ( physics->IsProne() ) {
			stance = 2;
		}
	}
	const idDict& dict = weapon->spawnArgs;
	out.min = dict.GetFloat( va( "%smin", prefixes[ stance ] ), defaults[ stance ][ 0 ] );
	out.max = dict.GetFloat( va( "%smax", prefixes[ stance ] ), defaults[ stance ][ 1 ] );
	out.inc = dict.GetFloat( va( "%sinc", prefixes[ stance ] ), defaults[ stance ][ 2 ] );
	out.maxSettleTime = dict.GetFloat( va( "%smax_settle_time", prefixes[ stance ] ), defaults[ stance ][ 3 ] );
	out.viewRateMin = dict.GetFloat( va( "%sviewrate_min", prefixes[ stance ] ), defaults[ stance ][ 4 ] );
	out.viewRateMax = dict.GetFloat( va( "%sviewrate_max", prefixes[ stance ] ), defaults[ stance ][ 5 ] );
	out.viewRateInc = dict.GetFloat( va( "%sviewrate_inc", prefixes[ stance ] ), defaults[ stance ][ 6 ] );
}

static void UpdateSpread( idWeapon* self, const etqwSpreadValue_t& values ) {
	int msec = gameLocal.time - self->etqwSpreadTime;
	self->etqwSpreadTime = gameLocal.time;
	if ( self->etqwSpreadCurrent < values.min ) {
		self->etqwSpreadCurrent = values.min;
		return;
	}
	if ( self->etqwSpreadCurrent <= values.min || msec <= 0 ) {
		return;
	}
	float diffSpread = values.max - values.min;
	if ( diffSpread < 0.0001f || values.maxSettleTime < 0.0001f ) {
		self->etqwSpreadCurrent = values.min;
		return;
	}
	float currentSpread = self->etqwSpreadCurrent;
	float currentTime;
	if ( self->etqwSpreadCurrent > values.max ) {
		currentSpread = values.max;
		currentTime = 0.0f;
	} else {
		float spreadFraction = ( self->etqwSpreadCurrent - values.min ) / diffSpread;
		if ( spreadFraction < 0.001f ) {
			spreadFraction = 0.0f;
		}
		currentTime = idMath::ASin( -spreadFraction + 1.0f ) / ( 0.5f * idMath::PI );
	}
	float nextTime = currentTime + msec / values.maxSettleTime;
	float nextSpread = values.min + ( -idMath::Sin( nextTime * 0.5f * idMath::PI ) + 1.0f ) * diffSpread;
	if ( nextTime >= 1.0f ) {
		nextSpread = values.min;
	}
	self->etqwSpreadCurrent -= currentSpread - nextSpread;
	if ( self->etqwSpreadCurrent < values.min + 0.001f ) {
		self->etqwSpreadCurrent = values.min;
	}
}

float idWeapon::EtqwCurrentSpread( void ) {
	etqwSpreadValue_t values;
	SpreadValues( this, values );
	UpdateSpread( this, values );
	return etqwSpreadCurrent * spawnArgs.GetFloat( "etqw_spread_modifier", "1" );
}

float idWeapon::EtqwSpreadNormalized( void ) {
	etqwSpreadValue_t values;
	SpreadValues( this, values );
	UpdateSpread( this, values );
	float spreadMax = Max( Max( spawnArgs.GetFloat( "spread_max", "10" ), spawnArgs.GetFloat( "spread_crouch_max", "6" ) ), Max( spawnArgs.GetFloat( "spread_prone_max", "5" ), spawnArgs.GetFloat( "spread_jump_max", "15" ) ) );
	if ( spreadMax <= 0.0f ) {
		return 0.0f;
	}
	return etqwSpreadCurrent / spreadMax;
}

void idWeapon::EtqwIncreaseSpread( void ) {
	etqwSpreadValue_t values;
	SpreadValues( this, values );
	UpdateSpread( this, values );
	float oldSpread = etqwSpreadCurrent;
	etqwSpreadCurrent += values.inc;
	if ( etqwSpreadCurrent >= values.max && oldSpread <= values.max ) {
		etqwSpreadCurrent = values.max;
	}
}

void idWeapon::EtqwUpdateSpreadFromView( const idVec3& velocity, const idAngles& angles, const idAngles& oldAngles ) {
	if ( !etqwNative || gameLocal.msec <= 0 ) {
		return;
	}
	etqwSpreadValue_t values;
	SpreadValues( this, values );
	UpdateSpread( this, values );
	if ( etqwSpreadCurrent >= values.max ) {
		return;
	}
	float viewChange = 0.0f;
	for ( int i = 0; i < 3; i++ ) {
		viewChange += idMath::Fabs( velocity[ i ] );
	}
	for ( int i = 0; i < 2; i++ ) {
		viewChange += idMath::Fabs( angles[ i ] - oldAngles[ i ] );
	}
	float viewRateRange = values.viewRateMax - values.viewRateMin;
	viewChange /= MS2SEC( gameLocal.msec );
	viewChange = idMath::ClampFloat( 0.0f, viewRateRange, viewChange - values.viewRateMin ) / viewRateRange;
	etqwSpreadCurrent += MS2SEC( gameLocal.msec ) * viewChange * values.viewRateInc;
	if ( etqwSpreadCurrent > values.max ) {
		etqwSpreadCurrent = values.max;
	}
}

ETQW_OBJECT_EVENT( idWeapon, getCurrentSpread ) {
	sdProgram::ReturnFloat( self->EtqwCurrentSpread() );
}

ETQW_OBJECT_EVENT( idWeapon, increaseSpread ) {
	self->EtqwIncreaseSpread();
}

ETQW_OBJECT_EVENT( idWeapon, getLastTracer ) {
	idEntity* tracer = self->etqwLastTracer.GetEntity();
	sdProgram::ReturnHandle( tracer != NULL ? gameLocal.GetSpawnId( tracer ) : 0 );
}

ETQW_OBJECT_EVENT( idEntity, getBulletTracerStart ) {
	sdProgram::ReturnVector( self->etqwBulletTracerStart );
}

ETQW_OBJECT_EVENT( idEntity, getBulletTracerEnd ) {
	sdProgram::ReturnVector( self->etqwBulletTracerEnd );
}

ETQW_OBJECT_EVENT( idWeapon, sendTracerMessage ) {
}

ETQW_OBJECT_EVENT( idWeapon, doProjectileTracer ) {
	if ( EventArgInt( args, 0 ) != 0 ) {
		return;
	}
	self->EtqwScriptTracer( EventArgVector( args, 2 ) );
}

ETQW_OBJECT_EVENT( idWeapon, setStatName ) {
	self->etqwStatName = EventArgString( args, 0 );
}

ETQW_OBJECT_EVENT( idWeapon, resetTracerCounter ) {
	self->etqwTracerCounter = 0;
}

ETQW_OBJECT_EVENT( idWeapon, enableSway ) {
	self->etqwSwayEnabled = EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( idWeapon, setDriftScale ) {
	self->etqwDriftScale = EventArgFloat( args, 0 );
}

ETQW_OBJECT_EVENT( idWeapon, enableClamp ) {
	const idVec3& angles = EventArgVector( args, 0 );
	self->etqwClampAngles.Set( angles.x, angles.y, angles.z );
	self->etqwClampEnabled = true;
}
