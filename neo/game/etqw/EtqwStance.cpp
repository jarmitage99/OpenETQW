#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "framework/DeclTable.h"
#include "framework/DeclEntityDef.h"
#include "Game_local.h"
#include "Player.h"
#include "gamesys/SysCvar.h"
#include "physics/Physics_Player.h"

#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwVehicleView.h"
#include "etqw/EtqwRequirements.h"

float Etqw_TableLookup( const idDeclTable* table, float index );

static const float ETQW_EYE_CHANGE_RATE = 180.0f;

struct etqwPlayerStance_t {
	bool					eyeProne;
	bool					crouched;
	bool					changing;
	bool					fromCrouch;
	int						changeTime;
	int						changeDuration;
	idVec2					changeStart;
	float					eyeForward;
	idVec3					orientator;
	idMat3					orientation;
};

static etqwPlayerStance_t	playerStances[ MAX_CLIENTS ];

static etqwPlayerStance_t* PlayerStance( const idPlayer* player ) {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return NULL;
	}
	return &playerStances[ player->entityNumber ];
}

static idPhysics_Player* PlayerPhysics( const idPlayer* player ) {
	return static_cast< idPhysics_Player* >( const_cast< idPlayer* >( player )->GetPlayerPhysics() );
}

static const idDict* WeaponDict( const idPlayer* player, int num ) {
	if ( num < 0 || num >= MAX_WEAPONS ) {
		return NULL;
	}
	const char* def = player->spawnArgs.GetString( va( "def_weapon%d", num ) );
	if ( !def[ 0 ] ) {
		return NULL;
	}
	return gameLocal.FindEntityDefDict( def, false );
}

bool Etqw_PlayerInhibitProne( idPlayer* player ) {
	const idDict* dict = WeaponDict( player, player->EtqwIdealWeapon() );
	return dict != NULL && !dict->GetBool( "allow_prone", "1" );
}

bool Etqw_PlayerCanSelectWeapon( idPlayer* player, int num ) {
	const idDict* dict = WeaponDict( player, num );
	if ( dict == NULL ) {
		return true;
	}
	if ( !dict->GetBool( "weapon_change_allowed", "1" ) ) {
		return false;
	}
	const char* requirement = dict->GetString( "require_use" );
	return !requirement[ 0 ] || Etqw_CheckRequirements( requirement, player, NULL );
}

bool Etqw_PlayerWeaponChangeAllowed( idPlayer* player ) {
	const idDict* dict = WeaponDict( player, player->EtqwCurrentWeapon() );
	return dict == NULL || dict->GetBool( "weapon_change_allowed", "1" );
}

bool Etqw_PlayerSlotHasAmmo( idPlayer* player, int slot ) {
	const idDeclEntityDef* def = gameLocal.FindEntityDef( player->spawnArgs.GetString( va( "def_weapon%d", slot ) ), false );
	if ( def == NULL ) {
		return false;
	}
	int required = def->dict.GetInt( "ammoRequired" );
	if ( required <= 0 ) {
		return true;
	}
	const char* type = def->dict.GetString( "etqw_ammo_type" );
	idWeapon* weapon = player->weapon.GetEntity();
	const char* currentDef = player->spawnArgs.GetString( va( "def_weapon%d", player->EtqwCurrentWeapon() ) );
	const idDeclEntityDef* current = gameLocal.FindEntityDef( currentDef, false );
	if ( weapon != NULL && current != NULL && idStr::Cmp( current->dict.GetString( "etqw_ammo_type" ), type ) == 0 ) {
		int available = weapon->AmmoAvailable();
		return available < 0 || available >= required;
	}
	const idKeyValue* pool = player->etqwAmmo.FindKey( type );
	return pool == NULL || atoi( pool->GetValue() ) >= required;
}

int Etqw_PlayerFindBestWeapon( idPlayer* player, bool allowCurrent ) {
	bool ignoreExplosive = player->GetUserInfo()->GetBool( "ui_ignoreExplosiveWeapons", "1" );
	int bestIndex = -1;
	int bestRank = 9999;
	for ( int i = 0; i < MAX_WEAPONS; i++ ) {
		if ( !allowCurrent && ( i == player->EtqwIdealWeapon() || i == player->EtqwCurrentWeapon() ) ) {
			continue;
		}
		if ( ( player->inventory.weapons & ( 1 << i ) ) == 0 ) {
			continue;
		}
		const idDict* dict = WeaponDict( player, i );
		if ( dict == NULL || !Etqw_PlayerCanSelectWeapon( player, i ) ) {
			continue;
		}
		if ( dict->GetBool( "weapon_menu_ignore" ) ) {
			continue;
		}
		if ( ignoreExplosive && dict->GetBool( "autoswitch_isexplosive" ) ) {
			continue;
		}
		int rank = dict->GetInt( "autoswitch_priority" );
		if ( rank < bestRank && rank > 0 && Etqw_PlayerSlotHasAmmo( player, i ) ) {
			bestIndex = i;
			bestRank = rank;
		}
	}
	return bestIndex;
}

void Etqw_PlayerProneFailed( idPlayer* player ) {
	const idDict* dict = WeaponDict( player, player->EtqwIdealWeapon() );
	const char* name = player->spawnArgs.GetString( "tt_prone_failed" );
	if ( dict != NULL && !dict->GetBool( "allow_prone", "1" ) ) {
		name = dict->GetString( "tt_prone_failed" );
	}
	declType_t type = declManager->GetDeclTypeFromName( "toolTip" );
	const idDecl* toolTip = type != DECL_MAX_TYPES && name[ 0 ] ? declManager->FindType( type, name, false ) : NULL;
	if ( toolTip != NULL ) {
		Etqw_HudSendToolTip( player, toolTip->Index() );
	}
}

void Etqw_PlayerTryProne( idPlayer* player ) {
	if ( player->spectating || player->health <= 0 || player->GetBindMaster() != NULL ) {
		return;
	}
	if ( !PlayerPhysics( player )->TryProne() ) {
		Etqw_PlayerProneFailed( player );
	}
}

void Etqw_PlayerStanceSpawned( idPlayer* player ) {
	idPhysics_Player* physics = PlayerPhysics( player );
	physics->SetProneTime( idPhysics_Player::PT_CROUCH_TO_PRONE, player->spawnArgs.GetInt( "prone_crouch_to_prone_time", "1500" ) );
	physics->SetProneTime( idPhysics_Player::PT_PRONE_TO_CROUCH, player->spawnArgs.GetInt( "prone_prone_to_crouch_time", "1500" ) );
	physics->SetProneTime( idPhysics_Player::PT_STAND_TO_PRONE, player->spawnArgs.GetInt( "prone_stand_to_prone_time", "3000" ) );
	physics->SetProneTime( idPhysics_Player::PT_PRONE_TO_STAND, player->spawnArgs.GetInt( "prone_prone_to_stand_time", "3000" ) );
	physics->ResetProne();
	etqwPlayerStance_t* stance = PlayerStance( player );
	if ( stance != NULL ) {
		memset( stance, 0, sizeof( *stance ) );
		stance->orientator.Set( 0.0f, 0.0f, 1.0f );
		stance->orientation.Identity();
	}
}

bool Etqw_PlayerUpdateStanceEye( idPlayer* player, float newEyeHeight ) {
	etqwPlayerStance_t* stance = PlayerStance( player );
	if ( stance == NULL ) {
		return false;
	}
	idPhysics_Player* physics = PlayerPhysics( player );
	bool prone = physics->IsProne() && player->health > 0 && !player->spectating;
	idVec2 current( stance->eyeForward, player->EyeHeight() );
	if ( prone && !stance->eyeProne ) {
		stance->changing = true;
		stance->fromCrouch = stance->crouched;
		stance->changeTime = gameLocal.time;
		stance->changeStart = current;
		stance->changeDuration = physics->GetProneTime( stance->fromCrouch ? idPhysics_Player::PT_CROUCH_TO_PRONE : idPhysics_Player::PT_STAND_TO_PRONE );
	} else if ( !prone && stance->eyeProne ) {
		stance->changing = true;
		stance->changeTime = gameLocal.time;
		stance->changeStart = current;
		stance->changeDuration = SEC2MS( idMath::Fabs( newEyeHeight - current.y ) / ETQW_EYE_CHANGE_RATE );
	}
	stance->eyeProne = prone;
	stance->crouched = physics->IsCrouching();
	if ( !stance->changing ) {
		if ( !prone ) {
			return false;
		}
		stance->eyeForward = pm_proneviewdistance.GetFloat();
		player->SetEyeHeight( pm_proneviewheight.GetFloat() );
		return true;
	}
	idVec2 target( 0.0f, newEyeHeight );
	if ( prone ) {
		target.Set( pm_proneviewdistance.GetFloat(), pm_proneviewheight.GetFloat() );
	}
	float elapsed = 1.0f;
	if ( stance->changeDuration > 0 ) {
		elapsed = Min( ( gameLocal.time - stance->changeTime ) / static_cast< float >( stance->changeDuration ), 1.0f );
	}
	if ( prone ) {
		const char* tableName = player->spawnArgs.GetString( stance->fromCrouch ? "prone_eye_from_crouch" : "prone_eye_from_standing" );
		const idDeclTable* table = static_cast< const idDeclTable* >( declManager->FindType( DECL_TABLE, tableName, false ) );
		elapsed = table != NULL ? Etqw_TableLookup( table, elapsed ) : 1.0f;
	}
	idVec2 eye = stance->changeStart + ( target - stance->changeStart ) * elapsed;
	stance->eyeForward = eye.x;
	player->SetEyeHeight( eye.y );
	if ( gameLocal.time >= stance->changeTime + stance->changeDuration ) {
		stance->changing = false;
	}
	return true;
}

static float FrameLerp( float fraction ) {
	return 1.0f - idMath::Pow( 1.0f - fraction, gameLocal.msec * 30.0f / 1000.0f );
}

static bool RemoteGroundNormal( idPlayer* player, idPhysics_Player* physics, idVec3& normal ) {
	if ( !gameLocal.isClient || player == gameLocal.GetLocalPlayer() ) {
		normal = physics->GetGroundNormal();
		return physics->IsGrounded();
	}
	const idVec3& origin = physics->GetOrigin();
	trace_t trace;
	gameLocal.clip.TracePoint( trace, origin + idVec3( 0.0f, 0.0f, 4.0f ), origin - idVec3( 0.0f, 0.0f, 16.0f ), MASK_PLAYERSOLID, player );
	if ( trace.fraction >= 1.0f ) {
		return false;
	}
	normal = trace.c.normal;
	return true;
}

void Etqw_PlayerOrientModel( idPlayer* player, idMat3& viewAxis ) {
	etqwPlayerStance_t* stance = PlayerStance( player );
	if ( stance == NULL ) {
		return;
	}
	if ( stance->orientator.LengthSqr() == 0.0f ) {
		stance->orientator.Set( 0.0f, 0.0f, 1.0f );
		stance->orientation.Identity();
	}
	if ( gameLocal.isNewFrame ) {
		idPhysics_Player* physics = PlayerPhysics( player );
		idVec3 oldOrientator = stance->orientator;
		idVec3 upVec( 0.0f, 0.0f, 1.0f );
		idVec3 groundNormal;
		if ( physics->OnLadder() || player->health <= 0 ) {
			stance->orientator = upVec;
		} else if ( physics->IsProne() && RemoteGroundNormal( player, physics, groundNormal ) ) {
			stance->orientator.Lerp( stance->orientator, groundNormal, FrameLerp( 0.05f ) );
			stance->orientator.FixDenormals();
		} else {
			stance->orientator.Lerp( stance->orientator, upVec, FrameLerp( 0.25f ) );
			stance->orientator.FixDenormals();
		}
		if ( !oldOrientator.Compare( stance->orientator, 0.001f ) ) {
			stance->orientator.NormalizeFast();
			stance->orientation.Identity();
			stance->orientation[ 0 ] -= ( stance->orientation[ 0 ] * stance->orientator ) * stance->orientator;
			stance->orientation[ 0 ].NormalizeFast();
			stance->orientation[ 1 ] -= ( stance->orientation[ 1 ] * stance->orientator ) * stance->orientator;
			stance->orientation[ 1 ].NormalizeFast();
			stance->orientation[ 2 ].Cross( stance->orientation[ 0 ], stance->orientation[ 1 ] );
		}
	}
	viewAxis *= stance->orientation;
}

idVec3 Etqw_PlayerProneModelOffset( const idPlayer* player ) {
	idPhysics_Player* physics = PlayerPhysics( player );
	return physics->IsProne() ? physics->GetProneOffset() : vec3_zero;
}

float Etqw_PlayerEyeForward( const idPlayer* player ) {
	const etqwPlayerStance_t* stance = PlayerStance( player );
	return stance != NULL ? stance->eyeForward : 0.0f;
}

void Etqw_PlayerClampProneAngles( idPlayer* player, idAngles& viewAngles, const idAngles& oldViewAngles ) {
	idPhysics_Player* physics = PlayerPhysics( player );
	if ( !physics->IsProne() || player->health <= 0 ) {
		return;
	}
	if ( viewAngles.pitch > pm_maxproneviewpitch.GetFloat() ) {
		viewAngles.pitch = pm_maxproneviewpitch.GetFloat();
	} else if ( viewAngles.pitch < pm_minproneviewpitch.GetFloat() ) {
		viewAngles.pitch = pm_minproneviewpitch.GetFloat();
	}
	if ( gameLocal.time < physics->GetProneChangeEndTime() || ( physics->ProneCheck( physics->GetOrigin(), viewAngles ) & PR_FAILED ) ) {
		viewAngles.yaw = oldViewAngles.yaw;
		return;
	}
	etqwAngleClamp_t clamp;
	clamp.Clear();
	clamp.limitRate = player->spawnArgs.GetFloat( "prone_clamp_pitch_rate", "0", clamp.rate[ 0 ] );
	clamp.rate[ 1 ] = clamp.rate[ 0 ];
	Etqw_ClampAngle( viewAngles, oldViewAngles, clamp, 0, gameLocal.msec );
	clamp.Clear();
	clamp.limitRate = player->spawnArgs.GetFloat( "prone_clamp_yaw_rate", "0", clamp.rate[ 0 ] );
	clamp.rate[ 1 ] = clamp.rate[ 0 ];
	Etqw_ClampAngle( viewAngles, oldViewAngles, clamp, 1, gameLocal.msec );
}

void idPlayer::EtqwUpdateCombatModel( void ) {
	bool wantCombatModel = health <= 0 || physicsObj.IsProne() || physicsObj.GetLeanOffset() != 0.0f || physicsObj.GetProneChangeEndTime() != 0;
	if ( wantCombatModel ) {
		if ( combatModel == NULL ) {
			SetCombatModel();
		}
	} else if ( combatModel != NULL ) {
		delete combatModel;
		combatModel = NULL;
		combatModelContents = 0;
	}
}

void Etqw_PlayerLeanView( const idPlayer* player, idVec3& origin, idAngles& angles ) {
	float leanOffset = PlayerPhysics( player )->GetLeanOffset();
	if ( leanOffset == 0.0f ) {
		return;
	}
	angles.roll += leanOffset * 0.5f;
	idVec3 right;
	angles.ToVectors( NULL, &right, NULL );
	origin += right * leanOffset;
}
