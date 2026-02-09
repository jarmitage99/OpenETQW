#include "sys/platform.h"
#include "idlib/math/Quat.h"
#include "renderer/Material.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwUiHooks.h"

static const int MASK_PSEUDOHOVERCLIP = CONTENTS_SOLID | CONTENTS_VEHICLECLIP | CONTENTS_WATER;
static const float HOVER_CONTACT_LCP_EPSILON = 1e-8f;
static const int PSEUDO_HOVER_MAX_CASTS = 8;

static float HoverNormalize( idVec3 &v ) {
	float length = idMath::Sqrt( v.x * v.x + v.y * v.y + v.z * v.z );
	if ( length < idMath::FLT_EPSILON ) {
		return 0.0f;
	}
	v *= 1.0f / length;
	return length;
}

static idVec3 HoverQuatToAngularVelocity( const idQuat &q ) {
	idVec3 vec;
	float angle;
	if ( q.w > 0.0f ) {
		vec.Set( q.x, q.y, q.z );
		angle = idMath::ACos( q.w );
	} else {
		vec.Set( -q.x, -q.y, -q.z );
		angle = idMath::ACos( -q.w );
	}
	HoverNormalize( vec );
	return vec * angle;
}

static void HoverQuatFixDenormals( idQuat &q, float epsilon ) {
	float *ptr = q.ToFloatPtr();
	for ( int i = 0; i < 4; i++ ) {
		if ( idMath::Fabs( ptr[ i ] ) < epsilon ) {
			ptr[ i ] = 0.0f;
		}
	}
}

static float HoverSignedPower( float a, float b ) {
	return Sign( a ) * idMath::Pow( idMath::Fabs( a ), b );
}

static bool HoverIgnores( const idEntity *ent ) {
	if ( ent == NULL ) {
		return false;
	}
	const idKeyValue *kv = NULL;
	while ( ( kv = ent->spawnArgs.MatchPrefix( "collection_", kv ) ) != NULL ) {
		if ( !kv->GetValue().Icmp( "vehicles" ) || !kv->GetValue().Icmp( "deployables" ) ) {
			return true;
		}
	}
	return false;
}

static void HoverTrace( trace_t &trace, const idVec3 &start, const idVec3 &end, const idClipModel *model, const idMat3 &axis, const idEntity *pass ) {
	idEntity *ignored[ 8 ];
	int numIgnored = 0;
	while ( true ) {
		gameLocal.clip.Translation( trace, start, end, model, axis, MASK_PSEUDOHOVERCLIP, pass );
		idEntity *hit = trace.fraction < 1.0f ? gameLocal.entities[ trace.c.entityNum ] : NULL;
		if ( numIgnored == 8 || !HoverIgnores( hit ) ) {
			break;
		}
		hit->GetPhysics()->DisableClip();
		ignored[ numIgnored ] = hit;
		numIgnored++;
	}
	for ( int i = 0; i < numIgnored; i++ ) {
		ignored[ i ]->GetPhysics()->EnableClip();
	}
	if ( trace.fraction >= 1.0f ) {
		memset( &trace.c, 0, sizeof( trace.c ) );
	}
}

typedef struct etqwHoverInput_s {
	float					forward;
	float					collective;
	float					steerAngle;
	float					force;
	bool					braking;
	bool					handBraking;
	idPlayer *				player;
} etqwHoverInput_t;

class etqwHoverPad {
public:
	void					Init( etqwVehicle *vehicle, const idDict &data );
	bool					UpdateVisuals( idAnimator *animator, const etqwHoverInput_t &input, bool engineRunning );

private:
	etqwVehicle *			parent;
	jointHandle_t			joint;
	idVec3					baseOrg;
	idMat3					baseAxes;
	idAngles				minAngles;
	idAngles				maxAngles;
	idQuat					currentAxes;
	float					adaptSpeed;
	idVec3					lastVelocity;
	int						shaderParmIndex;
};

void etqwHoverPad::Init( etqwVehicle *vehicle, const idDict &data ) {
	parent = vehicle;
	joint = parent->GetAnimator()->GetJointHandle( data.GetString( "joint" ) );
	minAngles = data.GetAngles( "min_angles", "-10 -10 -10" );
	maxAngles = data.GetAngles( "max_angles", "10 10 10" );
	shaderParmIndex = data.GetInt( "shaderParmIndex", "0" );
	adaptSpeed = data.GetFloat( "adaption_speed", "0.005" );
	baseOrg.Zero();
	baseAxes.Identity();
	if ( joint != INVALID_JOINT ) {
		parent->GetAnimator()->GetJointTransform( joint, gameLocal.time, baseOrg, baseAxes );
	}
	currentAxes = mat3_identity.ToQuat();
	lastVelocity.Zero();
}

bool etqwHoverPad::UpdateVisuals( idAnimator *animator, const etqwHoverInput_t &input, bool engineRunning ) {
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	if ( input.player == NULL || physics->GetAxis()[ 2 ].z < 0.0f || joint == INVALID_JOINT ) {
		return false;
	}

	const idMat3 &ownerAxis = physics->GetAxis();
	idVec3 velocity = physics->GetLinearVelocity();
	idVec3 acceleration = ( velocity - lastVelocity ) / MS2SEC( parent->GetStepMsec() );
	lastVelocity = velocity;

	const idVec3 &forward = ownerAxis[ 0 ];
	const idVec3 &right = ownerAxis[ 1 ];
	const idVec3 &up = ownerAxis[ 2 ];

	float forwardAccel = acceleration * forward;
	float rightAccel = acceleration * right;
	float forwardVel = velocity * forward;
	float rightVel = velocity * right;

	idAngles target( 0.0f, 0.0f, 0.0f );
	target.pitch = 0.05f * ( forwardAccel * 0.1f + forwardVel * 0.1f );
	target.roll = -0.05f * ( rightAccel * 0.1f + rightVel * 0.1f );

	float rotSpeed = physics->GetAngularVelocity() * up;
	idVec3 rotAxis = baseOrg;
	HoverNormalize( rotAxis );

	idRotation rotationRot( vec3_origin, rotAxis, rotSpeed * 15.0f );
	idMat3 totalMat = rotationRot.ToMat3() * target.ToMat3();
	target = totalMat.ToAngles();
	target.Clamp( minAngles, maxAngles );

	float lerp = parent->GetStepMsec() * adaptSpeed;
	currentAxes = target.ToQuat() * lerp + currentAxes * ( 1.0f - lerp );
	currentAxes.Normalize();
	HoverQuatFixDenormals( currentAxes, 0.00001f );

	animator->SetJointAxis( joint, JOINTMOD_WORLD_OVERRIDE, baseAxes * currentAxes.ToMat3() );

	if ( shaderParmIndex >= 0 && shaderParmIndex < MAX_ENTITY_SHADER_PARMS ) {
		parent->GetRenderEntity()->shaderParms[ shaderParmIndex ] = engineRunning ? 1.0f : 0.0f;
	}
	return true;
}

class etqwPseudoHover {
public:
							etqwPseudoHover( void );
							~etqwPseudoHover( void );

	void					Init( etqwVehicle *vehicle, const idDict &data );
	void					UpdatePrePhysics( const etqwHoverInput_t &input, bool &wantsSiegeMode );
	int						AddCustomConstraints( constraintInfo_t *list, int max );

	bool					IsGrounded( void ) const { return grounded; }
	bool					IsLockedPark( void ) const { return lockedPark; }
	float					GetHoverHeight( void ) const { return hoverHeight; }
	float					GetParkHeight( void ) const { return parkHeight; }

private:
	typedef struct {
		float				timeStep;
		idVec3				origin;
		idVec3				linVelocity;
		float				mass;
		idVec3				gravity;
		idMat3				axis;
		idVec3				angVelocity;
		sdPhysics_RigidBodyMultiple *physics;
		idPlayer *			driver;
		idVec3				surfaceNormal;
		idQuat				surfaceQuat;
		idMat3				surfaceAxis;
		idVec3				hoverForce;
		idVec3				drivingForce;
		idVec3				frictionForce;
		idQuat				surfaceMatchingQuat;
		idVec3				steeringAngVel;
	} hoverEvalState_t;

	void					DoRepulsors( void );
	void					DoRepulsionForCast( const idVec3 &start, const idVec3 &end, float desiredFraction, trace_t &trace, float &height, int numForces );
	void					CalculateSurfaceAxis( void );
	void					CalculateDrivingForce( const etqwHoverInput_t &input );
	void					CalculateFrictionForce( const etqwHoverInput_t &input );
	void					CalculateTilting( const etqwHoverInput_t &input );
	void					CalculateYaw( const etqwHoverInput_t &input );
	void					ChooseParkPosition( void );
	void					DoParkRepulsors( void );

	etqwVehicle *			parent;
	bool					grounded;
	trace_t					groundTrace;
	float					lastFrictionScale;
	hoverEvalState_t		evalState;
	idVec3					targetVelocity;
	idQuat					targetQuat;
	float					realHeight;

	bool					parkMode;
	int						lastParkEffectTime;
	int						lastUnparkEffectTime;
	jointHandle_t			effectJoint;
	idEntityPtr<idPlayer>	oldDriver;
	void					PlayParkEffect( const char *effect, const char *sound, bool withSound );
	int						startParkTime;
	int						endParkTime;
	int						lastParkUpdateTime;
	idVec3					chosenParkOrigin;
	idMat3					chosenParkAxis;
	bool					foundPark;
	bool					lockedPark;

	float					hoverHeight;
	float					parkHeight;
	float					repulsionSpeedCoeff;
	float					repulsionSpeedHeight;
	float					repulsionSpeedMax;
	float					yawCoeff;
	float					fwdCoeff;
	float					fwdSpeedDampCoeff;
	float					fwdSpeedDampPower;
	float					fwdSpeedDampMax;
	float					frontCastPos;
	float					backCastPos;
	float					castOffset;
	float					maxSlope;
	float					slopeDropoff;
	float					parkTime;

	idBounds				mainBounds;
	idClipModel *			mainClipModel;

	idStaticList<idVec3, PSEUDO_HOVER_MAX_CASTS> castStarts;
	idStaticList<idVec3, PSEUDO_HOVER_MAX_CASTS> castDirections;
};

etqwPseudoHover::etqwPseudoHover( void ) {
	parent = NULL;
	mainClipModel = NULL;
}

etqwPseudoHover::~etqwPseudoHover( void ) {
	delete mainClipModel;
}

void etqwPseudoHover::Init( etqwVehicle *vehicle, const idDict &data ) {
	parent = vehicle;
	grounded = false;
	parkMode = false;
	lockedPark = false;
	foundPark = false;
	realHeight = 0.0f;
	memset( &groundTrace, 0, sizeof( groundTrace ) );

	hoverHeight = data.GetFloat( "height", "60" );
	parkHeight = data.GetFloat( "height_park", "30" );

	repulsionSpeedCoeff = data.GetFloat( "repulsion_speed_coeff" );
	repulsionSpeedHeight = data.GetFloat( "repulsion_speed_height" );
	repulsionSpeedMax = data.GetFloat( "repulsion_speed_max" );

	yawCoeff = data.GetFloat( "yaw_coeff" );

	fwdCoeff = data.GetFloat( "fwd_coeff" );
	fwdSpeedDampCoeff = data.GetFloat( "fwd_speed_damping_coeff" );
	fwdSpeedDampPower = data.GetFloat( "fwd_speed_damping_pow" );
	fwdSpeedDampMax = data.GetFloat( "fwd_speed_damping_max" );

	frontCastPos = data.GetFloat( "front_cast" );
	backCastPos = data.GetFloat( "back_cast" );

	castOffset = data.GetFloat( "cast_offset" );
	maxSlope = data.GetFloat( "max_slope" );
	slopeDropoff = data.GetFloat( "slope_dropoff" );

	parkTime = data.GetFloat( "park_time", "0.25" );
	lastParkEffectTime = 0;
	lastUnparkEffectTime = 0;
	effectJoint = parent->GetAnimator()->GetJointHandle( parent->spawnArgs.GetString( "joint_park_fx", "origin" ) );
	oldDriver = NULL;

	lastFrictionScale = 1.0f;

	startParkTime = 0;
	endParkTime = gameLocal.time;
	lastParkUpdateTime = 0;

	memset( &evalState, 0, sizeof( evalState ) );
	evalState.surfaceNormal.Set( 0.0f, 0.0f, 1.0f );

	castStarts.Clear();
	castDirections.Clear();
	castStarts.Append( idVec3( frontCastPos, -80.0f, castOffset ) );
	castStarts.Append( idVec3( frontCastPos, 80.0f, castOffset ) );
	castStarts.Append( idVec3( backCastPos, -80.0f, castOffset ) );
	castStarts.Append( idVec3( backCastPos, 80.0f, castOffset ) );

	castDirections.Append( idVec3( 128.0f, -64.0f, 0.0f ) );
	castDirections.Append( idVec3( 128.0f, 64.0f, 0.0f ) );
	castDirections.Append( idVec3( -64.0f, -64.0f, 0.0f ) );
	castDirections.Append( idVec3( -64.0f, 64.0f, 0.0f ) );

	targetVelocity.Zero();
	targetQuat.Set( 1.0f, 0.0f, 0.0f, 0.0f );

	chosenParkAxis.Identity();
	chosenParkOrigin.Zero();

	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	mainBounds.Clear();
	for ( int i = 0; i < physics->GetNumClipModels(); i++ ) {
		if ( physics->GetContents( i ) ) {
			idBounds bounds = physics->GetBounds( i );
			bounds.TranslateSelf( physics->GetBodyOffset( i ) );
			mainBounds.AddBounds( bounds );
		}
	}
	delete mainClipModel;
	mainClipModel = new idClipModel( idTraceModel( mainBounds ) );
}

void etqwPseudoHover::DoRepulsionForCast( const idVec3 &start, const idVec3 &end, float desiredFraction, trace_t &trace, float &height, int numForces ) {
	idVec3 traceDir = end - start;
	float fullLength = HoverNormalize( traceDir );

	float traceLength = trace.fraction * fullLength;
	float idealLength = desiredFraction * fullLength;

	if ( trace.c.normal.z < 0.2f ) {
		trace.c.normal = evalState.axis[ 2 ];
		traceLength = idealLength;
	}

	float reachingTime = 0.5f;
	if ( trace.fraction < 0.2f ) {
		reachingTime = 0.3f;
	}
	if ( trace.fraction < 0.1f ) {
		reachingTime = 0.15f;
	}

	if ( trace.fraction < 1.0f ) {
		float delta = idealLength - traceLength;
		float futureDistMoved = evalState.linVelocity * traceDir * reachingTime * 0.5f;
		float repulseAccel = 2 * ( delta + futureDistMoved ) / ( reachingTime * reachingTime );

		idVec3 hoverAccel = -repulseAccel * traceDir - evalState.gravity;
		evalState.hoverForce += hoverAccel * evalState.mass / numForces;
		evalState.surfaceNormal += ( 1.0f - trace.fraction ) * trace.c.normal;
	}

	height += trace.fraction;
}

void etqwPseudoHover::DoRepulsors( void ) {
	const idVec3 &upVector = evalState.axis[ 2 ];

	idVec3 forwardLeading = evalState.linVelocity * 0.3f;
	if ( startParkTime != 0 ) {
		forwardLeading.Zero();
	} else {
		forwardLeading -= ( upVector * forwardLeading ) * upVector;
		float fwdLeadLength = forwardLeading.Length();
		if ( fwdLeadLength > 200.0f ) {
			forwardLeading = forwardLeading * ( 200.0f / fwdLeadLength );
		}
	}

	idVec3 traceDirection = -upVector;
	HoverNormalize( traceDirection );

	evalState.hoverForce.Zero();

	float mainTraceLength = hoverHeight;
	if ( startParkTime != 0 ) {
		mainTraceLength = hoverHeight * 3.0f;
	}

	float extraTraceLength = hoverHeight * 3.0f;
	evalState.surfaceNormal.Zero();
	float height = 0.0f;

	memset( &groundTrace, 0, sizeof( groundTrace ) );

	idVec3 start = evalState.origin + 0.3f * castOffset * upVector;
	idVec3 end = start + mainTraceLength * traceDirection;
	end += forwardLeading;

	HoverTrace( groundTrace, start, end, mainClipModel, evalState.axis, parent );

	if ( groundTrace.c.normal.z < 0.2f ) {
		idVec3 downEnd = start + idVec3( 0.0f, 0.0f, -1.0f ) * extraTraceLength;
		HoverTrace( groundTrace, start, downEnd, NULL, mat3_identity, parent );
	}
	DoRepulsionForCast( start, end, hoverHeight / mainTraceLength, groundTrace, height, 2 );
	height = 0.0f;

	int numCasts = castStarts.Num() < castDirections.Num() ? castStarts.Num() : castDirections.Num();
	for ( int i = 0; i < numCasts; i++ ) {
		trace_t currentTrace;

		idVec3 castStart = evalState.origin + castStarts[ i ] * evalState.axis;
		idVec3 castEnd = castStart + extraTraceLength * traceDirection;
		castEnd += forwardLeading;
		castEnd += castDirections[ i ] * evalState.axis;

		HoverTrace( currentTrace, castStart, castEnd, NULL, mat3_identity, parent );

		if ( currentTrace.c.normal.z < 0.2f ) {
			idVec3 downEnd = castStart + idVec3( 0.0f, 0.0f, -1.0f ) * extraTraceLength;
			HoverTrace( currentTrace, castStart, downEnd, NULL, mat3_identity, parent );
		}

		DoRepulsionForCast( castStart, castEnd, hoverHeight / extraTraceLength, currentTrace, height, numCasts + 1 );
	}

	height = height * extraTraceLength / numCasts;
	realHeight = height;
	float normalLength = HoverNormalize( evalState.surfaceNormal );
	if ( normalLength < idMath::FLT_EPSILON ) {
		evalState.surfaceNormal.Set( 0.0f, 0.0f, 1.0f );
	}

	float currentUpVel = evalState.linVelocity * evalState.axis[ 2 ];
	float upForce = evalState.hoverForce * evalState.axis[ 2 ];
	if ( idMath::Fabs( upForce ) > idMath::FLT_EPSILON ) {
		float futureVel = currentUpVel + evalState.timeStep * upForce / evalState.mass;
		float clampedFutureVel = idMath::ClampFloat( -300.0f, 300.0f, futureVel );
		float newUpForce = evalState.mass * ( clampedFutureVel - currentUpVel ) / evalState.timeStep;
		if ( height > hoverHeight && newUpForce > 0.0f ) {
			float f = ( height - hoverHeight ) / hoverHeight * 2.0f;
			float scale = 1.0f + ( 0.3f - 1.0f ) * f;
			scale = idMath::ClampFloat( 0.3f, 1.0f, scale );
			newUpForce *= scale;
		}
		evalState.hoverForce *= newUpForce / upForce;
	}

	grounded = false;
	if ( height < repulsionSpeedHeight ) {
		const idVec3 estFutureVelocity = evalState.linVelocity + evalState.hoverForce * ( evalState.timeStep / evalState.mass );
		const float upVelocity = estFutureVelocity * evalState.surfaceNormal;
		float coefficient = repulsionSpeedCoeff;
		if ( upVelocity > 0.0f ) {
			coefficient *= 0.5f;
		}

		const float neededUpAccel = -upVelocity / evalState.timeStep;
		float upAccel = idMath::ClampFloat( -repulsionSpeedMax, repulsionSpeedMax, neededUpAccel * coefficient );
		evalState.hoverForce += evalState.mass * upAccel * evalState.surfaceNormal;

		grounded = true;
	}
}

void etqwPseudoHover::CalculateSurfaceAxis( void ) {
	if ( evalState.surfaceNormal == vec3_origin ) {
		evalState.surfaceNormal.Set( 0.0f, 0.0f, 1.0f );
	}

	idVec3 surfaceRight = evalState.surfaceNormal.Cross( evalState.axis[ 0 ] );
	HoverNormalize( surfaceRight );
	idVec3 surfaceForward = surfaceRight.Cross( evalState.surfaceNormal );
	HoverNormalize( surfaceForward );

	idMat3 surfaceAxis( surfaceForward, surfaceRight, evalState.surfaceNormal );

	evalState.surfaceQuat = surfaceAxis.ToQuat();
	evalState.surfaceAxis = evalState.surfaceQuat.ToMat3();
}

void etqwPseudoHover::CalculateDrivingForce( const etqwHoverInput_t &input ) {
	if ( parkMode ) {
		evalState.drivingForce.Zero();
		return;
	}

	const idVec3 &surfaceUp = evalState.surfaceAxis[ 2 ];

	idVec3 fwdAccel( input.forward, -input.collective, 0.0f );
	HoverNormalize( fwdAccel );

	idVec3 inputAccel;

	float targetSpeed = 380.0f;
	if ( input.force > 1.0f ) {
		targetSpeed = 605.0f;
	}

	float currentSpeed = evalState.linVelocity * ( fwdAccel * evalState.axis );
	float maxDelta = fwdCoeff * input.force;
	float speedDelta = targetSpeed - currentSpeed;
	if ( speedDelta > 0.0f ) {
		float f = ( speedDelta / targetSpeed ) * 0.15f + 0.85f;
		speedDelta = speedDelta + ( maxDelta - speedDelta ) * f;
		if ( speedDelta > maxDelta ) {
			speedDelta = maxDelta;
		}
	} else {
		speedDelta = 0.0f;
	}

	inputAccel = speedDelta * fwdAccel;

	idVec3 neededForce = evalState.surfaceAxis * inputAccel * evalState.mass - evalState.hoverForce;
	neededForce -= ( neededForce * surfaceUp ) * surfaceUp;
	evalState.drivingForce = neededForce;

	float angleBetween = idMath::ACos( idVec3( 0.0f, 0.0f, 1.0f ) * surfaceUp ) * idMath::M_RAD2DEG;
	if ( angleBetween > maxSlope ) {
		idVec3 slopeRight = surfaceUp.Cross( idVec3( 0.0f, 0.0f, 1.0f ) );
		idVec3 slopeForward = slopeRight.Cross( surfaceUp );

		HoverNormalize( slopeRight );
		HoverNormalize( slopeForward );

		float accelScale = 1.0f - ( angleBetween - maxSlope ) * slopeDropoff;
		if ( accelScale < 0.0f ) {
			accelScale = 0.0f;
		}

		if ( input.force > 1.0f ) {
			accelScale *= accelScale;
		}

		if ( angleBetween > maxSlope * 2.0f ) {
			accelScale = 0.0f;
		}

		float upSlopeComponent = evalState.drivingForce * slopeForward;
		if ( upSlopeComponent > 0.0f ) {
			evalState.drivingForce = evalState.drivingForce - slopeForward * upSlopeComponent * ( 1.0f - accelScale );
		}
		float hoverUpSlopeComponent = evalState.hoverForce * slopeForward;
		if ( hoverUpSlopeComponent > 0.0f ) {
			evalState.hoverForce = evalState.hoverForce - slopeForward * hoverUpSlopeComponent * ( 1.0f - accelScale );
		}

		float intoSlopeComponent = evalState.drivingForce * surfaceUp;
		if ( intoSlopeComponent > 0.0f ) {
			evalState.drivingForce = evalState.drivingForce - surfaceUp * intoSlopeComponent * ( 1.0f - accelScale );
		}
		float hoverIntoSlopeComponent = evalState.hoverForce * slopeForward;
		if ( hoverIntoSlopeComponent > 0.0f ) {
			evalState.hoverForce = evalState.hoverForce - slopeForward * hoverIntoSlopeComponent * ( 1.0f - accelScale );
		}
	}
}

void etqwPseudoHover::CalculateFrictionForce( const etqwHoverInput_t &input ) {
	const idVec3 &surfaceUp = evalState.surfaceAxis[ 2 ];

	idVec3 futureVelocity = evalState.linVelocity + ( evalState.hoverForce + evalState.drivingForce ) * evalState.timeStep / evalState.mass;

	futureVelocity -= ( futureVelocity * surfaceUp ) * surfaceUp;
	float futureSpeed = HoverNormalize( futureVelocity );

	float futureVelDamp = -fwdSpeedDampCoeff * HoverSignedPower( futureSpeed, fwdSpeedDampPower );
	futureVelDamp = idMath::ClampFloat( -fwdSpeedDampMax, fwdSpeedDampMax, futureVelDamp );
	if ( idMath::Fabs( input.force ) > 0.0f ) {
		futureVelDamp /= input.force;
	} else {
		futureVelDamp = 0.0f;
	}

	float frictionScaleCutoff = 128.0f;
	float frictionScaleMax = 15.0f;
	float frictionScalePower = 0.5f;
	float frictionScale = 0.8f;

	float parkTimeRemaining = parkTime;
	if ( startParkTime != 0 ) {
		parkTimeRemaining = parkTime - MS2SEC( gameLocal.time - startParkTime );
	} else if ( endParkTime != 0 ) {
		parkTimeRemaining = MS2SEC( gameLocal.time - endParkTime );
	}
	parkTimeRemaining /= parkTime;
	parkTimeRemaining = idMath::ClampFloat( 0.0f, 1.0f, parkTimeRemaining );
	float parkScale = parkTimeRemaining;

	if ( parkTimeRemaining < 1.0f || ( input.forward == 0.0f && input.collective == 0.0f ) ) {
		if ( futureSpeed < frictionScaleCutoff ) {
			frictionScale = ( frictionScaleCutoff - futureSpeed ) / frictionScaleCutoff;
			frictionScale = idMath::Pow( frictionScale, frictionScalePower );
			frictionScale = frictionScale * frictionScaleMax + 1.0f;
		} else {
			lastFrictionScale = 1.0f;
			futureVelDamp = -( futureSpeed / evalState.timeStep ) / 5.0f;
		}
	} else {
		lastFrictionScale = 1.0f;
	}

	frictionScale = lastFrictionScale * 0.7f + frictionScale * 0.3f;
	frictionScale *= parkScale;
	lastFrictionScale = frictionScale;

	evalState.frictionForce = futureVelDamp * evalState.mass * frictionScale * futureVelocity;
}

void etqwPseudoHover::CalculateTilting( const etqwHoverInput_t &input ) {
	evalState.surfaceMatchingQuat = evalState.surfaceQuat;

	if ( startParkTime == 0 ) {
		idVec3 inputMove( -input.forward, -( input.collective + 2.0f * input.steerAngle ) * 0.5f, 0.0f );
		inputMove *= 2.5f * input.force;

		idRotation pitchRotation( vec3_origin, evalState.axis[ 1 ], inputMove.x );
		idRotation yawRotation( vec3_origin, evalState.axis[ 0 ], inputMove.y );
		evalState.surfaceMatchingQuat *= pitchRotation.ToQuat();
		evalState.surfaceMatchingQuat *= yawRotation.ToQuat();
	}

	targetQuat = evalState.surfaceMatchingQuat;
}

void etqwPseudoHover::CalculateYaw( const etqwHoverInput_t &input ) {
	float yawVel = -yawCoeff * input.steerAngle * input.force * 0.04f;
	if ( input.forward < 0.0f ) {
		yawVel = -yawVel;
	}
	evalState.steeringAngVel = evalState.axis[ 2 ] * yawVel;

	float parkTimeRemaining = 1.0f;
	if ( startParkTime != 0 ) {
		parkTimeRemaining = parkTime - MS2SEC( gameLocal.time - startParkTime );
	} else if ( endParkTime != 0 ) {
		parkTimeRemaining = MS2SEC( gameLocal.time - endParkTime );
	}
	parkTimeRemaining /= parkTime;
	parkTimeRemaining = idMath::ClampFloat( 0.0f, 1.0f, parkTimeRemaining );
	evalState.steeringAngVel *= parkTimeRemaining;

	float rotation = RAD2DEG( -yawVel * parkTimeRemaining * evalState.timeStep * 3.0f );
	idRotation rot( vec3_origin, evalState.axis[ 2 ], rotation );
	targetQuat = targetQuat * rot.ToQuat();
}

void etqwPseudoHover::ChooseParkPosition( void ) {
	grounded = false;

	float midHeight = ( mainBounds[ 0 ].z + mainBounds[ 1 ].z ) * 0.5f;
	idVec3 castOffsetVec = midHeight * evalState.axis[ 2 ];

	idVec3 traceVector( 0.0f, 0.0f, -1024.0f );

	idVec3 start = evalState.origin;
	idVec3 end = start + traceVector;
	HoverTrace( groundTrace, start, end, mainClipModel, evalState.axis, parent );
	grounded |= groundTrace.fraction < 1.0f;

	start = evalState.origin + mainBounds[ 1 ].x * evalState.axis[ 0 ] + castOffsetVec;
	end = start + traceVector;
	HoverTrace( groundTrace, start, end, NULL, mat3_identity, parent );
	grounded |= groundTrace.fraction < 1.0f;
	idVec3 frontEndPoint = groundTrace.endpos;

	start = evalState.origin + mainBounds[ 0 ].x * evalState.axis[ 0 ] + castOffsetVec;
	end = start + traceVector;
	HoverTrace( groundTrace, start, end, NULL, mat3_identity, parent );
	grounded |= groundTrace.fraction < 1.0f;
	idVec3 backEndPoint = groundTrace.endpos;

	start = evalState.origin + mainBounds[ 1 ].y * evalState.axis[ 1 ] + castOffsetVec;
	end = start + traceVector;
	HoverTrace( groundTrace, start, end, NULL, mat3_identity, parent );
	grounded |= groundTrace.fraction < 1.0f;
	idVec3 leftEndPoint = groundTrace.endpos;

	start = evalState.origin + mainBounds[ 0 ].y * evalState.axis[ 1 ] + castOffsetVec;
	end = start + traceVector;
	HoverTrace( groundTrace, start, end, NULL, mat3_identity, parent );
	grounded |= groundTrace.fraction < 1.0f;
	idVec3 rightEndPoint = groundTrace.endpos;

	if ( !grounded ) {
		evalState.surfaceNormal = vec3_origin;
		return;
	}

	idVec3 frontBackDir = frontEndPoint - backEndPoint;
	HoverNormalize( frontBackDir );
	float pitchAngle = idMath::ACos( idVec3( 0.0f, 0.0f, 1.0f ) * frontBackDir ) * idMath::M_RAD2DEG - 90.0f;

	idVec3 leftRightDir = rightEndPoint - leftEndPoint;
	HoverNormalize( leftRightDir );
	float rollAngle = idMath::ACos( idVec3( 0.0f, 0.0f, 1.0f ) * leftRightDir ) * idMath::M_RAD2DEG - 90.0f;

	float yawAngle = evalState.axis.ToAngles().yaw;

	idAngles newAngles( pitchAngle, yawAngle, rollAngle );
	idMat3 chosenAxis = newAngles.ToMat3();
	chosenParkAxis = chosenAxis;

	start = evalState.origin;
	end = start - 1024.0f * chosenParkAxis[ 2 ];
	HoverTrace( groundTrace, start, end, mainClipModel, chosenAxis, parent );

	chosenParkOrigin = groundTrace.endpos + chosenParkAxis[ 2 ] * parkHeight;

	foundPark = true;
}

void etqwPseudoHover::DoParkRepulsors( void ) {
	float timeRemaining = parkTime - MS2SEC( gameLocal.time - startParkTime );
	if ( timeRemaining < evalState.timeStep ) {
		timeRemaining = evalState.timeStep;
	}

	if ( !foundPark ) {
		chosenParkAxis = evalState.axis;
		chosenParkOrigin = evalState.origin;
	}

	evalState.surfaceNormal = chosenParkAxis[ 2 ];
	idVec3 distToMove = chosenParkOrigin - evalState.origin;

	if ( chosenParkAxis[ 2 ] == vec3_origin ) {
		return;
	}

	float distToMoveLength = distToMove.Length();

	if ( distToMoveLength < 25.0f ) {
		lockedPark = true;
	}

	if ( distToMoveLength > 512.0f ) {
		lockedPark = false;
	}

	idVec3 neededAcceleration;
	if ( distToMoveLength < 10.0f ) {
		neededAcceleration = -0.2f * evalState.linVelocity / evalState.timeStep;
	} else {
		idVec3 neededVelocity = distToMove / timeRemaining;
		float neededVelocityLength = neededVelocity.Length();
		if ( neededVelocityLength > 100.0f ) {
			neededVelocity *= 100.0f / neededVelocityLength;
		}

		idVec3 vDelta = neededVelocity - evalState.linVelocity;
		neededAcceleration = vDelta / evalState.timeStep;
	}

	float accelLength = neededAcceleration.Length();
	if ( accelLength > 500.0f ) {
		neededAcceleration *= 500.0f / accelLength;
	}

	neededAcceleration -= evalState.gravity;
	evalState.hoverForce = neededAcceleration * evalState.mass;
}

void etqwPseudoHover::PlayParkEffect( const char *effect, const char *sound, bool withSound ) {
	idVec3 origin;
	idMat3 axis;
	if ( effectJoint != INVALID_JOINT ) {
		parent->GetJointWorldTransform( effectJoint, gameLocal.time, origin, axis );
	} else {
		origin = parent->GetPhysics()->GetOrigin();
		axis = parent->GetPhysics()->GetAxis();
	}
	const char *effectName = parent->spawnArgs.GetString( effect );
	if ( effectName[ 0 ] ) {
		gameLocal.PlayEffect( effectName, origin, axis );
	}
	if ( withSound ) {
		parent->StartSound( sound, SND_CHANNEL_BODY3, 0, false, NULL );
	}
}

void etqwPseudoHover::UpdatePrePhysics( const etqwHoverInput_t &input, bool &wantsSiegeMode ) {
	evalState.physics = parent->GetRBPhysics();

	evalState.timeStep = MS2SEC( parent->GetStepMsec() );
	evalState.driver = parent->GetDriver();

	bool emped = gameLocal.time < parent->empEndTime;

	bool wantsHandBrake = input.handBraking;
	if ( wantsHandBrake ) {
		float angleBetween = idMath::ACos( idVec3( 0.0f, 0.0f, 1.0f ) * evalState.surfaceNormal ) * idMath::M_RAD2DEG;
		if ( angleBetween > maxSlope ) {
			wantsHandBrake = false;
			wantsSiegeMode = false;
		}
	}

	if ( parkMode && ( !wantsHandBrake || !grounded ) && !emped ) {
		parkMode = false;
		foundPark = false;
		lockedPark = false;
		startParkTime = 0;
		endParkTime = gameLocal.time;
		if ( gameLocal.time - lastUnparkEffectTime > 500 ) {
			PlayParkEffect( "fx_park_disengage", "snd_park_disengage", oldDriver.GetEntity() != NULL );
			lastUnparkEffectTime = gameLocal.time;
		}
	} else if ( ( emped || wantsHandBrake ) && !parkMode && grounded ) {
		parkMode = true;
		foundPark = false;
		lockedPark = false;
		startParkTime = gameLocal.time;
		lastParkUpdateTime = 0;
		endParkTime = 0;
		if ( gameLocal.time - lastParkEffectTime > 500 ) {
			PlayParkEffect( "fx_park_engage", "snd_park_engage", evalState.driver != NULL );
			lastParkEffectTime = gameLocal.time;
		}
	}
	oldDriver = evalState.driver;

	evalState.origin = evalState.physics->GetOrigin();
	evalState.axis = evalState.physics->GetAxis();
	evalState.mass = evalState.physics->GetMass( -1 );
	evalState.gravity = evalState.physics->GetGravity();

	evalState.linVelocity = evalState.physics->GetLinearVelocity() + evalState.gravity * evalState.timeStep;
	evalState.angVelocity = evalState.physics->GetAngularVelocity();

	if ( parkMode && lockedPark ) {
		for ( int i = 0; i < evalState.physics->GetNumContacts(); i++ ) {
			const contactInfo_t &contact = evalState.physics->GetContact( i );
			idEntity *contactEnt = contact.entityNum >= 0 && contact.entityNum < MAX_GENTITIES ? gameLocal.entities[ contact.entityNum ] : NULL;
			if ( contactEnt != NULL && contactEnt->IsType( etqwVehicle::Type ) && !contactEnt->GetPhysics()->IsPushable() ) {
				lockedPark = false;
				foundPark = false;
			}
		}
	}

	if ( parkMode && ( !foundPark || gameLocal.time > lastParkUpdateTime + 750 ) && !lockedPark ) {
		foundPark = false;
		ChooseParkPosition();
		lastParkUpdateTime = gameLocal.time;
	}

	if ( !parkMode ) {
		DoRepulsors();
	} else if ( !lockedPark ) {
		DoParkRepulsors();
	}

	if ( !lockedPark ) {
		CalculateSurfaceAxis();
		CalculateDrivingForce( input );
		CalculateFrictionForce( input );
		CalculateTilting( input );
		CalculateYaw( input );

		idVec3 force = evalState.drivingForce + evalState.frictionForce + evalState.hoverForce;
		targetVelocity = evalState.linVelocity + evalState.timeStep * force / evalState.mass;

		evalState.physics->Activate();
	}
}

int etqwPseudoHover::AddCustomConstraints( constraintInfo_t *list, int max ) {
	if ( !grounded || max < 6 ) {
		return 0;
	}

	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	const float timeStep = MS2SEC( parent->GetStepMsec() );

	idVec3 targVel;
	idVec3 targAngVel;
	idQuat toQuat;
	float angVelDamp = 0.05f;

	if ( !lockedPark ) {
		targVel = targetVelocity;
		toQuat = targetQuat;
	} else {
		idVec3 delta = 0.2f * ( chosenParkOrigin - physics->GetOrigin() );
		delta /= timeStep;
		delta *= 0.5f;
		targVel = delta;
		toQuat = chosenParkAxis.ToQuat();
		angVelDamp = 0.1f;
	}

	idQuat fromQuat = physics->GetAxis().ToQuat();
	idQuat diffQuat = toQuat.Inverse() * fromQuat;
	targAngVel = ( HoverQuatToAngularVelocity( diffQuat ) - physics->GetAngularVelocity() * angVelDamp ) / timeStep;

	idVec3 comWorld = physics->GetMainCenterOfMass() * physics->GetAxis() + physics->GetOrigin();

	idVec3 force = ( targVel - physics->GetLinearVelocity() ) / timeStep;
	float forceLength = HoverNormalize( force );
	if ( forceLength > 4000.0f ) {
		forceLength = 4000.0f;
	}
	force = force * forceLength;
	force -= physics->GetGravity();
	force *= physics->GetMainMass();

	idVec3 alpha = ( targAngVel - physics->GetAngularVelocity() ) / timeStep;
	float alphaLength = HoverNormalize( alpha );
	if ( alphaLength > 400.0f ) {
		alphaLength = 400.0f;
	}
	alpha = alpha * alphaLength;
	alpha *= physics->GetMainInertiaTensor();

	for ( int i = 0; i < 3; i++ ) {
		constraintInfo_t &v = list[ i ];
		v.j.SubVec3( 0 ).Zero();
		v.j.SubVec3( 0 )[ i ] = 1.0f;
		v.j.SubVec3( 1 ).Zero();
		v.boxIndex = -1;
		v.error = HOVER_CONTACT_LCP_EPSILON;
		v.pos = comWorld;
		v.lm = 0.0f;
		v.c = -targVel[ i ];
		if ( force[ i ] < 0.0f ) {
			v.lo = force[ i ];
			v.hi = 0.0f;
		} else {
			v.hi = force[ i ];
			v.lo = 0.0f;
		}

		constraintInfo_t &w = list[ 3 + i ];
		w.j.SubVec3( 0 ).Zero();
		w.j.SubVec3( 1 ).Zero();
		w.j.SubVec3( 1 )[ i ] = 1.0f;
		w.boxIndex = -1;
		w.error = HOVER_CONTACT_LCP_EPSILON;
		w.pos = comWorld;
		w.lm = 0.0f;
		w.c = -targAngVel[ i ];
		if ( alpha[ i ] < 0.0f ) {
			w.lo = alpha[ i ];
			w.hi = 0.0f;
		} else {
			w.hi = alpha[ i ];
			w.lo = 0.0f;
		}
	}

	return 6;
}

void etqwAntiPitch::Init( etqwVehicle *vehicle, const idDict &data ) {
	parent = vehicle;
	currentStrength = 0.0f;
	active = false;
	startAngle = data.GetFloat( "angle_start", "15" );
	endAngle = data.GetFloat( "angle_end", "45" );
	strength = data.GetFloat( "strength", "1" );
	needsGround = data.GetBool( "needs_ground", "1" );
	if ( endAngle <= startAngle + 0.1f ) {
		endAngle = startAngle + 0.1f;
	}
}

void etqwAntiPitch::UpdatePrePhysics( void ) {
	active = false;
	if ( parent->GetDriver() == NULL ) {
		return;
	}
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	if ( needsGround && !physics->GetNumContacts() && !physics->InWater() ) {
		return;
	}
	idAngles myAngles = physics->GetAxis().ToAngles();
	myAngles.Normalize180();
	idMat3 levelAxis = idAngles( 0.0f, myAngles.yaw, myAngles.roll ).ToMat3();
	float angleBetween = idMath::Fabs( idMath::ACos( levelAxis[ 2 ] * physics->GetAxis()[ 2 ] ) ) * idMath::M_RAD2DEG;
	if ( angleBetween < startAngle ) {
		return;
	}
	active = true;
	if ( angleBetween > endAngle ) {
		angleBetween = endAngle;
	}
	currentStrength = strength * ( angleBetween - startAngle ) / ( endAngle - startAngle );
}

int etqwAntiPitch::AddCustomConstraints( constraintInfo_t *list, int max ) {
	if ( !active || max < 1 ) {
		return 0;
	}
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	const float timeStep = MS2SEC( parent->GetStepMsec() );
	const idMat3 &axis = physics->GetAxis();
	idVec3 comWorld = physics->GetMainCenterOfMass() * axis + physics->GetOrigin();

	idAngles angles = axis.ToAngles();
	angles.Normalize180();
	idAngles clampedAngles = angles;
	clampedAngles.pitch = idMath::ClampFloat( -endAngle, endAngle, clampedAngles.pitch );

	float angVelDamp = 0.05f;
	idAngles diffAngles = clampedAngles - angles;
	diffAngles.Normalize180();
	diffAngles.pitch = idMath::ClampFloat( -5.0f, 5.0f, diffAngles.pitch );

	float pitchVelocity = physics->GetAngularVelocity() * axis[ 1 ];
	float neededVelocity = DEG2RAD( diffAngles.pitch / timeStep );
	float targetPitchVel = neededVelocity - pitchVelocity * angVelDamp;

	float pitchImpulse = currentStrength * ( targetPitchVel - pitchVelocity ) / timeStep;
	pitchImpulse *= ( physics->GetMainInertiaTensor() * axis[ 1 ] ) * axis[ 1 ];

	if ( idMath::Fabs( pitchImpulse ) < idMath::FLT_EPSILON ) {
		return 0;
	}

	constraintInfo_t &wx = list[ 0 ];
	wx.j.SubVec3( 0 ).Zero();
	wx.j.SubVec3( 1 ) = axis[ 1 ];
	wx.boxIndex = -1;
	wx.error = HOVER_CONTACT_LCP_EPSILON;
	wx.pos = comWorld;
	wx.lm = 0.0f;
	wx.c = -targetPitchVel;
	if ( pitchImpulse < 0.0f ) {
		wx.lo = pitchImpulse;
		wx.hi = 0.0f;
	} else {
		wx.hi = pitchImpulse;
		wx.lo = 0.0f;
	}
	return 1;
}

class etqwDesecratorMotor : public etqwVehicleMotor {
public:
							etqwDesecratorMotor( void );
	virtual					~etqwDesecratorMotor( void );

	virtual bool			Init( etqwVehicle *vehicle, const idDeclEtqwVehicleScript *script );
	virtual void			UpdatePrePhysics( idPlayer *driver, bool engineRunning );
	virtual int				AddCustomConstraints( constraintInfo_t *list, int max );
	virtual bool			UpdateVisuals( idAnimator *animator );
	virtual bool			RestNeedsGround( void ) const { return !inSiegeMode; }

private:
	etqwVehicle *			vehicle;
	idList<etqwHoverPad>	hoverPads;
	idList<etqwPseudoHover *> pseudoHovers;
	idList<etqwAntiPitch>	antiPitches;
	idList<int>				hoverPadParts;
	idList<int>				pseudoHoverParts;
	idList<int>				antiPitchParts;
	etqwHoverInput_t		input;
	idPlayer *				lastDriver;
	bool					wantsSiegeMode;
	bool					inSiegeMode;
	bool					engineOn;

	void					SetupInput( idPlayer *driver, bool engineRunning );
};

etqwDesecratorMotor::etqwDesecratorMotor( void ) {
	vehicle = NULL;
	memset( &input, 0, sizeof( input ) );
	lastDriver = NULL;
	wantsSiegeMode = true;
	inSiegeMode = false;
	engineOn = false;
}

etqwDesecratorMotor::~etqwDesecratorMotor( void ) {
	pseudoHovers.DeleteContents( true );
}

bool etqwDesecratorMotor::Init( etqwVehicle *_vehicle, const idDeclEtqwVehicleScript *script ) {
	vehicle = _vehicle;
	const idList<idDeclEtqwVehicleScript::part_t> &parts = script->parts;
	for ( int i = 0; i < parts.Num(); i++ ) {
		if ( !parts[ i ].type.Icmp( "hover" ) ) {
			hoverPads.Alloc().Init( vehicle, parts[ i ].data );
			hoverPadParts.Append( i );
		} else if ( !parts[ i ].type.Icmp( "pseudoHover" ) ) {
			etqwPseudoHover *hover = new etqwPseudoHover;
			hover->Init( vehicle, parts[ i ].data );
			pseudoHovers.Append( hover );
			pseudoHoverParts.Append( i );
		} else if ( !parts[ i ].type.Icmp( "antipitch" ) ) {
			antiPitches.Alloc().Init( vehicle, parts[ i ].data );
			antiPitchParts.Append( i );
		}
	}
	if ( !pseudoHovers.Num() ) {
		gameLocal.Warning( "vehicle '%s': no pseudoHover part", vehicle->GetName() );
		return false;
	}
	return true;
}

void etqwDesecratorMotor::SetupInput( idPlayer *driver, bool engineRunning ) {
	if ( driver != lastDriver ) {
		wantsSiegeMode = driver == NULL;
		lastDriver = driver;
	}

	memset( &input, 0, sizeof( input ) );
	bool braking = false;
	float strafing = 0.0f;
	idVec3 directions = vec3_origin;

	if ( driver != NULL && engineRunning ) {
		input.player = driver;
		const usercmd_t &cmd = driver->usercmd;
		directions.Set( cmd.forwardmove / 127.0f, cmd.rightmove / 127.0f, cmd.upmove / 127.0f );
		if ( cmd.buttons & BUTTON_5 ) {
			strafing -= 1.0f;
		}
		if ( cmd.buttons & BUTTON_6 ) {
			strafing += 1.0f;
		}

		if ( directions.z > 0.0f && wantsSiegeMode ) {
			wantsSiegeMode = false;
		} else if ( directions.z < 0.0f && !wantsSiegeMode ) {
			wantsSiegeMode = true;
		}

		input.forward = directions.x;
		input.collective = strafing;
		input.steerAngle = directions.y;
	} else {
		braking = true;
	}

	bool canThrust = false;
	if ( driver != NULL && !wantsSiegeMode ) {
		if ( idMath::Fabs( directions.x ) > 0.0f || strafing != 0.0f ) {
			canThrust = ( driver->usercmd.flags & UCF_SPRINT ) != 0;
		}
	}

	input.force = 1.0f;
	if ( canThrust ) {
		input.force = 1.3f;
	}

	input.braking = braking;
	input.handBraking = wantsSiegeMode;
	UI_HookVehicleOverDrive( driver, canThrust ? 1.0f : 0.5f );
}

void etqwDesecratorMotor::UpdatePrePhysics( idPlayer *driver, bool engineRunning ) {
	engineOn = engineRunning;
	SetupInput( driver, engineRunning );
	for ( int i = 0; i < pseudoHovers.Num(); i++ ) {
		if ( vehicle->IsPartHidden( pseudoHoverParts[ i ] ) ) {
			continue;
		}
		pseudoHovers[ i ]->UpdatePrePhysics( input, wantsSiegeMode );
	}
	inSiegeMode = pseudoHovers[ 0 ]->IsLockedPark();
	for ( int i = 0; i < antiPitches.Num(); i++ ) {
		if ( vehicle->IsPartHidden( antiPitchParts[ i ] ) ) {
			continue;
		}
		antiPitches[ i ].UpdatePrePhysics();
	}
}

int etqwDesecratorMotor::AddCustomConstraints( constraintInfo_t *list, int max ) {
	int num = 0;
	for ( int i = 0; i < pseudoHovers.Num(); i++ ) {
		num += pseudoHovers[ i ]->AddCustomConstraints( list + num, max - num );
	}
	for ( int i = 0; i < antiPitches.Num(); i++ ) {
		num += antiPitches[ i ].AddCustomConstraints( list + num, max - num );
	}
	return num;
}

bool etqwDesecratorMotor::UpdateVisuals( idAnimator *animator ) {
	bool changed = false;
	for ( int i = 0; i < hoverPads.Num(); i++ ) {
		if ( vehicle->IsPartHidden( hoverPadParts[ i ] ) ) {
			continue;
		}
		changed |= hoverPads[ i ].UpdateVisuals( animator, input, engineOn );
	}
	return changed;
}

static etqwVehicleMotor *AllocDesecratorMotor( void ) {
	return new etqwDesecratorMotor;
}

static etqwVehicleMotorType desecratorMotorType( "desecrator", AllocDesecratorMotor );
