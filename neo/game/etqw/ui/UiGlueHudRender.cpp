#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/UiGame.h"
#include "etqw/EtqwAtmosphere.h"
#include "Player.h"

void UI_DrawLocalPlayerAttitude( sdUserInterfaceLocal* ui, float x, float y, float w, float h ) {
	idPlayer* viewPlayer = uiGame.GetLocalViewPlayer();
	if ( !viewPlayer ) {
		return;
	}

	idEntity* transport = UI_PlayerProxyEntity( viewPlayer );
	if ( transport == NULL || !UI_IsVehicle( transport ) ) {
		return;
	}

	idMat3 rotateAxes;
	idMat3 axes = transport->GetRenderEntity()->axis;

	float sy;
	float cy;
	idMath::SinCos( DEG2RAD( -axes.ToAngles().yaw ), sy, cy );
	rotateAxes[ 0 ].Set( cy, sy, 0.0f );
	rotateAxes[ 1 ].Set( -sy, cy, 0.0f );
	rotateAxes[ 2 ].Set( 0.0f, 0.0f, 1.0f );

	idVec3 up = transport->GetRenderEntity()->axis[ 2 ];
	up *= rotateAxes;

	float swap = up[ 0 ];
	up[ 0 ] = up[ 2 ];
	up[ 2 ] = swap;
	idAngles angles = up.ToAngles();

	float pitch = idMath::AngleNormalize180( angles.pitch );
	float bank = idMath::AngleNormalize180( angles.yaw );

	const idMaterial* pitchMaterial = declHolder.declMaterialType[ transport->spawnArgs.GetString( "mtr_attitude_pitch" ) ];

	idVec2 center( x + w * 0.5f, y + h * 0.5f );
	idVec2 radius( w * 0.5f, h * 0.5f );

	const int NUM_CIRCLE_POINTS = 16;

	sdWinding2D winding;
	int i;
	for ( i = 0; i < NUM_CIRCLE_POINTS; i++ ) {
		float angle = DEG2RAD( ( ( 360.f * i ) / static_cast< float >( NUM_CIRCLE_POINTS ) ) );

		float sa, ca;
		idMath::SinCos( angle, sa, ca );

		winding.AddPoint( center.x + ( ca * radius.x ), center.y + ( sa * radius.y ) );
		winding.SetPointST( i, ( ( ca + 1 ) * 0.5f ), ( ( sa + 1 ) * 0.5f ) - ( 1.0f * ( pitch / 180.f ) ) );
	}

	idVec2 coords;
	coords.Set( 0.5f, 0.5f );
	winding.RotationST( coords, DEG2RAD( bank ) );

	deviceContext->DrawWindingMaterial( winding, pitchMaterial, colorWhite );
}

void UI_DrawPostProcess( sdUserInterfaceLocal* ui, float x, float y, float w, float h ) {
	etqwAtmosphere* currentAtmosphere = etqwAtmosphere::Current();
	if ( currentAtmosphere == NULL ) {
		return;
	}

	idPlayer* player = uiGame.GetLocalViewPlayer();
	if ( !player ) {
		return;
	}

	renderView_t* view = player->GetRenderView();
	if ( !view ) {
		return;
	}

	etqwScript::idScriptObject* object = currentAtmosphere->GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction* updatePostProcessFunction = object != NULL ? object->GetFunction( "OnUpdatePostProcess" ) : NULL;
	if ( updatePostProcessFunction ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( player->GetEtqwScriptObject() );
		object->CallNonBlockingScriptEvent( updatePostProcessFunction, helper );
	}
}
