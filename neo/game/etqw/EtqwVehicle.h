#ifndef __GAME_ETQW_VEHICLE_H__
#define __GAME_ETQW_VEHICLE_H__

#include "framework/DeclManager.h"
#include "physics/Physics_RigidBodyMultiple.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwVehicleView.h"
#include "etqw/EtqwVehicleWeapon.h"
#include "etqw/EtqwDamage.h"

namespace etqwScript {
class sdScriptHelper;
}

const int ETQW_MASK_VEHICLESOLID	= CONTENTS_SOLID | CONTENTS_VEHICLECLIP | CONTENTS_BODY;
const int ETQW_CONTENTS_VEHICLE		= CONTENTS_SOLID | CONTENTS_VEHICLECLIP | CONTENTS_IKCLIP;

class idDeclEtqwVehicleScript : public idDecl {
public:
	typedef struct part_s {
		idStr				type;
		idStr				name;
		idDict				data;
	} part_t;

	virtual size_t			Size( void ) const { return sizeof( idDeclEtqwVehicleScript ); }
	virtual const char *	DefaultDefinition( void ) const { return "{ }"; }
	typedef struct position_s {
		idStr				name;
		idStr				hudName;
		idDict				data;
		idList<etqwViewParms_t>	views;
		idList<etqwVehicleWeaponInfo_t> weapons;
		idStrList			ikTypes;
		idList<idDict>		ikParms;
		idList<etqwAngleClamp_t> ikClampYaw;
		idList<etqwAngleClamp_t> ikClampPitch;
		mutable int			oldCameraMode[ MAX_CLIENTS ];
	} position_t;

	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	int						NumParts( const char *type ) const;
	const idDict *			FindPart( const char *type ) const;

	idList<part_t>			parts;
	idList<position_t>		positions;
	idStrList				exitJoints;

private:
	bool					ParsePosition( idLexer &src, position_t &position );
};

void						Etqw_RegisterVehicleDecls( void );

typedef struct etqwVehicleInput_s {
	float					force;
	float					leftSpeed;
	float					rightSpeed;
	float					steerAngle;
	bool					braking;
	bool					handBraking;
} etqwVehicleInput_t;

class etqwVehicle;

class etqwVehicleIKSystem {
public:
	virtual					~etqwVehicleIKSystem( void ) { }
	virtual bool			Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms );
	virtual void			Update( void ) = 0;
	virtual idPlayer *		GetPlayer( void );
	virtual bool			IsSteering( void ) const { return false; }

	static etqwVehicleIKSystem *Alloc( const char *type );

protected:
	etqwVehicle *			vehicle;
	int						position;
	etqwAngleClamp_t		clampYaw;
	etqwAngleClamp_t		clampPitch;
	etqwVehicleWeapon *		weapon;

	bool					GetPlayerView( idPlayer *player, idVec3 &origin, idMat3 &axis );
};

class etqwVehicleSuspension {
public:
	virtual					~etqwVehicleSuspension( void ) { }
	virtual bool			UpdateIKJoints( idAnimator *animator, float offset ) = 0;

	static etqwVehicleSuspension *Create( etqwVehicle *vehicle, jointHandle_t wheelJoint, const idDict &info );
};

class etqwVehicleWheel {
public:
							etqwVehicleWheel( void );
							~etqwVehicleWheel( void );

	void					Init( etqwVehicle *parent, const idDict &data );
	void					TrackWheelInit( etqwVehicle *parent, const idDict &track, int index );

	void					UpdatePrePhysics( const etqwVehicleInput_t &input );
	void					UpdateSuspension( const etqwVehicleInput_t &input );
	void					UpdateMotor( const etqwVehicleInput_t &input, float inputMotorForce );
	void					UpdatePostPhysics( const etqwVehicleInput_t &input );
	int						EvaluateContacts( contactInfo_t *list, contactInfoExt_t *listExt, int max );
	bool					UpdateIK( idAnimator *animator );

	const char *			GetName( void ) const { return name.c_str(); }
	bool					IsGrounded( void ) const { return grounded; }
	bool					NoPhysics( void ) const { return noPhysics; }
	bool					IsHidden( void ) const { return hidden; }
	void					SetHidden( bool value );
	float					GetOffset( void ) const { return wheelOffset; }
	const trace_t &			GetGroundTrace( void ) const { return groundTrace; }

private:
	etqwVehicle *			parent;
	idStr					name;
	jointHandle_t			joint;
	idVec3					baseOrg;
	idMat3					baseAxes;
	idVec3					baseOrgOffset;
	idVec3					rotationAxis;
	idClipModel *			wheelModel;
	etqwVehicleSuspension *	suspension;

	bool					hasSteering;
	bool					inverseSteering;
	bool					noPhysics;
	bool					hasDrive;
	bool					noRotation;
	bool					slowsOnLeft;
	bool					slowsOnRight;
	bool					setSteering;
	bool					hasHandBrake;
	bool					isLeftWheel;
	bool					onTrack;
	bool					hidden;

	bool					grounded;
	bool					rested;
	bool					visualChanged;

	float					radius;
	float					angle;
	float					steerAngle;
	float					steerScale;
	float					rotationSpeed;
	float					wheelOffset;
	idMat3					frictionAxes;
	idVec3					normalFriction;
	idVec3					currentFriction;
	float					brakingForce;
	float					handBrakeSlipScale;
	float					maxSlip;
	float					motorForce;
	float					motorSpeed;
	float					suspensionForce;
	float					suspensionVelocity;
	idDict					traction;

	struct {
		float				upTrace;
		float				downTrace;
		float				totalDist;
		float				kCompress;
		float				damping;
		float				velocityScale;
		float				maxRestVelocity;
		float				base;
		float				range;
		float				slowScale;
		float				slowScaleSpeed;
		float				hardStopScale;
		bool				aggressiveDampening;
		bool				alternateSuspensionModel;
	} suspensionInfo;

	trace_t					groundTrace;

	void					CommonInit( const idDict &data );
	void					CalcForces( float &maxForce, float &velocity );
	void					UpdateFriction( const etqwVehicleInput_t &input );
	float					GetLinearSpeed( void ) const;
	float					GetTraction( void ) const;
};

class etqwVehicleCockpit : public idAnimatedEntity {
public:
	CLASS_PROTOTYPE( etqwVehicleCockpit );

	void					Spawn( void );
	void					Setup( etqwVehicle *vehicle, idPlayer *player, const char *scriptObject );
	void					UpdateCockpit( const idVec3 &move, bool braking, bool firing );
	virtual idEntity *		GetInterpolationParent( void ) const;

private:
	enum { COCKPIT_BASIC, COCKPIT_HUSKY, COCKPIT_STEERING, COCKPIT_HOG };

	etqwVehicle *			vehicle;
	jointHandle_t			attachJoint;
	idVec3					offset;
	idVec3					largeFov;
	int						type;
	int						steerState;
	bool					isBraking;
	bool					isFiring;
	float					oldSteer;
	float					wheelAngle;
	float					leverAngle;
	int						steerBlendMsec;

	void					PlayAnimOn( int channel, const char *animName, int blendMsec, bool cycle );
	void					SetAnimFrameOn( int channel, const char *animName, float frame );
	int						AnimFrames( const char *animName );
};

class etqwVehicleMotor {
public:
	virtual					~etqwVehicleMotor( void ) { }
	virtual bool			Init( etqwVehicle *vehicle, const idDeclEtqwVehicleScript *script ) = 0;
	virtual void			UpdatePrePhysics( idPlayer *driver, bool engineRunning ) = 0;
	virtual void			UpdatePostPhysics( void ) { }
	virtual int				EvaluateContacts( contactInfo_t *list, contactInfoExt_t *listExt, int max ) { return 0; }
	virtual int				AddCustomConstraints( constraintInfo_t *list, int max ) { return 0; }
	virtual bool			RestNeedsGround( void ) const { return true; }
	virtual bool			UpdateVisuals( idAnimator *animator ) { return false; }
	virtual bool			ReplacesWheelInput( void ) const { return true; }
	virtual bool			KeepsAwake( void ) const { return false; }
	virtual void			CheckWater( const idClipModel *water ) { }
	virtual float			GetCollective( void ) const { return 0.0f; }
	virtual bool			EngineSoundsOff( bool defaultOff ) const { return defaultOff; }
	virtual bool			GetLandingGearDown( void ) const { return true; }
	virtual void			OnPlayerEntered( idPlayer *player ) { }
	virtual void			OnPlayerExited( idPlayer *player ) { }

	static etqwVehicleMotor *Create( const char *control );
};

typedef etqwVehicleMotor *( *etqwVehicleMotorAlloc_t )( void );

enum {
	ETQW_SND_ENGINE = 10,
	ETQW_SND_VEHICLE = 200,
	ETQW_SND_VEHICLE_IDLE,
	ETQW_SND_VEHICLE_START,
	ETQW_SND_VEHICLE_STOP,
	ETQW_SND_VEHICLE_BRAKE,
	ETQW_SND_VEHICLE_ENTER,
	ETQW_SND_VEHICLE_EXIT,
	ETQW_SND_VEHICLE_POWERUP,
	ETQW_SND_VEHICLE_POWERDOWN,
	ETQW_SND_VEHICLE_DEATH,
	ETQW_SND_VEHICLE_DISABLE,
	ETQW_SND_VEHICLE_OVERDRIVE,
	ETQW_SND_VEHICLE_SKID,
	ETQW_SND_VEHICLE_MISC,
	ETQW_SND_VEHICLE_RADIO,
	ETQW_SND_VEHICLE_ALARM,
	ETQW_SND_VEHICLE_OFFROAD,
	ETQW_SND_VEHICLE_DRIVE,
	ETQW_SND_VEHICLE_DRIVE2,
	ETQW_SND_VEHICLE_DRIVE3,
	ETQW_SND_VEHICLE_DRIVE4,
	ETQW_SND_VEHICLE_DRIVE5,
	ETQW_SND_VEHICLE_HORN = 228,
	ETQW_SND_VEHICLE_REV,
	ETQW_SND_VEHICLE_JUMP,
	ETQW_SND_VEHICLE_INTERIOR = 250,
	ETQW_SND_VEHICLE_INTERIOR_IDLE,
	ETQW_SND_VEHICLE_INTERIOR_START,
	ETQW_SND_VEHICLE_INTERIOR_STOP,
	ETQW_SND_VEHICLE_INTERIOR_POWERUP,
	ETQW_SND_VEHICLE_INTERIOR_POWERDOWN,
	ETQW_SND_VEHICLE_INTERIOR_OFFROAD,
	ETQW_SND_VEHICLE_INTERIOR_DRIVE,
	ETQW_SND_VEHICLE_INTERIOR_DRIVE2,
	ETQW_SND_VEHICLE_INTERIOR_DRIVE3
};

class etqwVehicleSoundControl {
public:
							etqwVehicleSoundControl( void ) { owner = NULL; }
	virtual					~etqwVehicleSoundControl( void ) { }

	virtual void			OnPlayerEntered( idPlayer *player, int position ) { }
	virtual void			OnPlayerExited( idPlayer *player, int position ) { }
	virtual void			OnSurfaceTypeChanged( const char *surfaceType ) { }
	virtual void			OnEMPStateChanged( void ) { }
	virtual void			OnWeaponEMPStateChanged( void ) { }
	virtual void			Init( etqwVehicle *vehicle ) { owner = vehicle; }
	virtual void			Update( void ) = 0;

	static etqwVehicleSoundControl *Alloc( const char *name );

protected:
	etqwVehicle *			owner;

	bool					InWater( void ) const;
	bool					Submerged( void ) const;
	void					StartSound( const char *key, int channel );
	void					StopSound( int channel );
	void					FadeSound( int channel, float to, float over );
	void					SetChannelVolume( int channel, float volume );
	void					SetChannelPitchShift( int channel, float pitchShift );
};

class etqwWakeParms {
public:
	static const int		MAX_POINTS = 4;

	void					ParseFromDict( const idDict &args );

	const idMaterial *		centerMat;
	const idMaterial *		edgeMat;
	idVec2					centerWidths;
	idVec2					edgeWidths;
	idVec2					centerScales;
	idVec2					edgeScales;
	idVec2					centerTexCoord;
	idVec2					edgeTexCoord;
	int						maxVisDist;
	int						numPoints;
	idVec3					points[ MAX_POINTS ];
	idVec3					normals[ MAX_POINTS ];
	bool					noWake;
};

unsigned int				Etqw_AllocateWake( const etqwWakeParms &parms );
bool						Etqw_UpdateWake( unsigned int handle, const idVec3 &forward, const idVec3 &origin, const idMat3 &axis );
void						Etqw_WakesThink( void );
void						Etqw_WakesShutdown( void );

class etqwAntiPitch {
public:
	void					Init( etqwVehicle *vehicle, const idDict &data );
	void					UpdatePrePhysics( void );
	int						AddCustomConstraints( constraintInfo_t *list, int max );

private:
	etqwVehicle *			parent;
	bool					active;
	float					currentStrength;
	float					startAngle;
	float					endAngle;
	float					strength;
	bool					needsGround;
};

class etqwVehicleThruster {
public:
	void					Init( etqwVehicle *vehicle, const idDict &data );
	void					UpdatePrePhysics( float flightCeilingLower, float flightCeilingUpper );
	void					CheckWater( const idClipModel *water );
	void					SetThrust( float thrust ) { thrustScale = thrust; }
	float					GetThrust( void ) const { return thrustScale; }
	bool					IsInWater( void ) const { return inWater; }
	const char *			GetName( void ) const { return name.c_str(); }

private:
	etqwVehicle *			parent;
	idStr					name;
	idVec3					direction;
	idVec3					fixedDirection;
	idVec3					origin;
	bool					needWater;
	bool					inWater;
	float					thrustScale;
	float					reverseScale;
};

class etqwVehicleMover {
public:
	virtual					~etqwVehicleMover( void ) { }
	virtual bool			Init( etqwVehicle *vehicle ) = 0;
	virtual idPhysics *		GetPhysics( void ) = 0;
	virtual void			Update( idPlayer *driver, const usercmd_t &cmd, int msec ) = 0;
	virtual bool			OnGround( void ) const = 0;
	virtual void			OnTeleport( void ) { }
	virtual bool			InSiegeMode( void ) const { return false; }
	virtual float			GetChargeFraction( void ) const { return 1.0f; }
	virtual void			GroundPound( float force, float damageScale, float range ) { }
	virtual bool			HasJumped( void ) const { return false; }
};

etqwVehicleMover *			Etqw_CreateJetPackMover( void );
etqwVehicleMover *			Etqw_CreateWalkerMover( void );

class etqwVehicleMotorType {
public:
							etqwVehicleMotorType( const char *control, etqwVehicleMotorAlloc_t alloc );

	const char *			control;
	etqwVehicleMotorAlloc_t	alloc;
	etqwVehicleMotorType *	next;
};

class etqwVehiclePart : public idClass {
public:
	CLASS_PROTOTYPE( etqwVehiclePart );

							etqwVehiclePart( void );
	virtual					~etqwVehiclePart( void );

	void					Init( etqwVehicle *vehicle, int index, const char *typeName );
	etqwVehicle *			GetVehicle( void ) const { return vehicle; }
	int						GetIndex( void ) const { return index; }
	virtual etqwScript::idScriptObject*	GetEtqwScriptObject( void ) const { return scriptObject; }
	void					CallScript( const char *name, etqwScript::sdScriptHelper &helper );

private:
	etqwVehicle *			vehicle;
	int						index;
	etqwScript::idScriptObject*	scriptObject;
};

class etqwVehicle : public etqwProp, public sdRigidBodyMultipleOwner {
public:
	CLASS_PROTOTYPE( etqwVehicle );

							etqwVehicle( void );
	virtual					~etqwVehicle( void );

	void					Spawn( void );
	void					SetTeamName( const char* name ) { team = name; spawnArgs.Set( "team", name ); }
	virtual void			Think( void );
	virtual void			PresentInterpolated( const idVec3 &origin, const idMat3 &axis );
	virtual void			WriteToSnapshot( idBitMsgDelta &msg ) const;
	virtual void			ReadFromSnapshot( const idBitMsgDelta &msg );
	virtual void			ClientPredictionThink( void );

	virtual int				EvaluateOwnerContacts( contactInfo_t *list, contactInfoExt_t *extList, int max );
	virtual int				AddCustomConstraints( constraintInfo_t *list, int max );
	virtual bool			RestNeedsGround( void ) const { return motor == NULL || motor->RestNeedsGround(); }
	virtual void			CheckWater( const idClipModel *water );

	void					Use( idPlayer *player );
	const char *			GetTeam( void ) const { return team.c_str(); }
	void					OnTeleport( void );
	bool					GetDriverView( idVec3 &origin, idMat3 &axis, float fovX, float fovY );
	void					CycleCamera( void );
	int						RememberedCameraMode( idPlayer *player, int position, int numViews ) const;
	bool					DriverViewIsThirdPerson( void ) const;
	bool					GetRiderTransform( idPlayer *player, idVec3 &origin, idMat3 &axis );

	sdPhysics_RigidBodyMultiple *GetRBPhysics( void ) { return &physicsObj; }
	int						GetStepMsec( void ) const { return stepMsec; }
	int						GetNumPhysicsWheels( void ) const { return numPhysicsWheels; }
	int						GetPartBody( int partIndex ) const { return partIndex >= 0 && partIndex < partBody.Num() ? partBody[ partIndex ] : -1; }
	const idDeclEtqwVehicleScript *GetVehicleScript( void ) const { return vehicleScript; }
	const idVec3 &			GetDriverMove( void ) const { return driverMove; }
	etqwVehicleMotor *		GetMotor( void ) const { return motor; }
	etqwVehicleMover *		GetMover( void ) const { return mover; }
	const idAngles &		GetDriverViewAngles( void ) const { return driverView.viewAngles; }
	idPlayer *				GetDriver( void ) const { return driver.GetEntity(); }
	void					KickDriver( void );
	bool					GetRouteWarning( void ) const { return routeWarningEndTime != 0; }
	const char *			GetSurfaceTypeName( void ) const;
	etqwScript::idScriptObject *GetDriveObjectScript( const char *name ) const;
	void					SetLightsEnabled( int group, bool enabled );
	bool					HasGroundContacts( void ) const;
	bool					IsPartHidden( int index ) const { return index >= 0 && index < partStates.Num() && partStates[ index ].hidden; }
	virtual void			Damage( idEntity *inflictor, idEntity *attacker, const idVec3 &dir, const char *damageDefName, const float damageScale, const int location );
	virtual bool			Collide( const trace_t &collision, const idVec3 &velocity );
	virtual void			CollideFatal( idEntity *other );
	virtual bool			IsSquisher( void ) const;
	bool					IgnoresCollisionDamage( const idVec3 &direction ) const { return ramming && direction * GetPhysics()->GetAxis()[ 0 ] > 0.7f; }
	virtual int				GetPlayerExitTime( const idEntity *player ) const;
	void					SetDamageDealtScale( float scale ) { collideDamageDealtScale = scale; }
	const etqwDamage_t *	GetCollideDamage( void ) const { return collideDamage; }
	void					UpdateEngine( bool disabled );
	bool					IsAmphibious( void ) const { return spawnArgs.GetBool( "amphibious" ); }
	bool					IsWeaponEMPed( void ) const { return gameLocal.time < weaponEmpEndTime; }
	float					GetWaterFraction( void ) const { return hasPhysics && mover == NULL ? physicsObj.InWater() : 0.0f; }
	const etqwVehicleInput_t &GetInput( void ) const { return input; }
	void					GetSoundInput( float &forward, float &right ) const;
	const char *			GetGroundSurfaceType( void ) const;

private:
	typedef struct track_s {
		idList<etqwVehicleWheel *> wheels;
	} track_t;

	const idDeclEtqwVehicleScript *vehicleScript;
	etqwVehicleMotor *		motor;
	etqwVehicleMover *		mover;
	sdPhysics_RigidBodyMultiple physicsObj;
	bool					hasPhysics;
	idList<etqwVehicleWheel *> wheels;
	idList<track_t>			tracks;
	int						numPhysicsWheels;
	int						stepAccum;
	int						stepMsec;
	bool					emptyAlwaysBrakes;
	bool					trackedControl;

	typedef struct vehicleLight_s {
		renderLight_t		renderLight;
		qhandle_t			handle;
		jointHandle_t		joint;
		idVec3				offset;
		int					group;
		bool				brake;
		bool				standard;
		bool				enabled;
		bool				on;
	} vehicleLight_t;
	idList<vehicleLight_t>	lights;
	int						lastBrakeTime;

	typedef struct vehiclePart_s {
		bool				isPart;
		bool				hidden;
		bool				noAutoHide;
		bool				isWheel;
		int					health;
		int					maxHealth;
		float				damageScale;
		jointHandle_t		joint;
		idBounds			bounds;
		int					oldContents;
		int					oldClipMask;
		etqwVehicleWheel *	wheel;
		etqwVehiclePart *	scripted;
	} vehiclePart_t;
	idList<vehiclePart_t>	partStates;
	int						waterSeenTime;
	float					waterLevel;
	bool					waterInWater;
	idEntityPtr<idEntity>	waterWake;
	etqwWakeParms			wakeParms;
	int						wakeHandle;
	void					UpdateWaterEffects( void );
	etqwVehicleSoundControl *soundControl;
	bool					soundEMPed;
	bool					soundWeaponEMPed;
	idStr					soundSurfaceType;
	void					UpdateSoundControl( void );
	typedef struct engineSound_s {
		idStr				sound;
		float				lowDB;
		float				highDB;
		float				lowRev;
		float				highRev;
		float				leadIn;
		float				leadOut;
		float				minFreqshift;
		float				maxFreqshift;
		float				fsStart;
		float				fsStop;
		bool				enabled;
		float				volume;
		float				pitchShift;
	} engineSound_t;
	idList<engineSound_t>	engineSounds;
	float					enginePreviousSpeed;
	const etqwDamage_t *	collideDamage;
	const etqwDamage_t *	collideFatalDamage;
	float					collideDotLimit;
	float					collideDamageDealtScale;
	int						nextSelfCollisionTime;
	void					SetupEngineSounds( void );
	void					UpdateInteriorSound( void );
	bool					UpdateShowWake( void ) const;
	idList<int>				partOrder;
	void					SetupParts( void );
	void					GetPartTransform( int index, idVec3 &origin, idMat3 &axis );
	void					GetPartBounds( int index, idBounds &bounds ) const;
	int						PartForCollision( const trace_t &collision );
	void					DamagePart( int index, int damage, idEntity *attacker );
	void					DetachPart( int index, bool createDebris, bool decay );
	void					ReattachPart( int index );
	int						lastOccupiedTime;
	idEntityPtr<idPlayer>	lastOccupant;
	int						decayTime;
	float					decayDistance;
	bool					timeoutEnabled;
	bool					decaying;
	bool					netDecaying;
	idList<bool>			netPartHidden;
	idList<bool>			netPartApplied;
	bool					netPartsSynced;
	void					ApplyNetPartStates( void );
	int						netTeamIndex;
	idList< idEntityPtr<idPlayer> > netOccupantsApplied;
	int						swapFromPosition;
	void					ApplyNetOccupants( void );
	void					OnOccupantEntered( idPlayer *player, int position, int oldPosition );
	void					OnOccupantExited( idPlayer *player, int position );
	bool					showedDecayTooltip;
	int						deathThroeHealth;
	bool					deathThroes;
	bool					ramming;
	idEntityPtr<idEntity>	ramModel;
	void					UpdateRam( bool canThrust );
	int						playerExitTimes[ MAX_CLIENTS ];
	int						careenStartTime;
	float					careenCollideScale;
	bool					locked;
	bool					suspensionDisabled;
	idList<int>				partBody;
	idEntityPtr<idEntity>	routeTracker;
	idList<idVec3>			routePoints;
	idList<bool>			routeAirDrop;
	int						routeBest;
	int						routeCurrent;
	bool					routePositionWarning;
	int						routeKickDistance;
	int						routeWarningEndTime;
	bool					routeWarningTimeout;
	void					UpdateRoute( void );
	int						lastHealth;
	void					UpdateDecay( void );
	void					UpdateDeathThroes( void );
	void					HandleCollision( const trace_t &collision, float velocity );
	void					SpawnPartDebris( const idDict &part, bool decay );
public:
	void					DetachParts( int mask, int side, bool decay );
	void					ResetDecayTime( void );
	void					SetTimeoutEnabled( bool enabled ) { timeoutEnabled = enabled; }
	void					SetDeathThroeHealth( int amount ) { deathThroeHealth = amount; }
	int						GetDeathThroeHealth( void ) const { return deathThroeHealth; }
	bool					InDeathThroes( void ) const { return deathThroes; }
	bool					IsCareening( void ) const { return careenStartTime > 0; }
	int						GetCareeningTime( void ) const { return gameLocal.time - careenStartTime; }
	void					SetCareening( int startTime ) { careenStartTime = startTime; }
	float					CareeningCollideScale( void ) const { return careenCollideScale; }
	void					SetCareeningCollideScale( float scale ) { careenCollideScale = scale; }
	void					SetLocked( bool value ) { locked = value; }
	void					SetSuspensionDisabled( bool value ) { suspensionDisabled = value; }
	bool					IsSuspensionDisabled( void ) const { return suspensionDisabled; }
	void					SetPartEnabled( const char *partName, bool enabled );
	void					SetTrackerEntity( idEntity *tracker );
	bool					EnterFromScript( idPlayer *player );

	int						GetNumPositions( void ) const { return seats.Num(); }
	idPlayer *				GetPositionPlayer( int index ) const;
	int						GetPlayerPosition( const idPlayer *player ) const;
	bool					GetPositionViewRay( int index, idVec3 &origin, idMat3 &axis ) const;
	idPlayer *				GetWeaponPlayer( const etqwVehicleWeapon *weapon ) const;
	etqwVehicleWeapon *		FindWeapon( const char *weaponName ) const;
	const idAngles &		GetPositionViewAngles( int index ) const { return index == 0 ? driverView.viewAngles : seats[ index ].view.viewAngles; }
	const etqwViewParms_t *	GetPositionViewParms( int index ) const;
	int						GetRouteWarningEndTime( void ) const { return routeWarningEndTime; }
	bool					GetRoutePositionWarning( void ) const { return routePositionWarning; }
	int						GetRouteKickDistance( void ) const { return routeKickDistance; }
	void					SwapPosition( idPlayer *player );
	void					SelectWeapon( idPlayer *player, int index );
	bool					SelectWeaponByName( idPlayer *player, const char *weaponName );
	int						GetNumWeapons( void ) const { return weaponList.Num(); }
	etqwVehicleWeapon *		GetWeapon( int index ) const { return index >= 0 && index < weaponList.Num() ? weaponList[ index ] : NULL; }
	etqwVehicleWeapon *		GetActiveWeapon( const idPlayer *player ) const;
	bool					GetPassengerView( idPlayer *player, idVec3 &origin, idMat3 &axis, float fovX, float fovY, bool &thirdPerson );
	bool					IsEmpty( void ) const;
	idPlayer *				GetLastOccupant( void ) const { return lastOccupant.GetEntity(); }
	void					Decayed( void );
	bool					IsDecaying( void ) const { return decaying; }
	void					EjectAll( bool kill );
	void					CyclePassengerCamera( idPlayer *player );
	bool					ExitPlayer( idPlayer *player, bool force ) { return Exit( player, force ); }
	void					OnPain( int damage, const idVec3 &dir, bool noDirection );
	idVec3					lastDamageDir;

	bool					weaponsDisabled;
	int						empEndTime;
	bool					immobilized;
	int						weaponEmpEndTime;
	float					armor;
	float					steerVisualAngle;
	int						lastRepairedPart;
	int						bannedUntil[ MAX_CLIENTS ];
	bool					IsEMPed( void ) const { return gameLocal.time < empEndTime; }
	bool					HasDetachedParts( void ) const;
	int						Repair( int repair );
	void					DamageParts( idEntity *attacker, float damage, bool noScale, const trace_t &collision );
	bool					GetLastRepairOrigin( idVec3 &origin );
private:
	typedef struct seat_s {
		idEntityPtr<idPlayer>	player;
		jointHandle_t			attachJoint;
		idList<etqwVehicleView *> views;
		int						viewIndex;
		etqwDriverView_t		view;
		idAngles				playerAngles;
		bool					showPlayer;
		idStr					playerAnim;
		int						riderState;
		idList<int>				weapons;
		int						weaponIndex;
		bool					hasSteeringIK;
	} seat_t;
	idList<seat_t>			seats;
	idList<etqwVehicleWeapon *> weaponList;
	void					SetupSeats( void );
	void					ClearSeats( void );
	bool					EnterSeat( idPlayer *player, int index );
	void					LeaveSeat( int index );
	void					SeatWeaponsChanged( int index );
	bool					UpdateWeapons( void );
	void					UpdateSeatRiders( void );
	void					MoveRiders( void );
	void					UpdateIKSystems( void );
	idList<etqwVehicleIKSystem *> ikSystems;
private:
	void					SetupLights( void );
	void					UpdateLights( void );
	float					emptyBrakeSpeed;
	etqwVehicleInput_t		input;

	idStr					team;

	idEntityPtr<idPlayer>	driver;
	jointHandle_t			attachJoint;
	bool					enginePowered;
	bool					newEnginePowered;
	int						newEngineStateTime;

	const idDeclTable *		gearForceTable;
	const idDeclTable *		gearSpeedTable;
	float					powerCurveScale;
	float					overDriveFactor;
	float					steeringAngle;
	float					forwardSteerSpeed;
	float					reverseSteerSpeed;
	float					minSteerCenteringSpeed;
	float					maxSteerCenteringSpeed;
	float					airSteerCenteringSpeed;
	float					maxSteerCenteringThreshold;
	float					reverseSteerAngleScale;
	float					desiredDirection;
	jointHandle_t			handleBarsJoint;
	float					handleBarsAngle;

	bool					hasAntiRoll;
	bool					antiRollActive;
	float					antiRollStart;
	float					antiRollEnd;
	float					antiRollStrength;
	float					antiRollCurrent;
	bool					antiRollNeedsGround;

	idList<etqwVehicleView *> driverViews;
	int						driverViewIndex;
	etqwDriverView_t		driverView;
	idAngles				driverPlayerAngles;

	bool					SetupPhysics( void );
	bool					SetupMover( const char *spawnClass );
	void					RunMover( void );
	void					SetupControl( void );
	void					SetupEmptyInput( void );
	void					SetupDriverInput( idPlayer *player );
	void					SetTrackedSpeed( const idVec3 &directions, float gearSpeed, float gearForce, bool thrusters );
	float					UpdateSteering( const idVec3 &directions, float speedKPH, float absSpeedKPH, bool handBraking );
	void					RunEngineState( void );
	bool					EngineRunning( void ) const;
	void					UpdateAntiRoll( void );
	void					RunVehiclePhysics( void );
	void					UpdateTrack( track_t &track );
	void					UpdateHandleBars( void );
	etqwVehicleView *		CurrentDriverView( void ) const { return driverViewIndex >= 0 && driverViewIndex < driverViews.Num() ? driverViews[ driverViewIndex ] : NULL; }
	void					UpdateDriverViewVisuals( void );
	void					UpdateCockpit( void );
	void					HideCockpitSurfaces( const idDict *cockpitDef, bool hide );

	idEntityPtr<etqwVehicleCockpit> cockpit;
	bool					showCockpits;

	idClipModel *			combatModel;
	void					LinkCombat( void );

	bool					showRider;
	idStr					riderAnim;
	int						riderState;
	void					UpdateRider( void );
	idVec3					driverMove;

	bool					Enter( idPlayer *player );
	bool					Exit( idPlayer *player, bool force );
	bool					FindExitPoint( idPlayer *player, idVec3 &point, idMat3 &exitAxis, jointHandle_t seatJoint );
};

bool						Etqw_PlayerUseVehicle( idPlayer *player );
bool						Etqw_PlayerVehicleView( idPlayer *player, idVec3 &origin, idMat3 &axis, float fovX, float fovY, bool &thirdPerson );
bool						Etqw_PlayerRiderTransform( idPlayer *player, idVec3 &origin, idMat3 &axis );
bool						Etqw_PlayerVehicleCamera( idPlayer *player );
bool						Etqw_PlayerVehicleSensitivity( idPlayer *player, float &scaleX, float &scaleY );
bool						Etqw_PlayerVehicleSwapPosition( idPlayer *player );
bool						Etqw_PlayerVehicleSelectWeapon( idPlayer *player, int index );
void						Etqw_ClientDebrisThink( void );

#endif
