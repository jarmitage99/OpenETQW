#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "idlib/math/Quat.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwVehicleView.h"

static float AngleDelta( float angle1, float angle2 ) {
	return idMath::AngleNormalize180( angle1 - angle2 );
}

static idMat3 YawMat( float yaw ) {
	float s, c;
	idMath::SinCos( DEG2RAD( yaw ), s, c );
	return idMat3( c, s, 0.0f, -s, c, 0.0f, 0.0f, 0.0f, 1.0f );
}

static idMat3 PitchMat( float pitch ) {
	float s, c;
	idMath::SinCos( DEG2RAD( pitch ), s, c );
	return idMat3( c, 0.0f, -s, 0.0f, 1.0f, 0.0f, s, 0.0f, c );
}

void etqwViewParms_s::Clear( void ) {
	type.Clear();
	eyes.Clear();
	eyePivot.Clear();
	allowDamping = true;
	hideVehicle = false;
	followPitch = false;
	followYaw = false;
	thirdPerson = false;
	autoCenter = false;
	showCockpit = false;
	isInterior = false;
	matchPrevious = true;
	tophatRequired = false;
	showCrosshairInThirdPerson = false;
	hideDecoyInfo = false;
	showTargetingInfo = false;
	sensitivityPitch.Clear();
	sensitivityYaw.Clear();
	sensitivityPitchScale.Clear();
	sensitivityYawScale.Clear();
	cameraDistance = pm_thirdPersonRange.GetFloat();
	cameraHeight = pm_thirdPersonHeight.GetFloat();
	cameraFocus = THIRD_PERSON_FOCUS_DISTANCE;
	cameraFocusHeight = 0.0f;
	dampCopyFactor.Set( 0.0f, 1.0f, 0.0f );
	dampSpeed = 0.25f;
	clampYaw.Clear();
	clampPitch.Clear();
	clampDampedYaw.Clear();
	clampDampedPitch.Clear();
}

bool Etqw_ParseAngleClamp( idLexer &src, etqwAngleClamp_t &clamp ) {
	idToken token;
	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		if ( !token.Icmp( "min" ) ) {
			clamp.enabled = true;
			clamp.extents[0] = src.ParseFloat();
		} else if ( !token.Icmp( "max" ) ) {
			clamp.enabled = true;
			clamp.extents[1] = src.ParseFloat();
		} else if ( !token.Icmp( "rate" ) ) {
			clamp.limitRate = true;
			clamp.rate[0] = clamp.rate[1] = src.ParseFloat();
		} else if ( !token.Icmp( "filter" ) ) {
			clamp.filter = src.ParseFloat();
		} else if ( !token.Icmp( "sound" ) ) {
			src.ReadToken( &token );
			clamp.sound = declManager->FindSound( token, false );
			if ( clamp.sound == NULL ) {
				src.Warning( "sdDeclVehicleScript::ParsePositionClamp Unknown Sound '%s'", token.c_str() );
			}
		}
	}
	return false;
}

bool Etqw_ClampAngle( idAngles &newAngles, const idAngles &oldAngles, const etqwAngleClamp_t &clamp, int index, float msec, float epsilon ) {
	if ( clamp.limitRate ) {
		float rate = clamp.rate[0] * MS2SEC( msec );
		float diff = AngleDelta( newAngles[index], oldAngles[index] );
		if ( diff > rate ) {
			newAngles[index] = idMath::AngleNormalize180( oldAngles[index] + rate );
		} else if ( diff < -rate ) {
			newAngles[index] = idMath::AngleNormalize180( oldAngles[index] - rate );
		}
	}
	if ( clamp.enabled ) {
		float mid = ( clamp.extents[0] + clamp.extents[1] ) * 0.5f;
		float range = ( clamp.extents[1] - clamp.extents[0] ) * 0.5f;
		float temp = idMath::AngleNormalize180( newAngles[index] - mid );
		if ( temp < -range ) {
			temp = -range;
		} else if ( temp > range ) {
			temp = range;
		}
		newAngles[index] = temp + mid;
	}
	if ( epsilon <= 0.0f ) {
		return newAngles[index] == oldAngles[index];
	}
	return idMath::Fabs( newAngles[index] - oldAngles[index] ) < epsilon;
}

etqwVehicleView *etqwVehicleView::Alloc( const char *type ) {
	if ( !type[0] || !idStr::Icmp( type, "default" ) ) {
		return new etqwVehicleView;
	}
	if ( !idStr::Icmp( type, "pivot" ) ) {
		return new etqwVehicleView_Pivot;
	}
	if ( !idStr::Icmp( type, "freepivot" ) ) {
		return new etqwVehicleView_FreePivot;
	}
	if ( !idStr::Icmp( type, "smooth" ) ) {
		return new etqwVehicleView_Smooth;
	}
	if ( !idStr::Icmp( type, "smooth_free" ) ) {
		return new etqwVehicleView_SmoothFree;
	}
	if ( !idStr::Icmp( type, "smooth_locked" ) ) {
		return new etqwVehicleView_SmoothLocked;
	}
	if ( !idStr::Icmp( type, "icarus" ) ) {
		return new etqwVehicleView_Icarus;
	}
	if ( !idStr::Icmp( type, "player" ) ) {
		return new etqwVehicleView_Player;
	}
	return NULL;
}

float etqwVehicleView::Msec( void ) const {
	return (float)gameLocal.msec;
}

void etqwVehicleView::JointWorld( jointHandle_t joint, idVec3 &origin, idMat3 &axis ) const {
	if ( joint == INVALID_JOINT ) {
		origin = vehicle->GetRenderEntity()->origin;
		axis = vehicle->GetRenderEntity()->axis;
		return;
	}
	vehicle->GetJointWorldTransform( joint, gameLocal.time, origin, axis );
}

void etqwVehicleView::Init( etqwVehicle *v, const etqwViewParms_t &parms ) {
	vehicle = v;
	viewMode = parms;
	freshEntry = false;
	entryAim.Identity();
	SetupEyes();
}

void etqwVehicleView::SetupEyes( void ) {
	idAnimator *animator = vehicle->GetAnimator();
	eyeJoint = animator->GetJointHandle( viewMode.eyes );
	eyeBaseAxis.Identity();
	eyeOffset.Zero();
	eyeAxisOffset.Identity();
	eyeBaseOffset.Zero();
	eyeBaseJoint = INVALID_JOINT;
	if ( eyeJoint == INVALID_JOINT ) {
		gameLocal.Warning( "vehicle view: no eye joint '%s'", viewMode.eyes.c_str() );
	} else {
		eyeBaseJoint = animator->GetJointHandle( viewMode.eyePivot );
		if ( eyeBaseJoint == INVALID_JOINT ) {
			const jointInfo_t *info = animator->ModelDef() ? animator->ModelDef()->GetJoint( eyeJoint ) : NULL;
			eyeBaseJoint = info ? info->parentNum : INVALID_JOINT;
		}
		if ( eyeBaseJoint != INVALID_JOINT ) {
			idVec3 eyePos;
			idMat3 eyeAxis;
			animator->GetJointTransform( eyeJoint, gameLocal.time, eyePos, eyeAxis );
			animator->GetJointTransform( eyeBaseJoint, gameLocal.time, eyeBaseOffset, eyeBaseAxis );
			idMat3 eyeBaseAxisT = eyeBaseAxis.Transpose();
			eyeOffset = ( eyePos - eyeBaseOffset ) * eyeBaseAxisT;
			eyeAxisOffset = eyeBaseAxisT * eyeAxis;
		}
	}
	lastReturnedAxis = eyeBaseAxis;
}

void etqwVehicleView::GetDampingPos( idVec3 &pos ) const {
	idMat3 axis;
	JointWorld( eyeJoint, pos, axis );
}

void etqwVehicleView::GetDampingAxis( idMat3 &axis ) const {
	idVec3 pos;
	JointWorld( eyeJoint, pos, axis );
}

void etqwVehicleView::GetInitialViewAxis( idMat3 &axis ) const {
	idVec3 pos;
	JointWorld( eyeJoint, pos, axis );
}

void etqwVehicleView::OnPlayerEntered( etqwDriverView_t &dv ) {
	GetInitialViewAxis( dv.lastAxis );
	OnPlayerSwitched( dv, true );
}

void etqwVehicleView::OnPlayerSwitched( etqwDriverView_t &dv, bool newPosition ) {
	GetDampingAxis( dv.eyeAxis );
	freshEntry = true;
	if ( viewMode.matchPrevious || !newPosition ) {
		entryAim = dv.lastAxis;
	} else {
		GetInitialViewAxis( entryAim );
	}
	lastReturnedAxis = dv.lastAxis;
}

void etqwVehicleView::CalcNewViewAngles( idAngles &angles ) const {
	idMat3 dampAxis;
	GetDampingAxis( dampAxis );
	idMat3 angleMat = entryAim * dampAxis.Transpose();
	angles = angleMat[0].ToAngles();
}

void etqwVehicleView::DoFreshEntryAngles( etqwDriverView_t &dv, idAngles &viewAngles, idAngles &oldAngles ) {
	if ( freshEntry ) {
		idAngles oldViewAngles = oldAngles;
		freshEntry = false;
		CalcNewViewAngles( oldAngles );
		idAngles deltaAngles = viewAngles - oldViewAngles;
		viewAngles = oldAngles + deltaAngles;
		viewAngles.Normalize180();
	}
}

void etqwVehicleView::ClampViewAngles( etqwDriverView_t &dv, idAngles &viewAngles, const idAngles &oldViewAngles ) {
	idAngles oldAngles = oldViewAngles;
	DoFreshEntryAngles( dv, viewAngles, oldAngles );
	Etqw_ClampAngle( viewAngles, oldAngles, viewMode.clampPitch, 0, Msec() );
	Etqw_ClampAngle( viewAngles, oldAngles, viewMode.clampYaw, 1, Msec() );
}

void etqwVehicleView::DampEyeAxes( const idMat3 &oldAxes, idMat3 &outAxes ) const {
	idMat3 vAxes;
	GetDampingAxis( vAxes );
	if ( !viewMode.allowDamping ) {
		outAxes = vAxes;
		return;
	}
	idMat3 axes;
	for ( int i = 0; i < 3; i++ ) {
		axes[i] = oldAxes[i] + ( vAxes[i] - oldAxes[i] ) * viewMode.dampCopyFactor[i];
	}
	idQuat a = axes.ToQuat();
	idQuat b = vAxes.ToQuat();
	idQuat c;
	c.Slerp( a, b, idMath::ClampFloat( 0.0f, 1.0f, MS2SEC( Msec() ) / viewMode.dampSpeed ) );
	c.Normalize();
	outAxes = c.ToMat3();
	outAxes.FixDenormals();
}

void etqwVehicleView::CalcViewOrigin( const idMat3 &dampedAxis, const idVec3 &posIn, idVec3 &posOut, const idAngles &angles ) const {
	posOut = posIn;
}

void etqwVehicleView::CalcViewAxes( const idMat3 &axisIn, idMat3 &axisOut, const idAngles &angles ) const {
	axisOut = angles.ToMat3() * axisIn;
}

void etqwVehicleView::ClipView( idVec3 &viewOrigin, const idVec3 &pivotPoint ) const {
	static idClipModel *thirdPersonModel = NULL;
	if ( !thirdPersonModel ) {
		thirdPersonModel = new idClipModel( idTraceModel( idBounds( idVec3( -4.0f, -4.0f, -4.0f ), idVec3( 4.0f, 4.0f, 4.0f ) ) ) );
	}
	for ( idEntity *ent = vehicle->GetNextTeamEntity(); ent != NULL; ent = ent->GetNextTeamEntity() ) {
		if ( ent->IsType( idActor::Type ) ) {
			static_cast<idActor *>( ent )->UnlinkCombat();
		}
	}
	trace_t trace;
	gameLocal.clip.Translation( trace, pivotPoint, viewOrigin, thirdPersonModel, mat3_identity, MASK_SHOT_RENDERMODEL, vehicle );
	if ( trace.fraction != 1.0f ) {
		viewOrigin = trace.endpos;
		viewOrigin.z += ( 1.0f - trace.fraction ) * 32.0f;
		gameLocal.clip.Translation( trace, pivotPoint, viewOrigin, thirdPersonModel, mat3_identity, MASK_SHOT_RENDERMODEL, vehicle );
		viewOrigin = trace.endpos;
	}
	for ( idEntity *ent = vehicle->GetNextTeamEntity(); ent != NULL; ent = ent->GetNextTeamEntity() ) {
		if ( ent->IsType( idActor::Type ) && !ent->IsHidden() ) {
			static_cast<idActor *>( ent )->LinkCombat();
		}
	}
}

void etqwVehicleView::ClampFinalAxis( idMat3 &axis, const idMat3 &baseAxis, idMat3 &dampedAxis, float fovX, float fovY ) const {
	etqwAngleClamp_t pitchClamp = viewMode.clampDampedPitch;
	etqwAngleClamp_t yawClamp = viewMode.clampDampedYaw;
	pitchClamp.extents[0] += fovY * 0.5f;
	pitchClamp.extents[1] -= fovY * 0.5f;
	yawClamp.extents[0] += fovX * 0.5f;
	yawClamp.extents[1] -= fovX * 0.5f;

	idMat3 dampedAxisTransform = axis * dampedAxis.Transpose();
	idMat3 localAxis = axis * baseAxis.Transpose();
	idAngles localAngles = localAxis.ToAngles();
	idAngles tempAngles = localAngles;
	if ( !Etqw_ClampAngle( localAngles, tempAngles, pitchClamp, 0, Msec(), 0.00001f )
		|| !Etqw_ClampAngle( localAngles, tempAngles, yawClamp, 1, Msec(), 0.00001f ) ) {
		axis = localAngles.ToMat3() * baseAxis;
		dampedAxis = dampedAxisTransform.TransposeMultiply( axis );
	}
}

void etqwVehicleView::CalcThirdPersonView( const idVec3 &fpOrigin, const idMat3 &fpAxis, idVec3 &outOrigin, idMat3 &outAxis ) const {
	idVec3 origin = fpOrigin;
	idVec3 focusPoint = origin + fpAxis[0] * viewMode.cameraFocus + vehicle->GetPhysics()->GetAxis()[2] * viewMode.cameraFocusHeight;
	idVec3 view = origin;
	view.z += 8.0f + viewMode.cameraHeight;
	idAngles angles = fpAxis.ToAngles();
	view -= viewMode.cameraDistance * fpAxis[0];

	ClipView( view, origin );

	focusPoint -= view;
	float focusDist = idMath::Sqrt( focusPoint[0] * focusPoint[0] + focusPoint[1] * focusPoint[1] );
	if ( focusDist < 1.0f ) {
		focusDist = 1.0f;
	}
	angles.pitch = -RAD2DEG( atan2( focusPoint.z, focusDist ) );

	outOrigin = view;
	outAxis = angles.ToMat3();
}

void etqwVehicleView::CalculateViewPos( etqwDriverView_t &dv, idVec3 &origin, idMat3 &axis, float fovX, float fovY ) {
	if ( freshEntry ) {
		idAngles tempAngles = dv.viewAngles;
		ClampViewAngles( dv, dv.viewAngles, tempAngles );
		freshEntry = true;
	}
	DampEyeAxes( dv.eyeAxis, dv.eyeAxis );
	GetDampingPos( dv.eyeOrigin );

	CalcViewAxes( dv.eyeAxis, axis, dv.viewAngles );

	idMat3 baseAxis;
	GetDampingAxis( baseAxis );
	ClampFinalAxis( axis, baseAxis, dv.eyeAxis, fovX, fovY );

	CalcViewOrigin( dv.eyeAxis, dv.eyeOrigin, origin, dv.viewAngles );

	if ( viewMode.thirdPerson ) {
		CalcThirdPersonView( origin, axis, origin, axis );
	}
	lastReturnedAxis = axis;
}

void etqwVehicleView_Icarus::SetupEyes( void ) {
	eyeJoint = INVALID_JOINT;
	eyeBaseJoint = INVALID_JOINT;
	eyeOffset.Zero();
	eyeAxisOffset.Identity();
	eyeBaseOffset.Zero();
	eyeBaseAxis.Identity();
	lastReturnedAxis.Identity();
}

void etqwVehicleView_Icarus::CalculateViewPos( etqwDriverView_t &dv, idVec3 &origin, idMat3 &axis, float fovX, float fovY ) {
	if ( freshEntry ) {
		idAngles tempAngles = dv.viewAngles;
		ClampViewAngles( dv, dv.viewAngles, tempAngles );
		freshEntry = true;
	}
	origin = vehicle->GetPhysics()->GetOrigin();
	axis = dv.viewAngles.ToMat3();
	origin.z += pm_normalviewheight.GetFloat();
	lastReturnedAxis = axis;
}

void etqwVehicleView_Player::SetupEyes( void ) {
	eyeJoint = INVALID_JOINT;
	eyeBaseJoint = INVALID_JOINT;
	eyeOffset.Zero();
	eyeAxisOffset.Identity();
	eyeBaseOffset.Zero();
	eyeBaseAxis.Identity();
	lastReturnedAxis.Identity();
}

void etqwVehicleView_Player::GetDampingPos( idVec3 &pos ) const {
	pos = vehicle->GetRenderEntity()->origin + idVec3( 0.0f, 0.0f, 72.0f );
}

void etqwVehicleView_Pivot::GetDampingAxis( idMat3 &axis ) const {
	axis = vehicle->GetRenderEntity()->axis;
}

void etqwVehicleView_Pivot::GetDampingPos( idVec3 &pos ) const {
	idMat3 axis;
	JointWorld( eyeBaseJoint, pos, axis );
}

void etqwVehicleView_Pivot::CalcViewOrigin( const idMat3 &dampedAxis, const idVec3 &posIn, idVec3 &posOut, const idAngles &angles ) const {
	idMat3 gunRotation = mat3_identity;
	if ( viewMode.followPitch ) {
		gunRotation *= PitchMat( angles.pitch );
	}
	if ( viewMode.followYaw ) {
		gunRotation *= YawMat( angles.yaw );
	}
	posOut = posIn + ( eyeOffset * eyeBaseAxis ) * gunRotation * dampedAxis;
}

void etqwVehicleView_FreePivot::GetDampingAxis( idMat3 &axis ) const {
	axis = mat3_identity;
}

void etqwVehicleView_FreePivot::CalcNewViewAngles( idAngles &angles ) const {
	angles = entryAim[0].ToAngles();
}

void etqwVehicleView_FreePivot::ClampViewAngles( etqwDriverView_t &dv, idAngles &viewAngles, const idAngles &oldViewAngles ) {
	if ( !freshEntry ) {
		idAngles oldFinalViewAngles = lastReturnedAxis.ToAngles();
		float rs, rc;
		idMath::SinCos( DEG2RAD( oldFinalViewAngles.roll ), rs, rc );
		idMat2 rotMat( rc, rs, -rs, rc );
		idAngles deltaAngles = ( viewAngles - oldViewAngles ).Normalize180();
		idVec2 deltaVec( deltaAngles.yaw, deltaAngles.pitch );
		deltaVec *= rotMat;
		deltaAngles.yaw = deltaVec[0];
		deltaAngles.pitch = deltaVec[1];
		viewAngles = oldViewAngles + deltaAngles;
	}

	idAngles oldAngles = oldViewAngles;
	DoFreshEntryAngles( dv, viewAngles, oldAngles );

	etqwAngleClamp_t flipClamp;
	flipClamp.Clear();
	flipClamp.extents.Set( -80.0f, 80.0f );
	flipClamp.enabled = true;
	Etqw_ClampAngle( viewAngles, oldAngles, flipClamp, 0, Msec() );

	idMat3 ownerAxis = vehicle->GetRenderEntity()->axis;
	idMat3 dampingAxis;
	GetDampingAxis( dampingAxis );
	idMat3 dampingSpaceToClampSpace = ownerAxis.TransposeMultiply( dampingAxis );

	idAngles ownerSpaceOldAngles = ( oldAngles.ToForward() * dampingSpaceToClampSpace ).ToAngles();
	idAngles ownerSpaceAngles = ( viewAngles.ToForward() * dampingSpaceToClampSpace ).ToAngles();
	ownerSpaceAngles.Normalize180();
	ownerSpaceOldAngles.Normalize180();
	Etqw_ClampAngle( ownerSpaceAngles, ownerSpaceOldAngles, viewMode.clampPitch, 0, Msec() );
	Etqw_ClampAngle( ownerSpaceAngles, ownerSpaceOldAngles, viewMode.clampYaw, 1, Msec() );

	viewAngles = ( dampingSpaceToClampSpace.Transpose() * ownerSpaceAngles.ToForward() ).ToAngles();
	viewAngles.Normalize180();
}

void etqwVehicleView_FreePivot::CalcViewAxes( const idMat3 &axisIn, idMat3 &axisOut, const idAngles &angles ) const {
	axisOut = angles.ToMat3() * axisIn;
	const idMat3 &ownerAxes = vehicle->GetRenderEntity()->axis;
	axisOut[2] = ownerAxes[2];
	axisOut[1] = axisOut[2].Cross( axisOut[0] );
	axisOut[1].Normalize();
	axisOut[2] = axisOut[0].Cross( axisOut[1] );
	axisOut[2].Normalize();
}

void etqwVehicleView_FreePivot::CalculateViewPos( etqwDriverView_t &dv, idVec3 &origin, idMat3 &axis, float fovX, float fovY ) {
	if ( freshEntry ) {
		idAngles tempAngles = dv.viewAngles;
		ClampViewAngles( dv, dv.viewAngles, tempAngles );
		freshEntry = true;
	}
	DampEyeAxes( dv.eyeAxis, dv.eyeAxis );
	GetDampingPos( dv.eyeOrigin );
	CalcViewAxes( dv.eyeAxis, axis, dv.viewAngles );
	ClampFinalAxis( axis, mat3_identity, dv.eyeAxis, fovX, fovY );
	CalcViewOrigin( axis, dv.eyeOrigin, origin, ang_zero );
	if ( viewMode.thirdPerson ) {
		CalcThirdPersonView( origin, axis, origin, axis );
	}
	lastReturnedAxis = axis;
}

void etqwVehicleView_Smooth::Init( etqwVehicle *v, const etqwViewParms_t &parms ) {
	previousAimMatrix.Identity();
	previousRawAimMatrix.Identity();
	previousCameraDistance = parms.cameraDistance;
	previousCameraHeightDelta = 0.0f;
	firstFrame = true;
	etqwVehicleView::Init( v, parms );
	eyeJoint = vehicle->GetAnimator()->GetJointHandle( viewMode.eyes );
}

void etqwVehicleView_Smooth::GetInitialViewAxis( idMat3 &axis ) const {
	axis = vehicle->GetPhysics()->GetAxis();
}

void etqwVehicleView_Smooth::OnPlayerSwitched( etqwDriverView_t &dv, bool newPosition ) {
	freshEntry = true;
	if ( viewMode.matchPrevious || !newPosition ) {
		entryAim = dv.lastAxis;
	} else {
		GetInitialViewAxis( entryAim );
	}
	lastReturnedAxis = dv.lastAxis;
	firstFrame = true;
	previousAimMatrix.Identity();
	previousRawAimMatrix.Identity();
	previousCameraDistance = viewMode.cameraDistance;
	previousCameraHeightDelta = 0.0f;
}

void etqwVehicleView_Smooth::CalcNewViewAngles( idAngles &angles ) const {
	idAngles ownerAngles = vehicle->GetPhysics()->GetAxis()[0].ToAngles();
	angles = entryAim[0].ToAngles();
	angles.yaw -= ownerAngles.yaw;
	angles.Normalize180();
}

void etqwVehicleView_Smooth::ClampViewAngles( etqwDriverView_t &dv, idAngles &viewAngles, const idAngles &oldViewAngles ) {
	idAngles oldAngles = oldViewAngles;
	DoFreshEntryAngles( dv, viewAngles, oldAngles );

	const idMat3 &ownerAxes = vehicle->GetPhysics()->GetAxis();
	const idMat3 ownerAxesT = ownerAxes.Transpose();
	idAngles ownerAngles = ownerAxes.ToAngles();
	viewAngles.yaw += ownerAngles.yaw;
	oldAngles.yaw += ownerAngles.yaw;

	idAngles localSpaceViewAngles = ( viewAngles.ToMat3() * ownerAxesT ).ToAngles();
	idAngles localSpaceOldAngles = ( oldAngles.ToMat3() * ownerAxesT ).ToAngles();
	Etqw_ClampAngle( localSpaceViewAngles, localSpaceOldAngles, viewMode.clampPitch, 0, Msec() );
	Etqw_ClampAngle( localSpaceViewAngles, localSpaceOldAngles, viewMode.clampYaw, 1, Msec() );

	viewAngles = ( localSpaceViewAngles.ToMat3() * ownerAxes )[0].ToAngles();
	viewAngles.yaw -= ownerAngles.yaw;
	viewAngles.roll = 0.0f;
}

void etqwVehicleView_Smooth::CalculateAimMatrix( evalState_t &state ) {
	idMat3 yawMat = idRotation( vec3_origin, idVec3( 0.0f, 0.0f, 1.0f ), -state.viewAngles.yaw - state.ownerAngles.yaw ).ToMat3();
	idMat3 pitchMat = idRotation( vec3_origin, idVec3( 0.0f, 1.0f, 0.0f ), -state.viewAngles.pitch ).ToMat3();
	state.aimMatrix = pitchMat * yawMat;
}

idVec3 etqwVehicleView_Smooth::CalculateCameraDelta( evalState_t &state ) {
	return idVec3( -viewMode.cameraDistance, 0.0f, viewMode.cameraHeight ) * state.aimMatrix;
}

void etqwVehicleView_Smooth::ClampToViewConstraints( evalState_t &state ) {
	idAngles localAxisAngles = ( state.cameraAxis * state.ownerAxesT ).ToAngles();
	idAngles clampedAxisAngles = localAxisAngles;
	bool changed = !Etqw_ClampAngle( clampedAxisAngles, localAxisAngles, viewMode.clampPitch, 0, Msec() );
	changed |= !Etqw_ClampAngle( clampedAxisAngles, localAxisAngles, viewMode.clampYaw, 1, Msec() );
	if ( changed ) {
		state.cameraAxis = clampedAxisAngles.ToMat3() * state.ownerAxes;
	}
}

void etqwVehicleView_Smooth::DampenMotion( evalState_t &state ) {
	if ( firstFrame ) {
		return;
	}
	idMat3 aimingDiff = previousAimMatrix.Transpose() * ( state.ownerYawAxis.Transpose() * state.aimMatrix );
	idMat3 resultDiff = state.oldAxis.Transpose() * state.cameraAxis;
	resultDiff = resultDiff * aimingDiff.Transpose();
	idAngles angleDiff = resultDiff.ToAngles();
	angleDiff.yaw = DampenYaw( angleDiff.yaw );
	angleDiff.pitch = DampenPitch( angleDiff.pitch );
	resultDiff = angleDiff.ToMat3();
	state.cameraAxis = state.oldAxis * resultDiff * aimingDiff;

	idAngles tempAngles = state.cameraAxis.ToAngles();
	tempAngles.yaw = idMath::Floor( tempAngles.yaw * 100000.0f ) / 100000.0f;
	tempAngles.pitch = idMath::Floor( tempAngles.pitch * 100000.0f ) / 100000.0f;
	tempAngles.roll = idMath::Floor( tempAngles.roll * 100000.0f ) / 100000.0f;
	state.cameraAxis = tempAngles.ToMat3();

	idVec3 newUp( 0.0f, 0.0f, 1.0f );
	idVec3 newRight = newUp.Cross( state.cameraAxis[0] );
	newRight.Normalize();
	newUp = state.cameraAxis[0].Cross( newRight );
	newUp.Normalize();
	state.cameraAxis[1] = newRight;
	state.cameraAxis[2] = newUp;
}

void etqwVehicleView_Smooth::CalculateViewPos( etqwDriverView_t &dv, idVec3 &origin, idMat3 &axis, float fovX, float fovY ) {
	if ( freshEntry ) {
		idAngles tempAngles = dv.viewAngles;
		ClampViewAngles( dv, dv.viewAngles, tempAngles );
		freshEntry = true;
	}

	sdPhysics_RigidBodyMultiple *physics = vehicle->GetRBPhysics();
	evalState_t state;
	state.oldOrigin = dv.lastOrigin;
	state.oldAxis = dv.lastAxis;
	state.viewAngles = dv.viewAngles;
	state.ownerOrigin = physics->GetOrigin();
	state.ownerAxes = physics->GetAxis();
	state.ownerAxesT = state.ownerAxes.Transpose();
	state.ownerAngles = state.ownerAxes.ToAngles();
	state.ownerYawAxis = YawMat( state.ownerAngles.yaw );
	state.ownerVelocity = physics->GetLinearVelocity();
	idVec3 ownerDirection = state.ownerVelocity;
	state.ownerSpeed = ownerDirection.NormalizeFast();
	state.timeStep = MS2SEC( Msec() );
	state.cameraAxis = dv.lastAxis;

	if ( eyeJoint != INVALID_JOINT ) {
		idMat3 tempAxes;
		JointWorld( eyeJoint, state.ownerOrigin, tempAxes );
	}
	state.ownerCenter = physics->GetBounds().GetCenter() * state.ownerAxes + physics->GetOrigin();

	CalculateAimMatrix( state );
	idVec3 cameraDelta = CalculateCameraDelta( state );
	state.cameraOrigin = cameraDelta + state.ownerOrigin;
	previousRawAimMatrix = state.aimMatrix;

	idVec3 focusPoint = state.ownerOrigin + idVec3( 0.0f, 0.0f, viewMode.cameraHeight );
	idVec3 deltaToCar = focusPoint - state.cameraOrigin;
	deltaToCar.Normalize();
	state.cameraAxis = deltaToCar.ToMat3();

	ClampToViewConstraints( state );

	state.cameraAxis = state.cameraAxis[0].ToAngles().ToMat3();

	float focusLength = ( focusPoint - state.cameraOrigin ).Length();

	DampenMotion( state );
	previousAimMatrix = state.ownerYawAxis.Transpose() * state.aimMatrix;

	state.cameraOrigin = focusPoint - state.cameraAxis[0] * focusLength;

	ClipView( state.cameraOrigin, state.ownerCenter );

	float heightDelta = 0.0f;
	{
		idBounds absBounds = physics->GetAbsBounds();
		idVec3 start = state.cameraOrigin;
		idVec3 end = state.cameraOrigin;
		start.z += absBounds[1].z - absBounds[0].z;
		if ( absBounds.LineIntersection( start, end ) ) {
			trace_t trace;
			for ( int i = 0; i < physics->GetNumClipModels(); i++ ) {
				idClipModel *cm = physics->GetClipModel( i );
				if ( !cm || !cm->GetContents() ) {
					continue;
				}
				gameLocal.clip.TranslationModel( trace, start, end, NULL, mat3_identity, -1, cm->Handle(), cm->GetOrigin(), cm->GetAxis() );
				if ( trace.fraction < 1.0f ) {
					heightDelta = Max( heightDelta, trace.endpos.z + 8.0f - state.cameraOrigin.z );
				}
			}
		}
	}
	if ( heightDelta < previousCameraHeightDelta ) {
		heightDelta -= ( heightDelta - previousCameraHeightDelta ) * ( 1.0f - viewMode.dampSpeed );
		if ( heightDelta < 0.001f ) {
			heightDelta = 0.001f;
		}
	}
	if ( heightDelta > 0.0f ) {
		state.cameraOrigin.z += heightDelta;
		ClipView( state.cameraOrigin, state.ownerCenter );
	}

	idVec3 distanceClampDirection = state.ownerCenter - state.cameraOrigin;
	float newDistance = distanceClampDirection.Normalize();
	if ( newDistance > previousCameraDistance ) {
		newDistance -= ( newDistance - previousCameraDistance ) * ( 1.0f - viewMode.dampSpeed );
	}
	state.cameraOrigin = state.ownerCenter - distanceClampDirection * newDistance;
	previousCameraDistance = newDistance;
	previousCameraHeightDelta = heightDelta;

	origin = state.cameraOrigin;
	axis = state.cameraAxis;
	idMat3 temp = mat3_identity;
	ClampFinalAxis( axis, mat3_identity, temp, fovX, fovY );
	lastReturnedAxis = axis;
	firstFrame = false;
}

void etqwVehicleView_SmoothFree::ClampViewAngles( etqwDriverView_t &dv, idAngles &viewAngles, const idAngles &oldViewAngles ) {
	idAngles oldAngles = oldViewAngles;
	DoFreshEntryAngles( dv, viewAngles, oldAngles );

	const idMat3 &ownerAxes = vehicle->GetPhysics()->GetAxis();
	const idMat3 ownerAxesT = ownerAxes.Transpose();
	idAngles localSpaceViewAngles = ( viewAngles.ToMat3() * ownerAxesT ).ToAngles();
	idAngles localSpaceOldAngles = ( oldAngles.ToMat3() * ownerAxesT ).ToAngles();
	Etqw_ClampAngle( localSpaceViewAngles, localSpaceOldAngles, viewMode.clampPitch, 0, Msec() );
	Etqw_ClampAngle( localSpaceViewAngles, localSpaceOldAngles, viewMode.clampYaw, 1, Msec() );
	viewAngles = ( localSpaceViewAngles.ToMat3() * ownerAxes ).ToAngles();
	viewAngles.roll = 0.0f;
}

void etqwVehicleView_SmoothFree::CalcNewViewAngles( idAngles &angles ) const {
	angles = entryAim[0].ToAngles();
}

void etqwVehicleView_SmoothFree::CalculateAimMatrix( evalState_t &state ) {
	state.aimMatrix = state.viewAngles.ToMat3();
}

void etqwVehicleView_SmoothLocked::OnPlayerSwitched( etqwDriverView_t &dv, bool newPosition ) {
	etqwVehicleView_Smooth::OnPlayerSwitched( dv, newPosition );
	topHat = false;
	topHatTransition = 0.0f;
	previousViewAngles = dv.viewAngles;
}

void etqwVehicleView_SmoothLocked::ClampViewAngles( etqwDriverView_t &dv, idAngles &viewAngles, const idAngles &oldViewAngles ) {
	if ( !dv.topHat ) {
		idAngles ownerAngles = vehicle->GetPhysics()->GetAxis()[0].ToAngles();
		viewAngles = dv.lastAxis[0].ToAngles();
		viewAngles.yaw -= ownerAngles.yaw;
		viewAngles.roll = 0.0f;
		viewAngles.Normalize180();
		freshEntry = false;
	} else {
		idAngles oldAngles = oldViewAngles;
		DoFreshEntryAngles( dv, viewAngles, oldAngles );
		viewAngles.Normalize180();
		viewAngles.pitch = idMath::ClampFloat( -40.0f, 40.0f, viewAngles.pitch );
	}
}

void etqwVehicleView_SmoothLocked::CalculateViewPos( etqwDriverView_t &dv, idVec3 &origin, idMat3 &axis, float fovX, float fovY ) {
	topHat = dv.topHat;
	if ( topHat ) {
		topHatTransition += MS2SEC( Msec() ) * 2.0f;
	} else {
		topHatTransition -= MS2SEC( Msec() ) * 2.0f;
	}
	topHatTransition = idMath::ClampFloat( 0.0f, 1.0f, topHatTransition );
	etqwVehicleView_Smooth::CalculateViewPos( dv, origin, axis, fovX, fovY );
}

void etqwVehicleView_SmoothLocked::CalculateAimMatrix( evalState_t &state ) {
	idAngles idealAngles( state.ownerAngles.pitch * 0.5f, state.ownerAngles.yaw, 0.0f );
	if ( idealAngles.pitch < -25.0f ) {
		idealAngles.pitch = -25.0f;
	}
	if ( !firstFrame ) {
		idAngles fromAngles = previousRawAimMatrix.ToAngles();
		float pitchDiff = AngleDelta( idealAngles.pitch, fromAngles.pitch );
		float pitchDampSpeed = viewMode.dampSpeed * viewMode.dampSpeed;
		float ownerSpeedSqr = state.ownerSpeed * state.ownerSpeed * 0.0254f;
		if ( ownerSpeedSqr < 7500.0f ) {
			pitchDampSpeed += ( viewMode.dampSpeed - pitchDampSpeed ) * ( 1.0f - ( ownerSpeedSqr / 7500.0f ) );
		}
		idealAngles.pitch = idMath::AngleNormalize180( fromAngles.pitch + pitchDiff * pitchDampSpeed );
	}
	state.aimMatrix = idealAngles.ToMat3();
}

idVec3 etqwVehicleView_SmoothLocked::CalculateCameraDelta( evalState_t &state ) {
	const float cameraDist = viewMode.cameraDistance;
	const float cameraHeight = viewMode.cameraHeight;
	idVec3 cameraDelta = idVec3( -cameraDist, 0.0f, cameraHeight ) * state.aimMatrix;
	idVec3 currentDelta = state.oldOrigin - state.ownerOrigin;
	if ( !firstFrame && topHatTransition < 1.0f ) {
		sdPhysics_RigidBodyMultiple *physics = vehicle->GetRBPhysics();
		idVec3 futureDelta = cameraDelta;
		idVec3 futurePredictedPosition = state.ownerOrigin + state.ownerAxes[0] * 128.0f;
		idVec3 turningPredict = 15.0f * ( physics->GetAngularVelocity() * state.ownerAxes[2] ) * state.ownerAxes[1];
		if ( state.ownerAxes[0] * state.ownerVelocity < 0.0f ) {
			turningPredict = -turningPredict;
		}
		futurePredictedPosition += turningPredict;
		idVec3 directionToFuture = futurePredictedPosition - state.ownerOrigin;
		float distanceFromHere = directionToFuture.Normalize();
		if ( distanceFromHere < 32.0f ) {
			futureDelta = currentDelta;
		} else {
			directionToFuture.z = cameraHeight;
			directionToFuture.x *= -cameraDist;
			directionToFuture.y *= -cameraDist;
			futureDelta = directionToFuture;
		}
		float currentYawAngle = RAD2DEG( idMath::ATan( currentDelta.y, currentDelta.x ) );
		float newYawAngle = RAD2DEG( idMath::ATan( futureDelta.y, futureDelta.x ) );
		float yawDiff = AngleDelta( newYawAngle, currentYawAngle );
		float maxRotateSpeedMin = 360.0f * state.timeStep;
		float maxRotateSpeedMax = 2000.0f * state.timeStep;
		float maxRotateSpeed = maxRotateSpeedMin + ( maxRotateSpeedMax - maxRotateSpeedMin ) * idMath::Fabs( yawDiff ) / 180.0f;
		yawDiff = idMath::ClampFloat( -maxRotateSpeed, maxRotateSpeed, yawDiff );
		newYawAngle = currentYawAngle + yawDiff;
		futureDelta.x = cameraDist * idMath::Cos( DEG2RAD( newYawAngle ) );
		futureDelta.y = cameraDist * idMath::Sin( DEG2RAD( newYawAngle ) );
		cameraDelta = futureDelta;
	}
	idVec3 noTopHatFutureDelta = cameraDelta;

	if ( topHatTransition > 0.0f ) {
		idAngles topHatViewAngles = state.viewAngles;
		topHatViewAngles.yaw += state.ownerAngles.yaw;

		if ( topHatTransition >= 1.0f ) {
			float aimingDiff = AngleDelta( state.viewAngles.yaw, previousViewAngles.yaw );
			float resultDiff = AngleDelta( topHatViewAngles.yaw, state.oldAxis.ToAngles().yaw );
			resultDiff = AngleDelta( resultDiff, aimingDiff );
			topHatViewAngles.yaw -= resultDiff * 0.8f;
		}

		idVec3 topHatDelta = topHatViewAngles.ToMat3()[0] * -cameraDist;
		topHatDelta.z += cameraHeight;

		if ( topHatTransition < 1.0f ) {
			cameraDelta.Lerp( noTopHatFutureDelta, topHatDelta, topHatTransition );
			idVec3 deltaDirection = cameraDelta;
			float deltaLength = deltaDirection.Normalize();
			if ( deltaLength > idMath::FLT_EPSILON ) {
				cameraDelta = deltaDirection * topHatDelta.Length();
			} else {
				cameraDelta = currentDelta;
			}
		} else {
			cameraDelta = topHatDelta;
		}
	}

	previousViewAngles = state.viewAngles;
	return cameraDelta;
}

void etqwVehicleView_SmoothLocked::ClampToViewConstraints( evalState_t &state ) {
	if ( !topHat ) {
		return;
	}
	idAngles localAxisAngles = ( state.cameraAxis * state.ownerAxesT ).ToAngles();
	localAxisAngles.roll = 0.0f;
	idAngles clampedAxisAngles = localAxisAngles;
	clampedAxisAngles.pitch = idMath::ClampFloat( -40.0f, 40.0f, clampedAxisAngles.pitch );
	if ( localAxisAngles != clampedAxisAngles ) {
		state.cameraAxis = clampedAxisAngles.ToMat3() * state.ownerAxes;
	}
}

void etqwVehicleView_SmoothLocked::DampenMotion( evalState_t &state ) {
	if ( topHatTransition != 1.0f ) {
		etqwVehicleView_Smooth::DampenMotion( state );
	}
}

float etqwVehicleView_SmoothLocked::DampenYaw( float input ) const {
	return input * ( viewMode.dampSpeed + ( 1.0f - viewMode.dampSpeed ) * topHatTransition );
}

float etqwVehicleView_SmoothLocked::DampenPitch( float input ) const {
	return input * ( viewMode.dampSpeed + ( 1.0f - viewMode.dampSpeed ) * topHatTransition );
}

bool etqwTurretAimer::Init( etqwVehicle *o, const idDict &weapon, const etqwAngleClamp_t &clampYaw, const etqwAngleClamp_t &clampPitch ) {
	owner = o;
	idAnimator *animator = owner->GetAnimator();
	gunJoints[ JOINT_YAW ] = animator->GetJointHandle( weapon.GetString( "gunJointYaw" ) );
	gunJoints[ JOINT_PITCH ] = animator->GetJointHandle( weapon.GetString( "gunJointPitch" ) );
	gunJoints[ JOINT_BARREL ] = animator->GetJointHandle( weapon.GetString( "weapon1_muzzle" ) );
	gunJoints[ JOINT_SHOULDER ] = animator->GetJointHandle( weapon.GetString( "gunJointShoulder" ) );
	if ( gunJoints[ JOINT_YAW ] == INVALID_JOINT || gunJoints[ JOINT_PITCH ] == INVALID_JOINT || gunJoints[ JOINT_BARREL ] == INVALID_JOINT ) {
		return false;
	}

	memset( &yawInfo, 0, sizeof( yawInfo ) );
	memset( &pitchInfo, 0, sizeof( pitchInfo ) );
	yawInfo.clamp = clampYaw;
	pitchInfo.clamp = clampPitch;
	InitMotorSound( yawInfo, 450 + gunJoints[ JOINT_YAW ] );
	InitMotorSound( pitchInfo, 450 + 256 + gunJoints[ JOINT_PITCH ] );

	idVec3 baseJointPositions[ NUM_JOINTS ];
	for ( int i = 0; i < NUM_JOINTS; i++ ) {
		if ( gunJoints[i] == INVALID_JOINT ) {
			baseJointPositions[i].Zero();
			baseAxes[i].Identity();
		} else {
			animator->GetJointTransform( gunJoints[i], gameLocal.time, baseJointPositions[i], baseAxes[i] );
		}
	}
	ikPaths[ IK_SHOULDER ] = baseJointPositions[ JOINT_SHOULDER ];
	ikPaths[ IK_BASE ] = baseJointPositions[ JOINT_YAW ] - baseJointPositions[ JOINT_SHOULDER ];
	ikPaths[ IK_YAW ] = baseJointPositions[ JOINT_PITCH ] - baseJointPositions[ JOINT_YAW ];
	ikPaths[ IK_PITCH ] = baseJointPositions[ JOINT_BARREL ] - baseJointPositions[ JOINT_PITCH ];
	yawTranspose = baseAxes[ JOINT_YAW ].Transpose();
	pitchTranspose = baseAxes[ JOINT_PITCH ].Transpose();
	InitAngles( weapon.GetBool( "invert_pitch" ), baseJointPositions );
	return true;
}

void etqwTurretAimer::Init( idAnimatedEntity *o, bool fixupBarrel, bool invertPitch, int anim, jointHandle_t yawJoint, jointHandle_t pitchJoint, jointHandle_t barrelJoint, jointHandle_t shoulderJoint, const etqwAngleClamp_t &clampYaw, const etqwAngleClamp_t &clampPitch ) {
	owner = o;
	idAnimator *animator = owner->GetAnimator();
	gunJoints[ JOINT_YAW ] = yawJoint;
	gunJoints[ JOINT_PITCH ] = pitchJoint;
	gunJoints[ JOINT_BARREL ] = barrelJoint;
	gunJoints[ JOINT_SHOULDER ] = shoulderJoint;

	memset( &yawInfo, 0, sizeof( yawInfo ) );
	memset( &pitchInfo, 0, sizeof( pitchInfo ) );
	yawInfo.clamp = clampYaw;
	pitchInfo.clamp = clampPitch;
	InitMotorSound( yawInfo, 450 + gunJoints[ JOINT_YAW ] );
	InitMotorSound( pitchInfo, 450 + 256 + gunJoints[ JOINT_PITCH ] );

	idVec3 baseJointPositions[ NUM_JOINTS ];
	for ( int i = 0; i < NUM_JOINTS; i++ ) {
		if ( gunJoints[i] == INVALID_JOINT ) {
			baseJointPositions[i].Zero();
			baseAxes[i].Identity();
		} else {
			owner->GetJointTransformForAnim( gunJoints[i], anim, gameLocal.time, baseJointPositions[i], baseAxes[i] );
		}
	}
	ikPaths[ IK_SHOULDER ] = baseJointPositions[ JOINT_SHOULDER ];
	ikPaths[ IK_BASE ] = baseJointPositions[ JOINT_YAW ] - baseJointPositions[ JOINT_SHOULDER ];
	ikPaths[ IK_YAW ] = baseJointPositions[ JOINT_PITCH ] - baseJointPositions[ JOINT_YAW ];
	ikPaths[ IK_PITCH ] = baseJointPositions[ JOINT_BARREL ] - baseJointPositions[ JOINT_PITCH ];
	yawTranspose = baseAxes[ JOINT_YAW ].Transpose();
	pitchTranspose = baseAxes[ JOINT_PITCH ].Transpose();

	if ( fixupBarrel && gunJoints[ JOINT_BARREL ] != INVALID_JOINT ) {
		animator->SetJointAxis( gunJoints[ JOINT_BARREL ], JOINTMOD_LOCAL, baseAxes[ JOINT_BARREL ].Transpose() );
		idVec3 unused;
		animator->GetJointTransform( gunJoints[ JOINT_BARREL ], gameLocal.time, unused, baseAxes[ JOINT_BARREL ] );
	}
	InitAngles( invertPitch, baseJointPositions );
}

void etqwTurretAimer::InitAngles( bool invertPitch, const idVec3 *baseJointPositions ) {
	{
		idVec3 temp = baseJointPositions[ JOINT_BARREL ] - baseJointPositions[ JOINT_YAW ];
		yawInfo.initialAngle = RAD2DEG( atan2( temp.y, temp.x ) );
		temp *= baseAxes[ JOINT_BARREL ].Transpose();
		temp.z = 0.0f;
		yawInfo.arcLength = temp.Normalize();
		yawInfo.offsetAngle = 180.0f - RAD2DEG( atan2( temp.y, temp.x ) );
	}
	{
		idVec3 temp = baseJointPositions[ JOINT_BARREL ] - baseJointPositions[ JOINT_PITCH ];
		pitchInfo.initialAngle = RAD2DEG( atan2( temp.z, temp.x ) );
		temp *= baseAxes[ JOINT_BARREL ].Transpose();
		temp.y = 0.0f;
		pitchInfo.arcLength = temp.Normalize();
		pitchInfo.offsetAngle = 180.0f - RAD2DEG( atan2( temp.z, temp.x ) );
		if ( invertPitch ) {
			pitchInfo.offsetAngle = -pitchInfo.offsetAngle;
		}
	}
}

bool etqwTurretAimer::TargetClose( void ) const {
	if ( idMath::Fabs( idMath::AngleNormalize180( yawInfo.current - yawInfo.ideal ) ) > 3.0f ) {
		return false;
	}
	if ( idMath::Fabs( idMath::AngleNormalize180( pitchInfo.current - pitchInfo.ideal ) ) > 3.0f ) {
		return false;
	}
	return true;
}

bool etqwTurretAimer::CalcAngle( float targetDistance, float arcLength, float angle, float &out ) {
	float sidea = arcLength;
	float sideb = targetDistance;
	float angleb = DEG2RAD( angle );
	if ( sidea == 0.0f || sideb == 0.0f ) {
		return false;
	}
	float temp = sidea * sin( angleb ) / sideb;
	if ( idMath::Fabs( temp ) > 1.0f ) {
		return false;
	}
	float anglea = asin( temp );
	out = 180.0f - RAD2DEG( anglea + angleb );
	return true;
}

void etqwTurretAimer::SetTarget( const idVec3 &_target ) {
	const idMat3 &bindAxes = owner->GetRenderEntity()->axis;
	const idVec3 &bindOrg = owner->GetRenderEntity()->origin;

	idMat3 yawJointAxis;
	idVec3 yawJointOrg;
	if ( gunJoints[ JOINT_SHOULDER ] != INVALID_JOINT ) {
		idMat3 currentAxes;
		idVec3 currentOrigin;
		owner->GetAnimator()->GetJointTransform( gunJoints[ JOINT_SHOULDER ], gameLocal.time, currentOrigin, currentAxes );
		idMat3 transform = baseAxes[ JOINT_SHOULDER ].Transpose() * currentAxes;
		idVec3 shoulderOrg = bindOrg + ( currentOrigin * bindAxes );
		yawJointAxis = transform * bindAxes;
		yawJointOrg = shoulderOrg + ( yawJointAxis * ikPaths[ IK_BASE ] );
	} else {
		yawJointAxis = bindAxes;
		yawJointOrg = bindOrg + ( yawJointAxis * ikPaths[ IK_BASE ] );
	}

	{
		idVec3 target = _target - yawJointOrg;
		target *= yawJointAxis.Transpose();
		target.z = 0.0f;
		yawInfo.ideal = RAD2DEG( atan2( target.y, target.x ) );
		float angle;
		if ( CalcAngle( target.Length(), yawInfo.arcLength, yawInfo.offsetAngle, angle ) ) {
			yawInfo.ideal += angle - yawInfo.initialAngle;
		}
	}
	if ( yawInfo.clamp.enabled ) {
		yawInfo.ideal = idMath::ClampFloat( yawInfo.clamp.extents[0], yawInfo.clamp.extents[1], yawInfo.ideal );
	}

	idMat3 pitchJointAxis = YawMat( yawInfo.ideal ) * yawJointAxis;
	idVec3 pitchJointOrg = yawJointOrg + ( pitchJointAxis * ikPaths[ IK_YAW ] );
	{
		idVec3 target = _target - pitchJointOrg;
		target *= pitchJointAxis.Transpose();
		target.y = 0.0f;
		pitchInfo.ideal = RAD2DEG( atan2( target.z, target.x ) );
		float angle;
		if ( CalcAngle( target.Length(), pitchInfo.arcLength, pitchInfo.offsetAngle, angle ) ) {
			pitchInfo.ideal += angle - pitchInfo.initialAngle;
		}
		pitchInfo.ideal = -pitchInfo.ideal;
	}
	if ( pitchInfo.clamp.enabled ) {
		pitchInfo.ideal = idMath::ClampFloat( pitchInfo.clamp.extents[0], pitchInfo.clamp.extents[1], pitchInfo.ideal );
	}
}

bool etqwTurretAimer::UpdateAngles( angleInfo_t &info, float msec, bool force ) {
	if ( idMath::Fabs( info.current - info.ideal ) > idMath::FLT_EPSILON ) {
		if ( info.clamp.filter > 0.0f && !force ) {
			float angle = idMath::AngleNormalize180( info.ideal - info.current );
			angle *= ( 1.0f - info.clamp.filter );
			info.ideal = info.current + angle;
		}
		if ( info.clamp.limitRate && !force ) {
			float angle = idMath::AngleNormalize180( info.ideal - info.current );
			float frac = idMath::Fabs( angle / 180.0f );
			float maxTurn = ( info.clamp.rate[0] + ( info.clamp.rate[1] - info.clamp.rate[0] ) * frac ) * MS2SEC( msec );
			if ( angle < -maxTurn ) {
				info.current -= maxTurn;
			} else if ( angle > maxTurn ) {
				info.current += maxTurn;
			} else {
				info.current = info.ideal;
			}
		} else {
			info.current = info.ideal;
		}
	}
	float delta = idMath::Fabs( info.old - info.current );
	bool changed = delta > 0.001f;
	if ( changed ) {
		info.old = info.current;
	} else {
		delta = 0.0f;
	}
	if ( info.clamp.sound != NULL && msec > 0.0f ) {
		UpdateMotorSound( info, Min( 1.0f, delta / MS2SEC( msec ) / 30.0f ), msec );
	}
	return changed;
}

void etqwTurretAimer::InitMotorSound( angleInfo_t &info, int channel ) {
	info.soundChannel = channel;
	info.soundValue = 0.0f;
	info.soundVolume = -60.0f;
	info.soundActive = false;
}

void etqwTurretAimer::UpdateMotorSound( angleInfo_t &info, float desiredValue, float msec ) {
	if ( info.soundValue < desiredValue ) {
		info.soundValue = Min( desiredValue, info.soundValue + 2.0f * MS2SEC( msec ) );
	} else {
		info.soundValue = Max( desiredValue, info.soundValue - MS2SEC( msec ) );
	}
	float oldVolume = info.soundVolume;
	info.soundVolume = -60.0f + 60.0f * idMath::Sqrt( info.soundValue );
	if ( info.soundValue == 0.0f ) {
		if ( info.soundActive ) {
			owner->StopSound( info.soundChannel, false );
			info.soundActive = false;
		}
		return;
	}
	if ( oldVolume == info.soundVolume ) {
		return;
	}
	if ( !info.soundActive ) {
		owner->StartSoundShader( info.clamp.sound, info.soundChannel, 0, false, NULL );
		info.soundActive = true;
	}
	idSoundEmitter *emitter = owner->GetSoundEmitter();
	if ( emitter != NULL ) {
		soundShaderParms_t parms;
		memset( &parms, 0, sizeof( parms ) );
		parms.volume = info.soundVolume;
		emitter->ModifySound( info.soundChannel, &parms );
	}
}

bool etqwTurretAimer::Update( float msec, bool force ) {
	idAnimator *animator = owner->GetAnimator();
	bool changed = false;
	if ( gunJoints[ JOINT_YAW ] == gunJoints[ JOINT_PITCH ] ) {
		bool c = UpdateAngles( yawInfo, msec, force );
		c |= UpdateAngles( pitchInfo, msec, force );
		if ( c ) {
			idMat3 axes = YawMat( yawInfo.current ) * PitchMat( pitchInfo.current );
			animator->SetJointAxis( gunJoints[ JOINT_YAW ], JOINTMOD_LOCAL, baseAxes[ JOINT_YAW ] * axes * yawTranspose );
			changed = true;
		}
	} else {
		if ( UpdateAngles( yawInfo, msec, force ) ) {
			animator->SetJointAxis( gunJoints[ JOINT_YAW ], JOINTMOD_LOCAL, baseAxes[ JOINT_YAW ] * YawMat( yawInfo.current ) * yawTranspose );
			changed = true;
		}
		if ( UpdateAngles( pitchInfo, msec, force ) ) {
			animator->SetJointAxis( gunJoints[ JOINT_PITCH ], JOINTMOD_LOCAL, baseAxes[ JOINT_PITCH ] * PitchMat( pitchInfo.current ) * pitchTranspose );
			changed = true;
		}
	}
	return changed;
}
