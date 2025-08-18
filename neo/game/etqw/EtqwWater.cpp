#include "sys/platform.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"
#include "WorldSpawn.h"

#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwUiHooks.h"

void etqwVehicleThruster::Init( etqwVehicle *vehicle, const idDict &data ) {
	parent = vehicle;
	direction = data.GetVector( "direction" );
	fixedDirection = data.GetVector( "direction_fixed" );
	origin = data.GetVector( "origin" );
	reverseScale = data.GetFloat( "reverse_scale", "1" );
	float force = data.GetFloat( "force" );
	direction *= force;
	fixedDirection *= force;
	name = data.GetString( "name" );
	needWater = data.GetBool( "need_water" );
	inWater = false;
	thrustScale = 0.0f;
}

void etqwVehicleThruster::UpdatePrePhysics( float flightCeilingLower, float flightCeilingUpper ) {
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	bool reallyInWater = inWater || physics->InWater() != 0.0f;
	if ( needWater ) {
		if ( !reallyInWater ) {
			return;
		}
	} else {
		if ( reallyInWater ) {
			return;
		}
	}

	if ( thrustScale == 0.0f ) {
		return;
	}

	float height = physics->GetOrigin()[ 2 ];
	float forceScale = 1.0f;
	if ( height > flightCeilingLower ) {
		if ( height > flightCeilingUpper ) {
			forceScale = 0.0f;
		} else {
			forceScale = ( 1.0f - ( height - flightCeilingLower ) / ( flightCeilingUpper - flightCeilingLower ) );
		}
	}

	if ( thrustScale < 0.0f ) {
		thrustScale *= reverseScale;
	}

	idVec3 pos = physics->GetOrigin() + ( origin * physics->GetAxis() );
	idVec3 dir = physics->GetAxis() * ( ( direction * thrustScale ) + ( fixedDirection * idMath::Fabs( thrustScale ) ) );
	physics->AddForce( 0, pos, dir * forceScale );
}

void etqwVehicleThruster::CheckWater( const idClipModel *water ) {
	if ( !needWater ) {
		return;
	}
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();
	idVec3 pos = physics->GetOrigin() + ( origin * physics->GetAxis() );
	pos -= water->GetOrigin();
	pos *= water->GetAxis().Transpose();
	inWater = water->GetBounds().ContainsPoint( pos );
}

class etqwDragPlane {
public:
	void					Init( etqwVehicle *vehicle, const idDict &data, bool rudder );
	void					UpdatePrePhysics( float right );

private:
	etqwVehicle *			parent;
	idVec3					normal;
	idVec3					origin;
	float					coefficient;
	float					maxForce;
	float					minForce;
	bool					doubleSided;
	bool					useAngleScale;
	bool					isRudder;

	void					ApplyDrag( const idVec3 &dragNormal, const idVec3 &dragOrigin, float dragCoefficient );
};

void etqwDragPlane::Init( etqwVehicle *vehicle, const idDict &data, bool rudder ) {
	parent = vehicle;
	coefficient = data.GetFloat( "coefficient" );
	maxForce = data.GetFloat( "max_force" );
	minForce = data.GetFloat( "min_force" );
	origin = data.GetVector( "origin" );
	normal = data.GetVector( "normal" );
	normal.Normalize();
	doubleSided = data.GetBool( "double_sided" );
	useAngleScale = data.GetBool( "use_angle_scale" );
	isRudder = rudder;
}

void etqwDragPlane::UpdatePrePhysics( float right ) {
	if ( !isRudder ) {
		ApplyDrag( normal, origin, coefficient );
		return;
	}
	if ( right != 0.0f ) {
		idVec3 rudderOrigin = origin;
		rudderOrigin.y += right * -600.0f;
		ApplyDrag( idVec3( 1.0f, 0.0f, 0.0f ), rudderOrigin, coefficient * idMath::Fabs( right ) );
	}
}

void etqwDragPlane::ApplyDrag( const idVec3 &dragNormal, const idVec3 &dragOrigin, float dragCoefficient ) {
	sdPhysics_RigidBodyMultiple *physics = parent->GetRBPhysics();

	idVec3 parentOrigin = physics->GetOrigin();
	idVec3 velocity = physics->GetLinearVelocity();
	idMat3 axis = physics->GetAxis();

	idVec3 worldNormal = dragNormal * axis;
	idVec3 worldOrigin = parentOrigin + ( dragOrigin * axis );

	float normalVel = velocity * worldNormal;
	if ( !doubleSided && normalVel < 0.0f ) {
		return;
	}

	float angleScale = 1.0f;
	if ( useAngleScale ) {
		idAngles angles = axis.ToAngles();
		angleScale = 7.5f - idMath::Fabs( angles.pitch );
		angleScale = idMath::ClampFloat( 0.0f, 7.5f, angleScale ) / 7.5f;

		const idVec3 &gravity = physics->GetGravityNormal();
		if ( axis[ 2 ] * gravity < -0.7f ) {
			idVec3 temp = velocity - ( ( velocity * gravity ) * gravity );
			if ( temp.LengthSqr() > Square( 10.0f ) ) {
				const idBounds &bounds = physics->GetBounds();
				float rearDist = bounds[ 0 ].x;

				idVec3 rear( rearDist, 0.0f, 24.0f );
				idVec3 worldRear = parentOrigin + rear * axis;

				int cont = gameLocal.clip.Contents( worldRear, NULL, mat3_identity, CONTENTS_WATER, parent );
				if ( cont ) {
					trace_t trace;
					idVec3 traceStart = worldRear;
					traceStart.z = parentOrigin.z + 24.0f;
					gameLocal.clip.TracePoint( trace, traceStart, worldRear, CONTENTS_WATER, parent );
					float dropDist = trace.endpos.z - worldRear.z;

					float timeStep = MS2SEC( parent->GetStepMsec() );
					float pushOutVel = 0.5f * dropDist / timeStep;
					if ( pushOutVel > velocity.z ) {
						float accelToPushOut = 0.5f * ( pushOutVel - velocity.z ) / timeStep;
						physics->AddForce( 0, worldRear, idVec3( 0.0f, 0.0f, accelToPushOut ) );
					}
				}
			}
		}
	}

	float drag = dragCoefficient * normalVel * normalVel;
	if ( drag > maxForce ) {
		drag = maxForce;
	} else if ( drag <= minForce ) {
		return;
	}

	physics->AddForce( 0, worldOrigin, -drag * angleScale * worldNormal );
}

class etqwWaterMotor : public etqwVehicleMotor {
public:
							etqwWaterMotor( bool platypus );

	virtual bool			Init( etqwVehicle *vehicle, const idDeclEtqwVehicleScript *script );
	virtual void			UpdatePrePhysics( idPlayer *driver, bool engineRunning );
	virtual int				AddCustomConstraints( constraintInfo_t *list, int max );
	virtual bool			UpdateVisuals( idAnimator *animator );
	virtual bool			ReplacesWheelInput( void ) const { return isPlatypus; }
	virtual void			CheckWater( const idClipModel *water );

private:
	typedef struct propeller_s {
		etqwVehicleThruster *	object;
		jointHandle_t		joint;
		float				speed;
		float				angle;
		float				maxSpeed;
	} propeller_t;

	void					SetupPlatypusInput( idPlayer *driver, bool engineRunning );
	void					SetupTrojanInput( idPlayer *driver, bool engineRunning );
	bool					UpdatePropeller( idAnimator *animator, propeller_t &prop );

	bool					isPlatypus;
	etqwVehicle *			vehicle;
	idList<etqwVehicleThruster> thrusters;
	idList<etqwDragPlane>	dragPlanes;
	idList<etqwAntiPitch>	antiPitches;
	idList<int>				dragPlaneParts;
	idList<int>				antiPitchParts;
	propeller_t				leftProp;
	propeller_t				rightProp;
	float					thrustScale;
	float					rudderRight;
	float					flightCeilingLower;
	float					flightCeilingUpper;
};

etqwWaterMotor::etqwWaterMotor( bool platypus ) {
	isPlatypus = platypus;
	vehicle = NULL;
	memset( &leftProp, 0, sizeof( leftProp ) );
	memset( &rightProp, 0, sizeof( rightProp ) );
	thrustScale = 1.0f;
	rudderRight = 0.0f;
	flightCeilingLower = 2048.0f;
	flightCeilingUpper = 2304.0f;
}

bool etqwWaterMotor::Init( etqwVehicle *_vehicle, const idDeclEtqwVehicleScript *script ) {
	vehicle = _vehicle;
	const idList<idDeclEtqwVehicleScript::part_t> &parts = script->parts;
	for ( int i = 0; i < parts.Num(); i++ ) {
		const idDict &data = parts[ i ].data;
		if ( !parts[ i ].type.Icmp( "thruster" ) ) {
			thrusters.Alloc().Init( vehicle, data );
		} else if ( !parts[ i ].type.Icmp( "dragPlane" ) ) {
			dragPlanes.Alloc().Init( vehicle, data, false );
			dragPlaneParts.Append( i );
		} else if ( !parts[ i ].type.Icmp( "rudder" ) ) {
			dragPlanes.Alloc().Init( vehicle, data, true );
			dragPlaneParts.Append( i );
		} else if ( !parts[ i ].type.Icmp( "antipitch" ) ) {
			antiPitches.Alloc().Init( vehicle, data );
			antiPitchParts.Append( i );
		}
	}

	leftProp.object = NULL;
	rightProp.object = NULL;
	for ( int i = 0; i < thrusters.Num(); i++ ) {
		if ( !idStr::Icmp( thrusters[ i ].GetName(), "left_thruster" ) ) {
			leftProp.object = &thrusters[ i ];
		} else if ( !idStr::Icmp( thrusters[ i ].GetName(), "right_thruster" ) ) {
			rightProp.object = &thrusters[ i ];
		}
	}
	if ( leftProp.object == NULL || rightProp.object == NULL ) {
		gameLocal.Warning( "vehicle '%s': no left_thruster or right_thruster part", vehicle->GetName() );
		return false;
	}

	const idDict &args = vehicle->spawnArgs;
	leftProp.maxSpeed = 50.0f;
	leftProp.joint = vehicle->GetAnimator()->GetJointHandle( args.GetString( "joint_left_thruster" ) );
	rightProp.maxSpeed = 50.0f;
	rightProp.joint = vehicle->GetAnimator()->GetJointHandle( args.GetString( "joint_right_thruster" ) );
	thrustScale = args.GetFloat( "thrust_scale" );

	const idDict *worldArgs = gameLocal.world != NULL ? &gameLocal.world->spawnArgs : NULL;
	flightCeilingLower = worldArgs != NULL ? worldArgs->GetFloat( "flight_ceiling_lower", "2048" ) : 2048.0f;
	flightCeilingUpper = worldArgs != NULL ? worldArgs->GetFloat( "flight_ceiling_upper", "2304" ) : 2304.0f;
	return true;
}

void etqwWaterMotor::SetupPlatypusInput( idPlayer *driver, bool engineRunning ) {
	rudderRight = 0.0f;
	float thrust = 0.0f;
	bool canThrust = false;
	if ( driver != NULL && engineRunning ) {
		const usercmd_t &cmd = driver->usercmd;
		idVec3 directions( cmd.forwardmove / 127.0f, cmd.rightmove / 127.0f, cmd.upmove / 127.0f );

		if ( directions.x > 0.0f ) {
			canThrust = ( cmd.flags & UCF_SPRINT ) != 0;
		}

		thrust = directions.x;
		if ( canThrust ) {
			thrust *= thrustScale;
		}
		if ( directions.x < 0.0f ) {
			thrust *= 0.25f;
		}
		rudderRight = directions.y;
	}
	UI_HookVehicleOverDrive( driver, canThrust ? 1.0f : 0.5f );
	leftProp.object->SetThrust( thrust );
	rightProp.object->SetThrust( thrust );
}

void etqwWaterMotor::SetupTrojanInput( idPlayer *driver, bool engineRunning ) {
	if ( driver == NULL || !engineRunning ) {
		leftProp.object->SetThrust( 0.0f );
		rightProp.object->SetThrust( 0.0f );
		return;
	}

	const idVec3 &directions = vehicle->GetDriverMove();
	float leftThrust = directions.x;
	float rightThrust = directions.x;
	if ( directions.y > 0.0f ) {
		leftThrust *= 1.75f;
		rightThrust *= -0.25f;
	} else if ( directions.y < 0.0f ) {
		leftThrust *= -0.25f;
		rightThrust *= 1.75f;
	}
	leftProp.object->SetThrust( leftThrust );
	rightProp.object->SetThrust( rightThrust );
}

void etqwWaterMotor::UpdatePrePhysics( idPlayer *driver, bool engineRunning ) {
	if ( isPlatypus ) {
		SetupPlatypusInput( driver, engineRunning );
	} else {
		SetupTrojanInput( driver, engineRunning );
	}

	for ( int i = 0; i < antiPitches.Num(); i++ ) {
		if ( vehicle->IsPartHidden( antiPitchParts[ i ] ) ) {
			continue;
		}
		antiPitches[ i ].UpdatePrePhysics();
	}
	for ( int i = 0; i < thrusters.Num(); i++ ) {
		thrusters[ i ].UpdatePrePhysics( flightCeilingLower, flightCeilingUpper );
	}
	for ( int i = 0; i < dragPlanes.Num(); i++ ) {
		if ( vehicle->IsPartHidden( dragPlaneParts[ i ] ) ) {
			continue;
		}
		dragPlanes[ i ].UpdatePrePhysics( rudderRight );
	}
}

int etqwWaterMotor::AddCustomConstraints( constraintInfo_t *list, int max ) {
	int num = 0;
	for ( int i = 0; i < antiPitches.Num(); i++ ) {
		num += antiPitches[ i ].AddCustomConstraints( list + num, max - num );
	}
	return num;
}

void etqwWaterMotor::CheckWater( const idClipModel *water ) {
	for ( int i = 0; i < thrusters.Num(); i++ ) {
		thrusters[ i ].CheckWater( water );
	}
}

bool etqwWaterMotor::UpdatePropeller( idAnimator *animator, propeller_t &prop ) {
	if ( prop.joint == INVALID_JOINT ) {
		return false;
	}

	float thrust = prop.object->GetThrust();
	if ( !prop.object->IsInWater() || thrust == 0.0f ) {
		if ( prop.speed < 0.0f ) {
			prop.speed = prop.speed + 5.0f;
			if ( prop.speed > 0.0f ) {
				prop.speed = 0.0f;
			}
		} else if ( prop.speed > 0.0f ) {
			prop.speed = prop.speed - 5.0f;
			if ( prop.speed < 0.0f ) {
				prop.speed = 0.0f;
			}
		}
	} else {
		if ( thrust < 0.0f ) {
			prop.speed = prop.speed - 5.0f;
			if ( prop.speed < -prop.maxSpeed ) {
				prop.speed = -prop.maxSpeed;
			}
		} else {
			prop.speed = prop.speed + 5.0f;
			if ( prop.speed > prop.maxSpeed ) {
				prop.speed = prop.maxSpeed;
			}
		}
	}

	if ( prop.speed == 0.0f ) {
		return false;
	}
	prop.angle += prop.speed;
	animator->SetJointAxis( prop.joint, JOINTMOD_LOCAL, idAngles( 0.0f, 0.0f, prop.angle ).ToMat3() );
	return true;
}

bool etqwWaterMotor::UpdateVisuals( idAnimator *animator ) {
	bool changed = UpdatePropeller( animator, leftProp );
	changed |= UpdatePropeller( animator, rightProp );
	return changed;
}

static etqwVehicleMotor *AllocPlatypusMotor( void ) {
	return new etqwWaterMotor( true );
}

static etqwVehicleMotor *AllocTrojanMotor( void ) {
	return new etqwWaterMotor( false );
}

static etqwVehicleMotorType platypusMotorType( "platypus", AllocPlatypusMotor );
static etqwVehicleMotorType trojanMotorType( "trojan", AllocTrojanMotor );
