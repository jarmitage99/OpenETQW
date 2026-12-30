#include "sys/platform.h"
#include "framework/DeclEntityDef.h"
#include "gamesys/SysCvar.h"
#include "Player.h"
#include "Projectile.h"
#include "Game_local.h"

#include "Weapon.h"
#include "bse/BSE.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwDecals.h"
#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwDamage.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/ui/UiMain.h"
#include "Misc.h"

enum {
	ETQW_WS_HOLSTERED,
	ETQW_WS_RAISE,
	ETQW_WS_IDLE,
	ETQW_WS_FIRE,
	ETQW_WS_RELOAD,
	ETQW_WS_LOWER,
	ETQW_WS_SPRINT,
	ETQW_WS_LEAVE_SPRINT
};

void idWeapon::EtqwInit( void ) {
	etqwNative = true;
	isLinked = false;

	etqwItemType = spawnArgs.GetString( "etqw_item_type" );
	etqwFireRate = SEC2MS( spawnArgs.GetFloat( "fire_rate", "0.12" ) );
	if ( etqwFireRate < 30 ) {
		etqwFireRate = 30;
	}
	etqwNumProjectiles = spawnArgs.GetInt( "num_projectiles", "1" );
	if ( etqwNumProjectiles < 1 ) {
		etqwNumProjectiles = 1;
	}
	etqwSpreadCurrent = 0.0f;
	etqwSpreadTime = gameLocal.time;
	etqwLastTracer = NULL;
	etqwTracerCounter = 0;
	etqwSwayEnabled = true;
	etqwDriftScale = 1.0f;
	etqwClampEnabled = false;
	etqwClampAngles.Zero();
	etqwStatName.Clear();

	idStr item = spawnArgs.GetString( "etqw_item" );
	etqwAutomatic = true;
	if ( etqwFireRate >= 200 || etqwItemType == "grenade" || ( item.Find( "pistol" ) >= 0 && item.Find( "machinepistol" ) < 0 ) ) {
		etqwAutomatic = false;
	}

	etqwViewOffset = spawnArgs.GetVector( "view_offset", "0 0 0" );

	const idDeclSkin *skin = Etqw_ClimateSkin( spawnArgs.GetString( "climate_skin_key" ) );
	if ( skin ) {
		renderEntity.customSkin = skin;
		UpdateVisuals();
	}

	etqwMuzzleJoint = animator.GetJointHandle( "muzzle" );
	if ( etqwMuzzleJoint == INVALID_JOINT ) {
		etqwMuzzleJoint = animator.GetJointHandle( "barrel" );
	}
	if ( etqwMuzzleJoint == INVALID_JOINT ) {
		etqwMuzzleJoint = flashJointView;
	}

	idStr poolType = spawnArgs.GetString( "etqw_ammo_type" );
	const idKeyValue *pool = owner != NULL ? owner->etqwAmmo.FindKey( poolType ) : NULL;
	if ( pool != NULL && poolType != "infinite" && ammoRequired > 0 ) {
		int ammo = atoi( pool->GetValue() );
		if ( clipSize > 0 ) {
			if ( ammoClip < 0 || ammoClip > clipSize ) {
				ammoClip = clipSize;
			}
			ammoClip = Min( ammoClip, ammo );
			etqwReserve = ammo - ammoClip;
		} else {
			ammoClip = 0;
			etqwReserve = ammo;
		}
	} else if ( clipSize > 0 ) {
		etqwReserve = clipSize * 4;
		if ( ammoClip < 0 || ammoClip > clipSize ) {
			ammoClip = clipSize;
		}
	} else {
		ammoClip = 0;
		idStr ammoType = spawnArgs.GetString( "etqw_ammo_type" );
		if ( etqwItemType == "grenade" ) {
			etqwReserve = 4;
		} else {
			etqwReserve = ( ammoType == "infinite" || ammoType == "" || ammoRequired <= 0 ) ? -1 : 400;
		}
	}
	etqwHeat = 0.0f;
	etqwOverheated = false;
	etqwLastThink = gameLocal.time;

	gameLocal.DPrintf( "ETQW weapon '%s': %d anims, muzzle joint %d, clip %d\n", spawnArgs.GetString( "etqw_item" ), animator.NumAnims(), etqwMuzzleJoint, clipSize );

	status = WP_HOLSTERED;
	etqwState = ETQW_WS_HOLSTERED;
	etqwStateStart = gameLocal.time;
	etqwNextFire = 0;
}

bool idWeapon::EtqwHasAnim( const char *name ) const {
	return animator.GetAnim( name ) != 0;
}

bool idWeapon::EtqwPlayAnim( const char *name, bool loop, int blendFrames ) {
	int anim = animator.GetAnim( name );
	if ( !anim ) {
		animDoneTime = gameLocal.time;
		return false;
	}
	if ( loop ) {
		animator.CycleAnim( ANIMCHANNEL_ALL, anim, gameLocal.time, FRAME2MS( blendFrames ) );
		animDoneTime = 0;
	} else {
		animator.PlayAnim( ANIMCHANNEL_ALL, anim, gameLocal.time, FRAME2MS( blendFrames ) );
		animDoneTime = animator.CurrentAnim( ANIMCHANNEL_ALL )->GetEndTime();
	}
	animBlendFrames = blendFrames;
	return true;
}

bool idWeapon::EtqwAnimDone( void ) const {
	return animDoneTime <= gameLocal.time;
}

const char *idWeapon::EtqwFireAnim( void ) const {
	if ( etqwZoomed && EtqwHasAnim( "fire_zoom" ) ) {
		return "fire_zoom";
	}
	if ( clipSize > 0 && ammoClip == 1 && EtqwHasAnim( "fire_last" ) ) {
		return "fire_last";
	}
	if ( etqwItemType == "grenade" && EtqwHasAnim( "throw" ) ) {
		return "throw";
	}

	static const char *fireAnims[] = { "fire", "fire1", "fire2", "fire3", "fire4", "fire5", "fire6" };
	const char *found[7];
	int num = 0;
	for ( int i = 0; i < 7; i++ ) {
		if ( EtqwHasAnim( fireAnims[i] ) ) {
			found[num++] = fireAnims[i];
		}
	}
	if ( !num ) {
		return "fire";
	}
	return found[ gameLocal.random.RandomInt( num ) ];
}

void idWeapon::EtqwInstantSwitch( void ) {
	if ( etqwNative ) {
		EtqwSetState( ETQW_WS_HOLSTERED );
	}
	EtqwScriptSetStatus( WP_HOLSTERED );
}

void idWeapon::EtqwSetState( int state ) {
	etqwState = state;
	etqwStateStart = gameLocal.time;

	switch( state ) {
		case ETQW_WS_HOLSTERED:
			status = WP_HOLSTERED;
			break;
		case ETQW_WS_RAISE:
			status = WP_RISING;
			if ( owner != NULL ) {
				owner->WeaponRisingCallback();
			}
			if ( !EtqwPlayAnim( "raise", false, 0 ) ) {
				EtqwPlayAnim( "idle", true, 0 );
				animDoneTime = gameLocal.time + 200;
			}
			StartSound( "snd_raise", SND_CHANNEL_BODY, 0, false, NULL );
			EtqwGuiRaise();
			break;
		case ETQW_WS_IDLE: {
			const char *idle = "idle";
			if ( etqwZoomed && EtqwHasAnim( "idle_zoom" ) ) {
				idle = "idle_zoom";
			} else if ( clipSize > 0 && ammoClip <= 0 ) {
				if ( EtqwHasAnim( "idle_outofammo" ) ) {
					idle = "idle_outofammo";
				} else if ( EtqwHasAnim( "idle_empty" ) ) {
					idle = "idle_empty";
				}
			}
			EtqwPlayAnim( idle, true, 4 );
			break;
		}
		case ETQW_WS_FIRE:
			EtqwFire();
			break;
		case ETQW_WS_RELOAD:
			status = WP_RELOAD;
			if ( owner != NULL ) {
				Etqw_PlayerDisableSprint( owner, true );
			}
			if ( !EtqwPlayAnim( "reload", false, 2 ) && !EtqwPlayAnim( "reload1", false, 2 ) ) {
				animDoneTime = gameLocal.time + 1500;
			}
			EtqwGuiReload( true );
			break;
		case ETQW_WS_LOWER:
			status = WP_LOWERING;
			if ( owner != NULL ) {
				owner->WeaponLoweringCallback();
			}
			if ( !EtqwPlayAnim( "putaway", false, 2 ) ) {
				animDoneTime = gameLocal.time;
			}
			EtqwGuiLower();
			break;
		case ETQW_WS_SPRINT:
			status = WP_READY;
			if ( etqwZoomed ) {
				etqwZoomed = false;
				EtqwGuiSetSights( false );
			}
			if ( !EtqwPlayAnim( "start_sprint", false, 4 ) ) {
				animDoneTime = gameLocal.time;
			}
			break;
		case ETQW_WS_LEAVE_SPRINT:
			if ( !EtqwPlayAnim( "leave_sprint", false, 4 ) ) {
				animDoneTime = gameLocal.time;
			}
			break;
	}
}

void idWeapon::EtqwThink( void ) {
	float overheatLength = spawnArgs.GetFloat( "overheat_length", "0" );
	if ( overheatLength > 0.0f ) {
		etqwHeat -= MS2SEC( gameLocal.time - etqwLastThink ) / overheatLength;
		if ( etqwHeat <= 0.0f ) {
			etqwHeat = 0.0f;
			etqwOverheated = false;
		}
	}
	etqwLastThink = gameLocal.time;
	bool zoom = owner && ( owner->usercmd.buttons & BUTTON_ZOOM ) != 0;
	if ( zoom != etqwZoomed && etqwState == ETQW_WS_IDLE ) {
		etqwZoomed = zoom;
		EtqwGuiSetSights( zoom );
		if ( EtqwPlayAnim( zoom ? "zoomin" : "zoomout", false, 2 ) ) {
			etqwStateStart = gameLocal.time;
		}
	}

	switch( etqwState ) {
		case ETQW_WS_HOLSTERED:
			if ( etqwRaiseRequest ) {
				etqwRaiseRequest = false;
				etqwLowerRequest = false;
				EtqwSetState( ETQW_WS_RAISE );
			}
			break;

		case ETQW_WS_RAISE:
			if ( etqwLowerRequest ) {
				etqwLowerRequest = false;
				EtqwSetState( ETQW_WS_LOWER );
			} else if ( EtqwAnimDone() ) {
				EtqwSetState( ETQW_WS_IDLE );
			}
			break;

		case ETQW_WS_IDLE: {
			if ( animDoneTime != 0 && EtqwAnimDone() ) {
				EtqwSetState( ETQW_WS_IDLE );
			}
			bool empty = clipSize > 0 && ammoClip <= 0;
			bool poolEmpty = clipSize <= 0 && etqwReserve >= 0 && etqwReserve < Max( 1, ammoRequired );
			status = ( ( empty && etqwReserve <= 0 ) || poolEmpty ) ? WP_OUTOFAMMO : WP_READY;
			if ( etqwOverheated ) {
				break;
			}
			if ( etqwLowerRequest ) {
				etqwLowerRequest = false;
				EtqwSetState( ETQW_WS_LOWER );
				break;
			}
			if ( empty && etqwReserve > 0 ) {
				etqwReloadRequest = false;
				EtqwSetState( ETQW_WS_RELOAD );
				break;
			}
			if ( etqwReloadRequest ) {
				etqwReloadRequest = false;
				if ( clipSize > 0 && ammoClip < clipSize && etqwReserve > 0 ) {
					EtqwSetState( ETQW_WS_RELOAD );
					break;
				}
			}
			if ( owner != NULL ) {
				if ( etqwAttack ) {
					Etqw_PlayerDisableSprint( owner, true );
				} else if ( gameLocal.time > etqwNextFire ) {
					Etqw_PlayerDisableSprint( owner, false );
					if ( Etqw_PlayerIsSprinting( owner ) ) {
						EtqwSetState( ETQW_WS_SPRINT );
						break;
					}
				} else {
					Etqw_PlayerDisableSprint( owner, true );
				}
			}
			if ( etqwAttack && ( etqwAutomatic || etqwAttackEdge ) && gameLocal.time >= etqwNextFire ) {
				if ( poolEmpty ) {
					if ( etqwAttackEdge ) {
						StartSound( "snd_dryfire", SND_CHANNEL_ITEM, 0, false, NULL );
					}
				} else if ( empty ) {
					if ( etqwReserve > 0 ) {
						EtqwSetState( ETQW_WS_RELOAD );
					} else if ( etqwAttackEdge ) {
						StartSound( "snd_dryfire", SND_CHANNEL_ITEM, 0, false, NULL );
					}
				} else {
					EtqwSetState( ETQW_WS_FIRE );
				}
			}
			break;
		}

		case ETQW_WS_FIRE:
			status = WP_READY;
			if ( etqwLowerRequest ) {
				etqwLowerRequest = false;
				EtqwSetState( ETQW_WS_LOWER );
				break;
			}
			if ( etqwOverheated ) {
				if ( EtqwAnimDone() ) {
					EtqwSetState( ETQW_WS_IDLE );
				}
				break;
			}
			if ( gameLocal.time >= etqwNextFire && etqwAttack && ( etqwAutomatic || etqwAttackEdge ) &&
				( clipSize > 0 ? ammoClip > 0 : ( etqwReserve < 0 || etqwReserve >= Max( 1, ammoRequired ) ) ) ) {
				EtqwFire();
				etqwStateStart = gameLocal.time;
			} else if ( EtqwAnimDone() || ( gameLocal.time >= etqwNextFire && !etqwAttack && gameLocal.time - etqwStateStart > etqwFireRate * 2 ) ) {
				EtqwSetState( ETQW_WS_IDLE );
			}
			break;

		case ETQW_WS_RELOAD:
			if ( EtqwAnimDone() ) {
				int needed = clipSize - ammoClip;
				int add = Min( needed, etqwReserve );
				ammoClip += add;
				etqwReserve -= add;
				etqwNextFire = 0;
				EtqwGuiReload( false );
				EtqwSetState( ETQW_WS_IDLE );
			}
			break;

		case ETQW_WS_LOWER:
			if ( EtqwAnimDone() ) {
				EtqwSetState( ETQW_WS_HOLSTERED );
			}
			break;

		case ETQW_WS_SPRINT:
			if ( etqwLowerRequest || etqwAttack || owner == NULL || !Etqw_PlayerIsSprinting( owner ) ) {
				EtqwSetState( ETQW_WS_LEAVE_SPRINT );
			}
			break;

		case ETQW_WS_LEAVE_SPRINT:
			if ( EtqwAnimDone() ) {
				EtqwSetState( ETQW_WS_IDLE );
			}
			break;
	}

	etqwAttackEdge = false;

	EtqwGuiThink();

	idStr poolType = spawnArgs.GetString( "etqw_ammo_type" );
	if ( owner != NULL && owner->etqwAmmo.FindKey( poolType ) != NULL && etqwReserve >= 0 ) {
		owner->etqwAmmo.SetInt( poolType, etqwReserve + ( clipSize > 0 ? ammoClip : 0 ) );
	}
}

void idWeapon::EtqwMuzzle( idVec3 &origin, idMat3 &axis ) {
	if ( etqwMuzzleJoint != INVALID_JOINT && GetGlobalJointTransform( true, etqwMuzzleJoint, origin, axis ) ) {
		axis = playerViewAxis;
		return;
	}
	origin = playerViewOrigin + playerViewAxis[0] * 16.0f;
	axis = playerViewAxis;
}

void idWeapon::EtqwFire( void ) {
	status = WP_READY;
	etqwNextFire = gameLocal.time + etqwFireRate;

	if ( clipSize > 0 ) {
		ammoClip -= Max( 1, ammoRequired );
		if ( ammoClip < 0 ) {
			ammoClip = 0;
		}
	} else if ( etqwReserve > 0 ) {
		etqwReserve = Max( 0, etqwReserve - ammoRequired );
	}

	EtqwPlayAnim( EtqwFireAnim(), false, 0 );

	float overheatLength = spawnArgs.GetFloat( "overheat_length", "0" );
	if ( overheatLength > 0.0f ) {
		etqwHeat += spawnArgs.GetFloat( "overheat_per_shot", "0" ) / overheatLength;
		if ( etqwHeat >= 1.0f ) {
			etqwHeat = 1.0f;
			etqwOverheated = true;
			if ( EtqwHasAnim( "overheat" ) ) {
				EtqwPlayAnim( "overheat", false, 2 );
			}
			StartSound( "snd_overheat", SND_CHANNEL_ITEM, 0, false, NULL );
		}
	}

	if ( !StartSound( "snd_fire_local", SND_CHANNEL_WEAPON, 0, false, NULL ) ) {
		StartSound( "snd_fire", SND_CHANNEL_WEAPON, 0, false, NULL );
	}

	idVec3 muzzleOrg;
	idMat3 muzzleAxis;
	if ( Etqw_InterpolateViewPlayer() != owner || pm_thirdPerson.GetBool() ) {
		if ( barrelJointWorld != INVALID_JOINT && GetGlobalJointTransform( false, barrelJointWorld, muzzleOrg, muzzleAxis ) ) {
			rvEffect *fx = gameLocal.PlayEffect( spawnArgs.GetString( "fx_muzzle_flash_world" ), muzzleOrg, muzzleAxis );
			if ( fx ) {
				fx->BindToJoint( worldModel.GetEntity(), barrelJointWorld, true );
			}
		}
	} else {
		EtqwMuzzle( muzzleOrg, muzzleAxis );
		const char *flash = spawnArgs.GetString( "fx_muzzle_flash" );
		if ( flash[0] ) {
			rvEffect *fx = gameLocal.PlayEffect( flash, muzzleOrg, muzzleAxis );
			if ( fx && etqwMuzzleJoint != INVALID_JOINT ) {
				fx->BindToJoint( this, etqwMuzzleJoint, false );
			}
		}
	}

	bool melee = etqwItemType == "melee";
	bool bullet = melee || projectileDict.GetBool( "is_bullet" ) || !projectileDict.GetString( "model" )[0];
	float spread = EtqwCurrentSpread();
	if ( etqwZoomed ) {
		spread *= 0.5f;
	}
	for ( int i = 0; i < etqwNumProjectiles; i++ ) {
		float ang = idMath::Sin( DEG2RAD( spread ) * gameLocal.random.RandomFloat() );
		float spin = DEG2RAD( 360.0f ) * gameLocal.random.RandomFloat();
		idVec3 dir = playerViewAxis[ 0 ] + playerViewAxis[ 2 ] * ( ang * idMath::Sin( spin ) ) - playerViewAxis[ 1 ] * ( ang * idMath::Cos( spin ) );
		dir.Normalize();
		if ( bullet ) {
			float range = melee ? spawnArgs.GetFloat( "melee_distance", "72" ) : projectileDict.GetFloat( "range", "8192" );
			EtqwHitscan( playerViewOrigin, dir, range, 1.0f );
		} else {
			EtqwLaunchProjectile( playerViewOrigin + dir * 16.0f, dir );
		}
	}
	EtqwIncreaseSpread();

	owner->WeaponFireFeedback( &weaponDef->dict );
	lastAttack = gameLocal.time;

	EtqwGuiFire();
}

void idWeapon::EtqwHitscan( const idVec3 &start, const idVec3 &dir, float range, float dmgPower ) {
	trace_t tr;
	idVec3 end = start + dir * range;

	gameLocal.clip.TracePoint( tr, start, end, MASK_SHOT_RENDERMODEL, owner );

	const bool recordHitStats = Etqw_RecordsHitStats( projectileDict, owner );
	if ( recordHitStats ) {
		Etqw_IncreaseStat( "total_shots_fired", owner->entityNumber, 1.0f );
	}

	const char *tracer = spawnArgs.GetString( "fx_tracer" );
	idVec3 muzzleOrg;
	idMat3 muzzleAxis;
	EtqwMuzzle( muzzleOrg, muzzleAxis );
	etqwLastTracer = NULL;
	if ( tracer[0] && gameLocal.random.RandomFloat() < spawnArgs.GetFloat( "effectchance fx_tracer", "1" ) ) {
		idVec3 tracerDir = tr.endpos - muzzleOrg;
		tracerDir.Normalize();
		etqwLastTracer = gameLocal.PlayEffect( tracer, muzzleOrg, tracerDir.ToMat3(), false, &tr.endpos );
	}
	etqwBulletTracerStart = muzzleOrg;
	etqwBulletTracerEnd = tr.endpos;

	const idDict &impact = projectileDict.GetNumKeyVals() ? projectileDict : spawnArgs;
	const bool hitWater = etqwItemType != "melee" && Etqw_BulletWaterImpact( impact, start, tr.endpos, owner );
	if ( tr.fraction >= 1.0f ) {
		return;
	}

	const char *surfaceType = collisionModelManager->GetSurfaceType( tr.c );
	const char *fx = NULL;
	if ( surfaceType[0] ) {
		fx = impact.GetString( va( "fx_explode_%s", surfaceType ), NULL );
		if ( !fx ) {
			fx = impact.GetString( va( "fx_impact_%s", surfaceType ), NULL );
		}
	}
	if ( !fx ) {
		fx = impact.GetString( "fx_explode", NULL );
	}
	if ( !fx ) {
		fx = impact.GetString( "fx_impact", NULL );
	}
	if ( fx && !hitWater ) {
		gameLocal.PlayEffect( fx, tr.c.point, tr.c.normal.ToMat3() );
	}

	idEntity *hit = gameLocal.entities[ tr.c.entityNum ];
	if ( !hitWater && ( !hit || hit->entityNumber == ENTITYNUM_WORLD || hit->IsType( idStaticEntity::Type ) ) ) {
		const char *decal = surfaceType[0] ? impact.GetString( va( "dec_impact_%s", surfaceType ), NULL ) : NULL;
		if ( !decal ) {
			decal = impact.GetString( "dec_impact", NULL );
		}
		Etqw_ProjectDecal( decal, tr.c.point, tr.c.normal );
	}

	idEntity *ent = gameLocal.entities[ tr.c.entityNum ];
	if ( ent && ent->fl.takedamage ) {
		const char *damageDef = etqwItemType == "melee" ? spawnArgs.GetString( "dmg_melee" ) : projectileDict.GetString( "dmg_damage" );
		int oldHealth = ent->health;
		Etqw_ApplyDamage( ent, owner, owner, dir, Etqw_FindDamage( damageDef ), dmgPower * Etqw_BulletRangeScale( projectileDict, tr.fraction ), &tr );
		if ( recordHitStats && ent->health < oldHealth && Etqw_EntityAllegiance( ent, owner ) != ETQW_TA_FRIEND ) {
			Etqw_IncreaseStat( "total_shots_hit", owner->entityNumber, 1.0f );
		}
	}
}

void idWeapon::EtqwLaunchProjectile( const idVec3 &start, const idVec3 &dir ) {
	if ( !projectileDict.GetNumKeyVals() ) {
		return;
	}
	idEntity *enemy = Etqw_PlayerLockedTarget( owner );
	const idDict *arcingDict = enemy == NULL ? gameLocal.FindEntityDefDict( spawnArgs.GetString( "def_alt_projectile" ), false ) : NULL;
	idEntity *ent = NULL;
	gameLocal.SpawnEntityDef( arcingDict != NULL ? *arcingDict : projectileDict, &ent, false );
	if ( !ent || !ent->IsType( idProjectile::Type ) ) {
		if ( ent ) {
			ent->PostEventMS( &EV_Remove, 0 );
		}
		return;
	}
	idProjectile *proj = static_cast<idProjectile *>( ent );
	proj->Create( owner, start, dir );
	if ( proj->IsType( etqwProjectile::Type ) ) {
		static_cast< etqwProjectile * >( proj )->SetEnemy( enemy );
	}
	proj->Launch( start, dir, vec3_origin, 0.0f, 1.0f, 1.0f );
}

enum {
	ETQW_GUI_BASE,
	ETQW_GUI_CLIP,
	ETQW_GUI_LIGHTNING,
	ETQW_GUI_FISTS,
	ETQW_GUI_GRENADE
};

enum {
	ETQW_GUI_SIGHTS_NONE,
	ETQW_GUI_SIGHTS_IRON,
	ETQW_GUI_SIGHTS_SCOPE,
	ETQW_GUI_SIGHTS_LAUNCHER
};

enum {
	ETQW_GUI_AMMO_NONE,
	ETQW_GUI_AMMO_CLIP,
	ETQW_GUI_AMMO_STROYENT
};

typedef struct etqwGuiTraits_s {
	const char *	scriptObject;
	int				kind;
	int				sights;
	int				ammoCheck;
	bool			heat;
	bool			lowerKillsHeat;
	bool			energy;
	bool			range;
	bool			energyBar;
	bool			singleFireRate;
} etqwGuiTraits_t;

static const etqwGuiTraits_t etqwGuiTraits[] = {
	{ "weapon_assaultrifle",		ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_IRON,		ETQW_GUI_AMMO_CLIP,		false,	true,	false,	false,	false,	false },
	{ "weapon_assaultrifle_gren",	ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_LAUNCHER,	ETQW_GUI_AMMO_CLIP,		false,	true,	false,	false,	false,	false },
	{ "weapon_assaultrifle_scope",	ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_SCOPE,		ETQW_GUI_AMMO_CLIP,		false,	true,	false,	true,	false,	false },
	{ "weapon_blaster",				ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_IRON,		ETQW_GUI_AMMO_NONE,		true,	true,	false,	false,	true,	true },
	{ "weapon_gpmg",				ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_IRON,		ETQW_GUI_AMMO_CLIP,		false,	true,	false,	false,	false,	false },
	{ "weapon_hyperblaster",		ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_IRON,		ETQW_GUI_AMMO_STROYENT,	true,	true,	false,	false,	false,	false },
	{ "weapon_lacerator",			ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_IRON,		ETQW_GUI_AMMO_STROYENT,	true,	true,	false,	false,	false,	false },
	{ "weapon_lacerator_scope",		ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_SCOPE,		ETQW_GUI_AMMO_STROYENT,	true,	true,	false,	true,	false,	false },
	{ "weapon_railchucker",			ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_LAUNCHER,	ETQW_GUI_AMMO_STROYENT,	true,	true,	false,	false,	false,	false },
	{ "weapon_law",					ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_SCOPE,		ETQW_GUI_AMMO_CLIP,		false,	false,	false,	false,	false,	false },
	{ "weapon_obliterator",			ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_SCOPE,		ETQW_GUI_AMMO_CLIP,		false,	false,	false,	false,	false,	false },
	{ "weapon_machinepistol",		ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_IRON,		ETQW_GUI_AMMO_CLIP,		false,	true,	false,	false,	false,	false },
	{ "weapon_nailgun",				ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_IRON,		ETQW_GUI_AMMO_STROYENT,	true,	true,	false,	false,	false,	false },
	{ "weapon_pistol",				ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_IRON,		ETQW_GUI_AMMO_CLIP,		false,	true,	false,	false,	false,	true },
	{ "weapon_pistol_akimbo",		ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_NONE,		ETQW_GUI_AMMO_CLIP,		false,	true,	false,	false,	false,	true },
	{ "weapon_railgun",				ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_SCOPE,		ETQW_GUI_AMMO_STROYENT,	false,	true,	true,	true,	false,	true },
	{ "weapon_shotgun",				ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_IRON,		ETQW_GUI_AMMO_CLIP,		false,	true,	false,	false,	false,	false },
	{ "weapon_sniperrifle",			ETQW_GUI_CLIP,		ETQW_GUI_SIGHTS_SCOPE,		ETQW_GUI_AMMO_CLIP,		false,	true,	false,	true,	false,	true },
	{ "weapon_lightningpistol",		ETQW_GUI_LIGHTNING,	ETQW_GUI_SIGHTS_IRON,		ETQW_GUI_AMMO_CLIP,		true,	true,	false,	false,	false,	false },
	{ "weapon_fists",				ETQW_GUI_FISTS,		ETQW_GUI_SIGHTS_NONE,		ETQW_GUI_AMMO_NONE,		false,	false,	false,	false,	true,	false },
	{ "weapon_grenade",				ETQW_GUI_GRENADE,	ETQW_GUI_SIGHTS_NONE,		ETQW_GUI_AMMO_NONE,		false,	false,	false,	false,	false,	false },
	{ NULL,							ETQW_GUI_BASE,		ETQW_GUI_SIGHTS_NONE,		ETQW_GUI_AMMO_NONE,		false,	false,	false,	false,	false,	false }
};

static idEntityPtr< idWeapon > etqwGuiViewWeapon;

static const etqwGuiTraits_t &GuiTraits( const idDict &args ) {
	const char *scriptObject = args.GetString( "weapon_scriptobject" );
	int i;
	for ( i = 0; etqwGuiTraits[ i ].scriptObject != NULL; i++ ) {
		if ( !idStr::Icmp( etqwGuiTraits[ i ].scriptObject, scriptObject ) ) {
			break;
		}
	}
	return etqwGuiTraits[ i ];
}

static idPlayer *GuiLocalViewPlayer( void ) {
	idPlayer *localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		return NULL;
	}
	if ( localPlayer->spectating && localPlayer->spectator != localPlayer->entityNumber && localPlayer->spectator >= 0 && localPlayer->spectator < MAX_CLIENTS ) {
		idEntity *followed = gameLocal.entities[ localPlayer->spectator ];
		if ( followed != NULL && followed->IsType( idPlayer::Type ) ) {
			return static_cast< idPlayer * >( followed );
		}
	}
	return localPlayer;
}

bool idWeapon::EtqwGuiShouldRun( void ) const {
	if ( owner == NULL || gameLocal.GameState() == GAMESTATE_SHUTDOWN ) {
		return false;
	}
	return owner == GuiLocalViewPlayer();
}

void idWeapon::EtqwGuiUpdateCrosshair( void ) {
	if ( !EtqwGuiShouldRun() || Etqw_PlayerProxy( owner ) != NULL ) {
		return;
	}
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponShowAllAmmo", spawnArgs.GetFloat( "show_all_ammo", "0" ) == 1.0f ? 1.0f : 0.0f );
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponShowClip", spawnArgs.GetFloat( "hide_clip", "0" ) != 1.0f ? 1.0f : 0.0f );
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponHideAmmo", spawnArgs.GetFloat( "hide_ammo", "0" ) != 0.0f ? 1.0f : 0.0f );
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponNeedsAmmoBox", spawnArgs.GetFloat( "needsAmmoBox", "1" ) != 0.0f ? 1.0f : 0.0f );
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponShowCustom", 0.0f );
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponShowCharge", spawnArgs.GetFloat( "show_charge", "0" ) != 0.0f ? 1.0f : 0.0f );
	if ( spawnArgs.GetFloat( "no_energy_segments", "0" ) == 0.0f ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.energySegments", ( spawnArgs.GetFloat( "charge_per_use", "10" ) / 100.0f ) * 100.0f );
	}
	const char *primary = spawnArgs.GetString( "crosshair", "small" );
	if ( etqwGuiSights ) {
		UI_SetGUIString( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponCrosshair", spawnArgs.GetString( "crosshair_secondary", primary ) );
	} else {
		UI_SetGUIString( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponCrosshair", primary );
	}
}

void idWeapon::EtqwGuiHideSights( bool hidden ) {
	if ( hidden == etqwGuiSightsHidden ) {
		return;
	}
	etqwGuiSightsHidden = hidden;
	if ( hidden && owner != NULL && !owner->GetUserInfo()->GetBool( "ui_showGun", "1" ) ) {
		return;
	}
	if ( spawnArgs.GetFloat( "hide_crosshair", "1" ) == 0.0f || !EtqwGuiShouldRun() ) {
		return;
	}
	float count = UI_GetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.hideCrosshairCounter" );
	if ( hidden ) {
		count = count + 1.0f;
	} else {
		count = count - 1.0f;
		if ( count < 0.0f ) {
			count = 0.0f;
		}
	}
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.hideCrosshairCounter", count );
}

void idWeapon::EtqwGuiLocalSights( bool enabled ) {
	if ( enabled == etqwGuiSightsLocal ) {
		return;
	}
	if ( enabled ) {
		if ( owner == NULL || owner != GuiLocalViewPlayer() ) {
			return;
		}
		etqwGuiSightsLocal = true;
		EtqwGuiHideSights( true );
	} else {
		etqwGuiSightsLocal = false;
		EtqwGuiHideSights( false );
	}
}

void idWeapon::EtqwGuiHeatThread( bool enabled ) {
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.showHeat", 0.0f );
	etqwGuiHeat = false;
	if ( enabled ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.showHeat", 1.0f );
		etqwGuiHeat = true;
	}
}

void idWeapon::EtqwGuiSetSights( bool enabled ) {
	const etqwGuiTraits_t &traits = GuiTraits( spawnArgs );
	if ( traits.sights != ETQW_GUI_SIGHTS_IRON && traits.sights != ETQW_GUI_SIGHTS_SCOPE ) {
		return;
	}
	if ( enabled == etqwGuiSights ) {
		if ( traits.sights == ETQW_GUI_SIGHTS_SCOPE ) {
			EtqwGuiUpdateCrosshair();
		}
		return;
	}
	etqwGuiSights = enabled;
	EtqwGuiLocalSights( enabled );
	EtqwGuiUpdateCrosshair();
}

void idWeapon::EtqwGuiBecomeView( void ) {
	const etqwGuiTraits_t &traits = GuiTraits( spawnArgs );
	if ( etqwGuiSights ) {
		EtqwGuiLocalSights( true );
	}
	if ( traits.heat && EtqwGuiShouldRun() && traits.sights != ETQW_GUI_SIGHTS_LAUNCHER ) {
		EtqwGuiHeatThread( true );
	}
	EtqwGuiUpdateCrosshair();
}

void idWeapon::EtqwGuiFinishView( void ) {
	const etqwGuiTraits_t &traits = GuiTraits( spawnArgs );
	if ( traits.sights == ETQW_GUI_SIGHTS_LAUNCHER ) {
		EtqwGuiLocalSights( false );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponReloadTime", 0.0f );
		return;
	}
	if ( traits.kind == ETQW_GUI_CLIP || traits.kind == ETQW_GUI_LIGHTNING ) {
		EtqwGuiHeatThread( false );
	}
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponReloadTime", 0.0f );
	UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.cooling", 0.0f );
	EtqwGuiLocalSights( false );
}

void idWeapon::EtqwGuiInit( void ) {
	const etqwGuiTraits_t &traits = GuiTraits( spawnArgs );
	etqwGuiSights = false;
	etqwGuiSightsLocal = false;
	etqwGuiSightsHidden = false;
	etqwGuiHeat = false;
	etqwGuiEnergy = false;
	etqwGuiCooling = false;
	etqwGuiProxy = owner != NULL && Etqw_PlayerProxy( owner ) != NULL;
	etqwGuiSingleReload = false;

	bool isLocal = owner != NULL && owner == gameLocal.GetLocalPlayer();
	if ( traits.energy ) {
		if ( isLocal ) {
			UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.showHeat", 1.0f );
		}
		etqwGuiEnergy = EtqwGuiShouldRun();
	}
	if ( traits.range && isLocal ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.distance", -2.0f );
	}
	if ( traits.energyBar && ( traits.kind != ETQW_GUI_FISTS || EtqwGuiShouldRun() ) ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.energyBarCharge", 1.0f );
	}
	EtqwGuiUpdateCrosshair();
	if ( traits.kind == ETQW_GUI_GRENADE && EtqwGuiShouldRun() ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.showUseCount", 1.0f );
	}
}

void idWeapon::EtqwGuiDestroy( void ) {
	const etqwGuiTraits_t &traits = GuiTraits( spawnArgs );
	if ( etqwGuiViewWeapon.GetEntity() == this ) {
		etqwGuiViewWeapon = NULL;
	}
	bool run = EtqwGuiShouldRun();
	if ( traits.energy && run ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.showHeat", 0.0f );
	}
	if ( traits.kind == ETQW_GUI_CLIP ) {
		if ( traits.sights == ETQW_GUI_SIGHTS_SCOPE && etqwGuiSights ) {
			EtqwGuiSetSights( false );
		}
		EtqwGuiLocalSights( false );
		if ( run ) {
			EtqwGuiHeatThread( false );
		}
	}
	if ( traits.kind == ETQW_GUI_LIGHTNING && run ) {
		EtqwGuiHeatThread( false );
	}
	if ( traits.kind == ETQW_GUI_GRENADE && run ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.showUseCount", 0.0f );
	}
	if ( owner != NULL && run ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponShowAllAmmo", 0.0f );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponShowClip", 1.0f );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponHideAmmo", 0.0f );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponShowCustom", 0.0f );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponNeedsAmmoBox", 0.0f );
		UI_SetGUIString( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponCrosshair", "small" );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponReloadTime", 0.0f );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponLowAmmo", 0.0f );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.energyAvailable", 1.0f );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponShowCharge", 0.0f );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.energySegments", 1.0f );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.cooling", 0.0f );
	}
	EtqwGuiHideSights( false );
	EtqwGuiLocalSights( false );
	etqwGuiSights = false;
	etqwGuiHeat = false;
	etqwGuiEnergy = false;
}

void idWeapon::EtqwGuiRaise( void ) {
	const etqwGuiTraits_t &traits = GuiTraits( spawnArgs );
	if ( traits.heat && EtqwGuiShouldRun() ) {
		EtqwGuiHeatThread( true );
	}
	EtqwGuiUpdateCrosshair();
}

void idWeapon::EtqwGuiLower( void ) {
	const etqwGuiTraits_t &traits = GuiTraits( spawnArgs );
	if ( traits.lowerKillsHeat && EtqwGuiShouldRun() ) {
		EtqwGuiHeatThread( false );
	}
	EtqwGuiSetSights( false );
}

void idWeapon::EtqwGuiReload( bool start ) {
	if ( !EtqwGuiShouldRun() ) {
		return;
	}
	if ( start ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponReloadTime", MS2SEC( Max( 0, animDoneTime - gameLocal.time ) ) );
	} else {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponReloadTime", 0.0f );
	}
}

void idWeapon::EtqwGuiFire( void ) {
	const etqwGuiTraits_t &traits = GuiTraits( spawnArgs );
	bool run = EtqwGuiShouldRun();
	if ( traits.ammoCheck != ETQW_GUI_AMMO_NONE ) {
		int count = traits.ammoCheck == ETQW_GUI_AMMO_CLIP ? ammoClip : EtqwScriptAmmoAvailable();
		if ( count == spawnArgs.GetFloat( "low_ammo", "3" ) && run ) {
			UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponLowAmmo", 1.0f );
		}
	}
	if ( traits.kind == ETQW_GUI_CLIP && spawnArgs.GetFloat( "show_single_reload_time", "0" ) != 0.0f && run ) {
		if ( etqwGuiSingleReload ) {
			UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponReloadTime", 0.0f );
		}
		etqwGuiSingleReload = true;
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponReloadTime", traits.singleFireRate ? spawnArgs.GetFloat( "fire_rate", "0.2" ) : 0.15f );
	}
	if ( traits.kind == ETQW_GUI_GRENADE && run ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponGrenadeExpireTime", 0.0f );
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponGrenadeExpireTime", 4.0f );
	}
}

void idWeapon::EtqwGuiThink( void ) {
	const etqwGuiTraits_t &traits = GuiTraits( spawnArgs );
	bool run = EtqwGuiShouldRun();

	if ( run && etqwGuiViewWeapon.GetEntity() != this ) {
		idWeapon *old = etqwGuiViewWeapon.GetEntity();
		if ( old != NULL ) {
			old->EtqwGuiFinishView();
		}
		etqwGuiViewWeapon = this;
		EtqwGuiBecomeView();
	} else if ( !run && etqwGuiViewWeapon.GetEntity() == this ) {
		etqwGuiViewWeapon = NULL;
		EtqwGuiFinishView();
	}

	bool proxy = owner != NULL && Etqw_PlayerProxy( owner ) != NULL;
	if ( etqwGuiProxy && !proxy ) {
		EtqwGuiUpdateCrosshair();
	}
	etqwGuiProxy = proxy;

	bool cooling = traits.heat && etqwOverheated;
	if ( cooling != etqwGuiCooling ) {
		etqwGuiCooling = cooling;
		if ( run ) {
			UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.cooling", cooling ? 1.0f : 0.0f );
		}
	}

	if ( etqwGuiSingleReload && gameLocal.time > etqwNextFire && run ) {
		etqwGuiSingleReload = false;
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "gameHud.weaponReloadTime", 0.0f );
	}

	if ( etqwGuiHeat ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.heat", 1.0f - idMath::ClampFloat( 0.0f, 1.0f, etqwHeat ) );
	}

	if ( etqwGuiEnergy ) {
		float energy = 1.0f;
		if ( etqwNextFire > 0 ) {
			energy = MS2SEC( gameLocal.time - ( etqwNextFire - etqwFireRate ) ) / spawnArgs.GetFloat( "recharge_time", "2" );
		}
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.heat", idMath::ClampFloat( 0.0f, 1.0f, energy ) );
	}

	bool idle = etqwState == ETQW_WS_IDLE || ( etqwState == ETQW_WS_FIRE && traits.kind == ETQW_GUI_CLIP );
	if ( run && idle && !etqwOverheated && traits.kind != ETQW_GUI_BASE ) {
		UI_SetGUIFloat( UI_GUI_GLOBALS_HANDLE, "weapons.energyAvailable", 1.0f );
	}
}
