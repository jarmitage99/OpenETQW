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

#include <atomic>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/Image.h"
#include "renderer/VertexCache.h"

idCVar r_sunShadowBackFaces( "r_sunShadowBackFaces", "1", CVAR_RENDERER | CVAR_BOOL, "the sides of sun shadow casters turned away from the sun are in their shadow, like the retail stencil shadows" );
static idCVar r_etqwLightFade( "r_etqwLightFade", "0.15", CVAR_RENDERER | CVAR_FLOAT, "ETQW lights fade out over this part of their maxVisDist" );
idCVar r_etqwUnifiedSun( "r_etqwUnifiedSun", "1", CVAR_RENDERER | CVAR_BOOL, "draw the ETQW sun and ambient light in one pass (etqw_sun.vfp)" );
idCVar r_sunShadowMaps( "r_sunShadowMaps", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "cascaded shadow maps for the ETQW sun" );
idCVar r_sunShadowMapSize( "r_sunShadowMapSize", "1024", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "size of one of the four sun shadow cascades, needs vid_restart", 256, 4096 );
idCVar r_sunShadowSplits( "r_sunShadowSplits", "750 2000 5000 12000", CVAR_RENDERER | CVAR_ARCHIVE, "view distances where the four sun shadow cascades end" );
idCVar r_sunShadowBlend( "r_sunShadowBlend", "0.15", CVAR_RENDERER | CVAR_FLOAT, "fraction of a cascade that blends into the next one (the last one fades out)" );
idCVar r_sunShadowPolygonFactor( "r_sunShadowPolygonFactor", "2", CVAR_RENDERER | CVAR_FLOAT, "slope scaled depth bias of the shadow casters" );
idCVar r_sunShadowPolygonUnits( "r_sunShadowPolygonUnits", "64", CVAR_RENDERER | CVAR_FLOAT, "constant depth bias of the shadow casters" );
idCVar r_sunShadowNormalOffset( "r_sunShadowNormalOffset", "0.75", CVAR_RENDERER | CVAR_FLOAT, "shadow texels the receiver moves out along its normal where it faces the sun" );
idCVar r_sunShadowNormalOffsetSlope( "r_sunShadowNormalOffsetSlope", "1.25", CVAR_RENDERER | CVAR_FLOAT, "shadow texels added to the normal offset as the receiver turns away from the sun" );
idCVar r_sunShadowFarInterval( "r_sunShadowFarInterval", "3", CVAR_RENDERER | CVAR_INTEGER, "the far cascade lags up to this many frames behind moving casters" );
idCVar r_sunShadowMinCasterTexels( "r_sunShadowMinCasterTexels", "2", CVAR_RENDERER | CVAR_FLOAT, "casters smaller than this many texels of a cascade are skipped" );
idCVar r_sunShadowReuse( "r_sunShadowReuse", "1", CVAR_RENDERER | CVAR_BOOL, "keep the cascades whose square and casters didn't change" );
idCVar r_sunShadowGuard( "r_sunShadowGuard", "0.1", CVAR_RENDERER | CVAR_FLOAT, "fraction of a cascade around the view the casters are drawn for, a cascade is kept while the view stays inside it" );
idCVar r_sunShadowOcclusion( "r_sunShadowOcclusion", "1", CVAR_RENDERER | CVAR_BOOL, "skip the cascades hidden in the occlusion buffer or beyond the world" );
idCVar r_sunShadowStaticBatches( "r_sunShadowStaticBatches", "1", CVAR_RENDERER | CVAR_BOOL, "merge the static sun shadow casters of the map into batches (needs a map restart)" );
static idCVar r_sunShadowReceive( "r_sunShadowReceive", "1", CVAR_RENDERER | CVAR_BOOL, "debug: 0 = the shadow maps are drawn but not used" );
static idCVar r_sunShadowDebug( "r_sunShadowDebug", "0", CVAR_RENDERER | CVAR_BOOL, "tint the cascades: red, green, blue, yellow" );
idCVar r_showSunShadows( "r_showSunShadows", "0", CVAR_RENDERER | CVAR_INTEGER, "1 = print sun shadow statistics, 2 = also the dynamic casters near the view" );

static const int SUN_CASCADES = 4;
static const float SUN_MAX_MAP_COORD = 65536.0f;
static const float SUN_DEFAULT_SPLITS[SUN_CASCADES] = { 750.0f, 2000.0f, 5000.0f, 12000.0f };

typedef struct {
	idImage *			image;
	float				ref;
	bool				hasMatrix;
	float				matrix[16];
} sunAlpha_t;

typedef struct {
	const srfTriangles_t *	tri;
	float					modelMatrix[16];
	sunAlpha_t				alpha;
	int						cascadeMask;
	int						dither;
} sunShadowCaster_t;

typedef struct {
	int					numEdges;
	float				edge[8][3];
	idVec2				mins, maxs;
	float				zMin;
	float				minRadius;
} sunCull_t;

typedef struct {
	float				cx, cy;
	float				side;
	float				zTop;
	float				depth;
	float				texel;
	float				polyFactor, polyUnits;
} sunCascadeParms_t;

struct etqwSunShadow_t {
	bool				shadows;
	bool				draw[SUN_CASCADES];
	float				lightView[SUN_CASCADES][16];
	float				lightProject[SUN_CASCADES][16];
	float				polyFactor, polyUnits;
	float				axes[3][4];
	float				cascade[SUN_CASCADES][2][4];
	float				blendScale[4];
	float				blendBias[4];
	float				forward[4];
	float				samples[2][4];
	float				parms[4];
	sunShadowCaster_t *	casters;
	int					numCasters;
	int *				cellMasks;
	bool *				batchedVisible;
	short *				batchedDither;
};

static struct {
	idVec3				sunDir;
	int					size;
	int					atlasGeneration;
	sunCascadeParms_t	parms[SUN_CASCADES];
	sunCull_t			cull[SUN_CASCADES];
	unsigned int		signature[SUN_CASCADES];
	int					frame[SUN_CASCADES];
	bool				valid[SUN_CASCADES];
} sunCache;

static std::atomic<int> sunAtlasGeneration( 1 );

static const idMaterial *sunLightShader;
static const idMaterial *ambientLightShader;

const idMaterial *R_ETQW_SunLightShader( void ) {
	if ( !sunLightShader ) {
		sunLightShader = declManager->FindMaterial( "lights/etqwport_sun", false );
	}
	return sunLightShader;
}

static const idMaterial *R_ETQW_AmbientLightShader( void ) {
	if ( !ambientLightShader ) {
		ambientLightShader = declManager->FindMaterial( "lights/etqwport_ambient", false );
	}
	return ambientLightShader;
}

bool R_ETQW_UnifiedSunActive( void ) {
	return r_etqwUnifiedSun.GetBool() && tr.sunValid && tr.backEndRenderer == BE_ARB2;
}

void R_ETQW_FilterViewLights( void ) {
	const bool sunLit = tr.sunColor.x > 0.001f || tr.sunColor.y > 0.001f || tr.sunColor.z > 0.001f;
	const idMaterial *ambient = R_ETQW_UnifiedSunActive() && sunLit ? R_ETQW_AmbientLightShader() : NULL;
	const idVec3 &viewOrg = tr.viewDef->renderView.vieworg;
	const float distScale = tr.viewDef->renderView.fov_x * ( 1.0f / 90.0f );
	viewLight_t **link = &tr.viewDef->viewLights;
	for ( viewLight_t *vLight = tr.viewDef->viewLights; vLight; vLight = vLight->next ) {
		bool culled = false;
		if ( vLight->lightDef && vLight->lightDef->parms.maxVisDist > 0.0f && r_useMaxVisDist.GetBool() ) {
			const float dist = ( vLight->lightDef->parms.origin - viewOrg ).LengthFast() * distScale;
			const float maxDist = vLight->lightDef->parms.maxVisDist * r_maxVisDistScale.GetFloat();
			const float band = maxDist * r_etqwLightFade.GetFloat();
			culled = dist >= maxDist;
			vLight->etqwFade = band > 0.0f ? idMath::ClampFloat( 0.0f, 1.0f, ( maxDist - dist ) / band ) : 1.0f;
		}
		if ( culled || ( ambient && vLight->lightDef && vLight->lightDef->lightShader == ambient && !vLight->lightDef->parms.etqwInsideOnly ) ) {
			vLight->lightDef->viewCount = -1;
			vLight->lightDef->viewLight = NULL;
			continue;
		}
		*link = vLight;
		link = &vLight->next;
	}
	*link = NULL;
}

idCVar r_sunShadowProxies( "r_sunShadowProxies", "1", CVAR_RENDERER | CVAR_BOOL, "the invisible shadow proxy surfaces (textures/common/shadow*) cast sun shadows (map restart)" );

static const idMaterial *R_ETQW_CasterShader( const idRenderEntityLocal *def, const modelSurface_t *surf, const viewDef_t *view, sunAlpha_t *alpha ) {
	const idMaterial *shader = R_RemapShaderBySkin( surf->shader, def->parms.customSkin, def->parms.customShader );
	memset( alpha, 0, sizeof( *alpha ) );
	if ( !shader || !shader->SurfaceCastsShadow() ) {
		return NULL;
	}
	if ( !shader->IsDrawn() ) {
		return r_sunShadowProxies.GetBool() ? shader : NULL;
	}
	if ( shader->Coverage() == MC_TRANSLUCENT ) {
		return NULL;
	}
	if ( shader->HasEtqwMegaTextureStage() ) {
		return NULL;
	}
	if ( shader->Deform() != DFRM_NONE && shader->Deform() != DFRM_TURB ) {
		return NULL;
	}
	if ( shader->Coverage() == MC_PERFORATED ) {
		const shaderStage_t *stage = NULL;
		for ( int i = 0; i < shader->GetNumStages(); i++ ) {
			if ( shader->GetStage( i )->hasAlphaTest && shader->GetStage( i )->texture.image ) {
				stage = shader->GetStage( i );
				break;
			}
		}
		if ( !stage ) {
			return NULL;
		}
		const float *regs = shader->ConstantRegisters();
		if ( !regs ) {
			float *evaluated = (float *)_alloca( shader->GetNumRegisters() * sizeof( float ) );
			shader->EvaluateRegisters( evaluated, def->parms.shaderParms, view, def->parms.referenceSound );
			regs = evaluated;
		}
		alpha->image = stage->texture.image;
		alpha->ref = regs[ stage->alphaTestRegister ];
		alpha->hasMatrix = stage->texture.hasMatrix;
		if ( alpha->hasMatrix ) {
			RB_GetShaderTextureMatrix( regs, &stage->texture, alpha->matrix );
		}
	}
	return shader;
}

static bool R_ETQW_CasterVisible( const idRenderEntityLocal *def, const viewDef_t *view, int *dither ) {
	*dither = 0;
	if ( def->connectedArea >= 0 && view->areaNum >= 0 && def->world->EtqwAreaGroup( view->areaNum ) != def->connectedArea ) {
		return false;
	}
	if ( def->parms.suppressShadowInViewID && def->parms.suppressShadowInViewID == view->renderView.viewID ) {
		return false;
	}
	if ( def->parms.maxVisDist > 0.0f && r_useMaxVisDist.GetBool() ) {
		bool culled;
		const int d = R_ETQW_DistanceDither( def, view, &culled );
		if ( culled ) {
			return false;
		}
		if ( d ) {
			const int level = Min( ( abs( d ) + 16 ) & ~31, 224 );
			*dither = level ? ( d < 0 ? -level : level ) : ( d < 0 ? -32 : 32 );
		}
	}
	return true;
}

static bool R_ETQW_ModelMayCast( const idRenderEntityLocal *def ) {
	const idRenderModel *model = def->parms.hModel;
	if ( !model->NumSurfaces() ) {
		return true;
	}
	for ( int s = 0; s < model->NumSurfaces(); s++ ) {
		const idMaterial *shader = R_RemapShaderBySkin( model->Surface( s )->shader, def->parms.customSkin, def->parms.customShader );
		if ( !shader || !shader->SurfaceCastsShadow() ) {
			continue;
		}
		if ( shader->IsDrawn() && ( shader->Coverage() == MC_TRANSLUCENT || shader->HasEtqwMegaTextureStage() ||
			( shader->Deform() != DFRM_NONE && shader->Deform() != DFRM_TURB ) ) ) {
			continue;
		}
		return true;
	}
	return false;
}

static const float SUN_BATCH_CELL = 2048.0f;

typedef struct {
	idVec3				xyz;
	idVec2				st;
} sunBatchVert_t;

typedef struct {
	int					def;
	int					firstIndex;
	int					numIndexes;
} sunRun_t;

typedef struct {
	idImage *			image;
	float				alphaRef;
	int					firstIndex;
	int					numIndexes;
	idList<sunRun_t>	runs;
} sunBatch_t;

typedef struct {
	idBounds			bounds;
	idList<sunBatch_t>	batches;
} sunCell_t;

typedef struct {
	GLuint				vbo, ibo;
} sunBuffers_t;

static struct {
	bool						built;
	const idRenderWorldLocal *	world;
	idBounds					worldBounds;
	idList<sunCell_t>			cells;
	idList<idRenderEntityLocal *> batchedDefs;
	idList<idBounds>			batchedBounds;
	int							numRemoved;
	idList<sunBatchVert_t>		verts;
	int							numVerts;
	idList<int>					indexes;
	sunBuffers_t *				buffers;
} sunStatic;

static void R_ETQW_FreeStaticBatches( bool contextLost = false ) {
	R_SMP_WaitIdle();
	sunBuffers_t *buffers = sunStatic.buffers;
	if ( buffers ) {
		R_RunOnGLThread( [buffers, contextLost]() {
			if ( buffers->vbo && !contextLost ) {
				const GLuint names[2] = { buffers->vbo, buffers->ibo };
				qglDeleteBuffersARB( 2, names );
			}
			delete buffers;
		} );
	}
	sunStatic.buffers = NULL;
	for ( int i = 0; i < sunStatic.batchedDefs.Num(); i++ ) {
		if ( sunStatic.batchedDefs[i] ) {
			sunStatic.batchedDefs[i]->sunBatchIndex = -1;
		}
	}
	sunStatic.built = false;
	sunStatic.world = NULL;
	sunStatic.worldBounds.Clear();
	sunStatic.cells.Clear();
	sunStatic.batchedDefs.Clear();
	sunStatic.batchedBounds.Clear();
	sunStatic.numRemoved = 0;
	sunStatic.verts.Clear();
	sunStatic.indexes.Clear();
	sunStatic.numVerts = 0;
}

void R_ETQW_SunShadowWorldFreed( const idRenderWorldLocal *world ) {
	if ( sunStatic.world && sunStatic.world != world ) {
		return;
	}
	R_ETQW_FreeStaticBatches();
	memset( &sunCache, 0, sizeof( sunCache ) );
}

void R_ETQW_SunShadowEntityChanged( idRenderEntityLocal *def, const renderEntity_t *newParms ) {
	const int index = def->sunBatchIndex;
	if ( index < 0 || index >= sunStatic.batchedDefs.Num() || sunStatic.batchedDefs[index] != def ) {
		def->sunBatchIndex = -1;
		return;
	}
	if ( newParms ) {
		const renderEntity_t &p = def->parms;
		if ( newParms->hModel == p.hModel && newParms->origin == p.origin && newParms->axis == p.axis &&
			newParms->customSkin == p.customSkin && newParms->customShader == p.customShader &&
			newParms->noShadow == p.noShadow && newParms->noSunShadow == p.noSunShadow &&
			newParms->minVisDist == p.minVisDist ) {
			return;
		}
	}
	sunStatic.batchedDefs[index] = NULL;
	def->sunBatchIndex = -1;
	sunStatic.numRemoved++;
}

static bool R_ETQW_IsStaticCaster( const idRenderEntityLocal *def ) {
	const idRenderModel *model = def->parms.hModel;
	if ( !model || model->IsDynamicModel() != DM_STATIC || def->parms.noShadow || def->parms.noSunShadow || def->parms.callback ) {
		return false;
	}
	if ( def->parms.minVisDist > 0.0f ) {
		return false;
	}
	const char *name = model->Name();
	return !idStr::Icmpn( name, "_area", 5 ) || !idStr::Icmpn( name, "_lodentity", 10 ) || !idStr::Icmpn( name, "_etqwinst", 9 );
}

static void R_ETQW_BuildStaticBatches( const idRenderWorldLocal *world, const viewDef_t *view ) {
	R_ETQW_FreeStaticBatches();
	sunStatic.built = true;
	sunStatic.world = world;

	sunStatic.worldBounds.Clear();
	const idBounds mapLimits = idBounds( vec3_origin ).Expand( SUN_MAX_MAP_COORD );
	for ( int e = 0; e < world->entityDefs.Num(); e++ ) {
		const idRenderEntityLocal *def = world->entityDefs[e];
		if ( def && def->parms.hModel && !def->referenceBounds.IsCleared() ) {
			idBounds wb;
			wb.FromTransformedBounds( def->referenceBounds, def->parms.origin, def->parms.axis );
			if ( def->parms.noShadow && !( mapLimits.ContainsPoint( wb[0] ) && mapLimits.ContainsPoint( wb[1] ) ) ) {
				continue;
			}
			sunStatic.worldBounds += wb;
		}
	}
	if ( !r_sunShadowStaticBatches.GetBool() ) {
		return;
	}
	const int startTime = Sys_Milliseconds();

	typedef struct {
		int				cell;
		sunAlpha_t		alpha;
		const srfTriangles_t *tri;
		float			modelMatrix[16];
		int				def;
	} pending_t;
	idList<pending_t> pending;
	pending.SetGranularity( 4096 );
	idHashIndex cellHash;
	idList<idVec2> cellKeys;

	for ( int e = 0; e < world->entityDefs.Num(); e++ ) {
		idRenderEntityLocal *def = world->entityDefs[e];
		if ( !def || !R_ETQW_IsStaticCaster( def ) ) {
			continue;
		}
		float modelMatrix[16];
		R_AxisToModelMatrix( def->parms.axis, def->parms.origin, modelMatrix );
		idRenderModel *model = def->parms.hModel;
		bool any = false;
		for ( int s = 0; s < model->NumSurfaces(); s++ ) {
			const modelSurface_t *surf = model->Surface( s );
			const srfTriangles_t *tri = surf->geometry;
			if ( !tri || tri->numIndexes < 3 || !tri->verts ) {
				continue;
			}
			sunAlpha_t alpha;
			if ( !R_ETQW_CasterShader( def, surf, view, &alpha ) ) {
				continue;
			}
			idBounds wb;
			wb.FromTransformedBounds( tri->bounds, def->parms.origin, def->parms.axis );
			const idVec3 c = wb.GetCenter();
			const idVec2 key( idMath::Floor( c.x / SUN_BATCH_CELL ), idMath::Floor( c.y / SUN_BATCH_CELL ) );
			const int hash = cellHash.GenerateKey( (int)key.x, (int)key.y );
			int cell;
			for ( cell = cellHash.First( hash ); cell != -1; cell = cellHash.Next( cell ) ) {
				if ( cellKeys[cell] == key ) {
					break;
				}
			}
			if ( cell == -1 ) {
				cell = cellKeys.Append( key );
				cellHash.Add( hash, cell );
				sunCell_t &newCell = sunStatic.cells.Alloc();
				newCell.bounds.Clear();
			}
			sunStatic.cells[cell].bounds += wb;
			pending_t &p = pending.Alloc();
			p.cell = cell;
			p.alpha = alpha;
			p.tri = tri;
			p.def = sunStatic.batchedDefs.Num();
			memcpy( p.modelMatrix, modelMatrix, sizeof( modelMatrix ) );
			any = true;
		}
		if ( any ) {
			def->sunBatchIndex = sunStatic.batchedDefs.Num();
			sunStatic.batchedDefs.Append( def );
			idBounds wb;
			wb.FromTransformedBounds( def->referenceBounds, def->parms.origin, def->parms.axis );
			sunStatic.batchedBounds.Append( wb );
		}
	}

	int totalVerts = 0, totalIndexes = 0;
	for ( int i = 0; i < pending.Num(); i++ ) {
		totalVerts += pending[i].tri->numVerts;
		totalIndexes += pending[i].tri->numIndexes;
	}
	sunStatic.verts.SetNum( totalVerts );
	sunStatic.indexes.SetNum( totalIndexes );
	int numVerts = 0, numIndexes = 0;

	idList< idList<int> > cellSurfaces;
	cellSurfaces.SetNum( sunStatic.cells.Num() );
	for ( int i = 0; i < pending.Num(); i++ ) {
		cellSurfaces[ pending[i].cell ].Append( i );
	}
	for ( int cell = 0; cell < sunStatic.cells.Num(); cell++ ) {
		const idList<int> &surfaces = cellSurfaces[cell];
		idList<int> keys;
		for ( int i = 0; i < surfaces.Num(); i++ ) {
			const sunAlpha_t &a = pending[ surfaces[i] ].alpha;
			int k;
			for ( k = 0; k < keys.Num(); k++ ) {
				const sunAlpha_t &b = pending[ keys[k] ].alpha;
				if ( a.image == b.image && a.ref == b.ref ) {
					break;
				}
			}
			if ( k == keys.Num() ) {
				keys.Append( surfaces[i] );
			}
		}
		for ( int k = 0; k < keys.Num(); k++ ) {
			const sunAlpha_t &key = pending[ keys[k] ].alpha;
			sunBatch_t batch;
			batch.image = key.image;
			batch.alphaRef = key.ref;
			batch.firstIndex = numIndexes;
			for ( int i = 0; i < surfaces.Num(); i++ ) {
				const pending_t &p = pending[ surfaces[i] ];
				if ( p.alpha.image != key.image || p.alpha.ref != key.ref ) {
					continue;
				}
				const int firstVert = numVerts;
				sunBatchVert_t *out = &sunStatic.verts[firstVert];
				numVerts += p.tri->numVerts;
				const float *m = p.modelMatrix;
				const float *tm = p.alpha.matrix;
				for ( int v = 0; v < p.tri->numVerts; v++ ) {
					const idVec3 &x = p.tri->verts[v].xyz;
					out[v].xyz.x = x.x * m[0] + x.y * m[4] + x.z * m[8] + m[12];
					out[v].xyz.y = x.x * m[1] + x.y * m[5] + x.z * m[9] + m[13];
					out[v].xyz.z = x.x * m[2] + x.y * m[6] + x.z * m[10] + m[14];
					const idVec2 &st = p.tri->verts[v].st;
					if ( p.alpha.hasMatrix ) {
						out[v].st.x = st.x * tm[0] + st.y * tm[4] + tm[12];
						out[v].st.y = st.x * tm[1] + st.y * tm[5] + tm[13];
					} else {
						out[v].st = st;
					}
				}
				int *outIndexes = &sunStatic.indexes[numIndexes];
				for ( int j = 0; j < p.tri->numIndexes; j++ ) {
					outIndexes[j] = firstVert + p.tri->indexes[j];
				}
				if ( batch.runs.Num() && batch.runs[ batch.runs.Num() - 1 ].def == p.def ) {
					batch.runs[ batch.runs.Num() - 1 ].numIndexes += p.tri->numIndexes;
				} else {
					sunRun_t &run = batch.runs.Alloc();
					run.def = p.def;
					run.firstIndex = numIndexes;
					run.numIndexes = p.tri->numIndexes;
				}
				numIndexes += p.tri->numIndexes;
			}
			batch.numIndexes = numIndexes - batch.firstIndex;
			if ( batch.numIndexes ) {
				sunStatic.cells[cell].batches.Append( batch );
			}
		}
	}

	sunStatic.numVerts = sunStatic.verts.Num();
	common->Printf( "sun shadows: %d static casters in %d cells, %d vertexes, %d triangles (%d msec)\n", sunStatic.batchedDefs.Num(),
		sunStatic.cells.Num(), sunStatic.verts.Num(), sunStatic.indexes.Num() / 3, Sys_Milliseconds() - startTime );

	sunBuffers_t *buffers = new sunBuffers_t;
	buffers->vbo = buffers->ibo = 0;
	sunStatic.buffers = buffers;
	idList<sunBatchVert_t> *verts = new idList<sunBatchVert_t>;
	idList<int> *indexes = new idList<int>;
	verts->Swap( sunStatic.verts );
	indexes->Swap( sunStatic.indexes );
	R_RunOnGLThread( [buffers, verts, indexes]() {
		if ( verts->Num() ) {
			qglGenBuffersARB( 1, &buffers->vbo );
			qglGenBuffersARB( 1, &buffers->ibo );
			qglBindBufferARB( GL_ARRAY_BUFFER_ARB, buffers->vbo );
			qglBufferDataARB( GL_ARRAY_BUFFER_ARB, verts->Num() * sizeof( sunBatchVert_t ), verts->Ptr(), GL_STATIC_DRAW_ARB );
			qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, buffers->ibo );
			qglBufferDataARB( GL_ELEMENT_ARRAY_BUFFER_ARB, indexes->Num() * sizeof( int ), indexes->Ptr(), GL_STATIC_DRAW_ARB );
			qglBindBufferARB( GL_ARRAY_BUFFER_ARB, 0 );
			qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, 0 );
		}
		delete verts;
		delete indexes;
	} );
}

static void R_ETQW_CullHull( const idVec3 corners[8], float margin, sunCull_t &cull ) {
	idVec2 pts[8];
	for ( int i = 0; i < 8; i++ ) {
		pts[i].Set( corners[i].x, corners[i].y );
	}
	for ( int i = 1; i < 8; i++ ) {
		const idVec2 p = pts[i];
		int j = i - 1;
		while ( j >= 0 && ( pts[j].x > p.x || ( pts[j].x == p.x && pts[j].y > p.y ) ) ) {
			pts[j + 1] = pts[j];
			j--;
		}
		pts[j + 1] = p;
	}
	idVec2 hull[16];
	int n = 0;
	for ( int i = 0; i < 8; i++ ) {
		while ( n >= 2 && ( hull[n-1] - hull[n-2] ).x * ( pts[i] - hull[n-2] ).y - ( hull[n-1] - hull[n-2] ).y * ( pts[i] - hull[n-2] ).x <= 0.0f ) {
			n--;
		}
		hull[n++] = pts[i];
	}
	for ( int i = 6, lower = n + 1; i >= 0; i-- ) {
		while ( n >= lower && ( hull[n-1] - hull[n-2] ).x * ( pts[i] - hull[n-2] ).y - ( hull[n-1] - hull[n-2] ).y * ( pts[i] - hull[n-2] ).x <= 0.0f ) {
			n--;
		}
		hull[n++] = pts[i];
	}
	n--;

	cull.mins = cull.maxs = hull[0];
	cull.numEdges = 0;
	for ( int i = 0; i < n; i++ ) {
		const idVec2 &a = hull[i];
		const idVec2 &b = hull[( i + 1 ) % n];
		cull.mins.x = Min( cull.mins.x, a.x );
		cull.mins.y = Min( cull.mins.y, a.y );
		cull.maxs.x = Max( cull.maxs.x, a.x );
		cull.maxs.y = Max( cull.maxs.y, a.y );
		idVec2 normal( b.y - a.y, a.x - b.x );
		const float len = normal.Length();
		if ( len < 1e-3f || cull.numEdges == 8 ) {
			continue;
		}
		normal /= len;
		float *e = cull.edge[cull.numEdges++];
		e[0] = normal.x;
		e[1] = normal.y;
		e[2] = normal * a + margin;
	}
	cull.mins -= idVec2( margin, margin );
	cull.maxs += idVec2( margin, margin );
}

static bool R_ETQW_CullBox( const sunCull_t &cull, const idVec3 &c, const idVec3 &e ) {
	if ( c.z + e.z < cull.zMin ) {
		return false;
	}
	if ( c.x + e.x < cull.mins.x || c.x - e.x > cull.maxs.x || c.y + e.y < cull.mins.y || c.y - e.y > cull.maxs.y ) {
		return false;
	}
	for ( int i = 0; i < cull.numEdges; i++ ) {
		const float *edge = cull.edge[i];
		const float d = edge[0] * c.x + edge[1] * c.y - idMath::Fabs( edge[0] ) * e.x - idMath::Fabs( edge[1] ) * e.y;
		if ( d > edge[2] ) {
			return false;
		}
	}
	return true;
}

static void R_ETQW_LightSpaceBox( const idBounds &wb, const idVec3 axes[3], idVec3 &lc, idVec3 &le ) {
	const idVec3 wc = wb.GetCenter();
	const idVec3 we = wb[1] - wc;
	for ( int i = 0; i < 3; i++ ) {
		lc[i] = wc * axes[i];
		le[i] = idMath::Fabs( axes[i].x ) * we.x + idMath::Fabs( axes[i].y ) * we.y + idMath::Fabs( axes[i].z ) * we.z;
	}
}

static ID_INLINE unsigned int R_ETQW_Hash( unsigned int hash, unsigned int value ) {
	for ( int i = 0; i < 4; i++ ) {
		hash = ( hash ^ ( ( value >> ( i * 8 ) ) & 0xff ) ) * 16777619u;
	}
	return hash;
}

static void R_ETQW_SunSplits( float splits[SUN_CASCADES] ) {
	float s[SUN_CASCADES];
	const int n = sscanf( r_sunShadowSplits.GetString(), "%f %f %f %f", &s[0], &s[1], &s[2], &s[3] );
	bool ok = ( n == SUN_CASCADES ) && s[0] > r_znear.GetFloat();
	for ( int i = 1; ok && i < SUN_CASCADES; i++ ) {
		ok = s[i] > s[i - 1];
	}
	if ( !ok ) {
		common->Warning( "r_sunShadowSplits \"%s\" is not four increasing distances, using the default", r_sunShadowSplits.GetString() );
		r_sunShadowSplits.SetString( va( "%g %g %g %g", SUN_DEFAULT_SPLITS[0], SUN_DEFAULT_SPLITS[1], SUN_DEFAULT_SPLITS[2], SUN_DEFAULT_SPLITS[3] ) );
		memcpy( s, SUN_DEFAULT_SPLITS, sizeof( s ) );
	}
	memcpy( splits, s, sizeof( s ) );
}

typedef struct {
	idRenderEntityLocal *	def;
	int						mask;
	int						dither;
} sunCandidate_t;

typedef struct {
	viewDef_t *				view;
	etqwSunShadow_t *		sun;
	idRenderWorldLocal *	world;
	int						size;
	bool					staticBatches;
	idBounds				worldBounds;
	idVec3					axes[3];
	float					worldZMax;
	float					splits[SUN_CASCADES];
	float					band[SUN_CASCADES];
	float					offsetBase, offsetSlope;
	idVec3					viewOrg, viewFwd;
	bool					active[SUN_CASCADES];
	bool					keep[SUN_CASCADES];
	sunCascadeParms_t		wanted[SUN_CASCADES];
	sunCull_t				cull[SUN_CASCADES];
	int						numHiddenCascades;
	unsigned int			signature[SUN_CASCADES];
	int *					cellMasks;
	idList<sunCandidate_t>	candidates;
	int						numAreas;
	int						drawMask;
	int						numKept;
} sunSetup_t;

static void R_ETQW_SunFitCascades( sunSetup_t &st ) {
	viewDef_t *view = st.view;
	const int size = st.size;
	const idBounds &worldBounds = st.worldBounds;

	idVec3 (&axes)[3] = st.axes;
	axes[2] = tr.sunDirection;
	axes[0] = idVec3( 0, 0, 1 ).Cross( axes[2] );
	if ( axes[0].Normalize() < 0.01f ) {
		axes[0].Set( 1, 0, 0 );
	}
	axes[1] = axes[2].Cross( axes[0] );

	const int atlasGeneration = sunAtlasGeneration.load();
	if ( sunCache.size != size || ( sunCache.sunDir - axes[2] ).LengthSqr() > 1e-8f || sunCache.atlasGeneration != atlasGeneration ) {
		memset( &sunCache, 0, sizeof( sunCache ) );
		sunCache.size = size;
		sunCache.sunDir = axes[2];
		sunCache.atlasGeneration = atlasGeneration;
	}

	idVec3 worldLightCenter, worldLightExtents;
	R_ETQW_LightSpaceBox( worldBounds, axes, worldLightCenter, worldLightExtents );
	const float worldZMin = worldLightCenter.z - worldLightExtents.z;
	const float worldZMax = st.worldZMax = worldLightCenter.z + worldLightExtents.z;

	float (&splits)[SUN_CASCADES] = st.splits;
	R_ETQW_SunSplits( splits );
	const float blend = idMath::ClampFloat( 0.01f, 0.5f, r_sunShadowBlend.GetFloat() );
	const float offsetBase = st.offsetBase = Max( 0.0f, r_sunShadowNormalOffset.GetFloat() );
	const float offsetSlope = st.offsetSlope = Max( 0.0f, r_sunShadowNormalOffsetSlope.GetFloat() );
	const float marginTexels = idMath::Ceil( offsetBase + offsetSlope ) + 3.0f;

	const idVec3 &viewOrg = st.viewOrg = view->renderView.vieworg;
	const idVec3 &viewFwd = st.viewFwd = view->renderView.viewaxis[0];
	const idVec3 &viewLeft = view->renderView.viewaxis[1];
	const idVec3 &viewUp = view->renderView.viewaxis[2];
	const float tx = idMath::Tan( DEG2RAD( view->renderView.fov_x * 0.5f ) );
	const float ty = idMath::Tan( DEG2RAD( view->renderView.fov_y * 0.5f ) );

	float maxGeometryDepth = 0.0f;
	for ( int i = 0; i < 8; i++ ) {
		const idVec3 corner( worldBounds[i & 1].x, worldBounds[( i >> 1 ) & 1].y, worldBounds[( i >> 2 ) & 1].z );
		maxGeometryDepth = Max( maxGeometryDepth, ( corner - viewOrg ) * viewFwd );
	}

	const float guard = idMath::ClampFloat( 0.0f, 0.5f, r_sunShadowGuard.GetFloat() );
	bool (&active)[SUN_CASCADES] = st.active;
	bool (&keep)[SUN_CASCADES] = st.keep;
	sunCascadeParms_t (&wanted)[SUN_CASCADES] = st.wanted;
	sunCull_t (&cull)[SUN_CASCADES] = st.cull;
	float (&band)[SUN_CASCADES] = st.band;
	float start = r_znear.GetFloat();
	bool hidden = false;
	int &numHiddenCascades = st.numHiddenCascades;
	numHiddenCascades = 0;
	for ( int c = 0; c < SUN_CASCADES; c++ ) {
		const float n = start;
		const float f = splits[c];
		band[c] = Max( 1.0f, ( f - n ) * blend );
		start = f - band[c];

		if ( c > 0 && !hidden && r_sunShadowOcclusion.GetBool() && ( n >= maxGeometryDepth || R_MOC_TestViewDepth( n ) ) ) {
			hidden = true;
		}
		active[c] = !hidden;
		numHiddenCascades += hidden;

		idVec3 corners[8];
		idBounds sliceBox;
		sliceBox.Clear();
		for ( int i = 0; i < 8; i++ ) {
			const float d = ( i & 4 ) ? f : n;
			const idVec3 p = viewOrg + viewFwd * d + viewLeft * ( ( i & 1 ) ? d * tx : -d * tx ) + viewUp * ( ( i & 2 ) ? d * ty : -d * ty );
			corners[i].Set( p * axes[0], p * axes[1], p * axes[2] );
			sliceBox.AddPoint( corners[i] );
		}
		const float sliceZLow = Max( sliceBox[0].z, worldZMin );
		const float sliceZHigh = Max( Min( sliceBox[1].z, worldZMax ), sliceZLow );

		const float x1 = n * tx, y1 = n * ty, x2 = f * tx, y2 = f * ty;
		const float diameter = Max( idMath::Sqrt( ( x1 + x2 ) * ( x1 + x2 ) + ( y1 + y2 ) * ( y1 + y2 ) + ( f - n ) * ( f - n ) ),
									2.0f * idMath::Sqrt( x2 * x2 + y2 * y2 ) );
		sunCascadeParms_t &p = wanted[c];
		p.texel = idMath::Ceil( diameter ) / ( size - 2.0f * marginTexels );
		p.side = p.texel * size;
		p.polyFactor = r_sunShadowPolygonFactor.GetFloat();
		p.polyUnits = r_sunShadowPolygonUnits.GetFloat();
		const float margin = p.texel * marginTexels;

		const sunCascadeParms_t &cp = sunCache.parms[c];
		const sunCull_t &cc = sunCache.cull[c];
		keep[c] = r_sunShadowReuse.GetBool() && sunCache.valid[c] && cp.texel == p.texel && cp.side == p.side &&
			cp.polyFactor == p.polyFactor && cp.polyUnits == p.polyUnits &&
			sliceZLow - margin >= cp.zTop - cp.depth && sliceZHigh + margin <= cp.zTop;
		const float half = cp.side * 0.5f - margin;
		for ( int i = 0; i < 8 && keep[c]; i++ ) {
			const idVec3 &q = corners[i];
			keep[c] = idMath::Fabs( q.x - cp.cx ) <= half && idMath::Fabs( q.y - cp.cy ) <= half;
			for ( int e = 0; e < cc.numEdges && keep[c]; e++ ) {
				keep[c] = cc.edge[e][0] * q.x + cc.edge[e][1] * q.y <= cc.edge[e][2] - margin;
			}
		}
		if ( keep[c] ) {
			p = cp;
			cull[c] = cc;
			continue;
		}

		p.cx = idMath::Floor( ( sliceBox[0].x + sliceBox[1].x ) * 0.5f / p.texel ) * p.texel;
		p.cy = idMath::Floor( ( sliceBox[0].y + sliceBox[1].y ) * 0.5f / p.texel ) * p.texel;
		const float guardSize = guard * p.side;
		const float zStep = p.texel * 64.0f;
		float zHigh = sliceZHigh + margin + guardSize;
		float zLow = sliceZLow - margin - guardSize;
		zHigh = idMath::Ceil( zHigh / zStep ) * zStep;
		zLow = idMath::Floor( zLow / zStep ) * zStep;
		if ( zHigh < zLow + zStep ) {
			zHigh = zLow + zStep;
		}
		p.zTop = zHigh;
		p.depth = zHigh - zLow;

		R_ETQW_CullHull( corners, margin + guardSize, cull[c] );
		cull[c].zMin = zLow;
		cull[c].minRadius = p.texel * r_sunShadowMinCasterTexels.GetFloat() * 0.5f;
	}
}

static void R_ETQW_SunStaticCells( sunSetup_t &st ) {
	viewDef_t *view = st.view;
	etqwSunShadow_t *sun = st.sun;
	const bool staticBatches = st.staticBatches;
	const idVec3 (&axes)[3] = st.axes;
	const bool (&active)[SUN_CASCADES] = st.active;
	const sunCull_t (&cull)[SUN_CASCADES] = st.cull;
	unsigned int (&signature)[SUN_CASCADES] = st.signature;

	int *&cellMasks = st.cellMasks;
	cellMasks = NULL;
	if ( staticBatches && sunStatic.cells.Num() ) {
		cellMasks = (int *)R_ClearedFrameAlloc( sunStatic.cells.Num() * sizeof( int ) );
		for ( int cell = 0; cell < sunStatic.cells.Num(); cell++ ) {
			idVec3 lc, le;
			R_ETQW_LightSpaceBox( sunStatic.cells[cell].bounds, axes, lc, le );
			for ( int c = 0; c < SUN_CASCADES; c++ ) {
				if ( active[c] && R_ETQW_CullBox( cull[c], lc, le ) ) {
					cellMasks[cell] |= 1 << c;
					signature[c] = R_ETQW_Hash( signature[c], cell );
				}
			}
		}

		if ( sunStatic.batchedDefs.Num() ) {
			sun->batchedVisible = (bool *)R_FrameAlloc( sunStatic.batchedDefs.Num() * sizeof( bool ) );
			short *dithers = (short *)R_ClearedFrameAlloc( sunStatic.batchedDefs.Num() * sizeof( short ) );
			bool anyDither = false;
			int numHidden = 0;
			for ( int i = 0; i < sunStatic.batchedDefs.Num(); i++ ) {
				const idRenderEntityLocal *def = sunStatic.batchedDefs[i];
				int dither = 0;
				sun->batchedVisible[i] = def && R_ETQW_CasterVisible( def, view, &dither );
				dithers[i] = (short)dither;
				anyDither |= dither != 0;
				if ( sun->batchedVisible[i] && !dither ) {
					continue;
				}
				numHidden += !sun->batchedVisible[i];
				idVec3 lc, le;
				R_ETQW_LightSpaceBox( sunStatic.batchedBounds[i], axes, lc, le );
				for ( int c = 0; c < SUN_CASCADES; c++ ) {
					if ( active[c] && R_ETQW_CullBox( cull[c], lc, le ) ) {
						signature[c] = R_ETQW_Hash( R_ETQW_Hash( signature[c], i ), dither );
					}
				}
			}
			sun->batchedDither = anyDither ? dithers : NULL;
			if ( r_showSunShadows.GetInteger() == 1 ) {
				common->Printf( "sun shadows: %d of %d static casters not drawn at this view\n", numHidden, sunStatic.batchedDefs.Num() );
			}
		}
	}
}

static void R_ETQW_SunGatherCasters( sunSetup_t &st ) {
	viewDef_t *view = st.view;
	idRenderWorldLocal *world = st.world;
	const bool staticBatches = st.staticBatches;
	const idVec3 (&axes)[3] = st.axes;
	const float worldZMax = st.worldZMax;
	const idVec3 &viewOrg = st.viewOrg;
	const bool (&active)[SUN_CASCADES] = st.active;
	const sunCull_t (&cull)[SUN_CASCADES] = st.cull;
	unsigned int (&signature)[SUN_CASCADES] = st.signature;

	idList<sunCandidate_t> &candidates = st.candidates;
	candidates.SetGranularity( 256 );

	idBounds reach;
	reach.Clear();
	for ( int c = 0; c < SUN_CASCADES; c++ ) {
		if ( !active[c] ) {
			continue;
		}
		for ( int i = 0; i < 8; i++ ) {
			const float lx = ( i & 1 ) ? cull[c].maxs.x : cull[c].mins.x;
			const float ly = ( i & 2 ) ? cull[c].maxs.y : cull[c].mins.y;
			const float lz = ( i & 4 ) ? worldZMax : cull[c].zMin;
			reach.AddPoint( axes[0] * lx + axes[1] * ly + axes[2] * lz );
		}
	}
	unsigned int dynamicSignature[SUN_CASCADES] = { 0, 0, 0, 0 };
	static int sunStamp;
	sunStamp++;
	int &numAreas = st.numAreas;
	numAreas = 0;
	int *areas = NULL;
	if ( !reach.IsCleared() && world->NumAreas() > 0 ) {
		areas = (int *)R_FrameAlloc( world->NumAreas() * sizeof( int ) );
		numAreas = Min( world->BoundsInAreas( reach, areas, world->NumAreas() ), world->NumAreas() );
	}
	for ( int a = 0; a < numAreas; a++ ) {
		const portalArea_t *area = &world->portalAreas[ areas[a] ];
		for ( const areaReference_t *ref = area->entityRefs.areaNext; ref != &area->entityRefs; ref = ref->areaNext ) {
			idRenderEntityLocal *def = ref->entity;
			if ( def->sunShadowStamp == sunStamp ) {
				continue;
			}
			def->sunShadowStamp = sunStamp;
			if ( !def->parms.hModel || def->parms.noShadow || def->parms.weaponDepthHack || def->parms.noSunShadow ) {
				continue;
			}
			if ( staticBatches && def->sunBatchIndex >= 0 ) {
				continue;
			}
			int dither;
			if ( def->referenceBounds.IsCleared() || !R_ETQW_CasterVisible( def, view, &dither ) || !R_ETQW_ModelMayCast( def ) ) {
				continue;
			}
			idBounds wb;
			wb.FromTransformedBounds( def->referenceBounds, def->parms.origin, def->parms.axis );
			idVec3 lc, le;
			R_ETQW_LightSpaceBox( wb, axes, lc, le );
			const float radius = le.Length();
			int mask = 0;
			for ( int c = 0; c < SUN_CASCADES; c++ ) {
				if ( active[c] && radius >= cull[c].minRadius && R_ETQW_CullBox( cull[c], lc, le ) ) {
					mask |= 1 << c;
				}
			}
			if ( !mask ) {
				continue;
			}
			if ( r_showSunShadows.GetInteger() == 2 && ( wb.GetCenter() - viewOrg ).LengthFast() < 2000.0f ) {
				common->Printf( "sun caster %s radius %.0f dist %.0f mask %d\n", def->parms.hModel->Name(), radius, ( wb.GetCenter() - viewOrg ).LengthFast(), mask );
			}
			unsigned int change = def->lastModifiedFrameNum;
			if ( def->parms.callback || def->parms.hModel->IsDynamicModel() == DM_CONTINUOUS ) {
				change = tr.frameCount;
			}
			const unsigned int entityHash = R_ETQW_Hash( R_ETQW_Hash( R_ETQW_Hash( 2166136261u, def->index ), change ), dither );
			for ( int c = 0; c < SUN_CASCADES; c++ ) {
				if ( mask & ( 1 << c ) ) {
					dynamicSignature[c] += entityHash;
				}
			}
			sunCandidate_t &cand = candidates.Alloc();
			cand.def = def;
			cand.mask = mask;
			cand.dither = dither;
		}
	}

	for ( int c = 0; c < SUN_CASCADES; c++ ) {
		signature[c] = R_ETQW_Hash( signature[c], dynamicSignature[c] );
	}
}

static void R_ETQW_SunChooseCascades( sunSetup_t &st ) {
	etqwSunShadow_t *sun = st.sun;
	const bool (&active)[SUN_CASCADES] = st.active;
	const bool (&keep)[SUN_CASCADES] = st.keep;
	const sunCascadeParms_t (&wanted)[SUN_CASCADES] = st.wanted;
	const sunCull_t (&cull)[SUN_CASCADES] = st.cull;
	const unsigned int (&signature)[SUN_CASCADES] = st.signature;

	int &drawMask = st.drawMask;
	int &numKept = st.numKept;
	drawMask = numKept = 0;
	const int last = SUN_CASCADES - 1;
	for ( int c = 0; c < SUN_CASCADES; c++ ) {
		if ( !active[c] ) {
			continue;
		}
		bool draw = true;
		if ( keep[c] ) {
			draw = signature[c] != sunCache.signature[c] &&
				( c != last || tr.frameCount - sunCache.frame[c] >= Max( 1, r_sunShadowFarInterval.GetInteger() ) );
			numKept++;
		}
		if ( draw ) {
			sunCache.parms[c] = wanted[c];
			sunCache.cull[c] = cull[c];
			sunCache.signature[c] = signature[c];
			sunCache.frame[c] = tr.frameCount;
			sunCache.valid[c] = true;
			drawMask |= 1 << c;
		}
		sun->draw[c] = draw;
	}
}

static void R_ETQW_SunPackParms( sunSetup_t &st ) {
	etqwSunShadow_t *sun = st.sun;
	const int size = st.size;
	const idVec3 (&axes)[3] = st.axes;
	const float (&splits)[SUN_CASCADES] = st.splits;
	const float (&band)[SUN_CASCADES] = st.band;
	const sunCascadeParms_t (&wanted)[SUN_CASCADES] = st.wanted;
	const idVec3 &viewOrg = st.viewOrg;
	const idVec3 &viewFwd = st.viewFwd;
	const float offsetBase = st.offsetBase;
	const float offsetSlope = st.offsetSlope;

	const int last = SUN_CASCADES - 1;
	for ( int i = 0; i < 3; i++ ) {
		sun->axes[i][0] = axes[i].x;
		sun->axes[i][1] = axes[i].y;
		sun->axes[i][2] = axes[i].z;
		sun->axes[i][3] = 0.0f;
	}
	for ( int c = 0; c < SUN_CASCADES; c++ ) {
		const sunCascadeParms_t &p = sunCache.valid[c] ? sunCache.parms[c] : wanted[c];

		float *m = sun->lightView[c];
		m[0] = axes[0].x; m[4] = axes[0].y; m[8] = axes[0].z;  m[12] = -p.cx;
		m[1] = axes[1].x; m[5] = axes[1].y; m[9] = axes[1].z;  m[13] = -p.cy;
		m[2] = axes[2].x; m[6] = axes[2].y; m[10] = axes[2].z; m[14] = -p.zTop;
		m[3] = 0;         m[7] = 0;         m[11] = 0;         m[15] = 1;

		float *proj = sun->lightProject[c];
		memset( proj, 0, sizeof( float ) * 16 );
		proj[0] = 2.0f / p.side;
		proj[5] = 2.0f / p.side;
		proj[10] = -2.0f / p.depth;
		proj[14] = -1.0f;
		proj[15] = 1.0f;

		const float column = c & 1;
		const float row = c >> 1;
		float *scale = sun->cascade[c][0];
		float *offset = sun->cascade[c][1];
		scale[0] = scale[1] = 0.5f / p.side;
		scale[2] = -1.0f / p.depth;
		scale[3] = p.texel;
		offset[0] = ( -p.cx / p.side + 0.5f + column ) * 0.5f;
		offset[1] = ( -p.cy / p.side + 0.5f + row ) * 0.5f;
		offset[2] = p.zTop / p.depth;
		offset[3] = 0.0f;
	}
	sun->polyFactor = wanted[0].polyFactor;
	sun->polyUnits = wanted[0].polyUnits;

	float end = 0.0f;
	for ( int c = 0; c < SUN_CASCADES; c++ ) {
		end = splits[c];
		if ( c < last ) {
			sun->blendScale[c] = 1.0f / band[c];
			sun->blendBias[c] = -( end - band[c] ) / band[c];
		}
	}
	sun->blendScale[3] = -1.0f / band[last];
	sun->blendBias[3] = end / band[last];
	sun->forward[0] = viewFwd.x;
	sun->forward[1] = viewFwd.y;
	sun->forward[2] = viewFwd.z;
	sun->forward[3] = -( viewFwd * viewOrg );

	const float d = 0.1875f / ( 2.0f * size );
	sun->samples[0][0] = -d;        sun->samples[0][1] = -3.0f * d; sun->samples[0][2] = 3.0f * d;  sun->samples[0][3] = -d;
	sun->samples[1][0] = d;         sun->samples[1][1] = 3.0f * d;  sun->samples[1][2] = -3.0f * d; sun->samples[1][3] = d;

	sun->parms[0] = offsetBase + offsetSlope;
	sun->parms[1] = -offsetSlope;
	sun->parms[2] = 1.0f;
	sun->parms[3] = r_sunShadowDebug.GetBool() ? 1.0f : 0.0f;
}

static int R_ETQW_SunCollectSurfaces( sunSetup_t &st ) {
	viewDef_t *view = st.view;
	etqwSunShadow_t *sun = st.sun;
	const int drawMask = st.drawMask;
	int *cellMasks = st.cellMasks;
	const idList<sunCandidate_t> &candidates = st.candidates;

	if ( cellMasks ) {
		bool any = false;
		for ( int cell = 0; cell < sunStatic.cells.Num(); cell++ ) {
			cellMasks[cell] &= drawMask;
			any |= cellMasks[cell] != 0;
		}
		sun->cellMasks = any ? cellMasks : NULL;
	}

	idList<sunShadowCaster_t> casters;
	casters.SetGranularity( 1024 );
	int numEntities = 0;
	for ( int i = 0; i < candidates.Num(); i++ ) {
		idRenderEntityLocal *def = candidates[i].def;
		const int mask = candidates[i].mask & drawMask;
		if ( !mask ) {
			continue;
		}
		idRenderModel *model = def->parms.hModel;
		if ( model->IsDynamicModel() != DM_STATIC || def->parms.callback ) {
			model = R_EntityDefDynamicModel( def );
			if ( !model ) {
				continue;
			}
		}
		numEntities++;

		float modelMatrix[16];
		R_AxisToModelMatrix( def->parms.axis, def->parms.origin, modelMatrix );

		for ( int s = 0; s < model->NumSurfaces(); s++ ) {
			const modelSurface_t *surf = model->Surface( s );
			srfTriangles_t *tri = surf->geometry;
			if ( !tri || tri->numIndexes < 3 || !tri->verts ) {
				continue;
			}
			sunAlpha_t alpha;
			if ( !R_ETQW_CasterShader( def, surf, view, &alpha ) ) {
				continue;
			}
			if ( !tri->ambientCache && !R_CreateAmbientCache( tri, false ) ) {
				continue;
			}
			sunShadowCaster_t &caster = casters.Alloc();
			srfTriangles_t *copy = (srfTriangles_t *)R_FrameAlloc( sizeof( *copy ) );
			memcpy( copy, tri, sizeof( *copy ) );
			caster.tri = copy;
			memcpy( caster.modelMatrix, modelMatrix, sizeof( modelMatrix ) );
			caster.alpha = alpha;
			caster.cascadeMask = mask;
			caster.dither = candidates[i].dither;
		}
	}

	sun->numCasters = casters.Num();
	if ( sun->numCasters ) {
		sun->casters = (sunShadowCaster_t *)R_FrameAlloc( sun->numCasters * sizeof( sunShadowCaster_t ) );
		memcpy( sun->casters, casters.Ptr(), sun->numCasters * sizeof( sunShadowCaster_t ) );
	}
	return numEntities;
}

void R_ETQW_SetupSunShadows( void ) {
	viewDef_t *view = tr.viewDef;
	view->etqwSunShadow = NULL;

	if ( !R_ETQW_UnifiedSunActive() || view->isSubview || !view->renderWorld || view->renderWorld->mapName.IsEmpty() ) {
		return;
	}

	etqwSunShadow_t *sun = (etqwSunShadow_t *)R_ClearedFrameAlloc( sizeof( *sun ) );
	view->etqwSunShadow = sun;
	sun->shadows = r_sunShadowMaps.GetBool() && tr.sunShadows && glConfig.ARBFragmentProgramAvailable;
	if ( !sun->shadows ) {
		return;
	}

	const double startTime = Sys_MillisecondsPrecise();
	idRenderWorldLocal *world = view->renderWorld;

	if ( !sunStatic.built || sunStatic.world != world || ( sunStatic.numRemoved > 16 && sunStatic.numRemoved * 4 > sunStatic.batchedDefs.Num() ) ) {
		if ( world->entityDefs.Num() > 0 ) {
			R_ETQW_BuildStaticBatches( world, view );
		}
	}

	sunSetup_t st;
	st.view = view;
	st.sun = sun;
	st.world = world;
	st.size = r_sunShadowMapSize.GetInteger();
	st.staticBatches = sunStatic.built && sunStatic.world == world;
	st.worldBounds = st.staticBatches && !sunStatic.worldBounds.IsCleared() ? sunStatic.worldBounds : idBounds( vec3_origin ).Expand( SUN_MAX_MAP_COORD );
	st.worldBounds.ExpandSelf( 256.0f );
	for ( int c = 0; c < SUN_CASCADES; c++ ) {
		st.signature[c] = 2166136261u;
	}

	R_ETQW_SunFitCascades( st );
	R_ETQW_SunStaticCells( st );
	R_ETQW_SunGatherCasters( st );
	R_ETQW_SunChooseCascades( st );
	R_ETQW_SunPackParms( st );
	if ( !st.drawMask ) {
		if ( r_showSunShadows.GetInteger() == 1 ) {
			common->Printf( "sun shadows: %.2f msec, %d areas, %d candidates, nothing drawn, %d kept, %d hidden\n", Sys_MillisecondsPrecise() - startTime,
				st.numAreas, st.candidates.Num(), st.numKept, st.numHiddenCascades );
		}
		return;
	}
	const int numEntities = R_ETQW_SunCollectSurfaces( st );

	if ( r_showSunShadows.GetInteger() == 1 ) {
		int perCascade[SUN_CASCADES] = { 0, 0, 0, 0 };
		for ( int i = 0; i < sun->numCasters; i++ ) {
			for ( int c = 0; c < SUN_CASCADES; c++ ) {
				perCascade[c] += ( sun->casters[i].cascadeMask >> c ) & 1;
			}
		}
		common->Printf( "sun shadows: %.2f msec, %d areas, %d entities, surfaces %d %d %d %d, drawn %d%d%d%d, %d kept, %d hidden\n",
			Sys_MillisecondsPrecise() - startTime, st.numAreas, numEntities, perCascade[0], perCascade[1], perCascade[2], perCascade[3],
			sun->draw[0], sun->draw[1], sun->draw[2], sun->draw[3], st.numKept, st.numHiddenCascades );
	}
}

static idImage *	sunShadowAtlas;
static GLuint		sunShadowFBO;
static GLuint		sunShadowFBOTexnum;
static bool			sunShadowFBOFailed;

static void R_SunShadowAtlasImage( idImage *image ) {
	const int size = r_sunShadowMapSize.GetInteger() * 2;
	image->PurgeImage();
	qglGenTextures( 1, &image->texnum );
	image->type = TT_2D;
	image->uploadWidth = size;
	image->uploadHeight = size;
	image->internalFormat = GL_DEPTH_COMPONENT24;
	image->filter = TF_LINEAR;
	image->repeat = TR_CLAMP;
	image->Bind();
	qglTexImage2D( GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL );
	sunAtlasGeneration++;
}

static bool RB_ETQW_SunShadowFBO( void ) {
	if ( sunShadowFBOFailed ) {
		return false;
	}
	if ( !etqwGL.framebuffers ) {
		common->Warning( "sun shadow maps need framebuffer objects" );
		sunShadowFBOFailed = true;
		return false;
	}
	if ( !sunShadowAtlas ) {
		sunShadowAtlas = globalImages->ImageFromFunction( "_sunShadowAtlas", R_SunShadowAtlasImage );
	}
	if ( sunShadowAtlas->texnum == idImage::TEXTURE_NOT_LOADED ) {
		sunShadowAtlas->Bind();
	}
	if ( sunShadowFBO && sunShadowFBOTexnum == sunShadowAtlas->texnum ) {
		return true;
	}
	if ( sunShadowFBO && etqwGL.DeleteFramebuffers ) {
		etqwGL.DeleteFramebuffers( 1, &sunShadowFBO );
	}
	etqwGL.GenFramebuffers( 1, &sunShadowFBO );
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, sunShadowFBO );
	etqwGL.FramebufferTexture2D( GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, sunShadowAtlas->texnum, 0 );
	qglDrawBuffer( GL_NONE );
	qglReadBuffer( GL_NONE );
	const GLenum status = etqwGL.CheckFramebufferStatus( GL_FRAMEBUFFER );
	if ( status == GL_FRAMEBUFFER_COMPLETE ) {
		GLint viewport[4];
		GLboolean depthMask;
		qglGetIntegerv( GL_VIEWPORT, viewport );
		qglGetBooleanv( GL_DEPTH_WRITEMASK, &depthMask );
		const GLboolean scissor = qglIsEnabled( GL_SCISSOR_TEST );
		qglDisable( GL_SCISSOR_TEST );
		qglDepthMask( GL_TRUE );
		qglViewport( 0, 0, sunShadowAtlas->uploadWidth, sunShadowAtlas->uploadHeight );
		qglClearDepth( 1.0f );
		qglClear( GL_DEPTH_BUFFER_BIT );
		qglViewport( viewport[0], viewport[1], viewport[2], viewport[3] );
		qglDepthMask( depthMask );
		if ( scissor ) {
			qglEnable( GL_SCISSOR_TEST );
		}
	}
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
	qglDrawBuffer( GL_BACK );
	qglReadBuffer( GL_BACK );
	if ( status != GL_FRAMEBUFFER_COMPLETE ) {
		common->Warning( "sun shadow framebuffer incomplete (0x%x)", status );
		sunShadowFBOFailed = true;
		return false;
	}
	sunShadowFBOTexnum = sunShadowAtlas->texnum;
	return true;
}

void R_ETQW_SunShadowShutdown( void ) {
	R_ETQW_FreeStaticBatches( true );
	sunShadowFBO = 0;
	sunShadowFBOTexnum = 0;
	sunShadowAtlas = NULL;
	sunLightShader = NULL;
	ambientLightShader = NULL;
	memset( &sunCache, 0, sizeof( sunCache ) );
}

static void RB_ETQW_SetAlphaTest( const sunAlpha_t *alpha ) {
	if ( alpha && alpha->image ) {
		alpha->image->Bind();
		qglEnableClientState( GL_TEXTURE_COORD_ARRAY );
		qglEnable( GL_ALPHA_TEST );
		qglAlphaFunc( GL_GREATER, alpha->ref );
		qglTexEnvi( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE );
	} else {
		globalImages->BindNull();
		qglDisableClientState( GL_TEXTURE_COORD_ARRAY );
		qglDisable( GL_ALPHA_TEST );
		qglTexEnvi( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );
	}
}

static void RB_ETQW_DrawStaticCasters( const etqwSunShadow_t *sun, int cascade ) {
	const sunBuffers_t *buffers = sunStatic.buffers;
	if ( !sunStatic.numVerts || !buffers || !buffers->vbo ) {
		return;
	}

	qglLoadMatrixf( sun->lightView[cascade] );
	qglBindBufferARB( GL_ARRAY_BUFFER_ARB, buffers->vbo );
	qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, buffers->ibo );
	qglVertexPointer( 3, GL_FLOAT, sizeof( sunBatchVert_t ), (void *)offsetof( sunBatchVert_t, xyz ) );
	qglTexCoordPointer( 2, GL_FLOAT, sizeof( sunBatchVert_t ), (void *)offsetof( sunBatchVert_t, st ) );

	for ( int pass = 0; pass < 2; pass++ ) {
		if ( pass == 0 ) {
			RB_ETQW_SetAlphaTest( NULL );
		}
		for ( int cell = 0; cell < sunStatic.cells.Num(); cell++ ) {
			if ( !( sun->cellMasks[cell] & ( 1 << cascade ) ) ) {
				continue;
			}
			const idList<sunBatch_t> &batches = sunStatic.cells[cell].batches;
			for ( int b = 0; b < batches.Num(); b++ ) {
				const sunBatch_t &batch = batches[b];
				if ( ( batch.image != NULL ) != ( pass == 1 ) ) {
					continue;
				}
				bool bound = false;
				int first = -1, count = 0, runDither = 0;
				for ( int r = 0; r <= batch.runs.Num(); r++ ) {
					const bool visible = r < batch.runs.Num() && ( !sun->batchedVisible || sun->batchedVisible[ batch.runs[r].def ] );
					const int dither = visible && sun->batchedDither ? sun->batchedDither[ batch.runs[r].def ] : 0;
					if ( visible && first >= 0 && first + count == batch.runs[r].firstIndex && dither == runDither ) {
						count += batch.runs[r].numIndexes;
						continue;
					}
					if ( count ) {
						if ( batch.image && !bound ) {
							sunAlpha_t alpha;
							memset( &alpha, 0, sizeof( alpha ) );
							alpha.image = batch.image;
							alpha.ref = batch.alphaRef;
							RB_ETQW_SetAlphaTest( &alpha );
							bound = true;
						}
						RB_ETQW_SetDither( runDither );
						qglDrawElements( GL_TRIANGLES, count, GL_UNSIGNED_INT, (void *)( first * sizeof( int ) ) );
						backEnd.pc.c_drawElements++;
						backEnd.pc.c_drawIndexes += count;
					}
					first = -1; count = 0;
					if ( visible ) {
						first = batch.runs[r].firstIndex;
						count = batch.runs[r].numIndexes;
						runDither = dither;
					}
				}
			}
		}
	}
	RB_ETQW_SetAlphaTest( NULL );
	RB_ETQW_SetDither( 0 );
	qglBindBufferARB( GL_ARRAY_BUFFER_ARB, 0 );
	qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, 0 );
}

static bool rbSunShadowsOff;

static void RB_ETQW_SetShadowReceive( const etqwSunShadow_t *sun, bool on ) {
	on = on && sun && sun->shadows;
	const float parms[4] = { on ? sun->parms[0] : 0.0f, on ? sun->parms[1] : 0.0f, on ? 1.0f : 0.0f, on ? sun->parms[3] : 0.0f };
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_SHADOW_PARMS, parms );
	rbSunShadowsOff = !on;
}

static void RB_ETQW_UploadSunShadowParms( const etqwSunShadow_t *sun, bool on ) {
	static const float zero[4] = { 0, 0, 0, 0 };
	if ( !sun || !sun->shadows ) {
		for ( int i = PP_ETQW_SUN_SHADOW_AXES; i < PP_ETQW_SUN_SHADOW_PARMS; i++ ) {
			qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, i, zero );
		}
		RB_ETQW_SetShadowReceive( NULL, false );
		return;
	}
	for ( int i = 0; i < 3; i++ ) {
		qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_SHADOW_AXES + i, sun->axes[i] );
	}
	for ( int c = 0; c < SUN_CASCADES; c++ ) {
		qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_SHADOW_CASCADES + c * 2, sun->cascade[c][0] );
		qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_SHADOW_CASCADES + c * 2 + 1, sun->cascade[c][1] );
	}
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_SHADOW_BLEND_SCALE, sun->blendScale );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_SHADOW_BLEND_BIAS, sun->blendBias );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_VIEW_FORWARD, sun->forward );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_SHADOW_SAMPLES, sun->samples[0] );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_SHADOW_SAMPLES + 1, sun->samples[1] );
	RB_ETQW_SetShadowReceive( sun, on );
}

void RB_ETQW_DrawSunShadowMaps( void ) {
	etqwSunShadow_t *sun = backEnd.viewDef->etqwSunShadow;
	if ( !sun ) {
		return;
	}
	if ( sun->shadows && !RB_ETQW_SunShadowFBO() ) {
		sun->shadows = false;
	}
	if ( !sun->shadows ) {
		RB_ETQW_UploadSunShadowParms( NULL, false );
		return;
	}

	const int size = sunShadowAtlas->uploadHeight / 2;
	bool any = false;
	for ( int c = 0; c < SUN_CASCADES; c++ ) {
		any |= sun->draw[c];
	}

	if ( any ) {
		backEnd.currentSpace = NULL;
		backEnd.drawSpace = NULL;
		etqwGL.BindFramebuffer( GL_FRAMEBUFFER, sunShadowFBO );
		qglDrawBuffer( GL_NONE );
		qglReadBuffer( GL_NONE );

		GL_SelectTexture( 0 );
		globalImages->BindNull();
		qglDisable( GL_VERTEX_PROGRAM_ARB );
		qglDisable( GL_FRAGMENT_PROGRAM_ARB );
		qglDisableClientState( GL_COLOR_ARRAY );
		GL_State( GLS_DEPTHFUNC_LESS | GLS_COLORMASK | GLS_ALPHAMASK );
		GL_Cull( CT_TWO_SIDED );
		qglEnable( GL_DEPTH_TEST );
		qglDisable( GL_STENCIL_TEST );
		qglEnable( GL_SCISSOR_TEST );
		qglEnable( GL_POLYGON_OFFSET_FILL );
		qglPolygonOffset( sun->polyFactor, sun->polyUnits );
		qglEnable( GL_DEPTH_CLAMP );

		for ( int c = 0; c < SUN_CASCADES; c++ ) {
			if ( !sun->draw[c] ) {
				continue;
			}
			const int x = ( c & 1 ) * size;
			const int y = ( c >> 1 ) * size;
			qglViewport( x, y, size, size );
			qglScissor( x, y, size, size );
			qglClear( GL_DEPTH_BUFFER_BIT );

			qglMatrixMode( GL_PROJECTION );
			qglLoadMatrixf( sun->lightProject[c] );
			qglMatrixMode( GL_MODELVIEW );

			if ( sun->cellMasks ) {
				RB_ETQW_DrawStaticCasters( sun, c );
			}

			for ( int pass = 0; pass < 2; pass++ ) {
				RB_ETQW_SetAlphaTest( NULL );
				for ( int i = 0; i < sun->numCasters; i++ ) {
					const sunShadowCaster_t &caster = sun->casters[i];
					if ( !( caster.cascadeMask & ( 1 << c ) ) || ( caster.alpha.image != NULL ) != ( pass == 1 ) ) {
						continue;
					}
					float mv[16];
					myGlMultMatrix( caster.modelMatrix, sun->lightView[c], mv );
					qglLoadMatrixf( mv );
					const idDrawVert *ac = (idDrawVert *)vertexCache.Position( caster.tri->ambientCache );
					qglVertexPointer( 3, GL_FLOAT, sizeof( idDrawVert ), ac->xyz.ToFloatPtr() );
					if ( pass == 1 ) {
						RB_ETQW_SetAlphaTest( &caster.alpha );
						qglTexCoordPointer( 2, GL_FLOAT, sizeof( idDrawVert ), ac->st.ToFloatPtr() );
						if ( caster.alpha.hasMatrix ) {
							qglMatrixMode( GL_TEXTURE );
							qglLoadMatrixf( caster.alpha.matrix );
							qglMatrixMode( GL_MODELVIEW );
						}
					}
					RB_ETQW_SetDither( caster.dither );
					RB_DrawElementsWithCounters( caster.tri );
					if ( pass == 1 && caster.alpha.hasMatrix ) {
						qglMatrixMode( GL_TEXTURE );
						qglLoadIdentity();
						qglMatrixMode( GL_MODELVIEW );
					}
				}
			}
			RB_ETQW_SetAlphaTest( NULL );
		}

		qglDisable( GL_DEPTH_CLAMP );
		qglDisable( GL_POLYGON_OFFSET_FILL );
		etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
		qglDrawBuffer( GL_BACK );
		qglReadBuffer( GL_BACK );
		qglEnableClientState( GL_TEXTURE_COORD_ARRAY );
		backEnd.currentSpace = NULL;
		RB_ETQW_SetDither( 0 );
		GL_Cull( CT_FRONT_SIDED );
	}

	RB_ETQW_UploadSunShadowParms( sun, r_sunShadowReceive.GetBool() );
}

void RB_ETQW_SunShadowsForSpace( const viewEntity_t *space ) {
	const etqwSunShadow_t *sun = backEnd.viewDef->etqwSunShadow;
	const bool off = ( space && ( space->weaponDepthHack || space->modelDepthHack != 0.0f ) ) || !r_sunShadowReceive.GetBool() || !sun || !sun->shadows;
	if ( off == rbSunShadowsOff ) {
		return;
	}
	RB_ETQW_SetShadowReceive( sun, !off );
}

void RB_ETQW_SunShadowsOff( void ) {
	RB_ETQW_SetShadowReceive( NULL, false );
}

void RB_ETQW_BindSunShadowAtlas( void ) {
	const etqwSunShadow_t *sun = backEnd.viewDef->etqwSunShadow;
	const bool shadows = sun && sun->shadows && sunShadowAtlas;
	backEnd.glState.currenttmu = 7;
	qglActiveTextureARB( GL_TEXTURE0_ARB + 7 );
	if ( shadows ) {
		sunShadowAtlas->Bind();
	} else if ( RB_ETQW_SunShadowFBO() ) {
		sunShadowAtlas->Bind();
	} else {
		globalImages->whiteImage->Bind();
	}
	if ( shadows ) {
		RB_ETQW_SetShadowReceive( sun, r_sunShadowReceive.GetBool() );
	} else {
		RB_ETQW_UploadSunShadowParms( NULL, false );
	}
}
