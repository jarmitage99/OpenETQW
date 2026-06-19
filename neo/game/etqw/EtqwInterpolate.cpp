#include "sys/platform.h"
#include "idlib/math/Quat.h"
#include "framework/CVarSystem.h"
#include "renderer/RenderWorld.h"
#include "Game_local.h"
#include "Player.h"
#include "gamesys/SysCvar.h"
#include "bse/BSE.h"

#include "etqw/EtqwAor.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwMenus.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwVehicle.h"

idCVar g_interpolate( "g_interpolate", "1", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE, "Draws entities and the view between the last two game frames, smooths the 30 Hz vehicles and frames that run zero or two game frames" );
idCVar g_mouseLookPerFrame( "g_mouseLookPerFrame", "1", CVAR_GAME | CVAR_BOOL | CVAR_ARCHIVE, "Turns the view and the view weapon by the mouse motion of every drawn frame instead of once per game frame" );

static const int	ETQW_INTERP_MAX_GAP			= 50;
static const float	ETQW_INTERP_SNAP_DIST		= 512.0f;

static const int	ETQW_INTERP_KEEP_MSEC		= 100;

static const float	ETQW_VIEW_ERROR_MSEC		= 100.0f;
static const float	ETQW_VIEW_ERROR_MIN			= 0.01f;
static const float	ETQW_VIEW_ERROR_MAX			= 64.0f;

static const int	ETQW_SNAPSHOT_SAMPLES		= 16;
static const float	ETQW_SNAPSHOT_DELAY			= 100.0f;
static const float	ETQW_SNAPSHOT_DELAY_MAX		= 800.0f;
static const float	ETQW_SNAPSHOT_INTERVAL_RATE	= 0.05f;
static const float	ETQW_SNAPSHOT_CLOCK_SNAP	= 250.0f;
static const float	ETQW_SNAPSHOT_CLOCK_RATE	= 0.1f;

typedef struct etqwSnapshotTrack_s {
	const idEntity *		ent;
	int						entityNum;
	int						spawnId;
	int						count;
	float					gap;
	int						time[ ETQW_SNAPSHOT_SAMPLES ];
	idVec3					origin[ ETQW_SNAPSHOT_SAMPLES ];
	idQuat					axis[ ETQW_SNAPSHOT_SAMPLES ];
} etqwSnapshotTrack_t;

static const int			ETQW_SNAPSHOT_VEHICLES		= 64;

static etqwSnapshotTrack_t	etqwSnapshotTracks[ MAX_CLIENTS + ETQW_SNAPSHOT_VEHICLES ];
static float				etqwSnapshotClock = 0.0f;
static bool					etqwSnapshotClockValid = false;
static int					etqwSnapshotLastTime = 0;
static float				etqwSnapshotInterval = 0.0f;
static float				etqwSnapshotJitter = 0.0f;

static idLinkList<idEntity>	etqwInterpEntities;
static etqwInterpState_t	etqwViewInterp;
static int					etqwViewInterpEntity = -1;
static int					etqwInterpDrawFrame = 0;
static float				etqwInterpDrawMsec = 0.0f;

static bool					etqwPreviewValid = false;
static idAngles				etqwPreviewAngles;
static bool					etqwViewTurn = false;
static idVec3				etqwViewTurnOrigin;
static idMat3				etqwViewTurnFrom;
static idMat3				etqwViewTurnTo;
static idVec3				etqwViewError;
static float				etqwViewErrorTime = 0.0f;
static idVec3				etqwViewShift;

static void Etqw_InterpolateReset( etqwInterpState_t &state, const idEntity *parent, const idVec3 &origin, const idMat3 &axis ) {
	state.origin[ 0 ] = origin;
	state.origin[ 1 ] = origin;
	state.axis[ 0 ] = axis;
	state.axis[ 1 ] = axis;
	state.time[ 0 ] = gameLocal.time - gameLocal.msec;
	state.time[ 1 ] = gameLocal.time;
	state.parent = parent;
	state.valid = true;
}

static void Etqw_InterpolateStore( etqwInterpState_t &state, const idEntity *parent, const idVec3 &origin, const idMat3 &axis ) {
	if ( !state.valid || state.parent != parent ) {
		Etqw_InterpolateReset( state, parent, origin, axis );
		return;
	}
	if ( origin == state.origin[ 1 ] && axis == state.axis[ 1 ] ) {
		return;
	}
	if ( ( origin - state.origin[ 1 ] ).LengthSqr() > Square( ETQW_INTERP_SNAP_DIST ) ) {
		Etqw_InterpolateReset( state, parent, origin, axis );
		return;
	}
	state.origin[ 0 ] = state.origin[ 1 ];
	state.axis[ 0 ] = state.axis[ 1 ];
	if ( gameLocal.time - state.time[ 1 ] > ETQW_INTERP_MAX_GAP ) {
		state.time[ 0 ] = gameLocal.time - gameLocal.msec;
	} else {
		state.time[ 0 ] = state.time[ 1 ];
	}
	state.origin[ 1 ] = origin;
	state.axis[ 1 ] = axis;
	state.time[ 1 ] = gameLocal.time;
}

static const idEntity *Etqw_InterpolateLocal( const idEntity *parent, idVec3 &origin, idMat3 &axis ) {
	if ( parent == NULL || const_cast<idEntity *>( parent )->GetModelDefHandle() == -1 ) {
		return NULL;
	}
	const renderEntity_t *parentEntity = const_cast<idEntity *>( parent )->GetRenderEntity();
	const idMat3 inverse = parentEntity->axis.Transpose();
	origin = ( origin - parentEntity->origin ) * inverse;
	axis = axis * inverse;
	return parent;
}

static bool Etqw_InterpolateBlend( const etqwInterpState_t &state, idVec3 &origin, idMat3 &axis ) {
	const int interval = state.time[ 1 ] - state.time[ 0 ];
	float f = 1.0f;
	if ( interval > 0 ) {
		f = ( gameLocal.time - state.time[ 1 ] + etqwInterpDrawMsec ) / interval;
	}
	if ( f >= 1.0f ) {
		origin = state.origin[ 1 ];
		axis = state.axis[ 1 ];
		return false;
	}
	f = Max( f, 0.0f );
	origin = state.origin[ 0 ] + f * ( state.origin[ 1 ] - state.origin[ 0 ] );
	idQuat q;
	q.Slerp( state.axis[ 0 ].ToQuat(), state.axis[ 1 ].ToQuat(), f );
	axis = q.ToMat3();
	return true;
}

static bool Etqw_InterpolateResolve( idEntity *ent, idVec3 &origin, idMat3 &axis );

static bool Etqw_InterpolateCompose( const etqwInterpState_t &state, const idEntity *parent, idVec3 &origin, idMat3 &axis ) {
	bool moving = Etqw_InterpolateBlend( state, origin, axis );
	if ( state.parent == NULL ) {
		return moving;
	}
	if ( parent != state.parent ) {
		return false;
	}
	idEntity *master = const_cast<idEntity *>( parent );
	if ( master->GetModelDefHandle() == -1 ) {
		return false;
	}
	idVec3 masterOrigin;
	idMat3 masterAxis;
	if ( master->etqwInterp.valid && master->etqwInterpNode.InList() ) {
		moving |= Etqw_InterpolateResolve( master, masterOrigin, masterAxis );
	} else {
		masterOrigin = master->GetRenderEntity()->origin;
		masterAxis = master->GetRenderEntity()->axis;
	}
	if ( !moving ) {
		return false;
	}
	origin = masterOrigin + origin * masterAxis;
	axis = axis * masterAxis;
	return moving;
}

static bool Etqw_SnapshotVehicle( const idEntity *ent ) {
	if ( !ent->IsType( etqwVehicle::Type ) ) {
		return false;
	}
	const idPlayer *local = gameLocal.GetLocalPlayer();
	return local == NULL || local->GetBindMaster() != ent;
}

static const etqwSnapshotTrack_t *Etqw_SnapshotTrack( const idEntity *ent ) {
	if ( !gameLocal.isClient || !g_interpolate.GetBool() || ent->entityNumber == gameLocal.localClientNum ) {
		return NULL;
	}
	const etqwSnapshotTrack_t *track = NULL;
	if ( ent->entityNumber < MAX_CLIENTS ) {
		track = &etqwSnapshotTracks[ ent->entityNumber ];
	} else if ( Etqw_SnapshotVehicle( ent ) ) {
		for ( int i = MAX_CLIENTS; i < MAX_CLIENTS + ETQW_SNAPSHOT_VEHICLES && track == NULL; i++ ) {
			if ( etqwSnapshotTracks[ i ].ent == ent ) {
				track = &etqwSnapshotTracks[ i ];
			}
		}
	}
	if ( track == NULL || track->ent != ent || track->spawnId != gameLocal.spawnIds[ ent->entityNumber ] || track->count < 2 ) {
		return NULL;
	}
	return track;
}

static float Etqw_SnapshotDelay( float gap ) {
	const float delay = Max( 2.0f * ( etqwSnapshotInterval + etqwSnapshotJitter ), gap + etqwSnapshotInterval + 2.0f * etqwSnapshotJitter );
	return idMath::ClampFloat( ETQW_SNAPSHOT_DELAY, ETQW_SNAPSHOT_DELAY_MAX, delay );
}

static void Etqw_SnapshotPose( const etqwSnapshotTrack_t &track, idVec3 &origin, idMat3 &axis ) {
	const float drawTime = gameLocal.realClientTime + etqwInterpDrawMsec + etqwSnapshotClock - Etqw_SnapshotDelay( track.gap );
	const int newest = track.count - 1;
	origin = track.origin[ newest ];
	axis = track.axis[ newest ].ToMat3();
	if ( drawTime >= track.time[ newest ] ) {
		return;
	}
	origin = track.origin[ 0 ];
	axis = track.axis[ 0 ].ToMat3();
	for ( int i = newest; i > 0; i-- ) {
		if ( drawTime < track.time[ i - 1 ] ) {
			continue;
		}
		const idVec3 &from = track.origin[ i - 1 ];
		const idVec3 &to = track.origin[ i ];
		if ( ( to - from ).LengthSqr() > Square( ETQW_INTERP_SNAP_DIST ) ) {
			origin = to;
			axis = track.axis[ i ].ToMat3();
			return;
		}
		const float f = ( drawTime - track.time[ i - 1 ] ) / ( track.time[ i ] - track.time[ i - 1 ] );
		origin = from + f * ( to - from );
		idQuat q;
		q.Slerp( track.axis[ i - 1 ], track.axis[ i ], f );
		axis = q.ToMat3();
		return;
	}
}

static void Etqw_SnapshotAdd( etqwSnapshotTrack_t &track, idEntity *ent, int snapshotTime ) {
	if ( track.ent != ent || track.spawnId != gameLocal.spawnIds[ ent->entityNumber ] ) {
		track.ent = ent;
		track.entityNum = ent->entityNumber;
		track.spawnId = gameLocal.spawnIds[ ent->entityNumber ];
		track.count = 0;
		track.gap = 0.0f;
	}
	if ( track.count > 0 && snapshotTime <= track.time[ track.count - 1 ] ) {
		return;
	}
	if ( track.count > 0 ) {
		const float gap = (float)( snapshotTime - track.time[ track.count - 1 ] );
		if ( gap > track.gap ) {
			track.gap = gap;
		} else {
			track.gap += ETQW_SNAPSHOT_INTERVAL_RATE * ( gap - track.gap );
		}
	}
	if ( track.count == ETQW_SNAPSHOT_SAMPLES ) {
		memmove( track.time, track.time + 1, ( ETQW_SNAPSHOT_SAMPLES - 1 ) * sizeof( track.time[ 0 ] ) );
		memmove( track.origin, track.origin + 1, ( ETQW_SNAPSHOT_SAMPLES - 1 ) * sizeof( track.origin[ 0 ] ) );
		memmove( track.axis, track.axis + 1, ( ETQW_SNAPSHOT_SAMPLES - 1 ) * sizeof( track.axis[ 0 ] ) );
		track.count--;
	}
	track.time[ track.count ] = snapshotTime;
	track.origin[ track.count ] = ent->GetPhysics()->GetOrigin();
	track.axis[ track.count ] = ent->GetPhysics()->GetAxis().ToQuat();
	track.count++;
}

bool Etqw_SnapshotInterpolated( const idEntity *ent ) {
	return Etqw_SnapshotTrack( ent ) != NULL;
}

void Etqw_InterpolateSnapshot( int sequence, int snapshotTime ) {
	if ( etqwSnapshotLastTime > 0 && snapshotTime > etqwSnapshotLastTime ) {
		const float gap = (float)( snapshotTime - etqwSnapshotLastTime );
		if ( etqwSnapshotInterval <= 0.0f ) {
			etqwSnapshotInterval = gap;
		} else {
			etqwSnapshotJitter += ETQW_SNAPSHOT_INTERVAL_RATE * ( idMath::Fabs( gap - etqwSnapshotInterval ) - etqwSnapshotJitter );
			etqwSnapshotInterval += ETQW_SNAPSHOT_INTERVAL_RATE * ( gap - etqwSnapshotInterval );
		}
	}
	etqwSnapshotLastTime = snapshotTime;
	const float clock = (float)( snapshotTime - gameLocal.realClientTime );
	if ( !etqwSnapshotClockValid || idMath::Fabs( clock - etqwSnapshotClock ) > ETQW_SNAPSHOT_CLOCK_SNAP ) {
		etqwSnapshotClock = clock;
		etqwSnapshotClockValid = true;
	} else {
		etqwSnapshotClock += ETQW_SNAPSHOT_CLOCK_RATE * ( clock - etqwSnapshotClock );
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		etqwSnapshotTrack_t &track = etqwSnapshotTracks[ i ];
		idEntity *ent = gameLocal.entities[ i ];
		if ( ent == NULL || i == gameLocal.localClientNum || !ent->IsType( idPlayer::Type ) || ent->snapshotSequence != sequence ) {
			track.ent = NULL;
			track.count = 0;
			continue;
		}
		if ( Etqw_AorDeferred( ent ) ) {
			continue;
		}
		Etqw_SnapshotAdd( track, ent, snapshotTime );
	}
	for ( int i = MAX_CLIENTS; i < MAX_CLIENTS + ETQW_SNAPSHOT_VEHICLES; i++ ) {
		etqwSnapshotTrack_t &track = etqwSnapshotTracks[ i ];
		if ( track.ent != NULL && ( gameLocal.entities[ track.entityNum ] != track.ent || gameLocal.spawnIds[ track.entityNum ] != track.spawnId || track.ent->snapshotSequence != sequence || !Etqw_SnapshotVehicle( track.ent ) ) ) {
			track.ent = NULL;
			track.count = 0;
		}
	}
	for ( idEntity *ent = gameLocal.snapshotEntities.Next(); ent != NULL; ent = ent->snapshotNode.Next() ) {
		if ( ent->entityNumber < MAX_CLIENTS || ent->snapshotSequence != sequence || !Etqw_SnapshotVehicle( ent ) || Etqw_AorDeferred( ent ) ) {
			continue;
		}
		etqwSnapshotTrack_t *slot = NULL;
		for ( int i = MAX_CLIENTS; i < MAX_CLIENTS + ETQW_SNAPSHOT_VEHICLES; i++ ) {
			if ( etqwSnapshotTracks[ i ].ent == ent ) {
				slot = &etqwSnapshotTracks[ i ];
				break;
			}
			if ( slot == NULL && etqwSnapshotTracks[ i ].ent == NULL ) {
				slot = &etqwSnapshotTracks[ i ];
			}
		}
		if ( slot != NULL ) {
			Etqw_SnapshotAdd( *slot, ent, snapshotTime );
		}
	}
}

static bool Etqw_InterpolateResolve( idEntity *ent, idVec3 &origin, idMat3 &axis ) {
	etqwInterpState_t &state = ent->etqwInterp;
	if ( state.drawFrame != etqwInterpDrawFrame ) {
		state.drawFrame = etqwInterpDrawFrame;
		const etqwSnapshotTrack_t *track = Etqw_SnapshotTrack( ent );
		if ( track != NULL ) {
			const renderEntity_t *renderEntity = ent->GetRenderEntity();
			idVec3 trackOrigin;
			idMat3 trackAxis;
			Etqw_SnapshotPose( *track, trackOrigin, trackAxis );
			const idMat3 physicsInverse = ent->GetPhysics()->GetAxis().Transpose();
			state.drawAxis = renderEntity->axis * physicsInverse * trackAxis;
			state.drawOrigin = trackOrigin + ( ( renderEntity->origin - ent->GetPhysics()->GetOrigin() ) * physicsInverse ) * trackAxis;
			state.drawMoving = true;
		} else {
			state.drawMoving = Etqw_InterpolateCompose( state, ent->GetInterpolationParent(), state.drawOrigin, state.drawAxis );
		}
		if ( !state.drawMoving ) {
			const renderEntity_t *renderEntity = ent->GetRenderEntity();
			state.drawOrigin = renderEntity->origin;
			state.drawAxis = renderEntity->axis;
		}
	}
	origin = state.drawOrigin;
	axis = state.drawAxis;
	return state.drawMoving;
}

static idPlayer *Etqw_InterpolateViewPlayer( void ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( player != NULL && player->spectating ) {
		idEntity *ent = gameLocal.entities[ player->spectator ];
		if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
			return NULL;
		}
		player = static_cast<idPlayer *>( ent );
	}
	return player;
}

void Etqw_InterpolatePresented( idEntity *ent ) {
	ent->etqwInterpPresentTime = gameLocal.time;
	if ( !ent->etqwInterpNode.InList() ) {
		ent->etqwInterpNode.AddToEnd( etqwInterpEntities );
	}
}

void Etqw_InterpolateSample( void ) {
	idLinkList<idEntity> *next;
	for ( idLinkList<idEntity> *node = etqwInterpEntities.NextNode(); node != NULL; node = next ) {
		next = node->NextNode();
		idEntity *ent = node->Owner();
		if ( ent->GetModelDefHandle() == -1 ) {
			ent->etqwInterp.valid = false;
			ent->etqwInterp.dirty = false;
			node->Remove();
			continue;
		}
		if ( ent->etqwInterpPresentTime != gameLocal.time ) {
			if ( !ent->etqwInterp.dirty && gameLocal.time - ent->etqwInterpPresentTime > ETQW_INTERP_KEEP_MSEC ) {
				node->Remove();
			}
			continue;
		}
		const renderEntity_t *renderEntity = ent->GetRenderEntity();
		idVec3 origin = renderEntity->origin;
		idMat3 axis = renderEntity->axis;
		const idEntity *parent = Etqw_InterpolateLocal( ent->GetInterpolationParent(), origin, axis );
		Etqw_InterpolateStore( ent->etqwInterp, parent, origin, axis );
	}

	idPlayer *player = Etqw_InterpolateViewPlayer();
	const renderView_t *view = player != NULL ? player->GetRenderView() : NULL;
	if ( view == NULL ) {
		etqwViewInterpEntity = -1;
		return;
	}
	if ( etqwViewInterpEntity != player->entityNumber ) {
		etqwViewInterp.valid = false;
		etqwViewInterpEntity = player->entityNumber;
	}
	idVec3 origin = view->vieworg;
	idMat3 axis = view->viewaxis;
	const idEntity *parent = Etqw_InterpolateLocal( player->GetBindMaster(), origin, axis );
	Etqw_InterpolateStore( etqwViewInterp, parent, origin, axis );
}

static void Etqw_InterpolateEntities( void ) {
	etqwInterpDrawFrame++;
	for ( idEntity *ent = etqwInterpEntities.Next(); ent != NULL; ent = ent->etqwInterpNode.Next() ) {
		if ( !ent->etqwInterp.valid || ent->GetModelDefHandle() == -1 ) {
			continue;
		}
		idVec3 origin;
		idMat3 axis;
		const bool moving = Etqw_InterpolateResolve( ent, origin, axis );
		if ( ent->GetRenderEntity()->weaponDepthHack && ent->IsType( rvEffect::Type ) ) {
			continue;
		}
		if ( ( etqwViewTurn || etqwViewShift != vec3_origin ) && ent->GetRenderEntity()->weaponDepthHack ) {
			if ( etqwViewTurn ) {
				const idMat3 fromInverse = etqwViewTurnFrom.Transpose();
				origin = etqwViewTurnOrigin + ( ( origin - etqwViewTurnOrigin ) * fromInverse ) * etqwViewTurnTo;
				axis = ( axis * fromInverse ) * etqwViewTurnTo;
			}
			origin += etqwViewShift;
			ent->PresentInterpolated( origin, axis );
			ent->etqwInterp.dirty = true;
		} else if ( moving ) {
			ent->PresentInterpolated( origin, axis );
			ent->etqwInterp.dirty = true;
		} else if ( ent->etqwInterp.dirty ) {
			ent->PresentInterpolated( origin, axis );
			ent->etqwInterp.dirty = false;
		}
	}
}

static const renderView_t *Etqw_InterpolateView( idPlayer *player, renderView_t &interpolated ) {
	const renderView_t *view = player->GetRenderView();
	if ( !g_interpolate.GetBool() || view == NULL || !etqwViewInterp.valid || etqwViewInterpEntity != player->entityNumber ) {
		return view;
	}
	idVec3 origin;
	idMat3 axis;
	if ( !Etqw_InterpolateCompose( etqwViewInterp, player->GetBindMaster(), origin, axis ) ) {
		return view;
	}
	interpolated = *view;
	interpolated.vieworg = origin;
	interpolated.viewaxis = axis;
	return &interpolated;
}

static void Etqw_InterpolateViewTurn( void ) {
	etqwViewTurn = false;
	if ( !etqwPreviewValid || !g_mouseLookPerFrame.GetBool() || !g_interpolate.GetBool() || pm_thirdPerson.GetBool() ) {
		return;
	}
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( player == NULL || player->spectating || player->health <= 0 || player->GetBindMaster() != NULL || Etqw_InterpolateViewPlayer() != player ) {
		return;
	}
	if ( player->GetInfluenceLevel() >= INFLUENCE_LEVEL2 || Etqw_MenusViewFrozen() || Etqw_PlayerScriptProxy( player ) != NULL ) {
		return;
	}
	if ( !player->noclip && ( gameLocal.inCinematic || player->GetPrivateCameraView() != NULL || gameLocal.GetCamera() != NULL || player->objectiveSystemOpen || Etqw_PlayerTurningFrozen( player ) ) ) {
		return;
	}
	const idPhysics_Player *physics = static_cast<idPhysics_Player *>( player->GetPlayerPhysics() );
	if ( physics->IsProne() || physics->GetProneChangeEndTime() != 0 ) {
		return;
	}
	const renderView_t *tic = player->GetRenderView();
	if ( tic == NULL ) {
		return;
	}
	renderView_t interpolated;
	const renderView_t *view = Etqw_InterpolateView( player, interpolated );
	const idAngles ticAngles = tic->viewaxis.ToAngles();
	const idAngles drawAngles = view->viewaxis.ToAngles();
	const float yaw = etqwPreviewAngles.yaw - SHORT2ANGLE( player->usercmd.angles[ YAW ] );
	const float pitch = etqwPreviewAngles.pitch - SHORT2ANGLE( player->usercmd.angles[ PITCH ] );
	const float turnYaw = idMath::AngleNormalize180( yaw );
	if ( idMath::Fabs( turnYaw ) > 90.0f || idMath::Fabs( idMath::AngleNormalize180( pitch ) ) > 90.0f ) {
		return;
	}
	const float minPitch = player->noclip ? -89.0f : pm_minviewpitch.GetFloat();
	const float maxPitch = player->noclip ? 89.0f : pm_maxviewpitch.GetFloat();
	const float viewPitch = idMath::ClampFloat( minPitch, maxPitch, player->viewAngles.pitch + idMath::AngleNormalize180( pitch ) );
	const float turnPitch = viewPitch - player->viewAngles.pitch;
	const idAngles target( ticAngles.pitch + turnPitch, ticAngles.yaw + turnYaw, drawAngles.roll );
	etqwViewTurnOrigin = view->vieworg;
	etqwViewTurnFrom = view->viewaxis;
	etqwViewTurnTo = target.ToMat3();
	etqwViewTurn = true;
}

static idVec3 Etqw_InterpolateViewErrorShift( void ) {
	const float elapsed = gameLocal.realClientTime + etqwInterpDrawMsec - etqwViewErrorTime;
	if ( etqwViewError == vec3_origin || elapsed < 0.0f || elapsed >= ETQW_VIEW_ERROR_MSEC ) {
		return vec3_origin;
	}
	return etqwViewError * ( 1.0f - elapsed / ETQW_VIEW_ERROR_MSEC );
}

void Etqw_InterpolateCorrected( void ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !gameLocal.isClient || player == NULL || player->spectating || player->GetBindMaster() != NULL || etqwViewInterpEntity != player->entityNumber ) {
		return;
	}
	if ( !etqwViewInterp.valid || etqwViewInterp.parent != NULL || etqwViewInterp.time[ 1 ] > gameLocal.time ) {
		return;
	}
	const renderView_t *view = player->GetRenderView();
	if ( view == NULL ) {
		return;
	}
	const idVec3 error = etqwViewInterp.origin[ 1 ] - view->vieworg;
	const float length = error.Length();
	if ( length < ETQW_VIEW_ERROR_MIN || length > ETQW_VIEW_ERROR_MAX ) {
		return;
	}
	etqwViewInterp.origin[ 0 ] -= error;
	etqwViewInterp.origin[ 1 ] -= error;
	etqwViewError = error + Etqw_InterpolateViewErrorShift();
	etqwViewErrorTime = gameLocal.realClientTime + etqwInterpDrawMsec;
}

int Etqw_InterpolateAnimTime( void ) {
	if ( !g_interpolate.GetBool() ) {
		return gameLocal.time;
	}
	return gameLocal.time - gameLocal.msec + idMath::FtoiFast( etqwInterpDrawMsec );
}

void Etqw_InterpolateViewAngles( bool valid, const float angles[3] ) {
	etqwPreviewValid = valid;
	if ( valid ) {
		etqwPreviewAngles.Set( angles[ PITCH ], angles[ YAW ], angles[ ROLL ] );
	}
}

void Etqw_InterpolateDraw( float fraction ) {
	etqwInterpDrawMsec = idMath::ClampFloat( 0.0f, 1.0f, fraction ) * gameLocal.msec;
	Etqw_InterpolateViewTurn();
	etqwPreviewValid = false;
	idPlayer *local = gameLocal.GetLocalPlayer();
	const bool shift = g_interpolate.GetBool() && local != NULL && !local->spectating && local->GetBindMaster() == NULL;
	etqwViewShift = shift ? Etqw_InterpolateViewErrorShift() : vec3_origin;
	if ( g_interpolate.GetBool() ) {
		Etqw_InterpolateEntities();
	}
}

static void Etqw_InterpolateViewEffects( const renderView_t *tic, const renderView_t *drawn ) {
	for ( idEntity *ent = etqwInterpEntities.Next(); ent != NULL; ent = ent->etqwInterpNode.Next() ) {
		const renderEntity_t *renderEntity = ent->GetRenderEntity();
		if ( !renderEntity->weaponDepthHack || !ent->IsType( rvEffect::Type ) || ent->GetModelDefHandle() == -1 ) {
			continue;
		}
		if ( tic == NULL || drawn == NULL ) {
			if ( ent->etqwInterp.dirty ) {
				ent->PresentInterpolated( renderEntity->origin, renderEntity->axis );
				ent->etqwInterp.dirty = false;
			}
			continue;
		}
		const idMat3 ticInverse = tic->viewaxis.Transpose();
		const idVec3 origin = drawn->vieworg + ( ( renderEntity->origin - tic->vieworg ) * ticInverse ) * drawn->viewaxis;
		const idMat3 axis = ( renderEntity->axis * ticInverse ) * drawn->viewaxis;
		ent->PresentInterpolated( origin, axis );
		ent->etqwInterp.dirty = true;
	}
}

const renderView_t *Etqw_InterpolatedView( idPlayer *player, renderView_t &interpolated ) {
	const renderView_t *view = Etqw_InterpolateView( player, interpolated );
	if ( ( etqwViewTurn || etqwViewShift != vec3_origin ) && view != NULL && player == gameLocal.GetLocalPlayer() ) {
		if ( view != &interpolated ) {
			interpolated = *view;
			view = &interpolated;
		}
		if ( etqwViewTurn ) {
			interpolated.viewaxis = etqwViewTurnTo;
		}
		interpolated.vieworg += etqwViewShift;
	}
	if ( view == &interpolated && player == gameLocal.GetLocalPlayer() && player->weapon.GetEntity() != NULL && player->GetRenderView() != NULL ) {
		player->weapon.GetEntity()->EtqwPresentMuzzleFlash( *player->GetRenderView(), interpolated );
		Etqw_InterpolateViewEffects( player->GetRenderView(), &interpolated );
	} else {
		Etqw_InterpolateViewEffects( NULL, NULL );
	}
	return view;
}
