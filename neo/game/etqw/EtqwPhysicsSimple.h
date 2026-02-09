#ifndef __GAME_ETQW_PHYSICSSIMPLE_H__
#define __GAME_ETQW_PHYSICSSIMPLE_H__

#include "physics/Physics_Static.h"

class etqwPhysics_Simple : public idPhysics_Static {
public:
	CLASS_PROTOTYPE( etqwPhysics_Simple );

							etqwPhysics_Simple( void );

	bool					Evaluate( int timeStepMSec, int endTimeMSec );
	void					SetMass( float mass, int id = -1 );
	float					GetMass( int id = -1 ) const;
	void					SetGravity( const idVec3 &newGravity );
	void					SetLinearVelocity( const idVec3 &newLinearVelocity, int id = 0 );
	void					SetAngularVelocity( const idVec3 &newAngularVelocity, int id = 0 );
	const idVec3 &			GetLinearVelocity( int id = 0 ) const;
	const idVec3 &			GetAngularVelocity( int id = 0 ) const;
	void					GetImpactInfo( const int id, const idVec3 &point, impactInfo_t *info ) const;
	void					ApplyImpulse( const int id, const idVec3 &point, const idVec3 &impulse );
	void					Activate( void );
	void					PutToRest( void );
	bool					IsAtRest( void ) const;
	void					SetGroundPosition( const idVec3& position );

private:
	idVec3					velocity;
	idVec3					angularVelocity;
	idVec3					gravityVector;
	idVec3					gravityNormal;
	float					mass;
	float					groundLevel;
	int						atRest;
};

#endif
