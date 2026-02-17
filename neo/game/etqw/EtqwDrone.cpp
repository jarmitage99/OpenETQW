#include "sys/platform.h"
#include "Game_local.h"
#include "Player.h"
#include "bse/BSE.h"

#include "etqw/EtqwEntities.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_Helper.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgBool;
using etqwScript::EventArgEntity;
using etqwScript::EventArgVector;

CLASS_DECLARATION( etqwScriptEntity, etqwRepairDrone )
END_CLASS

etqwRepairDrone::etqwRepairDrone( void ) {
	moveToOrigin.Zero();
	moveFromOrigin.Zero();
	moveVelocity.Zero();
	moveToTime = 0.0f;
	moveFromTime = 0.0f;
	lastThrottle = 0.0f;
	effectActive = false;
	effectStart.Zero();
	effectEnd.Zero();
	netRepairTargetId = 0;
	netOwnerId = 0;
}

etqwRepairDrone::~etqwRepairDrone( void ) {
	rvEffect* beam = beamEffect.GetEntity();
	if ( beam != NULL ) {
		beam->Stop( true );
	}
	rvEffect* engine = engineEffect.GetEntity();
	if ( engine != NULL ) {
		engine->Stop( true );
	}
}

void etqwRepairDrone::Spawn( void ) {
	jetOffsets[ 0 ] = spawnArgs.GetVector( "jet1_position" );
	jetOffsets[ 1 ] = spawnArgs.GetVector( "jet2_position" );
	jetOffsets[ 2 ] = spawnArgs.GetVector( "jet3_position" );
	jetOffsets[ 3 ] = spawnArgs.GetVector( "jet4_position" );
	throttleVelScale = spawnArgs.GetFloat( "throttle_vel_scale" );
	throttleMin = spawnArgs.GetFloat( "throttle_min" );
	throttleMax = spawnArgs.GetFloat( "throttle_max" );
	velocityToAngle = spawnArgs.GetFloat( "velocity_to_angle" );
	directionRecovery = spawnArgs.GetFloat( "direction_recovery" );
	angleMax = spawnArgs.GetFloat( "angle_max" );
	angleToForce = spawnArgs.GetFloat( "angle_to_force" );
	maxSideVel = spawnArgs.GetFloat( "max_side_velocity", "60" );
	maxUpVel = spawnArgs.GetFloat( "max_up_velocity", "80" );

	idVec3 gravityNormal = gameLocal.GetGravity();
	gravityNormal.Normalize();
	physicsObj.SetSelf( this );
	physicsObj.SetClipModel( new idClipModel( idTraceModel( idBounds( spawnArgs.GetVector( "mins", "-8 -8 -4" ), spawnArgs.GetVector( "maxs", "8 8 4" ) ) ) ), 1.0f );
	physicsObj.SetMass( spawnArgs.GetFloat( "mass", "100" ) );
	physicsObj.SetOrigin( GetPhysics()->GetOrigin() );
	physicsObj.SetAxis( GetPhysics()->GetAxis() );
	physicsObj.SetGravity( spawnArgs.GetFloat( "gravity", "1066" ) * gravityNormal );
	physicsObj.SetContents( CONTENTS_RENDERMODEL );
	physicsObj.SetClipMask( MASK_SOLID | CONTENTS_RENDERMODEL );
	physicsObj.SetBouncyness( 0.0f );
	physicsObj.SetFriction( 0.0f, 0.0f, 1.0f );
	physicsObj.NoContact();
	GetPhysics()->SetContents( 0 );
	GetPhysics()->UnlinkClip();
	SetPhysics( &physicsObj );

	engineEffect = BSE_PlayBoundEffect( this, spawnArgs.GetString( "fx_engine" ) );
	BecomeActive( TH_THINK | TH_PHYSICS );
}

void etqwRepairDrone::Think( void ) {
	UpdateMove();
	etqwScriptEntity::Think();
	UpdateEffects();
}

void etqwRepairDrone::ClientPredictionThink( void ) {
	repairTarget = Etqw_EntityForSpawnId( netRepairTargetId );
	ownerEntity = Etqw_EntityForSpawnId( netOwnerId );
	etqwScriptEntity::ClientPredictionThink();
	UpdateEffects();
}

void etqwRepairDrone::WriteToSnapshot( idBitMsgDelta &msg ) const {
	etqwScriptEntity::WriteToSnapshot( msg );
	msg.WriteBits( repairTarget.GetSpawnId(), 32 );
	msg.WriteBits( ownerEntity.GetSpawnId(), 32 );
}

void etqwRepairDrone::ReadFromSnapshot( const idBitMsgDelta &msg ) {
	etqwScriptEntity::ReadFromSnapshot( msg );
	netRepairTargetId = msg.ReadBits( 32 );
	netOwnerId = msg.ReadBits( 32 );
}

void etqwRepairDrone::MoveTo( const idVec3& newOrigin, float timeDelta ) {
	moveFromTime = MS2SEC( gameLocal.time );
	moveToTime = moveFromTime + timeDelta;
	moveToOrigin = newOrigin;
	moveToOrigin.z += 0.45f;
	moveFromOrigin = GetPhysics()->GetOrigin();
	moveVelocity = timeDelta > 0.0f ? ( moveToOrigin - moveFromOrigin ) * ( 1.0f / timeDelta ) : vec3_origin;
	BecomeActive( TH_THINK | TH_PHYSICS );
}

static float SignedSquare( float value ) {
	return value > 0.0f ? value * value : -( value * value );
}

void etqwRepairDrone::UpdateMove( void ) {
	if ( moveToTime - moveFromTime < 0.001f ) {
		return;
	}
	idVec3 origin = GetPhysics()->GetOrigin();
	float tooCloseToGroundMakeup = 0.0f;
	trace_t tr;
	gameLocal.clip.TracePoint( tr, origin, origin - idVec3( 0.0f, 0.0f, 16.0f ), MASK_SOLID | MASK_OPAQUE, this );
	if ( tr.fraction < 1.0f ) {
		tooCloseToGroundMakeup = 16.0f - tr.fraction * 16.0f;
	}
	const float frameDelta = MS2SEC( gameLocal.msec );
	const float invFrameDelta = 1.0f / frameDelta;
	const idMat3& axis = GetPhysics()->GetAxis();
	const idVec3& forwardVector = axis[ 0 ];
	const idVec3& rightVector = axis[ 1 ];
	const idVec3& upVector = axis[ 2 ];
	const idVec3 linVelocity = GetPhysics()->GetLinearVelocity();
	const idVec3 angVelocity = GetPhysics()->GetAngularVelocity();
	const float pitchVelocity = angVelocity * rightVector;
	const float rollVelocity = angVelocity * forwardVector;
	const float forwardVelocity = linVelocity * forwardVector;
	const float rightVelocity = linVelocity * rightVector;
	const float upVelocity = linVelocity * upVector;
	const float idealForwardVelocity = moveVelocity * forwardVector;
	const float idealRightVelocity = moveVelocity * rightVector;
	const float idealUpVelocity = moveVelocity * upVector;

	idAngles angles = axis.ToAngles();
	angles[ 0 ] = idMath::ClampFloat( -angleMax, angleMax, angles[ 0 ] );
	angles[ 2 ] = idMath::ClampFloat( -angleMax, angleMax, angles[ 2 ] );
	GetPhysics()->SetAxis( angles.ToMat3() );

	float throttle = SignedSquare( ( idealUpVelocity - upVelocity ) * throttleVelScale );
	throttle = idMath::ClampFloat( throttleMin, throttleMax, throttle );
	if ( idMath::Fabs( upVelocity ) > maxUpVel ) {
		if ( throttle > throttleMin && upVelocity > 0.0f ) {
			throttle = throttleMin;
		} else if ( throttle < throttleMax && upVelocity < 0.0f ) {
			throttle = throttleMax;
		}
	}
	throttle = throttle * 0.5f + lastThrottle * 0.5f;
	lastThrottle = throttle;

	float pitchAngle = SignedSquare( ( idealForwardVelocity - forwardVelocity ) * velocityToAngle ) * 0.5f;
	if ( ( pitchAngle < 0.0f && pitchVelocity < 0.0f ) || ( pitchAngle > 0.0f && pitchVelocity > 0.0f ) ) {
		pitchAngle += pitchVelocity * directionRecovery;
	}
	pitchAngle = idMath::ClampFloat( -angleMax, angleMax, pitchAngle );
	if ( idMath::Fabs( forwardVelocity ) > maxSideVel && pitchAngle * forwardVelocity > 0.0f ) {
		pitchAngle = 0.0f;
	}
	float pitchNeeded = pitchAngle - angles[ 0 ];
	float pitch = pitchNeeded * pitchNeeded * pitchNeeded * angleToForce;

	float rollAngle = SignedSquare( ( idealRightVelocity - rightVelocity ) * velocityToAngle ) * 0.5f;
	if ( ( rollAngle < 0.0f && rollVelocity < 0.0f ) || ( rollAngle > 0.0f && rollVelocity > 0.0f ) ) {
		rollAngle += rollVelocity * directionRecovery;
	}
	rollAngle = -idMath::ClampFloat( -angleMax, angleMax, rollAngle );
	if ( idMath::Fabs( rightVelocity ) > maxSideVel && rollAngle * -rightVelocity > 0.0f ) {
		rollAngle = 0.0f;
	}
	float rollNeeded = rollAngle - angles[ 2 ];
	float roll = rollNeeded * rollNeeded * rollNeeded * angleToForce;

	float jetForces[ 4 ] = { throttle - pitch - roll, throttle - pitch + roll, throttle + pitch - roll, throttle + pitch + roll };
	idVec3 totalForce = vec3_origin;
	for ( int i = 0; i < 4; i++ ) {
		idVec3 force = jetForces[ i ] * upVector;
		GetPhysics()->AddForce( 0, jetOffsets[ i ] * axis + origin, force );
		totalForce += force;
	}

	float neededVel = tooCloseToGroundMakeup * invFrameDelta;
	if ( neededVel > 0.0f ) {
		float neededAccel = neededVel - GetPhysics()->GetLinearVelocity().z - GetPhysics()->GetGravity().z * frameDelta;
		float neededForce = neededAccel * GetPhysics()->GetMass() * invFrameDelta;
		float deltaForce = neededForce - totalForce.z;
		if ( deltaForce > 0.0f ) {
			GetPhysics()->AddForce( 0, origin, idVec3( 0.0f, 0.0f, deltaForce ) );
		}
	}
}

void etqwRepairDrone::SetEffectOrigins( const idVec3& start, const idVec3& end, bool active ) {
	effectStart = start;
	effectEnd = end;
	effectActive = active;
}

void etqwRepairDrone::HideThrusters( void ) {
	rvEffect* engine = engineEffect.GetEntity();
	if ( engine != NULL ) {
		engine->Stop( true );
	}
	engineEffect = NULL;
}

void etqwRepairDrone::Disable( void ) {
	physicsObj.SetBouncyness( 0.2f );
	physicsObj.SetFriction( 0.6f, 0.6f, 0.6f );
	moveToTime = moveFromTime;
}

void etqwRepairDrone::UpdateEffects( void ) {
	rvEffect* beam = beamEffect.GetEntity();
	if ( !effectActive ) {
		if ( beam != NULL ) {
			beam->Stop( true );
			beamEffect = NULL;
		}
		return;
	}
	if ( beam == NULL ) {
		beamEffect = gameLocal.PlayEffect( spawnArgs.GetString( "fx_repairbeam" ), effectStart, mat3_identity, true, &effectEnd );
		return;
	}
	beam->SetOrigin( effectStart );
	beam->SetEndOrigin( effectEnd );
}

void etqwRepairDrone::SetFriction( float linear, float angular, float contact ) {
	physicsObj.SetFriction( linear, angular, contact );
}

ETQW_OBJECT_EVENT( etqwRepairDrone, setFriction ) {
	self->SetFriction( EventArgFloat( args, 0 ), EventArgFloat( args, 1 ), EventArgFloat( args, 2 ) );
}

ETQW_OBJECT_EVENT( etqwRepairDrone, setTargetPosition ) {
	self->MoveTo( EventArgVector( args, 0 ), EventArgFloat( args, 1 ) );
}

ETQW_OBJECT_EVENT( etqwRepairDrone, setEffectOrigins ) {
	self->SetEffectOrigins( EventArgVector( args, 0 ), EventArgVector( args, 1 ), EventArgBool( args, 2 ) );
}

ETQW_OBJECT_EVENT( etqwRepairDrone, setEntities ) {
	self->repairTarget = EventArgEntity( args, 0 );
	self->ownerEntity = EventArgEntity( args, 1 );
}

ETQW_OBJECT_EVENT( etqwRepairDrone, getRepairTarget ) {
	sdProgram::ReturnEntity( self->repairTarget.GetEntity() );
}

ETQW_OBJECT_EVENT( etqwRepairDrone, getOwnerEntity ) {
	sdProgram::ReturnEntity( self->ownerEntity.GetEntity() );
}

ETQW_OBJECT_EVENT( etqwRepairDrone, hideThrusters ) {
	self->HideThrusters();
}

ETQW_OBJECT_EVENT( etqwRepairDrone, disable ) {
	self->Disable();
}

ETQW_OBJECT_EVENT( etqwScriptEntity, setRemoteViewAngles ) {
	idEntity* ref = EventArgEntity( args, 1 );
	if ( ref == NULL || !ref->IsType( idPlayer::Type ) ) {
		return;
	}
	const idVec3& angles = EventArgVector( args, 0 );
	const idPlayer* player = static_cast< idPlayer* >( ref );
	for ( int i = 0; i < 3; i++ ) {
		self->remoteDeltaAngles[ i ] = angles[ i ] - SHORT2ANGLE( player->usercmd.angles[ i ] );
	}
}

ETQW_OBJECT_EVENT( etqwScriptEntity, getRemoteViewAngles ) {
	idEntity* ref = EventArgEntity( args, 0 );
	if ( ref == NULL || !ref->IsType( idPlayer::Type ) ) {
		sdProgram::ReturnVector( vec3_origin );
		return;
	}
	const idPlayer* player = static_cast< idPlayer* >( ref );
	idVec3 result;
	for ( int i = 0; i < 3; i++ ) {
		result[ i ] = idMath::AngleNormalize180( self->remoteDeltaAngles[ i ] + SHORT2ANGLE( player->usercmd.angles[ i ] ) );
	}
	sdProgram::ReturnVector( result );
}
