#include "sys/platform.h"
#include "idlib/math/Lcp.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwVehicle.h"
#include "etqw/script/Script_Events.h"

static float Lerp( float from, float to, float frac ) {
	return from + ( to - from ) * frac;
}

static float UPStoKPH( float ups ) {
	return ups * 0.0254f * 3.6f;
}

bool etqwVehicleSoundControl::InWater( void ) const {
	return owner->GetWaterFraction() > 0.0005f;
}

bool etqwVehicleSoundControl::Submerged( void ) const {
	return owner->GetWaterFraction() > 0.5f;
}

void etqwVehicleSoundControl::StartSound( const char *key, int channel ) {
	owner->StartSound( key, channel, 0, false, NULL );
}

void etqwVehicleSoundControl::StopSound( int channel ) {
	owner->StopSound( channel, false );
}

void etqwVehicleSoundControl::FadeSound( int channel, float to, float over ) {
	idSoundEmitter *emitter = owner->GetSoundEmitter();
	if ( emitter != NULL ) {
		emitter->FadeSound( channel, to, over );
	}
}

void etqwVehicleSoundControl::SetChannelVolume( int channel, float volume ) {
	idSoundEmitter *emitter = owner->GetSoundEmitter();
	if ( emitter == NULL ) {
		return;
	}
	soundShaderParms_t parms;
	memset( &parms, 0, sizeof( parms ) );
	parms.volume = volume != 0.0f ? volume : 0.0001f;
	emitter->ModifySound( channel, &parms );
}

void etqwVehicleSoundControl::SetChannelPitchShift( int channel, float pitchShift ) {
	idSoundEmitter *emitter = owner->GetSoundEmitter();
	if ( emitter != NULL ) {
		emitter->SetPitchShift( channel, pitchShift );
	}
}

class etqwVehicleSoundControl_Simple : public etqwVehicleSoundControl {
public:
							etqwVehicleSoundControl_Simple( void );

	typedef struct soundParms_s {
		bool				inWater;
		bool				submerged;
		float				speedKPH;
		float				absSpeedKPH;
		float				newSoundLevel;
		float				newSoundPitch;
	} soundParms_t;

	void					CalcSoundParms( soundParms_t &parms ) const;
	virtual void			Init( etqwVehicle *vehicle );
	virtual void			OnSurfaceTypeChanged( const char *surfaceType );
	virtual void			OnEMPStateChanged( void );
	virtual void			OnWeaponEMPStateChanged( void );
	void					StartCockpitSound( void );
	void					StopCockpitSound( void );
	void					StartHornSound( void );
	void					StopHornSound( void );
	void					UpdateHorn( void );

protected:
	float					lowPitch;
	float					highPitch;
	float					lowSpeed;
	float					highSpeed;
	float					maxSoundLevel;
	float					maxHornWaterLevel;
	idStr					groundSurfaceType;
	bool					groundIsOffRoad;
	bool					playingHornSound;
	bool					playingCockpitSound;
	float					lastPitch;
};

etqwVehicleSoundControl_Simple::etqwVehicleSoundControl_Simple( void ) {
	playingHornSound = false;
	playingCockpitSound = false;
	groundIsOffRoad = false;
	lastPitch = 1.0f;
}

void etqwVehicleSoundControl_Simple::Init( etqwVehicle *vehicle ) {
	etqwVehicleSoundControl::Init( vehicle );
	lowPitch = owner->spawnArgs.GetFloat( "engine_pitch_low" );
	highPitch = owner->spawnArgs.GetFloat( "engine_pitch_high" );
	lowSpeed = owner->spawnArgs.GetFloat( "engine_speed_low" );
	highSpeed = owner->spawnArgs.GetFloat( "engine_speed_high" );
	maxSoundLevel = owner->spawnArgs.GetFloat( "max_sound_level", "-5" );
	maxHornWaterLevel = owner->spawnArgs.GetFloat( "max_horn_water_level", "0.5" );
}

void etqwVehicleSoundControl_Simple::CalcSoundParms( soundParms_t &parms ) const {
	idPhysics *physics = owner->GetPhysics();
	parms.inWater = InWater();
	parms.submerged = Submerged();
	parms.speedKPH = UPStoKPH( physics->GetLinearVelocity() * physics->GetAxis()[ 0 ] );
	parms.absSpeedKPH = idMath::Fabs( parms.speedKPH );
	parms.newSoundLevel = maxSoundLevel - ( 1.0f / ( 0.01f * ( parms.absSpeedKPH + 0.00001f ) ) );
	float speedDiff = parms.absSpeedKPH - lowSpeed;
	if ( speedDiff < 0.0f ) {
		speedDiff = 0.0f;
	}
	if ( parms.speedKPH < 0.5f || ( parms.inWater && !owner->IsAmphibious() ) ) {
		parms.newSoundPitch = lowPitch;
	} else {
		parms.newSoundPitch = Lerp( lowPitch, highPitch, speedDiff / ( highSpeed - lowSpeed ) );
	}
}

void etqwVehicleSoundControl_Simple::OnSurfaceTypeChanged( const char *surfaceType ) {
	groundIsOffRoad = false;
	if ( surfaceType[ 0 ] == '\0' ) {
		groundSurfaceType = "";
		return;
	}
	groundSurfaceType = "_";
	groundSurfaceType += surfaceType;
}

void etqwVehicleSoundControl_Simple::StartHornSound( void ) {
	if ( owner->GetWaterFraction() > maxHornWaterLevel ) {
		StopHornSound();
		return;
	}
	if ( playingHornSound ) {
		return;
	}
	playingHornSound = true;
	StartSound( "snd_horn_loop", ETQW_SND_VEHICLE_HORN );
}

void etqwVehicleSoundControl_Simple::StopHornSound( void ) {
	if ( !playingHornSound ) {
		return;
	}
	playingHornSound = false;
	StartSound( "snd_horn_stop", ETQW_SND_VEHICLE_HORN );
}

void etqwVehicleSoundControl_Simple::UpdateHorn( void ) {
	idPlayer *driver = owner->GetDriver();
	if ( driver != NULL && ( driver->usercmd.flags & UCF_MODESWITCH ) ) {
		StartHornSound();
	} else {
		StopHornSound();
	}
}

void etqwVehicleSoundControl_Simple::StartCockpitSound( void ) {
	if ( playingCockpitSound ) {
		return;
	}
	playingCockpitSound = true;
	if ( !owner->IsWeaponEMPed() ) {
		StartSound( "snd_cockpit", ETQW_SND_VEHICLE_INTERIOR );
	} else {
		StartSound( "snd_cockpit_emped", ETQW_SND_VEHICLE_INTERIOR );
	}
}

void etqwVehicleSoundControl_Simple::StopCockpitSound( void ) {
	if ( !playingCockpitSound ) {
		return;
	}
	playingCockpitSound = false;
	StopSound( ETQW_SND_VEHICLE_INTERIOR );
}

void etqwVehicleSoundControl_Simple::OnEMPStateChanged( void ) {
	if ( owner->GetDriver() == NULL ) {
		return;
	}
	if ( !owner->IsEMPed() ) {
		StartSound( "snd_engine_start", ETQW_SND_VEHICLE_DRIVE );
		StartSound( "snd_engine_start_interior", ETQW_SND_VEHICLE_INTERIOR_DRIVE );
	} else {
		StartSound( "snd_engine_stop", ETQW_SND_VEHICLE_DRIVE );
		StartSound( "snd_engine_stop_interior", ETQW_SND_VEHICLE_INTERIOR_DRIVE );
	}
}

void etqwVehicleSoundControl_Simple::OnWeaponEMPStateChanged( void ) {
	StopCockpitSound();
	if ( !owner->IsEmpty() ) {
		if ( !owner->IsWeaponEMPed() ) {
			StartSound( "snd_cockpit_end_emped", ETQW_SND_VEHICLE_INTERIOR_POWERUP );
		}
		StartCockpitSound();
	}
}

class etqwVehicleSoundControl_CrossFade : public etqwVehicleSoundControl_Simple {
public:
	typedef struct soundParmsAdvanced_s {
		soundParms_t		simple;
		float				idleVolume;
		float				driveVolume;
		float				accelVolume;
		float				accelPitch;
	} soundParmsAdvanced_t;

	void					CalcSoundParmsAdvanced( soundParmsAdvanced_t &parms );
	virtual void			Init( etqwVehicle *vehicle );

protected:
	void					StartEngineSounds( const char *prefix );
	void					StopEngineSounds( void );
	void					UpdateEngineSounds( soundParmsAdvanced_t &parms );

	float					engineSpeed;
	float					lastVolumeIncreaseValue;
	int						soundKillTime;
	soundParmsAdvanced_t	lastParms;

	float					accelSpoolTime;
	float					decelSpoolTime;
	float					idleMinSpeed;
	float					idleMaxSpeed;
	float					idleMinVol;
	float					idleMaxVol;
	float					idlePower;
	float					idleFadeTime;
	float					driveMinSpeed;
	float					driveMaxSpeed;
	float					driveMinVol;
	float					driveMaxVol;
	float					drivePower;
	float					driveFadeTime;
	float					accelPitchMultiplier;
	float					accelPitchOffset;
	float					accelMinSpeed;
	float					accelMidSpeed;
	float					accelMaxSpeed;
	float					accelMinVol;
	float					accelMidVol;
	float					accelMaxVol;
	float					accelPowerLow;
	float					accelPowerHigh;
	float					accelFadeTime;
	float					accelYawVolume;
	float					accelYawVolumeMultiplier;
	float					accelYawPitch;
	float					accelYawPitchMultiplier;
};

void etqwVehicleSoundControl_CrossFade::Init( etqwVehicle *vehicle ) {
	etqwVehicleSoundControl_Simple::Init( vehicle );
	const idDict &args = owner->spawnArgs;
	accelSpoolTime = args.GetFloat( "engine_accel_spool_time", "0.17" );
	decelSpoolTime = args.GetFloat( "engine_decel_spool_time", "0.25" );
	idleMinSpeed = args.GetFloat( "engine_idle_min_speed", "22.0" );
	idleMaxSpeed = args.GetFloat( "engine_idle_max_speed", "30.0" );
	idleMinVol = args.GetFloat( "engine_idle_min_vol", "0.0" );
	idleMaxVol = args.GetFloat( "engine_idle_max_vol", "-15.0" );
	idlePower = args.GetFloat( "engine_idle_power", "1.0" );
	idleFadeTime = args.GetFloat( "engine_idle_fade_time", "0.066" );
	driveMinSpeed = args.GetFloat( "engine_drive_min_speed", "0.0" );
	driveMaxSpeed = args.GetFloat( "engine_drive_max_speed", "30.0" );
	driveMinVol = args.GetFloat( "engine_drive_min_vol", "-10.0" );
	driveMaxVol = args.GetFloat( "engine_drive_max_vol", "0.0" );
	drivePower = args.GetFloat( "engine_drive_power", "0.5" );
	driveFadeTime = args.GetFloat( "engine_drive_fade_time", "0.066" );
	accelPitchMultiplier = args.GetFloat( "engine_accel_pitch_mult", "3.0" );
	accelPitchOffset = args.GetFloat( "engine_accel_pitch_offset", "1.0" );
	accelMinSpeed = args.GetFloat( "engine_accel_min_speed", "0.0" );
	accelMidSpeed = args.GetFloat( "engine_accel_mid_speed", "5.0" );
	accelMaxSpeed = args.GetFloat( "engine_accel_max_speed", "30.0" );
	accelMinVol = args.GetFloat( "engine_accel_min_vol", "-10.0" );
	accelMidVol = args.GetFloat( "engine_accel_mid_vol", "5.0" );
	accelMaxVol = args.GetFloat( "engine_accel_max_vol", "-10.0" );
	accelPowerLow = args.GetFloat( "engine_accel_power_low", "0.1" );
	accelPowerHigh = args.GetFloat( "engine_accel_power_high", "3.0" );
	accelFadeTime = args.GetFloat( "engine_accel_fade_time", "0.0" );
	accelYawVolume = args.GetFloat( "engine_accel_yaw_vol", "0.0" );
	accelYawVolumeMultiplier = args.GetFloat( "engine_accel_yaw_vol_mult", "0.0" );
	accelYawPitch = args.GetFloat( "engine_accel_yaw_pitch", "0.0" );
	accelYawPitchMultiplier = args.GetFloat( "engine_accel_yaw_pitch_mult", "0.0" );
	engineSpeed = 0.0f;
	lastVolumeIncreaseValue = 0.0f;
	soundKillTime = 0;
	memset( &lastParms, 0, sizeof( lastParms ) );
}

static float FadeSoundValue( float speed, float minSpeed, float maxSpeed, float minVol, float maxVol, float power ) {
	return idMath::Pow( idMath::ClampFloat( 0.0f, 1.0f, ( speed - minSpeed ) / ( maxSpeed - minSpeed ) ), power ) * ( maxVol - minVol ) + minVol;
}

void etqwVehicleSoundControl_CrossFade::CalcSoundParmsAdvanced( soundParmsAdvanced_t &parms ) {
	CalcSoundParms( parms.simple );
	idPhysics *physics = owner->GetPhysics();
	float frameTime = MS2SEC( gameLocal.msec );
	if ( parms.simple.absSpeedKPH > engineSpeed ) {
		engineSpeed = Lerp( engineSpeed, parms.simple.absSpeedKPH, frameTime / accelSpoolTime );
	} else {
		engineSpeed = Lerp( engineSpeed, parms.simple.absSpeedKPH, frameTime / decelSpoolTime );
	}
	engineSpeed -= 1.0f;
	if ( engineSpeed < 0.0001f ) {
		engineSpeed = 0.0f;
	}

	parms.idleVolume = FadeSoundValue( engineSpeed, idleMinSpeed, idleMaxSpeed, idleMinVol, idleMaxVol, idlePower );
	parms.driveVolume = FadeSoundValue( engineSpeed, driveMinSpeed, driveMaxSpeed, driveMinVol, driveMaxVol, drivePower );

	float currentAccelPitchOffset = accelPitchOffset;
	float accelEngineSpeed = engineSpeed;
	float yawVel = RAD2DEG( physics->GetAngularVelocity() * physics->GetAxis()[ 2 ] );
	if ( accelYawVolume > 0.0f ) {
		accelEngineSpeed += accelYawVolumeMultiplier * idMath::ClampFloat( 0.0f, 1.0f, idMath::Fabs( yawVel ) / accelYawVolume );
	}
	if ( accelYawPitch > 0.0f ) {
		currentAccelPitchOffset += accelYawPitchMultiplier * idMath::ClampFloat( 0.0f, 1.0f, idMath::Fabs( yawVel ) / accelYawPitch );
	}

	float forward;
	float right;
	owner->GetSoundInput( forward, right );
	float volumeIncreaseValue = 0.0f;
	float inputVal = 0.0f;
	if ( owner->HasGroundContacts() || ( owner->GetWaterFraction() != 0.0f && owner->IsAmphibious() ) ) {
		inputVal = forward > 0.0f ? forward : -forward * 0.3f;
		if ( accelYawVolumeMultiplier > 0.0f ) {
			inputVal = Max( inputVal, idMath::Fabs( right ) );
		}
		if ( inputVal > 0.01f ) {
			volumeIncreaseValue = 0.3f;
			float upNess = RAD2DEG( idMath::ACos( idMath::ClampFloat( 0.0f, 1.0f, physics->GetAxis()[ 0 ].z ) ) );
			upNess = 1.0f - upNess / 90.0f;
			volumeIncreaseValue = Max( upNess, volumeIncreaseValue );
		}
	}
	if ( volumeIncreaseValue < lastVolumeIncreaseValue ) {
		volumeIncreaseValue = Lerp( lastVolumeIncreaseValue, volumeIncreaseValue, frameTime / 0.3f );
	}
	if ( volumeIncreaseValue < 0.0001f ) {
		volumeIncreaseValue = 0.0f;
	}
	lastVolumeIncreaseValue = volumeIncreaseValue;

	float midVol = accelMidVol * inputVal;
	if ( accelEngineSpeed < accelMidSpeed ) {
		parms.accelVolume = FadeSoundValue( accelEngineSpeed, accelMinSpeed, accelMidSpeed, accelMinVol, midVol, accelPowerLow );
	} else {
		parms.accelVolume = FadeSoundValue( accelEngineSpeed, accelMidSpeed, accelMaxSpeed, midVol, accelMaxVol, accelPowerHigh );
	}
	parms.accelPitch = ( parms.simple.newSoundPitch - lowPitch ) * accelPitchMultiplier + currentAccelPitchOffset;
	parms.accelVolume = Lerp( parms.accelVolume, accelMidVol, idMath::Sqrt( volumeIncreaseValue ) );
	parms.simple.newSoundPitch += volumeIncreaseValue * ( highPitch - lowPitch );
	parms.accelPitch += volumeIncreaseValue * ( highPitch - lowPitch );
	parms.simple.newSoundPitch = Min( parms.simple.newSoundPitch, highPitch );
	parms.accelPitch = Min( parms.accelPitch, highPitch * 1.5f );
}

void etqwVehicleSoundControl_CrossFade::StartEngineSounds( const char *prefix ) {
	StartSound( va( "snd_engine%s_idle", prefix ), ETQW_SND_VEHICLE_DRIVE );
	StartSound( va( "snd_engine%s_drive", prefix ), ETQW_SND_VEHICLE_DRIVE2 );
	StartSound( va( "snd_engine%s_hardaccel", prefix ), ETQW_SND_VEHICLE_DRIVE3 );
	FadeSound( ETQW_SND_VEHICLE_DRIVE, -60.0f, 0.0f );
	FadeSound( ETQW_SND_VEHICLE_DRIVE2, -60.0f, 0.0f );
	FadeSound( ETQW_SND_VEHICLE_DRIVE3, -60.0f, 0.0f );
	StartSound( va( "snd_engine%s_idle_interior", prefix ), ETQW_SND_VEHICLE_INTERIOR_DRIVE );
	StartSound( va( "snd_engine%s_drive_interior", prefix ), ETQW_SND_VEHICLE_INTERIOR_DRIVE2 );
	StartSound( va( "snd_engine%s_hardaccel_interior", prefix ), ETQW_SND_VEHICLE_INTERIOR_DRIVE3 );
	FadeSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE, -60.0f, 0.0f );
	FadeSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE2, -60.0f, 0.0f );
	FadeSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE3, -60.0f, 0.0f );
}

void etqwVehicleSoundControl_CrossFade::StopEngineSounds( void ) {
	FadeSound( ETQW_SND_VEHICLE_DRIVE, -60.0f, 0.3f );
	FadeSound( ETQW_SND_VEHICLE_DRIVE2, -60.0f, 0.3f );
	FadeSound( ETQW_SND_VEHICLE_DRIVE3, -60.0f, 0.3f );
	FadeSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE, -60.0f, 0.3f );
	FadeSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE2, -60.0f, 0.3f );
	FadeSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE3, -60.0f, 0.3f );
	soundKillTime = gameLocal.time + 300;
}

void etqwVehicleSoundControl_CrossFade::UpdateEngineSounds( soundParmsAdvanced_t &parms ) {
	lastParms = parms;
	if ( owner->GetDriver() != NULL && !owner->IsEMPed() && ( !parms.simple.submerged || owner->IsAmphibious() ) ) {
		SetChannelPitchShift( ETQW_SND_VEHICLE_DRIVE, parms.simple.newSoundPitch );
		SetChannelPitchShift( ETQW_SND_VEHICLE_DRIVE2, parms.simple.newSoundPitch );
		SetChannelPitchShift( ETQW_SND_VEHICLE_DRIVE3, parms.accelPitch );
		FadeSound( ETQW_SND_VEHICLE_DRIVE, parms.idleVolume, idleFadeTime );
		FadeSound( ETQW_SND_VEHICLE_DRIVE2, parms.driveVolume, driveFadeTime );
		FadeSound( ETQW_SND_VEHICLE_DRIVE3, parms.accelVolume, accelFadeTime );
		SetChannelPitchShift( ETQW_SND_VEHICLE_INTERIOR_DRIVE, parms.simple.newSoundPitch );
		SetChannelPitchShift( ETQW_SND_VEHICLE_INTERIOR_DRIVE2, parms.simple.newSoundPitch );
		SetChannelPitchShift( ETQW_SND_VEHICLE_INTERIOR_DRIVE3, parms.accelPitch );
		FadeSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE, parms.idleVolume, idleFadeTime );
		FadeSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE2, parms.driveVolume, driveFadeTime );
		FadeSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE3, parms.accelVolume, accelFadeTime );
		soundKillTime = gameLocal.time + 5000;
	} else {
		engineSpeed = 0.0f;
		lastVolumeIncreaseValue = 0.0f;
	}
	if ( gameLocal.time >= soundKillTime ) {
		StopSound( ETQW_SND_VEHICLE_DRIVE );
		StopSound( ETQW_SND_VEHICLE_DRIVE2 );
		StopSound( ETQW_SND_VEHICLE_DRIVE3 );
		StopSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE );
		StopSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE2 );
		StopSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE3 );
	}
}

class etqwVehicleSoundControl_Wheeled : public etqwVehicleSoundControl_CrossFade {
public:
							etqwVehicleSoundControl_Wheeled( void );

	virtual void			Update( void );
	virtual void			OnPlayerEntered( idPlayer *player, int position );
	virtual void			OnPlayerExited( idPlayer *player, int position );
	virtual void			OnSurfaceTypeChanged( const char *surfaceType );

private:
	void					StartOffRoadSound( bool force );
	void					StopOffRoadSound( void );
	void					EnterWater( float absSpeedKPH );
	void					ExitWater( float absSpeedKPH );
	void					FadeSkidSoundIn( float volume );
	void					FadeSkidSoundOut( void );
	void					StartSkidSound( bool force );
	void					StopSkidSound( void );
	void					StartDriveSound( void );
	void					StopDriveSound( void );

	bool					playingOffRoadSound;
	bool					skidSoundFadedOut;
	bool					playingSkidSound;
	bool					inWater;
	bool					playingDriveSound;
};

etqwVehicleSoundControl_Wheeled::etqwVehicleSoundControl_Wheeled( void ) {
	playingOffRoadSound = false;
	skidSoundFadedOut = false;
	playingSkidSound = false;
	inWater = false;
	playingDriveSound = false;
}

void etqwVehicleSoundControl_Wheeled::Update( void ) {
	UpdateHorn();
	soundParmsAdvanced_t parms;
	CalcSoundParmsAdvanced( parms );
	UpdateEngineSounds( parms );

	if ( parms.simple.absSpeedKPH > 10.0f ) {
		FadeSkidSoundIn( parms.simple.newSoundLevel );
	} else {
		FadeSkidSoundOut();
	}

	if ( parms.simple.inWater ) {
		EnterWater( parms.simple.absSpeedKPH );
		SetChannelVolume( ETQW_SND_VEHICLE_OFFROAD, parms.simple.newSoundLevel );
	} else {
		ExitWater( parms.simple.absSpeedKPH );
		if ( parms.simple.absSpeedKPH > 0.1f ) {
			SetChannelVolume( ETQW_SND_VEHICLE_OFFROAD, parms.simple.newSoundLevel );
			StartOffRoadSound( false );
		} else {
			StopOffRoadSound();
		}
	}

	const etqwVehicleInput_t &input = owner->GetInput();
	bool wantSkid = false;
	if ( !parms.simple.inWater && parms.simple.absSpeedKPH > 30.0f ) {
		wantSkid = input.braking || input.handBraking;
	}
	if ( wantSkid ) {
		StartSkidSound( false );
	} else {
		StopSkidSound();
	}

	if ( !owner->IsEMPed() && !parms.simple.submerged && owner->GetDriver() != NULL ) {
		StartDriveSound();
	} else {
		StopDriveSound();
	}
}

void etqwVehicleSoundControl_Wheeled::OnPlayerEntered( idPlayer *player, int position ) {
	if ( position != 0 ) {
		return;
	}
	if ( !owner->IsEMPed() ) {
		StartSound( "snd_engine_start", ETQW_SND_VEHICLE_START );
	}
	StartCockpitSound();
}

void etqwVehicleSoundControl_Wheeled::OnPlayerExited( idPlayer *player, int position ) {
	if ( position != 0 ) {
		return;
	}
	StopHornSound();
	StopOffRoadSound();
	if ( !owner->IsEMPed() ) {
		StartSound( "snd_engine_stop", ETQW_SND_VEHICLE_STOP );
	}
	StopCockpitSound();
}

void etqwVehicleSoundControl_Wheeled::StartOffRoadSound( bool force ) {
	if ( !force && playingOffRoadSound ) {
		return;
	}
	playingOffRoadSound = true;
	idStr snd = va( "snd_wheel%s", groundSurfaceType.c_str() );
	if ( !owner->spawnArgs.GetString( snd )[ 0 ] ) {
		snd = "snd_wheel";
	}
	StartSound( snd, ETQW_SND_VEHICLE_OFFROAD );
	SetChannelVolume( ETQW_SND_VEHICLE_OFFROAD, -60.0f );
}

void etqwVehicleSoundControl_Wheeled::StopOffRoadSound( void ) {
	if ( !playingOffRoadSound ) {
		return;
	}
	playingOffRoadSound = false;
	StopSound( ETQW_SND_VEHICLE_OFFROAD );
}

void etqwVehicleSoundControl_Wheeled::FadeSkidSoundIn( float volume ) {
	SetChannelVolume( ETQW_SND_VEHICLE_SKID, volume );
	skidSoundFadedOut = false;
}

void etqwVehicleSoundControl_Wheeled::FadeSkidSoundOut( void ) {
	if ( skidSoundFadedOut ) {
		return;
	}
	skidSoundFadedOut = true;
	FadeSound( ETQW_SND_VEHICLE_SKID, -60.0f, 0.5f );
}

void etqwVehicleSoundControl_Wheeled::OnSurfaceTypeChanged( const char *surfaceType ) {
	etqwVehicleSoundControl_Simple::OnSurfaceTypeChanged( surfaceType );
	if ( playingOffRoadSound ) {
		StartOffRoadSound( true );
	}
	if ( playingSkidSound ) {
		StartSkidSound( true );
	}
}

void etqwVehicleSoundControl_Wheeled::EnterWater( float absSpeedKPH ) {
	if ( inWater ) {
		return;
	}
	inWater = true;
	StopOffRoadSound();
	StartSound( "snd_water_wake", ETQW_SND_VEHICLE_OFFROAD );
	StartSound( absSpeedKPH > 30.0f ? "snd_water_enter" : "snd_water_splash", ETQW_SND_VEHICLE_MISC );
	if ( owner->IsAmphibious() ) {
		StartEngineSounds( "_water" );
	}
}

void etqwVehicleSoundControl_Wheeled::ExitWater( float absSpeedKPH ) {
	if ( !inWater ) {
		return;
	}
	inWater = false;
	StartSound( absSpeedKPH > 30.0f ? "snd_water_exit" : "snd_water_splash", ETQW_SND_VEHICLE_MISC );
	if ( owner->IsAmphibious() ) {
		StartEngineSounds( "" );
	}
}

void etqwVehicleSoundControl_Wheeled::StartSkidSound( bool force ) {
	if ( !force && playingSkidSound ) {
		return;
	}
	if ( !playingSkidSound ) {
		FadeSound( ETQW_SND_VEHICLE_DRIVE, -30.0f, 0.05f );
	}
	playingSkidSound = true;
	idStr snd = va( "snd_skid%s", groundSurfaceType.c_str() );
	if ( !owner->spawnArgs.GetString( snd )[ 0 ] ) {
		snd = "snd_skid";
	}
	StartSound( snd, ETQW_SND_VEHICLE_SKID );
}

void etqwVehicleSoundControl_Wheeled::StopSkidSound( void ) {
	if ( !playingSkidSound ) {
		return;
	}
	playingSkidSound = false;
	FadeSound( ETQW_SND_VEHICLE_DRIVE, 0.0f, 0.05f );
}

void etqwVehicleSoundControl_Wheeled::StartDriveSound( void ) {
	if ( playingDriveSound ) {
		return;
	}
	playingDriveSound = true;
	StartEngineSounds( "" );
	engineSpeed = 0.0f;
	lastVolumeIncreaseValue = 0.0f;
}

void etqwVehicleSoundControl_Wheeled::StopDriveSound( void ) {
	if ( !playingDriveSound ) {
		return;
	}
	playingDriveSound = false;
	StopEngineSounds();
}

class etqwVehicleSoundControl_Tracked : public etqwVehicleSoundControl_CrossFade {
public:
							etqwVehicleSoundControl_Tracked( void );

	virtual void			Update( void );
	virtual void			OnPlayerEntered( idPlayer *player, int position );
	virtual void			OnPlayerExited( idPlayer *player, int position );
	virtual void			OnEMPStateChanged( void );

private:
	void					StartOffRoadSound( void );
	void					StopOffRoadSound( void );
	void					EnterWater( float absSpeedKPH );
	void					ExitWater( float absSpeedKPH );
	void					StartDriveSound( void );
	void					StopDriveSound( void );

	bool					playingOffRoadSound;
	bool					playingDriveSound;
	bool					inWater;
	float					trackPitch;
};

etqwVehicleSoundControl_Tracked::etqwVehicleSoundControl_Tracked( void ) {
	playingOffRoadSound = false;
	playingDriveSound = false;
	inWater = false;
	trackPitch = 0.0f;
}

void etqwVehicleSoundControl_Tracked::Update( void ) {
	UpdateHorn();
	soundParmsAdvanced_t parms;
	CalcSoundParmsAdvanced( parms );
	UpdateEngineSounds( parms );

	if ( parms.simple.inWater ) {
		EnterWater( parms.simple.absSpeedKPH );
		SetChannelVolume( ETQW_SND_VEHICLE_OFFROAD, parms.simple.newSoundLevel );
	} else {
		ExitWater( parms.simple.absSpeedKPH );
		if ( parms.simple.absSpeedKPH > 1.0f ) {
			StartOffRoadSound();
			trackPitch = parms.simple.absSpeedKPH * 0.005f + 0.7f;
			SetChannelPitchShift( ETQW_SND_VEHICLE_INTERIOR_OFFROAD, trackPitch );
			SetChannelPitchShift( ETQW_SND_VEHICLE_OFFROAD, trackPitch );
			if ( groundIsOffRoad ) {
				FadeSound( ETQW_SND_VEHICLE_INTERIOR_OFFROAD, parms.simple.newSoundLevel - 10.0f, 0.1f );
				FadeSound( ETQW_SND_VEHICLE_OFFROAD, parms.simple.newSoundLevel - 2.0f, 0.1f );
			} else {
				FadeSound( ETQW_SND_VEHICLE_INTERIOR_OFFROAD, parms.simple.newSoundLevel - 8.0f, 0.1f );
				FadeSound( ETQW_SND_VEHICLE_OFFROAD, parms.simple.newSoundLevel, 0.1f );
			}
		} else {
			StopOffRoadSound();
		}
	}

	if ( !owner->IsEMPed() && !parms.simple.submerged && owner->GetDriver() != NULL ) {
		StartDriveSound();
	} else {
		StopDriveSound();
	}
}

void etqwVehicleSoundControl_Tracked::OnPlayerEntered( idPlayer *player, int position ) {
	if ( position == 0 && !owner->IsEMPed() ) {
		StartSound( "snd_engine_start", ETQW_SND_VEHICLE_START );
		StartSound( "snd_engine_start_interior", ETQW_SND_VEHICLE_INTERIOR_START );
	}
	StartCockpitSound();
}

void etqwVehicleSoundControl_Tracked::OnPlayerExited( idPlayer *player, int position ) {
	if ( position == 0 && !owner->IsEMPed() ) {
		StartSound( "snd_engine_stop", ETQW_SND_VEHICLE_STOP );
		StartSound( "snd_engine_stop_interior", ETQW_SND_VEHICLE_INTERIOR_STOP );
	}
	if ( owner->IsEmpty() ) {
		StopCockpitSound();
	}
}

void etqwVehicleSoundControl_Tracked::OnEMPStateChanged( void ) {
	if ( owner->GetDriver() == NULL ) {
		return;
	}
	if ( !owner->IsEMPed() ) {
		StartSound( "snd_engine_start", ETQW_SND_VEHICLE_START );
		StartSound( "snd_engine_start_interior", ETQW_SND_VEHICLE_INTERIOR_START );
	} else {
		StartSound( "snd_engine_stop", ETQW_SND_VEHICLE_STOP );
		StartSound( "snd_engine_stop_interior", ETQW_SND_VEHICLE_INTERIOR_STOP );
	}
}

void etqwVehicleSoundControl_Tracked::StartOffRoadSound( void ) {
	if ( playingOffRoadSound ) {
		return;
	}
	playingOffRoadSound = true;
	StartSound( "snd_tracks_interior", ETQW_SND_VEHICLE_INTERIOR_OFFROAD );
	SetChannelVolume( ETQW_SND_VEHICLE_INTERIOR_OFFROAD, -60.0f );
	StartSound( "snd_tracks", ETQW_SND_VEHICLE_OFFROAD );
	SetChannelVolume( ETQW_SND_VEHICLE_OFFROAD, -60.0f );
}

void etqwVehicleSoundControl_Tracked::StopOffRoadSound( void ) {
	if ( !playingOffRoadSound ) {
		return;
	}
	playingOffRoadSound = false;
	StopSound( ETQW_SND_VEHICLE_INTERIOR_OFFROAD );
	StopSound( ETQW_SND_VEHICLE_OFFROAD );
}

void etqwVehicleSoundControl_Tracked::EnterWater( float absSpeedKPH ) {
	if ( inWater ) {
		return;
	}
	inWater = true;
	StopOffRoadSound();
	StartSound( "snd_water_wake", ETQW_SND_VEHICLE_OFFROAD );
	StartSound( absSpeedKPH > 10.0f ? "snd_water_enter" : "snd_water_splash", ETQW_SND_VEHICLE_MISC );
}

void etqwVehicleSoundControl_Tracked::ExitWater( float absSpeedKPH ) {
	if ( !inWater ) {
		return;
	}
	inWater = false;
	StartSound( absSpeedKPH > 10.0f ? "snd_water_exit" : "snd_water_splash", ETQW_SND_VEHICLE_MISC );
}

void etqwVehicleSoundControl_Tracked::StartDriveSound( void ) {
	if ( playingDriveSound ) {
		return;
	}
	playingDriveSound = true;
	StartEngineSounds( "" );
	engineSpeed = 0.0f;
	lastVolumeIncreaseValue = 0.0f;
}

void etqwVehicleSoundControl_Tracked::StopDriveSound( void ) {
	if ( !playingDriveSound ) {
		return;
	}
	playingDriveSound = false;
	StopEngineSounds();
}

class etqwVehicleSoundControl_Helicopter : public etqwVehicleSoundControl_Simple {
public:
							etqwVehicleSoundControl_Helicopter( void );

	virtual void			Init( etqwVehicle *vehicle );
	virtual void			Update( void );
	virtual void			OnPlayerEntered( idPlayer *player, int position );
	virtual void			OnPlayerExited( idPlayer *player, int position );
	virtual void			OnEMPStateChanged( void );

private:
	void					StartTurbineSound( void );
	void					StopTurbineSound( void );
	void					StartRotorSound( void );
	void					StopRotorSound( void );
	void					StartThrottleSound( void );
	void					StopThrottleSound( void );
	void					FadeTailRotorIn( void );
	void					FadeTailRotorOut( void );

	bool					playingRotorSound;
	bool					playingTurbineSound;
	bool					playingThrottleSound;
	bool					playingTailRotorSound;
	bool					inWater;
};

etqwVehicleSoundControl_Helicopter::etqwVehicleSoundControl_Helicopter( void ) {
	playingRotorSound = false;
	playingTurbineSound = false;
	playingThrottleSound = false;
	playingTailRotorSound = false;
	inWater = false;
}

void etqwVehicleSoundControl_Helicopter::Init( etqwVehicle *vehicle ) {
	etqwVehicleSoundControl_Simple::Init( vehicle );
	StartSound( "snd_cockpit", ETQW_SND_VEHICLE_INTERIOR );
	StartSound( "snd_rotor_tail", ETQW_SND_VEHICLE_DRIVE3 );
}

void etqwVehicleSoundControl_Helicopter::Update( void ) {
	soundParms_t parms;
	CalcSoundParms( parms );
	lastPitch = parms.newSoundPitch;
	SetChannelPitchShift( ETQW_SND_VEHICLE_INTERIOR_IDLE, parms.newSoundPitch );
	SetChannelPitchShift( ETQW_SND_VEHICLE_IDLE, parms.newSoundPitch );

	if ( playingThrottleSound ) {
		float collective = owner->GetMotor() != NULL ? owner->GetMotor()->GetCollective() : 0.0f;
		float newLevel = collective * 30.0f - 10.0f;
		if ( newLevel > 1.0f ) {
			newLevel = 1.0f;
		}
		FadeSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE2, newLevel, 0.1f );
		FadeSound( ETQW_SND_VEHICLE_DRIVE2, newLevel, 0.1f );
	}

	float forward;
	float right;
	owner->GetSoundInput( forward, right );
	if ( right != 0.0f ) {
		FadeTailRotorIn();
	} else {
		FadeTailRotorOut();
	}

	if ( parms.submerged ) {
		if ( !inWater ) {
			inWater = true;
			StartSound( "snd_water_enter", ETQW_SND_VEHICLE_MISC );
		}
	} else {
		inWater = false;
	}
}

void etqwVehicleSoundControl_Helicopter::OnPlayerEntered( idPlayer *player, int position ) {
	if ( position == 0 && !owner->IsEMPed() ) {
		StartTurbineSound();
		StartRotorSound();
		StartThrottleSound();
	}
}

void etqwVehicleSoundControl_Helicopter::OnPlayerExited( idPlayer *player, int position ) {
	if ( position == 0 && !owner->IsEMPed() ) {
		StopTurbineSound();
		StopRotorSound();
		StopThrottleSound();
	}
}

void etqwVehicleSoundControl_Helicopter::OnEMPStateChanged( void ) {
	if ( owner->GetDriver() == NULL ) {
		return;
	}
	if ( !owner->IsEMPed() ) {
		StartTurbineSound();
		StartRotorSound();
		StartThrottleSound();
	} else {
		StopTurbineSound();
		StopRotorSound();
		StopThrottleSound();
	}
}

void etqwVehicleSoundControl_Helicopter::StartTurbineSound( void ) {
	if ( playingTurbineSound ) {
		return;
	}
	playingTurbineSound = true;
	StartSound( "snd_turbine_start_interior", ETQW_SND_VEHICLE_INTERIOR_IDLE );
	StartSound( "snd_turbine_start", ETQW_SND_VEHICLE_IDLE );
}

void etqwVehicleSoundControl_Helicopter::StopTurbineSound( void ) {
	if ( !playingTurbineSound ) {
		return;
	}
	playingTurbineSound = false;
	StartSound( "snd_turbine_stop_interior", ETQW_SND_VEHICLE_INTERIOR_IDLE );
	StartSound( "snd_turbine_stop", ETQW_SND_VEHICLE_IDLE );
}

void etqwVehicleSoundControl_Helicopter::StartRotorSound( void ) {
	if ( playingRotorSound ) {
		return;
	}
	playingRotorSound = true;
	StartSound( "snd_rotor_start_interior", ETQW_SND_VEHICLE_INTERIOR_DRIVE );
	StartSound( "snd_rotor_start", ETQW_SND_VEHICLE_DRIVE );
}

void etqwVehicleSoundControl_Helicopter::StopRotorSound( void ) {
	if ( !playingRotorSound ) {
		return;
	}
	playingRotorSound = false;
	StartSound( "snd_rotor_stop_interior", ETQW_SND_VEHICLE_INTERIOR_DRIVE );
	StartSound( "snd_rotor_stop", ETQW_SND_VEHICLE_DRIVE );
}

void etqwVehicleSoundControl_Helicopter::StartThrottleSound( void ) {
	if ( playingThrottleSound ) {
		return;
	}
	playingThrottleSound = true;
	StartSound( "snd_rotor_throttle_interior", ETQW_SND_VEHICLE_INTERIOR_DRIVE2 );
	StartSound( "snd_rotor_throttle", ETQW_SND_VEHICLE_DRIVE2 );
}

void etqwVehicleSoundControl_Helicopter::StopThrottleSound( void ) {
	if ( !playingThrottleSound ) {
		return;
	}
	playingThrottleSound = false;
	StopSound( ETQW_SND_VEHICLE_INTERIOR_DRIVE2 );
	StopSound( ETQW_SND_VEHICLE_DRIVE2 );
}

void etqwVehicleSoundControl_Helicopter::FadeTailRotorIn( void ) {
	if ( playingTailRotorSound ) {
		return;
	}
	playingTailRotorSound = true;
	FadeSound( ETQW_SND_VEHICLE_DRIVE3, 0.0f, 0.5f );
}

void etqwVehicleSoundControl_Helicopter::FadeTailRotorOut( void ) {
	if ( !playingTailRotorSound ) {
		return;
	}
	playingTailRotorSound = false;
	FadeSound( ETQW_SND_VEHICLE_DRIVE3, -60.0f, 1.0f );
}

class etqwVehicleSoundControl_JetPack : public etqwVehicleSoundControl {
public:
							etqwVehicleSoundControl_JetPack( void );

	virtual void			Init( etqwVehicle *vehicle );
	virtual void			Update( void );
	virtual void			OnPlayerEntered( idPlayer *player, int position );
	virtual void			OnPlayerExited( idPlayer *player, int position );
	virtual void			OnEMPStateChanged( void );

private:
	void					StartIdleSound( void );
	void					StopIdleSound( void );
	void					StartJetSound( void );
	void					StopJetSound( void );

	bool					playingJetSound;
	bool					playingIdleSound;
	bool					jumped;
	int						nextJetStartSoundTime;
	float					soundSpeedMultiplier;
	float					soundSpeedOffset;
	float					soundPitchMax;
	float					soundRampRate;
	float					lastSoundPitch;
};

etqwVehicleSoundControl_JetPack::etqwVehicleSoundControl_JetPack( void ) {
	nextJetStartSoundTime = 0;
	playingJetSound = false;
	playingIdleSound = false;
	jumped = false;
}

void etqwVehicleSoundControl_JetPack::Init( etqwVehicle *vehicle ) {
	etqwVehicleSoundControl::Init( vehicle );
	soundSpeedMultiplier = owner->spawnArgs.GetFloat( "sound_speed_multiplier", "0.005" );
	soundSpeedOffset = owner->spawnArgs.GetFloat( "sound_speed_offset", "1" );
	soundPitchMax = owner->spawnArgs.GetFloat( "sound_pitch_max", "2.5" );
	soundRampRate = owner->spawnArgs.GetFloat( "sound_ramp_rate", "0.1" );
	lastSoundPitch = soundSpeedOffset;
}

void etqwVehicleSoundControl_JetPack::Update( void ) {
	idPhysics *physics = owner->GetPhysics();
	const idVec3 &upAxis = owner->GetPhysics()->GetAxis()[ 2 ];
	const idVec3 &velocity = physics->GetLinearVelocity();
	float absSpeedKPH = ( velocity - ( velocity * upAxis ) * upAxis ).Length();

	if ( playingIdleSound ) {
		float idealNewPitch = absSpeedKPH * soundSpeedMultiplier + soundSpeedOffset;
		if ( idealNewPitch > soundPitchMax ) {
			idealNewPitch = soundPitchMax;
		}
		float newPitch = Lerp( lastSoundPitch, idealNewPitch, soundRampRate );
		SetChannelPitchShift( ETQW_SND_VEHICLE_IDLE, newPitch );
		lastSoundPitch = newPitch;
	}

	bool playJetSound = false;
	idPlayer *driver = owner->GetDriver();
	etqwVehicleMover *mover = owner->GetMover();
	if ( driver != NULL && !owner->IsEMPed() && mover != NULL ) {
		if ( ( driver->usercmd.flags & UCF_SPRINT ) && mover->GetChargeFraction() > 0.0f ) {
			playJetSound = true;
		}
	}
	if ( playJetSound ) {
		StartJetSound();
	} else {
		StopJetSound();
	}

	bool hasJumped = mover != NULL && mover->HasJumped();
	if ( hasJumped && !jumped ) {
		StartSound( "snd_jump", ETQW_SND_VEHICLE_JUMP );
	}
	jumped = hasJumped;
}

void etqwVehicleSoundControl_JetPack::OnPlayerEntered( idPlayer *player, int position ) {
	if ( position == 0 && !owner->IsEMPed() ) {
		StartIdleSound();
	}
}

void etqwVehicleSoundControl_JetPack::OnPlayerExited( idPlayer *player, int position ) {
	if ( position == 0 && !owner->IsEMPed() ) {
		StopIdleSound();
	}
}

void etqwVehicleSoundControl_JetPack::OnEMPStateChanged( void ) {
	if ( owner->GetDriver() == NULL ) {
		return;
	}
	if ( !owner->IsEMPed() ) {
		StartIdleSound();
	} else {
		StopIdleSound();
	}
}

void etqwVehicleSoundControl_JetPack::StartJetSound( void ) {
	if ( playingJetSound ) {
		return;
	}
	playingJetSound = true;
	if ( owner->IsEMPed() ) {
		return;
	}
	StartSound( "snd_jet", ETQW_SND_VEHICLE_DRIVE );
	if ( nextJetStartSoundTime < gameLocal.time ) {
		StartSound( "snd_jet_start", ETQW_SND_VEHICLE_DRIVE2 );
		nextJetStartSoundTime = gameLocal.time + 950;
		FadeSound( ETQW_SND_VEHICLE_DRIVE2, -15.0f, 0.0f );
		FadeSound( ETQW_SND_VEHICLE_DRIVE2, 0.0f, 0.05f );
		FadeSound( ETQW_SND_VEHICLE_DRIVE, -30.0f, 0.0f );
		FadeSound( ETQW_SND_VEHICLE_DRIVE, 0.0f, 0.5f );
	}
}

void etqwVehicleSoundControl_JetPack::StopJetSound( void ) {
	if ( !playingJetSound ) {
		return;
	}
	playingJetSound = false;
	FadeSound( ETQW_SND_VEHICLE_DRIVE, -60.0f, 2.0f );
	FadeSound( ETQW_SND_VEHICLE_DRIVE2, -60.0f, 2.0f );
}

void etqwVehicleSoundControl_JetPack::StartIdleSound( void ) {
	if ( playingIdleSound ) {
		return;
	}
	playingIdleSound = true;
	if ( !owner->IsEMPed() ) {
		StartSound( "snd_idle", ETQW_SND_VEHICLE_IDLE );
	}
}

void etqwVehicleSoundControl_JetPack::StopIdleSound( void ) {
	if ( !playingIdleSound ) {
		return;
	}
	playingIdleSound = false;
	StopSound( ETQW_SND_VEHICLE_IDLE );
}

class etqwVehicleSoundControl_SpeedBoat : public etqwVehicleSoundControl_CrossFade {
public:
							etqwVehicleSoundControl_SpeedBoat( void );

	virtual void			Update( void );
	virtual void			OnPlayerEntered( idPlayer *player, int position );
	virtual void			OnPlayerExited( idPlayer *player, int position );
	virtual void			OnWeaponEMPStateChanged( void );

private:
	void					StartDriveSound( void );
	void					StopDriveSound( void );
	void					EnterWater( void );
	void					ExitWater( void );

	bool					playingDriveSound;
	bool					inWater;
};

etqwVehicleSoundControl_SpeedBoat::etqwVehicleSoundControl_SpeedBoat( void ) {
	playingDriveSound = false;
	inWater = false;
}

void etqwVehicleSoundControl_SpeedBoat::Update( void ) {
	soundParmsAdvanced_t parms;
	CalcSoundParmsAdvanced( parms );
	UpdateEngineSounds( parms );

	if ( !owner->IsEMPed() && !parms.simple.submerged && owner->GetDriver() != NULL ) {
		StartDriveSound();
	} else {
		StopDriveSound();
	}

	if ( parms.simple.inWater ) {
		EnterWater();
		SetChannelVolume( ETQW_SND_VEHICLE_DRIVE4, parms.simple.newSoundLevel );
	} else {
		ExitWater();
	}
}

void etqwVehicleSoundControl_SpeedBoat::OnPlayerEntered( idPlayer *player, int position ) {
	if ( position == 0 && !owner->IsEMPed() ) {
		StartSound( "snd_engine_start", ETQW_SND_VEHICLE_START );
	}
}

void etqwVehicleSoundControl_SpeedBoat::OnPlayerExited( idPlayer *player, int position ) {
	if ( position == 0 && !owner->IsEMPed() ) {
		StartSound( "snd_engine_stop", ETQW_SND_VEHICLE_STOP );
	}
}

void etqwVehicleSoundControl_SpeedBoat::OnWeaponEMPStateChanged( void ) {
	etqwVehicleSoundControl_Simple::OnEMPStateChanged();
}

void etqwVehicleSoundControl_SpeedBoat::StartDriveSound( void ) {
	if ( playingDriveSound ) {
		return;
	}
	playingDriveSound = true;
	StartEngineSounds( "_water" );
	engineSpeed = 0.0f;
	lastVolumeIncreaseValue = 0.0f;
}

void etqwVehicleSoundControl_SpeedBoat::StopDriveSound( void ) {
	if ( !playingDriveSound ) {
		return;
	}
	playingDriveSound = false;
	StopEngineSounds();
}

void etqwVehicleSoundControl_SpeedBoat::EnterWater( void ) {
	if ( inWater ) {
		return;
	}
	inWater = true;
	StartSound( "snd_water_splash", ETQW_SND_VEHICLE_MISC );
	StartSound( "snd_water_wake", ETQW_SND_VEHICLE_DRIVE4 );
}

void etqwVehicleSoundControl_SpeedBoat::ExitWater( void ) {
	if ( !inWater ) {
		return;
	}
	inWater = false;
	StartSound( "snd_water_splash", ETQW_SND_VEHICLE_MISC );
	StopSound( ETQW_SND_VEHICLE_DRIVE4 );
}

etqwVehicleSoundControl *etqwVehicleSoundControl::Alloc( const char *name ) {
	if ( !idStr::Icmp( name, "husky" ) || !idStr::Icmp( name, "badger" ) || !idStr::Icmp( name, "trojan" ) || !idStr::Icmp( name, "wheeled" ) ) {
		return new etqwVehicleSoundControl_Wheeled;
	}
	if ( !idStr::Icmp( name, "tracked" ) ) {
		return new etqwVehicleSoundControl_Tracked;
	}
	if ( !idStr::Icmp( name, "helicopter" ) ) {
		return new etqwVehicleSoundControl_Helicopter;
	}
	if ( !idStr::Icmp( name, "jetpack" ) ) {
		return new etqwVehicleSoundControl_JetPack;
	}
	if ( !idStr::Icmp( name, "speedboat" ) ) {
		return new etqwVehicleSoundControl_SpeedBoat;
	}
	return NULL;
}

ETQW_OBJECT_EVENT( idEntity, clearChannelFlags ) {
	idSoundEmitter *emitter = self->GetSoundEmitter();
	if ( emitter == NULL ) {
		return;
	}
	emitter->ClearChannelFlags( static_cast< s_channelType >( etqwScript::EventArgInt( args, 0 ) ), etqwScript::EventArgInt( args, 1 ) );
}
