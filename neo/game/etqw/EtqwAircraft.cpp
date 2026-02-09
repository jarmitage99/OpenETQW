#include "sys/platform.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"
#include "WorldSpawn.h"

#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/EtqwDamage.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"

idCVar ui_advancedFlightControls( "ui_advancedFlightControls", "0", CVAR_GAME | CVAR_USERINFO | CVAR_ARCHIVE | CVAR_BOOL, "if true, advanced flight controls are activated" );
idCVar ui_swapFlightYawAndRoll( "ui_swapFlightYawAndRoll", "0", CVAR_GAME | CVAR_USERINFO | CVAR_ARCHIVE | CVAR_BOOL, "if true, swaps the yaw & roll controls for flying vehicles - mouse becomes yaw and keys become roll" );

static const float AIR_GOAL_SPEED_TAIL = 1000.0f;
static const float AIR_LIFT_SPEED_FRAC = 0.90f;

static float AirMetresToInches( float value ) {
	return value * 39.37f;
}

static float AirKPHToUPS( float value ) {
	return AirMetresToInches( value ) / 3.6f;
}

typedef struct etqwAirInput_s {
	idPlayer *				player;
	float					collective;
	float					yaw;
	float					pitch;
	float					roll;
} etqwAirInput_t;

typedef struct etqwAirState_s {
	bool					isLanding;
	int						landingGearChangeTime;
	int						landingGearChangeEndTime;
	float					flightCeilingLower;
	float					flightCeilingUpper;
	bool					deathThroes;
	bool					careening;
	int						careenTime;
	float					careenRoll;
	float					careenPitch;
	float					careenPitchExtreme;
	float					careenYaw;
	float					careenLift;
	float					careenLiftExtreme;
	float					careenCollective;
	int						careenCruiseTime;
} etqwAirState_t;

static float AirCareenRoll( const etqwAirState_t &state, const sdPhysics_RigidBodyMultiple *physics ) {
	if ( state.careenTime <= state.careenCruiseTime ) {
		return 0.0f;
	}
	float bankSpeed = physics->GetAngularVelocity() * physics->GetAxis()[ 0 ];
	return bankSpeed <= 0.0f ? -state.careenRoll : state.careenRoll;
}

static float AirCareenPitch( const etqwAirState_t &state, const sdPhysics_RigidBodyMultiple *physics ) {
	if ( state.careenTime >= state.careenCruiseTime ) {
		return -state.careenPitchExtreme;
	}
	float pitchSpeed = physics->GetAngularVelocity() * physics->GetAxis()[ 1 ];
	return pitchSpeed <= 0.0f ? state.careenPitch : -state.careenPitch;
}

static float AirCareenYaw( const etqwAirState_t &state, const sdPhysics_RigidBodyMultiple *physics ) {
	if ( state.careenTime <= state.careenCruiseTime ) {
		return 0.0f;
	}
	float yawSpeed = physics->GetAngularVelocity() * physics->GetAxis()[ 2 ];
	return yawSpeed <= 0.0f ? -state.careenYaw : state.careenYaw;
}

static float AirCareenLiftScale( const etqwAirState_t &state ) {
	if ( state.careenTime < state.careenCruiseTime * 2 ) {
		return state.careenLift;
	}
	return state.careenLiftExtreme;
}

static float AirCeilingScale( const etqwAirState_t &state, float height ) {
	if ( height <= state.flightCeilingLower ) {
		return 1.0f;
	}
	if ( height > state.flightCeilingUpper ) {
		return 0.0f;
	}
	return 1.0f - ( height - state.flightCeilingLower ) / ( state.flightCeilingUpper - state.flightCeilingLower );
}

static float AirLandingFraction( const etqwAirState_t &state ) {
	int start = state.landingGearChangeTime;
	int length = state.landingGearChangeEndTime - start;
	float frac = length ? idMath::ClampFloat( 0.0f, 1.0f, ( gameLocal.time - start ) / static_cast<float>( length ) ) : 1.0f;
	return Square( frac );
}

static void AirSwapXZ( idVec3 &v ) {
	float temp = v.x;
	v.x = v.z;
	v.z = temp;
}

class etqwRotor {
public:
	bool					Init( etqwVehicle *vehicle, const idDict &data );
	void					UpdatePrePhysics( const etqwAirInput_t &input, const etqwAirState_t &state );
	bool					UpdateVisuals( idAnimator *animator );
	float					GetSpeed( void ) const { return speed; }

private:
	typedef struct rotorJoint_s {
		jointHandle_t		joint;
		idMat3				jointAxes;
		float				speedScale;
		float				angle;
		bool				isYaw;
	} rotorJoint_t;

	void					UpdateMain( const etqwAirInput_t &input, const etqwAirState_t &state );
	void					UpdateTail( const etqwAirInput_t &input, const etqwAirState_t &state );
	float					GetTopGoalSpeed( void ) const;

	etqwVehicle *			parent;
	idVec3					jointOrg;
	bool					isTail;
	float					liftCoefficient;
	float					maxPitchDeflect;
	float					maxYawDeflect;
	float					cyclicBankRate;
	float					cyclicPitchRate;
	float					sideScale;
	float					zOffset;
	float					speed;
	idList<rotorJoint_t>	animJoints;
};

bool etqwRotor::Init( etqwVehicle *vehicle, const idDict &data ) {
	parent = vehicle;
	idAnimator *animator = parent->GetAnimator();
	jointHandle_t joint = animator->GetJointHandle( data.GetString( "joint" ) );
	if ( joint == INVALID_JOINT ) {
		gameLocal.Warning( "vehicle '%s': rotor joint '%s' not found", parent->GetName(), data.GetString( "joint" ) );
		return false;
	}
	idMat3 jointAxis;
	animator->GetJointTransform( joint, gameLocal.time, jointOrg, jointAxis );

	liftCoefficient = data.GetFloat( "lift" );
	const char *typeName = data.GetString( "rotortype", "main" );
	if ( !idStr::Icmp( typeName, "main" ) ) {
		isTail = false;
	} else if ( !idStr::Icmp( typeName, "tail" ) ) {
		isTail = true;
	} else {
		gameLocal.Warning( "vehicle '%s': invalid rotor type '%s'", parent->GetName(), typeName );
		return false;
	}

	maxPitchDeflect = data.GetFloat( "maxPitchDeflect" );
	maxYawDeflect = data.GetFloat( "maxYawDeflect" );
	cyclicBankRate = data.GetFloat( "cyclicBankRate" ) * 0.033f;
	cyclicPitchRate = data.GetFloat( "cyclicPitchRate" ) * 0.033f;

	int count = data.GetInt( "num_blades" );
	for ( int i = 0; i < count; i++ ) {
		rotorJoint_t &j = animJoints.Alloc();
		const char *bladeJointName = data.GetString( va( "blade%i_joint", i + 1 ) );
		j.joint = animator->GetJointHandle( bladeJointName );
		idVec3 bladeOrg;
		j.jointAxes.Identity();
		if ( j.joint == INVALID_JOINT ) {
			gameLocal.Warning( "vehicle '%s': rotor blade joint '%s' not found", parent->GetName(), bladeJointName );
		} else {
			animator->GetJointTransform( j.joint, gameLocal.time, bladeOrg, j.jointAxes );
		}
		j.speedScale = data.GetFloat( va( "blade%i_speedScale", i + 1 ) );
		j.isYaw = data.GetInt( va( "blade%i_yaw", i + 1 ) ) != 0;
		j.angle = 0.0f;
	}

	speed = 0.0f;
	sideScale = data.GetFloat( "force_side_scale", "1" );
	zOffset = data.GetFloat( "z_offset", "0" );
	return true;
}

float etqwRotor::GetTopGoalSpeed( void ) const {
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	return ( physics->GetMainMass() * -physics->GetGravity()[ 2 ] ) / liftCoefficient;
}

void etqwRotor::UpdateMain( const etqwAirInput_t &input, const etqwAirState_t &state ) {
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	const idMat3 &bodyaxis = physics->GetAxis();
	idVec3 bodyorg = physics->GetOrigin() + ( physics->GetMainCenterOfMass() * bodyaxis );
	bool alive = parent->health > 0;
	idVec3 rotorAxis = bodyaxis[ 2 ];
	const idAngles bodyangles = bodyaxis.ToAngles();

	idMat3 rotateAxes = idAngles( 0.0f, -bodyangles.yaw, 0.0f ).ToMat3();
	rotorAxis *= rotateAxes;

	AirSwapXZ( rotorAxis );
	idAngles angles = rotorAxis.ToAngles();
	angles.pitch = idMath::AngleNormalize180( angles.pitch );
	if ( angles.pitch < 0.0f ) {
		angles.pitch += maxPitchDeflect;
		if ( angles.pitch > 0.0f ) {
			angles.pitch = 0.0f;
		}
	} else {
		angles.pitch -= maxPitchDeflect;
		if ( angles.pitch < 0.0f ) {
			angles.pitch = 0.0f;
		}
	}

	angles.yaw = idMath::AngleNormalize180( angles.yaw );
	if ( angles.yaw < 0.0f ) {
		angles.yaw += maxYawDeflect;
		if ( angles.yaw > 0.0f ) {
			angles.yaw = 0.0f;
		}
	} else {
		angles.yaw -= maxYawDeflect;
		if ( angles.yaw < 0.0f ) {
			angles.yaw = 0.0f;
		}
	}

	rotorAxis = angles.ToForward();
	AirSwapXZ( rotorAxis );

	rotorAxis *= rotateAxes.Transpose();
	rotorAxis[ 0 ] *= sideScale;
	rotorAxis[ 0 ] = idMath::ClampFloat( -1.0f, 1.0f, rotorAxis[ 0 ] );
	rotorAxis[ 1 ] *= sideScale;
	rotorAxis[ 1 ] = idMath::ClampFloat( -1.0f, 1.0f, rotorAxis[ 1 ] );

	bool deadZone = ( angles.pitch == 0.0f ) && ( angles.yaw == 0.0f ) && physics->HasGroundContacts();

	if ( alive ) {
		float inputRoll = 0.0f;
		float inputPitch = 0.0f;
		if ( !deadZone && input.player != NULL ) {
			inputRoll = input.roll;
			inputPitch = input.pitch;
		}
		inputRoll = idMath::ClampFloat( -2.0f, 2.0f, inputRoll );
		inputPitch = idMath::ClampFloat( -2.0f, 2.0f, inputPitch );

		float cyclicBank = ( inputRoll / 180.0f ) * cyclicBankRate;
		float cyclicPitch = ( inputPitch / 180.0f ) * cyclicPitchRate;

		if ( state.deathThroes ) {
			cyclicPitch = 45.0f;
		}
		if ( state.careening ) {
			cyclicBank = AirCareenRoll( state, physics );
			cyclicPitch = AirCareenPitch( state, physics );
		}

		bodyorg += cyclicPitch * bodyaxis[ 0 ];
		bodyorg += cyclicBank * bodyaxis[ 1 ];
	}

	float frac = AirLandingFraction( state );
	if ( state.careening ) {
		frac = AirCareenLiftScale( state );
	}
	if ( state.isLanding && !state.careening ) {
		speed = GetTopGoalSpeed() * ( 1.0f - frac );
	} else {
		speed = GetTopGoalSpeed() * frac;
	}

	float speedFrac = speed / GetTopGoalSpeed();
	if ( speedFrac > AIR_LIFT_SPEED_FRAC ) {
		float lift = 1.0f + input.collective;
		if ( state.careening ) {
			lift += state.careenCollective;
		}
		lift *= speed * liftCoefficient;
		lift *= AirCeilingScale( state, physics->GetOrigin()[ 2 ] );

		physics->AddForce( 0, bodyorg, rotorAxis * lift );

		parent->GetRenderEntity()->shaderParms[ SHADERPARM_ALPHA ] = ( speedFrac - AIR_LIFT_SPEED_FRAC ) / ( 1.0f - AIR_LIFT_SPEED_FRAC );
	} else {
		parent->GetRenderEntity()->shaderParms[ SHADERPARM_ALPHA ] = 0.0f;
	}
}

void etqwRotor::UpdateTail( const etqwAirInput_t &input, const etqwAirState_t &state ) {
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	const idMat3 &bodyaxis = physics->GetAxis();
	idVec3 rotorAxis = bodyaxis[ 1 ];
	const idVec3 comWorld = physics->GetOrigin() + ( physics->GetMainCenterOfMass() * bodyaxis );

	idVec3 bodyorg = physics->GetOrigin() + ( jointOrg * bodyaxis );
	bodyorg += bodyaxis[ 2 ] * zOffset;

	bool simpleControls = input.player != NULL && !gameLocal.userInfo[ input.player->entityNumber ].GetBool( "ui_advancedFlightControls" );
	if ( !simpleControls ) {
		float arm = ( bodyorg - comWorld ).Length();
		rotorAxis.Set( 0.0f, 1.0f, 0.0f );
		bodyorg.Set( -arm, 0.0f, 0.0f );
	}

	float frac = AirLandingFraction( state );
	if ( state.isLanding ) {
		speed = AIR_GOAL_SPEED_TAIL * ( 1.0f - frac );
	} else {
		speed = AIR_GOAL_SPEED_TAIL * frac;
	}

	if ( state.deathThroes || state.careening ) {
		frac = 1.0f;
		speed = AIR_GOAL_SPEED_TAIL;
	}

	if ( input.player == NULL && !( ( state.deathThroes || state.careening ) && !physics->HasGroundContacts() ) ) {
		return;
	}

	float lift = -0.5f * input.yaw;
	if ( state.deathThroes ) {
		lift -= 1.0f;
	} else if ( state.careening ) {
		lift = AirCareenYaw( state, physics );
	}
	if ( lift == 0.0f ) {
		return;
	}
	lift *= speed / AIR_GOAL_SPEED_TAIL;

	idVec3 force = rotorAxis * lift * liftCoefficient;
	if ( !simpleControls ) {
		const idMat3 &itt = physics->GetMainInertiaTensor();
		float zMoment = idVec3( 0.0f, 0.0f, 1.0f ) * ( itt * idVec3( 0.0f, 0.0f, 1.0f ) );
		idVec3 alpha( 0.0f, 0.0f, force.y * bodyorg.x / zMoment );
		physics->AddTorque( ( itt * alpha ) * bodyaxis );
		return;
	}
	idVec3 torque = ( bodyorg - comWorld ).Cross( force );

	const idMat3 worldIT = bodyaxis.Transpose() * physics->GetMainInertiaTensor() * bodyaxis;
	const idMat3 worldInvIT = worldIT.Inverse();

	idVec3 alpha = worldInvIT * torque;
	float desiredAlphaMagnitude = alpha.LengthFast();
	if ( alpha.z < 0.0f ) {
		desiredAlphaMagnitude = -desiredAlphaMagnitude;
	}
	alpha.Set( 0.0f, 0.0f, desiredAlphaMagnitude );

	torque = worldIT * alpha;
	physics->AddTorque( torque );
}

void etqwRotor::UpdatePrePhysics( const etqwAirInput_t &input, const etqwAirState_t &state ) {
	if ( isTail ) {
		UpdateTail( input, state );
	} else {
		UpdateMain( input, state );
	}
}

bool etqwRotor::UpdateVisuals( idAnimator *animator ) {
	if ( speed <= 0.5f ) {
		return false;
	}
	bool changed = false;
	float timeStep = MS2SEC( parent->GetStepMsec() );
	for ( int i = 0; i < animJoints.Num(); i++ ) {
		rotorJoint_t &j = animJoints[ i ];
		if ( j.joint == INVALID_JOINT ) {
			continue;
		}
		j.angle = idMath::AngleNormalize360( j.angle + speed * timeStep * j.speedScale );

		idMat3 rotation;
		if ( isTail && !j.isYaw ) {
			rotation = idAngles( j.angle, 0.0f, 0.0f ).ToMat3();
		} else {
			rotation = idAngles( 0.0f, j.angle, 0.0f ).ToMat3();
		}
		animator->SetJointAxis( j.joint, JOINTMOD_WORLD_OVERRIDE, j.jointAxes * rotation );
		changed = true;
	}
	return changed;
}

class etqwAirBrake {
public:
	void					Init( etqwVehicle *vehicle, const idDict &data );
	void					UpdatePrePhysics( void );
	void					Enable( void ) { enabled = true; }
	void					Disable( void ) { enabled = false; }
	const char *			GetName( void ) const { return name.c_str(); }

private:
	etqwVehicle *			parent;
	idStr					name;
	bool					enabled;
	float					factor;
	float					maxSpeed;
};

void etqwAirBrake::Init( etqwVehicle *vehicle, const idDict &data ) {
	parent = vehicle;
	enabled = false;
	factor = data.GetFloat( "factor" );
	maxSpeed = data.GetFloat( "max_speed" );
	name = data.GetString( "name" );
}

void etqwAirBrake::UpdatePrePhysics( void ) {
	if ( !enabled ) {
		return;
	}
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	const idMat3 &ownerAxis = physics->GetAxis();

	idVec3 forward = ownerAxis[ 0 ];
	forward.z = 0.0f;

	float speed = physics->GetLinearVelocity() * forward;
	if ( speed > 0.0f ) {
		idVec3 vel = speed * forward;
		idVec3 impulse = -vel * factor;
		impulse.Truncate( maxSpeed );
		impulse *= physics->GetMass( -1 );

		idVec3 com = physics->GetOrigin() + ( physics->GetMainCenterOfMass() * ownerAxis );
		physics->ApplyImpulse( 0, com, impulse );
	}
}

class etqwSuspensionPoint {
public:
	bool					Init( etqwVehicle *vehicle, const idDict &data );
	void					UpdatePrePhysics( void );
	int						EvaluateContacts( contactInfo_t *list, contactInfoExt_t *listExt, int max );
	bool					IsGrounded( void ) const { return grounded; }

private:
	void					CalcForces( void );

	etqwVehicle *			parent;
	idVec3					baseOrg;
	idVec3					baseStartOrg;
	float					radius;
	float					offset;
	float					totalDist;
	float					kCompress;
	float					damping;
	float					velocityScale;
	idVec3					contactFriction;
	bool					aggressiveDampening;
	bool					grounded;
	bool					rested;
	float					suspensionForce;
	float					suspensionVelocity;
	trace_t					groundTrace;
};

bool etqwSuspensionPoint::Init( etqwVehicle *vehicle, const idDict &data ) {
	parent = vehicle;
	grounded = false;
	rested = true;
	offset = 0.0f;
	suspensionForce = 0.0f;
	suspensionVelocity = 0.0f;
	memset( &groundTrace, 0, sizeof( groundTrace ) );
	groundTrace.fraction = 1.0f;

	velocityScale = data.GetFloat( "suspensionVelocityScale", "1" );
	kCompress = data.GetFloat( "suspensionKCompress" );
	damping = data.GetFloat( "suspensionDamping" );
	radius = data.GetFloat( "radius" );

	idAnimator *animator = parent->GetAnimator();
	jointHandle_t joint = animator->GetJointHandle( data.GetString( "joint" ) );
	jointHandle_t startJoint = animator->GetJointHandle( data.GetString( "startJoint" ) );
	if ( joint == INVALID_JOINT || startJoint == INVALID_JOINT ) {
		gameLocal.Warning( "vehicle '%s': suspension joints '%s' '%s' not found", parent->GetName(), data.GetString( "joint" ), data.GetString( "startJoint" ) );
		return false;
	}
	idMat3 axis;
	animator->GetJointTransform( joint, gameLocal.time, baseOrg, axis );
	animator->GetJointTransform( startJoint, gameLocal.time, baseStartOrg, axis );
	totalDist = ( baseOrg - baseStartOrg ).Length();

	contactFriction = data.GetVector( "contactFriction", "0 0 0" );
	aggressiveDampening = data.GetBool( "aggressiveDampening" );
	return true;
}

void etqwSuspensionPoint::CalcForces( void ) {
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	idVec3 v = physics->GetPointVelocity( groundTrace.endpos );

	float dampingForce = damping * idMath::Fabs( v * groundTrace.c.normal );
	float compression = totalDist - totalDist * groundTrace.fraction;

	grounded = true;

	suspensionForce = compression * kCompress;
	if ( groundTrace.fraction < 0.5f ) {
		suspensionForce *= 2.0f;
	}

	if ( !aggressiveDampening ) {
		suspensionVelocity = dampingForce - ( compression * velocityScale );
	} else {
		suspensionVelocity = 0.0f;
	}
}

void etqwSuspensionPoint::UpdatePrePhysics( void ) {
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	if ( physics->IsAtRest() ) {
		rested = true;
		return;
	}
	const idMat3 &axis = physics->GetAxis();
	idVec3 end = physics->GetOrigin() + ( baseOrg * axis );
	idVec3 start = physics->GetOrigin() + ( baseStartOrg * axis );

	memset( &groundTrace, 0, sizeof( groundTrace ) );
	gameLocal.clip.TracePoint( groundTrace, start, end, ETQW_MASK_VEHICLESOLID, parent );

	offset = radius - ( 1.0f - groundTrace.fraction ) * totalDist;

	rested = true;
	if ( groundTrace.fraction != 1.0f ) {
		groundTrace.c.normal = start - end;
		groundTrace.c.normal.Normalize();

		CalcForces();
		if ( suspensionVelocity < -5.0f ) {
			rested = false;
			physics->Activate();
		} else {
			suspensionVelocity = 0.0f;
		}
	}

	grounded = groundTrace.fraction != 1.0f;
}

int etqwSuspensionPoint::EvaluateContacts( contactInfo_t *list, contactInfoExt_t *listExt, int max ) {
	if ( max < 1 || !grounded ) {
		return 0;
	}
	listExt[ 0 ].contactForceMax = suspensionForce;
	listExt[ 0 ].contactForceVelocity = suspensionVelocity;
	listExt[ 0 ].contactFriction = contactFriction;
	listExt[ 0 ].frictionAxes.Identity();
	listExt[ 0 ].motorForce = 0.0f;
	listExt[ 0 ].motorSpeed = 0.0f;
	listExt[ 0 ].rested = rested;
	list[ 0 ] = groundTrace.c;
	return 1;
}

class etqwVtol {
public:
	bool					Init( etqwVehicle *vehicle, const idDict &data );
	bool					UpdateVisuals( idAnimator *animator );

private:
	etqwVehicle *			parent;
	jointHandle_t			joint;
	jointHandle_t			elbowJoint;
	int						shoulderAxis;
	int						elbowAxis;
	idMat3					shoulderBaseAxes;
	float					oldShoulderAngle;
	float					shoulderAngleScale;
	float					elbowAngleScale;
	idVec2					shoulderAnglesBounds;
	idVec2					elbowAnglesBounds;
};

bool etqwVtol::Init( etqwVehicle *vehicle, const idDict &data ) {
	parent = vehicle;
	idAnimator *animator = parent->GetAnimator();
	shoulderAnglesBounds = data.GetVec2( "shoulderBounds", "-10 10" );
	elbowAnglesBounds = data.GetVec2( "elbowBounds", "-10 10" );
	shoulderAxis = idMath::ClampInt( 0, 2, data.GetInt( "shoulderAxis", "1" ) );
	elbowAxis = idMath::ClampInt( 0, 2, data.GetInt( "elbowAxis", "0" ) );
	shoulderAngleScale = data.GetInt( "shoulderAngleScale", "1" );
	elbowAngleScale = data.GetInt( "elbowAngleScale", "1" );

	joint = animator->GetJointHandle( data.GetString( "joint" ) );
	elbowJoint = animator->GetJointHandle( data.GetString( "elbowJoint" ) );
	if ( joint == INVALID_JOINT || elbowJoint == INVALID_JOINT ) {
		gameLocal.Warning( "vehicle '%s': vtol joints '%s' '%s' not found", parent->GetName(), data.GetString( "joint" ), data.GetString( "elbowJoint" ) );
		return false;
	}
	idVec3 shoulderBaseOrg;
	animator->GetJointTransform( joint, gameLocal.time, shoulderBaseOrg, shoulderBaseAxes );
	oldShoulderAngle = 0.0f;
	return true;
}

bool etqwVtol::UpdateVisuals( idAnimator *animator ) {
	const idMat3 &modelAxis = parent->GetRBPhysics()->GetAxis();
	float shoulderAngle = RAD2DEG( idMath::ACos( modelAxis[ 0 ] * idVec3( 0.0f, 0.0f, 1.0f ) ) ) - 90.0f;
	float elbowAngle = RAD2DEG( idMath::ACos( modelAxis[ 1 ] * idVec3( 0.0f, 0.0f, 1.0f ) ) ) - 90.0f;
	bool changed = false;

	idVec3 axis = vec3_origin;
	axis[ shoulderAxis ] = 1.0f;
	shoulderAngle *= shoulderAngleScale;
	shoulderAngle = idMath::ClampFloat( shoulderAnglesBounds.x, shoulderAnglesBounds.y, shoulderAngle );

	if ( idMath::Fabs( oldShoulderAngle - shoulderAngle ) > 0.1f ) {
		oldShoulderAngle = shoulderAngle;
		idRotation rot( vec3_origin, axis, shoulderAngle );
		animator->SetJointAxis( joint, JOINTMOD_WORLD_OVERRIDE, shoulderBaseAxes * rot.ToMat3() );
		changed = true;
	}

	axis = vec3_origin;
	axis[ elbowAxis ] = 1.0f;
	elbowAngle *= elbowAngleScale;
	elbowAngle = idMath::ClampFloat( elbowAnglesBounds.x, elbowAnglesBounds.y, elbowAngle );

	if ( idMath::Fabs( elbowAngle ) > 0.1f ) {
		idRotation rot( vec3_origin, axis, elbowAngle );
		animator->SetJointAxis( elbowJoint, JOINTMOD_LOCAL, rot.ToMat3() );
		changed = true;
	}
	return changed;
}

enum {
	AIR_CONTROL_HORNET,
	AIR_CONTROL_HOVERCOPTER,
	AIR_CONTROL_ANANSI
};

class etqwAirMotor : public etqwVehicleMotor {
public:
							etqwAirMotor( int controlType );

	virtual bool			Init( etqwVehicle *vehicle, const idDeclEtqwVehicleScript *script );
	virtual void			UpdatePrePhysics( idPlayer *driver, bool engineRunning );
	virtual int				EvaluateContacts( contactInfo_t *list, contactInfoExt_t *listExt, int max );
	virtual bool			UpdateVisuals( idAnimator *animator );
	virtual float			GetCollective( void ) const { return collective; }
	virtual bool			EngineSoundsOff( bool defaultOff ) const {
		if ( vehicle->GetWaterFraction() > vehicle->spawnArgs.GetFloat( "drown_height", "0.5" ) ) {
			return false;
		}
		return state.isLanding || gameLocal.time < state.landingGearChangeEndTime;
	}
	virtual bool			GetLandingGearDown( void ) const { return landingGearDown; }
	virtual void			OnPlayerEntered( idPlayer *player );
	virtual void			OnPlayerExited( idPlayer *player );

private:
	void					RunStateMachine( idPlayer *driver );
	void					SetupInput( idPlayer *driver );
	bool					IsContacting( const idVec3 &absMins, const trace_t &traceObject ) const;
	void					UpdateLandingGear( const idVec3 &directions );
	void					CallScript( const char *functionName );

	int						controlType;
	etqwVehicle *			vehicle;
	idList<etqwRotor>		rotors;
	idList<etqwVehicleThruster> thrusters;
	idList<etqwAirBrake>	airBrakes;
	idList<etqwSuspensionPoint> suspensionPoints;
	idList<etqwVtol>		vtols;
	etqwVehicleThruster *	leftJet;
	etqwVehicleThruster *	rightJet;
	etqwAirBrake *			airBrake;

	etqwAirInput_t			input;
	etqwAirState_t			state;

	bool					landingGearDown;
	float					landingThresholdDistance;
	float					landingThresholdSpeed;
	float					overDriveFactor;
	float					collective;
	float					collectiveMin;
	float					collectiveMax;
	float					collectiveRate;
	float					collectiveDefault;
	int						lastDriverTime;
	bool					isGrounded;
	float					deadZoneFraction;
	float					height;
	float					clearance;
	float					thrust;
	idAngles				oldCmdAngles;
	int						landingAnimEndTime;
	float					careenHeight;
	float					careenSpeed;
	idBounds				mainBounds;

	idList<int>				rotorParts;
	idList<int>				vtolParts;
};

etqwAirMotor::etqwAirMotor( int type ) {
	controlType = type;
	vehicle = NULL;
	leftJet = NULL;
	rightJet = NULL;
	airBrake = NULL;
	memset( &input, 0, sizeof( input ) );
	memset( &state, 0, sizeof( state ) );
}

bool etqwAirMotor::Init( etqwVehicle *_vehicle, const idDeclEtqwVehicleScript *script ) {
	vehicle = _vehicle;
	const idList<idDeclEtqwVehicleScript::part_t> &parts = script->parts;
	for ( int i = 0; i < parts.Num(); i++ ) {
		const idDict &data = parts[ i ].data;
		if ( !parts[ i ].type.Icmp( "rotor" ) ) {
			etqwRotor rotor;
			if ( rotor.Init( vehicle, data ) ) {
				rotors.Append( rotor );
				rotorParts.Append( i );
			}
		} else if ( !parts[ i ].type.Icmp( "thruster" ) ) {
			thrusters.Alloc().Init( vehicle, data );
		} else if ( !parts[ i ].type.Icmp( "airBrake" ) ) {
			airBrakes.Alloc().Init( vehicle, data );
		} else if ( !parts[ i ].type.Icmp( "suspension" ) ) {
			etqwSuspensionPoint point;
			if ( point.Init( vehicle, data ) ) {
				suspensionPoints.Append( point );
			}
		} else if ( !parts[ i ].type.Icmp( "vtol" ) ) {
			etqwVtol vtol;
			if ( vtol.Init( vehicle, data ) ) {
				vtols.Append( vtol );
				vtolParts.Append( i );
			}
		}
	}
	if ( !rotors.Num() ) {
		gameLocal.Warning( "vehicle '%s': no rotor part", vehicle->GetName() );
		return false;
	}

	for ( int i = 0; i < thrusters.Num(); i++ ) {
		if ( !idStr::Icmp( thrusters[ i ].GetName(), "left_thruster" ) ) {
			leftJet = &thrusters[ i ];
		} else if ( !idStr::Icmp( thrusters[ i ].GetName(), "right_thruster" ) ) {
			rightJet = &thrusters[ i ];
		}
	}
	if ( leftJet == NULL || rightJet == NULL ) {
		leftJet = NULL;
		rightJet = NULL;
	}
	for ( int i = 0; i < airBrakes.Num(); i++ ) {
		if ( !idStr::Icmp( airBrakes[ i ].GetName(), "air_brake" ) ) {
			airBrake = &airBrakes[ i ];
		}
	}

	const idDict &args = vehicle->spawnArgs;
	landingGearDown = true;
	landingThresholdDistance = AirMetresToInches( args.GetFloat( "landing_threshold_distance" ) );
	landingThresholdSpeed = AirKPHToUPS( args.GetFloat( "landing_threshold_speed" ) );
	deadZoneFraction = 0.0f;
	overDriveFactor = args.GetFloat( "overdrive_factor" );

	collective = 1.0f;
	collectiveMin = args.GetFloat( "collective_min" );
	collectiveMax = args.GetFloat( "collective_max" );
	collectiveRate = args.GetFloat( "collective_rate" );
	collectiveDefault = 0.0f;

	careenHeight = args.GetFloat( "careen_height", "512" );
	careenSpeed = args.GetFloat( "careen_speed", "150" );
	state.careenYaw = args.GetFloat( "careen_yaw", "0.5" );
	state.careenRoll = args.GetFloat( "careen_roll", "50" );
	state.careenPitch = args.GetFloat( "careen_pitch", "25" );
	state.careenPitchExtreme = args.GetFloat( "careen_pitch_extreme", "35" );
	state.careenLift = args.GetFloat( "careen_lift", "1" );
	state.careenLiftExtreme = args.GetFloat( "careen_lift_extreme", "0" );
	state.careenCollective = args.GetFloat( "careen_collective", "0" );
	state.careenCruiseTime = static_cast< int >( 1000.0f * args.GetFloat( "careen_cruise_time", "0.5" ) );
	mainBounds = vehicle->GetRBPhysics()->GetBounds();
	vehicle->SetCareeningCollideScale( 1000.0f );

	lastDriverTime = 0;
	isGrounded = true;
	height = -1.0f;
	clearance = 0.0f;
	thrust = 0.0f;
	oldCmdAngles.Zero();
	landingAnimEndTime = 0;

	state.isLanding = true;
	state.landingGearChangeTime = 0;
	state.landingGearChangeEndTime = 0;
	const idDict *worldArgs = gameLocal.world != NULL ? &gameLocal.world->spawnArgs : NULL;
	state.flightCeilingLower = worldArgs != NULL ? worldArgs->GetFloat( "flight_ceiling_lower", "2048" ) : 2048.0f;
	state.flightCeilingUpper = worldArgs != NULL ? worldArgs->GetFloat( "flight_ceiling_upper", "2304" ) : 2304.0f;
	return true;
}

bool etqwAirMotor::IsContacting( const idVec3 &absMins, const trace_t &traceObject ) const {
	if ( controlType == AIR_CONTROL_HORNET ) {
		sdPhysics_RigidBodyMultiple *physics = vehicle->GetRBPhysics();
		if ( physics->IsAtRest() && physics->HasGroundContacts() ) {
			return true;
		}
	}
	return ( absMins.z - traceObject.endpos.z ) < landingThresholdDistance;
}

void etqwAirMotor::RunStateMachine( idPlayer *driver ) {
	bool emped = gameLocal.time < vehicle->empEndTime;
	sdPhysics_RigidBodyMultiple *physics = vehicle->GetRBPhysics();

	idVec3 absMins = physics->GetAbsBounds()[ 0 ];
	idVec3 absMaxs = physics->GetAbsBounds()[ 1 ];
	idVec3 traceOrg = ( absMins + absMaxs ) * 0.5f;
	idVec3 traceEnd = traceOrg;
	traceEnd.z -= 4096.0f;

	trace_t traceObject;
	gameLocal.clip.TracePoint( traceObject, traceOrg, traceEnd, MASK_SOLID | CONTENTS_WATER | MASK_OPAQUE, vehicle );
	traceEnd = traceObject.endpos;

	if ( traceObject.fraction < 1.0f ) {
		height = traceOrg.z - traceEnd.z;
	} else {
		height = -1.0f;
	}
	clearance = absMins.z - traceObject.endpos.z;

	bool contact = IsContacting( absMins, traceObject );

	if ( landingGearDown ) {
		isGrounded = contact;
		deadZoneFraction = ( absMins.z - traceObject.endpos.z ) / landingThresholdDistance;
		deadZoneFraction = 1.0f - idMath::ClampFloat( 0.0f, 1.0f, deadZoneFraction );
	} else {
		isGrounded = false;
		deadZoneFraction = 0.0f;
	}

	if ( state.landingGearChangeEndTime < gameLocal.time ) {
		if ( !state.isLanding && ( vehicle->IsEmpty() || emped ) ) {
			state.isLanding = true;
			state.landingGearChangeTime = gameLocal.time;
			if ( vehicle->health > 0 ) {
				state.landingGearChangeEndTime = gameLocal.time + 2000;
			} else {
				state.landingGearChangeEndTime = gameLocal.time + 500;
			}
		} else if ( state.isLanding && ( driver != NULL && !emped ) ) {
			state.isLanding = false;
			state.landingGearChangeTime = gameLocal.time;
			state.landingGearChangeEndTime = gameLocal.time + 50;
		}
	}
}

void etqwAirMotor::CallScript( const char *functionName ) {
	etqwScript::idScriptObject *object = vehicle->GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction *func = object != NULL ? object->GetFunction( functionName ) : NULL;
	if ( func != NULL ) {
		etqwScript::sdScriptHelper helper;
		object->CallNonBlockingScriptEvent( func, helper );
	}
}

void etqwAirMotor::UpdateLandingGear( const idVec3 &directions ) {
	if ( controlType == AIR_CONTROL_HOVERCOPTER ) {
		return;
	}
	if ( landingAnimEndTime > gameLocal.time ) {
		return;
	}
	sdPhysics_RigidBodyMultiple *physics = vehicle->GetRBPhysics();
	float speed = physics->GetLinearVelocity() * physics->GetAxis()[ 0 ];
	float absSpeed = idMath::Fabs( speed );

	idAnimator *animator = vehicle->GetAnimator();
	int anim = 0;
	if ( height < landingThresholdDistance && absSpeed < landingThresholdSpeed && directions.z <= 0.0f ) {
		if ( !landingGearDown ) {
			landingGearDown = true;
			anim = animator->GetAnim( "gear_down" );
			CallScript( "OnLandingGearDown" );
		}
	} else {
		if ( landingGearDown ) {
			landingGearDown = false;
			anim = animator->GetAnim( "gear_up" );
			CallScript( "OnLandingGearUp" );
		}
	}

	if ( anim ) {
		animator->PlayAnim( ANIMCHANNEL_ALL, anim, gameLocal.time, 0 );
		landingAnimEndTime = gameLocal.time + animator->AnimLength( anim );
	}
}

void etqwAirMotor::SetupInput( idPlayer *driver ) {
	sdPhysics_RigidBodyMultiple *physics = vehicle->GetRBPhysics();
	bool emped = gameLocal.time < vehicle->empEndTime;

	memset( &input, 0, sizeof( input ) );
	idVec3 directions = vec3_origin;
	idAngles cmdAngles = ang_zero;
	bool run = false;
	bool sprint = false;
	if ( driver != NULL ) {
		input.player = driver;
		const usercmd_t &cmd = driver->usercmd;
		directions.Set( cmd.forwardmove / 127.0f, cmd.rightmove / 127.0f, cmd.upmove / 127.0f );
		for ( int i = 0; i < 3; i++ ) {
			cmdAngles[ i ] = idMath::AngleNormalize180( SHORT2ANGLE( cmd.angles[ i ] ) );
		}
		run = ( cmd.buttons & BUTTON_RUN ) != 0;
		sprint = ( cmd.flags & UCF_SPRINT ) != 0;
	}

	idAngles angleDelta = cmdAngles - oldCmdAngles;
	angleDelta.Normalize180();
	oldCmdAngles = cmdAngles;

	bool simpleControls = driver != NULL && !gameLocal.userInfo[ driver->entityNumber ].GetBool( "ui_advancedFlightControls" );
	float pitchInput = -angleDelta.pitch;
	float rollInput = -angleDelta.yaw;
	float yawInput = directions[ 1 ];
	if ( driver != NULL ) {
		if ( gameLocal.userInfo[ driver->entityNumber ].GetBool( "ui_swapFlightYawAndRoll" ) ) {
			idSwap( rollInput, yawInput );
			yawInput *= 2.0f;
		}
		yawInput = idMath::ClampFloat( -2.0f, 2.0f, yawInput );
	}

	if ( simpleControls ) {
		float timeDelta = MS2SEC( vehicle->GetStepMsec() );
		idMat3 axis = physics->GetAxis();
		idAngles angles = axis.ToAngles();
		idVec3 linearVelocity = physics->GetLinearVelocity();
		float linearSpeed = linearVelocity.Length();
		idVec3 angVelocity = physics->GetAngularVelocity();

		idMat3 yawAxis = idAngles( 0.0f, angles.yaw, 0.0f ).ToMat3();
		float pitchVelocity = angVelocity * yawAxis[ 1 ];
		float rollVelocity = angVelocity * axis[ 0 ];

		bool autoLevellingRoll = false;
		bool autoLevellingPitch = false;

		float autoLevelPitchScale = 1.0f;
		float autoLevelRollScale = 1.0f;
		if ( idMath::Fabs( rollInput ) < 0.1f && idMath::Fabs( pitchInput ) < 0.1f && idMath::Fabs( yawInput ) < 0.1f ) {
			autoLevellingRoll = true;
			autoLevellingPitch = true;
		}

		float autoLevelScale = ( linearSpeed - 200.0f ) / 1000.0f;
		autoLevelScale = 1.0f - idMath::ClampFloat( 0.0f, 1.0f, autoLevelScale );
		autoLevelScale = autoLevelScale * autoLevelScale;
		autoLevelPitchScale *= autoLevelScale;

		if ( idMath::Fabs( yawInput ) < 0.1f ) {
			autoLevelScale = autoLevelScale * 0.5f + 0.5f;
		} else {
			autoLevelScale = autoLevelScale * 0.75f + 0.25f;
		}

		autoLevelRollScale *= autoLevelScale;

		float minPitch = -1000.0f;
		float maxPitch = 1000.0f;
		float minRoll = -1000.0f;
		float maxRoll = 1000.0f;

		if ( angles.pitch > 45.0f || angles.pitch < -30.0f ) {
			float desiredPitch = idMath::ClampFloat( -30.0f, 45.0f, angles.pitch );
			float levellingPitch = ( angles.pitch - desiredPitch ) * timeDelta + pitchVelocity * 2.0f;
			if ( desiredPitch < 0.0f ) {
				maxPitch = levellingPitch < 0.0f ? levellingPitch : 0.0f;
			} else {
				minPitch = levellingPitch > 0.0f ? levellingPitch : 0.0f;
			}
		}

		if ( idMath::Fabs( angles.roll ) > 30.0f ) {
			float desiredRoll = idMath::ClampFloat( -30.0f, 30.0f, angles.roll );
			float levellingRoll = ( desiredRoll - angles.roll ) * timeDelta - rollVelocity;
			if ( desiredRoll > 0.0f ) {
				maxRoll = levellingRoll < 0.0f ? levellingRoll : 0.0f;
			} else {
				minRoll = levellingRoll > 0.0f ? levellingRoll : 0.0f;
			}
		}

		if ( pitchVelocity > 0.8f ) {
			minPitch = minPitch < 1.0f ? 1.0f : minPitch;
		} else if ( pitchVelocity < -0.8f ) {
			maxPitch = maxPitch > -1.0f ? -1.0f : maxPitch;
		}

		if ( rollVelocity > 0.8f ) {
			maxRoll = maxRoll > -1.0f ? -1.0f : maxRoll;
		} else if ( rollVelocity < -0.8f ) {
			minRoll = minRoll < 1.0f ? 1.0f : minRoll;
		}

		rollInput = idMath::ClampFloat( minRoll, maxRoll, rollInput );
		pitchInput = idMath::ClampFloat( minPitch, maxPitch, pitchInput );

		if ( autoLevellingRoll ) {
			float autoLevelRoll = -angles.roll * 0.15f - rollVelocity * 10.0f;
			rollInput += autoLevelRoll * autoLevelRollScale;
		}

		if ( autoLevellingPitch ) {
			float autoLevelPitch = ( angles.pitch * 0.15f + pitchVelocity * 10.0f ) * 0.15f;
			rollInput += autoLevelPitch * autoLevelPitchScale;
		}
	}

	input.pitch = pitchInput;
	input.roll = rollInput;
	input.yaw = yawInput;

	float frameTime = MS2SEC( vehicle->GetStepMsec() );
	if ( directions.x != 0.0f ) {
		if ( !isGrounded ) {
			collective = collective + ( directions.x * frameTime * collectiveRate );
		} else {
			collective = directions.x;
		}
		collectiveDefault = 0.0f;
	} else {
		float diff = collective - collectiveDefault;
		float rate = frameTime * collectiveRate;
		if ( idMath::Fabs( diff ) < rate ) {
			collective = collectiveDefault;
		} else if ( diff > 0.0f ) {
			collective = collective - rate;
		} else {
			collective = collective + rate;
		}
	}

	if ( collective < collectiveMin ) {
		collective = collectiveMin;
	} else if ( collective > collectiveMax ) {
		collective = collectiveMax;
	}

	bool canThrust = false;
	if ( driver != NULL ) {
		canThrust = ( sprint || !run ) && !emped;
		lastDriverTime = gameLocal.time;
	} else if ( gameLocal.time - lastDriverTime > SEC2MS( 5 ) || vehicle->IsEmpty() ) {
		collectiveDefault = collectiveMin;
	}

	UpdateLandingGear( directions );

	bool careening = vehicle->IsCareening() && !vehicle->InDeathThroes();
	if ( careening ) {
		canThrust = true;
		run = true;
	}

	thrust = 0.0f;
	if ( canThrust ) {
		if ( !run ) {
			thrust = -overDriveFactor;
			UI_HookVehicleOverDrive( driver, 0.0f );
		} else {
			thrust = overDriveFactor;
			UI_HookVehicleOverDrive( driver, 1.0f );
		}
	} else {
		UI_HookVehicleOverDrive( driver, 0.5f );
	}

	if ( airBrake != NULL ) {
		if ( thrust < 0.0f ) {
			airBrake->Enable();
			thrust = 0.0f;
		} else {
			airBrake->Disable();
		}
	}

	if ( careening ) {
		thrust *= 0.5f;
	}

	if ( leftJet != NULL ) {
		leftJet->SetThrust( thrust );
		rightJet->SetThrust( thrust );
	}

	input.collective = collective;

	if ( ( vehicle->IsCareening() || vehicle->InDeathThroes() ) && physics->HasGroundContacts() ) {
		const etqwDamage_t *collideDamage = vehicle->GetCollideDamage();
		if ( collideDamage != NULL ) {
			Etqw_ApplyDamage( vehicle, vehicle, vehicle, idVec3( 0.0f, 0.0f, 1.0f ), collideDamage, 10000.0f, NULL );
		}
	}
}

void etqwAirMotor::OnPlayerEntered( idPlayer *player ) {
	vehicle->SetCareening( 0 );
}

void etqwAirMotor::OnPlayerExited( idPlayer *player ) {
	if ( !vehicle->IsEmpty() ) {
		return;
	}
	sdPhysics_RigidBodyMultiple *physics = vehicle->GetRBPhysics();
	if ( physics->GetLinearVelocity().LengthSqr() > careenSpeed * careenSpeed ) {
		vehicle->SetCareening( gameLocal.time );
		return;
	}
	idBounds bounds = mainBounds;
	bounds.RotateSelf( physics->GetAxis() );
	const idVec3 &origin = physics->GetOrigin();
	trace_t trace;
	gameLocal.clip.TraceBounds( trace, origin, origin - idVec3( 0.0f, 0.0f, careenHeight ), bounds, CONTENTS_SOLID, vehicle );
	if ( trace.fraction >= 1.0f ) {
		vehicle->SetCareening( gameLocal.time );
	}
}

void etqwAirMotor::UpdatePrePhysics( idPlayer *driver, bool engineRunning ) {
	state.deathThroes = vehicle->InDeathThroes();
	state.careening = vehicle->IsCareening() && !state.deathThroes;
	state.careenTime = vehicle->IsCareening() ? vehicle->GetCareeningTime() : 0;
	RunStateMachine( driver );
	SetupInput( driver );

	for ( int i = 0; i < rotors.Num(); i++ ) {
		if ( vehicle->IsPartHidden( rotorParts[ i ] ) ) {
			continue;
		}
		rotors[ i ].UpdatePrePhysics( input, state );
	}
	for ( int i = 0; i < thrusters.Num(); i++ ) {
		thrusters[ i ].UpdatePrePhysics( state.flightCeilingLower, state.flightCeilingUpper );
	}
	for ( int i = 0; i < airBrakes.Num(); i++ ) {
		airBrakes[ i ].UpdatePrePhysics();
	}
	for ( int i = 0; i < suspensionPoints.Num(); i++ ) {
		suspensionPoints[ i ].UpdatePrePhysics();
	}
}

int etqwAirMotor::EvaluateContacts( contactInfo_t *list, contactInfoExt_t *listExt, int max ) {
	int num = 0;
	for ( int i = 0; i < suspensionPoints.Num() && num < max; i++ ) {
		num += suspensionPoints[ i ].EvaluateContacts( list + num, listExt + num, max - num );
	}
	return num;
}

bool etqwAirMotor::UpdateVisuals( idAnimator *animator ) {
	bool changed = false;
	for ( int i = 0; i < rotors.Num(); i++ ) {
		if ( vehicle->IsPartHidden( rotorParts[ i ] ) ) {
			continue;
		}
		changed |= rotors[ i ].UpdateVisuals( animator );
	}
	for ( int i = 0; i < vtols.Num(); i++ ) {
		if ( vehicle->IsPartHidden( vtolParts[ i ] ) ) {
			continue;
		}
		changed |= vtols[ i ].UpdateVisuals( animator );
	}
	return changed;
}

static etqwVehicleMotor *AllocHornetMotor( void ) {
	return new etqwAirMotor( AIR_CONTROL_HORNET );
}

static etqwVehicleMotor *AllocHovercopterMotor( void ) {
	return new etqwAirMotor( AIR_CONTROL_HOVERCOPTER );
}

static etqwVehicleMotor *AllocAnansiMotor( void ) {
	return new etqwAirMotor( AIR_CONTROL_ANANSI );
}

static etqwVehicleMotorType hornetMotorType( "hornet", AllocHornetMotor );
static etqwVehicleMotorType hovercopterMotorType( "hovercopter", AllocHovercopterMotor );
static etqwVehicleMotorType anansiMotorType( "anansi", AllocAnansiMotor );
