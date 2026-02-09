#include "sys/platform.h"
#include "idlib/math/Quat.h"
#include "idlib/Lexer.h"
#include "idlib/math/Lcp.h"
#include "renderer/Material.h"
#include "cm/CollisionModel.h"
#include "renderer/ModelManager.h"
#include "framework/DeclEntityDef.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"
#include "Projectile.h"
#include "bse/BSE.h"

#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwAtmosphere.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_WStr.h"
#include "etqw/EtqwPathing.h"
#include "etqw/EtqwDamage.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwIK.h"
#include "etqw/EtqwTeams.h"
#include "etqw/script/Script_Events.h"
#include "etqw/EtqwScriptSys.h"

etqwScript::idScriptObject* Etqw_RegisterLoggedTrace( const trace_t& trace );
void Etqw_FreeLoggedTrace( etqwScript::idScriptObject* object );

idCVar g_etqwVehiclePhysics( "g_etqwVehiclePhysics", "1", CVAR_GAME | CVAR_BOOL, "wheeled and tracked vehicles get the retail physics (on spawn)" );
idCVar g_debugVehicleWheelForces( "g_debugVehicleWheelForces", "0", CVAR_GAME | CVAR_BOOL | CVAR_CHEAT, "show info about wheel forces" );
idCVar m_helicopterPitch( "m_helicopterPitch", "-0.022", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT | CVAR_NOCHEAT, "helicopter mouse pitch scale" );
idCVar ui_drivingCameraFreelook( "ui_drivingCameraFreelook", "0", CVAR_GAME | CVAR_USERINFO | CVAR_ARCHIVE | CVAR_BOOL, "if true, driving cameras where there is no weapon defaults to freelook" );
idCVar ui_rememberCameraMode( "ui_rememberCameraMode", "0", CVAR_GAME | CVAR_USERINFO | CVAR_ARCHIVE | CVAR_BOOL, "use same camera mode as was previously used when re-entering a vehicle" );
idCVar g_showVehicleCockpits( "g_showVehicleCockpits", "1", CVAR_BOOL | CVAR_GAME | CVAR_ARCHIVE, "enables / disables vehicle cockpits" );

static const int VEHICLE_STEP_MIN_MSEC		= 30;

static const float SUSPENSION_PIVOT_ANGLE_THRESHOLD			= 0.5f;
static const float SUSPENSION_DOUBLEWISHBONE_ANGLE_THRESHOLD	= 0.5f;
static const float SUSPENSION_VERTICAL_OFFSET_THRESHOLD		= 0.25f;

static float Lerp( float a, float b, float f ) {
	return a + ( b - a ) * f;
}

static idMat3 YawToMat3( float yaw ) {
	float s, c;
	idMath::SinCos( DEG2RAD( yaw ), s, c );
	return idMat3( c, s, 0.0f, -s, c, 0.0f, 0.0f, 0.0f, 1.0f );
}

static idMat3 PitchToMat3( float pitch ) {
	float s, c;
	idMath::SinCos( DEG2RAD( pitch ), s, c );
	return idMat3( c, 0.0f, -s, 0.0f, 1.0f, 0.0f, s, 0.0f, c );
}

static idMat3 RollToMat3( float roll ) {
	float s, c;
	idMath::SinCos( DEG2RAD( roll ), s, c );
	return idMat3( 1.0f, 0.0f, 0.0f, 0.0f, c, s, 0.0f, -s, c );
}

static bool ParseVehicleDict( idLexer &src, idDict &dict ) {
	idToken key, value;
	while ( src.ReadToken( &key ) ) {
		if ( key == "}" ) {
			return true;
		}
		if ( key == "{" ) {
			src.UnreadToken( &key );
			src.SkipBracedSection();
			continue;
		}
		if ( !src.ReadToken( &value ) ) {
			return false;
		}
		if ( value == "{" ) {
			src.UnreadToken( &value );
			src.SkipBracedSection();
			continue;
		}
		if ( value == "}" ) {
			dict.Set( key, "1" );
			return true;
		}
		dict.Set( key, value );
	}
	return false;
}

static bool ParseEngineSoundDef( idLexer &src, idDict &dict ) {
	idToken key, value;
	while ( src.ReadToken( &key ) ) {
		if ( key == "}" ) {
			return true;
		}
		if ( !key.Icmp( "sound" ) || !key.Icmp( "joint" ) ) {
			if ( !src.ReadToken( &value ) ) {
				return false;
			}
			dict.Set( key, value );
			continue;
		}
		dict.SetFloat( key, src.ParseFloat() );
	}
	return false;
}

static bool ParseLightDef( idLexer &src, idDict &dict ) {
	idToken key, value;
	while ( src.ReadToken( &key ) ) {
		if ( key == "}" ) {
			return true;
		}
		if ( !key.Icmp( "noSelfShadow" ) || !key.Icmp( "pointLight" ) ) {
			dict.Set( key, "1" );
			continue;
		}
		if ( src.CheckTokenString( "(" ) ) {
			idVec3 v;
			v.x = src.ParseFloat();
			v.y = src.ParseFloat();
			v.z = src.ParseFloat();
			if ( !src.ExpectTokenString( ")" ) ) {
				return false;
			}
			dict.SetVector( key, v );
			continue;
		}
		if ( !src.ReadToken( &value ) ) {
			return false;
		}
		dict.Set( key, value );
	}
	return false;
}

void idDeclEtqwVehicleScript::FreeData( void ) {
	parts.Clear();
	positions.Clear();
	exitJoints.Clear();
}

bool idDeclEtqwVehicleScript::ParsePosition( idLexer &src, position_t &position ) {
	idToken token, value;

	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		position.oldCameraMode[ i ] = -1;
	}

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		if ( !token.Icmp( "data" ) ) {
			if ( !src.ExpectTokenString( "{" ) || !ParseVehicleDict( src, position.data ) ) {
				return false;
			}
		} else if ( !token.Icmp( "view" ) ) {
			if ( !src.ExpectTokenString( "{" ) ) {
				return false;
			}
			etqwViewParms_t &view = position.views.Alloc();
			view.Clear();
			while ( src.ReadToken( &token ) && token != "}" ) {
				if ( !token.Icmp( "hideVehicle" ) ) {
					view.hideVehicle = true;
				} else if ( !token.Icmp( "followPitch" ) ) {
					view.followPitch = true;
				} else if ( !token.Icmp( "followYaw" ) ) {
					view.followYaw = true;
				} else if ( !token.Icmp( "tophatRequired" ) ) {
					view.tophatRequired = true;
				} else if ( !token.Icmp( "disableDamping" ) ) {
					view.allowDamping = false;
				} else if ( !token.Icmp( "autoCenter" ) ) {
					view.autoCenter = true;
				} else if ( !token.Icmp( "showCockpit" ) ) {
					view.showCockpit = true;
				} else if ( !token.Icmp( "interior" ) ) {
					view.isInterior = true;
				} else if ( !token.Icmp( "thirdPerson" ) ) {
					view.thirdPerson = true;
				} else if ( !token.Icmp( "noMatchPrevious" ) ) {
					view.matchPrevious = false;
				} else if ( !token.Icmp( "showCrosshairInThirdPerson" ) ) {
					view.showCrosshairInThirdPerson = true;
				} else if ( !token.Icmp( "hideDecoyInfo" ) ) {
					view.hideDecoyInfo = true;
				} else if ( !token.Icmp( "showTargetingInfo" ) ) {
					view.showTargetingInfo = true;
				} else if ( !token.Icmp( "playerShadow" ) || !token.Icmp( "noCockpitShadows" )
							|| !token.Icmp( "noShowOtherPlayers" ) || !token.Icmp( "hideHud" ) ) {
				} else if ( !token.Icmp( "foliageDepthHack" ) ) {
					src.ParseFloat();
				} else if ( !token.Icmp( "cameraDistance" ) ) {
					view.cameraDistance = src.ParseFloat();
				} else if ( !token.Icmp( "cameraHeight" ) ) {
					view.cameraHeight = src.ParseFloat();
				} else if ( !token.Icmp( "cameraFocus" ) ) {
					view.cameraFocus = src.ParseFloat();
				} else if ( !token.Icmp( "cameraFocusHeight" ) ) {
					view.cameraFocusHeight = src.ParseFloat();
				} else if ( !token.Icmp( "dampSpeed" ) ) {
					view.dampSpeed = src.ParseFloat();
				} else if ( !token.Icmp( "dampCopyFactor" ) ) {
					src.Parse1DMatrix( 3, view.dampCopyFactor.ToFloatPtr() );
				} else if ( !token.Icmp( "type" ) ) {
					src.ReadToken( &value );
					view.type = value;
				} else if ( !token.Icmp( "eyeJoint" ) ) {
					src.ReadToken( &value );
					view.eyes = value;
				} else if ( !token.Icmp( "eyeJointPivot" ) ) {
					src.ReadToken( &value );
					view.eyePivot = value;
				} else if ( !token.Icmp( "sensitivityPitch" ) ) {
					src.ReadToken( &value );
					view.sensitivityPitch = value;
				} else if ( !token.Icmp( "sensitivityYaw" ) ) {
					src.ReadToken( &value );
					view.sensitivityYaw = value;
				} else if ( !token.Icmp( "sensitivityPitchScale" ) ) {
					src.ReadToken( &value );
					view.sensitivityPitchScale = value;
				} else if ( !token.Icmp( "sensitivityYawScale" ) ) {
					src.ReadToken( &value );
					view.sensitivityYawScale = value;
				} else if ( !token.Icmp( "clamp" ) ) {
					src.ReadToken( &value );
					etqwAngleClamp_t *clamp = NULL;
					if ( !value.Icmp( "yaw" ) ) {
						clamp = &view.clampYaw;
					} else if ( !value.Icmp( "pitch" ) ) {
						clamp = &view.clampPitch;
					} else if ( !value.Icmp( "dampedYaw" ) ) {
						clamp = &view.clampDampedYaw;
					} else if ( !value.Icmp( "dampedPitch" ) ) {
						clamp = &view.clampDampedPitch;
					}
					if ( clamp ) {
						Etqw_ParseAngleClamp( src, *clamp );
					} else {
						src.SkipBracedSection();
					}
				} else {
					src.ReadToken( &value );
				}
			}
		} else if ( !token.Icmp( "weapon" ) ) {
			if ( !src.ExpectTokenString( "{" ) ) {
				return false;
			}
			etqwVehicleWeaponInfo_t &weapon = position.weapons.Alloc();
			weapon.clampYaw.Clear();
			weapon.clampPitch.Clear();
			while ( src.ReadToken( &token ) && token != "}" ) {
				if ( !token.Icmp( "clamp" ) ) {
					src.ReadToken( &value );
					if ( !value.Icmp( "yaw" ) ) {
						Etqw_ParseAngleClamp( src, weapon.clampYaw );
					} else if ( !value.Icmp( "pitch" ) ) {
						Etqw_ParseAngleClamp( src, weapon.clampPitch );
					} else {
						src.SkipBracedSection();
					}
				} else if ( !token.Icmp( "weapon" ) ) {
					src.ReadToken( &value );
					weapon.weapon = value;
				} else if ( !token.Icmp( "type" ) ) {
					src.ReadToken( &value );
					weapon.type = value;
				} else if ( src.CheckTokenString( "{" ) ) {
					src.SkipBracedSection( false );
				} else {
					src.ReadToken( &value );
				}
			}
		} else if ( !token.Icmp( "name" ) ) {
			src.ReadToken( &value );
			position.name = value;
		} else if ( !token.Icmp( "hudname" ) ) {
			src.ReadToken( &value );
			position.hudName = value;
		} else if ( !token.Icmp( "ik" ) ) {
			if ( !src.ExpectTokenString( "{" ) ) {
				return false;
			}
			idStr &ikType = position.ikTypes.Alloc();
			idDict &ikParms = position.ikParms.Alloc();
			etqwAngleClamp_t &ikClampYaw = position.ikClampYaw.Alloc();
			etqwAngleClamp_t &ikClampPitch = position.ikClampPitch.Alloc();
			ikClampYaw.Clear();
			ikClampPitch.Clear();
			while ( src.ReadToken( &token ) && token != "}" ) {
				if ( !token.Icmp( "type" ) ) {
					src.ReadToken( &value );
					ikType = value;
				} else if ( !token.Icmp( "parms" ) ) {
					if ( !src.ExpectTokenString( "{" ) ) {
						return false;
					}
					ParseVehicleDict( src, ikParms );
				} else if ( !token.Icmp( "clamp" ) ) {
					src.ReadToken( &value );
					if ( !value.Icmp( "yaw" ) ) {
						Etqw_ParseAngleClamp( src, ikClampYaw );
					} else if ( !value.Icmp( "pitch" ) ) {
						Etqw_ParseAngleClamp( src, ikClampPitch );
					} else {
						src.SkipBracedSection();
					}
				} else {
					src.ReadToken( &value );
				}
			}
		} else if ( src.CheckTokenString( "{" ) ) {
			src.SkipBracedSection( false );
		} else {
			src.ReadToken( &value );
		}
	}
	return false;
}

bool idDeclEtqwVehicleScript::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token, name;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		name.Clear();
		if ( !src.CheckTokenString( "{" ) ) {
			if ( !src.ReadToken( &name ) || !src.CheckTokenString( "{" ) ) {
				break;
			}
		}

		if ( !token.Icmp( "positionDef" ) ) {
			if ( !ParsePosition( src, positions.Alloc() ) ) {
				break;
			}
			continue;
		}
		if ( !token.Icmp( "engineSoundDef" ) ) {
			part_t &engine = parts.Alloc();
			engine.type = token;
			if ( !ParseEngineSoundDef( src, engine.data ) ) {
				break;
			}
			continue;
		}
		if ( !token.Icmp( "lightDef" ) ) {
			part_t &light = parts.Alloc();
			light.type = token;
			if ( !ParseLightDef( src, light.data ) ) {
				break;
			}
			continue;
		}
		idDict dict;
		if ( !ParseVehicleDict( src, dict ) ) {
			break;
		}
		if ( !token.Icmp( "exitDef" ) ) {
			exitJoints.Append( dict.GetString( "joint" ) );
			continue;
		}
		part_t &part = parts.Alloc();
		part.type = token;
		part.name = name;
		part.data = dict;
	}
	return true;
}

int idDeclEtqwVehicleScript::NumParts( const char *type ) const {
	int num = 0;
	for ( int i = 0; i < parts.Num(); i++ ) {
		if ( !parts[i].type.Icmp( type ) ) {
			num++;
		}
	}
	return num;
}

const idDict *idDeclEtqwVehicleScript::FindPart( const char *type ) const {
	for ( int i = 0; i < parts.Num(); i++ ) {
		if ( !parts[i].type.Icmp( type ) ) {
			return &parts[i].data;
		}
	}
	return NULL;
}

void Etqw_RegisterVehicleDecls( void ) {
	declManager->RegisterDeclType( "vehicleDef", DECL_ETQW_VEHICLESCRIPT, idDeclAllocator<idDeclEtqwVehicleScript> );
	declManager->RegisterDeclFolder( "vehicles", ".vscript", DECL_ETQW_VEHICLESCRIPT );
}

static void BaseJointTransform( etqwVehicle *vehicle, jointHandle_t joint, idVec3 &origin, idMat3 &axis ) {
	vehicle->GetAnimator()->GetJointTransform( joint, gameLocal.time, origin, axis );
}

static jointHandle_t SuspensionJoint( etqwVehicle *vehicle, const char *name ) {
	jointHandle_t joint = vehicle->GetAnimator()->GetJointHandle( name );
	if ( joint == INVALID_JOINT ) {
		gameLocal.Warning( "vehicle '%s': invalid suspension joint '%s'", vehicle->GetName(), name );
	}
	return joint;
}

class etqwVehicleSuspension_Pivot : public etqwVehicleSuspension {
public:
	bool Init( etqwVehicle *vehicle, jointHandle_t wheelJoint, const idDict &info ) {
		idVec3 wheelOrg, suspensionOrg;
		idMat3 wheelAxis;
		joint = SuspensionJoint( vehicle, info.GetString( "joint" ) );
		if ( joint == INVALID_JOINT ) {
			return false;
		}
		BaseJointTransform( vehicle, joint, suspensionOrg, suspensionAxis );
		BaseJointTransform( vehicle, wheelJoint, wheelOrg, wheelAxis );
		idVec3 dir = wheelOrg - suspensionOrg;
		dir[1] = 0.0f;
		radius = dir.Normalize();
		float v = -dir[2];
		float h = dir[0];
		suspensionAngle = RAD2DEG( idMath::ATan( v, h ) );
		initialOffset = v * radius;
		lastOffset = -idMath::INFINITY;
		oldAngle = 0.0f;
		reverse = info.GetBool( "reverse" );
		return true;
	}

	virtual bool UpdateIKJoints( idAnimator *animator, float offset ) {
		if ( lastOffset != -idMath::INFINITY && offset < lastOffset ) {
			offset = Lerp( lastOffset, offset, 0.5f );
		}
		lastOffset = offset;
		float offsetAngle = RAD2DEG( asin( idMath::ClampFloat( -1.0f, 1.0f, ( initialOffset - offset ) / radius ) ) );
		float idealAngle;
		if ( !reverse ) {
			idealAngle = offsetAngle - suspensionAngle;
		} else {
			idealAngle = -( offsetAngle - ( 180.0f - suspensionAngle ) );
		}
		if ( idMath::Fabs( oldAngle - idealAngle ) <= SUSPENSION_PIVOT_ANGLE_THRESHOLD ) {
			return false;
		}
		oldAngle = idealAngle;
		animator->SetJointAxis( joint, JOINTMOD_WORLD_OVERRIDE, suspensionAxis * PitchToMat3( idealAngle ) );
		return true;
	}

private:
	jointHandle_t	joint;
	idMat3			suspensionAxis;
	float			radius;
	float			suspensionAngle;
	float			initialOffset;
	float			lastOffset;
	float			oldAngle;
	bool			reverse;
};

class etqwVehicleSuspension_DoubleWishbone : public etqwVehicleSuspension {
public:
	bool Init( etqwVehicle *vehicle, jointHandle_t wheelJoint, const idDict &info ) {
		idVec3 wheelOrg, suspensionOrg, lowerOrg;
		idMat3 wheelAxis;
		upperJoint = SuspensionJoint( vehicle, info.GetString( "joint_upper" ) );
		lowerJoint = SuspensionJoint( vehicle, info.GetString( "joint_lower" ) );
		if ( upperJoint == INVALID_JOINT || lowerJoint == INVALID_JOINT ) {
			return false;
		}
		lerpScale = info.GetFloat( "lerp_scale", "0.5" );
		BaseJointTransform( vehicle, lowerJoint, lowerOrg, lowerAxes );
		BaseJointTransform( vehicle, upperJoint, suspensionOrg, upperAxes );
		BaseJointTransform( vehicle, wheelJoint, wheelOrg, wheelAxis );
		rightWheel = suspensionOrg[1] < wheelOrg[1];
		idVec3 dir = wheelOrg - suspensionOrg;
		dir[0] = 0.0f;
		radius = dir.Normalize();
		suspensionAngle = RAD2DEG( idMath::ATan( -dir[2], dir[1] ) );
		initialOffset = -dir[2] * radius;
		lastOffset = -idMath::INFINITY;
		oldAngle = 0.0f;
		return true;
	}

	virtual bool UpdateIKJoints( idAnimator *animator, float offset ) {
		if ( lastOffset != -idMath::INFINITY && offset < lastOffset ) {
			offset = Lerp( lastOffset, offset, lerpScale );
		}
		lastOffset = offset;
		float offsetAngle = RAD2DEG( asin( idMath::ClampFloat( -1.0f, 1.0f, ( initialOffset - offset ) / radius ) ) );
		float angle = rightWheel ? offsetAngle : 180.0f - offsetAngle;
		angle -= suspensionAngle;
		if ( idMath::Fabs( oldAngle - angle ) <= SUSPENSION_DOUBLEWISHBONE_ANGLE_THRESHOLD ) {
			return false;
		}
		oldAngle = angle;
		idMat3 roll = RollToMat3( -angle );
		animator->SetJointAxis( upperJoint, JOINTMOD_WORLD_OVERRIDE, upperAxes * roll );
		animator->SetJointAxis( lowerJoint, JOINTMOD_WORLD_OVERRIDE, lowerAxes * roll );
		return true;
	}

private:
	jointHandle_t	upperJoint;
	jointHandle_t	lowerJoint;
	idMat3			upperAxes;
	idMat3			lowerAxes;
	float			lerpScale;
	bool			rightWheel;
	float			radius;
	float			suspensionAngle;
	float			initialOffset;
	float			lastOffset;
	float			oldAngle;
};

class etqwVehicleSuspension_Vertical : public etqwVehicleSuspension {
public:
	bool Init( etqwVehicle *vehicle, const char *jointName ) {
		joint = SuspensionJoint( vehicle, jointName );
		offset = -idMath::INFINITY;
		oldOffset = 0.0f;
		return joint != INVALID_JOINT;
	}

	virtual bool UpdateIKJoints( idAnimator *animator, float newOffset ) {
		if ( offset != -idMath::INFINITY && newOffset < offset ) {
			offset = Lerp( offset, newOffset, 0.3f );
		} else {
			offset = newOffset;
		}
		if ( idMath::Fabs( oldOffset - offset ) < SUSPENSION_VERTICAL_OFFSET_THRESHOLD ) {
			return false;
		}
		animator->SetJointPos( joint, JOINTMOD_WORLD, idVec3( 0.0f, 0.0f, offset ) );
		oldOffset = offset;
		return true;
	}

private:
	jointHandle_t	joint;
	float			offset;
	float			oldOffset;
};

etqwVehicleSuspension *etqwVehicleSuspension::Create( etqwVehicle *vehicle, jointHandle_t wheelJoint, const idDict &info ) {
	const char *type = info.GetString( "type" );
	if ( !idStr::Icmp( type, "pivot" ) ) {
		etqwVehicleSuspension_Pivot *s = new etqwVehicleSuspension_Pivot;
		if ( s->Init( vehicle, wheelJoint, info ) ) {
			return s;
		}
		delete s;
	} else if ( !idStr::Icmp( type, "double_wishbone" ) ) {
		etqwVehicleSuspension_DoubleWishbone *s = new etqwVehicleSuspension_DoubleWishbone;
		if ( s->Init( vehicle, wheelJoint, info ) ) {
			return s;
		}
		delete s;
	} else if ( !idStr::Icmp( type, "vertical" ) ) {
		etqwVehicleSuspension_Vertical *s = new etqwVehicleSuspension_Vertical;
		if ( s->Init( vehicle, info.GetString( "joint" ) ) ) {
			return s;
		}
		delete s;
	}
	return NULL;
}

etqwVehicleWheel::etqwVehicleWheel( void ) {
	parent = NULL;
	joint = INVALID_JOINT;
	wheelModel = NULL;
	suspension = NULL;
	memset( &groundTrace, 0, sizeof( groundTrace ) );
	groundTrace.fraction = 1.0f;
	hidden = false;
}

etqwVehicleWheel::~etqwVehicleWheel( void ) {
	delete wheelModel;
	delete suspension;
}

void etqwVehicleWheel::SetHidden( bool value ) {
	hidden = value;
	if ( hidden ) {
		grounded = false;
		suspensionForce = 0.0f;
		motorForce = 0.0f;
	}
}

void etqwVehicleWheel::CommonInit( const idDict &data ) {
	if ( data.GetBool( "turn" ) ) {
		hasSteering = true;
		inverseSteering = false;
	} else if ( data.GetBool( "inverseturn" ) ) {
		hasSteering = true;
		inverseSteering = true;
	} else {
		hasSteering = false;
		inverseSteering = false;
	}

	onTrack			= false;
	noPhysics		= data.GetBool( "noPhysics" );
	hasDrive		= data.GetBool( "drive" );
	noRotation		= data.GetBool( "noRotation" );
	slowsOnLeft		= data.GetBool( "slowOnLeft" );
	slowsOnRight	= data.GetBool( "slowOnRight" );
	setSteering		= data.GetBool( "control_steering" );

	angle			= 0.0f;
	steerAngle		= 0.0f;
	grounded		= false;
	rested			= true;
	visualChanged	= true;
	radius			= data.GetFloat( "radius" );
	rotationSpeed	= 0.0f;
	normalFriction	= data.GetVector( "contactFriction" );
	currentFriction	= normalFriction;
	steerScale		= data.GetFloat( "steerScale", "1" );
	frictionAxes.Identity();
	motorForce		= 0.0f;
	motorSpeed		= 0.0f;
	suspensionForce	= 0.0f;
	suspensionVelocity = 0.0f;

	suspensionInfo.velocityScale	= data.GetFloat( "suspensionVelocityScale", "1" );
	suspensionInfo.kCompress		= data.GetFloat( "suspensionKCompress" );
	suspensionInfo.upTrace			= data.GetFloat( "suspensionUpTrace" );
	suspensionInfo.downTrace		= data.GetFloat( "suspensionDownTrace" );
	suspensionInfo.totalDist		= suspensionInfo.upTrace + suspensionInfo.downTrace;
	suspensionInfo.damping			= data.GetFloat( "suspensionDamping" );
	suspensionInfo.base				= data.GetFloat( "suspensionBase" );
	suspensionInfo.range			= data.GetFloat( "suspensionRange" );
	suspensionInfo.maxRestVelocity	= data.GetFloat( "suspensionMaxRestVelocity", "5" );
	suspensionInfo.aggressiveDampening = data.GetBool( "aggressiveDampening" );
	suspensionInfo.slowScale		= data.GetFloat( "slowScale", "0" );
	suspensionInfo.slowScaleSpeed	= data.GetFloat( "slowScaleSpeed", "400" );
	suspensionInfo.hardStopScale	= 1.0f / Max( 1.0f, data.GetFloat( "hardStopFrames", "4" ) );
	suspensionInfo.alternateSuspensionModel = data.GetBool( "alternateSuspensionModel" );

	brakingForce		= data.GetFloat( "brakingForce", "500000" );
	handBrakeSlipScale	= data.GetFloat( "handBrakeSlipScale", "1" );
	maxSlip				= data.GetFloat( "maxSlip", "100000" );
	hasHandBrake		= data.GetBool( "hasHandBrake" );

	traction.Clear();
	traction.Copy( data );

	parent->GetAnimator()->GetJointTransform( joint, gameLocal.time, baseOrg, baseAxes );
	baseOrgOffset = data.GetVector( "base_org_offset" );

	if ( data.GetBool( "localRotation" ) ) {
		rotationAxis = baseAxes[0];
	} else {
		rotationAxis.Set( 0.0f, -1.0f, 0.0f );
	}

	isLeftWheel = baseOrg[1] < 0.0f;

	static const idVec3 rightWheelWinding[4] = {
		idVec3(  1.0f, 0.0f, 0.0f ),
		idVec3( -1.0f, 0.0f, 0.0f ),
		idVec3( -1.0f, 1.0f, 0.0f ),
		idVec3(  1.0f, 1.0f, 0.0f )
	};
	static const idVec3 leftWheelWinding[4] = {
		idVec3(  1.0f, -1.0f, 0.0f ),
		idVec3( -1.0f, -1.0f, 0.0f ),
		idVec3( -1.0f, 0.0f, 0.0f ),
		idVec3(  1.0f, 0.0f, 0.0f )
	};
	const idVec3 *winding = isLeftWheel ? leftWheelWinding : rightWheelWinding;
	float footprint = Max( data.GetFloat( "footprint" ), 0.1f );
	idVec3 verts[4];
	for ( int i = 0; i < 4; i++ ) {
		verts[i] = winding[i] * footprint;
	}
	idTraceModel trm;
	trm.SetupPolygon( verts, 4 );
	wheelModel = new idClipModel( trm );
}

void etqwVehicleWheel::Init( etqwVehicle *vehicle, const idDict &data ) {
	parent = vehicle;
	name = data.GetString( "name" );
	joint = parent->GetAnimator()->GetJointHandle( data.GetString( "joint" ) );
	if ( joint == INVALID_JOINT ) {
		gameLocal.Warning( "vehicle '%s': wheel '%s' has an invalid joint '%s'", parent->GetName(), name.c_str(), data.GetString( "joint" ) );
	}
	CommonInit( data );

	const idDeclEtqwStringMap *info = static_cast<const idDeclEtqwStringMap *>( declManager->FindType( DECL_ETQW_STRINGMAP, data.GetString( "suspension" ), false ) );
	if ( info && joint != INVALID_JOINT ) {
		suspension = etqwVehicleSuspension::Create( parent, joint, info->dict );
	}
}

void etqwVehicleWheel::TrackWheelInit( etqwVehicle *vehicle, const idDict &track, int index ) {
	parent = vehicle;
	name = track.GetString( va( "wheel_joint_%i", index + 1 ) );
	joint = parent->GetAnimator()->GetJointHandle( name );
	if ( joint == INVALID_JOINT ) {
		gameLocal.Warning( "vehicle '%s': invalid track wheel joint '%s'", parent->GetName(), name.c_str() );
	}
	CommonInit( track );
	onTrack = true;

	etqwVehicleSuspension_Vertical *vertical = new etqwVehicleSuspension_Vertical;
	if ( vertical->Init( parent, track.GetString( va( "wheel_suspension_%i", index + 1 ) ) ) ) {
		suspension = vertical;
	} else {
		delete vertical;
	}
}

float etqwVehicleWheel::GetTraction( void ) const {
	const char *surfaceType = collisionModelManager->GetSurfaceType( groundTrace.c );
	if ( !surfaceType[0] ) {
		return 1.0f;
	}
	return traction.GetFloat( va( "traction_%s", surfaceType ), "1" );
}

void etqwVehicleWheel::UpdateSuspension( const etqwVehicleInput_t &input ) {
	sdPhysics_RigidBodyMultiple &physics = *parent->GetRBPhysics();

	float idealSteerAngle = 0.0f;
	if ( hasSteering ) {
		idealSteerAngle = input.steerAngle;
		if ( inverseSteering ) {
			idealSteerAngle = -idealSteerAngle;
		}
		idealSteerAngle *= steerScale;
	}
	if ( idealSteerAngle != steerAngle ) {
		steerAngle = idealSteerAngle;
		if ( setSteering ) {
			parent->steerVisualAngle = steerAngle;
		}
		visualChanged = true;
		frictionAxes = YawToMat3( -steerAngle );
	}

	if ( !input.braking && !input.handBraking && hasDrive ) {
		physics.Activate();
	}

	if ( !physics.IsAtRest() ) {
		const idMat3 &axis = physics.GetAxis();
		idVec3 org = physics.GetOrigin() + ( baseOrg + baseOrgOffset ) * axis;
		idVec3 start = org + axis[2] * suspensionInfo.upTrace;
		idVec3 end = org - axis[2] * suspensionInfo.downTrace;

		gameLocal.clip.Translation( groundTrace, start, end, wheelModel, axis, ETQW_MASK_VEHICLESOLID, parent );
		groundTrace.c.point = groundTrace.endpos;

		if ( g_debugVehicleWheelForces.GetBool() ) {
			gameRenderWorld->DebugArrow( colorGreen, start, groundTrace.endpos, 10, 34 );
			gameRenderWorld->DebugArrow( colorRed, groundTrace.endpos, end, 10, 34 );
		}

		wheelOffset = suspensionInfo.upTrace + radius - ( suspensionInfo.totalDist * groundTrace.fraction );

		rested = true;
		if ( groundTrace.fraction != 1.0f ) {
			CalcForces( suspensionForce, suspensionVelocity );
			if ( idMath::Fabs( suspensionVelocity ) > suspensionInfo.maxRestVelocity ) {
				rested = false;
				physics.Activate();
			} else {
				suspensionVelocity = 0.0f;
			}
		}
		grounded = groundTrace.fraction != 1.0f;
	} else {
		rested = true;
	}

	currentFriction = normalFriction;
	UpdateFriction( input );
}

void etqwVehicleWheel::CalcForces( float &maxForce, float &velocity ) {
	sdPhysics_RigidBodyMultiple &physics = *parent->GetRBPhysics();
	const int msec = parent->GetStepMsec();

	idVec3 vel = physics.GetPointVelocity( groundTrace.endpos );

	float compressionScale = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - ( physics.GetLinearVelocity().Length() / suspensionInfo.slowScaleSpeed ) );
	compressionScale = 1.0f + compressionScale * suspensionInfo.slowScale;

	float springLength = groundTrace.fraction * suspensionInfo.totalDist;
	float loss = suspensionInfo.totalDist - suspensionInfo.range;
	springLength -= loss;

	float springForce = 0.0f;
	float invTimeStep = 1.0f / MS2SEC( msec );
	float shockVelocity = vel * physics.GetAxis()[2];

	if ( springLength < 0.0f ) {
		velocity = Min( suspensionInfo.range * -0.1f, springLength ) * ( invTimeStep * suspensionInfo.hardStopScale );
		springForce = idMath::INFINITY * 0.5f;
	} else if ( !suspensionInfo.alternateSuspensionModel ) {
		float compression = idMath::Sqrt( Max( 0.0f, ( suspensionInfo.range - springLength ) / suspensionInfo.range ) ) * suspensionInfo.range;
		springForce = ( compression * compression * suspensionInfo.kCompress * compressionScale ) + suspensionInfo.base;
		if ( !suspensionInfo.aggressiveDampening ) {
			float s = 1.0f - ( springLength / suspensionInfo.range );
			s = s * s;
			s = ( s * suspensionInfo.velocityScale * ( 1.0f / ( 3.0f * ( compressionScale - 1.0f ) + 1.0f ) ) ) + 1.0f;
			float scale = s / (float)msec;
			velocity = -( compression - ( shockVelocity * suspensionInfo.damping * compressionScale ) ) * scale;
		} else {
			springForce -= shockVelocity * suspensionInfo.damping * compressionScale;
			velocity = 0.0f;
		}
	} else {
		float compression = suspensionInfo.range - springLength;
		springForce = compression * suspensionInfo.kCompress - suspensionInfo.damping * shockVelocity;
		velocity = shockVelocity - MS2SEC( msec ) * springForce / ( physics.GetMass() / Max( 1, parent->GetNumPhysicsWheels() ) );
		velocity /= compressionScale;
		springForce = springForce * compressionScale;
	}

	if ( springForce < 0.0f ) {
		springForce = 0.0f;
	}
	maxForce = springForce;
}

void etqwVehicleWheel::UpdateFriction( const etqwVehicleInput_t &input ) {
	sdPhysics_RigidBodyMultiple &physics = *parent->GetRBPhysics();

	idMat3 worldFrictionAxes = frictionAxes * physics.GetAxis();

	idVec3 contactWRTground = physics.GetPointVelocity( groundTrace.c.point );
	idVec3 carWRTground = physics.GetLinearVelocity();
	float lateralSlip = ( contactWRTground - carWRTground ) * worldFrictionAxes[1];

	idVec3 slidingFriction = normalFriction * 0.8f;
	if ( hasHandBrake && input.handBraking ) {
		lateralSlip *= handBrakeSlipScale;
		slidingFriction *= 0.5f;
	}

	float slideFactor = idMath::ClampFloat( 0.0f, 1.0f, idMath::Fabs( lateralSlip ) / maxSlip );
	currentFriction = normalFriction + ( slidingFriction - normalFriction ) * slideFactor;
}

void etqwVehicleWheel::UpdateMotor( const etqwVehicleInput_t &input, float inputMotorForce ) {
	motorForce = 0.0f;
	motorSpeed = 0.0f;
	if ( !input.braking && !input.handBraking && hasDrive ) {
		motorForce = idMath::Fabs( inputMotorForce );
		motorSpeed = isLeftWheel != onTrack ? input.leftSpeed : input.rightSpeed;
		if ( ( steerAngle < 0.0f && slowsOnLeft ) || ( steerAngle > 0.0f && slowsOnRight ) ) {
			motorSpeed *= 0.5f;
		}
	}

	bool braking = input.braking;
	bool handBraking = hasHandBrake && input.handBraking;
	if ( braking || handBraking ) {
		motorForce = brakingForce;
		motorSpeed = 0.0f;
		if ( !( handBraking && !braking ) ) {
			float scale = idMath::Sqrt( Max( 0.0f, 1.0f - groundTrace.c.normal.z ) ) * 5.0f;
			motorForce *= scale + 1.5f;
		}
	}
}

void etqwVehicleWheel::UpdatePrePhysics( const etqwVehicleInput_t &input ) {
	if ( noPhysics || hidden || parent->IsSuspensionDisabled() ) {
		return;
	}
	UpdateSuspension( input );
	UpdateMotor( input, input.force );
}

float etqwVehicleWheel::GetLinearSpeed( void ) const {
	sdPhysics_RigidBodyMultiple &physics = *parent->GetRBPhysics();
	idVec3 v = physics.GetPointVelocity( groundTrace.c.point );
	v -= ( v * groundTrace.c.normal ) * groundTrace.c.normal;
	return v * ( frictionAxes * physics.GetAxis()[0] );
}

void etqwVehicleWheel::UpdatePostPhysics( const etqwVehicleInput_t &input ) {
	if ( noRotation || hidden ) {
		return;
	}
	sdPhysics_RigidBodyMultiple &physics = *parent->GetRBPhysics();
	const float timeStep = MS2SEC( parent->GetStepMsec() );

	float s = 0.0f;
	if ( grounded ) {
		if ( !physics.IsAtRest() && !( input.handBraking && hasHandBrake ) ) {
			s = GetLinearSpeed() / GetTraction();
			if ( idMath::Fabs( s ) < 0.5f ) {
				s = 0.0f;
			}
		}
	} else {
		float speed = isLeftWheel != onTrack ? input.leftSpeed : input.rightSpeed;
		if ( hasDrive && speed ) {
			s = speed;
		} else {
			float rotationSlowingFactor = physics.GetNumContacts() ? 0.2f / timeStep : 0.2f;
			s = rotationSpeed - ( timeStep * rotationSpeed * rotationSlowingFactor );
			if ( idMath::Fabs( s ) < 10.0f ) {
				s = 0.0f;
			}
		}
	}

	rotationSpeed = s;
	angle += 360.0f * ( rotationSpeed * timeStep / ( 2.0f * idMath::PI * radius ) );
	if ( rotationSpeed != 0.0f ) {
		visualChanged = true;
	}
}

int etqwVehicleWheel::EvaluateContacts( contactInfo_t *list, contactInfoExt_t *listExt, int max ) {
	if ( parent->IsSuspensionDisabled() ) {
		return 0;
	}
	if ( noPhysics || hidden || max < 1 || !grounded ) {
		return 0;
	}

	contactInfoExt_t &ext = listExt[0];
	ext.contactForceMax			= suspensionForce;
	ext.contactForceVelocity	= suspensionVelocity;
	ext.contactFriction			= currentFriction;
	ext.frictionAxes			= frictionAxes;
	ext.motorForce				= motorForce * GetTraction();
	if ( groundTrace.fraction < 1.0f ) {
		float temp = idMath::ClampFloat( 0.0f, 1.0f, groundTrace.c.normal.z );
		float normalScaleDown = -0.5f * idMath::Cos( temp * temp * temp * idMath::PI ) + 0.5f;
		if ( normalScaleDown < 0.00001f ) {
			normalScaleDown = 0.0f;
		}
		ext.motorForce *= normalScaleDown;
		ext.contactForceMax *= normalScaleDown;
	}
	ext.motorSpeed				= motorSpeed;
	ext.rested					= rested;
	list[0] = groundTrace.c;
	return 1;
}

bool etqwVehicleWheel::UpdateIK( idAnimator *animator ) {
	bool changed = false;
	if ( suspension ) {
		changed |= suspension->UpdateIKJoints( animator, wheelOffset );
	}
	if ( visualChanged && joint != INVALID_JOINT ) {
		visualChanged = false;
		idRotation rotation( vec3_origin, rotationAxis, angle );
		animator->SetJointAxis( joint, JOINTMOD_WORLD_OVERRIDE, baseAxes * rotation.ToMat3() * frictionAxes );
		changed = true;
	}
	return changed;
}

CLASS_DECLARATION( idAnimatedEntity, etqwVehicleCockpit )
END_CLASS

enum { COCKPIT_STEER_LEFT, COCKPIT_STEER_RIGHT, COCKPIT_STEER_CENTER };

void etqwVehicleCockpit::Spawn( void ) {
	vehicle = NULL;
	attachJoint = INVALID_JOINT;
	offset = spawnArgs.GetVector( "offset" );
	largeFov = spawnArgs.GetVector( "largeFov" );
	type = COCKPIT_BASIC;
	steerState = COCKPIT_STEER_CENTER;
	isBraking = false;
	isFiring = false;
	oldSteer = 0.0f;
	wheelAngle = 0.0f;
	leverAngle = 0.0f;
	steerBlendMsec = 750;

	const char *climate = spawnArgs.GetString( "climate_skin_key" );
	if ( climate[0] ) {
		const idDeclSkin *skin = Etqw_ClimateSkin( climate );
		if ( skin ) {
			renderEntity.customSkin = skin;
		}
	}
	renderEntity.noShadow = true;
	GetPhysics()->SetContents( 0 );
	GetPhysics()->UnlinkClip();
	BecomeActive( TH_ANIMATE );
}

void etqwVehicleCockpit::PlayAnimOn( int channel, const char *animName, int blendMsec, bool cycle ) {
	int anim = animator.GetAnim( animName );
	if ( !anim ) {
		return;
	}
	if ( cycle ) {
		animator.CycleAnim( channel, anim, gameLocal.time, blendMsec );
	} else {
		animator.PlayAnim( channel, anim, gameLocal.time, blendMsec );
	}
}

int etqwVehicleCockpit::AnimFrames( const char *animName ) {
	int anim = animator.GetAnim( animName );
	return anim ? animator.GetAnim( anim )->NumFrames() : 0;
}

void etqwVehicleCockpit::SetAnimFrameOn( int channel, const char *animName, float frame ) {
	int anim = animator.GetAnim( animName );
	if ( anim ) {
		animator.SetFrame( channel, anim, idMath::Ftoi( frame ) + 1, gameLocal.time, 0 );
	}
}

void etqwVehicleCockpit::Setup( etqwVehicle *v, idPlayer *player, const char *scriptObject ) {
	vehicle = v;
	attachJoint = v->GetAnimator()->GetJointHandle( spawnArgs.GetString( "joint_attach" ) );
	if ( attachJoint == INVALID_JOINT ) {
		attachJoint = v->GetAnimator()->GetJointHandle( "origin" );
	}
	renderEntity.allowSurfaceInViewID = player->entityNumber + 1;

	if ( !idStr::Icmp( scriptObject, "vehicle_husky_cockpit" ) ) {
		type = COCKPIT_HUSKY;
		PlayAnimOn( ANIMCHANNEL_TORSO, spawnArgs.GetString( "base_anim" ), 250, true );
		PlayAnimOn( ANIMCHANNEL_LEGS, "into", 0, false );
	} else if ( !idStr::Icmp( scriptObject, "vehicle_badger_cockpit" ) || !idStr::Icmp( scriptObject, "vehicle_trojan_cockpit" ) ) {
		type = COCKPIT_STEERING;
		steerBlendMsec = !idStr::Icmp( scriptObject, "vehicle_trojan_cockpit" ) ? 500 : 750;
		PlayAnimOn( ANIMCHANNEL_ALL, "into", 0, false );
	} else if ( !idStr::Icmp( scriptObject, "vehicle_hog_cockpit" ) ) {
		type = COCKPIT_HOG;
		PlayAnimOn( ANIMCHANNEL_TORSO, "center", 0, true );
		SetAnimFrameOn( ANIMCHANNEL_LEGS, "center", 0 );
		SetAnimFrameOn( ANIMCHANNEL_HEAD, "center", 0 );
	}
	UpdateCockpit( vec3_origin, false, false );
}

void etqwVehicleCockpit::UpdateCockpit( const idVec3 &move, bool braking, bool firing ) {
	if ( !vehicle ) {
		return;
	}
	idVec3 localOffset = offset;
	float fov = g_fov.GetFloat();
	if ( fov > 90.0f ) {
		localOffset += Min( 1.0f, ( fov - 90.0f ) / ( 110.0f - 90.0f ) ) * largeFov;
	}
	idVec3 jointOrigin;
	idMat3 jointAxis;
	if ( attachJoint != INVALID_JOINT ) {
		vehicle->GetJointWorldTransform( attachJoint, gameLocal.time, jointOrigin, jointAxis );
	} else {
		jointOrigin = vehicle->GetRenderEntity()->origin;
		jointAxis = vehicle->GetRenderEntity()->axis;
	}
	SetOrigin( jointOrigin + localOffset * jointAxis );
	SetAxis( jointAxis );

	const float frameTime = MS2SEC( gameLocal.msec );
	if ( type == COCKPIT_HUSKY || type == COCKPIT_STEERING ) {
		if ( type == COCKPIT_HUSKY && isBraking != braking ) {
			isBraking = braking;
			PlayAnimOn( ANIMCHANNEL_TORSO, spawnArgs.GetString( braking ? "brake_anim" : "base_anim" ), 250, true );
		}
		int newSteerState;
		if ( move.y < 0.0f ) {
			newSteerState = move.y > oldSteer ? COCKPIT_STEER_CENTER : COCKPIT_STEER_LEFT;
		} else if ( move.y > 0.0f ) {
			newSteerState = move.y < oldSteer ? COCKPIT_STEER_CENTER : COCKPIT_STEER_RIGHT;
		} else {
			newSteerState = COCKPIT_STEER_CENTER;
		}
		if ( newSteerState != steerState ) {
			steerState = newSteerState;
			const char *key = steerState == COCKPIT_STEER_CENTER ? "base_anim" : ( steerState == COCKPIT_STEER_RIGHT ? "turn_right_anim" : "turn_left_anim" );
			const int channel = type == COCKPIT_HUSKY ? ANIMCHANNEL_LEGS : ANIMCHANNEL_ALL;
			PlayAnimOn( channel, spawnArgs.GetString( key ), type == COCKPIT_HUSKY ? 250 : steerBlendMsec, false );
		}
		oldSteer = move.y;
	} else if ( type == COCKPIT_HOG ) {
		float oldWheelAngle = wheelAngle;
		if ( move.y < 0.0f ) {
			wheelAngle = Max( -1.0f, wheelAngle - frameTime );
		} else if ( move.y > 0.0f ) {
			wheelAngle = Min( 1.0f, wheelAngle + frameTime );
		} else if ( wheelAngle > 0.0f ) {
			wheelAngle = Max( 0.0f, wheelAngle - 0.8f * frameTime );
		} else if ( wheelAngle < 0.0f ) {
			wheelAngle = Min( 0.0f, wheelAngle + 0.8f * frameTime );
		}
		if ( oldWheelAngle != wheelAngle ) {
			if ( wheelAngle > 0.0f ) {
				SetAnimFrameOn( ANIMCHANNEL_LEGS, "right", wheelAngle * ( AnimFrames( "right" ) - 2 ) );
			} else if ( wheelAngle < 0.0f ) {
				SetAnimFrameOn( ANIMCHANNEL_LEGS, "left", -wheelAngle * ( AnimFrames( "left" ) - 2 ) );
			} else {
				SetAnimFrameOn( ANIMCHANNEL_LEGS, "center", 0 );
			}
		}
		float oldLeverAngle = leverAngle;
		if ( move.x < 0.0f ) {
			leverAngle = Max( -1.0f, leverAngle - 2.0f * frameTime );
		} else if ( move.x > 0.0f ) {
			leverAngle = Min( 1.0f, leverAngle + 2.0f * frameTime );
		} else if ( leverAngle > 0.0f ) {
			leverAngle = Max( 0.0f, leverAngle - 1.8f * frameTime );
		} else if ( leverAngle < 0.0f ) {
			leverAngle = Min( 0.0f, leverAngle + 1.8f * frameTime );
		}
		if ( oldLeverAngle != leverAngle ) {
			if ( leverAngle > 0.0f ) {
				SetAnimFrameOn( ANIMCHANNEL_HEAD, "forward", leverAngle * ( AnimFrames( "forward" ) - 2 ) );
			} else if ( leverAngle < 0.0f ) {
				SetAnimFrameOn( ANIMCHANNEL_HEAD, "reverse", -leverAngle * ( AnimFrames( "reverse" ) - 2 ) );
			} else {
				SetAnimFrameOn( ANIMCHANNEL_HEAD, "center", 0 );
			}
		}
		if ( firing != isFiring ) {
			isFiring = firing;
			PlayAnimOn( ANIMCHANNEL_TORSO, firing ? "center_fire" : "center", 200, true );
		}
	}
	UpdateVisuals();
}

idEntity *etqwVehicleCockpit::GetInterpolationParent( void ) const {
	return vehicle;
}

CLASS_DECLARATION( idClass, etqwVehiclePart )
END_CLASS

etqwVehiclePart::etqwVehiclePart( void ) {
	vehicle = NULL;
	index = -1;
	scriptObject = NULL;
}

etqwVehiclePart::~etqwVehiclePart( void ) {
	if ( scriptObject != NULL && etqwScript::gameProgram != NULL ) {
		etqwScript::sdScriptHelper helper;
		scriptObject->CallNonBlockingScriptEvent( scriptObject->GetDestructor(), helper );
		etqwScript::gameProgram->FreeScriptObject( scriptObject );
	}
	scriptObject = NULL;
}

void etqwVehiclePart::Init( etqwVehicle *_vehicle, int _index, const char *typeName ) {
	vehicle = _vehicle;
	index = _index;
	if ( etqwScript::gameProgram == NULL ) {
		return;
	}
	scriptObject = etqwScript::gameProgram->AllocScriptObject( this, typeName );
	if ( scriptObject == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper h1, h2, h3;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetSyncFunc(), h1 );
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetPreConstructor(), h2 );
	if ( scriptObject->GetConstructor() != NULL ) {
		scriptObject->CallNonBlockingScriptEvent( scriptObject->GetConstructor(), h3 );
	}
}

void etqwVehiclePart::CallScript( const char *funcName, etqwScript::sdScriptHelper &helper ) {
	const etqwScript::sdProgram::sdFunction *func = scriptObject != NULL ? scriptObject->GetFunction( funcName ) : NULL;
	if ( func != NULL ) {
		scriptObject->CallNonBlockingScriptEvent( func, helper );
	}
}

ETQW_OBJECT_EVENT( etqwVehiclePart, getParent ) {
	etqwScript::sdProgram::ReturnEntity( self->GetVehicle() );
}

ETQW_OBJECT_EVENT( etqwVehiclePart, getJoint ) {
	etqwVehicle *vehicle = self->GetVehicle();
	const idDeclEtqwVehicleScript *script = vehicle != NULL ? vehicle->GetVehicleScript() : NULL;
	if ( script == NULL || vehicle->GetAnimator()->GetJointHandle( script->parts[ self->GetIndex() ].data.GetString( "joint" ) ) == INVALID_JOINT ) {
		etqwScript::sdProgram::ReturnString( "" );
		return;
	}
	etqwScript::sdProgram::ReturnString( script->parts[ self->GetIndex() ].data.GetString( "joint" ) );
}

CLASS_DECLARATION( etqwProp, etqwVehicle )
END_CLASS

static etqwVehicleMotorType *motorTypes = NULL;

etqwVehicleMotorType::etqwVehicleMotorType( const char *_control, etqwVehicleMotorAlloc_t _alloc ) {
	control = _control;
	alloc = _alloc;
	next = motorTypes;
	motorTypes = this;
}

etqwVehicleMotor *etqwVehicleMotor::Create( const char *control ) {
	for ( etqwVehicleMotorType *type = motorTypes; type != NULL; type = type->next ) {
		if ( !idStr::Icmp( type->control, control ) ) {
			return type->alloc();
		}
	}
	return NULL;
}

etqwVehicle::etqwVehicle( void ) {
	vehicleScript = NULL;
	motor = NULL;
	mover = NULL;
	hasPhysics = false;
	numPhysicsWheels = 0;
	stepAccum = 0;
	stepMsec = 33;
	emptyAlwaysBrakes = false;
	trackedControl = false;
	lastOccupiedTime = 0;
	decayTime = 20;
	decayDistance = 400.0f;
	timeoutEnabled = true;
	decaying = false;
	netDecaying = false;
	netTeamIndex = 0;
	lastDamageDir.Zero();
	swapFromPosition = -1;
	showedDecayTooltip = false;
	deathThroeHealth = 0;
	deathThroes = false;
	ramming = false;
	memset( playerExitTimes, 0, sizeof( playerExitTimes ) );
	careenStartTime = 0;
	careenCollideScale = 1.0f;
	lastHealth = 0;
	locked = false;
	suspensionDisabled = false;
	routeBest = -1;
	routeCurrent = -1;
	routePositionWarning = false;
	routeKickDistance = -1;
	routeWarningEndTime = 0;
	routeWarningTimeout = false;
	emptyBrakeSpeed = 80.0f;
	memset( &input, 0, sizeof( input ) );
	attachJoint = INVALID_JOINT;
	enginePowered = false;
	newEnginePowered = false;
	newEngineStateTime = 0;
	gearForceTable = NULL;
	gearSpeedTable = NULL;
	handleBarsJoint = INVALID_JOINT;
	hasAntiRoll = false;
	antiRollActive = false;
	driverViewIndex = 0;
	driverMove.Zero();
	showRider = false;
	riderState = -1;
	combatModel = NULL;
	weaponsDisabled = false;
	empEndTime = 0;
	immobilized = false;
	weaponEmpEndTime = 0;
	armor = 0.0f;
	steerVisualAngle = 0.0f;
	showCockpits = g_showVehicleCockpits.GetBool();
	lastRepairedPart = -1;
	memset( bannedUntil, 0, sizeof( bannedUntil ) );
	waterSeenTime = 0;
	waterLevel = 0.0f;
	waterInWater = false;
	wakeHandle = 0;
	enginePreviousSpeed = 0.0f;
	collideDamage = NULL;
	collideFatalDamage = NULL;
	collideDotLimit = -0.5f;
	collideDamageDealtScale = 1.0f;
	nextSelfCollisionTime = 0;
	soundControl = NULL;
	soundEMPed = false;
	soundWeaponEMPed = false;
}

etqwVehicle::~etqwVehicle( void ) {
	for ( int i = 0; i < lights.Num(); i++ ) {
		if ( lights[ i ].handle != -1 ) {
			gameRenderWorld->FreeLightDef( lights[ i ].handle );
		}
	}
	EjectAll( false );
	ClearSeats();
	if ( ramModel.GetEntity() != NULL ) {
		ramModel.GetEntity()->PostEventMS( &EV_Remove, 0 );
	}
	for ( int i = 0; i < partStates.Num(); i++ ) {
		delete partStates[ i ].scripted;
	}
	if ( waterWake.GetEntity() != NULL ) {
		static_cast< rvEffect * >( waterWake.GetEntity() )->Stop( true );
	}
	partStates.Clear();
	wheels.DeleteContents( true );
	driverViews.DeleteContents( true );
	delete combatModel;
	combatModel = NULL;
	for ( int i = 0; i < tracks.Num(); i++ ) {
		tracks[i].wheels.DeleteContents( true );
	}
	idPlayer *player = driver.GetEntity();
	if ( player ) {
		Exit( player, true );
	}
	if ( hasPhysics ) {
		SetPhysics( NULL );
	}
	delete motor;
	motor = NULL;
	delete mover;
	mover = NULL;
	delete soundControl;
	soundControl = NULL;
}

void etqwVehicle::Spawn( void ) {
	const char *climate = spawnArgs.GetString( "climate_skin_key" );
	if ( climate[0] ) {
		const idDeclSkin *skin = Etqw_ClimateSkin( climate );
		if ( skin ) {
			renderEntity.customSkin = skin;
		}
	}
	renderEntity.shaderParms[ 5 ] = 0.0f;
	renderEntity.shaderParms[ 6 ] = 0.0f;
	team = spawnArgs.GetString( "team" );
	fl.networkSync = true;
	if ( health > 0 ) {
		fl.takedamage = true;
	}

	if ( g_etqwVehiclePhysics.GetBool() && SetupPhysics() ) {
		BecomeActive( TH_THINK | TH_ANIMATE );
		soundControl = etqwVehicleSoundControl::Alloc( spawnArgs.GetString( "sound_control" ) );
		if ( soundControl != NULL ) {
			soundControl->Init( this );
		}
		wakeParms.ParseFromDict( spawnArgs );
		SetupEngineSounds();
		const char *collideName = spawnArgs.GetString( "dmg_collide" );
		if ( collideName[ 0 ] ) {
			collideDamage = Etqw_FindDamage( collideName );
			if ( collideDamage == NULL ) {
				gameLocal.Warning( "sdVehicle::Spawn Invalid Damage Type '%s'", collideName );
			}
		}
		const char *fatalName = spawnArgs.GetString( "dmg_collide_fatal" );
		if ( fatalName[ 0 ] ) {
			collideFatalDamage = Etqw_FindDamage( fatalName );
			if ( collideFatalDamage == NULL ) {
				gameLocal.Warning( "sdVehicle::Spawn Invalid Damage Type '%s'", fatalName );
			}
		}
		if ( collideFatalDamage == NULL ) {
			collideFatalDamage = collideDamage;
		}
		collideDotLimit = spawnArgs.GetFloat( "collide_dot_limit", "-0.5" );
		nextSelfCollisionTime = gameLocal.time + SEC2MS( 5 );
	}
	UpdateVisuals();
}

static const int ETQW_VEHICLE_OCCUPANT_BITS = 6;

static idPlayer *SnapshotOccupant( int value ) {
	idEntity *ent = value > 0 && value <= MAX_CLIENTS ? gameLocal.entities[ value - 1 ] : NULL;
	return ent != NULL && ent->IsType( idPlayer::Type ) ? static_cast<idPlayer *>( ent ) : NULL;
}

void etqwVehicle::WriteToSnapshot( idBitMsgDelta &msg ) const {
	idPhysics *physics = const_cast<etqwVehicle *>( this )->GetPhysics();
	const idVec3 &origin = physics->GetOrigin();
	const idCQuat quat = physics->GetAxis().ToCQuat();
	const idVec3 &velocity = physics->GetLinearVelocity();
	for ( int i = 0; i < 3; i++ ) {
		msg.WriteFloat( origin[ i ] );
	}
	for ( int i = 0; i < 3; i++ ) {
		msg.WriteFloat( quat[ i ] );
	}
	for ( int i = 0; i < 3; i++ ) {
		msg.WriteFloat( velocity[ i ] );
	}
	msg.WriteShort( health );
	msg.WriteBits( IsHidden() ? 1 : 0, 1 );
	msg.WriteByte( etqwGameTeam != NULL ? etqwGameTeam->GetIndex() + 1 : 0 );
	const idPlayer *occupant = driver.GetEntity();
	msg.WriteBits( occupant != NULL ? occupant->entityNumber + 1 : 0, ETQW_VEHICLE_OCCUPANT_BITS );
	for ( int i = 0; i < seats.Num(); i++ ) {
		occupant = seats[ i ].player.GetEntity();
		msg.WriteBits( occupant != NULL ? occupant->entityNumber + 1 : 0, ETQW_VEHICLE_OCCUPANT_BITS );
	}
	for ( int i = 0; i < seats.Num(); i++ ) {
		msg.WriteByte( seats[ i ].weaponIndex );
	}
	msg.WriteBits( decaying ? 1 : 0, 1 );
	msg.WriteBits( deathThroes ? 1 : 0, 1 );
	msg.WriteInt( careenStartTime );
	msg.WriteInt( empEndTime );
	msg.WriteInt( weaponEmpEndTime );
	for ( int i = 0; i < partStates.Num(); i++ ) {
		msg.WriteBits( partStates[ i ].hidden ? 1 : 0, 1 );
	}
	msg.WriteDir( lastDamageDir, 9 );
	msg.WriteShort( routeKickDistance );
	msg.WriteBits( routePositionWarning ? 1 : 0, 1 );
	msg.WriteInt( routeWarningEndTime );
	Etqw_WriteSyncedScriptFields( this, msg );
}

void etqwVehicle::ReadFromSnapshot( const idBitMsgDelta &msg ) {
	idVec3 origin;
	idCQuat quat;
	idVec3 velocity;
	for ( int i = 0; i < 3; i++ ) {
		origin[ i ] = msg.ReadFloat();
	}
	for ( int i = 0; i < 3; i++ ) {
		quat[ i ] = msg.ReadFloat();
	}
	for ( int i = 0; i < 3; i++ ) {
		velocity[ i ] = msg.ReadFloat();
	}
	const int oldHealth = health;
	health = msg.ReadShort();
	const bool hidden = msg.ReadBits( 1 ) != 0;
	netTeamIndex = msg.ReadByte();
	const idMat3 axis = quat.ToMat3();
	idPhysics *physics = GetPhysics();
	if ( origin != physics->GetOrigin() || axis != physics->GetAxis() ) {
		physics->SetOrigin( origin );
		physics->SetAxis( axis );
		UpdateVisuals();
	}
	physics->SetLinearVelocity( velocity );
	if ( hidden != IsHidden() ) {
		if ( hidden ) {
			Hide();
		} else {
			Show();
		}
	}
	driver = SnapshotOccupant( msg.ReadBits( ETQW_VEHICLE_OCCUPANT_BITS ) );
	for ( int i = 0; i < seats.Num(); i++ ) {
		seats[ i ].player = SnapshotOccupant( msg.ReadBits( ETQW_VEHICLE_OCCUPANT_BITS ) );
	}
	for ( int i = 0; i < seats.Num(); i++ ) {
		const int weaponIndex = msg.ReadByte();
		if ( weaponIndex != seats[ i ].weaponIndex ) {
			seats[ i ].weaponIndex = weaponIndex;
			SeatWeaponsChanged( i );
		}
	}
	netDecaying = msg.ReadBits( 1 ) != 0;
	deathThroes = msg.ReadBits( 1 ) != 0;
	careenStartTime = msg.ReadInt();
	empEndTime = msg.ReadInt();
	weaponEmpEndTime = msg.ReadInt();
	for ( int i = 0; i < netPartHidden.Num(); i++ ) {
		netPartHidden[ i ] = msg.ReadBits( 1 ) != 0;
	}
	lastDamageDir = msg.ReadDir( 9 );
	routeKickDistance = msg.ReadShort();
	routePositionWarning = msg.ReadBits( 1 ) != 0;
	routeWarningEndTime = msg.ReadInt();
	Etqw_ReadSyncedScriptFields( this, msg );
	Etqw_QueueClientHealthChange( this, oldHealth, health );
}

void etqwVehicle::ClientPredictionThink( void ) {
	ApplyNetOccupants();
	ApplyNetPartStates();
	UpdateAnimation();
	UpdateLights();
	const bool visualsChanged = gameLocal.isNewFrame && ( thinkFlags & TH_UPDATEVISUALS ) != 0;
	Present();
	if ( visualsChanged ) {
		LinkCombat();
	}
	UpdateCockpit();
	UpdateRider();
	UpdateSeatRiders();
	UpdateIKSystems();
	UpdateEngine( motor != NULL ? motor->EngineSoundsOff( !EngineRunning() || immobilized ) : !EngineRunning() || immobilized );
	UpdateSoundControl();
	UpdateInteriorSound();
}

void etqwVehicle::ApplyNetOccupants( void ) {
	etqwTeamInfo *team = netTeamIndex > 0 ? Etqw_GetTeam( netTeamIndex - 1 ) : NULL;
	if ( team != etqwGameTeam ) {
		Etqw_SetEntityTeam( this, team );
		SetTeamName( team != NULL ? team->GetLookupName() : "" );
	}
	if ( netOccupantsApplied.Num() != seats.Num() ) {
		netOccupantsApplied.SetNum( seats.Num() );
		for ( int i = 0; i < seats.Num(); i++ ) {
			netOccupantsApplied[ i ] = NULL;
		}
	}
	for ( int i = 0; i < seats.Num(); i++ ) {
		idPlayer *old = netOccupantsApplied[ i ].GetEntity();
		if ( old == NULL || old == GetPositionPlayer( i ) || GetPlayerPosition( old ) >= 0 ) {
			continue;
		}
		netOccupantsApplied[ i ] = NULL;
		OnOccupantExited( old, i );
		if ( soundControl != NULL ) {
			soundControl->OnPlayerExited( old, i );
		}
	}
	for ( int i = 0; i < seats.Num(); i++ ) {
		idPlayer *player = GetPositionPlayer( i );
		if ( player == netOccupantsApplied[ i ].GetEntity() ) {
			continue;
		}
		int oldPosition = -1;
		for ( int j = 0; j < seats.Num(); j++ ) {
			if ( j != i && player != NULL && netOccupantsApplied[ j ].GetEntity() == player ) {
				oldPosition = j;
				netOccupantsApplied[ j ] = NULL;
			}
		}
		netOccupantsApplied[ i ] = player;
		if ( player == NULL ) {
			continue;
		}
		OnOccupantEntered( player, i, oldPosition );
		if ( soundControl != NULL ) {
			soundControl->OnPlayerEntered( player, i );
		}
	}
}

void etqwVehicle::OnOccupantEntered( idPlayer *player, int position, int oldPosition ) {
	if ( player->etqwGameTeam != etqwGameTeam ) {
		Etqw_SetEntityTeam( this, player->etqwGameTeam );
		SetTeamName( player->etqwGameTeam != NULL ? player->etqwGameTeam->GetLookupName() : "" );
	}
	etqwScript::idScriptObject *object = GetEtqwScriptObject();
	etqwScript::idScriptObject *playerObject = player->GetEtqwScriptObject();
	if ( playerObject != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( object );
		helper.Push( position );
		helper.Push( oldPosition );
		playerObject->CallNonBlockingScriptEvent( playerObject->GetFunction( "OnEnterVehicle" ), helper );
	}
	if ( object != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( playerObject );
		helper.Push( position );
		object->CallNonBlockingScriptEvent( object->GetFunction( "OnPlayerEntered" ), helper );
	}
	UI_HookEnteredVehicle( player, this );
}

void etqwVehicle::OnOccupantExited( idPlayer *player, int position ) {
	UI_HookExitingVehicle( player, this, position );
	etqwScript::idScriptObject *object = GetEtqwScriptObject();
	etqwScript::idScriptObject *playerObject = player->GetEtqwScriptObject();
	if ( playerObject != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( object );
		helper.Push( position );
		playerObject->CallNonBlockingScriptEvent( playerObject->GetFunction( "OnExitVehicle" ), helper );
	}
	if ( object != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( playerObject );
		helper.Push( position );
		object->CallNonBlockingScriptEvent( object->GetFunction( "OnPlayerExited" ), helper );
	}
}

void etqwVehicle::ApplyNetPartStates( void ) {
	if ( netDecaying && !decaying ) {
		decaying = true;
		etqwScript::idScriptObject *object = GetEtqwScriptObject();
		const etqwScript::sdProgram::sdFunction *func = object != NULL ? object->GetFunction( "OnDecayed" ) : NULL;
		if ( func != NULL ) {
			etqwScript::sdScriptHelper helper;
			object->CallNonBlockingScriptEvent( func, helper );
		}
	}
	for ( int i = 0; i < netPartHidden.Num(); i++ ) {
		if ( netPartHidden[ i ] == netPartApplied[ i ] ) {
			continue;
		}
		netPartApplied[ i ] = netPartHidden[ i ];
		if ( netPartHidden[ i ] ) {
			DetachPart( i, netPartsSynced, decaying );
		} else {
			ReattachPart( i );
		}
	}
	netPartsSynced = true;
}

bool etqwVehicle::SetupPhysics( void ) {
	const char *spawnClass = spawnArgs.GetString( "spawnclass" );
	if ( !idStr::Icmp( spawnClass, "sdJetPack" ) || !idStr::Icmp( spawnClass, "sdWalker" ) ) {
		return SetupMover( spawnClass );
	}
	if ( idStr::Icmp( spawnClass, "sdVehicle_RigidBody" ) != 0 ) {
		return false;
	}
	const char *scriptName = spawnArgs.GetString( "vs_vehicleScript" );
	vehicleScript = static_cast<const idDeclEtqwVehicleScript *>( declManager->FindType( DECL_ETQW_VEHICLESCRIPT, scriptName, false ) );
	if ( !vehicleScript ) {
		gameLocal.Warning( "vehicle '%s': unknown vehicle script '%s'", name.c_str(), scriptName );
		return false;
	}
	delete motor;
	motor = etqwVehicleMotor::Create( spawnArgs.GetString( "vehicle_control" ) );
	if ( motor == NULL ) {
		if ( vehicleScript->NumParts( "hover" ) || vehicleScript->NumParts( "pseudoHover" ) || vehicleScript->NumParts( "antigrav" ) ) {
			return false;
		}
		if ( !vehicleScript->NumParts( "wheel" ) && !vehicleScript->NumParts( "track" ) ) {
			return false;
		}
	}

	animator.CreateFrame( gameLocal.time, true );

	physicsObj.SetSelf( this );
	physicsObj.SetOwner( this );
	physicsObj.SetFriction( spawnArgs.GetFloat( "linear_friction" ), spawnArgs.GetFloat( "angular_friction" ) );
	physicsObj.SetWaterFriction( spawnArgs.GetFloat( "linear_friction_water" ), spawnArgs.GetFloat( "angular_friction_water" ) );
	physicsObj.SetBouncyness( spawnArgs.GetFloat( "bouncyness" ) );
	physicsObj.SetWaterRestThreshold( spawnArgs.GetFloat( "water_rest_threshold", "1" ) );

	const idList<idDeclEtqwVehicleScript::part_t> &parts = vehicleScript->parts;
	for ( int i = 0; i < parts.Num(); i++ ) {
		const idDict &data = parts[i].data;
		if ( parts[i].type.Icmp( "part" ) ) {
			continue;
		}
		idTraceModel trm;
		const char *clipModelName = data.GetString( "cm_model" );
		if ( clipModelName[0] ) {
			if ( !collisionModelManager->TrmFromModel( clipModelName, trm ) ) {
				gameLocal.Warning( "vehicle '%s': could not convert '%s' to a trace model", name.c_str(), clipModelName );
				continue;
			}
		} else {
			idBounds bounds;
			bounds.Clear();
			bounds.AddPoint( data.GetVector( "mins" ) );
			bounds.AddPoint( data.GetVector( "maxs" ) );
			const char *typeName = data.GetString( "type", "box" );
			if ( !idStr::Icmp( typeName, "cylinder" ) ) {
				trm.SetupCylinder( bounds, data.GetInt( "sides" ) );
			} else if ( !idStr::Icmp( typeName, "frustum" ) ) {
				trm.SetupFrustum( bounds, data.GetFloat( "topOffset" ) );
			} else {
				trm.SetupBox( bounds );
			}
		}
		int id = physicsObj.GetNumClipModels();
		if ( partBody.Num() != parts.Num() ) {
			partBody.SetNum( parts.Num() );
			for ( int j = 0; j < parts.Num(); j++ ) {
				partBody[ j ] = -1;
			}
		}
		partBody[ i ] = id;
		physicsObj.SetClipModel( new idClipModel( trm ), 1.0f, id );
		physicsObj.SetContactFriction( id, data.GetVector( "contactFriction" ) );
		physicsObj.SetMass( data.GetFloat( "mass", "1" ), id );
		physicsObj.SetBodyOffset( id, data.GetVector( "offset" ) );
		physicsObj.SetBodyBuoyancy( id, data.GetFloat( "buoyancy", "0.01" ) );
		physicsObj.SetBodyWaterDrag( id, data.GetFloat( "waterDrag", "0" ) );
		if ( data.GetBool( "noCollision" ) ) {
			physicsObj.SetClipMask( 0, id );
			physicsObj.SetContents( 0, id );
		} else {
			physicsObj.SetClipMask( ETQW_MASK_VEHICLESOLID, id );
			physicsObj.SetContents( ETQW_CONTENTS_VEHICLE, id );
		}
	}
	if ( !physicsObj.GetNumClipModels() ) {
		gameLocal.Warning( "vehicle '%s': no rigid body parts", name.c_str() );
		return false;
	}

	for ( int i = 0; i < parts.Num(); i++ ) {
		if ( !parts[i].type.Icmp( "hurtZone" ) ) {
			physicsObj.AddHurtZone( idBounds( parts[i].data.GetVector( "mins" ), parts[i].data.GetVector( "maxs" ) ) );
		}
	}

	for ( int i = 0; i < parts.Num(); i++ ) {
		if ( parts[i].type.Icmp( "wheel" ) ) {
			continue;
		}
		etqwVehicleWheel *wheel = new etqwVehicleWheel;
		wheel->Init( this, parts[i].data );
		wheels.Append( wheel );
	}

	for ( int i = 0; i < parts.Num(); i++ ) {
		if ( parts[i].type.Icmp( "mass" ) ) {
			continue;
		}
		const idDict &data = parts[i].data;
		idTraceModel trm( idBounds( idVec3( -4.0f, -4.0f, -4.0f ), idVec3( 4.0f, 4.0f, 4.0f ) ) );
		int id = physicsObj.GetNumClipModels();
		physicsObj.SetClipModel( new idClipModel( trm ), 1.0f, id );
		physicsObj.SetContactFriction( id, vec3_zero );
		physicsObj.SetMass( data.GetFloat( "mass" ), id );
		physicsObj.SetBodyOffset( id, data.GetVector( "origin" ) );
		physicsObj.SetBodyBuoyancy( id, data.GetFloat( "buoyancy", "0" ) );
		physicsObj.SetBodyWaterDrag( id, data.GetFloat( "waterDrag", "0" ) );
		physicsObj.SetClipMask( 0, id );
		physicsObj.SetContents( 0, id );
	}

	for ( int i = 0; i < parts.Num(); i++ ) {
		if ( parts[i].type.Icmp( "track" ) ) {
			continue;
		}
		const idDict &data = parts[i].data;
		track_t &track = tracks.Alloc();
		int numWheels = data.GetInt( "num_true_wheels" ) + 2;
		for ( int j = 1; j < numWheels - 1; j++ ) {
			etqwVehicleWheel *wheel = new etqwVehicleWheel;
			wheel->TrackWheelInit( this, data, j );
			track.wheels.Append( wheel );
		}
	}

	numPhysicsWheels = 0;
	for ( int i = 0; i < wheels.Num(); i++ ) {
		if ( !wheels[i]->NoPhysics() ) {
			numPhysicsWheels++;
		}
	}
	for ( int i = 0; i < tracks.Num(); i++ ) {
		numPhysicsWheels += tracks[i].wheels.Num();
	}

	physicsObj.CalculateMassProperties();
	if ( motor != NULL && !motor->Init( this, vehicleScript ) ) {
		delete motor;
		motor = NULL;
		return false;
	}
	physicsObj.SetOrigin( GetPhysics()->GetOrigin() );
	physicsObj.SetAxis( GetPhysics()->GetAxis() );
	physicsObj.SetGravity( physicsObj.GetGravityNormal() * spawnArgs.GetFloat( "gravity", "1066" ) );
	physicsObj.SetMaxRepetitions( 2 );
	physicsObj.SetComeToRest( true );
	SetPhysics( &physicsObj );
	physicsObj.PutToRest();
	physicsObj.Activate();

	const char *control = spawnArgs.GetString( "vehicle_control" );
	emptyAlwaysBrakes = !idStr::Icmp( control, "titan" );
	trackedControl = !idStr::Icmp( control, "titan" ) || !idStr::Icmp( control, "mcp" );
	emptyBrakeSpeed = !idStr::Icmp( control, "trojan" ) ? 48.0f : 80.0f;

	SetupControl();
	SetupLights();
	decayTime = spawnArgs.GetInt( "decay_time", "20" );
	decayDistance = spawnArgs.GetFloat( "decay_distance", "400" );
	lastHealth = health;

	hasPhysics = true;
	SetupParts();
	return true;
}

bool etqwVehicle::SetupMover( const char *spawnClass ) {
	const char *scriptName = spawnArgs.GetString( "vs_vehicleScript" );
	vehicleScript = static_cast<const idDeclEtqwVehicleScript *>( declManager->FindType( DECL_ETQW_VEHICLESCRIPT, scriptName, false ) );
	if ( !vehicleScript ) {
		gameLocal.Warning( "vehicle '%s': unknown vehicle script '%s'", name.c_str(), scriptName );
		return false;
	}
	animator.CreateFrame( gameLocal.time, true );
	if ( !idStr::Icmp( spawnClass, "sdJetPack" ) ) {
		mover = Etqw_CreateJetPackMover();
	} else {
		mover = Etqw_CreateWalkerMover();
	}
	if ( !mover->Init( this ) ) {
		delete mover;
		mover = NULL;
		return false;
	}
	SetPhysics( mover->GetPhysics() );
	SetupControl();
	SetupLights();
	decayTime = spawnArgs.GetInt( "decay_time", "20" );
	decayDistance = spawnArgs.GetFloat( "decay_distance", "400" );
	lastHealth = health;
	hasPhysics = true;
	SetupParts();
	return true;
}

void etqwVehicle::RunMover( void ) {
	idPlayer *player = driver.GetEntity();
	usercmd_t cmd;
	memset( &cmd, 0, sizeof( cmd ) );
	driverMove.Zero();
	if ( player ) {
		cmd = player->usercmd;
		driverMove.Set( cmd.forwardmove / 127.0f, cmd.rightmove / 127.0f, cmd.upmove / 127.0f );
	}
	mover->Update( player, cmd, stepMsec );
	UpdateVisuals();
	UpdateWaterEffects();
}

void etqwVehicle::OnTeleport( void ) {
	desiredDirection = GetPhysics()->GetAxis().ToAngles().yaw;
	if ( mover != NULL ) {
		mover->OnTeleport();
	}
}

static float TableLookup( const idDeclTable *table, float index ) {
	int domain = table->NumValues() - 1;
	if ( domain <= 1 ) {
		return 1.0f;
	}
	index *= ( domain - 1 );
	if ( index >= domain - 1 ) {
		return table->GetValue( domain - 1 );
	} else if ( index <= 0 ) {
		return table->GetValue( 0 );
	}
	int iIndex = idMath::Ftoi( index );
	float iFrac = index - iIndex;
	return table->GetValue( iIndex ) * ( 1.0f - iFrac ) + table->GetValue( iIndex + 1 ) * iFrac;
}

static void TableMinMax( const idDeclTable *table, float &min, float &max ) {
	min = idMath::INFINITY;
	max = -idMath::INFINITY;
	for ( int i = 0; i < table->NumValues(); i++ ) {
		min = Min( min, table->GetValue( i ) );
		max = Max( max, table->GetValue( i ) );
	}
}

void etqwVehicle::SetupControl( void ) {
	gearForceTable = static_cast<const idDeclTable *>( declManager->FindType( DECL_TABLE, spawnArgs.GetString( "table_gearforces" ), false ) );
	gearSpeedTable = static_cast<const idDeclTable *>( declManager->FindType( DECL_TABLE, spawnArgs.GetString( "table_gearspeeds" ), false ) );
	powerCurveScale				= spawnArgs.GetFloat( "power_curve_scale", "0" );
	overDriveFactor				= spawnArgs.GetFloat( "overdrive_factor" );
	steeringAngle				= spawnArgs.GetFloat( "steering_angle" );
	forwardSteerSpeed			= spawnArgs.GetFloat( "simplesteer_forward_speed", "2.0" );
	reverseSteerSpeed			= spawnArgs.GetFloat( "simplesteer_reverse_speed", "-4.0" );
	minSteerCenteringSpeed		= spawnArgs.GetFloat( "simplesteer_centering_speed_min", "2.0" );
	maxSteerCenteringSpeed		= spawnArgs.GetFloat( "simplesteer_centering_speed_max", "15.0" );
	airSteerCenteringSpeed		= spawnArgs.GetFloat( "simplesteer_centering_speed_air", "0.5" );
	maxSteerCenteringThreshold	= spawnArgs.GetFloat( "simplesteer_centering_ramp_threshold", "20.0" );
	reverseSteerAngleScale		= spawnArgs.GetFloat( "simplesteer_reverse_angle_scale", "-0.5" );
	desiredDirection			= 0.0f;

	handleBarsJoint = INVALID_JOINT;
	if ( !idStr::Icmp( spawnArgs.GetString( "vehicle_control" ), "husky" ) ) {
		handleBarsJoint = animator.GetJointHandle( spawnArgs.GetString( "joint_steer" ) );
	}
	handleBarsAngle = 0.0f;

	const idDict *antiRoll = vehicleScript->FindPart( "antiroll" );
	hasAntiRoll = antiRoll != NULL;
	antiRollActive = false;
	antiRollCurrent = 0.0f;
	if ( antiRoll ) {
		antiRollStart		= antiRoll->GetFloat( "angle_start", "15" );
		antiRollEnd			= antiRoll->GetFloat( "angle_end", "45" );
		antiRollStrength	= antiRoll->GetFloat( "strength", "1" );
		antiRollNeedsGround	= antiRoll->GetBool( "needs_ground", "1" );
		if ( antiRollEnd <= antiRollStart + 0.1f ) {
			antiRollEnd = antiRollStart + 0.1f;
		}
	}

	attachJoint = INVALID_JOINT;
	driverViews.DeleteContents( true );
	if ( vehicleScript->positions.Num() ) {
		const idDeclEtqwVehicleScript::position_t &position = vehicleScript->positions[0];
		attachJoint = animator.GetJointHandle( position.data.GetString( "joint_attach", "base" ) );
		for ( int i = 0; i < position.views.Num(); i++ ) {
			etqwVehicleView *view = etqwVehicleView::Alloc( position.views[i].type );
			if ( view ) {
				view->Init( this, position.views[i] );
				driverViews.Append( view );
			}
		}
	}
	SetupSeats();
}

bool etqwVehicle::EngineRunning( void ) const {
	if ( hasPhysics && !spawnArgs.GetBool( "amphibious" ) && physicsObj.InWater() > spawnArgs.GetFloat( "drown_height", "0.5" ) ) {
		return false;
	}
	return enginePowered && newEnginePowered && !IsEMPed();
}

void etqwVehicle::CheckWater( const idClipModel *water ) {
	waterSeenTime = gameLocal.time;
	waterLevel = water->GetAbsBounds()[ 1 ].z;
	if ( motor != NULL ) {
		motor->CheckWater( water );
	}
}

void etqwVehicle::UpdateWaterEffects( void ) {
	const char *wakeName = spawnArgs.GetString( "fx_wake" );
	const char *splashName = spawnArgs.GetString( "fx_splash" );
	idPhysics *physics = GetPhysics();
	idVec3 origin = physics->GetOrigin() + spawnArgs.GetVector( "water_offset", "0 0 0" ) * physics->GetAxis();
	bool newInWater = gameLocal.time - waterSeenTime <= stepMsec + gameLocal.msec && origin.z < waterLevel;
	bool submerged = physics->GetAbsBounds()[ 1 ].z < waterLevel;
	float speed = physics->GetLinearVelocity().Length();
	float atten = speed < 50.0f ? 0.0f : Min( speed - 50.0f, 250.0f ) / 250.0f;
	rvEffect *wake = static_cast< rvEffect * >( waterWake.GetEntity() );
	if ( !newInWater || atten < 10e-4f || submerged ) {
		if ( wake != NULL ) {
			wake->Stop( true );
			waterWake = NULL;
		}
	} else if ( wakeName[ 0 ] ) {
		idVec3 wakeOrigin( origin.x, origin.y, waterLevel + 3.0f );
		if ( wake == NULL ) {
			wake = gameLocal.PlayEffect( wakeName, wakeOrigin, physics->GetAxis(), true );
			waterWake = wake;
		}
		if ( wake != NULL ) {
			wake->SetOrigin( wakeOrigin );
			wake->SetAxis( physics->GetAxis() );
			wake->SetAttenuation( atten );
		}
	}
	if ( newInWater && !submerged && UpdateShowWake() ) {
		idVec3 wakeOrigin( physics->GetOrigin().x, physics->GetOrigin().y, waterLevel + 10.0f );
		if ( wakeHandle == 0 ) {
			wakeHandle = Etqw_AllocateWake( wakeParms );
		}
		if ( wakeHandle != 0 && !Etqw_UpdateWake( wakeHandle, physics->GetLinearVelocity(), wakeOrigin, physics->GetAxis() ) ) {
			wakeHandle = 0;
		}
	} else {
		wakeHandle = 0;
	}
	if ( newInWater != waterInWater ) {
		if ( splashName[ 0 ] ) {
			gameLocal.PlayEffect( splashName, idVec3( origin.x, origin.y, waterLevel + 4.0f ), mat3_identity );
		}
	}
	waterInWater = newInWater;
}

bool etqwVehicle::UpdateShowWake( void ) const {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( player == NULL ) {
		return true;
	}
	const etqwVehicleView *view = NULL;
	if ( player == driver.GetEntity() ) {
		view = CurrentDriverView();
	} else {
		int index = GetPlayerPosition( player );
		if ( index > 0 && seats[ index ].views.Num() ) {
			view = seats[ index ].views[ seats[ index ].viewIndex ];
		}
	}
	if ( view == NULL ) {
		return true;
	}
	return view->GetParms().showCockpit || !view->GetParms().hideVehicle;
}

void etqwVehicle::RunEngineState( void ) {
	if ( newEngineStateTime ) {
		if ( gameLocal.time > newEngineStateTime ) {
			enginePowered = newEnginePowered;
			newEngineStateTime = 0;
			SetLightsEnabled( 0, enginePowered );
			if ( !enginePowered ) {
				physicsObj.SetComeToRest( true );
			}
			UpdateVisuals();
		}
		return;
	}
	if ( enginePowered && ( !driver.GetEntity() || IsEMPed() ) ) {
		newEngineStateTime = gameLocal.time + 500;
		newEnginePowered = false;
	} else if ( !enginePowered && driver.GetEntity() && !IsEMPed() ) {
		newEngineStateTime = gameLocal.time + 500;
		newEnginePowered = true;
	}
}

void etqwVehicle::SetupEmptyInput( void ) {
	memset( &input, 0, sizeof( input ) );
	const idVec3 &vel = physicsObj.GetLinearVelocity();
	float absSpeedKPH = idMath::Fabs( ( vel * physicsObj.GetAxis()[0] ) * 0.0254f * 3.6f );
	if ( emptyAlwaysBrakes || absSpeedKPH < emptyBrakeSpeed ) {
		input.braking = true;
	} else if ( physicsObj.GetAxis()[2].z < 0.95f && vel.z < 0.0f ) {
		input.braking = true;
	}
}

void etqwVehicle::SetupDriverInput( idPlayer *player ) {
	memset( &input, 0, sizeof( input ) );
	if ( !EngineRunning() || !gearForceTable || !gearSpeedTable ) {
		SetupEmptyInput();
		return;
	}

	usercmd_t cmd = player->usercmd;
	const idVec3 &vel = physicsObj.GetLinearVelocity();
	float speedKPH = ( vel * physicsObj.GetAxis()[0] ) * 0.0254f * 3.6f;
	float absSpeedKPH = idMath::Fabs( speedKPH );
	idVec3 directions( cmd.forwardmove / 127.0f, cmd.rightmove / 127.0f, cmd.upmove / 127.0f );
	driverMove = directions;
	bool braking = false;
	bool handBraking = false;

	if ( directions.x && absSpeedKPH > 2.0f ) {
		if ( directions.x < 0.0f ) {
			braking = speedKPH > 0.0f;
		} else {
			braking = speedKPH < 0.0f;
		}
	} else if ( !directions.x ) {
		if ( absSpeedKPH < 10.0f ) {
			braking = true;
		} else if ( physicsObj.GetAxis()[2].z < 0.95f && vel.z < 0.0f ) {
			braking = true;
		}
	}

	bool wantHandbrake = ( cmd.buttons & BUTTON_RUN ) == 0;
	if ( cmd.buttons & BUTTON_5 ) {
		wantHandbrake = true;
		directions.y = -1.0f;
		directions.z = -1.0f;
	} else if ( cmd.buttons & BUTTON_6 ) {
		wantHandbrake = true;
		directions.y = 1.0f;
		directions.z = -1.0f;
	}
	if ( cmd.upmove > 0 ) {
		wantHandbrake = true;
	}
	if ( wantHandbrake ) {
		if ( absSpeedKPH > 5.0f ) {
			handBraking = true;
		} else {
			braking = true;
		}
	}

	float gearMin, gearMax;
	TableMinMax( gearSpeedTable, gearMin, gearMax );
	gearMin *= 0.5f;
	float gearTableFraction;
	if ( absSpeedKPH < gearMin ) {
		gearTableFraction = 0.0f;
	} else if ( absSpeedKPH > gearMax ) {
		gearTableFraction = 1.0f;
	} else {
		gearTableFraction = ( absSpeedKPH - gearMin ) / ( gearMax - gearMin );
	}
	float fixedGear = gearTableFraction * ( gearForceTable->NumValues() - 2 );
	if ( directions.x < 0.0f && speedKPH < 0.0f && fixedGear > 0.5f ) {
		fixedGear = 0.5f;
	}
	int intGear = (int)fixedGear;
	float leftover = fixedGear - intGear;
	float gearForce = TableLookup( gearForceTable, intGear );
	float gearSpeed = TableLookup( gearSpeedTable, fixedGear );
	gearForce = gearForce * ( 1.0f + leftover * powerCurveScale );

	input.steerAngle = UpdateSteering( directions, speedKPH, absSpeedKPH, handBraking );

	gearSpeed = gearSpeed * 39.37f / 3.6f;
	UI_HookVehicleOverDrive( player, directions.x > 0.0f && ( cmd.flags & UCF_SPRINT ) && !braking && !handBraking ? 1.0f : 0.5f );
	if ( trackedControl ) {
		SetTrackedSpeed( directions, gearSpeed, gearForce, directions.x > 0.0f && ( cmd.flags & UCF_SPRINT ) && !braking && !handBraking );
		input.braking = braking;
		input.handBraking = handBraking;
		return;
	}
	UpdateRam( directions.x > 0.0f && ( cmd.flags & UCF_SPRINT ) && !braking && !handBraking );
	if ( directions.x > 0.0f && ( cmd.flags & UCF_SPRINT ) && !braking && !handBraking ) {
		gearForce *= overDriveFactor;
		gearSpeed *= overDriveFactor;
	}
	input.force = gearForce * idMath::Fabs( directions.x );
	input.leftSpeed = input.rightSpeed = gearSpeed * directions.x;
	input.braking = braking;
	input.handBraking = handBraking;
}

void etqwVehicle::UpdateRam( bool canThrust ) {
	if ( idStr::Icmp( spawnArgs.GetString( "vehicle_control" ), "hog" ) ) {
		return;
	}
	ramming = canThrust;
	SetDamageDealtScale( spawnArgs.GetFloat( ramming ? "ram_damage_scale" : "hit_damage_scale", "1" ) );
	if ( ramming && !IsHidden() ) {
		if ( ramModel.GetEntity() == NULL ) {
			const idDict *def = gameLocal.FindEntityDefDict( spawnArgs.GetString( "def_ram" ), false );
			idEntity *ent = NULL;
			if ( def != NULL && gameLocal.SpawnEntityDef( *def, &ent ) && ent != NULL ) {
				ent->SetOrigin( GetPhysics()->GetOrigin() );
				ent->SetAxis( GetPhysics()->GetAxis() );
				ent->Bind( this, true );
				ramModel = ent;
			}
		}
	} else if ( ramModel.GetEntity() != NULL ) {
		ramModel.GetEntity()->PostEventMS( &EV_Remove, 0 );
		ramModel = NULL;
	}
	if ( ramModel.GetEntity() != NULL ) {
		ramModel.GetEntity()->GetRenderEntity()->shaderParms[ 5 ] = GetPhysics()->GetLinearVelocity().Length();
	}
}

void etqwVehicle::SetTrackedSpeed( const idVec3 &directions, float gearSpeed, float gearForce, bool thrusters ) {
	if ( thrusters ) {
		gearSpeed *= overDriveFactor;
	}
	gearForce /= overDriveFactor;

	float yawVelocity = physicsObj.GetAngularVelocity() * physicsObj.GetAxis()[ 2 ];
	float angleToSteer = input.steerAngle + yawVelocity * 5.0f;
	float sideMove = steeringAngle != 0.0f ? angleToSteer / steeringAngle : 0.0f;
	if ( idMath::Fabs( sideMove ) < 0.01f ) {
		sideMove = 0.0f;
	}
	if ( sideMove > 0.0f ) {
		sideMove = idMath::Pow( sideMove, 0.25f );
	} else if ( sideMove < 0.0f ) {
		sideMove = -idMath::Pow( -sideMove, 0.25f );
	}

	float forwardMove = directions.x;
	float leftSpeed;
	float rightSpeed;
	float force = gearForce * ( idMath::Fabs( forwardMove ) + idMath::Fabs( sideMove ) );
	if ( forwardMove != 0.0f ) {
		gearSpeed *= forwardMove;
		if ( sideMove > 0.0f ) {
			if ( !thrusters ) {
				force *= 2.0f;
			}
			leftSpeed = gearSpeed;
			rightSpeed = gearSpeed * ( 1.0f - sideMove * 0.5f );
		} else if ( directions.y < 0.0f ) {
			if ( !thrusters ) {
				force *= 2.0f;
			}
			leftSpeed = gearSpeed * ( 1.0f + sideMove * 0.5f );
			rightSpeed = gearSpeed;
		} else {
			leftSpeed = gearSpeed;
			rightSpeed = gearSpeed;
		}
	} else {
		if ( !thrusters ) {
			force *= 4.0f;
		}
		leftSpeed = gearSpeed * sideMove * 2.0f;
		rightSpeed = gearSpeed * sideMove * -2.0f;
	}
	input.leftSpeed = leftSpeed;
	input.rightSpeed = rightSpeed;
	input.force = force;
}

float etqwVehicle::UpdateSteering( const idVec3 &directions, float speedKPH, float absSpeedKPH, bool handBraking ) {
	const float timeStep = MS2SEC( stepMsec );
	float yaw = physicsObj.GetAxis().ToAngles().yaw;

	if ( handBraking ) {
		desiredDirection = yaw - directions.y * steeringAngle;
		return directions.y * steeringAngle;
	}

	bool reversing = speedKPH < 0.0f;
	desiredDirection -= ( reversing ? reverseSteerSpeed : forwardSteerSpeed ) * directions.y * steeringAngle * timeStep;

	float yawDiff = idMath::AngleNormalize180( desiredDirection - yaw );
	if ( yawDiff > steeringAngle ) {
		desiredDirection = yaw + steeringAngle;
		yawDiff = steeringAngle;
	} else if ( yawDiff < -steeringAngle ) {
		desiredDirection = yaw - steeringAngle;
		yawDiff = -steeringAngle;
	} else {
		float driftSpeed = minSteerCenteringSpeed;
		if ( !physicsObj.GetNumContacts() ) {
			driftSpeed = airSteerCenteringSpeed;
		} else if ( absSpeedKPH < maxSteerCenteringThreshold ) {
			float maxDriftSpeed = Min( 0.5f / timeStep, maxSteerCenteringSpeed );
			driftSpeed = Lerp( maxDriftSpeed, minSteerCenteringSpeed, absSpeedKPH / maxSteerCenteringThreshold );
		}
		desiredDirection -= yawDiff * driftSpeed * timeStep;
	}

	if ( !reversing ) {
		return -yawDiff;
	}
	return -yawDiff * reverseSteerAngleScale;
}

void etqwVehicle::UpdateAntiRoll( void ) {
	antiRollActive = false;
	if ( !hasAntiRoll || !driver.GetEntity() ) {
		return;
	}
	if ( antiRollNeedsGround && !physicsObj.GetNumContacts() && !physicsObj.InWater() ) {
		return;
	}
	idAngles angles = physicsObj.GetAxis().ToAngles();
	angles.Normalize180();
	idMat3 levelAxis = idAngles( angles.pitch, angles.yaw, 0.0f ).ToMat3();
	float angleBetween = idMath::Fabs( idMath::ACos( levelAxis[2] * physicsObj.GetAxis()[2] ) ) * idMath::M_RAD2DEG;
	if ( angleBetween < antiRollStart ) {
		return;
	}
	antiRollActive = true;
	angleBetween = Min( angleBetween, antiRollEnd );
	antiRollCurrent = antiRollStrength * ( angleBetween - antiRollStart ) / ( antiRollEnd - antiRollStart );
}

int etqwVehicle::AddCustomConstraints( constraintInfo_t *list, int max ) {
	int num = 0;
	if ( motor != NULL ) {
		num = motor->AddCustomConstraints( list, max );
		list += num;
		max -= num;
	}
	if ( !antiRollActive || max < 1 ) {
		return num;
	}
	const float timeStep = MS2SEC( stepMsec );
	const idMat3 &axis = physicsObj.GetAxis();
	idVec3 comWorld = physicsObj.GetMainCenterOfMass() * axis + physicsObj.GetOrigin();

	idAngles angles = axis.ToAngles();
	angles.Normalize180();
	idAngles clampedAngles = angles;
	clampedAngles.roll = idMath::ClampFloat( -antiRollEnd, antiRollEnd, clampedAngles.roll );
	idAngles diffAngles = clampedAngles - angles;
	diffAngles.Normalize180();
	diffAngles.roll = idMath::ClampFloat( -5.0f, 5.0f, diffAngles.roll );

	const float angVelDamp = 0.05f;
	float rollVelocity = physicsObj.GetAngularVelocity() * axis[0];
	float neededVelocity = DEG2RAD( diffAngles.roll / timeStep );
	float targetRollVel = neededVelocity - rollVelocity * angVelDamp;

	float rollImpulse = antiRollCurrent * ( targetRollVel - rollVelocity ) / timeStep;
	rollImpulse *= ( physicsObj.GetMainInertiaTensor() * axis[0] ) * axis[0];
	if ( idMath::Fabs( rollImpulse ) < idMath::FLT_EPSILON ) {
		return num;
	}

	constraintInfo_t &wx = list[0];
	wx.j.SubVec3( 0 ).Zero();
	wx.j.SubVec3( 1 ) = axis[0];
	wx.boxIndex = -1;
	wx.error = 1e-8f;
	wx.pos = comWorld;
	wx.lm = 0.0f;
	wx.c = -targetRollVel;
	if ( rollImpulse < 0.0f ) {
		wx.lo = rollImpulse;
		wx.hi = 0.0f;
	} else {
		wx.hi = rollImpulse;
		wx.lo = 0.0f;
	}
	return num + 1;
}

void etqwVehicle::UpdateTrack( track_t &track ) {
	int numOnGround = 0;
	if ( suspensionDisabled ) {
		return;
	}
	for ( int i = 0; i < track.wheels.Num(); i++ ) {
		track.wheels[i]->UpdateSuspension( input );
		if ( track.wheels[i]->IsGrounded() ) {
			numOnGround++;
		}
	}
	float inputMotorForce = input.force;
	float maxInputMotorForce = inputMotorForce * 2.0f;
	int idealNumOnGround = track.wheels.Num();
	if ( numOnGround > 0 && numOnGround < idealNumOnGround ) {
		inputMotorForce = Min( inputMotorForce * idealNumOnGround / numOnGround, maxInputMotorForce );
	}
	for ( int i = 0; i < track.wheels.Num(); i++ ) {
		track.wheels[i]->UpdateMotor( input, inputMotorForce );
	}
}

void etqwVehicle::UpdateHandleBars( void ) {
	if ( handleBarsJoint == INVALID_JOINT ) {
		return;
	}
	if ( idMath::Fabs( handleBarsAngle - input.steerAngle ) > 0.5f ) {
		handleBarsAngle = input.steerAngle;
		animator.SetJointAxis( handleBarsJoint, JOINTMOD_LOCAL, idAngles( 0.0f, -handleBarsAngle, 0.0f ).ToMat3() );
	}
}

void etqwVehicle::RunVehiclePhysics( void ) {
	idPlayer *player = driver.GetEntity();

	RunEngineState();
	if ( player ) {
		if ( motor != NULL && motor->ReplacesWheelInput() ) {
			SetupEmptyInput();
		} else {
			SetupDriverInput( player );
		}
		physicsObj.SetComeToRest( false );
		physicsObj.SetMaxRepetitions( 5 );
	} else {
		SetupEmptyInput();
		physicsObj.SetMaxRepetitions( 2 );
	}
	if ( motor != NULL && motor->KeepsAwake() ) {
		physicsObj.SetComeToRest( false );
	}
	if ( !player && physicsObj.IsAtRest() ) {
		return;
	}
	UpdateHandleBars();
	UpdateAntiRoll();
	if ( motor != NULL ) {
		motor->UpdatePrePhysics( player, EngineRunning() );
	}

	for ( int i = 0; i < wheels.Num(); i++ ) {
		wheels[i]->UpdatePrePhysics( input );
	}
	for ( int i = 0; i < tracks.Num(); i++ ) {
		UpdateTrack( tracks[i] );
	}

	if ( physicsObj.Evaluate( stepMsec, gameLocal.time ) ) {
		UpdateVisuals();
	}
	UpdateWaterEffects();

	bool changed = false;
	if ( motor != NULL ) {
		motor->UpdatePostPhysics();
		changed |= motor->UpdateVisuals( &animator );
	}
	for ( int i = 0; i < wheels.Num(); i++ ) {
		wheels[i]->UpdatePostPhysics( input );
		changed |= wheels[i]->UpdateIK( &animator );
	}
	for ( int i = 0; i < tracks.Num(); i++ ) {
		for ( int j = 0; j < tracks[i].wheels.Num(); j++ ) {
			changed |= tracks[i].wheels[j]->UpdateIK( &animator );
		}
	}
	if ( changed ) {
		UpdateVisuals();
	}
}

void etqwVehicle::Think( void ) {
	if ( hasPhysics && ( thinkFlags & TH_THINK ) ) {
		stepAccum += gameLocal.msec;
		if ( stepAccum >= VEHICLE_STEP_MIN_MSEC ) {
			stepMsec = stepAccum;
			stepAccum = 0;
			if ( mover != NULL ) {
				RunMover();
			} else if ( GetBindMaster() == NULL ) {
				RunVehiclePhysics();
			}
			TouchTriggers();
		}
		UpdateAnimation();
		UpdateLights();
		UpdateDecay();
		UpdateDeathThroes();
		UpdateRoute();
		bool visualsChanged = gameLocal.isNewFrame && ( thinkFlags & TH_UPDATEVISUALS ) != 0;
		Present();
		if ( visualsChanged ) {
			LinkCombat();
		}
		MoveRiders();
		UpdateCockpit();
		UpdateRider();
		UpdateSeatRiders();
		UpdateIKSystems();
		if ( UpdateWeapons() ) {
			UpdateVisuals();
		}
		UpdateEngine( motor != NULL ? motor->EngineSoundsOff( !EngineRunning() || immobilized ) : !EngineRunning() || immobilized );
		UpdateSoundControl();
		UpdateInteriorSound();
		return;
	}
	etqwProp::Think();
}

void etqwVehicle::SetupEngineSounds( void ) {
	engineSounds.Clear();
	if ( vehicleScript == NULL ) {
		return;
	}
	for ( int i = 0; i < vehicleScript->parts.Num() && engineSounds.Num() < 8; i++ ) {
		const idDeclEtqwVehicleScript::part_t &part = vehicleScript->parts[ i ];
		if ( part.type.Icmp( "engineSoundDef" ) ) {
			continue;
		}
		engineSound_t &sound = engineSounds.Alloc();
		sound.sound = part.data.GetString( "sound" );
		sound.lowDB = part.data.GetFloat( "volumeMin", "-25" );
		sound.highDB = part.data.GetFloat( "volumeMax" );
		sound.lowRev = part.data.GetFloat( "low" );
		sound.highRev = part.data.GetFloat( "high" );
		sound.leadIn = part.data.GetFloat( "fadeIn" );
		sound.leadOut = part.data.GetFloat( "fadeOut" );
		sound.minFreqshift = part.data.GetFloat( "lowFrequency" );
		sound.maxFreqshift = part.data.GetFloat( "highFrequency" );
		sound.fsStart = part.data.GetFloat( "frequencyChangeStart" );
		sound.fsStop = part.data.GetFloat( "frequencyChangeStop" );
		sound.enabled = false;
		sound.volume = 0.0f;
		sound.pitchShift = 0.0f;
	}
	UpdateEngine( true );
}

static float EngineBandPass( float time, float lowStart, float lowDuration, float highStart, float highDuration, float lowValue, float highValue ) {
	if ( time < lowStart ) {
		return -100.0f;
	}
	if ( time < lowStart + lowDuration ) {
		return lowValue + ( highValue - lowValue ) * ( ( time - lowStart ) / lowDuration );
	}
	if ( time < highStart ) {
		return highValue;
	}
	if ( time < highStart + highDuration ) {
		return highValue + ( lowValue - highValue ) * ( ( time - highStart ) / highDuration );
	}
	return -100.0f;
}

static float EngineInterpolate( float time, float start, float duration, float startValue, float endValue ) {
	float deltaTime = time - start;
	if ( deltaTime <= 0.0f ) {
		return startValue;
	}
	if ( deltaTime >= duration ) {
		return endValue;
	}
	return startValue + ( endValue - startValue ) * ( deltaTime / duration );
}

void etqwVehicle::UpdateEngine( bool disabled ) {
	const idVec3 &velocity = GetPhysics()->GetLinearVelocity();
	enginePreviousSpeed += MS2SEC( gameLocal.msec ) * 10.0f * ( ( velocity * renderEntity.axis[ 0 ] ) - enginePreviousSpeed );
	if ( idMath::Fabs( enginePreviousSpeed ) < idMath::FLT_EPSILON ) {
		enginePreviousSpeed = 0.0f;
	}
	idSoundEmitter *emitter = GetSoundEmitter();
	if ( emitter == NULL ) {
		return;
	}
	for ( int i = 0; i < engineSounds.Num(); i++ ) {
		engineSound_t &info = engineSounds[ i ];
		int channel = ETQW_SND_ENGINE + i;
		if ( disabled || IsEMPed() ) {
			if ( info.enabled ) {
				StopSound( channel, false );
				info.enabled = false;
			}
			continue;
		}
		if ( !info.enabled ) {
			StartSound( info.sound, channel, 0, false, NULL );
			info.enabled = true;
			info.volume = 0.0f;
			info.pitchShift = 0.0f;
		}
		float volume = EngineBandPass( enginePreviousSpeed, info.lowRev, info.leadIn, info.highRev - info.leadOut, info.leadOut, info.lowDB, info.highDB );
		float pitchShift = EngineInterpolate( enginePreviousSpeed, info.lowRev + info.fsStart, info.fsStop - info.fsStart, info.minFreqshift, info.maxFreqshift );
		if ( volume == 0.0f ) {
			volume = 0.001f;
		}
		if ( volume != info.volume ) {
			soundShaderParms_t parms;
			memset( &parms, 0, sizeof( parms ) );
			parms.volume = volume;
			emitter->ModifySound( channel, &parms );
			info.volume = volume;
		}
		if ( pitchShift != info.pitchShift ) {
			emitter->SetPitchShift( channel, pitchShift );
			info.pitchShift = pitchShift;
		}
	}
}

bool etqwVehicle::Collide( const trace_t &collision, const idVec3 &velocity ) {
	idEntity *other = gameLocal.entities[ collision.c.entityNum ];
	if ( other == NULL ) {
		return false;
	}
	idVec3 normal = -collision.c.normal;
	float length = velocity * normal;
	idVec3 v = length * normal;

	if ( collideDamage != NULL ) {
		float collisionScale = 1.0f;
		float collisionMinSpeed = 256.0f;
		float collisionMaxSpeed = 1024.0f;
		int body = physicsObj.GetLastCollisionBody();
		for ( int i = 0; i < partStates.Num() && body >= 0; i++ ) {
			if ( !partStates[ i ].isPart || partStates[ i ].hidden || GetPartBody( i ) != body ) {
				continue;
			}
			const idDict &data = vehicleScript->parts[ i ].data;
			collisionScale = data.GetFloat( "collisionScale", "1.0" );
			collisionMinSpeed = data.GetFloat( "collisionMinSpeed", "256.0" );
			collisionMaxSpeed = data.GetFloat( "collisionMaxSpeed", "1024.0" );
			break;
		}
		if ( length > collisionMinSpeed ) {
			float damage = ( length - collisionMinSpeed ) / ( collisionMaxSpeed - collisionMinSpeed );
			if ( damage > 1.0f ) {
				damage = 1.0f;
			}
			bool playerCollide = false;
			if ( other->IsType( idPlayer::Type ) ) {
				playerCollide = true;
				if ( collision.c.normal.z > 0.9f ) {
					damage *= 4.0f;
				}
			}
			bool otherIgnoreDamage = other->IsType( etqwVehicle::Type ) && static_cast< etqwVehicle * >( other )->IgnoresCollisionDamage( -normal );
			if ( other->fl.takedamage && !otherIgnoreDamage ) {
				idPlayer *driver = GetDriver();
				int oldHealth = other->health;
				Etqw_ApplyDamage( other, this, driver != NULL ? static_cast< idEntity * >( driver ) : this, v, collideDamage, damage * collideDamageDealtScale, &collision );
				if ( driver != NULL && oldHealth > 0 && other->health <= 0 && playerCollide && Etqw_EntityAllegiance( driver, other ) == 2 ) {
					Etqw_IncreaseStat( "total_roadkills", driver->entityNumber, 1.0f );
				}
			}
			bool ignoreDamage = ramming && normal * GetPhysics()->GetAxis()[ 0 ] > 0.7f;
			if ( !ignoreDamage && !playerCollide && gameLocal.time > nextSelfCollisionTime ) {
				float underneathNess = normal * GetPhysics()->GetAxis()[ 2 ];
				if ( other->fl.takedamage || underneathNess > collideDotLimit ) {
					if ( IsCareening() ) {
						damage *= CareeningCollideScale();
					}
					Etqw_ApplyDamage( this, this, this, -v, collideDamage, damage * collisionScale, &collision );
				}
			}
		}
	}

	HandleCollision( collision, length );
	return false;
}

void etqwVehicle::CollideFatal( idEntity *other ) {
	if ( !other->fl.takedamage || other->health <= 0 ) {
		return;
	}
	idPlayer *driver = GetDriver();
	idVec3 dir = GetPhysics()->GetOrigin() - other->GetPhysics()->GetOrigin();
	dir.Normalize();
	int oldHealth = other->health;
	Etqw_ApplyFatalDamage( other, this, driver != NULL ? static_cast< idEntity * >( driver ) : this, dir, collideFatalDamage );
	if ( driver != NULL && oldHealth > 0 && other->health <= 0 && other->IsType( idPlayer::Type ) && Etqw_EntityAllegiance( driver, other ) == 2 ) {
		Etqw_IncreaseStat( "total_roadkills", driver->entityNumber, 1.0f );
	}
}

bool etqwVehicle::IsSquisher( void ) const {
	const char *control = spawnArgs.GetString( "vehicle_control" );
	return !idStr::Icmp( control, "titan" ) || !idStr::Icmp( control, "mcp" ) || !idStr::Icmp( control, "walker" );
}

int etqwVehicle::GetPlayerExitTime( const idEntity *player ) const {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return 0;
	}
	return playerExitTimes[ player->entityNumber ];
}

void etqwVehicle::HandleCollision( const trace_t &collision, float velocity ) {
	etqwScript::idScriptObject *object = GetEtqwScriptObject();
	if ( object == NULL ) {
		return;
	}
	const etqwScript::sdProgram::sdFunction *onCollision = object->GetFunction( "OnCollision" );
	const etqwScript::sdProgram::sdFunction *onScrape = object->GetFunction( "OnCollisionSideScrape" );
	if ( onCollision == NULL && onScrape == NULL ) {
		return;
	}
	int body = Max( 0, physicsObj.GetLastCollisionBody() );
	const idMat3 &axis = physicsObj.GetAxis();
	idVec3 bodyOrigin = physicsObj.GetOrigin() + physicsObj.GetBodyOffset( body ) * axis;
	idVec3 localPoint = ( collision.c.point - bodyOrigin ) * axis.Transpose();
	idVec3 localNormal = collision.c.normal * axis.Transpose();
	float dot = localNormal.x;
	idVec3 bodySize = ( physicsObj.GetBounds( body )[ 1 ] - physicsObj.GetBounds( body )[ 0 ] );

	bool scrape = false;
	bool front = localPoint.x > 0.0f;
	if ( front ) {
		scrape = idMath::Fabs( dot ) < 0.15f && localPoint.x > 0.5f * bodySize.x - 2.0f;
	} else {
		scrape = idMath::Fabs( dot ) < 0.15f && localPoint.x < -0.5f * bodySize.x + 2.0f;
	}

	idVec3 mins;
	idVec3 maxs;
	if ( scrape ) {
		mins.y = maxs.y = ( localPoint.y > 0.0f ? 1.0f : -1.0f ) * 0.5f * bodySize.y;
		float fraction = idMath::Fabs( dot ) > 0.06f ? ( idMath::Fabs( dot ) - 0.06f ) / 0.09f : 0.0f;
		if ( front ) {
			mins.x = fraction * 0.4375f * bodySize.x;
			maxs.x = 0.5f * bodySize.x;
		} else {
			mins.x = -0.5f * bodySize.x;
			maxs.x = -fraction * 0.4375f * bodySize.x;
		}
		mins.z = -0.5f * bodySize.z;
		maxs.z = 0.5f * bodySize.z;
	} else {
		mins.x = maxs.x = localPoint.x;
		mins.y = maxs.y = localPoint.y;
		if ( localPoint.x > 0.5f * bodySize.x - 2.0f || localPoint.x < -0.5f * bodySize.x + 2.0f || localPoint.y > 0.5f * bodySize.y - 2.0f || localPoint.x < -0.5f * bodySize.y + 2.0f ) {
			mins.z = -0.5f * bodySize.z;
			maxs.z = 0.5f * bodySize.z;
		} else {
			mins.z = maxs.z = localPoint.z;
		}
	}
	mins = mins * axis + bodyOrigin;
	maxs = maxs * axis + bodyOrigin;

	etqwScript::idScriptObject *loggedTrace = Etqw_RegisterLoggedTrace( collision );
	if ( onCollision != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( loggedTrace );
		helper.Push( velocity );
		helper.Push( mins );
		helper.Push( maxs );
		object->CallNonBlockingScriptEvent( onCollision, helper );
	}
	if ( scrape && onScrape != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( loggedTrace );
		helper.Push( velocity );
		helper.Push( mins );
		helper.Push( maxs );
		object->CallNonBlockingScriptEvent( onScrape, helper );
	}
	Etqw_FreeLoggedTrace( loggedTrace );
}

ETQW_OBJECT_EVENT( etqwVehicle, updateEngine ) {
	self->UpdateEngine( etqwScript::EventArgBool( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwVehicle, setDamageDealtScale ) {
	self->SetDamageDealtScale( etqwScript::EventArgFloat( args, 0 ) );
}

void etqwVehicle::UpdateSoundControl( void ) {
	if ( soundControl == NULL ) {
		return;
	}
	const char *surfaceType = GetGroundSurfaceType();
	if ( soundSurfaceType.Cmp( surfaceType ) ) {
		soundSurfaceType = surfaceType;
		soundControl->OnSurfaceTypeChanged( surfaceType );
	}
	if ( IsEMPed() != soundEMPed ) {
		soundEMPed = IsEMPed();
		soundControl->OnEMPStateChanged();
	}
	if ( IsWeaponEMPed() != soundWeaponEMPed ) {
		soundWeaponEMPed = IsWeaponEMPed();
		soundControl->OnWeaponEMPStateChanged();
	}
	soundControl->Update();
}

void etqwVehicle::UpdateInteriorSound( void ) {
	int listenerId = entityNumber + 1;
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( player != NULL ) {
		const etqwVehicleView *view = NULL;
		if ( player == driver.GetEntity() ) {
			view = CurrentDriverView();
		} else {
			int index = GetPlayerPosition( player );
			if ( index > 0 && seats[ index ].views.Num() ) {
				view = seats[ index ].views[ seats[ index ].viewIndex ];
			}
		}
		if ( view != NULL && view->GetParms().isInterior ) {
			listenerId = player->entityNumber + 1;
		}
	}
	if ( refSound.listenerId != listenerId ) {
		refSound.listenerId = listenerId;
		UpdateSound();
	}
}

void etqwVehicle::GetSoundInput( float &forward, float &right ) const {
	forward = 0.0f;
	right = 0.0f;
	idPlayer *player = driver.GetEntity();
	if ( player == NULL ) {
		return;
	}
	forward = player->usercmd.forwardmove / 127.0f;
	right = player->usercmd.rightmove / 127.0f;
}

const char *etqwVehicle::GetGroundSurfaceType( void ) const {
	for ( int i = 0; i < wheels.Num(); i++ ) {
		if ( wheels[ i ]->NoPhysics() || wheels[ i ]->IsHidden() || !wheels[ i ]->IsGrounded() ) {
			continue;
		}
		return collisionModelManager->GetSurfaceType( wheels[ i ]->GetGroundTrace().c );
	}
	for ( int i = 0; i < tracks.Num(); i++ ) {
		for ( int j = 0; j < tracks[ i ].wheels.Num(); j++ ) {
			if ( tracks[ i ].wheels[ j ]->IsGrounded() ) {
				return collisionModelManager->GetSurfaceType( tracks[ i ].wheels[ j ]->GetGroundTrace().c );
			}
		}
	}
	return "";
}

void etqwVehicle::Damage( idEntity *inflictor, idEntity *attacker, const idVec3 &dir, const char *damageDefName, const float damageScale, const int location ) {
	if ( !fl.takedamage ) {
		return;
	}
	const idDict *def = gameLocal.FindEntityDefDict( damageDefName, false );
	if ( def == NULL ) {
		gameLocal.Warning( "Unknown damageDef '%s'", damageDefName );
		return;
	}
	float amount = def->GetFloat( "damage" ) * damageScale * ( 1.0f - armor );
	if ( amount < idMath::FLT_EPSILON ) {
		return;
	}
	Etqw_ApplyDamageAmount( this, inflictor, attacker, dir, amount, location );
}

void etqwVehicle::LinkCombat( void ) {
	if ( modelDefHandle == -1 || IsHidden() ) {
		return;
	}
	if ( !combatModel ) {
		combatModel = new idClipModel( modelDefHandle );
	}
	combatModel->Link( gameLocal.clip, this, 0, renderEntity.origin, renderEntity.axis, modelDefHandle );
}

int etqwVehicle::EvaluateOwnerContacts( contactInfo_t *list, contactInfoExt_t *extList, int max ) {
	int num = 0;
	for ( int i = 0; i < wheels.Num() && num < max; i++ ) {
		num += wheels[i]->EvaluateContacts( list + num, extList + num, max - num );
	}
	for ( int i = 0; i < tracks.Num(); i++ ) {
		for ( int j = 0; j < tracks[i].wheels.Num() && num < max; j++ ) {
			num += tracks[i].wheels[j]->EvaluateContacts( list + num, extList + num, max - num );
		}
	}
	if ( motor != NULL && num < max ) {
		num += motor->EvaluateContacts( list + num, extList + num, max - num );
	}
	return num;
}

void etqwVehicle::Use( idPlayer *player ) {
	if ( GetPlayerPosition( player ) >= 0 ) {
		Exit( player, false );
		return;
	}
	if ( locked || decaying || player->health <= 0 ) {
		return;
	}
	if ( driver.GetEntity() ) {
		for ( int i = 1; i < seats.Num(); i++ ) {
			if ( GetPositionPlayer( i ) == NULL ) {
				EnterSeat( player, i );
				return;
			}
		}
		return;
	}
	etqwScript::idScriptObject *object = GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction *onUsed = object != NULL ? object->GetFunction( "OnUsed" ) : NULL;
	if ( onUsed != NULL && player->GetEtqwScriptObject() != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( player->GetEtqwScriptObject() );
		object->CallNonBlockingScriptEvent( onUsed, helper );
		return;
	}
	Enter( player );
}

bool etqwVehicle::EnterFromScript( idPlayer *player ) {
	if ( locked || decaying || GetPlayerPosition( player ) >= 0 ) {
		return false;
	}
	if ( driver.GetEntity() ) {
		for ( int i = 1; i < seats.Num(); i++ ) {
			if ( GetPositionPlayer( i ) == NULL ) {
				return EnterSeat( player, i );
			}
		}
		return false;
	}
	return Enter( player );
}

bool etqwVehicle::Enter( idPlayer *player ) {
	if ( !hasPhysics || player->health <= 0 ) {
		return false;
	}
	driver = player;
	team = player->spawnArgs.GetString( "etqw_team" );

	idVec3 origin;
	idMat3 axis;
	if ( attachJoint != INVALID_JOINT ) {
		GetJointWorldTransform( attachJoint, gameLocal.time, origin, axis );
	} else {
		origin = GetPhysics()->GetOrigin();
	}
	player->GetPhysics()->SetOrigin( origin );
	player->GetPhysics()->SetLinearVelocity( vec3_origin );
	if ( attachJoint != INVALID_JOINT ) {
		player->BindToJoint( this, attachJoint, false );
	} else {
		player->Bind( this, false );
	}
	player->GetPhysics()->DisableClip();
	player->ProcessEvent( &EV_Player_DisableWeapon );
	showRider = false;
	riderAnim.Clear();
	riderState = -1;
	if ( vehicleScript->positions.Num() ) {
		showRider = vehicleScript->positions[0].data.GetBool( "show_player" );
		riderAnim = vehicleScript->positions[0].data.GetString( "player_anim", "VehicleDefault" );
	}
	if ( showRider ) {
		player->Show();
		if ( player->weapon.GetEntity() ) {
			player->weapon.GetEntity()->HideWorldModel();
		}
		UpdateRider();
	} else {
		player->Hide();
	}

	desiredDirection = GetPhysics()->GetAxis().ToAngles().yaw;

	driverViewIndex = RememberedCameraMode( player, 0, driverViews.Num() );
	driverView.viewAngles = player->viewAngles;
	driverView.eyeAxis.Identity();
	driverView.eyeOrigin = player->GetEyePosition();
	driverView.lastAxis = player->viewAngles.ToMat3();
	driverView.lastOrigin = player->GetEyePosition();
	driverPlayerAngles = player->viewAngles;
	if ( CurrentDriverView() ) {
		CurrentDriverView()->OnPlayerEntered( driverView );
	}
	UpdateDriverViewVisuals();

	if ( mover == NULL ) {
		physicsObj.SetComeToRest( false );
	}
	GetPhysics()->Activate();
	if ( seats.Num() ) {
		seats[0].player = player;
		SeatWeaponsChanged( 0 );
	}
	OnOccupantEntered( player, 0, swapFromPosition );
	if ( soundControl != NULL ) {
		soundControl->OnPlayerEntered( player, 0 );
	}
	if ( motor != NULL ) {
		motor->OnPlayerEntered( player );
	}
	return true;
}

bool etqwVehicle::FindExitPoint( idPlayer *player, idVec3 &point, idMat3 &exitAxis, jointHandle_t seatJoint ) {
	idClipModel *playerClip = player->GetPhysics()->GetClipModel();
	const idBounds &playerBounds = player->GetPhysics()->GetBounds();

	idPhysics *phys = GetPhysics();
	idVec3 attach = phys->GetOrigin();
	idMat3 unused;
	if ( seatJoint != INVALID_JOINT ) {
		GetJointWorldTransform( seatJoint, gameLocal.time, attach, unused );
	}
	idBounds localBounds = phys->GetBounds();
	idVec3 localAttach = ( attach - phys->GetOrigin() ) * phys->GetAxis().Transpose();
	localAttach.z = localBounds.GetCenter().z;
	idVec3 inside = phys->GetOrigin() + localAttach * phys->GetAxis();

	idList<idVec3> origins;
	idList<idMat3> axes;
	idList<float> dists;
	for ( int i = 0; i < vehicleScript->exitJoints.Num(); i++ ) {
		jointHandle_t joint = animator.GetJointHandle( vehicleScript->exitJoints[i] );
		if ( joint == INVALID_JOINT ) {
			continue;
		}
		idVec3 o;
		idMat3 a;
		GetJointWorldTransform( joint, gameLocal.time, o, a );
		float d = ( o - attach ).LengthSqr();
		int j;
		for ( j = 0; j < dists.Num() && dists[j] <= d; j++ ) {
		}
		origins.Insert( o, j );
		axes.Insert( a, j );
		dists.Insert( d, j );
	}

	float offset = ( playerBounds[1].x - playerBounds[0].x ) + 8.0f;
	for ( int pass = 0; pass < 2; pass++ ) {
		for ( int i = 0; i < origins.Num(); i++ ) {
			int numTries = pass == 0 ? 1 : 8;
			for ( int k = 0; k < numTries; k++ ) {
				idVec3 test = origins[i];
				if ( pass == 1 ) {
					float s, c;
					idMath::SinCos( k * idMath::TWO_PI / 8.0f, s, c );
					test += idVec3( c, s, 0.0f ) * offset;
				}
				if ( gameRenderWorld->PointInArea( test + idVec3( 0.0f, 0.0f, playerBounds[1].z * 0.5f ) ) < 0 ) {
					continue;
				}
				if ( gameLocal.clip.Contents( test, playerClip, mat3_identity, MASK_PLAYERSOLID, player ) ) {
					continue;
				}
				trace_t tr;
				idVec3 mid = test + idVec3( 0.0f, 0.0f, ( playerBounds[0].z + playerBounds[1].z ) * 0.5f );
				gameLocal.clip.TracePoint( tr, inside, mid, MASK_PLAYERSOLID, this );
				if ( tr.fraction < 1.0f && tr.c.entityNum != player->entityNumber ) {
					continue;
				}
				point = test;
				exitAxis = axes[i];
				return true;
			}
		}
	}
	return false;
}

bool etqwVehicle::Exit( idPlayer *player, bool force ) {
	int seat = GetPlayerPosition( player );
	idVec3 point;
	idMat3 exitAxis;
	bool found = FindExitPoint( player, point, exitAxis, seat > 0 ? seats[ seat ].attachJoint : attachJoint );
	if ( !found && !force ) {
		gameLocal.Printf( "can't exit the vehicle here\n" );
		return false;
	}

	player->Unbind();
	player->GetPhysics()->EnableClip();
	if ( found ) {
		player->GetPhysics()->SetOrigin( point );
		idAngles angles = exitAxis.ToAngles();
		angles.roll = 0.0f;
		angles.pitch = Max( angles.pitch, -10.0f );
		player->SetViewAngles( angles );
	}
	player->GetPhysics()->SetLinearVelocity( GetPhysics()->GetLinearVelocity() );
	player->Show();
	player->GetAnimator()->Clear( ANIMCHANNEL_TORSO, gameLocal.time, 200 );
	player->GetAnimator()->Clear( ANIMCHANNEL_LEGS, gameLocal.time, 200 );
	player->ProcessEvent( &EV_Player_EnableWeapon );
	LeaveSeat( seat );
	return true;
}

void etqwVehicle::CycleCamera( void ) {
	if ( driverViews.Num() < 2 ) {
		return;
	}
	driverViewIndex = ( driverViewIndex + 1 ) % driverViews.Num();
	driverViews[ driverViewIndex ]->OnPlayerSwitched( driverView, false );
	idPlayer *player = driver.GetEntity();
	if ( player && vehicleScript->positions.Num() && gameLocal.userInfo[ player->entityNumber ].GetBool( "ui_rememberCameraMode" ) ) {
		vehicleScript->positions[0].oldCameraMode[ player->entityNumber ] = driverViewIndex;
	}
	UpdateDriverViewVisuals();
}

int etqwVehicle::RememberedCameraMode( idPlayer *player, int position, int numViews ) const {
	if ( position >= vehicleScript->positions.Num() || !gameLocal.userInfo[ player->entityNumber ].GetBool( "ui_rememberCameraMode" ) ) {
		return 0;
	}
	int mode = vehicleScript->positions[ position ].oldCameraMode[ player->entityNumber ];
	if ( mode < 0 || mode >= numViews ) {
		return 0;
	}
	return mode;
}

void etqwVehicle::UpdateDriverViewVisuals( void ) {
	idPlayer *player = driver.GetEntity();
	etqwVehicleView *view = CurrentDriverView();
	bool hideCockpit = player != NULL && player == gameLocal.GetLocalPlayer() && !g_showVehicleCockpits.GetBool();
	if ( player && view && ( view->GetParms().hideVehicle || ( hideCockpit && !view->GetParms().thirdPerson ) ) ) {
		renderEntity.suppressSurfaceInViewID = player->entityNumber + 1;
	} else {
		renderEntity.suppressSurfaceInViewID = 0;
	}

	const idDict *cockpitDef = NULL;
	const char *cockpitScript = "";
	if ( player && view && view->GetParms().showCockpit && !hideCockpit && vehicleScript->positions.Num() ) {
		const char *cockpitName = vehicleScript->positions[0].data.GetString( "cockpit" );
		for ( int i = 0; i < vehicleScript->parts.Num(); i++ ) {
			const idDeclEtqwVehicleScript::part_t &part = vehicleScript->parts[i];
			if ( !part.type.Icmp( "cockpit" ) && !part.name.Icmp( cockpitName ) ) {
				cockpitDef = gameLocal.FindEntityDefDict( part.data.GetString( "def_cockpit" ), false );
				cockpitScript = part.data.GetString( "scriptobject" );
				break;
			}
		}
	}
	if ( !cockpitDef && cockpit.GetEntity() ) {
		HideCockpitSurfaces( &cockpit.GetEntity()->spawnArgs, false );
		cockpit.GetEntity()->PostEventMS( &EV_Remove, 0 );
		cockpit = NULL;
	} else if ( cockpitDef && !cockpit.GetEntity() ) {
		idDict args;
		args.Set( "classname", cockpitDef->GetString( "classname", "" ) );
		args.Copy( *cockpitDef );
		args.Set( "spawnclass", "etqwVehicleCockpit" );
		args.SetVector( "origin", GetPhysics()->GetOrigin() );
		idEntity *ent = NULL;
		if ( gameLocal.SpawnEntityDef( args, &ent ) && ent && ent->IsType( etqwVehicleCockpit::Type ) ) {
			etqwVehicleCockpit *c = static_cast<etqwVehicleCockpit *>( ent );
			c->Setup( this, player, cockpitScript );
			cockpit = c;
			HideCockpitSurfaces( &c->spawnArgs, true );
		} else if ( ent ) {
			ent->PostEventMS( &EV_Remove, 0 );
		}
	}
	UpdateVisuals();
}

void etqwVehicle::HideCockpitSurfaces( const idDict *cockpitDef, bool hide ) {
	if ( !renderEntity.hModel ) {
		return;
	}
	for ( int i = 0; i < 4; i++ ) {
		const char *surfaceName = cockpitDef->GetString( va( "surface_name%d", i ) );
		if ( !surfaceName[0] ) {
			continue;
		}
		int mesh = renderEntity.hModel->FindMesh( surfaceName );
		if ( mesh < 0 || mesh >= 32 * ETQW_HIDDEN_MESH_WORDS ) {
			continue;
		}
		if ( hide ) {
			renderEntity.etqwHiddenMeshes[ mesh >> 5 ] |= 1u << ( mesh & 31 );
		} else {
			renderEntity.etqwHiddenMeshes[ mesh >> 5 ] &= ~( 1u << ( mesh & 31 ) );
		}
	}
	UpdateVisuals();
}

void etqwVehicle::UpdateCockpit( void ) {
	if ( showCockpits != g_showVehicleCockpits.GetBool() ) {
		showCockpits = g_showVehicleCockpits.GetBool();
		UpdateDriverViewVisuals();
	}
	etqwVehicleCockpit *c = cockpit.GetEntity();
	if ( !c ) {
		return;
	}
	float vel = GetPhysics()->GetLinearVelocity() * GetPhysics()->GetAxis()[0];
	bool braking = false;
	if ( idMath::Fabs( vel ) > 10.0f && driverMove.x != 0.0f && ( driverMove.x < 0.0f ) != ( vel < 0.0f ) ) {
		braking = true;
	}
	idPlayer *player = driver.GetEntity();
	c->UpdateCockpit( driverMove, braking, player && ( player->usercmd.buttons & BUTTON_ATTACK ) );
}

bool etqwVehicle::GetDriverView( idVec3 &origin, idMat3 &axis, float fovX, float fovY ) {
	idPlayer *player = driver.GetEntity();
	etqwVehicleView *view = CurrentDriverView();
	if ( !player || !view ) {
		return false;
	}
	idAngles delta = ( player->viewAngles - driverPlayerAngles ).Normalize180();
	idAngles oldAngles = driverView.viewAngles;
	driverView.topHat = gameLocal.userInfo[ player->entityNumber ].GetBool( "ui_drivingCameraFreelook" ) != ( ( player->usercmd.flags & UCF_TOPHAT ) != 0 );
	driverView.viewAngles += delta;
	driverView.viewAngles.roll = 0.0f;
	view->ClampViewAngles( driverView, driverView.viewAngles, oldAngles );
	player->SetViewAngles( ang_zero );
	driverPlayerAngles = player->viewAngles;

	view->CalculateViewPos( driverView, origin, axis, fovX, fovY );
	driverView.lastOrigin = origin;
	driverView.lastAxis = axis;
	return true;
}

bool Etqw_PlayerUseVehicle( idPlayer *player ) {
	etqwScriptEntity *scriptProxy = Etqw_PlayerScriptProxy( player );
	if ( scriptProxy != NULL ) {
		scriptProxy->OnUsed( player, 0.0f );
		return true;
	}
	idEntity *master = player->GetBindMaster();
	if ( master && master->IsType( etqwVehicle::Type ) ) {
		static_cast<etqwVehicle *>( master )->Use( player );
		return true;
	}
	if ( Etqw_PlayerWeaponUsed( player ) ) {
		return true;
	}
	float useDistance;
	idEntity *useEntity = Etqw_PlayerCrosshairUseEntity( player, useDistance );
	if ( useEntity != NULL && useEntity->IsType( etqwScriptEntity::Type ) && static_cast<etqwScriptEntity *>( useEntity )->OnUsed( player, useDistance ) ) {
		return true;
	}
	if ( useEntity != NULL && useEntity->IsType( idPlayer::Type ) && Etqw_PlayerPushPlayer( player, static_cast<idPlayer *>( useEntity ), useDistance ) ) {
		return true;
	}
	static idClipModel *crosshairModel = NULL;
	if ( !crosshairModel ) {
		crosshairModel = new idClipModel( idTraceModel( idBounds( idVec3( -8.0f, -8.0f, -8.0f ), idVec3( 8.0f, 8.0f, 8.0f ) ) ) );
	}
	trace_t trace;
	idVec3 start = player->GetEyePosition();
	idVec3 end = start + player->viewAngles.ToForward() * 100.0f;
	gameLocal.clip.Translation( trace, start, end, crosshairModel, mat3_identity, MASK_SHOT_RENDERMODEL | CONTENTS_BODY | CONTENTS_VEHICLECLIP, player );
	if ( trace.fraction >= 1.0f ) {
		return false;
	}
	idEntity *ent = gameLocal.entities[ trace.c.entityNum ];
	if ( !ent || !ent->IsType( etqwVehicle::Type ) ) {
		return false;
	}
	static_cast<etqwVehicle *>( ent )->Use( player );
	return true;
}

bool Etqw_PlayerVehicleView( idPlayer *player, idVec3 &origin, idMat3 &axis, float fovX, float fovY, bool &thirdPerson ) {
	etqwScriptEntity *scriptProxy = Etqw_PlayerScriptProxy( player );
	float scriptFov;
	if ( scriptProxy != NULL && scriptProxy->GetPlayerView( player, origin, axis, scriptFov ) ) {
		thirdPerson = false;
		return true;
	}
	idEntity *master = player->GetBindMaster();
	if ( !master || !master->IsType( etqwVehicle::Type ) ) {
		return false;
	}
	etqwVehicle *vehicle = static_cast<etqwVehicle *>( master );
	if ( vehicle->GetDriver() != player ) {
		return vehicle->GetPassengerView( player, origin, axis, fovX, fovY, thirdPerson );
	}
	thirdPerson = vehicle->DriverViewIsThirdPerson();
	return vehicle->GetDriverView( origin, axis, fovX, fovY );
}

bool Etqw_PlayerRiderTransform( idPlayer *player, idVec3 &origin, idMat3 &axis ) {
	idEntity *master = player->GetBindMaster();
	if ( !master || !master->IsType( etqwVehicle::Type ) ) {
		return false;
	}
	return static_cast<etqwVehicle *>( master )->GetRiderTransform( player, origin, axis );
}

bool etqwVehicle::DriverViewIsThirdPerson( void ) const {
	etqwVehicleView *view = CurrentDriverView();
	if ( !view ) {
		return false;
	}
	return view->GetParms().thirdPerson || !idStr::Icmpn( view->GetParms().type, "smooth", 6 );
}

bool etqwVehicle::GetRiderTransform( idPlayer *player, idVec3 &origin, idMat3 &axis ) {
	int seat = GetPlayerPosition( player );
	if ( seat < 0 ) {
		return false;
	}
	jointHandle_t joint = seat > 0 ? seats[ seat ].attachJoint : attachJoint;
	idVec3 jointOrigin;
	idMat3 jointAxis;
	if ( joint != INVALID_JOINT ) {
		GetJointWorldTransform( joint, gameLocal.time, jointOrigin, jointAxis );
	} else {
		jointOrigin = renderEntity.origin;
		jointAxis = renderEntity.axis;
	}
	axis = jointAxis * player->GetPhysics()->GetAxis().Transpose();
	origin = ( jointOrigin - player->GetPhysics()->GetOrigin() ) * jointAxis.Transpose();
	return true;
}

void etqwVehicle::UpdateRider( void ) {
	idPlayer *player = driver.GetEntity();
	if ( !player || !showRider ) {
		return;
	}
	idAnimator *anim = player->GetAnimator();
	const float steering = spawnArgs.GetFloat( "steering_angle", "40" );
	idStr idle, left, right;
	int state = 0;
	if ( !riderAnim.Icmp( "VehicleHusky" ) ) {
		float steerScale = steering ? input.steerAngle / steering : 0.0f;
		float speed = physicsObj.GetLinearVelocity() * physicsObj.GetAxis()[0];
		bool fast = speed > 384.0f;
		state = steerScale <= -0.4f ? 1 : ( steerScale >= 0.4f ? 2 : 0 );
		state += fast ? 3 : 0;
		const char *base = fast ? "husky_rider_stand_" : "husky_rider_";
		idle = va( "%scentre_idle", base );
		left = va( "%sturn_left", base );
		right = va( "%sturn_right", base );
	} else if ( !riderAnim.Icmp( "VehicleBadgerDriver" ) ) {
		float steerScale = input.steerAngle / 10.0f;
		state = steerScale <= -0.4f ? 1 : ( steerScale >= 0.4f ? 2 : 0 );
		idle = "badger_driver";
		left = "badger_driver_turn_left";
		right = "badger_driver_turn_right";
	} else if ( !riderAnim.Icmp( "VehicleDefault" ) ) {
		idle = "cockpit";
		left = idle;
		right = idle;
	} else {
		idStr name = riderAnim.c_str() + ( !riderAnim.Icmpn( "Vehicle", 7 ) ? 7 : 0 );
		idStr snake;
		for ( int i = 0; i < name.Length(); i++ ) {
			if ( i > 0 && name[i] >= 'A' && name[i] <= 'Z' ) {
				snake += '_';
			}
			snake += (char)tolower( name[i] );
		}
		idle = snake;
		left = snake;
		right = snake;
	}
	if ( state == riderState ) {
		return;
	}
	riderState = state;
	const char *name = ( state % 3 ) == 1 ? left.c_str() : ( ( state % 3 ) == 2 ? right.c_str() : idle.c_str() );
	int a = anim->GetAnim( name );
	if ( !a ) {
		a = anim->GetAnim( idle );
	}
	if ( !a ) {
		return;
	}
	if ( ( state % 3 ) == 0 ) {
		anim->CycleAnim( ANIMCHANNEL_TORSO, a, gameLocal.time, 200 );
		anim->CycleAnim( ANIMCHANNEL_LEGS, a, gameLocal.time, 200 );
	} else {
		anim->PlayAnim( ANIMCHANNEL_TORSO, a, gameLocal.time, 200 );
		anim->PlayAnim( ANIMCHANNEL_LEGS, a, gameLocal.time, 200 );
	}
}

bool Etqw_PlayerVehicleCamera( idPlayer *player ) {
	idEntity *master = player->GetBindMaster();
	if ( !master || !master->IsType( etqwVehicle::Type ) ) {
		return false;
	}
	etqwVehicle *vehicle = static_cast<etqwVehicle *>( master );
	if ( vehicle->GetDriver() == player ) {
		vehicle->CycleCamera();
	} else {
		vehicle->CyclePassengerCamera( player );
	}
	return true;
}

bool Etqw_PlayerVehicleSensitivity( idPlayer *player, float &scaleX, float &scaleY ) {
	idEntity *master = player->GetBindMaster();
	if ( !master || !master->IsType( etqwVehicle::Type ) ) {
		return false;
	}
	etqwVehicle *vehicle = static_cast<etqwVehicle *>( master );
	const etqwViewParms_t *view = vehicle->GetPositionViewParms( vehicle->GetPlayerPosition( player ) );
	if ( view == NULL ) {
		return false;
	}
	bool changed = false;
	idCVar *cvar = view->sensitivityPitch.Length() ? cvarSystem->Find( view->sensitivityPitch ) : NULL;
	if ( cvar != NULL ) {
		scaleY = cvar->GetFloat();
		changed = true;
	}
	cvar = view->sensitivityYaw.Length() ? cvarSystem->Find( view->sensitivityYaw ) : NULL;
	if ( cvar != NULL ) {
		scaleX = cvar->GetFloat();
		changed = true;
	}
	cvar = view->sensitivityPitchScale.Length() ? cvarSystem->Find( view->sensitivityPitchScale ) : NULL;
	if ( cvar != NULL ) {
		scaleY *= cvar->GetFloat();
		changed = true;
	}
	cvar = view->sensitivityYawScale.Length() ? cvarSystem->Find( view->sensitivityYawScale ) : NULL;
	if ( cvar != NULL ) {
		scaleX *= cvar->GetFloat();
		changed = true;
	}
	return changed;
}

ETQW_OBJECT_EVENT( idEntity, getDriver ) {
	etqwScript::sdProgram::ReturnEntity( NULL );
}

ETQW_OBJECT_EVENT( etqwVehicle, getDriver ) {
	etqwScript::sdProgram::ReturnEntity( self->GetDriver() );
}

ETQW_OBJECT_EVENT( etqwVehicle, getNumOccupiedPositions ) {
	etqwScript::sdProgram::ReturnInteger( self->GetDriver() != NULL ? 1 : 0 );
}

void etqwVehicle::OnPain( int damage, const idVec3 &dir, bool noDirection ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( player != NULL && player->GetBindMaster() == this ) {
		Etqw_PlayerDamageFeedback( player, static_cast< float >( damage ), dir, noDirection );
	}
}

ETQW_OBJECT_EVENT( etqwVehicle, kickPlayer ) {
	if ( gameLocal.isClient ) {
		return;
	}
	int index = etqwScript::EventArgInt( args, 0 );
	bool kill = ( etqwScript::EventArgInt( args, 1 ) & 1 ) != 0;
	if ( index < 0 ) {
		self->EjectAll( kill );
		return;
	}
	idPlayer* player = self->GetPositionPlayer( index );
	if ( player == NULL ) {
		return;
	}
	self->ExitPlayer( player, true );
	if ( kill && player->health > 0 ) {
		player->Damage( self, self, vec3_origin, "damage_suicide", 1.0f, INVALID_JOINT );
	}
}

void etqwVehicle::KickDriver( void ) {
	idPlayer* player = GetDriver();
	if ( player != NULL ) {
		Exit( player, true );
	}
}

ETQW_OBJECT_EVENT( etqwVehicle, disableModel ) {
	if ( etqwScript::EventArgBool( args, 0 ) ) {
		self->Hide();
	} else {
		self->Show();
	}
}

ETQW_OBJECT_EVENT( etqwVehicle, destructionTime ) {
	etqwScript::sdProgram::ReturnFloat( 0.0f );
}

bool etqwVehicle::HasGroundContacts( void ) const {
	for ( int i = 0; i < wheels.Num(); i++ ) {
		if ( wheels[ i ]->IsGrounded() ) {
			return true;
		}
	}
	if ( mover != NULL ) {
		return mover->OnGround();
	}
	return physicsObj.HasGroundContacts();
}

ETQW_OBJECT_EVENT( etqwVehicle, hasGroundContacts ) {
	etqwScript::sdProgram::ReturnBoolean( self->HasGroundContacts() );
}

ETQW_OBJECT_EVENT( etqwVehicle, isEMPed ) {
	etqwScript::sdProgram::ReturnBoolean( self->IsEMPed() );
}

ETQW_OBJECT_EVENT( etqwVehicle, getRemainingEMP ) {
	etqwScript::sdProgram::ReturnFloat( gameLocal.time > self->empEndTime ? 0.0f : MS2SEC( self->empEndTime - gameLocal.time ) );
}

ETQW_OBJECT_EVENT( etqwVehicle, applyEMPDamage ) {
	int newTime = gameLocal.time + SEC2MS( etqwScript::EventArgFloat( args, 0 ) );
	int newWeaponTime = gameLocal.time + SEC2MS( etqwScript::EventArgFloat( args, 1 ) );
	if ( newTime > self->empEndTime || newWeaponTime > self->weaponEmpEndTime ) {
		self->empEndTime = newTime;
		self->weaponEmpEndTime = newWeaponTime;
		self->ResetDecayTime();
		etqwScript::sdProgram::ReturnBoolean( true );
	} else {
		etqwScript::sdProgram::ReturnBoolean( false );
	}
}

ETQW_OBJECT_EVENT( etqwVehicle, setArmor ) {
	self->armor = idMath::ClampFloat( 0.0f, 1.0f, etqwScript::EventArgFloat( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwVehicle, getArmor ) {
	etqwScript::sdProgram::ReturnFloat( self->armor );
}

ETQW_OBJECT_EVENT( etqwVehicle, getSteerAngle ) {
	etqwScript::sdProgram::ReturnFloat( self->steerVisualAngle );
}

ETQW_OBJECT_EVENT( etqwVehicle, setLockAlarmActive ) {
}

bool etqwVehicle::HasDetachedParts( void ) const {
	for ( int i = 0; i < partStates.Num(); i++ ) {
		if ( partStates[ i ].isPart && partStates[ i ].hidden ) {
			return true;
		}
	}
	return false;
}

ETQW_OBJECT_EVENT( etqwVehicle, hasHiddenParts ) {
	etqwScript::sdProgram::ReturnBoolean( self->HasDetachedParts() );
}

ETQW_OBJECT_EVENT( etqwVehicle, clearLastAttacker ) {
}

int etqwVehicle::Repair( int repair ) {
	if ( GetPhysics()->GetAxis()[ 2 ].z < idMath::Cos( DEG2RAD( 60.0f ) ) ) {
		return -1;
	}
	int maxHealth = spawnArgs.GetInt( "maxHealth", spawnArgs.GetString( "health", "1" ) );
	int selfRepair = Min( repair, Max( 0, maxHealth - health ) );
	health += selfRepair;
	lastRepairedPart = -1;
	int count = 0;
	for ( int i = 0; i < partOrder.Num(); i++ ) {
		vehiclePart_t &part = partStates[ partOrder[ i ] ];
		if ( part.health >= part.maxHealth ) {
			continue;
		}
		count = Min( repair, part.maxHealth - part.health );
		part.health += count;
		if ( part.hidden ) {
			ReattachPart( partOrder[ i ] );
		}
		lastRepairedPart = partOrder[ i ];
		break;
	}
	return selfRepair + count;
}

bool etqwVehicle::GetLastRepairOrigin( idVec3 &origin ) {
	if ( lastRepairedPart < 0 || lastRepairedPart >= partStates.Num() ) {
		return false;
	}
	idMat3 axis;
	GetPartTransform( lastRepairedPart, origin, axis );
	return true;
}

ETQW_OBJECT_EVENT( etqwVehicle, repair ) {
	etqwScript::sdProgram::ReturnInteger( self->Repair( etqwScript::EventArgInt( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwVehicle, getLastRepairOrigin ) {
	idVec3 origin;
	if ( !self->GetLastRepairOrigin( origin ) ) {
		origin = self->GetPhysics()->GetAbsBounds().GetCenter();
	}
	etqwScript::sdProgram::ReturnVector( origin );
}

ETQW_OBJECT_EVENT( etqwVehicle, banPlayer ) {
	idEntity *ent = etqwScript::EventArgEntity( args, 0 );
	if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
		gameLocal.Warning( "sdTransport::Event_BanPlayer Entity is not a Player" );
		return;
	}
	if ( ent->entityNumber < MAX_CLIENTS ) {
		self->bannedUntil[ ent->entityNumber ] = gameLocal.time + SEC2MS( etqwScript::EventArgFloat( args, 1 ) );
	}
}

ETQW_OBJECT_EVENT( etqwVehicle, isPlayerBanned ) {
	idEntity *ent = etqwScript::EventArgEntity( args, 0 );
	if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
		gameLocal.Warning( "sdTransport::Event_IsPlayerBanned Entity is not a Player" );
		etqwScript::sdProgram::ReturnBoolean( true );
		return;
	}
	etqwScript::sdProgram::ReturnBoolean( ent->entityNumber < MAX_CLIENTS && gameLocal.time < self->bannedUntil[ ent->entityNumber ] );
}

ETQW_OBJECT_EVENT( etqwVehicle, inputSetPlayer ) {
}

ETQW_OBJECT_EVENT( etqwVehicle, inputGetCollective ) {
	etqwScript::sdProgram::ReturnFloat( self->GetMotor() != NULL ? self->GetMotor()->GetCollective() : 0.0f );
}

ETQW_OBJECT_EVENT( etqwVehicle, inSiegeMode ) {
	etqwScript::sdProgram::ReturnBoolean( self->GetMover() != NULL && self->GetMover()->InSiegeMode() );
}

ETQW_OBJECT_EVENT( etqwVehicle, getChargeFraction ) {
	etqwScript::sdProgram::ReturnFloat( self->GetMover() != NULL ? self->GetMover()->GetChargeFraction() : 0.0f );
}

ETQW_OBJECT_EVENT( etqwVehicle, groundPound ) {
	if ( self->GetMover() != NULL ) {
		self->GetMover()->GroundPound( etqwScript::EventArgFloat( args, 0 ), etqwScript::EventArgFloat( args, 1 ), etqwScript::EventArgFloat( args, 2 ) );
	}
}

void etqwVehicle::SetupLights( void ) {
	lights.Clear();
	lastBrakeTime = 0;
	if ( vehicleScript == NULL ) {
		return;
	}
	for ( int i = 0; i < vehicleScript->parts.Num(); i++ ) {
		if ( vehicleScript->parts[ i ].type.Icmp( "lightDef" ) ) {
			continue;
		}
		const idDict &info = vehicleScript->parts[ i ].data;
		vehicleLight_t &light = lights.Alloc();
		memset( &light.renderLight, 0, sizeof( light.renderLight ) );
		light.renderLight.shaderParms[ SHADERPARM_TIMESCALE ] = 1.0f;
		light.renderLight.shaderParms[ SHADERPARM_TIMEOFFSET ] = -MS2SEC( gameLocal.time );
		light.renderLight.axis.Identity();
		light.renderLight.pointLight = info.GetBool( "pointLight" );
		light.renderLight.shader = declManager->FindMaterial( info.GetString( "shader", "lights/squarelight1" ), false );
		idVec3 color = info.GetVector( "color", "1 1 1" );
		light.renderLight.shaderParms[ SHADERPARM_RED ] = color.x;
		light.renderLight.shaderParms[ SHADERPARM_GREEN ] = color.y;
		light.renderLight.shaderParms[ SHADERPARM_BLUE ] = color.z;
		light.renderLight.lightRadius = info.GetVector( "radius", "300 300 300" );
		light.renderLight.target = info.GetVector( "target", "1280 0 0" );
		light.renderLight.up = info.GetVector( "up", "0 960 0" );
		light.renderLight.right = info.GetVector( "right", "0 0 -640" );
		light.renderLight.start = info.GetVector( "start", "0 0 0" );
		light.renderLight.end = info.GetVector( "end", info.GetString( "target", "1280 0 0" ) );
		light.group = info.GetInt( "group", "-1" );
		light.joint = animator.GetJointHandle( info.GetString( "joint" ) );
		const char *type = info.GetString( "lightType" );
		light.brake = !idStr::Icmp( type, "brake" );
		light.standard = !idStr::Icmp( type, "standard" );
		light.offset = info.GetVector( "offset", "0 0 0" );
		light.handle = -1;
		light.enabled = false;
		light.on = false;
	}
}

void etqwVehicle::SetLightsEnabled( int group, bool enabled ) {
	for ( int i = 0; i < lights.Num(); i++ ) {
		if ( group == -1 || lights[ i ].group == group ) {
			lights[ i ].enabled = enabled;
		}
	}
}

void etqwVehicle::UpdateLights( void ) {
	const idDeclEtqwAtmosphere *atmosphere = etqwAtmosphere::CurrentDecl();
	bool night = atmosphere != NULL && atmosphere->isNight;
	for ( int i = 0; i < lights.Num(); i++ ) {
		vehicleLight_t &light = lights[ i ];
		if ( light.enabled && !IsHidden() ) {
			if ( light.brake ) {
				light.on = input.braking;
				if ( light.on ) {
					lastBrakeTime = gameLocal.time;
					renderEntity.shaderParms[ 6 ] = 1.0f;
				} else {
					int postBrake = gameLocal.time - lastBrakeTime;
					renderEntity.shaderParms[ 6 ] = postBrake < 150 ? ( 150 - postBrake ) / 150.0f : 0.0f;
				}
				light.renderLight.shaderParms[ 6 ] = renderEntity.shaderParms[ 6 ];
			}
			if ( light.standard ) {
				if ( !light.on || !light.brake ) {
					light.on = night;
				}
				renderEntity.shaderParms[ 5 ] = night ? 1.0f : 0.0f;
				light.renderLight.shaderParms[ 5 ] = renderEntity.shaderParms[ 5 ];
			}
		} else {
			light.on = false;
			if ( light.brake ) {
				renderEntity.shaderParms[ 6 ] = 0.0f;
			}
			if ( light.standard ) {
				renderEntity.shaderParms[ 5 ] = 0.0f;
			}
		}
		if ( !light.on ) {
			if ( light.handle != -1 ) {
				gameRenderWorld->FreeLightDef( light.handle );
				light.handle = -1;
			}
			continue;
		}
		idVec3 origin;
		idMat3 axis;
		if ( light.joint != INVALID_JOINT ) {
			GetJointWorldTransform( light.joint, gameLocal.time, origin, axis );
		} else {
			origin = renderEntity.origin;
			axis = renderEntity.axis;
		}
		light.renderLight.origin = origin + light.offset * axis;
		light.renderLight.axis = axis;
		if ( light.handle == -1 ) {
			light.handle = gameRenderWorld->AddLightDef( &light.renderLight );
		} else {
			gameRenderWorld->UpdateLightDef( light.handle, &light.renderLight );
		}
	}
}

void etqwVehicle::PresentInterpolated( const idVec3 &origin, const idMat3 &axis ) {
	idEntity::PresentInterpolated( origin, axis );
	const idMat3 toInterpolated = renderEntity.axis.Transpose() * axis;
	for ( int i = 0; i < lights.Num(); i++ ) {
		const vehicleLight_t &light = lights[ i ];
		if ( light.handle == -1 ) {
			continue;
		}
		renderLight_t interpolated = light.renderLight;
		interpolated.origin = origin + ( light.renderLight.origin - renderEntity.origin ) * toInterpolated;
		interpolated.axis = light.renderLight.axis * toInterpolated;
		gameRenderWorld->UpdateLightDef( light.handle, &interpolated );
	}
}

ETQW_OBJECT_EVENT( etqwVehicle, setLightsEnabled ) {
	self->SetLightsEnabled( etqwScript::EventArgInt( args, 0 ), etqwScript::EventArgBool( args, 1 ) );
}

struct etqwClientDebris_t {
	idEntityPtr< idDebris >	debris;
	int						removeTime;
};

static idList< etqwClientDebris_t >	clientDebris;

void Etqw_ClientDebrisThink( void ) {
	for ( int i = clientDebris.Num() - 1; i >= 0; i-- ) {
		idDebris *debris = clientDebris[ i ].debris.GetEntity();
		if ( debris != NULL && gameLocal.time < clientDebris[ i ].removeTime ) {
			debris->Think();
			continue;
		}
		delete debris;
		clientDebris.RemoveIndex( i );
	}
}

void etqwVehicle::SpawnPartDebris( const idDict &part, bool decay ) {
	const idDeclEntityDef *def = gameLocal.FindEntityDef( part.GetString( "def_brokenPart" ), false );
	if ( def == NULL || !def->dict.GetString( "model" )[ 0 ] ) {
		return;
	}
	idVec3 origin;
	idMat3 axis;
	jointHandle_t joint = animator.GetJointHandle( part.GetString( "joint" ) );
	if ( joint != INVALID_JOINT ) {
		GetJointWorldTransform( joint, gameLocal.time, origin, axis );
	} else {
		origin = renderEntity.origin;
		axis = renderEntity.axis;
	}
	idVec3 velocity = GetPhysics()->GetLinearVelocity();
	if ( decay ) {
		idVec3 velMax = def->dict.GetVector( "decay_velocity_max", "300 0 0" );
		velocity += axis[ 0 ] * ( velMax.x * gameLocal.random.CRandomFloat() ) + axis[ 1 ] * ( velMax.y * gameLocal.random.CRandomFloat() ) + axis[ 2 ] * ( velMax.z * gameLocal.random.RandomFloat() );
	} else {
		float flipPower = part.GetFloat( "flip_power" );
		if ( flipPower != 0.0f ) {
			velocity.z += flipPower * 10.0f * ( 0.75f + 0.25f * gameLocal.random.RandomFloat() );
		}
	}
	idDict args;
	args.Set( "classname", def->GetName() );
	args.Set( "spawnclass", "idDebris" );
	args.Set( "model", def->dict.GetString( "model" ) );
	args.SetFloat( "fuse", def->dict.GetFloat( "lifetime", "10" ) );
	args.SetFloat( "bounce", def->dict.GetFloat( "bouncyness", "0.25" ) );
	args.SetFloat( "contact_friction", def->dict.GetFloat( "friction", "0.5" ) );
	args.SetFloat( "linear_friction", 0.5f );
	args.SetFloat( "angular_friction", 0.5f );
	args.SetFloat( "mass", 200.0f );
	args.SetFloat( "gravity", 1066.0f );
	args.Set( "snd_bounce", def->dict.GetString( "snd_bounce" ) );
	idVec3 local( velocity * axis[ 0 ], velocity * axis[ 1 ], velocity * axis[ 2 ] );
	args.SetVector( "velocity", local );
	idVec3 angularMax = def->dict.GetVector( "explosion_angular_velocity_max", "2 4 10" );
	idAngles angular( angularMax.x * gameLocal.random.CRandomFloat() * 30.0f, angularMax.y * gameLocal.random.CRandomFloat() * 30.0f, angularMax.z * gameLocal.random.CRandomFloat() * 30.0f );
	args.SetAngles( "angular_velocity", angular );
	if ( gameLocal.isClient ) {
		int entityNum = ENTITYNUM_MAX_NORMAL - 1;
		while ( entityNum > MAX_CLIENTS && gameLocal.entities[ entityNum ] != NULL ) {
			entityNum--;
		}
		args.SetInt( "spawn_entnum", entityNum );
	}
	idEntity *ent = NULL;
	if ( !gameLocal.SpawnEntityDef( args, &ent ) || ent == NULL || !ent->IsType( idDebris::Type ) ) {
		return;
	}
	idDebris *debris = static_cast< idDebris * >( ent );
	if ( gameLocal.isClient ) {
		etqwClientDebris_t &entry = clientDebris.Alloc();
		entry.debris = debris;
		entry.removeTime = gameLocal.time + SEC2MS( args.GetFloat( "fuse" ) );
	}
	debris->Create( this, origin, axis );
	debris->Launch();
	const idDeclSkin *skin = Etqw_ClimateSkin( def->dict.GetString( "climate_skin_key" ) );
	if ( skin != NULL ) {
		debris->SetSkin( skin );
	}
	const char *fx = def->dict.GetString( decay ? "fx_decay" : "fx_explode" );
	if ( fx[ 0 ] ) {
		gameLocal.PlayEffect( fx, debris->GetPhysics()->GetOrigin(), debris->GetPhysics()->GetAxis() );
	}
}

void etqwVehicle::SetupParts( void ) {
	static const char *partTypes[] = { "part", "simplePart", "scriptedPart", "rotor", "wheel", "hover", "pseudoHover", "vtol", "antigrav", "dragPlane", "rudder", "hurtZone", "antiroll", "antipitch", NULL };
	partStates.Clear();
	partOrder.Clear();
	if ( vehicleScript == NULL ) {
		return;
	}
	int numJoints = 0;
	idJointMat *joints = NULL;
	animator.GetJoints( &numJoints, &joints );
	int wheelIndex = 0;
	partStates.SetNum( vehicleScript->parts.Num() );
	netPartHidden.SetNum( vehicleScript->parts.Num() );
	netPartApplied.SetNum( vehicleScript->parts.Num() );
	netPartsSynced = false;
	for ( int i = 0; i < vehicleScript->parts.Num(); i++ ) {
		const idDeclEtqwVehicleScript::part_t &decl = vehicleScript->parts[ i ];
		vehiclePart_t &part = partStates[ i ];
		part.isPart = false;
		for ( int j = 0; partTypes[ j ] != NULL; j++ ) {
			if ( !decl.type.Icmp( partTypes[ j ] ) ) {
				part.isPart = true;
			}
		}
		part.isWheel = !decl.type.Icmp( "wheel" );
		part.hidden = false;
		netPartHidden[ i ] = false;
		netPartApplied[ i ] = false;
		part.noAutoHide = decl.data.GetBool( "noAutoHide" );
		part.maxHealth = part.health = decl.data.GetInt( "health" );
		part.damageScale = decl.data.GetFloat( "damageScale", "1" );
		part.joint = animator.GetJointHandle( decl.data.GetString( "joint" ) );
		part.oldContents = 0;
		part.oldClipMask = 0;
		part.wheel = NULL;
		part.scripted = NULL;
		if ( part.isWheel && wheelIndex < wheels.Num() ) {
			part.wheel = wheels[ wheelIndex ];
			wheelIndex++;
		}
		part.bounds.Clear();
		if ( part.joint != INVALID_JOINT && renderEntity.hModel != NULL ) {
			idVec3 jointOrigin;
			idMat3 jointAxis;
			animator.GetJointTransform( part.joint, gameLocal.time, jointOrigin, jointAxis );
			const idKeyValue *kv = NULL;
			while ( ( kv = decl.data.MatchPrefix( "surface", kv ) ) != NULL ) {
				int mesh = renderEntity.hModel->FindMesh( kv->GetValue() );
				if ( mesh < 0 ) {
					gameLocal.Warning( "sdVehiclePart::AddSurface Invalid Surface '%s'", kv->GetValue().c_str() );
					continue;
				}
				part.bounds.AddBounds( renderEntity.hModel->MeshBounds( mesh, joints, jointOrigin, jointAxis ) );
			}
		} else {
			const idDeclEntityDef *broken = gameLocal.FindEntityDef( decl.data.GetString( "def_brokenPart" ), false );
			idRenderModel *model = broken != NULL ? renderModelManager->FindModel( broken->dict.GetString( "model" ) ) : NULL;
			if ( model != NULL ) {
				part.bounds = model->Bounds();
			}
		}
		if ( !decl.type.Icmp( "scriptedPart" ) && decl.data.GetString( "scriptObject" )[ 0 ] ) {
			part.scripted = new etqwVehiclePart;
			part.scripted->Init( this, i, decl.data.GetString( "scriptObject" ) );
		}
	}
	for ( int j = 0; partTypes[ j ] != NULL; j++ ) {
		for ( int i = 0; i < vehicleScript->parts.Num(); i++ ) {
			if ( !vehicleScript->parts[ i ].type.Icmp( partTypes[ j ] ) ) {
				partOrder.Append( i );
			}
		}
	}
}

void etqwVehicle::GetPartTransform( int index, idVec3 &origin, idMat3 &axis ) {
	int body = GetPartBody( index );
	if ( hasPhysics && mover == NULL && body >= 0 && body < physicsObj.GetNumClipModels() ) {
		origin = physicsObj.GetOrigin( body );
		axis = physicsObj.GetAxis( body );
		return;
	}
	if ( partStates[ index ].joint != INVALID_JOINT ) {
		GetJointWorldTransform( partStates[ index ].joint, gameLocal.time, origin, axis );
		return;
	}
	origin = GetPhysics()->GetOrigin();
	axis = GetPhysics()->GetAxis();
}

void etqwVehicle::GetPartBounds( int index, idBounds &bounds ) const {
	int body = GetPartBody( index );
	if ( hasPhysics && mover == NULL && body >= 0 && body < physicsObj.GetNumClipModels() ) {
		bounds = physicsObj.GetBounds( body );
		return;
	}
	bounds = partStates[ index ].bounds;
}

int etqwVehicle::PartForCollision( const trace_t &collision ) {
	for ( int i = 0; i < partOrder.Num(); i++ ) {
		int index = partOrder[ i ];
		const vehiclePart_t &part = partStates[ index ];
		if ( part.hidden || part.health <= 0 ) {
			continue;
		}
		if ( collision.c.id >= 0 && collision.c.id == GetPartBody( index ) ) {
			return index;
		}
	}
	for ( int i = 0; i < partOrder.Num(); i++ ) {
		int index = partOrder[ i ];
		const vehiclePart_t &part = partStates[ index ];
		if ( part.hidden || part.health <= 0 ) {
			continue;
		}
		idVec3 origin;
		idMat3 axis;
		idBounds bounds;
		GetPartTransform( index, origin, axis );
		GetPartBounds( index, bounds );
		idVec3 position = ( collision.c.point - origin ) * axis.Transpose();
		bounds.ExpandSelf( 1.0f );
		if ( bounds.ContainsPoint( position ) ) {
			return index;
		}
	}
	return -1;
}

void etqwVehicle::DamageParts( idEntity *attacker, float damage, bool noScale, const trace_t &collision ) {
	if ( !fl.takedamage || health < 0 ) {
		return;
	}
	int index = PartForCollision( collision );
	if ( index < 0 ) {
		return;
	}
	if ( !noScale ) {
		damage *= 1.0f - armor;
		if ( attacker == this ) {
			damage *= 0.2f;
		}
		damage *= partStates[ index ].damageScale;
	}
	DamagePart( index, static_cast< int >( damage ), attacker );
}

void etqwVehicle::DamagePart( int index, int damage, idEntity *attacker ) {
	vehiclePart_t &part = partStates[ index ];
	if ( !part.isPart || part.hidden ) {
		return;
	}
	int oldHealth = part.health;
	part.health -= damage;
	if ( part.health < -1 ) {
		part.health = -1;
	}
	if ( part.health <= 0 || health <= 0 ) {
		DetachPart( index, true, false );
		if ( part.scripted != NULL ) {
			etqwScript::sdScriptHelper helper;
			part.scripted->CallScript( "OnKilled", helper );
		}
		GetPhysics()->Activate();
	}
	if ( part.scripted != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( attacker != NULL ? attacker->GetEtqwScriptObject() : NULL );
		helper.Push( static_cast< float >( oldHealth ) );
		helper.Push( static_cast< float >( part.health ) );
		part.scripted->CallScript( "OnPostDamage", helper );
	}
}

void etqwVehicle::DetachPart( int index, bool createDebris, bool decay ) {
	vehiclePart_t &part = partStates[ index ];
	if ( !part.isPart || part.hidden ) {
		return;
	}
	part.hidden = true;
	if ( part.wheel != NULL ) {
		part.wheel->SetHidden( true );
	}
	const idDict &data = vehicleScript->parts[ index ].data;
	if ( !part.noAutoHide ) {
		if ( renderEntity.hModel != NULL ) {
			const idKeyValue *kv = NULL;
			while ( ( kv = data.MatchPrefix( "surface", kv ) ) != NULL ) {
				int mesh = renderEntity.hModel->FindMesh( kv->GetValue() );
				if ( mesh < 0 || mesh >= 32 * ETQW_HIDDEN_MESH_WORDS ) {
					continue;
				}
				renderEntity.etqwHiddenMeshes[ mesh >> 5 ] |= 1u << ( mesh & 31 );
			}
		}
		idVec3 origin;
		idMat3 axis;
		idBounds bounds;
		GetPartTransform( index, origin, axis );
		GetPartBounds( index, bounds );
		idBounds worldBounds;
		worldBounds.FromTransformedBounds( bounds, origin, axis );
		idEntity *next;
		for ( idEntity *ent = GetNextTeamEntity(); ent != NULL; ent = next ) {
			next = ent->GetNextTeamEntity();
			if ( ent->GetBindMaster() != this || !worldBounds.IntersectsBounds( ent->GetPhysics()->GetAbsBounds() ) ) {
				continue;
			}
			etqwScript::idScriptObject *object = ent->GetEtqwScriptObject();
			const etqwScript::sdProgram::sdFunction *func = object != NULL ? object->GetFunction( "OnUnbind" ) : NULL;
			if ( func != NULL ) {
				etqwScript::sdScriptHelper helper;
				object->CallNonBlockingScriptEvent( func, helper );
				ent->Unbind();
				next = GetNextTeamEntity();
			}
		}
		if ( modelDefHandle != -1 ) {
			gameRenderWorld->RemoveDecals( modelDefHandle );
		}
		UpdateVisuals();
	}
	int body = GetPartBody( index );
	if ( hasPhysics && mover == NULL && body >= 0 && body < physicsObj.GetNumClipModels() ) {
		part.oldContents = physicsObj.GetContents( body );
		part.oldClipMask = physicsObj.GetClipMask( body );
		physicsObj.SetContents( 0, body );
		physicsObj.SetClipMask( 0, body );
	}
	if ( createDebris && data.GetString( "def_brokenPart" )[ 0 ] ) {
		bool submerged = hasPhysics && mover == NULL && physicsObj.InWater() >= 1.0f;
		SpawnPartDebris( data, decay || submerged );
	}
}

void etqwVehicle::ReattachPart( int index ) {
	vehiclePart_t &part = partStates[ index ];
	if ( !part.isPart || !part.hidden ) {
		return;
	}
	part.hidden = false;
	if ( part.wheel != NULL ) {
		part.wheel->SetHidden( false );
	}
	if ( renderEntity.hModel != NULL ) {
		const idKeyValue *kv = NULL;
		while ( ( kv = vehicleScript->parts[ index ].data.MatchPrefix( "surface", kv ) ) != NULL ) {
			int mesh = renderEntity.hModel->FindMesh( kv->GetValue() );
			if ( mesh < 0 || mesh >= 32 * ETQW_HIDDEN_MESH_WORDS ) {
				continue;
			}
			renderEntity.etqwHiddenMeshes[ mesh >> 5 ] &= ~( 1u << ( mesh & 31 ) );
		}
		UpdateVisuals();
	}
	int body = GetPartBody( index );
	if ( hasPhysics && mover == NULL && body >= 0 && body < physicsObj.GetNumClipModels() ) {
		physicsObj.SetContents( part.oldContents, body );
		physicsObj.SetClipMask( part.oldClipMask, body );
	}
	GetPhysics()->Activate();
}

void etqwVehicle::DetachParts( int mask, int side, bool decay ) {
	if ( vehicleScript == NULL || gameLocal.GameState() == GAMESTATE_SHUTDOWN ) {
		return;
	}
	idList<int> active;
	for ( int i = 0; i < partOrder.Num(); i++ ) {
		if ( !partStates[ partOrder[ i ] ].hidden ) {
			active.Append( partOrder[ i ] );
		}
	}
	if ( !decay && mask == 0 ) {
		for ( int i = 0; i < active.Num(); i++ ) {
			if ( vehicleScript->parts[ active[ i ] ].data.GetBool( "flip_master" ) ) {
				DamagePart( active[ i ], 10000, this );
			}
		}
	}
	for ( int i = 0; i < active.Num(); i++ ) {
		int index = active[ i ];
		const vehiclePart_t &part = partStates[ index ];
		if ( mask != 0 && !( part.isWheel && ( mask & 4 ) ) ) {
			continue;
		}
		if ( side == 3 && part.isWheel ) {
			continue;
		}
		if ( side == 1 || side == 2 ) {
			if ( !part.isWheel ) {
				continue;
			}
			idVec3 origin;
			idMat3 axis;
			if ( part.joint == INVALID_JOINT || !animator.GetJointTransform( part.joint, gameLocal.time, origin, axis ) ) {
				continue;
			}
			if ( ( origin.y > 0.0f ) != ( side == 1 ) ) {
				continue;
			}
		}
		if ( !decay ) {
			DamagePart( index, 10000, this );
		} else if ( part.scripted == NULL ) {
			partStates[ index ].health = -1;
			DetachPart( index, true, true );
			GetPhysics()->Activate();
		}
	}
}

void etqwVehicle::ResetDecayTime( void ) {
	if ( lastOccupiedTime ) {
		lastOccupiedTime = gameLocal.time;
	}
}

void etqwVehicle::UpdateDecay( void ) {
	idPlayer *occupant = GetDriver();
	if ( occupant != NULL || !timeoutEnabled ) {
		lastOccupiedTime = gameLocal.time;
		if ( occupant != NULL ) {
			lastOccupant = occupant;
		}
		showedDecayTooltip = false;
		return;
	}
	if ( !lastOccupiedTime && health >= spawnArgs.GetInt( "maxHealth", spawnArgs.GetString( "health", "1" ) ) * 0.5f ) {
		return;
	}
	if ( !lastOccupiedTime ) {
		lastOccupiedTime = gameLocal.time;
	}
	idPlayer *previous = lastOccupant.GetEntity();
	if ( previous != NULL && !previous->spectating && previous->health > 0 && ( previous->GetPhysics()->GetOrigin() - GetPhysics()->GetOrigin() ).Length() <= decayDistance ) {
		lastOccupiedTime = gameLocal.time;
		showedDecayTooltip = false;
		return;
	}
	if ( previous != NULL && previous->health > 0 && health > 0 && !previous->spectating && !showedDecayTooltip ) {
		declType_t type = declManager->GetDeclTypeFromName( "toolTip" );
		const idDecl *toolTip = type != DECL_MAX_TYPES ? declManager->FindType( type, spawnArgs.GetString( "tt_abandon" ), false ) : NULL;
		if ( toolTip != NULL ) {
			Etqw_HudSendToolTip( previous, toolTip->Index() );
		}
		showedDecayTooltip = true;
	}
	if ( gameLocal.time - lastOccupiedTime > SEC2MS( decayTime ) && fl.takedamage ) {
		Decayed();
	}
}

void etqwVehicle::Decayed( void ) {
	if ( decaying ) {
		return;
	}
	decaying = true;
	etqwScript::idScriptObject *object = GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction *func = object != NULL ? object->GetFunction( "OnDecayed" ) : NULL;
	if ( func != NULL ) {
		etqwScript::sdScriptHelper helper;
		object->CallNonBlockingScriptEvent( func, helper );
	}
}

void etqwVehicle::UpdateDeathThroes( void ) {
	if ( deathThroeHealth > 0 && health <= deathThroeHealth && lastHealth > deathThroeHealth ) {
		GetPhysics()->Activate();
		deathThroes = true;
		idPlayer *player = GetDriver();
		if ( player != NULL ) {
			KickDriver();
			player->Damage( this, this, vec3_origin, "damage_suicide", 1.0f, INVALID_JOINT );
		}
	} else if ( health > deathThroeHealth ) {
		deathThroes = false;
	}
	lastHealth = health;
}

ETQW_OBJECT_EVENT( etqwVehicle, destroyParts ) {
	self->DetachParts( etqwScript::EventArgInt( args, 0 ), 0, false );
}

ETQW_OBJECT_EVENT( etqwVehicle, decayParts ) {
	self->DetachParts( etqwScript::EventArgInt( args, 0 ), 0, true );
}

ETQW_OBJECT_EVENT( etqwVehicle, decayLeftWheels ) {
	self->DetachParts( 0, 1, true );
}

ETQW_OBJECT_EVENT( etqwVehicle, decayRightWheels ) {
	self->DetachParts( 0, 2, true );
}

ETQW_OBJECT_EVENT( etqwVehicle, decayNonWheels ) {
	self->DetachParts( 0, 3, true );
}

ETQW_OBJECT_EVENT( etqwVehicle, resetDecayTime ) {
	self->ResetDecayTime();
}

ETQW_OBJECT_EVENT( etqwVehicle, disableTimeout ) {
	self->SetTimeoutEnabled( !etqwScript::EventArgBool( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwVehicle, setDeathThroeHealth ) {
	self->SetDeathThroeHealth( etqwScript::EventArgInt( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwVehicle, getMinDisplayHealth ) {
	etqwScript::sdProgram::ReturnInteger( self->GetDeathThroeHealth() );
}

void etqwVehicle::SetPartEnabled( const char *partName, bool enabled ) {
	if ( vehicleScript == NULL ) {
		return;
	}
	for ( int i = 0; i < vehicleScript->parts.Num() && i < partStates.Num(); i++ ) {
		if ( idStr::Icmp( vehicleScript->parts[ i ].data.GetString( "name" ), partName ) ) {
			continue;
		}
		if ( enabled ) {
			ReattachPart( i );
		} else {
			DetachPart( i, false, false );
		}
		return;
	}
}

void etqwVehicle::SetTrackerEntity( idEntity *tracker ) {
	routeTracker = tracker;
	routePoints.Clear();
	routeAirDrop.Clear();
	routeBest = -1;
	routeCurrent = -1;
	routePositionWarning = false;
	routeKickDistance = -1;
	routeWarningEndTime = 0;
	routeWarningTimeout = false;
	if ( tracker == NULL ) {
		return;
	}
	idList<idEntity *> markers;
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !idStr::Icmp( ent->spawnArgs.GetString( "classname" ), "vehicle_route_constraint_marker" ) && !idStr::Icmp( ent->spawnArgs.GetString( "parent" ), tracker->name ) ) {
			markers.Append( ent );
		}
	}
	idEntity *current = NULL;
	for ( int i = 0; i < markers.Num() && current == NULL; i++ ) {
		bool targeted = false;
		for ( int j = 0; j < markers.Num(); j++ ) {
			if ( !idStr::Icmp( markers[ j ]->spawnArgs.GetString( "target" ), markers[ i ]->name ) ) {
				targeted = true;
			}
		}
		if ( !targeted ) {
			current = markers[ i ];
		}
	}
	while ( current != NULL && routePoints.Num() < markers.Num() ) {
		routePoints.Append( current->GetPhysics()->GetOrigin() );
		routeAirDrop.Append( !current->spawnArgs.GetBool( "no_air_drop" ) );
		current = gameLocal.FindEntity( current->spawnArgs.GetString( "target" ) );
	}
}

void etqwVehicle::UpdateRoute( void ) {
	idEntity *tracker = routeTracker.GetEntity();
	if ( tracker == NULL || routePoints.Num() == 0 ) {
		return;
	}
	const idVec3 &origin = GetPhysics()->GetOrigin();
	int handle = Etqw_GetDeploymentMaskHandle( tracker->spawnArgs.GetString( "mask", "dm_mcp_route" ) );
	bool onMask = handle < 0 || Etqw_CheckDeployMask( idBounds( origin ), handle );
	bool kickPlayer = false;
	if ( onMask ) {
		int nearest = 0;
		float best = idMath::INFINITY;
		for ( int i = 0; i < routePoints.Num(); i++ ) {
			float distance = ( routePoints[ i ] - origin ).LengthSqr();
			if ( distance < best ) {
				best = distance;
				nearest = i;
			}
		}
		if ( routeCurrent == -1 ) {
			routeBest = nearest;
		} else if ( nearest != routeCurrent ) {
			int maxDeviance = tracker->spawnArgs.GetInt( "num_points_max", "6" );
			int kickDistance = maxDeviance;
			bool positionWarning = false;
			if ( nearest < routeBest ) {
				int distance = routeBest - nearest;
				kickDistance = maxDeviance - distance;
				if ( distance >= maxDeviance ) {
					kickPlayer = true;
				} else if ( distance >= tracker->spawnArgs.GetInt( "num_points_warning", "3" ) ) {
					positionWarning = true;
				}
			} else if ( nearest > routeBest ) {
				routeBest = nearest;
			}
			routeKickDistance = Max( kickDistance, 0 );
			routePositionWarning = positionWarning;
		}
		routeCurrent = nearest;
	}
	if ( kickPlayer ) {
		etqwScript::idScriptObject *object = GetEtqwScriptObject();
		const etqwScript::sdProgram::sdFunction *func = object != NULL ? object->GetFunction( "OnRouteKickPlayer" ) : NULL;
		if ( func != NULL ) {
			etqwScript::sdScriptHelper helper;
			object->CallNonBlockingScriptEvent( func, helper );
		}
		routeBest = routeCurrent;
		routePositionWarning = false;
	}
	bool flipped = GetPhysics()->GetAxis()[ 2 ].z < 0.5f;
	bool tracksOnGround = true;
	for ( int i = 0; i < tracks.Num(); i++ ) {
		bool trackGrounded = false;
		for ( int j = 0; j < tracks[ i ].wheels.Num(); j++ ) {
			if ( tracks[ i ].wheels[ j ]->IsGrounded() ) {
				trackGrounded = true;
			}
		}
		tracksOnGround = tracksOnGround && trackGrounded;
	}
	bool warning = !onMask || flipped || !tracksOnGround || GetWaterFraction() > 0.3f;
	if ( !warning ) {
		routeWarningEndTime = 0;
		routeWarningTimeout = false;
		return;
	}
	if ( routeWarningEndTime == 0 ) {
		routeWarningEndTime = gameLocal.time + SEC2MS( 30.0f );
		return;
	}
	if ( gameLocal.time <= routeWarningEndTime || routeWarningTimeout ) {
		return;
	}
	routeWarningTimeout = true;
	int drop = routeBest;
	while ( drop > 0 && !routeAirDrop[ drop ] ) {
		drop--;
	}
	idVec3 position = routePoints[ Max( drop, 0 ) ];
	idAngles angles( 0.0f, 0.0f, 0.0f );
	int next = Max( drop, 0 ) + 1;
	if ( next < routePoints.Num() ) {
		angles.yaw = ( routePoints[ next ] - position ).ToYaw();
	}
	etqwScript::idScriptObject *object = GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction *func = object != NULL ? object->GetFunction( "OnRouteMaskWarningTimeout" ) : NULL;
	if ( func != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( position );
		helper.Push( idVec3( angles.pitch, angles.yaw, angles.roll ) );
		object->CallNonBlockingScriptEvent( func, helper );
	}
}

ETQW_OBJECT_EVENT( etqwVehicle, lock ) {
	self->SetLocked( etqwScript::EventArgBool( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwVehicle, disableSuspension ) {
	self->SetSuspensionDisabled( etqwScript::EventArgBool( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwVehicle, enablePart ) {
	self->SetPartEnabled( etqwScript::EventArgString( args, 0 ), true );
}

ETQW_OBJECT_EVENT( etqwVehicle, disablePart ) {
	self->SetPartEnabled( etqwScript::EventArgString( args, 0 ), false );
}

ETQW_OBJECT_EVENT( etqwVehicle, setTrackerEntity ) {
	if ( gameLocal.isClient ) {
		return;
	}
	self->SetTrackerEntity( etqwScript::EventArgEntity( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwVehicle, getPassengerNames ) {
	idPlayer *player = self->GetDriver();
	idStr name = player != NULL ? Etqw_UserInfoName( player->entityNumber, player->name.c_str() ) : idStr();
	wchar_t text[ MAX_STRING_LEN ];
	etqwScript::idWStr::FromStr( text, name.c_str(), MAX_STRING_LEN );
	etqwScript::sdProgram::ReturnWString( text );
}

ETQW_OBJECT_EVENT( idPlayer, enter ) {
	idEntity *ent = etqwScript::EventArgEntity( args, 0 );
	if ( ent != NULL && ent->IsType( etqwVehicle::Type ) ) {
		static_cast< etqwVehicle * >( ent )->EnterFromScript( self );
	} else if ( ent != NULL && ent->IsType( etqwScriptEntity::Type ) ) {
		static_cast< etqwScriptEntity * >( ent )->FindPositionForPlayer( self );
	}
}

static idStr RiderIdleAnim( const idStr &riderAnim ) {
	if ( !riderAnim.Icmp( "VehicleDefault" ) ) {
		return "cockpit";
	}
	idStr name = riderAnim.c_str() + ( !riderAnim.Icmpn( "Vehicle", 7 ) ? 7 : 0 );
	idStr snake;
	for ( int i = 0; i < name.Length(); i++ ) {
		if ( i > 0 && name[i] >= 'A' && name[i] <= 'Z' ) {
			snake += '_';
		}
		snake += (char)tolower( name[i] );
	}
	return snake;
}

void etqwVehicle::ClearSeats( void ) {
	ikSystems.DeleteContents( true );
	for ( int i = 0; i < seats.Num(); i++ ) {
		seats[i].views.DeleteContents( true );
	}
	seats.Clear();
	weaponList.DeleteContents( true );
}

void etqwVehicle::SetupSeats( void ) {
	ClearSeats();
	for ( int i = 0; i < vehicleScript->positions.Num(); i++ ) {
		const idDeclEtqwVehicleScript::position_t &position = vehicleScript->positions[i];
		seat_t &seat = seats.Alloc();
		seat.attachJoint = i == 0 ? attachJoint : animator.GetJointHandle( position.data.GetString( "joint_attach", "base" ) );
		seat.viewIndex = 0;
		seat.showPlayer = position.data.GetBool( "show_player" );
		seat.playerAnim = position.data.GetString( "player_anim", "VehicleDefault" );
		seat.riderState = -1;
		seat.weaponIndex = 0;
		seat.playerAngles.Zero();
		memset( &seat.view, 0, sizeof( seat.view ) );
		if ( i > 0 ) {
			for ( int j = 0; j < position.views.Num(); j++ ) {
				etqwVehicleView *view = etqwVehicleView::Alloc( position.views[j].type );
				if ( view ) {
					view->Init( this, position.views[j] );
					seat.views.Append( view );
				}
			}
		}
		for ( int j = 0; j < position.weapons.Num(); j++ ) {
			const etqwVehicleWeaponInfo_t &info = position.weapons[j];
			const idDeclEtqwStringMap *weaponDef = static_cast<const idDeclEtqwStringMap *>( declManager->FindType( DECL_ETQW_STRINGMAP, info.weapon, false ) );
			if ( weaponDef == NULL ) {
				continue;
			}
			etqwVehicleWeapon *weapon = new etqwVehicleWeapon;
			seat.weapons.Append( weaponList.Append( weapon ) );
			weapon->Setup( this, i, weaponDef->dict, info );
		}
		seat.hasSteeringIK = false;
	}
	for ( int i = 0; i < vehicleScript->positions.Num(); i++ ) {
		const idDeclEtqwVehicleScript::position_t &position = vehicleScript->positions[i];
		for ( int j = 0; j < position.ikTypes.Num(); j++ ) {
			etqwVehicleIKSystem *ik = etqwVehicleIKSystem::Alloc( position.ikTypes[ j ] );
			if ( ik == NULL ) {
				gameLocal.Warning( "sdVehiclePosition::Setup Invalid IK System Type '%s'", position.ikTypes[ j ].c_str() );
				continue;
			}
			if ( !ik->Setup( this, i, position.ikClampYaw[ j ], position.ikClampPitch[ j ], position.ikParms[ j ] ) ) {
				delete ik;
				continue;
			}
			seats[ i ].hasSteeringIK |= ik->IsSteering();
			ikSystems.Append( ik );
		}
	}
}

bool etqwVehicleIKSystem::Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms ) {
	this->vehicle = vehicle;
	this->position = position;
	clampYaw = yaw;
	clampPitch = pitch;
	weapon = NULL;
	const char *weaponName = ikParms.GetString( "weapon" );
	if ( *weaponName ) {
		weapon = vehicle->FindWeapon( weaponName );
		if ( weapon == NULL ) {
			gameLocal.Warning( "sdVehicleIKSystem::Setup Invalid Weapon '%s'", weaponName );
			return false;
		}
	}
	return true;
}

idPlayer *etqwVehicleIKSystem::GetPlayer( void ) {
	return weapon != NULL ? weapon->GetPlayer() : vehicle->GetPositionPlayer( position );
}

class etqwVehicleIK_Steering : public etqwVehicleIKSystem {
public:
	virtual bool			Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms );
	virtual void			Update( void );
	virtual bool			IsSteering( void ) const { return true; }

private:
	jointHandle_t			left;
	jointHandle_t			right;
};

bool etqwVehicleIK_Steering::Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms ) {
	if ( !etqwVehicleIKSystem::Setup( vehicle, position, yaw, pitch, ikParms ) ) {
		return false;
	}
	idAnimator *animator = vehicle->GetAnimator();
	left = animator->GetJointHandle( ikParms.GetString( "joint_left" ) );
	right = animator->GetJointHandle( ikParms.GetString( "joint_right" ) );
	if ( left == INVALID_JOINT ) {
		gameLocal.Warning( "sdPlayerArmIK::Init Invalid Joint '%s'", ikParms.GetString( "joint_left" ) );
		return false;
	}
	return true;
}

void etqwVehicleIK_Steering::Update( void ) {
	idPlayer *player = GetPlayer();
	if ( player == NULL ) {
		return;
	}
	Etqw_PlayerArmIK( player, vehicle, left, right );
}

class etqwIKMotorSound {
public:
	void					Init( etqwVehicle *vehicle, const idSoundShader *shader ) {
		this->vehicle = vehicle;
		this->shader = shader;
		channel = nextChannel++;
		playing = false;
	}
	void					Update( bool active ) {
		if ( shader == NULL ) {
			return;
		}
		if ( active && !playing ) {
			vehicle->StartSoundShader( shader, channel, 0, false, NULL );
			playing = true;
		} else if ( !active && playing ) {
			vehicle->StopSound( channel, false );
			playing = false;
		}
	}

private:
	etqwVehicle *			vehicle;
	const idSoundShader *	shader;
	int						channel;
	bool					playing;
	static int				nextChannel;
};

int etqwIKMotorSound::nextChannel = ETQW_SND_VEHICLE + 400;

static jointHandle_t Etqw_IKJointParent( idAnimator *animator, jointHandle_t joint ) {
	const idDeclModelDef *modelDef = animator->ModelDef();
	if ( modelDef == NULL || joint == INVALID_JOINT || joint >= modelDef->NumJoints() ) {
		return INVALID_JOINT;
	}
	return static_cast< jointHandle_t >( modelDef->Joints()[ joint ].parentNum );
}

static idVec3 Etqw_IKViewTarget( idPlayer *player, float range ) {
	const renderView_t *view = player->GetRenderView();
	trace_t trace;
	gameLocal.clip.TracePoint( trace, view->vieworg, view->vieworg + range * view->viewaxis[ 0 ], CONTENTS_SOLID | CONTENTS_OPAQUE, player );
	return trace.endpos;
}

class etqwVehicleIKArms : public etqwVehicleIKSystem {
public:
	virtual bool			Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms );
	virtual void			Update( void );

private:
	enum { WRIST, ELBOW, SHOULDER, MUZZLE, NUM_JOINTS };
	jointHandle_t			joints[ NUM_JOINTS ];
	idVec3					basePositions[ NUM_JOINTS ];
	idMat3					baseAxes[ NUM_JOINTS ];
	idAngles				jointAngles;
	idMat3					oldParentAxis;
	int						pitchAxis;
	bool					requireTophat;
	etqwIKMotorSound		yawSound;
	etqwIKMotorSound		pitchSound;
};

bool etqwVehicleIKArms::Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms ) {
	if ( !etqwVehicleIKSystem::Setup( vehicle, position, yaw, pitch, ikParms ) ) {
		return false;
	}
	yawSound.Init( vehicle, clampYaw.sound );
	pitchSound.Init( vehicle, clampPitch.sound );
	jointAngles.Zero();
	idAnimator *animator = vehicle->GetAnimator();
	joints[ WRIST ] = animator->GetJointHandle( ikParms.GetString( "jointWrist" ) );
	joints[ MUZZLE ] = animator->GetJointHandle( ikParms.GetString( "jointMuzzle" ) );
	joints[ ELBOW ] = animator->GetJointHandle( ikParms.GetString( "jointElbow" ) );
	if ( joints[ WRIST ] == INVALID_JOINT || joints[ MUZZLE ] == INVALID_JOINT || joints[ ELBOW ] == INVALID_JOINT ) {
		return false;
	}
	joints[ SHOULDER ] = Etqw_IKJointParent( animator, joints[ ELBOW ] );
	for ( int i = 0; i < NUM_JOINTS; i++ ) {
		animator->GetJointTransform( joints[ i ], gameLocal.time, basePositions[ i ], baseAxes[ i ] );
	}
	pitchAxis = ikParms.GetInt( "pitchAxis", "2" );
	requireTophat = ikParms.GetBool( "require_tophat" );
	oldParentAxis = mat3_identity;
	return true;
}

void etqwVehicleIKArms::Update( void ) {
	idAnimator *animator = vehicle->GetAnimator();
	idVec3 shoulderPos;
	idMat3 parentAxis;
	animator->GetJointTransform( joints[ SHOULDER ], gameLocal.time, shoulderPos, parentAxis );

	idVec3 shoulderToElbow = basePositions[ ELBOW ] - basePositions[ SHOULDER ];
	idVec3 elbowToWrist = basePositions[ WRIST ] - basePositions[ ELBOW ];
	idVec3 wristToMuzzle = basePositions[ MUZZLE ] - basePositions[ WRIST ];
	idVec3 elbowToMuzzle = basePositions[ MUZZLE ] - basePositions[ ELBOW ];

	idMat3 shoulderAxis;
	TransposeMultiply( baseAxes[ SHOULDER ], parentAxis, shoulderAxis );
	idMat3 transposedShoulderAxis = shoulderAxis.Transpose();

	idPlayer *player = GetPlayer();
	if ( player != NULL && requireTophat && !( player->usercmd.buttons & BUTTON_ZOOM ) ) {
		player = NULL;
	}

	bool changed = !oldParentAxis.Compare( parentAxis, 0.005f );
	idAngles newAngles( 0.0f, 0.0f, 0.0f );
	const renderEntity_t *renderEnt = vehicle->GetRenderEntity();

	idVec3 modelTarget;
	if ( player != NULL ) {
		modelTarget = Etqw_IKViewTarget( player, 8192.0f );
		modelTarget -= renderEnt->origin;
		modelTarget *= renderEnt->axis.Transpose();
		modelTarget -= shoulderPos;
		modelTarget *= transposedShoulderAxis;
		modelTarget -= shoulderToElbow;

		idVec3 target = modelTarget;
		const idVec3 &dir = baseAxes[ MUZZLE ][ 0 ];
		target -= elbowToMuzzle - ( ( dir * elbowToMuzzle ) * dir );
		target *= baseAxes[ MUZZLE ].Transpose();
		newAngles.yaw = RAD2DEG( idMath::ATan( target[ 1 ], target[ 0 ] ) );
	}

	bool yawChanged = !Etqw_ClampAngle( newAngles, jointAngles, clampYaw, 1, gameLocal.msec, 0.1f );
	yawSound.Update( yawChanged );
	changed |= yawChanged;

	idMat3 yawMat = idAngles( 0.0f, newAngles.yaw, 0.0f ).ToMat3();

	if ( player != NULL ) {
		idVec3 target = modelTarget;
		idVec3 newElbowToWrist = elbowToWrist * yawMat;
		idVec3 newWristToMuzzle = wristToMuzzle * yawMat;
		idMat3 muzzleAxis = baseAxes[ MUZZLE ] * yawMat;
		target -= newElbowToWrist;
		target -= newWristToMuzzle - ( ( muzzleAxis[ 0 ] * newWristToMuzzle ) * muzzleAxis[ 0 ] );
		target *= muzzleAxis.Transpose();
		newAngles.pitch = -RAD2DEG( idMath::ATan( target[ 2 ], target[ 0 ] ) );
	}

	bool pitchChanged = !Etqw_ClampAngle( newAngles, jointAngles, clampPitch, 0, gameLocal.msec, 0.1f );
	pitchSound.Update( pitchChanged );
	changed |= pitchChanged;

	int truePitchAxis = pitchAxis;
	float pitchValue = newAngles.pitch;
	if ( truePitchAxis < 0 ) {
		pitchValue = -pitchValue;
		truePitchAxis = -truePitchAxis;
	}
	idAngles pitchAngles( 0.0f, 0.0f, 0.0f );
	if ( truePitchAxis == 1 ) {
		pitchAngles.roll = pitchValue;
	} else if ( truePitchAxis == 3 ) {
		pitchAngles.yaw = pitchValue;
	} else {
		pitchAngles.pitch = pitchValue;
	}
	idMat3 pitchMat = pitchAngles.ToMat3();

	if ( changed ) {
		oldParentAxis = parentAxis;
		jointAngles = newAngles;
		animator->SetJointAxis( joints[ ELBOW ], JOINTMOD_WORLD_OVERRIDE, baseAxes[ ELBOW ] * yawMat * shoulderAxis );
		animator->SetJointAxis( joints[ WRIST ], JOINTMOD_WORLD_OVERRIDE, pitchMat * baseAxes[ WRIST ] * yawMat * shoulderAxis );
	}
}

class etqwVehicleSwivel : public etqwVehicleIKSystem {
public:
	virtual bool			Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms );
	virtual void			Update( void );

private:
	jointHandle_t			joint;
	idAngles				angles;
	etqwIKMotorSound		yawSound;
};

bool etqwVehicleSwivel::Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms ) {
	if ( !etqwVehicleIKSystem::Setup( vehicle, position, yaw, pitch, ikParms ) ) {
		return false;
	}
	angles.Zero();
	joint = vehicle->GetAnimator()->GetJointHandle( ikParms.GetString( "joint" ) );
	if ( joint == INVALID_JOINT ) {
		return false;
	}
	yawSound.Init( vehicle, clampYaw.sound );
	return true;
}

void etqwVehicleSwivel::Update( void ) {
	idPlayer *player = GetPlayer();
	idAngles newAngles( 0.0f, 0.0f, 0.0f );
	if ( player != NULL ) {
		float diff = idMath::AngleDelta( vehicle->GetPositionViewAngles( position ).yaw, angles.yaw );
		newAngles.yaw = angles.yaw + diff * ( 1.0f - clampYaw.filter );
	}
	bool changed = !Etqw_ClampAngle( newAngles, angles, clampYaw, 1, gameLocal.msec, 0.1f );
	yawSound.Update( changed );
	if ( changed ) {
		angles = newAngles;
		vehicle->GetAnimator()->SetJointAxis( joint, JOINTMOD_WORLD, idAngles( 0.0f, angles.yaw, 0.0f ).ToMat3() );
	}
}

class etqwVehicleJointAimer : public etqwVehicleIKSystem {
public:
	virtual bool			Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms );
	virtual void			Update( void );
	virtual idPlayer *		GetPlayer( void );

private:
	jointHandle_t			joint;
	idAngles				angles;
	etqwVehicleWeapon *		weapon2;
	etqwIKMotorSound		yawSound;
	etqwIKMotorSound		pitchSound;
};

bool etqwVehicleJointAimer::Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms ) {
	if ( !etqwVehicleIKSystem::Setup( vehicle, position, yaw, pitch, ikParms ) ) {
		return false;
	}
	yawSound.Init( vehicle, clampYaw.sound );
	pitchSound.Init( vehicle, clampPitch.sound );
	idAnimator *animator = vehicle->GetAnimator();
	joint = animator->GetJointHandle( ikParms.GetString( "joint" ) );
	if ( joint == INVALID_JOINT ) {
		return false;
	}
	idVec3 basePos;
	idMat3 baseAxis;
	animator->GetJointTransform( joint, gameLocal.time, basePos, baseAxis );
	angles = baseAxis.ToAngles();
	weapon2 = NULL;
	const char *weapon2Name = ikParms.GetString( "weapon2" );
	if ( *weapon2Name ) {
		weapon2 = vehicle->FindWeapon( weapon2Name );
		if ( weapon2 == NULL ) {
			gameLocal.Warning( "sdVehicleIKSystem::Setup Invalid Weapon '%s'", weapon2Name );
			return false;
		}
	}
	return true;
}

idPlayer *etqwVehicleJointAimer::GetPlayer( void ) {
	idPlayer *player = etqwVehicleIKSystem::GetPlayer();
	if ( player == NULL ) {
		return weapon2 != NULL ? weapon2->GetPlayer() : vehicle->GetPositionPlayer( position );
	}
	return player;
}

void etqwVehicleJointAimer::Update( void ) {
	idPlayer *player = GetPlayer();
	if ( player == NULL ) {
		return;
	}
	idAnimator *animator = vehicle->GetAnimator();
	idVec3 jointPos;
	idMat3 jointAxis;
	animator->GetJointTransform( joint, gameLocal.time, jointPos, jointAxis );
	const renderEntity_t *renderEnt = vehicle->GetRenderEntity();

	idVec3 modelTarget = Etqw_IKViewTarget( player, 8192.0f );
	modelTarget -= renderEnt->origin;
	modelTarget *= renderEnt->axis.Transpose();
	modelTarget -= jointPos;
	modelTarget.Normalize();
	idAngles newAngles = modelTarget.ToMat3().ToAngles();

	bool yawChanged = !Etqw_ClampAngle( newAngles, angles, clampYaw, 1, gameLocal.msec, 0.1f );
	yawSound.Update( yawChanged );
	bool pitchChanged = !Etqw_ClampAngle( newAngles, angles, clampPitch, 0, gameLocal.msec, 0.1f );
	pitchSound.Update( pitchChanged );
	if ( yawChanged || pitchChanged ) {
		angles = newAngles;
		animator->SetJointAxis( joint, JOINTMOD_WORLD_OVERRIDE, newAngles.ToMat3() );
	}
}

class etqwVehicleWeaponAimer : public etqwVehicleIKSystem {
public:
	virtual bool			Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms );
	virtual void			Update( void );

private:
	etqwTurretAimer			aimer;
};

bool etqwVehicleWeaponAimer::Setup( etqwVehicle *vehicle, int position, const etqwAngleClamp_t &yaw, const etqwAngleClamp_t &pitch, const idDict &ikParms ) {
	if ( !etqwVehicleIKSystem::Setup( vehicle, position, yaw, pitch, ikParms ) ) {
		return false;
	}
	idAnimator *animator = vehicle->GetAnimator();
	jointHandle_t pitchJoint = animator->GetJointHandle( ikParms.GetString( "jointWrist" ) );
	jointHandle_t yawJoint = animator->GetJointHandle( ikParms.GetString( "jointElbow" ) );
	jointHandle_t muzzleJoint = animator->GetJointHandle( ikParms.GetString( "jointMuzzle" ) );
	jointHandle_t shoulderJoint = animator->GetJointHandle( ikParms.GetString( "jointShoulder" ) );
	if ( yawJoint == INVALID_JOINT || pitchJoint == INVALID_JOINT ) {
		return false;
	}
	if ( shoulderJoint == INVALID_JOINT ) {
		shoulderJoint = Etqw_IKJointParent( animator, yawJoint );
	}
	int anim = animator->GetAnim( ikParms.GetString( "deployed_anim" ) );
	aimer.Init( vehicle, ikParms.GetBool( "fix_barrel" ), ikParms.GetBool( "invert_pitch" ), anim, yawJoint, pitchJoint, muzzleJoint, shoulderJoint, clampYaw, clampPitch );
	return true;
}

void etqwVehicleWeaponAimer::Update( void ) {
	idPlayer *player = GetPlayer();
	if ( player != NULL ) {
		aimer.SetTarget( Etqw_IKViewTarget( player, 4096.0f ) );
	} else {
		aimer.ClearTarget();
	}
	aimer.Update( gameLocal.msec );
}

etqwVehicleIKSystem *etqwVehicleIKSystem::Alloc( const char *type ) {
	if ( !idStr::Icmp( type, "sdVehicleIK_Steering" ) ) {
		return new etqwVehicleIK_Steering;
	}
	if ( !idStr::Icmp( type, "sdVehicleIKArms" ) ) {
		return new etqwVehicleIKArms;
	}
	if ( !idStr::Icmp( type, "sdVehicleSwivel" ) ) {
		return new etqwVehicleSwivel;
	}
	if ( !idStr::Icmp( type, "sdVehicleJointAimer" ) ) {
		return new etqwVehicleJointAimer;
	}
	if ( !idStr::Icmp( type, "sdVehicleWeaponAimer" ) ) {
		return new etqwVehicleWeaponAimer;
	}
	return NULL;
}

void etqwVehicle::UpdateIKSystems( void ) {
	for ( int i = 0; i < ikSystems.Num(); i++ ) {
		ikSystems[ i ]->Update();
	}
}

etqwVehicleWeapon *etqwVehicle::FindWeapon( const char *weaponName ) const {
	for ( int i = 0; i < weaponList.Num(); i++ ) {
		if ( !idStr::Icmp( weaponList[ i ]->GetName(), weaponName ) ) {
			return weaponList[ i ];
		}
	}
	return NULL;
}

const etqwViewParms_t *etqwVehicle::GetPositionViewParms( int index ) const {
	if ( index == 0 ) {
		etqwVehicleView *view = CurrentDriverView();
		return view != NULL ? &view->GetParms() : NULL;
	}
	if ( index < 0 || index >= seats.Num() || seats[index].views.Num() == 0 ) {
		return NULL;
	}
	return &seats[index].views[ seats[index].viewIndex ]->GetParms();
}

idPlayer *etqwVehicle::GetPositionPlayer( int index ) const {
	if ( index < 0 || index >= seats.Num() ) {
		return NULL;
	}
	return seats[index].player.GetEntity();
}

int etqwVehicle::GetPlayerPosition( const idPlayer *player ) const {
	if ( player == NULL ) {
		return -1;
	}
	if ( driver.GetEntity() == player ) {
		return 0;
	}
	for ( int i = 1; i < seats.Num(); i++ ) {
		if ( seats[i].player.GetEntity() == player ) {
			return i;
		}
	}
	return -1;
}

bool etqwVehicle::GetPositionViewRay( int index, idVec3 &origin, idMat3 &axis ) const {
	if ( GetPositionPlayer( index ) == NULL ) {
		return false;
	}
	const etqwDriverView_t &view = index == 0 ? driverView : seats[index].view;
	origin = view.lastOrigin;
	axis = view.lastAxis;
	return true;
}

idPlayer *etqwVehicle::GetWeaponPlayer( const etqwVehicleWeapon *weapon ) const {
	int index = weapon->GetPosition();
	if ( index < 0 || index >= seats.Num() ) {
		return NULL;
	}
	const seat_t &seat = seats[index];
	if ( seat.weaponIndex < 0 || seat.weaponIndex >= seat.weapons.Num() || weaponList[ seat.weapons[ seat.weaponIndex ] ] != weapon ) {
		return NULL;
	}
	if ( weaponsDisabled ) {
		return NULL;
	}
	return seat.player.GetEntity();
}

void etqwVehicle::SeatWeaponsChanged( int index ) {
	if ( index < 0 || index >= seats.Num() ) {
		return;
	}
	for ( int i = 0; i < seats[index].weapons.Num(); i++ ) {
		weaponList[ seats[index].weapons[i] ]->OnPlayerChanged();
	}
}

bool etqwVehicle::UpdateWeapons( void ) {
	bool changed = false;
	for ( int i = 0; i < weaponList.Num(); i++ ) {
		changed |= weaponList[i]->Update( (float)gameLocal.msec );
	}
	return changed;
}

bool etqwVehicle::IsEmpty( void ) const {
	for ( int i = 0; i < seats.Num(); i++ ) {
		if ( GetPositionPlayer( i ) != NULL ) {
			return false;
		}
	}
	return driver.GetEntity() == NULL;
}

bool etqwVehicle::EnterSeat( idPlayer *player, int index ) {
	if ( index == 0 ) {
		return Enter( player );
	}
	if ( !hasPhysics || player->health <= 0 || index < 0 || index >= seats.Num() || seats[index].player.GetEntity() != NULL ) {
		return false;
	}
	seat_t &seat = seats[index];
	seat.player = player;
	idVec3 origin = GetPhysics()->GetOrigin();
	idMat3 axis;
	if ( seat.attachJoint != INVALID_JOINT ) {
		GetJointWorldTransform( seat.attachJoint, gameLocal.time, origin, axis );
	}
	player->GetPhysics()->SetOrigin( origin );
	player->GetPhysics()->SetLinearVelocity( vec3_origin );
	if ( seat.attachJoint != INVALID_JOINT ) {
		player->BindToJoint( this, seat.attachJoint, false );
	} else {
		player->Bind( this, false );
	}
	player->GetPhysics()->DisableClip();
	player->ProcessEvent( &EV_Player_DisableWeapon );
	seat.riderState = -1;
	if ( seat.showPlayer ) {
		player->Show();
		if ( player->weapon.GetEntity() ) {
			player->weapon.GetEntity()->HideWorldModel();
		}
	} else {
		player->Hide();
	}
	seat.viewIndex = RememberedCameraMode( player, index, seat.views.Num() );
	seat.view.viewAngles = player->viewAngles;
	seat.view.eyeAxis.Identity();
	seat.view.eyeOrigin = player->GetEyePosition();
	seat.view.lastAxis = player->viewAngles.ToMat3();
	seat.view.lastOrigin = player->GetEyePosition();
	seat.playerAngles = player->viewAngles;
	if ( seat.views.Num() ) {
		seat.views[ seat.viewIndex ]->OnPlayerEntered( seat.view );
	}
	SeatWeaponsChanged( index );
	OnOccupantEntered( player, index, swapFromPosition );
	if ( soundControl != NULL ) {
		soundControl->OnPlayerEntered( player, index );
	}
	if ( motor != NULL ) {
		motor->OnPlayerEntered( player );
	}
	return true;
}

void etqwVehicle::LeaveSeat( int index ) {
	if ( index < 0 || index >= seats.Num() ) {
		return;
	}
	idPlayer *player = index == 0 ? driver.GetEntity() : seats[index].player.GetEntity();
	if ( player != NULL && seats[index].hasSteeringIK ) {
		Etqw_ClearPlayerIKJoints( player );
	}
	if ( index == 0 ) {
		driver = NULL;
		showRider = false;
		UpdateDriverViewVisuals();
	}
	seats[index].player = NULL;
	if ( player != NULL && player->entityNumber >= 0 && player->entityNumber < MAX_CLIENTS ) {
		playerExitTimes[ player->entityNumber ] = gameLocal.time;
	}
	SeatWeaponsChanged( index );
	if ( player != NULL && swapFromPosition < 0 ) {
		OnOccupantExited( player, index );
	}
	if ( soundControl != NULL && player != NULL ) {
		soundControl->OnPlayerExited( player, index );
	}
	if ( motor != NULL && player != NULL ) {
		motor->OnPlayerExited( player );
	}
}

void etqwVehicle::SwapPosition( idPlayer *player ) {
	int current = GetPlayerPosition( player );
	if ( current < 0 || seats.Num() < 2 ) {
		return;
	}
	for ( int i = 1; i < seats.Num(); i++ ) {
		int next = ( current + i ) % seats.Num();
		if ( GetPositionPlayer( next ) != NULL || ( next == 0 && driver.GetEntity() != NULL ) ) {
			continue;
		}
		player->Unbind();
		swapFromPosition = current;
		LeaveSeat( current );
		if ( !EnterSeat( player, next ) ) {
			EnterSeat( player, current );
		}
		swapFromPosition = -1;
		return;
	}
}

void etqwVehicle::SelectWeapon( idPlayer *player, int index ) {
	int position = GetPlayerPosition( player );
	if ( position < 0 || index < 0 || index >= seats[position].weapons.Num() || index == seats[position].weaponIndex ) {
		return;
	}
	seats[position].weaponIndex = index;
	SeatWeaponsChanged( position );
}

bool etqwVehicle::SelectWeaponByName( idPlayer *player, const char *weaponName ) {
	int position = GetPlayerPosition( player );
	if ( position < 0 ) {
		return false;
	}
	for ( int i = 0; i < seats[position].weapons.Num(); i++ ) {
		if ( !idStr::Icmp( weaponList[ seats[position].weapons[i] ]->GetName(), weaponName ) ) {
			SelectWeapon( player, i );
			return true;
		}
	}
	return false;
}

void etqwVehicle::EjectAll( bool kill ) {
	for ( int i = seats.Num() - 1; i >= 0; i-- ) {
		idPlayer *player = i == 0 ? driver.GetEntity() : GetPositionPlayer( i );
		if ( player == NULL ) {
			continue;
		}
		Exit( player, true );
		if ( kill && player->health > 0 ) {
			player->Damage( this, this, vec3_origin, "damage_suicide", 1.0f, INVALID_JOINT );
		}
	}
}

void etqwVehicle::CyclePassengerCamera( idPlayer *player ) {
	int index = GetPlayerPosition( player );
	if ( index <= 0 || seats[index].views.Num() < 2 ) {
		return;
	}
	seat_t &seat = seats[index];
	seat.viewIndex = ( seat.viewIndex + 1 ) % seat.views.Num();
	seat.views[ seat.viewIndex ]->OnPlayerSwitched( seat.view, false );
	if ( gameLocal.userInfo[ player->entityNumber ].GetBool( "ui_rememberCameraMode" ) ) {
		vehicleScript->positions[ index ].oldCameraMode[ player->entityNumber ] = seat.viewIndex;
	}
}

void Etqw_VehicleClientLeft( int clientNum ) {
	int num = declManager->GetNumDecls( DECL_ETQW_VEHICLESCRIPT );
	for ( int i = 0; i < num; i++ ) {
		const idDeclEtqwVehicleScript *script = static_cast<const idDeclEtqwVehicleScript *>( declManager->DeclByIndex( DECL_ETQW_VEHICLESCRIPT, i, false ) );
		for ( int j = 0; j < script->positions.Num(); j++ ) {
			script->positions[ j ].oldCameraMode[ clientNum ] = -1;
		}
	}
}

bool etqwVehicle::GetPassengerView( idPlayer *player, idVec3 &origin, idMat3 &axis, float fovX, float fovY, bool &thirdPerson ) {
	int index = GetPlayerPosition( player );
	if ( index <= 0 || seats[index].views.Num() == 0 ) {
		return false;
	}
	seat_t &seat = seats[index];
	etqwVehicleView *view = seat.views[ seat.viewIndex ];
	thirdPerson = view->GetParms().thirdPerson || !idStr::Icmpn( view->GetParms().type, "smooth", 6 );
	idAngles delta = ( player->viewAngles - seat.playerAngles ).Normalize180();
	idAngles oldAngles = seat.view.viewAngles;
	seat.view.topHat = gameLocal.userInfo[ player->entityNumber ].GetBool( "ui_drivingCameraFreelook" ) != ( ( player->usercmd.flags & UCF_TOPHAT ) != 0 );
	seat.view.viewAngles += delta;
	seat.view.viewAngles.roll = 0.0f;
	view->ClampViewAngles( seat.view, seat.view.viewAngles, oldAngles );
	player->SetViewAngles( ang_zero );
	seat.playerAngles = player->viewAngles;
	view->CalculateViewPos( seat.view, origin, axis, fovX, fovY );
	seat.view.lastOrigin = origin;
	seat.view.lastAxis = axis;
	return true;
}

void etqwVehicle::UpdateSeatRiders( void ) {
	for ( int i = 1; i < seats.Num(); i++ ) {
		seat_t &seat = seats[i];
		idPlayer *player = seat.player.GetEntity();
		if ( player == NULL || !seat.showPlayer || seat.riderState == 0 ) {
			continue;
		}
		seat.riderState = 0;
		idAnimator *anim = player->GetAnimator();
		int a = anim->GetAnim( RiderIdleAnim( seat.playerAnim ) );
		if ( a ) {
			anim->CycleAnim( ANIMCHANNEL_TORSO, a, gameLocal.time, 200 );
			anim->CycleAnim( ANIMCHANNEL_LEGS, a, gameLocal.time, 200 );
		}
	}
}

void etqwVehicle::MoveRiders( void ) {
	for ( int i = 0; i < seats.Num(); i++ ) {
		idPlayer *player = i == 0 ? driver.GetEntity() : GetPositionPlayer( i );
		if ( player == NULL || player->GetBindMaster() != this ) {
			continue;
		}
		player->GetPhysics()->Evaluate( gameLocal.msec, gameLocal.time );
		player->GetPhysics()->SetLinearVelocity( vec3_origin );
	}
}

ETQW_OBJECT_EVENT( etqwVehicle, getNumPositions ) {
	etqwScript::sdProgram::ReturnFloat( (float)self->GetNumPositions() );
}

ETQW_OBJECT_EVENT( etqwVehicle, getPositionPlayer ) {
	etqwScript::sdProgram::ReturnEntity( self->GetPositionPlayer( etqwScript::EventArgInt( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwVehicle, isEmpty ) {
	etqwScript::sdProgram::ReturnBoolean( self->IsEmpty() );
}

ETQW_OBJECT_EVENT( etqwVehicle, swapPosition ) {
	if ( gameLocal.isClient ) {
		return;
	}
	idEntity *other = etqwScript::EventArgEntity( args, 0 );
	if ( other != NULL && other->IsType( idPlayer::Type ) ) {
		self->SwapPosition( static_cast<idPlayer *>( other ) );
	}
}

ETQW_OBJECT_EVENT( etqwVehicle, selectVehicleWeapon ) {
	idEntity *other = etqwScript::EventArgEntity( args, 0 );
	if ( other != NULL && other->IsType( idPlayer::Type ) ) {
		self->SelectWeaponByName( static_cast<idPlayer *>( other ), etqwScript::EventArgString( args, 1 ) );
	}
}

ETQW_OBJECT_EVENT( etqwVehicle, getNumVehicleWeapons ) {
	etqwScript::sdProgram::ReturnFloat( (float)self->GetNumWeapons() );
}

ETQW_OBJECT_EVENT( etqwVehicle, getVehicleWeapon ) {
	etqwVehicleWeapon *weapon = self->GetWeapon( etqwScript::EventArgInt( args, 0 ) );
	etqwScript::sdProgram::ReturnObject( weapon != NULL ? weapon->GetEtqwScriptObject() : NULL );
}

ETQW_OBJECT_EVENT( etqwVehicle, isWeaponEMPed ) {
	etqwScript::sdProgram::ReturnBoolean( gameLocal.time < self->weaponEmpEndTime );
}

ETQW_OBJECT_EVENT( etqwVehicle, isWeaponDisabled ) {
	etqwScript::sdProgram::ReturnBoolean( self->weaponsDisabled );
}

ETQW_OBJECT_EVENT( etqwVehicle, setWeaponDisabled ) {
	self->weaponsDisabled = etqwScript::EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( etqwVehicle, setImmobilized ) {
	self->immobilized = etqwScript::EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( etqwVehicle, isTeleporting ) {
	etqwScript::sdProgram::ReturnBoolean( false );
}

bool Etqw_PlayerVehicleSwapPosition( idPlayer *player ) {
	idEntity *master = player->GetBindMaster();
	if ( !master || !master->IsType( etqwVehicle::Type ) ) {
		return false;
	}
	static_cast<etqwVehicle *>( master )->SwapPosition( player );
	return true;
}

bool Etqw_PlayerVehicleSelectWeapon( idPlayer *player, int index ) {
	idEntity *master = player->GetBindMaster();
	if ( !master || !master->IsType( etqwVehicle::Type ) ) {
		return false;
	}
	static_cast<etqwVehicle *>( master )->SelectWeapon( player, index );
	return true;
}

void Etqw_DamageVehicleParts( idEntity *ent, idEntity *attacker, float damage, bool noScale, bool checkTeam, const trace_t &collision ) {
	if ( ent == NULL || !ent->IsType( etqwVehicle::Type ) ) {
		return;
	}
	if ( checkTeam && attacker != NULL && attacker != ent ) {
		etqwGameRules *rules = Etqw_GetRules();
		bool warmup = rules != NULL && rules->GetState() == etqwGameRules::GS_WARMUP;
		if ( !warmup && Etqw_EntityAllegiance( ent, attacker ) == 0 ) {
			return;
		}
	}
	static_cast< etqwVehicle * >( ent )->DamageParts( attacker, damage, noScale, collision );
}

float Etqw_VehicleArmorScale( const idEntity *ent ) {
	if ( ent == NULL || !ent->IsType( etqwVehicle::Type ) ) {
		return 1.0f;
	}
	return 1.0f - static_cast< const etqwVehicle * >( ent )->armor;
}

etqwVehicleWeapon *etqwVehicle::GetActiveWeapon( const idPlayer *player ) const {
	int index = GetPlayerPosition( player );
	if ( index < 0 || seats[index].weaponIndex < 0 || seats[index].weaponIndex >= seats[index].weapons.Num() ) {
		return NULL;
	}
	return weaponList[ seats[index].weapons[ seats[index].weaponIndex ] ];
}
