#ifndef __PHYSICS_SIMPLERIGIDBODY_H__
#define __PHYSICS_SIMPLERIGIDBODY_H__

#include "physics/Physics_Base.h"

typedef struct simpleRigidBodyPState_s {
	int						atRest;
	float					lastTimeStep;
	idVec6					pushVelocity;
	idVec3					position;
	idMat3					orientation;
	idVec3					linearVelocity;
	idVec3					angularVelocity;
} simpleRigidBodyPState_t;

class sdPhysics_SimpleRigidBody : public idPhysics_Base {
public:
	CLASS_PROTOTYPE( sdPhysics_SimpleRigidBody );

							sdPhysics_SimpleRigidBody( void );
							~sdPhysics_SimpleRigidBody( void );

	void					SetBouncyness( const float b );
	void					EnableImpact( void );
	void					DisableImpact( void );
	void					SetClipOriented( bool oriented ) { orientedClip = oriented; LinkClip(); }

public:
	void					SetClipModel( idClipModel *model, float density, int id = 0, bool freeOld = true );
	idClipModel *			GetClipModel( int id = 0 ) const;
	int						GetNumClipModels( void ) const;

	void					SetMass( float mass, int id = -1 );
	float					GetMass( int id = -1 ) const;

	void					SetContents( int contents, int id = -1 );
	int						GetContents( int id = -1 ) const;

	const idBounds &		GetBounds( int id = -1 ) const;
	const idBounds &		GetAbsBounds( int id = -1 ) const;

	bool					Evaluate( int timeStepMSec, int endTimeMSec );
	void					UpdateTime( int endTimeMSec );
	int						GetTime( void ) const;

	void					GetImpactInfo( const int id, const idVec3 &point, impactInfo_t *info ) const;
	void					ApplyImpulse( const int id, const idVec3 &point, const idVec3 &impulse );
	void					AddForce( const int id, const idVec3 &point, const idVec3 &force );
	void					Activate( void );
	void					PutToRest( void );
	bool					IsAtRest( void ) const;
	int						GetRestStartTime( void ) const;
	bool					IsPushable( void ) const;

	void					SaveState( void );
	void					RestoreState( void );

	void					SetOrigin( const idVec3 &newOrigin, int id = -1 );
	void					SetAxis( const idMat3 &newAxis, int id = -1 );

	void					Translate( const idVec3 &translation, int id = -1 );
	void					Rotate( const idRotation &rotation, int id = -1 );

	const idVec3 &			GetOrigin( int id = 0 ) const;
	const idMat3 &			GetAxis( int id = 0 ) const;

	void					SetLinearVelocity( const idVec3 &newLinearVelocity, int id = 0 );
	void					SetAngularVelocity( const idVec3 &newAngularVelocity, int id = 0 );

	const idVec3 &			GetLinearVelocity( int id = 0 ) const;
	const idVec3 &			GetAngularVelocity( int id = 0 ) const;

	void					ClipTranslation( trace_t &results, const idVec3 &translation, const idClipModel *model ) const;
	void					ClipRotation( trace_t &results, const idRotation &rotation, const idClipModel *model ) const;
	int						ClipContents( const idClipModel *model ) const;

	void					UnlinkClip( void );
	void					LinkClip( void );
	void					DisableClip( void );
	void					EnableClip( void );

	bool					EvaluateContacts( void );

	void					SetPushed( int deltaTime );
	const idVec3 &			GetPushedLinearVelocity( const int id = 0 ) const;
	const idVec3 &			GetPushedAngularVelocity( const int id = 0 ) const;

	void					SetMaster( idEntity *master, const bool orientated = true );

private:
	simpleRigidBodyPState_t	current;
	simpleRigidBodyPState_t	saved;
	idVec3					localOrigin;
	idMat3					localAxis;
	idVec3					lastCollideNormal;

	float					normalBouncyness;
	float					tangentialBouncyness;
	float					stopSpeed;
	float					angularBouncyness;

	idClipModel *			clipModel;
	idClipModel *			centeredClipModel;

	float					mass;
	float					inverseMass;
	idVec3					centerOfMass;
	idMat3					inertiaTensor;
	idMat3					inverseInertiaTensor;

	bool					noImpact;
	bool					hasMaster;
	bool					isOrientated;
	bool					orientedClip;

private:
	void					Integrate( const float deltaTime, simpleRigidBodyPState_t &next );
	bool					CheckForCollisions( const float deltaTime, simpleRigidBodyPState_t &next, trace_t &collision );
	bool					CollisionResponse( const trace_t &collision );
	bool					TestIfAtRest( void ) const;
	void					Rest( void );
	void					DebugDraw( void );
};

#endif
