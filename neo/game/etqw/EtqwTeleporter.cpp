#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "Game_local.h"
#include "Player.h"
#include "physics/Physics_StaticMulti.h"

#include "etqw/EtqwDamage.h"
#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_Program.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"

class etqwTeleporter : public idEntity {
public:
	CLASS_PROTOTYPE( etqwTeleporter );

	void					Spawn( void );
	virtual void			Think( void );

	void					SetTeamEnabled( const char* teamName, bool enabled );
	bool					IsTeamEnabled( int index ) const;
	void					FinishTeleportById( int spawnId );
	void					Latch( idEntity* ent );
	idEntity*				GetViewEntity( void ) const { return viewLocation.GetEntity(); }
	void					SetPlayerTeleporting( idPlayer* player, bool started );
	virtual bool			ClientReceiveEvent( int event, int time, const idBitMsg& msg );

	enum {
		EVENT_PLAYER_TELEPORT = idEntity::EVENT_MAXEVENTS,
		EVENT_MAXEVENTS
	};

private:
	struct teleportParms_t {
		idVec3				location;
		idMat3				orientation;
		idVec3				linearVelocity;
		int					spawnId;
	};

	void					Event_Touch( idEntity* other, trace_t* trace );
	void					OnTouch( idEntity* other, const trace_t& trace );
	void					StartTeleport( const teleportParms_t& parms );
	void					FinishTeleport( const teleportParms_t& parms );

	idPhysics_StaticMulti	staticPhysics;
	idEntityPtr< idEntity >	viewLocation;
	idList< bool >			teamEnabled;
	idList< idEntityPtr< idEntity > > latches;
	idList< teleportParms_t > teleportInfo;
	int						delay;
	idVec3					exitVelocity;
	float					deployReverse;
	float					deployLength;
	float					deployWidth;
	const etqwDamage_t*		telefragDamage;
};

static const idEventDef EV_EtqwFinishTeleport( "<etqwFinishTeleport>", "d" );

static idEntityPtr< etqwTeleporter >	playerTeleporters[ MAX_CLIENTS ];

CLASS_DECLARATION( idEntity, etqwTeleporter )
	EVENT( EV_Touch,				etqwTeleporter::Event_Touch )
	EVENT( EV_EtqwFinishTeleport,	etqwTeleporter::FinishTeleportById )
END_CLASS

void etqwTeleporter::Spawn( void ) {
	BecomeActive( TH_THINK );
	teamEnabled.SetNum( Etqw_NumTeams() );
	for ( int i = 0; i < Etqw_NumTeams(); i++ ) {
		teamEnabled[ i ] = true;
	}
	for ( int i = 0; i < Etqw_NumTeams(); i++ ) {
		const char* names[] = { "gdf", "strogg" };
		etqwTeamInfo* team = i < 2 ? Etqw_FindTeam( names[ i ] ) : NULL;
		if ( team != NULL && team->GetIndex() >= 0 && team->GetIndex() < teamEnabled.Num() ) {
			teamEnabled[ team->GetIndex() ] = spawnArgs.GetBool( va( "%s_starts_enabled", names[ i ] ), "1" );
		}
	}
	delay = spawnArgs.GetInt( "delay" );
	exitVelocity = spawnArgs.GetVector( "velocity_exit", "100 0 0" );
	deployReverse = spawnArgs.GetFloat( "deploy_reverse" );
	deployLength = spawnArgs.GetFloat( "deploy_length" );
	deployWidth = spawnArgs.GetFloat( "deploy_width" );
	telefragDamage = Etqw_FindDamage( spawnArgs.GetString( "dmg_telefrag" ) );
	viewLocation = gameLocal.FindEntity( spawnArgs.GetString( "view_entity" ) );

	const char* triggerModel = spawnArgs.GetString( "cm_trigger" );
	staticPhysics.SetSelf( this );
	staticPhysics.SetClipModel( GetPhysics()->GetClipModel() != NULL ? new idClipModel( GetPhysics()->GetClipModel() ) : NULL, 1.0f );
	if ( triggerModel[ 0 ] != '\0' ) {
		idClipModel* trigger = new idClipModel( triggerModel );
		trigger->SetContents( CONTENTS_TRIGGER );
		staticPhysics.SetClipModel( trigger, 1.0f, 1 );
	}
	staticPhysics.SetOrigin( GetPhysics()->GetOrigin() );
	staticPhysics.SetAxis( GetPhysics()->GetAxis() );
	SetPhysics( &staticPhysics );
}

void etqwTeleporter::SetTeamEnabled( const char* teamName, bool enabled ) {
	etqwTeamInfo* team = Etqw_FindTeam( teamName );
	if ( team == NULL || team->GetIndex() < 0 || team->GetIndex() >= teamEnabled.Num() ) {
		gameLocal.Error( "sdTeleporter: unknown team '%s'", teamName );
		return;
	}
	teamEnabled[ team->GetIndex() ] = enabled;
}

bool etqwTeleporter::IsTeamEnabled( int index ) const {
	return index < 0 || index >= teamEnabled.Num() || teamEnabled[ index ];
}

void etqwTeleporter::Think( void ) {
	for ( int i = 0; i < latches.Num(); ) {
		idEntity* ent = latches[ i ].GetEntity();
		if ( ent == NULL ) {
			latches.RemoveIndex( i );
			continue;
		}
		if ( GetPhysics()->GetNumClipModels() < 2 ) {
			i++;
			continue;
		}
		idClipModel* triggerCM = GetPhysics()->GetClipModel( 1 );
		int contents = 0;
		for ( int j = 0; j < ent->GetPhysics()->GetNumClipModels(); j++ ) {
			idClipModel* otherCM = ent->GetPhysics()->GetClipModel( j );
			if ( otherCM == NULL ) {
				continue;
			}
			contents |= gameLocal.clip.ContentsModel( otherCM->GetOrigin(), otherCM, otherCM->GetAxis(), -1, triggerCM->Handle(), triggerCM->GetOrigin(), triggerCM->GetAxis() );
		}
		if ( !contents ) {
			latches.RemoveIndex( i );
			continue;
		}
		i++;
	}
	if ( latches.Num() == 0 ) {
		BecomeInactive( TH_THINK );
	}
}

void etqwTeleporter::Latch( idEntity* ent ) {
	latches.Alloc() = ent;
	BecomeActive( TH_THINK );
}

void etqwTeleporter::Event_Touch( idEntity* other, trace_t* trace ) {
	OnTouch( other, *trace );
}

static bool AllowTeleport( idEntity* ent ) {
	if ( ent->IsType( idPlayer::Type ) ) {
		idPlayer* player = static_cast< idPlayer* >( ent );
		return player->health > 0 && !player->spectating && player->GetBindMaster() == NULL;
	}
	return ent->IsType( etqwVehicle::Type );
}

void etqwTeleporter::OnTouch( idEntity* other, const trace_t& trace ) {
	if ( gameLocal.isClient ) {
		return;
	}
	if ( trace.c.id != 1 || targets.Num() == 0 || targets[ 0 ].GetEntity() == NULL ) {
		return;
	}
	bool teamValid = true;
	if ( other->etqwGameTeam != NULL && !IsTeamEnabled( other->etqwGameTeam->GetIndex() ) ) {
		teamValid = false;
		if ( other->IsType( idPlayer::Type ) && Etqw_PlayerIsDisguised( static_cast< idPlayer* >( other ) ) ) {
			etqwTeamInfo* disguiseTeam = Etqw_PlayerDisguiseTeam( static_cast< idPlayer* >( other ) );
			if ( disguiseTeam != NULL && IsTeamEnabled( disguiseTeam->GetIndex() ) ) {
				teamValid = true;
			}
		}
	}
	if ( !teamValid || !AllowTeleport( other ) ) {
		return;
	}
	for ( int i = 0; i < latches.Num(); i++ ) {
		if ( latches[ i ].GetEntity() == other ) {
			return;
		}
	}
	const idMat3& myAxes = GetPhysics()->GetAxis();
	if ( other->GetPhysics()->GetLinearVelocity() * myAxes[ 0 ] > 0.0f ) {
		return;
	}
	Latch( other );

	idEntity* targetEntity = targets[ 0 ].GetEntity();
	idVec3 targetPosition = targetEntity->GetPhysics()->GetOrigin();
	idMat3 targetAxes = targetEntity->GetPhysics()->GetAxis();

	etqwTeleporter* targetTeleporter = NULL;
	for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent->IsType( etqwTeleporter::Type ) && ent->GetPhysics()->GetAbsBounds().ContainsPoint( targetPosition ) ) {
			targetTeleporter = static_cast< etqwTeleporter* >( ent );
		}
	}
	if ( targetTeleporter != NULL ) {
		targetTeleporter->Latch( other );
	}

	bool shouldTraceDown = false;
	bool shouldOrientToRamp = false;
	bool shouldOrientBackTrace = true;
	float traceDownOffset = 0.0f;
	if ( other->IsType( etqwVehicle::Type ) ) {
		idStr control = other->spawnArgs.GetString( "vehicle_control" );
		const char* spawnClass = other->spawnArgs.GetString( "spawnclass" );
		if ( !control.Icmp( "desecrator" ) ) {
			shouldTraceDown = true;
			shouldOrientToRamp = true;
			traceDownOffset = 64.0f;
		} else if ( !control.Icmp( "wheeled" ) || !control.Icmp( "husky" ) || !control.Icmp( "hog" ) || !control.Icmp( "trojan" ) || !control.Icmp( "platypus" ) || !control.Icmp( "titan" ) || !control.Icmp( "mcp" ) ) {
			shouldTraceDown = true;
			shouldOrientToRamp = true;
		} else if ( !control.Icmp( "walker" ) ) {
			shouldTraceDown = true;
			shouldOrientBackTrace = false;
		}
		if ( !idStr::Icmp( spawnClass, "sdJetPack" ) ) {
			shouldTraceDown = true;
		}
	}
	if ( other->IsType( idPlayer::Type ) ) {
		shouldTraceDown = true;
	}

	if ( shouldOrientToRamp ) {
		trace_t downTrace;
		gameLocal.clip.TracePoint( downTrace, targetPosition + idVec3( 0.0f, 0.0f, 128.0f ), targetPosition - idVec3( 0.0f, 0.0f, 512.0f ), CONTENTS_MOVEABLECLIP, NULL );
		idMat3 newTargetAxes;
		newTargetAxes[ 2 ] = downTrace.c.normal;
		newTargetAxes[ 1 ] = newTargetAxes[ 2 ].Cross( targetAxes[ 0 ] );
		newTargetAxes[ 1 ].Normalize();
		newTargetAxes[ 0 ] = newTargetAxes[ 1 ].Cross( newTargetAxes[ 2 ] );
		newTargetAxes[ 0 ].Normalize();
		targetAxes = newTargetAxes;
	}
	const idBounds& bounds = other->GetPhysics()->GetBounds();
	if ( shouldTraceDown ) {
		trace_t downTrace;
		idTraceModel boundsTrm( bounds );
		idClipModel boundsModel( boundsTrm );
		gameLocal.clip.Translation( downTrace, targetPosition + idVec3( 0.0f, 0.0f, 128.0f ), targetPosition - idVec3( 0.0f, 0.0f, 512.0f ), &boundsModel,
			shouldOrientToRamp ? targetAxes : mat3_identity, CONTENTS_MOVEABLECLIP, NULL );
		targetPosition = downTrace.endpos + idVec3( 0.0f, 0.0f, traceDownOffset );
	}
	if ( targetTeleporter != NULL && targetTeleporter->GetPhysics()->GetNumClipModels() > 1 ) {
		trace_t backTrace;
		idClipModel* triggerCM = targetTeleporter->GetPhysics()->GetClipModel( 1 );
		idTraceModel boundsTrm( bounds );
		idClipModel boundsModel( boundsTrm );
		idVec3 endTraceBack = targetPosition;
		idVec3 startTraceBack = endTraceBack + 1024.0f * targetAxes[ 0 ];
		gameLocal.clip.TranslationModel( backTrace, startTraceBack, endTraceBack, &boundsModel, shouldOrientBackTrace ? targetAxes : mat3_identity, -1,
			triggerCM->Handle(), triggerCM->GetOrigin(), triggerCM->GetAxis() );
		if ( backTrace.fraction < 1.0f ) {
			targetPosition = backTrace.endpos + 32.0f * targetAxes[ 0 ];
		}
	}

	teleportParms_t parms;
	parms.location = targetPosition;
	parms.orientation = targetAxes;
	parms.linearVelocity = exitVelocity * targetAxes;
	parms.spawnId = gameLocal.GetSpawnId( other );
	const idMat3& otherAxes = other->GetPhysics()->GetAxis();
	if ( otherAxes[ 0 ] * myAxes[ 0 ] > 0.7f ) {
		parms.orientation[ 0 ] *= -1.0f;
		parms.orientation[ 1 ] *= -1.0f;
	}
	gameLocal.Printf( "teleporter %s: %s to %s\n", GetName(), other->GetName(), parms.location.ToString( 0 ) );
	if ( delay > 0 ) {
		StartTeleport( parms );
		return;
	}
	FinishTeleport( parms );
}

void etqwTeleporter::StartTeleport( const teleportParms_t& parms ) {
	idEntity* ent = gameLocal.entities[ parms.spawnId & ( ( 1 << GENTITYNUM_BITS ) - 1 ) ];
	if ( ent == NULL || gameLocal.GetSpawnId( ent ) != parms.spawnId ) {
		return;
	}
	idEntity* storage = gameLocal.FindEntity( spawnArgs.GetString( "storage_entity" ) );
	if ( storage != NULL ) {
		ent->SetOrigin( storage->GetPhysics()->GetOrigin() );
		ent->SetAxis( mat3_identity );
	}
	ent->GetPhysics()->SetLinearVelocity( vec3_zero );
	if ( ent->IsType( idPlayer::Type ) ) {
		SetPlayerTeleporting( static_cast< idPlayer* >( ent ), true );
	}
	teleportInfo.Append( parms );
	PostEventMS( &EV_EtqwFinishTeleport, delay, parms.spawnId );
}

void etqwTeleporter::FinishTeleportById( int spawnId ) {
	for ( int i = 0; i < teleportInfo.Num(); i++ ) {
		if ( teleportInfo[ i ].spawnId == spawnId ) {
			teleportParms_t parms = teleportInfo[ i ];
			teleportInfo.RemoveIndex( i );
			FinishTeleport( parms );
			return;
		}
	}
	gameLocal.Warning( "sdTeleporter::Event_FinishTeleport Failed To Find Entry For SpawnId %d", spawnId );
}

void etqwTeleporter::FinishTeleport( const teleportParms_t& parms ) {
	idEntity* ent = gameLocal.entities[ parms.spawnId & ( ( 1 << GENTITYNUM_BITS ) - 1 ) ];
	if ( ent == NULL || gameLocal.GetSpawnId( ent ) != parms.spawnId ) {
		return;
	}
	idVec3 portLocation = parms.location;
	bool teleFragSelf = false;
	idPhysics* phys = ent->GetPhysics();
	bool deployZone = ent->IsType( idPlayer::Type ) || !idStr::Icmp( ent->spawnArgs.GetString( "spawnclass" ), "sdJetPack" );
	if ( deployZone && targets.Num() > 0 && targets[ 0 ].GetEntity() != NULL ) {
		int clipMask = phys->GetClipMask();
		if ( gameLocal.clip.Contents( parms.location + idVec3( 0.0f, 0.0f, 4.0f ), phys->GetClipModel(), mat3_identity, clipMask, this ) ) {
			bool foundClear = false;
			idEntity* targetEntity = targets[ 0 ].GetEntity();
			const idVec3& targetPosition = targetEntity->GetPhysics()->GetOrigin();
			const idMat3& targetAxes = targetEntity->GetPhysics()->GetAxis();
			idVec3 xAxis = targetAxes[ 0 ];
			idVec3 yAxis = targetAxes[ 1 ];
			xAxis.z = 0.0f;
			yAxis.z = 0.0f;
			xAxis.Normalize();
			yAxis.Normalize();
			idBounds bounds = phys->GetBounds();
			float step = ( bounds[ 1 ] - bounds[ 0 ] ).Length() * 0.7071f;
			float yStart = -0.5f * deployWidth;
			float yEnd = yStart + deployWidth + step * 0.5f;
			float xStart = -deployReverse;
			float xEnd = xStart + deployLength;
			for ( int pass = 0; pass < 2 && !foundClear; pass++ ) {
				float offset = pass * step * 0.5f;
				for ( float x = xStart + offset; x <= xEnd && !foundClear; x += step ) {
					for ( float y = yStart + offset; y <= yEnd; y += step ) {
						idVec3 testPosition = targetPosition + y * yAxis + x * xAxis;
						trace_t trace;
						gameLocal.clip.TraceBounds( trace, testPosition + idVec3( 0.0f, 0.0f, 128.0f ), testPosition - idVec3( 0.0f, 0.0f, 512.0f ), bounds, CONTENTS_MOVEABLECLIP | CONTENTS_SOLID, NULL );
						if ( !gameLocal.clip.Contents( trace.endpos + idVec3( 0.0f, 0.0f, 4.0f ), phys->GetClipModel(), mat3_identity, clipMask, this ) ) {
							foundClear = true;
							portLocation = trace.endpos;
							break;
						}
					}
				}
			}
			if ( !foundClear ) {
				teleFragSelf = true;
			}
		}
	}
	ent->SetOrigin( portLocation );
	ent->SetAxis( parms.orientation );
	phys->SetLinearVelocity( parms.linearVelocity );
	phys->SetAngularVelocity( vec3_zero );
	if ( ent->IsType( idPlayer::Type ) ) {
		static_cast< idPlayer* >( ent )->SetViewAngles( parms.orientation[ 0 ].ToAngles() );
		SetPlayerTeleporting( static_cast< idPlayer* >( ent ), false );
	}
	gameLocal.Printf( "teleporter %s: %s arrived at %s\n", GetName(), ent->GetName(), portLocation.ToString( 0 ) );
	if ( telefragDamage == NULL ) {
		return;
	}
	if ( ent->IsType( etqwVehicle::Type ) ) {
		idClipModel* clipModels[ MAX_GENTITIES ];
		idList< idEntity* > fragEntities;
		int numTouching = gameLocal.clip.ClipModelsTouchingBounds( phys->GetAbsBounds(), phys->GetClipMask(), clipModels, MAX_GENTITIES );
		for ( int i = 0; i < numTouching; i++ ) {
			const idClipModel* cm = clipModels[ i ];
			if ( cm->IsRenderModel() ) {
				continue;
			}
			idEntity* hit = cm->GetEntity();
			if ( hit == this || hit == ent || hit == NULL || !hit->fl.takedamage ) {
				continue;
			}
			if ( hit->IsType( etqwVehicle::Type ) && !idStr::Icmp( hit->spawnArgs.GetString( "vehicle_control" ), "mcp" ) ) {
				teleFragSelf = true;
				break;
			}
			fragEntities.AddUnique( hit );
		}
		if ( !teleFragSelf ) {
			idPlayer* attacker = static_cast< etqwVehicle* >( ent )->GetDriver();
			for ( int i = 0; i < fragEntities.Num(); i++ ) {
				Etqw_ApplyDamage( fragEntities[ i ], ent, attacker, vec3_origin, telefragDamage, 1.0f, NULL );
			}
		}
	}
	if ( teleFragSelf ) {
		Etqw_ApplyDamage( ent, ent, ent, vec3_origin, telefragDamage, 1.0f, NULL );
	}
}

void etqwTeleporter::SetPlayerTeleporting( idPlayer* player, bool started ) {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return;
	}
	if ( started ) {
		playerTeleporters[ player->entityNumber ] = this;
	} else if ( playerTeleporters[ player->entityNumber ].GetEntity() == this ) {
		playerTeleporters[ player->entityNumber ] = NULL;
	} else {
		return;
	}
	etqwScript::idScriptObject* object = player->GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "OnTeleportEntityChanged" ) : NULL;
	if ( func != NULL ) {
		etqwScript::sdScriptHelper helper;
		helper.Push( started ? GetEtqwScriptObject() : NULL );
		object->CallNonBlockingScriptEvent( func, helper );
	}
	if ( gameLocal.isServer ) {
		idBitMsg msg;
		byte msgBuf[ MAX_EVENT_PARAM_SIZE ];
		msg.Init( msgBuf, sizeof( msgBuf ) );
		msg.WriteByte( player->entityNumber );
		msg.WriteBits( started ? 1 : 0, 1 );
		ServerSendEvent( EVENT_PLAYER_TELEPORT, &msg, false, -1 );
	}
}

bool etqwTeleporter::ClientReceiveEvent( int event, int time, const idBitMsg& msg ) {
	if ( event != EVENT_PLAYER_TELEPORT ) {
		return idEntity::ClientReceiveEvent( event, time, msg );
	}
	int clientNum = msg.ReadByte();
	bool started = msg.ReadBits( 1 ) != 0;
	idEntity* ent = clientNum >= 0 && clientNum < MAX_CLIENTS ? gameLocal.entities[ clientNum ] : NULL;
	if ( ent != NULL && ent->IsType( idPlayer::Type ) ) {
		SetPlayerTeleporting( static_cast< idPlayer* >( ent ), started );
	}
	return true;
}

bool Etqw_PlayerTeleporting( const idPlayer* player ) {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return false;
	}
	return playerTeleporters[ player->entityNumber ].GetEntity() != NULL;
}

bool Etqw_PlayerTeleportView( const idPlayer* player, idVec3& origin, idMat3& axis ) {
	if ( player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return false;
	}
	etqwTeleporter* teleporter = playerTeleporters[ player->entityNumber ].GetEntity();
	idEntity* viewEnt = teleporter != NULL ? teleporter->GetViewEntity() : NULL;
	if ( viewEnt == NULL ) {
		return false;
	}
	origin = viewEnt->GetPhysics()->GetOrigin();
	axis = viewEnt->GetPhysics()->GetAxis();
	return true;
}

void Etqw_PlayerTeleportKilled( idPlayer* player ) {
	if ( gameLocal.isClient || player->entityNumber < 0 || player->entityNumber >= MAX_CLIENTS ) {
		return;
	}
	etqwTeleporter* teleporter = playerTeleporters[ player->entityNumber ].GetEntity();
	if ( teleporter == NULL ) {
		return;
	}
	teleporter->FinishTeleportById( gameLocal.GetSpawnId( player ) );
	teleporter->SetPlayerTeleporting( player, false );
}

ETQW_OBJECT_EVENT( etqwTeleporter, enableTeam ) {
	self->SetTeamEnabled( etqwScript::EventArgString( args, 0 ), true );
}

ETQW_OBJECT_EVENT( etqwTeleporter, disableTeam ) {
	self->SetTeamEnabled( etqwScript::EventArgString( args, 0 ), false );
}
