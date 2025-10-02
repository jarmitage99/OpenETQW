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
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

idCVar r_useMaskedOcclusionCulling( "r_useMaskedOcclusionCulling", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "cull entities and lights hidden behind the world and large models (software occlusion culling)" );
idCVar r_mocOccluderEntities( "r_mocOccluderEntities", "1", CVAR_RENDERER | CVAR_BOOL, "large opaque static models are occluders too, not only the world areas" );
idCVar r_mocOccluderMinRadius( "r_mocOccluderMinRadius", "256", CVAR_RENDERER | CVAR_FLOAT, "models smaller than this are not occluders" );
idCVar r_mocOccluderMaxDistance( "r_mocOccluderMaxDistance", "6000", CVAR_RENDERER | CVAR_FLOAT, "models further away than this are not occluders" );
idCVar r_mocOccluderMaxTris( "r_mocOccluderMaxTris", "120000", CVAR_RENDERER | CVAR_INTEGER, "triangle budget for the occluders of a view" );
idCVar r_mocOccluderMinScreenSize( "r_mocOccluderMinScreenSize", "0.15", CVAR_RENDERER | CVAR_FLOAT, "occluder surfaces whose radius is below this fraction of their distance are skipped" );
idCVar r_mocTerrainCellSize( "r_mocTerrainCellSize", "384", CVAR_RENDERER | CVAR_FLOAT, "the terrain is simplified to this grid for the occlusion buffer, 0 = full detail (needs a map restart)" );
idCVar r_mocThreads( "r_mocThreads", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "worker threads rasterizing the occluders, 0 = on the front end thread" );
idCVar r_mocHysteresis( "r_mocHysteresis", "3", CVAR_RENDERER | CVAR_INTEGER, "entities and lights are hidden after the occlusion test hid them in this many views in a row" );
idCVar r_mocResolutionDivisor( "r_mocResolutionDivisor", "4", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "the occlusion buffer is the view size divided by this", 1, 8 );
idCVar r_showMaskedOcclusionCulling( "r_showMaskedOcclusionCulling", "0", CVAR_RENDERER | CVAR_INTEGER, "1 = print occlusion culling statistics, 3 = also list the occluder surfaces, 4 = also list the culled entities" );

#ifdef USE_MOC

#include "libs/moc/MaskedOcclusionCulling.h"
#include "libs/moc/CullingThreadpool.h"

static MaskedOcclusionCulling *	moc;
static CullingThreadpool *		mocPool;
static int						mocPoolThreads;
static unsigned int				mocWidth, mocHeight;

static const unsigned int		mocBoxIndexes[36] = {
	0, 1, 2,	0, 2, 3,
	4, 6, 5,	4, 7, 6,
	0, 4, 5,	0, 5, 1,
	3, 2, 6,	3, 6, 7,
	0, 3, 7,	0, 7, 4,
	1, 5, 6,	1, 6, 2
};

typedef struct {
	const srfTriangles_t *	tri;
	idVec4 *				verts;
	int						numVerts;
	unsigned int *			indexes;
	int						numIndexes;
	int						sourceVerts;
	int						sourceIndexes;
} mocOccluder_t;

static idList<mocOccluder_t>	mocOccluders;
static idHashIndex				mocOccluderHash;
static const void *				mocOccluderWorld;

static void R_MOC_ClearOccluders( void ) {
	for ( int i = 0; i < mocOccluders.Num(); i++ ) {
		Mem_Free16( mocOccluders[i].verts );
		Mem_Free( mocOccluders[i].indexes );
	}
	mocOccluders.Clear();
	mocOccluderHash.Clear();
	mocOccluderWorld = NULL;
}

void R_MOC_FreeOccluders( void ) {
	R_MOC_ClearOccluders();
}

static void R_MOC_Decimate( const srfTriangles_t *tri, float cellSize, mocOccluder_t &occ ) {
	idHashIndex cellHash( 4096, 4096 );
	idList<int> cellOfVert;
	idList<idVec3> cellKeys;
	idList<idVec3> cellPos;
	cellOfVert.SetNum( tri->numVerts );
	for ( int v = 0; v < tri->numVerts; v++ ) {
		const idVec3 &p = tri->verts[v].xyz;
		const idVec3 key( idMath::Floor( p.x / cellSize ), idMath::Floor( p.y / cellSize ), 0.0f );
		const int hash = cellHash.GenerateKey( (int)key.x, (int)key.y );
		int c;
		for ( c = cellHash.First( hash ); c != -1; c = cellHash.Next( c ) ) {
			if ( cellKeys[c] == key ) {
				break;
			}
		}
		if ( c == -1 ) {
			c = cellKeys.Append( key );
			cellPos.Append( p );
			cellHash.Add( hash, c );
		} else if ( p.z < cellPos[c].z ) {
			cellPos[c] = p;
		}
		cellOfVert[v] = c;
	}
	occ.numVerts = cellPos.Num();
	occ.verts = (idVec4 *)Mem_Alloc16( occ.numVerts * sizeof( idVec4 ) );
	for ( int c = 0; c < cellPos.Num(); c++ ) {
		float z = cellPos[c].z;
		for ( int dy = -1; dy <= 1; dy++ ) {
			for ( int dx = -1; dx <= 1; dx++ ) {
				const idVec3 key( cellKeys[c].x + dx, cellKeys[c].y + dy, 0.0f );
				for ( int n = cellHash.First( cellHash.GenerateKey( (int)key.x, (int)key.y ) ); n != -1; n = cellHash.Next( n ) ) {
					if ( cellKeys[n] == key ) {
						z = Min( z, cellPos[n].z );
						break;
					}
				}
			}
		}
		occ.verts[c].Set( cellPos[c].x, cellPos[c].y, z, 1.0f );
	}
	occ.indexes = (unsigned int *)Mem_Alloc( tri->numIndexes * sizeof( unsigned int ) );
	occ.numIndexes = 0;
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		const int a = cellOfVert[ tri->indexes[i + 0] ];
		const int b = cellOfVert[ tri->indexes[i + 1] ];
		const int c = cellOfVert[ tri->indexes[i + 2] ];
		if ( a == b || b == c || a == c ) {
			continue;
		}
		occ.indexes[ occ.numIndexes++ ] = a;
		occ.indexes[ occ.numIndexes++ ] = b;
		occ.indexes[ occ.numIndexes++ ] = c;
	}
}

static const mocOccluder_t *R_MOC_GetOccluder( const srfTriangles_t *tri, bool terrain ) {
	const int key = mocOccluderHash.GenerateKey( (int)( (intptr_t)tri >> 4 ), 0 );
	for ( int i = mocOccluderHash.First( key ); i != -1; i = mocOccluderHash.Next( i ) ) {
		if ( mocOccluders[i].tri == tri && mocOccluders[i].sourceVerts == tri->numVerts && mocOccluders[i].sourceIndexes == tri->numIndexes ) {
			return &mocOccluders[i];
		}
	}
	mocOccluder_t occ;
	occ.tri = tri;
	occ.sourceVerts = tri->numVerts;
	occ.sourceIndexes = tri->numIndexes;
	occ.indexes = NULL;
	occ.numIndexes = tri->numIndexes;
	const float cellSize = r_mocTerrainCellSize.GetFloat();
	if ( terrain && cellSize > 0.0f ) {
		R_MOC_Decimate( tri, cellSize, occ );
	} else {
		occ.numVerts = tri->numVerts;
		occ.verts = (idVec4 *)Mem_Alloc16( tri->numVerts * sizeof( idVec4 ) );
		for ( int v = 0; v < tri->numVerts; v++ ) {
			occ.verts[v].Set( tri->verts[v].xyz.x, tri->verts[v].xyz.y, tri->verts[v].xyz.z, 1.0f );
		}
	}
	const int index = mocOccluders.Append( occ );
	mocOccluderHash.Add( key, index );
	return &mocOccluders[index];
}

static bool R_MOC_Init( void ) {
	if ( moc ) {
		return true;
	}
	moc = MaskedOcclusionCulling::Create();
	if ( !moc ) {
		return false;
	}
	static const char *impl[] = { "SSE2", "SSE4.1", "AVX2", "AVX512" };
	const int i = moc->GetImplementation();
	common->Printf( "masked occlusion culling: %s\n", ( i >= 0 && i < 4 ) ? impl[i] : "?" );
	mocWidth = mocHeight = 0;
	return true;
}

void R_MOC_Shutdown( void ) {
	R_MOC_ClearOccluders();
	delete mocPool;
	mocPool = NULL;
	mocPoolThreads = 0;
	if ( moc ) {
		MaskedOcclusionCulling::Destroy( moc );
		moc = NULL;
	}
}

static bool R_MOC_BoxOccluded( const idBounds &b, const float mvp[16] ) {
	ALIGN16( float verts[8][4] );
	for ( int i = 0; i < 8; i++ ) {
		verts[i][0] = b[ ( i ^ ( i >> 1 ) ) & 1 ][0];
		verts[i][1] = b[ ( i >> 1 ) & 1 ][1];
		verts[i][2] = b[ ( i >> 2 ) & 1 ][2];
		verts[i][3] = 1.0f;
	}
	MaskedOcclusionCulling::CullingResult result = moc->TestTriangles( &verts[0][0], mocBoxIndexes, 12, mvp,
		MaskedOcclusionCulling::BACKFACE_NONE, MaskedOcclusionCulling::CLIP_PLANE_ALL, MaskedOcclusionCulling::VertexLayout( 16, 4, 8 ) );
	return result == MaskedOcclusionCulling::OCCLUDED;
}

static ALIGN16( float mocWorldMVP[16] );
static int mocViewCount = -1;

bool R_MOC_TestBounds( const idBounds &bounds ) {
	if ( !moc || mocViewCount != tr.viewCount || !r_useMaskedOcclusionCulling.GetBool() ) {
		return false;
	}
	const idVec3 &viewOrg = tr.viewDef->renderView.vieworg;
	if ( bounds.Expand( r_znear.GetFloat() * 2.0f ).ContainsPoint( viewOrg ) ) {
		return false;
	}
	return R_MOC_BoxOccluded( bounds, mocWorldMVP );
}

bool R_MOC_TestViewDepth( float depth ) {
	if ( !moc || mocViewCount != tr.viewCount || !r_useMaskedOcclusionCulling.GetBool() ) {
		return false;
	}
	return moc->TestRect( -1.0f, -1.0f, 1.0f, 1.0f, depth ) == MaskedOcclusionCulling::OCCLUDED;
}

static bool R_MOC_IsWorldArea( const idRenderEntityLocal *edef ) {
	const idRenderModel *model = edef->parms.hModel;
	return model && !idStr::Icmpn( model->Name(), "_area", 5 );
}

static bool R_MOC_Hysteresis( bool occluded, int &occludedFrames, int &testedFrame ) {
	if ( testedFrame != tr.frameCount && testedFrame != tr.frameCount - 1 ) {
		occludedFrames = 0;
	}
	testedFrame = tr.frameCount;
	occludedFrames = occluded ? occludedFrames + 1 : 0;
	return occludedFrames >= r_mocHysteresis.GetInteger();
}

void R_MOC_CullView( void ) {
	viewDef_t *view = tr.viewDef;

	if ( !r_useMaskedOcclusionCulling.GetBool() || !view->viewEntitys || view->isSubview || view->isMirror || view->renderView.cramZNear ||
		!view->renderWorld || view->renderWorld->mapName.IsEmpty() ) {
		return;
	}
	if ( !R_MOC_Init() ) {
		return;
	}

	const double startTime = Sys_MillisecondsPrecise();

	const int vw = view->viewport.x2 - view->viewport.x1 + 1;
	const int vh = view->viewport.y2 - view->viewport.y1 + 1;
	const int div = r_mocResolutionDivisor.GetInteger();
	const unsigned int w = Max( 8, ( ( vw / div ) + 7 ) & ~7 );
	const unsigned int h = Max( 4, ( ( vh / div ) + 3 ) & ~3 );
	const int threads = idMath::ClampInt( 0, 8, r_mocThreads.GetInteger() );
	if ( threads != mocPoolThreads ) {
		delete mocPool;
		mocPool = threads > 0 ? new CullingThreadpool( threads, 2, threads, 64 ) : NULL;
		mocPoolThreads = threads;
		mocWidth = mocHeight = 0;
	}
	if ( w != mocWidth || h != mocHeight ) {
		moc->SetResolution( w, h );
		mocWidth = w;
		mocHeight = h;
		if ( mocPool ) {
			mocPool->SetBuffer( moc );
		}
	}
	if ( mocPool ) {
		mocPool->WakeThreads();
		mocPool->SetNearClipPlane( r_znear.GetFloat() );
		mocPool->ClearBuffer();
		mocPool->SetVertexLayout( MaskedOcclusionCulling::VertexLayout( 16, 4, 8 ) );
	} else {
		moc->SetNearClipPlane( r_znear.GetFloat() );
		moc->ClearBuffer();
	}

	if ( mocOccluderWorld != view->renderWorld ) {
		R_MOC_ClearOccluders();
		mocOccluderWorld = view->renderWorld;
	}

	float *worldMVP = mocWorldMVP;
	myGlMultMatrix( view->worldSpace.modelViewMatrix, view->projectionMatrix, worldMVP );
	mocViewCount = tr.viewCount;

	const idVec3 &viewOrg = view->renderView.vieworg;
	const float maxDist = r_mocOccluderMaxDistance.GetFloat();
	const float minRadius = r_mocOccluderMinRadius.GetFloat();
	int triBudget = r_mocOccluderMaxTris.GetInteger();
	const float minScreenSize = r_mocOccluderMinScreenSize.GetFloat();
	int numOccluderTris = 0;
	int numOccluders = 0;

	for ( viewEntity_t *vEnt = view->viewEntitys; vEnt; vEnt = vEnt->next ) {
		idRenderEntityLocal *edef = vEnt->entityDef;
		if ( !edef || vEnt->weaponDepthHack || vEnt->modelDepthHack != 0.0f || vEnt->etqwDither ) {
			continue;
		}
		idRenderModel *model = edef->parms.hModel;
		if ( !model || model->IsDynamicModel() != DM_STATIC ) {
			continue;
		}
		const bool area = R_MOC_IsWorldArea( edef );
		if ( !area ) {
			if ( !r_mocOccluderEntities.GetBool() || edef->parms.customShader || edef->parms.noShadow ) {
				continue;
			}
			idBounds b;
			b.FromTransformedBounds( edef->referenceBounds, edef->parms.origin, edef->parms.axis );
			if ( b.GetRadius() < minRadius || ( b.GetCenter() - viewOrg ).LengthFast() - b.GetRadius() > maxDist ) {
				continue;
			}
		}

		float mvp[16];
		myGlMultMatrix( vEnt->modelViewMatrix, view->projectionMatrix, mvp );

		bool used = false;
		for ( int s = 0; s < model->NumSurfaces(); s++ ) {
			const modelSurface_t *surf = model->Surface( s );
			const srfTriangles_t *tri = surf->geometry;
			const idMaterial *shader = R_RemapShaderBySkin( surf->shader, edef->parms.customSkin, edef->parms.customShader );
			if ( !tri || tri->numIndexes < 3 || !tri->verts || !shader ) {
				continue;
			}
			if ( !shader->IsDrawn() || shader->Coverage() != MC_OPAQUE || shader->GetSort() > SS_OPAQUE || ( shader->TestMaterialFlag( MF_NOSHADOWS ) && !area ) ) {
				continue;
			}
			if ( R_CullLocalBox( tri->bounds, vEnt->modelMatrix, 5, view->frustum ) ) {
				continue;
			}
			if ( minScreenSize > 0.0f ) {
				idBounds wb;
				wb.FromTransformedBounds( tri->bounds, edef->parms.origin, edef->parms.axis );
				const float radius = wb.GetRadius();
				const float dist = ( wb.GetCenter() - viewOrg ).LengthFast() - radius;
				if ( dist > 0.0f && radius < dist * minScreenSize ) {
					continue;
				}
			}
			const bool terrain = area && shader->HasEtqwMegaTextureStage();
			const mocOccluder_t *occ = R_MOC_GetOccluder( tri, terrain );
			const int numTris = occ->numIndexes / 3;
			if ( !numTris || numOccluderTris + numTris > triBudget ) {
				continue;
			}
			const unsigned int *indexes = occ->indexes ? occ->indexes : (const unsigned int *)tri->indexes;
			if ( mocPool ) {
				mocPool->SetMatrix( mvp );
				mocPool->RenderTriangles( occ->verts->ToFloatPtr(), indexes, numTris,
					MaskedOcclusionCulling::BACKFACE_CCW, MaskedOcclusionCulling::CLIP_PLANE_ALL );
			} else {
				moc->RenderTriangles( occ->verts->ToFloatPtr(), indexes, numTris, mvp,
					MaskedOcclusionCulling::BACKFACE_CCW, MaskedOcclusionCulling::CLIP_PLANE_ALL,
					MaskedOcclusionCulling::VertexLayout( 16, 4, 8 ) );
			}
			numOccluderTris += numTris;
			used = true;
			if ( r_showMaskedOcclusionCulling.GetInteger() == 3 ) {
				common->Printf( "MOCSURF %s %s mega=%d tris %d/%d\n", model->Name(), shader->GetName(), terrain, numTris, tri->numIndexes / 3 );
			}
		}
		numOccluders += used;
	}

	if ( mocPool ) {
		mocPool->Flush();
		mocPool->SuspendThreads();
	}

	const double occluderTime = Sys_MillisecondsPrecise();

	int numTested = 0, numCulled = 0;
	viewEntity_t **link = &view->viewEntitys;
	for ( viewEntity_t *vEnt = view->viewEntitys; vEnt; vEnt = vEnt->next ) {
		idRenderEntityLocal *edef = vEnt->entityDef;
		bool culled = false;
		if ( edef && !vEnt->weaponDepthHack && vEnt->modelDepthHack == 0.0f && !R_MOC_IsWorldArea( edef ) && !edef->parms.etqwSky && edef->referenceBounds[1].x > edef->referenceBounds[0].x ) {
			idBounds b;
			b.FromTransformedBounds( edef->referenceBounds, edef->parms.origin, edef->parms.axis );
			if ( !b.Expand( r_znear.GetFloat() * 2.0f ).ContainsPoint( viewOrg ) ) {
				numTested++;
				culled = R_MOC_Hysteresis( R_MOC_BoxOccluded( b, worldMVP ), edef->mocOccludedFrames, edef->mocTestedFrame );
			} else {
				edef->mocOccludedFrames = 0;
			}
		}
		if ( culled ) {
			numCulled++;
			if ( r_showMaskedOcclusionCulling.GetInteger() == 4 ) {
				idBounds b;
				b.FromTransformedBounds( edef->referenceBounds, edef->parms.origin, edef->parms.axis );
				common->Printf( "MOCCULL %s center %s size %s dist %.0f\n", edef->parms.hModel ? edef->parms.hModel->Name() : "?", b.GetCenter().ToString(0), ( b[1] - b[0] ).ToString(0), ( b.GetCenter() - viewOrg ).Length() );
			}
			edef->viewCount = -1;
			edef->viewEntity = NULL;
		} else {
			*link = vEnt;
			link = &vEnt->next;
		}
	}
	*link = NULL;

	int numLightsCulled = 0;
	viewLight_t **llink = &view->viewLights;
	for ( viewLight_t *vLight = view->viewLights; vLight; vLight = vLight->next ) {
		idRenderLightLocal *ldef = vLight->lightDef;
		bool culled = false;
		if ( ldef && !ldef->parms.parallel && ldef->frustumTris && !ldef->lightShader->IsAmbientLight() ) {
			const idBounds &b = ldef->frustumTris->bounds;
			if ( !b.Expand( r_znear.GetFloat() * 2.0f ).ContainsPoint( viewOrg ) ) {
				culled = R_MOC_Hysteresis( R_MOC_BoxOccluded( b, worldMVP ), ldef->mocOccludedFrames, ldef->mocTestedFrame );
			} else {
				ldef->mocOccludedFrames = 0;
			}
		}
		if ( culled ) {
			numLightsCulled++;
			ldef->viewCount = -1;
			ldef->viewLight = NULL;
		} else {
			*llink = vLight;
			llink = &vLight->next;
		}
	}
	*llink = NULL;

	if ( r_showMaskedOcclusionCulling.GetBool() ) {
		const double endTime = Sys_MillisecondsPrecise();
		common->Printf( "moc: %.2f msec (occluders %.2f, tests %.2f), occluders %d (%d tris), entities %d/%d culled, lights %d culled\n",
			endTime - startTime, occluderTime - startTime, endTime - occluderTime, numOccluders, numOccluderTris, numCulled, numTested, numLightsCulled );
	}
}

#else

void R_MOC_CullView( void ) {
}

bool R_MOC_TestBounds( const idBounds &bounds ) {
	return false;
}

bool R_MOC_TestViewDepth( float depth ) {
	return false;
}

void R_MOC_Shutdown( void ) {
}

#endif
