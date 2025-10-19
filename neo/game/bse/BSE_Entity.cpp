#include "sys/platform.h"
#include "renderer/ModelManager.h"
#include "renderer/Model.h"

#include "framework/DeclEntityDef.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"
#include "Weapon.h"
#include "Projectile.h"

#include "bse/BSE.h"

idCVar bse_enabled( "bse_enabled", "1", CVAR_GAME | CVAR_BOOL, "play BSE effects" );
idCVar bse_debug( "bse_debug", "0", CVAR_GAME | CVAR_INTEGER, "1 = print played effects, 2 = also parse warnings, 3 = also the particle counts and bounds of the running effects every frame" );
idCVar bse_maxParticles( "bse_maxParticles", "2048", CVAR_GAME | CVAR_INTEGER, "maximum number of particles per effect" );

static const char *bseSnapshotName = "_BSE_Snapshot_";

CLASS_DECLARATION( idEntity, rvEffect )
	EVENT( EV_Activate,		rvEffect::Event_Activate )
END_CLASS

rvEffect::rvEffect( void ) {
	effect = NULL;
	bse = NULL;
	loop = false;
	attenuation = 1.0f;
	removeWhenDone = true;
	soundEndTime = 0;
	soundCount = 0;
	lastModelTime = -1;
	geometryDirty = false;
	renderModel = NULL;
	axisUnbound = false;
	unboundAxis.Identity();
}

rvEffect::~rvEffect( void ) {
	FreeEffect();
	FreeModelDef();
	if ( renderModel ) {
		renderModelManager->FreeModel( renderModel );
		renderModel = NULL;
	}
	renderEntity.hModel = NULL;
}

void rvEffect::Spawn( void ) {
	renderModel = renderModelManager->AllocModel();
	renderModel->InitEmpty( bseSnapshotName );

	renderEntity.hModel = renderModel;
	renderEntity.callback = rvEffect::ModelCallback;
	renderEntity.noShadow = true;
	renderEntity.noSelfShadow = true;
	renderEntity.shaderParms[ SHADERPARM_RED ] = 1.0f;
	renderEntity.shaderParms[ SHADERPARM_GREEN ] = 1.0f;
	renderEntity.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
	renderEntity.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;

	const char *fx = spawnArgs.GetString( "fx" );
	if ( fx[0] ) {
		removeWhenDone = false;
		effect = BSE_FindEffect( fx );
		if ( !effect ) {
			gameLocal.Warning( "rvEffect '%s': unknown effect '%s'", name.c_str(), fx );
		}
		loop = spawnArgs.GetBool( "loop" );
		if ( !spawnArgs.GetBool( "no_direction" ) ) {
			idVec3 dir = spawnArgs.GetVector( "direction", "0 0 1" );
			if ( dir.Normalize() > 0.0f ) {
				GetPhysics()->SetAxis( dir.ToMat3() );
			}
		}
		if ( effect && spawnArgs.GetBool( "start_on", "1" ) ) {
			Play( effect, loop );
		}
	}
}

void rvEffect::Save( idSaveGame *savefile ) const {
	savefile->WriteString( effect ? effect->GetName() : "" );
	savefile->WriteBool( loop );
	savefile->WriteBool( removeWhenDone );
	savefile->WriteBool( bse != NULL && !bse->IsStopped() );
}

void rvEffect::Restore( idRestoreGame *savefile ) {
	idStr fxName;
	bool playing;

	savefile->ReadString( fxName );
	savefile->ReadBool( loop );
	savefile->ReadBool( removeWhenDone );
	savefile->ReadBool( playing );

	renderModel = renderModelManager->AllocModel();
	renderModel->InitEmpty( bseSnapshotName );
	renderEntity.hModel = renderModel;
	renderEntity.callback = rvEffect::ModelCallback;
	lastModelTime = -1;
	geometryDirty = false;
	soundEndTime = 0;
	soundCount = 0;

	effect = fxName.Length() ? BSE_FindEffect( fxName ) : NULL;
	if ( effect && playing && loop ) {
		Play( effect, loop );
	} else if ( removeWhenDone ) {
		PostEventMS( &EV_Remove, 0 );
	}
}

void rvEffect::FreeEffect( void ) {
	if ( bse ) {
		delete bse;
		bse = NULL;
	}
}

bool rvEffect::Play( const rvDeclEffect *newEffect, bool looping, const idVec3 *endOrigin ) {
	FreeEffect();

	effect = newEffect;
	loop = looping;
	if ( !effect || !bse_enabled.GetBool() ) {
		return false;
	}

	bse = new rvBSE;
	bse->Init( effect, this, gameLocal.time, loop, gameLocal.random.RandomInt( 0x7fffffff ) );
	if ( endOrigin ) {
		bse->SetEndOrigin( *endOrigin );
	}
	bse->SetColor( idVec3( renderEntity.shaderParms[ SHADERPARM_RED ], renderEntity.shaderParms[ SHADERPARM_GREEN ], renderEntity.shaderParms[ SHADERPARM_BLUE ] ) );
	bse->SetAlpha( renderEntity.shaderParms[ SHADERPARM_ALPHA ] );
	bse->SetBrightness( attenuation );
	lastModelTime = -1;
	geometryDirty = false;

	if ( bse_debug.GetBool() ) {
		gameLocal.Printf( "BSE: playing '%s'%s at (%s)\n", effect->GetName(), loop ? " looping" : "", GetPhysics()->GetOrigin().ToString( 0 ) );
	}

	BecomeActive( TH_THINK );
	return true;
}

void rvEffect::Stop( bool remove ) {
	removeWhenDone = remove;
	if ( bse ) {
		bse->Stop();
	}
	BecomeActive( TH_THINK );
}

void rvEffect::SetEndOrigin( const idVec3 &end ) {
	if ( bse ) {
		bse->SetEndOrigin( end );
	}
}

idVec3 rvEffect::GetEndOrigin( void ) const {
	if ( bse ) {
		return bse->GetEndOrigin();
	}
	return GetPhysics()->GetOrigin();
}

void rvEffect::DetachRotationBind( void ) {
	if ( axisUnbound ) {
		return;
	}
	unboundAxis = GetPhysics()->GetAxis();
	axisUnbound = true;
}

void rvEffect::SetWorldAxis( const idMat3 &axis ) {
	if ( axisUnbound ) {
		unboundAxis = axis;
		return;
	}
	SetAxis( axis );
}

void rvEffect::SetLooping( bool looping ) {
	loop = looping;
	if ( bse ) {
		bse->SetLoop( looping );
	}
}

void rvEffect::SetEffectColor( const idVec4 &color ) {
	renderEntity.shaderParms[ SHADERPARM_RED ] = color.x;
	renderEntity.shaderParms[ SHADERPARM_GREEN ] = color.y;
	renderEntity.shaderParms[ SHADERPARM_BLUE ] = color.z;
	renderEntity.shaderParms[ SHADERPARM_ALPHA ] = color.w;
	if ( bse ) {
		bse->SetColor( color.ToVec3() );
		bse->SetAlpha( color.w );
	}
}

void rvEffect::SetAttenuation( float value ) {
	attenuation = value;
	if ( bse ) {
		bse->SetBrightness( value );
	}
}

int rvEffect::PlaySoundSegment( const idSoundShader *shader, float volume, float pitch ) {
	int length = 0;
	const s_channelType channel = SND_CHANNEL_DAMAGE + 1 + ( soundCount++ & 7 );
	refSound.parms.volume = volume;
	StartSoundShader( shader, channel, 0, false, &length );
	if ( refSound.referenceSound != NULL ) {
		refSound.referenceSound->SetPitchShift( channel, pitch );
	}
	length = idMath::FtoiFast( length / Max( 0.5f, pitch ) );
	soundEndTime = Max( soundEndTime, gameLocal.time + length );
	return length;
}

void rvEffect::Think( void ) {
	RunPhysics();

	if ( bse ) {
		if ( !bse->Update( gameLocal.time, GetPhysics()->GetOrigin(), axisUnbound ? unboundAxis : GetPhysics()->GetAxis() ) ) {
			FreeEffect();
		}
	}

	if ( !bse ) {
		FreeModelDef();
		if ( removeWhenDone ) {
			if ( gameLocal.time >= soundEndTime ) {
				BSE_StopBoundEffects( this );
				PostEventMS( &EV_Remove, 0 );
				BecomeInactive( TH_THINK );
			}
		} else {
			BecomeInactive( TH_THINK );
		}
		return;
	}

	if ( bse_debug.GetInteger() >= 3 ) {
		gameLocal.Printf( "BSE: %d '%s' particles %d bounds (%s) - (%s)\n", gameLocal.time, effect->GetName(), bse->NumParticles(),
			bse->GetBounds()[0].ToString( 0 ), bse->GetBounds()[1].ToString( 0 ) );
	}

	renderEntity.origin = GetPhysics()->GetOrigin();
	renderEntity.axis.Identity();
	renderEntity.bounds[0] = bse->GetBounds()[0] - renderEntity.origin;
	renderEntity.bounds[1] = bse->GetBounds()[1] - renderEntity.origin;
	renderEntity.shaderParms[ SHADERPARM_TIMEOFFSET ] = -MS2SEC( bse->GetStartTime() );

	idEntity *master = GetBindMaster();
	if ( master && master->IsType( idWeapon::Type ) ) {
		const renderEntity_t *mre = master->GetRenderEntity();
		renderEntity.weaponDepthHack = mre->weaponDepthHack;
		renderEntity.allowSurfaceInViewID = mre->allowSurfaceInViewID;
		renderEntity.suppressSurfaceInViewID = mre->suppressSurfaceInViewID;
	}

	if ( renderEntity.hModel && !IsHidden() ) {
		renderEntity.forceUpdate = 1;
		if ( modelDefHandle == -1 ) {
			modelDefHandle = gameRenderWorld->AddEntityDef( &renderEntity );
		} else {
			gameRenderWorld->UpdateEntityDef( modelDefHandle, &renderEntity );
		}
		geometryDirty = true;
		if ( renderEntity.weaponDepthHack ) {
			Etqw_InterpolatePresented( this );
		}
	}
}

bool rvEffect::ModelCallback( renderEntity_t *renderEntity, const renderView_t *renderView ) {
	if ( renderEntity->entityNum < 0 || renderEntity->entityNum >= MAX_GENTITIES ) {
		return false;
	}
	idEntity *ent = gameLocal.entities[ renderEntity->entityNum ];
	if ( !ent || !ent->IsType( rvEffect::Type ) ) {
		return false;
	}
	rvEffect *fx = static_cast<rvEffect *>( ent );

	if ( !renderView || !fx->bse ) {
		return false;
	}
	if ( !fx->geometryDirty ) {
		return false;
	}
	fx->geometryDirty = false;
	fx->lastModelTime = gameLocal.time;

	fx->bse->BuildModel( renderEntity->hModel, fx->renderEntity.origin, renderView );
	return true;
}

void rvEffect::Event_Activate( idEntity *activator ) {
	if ( bse && !bse->IsStopped() ) {
		Stop( false );
	} else if ( effect ) {
		Play( effect, loop );
	}
}

rvEffect *idGameLocal::PlayEffect( const char *effectName, const idVec3 &origin, const idMat3 &axis, bool loop, const idVec3 *endOrigin ) {
	if ( !effectName || !effectName[0] || !bse_enabled.GetBool() || !gameRenderWorld || gamestate == GAMESTATE_SHUTDOWN ) {
		return NULL;
	}

	const rvDeclEffect *decl = BSE_FindEffect( effectName );
	if ( !decl ) {
		DPrintf( "PlayEffect: unknown effect '%s'\n", effectName );
		return NULL;
	}

	if ( decl->cutOffDistance > 0.0f && !loop ) {
		idPlayer *player = GetLocalPlayer();
		if ( player && ( player->GetPhysics()->GetOrigin() - origin ).LengthSqr() > Square( decl->cutOffDistance ) ) {
			return NULL;
		}
	}

	if ( firstFreeIndex >= MAX_GENTITIES - 256 ) {
		DPrintf( "PlayEffect: too many entities, skipping '%s'\n", effectName );
		return NULL;
	}

	idDict args;
	args.Set( "classname", "rvEffect" );
	args.SetVector( "origin", origin );
	args.SetMatrix( "rotation", axis );
	rvEffect *fx = static_cast<rvEffect *>( SpawnEntityType( rvEffect::Type, &args ) );
	if ( !fx ) {
		return NULL;
	}
	fx->SetOrigin( origin );
	fx->SetAxis( axis );
	if ( !fx->Play( decl, loop, endOrigin ) ) {
		fx->PostEventMS( &EV_Remove, 0 );
		return NULL;
	}
	return fx;
}

static idEntityPtr<rvEffect> bseTestEffect;

static void BSE_TestEffect_f( const idCmdArgs &args ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !player || !gameLocal.CheatsOk() ) {
		return;
	}

	if ( bseTestEffect.GetEntity() ) {
		bseTestEffect.GetEntity()->PostEventMS( &EV_Remove, 0 );
		bseTestEffect = NULL;
	}

	if ( args.Argc() < 2 ) {
		gameLocal.Printf( "usage: testEffect <effect> [distance] [loop]\n" );
		return;
	}

	const char *name = args.Argv( 1 );
	const float dist = args.Argc() > 2 ? atof( args.Argv( 2 ) ) : 0.0f;
	const bool loop = args.Argc() > 3 && atoi( args.Argv( 3 ) ) != 0;

	idVec3 viewOrg;
	idMat3 viewAxis;
	player->GetViewPos( viewOrg, viewAxis );

	trace_t tr;
	gameLocal.clip.TracePoint( tr, viewOrg, viewOrg + viewAxis[0] * 8192.0f, MASK_SHOT_RENDERMODEL, player );

	idVec3 org;
	idMat3 axis;
	if ( dist > 0.0f ) {
		org = viewOrg + viewAxis[0] * dist;
		axis = ( -viewAxis[0] ).ToMat3();
	} else if ( dist < 0.0f ) {
		org = viewOrg + viewAxis[0] * -dist;
		axis = viewAxis[0].ToMat3();
	} else if ( tr.fraction < 1.0f ) {
		org = tr.c.point;
		axis = tr.c.normal.ToMat3();
	} else {
		org = viewOrg + viewAxis[0] * 256.0f;
		axis = ( -viewAxis[0] ).ToMat3();
	}

	rvEffect *fx = gameLocal.PlayEffect( name, org, axis, loop, &tr.endpos );
	if ( !fx ) {
		gameLocal.Printf( "couldn't play effect '%s'\n", name );
		return;
	}
	fx->SetRemoveWhenDone( true );
	bseTestEffect = fx;
	gameLocal.Printf( "playing '%s' at (%s)\n", name, org.ToString( 0 ) );
}

static void BSE_TestProjectile_f( const idCmdArgs &args ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !player || !gameLocal.CheatsOk() ) {
		return;
	}
	if ( args.Argc() < 2 ) {
		gameLocal.Printf( "usage: testProjectile <entityDef>\n" );
		return;
	}
	const idDeclEntityDef *def = gameLocal.FindEntityDef( args.Argv( 1 ), false );
	if ( !def ) {
		gameLocal.Printf( "unknown entityDef '%s'\n", args.Argv( 1 ) );
		return;
	}

	idEntity *ent = NULL;
	gameLocal.SpawnEntityDef( def->dict, &ent, false );
	if ( !ent || !ent->IsType( idProjectile::Type ) ) {
		if ( ent ) {
			ent->PostEventMS( &EV_Remove, 0 );
		}
		gameLocal.Printf( "'%s' is not a projectile\n", args.Argv( 1 ) );
		return;
	}

	idVec3 viewOrg;
	idMat3 viewAxis;
	player->GetViewPos( viewOrg, viewAxis );
	const idVec3 start = viewOrg + viewAxis[0] * 32.0f - viewAxis[2] * 8.0f;

	idProjectile *proj = static_cast<idProjectile *>( ent );
	proj->Create( player, start, viewAxis[0] );
	proj->Launch( start, viewAxis[0], vec3_origin );
}

static void BSE_ParseAll_f( const idCmdArgs &args ) {
	const int num = declManager->GetNumDecls( DECL_EFFECT );
	int failed = 0, segments = 0, particles = 0;
	for ( int i = 0; i < num; i++ ) {
		const rvDeclEffect *fx = static_cast<const rvDeclEffect *>( declManager->DeclByIndex( DECL_EFFECT, i, true ) );
		if ( !fx ) {
			continue;
		}
		if ( fx->GetState() == DS_DEFAULTED ) {
			gameLocal.Printf( "defaulted: %s\n", fx->GetName() );
			failed++;
			continue;
		}
		segments += fx->segments.Num();
		for ( int j = 0; j < fx->segments.Num(); j++ ) {
			if ( fx->segments[j].HasParticles() ) {
				particles++;
			}
		}
	}
	gameLocal.Printf( "%d effects, %d failed, %d segments, %d particle segments\n", num, failed, segments, particles );
}

static void BSE_ArgCompletion_Effect( const idCmdArgs &args, void(*callback)( const char *s ) ) {
	const int num = declManager->GetNumDecls( DECL_EFFECT );
	for ( int i = 0; i < num; i++ ) {
		callback( idStr( args.Argv( 0 ) ) + " " + declManager->DeclByIndex( DECL_EFFECT, i, false )->GetName() );
	}
}

void BSE_Init( void ) {
	declManager->RegisterDeclType( "effect", DECL_EFFECT, idDeclAllocator<rvDeclEffect> );
	declManager->RegisterDeclFolder( "effects", ".effect", DECL_EFFECT );

	cmdSystem->AddCommand( "testEffect", BSE_TestEffect_f, CMD_FL_GAME | CMD_FL_CHEAT, "plays a BSE effect where the player looks", BSE_ArgCompletion_Effect );
	cmdSystem->AddCommand( "testProjectile", BSE_TestProjectile_f, CMD_FL_GAME | CMD_FL_CHEAT, "launches a projectile from the view", idCmdSystem::ArgCompletion_Decl<DECL_ENTITYDEF> );
	cmdSystem->AddCommand( "bse_parseAll", BSE_ParseAll_f, CMD_FL_GAME, "parses all BSE effects" );
	cmdSystem->AddCommand( "listEffects", idListDecls_f<DECL_EFFECT>, CMD_FL_SYSTEM | CMD_FL_GAME, "lists BSE effects" );
	cmdSystem->AddCommand( "printEffect", idPrintDecls_f<DECL_EFFECT>, CMD_FL_SYSTEM | CMD_FL_GAME, "prints a BSE effect", idCmdSystem::ArgCompletion_Decl<DECL_EFFECT> );
}

rvEffect *BSE_PlayBoundEffect( idEntity *master, const char *effectName ) {
	if ( !master || !effectName || !effectName[0] ) {
		return NULL;
	}
	rvEffect *fx = gameLocal.PlayEffect( effectName, master->GetPhysics()->GetOrigin(), master->GetPhysics()->GetAxis(), true );
	if ( fx ) {
		fx->Bind( master, true );
	}
	return fx;
}

void BSE_StopBoundEffects( idEntity *master ) {
	if ( !master ) {
		return;
	}
	idList<rvEffect *> effects;
	for ( idEntity *ent = master->GetNextTeamEntity(); ent != NULL; ent = ent->GetNextTeamEntity() ) {
		if ( ent->GetBindMaster() == master && ent->IsType( rvEffect::Type ) ) {
			effects.Append( static_cast<rvEffect *>( ent ) );
		}
	}
	for ( int i = 0; i < effects.Num(); i++ ) {
		effects[i]->Unbind();
		effects[i]->Stop( true );
	}
}

const char *BSE_SurfaceEffect( const idDict &dict, const char *key, const contactInfo_t &contact ) {
	const char *fx = NULL;
	const char *surfaceType = collisionModelManager->GetSurfaceType( contact );
	if ( surfaceType[0] ) {
		fx = dict.GetString( va( "%s_%s", key, surfaceType ), NULL );
	}
	if ( !fx ) {
		fx = dict.GetString( key, NULL );
	}
	return ( fx && fx[0] ) ? fx : NULL;
}

rvEffect *BSE_PlayImpactEffect( const idDict &dict, const char *key, const trace_t &trace ) {
	const char *fx = BSE_SurfaceEffect( dict, key, trace.c );
	if ( !fx ) {
		return NULL;
	}
	idVec3 normal = trace.c.normal;
	if ( normal.Normalize() < 0.5f ) {
		normal.Set( 0.0f, 0.0f, 1.0f );
	}
	return gameLocal.PlayEffect( fx, trace.endpos, normal.ToMat3() );
}
