/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/geometry/DrawVert.h"
#include "renderer/ModelManager.h"
#include "renderer/Model.h"

#include "gamesys/SysCvar.h"
#include "Player.h"
#include "Game_local.h"
#include "bse/BSE.h"
#include "etqw/EtqwAtmosphere.h"
#include "etqw/EtqwPrecipitation.h"

idCVar g_skipPrecipitation( "g_skipPrecipitation", "0", CVAR_GAME | CVAR_BOOL, "no ETQW snow and rain" );
idCVar g_skipLocalizedPrecipitation( "g_skipLocalizedPrecipitation", "0", CVAR_GAME | CVAR_BOOL, "no effect of the ETQW snow and rain at the viewer" );

idList<etqwPrecipitation *> etqwPrecipitation::systems;

void etqwPrecipitationParms_t::Default( void ) {
	type = PT_NONE;
	maxParticles = 0;
	heightMin = heightMax = 0.0f;
	weightMin = weightMax = 0.0f;
	windScale = gustWindScale = 0.0f;
	fallMin = fallMax = 0.0f;
	timeMin = 0.0f;
	timeMax = 500.0f;
	tumbleStrength = 0.0f;
	distance = 1000.0f;
	material = "_default";
	model.Clear();
	effect.Clear();
}

bool etqwPrecipitationParms_t::Parse( idLexer &src ) {
	idToken token;
	Default();
	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		if ( !token.Icmp( "type" ) ) {
			type = src.ParseInt();
		} else if ( !token.Icmp( "maxParticles" ) ) {
			maxParticles = src.ParseInt();
		} else if ( !token.Icmp( "heightMin" ) ) {
			heightMin = src.ParseFloat();
		} else if ( !token.Icmp( "heightMax" ) ) {
			heightMax = src.ParseFloat();
		} else if ( !token.Icmp( "weightMin" ) ) {
			weightMin = src.ParseFloat();
		} else if ( !token.Icmp( "weightMax" ) ) {
			weightMax = src.ParseFloat();
		} else if ( !token.Icmp( "windScale" ) ) {
			windScale = src.ParseFloat();
		} else if ( !token.Icmp( "gustWindScale" ) ) {
			gustWindScale = src.ParseFloat();
		} else if ( !token.Icmp( "fallMin" ) ) {
			fallMin = src.ParseFloat();
		} else if ( !token.Icmp( "fallMax" ) ) {
			fallMax = src.ParseFloat();
		} else if ( !token.Icmp( "timeMin" ) ) {
			timeMin = src.ParseFloat();
		} else if ( !token.Icmp( "timeMax" ) ) {
			timeMax = src.ParseFloat();
		} else if ( !token.Icmp( "tumbleStrength" ) ) {
			tumbleStrength = src.ParseFloat();
		} else if ( !token.Icmp( "precipitationDistance" ) ) {
			distance = src.ParseFloat();
		} else if ( !token.Icmp( "material" ) ) {
			src.ReadToken( &token );
			material = token;
		} else if ( !token.Icmp( "model" ) ) {
			src.ReadToken( &token );
			model = token;
		} else if ( !token.Icmp( "effect" ) ) {
			src.ReadToken( &token );
			effect = token;
		} else {
			src.Warning( "unknown precipitationLayer key '%s'", token.c_str() );
			return false;
		}
	}
	return false;
}

bool etqwPrecipitationParms_t::operator==( const etqwPrecipitationParms_t &p ) const {
	return type == p.type && maxParticles == p.maxParticles && heightMin == p.heightMin && heightMax == p.heightMax &&
		weightMin == p.weightMin && weightMax == p.weightMax && windScale == p.windScale && gustWindScale == p.gustWindScale &&
		fallMin == p.fallMin && fallMax == p.fallMax && timeMin == p.timeMin && timeMax == p.timeMax &&
		tumbleStrength == p.tumbleStrength && distance == p.distance && material == p.material && model == p.model && effect == p.effect;
}

etqwPrecipitation::etqwPrecipitation( const etqwPrecipitationParms_t &_parms ) : parms( _parms ) {
	material = declManager->FindMaterial( parms.material, false );
	effectDecl = parms.effect.Length() ? BSE_FindEffect( parms.effect ) : NULL;
	particles.SetNum( Max( 0, parms.maxParticles ) );
	for ( int i = 0; i < particles.Num(); i++ ) {
		particles[i].active = false;
	}
	viewOrg.Zero();
	bounds.Clear();

	renderModel = renderModelManager->AllocModel();
	renderModel->InitEmpty( "_etqwPrecipitation_" );
	memset( &renderEntity, 0, sizeof( renderEntity ) );
	renderEntity.hModel = renderModel;
	renderEntity.callback = ModelCallback;
	renderEntity.axis = mat3_identity;
	renderEntity.noShadow = true;
	renderEntity.noSelfShadow = true;
	renderEntity.noDynamicInteractions = true;
	for ( int i = 0; i < 4; i++ ) {
		renderEntity.shaderParms[ i ] = 1.0f;
	}
	renderEntityHandle = -1;
	geometryDirty = false;
	effectRunning = false;
	systems.Append( this );
}

etqwPrecipitation::~etqwPrecipitation( void ) {
	systems.Remove( this );
	if ( renderEntityHandle != -1 ) {
		gameRenderWorld->FreeEntityDef( renderEntityHandle );
	}
	renderModelManager->FreeModel( renderModel );
	if ( effect.GetEntity() ) {
		effect.GetEntity()->Stop( true );
	}
}

bool etqwPrecipitation::SpawnParticle( particle_t &p ) {
	idRandom &rnd = gameLocal.random;
	const float d = parms.distance;
	p.pos = viewOrg + idVec3( rnd.CRandomFloat() * d, rnd.CRandomFloat() * d, rnd.CRandomFloat() * d );
	p.vel = Etqw_WindVector() * parms.windScale;
	p.vel.z = -( parms.fallMin + rnd.RandomFloat() * ( parms.fallMax - parms.fallMin ) );
	const float blend = rnd.RandomFloat();
	p.height = parms.heightMin + blend * ( parms.heightMax - parms.heightMin );
	p.weight = parms.weightMin + blend * ( parms.weightMax - parms.weightMin );
	p.velNorm = p.vel;
	p.velNorm.NormalizeFast();
	p.active = true;
	return true;
}

bool etqwPrecipitation::MoveParticle( particle_t &p, float dt ) {
	if ( !p.active ) {
		return false;
	}
	const float d = parms.distance;
	p.pos += p.vel * dt;
	idVec3 local = p.pos - viewOrg;
	if ( local.x < -d ) {
		local.x += 2.0f * d;
	}
	if ( local.y < -d ) {
		local.y += 2.0f * d;
	}
	if ( parms.type == etqwPrecipitationParms_t::PT_SNOW ) {
		if ( -0.5f * d > local.z ) {
			local.z += 1.5f * d;
		}
	} else if ( local.z < -d || local.z > d ) {
		p.active = false;
		return false;
	}
	if ( local.x > d ) {
		local.x -= 2.0f * d;
	}
	if ( local.y > d ) {
		local.y -= 2.0f * d;
	}
	if ( parms.type == etqwPrecipitationParms_t::PT_SNOW && local.z > d ) {
		local.z -= 1.5f * d;
	}
	p.pos = local + viewOrg;
	return true;
}

void etqwPrecipitation::Update( void ) {
	if ( !particles.Num() || !gameRenderWorld ) {
		return;
	}
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !player ) {
		return;
	}
	const renderView_t *view = player->GetRenderView();
	viewOrg = view ? view->vieworg : player->GetEyePosition();

	const float dt = gameLocal.msec * 0.001f;
	bounds.Clear();
	for ( int i = 0; i < particles.Num(); i++ ) {
		particle_t &p = particles[i];
		if ( !MoveParticle( p, dt ) && !SpawnParticle( p ) ) {
			continue;
		}
		bounds.AddPoint( p.pos );
	}

	if ( !bounds.IsCleared() ) {
		const float size = Max( Max( parms.heightMax, parms.weightMax ), parms.tumbleStrength * 2.0f ) + 1.0f;
		renderEntity.bounds = bounds.Expand( size );
		renderEntity.forceUpdate = 1;
		geometryDirty = true;
		if ( renderEntityHandle == -1 ) {
			renderEntityHandle = gameRenderWorld->AddEntityDef( &renderEntity );
		} else {
			gameRenderWorld->UpdateEntityDef( renderEntityHandle, &renderEntity );
		}
	}

	UpdateEffect();
}

void etqwPrecipitation::UpdateEffect( void ) {
	if ( !effectDecl ) {
		return;
	}
	const bool run = !g_skipLocalizedPrecipitation.GetBool() && gameRenderWorld->EtqwPointIsOutside( viewOrg );
	rvEffect *fx = effect.GetEntity();
	if ( run ) {
		if ( !effectRunning || !fx ) {
			fx = gameLocal.PlayEffect( parms.effect, viewOrg, mat3_identity, true );
			effect = fx;
			effectRunning = fx != NULL;
		} else {
			fx->SetOrigin( viewOrg );
		}
	} else if ( effectRunning ) {
		if ( fx ) {
			fx->Stop( true );
		}
		effect = NULL;
		effectRunning = false;
	}
}

void etqwPrecipitation::BuildModel( idRenderModel *model, const renderView_t *view ) {
	model->InitEmpty( "_etqwPrecipitation_" );
	int count = 0;
	for ( int i = 0; i < particles.Num(); i++ ) {
		count += particles[i].active;
	}
	if ( !count || !material ) {
		return;
	}
	const idVec3 &left = view->viewaxis[1];
	const idVec3 &up = view->viewaxis[2];
	const idVec3 forward = -view->viewaxis[0];
	srfTriangles_t *tri = model->AllocSurfaceTriangles( count * 3, count * 3 );
	tri->numVerts = tri->numIndexes = 0;
	const idVec2 st[3] = { idVec2( 2.0f, 1.0f ), idVec2( 0.0f, 1.0f ), idVec2( 0.0f, -1.0f ) };
	const bool snow = parms.type == etqwPrecipitationParms_t::PT_SNOW;
	for ( int i = 0; i < particles.Num(); i++ ) {
		const particle_t &p = particles[i];
		if ( !p.active ) {
			continue;
		}
		idVec3 xyz[3];
		if ( snow ) {
			const float k = 0.03125f * ( 0.5f * p.weight );
			const float f = parms.tumbleStrength * ( 1.0f - p.velNorm.z );
			const idVec3 start( p.pos.x + f * idMath::Sin16( p.pos.z * k ), p.pos.y + f * idMath::Cos16( ( p.pos.z + p.pos.y ) * k ), p.pos.z );
			const idVec3 l = left * p.height;
			const idVec3 u = up * p.height;
			xyz[0] = start - u - l;
			xyz[1] = start - u + l;
			xyz[2] = start + u + l;
		} else {
			const float l0 = p.velNorm * left;
			const float l1 = p.velNorm * up;
			idVec3 right = left * l1 - up * l0;
			if ( right.LengthSqr() > 1e-8f ) {
				right.Normalize();
			}
			xyz[0] = p.pos - p.velNorm * p.height;
			xyz[1] = p.pos + right * p.weight;
			xyz[2] = p.pos - right * p.weight;
		}
		for ( int v = 0; v < 3; v++ ) {
			idDrawVert &dv = tri->verts[ tri->numVerts + v ];
			dv.xyz = xyz[v];
			dv.st = st[v];
			dv.normal = forward;
			*(int *)dv.color = -1;
			tri->indexes[ tri->numIndexes + v ] = tri->numVerts + v;
		}
		tri->numVerts += 3;
		tri->numIndexes += 3;
	}
	tri->tangentsCalculated = true;
	SIMDProcessor->MinMax( tri->bounds[0], tri->bounds[1], tri->verts, tri->numVerts );
	modelSurface_t surf;
	memset( &surf, 0, sizeof( surf ) );
	surf.shader = material;
	surf.geometry = tri;
	model->AddSurface( surf );
}

bool etqwPrecipitation::ModelCallback( renderEntity_t *renderEntity, const renderView_t *renderView ) {
	if ( !renderView ) {
		return false;
	}
	for ( int i = 0; i < systems.Num(); i++ ) {
		etqwPrecipitation *sys = systems[i];
		if ( sys->renderModel == renderEntity->hModel ) {
			if ( !sys->geometryDirty ) {
				return false;
			}
			sys->geometryDirty = false;
			sys->BuildModel( renderEntity->hModel, renderView );
			return true;
		}
	}
	return false;
}
