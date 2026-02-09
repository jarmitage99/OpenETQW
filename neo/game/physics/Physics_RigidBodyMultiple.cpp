/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#include "sys/platform.h"

#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Player.h"

#include "physics/Physics_RigidBodyMultiple.h"

static const float RBM_GRAVITY_STOP_SPEED		= 20.0f;
static const float RBM_STOP_SPEED				= 0.0f;
static const float RBM_CONTACT_LCP_EPSILON		= 1e-8f;
static const float RBM_IMPULSE_WAKE_STRENGTH	= 15000.0f;
static const float RBM_CONTACT_EPSILON			= 1.0f;

sdRigidBodyMulti_Body::sdRigidBodyMulti_Body( void ) {
	clipModel = NULL;
	clipMask = 0;
	hasWater = false;
	volume = 0.0f;
	Init();
}

sdRigidBodyMulti_Body::~sdRigidBodyMulti_Body( void ) {
}

void sdRigidBodyMulti_Body::Init( void ) {
	centerOfMass.Zero();
	inertiaTensor.Identity();
	localOrigin.Zero();

	contactFriction.Set( 0.001f, 0.05f, 0.05f );
	buoyancy				= 1.0f;
	waterDrag				= 0.0f;
	mass					= 1.0f;
	inverseMass				= 1.0f;
	inverseInertiaTensor	= inertiaTensor.Inverse() * ( 1.0f / 6.0f );
}

void sdRigidBodyMulti_Body::SetClipModel( idClipModel *_clipModel, float density, int id, bool freeOld ) {
	if ( freeOld && clipModel != NULL && clipModel != _clipModel ) {
		delete clipModel;
	}
	clipModel = _clipModel;

	if ( clipModel != NULL ) {
		clipModel->SetId( id );

		clipModel->GetMassProperties( density, mass, centerOfMass, inertiaTensor );
		if ( mass < idMath::FLT_EPSILON || FLOAT_IS_NAN( mass ) ) {
			gameLocal.Warning( "sdRigidBodyMulti_Body::SetClipModel: invalid mass" );
			Init();
		}

		inverseMass = 1.0f / mass;
		inverseInertiaTensor = inertiaTensor.Inverse() * ( 1.0f / 6.0f );
	}
	SetupWaterPoints();
}

void sdRigidBodyMulti_Body::SetupWaterPoints( void ) {
	hasWater = false;
	volume = 0.0f;
	if ( clipModel == NULL || !clipModel->IsTraceModel() ) {
		return;
	}
	const idTraceModel &trm = *clipModel->GetTraceModel();
	idVec3 trmCenterOfMass;
	idMat3 trmInertiaTensor;
	trm.GetMassProperties( 1.0f, volume, trmCenterOfMass, trmInertiaTensor );
	if ( !trm.bounds.GetVolume() || !trm.isConvex ) {
		return;
	}

	idList<rbmWaterPoint_t> points;
	float startScale = 1.0f;
	while ( true ) {
		points.Clear();
		float numPerSide = idMath::Pow( RBM_MAX_WATER_POINTS * startScale, 1.0f / 3.0f );
		idVec3 spacing = ( trm.bounds[ 1 ] - trm.bounds[ 0 ] ) * ( 1.0f / numPerSide );
		for ( int i = 0; i < 3; i++ ) {
			if ( idMath::Fabs( spacing[ i ] ) < 0.00001f ) {
				return;
			}
		}

		for ( float x = trm.bounds[ 0 ].x; x < trm.bounds[ 1 ].x; x += spacing.x ) {
			for ( float y = trm.bounds[ 0 ].y; y < trm.bounds[ 1 ].y; y += spacing.y ) {
				for ( float z = trm.bounds[ 0 ].z; z < trm.bounds[ 1 ].z; z += spacing.z ) {
					idVec3 xyz( x, y, z );
					xyz += spacing * 0.5f;

					bool inside = true;
					for ( int i = 0; i < trm.numPolys; i++ ) {
						if ( ( trm.polys[ i ].normal * xyz ) > trm.polys[ i ].dist ) {
							inside = false;
							break;
						}
					}
					if ( !inside || points.Num() >= RBM_MAX_WATER_POINTS_POOL ) {
						continue;
					}
					rbmWaterPoint_t &point = points.Alloc();
					point.xyz = xyz;
					point.weight = 1.0f;
				}
			}
		}

		if ( points.Num() >= RBM_MAX_WATER_POINTS ) {
			break;
		}

		startScale *= 2.0f;
		if ( startScale > 16.0f ) {
			return;
		}
	}

	int count = points.Num();
	idList<float> squareWeights;
	squareWeights.SetNum( count );
	for ( int i = 0; i < count; i++ ) {
		points[ i ].weight /= count;
		squareWeights[ i ] = Square( points[ i ].weight );
	}

	while ( points.Num() > RBM_MAX_WATER_POINTS ) {
		int closePoint1 = -1;
		int closePoint2 = -1;
		float closeDist = idMath::INFINITY;
		for ( int i = 0; i < points.Num(); i++ ) {
			for ( int j = i + 1; j < points.Num(); j++ ) {
				float dist = ( points[ i ].xyz - points[ j ].xyz ).LengthSqr() * squareWeights[ i ] * squareWeights[ j ];
				if ( dist < closeDist ) {
					closeDist = dist;
					closePoint1 = i;
					closePoint2 = j;
				}
			}
		}

		points[ closePoint1 ].xyz = ( points[ closePoint1 ].xyz + points[ closePoint2 ].xyz ) * 0.5f;
		points[ closePoint1 ].weight += points[ closePoint2 ].weight;
		squareWeights[ closePoint1 ] = Square( points[ closePoint1 ].weight );
		points.RemoveIndex( closePoint2 );
		squareWeights.RemoveIndex( closePoint2 );
	}

	for ( int i = 0; i < RBM_MAX_WATER_POINTS; i++ ) {
		waterPoints[ i ] = points[ i ];
	}
	hasWater = true;
}

void sdRigidBodyMulti_Body::Link( idEntity *self, const rigidBodyPState_t &current ) {
	if ( clipModel == NULL ) {
		return;
	}
	idVec3 org = current.i.position + ( localOrigin * current.i.orientation );
	clipModel->Link( gameLocal.clip, self, clipModel->GetId(), org, current.i.orientation );
}

void sdRigidBodyMulti_Body::UnLink( void ) {
	if ( clipModel != NULL ) {
		clipModel->Unlink();
	}
}

void sdRigidBodyMulti_Body::SetMass( float _mass ) {
	assert( _mass > 0.0f );
	if ( _mass <= 0.0f ) {
		return;
	}
	inertiaTensor *= _mass / mass;
	inverseInertiaTensor = inertiaTensor.Inverse() * ( 1.0f / 6.0f );
	mass = _mass;
	inverseMass = 1.0f / mass;
}

CLASS_DECLARATION( idPhysics_Base, sdPhysics_RigidBodyMultiple )
END_CLASS

void sdPhysics_RigidBodyMultiple::Derivatives( const float t, const void *clientData, const float *state, float *derivatives ) {
	const sdPhysics_RigidBodyMultiple *p = reinterpret_cast< const sdPhysics_RigidBodyMultiple * >( clientData );
	const rigidBodyIState_t *s = reinterpret_cast< const rigidBodyIState_t * >( state );
	struct rigidBodyDerivatives_s {
		idVec3				linearVelocity;
		idMat3				angularMatrix;
		idVec3				force;
		idVec3				torque;
	} *d = ( struct rigidBodyDerivatives_s * ) derivatives;

	idMat3 inverseWorldInertiaTensor = s->orientation * p->mainInverseInertiaTensor * s->orientation.Transpose();
	idVec3 angularVelocity = inverseWorldInertiaTensor * s->angularMomentum;

	d->linearVelocity = p->mainInverseMass * s->linearMomentum;
	d->angularMatrix = SkewSymmetric( angularVelocity ) * s->orientation;
	float linearFriction = p->InWater() ? p->linearFrictionWater : p->linearFriction;
	float angularFriction = p->InWater() ? p->angularFrictionWater : p->angularFriction;

	d->force = -linearFriction * s->linearMomentum + p->current.externalForce;
	d->torque = -angularFriction * s->angularMomentum + p->current.externalTorque;
}

sdPhysics_RigidBodyMultiple::sdPhysics_RigidBodyMultiple( void ) {
	owner = NULL;

	bouncyness = 0.6f;
	linearFriction = 0.6f;
	angularFriction = 0.6f;
	linearFrictionWater = 0.0f;
	angularFrictionWater = 0.0f;
	waterRestThreshold = 1.0f;
	waterLevel = 0.0f;

	memset( &current, 0, sizeof( current ) );
	current.atRest = -1;
	current.lastTimeStep = MS2SEC( gameLocal.msec );
	current.localAxis.Identity();
	current.i.position.Zero();
	current.i.orientation.Identity();
	current.i.linearMomentum.Zero();
	current.i.angularMomentum.Zero();
	saved = current;
	next = current;

	localOrigin.Zero();
	localAxis.Identity();
	masterEntity = NULL;
	isOrientated = false;

	mainMass = 1.0f;
	mainInverseMass = 1.0f;
	mainCenterOfMass.Zero();
	mainInertiaTensor.Identity();
	mainInverseInertiaTensor.Identity();
	mainBounds.Zero();
	mainAbsBounds.Zero();
	totalBounds.Zero();

	comeToRest = true;
	atRest = false;
	restStartTime = -1;
	lastCollisionBody = -1;
	lastTime = 0;
	maxRepetitions = 2;
	activateEndTime = 0;
	gravityTimeStep = 0.0f;

	contactInfoExt.SetNum( RBM_MAX_CONTACTS );
	memset( contactInfoExt.Ptr(), 0, RBM_MAX_CONTACTS * sizeof( contactInfoExt_t ) );
	for ( int i = 0; i < RBM_MAX_CONTACTS; i++ ) {
		contactBodyId[ i ] = -1;
	}

	integrator = new idODE_Euler( sizeof( rigidBodyIState_t ) / sizeof( float ), Derivatives, this );
	lcp = idLCP::AllocSymmetric();
}

sdPhysics_RigidBodyMultiple::~sdPhysics_RigidBodyMultiple( void ) {
	for ( int i = 0; i < bodies.Num(); i++ ) {
		bodies[ i ].SetClipModel( NULL, 1.0f, i, true );
	}
	bodies.Clear();
	hurtZones.DeleteContents( true );
	delete integrator;
	delete lcp;
}

void sdPhysics_RigidBodyMultiple::CalculateMassProperties( void ) {
	int i;

	mainMass = 0.0f;
	idVec3 moments;
	moments.Zero();

	for ( i = 0; i < bodies.Num(); i++ ) {
		sdRigidBodyMulti_Body &body = bodies[ i ];
		if ( body.GetClipModel() == NULL ) {
			continue;
		}
		mainMass += body.GetMass();
		moments += ( body.GetCenterOfMass() + body.GetOffset() ) * body.GetMass();
	}

	if ( mainMass != 0.0f ) {
		mainInverseMass = 1.0f / mainMass;
		mainCenterOfMass = moments * mainInverseMass;
	} else {
		mainInverseMass = 0.0f;
		mainCenterOfMass.Zero();
	}

	mainInertiaTensor.Zero();
	for ( i = 0; i < bodies.Num(); i++ ) {
		sdRigidBodyMulti_Body &body = bodies[ i ];
		if ( body.GetClipModel() == NULL ) {
			continue;
		}
		idMat3 localInertiaTensor = body.GetInertiaTensor();
		const idVec3 bodyCenter = body.GetCenterOfMass() + body.GetOffset();
		localInertiaTensor.InertiaTranslateSelf( body.GetMass(), bodyCenter, mainCenterOfMass - bodyCenter );
		mainInertiaTensor += localInertiaTensor;
	}

	if ( bodies.Num() ) {
		mainInverseInertiaTensor = mainInertiaTensor.Inverse() * ( 1.0f / 6.0f );
	} else {
		mainInverseInertiaTensor.Zero();
	}

	mainBounds.Clear();
	totalBounds.Clear();
	for ( i = 0; i < bodies.Num(); i++ ) {
		idClipModel *clipModel = bodies[ i ].GetClipModel();
		if ( clipModel == NULL ) {
			continue;
		}
		idBounds bounds = clipModel->GetBounds();
		bounds.TranslateSelf( bodies[ i ].GetOffset() );
		totalBounds += bounds;
		if ( bodies[ i ].GetClipMask() ) {
			mainBounds += bounds;
		}
	}
	if ( mainBounds.IsCleared() ) {
		mainBounds.Zero();
	}
	if ( totalBounds.IsCleared() ) {
		totalBounds.Zero();
	}

	LinkBodies();
}

void sdPhysics_RigidBodyMultiple::LinkBodies( void ) {
	for ( int i = 0; i < bodies.Num(); i++ ) {
		bodies[ i ].Link( self, current );
	}
	mainAbsBounds.FromTransformedBounds( totalBounds, current.i.position, current.i.orientation );
}

void sdPhysics_RigidBodyMultiple::SetBodyOffset( int id, const idVec3 &offset ) {
	assert( id >= 0 && id < bodies.Num() );
	if ( id < 0 || id >= bodies.Num() ) {
		return;
	}
	bodies[ id ].SetOffset( offset );
	bodies[ id ].Link( self, current );
}

void sdPhysics_RigidBodyMultiple::SetContactFriction( int id, const idVec3 &friction ) {
	assert( id >= 0 && id < bodies.Num() );
	if ( id < 0 || id >= bodies.Num() ) {
		return;
	}
	bodies[ id ].SetContactFriction( friction );
}

void sdPhysics_RigidBodyMultiple::SetBodyBuoyancy( int id, float buoyancy ) {
	assert( id >= 0 && id < bodies.Num() );
	if ( id < 0 || id >= bodies.Num() ) {
		return;
	}
	bodies[ id ].SetBuoyancy( buoyancy );
}

void sdPhysics_RigidBodyMultiple::SetBodyWaterDrag( int id, float drag ) {
	assert( id >= 0 && id < bodies.Num() );
	if ( id < 0 || id >= bodies.Num() ) {
		return;
	}
	bodies[ id ].SetWaterDrag( drag );
}

void sdPhysics_RigidBodyMultiple::SetClipModel( idClipModel *model, float density, int id, bool freeOld ) {
	assert( self );
	assert( model );
	assert( model->IsTraceModel() );
	assert( density > 0.0f );
	assert( id >= 0 );
	if ( id < 0 ) {
		return;
	}

	if ( id + 1 > bodies.Num() ) {
		bodies.AssureSize( id + 1 );
	}

	sdRigidBodyMulti_Body &body = bodies[ id ];
	body.SetClipModel( model, density, id, freeOld );
	body.Link( self, current );

	current.i.linearMomentum.Zero();
	current.i.angularMomentum.Zero();
}

idClipModel *sdPhysics_RigidBodyMultiple::GetClipModel( int id ) const {
	if ( id < 0 || id >= bodies.Num() ) {
		return NULL;
	}
	return bodies[ id ].GetClipModel();
}

int sdPhysics_RigidBodyMultiple::GetNumClipModels( void ) const {
	return bodies.Num();
}

void sdPhysics_RigidBodyMultiple::SetMass( float mass, int id ) {
	if ( id < 0 || id >= bodies.Num() ) {
		return;
	}
	bodies[ id ].SetMass( mass );
}

float sdPhysics_RigidBodyMultiple::GetMass( int id ) const {
	if ( id < 0 || id >= bodies.Num() ) {
		return mainMass;
	}
	return bodies[ id ].GetMass();
}

void sdPhysics_RigidBodyMultiple::SetContents( int contents, int id ) {
	for ( int i = 0; i < bodies.Num(); i++ ) {
		if ( id >= 0 && i != id ) {
			continue;
		}
		idClipModel *clipModel = bodies[ i ].GetClipModel();
		if ( clipModel != NULL ) {
			clipModel->SetContents( contents );
		}
	}
}

int sdPhysics_RigidBodyMultiple::GetContents( int id ) const {
	int contents = 0;
	for ( int i = 0; i < bodies.Num(); i++ ) {
		if ( id >= 0 && i != id ) {
			continue;
		}
		const idClipModel *clipModel = bodies[ i ].GetClipModel();
		if ( clipModel != NULL ) {
			contents |= clipModel->GetContents();
		}
	}
	return contents;
}

void sdPhysics_RigidBodyMultiple::SetClipMask( int mask, int id ) {
	if ( id >= 0 && id < bodies.Num() ) {
		bodies[ id ].SetClipMask( mask );
	} else {
		for ( int i = 0; i < bodies.Num(); i++ ) {
			bodies[ i ].SetClipMask( mask );
		}
	}
	clipMask = GetClipMask( -1 );
}

int sdPhysics_RigidBodyMultiple::GetClipMask( int id ) const {
	if ( id >= 0 && id < bodies.Num() ) {
		return bodies[ id ].GetClipMask();
	}
	int mask = 0;
	for ( int i = 0; i < bodies.Num(); i++ ) {
		mask |= bodies[ i ].GetClipMask();
	}
	return mask;
}

const idBounds &sdPhysics_RigidBodyMultiple::GetBounds( int id ) const {
	if ( id >= 0 && id < bodies.Num() && bodies[ id ].GetClipModel() != NULL ) {
		return bodies[ id ].GetClipModel()->GetBounds();
	}
	return mainBounds;
}

const idBounds &sdPhysics_RigidBodyMultiple::GetAbsBounds( int id ) const {
	if ( id >= 0 && id < bodies.Num() && bodies[ id ].GetClipModel() != NULL ) {
		return bodies[ id ].GetClipModel()->GetAbsBounds();
	}
	return mainAbsBounds;
}

void sdPhysics_RigidBodyMultiple::SetFriction( float linear, float angular ) {
	if ( linear < 0.0f || linear > 1.0f || angular < 0.0f || angular > 1.0f ) {
		gameLocal.Warning( "sdPhysics_RigidBodyMultiple::SetFriction: friction out of range, linear = %.1f, angular = %.1f", linear, angular );
		return;
	}
	linearFriction = linear;
	angularFriction = angular;
}

void sdPhysics_RigidBodyMultiple::SetWaterFriction( float linear, float angular ) {
	if ( linear < 0.0f || linear > 1.0f || angular < 0.0f || angular > 1.0f ) {
		return;
	}
	linearFrictionWater = linear;
	angularFrictionWater = angular;
}

void sdPhysics_RigidBodyMultiple::SetBouncyness( float b ) {
	if ( b < 0.0f || b > 1.0f ) {
		return;
	}
	bouncyness = b;
}

void sdPhysics_RigidBodyMultiple::Integrate( float deltaTime ) {
	idVec3 position( current.i.position );
	current.i.position += mainCenterOfMass * current.i.orientation;

	current.i.orientation.TransposeSelf();

	rigidBodyPState_t &nextState = next;
	integrator->Evaluate( ( float * ) &current.i, ( float * ) &nextState.i, 0, deltaTime );
	nextState.i.orientation.OrthoNormalizeSelf();

	nextState.i.linearMomentum += deltaTime * gravityVector * mainMass;

	current.i.orientation.TransposeSelf();
	nextState.i.orientation.TransposeSelf();

	current.i.position = position;
	nextState.i.position -= mainCenterOfMass * nextState.i.orientation;

	nextState.atRest = current.atRest;
}

bool sdPhysics_RigidBodyMultiple::CheckForCollisions( trace_t &collision ) {
	collision.fraction = 1.0f;

	if ( current.i.position.Compare( next.i.position, idMath::FLT_EPSILON ) &&
		current.i.orientation.Compare( next.i.orientation, idMath::FLT_EPSILON ) ) {
		return false;
	}

	idMat3 axis;
	idRotation rotation;
	bool collided = false;
	int i;
	trace_t tr;

	for ( i = 0; i < bodies.Num(); i++ ) {
		sdRigidBodyMulti_Body &body = bodies[ i ];
		idClipModel *clipModel = body.GetClipModel();
		if ( body.GetClipMask() == 0 || clipModel == NULL ) {
			continue;
		}

		const idVec3 worldBodyOffset = body.GetOffset() * current.i.orientation;
		const idVec3 start = current.i.position + worldBodyOffset;
		const idVec3 end = next.i.position + worldBodyOffset;

		if ( gameLocal.clip.Translation( tr, start, end, clipModel, current.i.orientation, body.GetClipMask(), self ) ) {
			next.i.position = tr.endpos - worldBodyOffset;
			next.i.linearMomentum.Lerp( current.i.linearMomentum, next.i.linearMomentum, tr.fraction );
			next.i.angularMomentum = current.i.angularMomentum;
			collided = true;

			float oldFraction = collision.fraction;
			collision = tr;
			collision.fraction *= oldFraction;
			lastCollisionBody = i;
		}
	}

	for ( i = 0; i < bodies.Num(); i++ ) {
		sdRigidBodyMulti_Body &body = bodies[ i ];
		idClipModel *clipModel = body.GetClipModel();
		if ( body.GetClipMask() == 0 || clipModel == NULL ) {
			continue;
		}

		TransposeMultiply( current.i.orientation, next.i.orientation, axis );
		rotation = axis.ToRotation();
		if ( idMath::Fabs( rotation.GetAngle() ) < idMath::FLT_EPSILON ) {
			continue;
		}
		const idVec3 start = next.i.position + body.GetOffset() * current.i.orientation;
		rotation.SetOrigin( next.i.position );

		if ( gameLocal.clip.Rotation( tr, start, rotation, clipModel, current.i.orientation, body.GetClipMask(), self ) ) {
			next.i.orientation = tr.endAxis;
			next.i.linearMomentum = current.i.linearMomentum;
			next.i.angularMomentum = current.i.angularMomentum;
			collided = true;

			float oldFraction = collision.fraction;
			collision = tr;
			collision.fraction *= oldFraction;
			lastCollisionBody = i;
		}
	}

	return collided;
}

void sdPhysics_RigidBodyMultiple::AddHurtZone( const idBounds &bounds ) {
	hurtZones.Append( new idClipModel( idTraceModel( bounds ) ) );
}

void sdPhysics_RigidBodyMultiple::SetupVPushCollection( void ) {
	vpushModels.SetNum( 0, false );
	if ( self == NULL ) {
		return;
	}
	idBounds bounds = GetAbsBounds();
	for ( int i = 0; i < hurtZones.Num(); i++ ) {
		idBounds zoneBounds;
		zoneBounds.FromTransformedBounds( hurtZones[ i ]->GetBounds(), current.i.position, current.i.orientation );
		bounds.AddBounds( zoneBounds );
	}
	idVec3 move = next.i.position - current.i.position;
	bounds.AddPoint( bounds[ 0 ] + move );
	bounds.AddPoint( bounds[ 1 ] + move );
	bounds.ExpandSelf( 16.0f );
	idClipModel *list[ MAX_GENTITIES ];
	int num = gameLocal.clip.ClipModelsTouchingBounds( bounds, CONTENTS_BODY, list, MAX_GENTITIES );
	for ( int i = 0; i < num; i++ ) {
		idClipModel *model = list[ i ];
		idEntity *other = model->GetEntity();
		if ( other == NULL || other == self || !other->IsType( idPlayer::Type ) || model->GetId() != 0 ) {
			continue;
		}
		if ( !other->GetPhysics()->IsType( idPhysics_Player::Type ) || other->GetBindMaster() == self ) {
			continue;
		}
		vpushModels.Append( model );
	}
}

void sdPhysics_RigidBodyMultiple::EnableVPushCollection( bool enable ) {
	for ( int i = 0; i < vpushModels.Num(); i++ ) {
		if ( enable ) {
			vpushModels[ i ]->Enable();
		} else {
			vpushModels[ i ]->Disable();
		}
	}
}

bool sdPhysics_RigidBodyMultiple::CheckForPlayerCollisions( float timeDelta, trace_t &collision ) {
	if ( vpushModels.Num() == 0 ) {
		return false;
	}
	if ( current.i.position.Compare( next.i.position, idMath::FLT_EPSILON ) && current.i.orientation.Compare( next.i.orientation, idMath::FLT_EPSILON ) ) {
		return false;
	}

	bool squisher = self->IsSquisher();
	const idMat3 &orientation = current.i.orientation;
	idVec3 nextPosition = next.i.position;

	trace_t blockingTrace = collision;
	blockingTrace.fraction = 1.0f;

	idVec3 velocity = mainInverseMass * current.i.linearMomentum;
	idMat3 invIA = orientation.Transpose() * mainInverseInertiaTensor * orientation;
	idVec3 angVelocity = invIA * current.i.angularMomentum;
	idVec3 currentCoM = current.i.position + mainCenterOfMass * orientation;
	idVec3 comDelta = ( nextPosition + mainCenterOfMass * next.i.orientation ) - currentCoM;

	for ( int bodyIndex = 0; bodyIndex < bodies.Num(); bodyIndex++ ) {
		sdRigidBodyMulti_Body &body = bodies[ bodyIndex ];
		idClipModel *clipModel = body.GetClipModel();
		if ( clipModel == NULL || body.GetClipMask() == 0 ) {
			continue;
		}

		idVec3 start = current.i.position + body.GetOffset() * orientation;
		idVec3 end = nextPosition + body.GetOffset() * orientation;
		idVec3 delta = end - start;
		idVec3 direction = delta;
		float distance = direction.Normalize();

		for ( int otherIndex = 0; otherIndex < vpushModels.Num(); otherIndex++ ) {
			idClipModel *otherModel = vpushModels[ otherIndex ];
			idEntity *other = otherModel->GetEntity();
			idPlayer *player = static_cast< idPlayer * >( other );
			idPhysics_Player *playerPhysics = static_cast< idPhysics_Player * >( other->GetPhysics() );
			int result = idPhysics_Player::VPUSH_OK;

			bool noCollide = gameLocal.time - self->GetPlayerExitTime( other ) < 1000 || other->GetPhysics()->IsGroundEntity( self->entityNumber );

			trace_t tr;
			gameLocal.clip.TranslationModel( tr, start, end, clipModel, orientation, CONTENTS_BODY, otherModel->Handle(), otherModel->GetOrigin(), otherModel->GetAxis() );
			if ( tr.fraction < 1.0f ) {
				tr.c.entityNum = other->entityNumber;
				tr.c.id = 0;
				idVec3 radius = tr.c.point - ( currentCoM + comDelta * tr.fraction );
				idVec3 hitVelocity = velocity + angVelocity.Cross( radius );

				if ( !noCollide ) {
					self->Collide( tr, hitVelocity );
				}

				if ( tr.fraction > 0.0f ) {
					float fractionLeft = 1.0f - tr.fraction;
					idVec3 remainingDelta = ( fractionLeft * ( distance + 1.0f ) ) * direction;
					result = playerPhysics->VehiclePush( false, timeDelta * fractionLeft, remainingDelta, clipModel, 0 );
				} else {
					idVec3 remainingDelta = delta;
					result = playerPhysics->VehiclePush( true, timeDelta, remainingDelta, clipModel, 0 );
				}
			}

			if ( result != idPhysics_Player::VPUSH_OK ) {
				if ( squisher && other->fl.takedamage && !player->godmode ) {
					self->CollideFatal( other );
				} else {
					float trueFraction = tr.fraction * blockingTrace.fraction;
					blockingTrace = tr;
					blockingTrace.fraction = trueFraction;
					nextPosition = tr.endpos - body.GetOffset() * orientation;

					end = nextPosition + body.GetOffset() * orientation;
					delta = end - start;
					direction = delta;
					distance = direction.Normalize();
				}
			}
		}
	}

	for ( int bodyIndex = 0; bodyIndex < bodies.Num(); bodyIndex++ ) {
		sdRigidBodyMulti_Body &body = bodies[ bodyIndex ];
		idClipModel *clipModel = body.GetClipModel();
		if ( clipModel == NULL || body.GetClipMask() == 0 ) {
			continue;
		}
		for ( int otherIndex = 0; otherIndex < vpushModels.Num(); otherIndex++ ) {
			idClipModel *otherModel = vpushModels[ otherIndex ];
			idEntity *other = otherModel->GetEntity();
			if ( !gameLocal.clip.ContentsModel( clipModel->GetOrigin(), clipModel, orientation, -1, otherModel->Handle(), otherModel->GetOrigin(), otherModel->GetAxis() ) ) {
				continue;
			}
			idPlayer *player = static_cast< idPlayer * >( other );
			idPhysics_Player *playerPhysics = static_cast< idPhysics_Player * >( other->GetPhysics() );
			idVec3 radius = otherModel->GetOrigin() - currentCoM;
			idVec3 remainingDelta = ( velocity + angVelocity.Cross( radius ) ) * timeDelta;
			int result = playerPhysics->VehiclePush( true, timeDelta, remainingDelta, clipModel, 0 );
			if ( gameLocal.clip.ContentsModel( clipModel->GetOrigin(), clipModel, orientation, -1, otherModel->Handle(), otherModel->GetOrigin(), otherModel->GetAxis() ) ) {
				result = idPhysics_Player::VPUSH_BLOCKED;
			}
			if ( result != idPhysics_Player::VPUSH_OK && squisher && other->fl.takedamage && !player->godmode ) {
				self->CollideFatal( other );
			}
		}
	}

	for ( int i = 0; i < hurtZones.Num(); i++ ) {
		idClipModel *zone = hurtZones[ i ];
		for ( int j = 0; j < vpushModels.Num(); j++ ) {
			idClipModel *otherModel = vpushModels[ j ];
			idEntity *other = otherModel->GetEntity();
			trace_t tr;
			gameLocal.clip.TranslationModel( tr, current.i.position, nextPosition, zone, orientation, CONTENTS_BODY, otherModel->Handle(), otherModel->GetOrigin(), otherModel->GetAxis() );
			if ( tr.fraction < 1.0f && gameLocal.time - self->GetPlayerExitTime( other ) >= 1000 && !other->GetPhysics()->IsGroundEntity( self->entityNumber ) ) {
				tr.c.entityNum = other->entityNumber;
				tr.c.id = 0;
				idVec3 radius = tr.c.point - ( currentCoM + comDelta * tr.fraction );
				self->Collide( tr, velocity + angVelocity.Cross( radius ) );
			}
			if ( squisher && other->fl.takedamage && !static_cast< idPlayer * >( other )->godmode
				&& gameLocal.clip.ContentsModel( current.i.position, zone, orientation, -1, otherModel->Handle(), otherModel->GetOrigin(), otherModel->GetAxis() ) ) {
				self->CollideFatal( other );
			}
		}
	}

	if ( blockingTrace.fraction < 1.0f ) {
		float trueFraction = blockingTrace.fraction * collision.fraction;
		collision = blockingTrace;
		collision.fraction = trueFraction;
		next.i.position = nextPosition;
		next.i.orientation = current.i.orientation;
		next.i.linearMomentum = current.i.linearMomentum;
		next.i.angularMomentum = current.i.angularMomentum;
		return true;
	}
	return false;
}

bool sdPhysics_RigidBodyMultiple::CollisionImpulse( const trace_t &collision, idVec3 &impulse ) {
	impulse.Zero();

	idEntity *ent = gameLocal.entities[ collision.c.entityNum ];
	if ( ent == NULL ) {
		return false;
	}

	impactInfo_t info;
	ent->GetImpactInfo( self, collision.c.id, collision.c.point, &info );

	float	e		= bouncyness;
	idVec3	normal	= collision.c.normal;

	idVec3	v1A		= mainInverseMass * current.i.linearMomentum;
	idMat3	invIA	= current.i.orientation.Transpose() * mainInverseInertiaTensor * current.i.orientation;
	idVec3	w1A		= invIA * current.i.angularMomentum;
	idVec3	rAP		= collision.c.point - ( current.i.position + mainCenterOfMass * current.i.orientation );
	v1A = v1A + w1A.Cross( rAP );

	float	normalVel	= v1A * normal;

	idMat3	invIB	= info.invInertiaTensor;
	idVec3	rBP		= info.position;
	idVec3	v1B		= info.velocity;
	idVec3	v1AB	= v1A - v1B;

	float j = RBM_STOP_SPEED;
	if ( normalVel > -RBM_STOP_SPEED ) {
		j = -normalVel;
	} else {
		float	vNorm			= v1AB * normal;
		float	invMassSum		= mainInverseMass + info.invMass;
		idVec3	radiusFactorA	= ( invIA * rAP.Cross( normal ) ).Cross( rAP );
		idVec3	radiusFactorB	= ( invIB * rBP.Cross( normal ) ).Cross( rBP );
		float	radiusFactors	= ( radiusFactorA + radiusFactorB ) * normal;
		float	numerator		= -( 1.0f + e ) * vNorm;
		float	denominator		= invMassSum + radiusFactors;

		j = numerator / denominator;
		if ( j < -normalVel ) {
			j = -normalVel;
		}
	}

	impulse = j * normal;

	current.i.linearMomentum += impulse;
	current.i.angularMomentum += rAP.Cross( impulse );

	if ( collision.fraction < 0.0001f ) {
		float normalMomentum = current.i.linearMomentum * normal;
		if ( normalMomentum < 0.0f ) {
			current.i.linearMomentum -= 0.75f * normalMomentum * normal;
		}
		current.i.angularMomentum *= 0.5f;
	}

	return self->Collide( collision, v1A );
}

bool sdPhysics_RigidBodyMultiple::SolveLCPConstraints( constraintInfo_t *constraints, int numConstraints, float deltaTime ) const {
	idMatX jmk;
	idVecX rhs, lm, lo, hi;
	int *boxIndex;
	int i, n;

	assert( constraints && numConstraints );

	const int numColumns = ( numConstraints + 3 ) & ~3;
	jmk.SetData( numConstraints, numColumns, MATX_ALLOCA( numConstraints * numColumns ) );

	const idMat3 inverseWorldInertiaTensor = current.i.orientation.Transpose() * mainInverseInertiaTensor * current.i.orientation;

	for ( i = 0; i < numConstraints; i++ ) {
		const constraintInfo_t &constraint = constraints[ i ];

		idVec3 tl = mainInverseMass * constraint.j.SubVec3( 0 );
		idVec3 ta = inverseWorldInertiaTensor * constraint.j.SubVec3( 1 );

		float *dstPtr = jmk[ i ];
		for ( n = 0; n < numConstraints; n++ ) {
			const constraintInfo_t &otherConstraint = constraints[ n ];
			dstPtr[ n ] = ( tl * otherConstraint.j.SubVec3( 0 ) ) + ( ta * otherConstraint.j.SubVec3( 1 ) );
		}
		for ( ; n < numColumns; n++ ) {
			dstPtr[ n ] = 0.0f;
		}
	}

	const float invDelta = 1.0f / deltaTime;

	idVec6 acc;
	acc.SubVec3( 0 ) = mainInverseMass * current.i.linearMomentum * invDelta;
	acc.SubVec3( 1 ) = ( inverseWorldInertiaTensor * current.i.angularMomentum ) * invDelta;

	rhs.SetData( numConstraints, VECX_ALLOCA( numConstraints ) );
	lo.SetData( numConstraints, VECX_ALLOCA( numConstraints ) );
	hi.SetData( numConstraints, VECX_ALLOCA( numConstraints ) );
	lm.SetData( numConstraints, VECX_ALLOCA( numConstraints ) );
	boxIndex = ( int * ) _alloca16( numConstraints * sizeof( int ) );

	const float *ptr = acc.ToFloatPtr();
	for ( i = 0; i < numConstraints; i++ ) {
		const constraintInfo_t &constraint = constraints[ i ];
		const float *j1 = constraint.j.ToFloatPtr();

		rhs[ i ] = j1[ 0 ] * ptr[ 0 ] + j1[ 1 ] * ptr[ 1 ] + j1[ 2 ] * ptr[ 2 ] + j1[ 3 ] * ptr[ 3 ] + j1[ 4 ] * ptr[ 4 ] + j1[ 5 ] * ptr[ 5 ];
		rhs[ i ] += constraint.c * invDelta;
		rhs[ i ] = -rhs[ i ];

		lo[ i ] = constraint.lo;
		hi[ i ] = constraint.hi;
		boxIndex[ i ] = constraint.boxIndex;

		jmk[ i ][ i ] += constraint.error * invDelta;
	}

	if ( !lcp->Solve( jmk, lm, rhs, lo, hi, boxIndex ) ) {
		return false;
	}

	for ( i = 0; i < numConstraints; i++ ) {
		constraints[ i ].lm = lm[ i ];
	}

	return true;
}

void sdPhysics_RigidBodyMultiple::ContactFriction( float deltaTime, bool addCustomConstraints ) {
	constraintInfo_t constraintInfo[ RBM_MAX_CONSTRAINTS ];
	int numConstraints = 0;
	int i, j;

	const idVec3 massCenter = current.i.position + ( mainCenterOfMass * current.i.orientation );

	for ( i = 0; i < contacts.Num() && numConstraints + 5 <= RBM_MAX_CONSTRAINTS; i++ ) {
		const int startIndex = numConstraints;
		const contactInfo_t &contact = contacts[ i ];
		const contactInfoExt_t &contactExt = contactInfoExt[ i ];
		const int bodyId = contactBodyId[ i ];

		const idVec3 r = contact.point - massCenter;

		constraintInfo_t &info = constraintInfo[ numConstraints++ ];
		info.j.SubVec3( 0 )	= contact.normal;
		info.j.SubVec3( 1 )	= r.Cross( contact.normal );
		info.boxIndex		= -1;
		info.lo				= 0.0f;
		info.error			= RBM_CONTACT_LCP_EPSILON;
		info.pos			= contact.point;
		info.lm				= 0.0f;
		if ( bodyId >= 0 ) {
			info.hi			= idMath::INFINITY;
			info.c			= 0.0f;
		} else {
			info.hi			= contactExt.contactForceMax;
			info.c			= contactExt.contactForceVelocity;
		}

		idMat3 axes;
		const idVec3 *strengths;
		if ( bodyId >= 0 ) {
			axes = current.i.orientation;
			strengths = &bodies[ bodyId ].GetContactFriction();
		} else {
			axes = contactExt.frictionAxes * current.i.orientation;
			strengths = &contactExt.contactFriction;
		}
		for ( j = 0; j < 3; j++ ) {
			const float strength = ( *strengths )[ j ];
			if ( strength > 0.0f ) {
				const idVec3 &dir1 = axes[ j ];
				constraintInfo_t &otherInfo = constraintInfo[ numConstraints++ ];
				otherInfo.hi				= strength;
				otherInfo.lo				= -strength;
				otherInfo.j.SubVec3( 0 )	= dir1;
				otherInfo.j.SubVec3( 1 )	= r.Cross( dir1 );
				otherInfo.error				= RBM_CONTACT_LCP_EPSILON;
				otherInfo.boxIndex			= startIndex;
				otherInfo.c					= 0.0f;
				otherInfo.lm				= 0.0f;
				otherInfo.pos				= contact.point;
			}
		}

		if ( bodyId < 0 && contactExt.motorForce != 0.0f ) {
			idVec3 dir1 = contactExt.frictionAxes[ 0 ] * current.i.orientation;
			dir1 = dir1 - ( ( dir1 * contact.normal ) * contact.normal );
			dir1.Normalize();
			const float strength = contactExt.motorForce;
			if ( strength > 0.0f ) {
				constraintInfo_t &otherInfo = constraintInfo[ numConstraints++ ];
				otherInfo.hi				= strength;
				otherInfo.lo				= -strength;
				otherInfo.j.SubVec3( 0 )	= -dir1;
				otherInfo.j.SubVec3( 1 )	= r.Cross( -dir1 );
				otherInfo.error				= RBM_CONTACT_LCP_EPSILON;
				otherInfo.boxIndex			= -1;
				otherInfo.c					= contactExt.motorSpeed;
				otherInfo.lm				= 0.0f;
				otherInfo.pos				= contact.point;
			}
		}
	}

	if ( addCustomConstraints && owner != NULL && numConstraints < RBM_MAX_CONSTRAINTS ) {
		numConstraints += owner->AddCustomConstraints( &constraintInfo[ numConstraints ], RBM_MAX_CONSTRAINTS - numConstraints );
	}

	if ( numConstraints == 0 ) {
		return;
	}

	if ( !SolveLCPConstraints( constraintInfo, numConstraints, deltaTime ) ) {
		return;
	}

	for ( i = 0; i < numConstraints; i++ ) {
		const constraintInfo_t &constraint = constraintInfo[ i ];
		current.i.linearMomentum += constraint.j.SubVec3( 0 ) * constraint.lm * deltaTime;
		current.i.angularMomentum += constraint.j.SubVec3( 1 ) * constraint.lm * deltaTime;
	}
}

bool sdPhysics_RigidBodyMultiple::TestIfAtRest( void ) const {
	if ( gameLocal.time < activateEndTime ) {
		return false;
	}

	if ( current.atRest >= 0 ) {
		return true;
	}

	idVec3 normal, point;
	idFixedWinding contactWinding;
	int i;

	bool inWater = waterLevel > waterRestThreshold;
	bool needsGroundToRest = owner == NULL || owner->RestNeedsGround();

	if ( !inWater && needsGroundToRest ) {
		if ( contacts.Num() < 3 ) {
			return false;
		}

		normal.Zero();
		for ( i = 0; i < contacts.Num(); i++ ) {
			normal += contacts[ i ].normal;
		}
		normal.Normalize();

		if ( ( normal * gravityNormal ) > -0.7f ) {
			return false;
		}
	}

	idVec3 v = GetLinearVelocity();
	float gv = v * gravityNormal;
	v -= gv * gravityNormal;

	float gs = ( gravityVector * gravityNormal ) * gravityTimeStep;
	gv -= gs;

	if ( gv > 2.0f * RBM_GRAVITY_STOP_SPEED || gv < -2.0f * RBM_GRAVITY_STOP_SPEED ) {
		return false;
	}

	float speed = v.Length();
	if ( speed > 2.0f ) {
		return false;
	}

	float avs = GetAngularVelocity().Length();
	if ( avs > 0.25f ) {
		return false;
	}

	speed = speed + avs;
	bool moving = speed > Square( 0.1f );

	contactWinding.Clear();
	for ( i = 0; i < contacts.Num(); i++ ) {
		if ( contactBodyId[ i ] < 0 ) {
			const contactInfoExt_t &ext = contactInfoExt[ i ];
			if ( ( moving && !ext.rested ) || ( ext.motorForce != 0.0f && ext.motorSpeed != 0.0f ) ) {
				return false;
			}
		}

		point = contacts[ i ].point - ( contacts[ i ].point * gravityNormal ) * gravityNormal;
		contactWinding.AddToConvexHull( point, gravityNormal );
	}

	if ( !inWater && needsGroundToRest ) {
		if ( contactWinding.GetNumPoints() < 3 ) {
			return false;
		}

		point = current.i.position + ( mainCenterOfMass * current.i.orientation );
		point -= ( point * gravityNormal ) * gravityNormal;

		if ( !contactWinding.PointInside( gravityNormal, point, 0 ) ) {
			return false;
		}
	}

	if ( current.externalForce.LengthSqr() > Square( 10000.0f ) ) {
		return false;
	}

	return true;
}

void sdPhysics_RigidBodyMultiple::Rest( int time ) {
	current.atRest = time;
	current.i.linearMomentum.Zero();
	current.i.angularMomentum.Zero();
	atRest = true;
	restStartTime = time;
	if ( owner != NULL ) {
		owner->OnPhysicsRested();
	}
}

void sdPhysics_RigidBodyMultiple::PutToRest( void ) {
	Rest( gameLocal.time );
}

void sdPhysics_RigidBodyMultiple::Activate( void ) {
	if ( !IsAtRest() ) {
		return;
	}
	current.atRest = -1;
	atRest = false;
	restStartTime = -1;
	activateEndTime = gameLocal.time + SEC2MS( 2.0f );
	if ( self != NULL ) {
		self->BecomeActive( TH_PHYSICS );
	}
}

bool sdPhysics_RigidBodyMultiple::IsAtRest( void ) const {
	return current.atRest >= 0;
}

int sdPhysics_RigidBodyMultiple::GetRestStartTime( void ) const {
	return current.atRest;
}

int sdPhysics_RigidBodyMultiple::AddBodyContacts( int bodyId, int count, const idVec3 &moveDir ) {
	const sdRigidBodyMulti_Body &body = bodies[ bodyId ];
	const idClipModel *clipModel = body.GetClipModel();
	const int start = count;

	idVec3 dirs[ 6 ];
	int numDirs = 0;
	if ( gravityVector.LengthSqr() > 0.0f ) {
		dirs[ numDirs++ ] = gravityNormal;
	}
	if ( moveDir.LengthSqr() > 0.5f && ( numDirs == 0 || moveDir * dirs[ 0 ] < 0.99f ) ) {
		dirs[ numDirs++ ] = moveDir;
	}
	const idMat3 &bodyAxis = clipModel->GetAxis();
	const idVec3 sideDirs[ 4 ] = { bodyAxis[ 0 ], -bodyAxis[ 0 ], bodyAxis[ 1 ], -bodyAxis[ 1 ] };
	for ( int k = 0; k < 4; k++ ) {
		int m;
		for ( m = 0; m < numDirs; m++ ) {
			if ( sideDirs[ k ] * dirs[ m ] > 0.99f ) {
				break;
			}
		}
		if ( m == numDirs ) {
			dirs[ numDirs++ ] = sideDirs[ k ];
		}
	}

	for ( int d = 0; d < numDirs && count < RBM_MAX_CONTACTS; d++ ) {
		idVec6 dir;
		dir.SubVec3( 0 ) = dirs[ d ];
		dir.SubVec3( 1 ).Zero();

		const int first = count;
		int num = gameLocal.clip.Contacts( &contacts[ count ], RBM_MAX_CONTACTS - count, clipModel->GetOrigin(), dir,
											RBM_CONTACT_EPSILON, clipModel, clipModel->GetAxis(), body.GetClipMask(), self );
		for ( int k = first; k < first + num; k++ ) {
			idEntity *other = gameLocal.entities[ contacts[ k ].entityNum ];
			if ( other != NULL && other->IsType( idPlayer::Type ) && other->GetBindMaster() != self ) {
				continue;
			}
			bool duplicate = false;
			for ( int m = start; m < first; m++ ) {
				if ( ( contacts[ m ].point - contacts[ k ].point ).LengthSqr() < Square( 0.1f ) &&
					contacts[ m ].normal * contacts[ k ].normal > 0.99f ) {
					duplicate = true;
					break;
				}
			}
			if ( duplicate ) {
				continue;
			}
			contacts[ count ] = contacts[ k ];
			contactBodyId[ count ] = bodyId;
			count++;
		}
	}

	return count - start;
}

bool sdPhysics_RigidBodyMultiple::EvaluateContactsInternal( bool addOwnerContacts ) {
	ClearContacts();

	contacts.SetNum( RBM_MAX_CONTACTS, false );

	idVec3 moveDir = current.i.linearMomentum + current.lastTimeStep * gravityVector * mainMass;
	moveDir.Normalize();

	int count = 0;
	for ( int i = 0; i < bodies.Num() && count < RBM_MAX_CONTACTS; i++ ) {
		const sdRigidBodyMulti_Body &body = bodies[ i ];
		if ( body.GetClipModel() == NULL || body.GetClipMask() == 0 ) {
			continue;
		}
		count += AddBodyContacts( i, count, moveDir );
	}

	if ( gravityVector.LengthSqr() > 0.0f && count < RBM_MAX_CONTACTS && addOwnerContacts && owner != NULL ) {
		int num = owner->EvaluateOwnerContacts( &contacts[ count ], &contactInfoExt[ count ], RBM_MAX_CONTACTS - count );
		num = idMath::ClampInt( 0, RBM_MAX_CONTACTS - count, num );
		for ( int i = count; i < count + num; i++ ) {
			contactBodyId[ i ] = -1;
		}
		count += num;
	}

	contacts.SetNum( count, false );

	AddContactEntitiesForContacts();

	return contacts.Num() != 0;
}

void sdPhysics_RigidBodyMultiple::SetMaster( idEntity *master, const bool orientated ) {
	if ( gameLocal.isClient ) {
		return;
	}
	if ( master != NULL ) {
		if ( masterEntity == NULL ) {
			idVec3 masterOrigin;
			idMat3 masterAxis;
			self->GetMasterPosition( masterOrigin, masterAxis );
			localOrigin = ( current.i.position - masterOrigin ) * masterAxis.Transpose();
			localAxis = orientated ? current.i.orientation * masterAxis.Transpose() : current.i.orientation;
			masterEntity = master;
			isOrientated = orientated;
			ClearContacts();
		}
	} else {
		localOrigin.Zero();
		localAxis.Identity();
		if ( masterEntity != NULL ) {
			masterEntity = NULL;
			Activate();
		}
	}
}

bool sdPhysics_RigidBodyMultiple::EvaluateContacts( void ) {
	return EvaluateContactsInternal( true );
}

bool sdPhysics_RigidBodyMultiple::Evaluate( int timeStepMSec, int endTimeMSec ) {
	trace_t collision;
	idVec3 impulse;

	lastTime = endTimeMSec;

	current.i.angularMomentum.FixDenormals();
	current.i.linearMomentum.FixDenormals();
	current.i.orientation.FixDenormals();
	current.i.position.FixDenormals();

	if ( masterEntity != NULL ) {
		if ( timeStepMSec <= 0 ) {
			return true;
		}
		float masterTimeStep = MS2SEC( timeStepMSec );
		idVec3 masterOrigin;
		idMat3 masterAxis;
		idVec3 oldOrigin = current.i.position;
		idMat3 oldAxis = current.i.orientation;
		self->GetMasterPosition( masterOrigin, masterAxis );
		current.i.position = masterOrigin + localOrigin * masterAxis;
		current.i.orientation = isOrientated ? localAxis * masterAxis : localAxis;
		LinkBodies();
		current.i.linearMomentum = mainMass * ( ( current.i.position - oldOrigin ) / masterTimeStep );
		current.i.angularMomentum = mainInertiaTensor * ( ( current.i.orientation * oldAxis.Transpose() ).ToAngularVelocity() / masterTimeStep );
		current.externalForce.Zero();
		current.externalTorque.Zero();
		return true;
	}

	float timeStep = MS2SEC( timeStepMSec );
	float timeStepUsed = timeStep;
	const float minTimeStep = MS2SEC( 1 );
	int count = 0;
	bool moved = false;

	memset( &collision, 0, sizeof( collision ) );
	collision.fraction = 1.0f;

	gravityTimeStep = timeStep;
	const idVec3 gravityMomentum = mainMass * gravityVector * timeStep;
	current.i.linearMomentum += gravityMomentum;

	const idClipModel *water = NULL;
	do {
		bool collided = false;
		bool cameToRest = false;

		current.lastTimeStep = timeStep;

		if ( current.atRest >= 0 || timeStep <= 0.0f ) {
			if ( owner != NULL && current.atRest >= 0 ) {
				owner->OnPhysicsRested();
			}
			current.i.linearMomentum -= gravityMomentum;
			return moved;
		}

		const idClipModel *possWater = CheckWater();
		if ( possWater != NULL ) {
			water = possWater;
		}

		EvaluateContactsInternal( count == 0 );

		if ( comeToRest && TestIfAtRest() ) {
			Rest( gameLocal.time );
			cameToRest = true;
		} else {
			ContactFriction( timeStep, count == 0 );
		}

		if ( current.atRest < 0 ) {
			ActivateContactEntities();
		}

		if ( !cameToRest ) {
			Integrate( timeStep );

			SetupVPushCollection();
			EnableVPushCollection( false );
			collided = CheckForCollisions( collision );
			EnableVPushCollection( true );
			if ( collision.fraction > 0.0f ) {
				collided |= CheckForPlayerCollisions( collision.fraction * timeStep, collision );
			}
			timeStepUsed = collision.fraction * timeStep;

			current = next;

			if ( collided ) {
				if ( CollisionImpulse( collision, impulse ) ) {
					current.atRest = gameLocal.time;
				}
			}
			moved = true;
		}

		LinkBodies();

		current.externalForce.Zero();
		current.externalTorque.Zero();

		if ( current.atRest < 0 ) {
			ActivateContactEntities();
		}

		if ( collided ) {
			idEntity *ent = gameLocal.entities[ collision.c.entityNum ];
			if ( ent != NULL && ( !cameToRest || !ent->IsAtRest() ) && ent->GetPhysics()->IsPushable() ) {
				ent->ApplyImpulse( self, collision.c.id, collision.c.point, -impulse );
			}
		}

		current.lastTimeStep = timeStep;

		if ( IsOutsideWorld() ) {
			gameLocal.Warning( "rigid body multiple moved outside world bounds for entity '%s' type '%s' at (%s)",
				self->name.c_str(), self->GetType()->classname, current.i.position.ToString( 0 ) );
			Rest( gameLocal.time );
		}

		timeStep -= timeStepUsed;
		count++;
	} while ( count < maxRepetitions && timeStep >= minTimeStep );

	current.i.linearMomentum -= gravityMomentum;

	if ( water != NULL && owner != NULL ) {
		owner->CheckWater( water );
	}

	return true;
}

const idClipModel *sdPhysics_RigidBodyMultiple::CheckWater( void ) {
	waterLevel = 0.0f;

	idBounds absBounds;
	absBounds.FromTransformedBounds( totalBounds, current.i.position, current.i.orientation );

	idClipModel *clipModel;
	int count = gameLocal.clip.ClipModelsTouchingBounds( absBounds, CONTENTS_WATER, &clipModel, 1 );
	if ( !count ) {
		return NULL;
	}
	if ( clipModel->IsTraceModel() || clipModel->GetEntity() == NULL ) {
		return NULL;
	}

	idVec3 waterCurrent = clipModel->GetEntity()->spawnArgs.GetVector( "current" );
	const idBounds &modelBounds = clipModel->GetBounds();

	float waterVolume = 0.0f;
	float totalVolume = 0.0f;
	idVec3 comWorld = mainCenterOfMass * current.i.orientation + current.i.position;

	for ( int j = 0; j < bodies.Num(); j++ ) {
		const sdRigidBodyMulti_Body &body = bodies[ j ];
		bool doBuoyancy = body.GetBuoyancy() > 0.0f;
		bool doDrag = body.GetWaterDrag() > 0.0f;
		if ( !doBuoyancy && !doDrag ) {
			continue;
		}

		const idClipModel *bodyClip = body.GetClipModel();
		if ( bodyClip == NULL || !body.HasWaterPoints() ) {
			continue;
		}
		const rbmWaterPoint_t *waterPoints = body.GetWaterPoints();
		float volume = body.GetVolume();
		totalVolume += volume;

		const idMat3 transpose = bodyClip->GetAxis().Transpose();
		const idVec3 localAngularVelocity = GetAngularVelocity() * transpose;
		const idVec3 localLinearVelocity = GetLinearVelocity() * transpose;
		const idVec3 localGravity = gravityNormal * transpose;
		const idVec3 localCenterOfMass = ( comWorld - bodyClip->GetOrigin() ) * transpose;

		float bodyDrag = body.GetWaterDrag();
		float height = clipModel->GetOrigin().z - bodyClip->GetOrigin().z + modelBounds[ 1 ].z;
		idPlane plane( transpose[ 2 ], height );

		for ( int i = 0; i < RBM_MAX_WATER_POINTS; i++ ) {
			idVec3 org = bodyClip->GetOrigin() + ( bodyClip->GetAxis() * waterPoints[ i ].xyz );
			int contents = gameLocal.clip.ContentsModel( org, NULL, mat3_identity, CONTENTS_WATER, clipModel->Handle(), clipModel->GetOrigin(), clipModel->GetAxis() );
			if ( !( contents & CONTENTS_WATER ) ) {
				continue;
			}

			float scratch = waterPoints[ i ].weight * volume;
			float velocityScratch = 0.0f;
			if ( doDrag ) {
				velocityScratch = localGravity * ( localAngularVelocity.Cross( waterPoints[ i ].xyz - localCenterOfMass ) + localLinearVelocity );
				if ( velocityScratch == 0.0f ) {
					continue;
				}
			}

			idVec3 mainSpaceOrg = org - comWorld;

			if ( doBuoyancy ) {
				scratch *= Min( -plane.Distance( waterPoints[ i ].xyz ) / 16.0f, 1.0f );

				idVec3 impulse = scratch * ( ( -gravityNormal * body.GetBuoyancy() ) + ( waterCurrent * mainInverseMass ) );

				current.i.linearMomentum += impulse;
				current.i.angularMomentum += mainSpaceOrg.Cross( impulse );

				waterVolume += scratch;
			}

			if ( doDrag ) {
				float drag = -waterPoints[ i ].weight * velocityScratch;
				idVec3 impulse = bodyDrag * drag * gravityNormal * mainMass;

				current.i.linearMomentum += impulse;
				current.i.angularMomentum += mainSpaceOrg.Cross( impulse );
			}
		}
	}

	if ( totalVolume > idMath::FLT_EPSILON ) {
		waterLevel = waterVolume / totalVolume;
	}

	return clipModel;
}

void sdPhysics_RigidBodyMultiple::UpdateTime( int endTimeMSec ) {
	lastTime = endTimeMSec;
}

void sdPhysics_RigidBodyMultiple::GetImpactInfo( const int id, const idVec3 &point, impactInfo_t *info ) const {
	idMat3 inverseWorldInertiaTensor = current.i.orientation.Transpose() * mainInverseInertiaTensor * current.i.orientation;
	idVec3 linearVelocity = mainInverseMass * current.i.linearMomentum;
	idVec3 angularVelocity = inverseWorldInertiaTensor * current.i.angularMomentum;

	info->invMass = mainInverseMass;
	info->invInertiaTensor = inverseWorldInertiaTensor;
	info->position = point - ( current.i.position + mainCenterOfMass * current.i.orientation );
	info->velocity = linearVelocity + angularVelocity.Cross( info->position );
}

void sdPhysics_RigidBodyMultiple::ApplyImpulse( const int id, const idVec3 &point, const idVec3 &impulse ) {
	if ( IsAtRest() ) {
		if ( impulse.LengthFast() < RBM_IMPULSE_WAKE_STRENGTH ) {
			return;
		}
	}
	current.i.linearMomentum += impulse;
	current.i.angularMomentum += ( point - ( current.i.position + mainCenterOfMass * current.i.orientation ) ).Cross( impulse );
	Activate();
}

void sdPhysics_RigidBodyMultiple::AddForce( const int id, const idVec3 &point, const idVec3 &force ) {
	current.externalForce += force;
	idVec3 comWorld = current.i.position + ( mainCenterOfMass * current.i.orientation );
	current.externalTorque += ( point - comWorld ).Cross( force );
	Activate();
}

void sdPhysics_RigidBodyMultiple::AddTorque( const idVec3 &torque ) {
	current.externalTorque += torque;
	Activate();
}

void sdPhysics_RigidBodyMultiple::SaveState( void ) {
	saved = current;
}

void sdPhysics_RigidBodyMultiple::RestoreState( void ) {
	current = saved;
	LinkBodies();
	EvaluateContactsInternal( true );
}

void sdPhysics_RigidBodyMultiple::SetOrigin( const idVec3 &newOrigin, int id ) {
	if ( masterEntity != NULL ) {
		idVec3 masterOrigin;
		idMat3 masterAxis;
		self->GetMasterPosition( masterOrigin, masterAxis );
		current.i.position = masterOrigin + newOrigin * masterAxis;
		localOrigin = newOrigin;
	} else {
		current.i.position = newOrigin;
	}
	LinkBodies();
	Activate();
}

void sdPhysics_RigidBodyMultiple::SetAxis( const idMat3 &newAxis, int id ) {
	if ( masterEntity != NULL ) {
		if ( isOrientated ) {
			idVec3 masterOrigin;
			idMat3 masterAxis;
			self->GetMasterPosition( masterOrigin, masterAxis );
			current.i.orientation = newAxis * masterAxis;
		}
		localAxis = newAxis;
	} else {
		current.i.orientation = newAxis;
	}
	LinkBodies();
	Activate();
}

void sdPhysics_RigidBodyMultiple::Translate( const idVec3 &translation, int id ) {
	if ( masterEntity != NULL ) {
		localOrigin += translation;
	}
	current.i.position += translation;
	LinkBodies();
	Activate();
}

void sdPhysics_RigidBodyMultiple::Rotate( const idRotation &rotation, int id ) {
	current.i.orientation *= rotation.ToMat3();
	current.i.position *= rotation;
	if ( masterEntity != NULL ) {
		idVec3 masterOrigin;
		idMat3 masterAxis;
		self->GetMasterPosition( masterOrigin, masterAxis );
		localAxis *= rotation.ToMat3();
		localOrigin = ( current.i.position - masterOrigin ) * masterAxis.Transpose();
	}
	LinkBodies();
	Activate();
}

const idVec3 &sdPhysics_RigidBodyMultiple::GetOrigin( int id ) const {
	return current.i.position;
}

const idMat3 &sdPhysics_RigidBodyMultiple::GetAxis( int id ) const {
	return current.i.orientation;
}

void sdPhysics_RigidBodyMultiple::SetLinearVelocity( const idVec3 &velocity, int id ) {
	current.i.linearMomentum = velocity * mainMass;
	Activate();
}

void sdPhysics_RigidBodyMultiple::SetAngularVelocity( const idVec3 &velocity, int id ) {
	idMat3 worldInertiaTensor = 6.0f * ( current.i.orientation.Transpose() * mainInertiaTensor * current.i.orientation );
	current.i.angularMomentum = worldInertiaTensor * velocity;
	Activate();
}

const idVec3 &sdPhysics_RigidBodyMultiple::GetLinearVelocity( int id ) const {
	static idVec3 curLinearVelocity;
	curLinearVelocity = current.i.linearMomentum * mainInverseMass;
	return curLinearVelocity;
}

const idVec3 &sdPhysics_RigidBodyMultiple::GetAngularVelocity( int id ) const {
	static idVec3 curAngularVelocity;
	idMat3 inverseWorldInertiaTensor = current.i.orientation.Transpose() * mainInverseInertiaTensor * current.i.orientation;
	curAngularVelocity = inverseWorldInertiaTensor * current.i.angularMomentum;
	return curAngularVelocity;
}

idVec3 sdPhysics_RigidBodyMultiple::GetPointVelocity( const idVec3 &point ) const {
	idVec3 comWorld = current.i.position + ( mainCenterOfMass * current.i.orientation );
	idVec3 velocity = current.i.linearMomentum * mainInverseMass;
	velocity += GetAngularVelocity().Cross( point - comWorld );
	return velocity;
}

void sdPhysics_RigidBodyMultiple::ClipTranslation( trace_t &results, const idVec3 &translation, const idClipModel *model ) const {
	trace_t tr;

	memset( &results, 0, sizeof( results ) );
	results.fraction = 1.0f;

	for ( int i = 0; i < bodies.Num(); i++ ) {
		idClipModel *clipModel = bodies[ i ].GetClipModel();
		if ( clipModel == NULL ) {
			continue;
		}
		if ( model ) {
			gameLocal.clip.TranslationModel( tr, clipModel->GetOrigin(), clipModel->GetOrigin() + translation, clipModel,
				clipModel->GetAxis(), bodies[ i ].GetClipMask(), model->Handle(), model->GetOrigin(), model->GetAxis() );
		} else {
			gameLocal.clip.Translation( tr, clipModel->GetOrigin(), clipModel->GetOrigin() + translation, clipModel,
				clipModel->GetAxis(), bodies[ i ].GetClipMask(), self );
		}
		if ( tr.fraction < results.fraction ) {
			results = tr;
		}
	}

	results.endpos = current.i.position + results.fraction * translation;
	results.endAxis = current.i.orientation;
}

void sdPhysics_RigidBodyMultiple::ClipRotation( trace_t &results, const idRotation &rotation, const idClipModel *model ) const {
	trace_t tr;

	memset( &results, 0, sizeof( results ) );
	results.fraction = 1.0f;

	for ( int i = 0; i < bodies.Num(); i++ ) {
		idClipModel *clipModel = bodies[ i ].GetClipModel();
		if ( clipModel == NULL ) {
			continue;
		}
		if ( model ) {
			gameLocal.clip.RotationModel( tr, clipModel->GetOrigin(), rotation, clipModel, clipModel->GetAxis(),
				bodies[ i ].GetClipMask(), model->Handle(), model->GetOrigin(), model->GetAxis() );
		} else {
			gameLocal.clip.Rotation( tr, clipModel->GetOrigin(), rotation, clipModel, clipModel->GetAxis(),
				bodies[ i ].GetClipMask(), self );
		}
		if ( tr.fraction < results.fraction ) {
			results = tr;
		}
	}

	idRotation partialRotation = rotation * results.fraction;
	results.endpos = current.i.position * partialRotation;
	results.endAxis = current.i.orientation * partialRotation.ToMat3();
}

int sdPhysics_RigidBodyMultiple::ClipContents( const idClipModel *model ) const {
	int contents = 0;
	for ( int i = 0; i < bodies.Num(); i++ ) {
		idClipModel *clipModel = bodies[ i ].GetClipModel();
		if ( clipModel == NULL ) {
			continue;
		}
		if ( model ) {
			contents |= gameLocal.clip.ContentsModel( clipModel->GetOrigin(), clipModel, clipModel->GetAxis(), -1,
				model->Handle(), model->GetOrigin(), model->GetAxis() );
		} else {
			contents |= gameLocal.clip.Contents( clipModel->GetOrigin(), clipModel, clipModel->GetAxis(), -1, NULL );
		}
	}
	return contents;
}

void sdPhysics_RigidBodyMultiple::DisableClip( void ) {
	for ( int i = 0; i < bodies.Num(); i++ ) {
		if ( bodies[ i ].GetClipModel() != NULL ) {
			bodies[ i ].GetClipModel()->Disable();
		}
	}
}

void sdPhysics_RigidBodyMultiple::EnableClip( void ) {
	for ( int i = 0; i < bodies.Num(); i++ ) {
		if ( bodies[ i ].GetClipModel() != NULL ) {
			bodies[ i ].GetClipModel()->Enable();
		}
	}
}

void sdPhysics_RigidBodyMultiple::UnlinkClip( void ) {
	for ( int i = 0; i < bodies.Num(); i++ ) {
		bodies[ i ].UnLink();
	}
}

void sdPhysics_RigidBodyMultiple::LinkClip( void ) {
	LinkBodies();
}
