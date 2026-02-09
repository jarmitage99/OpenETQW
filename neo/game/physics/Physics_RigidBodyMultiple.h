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

#ifndef __PHYSICS_RIGIDBODYMULTIPLE_H__
#define __PHYSICS_RIGIDBODYMULTIPLE_H__

#include "physics/Physics_Base.h"
#include "physics/Physics_RigidBody.h"

typedef struct contactInfoExt_s {
	float						contactForceMax;
	float						contactForceVelocity;
	idVec3						contactFriction;
	idMat3						frictionAxes;
	float						motorForce;
	float						motorSpeed;
	bool						rested;
} contactInfoExt_t;

typedef struct constraintInfo_s {
	idVec6						j;
	int							boxIndex;
	float						hi;
	float						lo;
	float						error;
	float						lm;
	float						c;
	idVec3						pos;
} constraintInfo_t;

class sdRigidBodyMultipleOwner {
public:
	virtual						~sdRigidBodyMultipleOwner( void ) { }
	virtual int					EvaluateOwnerContacts( contactInfo_t *list, contactInfoExt_t *extList, int max ) = 0;
	virtual int					AddCustomConstraints( constraintInfo_t *list, int max ) = 0;
	virtual void				OnPhysicsRested( void ) { }
	virtual bool				RestNeedsGround( void ) const { return true; }
	virtual void				CheckWater( const idClipModel *water ) { }
};

const int RBM_MAX_CONTACTS		= 16;
const int RBM_MAX_CONSTRAINTS	= 128;
const int RBM_MAX_WATER_POINTS	= 64;
const int RBM_MAX_WATER_POINTS_POOL	= RBM_MAX_WATER_POINTS * 3;

typedef struct rbmWaterPoint_s {
	idVec3						xyz;
	float						weight;
} rbmWaterPoint_t;

class sdRigidBodyMulti_Body {
public:
								sdRigidBodyMulti_Body( void );
								~sdRigidBodyMulti_Body( void );

	void						Init( void );
	void						SetClipModel( idClipModel *clipModel, float density, int id, bool freeOld );
	idClipModel *				GetClipModel( void ) const { return clipModel; }
	void						Link( idEntity *self, const rigidBodyPState_t &current );
	void						UnLink( void );

	float						GetMass( void ) const { return mass; }
	float						GetInverseMass( void ) const { return inverseMass; }
	const idVec3 &				GetCenterOfMass( void ) const { return centerOfMass; }
	const idMat3 &				GetInertiaTensor( void ) const { return inertiaTensor; }
	const idVec3 &				GetOffset( void ) const { return localOrigin; }
	int							GetClipMask( void ) const { return clipMask; }
	const idVec3 &				GetContactFriction( void ) const { return contactFriction; }
	float						GetBuoyancy( void ) const { return buoyancy; }
	float						GetWaterDrag( void ) const { return waterDrag; }
	bool						HasWaterPoints( void ) const { return hasWater; }
	const rbmWaterPoint_t *		GetWaterPoints( void ) const { return waterPoints; }
	float						GetVolume( void ) const { return volume; }

	void						SetOffset( const idVec3 &offset ) { localOrigin = offset; }
	void						SetMass( float mass );
	void						SetClipMask( int mask ) { clipMask = mask; }
	void						SetContactFriction( const idVec3 &value ) { contactFriction = value; }
	void						SetBuoyancy( float b ) { buoyancy = b; }
	void						SetWaterDrag( float d ) { waterDrag = d; }

private:
	idVec3						localOrigin;
	idClipModel *				clipModel;
	float						mass;
	float						inverseMass;
	idVec3						centerOfMass;
	idMat3						inertiaTensor;
	idMat3						inverseInertiaTensor;
	int							clipMask;
	idVec3						contactFriction;
	float						buoyancy;
	float						waterDrag;
	bool						hasWater;
	float						volume;
	rbmWaterPoint_t				waterPoints[ RBM_MAX_WATER_POINTS ];

	void						SetupWaterPoints( void );
};

class sdPhysics_RigidBodyMultiple : public idPhysics_Base {
public:
	CLASS_PROTOTYPE( sdPhysics_RigidBodyMultiple );

								sdPhysics_RigidBodyMultiple( void );
								~sdPhysics_RigidBodyMultiple( void );

	void						SetOwner( sdRigidBodyMultipleOwner *owner ) { this->owner = owner; }

	virtual void				SetClipModel( idClipModel *model, float density, int id = 0, bool freeOld = true );
	virtual idClipModel *		GetClipModel( int id = 0 ) const;
	virtual int					GetNumClipModels( void ) const;
	virtual void				SetMass( float mass, int id = -1 );
	virtual float				GetMass( int id = -1 ) const;
	virtual void				SetContents( int contents, int id = -1 );
	virtual int					GetContents( int id = -1 ) const;
	virtual void				SetClipMask( int mask, int id = -1 );
	virtual int					GetClipMask( int id = -1 ) const;
	virtual const idBounds &	GetBounds( int id = -1 ) const;
	virtual const idBounds &	GetAbsBounds( int id = -1 ) const;

	void						SetBodyOffset( int id, const idVec3 &offset );
	void						AddHurtZone( const idBounds &bounds );
	const idVec3 &				GetBodyOffset( int id ) const { return bodies[ id ].GetOffset(); }
	void						SetContactFriction( int id, const idVec3 &friction );
	void						SetBodyBuoyancy( int id, float buoyancy );
	void						SetBodyWaterDrag( int id, float drag );
	void						SetWaterRestThreshold( float threshold ) { waterRestThreshold = threshold; }
	void						SetWaterFriction( float linear, float angular );
	float						InWater( void ) const { return waterLevel; }
	void						CalculateMassProperties( void );
	void						SetFriction( float linear, float angular );
	void						SetBouncyness( float b );
	void						SetComeToRest( bool enabled ) { comeToRest = enabled; }
	void						SetMaxRepetitions( int n ) { maxRepetitions = n; }

	virtual bool				Evaluate( int timeStepMSec, int endTimeMSec );
	virtual void				UpdateTime( int endTimeMSec );
	virtual int					GetTime( void ) const { return lastTime; }

	virtual void				GetImpactInfo( const int id, const idVec3 &point, impactInfo_t *info ) const;
	virtual void				ApplyImpulse( const int id, const idVec3 &point, const idVec3 &impulse );
	virtual void				AddForce( const int id, const idVec3 &point, const idVec3 &force );
	void						AddTorque( const idVec3 &torque );
	virtual bool				IsAtRest( void ) const;
	virtual int					GetRestStartTime( void ) const;
	virtual bool				IsPushable( void ) const { return false; }

	virtual void				SaveState( void );
	virtual void				RestoreState( void );

	virtual void				SetOrigin( const idVec3 &newOrigin, int id = -1 );
	virtual void				SetAxis( const idMat3 &newAxis, int id = -1 );
	virtual void				Translate( const idVec3 &translation, int id = -1 );
	virtual void				Rotate( const idRotation &rotation, int id = -1 );
	virtual const idVec3 &		GetOrigin( int id = 0 ) const;
	virtual const idMat3 &		GetAxis( int id = 0 ) const;
	virtual void				SetLinearVelocity( const idVec3 &velocity, int id = 0 );
	virtual void				SetAngularVelocity( const idVec3 &velocity, int id = 0 );
	virtual const idVec3 &		GetLinearVelocity( int id = 0 ) const;
	virtual const idVec3 &		GetAngularVelocity( int id = 0 ) const;

	virtual void				ClipTranslation( trace_t &results, const idVec3 &translation, const idClipModel *model ) const;
	virtual void				ClipRotation( trace_t &results, const idRotation &rotation, const idClipModel *model ) const;
	virtual int					ClipContents( const idClipModel *model ) const;
	virtual void				DisableClip( void );
	virtual void				EnableClip( void );
	virtual void				UnlinkClip( void );
	virtual void				LinkClip( void );
	virtual bool				EvaluateContacts( void );
	virtual void				SetMaster( idEntity *master, const bool orientated = true );

	void						Activate( void );
	void						PutToRest( void );

	idVec3						GetPointVelocity( const idVec3 &point ) const;
	float						GetMainMass( void ) const { return mainMass; }
	const idVec3 &				GetMainCenterOfMass( void ) const { return mainCenterOfMass; }
	const idMat3 &				GetMainInertiaTensor( void ) const { return mainInertiaTensor; }
	const idMat3 &				GetMainInverseInertiaTensor( void ) const { return mainInverseInertiaTensor; }

	int							GetNumContacts( void ) const { return contacts.Num(); }
	int							GetLastCollisionBody( void ) const { return lastCollisionBody; }

private:
	sdRigidBodyMultipleOwner *	owner;
	idList<sdRigidBodyMulti_Body> bodies;
	rigidBodyPState_t			current;
	rigidBodyPState_t			saved;
	rigidBodyPState_t			next;
	idVec3						localOrigin;
	idMat3						localAxis;
	idEntity *					masterEntity;
	bool						isOrientated;

	float						mainMass;
	float						mainInverseMass;
	idList< idClipModel * >		vpushModels;
	idList< idClipModel * >		hurtZones;
	idVec3						mainCenterOfMass;
	idMat3						mainInertiaTensor;
	idMat3						mainInverseInertiaTensor;
	idBounds					mainBounds;
	idBounds					mainAbsBounds;

	float						linearFriction;
	float						angularFriction;
	float						bouncyness;
	float						linearFrictionWater;
	float						angularFrictionWater;
	float						waterRestThreshold;
	float						waterLevel;
	bool						comeToRest;
	bool						atRest;
	int							restStartTime;
	int							lastCollisionBody;
	int							lastTime;
	int							maxRepetitions;

	idList<contactInfoExt_t>	contactInfoExt;

	idODE *						integrator;
	idLCP *						lcp;
	idBounds					totalBounds;
	int							activateEndTime;
	float						gravityTimeStep;
	int							contactBodyId[ RBM_MAX_CONTACTS ];

	static void					Derivatives( const float t, const void *clientData, const float *state, float *derivatives );
	bool						EvaluateContactsInternal( bool addOwnerContacts );
	int							AddBodyContacts( int bodyId, int count, const idVec3 &moveDir );
	void						Rest( int time );
	const idClipModel *			CheckWater( void );

	void						Integrate( float deltaTime );
	bool						CheckForCollisions( trace_t &collision );
	void						SetupVPushCollection( void );
	void						EnableVPushCollection( bool enable );
	bool						CheckForPlayerCollisions( float timeDelta, trace_t &collision );
	bool						CollisionImpulse( const trace_t &collision, idVec3 &impulse );
	void						ContactFriction( float deltaTime, bool addCustomConstraints );
	bool						SolveLCPConstraints( constraintInfo_t *constraints, int numConstraints, float deltaTime ) const;
	bool						TestIfAtRest( void ) const;
	void						LinkBodies( void );
};

#endif
