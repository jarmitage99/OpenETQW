#include "sys/platform.h"
#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"
#include "IK.h"
#include "idlib/math/Quat.h"

#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwDamage.h"

int Etqw_EntityAllegiance( const idEntity* self, const idEntity* other );

static const int WALKER_TA_FRIEND = 0;

static idCVar g_walkerTraceDistance( "g_walkerTraceDistance", "128", CVAR_GAME | CVAR_FLOAT, "distance to check for space for the walker to move" );

typedef struct walkerPState_s {
	bool					onGround;
	float					stepUp;
	idVec3					origin;
	idVec3					velocity;
	idVec3					pushVelocity;
} walkerPState_t;

class etqwPhysics_Monster : public idPhysics_Actor {
public:
	CLASS_PROTOTYPE( etqwPhysics_Monster );

							etqwPhysics_Monster( void );

	void					SetMaxStepHeight( const float newMaxStepHeight ) { maxStepHeight = newMaxStepHeight; }
	float					GetMaxStepHeight( void ) const { return maxStepHeight; }
	void					SetDelta( const idVec3 &d );
	bool					OnGround( void ) const { return current.onGround; }
	float					InWater( void ) const { return waterLevel; }
	void					SetStability( bool value ) { isStable = value; }
	void					SetRenderAxis( const idMat3 &axis ) { renderAxis = axis; }

	bool					Evaluate( int timeStepMSec, int endTimeMSec );
	void					UpdateTime( int endTimeMSec ) { }
	int						GetTime( void ) const { return gameLocal.time; }
	void					GetImpactInfo( const int id, const idVec3 &point, impactInfo_t *info ) const;
	void					ApplyImpulse( const int id, const idVec3 &point, const idVec3 &impulse );
	void					Activate( void );
	void					PutToRest( void ) { atRest = gameLocal.time; }
	bool					IsAtRest( void ) const { return atRest >= 0; }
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
	bool					IsPushable( void ) const { return false; }

private:
	walkerPState_t			current;
	walkerPState_t			saved;
	int						atRest;
	float					frametime;
	float					maxStepHeight;
	idVec3					delta;
	bool					walking;
	trace_t					groundTrace;
	float					waterLevel;
	bool					isStable;
	idMat3					renderAxis;

	void					CheckGround( void );
	bool					SlideMove( bool gravity, bool stepUp, bool stepDown, bool push );
	void					CheckWater( void );
	void					WalkMove( void );
	void					AirMove( void );
};

CLASS_DECLARATION( idPhysics_Actor, etqwPhysics_Monster )
END_CLASS

static const float WALKER_OVERCLIP			= 1.001f;
static const float WALKER_MIN_WALK_NORMAL	= 0.7f;
#define	WALKER_MAX_CLIP_PLANES	5
#define	WALKER_MAX_BUMPS		4

etqwPhysics_Monster::etqwPhysics_Monster( void ) {
	memset( &current, 0, sizeof( current ) );
	saved = current;
	delta.Zero();
	maxStepHeight = 18.0f;
	waterLevel = 0.0f;
	isStable = true;
	atRest = -1;
	frametime = 0.0f;
	walking = false;
	memset( &groundTrace, 0, sizeof( groundTrace ) );
	groundTrace.fraction = 1.0f;
	renderAxis.Identity();
}

void etqwPhysics_Monster::CheckGround( void ) {
	clipModel->SetPosition( current.origin, clipModel->GetAxis() );
	EvaluateContacts();

	groundTrace.endpos = current.origin;
	groundTrace.endAxis = clipModel->GetAxis();
	if ( contacts.Num() ) {
		groundTrace.fraction = 0.0f;
		groundTrace.c = contacts[0];
		for ( int i = 1; i < contacts.Num(); i++ ) {
			groundTrace.c.normal += contacts[i].normal;
		}
		groundTrace.c.normal.Normalize();
	} else {
		groundTrace.fraction = 1.0f;
	}

	if ( groundTrace.fraction == 1.0f ) {
		current.onGround = false;
		walking = false;
		groundEntityPtr = NULL;
		return;
	}

	groundEntityPtr = gameLocal.entities[ groundTrace.c.entityNum ];

	if ( ( current.velocity * -gravityNormal ) > 0.0f && ( current.velocity * groundTrace.c.normal ) > 10.0f ) {
		current.onGround = false;
		walking = false;
		return;
	}

	current.onGround = true;
	walking = true;
	self->Collide( groundTrace, current.velocity );
}

bool etqwPhysics_Monster::SlideMove( bool gravity, bool stepUp, bool stepDown, bool push ) {
	int			i, j, k, pushFlags;
	int			bumpcount, numplanes;
	float		d, time_left, into, totalMass;
	idVec3		dir, planes[WALKER_MAX_CLIP_PLANES];
	idVec3		end, stepEnd, endVelocity, endClipVelocity, clipVelocity;
	trace_t		trace, stepTrace, downTrace;
	bool		nearGround, stepped;

	if ( gravity ) {
		endVelocity = current.velocity + gravityVector * frametime;
		current.velocity = ( current.velocity + endVelocity ) * 0.5f;
		if ( current.onGround ) {
			current.velocity.ProjectOntoPlane( groundTrace.c.normal, WALKER_OVERCLIP );
		}
	} else {
		endVelocity = current.velocity;
	}

	time_left = frametime;

	if ( current.onGround ) {
		numplanes = 1;
		planes[0] = groundTrace.c.normal;
	} else {
		numplanes = 0;
	}

	planes[numplanes] = current.velocity;
	planes[numplanes].Normalize();
	numplanes++;

	for ( bumpcount = 0; bumpcount < WALKER_MAX_BUMPS; bumpcount++ ) {
		end = current.origin + time_left * current.velocity;
		gameLocal.clip.Translation( trace, current.origin, end, clipModel, clipModel->GetAxis(), clipMask, self );
		time_left -= time_left * trace.fraction;
		current.origin = trace.endpos;

		if ( trace.fraction >= 1.0f ) {
			break;
		}

		stepped = false;

		if ( stepUp && ( trace.c.normal * -gravityNormal ) < WALKER_MIN_WALK_NORMAL ) {
			nearGround = current.onGround;
			if ( !nearGround ) {
				stepEnd = current.origin + maxStepHeight * gravityNormal;
				gameLocal.clip.Translation( downTrace, current.origin, stepEnd, clipModel, clipModel->GetAxis(), clipMask, self );
				nearGround = ( downTrace.fraction < 1.0f && ( downTrace.c.normal * -gravityNormal ) > WALKER_MIN_WALK_NORMAL );
			}
			if ( nearGround ) {
				stepEnd = current.origin - maxStepHeight * gravityNormal;
				gameLocal.clip.Translation( downTrace, current.origin, stepEnd, clipModel, clipModel->GetAxis(), clipMask, self );

				stepEnd = downTrace.endpos + time_left * current.velocity;
				gameLocal.clip.Translation( stepTrace, downTrace.endpos, stepEnd, clipModel, clipModel->GetAxis(), clipMask, self );

				stepEnd = stepTrace.endpos + maxStepHeight * gravityNormal;
				gameLocal.clip.Translation( downTrace, stepTrace.endpos, stepEnd, clipModel, clipModel->GetAxis(), clipMask, self );

				if ( downTrace.fraction >= 1.0f || ( downTrace.c.normal * -gravityNormal ) > WALKER_MIN_WALK_NORMAL ) {
					if ( stepTrace.fraction >= 1.0f ) {
						time_left = 0.0f;
						current.stepUp -= ( downTrace.endpos - current.origin ) * gravityNormal;
						current.origin = downTrace.endpos;
						break;
					}
					if ( stepTrace.fraction > trace.fraction ) {
						time_left -= time_left * stepTrace.fraction;
						current.stepUp -= ( downTrace.endpos - current.origin ) * gravityNormal;
						current.origin = downTrace.endpos;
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

		if ( numplanes >= WALKER_MAX_CLIP_PLANES ) {
			current.velocity = vec3_origin;
			return true;
		}

		for ( i = 0; i < numplanes; i++ ) {
			if ( ( trace.c.normal * planes[i] ) > 0.999f ) {
				current.velocity.ProjectOntoPlane( trace.c.normal, WALKER_OVERCLIP );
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
			clipVelocity.ProjectOntoPlane( planes[i], WALKER_OVERCLIP );
			endClipVelocity = endVelocity;
			endClipVelocity.ProjectOntoPlane( planes[i], WALKER_OVERCLIP );

			for ( j = 0; j < numplanes; j++ ) {
				if ( j == i ) {
					continue;
				}
				if ( ( clipVelocity * planes[j] ) >= 0.1f ) {
					continue;
				}
				clipVelocity.ProjectOntoPlane( planes[j], WALKER_OVERCLIP );
				endClipVelocity.ProjectOntoPlane( planes[j], WALKER_OVERCLIP );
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

	if ( stepDown && current.onGround ) {
		stepEnd = current.origin + gravityNormal * maxStepHeight;
		gameLocal.clip.Translation( downTrace, current.origin, stepEnd, clipModel, clipModel->GetAxis(), clipMask, self );
		if ( downTrace.fraction > 1e-4f && downTrace.fraction < 1.0f ) {
			current.stepUp -= ( downTrace.endpos - current.origin ) * gravityNormal;
			current.origin = downTrace.endpos;
		}
	}

	if ( gravity ) {
		current.velocity = endVelocity;
	}

	clipVelocity = current.velocity - gravityNormal * current.velocity * gravityNormal;
	endClipVelocity = endVelocity - gravityNormal * endVelocity * gravityNormal;
	if ( clipVelocity * endClipVelocity < 0.0f ) {
		current.velocity = gravityNormal * current.velocity * gravityNormal;
	}

	return bumpcount == 0;
}

void etqwPhysics_Monster::CheckWater( void ) {
	waterLevel = 0.0f;
	const idBounds &absBounds = GetAbsBounds();
	idClipModel *waterModel;
	int count = gameLocal.clip.ClipModelsTouchingBounds( absBounds, CONTENTS_WATER, &waterModel, 1 );
	if ( !count || waterModel->IsTraceModel() ) {
		return;
	}
	idVec3 bottom( current.origin.x, current.origin.y, absBounds[ 0 ].z );
	int contents = gameLocal.clip.ContentsModel( bottom, NULL, mat3_identity, CONTENTS_WATER, waterModel->Handle(), waterModel->GetOrigin(), waterModel->GetAxis() );
	if ( !( contents & CONTENTS_WATER ) ) {
		return;
	}
	float height = absBounds[ 1 ].z - absBounds[ 0 ].z;
	if ( height > idMath::FLT_EPSILON ) {
		waterLevel = idMath::ClampFloat( 0.0f, 1.0f, ( waterModel->GetAbsBounds()[ 1 ].z - absBounds[ 0 ].z ) / height );
	}
}

void etqwPhysics_Monster::WalkMove( void ) {
	idVec3 oldVelocity = current.velocity;
	current.velocity.ProjectOntoPlane( groundTrace.c.normal, WALKER_OVERCLIP );
	if ( oldVelocity * current.velocity > 0.0f ) {
		float newVel = current.velocity.LengthSqr();
		if ( newVel > 1.0f ) {
			float oldVel = oldVelocity.LengthSqr();
			if ( oldVel > 1.0f ) {
				current.velocity *= idMath::Sqrt( oldVel / newVel );
			}
		}
	}
	idVec3 vel = current.velocity - ( current.velocity * gravityNormal ) * gravityNormal;
	if ( !vel.LengthSqr() ) {
		return;
	}
	gameLocal.push.InitSavingPushedEntityPositions();
	SlideMove( false, true, true, true );
}

void etqwPhysics_Monster::AirMove( void ) {
	if ( current.onGround ) {
		current.velocity.ProjectOntoPlane( groundTrace.c.normal, WALKER_OVERCLIP );
	}
	SlideMove( true, false, false, false );
}

void etqwPhysics_Monster::SetDelta( const idVec3 &d ) {
	delta = d;
	if ( delta != vec3_origin ) {
		Activate();
	}
}

void etqwPhysics_Monster::Activate( void ) {
	atRest = -1;
	self->BecomeActive( TH_PHYSICS );
}

bool etqwPhysics_Monster::Evaluate( int timeStepMSec, int endTimeMSec ) {
	current.origin.FixDenormals();
	current.velocity.FixDenormals();
	current.pushVelocity.FixDenormals();
	frametime = MS2SEC( timeStepMSec );

	if ( IsAtRest() ) {
		return false;
	}
	if ( current.onGround ) {
		if ( current.velocity == current.pushVelocity && delta == vec3_origin ) {
			if ( ( groundTrace.c.normal * -gravityNormal ) >= WALKER_MIN_WALK_NORMAL ) {
				PutToRest();
				return false;
			}
		}
	}
	if ( timeStepMSec == 0 ) {
		return false;
	}

	walking = false;
	current.onGround = false;
	idVec3 oldOrigin = current.origin;
	current.stepUp = 0.0f;

	ActivateContactEntities();
	current.velocity -= current.pushVelocity;
	clipModel->Unlink();

	CheckWater();
	CheckGround();

	idVec3 newVelocity = current.velocity - current.pushVelocity;
	if ( !isStable ) {
		current.onGround = false;
		walking = false;
	}
	if ( walking ) {
		newVelocity = ( ( newVelocity * gravityNormal ) * gravityNormal );
		newVelocity += ( delta / frametime );
	}
	current.velocity = newVelocity;

	if ( walking ) {
		WalkMove();
	} else {
		AirMove();
	}

	clipModel->Link( gameLocal.clip, self, 0, current.origin, clipModel->GetAxis() );
	EvaluateContacts();

	current.velocity += current.pushVelocity;
	current.pushVelocity.Zero();

	return ( current.origin != oldOrigin );
}

void etqwPhysics_Monster::GetImpactInfo( const int id, const idVec3 &point, impactInfo_t *info ) const {
	info->invMass = invMass;
	info->invInertiaTensor.Zero();
	info->position.Zero();
	info->velocity = current.velocity;
}

void etqwPhysics_Monster::ApplyImpulse( const int id, const idVec3 &point, const idVec3 &impulse ) {
	current.velocity += impulse * invMass;
	Activate();
}

void etqwPhysics_Monster::RestoreState( void ) {
	current = saved;
	clipModel->Link( gameLocal.clip, self, 0, current.origin, clipModel->GetAxis() );
	EvaluateContacts();
}

void etqwPhysics_Monster::SetOrigin( const idVec3 &newOrigin, int id ) {
	current.origin = newOrigin;
	clipModel->Link( gameLocal.clip, self, 0, newOrigin, clipModel->GetAxis() );
	Activate();
}

void etqwPhysics_Monster::SetAxis( const idMat3 &newAxis, int id ) {
	idAngles angles = newAxis.ToAngles();
	renderAxis = idAngles( 0.0f, angles.yaw, 0.0f ).ToMat3();
	Activate();
}

void etqwPhysics_Monster::Translate( const idVec3 &translation, int id ) {
	current.origin += translation;
	clipModel->Link( gameLocal.clip, self, 0, current.origin, clipModel->GetAxis() );
	Activate();
}

void etqwPhysics_Monster::Rotate( const idRotation &rotation, int id ) {
	current.origin *= rotation;
	clipModel->Link( gameLocal.clip, self, 0, current.origin, clipModel->GetAxis() );
	Activate();
}

void etqwPhysics_Monster::SetLinearVelocity( const idVec3 &newLinearVelocity, int id ) {
	current.velocity = newLinearVelocity;
	Activate();
}

void etqwPhysics_Monster::SetPushed( int deltaTime ) {
	current.pushVelocity += ( current.origin - saved.origin ) / ( deltaTime * idMath::M_MS2SEC );
}

class etqwWalkerIK : public idIK {
public:
							etqwWalkerIK( void );
	bool					InitWalker( idEntity *ent );
	bool					EvaluateWalker( void );
	void					ClearWalkerJointMods( void );
	bool					IsStable( void ) const { return isStable; }
	void					SetCompressionScale( float scale, float length );

private:
	struct legState_t {
		idVec3				jointWorldOrigin;
		float				floorHeight;
		idMat3				ankleAxis;
		idMat3				hipAxis;
		idMat3				midAxis;
		idMat3				kneeAxis;
	};
	struct leg_t {
		jointHandle_t		footJoint;
		jointHandle_t		ankleJoint;
		jointHandle_t		kneeJoint;
		jointHandle_t		midJoint;
		jointHandle_t		hipJoint;
		idVec3				hipForward;
		idVec3				midForward;
		idVec3				kneeForward;
		idVec3				midSide;
		float				upperLegLength;
		float				midLegLength;
		float				lowerLegLength;
		idMat3				upperLegToHipJoint;
		idMat3				midToUpperLegJoint;
		idMat3				lowerLegToKneeJoint;
		idMat3				lastAnkleAxes;
		float				oldAnkleHeight;
		legState_t			current;
	};

	float					FindSmallest( float size1, float min2, float max2, float &sizeMin2, float &sizeMax2 );

	idList<leg_t>			legs;
	jointHandle_t			waistJoint;
	idVec3					waistOffset;
	float					oldWaistHeight;
	bool					oldHeightsValid;
	bool					isStable;
	idInterpolate<float>	compressionInterpolate;
	float					smoothing;
	float					downsmoothing;
	float					waistSmoothing;
	float					footShift;
	float					waistShift;
	float					minWaistFloorDist;
	float					minWaistAnkleDist;
	float					footUpTrace;
	float					footDownTrace;
	float					invertedLegDirOffset;
	idClipModel *			footModel;
};

etqwWalkerIK::etqwWalkerIK( void ) {
	waistJoint = INVALID_JOINT;
	waistOffset.Zero();
	oldWaistHeight = 0.0f;
	oldHeightsValid = false;
	isStable = true;
	footModel = NULL;
}

bool etqwWalkerIK::InitWalker( idEntity *ent ) {
	waistOffset.Zero();
	oldWaistHeight = 0.0f;
	oldHeightsValid = false;
	isStable = true;
	const idDict &spawnArgs = ent->spawnArgs;
	int numLegs = spawnArgs.GetInt( "ik_numLegs" );
	if ( numLegs == 0 ) {
		return true;
	}
	if ( !idIK::Init( ent, IK_ANIM, vec3_origin ) ) {
		return false;
	}
	float tweakFactor = spawnArgs.GetFloat( "ik_tweakFactor", "0.5" );
	compressionInterpolate.Init( MS2SEC( gameLocal.time ), 1.0f, tweakFactor, tweakFactor );
	static const char *jointKeys[ 5 ] = { "ik_foot%d", "ik_ankle%d", "ik_knee%d", "ik_mid%d", "ik_hip%d" };
	for ( int i = 0; i < numLegs; i++ ) {
		leg_t &leg = legs.Alloc();
		jointHandle_t *handles[ 5 ] = { &leg.footJoint, &leg.ankleJoint, &leg.kneeJoint, &leg.midJoint, &leg.hipJoint };
		for ( int j = 0; j < 5; j++ ) {
			const char *jointName = spawnArgs.GetString( va( jointKeys[ j ], i + 1 ) );
			*handles[ j ] = animator->GetJointHandle( jointName );
			if ( *handles[ j ] == INVALID_JOINT ) {
				gameLocal.Error( "idIK_Walk::Init: invalid joint '%s'", jointName );
			}
		}
	}
	const char *waistName = spawnArgs.GetString( "ik_waist" );
	waistJoint = animator->GetJointHandle( waistName );
	if ( waistJoint == INVALID_JOINT ) {
		gameLocal.Error( "idIK_Walk::Init: invalid waist joint '%s'", waistName );
	}
	idVec3 dir = spawnArgs.GetVector( "ik_direction", "1 0 0" );
	dir.Normalize();
	idVec3 dir2 = spawnArgs.GetVector( "ik_direction2", "0 1 0" );
	dir2.Normalize();
	for ( int i = 0; i < legs.Num(); i++ ) {
		leg_t &leg = legs[ i ];
		idVec3 ankleOrigin, kneeOrigin, midOrigin, hipOrigin, footOrigin;
		idMat3 axis, ankleAxis, kneeAxis, midAxis, hipAxis, footAxis;
		leg.oldAnkleHeight = 0.0f;
		animator->GetJointTransform( leg.ankleJoint, gameLocal.time, ankleOrigin, ankleAxis );
		animator->GetJointTransform( leg.kneeJoint, gameLocal.time, kneeOrigin, kneeAxis );
		animator->GetJointTransform( leg.midJoint, gameLocal.time, midOrigin, midAxis );
		animator->GetJointTransform( leg.hipJoint, gameLocal.time, hipOrigin, hipAxis );
		animator->GetJointTransform( leg.footJoint, gameLocal.time, footOrigin, footAxis );
		leg.hipForward = dir * hipAxis.Transpose();
		leg.midForward = dir * midAxis.Transpose();
		leg.kneeForward = dir * kneeAxis.Transpose();
		leg.midSide = dir2 * midAxis.Transpose();
		leg.upperLegLength = GetBoneAxis( hipOrigin, midOrigin, dir, axis );
		leg.upperLegToHipJoint = hipAxis * axis.Transpose();
		leg.midLegLength = GetBoneAxis( midOrigin, kneeOrigin, dir2, axis );
		leg.midToUpperLegJoint = midAxis * axis.Transpose();
		leg.lowerLegLength = GetBoneAxis( kneeOrigin, ankleOrigin, dir, axis );
		leg.lowerLegToKneeJoint = kneeAxis * axis.Transpose();
		leg.lastAnkleAxes.Identity();
	}
	smoothing = spawnArgs.GetFloat( "ik_smoothing", "0.75" );
	downsmoothing = spawnArgs.GetFloat( "ik_downsmoothing", "0.25" );
	waistSmoothing = spawnArgs.GetFloat( "ik_waistSmoothing", "0.75" );
	footShift = spawnArgs.GetFloat( "ik_footShift", "0" );
	waistShift = spawnArgs.GetFloat( "ik_waistShift", "0" );
	minWaistFloorDist = spawnArgs.GetFloat( "ik_minWaistFloorDist", "0" );
	minWaistAnkleDist = spawnArgs.GetFloat( "ik_minWaistAnkleDist", "0" );
	footUpTrace = spawnArgs.GetFloat( "ik_footUpTrace", "32" );
	footDownTrace = spawnArgs.GetFloat( "ik_footDownTrace", "32" );
	invertedLegDirOffset = spawnArgs.GetFloat( "ik_invertlegoffset", "-2" );
	float footSize = spawnArgs.GetFloat( "ik_footSize", "4" ) * 0.5f;
	if ( footSize > 0.0f ) {
		static const idVec3 footWinding[ 4 ] = { idVec3( 1.0f, 1.0f, 0.0f ), idVec3( -1.0f, 1.0f, 0.0f ), idVec3( -1.0f, -1.0f, 0.0f ), idVec3( 1.0f, -1.0f, 0.0f ) };
		idVec3 verts[ 4 ];
		for ( int i = 0; i < 4; i++ ) {
			verts[ i ] = footWinding[ i ] * footSize;
		}
		idTraceModel trm;
		trm.SetupPolygon( verts, 4 );
		footModel = new idClipModel( trm );
	}
	initialized = true;
	return true;
}

void etqwWalkerIK::SetCompressionScale( float scale, float length ) {
	float current = compressionInterpolate.GetCurrentValue( MS2SEC( gameLocal.time ) );
	compressionInterpolate.Init( MS2SEC( gameLocal.time ), length, current, scale );
}

float etqwWalkerIK::FindSmallest( float size1, float min2, float max2, float &sizeMin2, float &sizeMax2 ) {
	if ( size1 < min2 ) {
		sizeMin2 = sizeMax2 = min2;
		return min2 - size1;
	}
	if ( max2 < size1 ) {
		sizeMin2 = max2;
		return size1 - max2;
	}
	sizeMax2 = max2 > size1 ? size1 : max2;
	sizeMin2 = min2 < size1 ? size1 : min2;
	return 0.0f;
}

bool etqwWalkerIK::EvaluateWalker( void ) {
	trace_t results;
	ClearWalkerJointMods();
	animator->CreateFrame( gameLocal.time, true );
	const renderEntity_t *renderEnt = self->GetRenderEntity();
	idVec3 normal = -self->GetPhysics()->GetGravityNormal();
	const idVec3 &modelOrigin = renderEnt->origin;
	const idMat3 &modelAxis = renderEnt->axis;
	float modelHeight = modelOrigin * normal;
	isStable = true;
	for ( int i = 0; i < legs.Num(); i++ ) {
		leg_t &leg = legs[ i ];
		idVec3 footOrigin;
		idMat3 footAxis;
		animator->GetJointTransform( leg.footJoint, gameLocal.time, footOrigin, footAxis );
		leg.current.jointWorldOrigin = modelOrigin + footOrigin * modelAxis;
		idVec3 start = leg.current.jointWorldOrigin + ( normal * footUpTrace );
		idVec3 end = leg.current.jointWorldOrigin - ( normal * footDownTrace );
		if ( !gameLocal.clip.TracePoint( results, start, end, ETQW_MASK_VEHICLESOLID, self ) ) {
			isStable = false;
		}
		leg.current.floorHeight = results.endpos * normal;
		idMat3 newAxes;
		if ( results.fraction != 1.0f ) {
			idVec3 localNormal = results.c.normal * modelAxis.Transpose();
			idVec3 forward( 1.0f, 0.0f, 0.0f );
			newAxes[ 0 ] = forward - ( localNormal * ( forward * localNormal ) );
			newAxes[ 0 ].Normalize();
			newAxes[ 2 ] = localNormal;
			newAxes[ 1 ] = newAxes[ 2 ].Cross( newAxes[ 0 ] );
		} else {
			newAxes.Identity();
		}
		idQuat newQuat;
		newQuat.Slerp( leg.lastAnkleAxes.ToQuat(), newAxes.ToQuat(), 0.1f );
		leg.lastAnkleAxes = newQuat.ToMat3();
		leg.lastAnkleAxes.FixDenormals();
	}
	float smallestShift = idMath::INFINITY;
	float largestAnkleHeight = -idMath::INFINITY;
	for ( int i = 0; i < legs.Num(); i++ ) {
		leg_t &leg = legs[ i ];
		idVec3 ankleOrigin;
		animator->GetJointTransform( leg.ankleJoint, gameLocal.time, ankleOrigin, leg.current.ankleAxis );
		float shift = leg.current.floorHeight - modelHeight + footShift;
		if ( shift < smallestShift ) {
			smallestShift = shift;
		}
		leg.current.jointWorldOrigin = modelOrigin + ankleOrigin * modelAxis;
		float height = leg.current.jointWorldOrigin * normal;
		if ( oldHeightsValid ) {
			float step = height + shift - leg.oldAnkleHeight;
			if ( step < 0.0f ) {
				shift -= smoothing * step;
			} else {
				shift -= downsmoothing * step;
			}
		}
		float newHeight = height + shift;
		if ( newHeight > largestAnkleHeight ) {
			largestAnkleHeight = newHeight;
		}
		leg.oldAnkleHeight = newHeight;
		leg.current.jointWorldOrigin += shift * normal;
	}
	idVec3 waistOrigin;
	idMat3 waistAxis;
	animator->GetJointTransform( waistJoint, gameLocal.time, waistOrigin, waistAxis );
	waistOrigin = modelOrigin + waistOrigin * modelAxis;
	waistOffset = ( smallestShift + waistShift ) * normal;
	if ( minWaistFloorDist > 0.0f && waistOffset * normal < 0.0f && footModel != NULL ) {
		idVec3 start = waistOrigin;
		idVec3 end = waistOrigin + waistOffset - normal * minWaistFloorDist;
		gameLocal.clip.Translation( results, start, end, footModel, modelAxis, CONTENTS_SOLID, self );
		float height = ( waistOrigin + waistOffset - results.endpos ) * normal;
		if ( height < minWaistFloorDist ) {
			waistOffset += ( minWaistFloorDist - height ) * normal;
		}
	}
	if ( minWaistAnkleDist > 0.0f ) {
		float height = ( waistOrigin + waistOffset ) * normal;
		if ( height - largestAnkleHeight < minWaistAnkleDist ) {
			waistOffset += ( minWaistAnkleDist - ( height - largestAnkleHeight ) ) * normal;
		}
	}
	if ( oldHeightsValid ) {
		float newHeight = ( waistOrigin + waistOffset ) * normal;
		float step = newHeight - oldWaistHeight;
		waistOffset -= waistSmoothing * step * normal;
	}
	oldWaistHeight = ( waistOrigin + waistOffset ) * normal;
	if ( !oldHeightsValid ) {
		oldHeightsValid = true;
		return false;
	}
	for ( int i = 0; i < legs.Num(); i++ ) {
		leg_t &leg = legs[ i ];
		idMat3 axis;
		idVec3 hipOrigin, midOrigin, kneeOrigin;
		animator->GetJointTransform( leg.hipJoint, gameLocal.time, hipOrigin, axis );
		hipOrigin = modelOrigin + waistOffset + hipOrigin * modelAxis;
		idVec3 hipDir = leg.hipForward * axis * modelAxis;
		animator->GetJointTransform( leg.midJoint, gameLocal.time, midOrigin, axis );
		midOrigin = modelOrigin + waistOffset + midOrigin * modelAxis;
		idVec3 midDir = leg.midForward * axis * modelAxis;
		idVec3 midSideDir = leg.midSide * axis * modelAxis;
		animator->GetJointTransform( leg.kneeJoint, gameLocal.time, kneeOrigin, axis );
		kneeOrigin = modelOrigin + waistOffset + kneeOrigin * modelAxis;
		idVec3 kneeDir = leg.kneeForward * axis * modelAxis;
		float len1 = leg.upperLegLength;
		float minLen2 = idMath::Fabs( leg.midLegLength - leg.lowerLegLength );
		float maxLen2 = leg.midLegLength + leg.lowerLegLength;
		float wantLen = ( hipOrigin - leg.current.jointWorldOrigin ).Length();
		float constrainedMaxLen2 = 0.0f;
		float constrainedMinLen2 = 0.0f;
		float lenTotal = 0.0f;
		if ( minLen2 < idMath::Fabs( wantLen - len1 ) ) {
			minLen2 = idMath::Fabs( wantLen - len1 );
		}
		float minTotal = FindSmallest( len1, minLen2, maxLen2, constrainedMaxLen2, constrainedMinLen2 );
		float maxTotal = len1 + maxLen2;
		if ( maxTotal < wantLen ) {
			lenTotal = maxTotal;
		} else if ( minTotal > wantLen ) {
			lenTotal = constrainedMaxLen2;
		} else {
			float scale = compressionInterpolate.GetCurrentValue( MS2SEC( gameLocal.time ) );
			lenTotal = minLen2 + ( maxLen2 - minLen2 ) * scale;
		}
		SolveTwoBones( hipOrigin, leg.current.jointWorldOrigin, midDir, leg.upperLegLength, lenTotal, midOrigin );
		idVec3 kneeDirTest = kneeDir;
		kneeDirTest.z += invertedLegDirOffset;
		kneeDirTest.NormalizeFast();
		SolveTwoBones( midOrigin, leg.current.jointWorldOrigin, -kneeDirTest, leg.midLegLength, leg.lowerLegLength, kneeOrigin );
		GetBoneAxis( hipOrigin, midOrigin, hipDir, axis );
		leg.current.hipAxis = leg.upperLegToHipJoint * ( axis * modelAxis.Transpose() );
		GetBoneAxis( midOrigin, kneeOrigin, midSideDir, axis );
		leg.current.midAxis = leg.midToUpperLegJoint * ( axis * modelAxis.Transpose() );
		GetBoneAxis( kneeOrigin, leg.current.jointWorldOrigin, kneeDir, axis );
		leg.current.kneeAxis = leg.lowerLegToKneeJoint * ( axis * modelAxis.Transpose() );
	}
	animator->SetJointPos( waistJoint, JOINTMOD_WORLD_OVERRIDE, ( waistOrigin + waistOffset - modelOrigin ) * modelAxis.Transpose() );
	for ( int i = 0; i < legs.Num(); i++ ) {
		leg_t &leg = legs[ i ];
		animator->SetJointAxis( leg.hipJoint, JOINTMOD_WORLD_OVERRIDE, leg.current.hipAxis );
		animator->SetJointAxis( leg.midJoint, JOINTMOD_WORLD_OVERRIDE, leg.current.midAxis );
		animator->SetJointAxis( leg.kneeJoint, JOINTMOD_WORLD_OVERRIDE, leg.current.kneeAxis );
		animator->SetJointAxis( leg.ankleJoint, JOINTMOD_WORLD_OVERRIDE, leg.current.ankleAxis * leg.lastAnkleAxes );
	}
	return true;
}

void etqwWalkerIK::ClearWalkerJointMods( void ) {
	if ( !initialized ) {
		return;
	}
	animator->SetJointPos( waistJoint, JOINTMOD_NONE, vec3_origin );
	for ( int i = 0; i < legs.Num(); i++ ) {
		animator->SetJointAxis( legs[ i ].hipJoint, JOINTMOD_NONE, mat3_identity );
		animator->SetJointAxis( legs[ i ].midJoint, JOINTMOD_NONE, mat3_identity );
		animator->SetJointAxis( legs[ i ].kneeJoint, JOINTMOD_NONE, mat3_identity );
		animator->SetJointAxis( legs[ i ].ankleJoint, JOINTMOD_NONE, mat3_identity );
	}
}

class etqwWalkerMover : public etqwVehicleMover {
public:
	virtual bool			Init( etqwVehicle *vehicle );
	virtual idPhysics *		GetPhysics( void ) { return &physicsObj; }
	virtual void			Update( idPlayer *driver, const usercmd_t &cmd, int msec );
	virtual bool			OnGround( void ) const { return physicsObj.OnGround(); }
	virtual void			OnTeleport( void );
	virtual bool			InSiegeMode( void ) const { return !powered; }
	virtual void			GroundPound( float force, float damageScale, float range );

private:
	enum controlState_t {
		CS_SPAWN,
		CS_SHUTDOWN,
		CS_POSED,
		CS_WALK_LEFT_LEG_START,
		CS_WALK_RIGHT_LEG_START,
		CS_WALK_LEFT_LEG,
		CS_WALK_RIGHT_LEG,
		CS_WALK_LEFT_LEG_STOP,
		CS_WALK_RIGHT_LEG_STOP,
		CS_WALK_BACK_LEFT_LEG_START,
		CS_WALK_BACK_RIGHT_LEG_START,
		CS_WALK_BACK_LEFT_LEG,
		CS_WALK_BACK_RIGHT_LEG,
		CS_WALK_BACK_LEFT_LEG_STOP,
		CS_WALK_BACK_RIGHT_LEG_STOP,
		CS_TURN_RIGHT,
		CS_TURN_LEFT,
		CS_STOMP_START,
		CS_STOMP_END,
		CS_STAMP,
		CS_STAND,
		CS_FALL,
		CS_LAND,
		CS_NUM_STATES,
	};

	etqwVehicle *			vehicle;
	etqwPhysics_Monster		physicsObj;
	const etqwDamage_t *	stompDamage;

	idVec3					input;
	int						msec;
	bool					powered;
	bool					turnOnSpot;
	bool					manualCrouch;
	bool					startOnLeftLeg;
	float					turnRate;
	float					dynamicTurnRate;
	float					currentYaw;
	float					idealYaw;
	float					turnScale;
	controlState_t			currentState;
	controlState_t			newState;
	int						newStateTime;
	int						newStateStartTime;
	int						fallStartTime;
	float					walkingGroundPoundForce;
	float					walkingGroundPoundDamageScale;
	float					walkingGroundPoundRange;
	int						stateAnims[ CS_NUM_STATES ];
	etqwWalkerIK			ik;
	idVec3					lastIKPos;
	int						lastIKTime;
	void					UpdateIK( void );

	bool					IsTurningOnSpot( void ) const { return newState == CS_TURN_LEFT || newState == CS_TURN_RIGHT; }
	bool					MovingBackwards( void ) const;
	bool					SetupNextState( controlState_t state, int time, int blendTime );
	bool					CheckStateExit( void );
	void					RunStateMachine( idPlayer *driver );
	void					Move( void );
	bool					CheckWalk( float direction );
	void					SetPowered( bool value );
	void					TurnToward( float yaw ) { idealYaw = idMath::AngleNormalize180( yaw ); }
	void					Turn( void );
	void					SetYaw( float yaw );
};

bool etqwWalkerMover::Init( etqwVehicle *v ) {
	vehicle = v;
	const idDict &args = vehicle->spawnArgs;
	idAnimator *animator = vehicle->GetAnimator();

	animator->RemoveOriginOffset( true );
	animator->ClearAllAnims( gameLocal.time, 0 );
	animator->ClearAllJoints();
	animator->PlayAnim( ANIMCHANNEL_TORSO, animator->GetAnim( "base" ), gameLocal.time, 0 );
	animator->CreateFrame( gameLocal.time, true );

	idClipModel *spawnClip = vehicle->GetPhysics()->GetClipModel();
	if ( spawnClip == NULL || !spawnClip->IsTraceModel() ) {
		gameLocal.Warning( "walker '%s': no trace model (mins, maxs)", vehicle->GetName() );
		return false;
	}
	idVec3 origin = vehicle->GetPhysics()->GetOrigin();
	float yaw = vehicle->GetPhysics()->GetAxis().ToAngles().yaw;

	physicsObj.SetSelf( vehicle );
	physicsObj.SetClipModel( new idClipModel( spawnClip ), 1.0f );
	physicsObj.SetMass( args.GetFloat( "mass", "10000" ) );
	physicsObj.SetClipMask( ETQW_MASK_VEHICLESOLID );
	physicsObj.SetOrigin( origin + idVec3( 0.0f, 0.0f, CM_CLIP_EPSILON ) );
	physicsObj.SetRenderAxis( idAngles( 0.0f, yaw, 0.0f ).ToMat3() );
	idVec3 gravity = args.GetVector( "gravityDir", "0 0 -1" );
	float gravityScale;
	if ( args.GetFloat( "gravity", "1066", gravityScale ) ) {
		gravity *= gravityScale;
	} else {
		gravity *= g_gravity.GetFloat();
	}
	physicsObj.SetGravity( gravity );
	physicsObj.SetMaxStepHeight( args.GetFloat( "ik_maxStepSpeed", "1" ) );
	physicsObj.SetContents( ETQW_CONTENTS_VEHICLE );

	stompDamage = Etqw_FindDamage( args.GetString( "dmg_stomp" ) );

	vehicle->SetLightsEnabled( 0, false );
	vehicle->SetLightsEnabled( 1, true );

	for ( int i = 0; i < CS_NUM_STATES; i++ ) {
		stateAnims[ i ] = animator->GetAnim( args.GetString( va( "anim_state_%i", i ) ) );
	}
	input.Zero();
	msec = gameLocal.msec;
	dynamicTurnRate = 0.0f;
	currentYaw = yaw;
	idealYaw = yaw;
	turnScale = 0.0f;
	turnRate = args.GetFloat( "turn_rate" );
	currentState = CS_SPAWN;
	newState = CS_SPAWN;
	newStateTime = 0;
	newStateStartTime = 0;
	fallStartTime = 0;
	powered = false;
	turnOnSpot = args.GetBool( "turn_on_spot" );
	manualCrouch = false;
	startOnLeftLeg = args.GetBool( "start_on_left", "1" );
	walkingGroundPoundForce = args.GetFloat( "ground_pound_walk_force", "10000000" );
	walkingGroundPoundDamageScale = args.GetFloat( "ground_pound_walk_damage_scale", "0.25" );
	walkingGroundPoundRange = args.GetFloat( "ground_pound_walk_range", "384" );
	lastIKPos = origin;
	lastIKTime = 0;
	if ( !args.GetBool( "ik_disabled" ) && ik.InitWalker( vehicle ) ) {
		ik.SetCompressionScale( 0.9f, 0.1f );
	}
	return true;
}

void etqwWalkerMover::UpdateIK( void ) {
	if ( !ik.IsInitialized() ) {
		return;
	}
	bool animating = vehicle->GetAnimator()->IsAnimating( gameLocal.time );
	if ( ( lastIKPos - physicsObj.GetOrigin() ).LengthSqr() > Square( 1.0f ) ) {
		lastIKTime = gameLocal.time;
	}
	if ( animating || ( gameLocal.time - lastIKTime ) < SEC2MS( 0.5f ) ) {
		if ( animating ) {
			lastIKTime = gameLocal.time;
		}
		lastIKPos = physicsObj.GetOrigin();
		if ( ik.EvaluateWalker() ) {
			vehicle->UpdateVisuals();
		}
	}
}

void etqwWalkerMover::OnTeleport( void ) {
	currentYaw = physicsObj.GetAxis().ToAngles().yaw;
	idealYaw = currentYaw;
}

bool etqwWalkerMover::MovingBackwards( void ) const {
	return newState == CS_WALK_BACK_LEFT_LEG || newState == CS_WALK_BACK_RIGHT_LEG || newState == CS_WALK_BACK_LEFT_LEG_START;
}

void etqwWalkerMover::Update( idPlayer *driver, const usercmd_t &cmd, int stepMsec ) {
	msec = stepMsec;
	if ( idMath::Fabs( idMath::AngleNormalize180( physicsObj.GetAxis().ToAngles().yaw - currentYaw ) ) > 0.01f ) {
		OnTeleport();
	}
	input.Set( cmd.forwardmove / 127.0f, cmd.rightmove / 127.0f, cmd.upmove / 127.0f );
	physicsObj.SetStability( !ik.IsInitialized() || ik.IsStable() );
	RunStateMachine( driver );
	Move();
	physicsObj.Evaluate( msec, gameLocal.time );
	UpdateIK();
}

void etqwWalkerMover::Turn( void ) {
	if ( idMath::Fabs( idealYaw - currentYaw ) < 0.01f ) {
		return;
	}
	float rate = IsTurningOnSpot() ? dynamicTurnRate : turnRate;
	float ang = idMath::AngleNormalize180( idealYaw - currentYaw );
	float maxTurn = rate * msec;
	float newAngles;
	if ( ang < -maxTurn ) {
		newAngles = currentYaw - maxTurn;
	} else if ( ang > maxTurn ) {
		newAngles = currentYaw + maxTurn;
	} else {
		newAngles = idealYaw;
	}
	SetYaw( newAngles );
}

void etqwWalkerMover::SetYaw( float yaw ) {
	physicsObj.SetRenderAxis( idAngles( 0.0f, yaw, 0.0f ).ToMat3() );
	currentYaw = yaw;
	vehicle->UpdateVisuals();
}

void etqwWalkerMover::SetPowered( bool value ) {
	if ( powered == value ) {
		return;
	}
	powered = value;
	if ( powered ) {
		vehicle->StartSound( "snd_powerup", SND_CHANNEL_ANY, 0, false, NULL );
		vehicle->StartSound( "snd_engine_start", SND_CHANNEL_ANY, 0, false, NULL );
		vehicle->SetLightsEnabled( 0, true );
		ik.SetCompressionScale( 0.3f, 1.0f );
	} else {
		vehicle->StartSound( "snd_shutdown", SND_CHANNEL_ANY, 0, false, NULL );
		vehicle->StartSound( "snd_engine_stop", SND_CHANNEL_ANY, 0, false, NULL );
		vehicle->SetLightsEnabled( 0, false );
		ik.SetCompressionScale( 0.9f, 1.0f );
	}
}

bool etqwWalkerMover::SetupNextState( controlState_t state, int time, int blendTime ) {
	if ( !stateAnims[ state ] ) {
		return false;
	}
	idAnimator *animator = vehicle->GetAnimator();
	const idAnim *anim = animator->GetAnim( stateAnims[ state ] );
	int length = anim->Length();
	if ( newState == state && newStateTime == time + length ) {
		return true;
	}
	newState = state;
	newStateTime = time + length;
	newStateStartTime = time;
	animator->PlayAnim( ANIMCHANNEL_LEGS, stateAnims[ state ], time, blendTime );

	float scale = 0.0f;
	if ( state == CS_TURN_RIGHT ) {
		scale = -1.0f;
	} else if ( state == CS_TURN_LEFT ) {
		scale = 1.0f;
	}
	if ( scale != 0.0f ) {
		TurnToward( currentYaw + ( scale * turnRate ) );
		dynamicTurnRate = turnRate / length;
	} else {
		TurnToward( currentYaw );
	}

	if ( state == CS_SHUTDOWN ) {
		SetPowered( false );
	} else if ( state == CS_POSED ) {
		SetPowered( true );
	}
	return true;
}

bool etqwWalkerMover::CheckWalk( float direction ) {
	float distance = g_walkerTraceDistance.GetFloat();
	if ( distance <= 0.0f ) {
		return true;
	}
	idVec3 forward = physicsObj.GetAxis()[ 0 ] * direction * distance;
	idVec3 up( 0.0f, 0.0f, physicsObj.GetMaxStepHeight() );
	idClipModel *cm = physicsObj.GetClipModel();
	const idVec3 &origin = physicsObj.GetOrigin();
	trace_t trace;
	gameLocal.clip.TranslationModel( trace, origin, origin + forward, cm, mat3_identity, physicsObj.GetClipMask(), 0, vec3_origin, mat3_identity );
	if ( trace.fraction == 1.0f ) {
		return true;
	}
	gameLocal.clip.TranslationModel( trace, origin + up, origin + up + forward, cm, mat3_identity, physicsObj.GetClipMask(), 0, vec3_origin, mat3_identity );
	if ( trace.fraction == 1.0f ) {
		return true;
	}
	return false;
}

bool etqwWalkerMover::CheckStateExit( void ) {
	if ( newState == CS_FALL ) {
		if ( physicsObj.OnGround() ) {
			SetupNextState( CS_LAND, gameLocal.time, 50 );
			return true;
		}
		return false;
	}
	if ( gameLocal.time - newStateStartTime < 100 ) {
		return false;
	}
	if ( newStateTime - gameLocal.time < 100 ) {
		return false;
	}
	switch ( newState ) {
		case CS_WALK_RIGHT_LEG_START:
		case CS_WALK_LEFT_LEG:
		case CS_WALK_LEFT_LEG_START:
		case CS_WALK_RIGHT_LEG:
			if ( input.x <= 0.0f ) {
				SetupNextState( CS_STAND, gameLocal.time, 250 );
				return true;
			}
			break;
		case CS_WALK_BACK_LEFT_LEG_START:
		case CS_WALK_BACK_LEFT_LEG:
		case CS_WALK_BACK_RIGHT_LEG_START:
		case CS_WALK_BACK_RIGHT_LEG:
			if ( input.x >= 0.0f ) {
				SetupNextState( CS_STAND, gameLocal.time, 250 );
				return true;
			}
			break;
		case CS_TURN_LEFT:
			if ( input.y >= 0.0f ) {
				SetupNextState( CS_STAND, gameLocal.time, 250 );
				return true;
			}
			break;
		case CS_TURN_RIGHT:
			if ( input.y <= 0.0f ) {
				SetupNextState( CS_STAND, gameLocal.time, 250 );
				return true;
			}
			break;
		default:
			break;
	}
	return false;
}

void etqwWalkerMover::RunStateMachine( idPlayer *driver ) {
	if ( newStateTime != 0 ) {
		if ( gameLocal.time < newStateTime ) {
			CheckStateExit();
			return;
		}
		currentState = newState;
		newState = CS_SPAWN;
		newStateTime = 0;
		switch ( currentState ) {
			case CS_WALK_LEFT_LEG:
			case CS_WALK_LEFT_LEG_START:
			case CS_WALK_BACK_LEFT_LEG:
			case CS_WALK_BACK_LEFT_LEG_START:
			case CS_WALK_RIGHT_LEG:
			case CS_WALK_RIGHT_LEG_START:
			case CS_WALK_BACK_RIGHT_LEG:
			case CS_WALK_BACK_RIGHT_LEG_START:
				GroundPound( walkingGroundPoundForce, walkingGroundPoundDamageScale, walkingGroundPoundRange );
				break;
			default:
				break;
		}
	}

	bool alive = vehicle->health > 0;
	bool wantsToCrouch = driver == NULL || manualCrouch || !alive || gameLocal.time < vehicle->empEndTime;

	switch ( currentState ) {
		case CS_SPAWN:
			SetupNextState( CS_SHUTDOWN, gameLocal.time, 50 );
			break;

		case CS_SHUTDOWN:
			if ( !wantsToCrouch ) {
				SetupNextState( CS_POSED, gameLocal.time, 50 );
			}
			break;

		case CS_STAMP:
		case CS_STOMP_END:
		case CS_TURN_LEFT:
		case CS_TURN_RIGHT:
		case CS_WALK_RIGHT_LEG_STOP:
		case CS_WALK_LEFT_LEG_STOP:
		case CS_POSED:
		case CS_STAND:
		case CS_WALK_BACK_LEFT_LEG_STOP:
		case CS_WALK_BACK_RIGHT_LEG_STOP:
		case CS_LAND:
			if ( physicsObj.OnGround() ) {
				fallStartTime = 0;
				if ( wantsToCrouch ) {
					SetupNextState( CS_SHUTDOWN, gameLocal.time, 50 );
				} else {
					if ( input.x > 0.0f && CheckWalk( 1.0f ) ) {
						if ( startOnLeftLeg ) {
							SetupNextState( CS_WALK_LEFT_LEG_START, gameLocal.time, 50 );
						} else {
							SetupNextState( CS_WALK_RIGHT_LEG_START, gameLocal.time, 50 );
						}
					} else if ( input.x < 0.0f && CheckWalk( -1.0f ) ) {
						if ( startOnLeftLeg ) {
							SetupNextState( CS_WALK_BACK_LEFT_LEG_START, gameLocal.time, 50 );
						} else {
							SetupNextState( CS_WALK_BACK_RIGHT_LEG_START, gameLocal.time, 50 );
						}
					} else if ( turnOnSpot ) {
						if ( input.y > 0.0f ) {
							SetupNextState( CS_TURN_RIGHT, gameLocal.time, 50 );
						} else if ( input.y < 0.0f ) {
							SetupNextState( CS_TURN_LEFT, gameLocal.time, 50 );
						}
					}
					if ( input.z > 0.0f ) {
						SetupNextState( CS_STAMP, gameLocal.time, 50 );
					}
				}
			} else {
				if ( fallStartTime == 0 ) {
					fallStartTime = gameLocal.time;
				}
				if ( ( gameLocal.time - fallStartTime ) > SEC2MS( 0.33f ) ) {
					fallStartTime = 0;
					SetupNextState( CS_FALL, gameLocal.time, 50 );
				}
			}
			break;

		case CS_FALL:
			if ( physicsObj.OnGround() ) {
				SetupNextState( CS_LAND, gameLocal.time, 50 );
			}
			break;

		case CS_WALK_RIGHT_LEG_START:
		case CS_WALK_LEFT_LEG:
			if ( wantsToCrouch || input.x <= 0.0f || !CheckWalk( 1.0f ) ) {
				SetupNextState( CS_WALK_RIGHT_LEG_STOP, gameLocal.time, 50 );
			} else {
				SetupNextState( CS_WALK_RIGHT_LEG, gameLocal.time, 50 );
			}
			break;

		case CS_WALK_LEFT_LEG_START:
		case CS_WALK_RIGHT_LEG:
			if ( wantsToCrouch || input.x <= 0.0f || !CheckWalk( 1.0f ) ) {
				SetupNextState( CS_WALK_LEFT_LEG_STOP, gameLocal.time, 50 );
			} else {
				SetupNextState( CS_WALK_LEFT_LEG, gameLocal.time, 50 );
			}
			break;

		case CS_WALK_BACK_LEFT_LEG_START:
		case CS_WALK_BACK_LEFT_LEG:
			if ( wantsToCrouch || input.x >= 0.0f || !CheckWalk( -1.0f ) ) {
				SetupNextState( CS_WALK_BACK_RIGHT_LEG_STOP, gameLocal.time, 50 );
			} else {
				SetupNextState( CS_WALK_BACK_RIGHT_LEG, gameLocal.time, 50 );
			}
			break;

		case CS_WALK_BACK_RIGHT_LEG_START:
		case CS_WALK_BACK_RIGHT_LEG:
			if ( wantsToCrouch || input.x >= 0.0f || !CheckWalk( -1.0f ) ) {
				SetupNextState( CS_WALK_BACK_LEFT_LEG_STOP, gameLocal.time, 50 );
			} else {
				SetupNextState( CS_WALK_BACK_LEFT_LEG, gameLocal.time, 50 );
			}
			break;

		case CS_STOMP_START:
			SetupNextState( CS_STOMP_END, gameLocal.time, 50 );
			break;

		default:
			break;
	}
}

void etqwWalkerMover::Move( void ) {
	if ( powered && !IsTurningOnSpot() ) {
		float lerpScale = physicsObj.OnGround() ? 0.05f : 0.1f;
		float turning = 0.0f;
		if ( input.y ) {
			turning = MS2SEC( msec ) * turnRate;
			if ( input.y > 0.0f ) {
				turning *= -1;
			}
			if ( MovingBackwards() ) {
				turning *= -1;
			}
		}
		turnScale = turnScale + ( ( turning - turnScale ) * lerpScale );
		TurnToward( currentYaw + turnScale );
	} else {
		turnScale = 0.0f;
	}

	if ( input.z > 0.0f ) {
		manualCrouch = false;
	} else if ( input.z < 0.0f ) {
		manualCrouch = true;
	}

	idVec3 delta;
	vehicle->GetAnimator()->GetDelta( gameLocal.time - msec, gameLocal.time, delta );
	delta = physicsObj.GetAxis() * delta;
	physicsObj.SetDelta( delta );

	Turn();
}

void etqwWalkerMover::GroundPound( float force, float damageScale, float range ) {
	if ( stompDamage == NULL || damageScale <= 0.0f ) {
		return;
	}
	idBounds bounds = physicsObj.GetBounds();
	bounds[ 1 ][ 2 ] = bounds[ 0 ][ 2 ] + 64.0f;
	bounds[ 0 ][ 2 ] -= 32.0f;
	bounds.TranslateSelf( physicsObj.GetOrigin() );

	idEntity *attacker = vehicle->GetDriver();
	if ( attacker == NULL ) {
		attacker = vehicle;
	}
	const int MAX_GROUND_POUND_ENTITIES = 128;
	idEntity *entities[ MAX_GROUND_POUND_ENTITIES ];
	int count = gameLocal.clip.EntitiesTouchingBounds( bounds, ETQW_MASK_VEHICLESOLID | CONTENTS_CORPSE, entities, MAX_GROUND_POUND_ENTITIES );
	for ( int i = 0; i < count; i++ ) {
		idEntity *ent = entities[ i ];
		if ( ent == vehicle || ent->entityNumber == ENTITYNUM_WORLD ) {
			continue;
		}
		float scale = damageScale;
		if ( Etqw_EntityAllegiance( vehicle, ent ) == WALKER_TA_FRIEND ) {
			scale *= 0.25f;
		}
		Etqw_ApplyDamage( ent, vehicle, attacker, physicsObj.GetGravityNormal(), stompDamage, scale, NULL );
	}
}

etqwVehicleMover *Etqw_CreateWalkerMover( void ) {
	return new etqwWalkerMover;
}
