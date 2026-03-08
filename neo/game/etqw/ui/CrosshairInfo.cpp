#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/CrosshairInfo.h"

const int FADETIME = SEC2MS( 0.5 );
const int FULLTIME = SEC2MS( 0.25f );

sdCrosshairInfo::sdCrosshairInfo( void ) {
	time = 0;
}

bool sdCrosshairInfo::IsValid( void ) const {
	return time >= gameLocal.time;
}

void sdCrosshairInfo::Invalidate( void ) {
	time = 0;
	useTime = 0;
}

idEntity* sdCrosshairInfo::GetEntity( void ) const {
	return owner.GetEntity();
}

void sdCrosshairInfo::SetEntity( idEntity* entity ) {
	owner = entity;
}

void sdCrosshairInfo::Validate( void ) {
	time = gameLocal.time + FADETIME + FULLTIME;
	useTime = gameLocal.time + gameLocal.msec;
}

float sdCrosshairInfo::GetAlpha( void ) const {
	int timeleft = time - gameLocal.time;

	if( timeleft > FADETIME ) {
		return 1.f;
	}

	return timeleft / static_cast< float >( FADETIME );
}
