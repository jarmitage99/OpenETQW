#include "sys/platform.h"
#include "Player.h"
#include "Game_local.h"

#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwVehicleWeapon.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_Program.h"
#include "etqw/script/Script_Thread.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"

using etqwScript::sdProgram;
using etqwScript::EventArgString;
using etqwScript::EventArgVector;
using etqwScript::EventArgBool;

CLASS_DECLARATION( idClass, etqwVehicleWeapon )
END_CLASS

etqwVehicleWeapon::etqwVehicleWeapon( void ) {
	vehicle = NULL;
	position = 0;
	scriptObject = NULL;
	thread = NULL;
	hasAimer = false;
	manualTarget = false;
	manualTargetPos.Zero();
}

etqwVehicleWeapon::~etqwVehicleWeapon( void ) {
	if ( etqwScript::gameProgram == NULL ) {
		return;
	}
	if ( thread != NULL ) {
		thread->EndThread();
	}
	if ( scriptObject != NULL ) {
		etqwScript::sdScriptHelper helper;
		scriptObject->CallNonBlockingScriptEvent( scriptObject->GetDestructor(), helper );
	}
	if ( thread != NULL ) {
		etqwScript::gameProgram->FreeThread( thread );
		thread = NULL;
	}
	if ( scriptObject != NULL ) {
		etqwScript::gameProgram->FreeScriptObject( scriptObject );
		scriptObject = NULL;
	}
}

bool etqwVehicleWeapon::Setup( etqwVehicle* _vehicle, int _position, const idDict& weaponParms, const etqwVehicleWeaponInfo_t& info ) {
	vehicle = _vehicle;
	position = _position;
	parms = weaponParms;
	name = parms.GetString( "weapon_name" );
	if ( !info.type.Icmp( "sdVehicleWeaponFixedMinigun" ) ) {
		hasAimer = aimer.Init( vehicle, parms, info.clampYaw, info.clampPitch );
	}
	const char* typeName = parms.GetString( "scriptobject" );
	if ( etqwScript::gameProgram == NULL || typeName[ 0 ] == '\0' ) {
		return true;
	}
	scriptObject = etqwScript::gameProgram->AllocScriptObject( this, typeName );
	if ( scriptObject == NULL ) {
		gameLocal.Warning( "vehicle weapon '%s': no script object '%s'", name.c_str(), typeName );
		return true;
	}
	thread = static_cast< etqwScript::idThread* >( etqwScript::gameProgram->CreateThread() );
	thread->SetName( va( "%s_%s", vehicle->GetName(), name.c_str() ) );
	thread->ManualDelete();
	thread->ManualControl();
	etqwScript::sdScriptHelper h1, h2;
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetSyncFunc(), h1 );
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetPreConstructor(), h2 );
	const etqwScript::sdProgram::sdFunction* constructor = scriptObject->GetConstructor();
	if ( constructor != NULL ) {
		thread->CallFunction( scriptObject, constructor );
		thread->Execute();
	}
	return true;
}

idPlayer* etqwVehicleWeapon::GetPlayer( void ) const {
	return vehicle != NULL ? vehicle->GetWeaponPlayer( this ) : NULL;
}

void etqwVehicleWeapon::OnPlayerChanged( void ) {
	if ( scriptObject == NULL ) {
		return;
	}
	idPlayer* player = GetPlayer();
	etqwScript::sdScriptHelper helper;
	helper.Push( player != NULL ? player->GetEtqwScriptObject() : NULL );
	scriptObject->CallNonBlockingScriptEvent( scriptObject->GetFunction( "OnSetPlayer" ), helper );
}

void etqwVehicleWeapon::SetState( const char* state ) {
	if ( scriptObject == NULL || thread == NULL ) {
		return;
	}
	if ( scriptObject->GetFunction( state ) == NULL ) {
		gameLocal.Warning( "vehicle weapon '%s': no state '%s'", name.c_str(), state );
		return;
	}
	idealState = state;
	thread->DoneProcessing();
}

void etqwVehicleWeapon::SetTarget( const idVec3& target, bool enabled ) {
	manualTarget = enabled;
	manualTargetPos = target;
}

void etqwVehicleWeapon::UpdateScript( void ) {
	if ( thread == NULL ) {
		return;
	}
	for ( int i = 0; i < 20; i++ ) {
		if ( idealState.Length() ) {
			thread->CallFunction( scriptObject, scriptObject->GetFunction( idealState ) );
			idealState.Clear();
		}
		if ( thread->IsWaiting() ) {
			return;
		}
		if ( !thread->Execute() && !idealState.Length() ) {
			return;
		}
		if ( !idealState.Length() ) {
			return;
		}
	}
}

bool etqwVehicleWeapon::Update( float msec ) {
	UpdateScript();
	if ( !hasAimer ) {
		return false;
	}
	idVec3 origin;
	idMat3 axis;
	if ( manualTarget ) {
		aimer.SetTarget( manualTargetPos );
	} else if ( GetPlayer() != NULL && vehicle->GetPositionViewRay( position, origin, axis ) ) {
		trace_t trace;
		gameLocal.clip.TracePoint( trace, origin, origin + 4096.0f * axis[ 0 ], CONTENTS_SOLID | CONTENTS_OPAQUE, vehicle );
		aimer.SetTarget( trace.endpos );
	} else {
		aimer.ClearTarget();
	}
	return aimer.Update( msec );
}

ETQW_OBJECT_EVENT( etqwVehicleWeapon, getKey ) {
	sdProgram::ReturnString( self->GetParms().GetString( EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwVehicleWeapon, getFloatKey ) {
	sdProgram::ReturnFloat( self->GetParms().GetFloat( EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwVehicleWeapon, getIntKey ) {
	sdProgram::ReturnFloat( static_cast< float >( self->GetParms().GetInt( EventArgString( args, 0 ) ) ) );
}

ETQW_OBJECT_EVENT( etqwVehicleWeapon, getVectorKey ) {
	sdProgram::ReturnVector( self->GetParms().GetVector( EventArgString( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( etqwVehicleWeapon, getKeyWithDefault ) {
	sdProgram::ReturnString( self->GetParms().GetString( EventArgString( args, 0 ), EventArgString( args, 1 ) ) );
}

ETQW_OBJECT_EVENT( etqwVehicleWeapon, getFloatKeyWithDefault ) {
	sdProgram::ReturnFloat( self->GetParms().GetFloat( EventArgString( args, 0 ), va( "%f", etqwScript::EventArgFloat( args, 1 ) ) ) );
}

ETQW_OBJECT_EVENT( etqwVehicleWeapon, getVehicle ) {
	sdProgram::ReturnEntity( self->GetVehicle() );
}

ETQW_OBJECT_EVENT( etqwVehicleWeapon, getPlayer ) {
	sdProgram::ReturnEntity( self->GetPlayer() );
}

ETQW_OBJECT_EVENT( etqwVehicleWeapon, setState ) {
	self->SetState( EventArgString( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwVehicleWeapon, setTarget ) {
	self->SetTarget( EventArgVector( args, 0 ), EventArgBool( args, 1 ) );
}
