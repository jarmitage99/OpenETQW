#include "sys/platform.h"
#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"
#include "WorldSpawn.h"

#include "etqw/EtqwVehicle.h"

const int JPF_JUMPED		= 0x00000001;
const int JPF_JUMP_HELD		= 0x00000002;
const int JPF_STEPPED_UP	= 0x00000004;
const int JPF_STEPPED_DOWN	= 0x00000008;

typedef struct jetPackPState_s {
	bool					onGround;
	bool					onWater;
	idVec3					origin;
	idVec3					velocity;
	idVec3					pushVelocity;
	int						movementFlags;
	float					stepUp;
} jetPackPState_t;

class etqwPhysics_JetPack : public idPhysics_Actor {
public:
	CLASS_PROTOTYPE( etqwPhysics_JetPack );

							etqwPhysics_JetPack( void );

	void					SetVehicle( etqwVehicle *v ) { vehicle = v; }
	void					SetMaxStepHeight( const float newMaxStepHeight ) { maxStepHeight = newMaxStepHeight; }
	bool					OnGround( void ) const { return current.onGround; }
	bool					HasJumped( void ) const { return ( current.movementFlags & JPF_JUMPED ) != 0; }
	bool					InWater( void ) const { return current.onWater; }
	float					GetWaterFraction( void ) const { return waterFraction; }
	float					GetBoost( void ) const { return boost; }
	const idVec3 &			GetFanForce( void ) const { return fanForce; }
	void					SetPlayerInput( const usercmd_t &cmd, const idAngles &newViewAngles );
	void					SetBoost( float newBoost ) { boost = newBoost; }
	void					SetComeToRest( bool enabled ) { disableBoost = enabled; }
	void					SetRenderAxis( const idMat3 &axis ) { renderAxis = axis; }
	void					SetFlightCeiling( float lower, float upper ) { flightCeilingLower = lower; flightCeilingUpper = upper; }

	void					SetMaxSpeed( float value ) { maxSpeed = value; }
	void					SetMaxBoostSpeed( float value ) { maxBoostSpeed = value; }
	void					SetWalkForceScale( float value ) { walkForceScale = value; }
	void					SetKineticFriction( float value ) { kineticFriction = value; }
	void					SetJumpForce( float value ) { jumpForce = value; }
	void					SetBoostForce( float value ) { boostForce = value; }

	bool					Evaluate( int timeStepMSec, int endTimeMSec );
	void					UpdateTime( int endTimeMSec ) { }
	int						GetTime( void ) const { return gameLocal.time; }
	bool					EvaluateContacts( void );
	void					GetImpactInfo( const int id, const idVec3 &point, impactInfo_t *info ) const;
	void					ApplyImpulse( const int id, const idVec3 &point, const idVec3 &impulse );
	void					Activate( void );
	void					SaveState( void ) { saved = current; }
	void					RestoreState( void );
	const idVec3 &			GetOrigin( int id = 0 ) const { return current.origin; }
	const idMat3 &			GetAxis( int id = 0 ) const { return renderAxis; }
	void					SetOrigin( const idVec3 &newOrigin, int id = -1 );
	void					SetAxis( const idMat3 &newAxis, int id = -1 );
	void					Translate( const idVec3 &translation, int id = -1 );
	void					Rotate( const idRotation &rotation, int id = -1 );
	void					SetLinearVelocity( const idVec3 &newLinearVelocity, int id = 0 );
	const idVec3 &			GetLinearVelocity( int id = 0 ) const { return current.velocity; }
	void					SetPushed( int deltaTime );
	const idVec3 &			GetPushedLinearVelocity( const int id = 0 ) const { return current.pushVelocity; }

private:
	etqwVehicle *			vehicle;
	jetPackPState_t			current;
	jetPackPState_t			saved;
	idVec3					addedVelocity;
	float					waterFraction;
	idMat3					renderAxis;

	usercmd_t				command;
	idAngles				viewAngles;
	float					boost;

	float					maxStepHeight;
	bool					disableBoost;
	float					maxSpeed;
	float					maxBoostSpeed;
	float					walkForceScale;
	float					kineticFriction;
	float					jumpForce;
	float					boostForce;
	idVec3					fanForce;
	float					flightCeilingLower;
	float					flightCeilingUpper;

	trace_t					groundTrace;
	bool					groundTraceValid;

	idVec3					GroundMoveForce( bool skiing, const idVec3 &desiredMove, const idVec3 &forceSoFar, float boost, float timeStep );
	idVec3					FrictionForce( bool skiing, const idVec3 &desiredMove, const idVec3 &forceSoFar, float boost, float timeStep );
	idVec3					JumpForce( bool skiing, float upMove, float boost, float timeStep );
	idVec3					BoostForce( bool skiing, const idVec3 &desiredMove, float boost, float timeStep );
	void					CalcWaterFraction( void );
	void					CheckGround( void );
	bool					SlideMove( bool stepUp, bool stepDown, bool push, float frametime );
};

CLASS_DECLARATION( idPhysics_Actor, etqwPhysics_JetPack )
END_CLASS

etqwPhysics_JetPack::etqwPhysics_JetPack( void ) {
	vehicle = NULL;
	memset( &current, 0, sizeof( current ) );
	saved = current;
	maxStepHeight = 18.0f;
	memset( &command, 0, sizeof( command ) );
	viewAngles.Zero();
	boost = 0.0f;
	groundTraceValid = false;
	memset( &groundTrace, 0, sizeof( groundTrace ) );
	groundTrace.fraction = 1.0f;
	maxSpeed = 320.0f;
	maxBoostSpeed = 500.0f;
	walkForceScale = 0.4f;
	kineticFriction = 10.0f;
	jumpForce = 4800.0f;
	boostForce = 1200.0f;
	fanForce.Zero();
	addedVelocity.Zero();
	disableBoost = false;
	waterFraction = 0.0f;
	renderAxis.Identity();
	flightCeilingLower = 2048.0f;
	flightCeilingUpper = 2304.0f;
}

bool etqwPhysics_JetPack::EvaluateContacts( void ) {
	ClearContacts();
	idVec3 down = current.origin + gravityNormal;
	gameLocal.clip.Translation( groundTrace, current.origin, down, clipModel, clipModel->GetAxis(), clipMask | CONTENTS_WATER, self );
	if ( groundTrace.fraction < 1.0f ) {
		contacts.SetNum( 1, false );
		contacts[ 0 ] = groundTrace.c;
	} else {
		contacts.SetNum( 0, false );
	}
	AddContactEntitiesForContacts();
	return contacts.Num() != 0;
}

void etqwPhysics_JetPack::CheckGround( void ) {
	groundTraceValid = true;
	EvaluateContacts();
	if ( groundTrace.fraction == 1.0f ) {
		current.onGround = false;
		current.onWater = false;
		groundEntityPtr = NULL;
		return;
	}
	groundEntityPtr = gameLocal.entities[ groundTrace.c.entityNum ];
	if ( groundTrace.c.contents & CONTENTS_WATER ) {
		current.onGround = false;
		current.onWater = true;
	} else {
		current.onGround = true;
		current.onWater = false;
	}
}

idVec3 etqwPhysics_JetPack::GroundMoveForce( bool skiing, const idVec3 &desiredMove, const idVec3 &forceSoFar, float useBoost, float timeStep ) {
	if ( desiredMove == vec3_origin ) {
		return vec3_origin;
	}
	if ( useBoost > 0.0f ) {
		return vec3_origin;
	}

	idVec3 surfaceUp = groundTrace.c.normal;
	if ( surfaceUp == vec3_origin ) {
		surfaceUp = -gravityNormal;
	}
	idVec3 surfaceRight = surfaceUp.Cross( desiredMove );
	idVec3 surfaceDesired = surfaceRight.Cross( surfaceUp );
	surfaceDesired.FixDenormals();

	idVec3 currentVelocity = current.velocity;
	currentVelocity -= ( currentVelocity * surfaceUp ) * surfaceUp;
	float currentSpeed = currentVelocity.Length();

	float maxAccel = walkForceScale * maxSpeed / timeStep;
	if ( skiing && currentSpeed > maxSpeed ) {
		maxAccel *= 0.25f;
	}

	idVec3 accel = surfaceDesired * maxAccel;
	if ( accel.z > 0.0f ) {
		float scaleUp = ( surfaceDesired.z - 0.3f ) / 0.3f;
		scaleUp = idMath::ClampFloat( 0.0f, 1.0f, scaleUp );
		accel.z *= scaleUp;
	}

	idVec3 endVel = current.velocity + accel * timeStep;
	idVec3 accelFromForceSoFar = ( forceSoFar - ( ( forceSoFar * surfaceUp ) * surfaceUp ) ) * timeStep;
	endVel += accelFromForceSoFar;
	float clampSpeed = maxSpeed;
	if ( skiing && currentSpeed > clampSpeed ) {
		clampSpeed = currentSpeed;
	}

	idVec3 endVelDir = endVel;
	float endSpeed = endVelDir.Normalize();
	if ( endSpeed > clampSpeed ) {
		endSpeed = clampSpeed;
		endVel = endVelDir * endSpeed;
		accel = ( endVel - current.velocity - accelFromForceSoFar ) / timeStep;
	}
	return accel;
}

idVec3 etqwPhysics_JetPack::FrictionForce( bool skiing, const idVec3 &desiredMove, const idVec3 &forceSoFar, float useBoost, float timeStep ) {
	float frictionScale = 1.0f;
	if ( skiing ) {
		frictionScale = 0.01f;
	}
	if ( groundTrace.c.normal.z < 0.6f && !current.onWater ) {
		frictionScale *= ( groundTrace.c.normal.z - 0.3f ) / 0.3f;
		frictionScale = idMath::ClampFloat( 0.0f, 1.0f, frictionScale );
	}

	idVec3 vel = current.velocity + forceSoFar * timeStep;
	vel -= ( vel * groundTrace.c.normal ) * groundTrace.c.normal;

	float speed = vel.Length();
	if ( speed < idMath::FLT_EPSILON ) {
		return vec3_origin;
	}

	float control = speed;
	if ( !skiing ) {
		control = speed < 100.0f ? 100.0f : speed;
	}
	float drop = control * kineticFriction * frictionScale * timeStep;
	float newspeed = speed - drop;
	idVec3 newVel;
	if ( newspeed < idMath::FLT_EPSILON ) {
		newVel.Zero();
	} else {
		newVel = vel * ( newspeed / speed );
	}
	return ( newVel - vel ) / timeStep;
}

idVec3 etqwPhysics_JetPack::JumpForce( bool skiing, float upMove, float useBoost, float timeStep ) {
	if ( skiing ) {
		return vec3_origin;
	}
	if ( upMove < 0.5f ) {
		return vec3_origin;
	}
	if ( ( current.movementFlags & JPF_JUMPED ) || ( current.movementFlags & JPF_JUMP_HELD ) ) {
		return vec3_origin;
	}
	current.onGround = false;
	current.onWater = false;
	current.movementFlags |= JPF_JUMPED | JPF_JUMP_HELD;
	return -jumpForce * gravityNormal;
}

idVec3 etqwPhysics_JetPack::BoostForce( bool skiing, const idVec3 &desiredMove, float useBoost, float timeStep ) {
	if ( useBoost < idMath::FLT_EPSILON ) {
		return vec3_origin;
	}

	idVec3 boostDir = -gravityNormal;
	idVec3 origBoostDir = boostDir;
	bool chopBoost = false;
	float upVel = boostDir * current.velocity;
	if ( upVel > maxBoostSpeed ) {
		boostDir.Zero();
		chopBoost = true;
	}

	if ( desiredMove != vec3_origin ) {
		float moveDirSpeed = desiredMove * current.velocity;
		if ( moveDirSpeed < maxSpeed ) {
			boostDir += desiredMove;
		} else {
			chopBoost = true;
		}
		boostDir.Normalize();
		if ( chopBoost ) {
			boostDir *= 0.7071f;
		}
	}

	idVec3 extraAccel = vec3_origin;
	if ( ( current.onGround || current.onWater ) && skiing ) {
		if ( -groundTrace.c.normal * gravityNormal > 0.7f ) {
			current.movementFlags |= JPF_JUMPED;
			extraAccel = -jumpForce * gravityNormal;
		}
	}

	current.onGround = false;
	current.onWater = false;
	current.movementFlags |= JPF_JUMP_HELD;

	fanForce = useBoost * origBoostDir * boostForce + extraAccel;
	return useBoost * boostDir * boostForce + extraAccel;
}

bool etqwPhysics_JetPack::Evaluate( int timeStepMSec, int endTimeMSec ) {
	current.velocity.FixDenormals();
	current.origin.FixDenormals();
	fanForce.Zero();

	float timeStep = MS2SEC( timeStepMSec );
	if ( timeStep == 0.0f ) {
		return false;
	}
	if ( !groundTraceValid ) {
		CheckGround();
	}

	addedVelocity += current.pushVelocity;
	idVec3 oldOrigin = current.origin;
	current.velocity -= current.pushVelocity;
	current.velocity -= addedVelocity;

	idVec3 viewForward, viewRight;
	viewAngles.ToVectors( &viewForward, NULL, NULL );
	viewForward *= clipModelAxis;
	viewForward -= ( viewForward * gravityNormal ) * gravityNormal;
	viewForward.Normalize();
	viewRight = gravityNormal.Cross( viewForward );
	viewRight.Normalize();

	float forwardFrac = command.forwardmove / 127.0f;
	float rightFrac = command.rightmove / 127.0f;
	float upFrac = command.upmove / 127.0f;

	idVec3 desired = forwardFrac * viewForward + rightFrac * viewRight;
	desired.Normalize();

	CalcWaterFraction();
	current.onWater |= waterFraction > 0.1f;

	float useBoost = boost;
	if ( disableBoost || waterFraction > 0.5f ) {
		useBoost = 0.0f;
	}

	float height = current.origin.z;
	if ( useBoost > 0.0f && height > flightCeilingLower ) {
		if ( height > flightCeilingUpper ) {
			useBoost = 0.0f;
		} else {
			float boostScale = ( 1.0f - ( height - flightCeilingLower ) / ( flightCeilingUpper - flightCeilingLower ) );
			boostScale = idMath::ClampFloat( 0.0f, 1.0f, boostScale );
			useBoost *= idMath::Sqrt( boostScale );
		}
	}

	current.movementFlags &= ~( JPF_JUMPED | JPF_STEPPED_UP | JPF_STEPPED_DOWN );
	current.stepUp = 0.0f;

	bool skiing = ( current.movementFlags & JPF_JUMP_HELD ) && ( current.onGround || current.onWater );

	idVec3 currentForce = vec3_origin;
	if ( !current.onWater ) {
		currentForce = gravityVector;
	} else if ( useBoost == 0.0f ) {
		float normalSpeed = current.velocity * gravityNormal;
		if ( vehicle != NULL && vehicle->IsEmpty() ) {
			currentForce = gravityVector * 0.5f;
			currentForce -= gravityNormal * normalSpeed * 3.0f;
		} else {
			currentForce = -gravityVector * waterFraction - gravityNormal * normalSpeed * 3.0f;
		}
	}

	currentForce += BoostForce( skiing, desired, useBoost, timeStep );
	fanForce += desired * boostForce;

	if ( current.onGround || current.onWater ) {
		if ( upFrac < 0.1f ) {
			current.movementFlags &= ~JPF_JUMP_HELD;
		}

		idVec3 surfaceVelocity = current.velocity - ( current.velocity * groundTrace.c.normal ) * groundTrace.c.normal;
		if ( skiing && surfaceVelocity.Length() < maxSpeed * 0.5f ) {
			skiing = false;
		}

		idVec3 frictionForce = FrictionForce( skiing, desired, currentForce, useBoost, timeStep );
		if ( current.onWater ) {
			frictionForce *= 0.1f;
			frictionForce -= ( frictionForce * gravityNormal ) * gravityNormal;
		}
		currentForce += frictionForce;

		if ( !current.onWater ) {
			currentForce += JumpForce( skiing, upFrac, useBoost, timeStep );
		}

		currentForce += GroundMoveForce( skiing, desired, currentForce, useBoost, timeStep );
	}

	idVec3 newVelocity = current.velocity + currentForce * timeStep;
	newVelocity += addedVelocity;

	bool skipTracing = false;
	if ( current.onGround ) {
		idVec3 testVelocity = newVelocity - ( ( newVelocity * groundTrace.c.normal ) * groundTrace.c.normal );
		if ( addedVelocity == vec3_origin && testVelocity.Compare( vec3_origin, 0.0001f ) ) {
			skipTracing = true;
			newVelocity = testVelocity;
		}
	}
	if ( current.onWater && skipTracing ) {
		idVec3 testVelocity = newVelocity - ( ( newVelocity * gravityNormal ) * gravityNormal );
		float bobbing = idMath::Fabs( newVelocity * gravityNormal );
		if ( addedVelocity == vec3_origin && testVelocity.Compare( vec3_origin, 0.1f ) && waterFraction < 0.15f && bobbing < 15.0f ) {
			skipTracing = true;
			newVelocity = testVelocity;
		}
	}

	addedVelocity.Zero();
	if ( skipTracing ) {
		current.velocity = newVelocity;
		current.velocity += current.pushVelocity;
		current.pushVelocity.Zero();
		return false;
	}

	current.velocity = newVelocity;

	ActivateContactEntities();
	clipModel->Unlink();
	SlideMove( true, true, true, timeStep );
	current.origin.FixDenormals();
	current.velocity.FixDenormals();
	current.pushVelocity.FixDenormals();
	clipModel->Link( gameLocal.clip, self, 0, current.origin, clipModel->GetAxis() );

	CheckGround();

	current.velocity += current.pushVelocity;
	current.pushVelocity.Zero();

	return ( current.origin != oldOrigin );
}

#define	JETPACK_MAX_CLIP_PLANES		5
static const float JETPACK_MIN_WALK_NORMAL	= 0.7f;
static const float JETPACK_OVERCLIP			= 1.001f;

bool etqwPhysics_JetPack::SlideMove( bool stepUp, bool stepDown, bool push, float frametime ) {
	int			i, j, k, pushFlags;
	int			bumpcount, numbumps, numplanes;
	float		d, time_left, into, totalMass;
	idVec3		dir, planes[JETPACK_MAX_CLIP_PLANES];
	idVec3		end, stepEnd, endVelocity, endClipVelocity, clipVelocity;
	trace_t		trace, stepTrace, downTrace;
	bool		nearGround, stepped;

	numbumps = 4;
	bool groundPlane = current.onGround;
	endVelocity = current.velocity;
	time_left = frametime;

	if ( groundPlane ) {
		numplanes = 1;
		planes[0] = groundTrace.c.normal;
		float normalGroundVel = current.velocity * groundTrace.c.normal;
		if ( normalGroundVel < 0.0f ) {
			current.velocity -= normalGroundVel * groundTrace.c.normal;
		}
	} else {
		numplanes = 0;
	}

	planes[numplanes] = current.velocity;
	planes[numplanes].Normalize();
	numplanes++;

	for ( bumpcount = 0; bumpcount < numbumps; bumpcount++ ) {
		end = current.origin + time_left * current.velocity;
		gameLocal.clip.Translation( trace, current.origin, end, clipModel, clipModel->GetAxis(), clipMask, self );
		time_left -= time_left * trace.fraction;
		current.origin = trace.endpos;

		if ( trace.fraction >= 1.0f ) {
			break;
		}

		stepped = false;

		if ( stepUp && ( trace.c.normal * -gravityNormal ) < JETPACK_MIN_WALK_NORMAL ) {
			nearGround = groundPlane || waterFraction < 0.2f;
			if ( !nearGround ) {
				stepEnd = current.origin + maxStepHeight * gravityNormal;
				gameLocal.clip.Translation( downTrace, current.origin, stepEnd, clipModel, clipModel->GetAxis(), clipMask, self );
				nearGround = ( downTrace.fraction < 1.0f && ( downTrace.c.normal * -gravityNormal ) > JETPACK_MIN_WALK_NORMAL );
			}
			if ( nearGround ) {
				stepEnd = current.origin - maxStepHeight * gravityNormal;
				gameLocal.clip.Translation( downTrace, current.origin, stepEnd, clipModel, clipModel->GetAxis(), clipMask, self );

				stepEnd = downTrace.endpos + time_left * current.velocity;
				gameLocal.clip.Translation( stepTrace, downTrace.endpos, stepEnd, clipModel, clipModel->GetAxis(), clipMask, self );

				stepEnd = stepTrace.endpos + maxStepHeight * gravityNormal;
				gameLocal.clip.Translation( downTrace, stepTrace.endpos, stepEnd, clipModel, clipModel->GetAxis(), clipMask, self );

				if ( downTrace.fraction >= 1.0f || ( downTrace.c.normal * -gravityNormal ) > JETPACK_MIN_WALK_NORMAL ) {
					if ( stepTrace.fraction >= 1.0f ) {
						time_left = 0;
						current.stepUp -= ( downTrace.endpos - current.origin ) * gravityNormal;
						current.origin = downTrace.endpos;
						current.movementFlags |= JPF_STEPPED_UP;
						break;
					}
					if ( stepTrace.fraction > trace.fraction ) {
						time_left -= time_left * stepTrace.fraction;
						current.stepUp -= ( downTrace.endpos - current.origin ) * gravityNormal;
						current.origin = downTrace.endpos;
						current.movementFlags |= JPF_STEPPED_UP;
						trace = stepTrace;
						stepped = true;
					}
				}
			}
		}

		if ( push && trace.c.entityNum != ENTITYNUM_WORLD ) {
			clipModel->SetPosition( current.origin, clipModel->GetAxis() );
			pushFlags = PUSHFL_CLIP | PUSHFL_ONLYMOVEABLE | PUSHFL_NOGROUNDENTITIES | PUSHFL_APPLYIMPULSE;
			totalMass = gameLocal.push.ClipTranslationalPush( trace, self, pushFlags, end, end - current.origin );
			if ( totalMass > 0.0f ) {
				current.velocity *= 1.0f - idMath::ClampFloat( 0.0f, 1000.0f, totalMass - 20.0f ) * ( 1.0f / 950.0f );
			}
			current.origin = trace.endpos;
			time_left -= time_left * trace.fraction;
			if ( trace.fraction >= 1.0f ) {
				break;
			}
		}

		if ( !stepped ) {
			self->Collide( trace, current.velocity );
		}

		if ( numplanes >= JETPACK_MAX_CLIP_PLANES ) {
			current.velocity = vec3_origin;
			return true;
		}

		for ( i = 0; i < numplanes; i++ ) {
			if ( ( trace.c.normal * planes[i] ) > 0.999f ) {
				current.velocity.ProjectOntoPlane( trace.c.normal, JETPACK_OVERCLIP );
				current.velocity += trace.c.normal;
				break;
			}
		}
		if ( i < numplanes ) {
			continue;
		}
		planes[numplanes] = trace.c.normal;
		numplanes++;

		for ( i = 0; i < numplanes; i++ ) {
			into = current.velocity * planes[i];
			if ( into >= 0.1f ) {
				continue;
			}
			clipVelocity = current.velocity;
			clipVelocity.ProjectOntoPlane( planes[i], JETPACK_OVERCLIP );
			endClipVelocity = endVelocity;
			endClipVelocity.ProjectOntoPlane( planes[i], JETPACK_OVERCLIP );

			for ( j = 0; j < numplanes; j++ ) {
				if ( j == i ) {
					continue;
				}
				if ( ( clipVelocity * planes[j] ) >= 0.1f ) {
					continue;
				}
				clipVelocity.ProjectOntoPlane( planes[j], JETPACK_OVERCLIP );
				endClipVelocity.ProjectOntoPlane( planes[j], JETPACK_OVERCLIP );
				if ( ( clipVelocity * planes[i] ) >= 0 ) {
					continue;
				}
				dir = planes[i].Cross( planes[j] );
				dir.Normalize();
				d = dir * current.velocity;
				clipVelocity = d * dir;

				dir = planes[i].Cross( planes[j] );
				dir.Normalize();
				d = dir * endVelocity;
				endClipVelocity = d * dir;

				for ( k = 0; k < numplanes; k++ ) {
					if ( k == i || k == j ) {
						continue;
					}
					if ( ( clipVelocity * planes[k] ) >= 0.1f ) {
						continue;
					}
					current.velocity = vec3_origin;
					return true;
				}
			}
			current.velocity = clipVelocity;
			endVelocity = endClipVelocity;
			break;
		}
	}

	if ( stepDown && groundPlane ) {
		idVec3 stepDelta = gravityNormal * maxStepHeight;
		float stepDirectionality = stepDelta * current.velocity;
		if ( stepDirectionality > 0.0f ) {
			stepEnd = current.origin + stepDelta;
			gameLocal.clip.Translation( downTrace, current.origin, stepEnd, clipModel, clipModel->GetAxis(), clipMask, self );
			if ( downTrace.fraction > 1e-4f && downTrace.fraction < 1.0f ) {
				current.stepUp -= ( downTrace.endpos - current.origin ) * gravityNormal;
				current.origin = downTrace.endpos;
				current.movementFlags |= JPF_STEPPED_DOWN;
			}
		}
	}

	clipVelocity = current.velocity - gravityNormal * current.velocity * gravityNormal;
	endClipVelocity = endVelocity - gravityNormal * endVelocity * gravityNormal;
	if ( clipVelocity * endClipVelocity < 0.0f ) {
		current.velocity = gravityNormal * current.velocity * gravityNormal;
	}

	return bumpcount == 0;
}

void etqwPhysics_JetPack::CalcWaterFraction( void ) {
	waterFraction = 0.0f;
	idBounds absBounds = GetAbsBounds();
	idClipModel *waterModel;
	int count = gameLocal.clip.ClipModelsTouchingBounds( absBounds, CONTENTS_WATER, &waterModel, 1 );
	if ( !count || waterModel->IsTraceModel() ) {
		return;
	}
	int contents = gameLocal.clip.ContentsModel( current.origin, NULL, mat3_identity, CONTENTS_WATER, waterModel->Handle(), waterModel->GetOrigin(), waterModel->GetAxis() );
	if ( !( contents & CONTENTS_WATER ) ) {
		return;
	}
	idBounds modelBounds;
	if ( !collisionModelManager->GetModelBounds( waterModel->Handle(), modelBounds ) ) {
		return;
	}
	if ( self->IsType( etqwVehicle::Type ) ) {
		static_cast< etqwVehicle * >( self )->CheckWater( waterModel );
	}
	float height = waterModel->GetOrigin().z - current.origin.z + modelBounds[ 1 ].z;
	waterFraction = height / ( absBounds[ 1 ].z - absBounds[ 0 ].z );
	if ( waterFraction > 1.0f ) {
		waterFraction = 1.0f;
	}
}

void etqwPhysics_JetPack::SetPlayerInput( const usercmd_t &cmd, const idAngles &newViewAngles ) {
	command = cmd;
	viewAngles = newViewAngles;
}

void etqwPhysics_JetPack::Activate( void ) {
	groundTraceValid = false;
	self->BecomeActive( TH_PHYSICS );
}

void etqwPhysics_JetPack::GetImpactInfo( const int id, const idVec3 &point, impactInfo_t *info ) const {
	info->invMass = invMass;
	info->invInertiaTensor.Zero();
	info->position.Zero();
	info->velocity = current.velocity;
}

void etqwPhysics_JetPack::ApplyImpulse( const int id, const idVec3 &point, const idVec3 &impulse ) {
	addedVelocity += impulse * invMass;
	current.velocity += impulse * invMass;
	Activate();
}

void etqwPhysics_JetPack::RestoreState( void ) {
	current = saved;
	clipModel->Link( gameLocal.clip, self, 0, current.origin, clipModel->GetAxis() );
	CheckGround();
}

void etqwPhysics_JetPack::SetOrigin( const idVec3 &newOrigin, int id ) {
	current.origin = newOrigin;
	clipModel->Link( gameLocal.clip, self, 0, newOrigin, clipModel->GetAxis() );
	Activate();
}

void etqwPhysics_JetPack::SetAxis( const idMat3 &newAxis, int id ) {
	idAngles angles = newAxis.ToAngles();
	renderAxis = idAngles( 0.0f, angles.yaw, 0.0f ).ToMat3();
	Activate();
}

void etqwPhysics_JetPack::Translate( const idVec3 &translation, int id ) {
	current.origin += translation;
	clipModel->Link( gameLocal.clip, self, 0, current.origin, clipModel->GetAxis() );
	Activate();
}

void etqwPhysics_JetPack::Rotate( const idRotation &rotation, int id ) {
	current.origin *= rotation;
	clipModel->Link( gameLocal.clip, self, 0, current.origin, clipModel->GetAxis() );
	Activate();
}

void etqwPhysics_JetPack::SetLinearVelocity( const idVec3 &newLinearVelocity, int id ) {
	current.velocity = newLinearVelocity;
	Activate();
}

void etqwPhysics_JetPack::SetPushed( int deltaTime ) {
	current.pushVelocity += ( current.origin - saved.origin ) / ( deltaTime * idMath::M_MS2SEC );
}

class etqwAntiGrav {
public:
	void					Init( etqwVehicle *vehicle, const idDict &data );
	bool					Update( etqwPhysics_JetPack *physics, bool hasDriver, int msec );

private:
	etqwVehicle *			parent;
	jointHandle_t			joint;
	jointHandle_t			fanJoint;
	jointHandle_t			tailJoint;
	bool					rightFan;
	idMat3					baseAxes;
	int						rotAxis;
	int						tailUpAxis;
	int						tailSideAxis;
	idVec3					oldVelocity;
	float					oldAngle;
	float					targetAngle;
	float					fanRotation;
	float					fanSpeedMultiplier;
	float					fanSpeedOffset;
	float					fanSpeedMax;
	float					fanSpeedRampRate;
	float					lastFanSpeed;
};

void etqwAntiGrav::Init( etqwVehicle *vehicle, const idDict &data ) {
	parent = vehicle;
	idAnimator *animator = vehicle->GetAnimator();
	joint = animator->GetJointHandle( data.GetString( "joint" ) );
	fanJoint = animator->GetJointHandle( data.GetString( "fanJoint" ) );
	tailJoint = animator->GetJointHandle( data.GetString( "tailJoint" ) );
	rightFan = data.GetString( "fanJoint" )[ 0 ] == 'r';
	rotAxis = data.GetInt( "rotAxis", "1" );
	tailUpAxis = data.GetInt( "tailUpAxis", "0" );
	tailSideAxis = data.GetInt( "tailSideAxis", "2" );
	idVec3 baseOrg;
	baseAxes.Identity();
	if ( joint != INVALID_JOINT ) {
		animator->GetJointTransform( joint, gameLocal.time, baseOrg, baseAxes );
	}
	oldVelocity.Zero();
	oldAngle = 0.0f;
	targetAngle = 0.0f;
	fanRotation = 0.0f;
	fanSpeedMultiplier = vehicle->spawnArgs.GetFloat( "fan_speed_multiplier", "0.9" );
	fanSpeedOffset = vehicle->spawnArgs.GetFloat( "fan_speed_offset", "500" );
	fanSpeedMax = vehicle->spawnArgs.GetFloat( "fan_pitch_max", "800" );
	fanSpeedRampRate = vehicle->spawnArgs.GetFloat( "fan_ramp_rate", "0.1" );
	lastFanSpeed = fanSpeedOffset;
}

bool etqwAntiGrav::Update( etqwPhysics_JetPack *physics, bool hasDriver, int msec ) {
	if ( joint == INVALID_JOINT || fanJoint == INVALID_JOINT || tailJoint == INVALID_JOINT ) {
		return false;
	}
	idAnimator *animator = parent->GetAnimator();
	const idMat3 &modelAxis = parent->GetPhysics()->GetAxis();
	idVec3 localVelocity = physics->GetFanForce() * modelAxis.Transpose();
	idVec3 velocity = localVelocity;
	velocity.y = 0.0f;
	if ( idMath::Fabs( velocity.x ) < 0.0001f ) {
		velocity.x = 0.0f;
	}
	if ( idMath::Fabs( velocity.z ) < 0.0001f ) {
		velocity.z = 0.0f;
	}
	oldVelocity.FixDenormals();
	idVec3 targetVelocity = velocity * 0.9f + oldVelocity * 0.1f;
	targetVelocity.FixDenormals();

	float blendSpeed = 0.4f;
	if ( targetVelocity.Length() < 0.01f && physics->OnGround() ) {
		targetAngle = 0.0f;
		blendSpeed = 0.05f;
	}
	float angle = targetAngle * blendSpeed + oldAngle * ( 1.0f - blendSpeed );
	if ( idMath::Fabs( angle ) < idMath::FLT_EPSILON ) {
		angle = 0.0f;
	}
	idRotation rot( vec3_origin, baseAxes[ rotAxis ], angle );
	animator->SetJointAxis( joint, JOINTMOD_WORLD_OVERRIDE, rot.ToMat3() );
	oldAngle = angle;

	if ( !targetVelocity.Compare( oldVelocity, 0.00001f ) ) {
		idVec3 dir = targetVelocity;
		dir.y = 0.0f;
		dir.Normalize();
		targetAngle = RAD2DEG( idMath::ACos( dir * idVec3( 1.0f, 0.0f, 0.0f ) ) );

		dir = targetVelocity;
		dir.Normalize();
		idVec3 angles;
		angles.Zero();
		angles[ tailUpAxis ] = dir.z * 2.0f;
		angles[ tailSideAxis ] = dir.y * 5.0f;
		animator->SetJointAxis( tailJoint, JOINTMOD_LOCAL, idAngles( angles.x, angles.y, angles.z ).ToMat3() );
		oldVelocity = targetVelocity;
	}

	if ( hasDriver ) {
		const idVec3 &upAxis = modelAxis[ 2 ];
		float absSpeedKPH = ( localVelocity - ( localVelocity * upAxis ) * upAxis ).Length();
		float idealNewSpeed = ( absSpeedKPH * fanSpeedMultiplier ) + fanSpeedOffset;
		if ( idealNewSpeed > fanSpeedMax ) {
			idealNewSpeed = fanSpeedMax;
		}
		float speed = lastFanSpeed + ( idealNewSpeed - lastFanSpeed ) * fanSpeedRampRate;
		lastFanSpeed = speed;
		speed += physics->GetBoost() * 1000.0f;
		if ( rightFan ) {
			speed = -speed;
		}
		fanRotation += MS2SEC( msec ) * speed;
		animator->SetJointAxis( fanJoint, JOINTMOD_LOCAL_OVERRIDE, idAngles( 0.0f, 0.0f, fanRotation ).ToMat3() );
	}
	return true;
}

class etqwJetPackMover : public etqwVehicleMover {
public:
	virtual bool			Init( etqwVehicle *vehicle );
	virtual idPhysics *		GetPhysics( void ) { return &physicsObj; }
	virtual void			Update( idPlayer *driver, const usercmd_t &cmd, int msec );
	virtual bool			OnGround( void ) const { return physicsObj.OnGround(); }
	virtual void			OnTeleport( void );
	virtual float			GetChargeFraction( void ) const { return maxJumpCharge > 0.0f ? currentJumpCharge / maxJumpCharge : 0.0f; }
	virtual bool			HasJumped( void ) const { return physicsObj.HasJumped(); }

private:
	etqwVehicle *			vehicle;
	etqwPhysics_JetPack		physicsObj;
	idList<etqwAntiGrav>	antiGravs;
	idList<int>				antiGravParts;
	idAngles				lastAngles;
	float					maxJumpCharge;
	float					currentJumpCharge;
	float					dischargeRate;
	float					chargeRate;
};

bool etqwJetPackMover::Init( etqwVehicle *v ) {
	vehicle = v;
	const idDict &args = vehicle->spawnArgs;
	maxJumpCharge = args.GetFloat( "max_jump_charge", "100" );
	currentJumpCharge = maxJumpCharge;
	dischargeRate = args.GetFloat( "rate_discharge", "10" );
	chargeRate = args.GetFloat( "rate_charge", "5" );

	float maxStepHeight;
	if ( !args.GetFloat( "max_step_height", "0", maxStepHeight ) ) {
		maxStepHeight = pm_stepsize.GetFloat();
	}
	physicsObj.SetMaxStepHeight( maxStepHeight );

	idVec3 origin = vehicle->GetPhysics()->GetOrigin();
	lastAngles = vehicle->GetPhysics()->GetAxis().ToAngles();
	lastAngles.pitch = 0.0f;
	lastAngles.roll = 0.0f;

	physicsObj.SetSelf( vehicle );
	physicsObj.SetVehicle( vehicle );
	idVec3 cmBounds = args.GetVector( "cm_bounds" );
	idBounds bounds;
	bounds[ 0 ].Set( -cmBounds.x, -cmBounds.x, cmBounds.y );
	bounds[ 1 ].Set( cmBounds.x, cmBounds.x, cmBounds.z );
	idClipModel *clip = new idClipModel( idTraceModel( bounds ) );
	clip->SetContents( ETQW_CONTENTS_VEHICLE );
	clip->Translate( origin );
	physicsObj.SetClipModel( clip, 1.0f );
	physicsObj.SetClipMask( MASK_PLAYERSOLID );
	physicsObj.SetGravity( vehicle->GetPhysics()->GetGravityNormal() * args.GetFloat( "gravity", "1066" ) );
	physicsObj.SetMass( args.GetFloat( "mass", "100" ) );
	physicsObj.SetOrigin( origin );
	physicsObj.SetRenderAxis( idAngles( 0.0f, lastAngles.yaw, 0.0f ).ToMat3() );

	physicsObj.SetMaxSpeed( args.GetFloat( "max_speed", "320" ) );
	physicsObj.SetMaxBoostSpeed( args.GetFloat( "max_boost_speed", "500" ) );
	physicsObj.SetWalkForceScale( args.GetFloat( "walk_force_scale", "0.4" ) );
	physicsObj.SetKineticFriction( args.GetFloat( "kinetic_friction", "10" ) );
	physicsObj.SetJumpForce( args.GetFloat( "jump_force", "4800" ) );
	physicsObj.SetBoostForce( args.GetFloat( "boost_force", "1200" ) );

	const idDict *worldArgs = gameLocal.world != NULL ? &gameLocal.world->spawnArgs : NULL;
	physicsObj.SetFlightCeiling( worldArgs != NULL ? worldArgs->GetFloat( "flight_ceiling_lower", "2048" ) : 2048.0f,
		worldArgs != NULL ? worldArgs->GetFloat( "flight_ceiling_upper", "2304" ) : 2304.0f );

	const idDeclEtqwVehicleScript *script = vehicle->GetVehicleScript();
	for ( int i = 0; i < script->parts.Num(); i++ ) {
		if ( script->parts[ i ].type.Icmp( "antigrav" ) ) {
			continue;
		}
		antiGravs.Alloc().Init( vehicle, script->parts[ i ].data );
		antiGravParts.Append( i );
	}
	return true;
}

void etqwJetPackMover::OnTeleport( void ) {
	lastAngles = physicsObj.GetAxis().ToAngles();
}

void etqwJetPackMover::Update( idPlayer *driver, const usercmd_t &cmd, int msec ) {
	if ( driver != NULL ) {
		lastAngles = vehicle->GetDriverViewAngles();
	} else {
		OnTeleport();
	}
	physicsObj.SetPlayerInput( cmd, lastAngles );

	if ( ( cmd.flags & UCF_SPRINT ) && gameLocal.time >= vehicle->empEndTime ) {
		currentJumpCharge -= MS2SEC( msec ) * dischargeRate;
		if ( currentJumpCharge < 0.0f ) {
			currentJumpCharge = 0.0f;
		}
		physicsObj.SetBoost( currentJumpCharge == 0.0f ? 0.0f : 1.0f );
	} else {
		currentJumpCharge += MS2SEC( msec ) * chargeRate;
		if ( currentJumpCharge > maxJumpCharge ) {
			currentJumpCharge = maxJumpCharge;
		}
		physicsObj.SetBoost( 0.0f );
	}
	physicsObj.SetComeToRest( gameLocal.time < vehicle->empEndTime );

	physicsObj.SetRenderAxis( idAngles( 0.0f, lastAngles.yaw, 0.0f ).ToMat3() );
	physicsObj.Evaluate( msec, gameLocal.time );

	for ( int i = 0; i < antiGravs.Num(); i++ ) {
		if ( vehicle->IsPartHidden( antiGravParts[ i ] ) ) {
			continue;
		}
		antiGravs[ i ].Update( &physicsObj, driver != NULL, msec );
	}
}

etqwVehicleMover *Etqw_CreateJetPackMover( void ) {
	return new etqwJetPackMover;
}
