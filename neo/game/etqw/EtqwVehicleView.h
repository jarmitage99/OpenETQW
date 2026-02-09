#ifndef __GAME_ETQW_VEHICLEVIEW_H__
#define __GAME_ETQW_VEHICLEVIEW_H__

class etqwVehicle;
class idPlayer;
class idAnimatedEntity;

class idSoundShader;

typedef struct etqwAngleClamp_s {
	bool					enabled;
	bool					limitRate;
	idVec2					extents;
	idVec2					rate;
	float					filter;
	const idSoundShader *	sound;

	void					Clear( void ) { enabled = false; limitRate = false; extents.Zero(); rate.Zero(); filter = 0.0f; sound = NULL; }
} etqwAngleClamp_t;

typedef struct etqwViewParms_s {
	idStr					type;
	idStr					eyes;
	idStr					eyePivot;
	bool					allowDamping;
	bool					hideVehicle;
	bool					followPitch;
	bool					followYaw;
	bool					thirdPerson;
	bool					autoCenter;
	bool					showCockpit;
	bool					isInterior;
	bool					matchPrevious;
	bool					tophatRequired;
	bool					showCrosshairInThirdPerson;
	bool					hideDecoyInfo;
	bool					showTargetingInfo;
	idStr					sensitivityPitch;
	idStr					sensitivityYaw;
	idStr					sensitivityPitchScale;
	idStr					sensitivityYawScale;
	float					cameraDistance;
	float					cameraHeight;
	float					cameraFocus;
	float					cameraFocusHeight;
	idVec3					dampCopyFactor;
	float					dampSpeed;
	etqwAngleClamp_t		clampYaw;
	etqwAngleClamp_t		clampPitch;
	etqwAngleClamp_t		clampDampedYaw;
	etqwAngleClamp_t		clampDampedPitch;

	void					Clear( void );
} etqwViewParms_t;

typedef struct etqwVehicleWeaponInfo_s {
	idStr					weapon;
	idStr					type;
	etqwAngleClamp_t		clampYaw;
	etqwAngleClamp_t		clampPitch;
} etqwVehicleWeaponInfo_t;

bool						Etqw_ParseAngleClamp( idLexer &src, etqwAngleClamp_t &clamp );
bool						Etqw_ClampAngle( idAngles &newAngles, const idAngles &oldAngles, const etqwAngleClamp_t &clamp, int index, float msec, float epsilon = 0.0f );

typedef struct etqwDriverView_s {
	idAngles				viewAngles;
	idMat3					eyeAxis;
	idVec3					eyeOrigin;
	idMat3					lastAxis;
	idVec3					lastOrigin;
	bool					topHat;
} etqwDriverView_t;

class etqwVehicleView {
public:
	virtual					~etqwVehicleView( void ) { }

	static etqwVehicleView *Alloc( const char *type );

	virtual void			Init( etqwVehicle *vehicle, const etqwViewParms_t &parms );
	const etqwViewParms_t &	GetParms( void ) const { return viewMode; }

	virtual void			OnPlayerEntered( etqwDriverView_t &dv );
	virtual void			OnPlayerSwitched( etqwDriverView_t &dv, bool newPosition );
	virtual void			ClampViewAngles( etqwDriverView_t &dv, idAngles &viewAngles, const idAngles &oldViewAngles );
	virtual void			CalculateViewPos( etqwDriverView_t &dv, idVec3 &origin, idMat3 &axis, float fovX, float fovY );

protected:
	etqwVehicle *			vehicle;
	etqwViewParms_t			viewMode;
	bool					freshEntry;
	idMat3					entryAim;

	jointHandle_t			eyeJoint;
	jointHandle_t			eyeBaseJoint;
	idVec3					eyeOffset;
	idMat3					eyeAxisOffset;
	idVec3					eyeBaseOffset;
	idMat3					eyeBaseAxis;
	idMat3					lastReturnedAxis;

	float					Msec( void ) const;
	void					JointWorld( jointHandle_t joint, idVec3 &origin, idMat3 &axis ) const;
	void					ClipView( idVec3 &viewOrigin, const idVec3 &pivotPoint ) const;
	void					DoFreshEntryAngles( etqwDriverView_t &dv, idAngles &viewAngles, idAngles &oldAngles );
	void					ClampFinalAxis( idMat3 &axis, const idMat3 &baseAxis, idMat3 &dampedAxis, float fovX, float fovY ) const;

	virtual void			SetupEyes( void );
	virtual void			GetInitialViewAxis( idMat3 &axis ) const;
	virtual void			CalcNewViewAngles( idAngles &angles ) const;
	virtual void			GetDampingPos( idVec3 &pos ) const;
	virtual void			GetDampingAxis( idMat3 &axis ) const;
	void					DampEyeAxes( const idMat3 &oldAxes, idMat3 &outAxes ) const;
	virtual void			CalcViewOrigin( const idMat3 &dampedAxis, const idVec3 &posIn, idVec3 &posOut, const idAngles &angles ) const;
	virtual void			CalcViewAxes( const idMat3 &axisIn, idMat3 &axisOut, const idAngles &angles ) const;
	void					CalcThirdPersonView( const idVec3 &fpOrigin, const idMat3 &fpAxis, idVec3 &origin, idMat3 &axis ) const;
};

class etqwVehicleView_Pivot : public etqwVehicleView {
protected:
	virtual void			GetDampingPos( idVec3 &pos ) const;
	virtual void			GetDampingAxis( idMat3 &axis ) const;
	virtual void			CalcViewOrigin( const idMat3 &dampedAxis, const idVec3 &posIn, idVec3 &posOut, const idAngles &angles ) const;
};

class etqwVehicleView_FreePivot : public etqwVehicleView {
public:
	virtual void			ClampViewAngles( etqwDriverView_t &dv, idAngles &viewAngles, const idAngles &oldViewAngles );
	virtual void			CalculateViewPos( etqwDriverView_t &dv, idVec3 &origin, idMat3 &axis, float fovX, float fovY );
protected:
	virtual void			GetDampingAxis( idMat3 &axis ) const;
	virtual void			CalcNewViewAngles( idAngles &angles ) const;
	virtual void			CalcViewAxes( const idMat3 &axisIn, idMat3 &axisOut, const idAngles &angles ) const;
};

class etqwVehicleView_Smooth : public etqwVehicleView {
public:
	virtual void			Init( etqwVehicle *vehicle, const etqwViewParms_t &parms );
	virtual void			OnPlayerSwitched( etqwDriverView_t &dv, bool newPosition );
	virtual void			ClampViewAngles( etqwDriverView_t &dv, idAngles &viewAngles, const idAngles &oldViewAngles );
	virtual void			CalculateViewPos( etqwDriverView_t &dv, idVec3 &origin, idMat3 &axis, float fovX, float fovY );

protected:
	typedef struct evalState_s {
		idAngles			viewAngles;
		idVec3				oldOrigin;
		idMat3				oldAxis;
		idVec3				ownerOrigin;
		idMat3				ownerAxes;
		idMat3				ownerAxesT;
		idAngles			ownerAngles;
		idMat3				ownerYawAxis;
		idVec3				ownerVelocity;
		float				ownerSpeed;
		idVec3				ownerCenter;
		float				timeStep;
		idMat3				aimMatrix;
		idVec3				cameraOrigin;
		idMat3				cameraAxis;
	} evalState_t;

	bool					firstFrame;
	idMat3					previousAimMatrix;
	idMat3					previousRawAimMatrix;
	float					previousCameraDistance;
	float					previousCameraHeightDelta;

	virtual void			SetupEyes( void ) { }
	virtual void			GetInitialViewAxis( idMat3 &axis ) const;
	virtual void			CalcNewViewAngles( idAngles &angles ) const;
	virtual void			CalculateAimMatrix( evalState_t &state );
	virtual idVec3			CalculateCameraDelta( evalState_t &state );
	virtual void			ClampToViewConstraints( evalState_t &state );
	virtual void			DampenMotion( evalState_t &state );
	virtual float			DampenYaw( float input ) const { return input * viewMode.dampSpeed; }
	virtual float			DampenPitch( float input ) const { return input * viewMode.dampSpeed; }
};

class etqwVehicleView_SmoothFree : public etqwVehicleView_Smooth {
public:
	virtual void			ClampViewAngles( etqwDriverView_t &dv, idAngles &viewAngles, const idAngles &oldViewAngles );
protected:
	virtual void			CalcNewViewAngles( idAngles &angles ) const;
	virtual void			CalculateAimMatrix( evalState_t &state );
};

class etqwVehicleView_SmoothLocked : public etqwVehicleView_Smooth {
public:
	virtual void			OnPlayerSwitched( etqwDriverView_t &dv, bool newPosition );
	virtual void			ClampViewAngles( etqwDriverView_t &dv, idAngles &viewAngles, const idAngles &oldViewAngles );
	virtual void			CalculateViewPos( etqwDriverView_t &dv, idVec3 &origin, idMat3 &axis, float fovX, float fovY );
protected:
	bool					topHat;
	float					topHatTransition;
	idAngles				previousViewAngles;

	virtual void			CalculateAimMatrix( evalState_t &state );
	virtual idVec3			CalculateCameraDelta( evalState_t &state );
	virtual void			ClampToViewConstraints( evalState_t &state );
	virtual void			DampenMotion( evalState_t &state );
	virtual float			DampenYaw( float input ) const;
	virtual float			DampenPitch( float input ) const;
};

class etqwVehicleView_Icarus : public etqwVehicleView {
public:
	virtual void			CalculateViewPos( etqwDriverView_t &dv, idVec3 &origin, idMat3 &axis, float fovX, float fovY );
protected:
	virtual void			SetupEyes( void );
	virtual void			CalcNewViewAngles( idAngles &angles ) const { }
};

class etqwVehicleView_Player : public etqwVehicleView {
protected:
	virtual void			SetupEyes( void );
	virtual void			CalcNewViewAngles( idAngles &angles ) const { }
	virtual void			GetDampingPos( idVec3 &pos ) const;
	virtual void			GetDampingAxis( idMat3 &axis ) const { axis.Identity(); }
	virtual void			CalcViewAxes( const idMat3 &axisIn, idMat3 &axisOut, const idAngles &angles ) const { axisOut = angles.ToMat3() * axisIn; }
};

class etqwTurretAimer {
public:
	bool					Init( etqwVehicle *owner, const idDict &weapon, const etqwAngleClamp_t &clampYaw, const etqwAngleClamp_t &clampPitch );
	void					Init( idAnimatedEntity *owner, bool fixupBarrel, bool invertPitch, int anim, jointHandle_t yawJoint, jointHandle_t pitchJoint, jointHandle_t barrelJoint, jointHandle_t shoulderJoint, const etqwAngleClamp_t &clampYaw, const etqwAngleClamp_t &clampPitch );
	void					SetTarget( const idVec3 &target );
	void					ClearTarget( void ) { yawInfo.ideal = 0.0f; pitchInfo.ideal = 0.0f; }
	void					LockTarget( float msec ) { Update( msec, true ); }
	bool					TargetClose( void ) const;
	bool					Update( float msec, bool force = false );

private:
	typedef struct angleInfo_s {
		float				current;
		float				ideal;
		float				old;
		float				arcLength;
		float				offsetAngle;
		float				initialAngle;
		etqwAngleClamp_t	clamp;
		int					soundChannel;
		float				soundValue;
		float				soundVolume;
		bool				soundActive;
	} angleInfo_t;

	enum { JOINT_YAW, JOINT_PITCH, JOINT_BARREL, JOINT_SHOULDER, NUM_JOINTS };
	enum { IK_BASE, IK_YAW, IK_PITCH, IK_SHOULDER, NUM_PATHS };

	idAnimatedEntity *		owner;
	angleInfo_t				yawInfo;
	angleInfo_t				pitchInfo;
	jointHandle_t			gunJoints[ NUM_JOINTS ];
	idVec3					ikPaths[ NUM_PATHS ];
	idMat3					baseAxes[ NUM_JOINTS ];
	idMat3					yawTranspose;
	idMat3					pitchTranspose;

	bool					UpdateAngles( angleInfo_t &info, float msec, bool force );
	void					InitMotorSound( angleInfo_t &info, int channel );
	void					UpdateMotorSound( angleInfo_t &info, float desiredValue, float msec );
	void					InitAngles( bool invertPitch, const idVec3 *baseJointPositions );
	static bool				CalcAngle( float targetDistance, float arcLength, float angle, float &out );
};

#endif
