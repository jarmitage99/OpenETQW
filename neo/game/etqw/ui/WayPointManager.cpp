#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/UserInterfaceTypes.h"

#include "etqw/ui/WayPointManager.h"

#include "etqw/ui/WorldToScreen.h"
#include "Player.h"

sdWayPoint::sdWayPoint( void ) {
	_activeNode.SetOwner( this );

	Clear();
}

void sdWayPoint::Clear( void ) {
	_flags					= 0;
	_activeTime				= 0;
	_highlightActiveTime	= 0;
	_fixedBounds[ 0 ]	= idVec3( -8.f, -8.f, -8.f );
	_fixedBounds[ 1 ]	= idVec3( 8.f, 8.f, 8.f );
	_text					= L"";
	_fixedLocation			= vec3_origin;
	_iconOffset				= vec3_origin;
	_material				= NULL;
	_offScreenMaterial		= NULL;
	_owner					= NULL;
	_range					= 1024.f;

	_shouldCheckLineOfSight	= true;
	_isVisible				= true;
	_selected				= -1;
	_flashEndTime			= -1;

	_activeNode.Remove();
	sdWayPointManager::GetInstance().RemoveWayPoint( this );
}

void sdWayPoint::Init( void ) {
}

void sdWayPoint::Update( void ) {
	_isVisible = true;
}

const idBounds& sdWayPoint::GetBounds( void ) const {
	static idBounds emptyBounds = idBounds( vec3_zero );
	if ( _flags & WF_FIXEDSIZE ) {
		return _fixedBounds;
	}
	if ( _owner.IsValid() ) {
		if ( _flags & WF_RENDERMODEL ) {
			return _owner->GetRenderEntity()->bounds;
		}
		return UI_GetWayPointBounds( _owner );
	}
	return emptyBounds;
}

const idVec3 sdWayPoint::GetPosition( void ) const {
	if ( _flags & WF_FIXEDPOSITION ) {
		return _fixedLocation + _iconOffset;
	}

	if ( _owner->GetRenderEntity() != NULL ) {
		return _owner->GetRenderEntity()->origin + _iconOffset;
	}

	return UI_GetWayPointOrigin( _owner ) + _iconOffset;
}

const idVec3 sdWayPoint::GetBracketPosition( void ) const {
	if ( _flags & WF_FIXEDPOSITION ) {
		return _fixedLocation;
	}

	if ( _owner->GetRenderEntity() != NULL ) {
		return _owner->GetRenderEntity()->origin;
	}

	return UI_GetWayPointOrigin( _owner );
}

const idMat3& sdWayPoint::GetOrientation( void ) const {
	if ( _flags & WF_FIXEDPOSITION ) {
		return mat3_identity;
	}

	const renderEntity_t* rEnt = _owner->GetRenderEntity();
	if ( rEnt != NULL ) {
		return rEnt->axis;
	}

	return UI_GetWayPointAxis( _owner );
}

void sdWayPoint::SetBounds( const idBounds& bounds ) {
	_fixedBounds = bounds;
	_flags |= WF_FIXEDSIZE;
}

void sdWayPoint::SetOrigin( const idVec3& org ) {
	_fixedLocation = org;
	_flags |= WF_FIXEDPOSITION;
}

void sdWayPoint::SetIconOffset( const idVec3& offset ) {
	_iconOffset = offset;
}

void sdWayPoint::SetOwner( idEntity* owner ) {
	_owner = owner;

	if ( owner == NULL ) {
		gameLocal.Warning( "sdWayPoint::SetOwner NULL owner" );
		return;
	}

	idVec3 offset = owner->spawnArgs.GetVector( "waypoint_offset", "0 0 64" );
	SetIconOffset( offset );
}

float sdWayPoint::GetActiveFraction( void ) const {
	if ( IsActive() ) {
		if ( gameLocal.time > _activeTime ) {
			return 1.f;
		}
		return 1.f - ( ( _activeTime - gameLocal.time ) / ( float )ACTIVATE_TIME );
	}
	int timeSince = gameLocal.time - _activeTime;
	if ( timeSince > ACTIVATE_TIME ) {
		return 0.f;
	}
	return 1.f - ( ( timeSince ) / ( float )ACTIVATE_TIME );
}

void sdWayPoint::MakeActive( void ) {
	float active = GetActiveFraction();
	_activeTime = gameLocal.time + ( ( 1.f - active ) * ACTIVATE_TIME );
	_flags |= WF_ACTIVE;
}

void sdWayPoint::MakeInActive( void ) {
	float active = GetActiveFraction();
	_activeTime = gameLocal.time - ( ( 1.f - active ) * ACTIVATE_TIME );
	_flags &= ~WF_ACTIVE;
}

float sdWayPoint::GetHighLightActiveFraction( void ) const {
	if ( IsHighlightActive() ) {
		if ( gameLocal.time > _highlightActiveTime ) {
			return 1.f;
		}
		return 1.f - ( ( _highlightActiveTime - gameLocal.time ) / ( float )ACTIVATE_TIME );
	}
	int timeSince = gameLocal.time - _highlightActiveTime;
	if ( timeSince > ACTIVATE_TIME ) {
		return 0.f;
	}
	return 1.f - ( ( timeSince ) / ( float )ACTIVATE_TIME );
}

void sdWayPoint::MakeHighlightActive( void ) {
	float active = GetHighLightActiveFraction();
	_highlightActiveTime = gameLocal.time + ( ( 1.f - active ) * ACTIVATE_TIME );
	_flags |= WF_HIGHLIGHTACTIVE;
}

void sdWayPoint::MakeHighlightInActive( void ) {
	float active = GetHighLightActiveFraction();
	_highlightActiveTime = gameLocal.time - ( ( 1.f - active ) * ACTIVATE_TIME );
	_flags &= ~WF_HIGHLIGHTACTIVE;
}

void sdWayPoint::SetRange( float range ) {
	_range = range;
}

void sdWayPoint::SetMaterial( const idMaterial* material ) {
	_material = material;
}

void sdWayPoint::SetOffScreenMaterial( const idMaterial* material ) {
	_offScreenMaterial = material;
}

void sdWayPoint::UseRenderModel( void ) {
	_flags |= WF_RENDERMODEL;
}

void sdWayPoint::SetBracketed( bool bracketed ) {
	if ( bracketed ) {
		_flags |= WF_BRACKETED;
	} else {
		_flags &= ~WF_BRACKETED;
	}
}

sdWayPointManagerLocal::sdWayPointManagerLocal( void ) {
	_forceShowWayPoints = false;
}

sdWayPointManagerLocal::~sdWayPointManagerLocal( void ) {
}

sdWayPoint* sdWayPointManagerLocal::AllocWayPoint( void ) {
	if ( uiGame.IsDedicated() ) {
		return NULL;
	}

	sdWayPoint* wayPoint = _allocator.Alloc();

	AddWayPoint( wayPoint );
	wayPoint->Init();

	return wayPoint;
}

void sdWayPointManagerLocal::Think( void ) {
	UpdateActive();
	UpdateWayPoints();
}

void sdWayPointManagerLocal::UpdateActive( void ) {
	if ( ( gameLocal.time - _lastActiveUpdate ) < SEC2MS( 0.25f ) ) {
		return;
	}
	_lastActiveUpdate = gameLocal.time;

	idPlayer* viewPlayer = uiGame.GetLocalViewPlayer();
	if ( !viewPlayer || viewPlayer->GetRenderView() == NULL ) {
		return;
	}

	const renderView_t& view = *viewPlayer->GetRenderView();

	int worldZoneIndex = Etqw_WorldPlayZoneIndex( view.vieworg );

	for ( int i = 0; i < _wayPoints.Num(); i++ ) {
		sdWayPoint* wayPoint = _wayPoints[ i ];

		bool shouldBeActive = true;

		do {
			if ( !wayPoint->IsValid() ) {
				shouldBeActive = false;
				break;
			}
			if ( !wayPoint->IsAlwaysActive() ) {
				if ( ( wayPoint->GetPosition() - view.vieworg ).LengthSqr() > Square( wayPoint->GetRange() ) ) {
					shouldBeActive = false;
					break;
				}
			}

			if ( Etqw_WorldPlayZoneIndex( wayPoint->GetPosition() ) != worldZoneIndex ) {
				shouldBeActive = false;
				break;
			}

		} while ( false );

		if ( shouldBeActive ) {
			if ( !wayPoint->IsActive() ) {
				wayPoint->MakeActive();
				wayPoint->GetActiveNode().AddToEnd( _activeWayPoints );
			}
		} else {
			if ( wayPoint->IsActive() ) {
				wayPoint->MakeInActive();
			}

			if ( wayPoint->GetActiveFraction() <= 0.f ) {
				wayPoint->GetActiveNode().Remove();
			}
		}
	}
}

void sdWayPointManagerLocal::UpdateWayPoints( void ) {
	if ( _wayPoints.Num() == 0 ) {
		return;
	}

	int firstUpdateIndex = ( _lastUpdatedWayPointIndex + 1 ) % _wayPoints.Num();
	int numUpdated = 0;
	sdWayPoint* firstUpdated = NULL;
	for ( int i = firstUpdateIndex; numUpdated < 2; i = ( i + 1 ) % _wayPoints.Num(), numUpdated++ ) {

		sdWayPoint* wayPoint = _wayPoints[ i ];
		if ( firstUpdated == NULL ) {
			firstUpdated = wayPoint;
		} else if ( numUpdated > 0 && firstUpdated == wayPoint ) {

			break;
		}

		wayPoint->Update();
		_lastUpdatedWayPointIndex = i;

		if ( _wayPoints.Num() == 0 ) {
			break;
		}

		int newI = i % _wayPoints.Num();

		sdWayPoint* newWayPoint = _wayPoints[ newI ];
		if ( newWayPoint != wayPoint && newI == i ) {

			i--;
		}
	}
}

void sdWayPointManagerLocal::Init( void ) {
	_lastActiveUpdate = 0;
	_lastUpdatedWayPointIndex = -1;

	while ( _wayPoints.Num() > 0 ) {
		FreeWayPoint( _wayPoints[ 0 ] );
	}
}

void sdWayPointManagerLocal::FreeWayPoint( sdWayPoint* wayPoint ) {
	wayPoint->Clear();
	_allocator.Free( wayPoint );
}

void sdWayPointManagerLocal::AddWayPoint( sdWayPoint* way ) {
	assert( _wayPoints.FindIndex( way ) == -1 );

	_wayPoints.Append( way );
}

void sdWayPointManagerLocal::RemoveWayPoint( sdWayPoint* way ) {
	_wayPoints.RemoveFast( way );
}
