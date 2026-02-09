#include "sys/platform.h"
#include "Game_local.h"
#include "Entity.h"

#include "etqw/EtqwPhysicsSimple.h"

CLASS_DECLARATION( idPhysics_Static, etqwPhysics_Simple )
END_CLASS

etqwPhysics_Simple::etqwPhysics_Simple( void ) {
	velocity.Zero();
	angularVelocity.Zero();
	gravityVector.Zero();
	gravityNormal.Set( 0.0f, 0.0f, -1.0f );
	mass = 1.0f;
	groundLevel = gameLocal.clip.GetWorldBounds()[ 0 ].z;
	atRest = -1;
}

bool etqwPhysics_Simple::Evaluate( int timeStepMSec, int endTimeMSec ) {
	if ( hasMaster ) {
		return idPhysics_Static::Evaluate( timeStepMSec, endTimeMSec );
	}
	if ( IsAtRest() ) {
		velocity.Zero();
		angularVelocity.Zero();
		self->BecomeInactive( TH_PHYSICS );
		return false;
	}
	idVec3 oldOrigin = current.origin;
	float timeStep = MS2SEC( timeStepMSec );
	current.origin += velocity * timeStep;
	bool rotated = false;
	if ( clipModel != NULL && clipModel->IsTraceModel() ) {
		idVec3 rotAxis = angularVelocity;
		float angle = rotAxis.Normalize();
		if ( angle > 0.00001f ) {
			idRotation rotation( vec3_origin, rotAxis, -angle * timeStep );
			current.axis = current.axis * rotation.ToMat3();
			current.axis.OrthoNormalizeSelf();
			rotated = true;
		}
	}
	velocity += gravityVector * timeStep;
	if ( -( gravityNormal * current.origin ) < groundLevel ) {
		current.origin -= gravityNormal * ( ( gravityNormal * current.origin ) + groundLevel );
		PutToRest();
	}
	current.localOrigin = current.origin;
	current.localAxis = current.axis;
	if ( current.origin == oldOrigin && !rotated ) {
		return false;
	}
	if ( clipModel != NULL ) {
		clipModel->Link( gameLocal.clip, self, 0, current.origin, current.axis );
	}
	return true;
}

void etqwPhysics_Simple::SetMass( float _mass, int id ) {
	mass = _mass;
}

float etqwPhysics_Simple::GetMass( int id ) const {
	return mass;
}

void etqwPhysics_Simple::SetGravity( const idVec3 &newGravity ) {
	gravityVector = newGravity;
	gravityNormal = newGravity;
	if ( gravityNormal.Normalize() == 0.0f ) {
		gravityNormal.Set( 0.0f, 0.0f, -1.0f );
	}
}

void etqwPhysics_Simple::SetLinearVelocity( const idVec3 &newLinearVelocity, int id ) {
	velocity = newLinearVelocity;
	Activate();
}

void etqwPhysics_Simple::SetAngularVelocity( const idVec3 &newAngularVelocity, int id ) {
	angularVelocity = newAngularVelocity;
	Activate();
}

const idVec3 &etqwPhysics_Simple::GetLinearVelocity( int id ) const {
	return velocity;
}

const idVec3 &etqwPhysics_Simple::GetAngularVelocity( int id ) const {
	return angularVelocity;
}

void etqwPhysics_Simple::GetImpactInfo( const int id, const idVec3 &point, impactInfo_t *info ) const {
	info->invMass = mass > 0.0f ? 1.0f / mass : 0.0f;
	info->invInertiaTensor.Zero();
	info->position.Zero();
	info->velocity = velocity;
}

void etqwPhysics_Simple::ApplyImpulse( const int id, const idVec3 &point, const idVec3 &impulse ) {
	if ( mass > 0.0f ) {
		velocity += impulse * ( 1.0f / mass );
	}
	Activate();
}

void etqwPhysics_Simple::Activate( void ) {
	atRest = -1;
	self->BecomeActive( TH_PHYSICS );
}

void etqwPhysics_Simple::PutToRest( void ) {
	atRest = gameLocal.time;
}

bool etqwPhysics_Simple::IsAtRest( void ) const {
	return atRest >= 0 && gameLocal.time > atRest;
}

void etqwPhysics_Simple::SetGroundPosition( const idVec3& position ) {
	groundLevel = position * -gravityNormal;
}
