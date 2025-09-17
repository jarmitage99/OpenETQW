#include <algorithm>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/Image.h"
#include "renderer/Model.h"

idCVar r_skipStuff( "r_skipStuff", "0", CVAR_RENDERER | CVAR_BOOL, "don't draw the ETQW stuff (grass, rubbish and small rocks)" );
idCVar r_stuffFadeStart( "r_stuffFadeStart", "1500", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "distance at which the stuff starts fading" );
idCVar r_stuffFadeEnd( "r_stuffFadeEnd", "2500", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "distance at which the stuff is gone" );
idCVar r_stuffCacheMegs( "r_stuffCacheMegs", "24", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "megabytes of baked stuff cells kept around" );
idCVar r_stuffWind( "r_stuffWind", "1", CVAR_RENDERER | CVAR_FLOAT, "strength of the wind moving the grass (1 = retail)" );
idCVar r_stuffBuildsPerFrame( "r_stuffBuildsPerFrame", "1", CVAR_RENDERER | CVAR_INTEGER, "stuff cells in range built ahead of being seen per frame" );
idCVar r_showStuff( "r_showStuff", "0", CVAR_RENDERER | CVAR_INTEGER, "1 = print the stuff cells drawn, 2 = also what the back end draws, 3 = the wind parameters of every group drawn" );

static const float	STUFF_CELL_SIZE = 1024.0f;

typedef struct {
	float			xyz[3];
	float			st[2];
	signed char		normal[4];
	byte			color[4];
} stuffVert_t;

typedef struct {
	GLuint				vbo, ibo;
} stuffBuffers_t;

typedef struct {
	const idMaterial *	material;
	idImage *			image;
	float				alphaRef;
	bool				halfLambert;
	idList<stuffVert_t>	verts;
	idList<int>			indexes;
	stuffBuffers_t *	buffers;
	int					numVerts;
	int					numIndexes;
} stuffGroup_t;

typedef struct {
	int					x, y;
	idBounds			bounds;
	float				minSqrtScale;
	idList<int>			instances;
	bool				built;
	idList<stuffGroup_t *> groups;
	int					lastUsed;
	int					bytes;
} stuffCell_t;

typedef struct {
	idRenderModel *		models[16];
	int					numModels;
	float				sqrtScale;
	idList<etqwStuffInstance_t> instances;
} stuffLayer_t;

typedef struct etqwStuff_s {
	idList<stuffLayer_t *>	layers;
	idList<stuffCell_t *>	cells;
	int						totalBytes;
	int						frame;
} etqwStuff_t;

typedef struct etqwStuffView_s {
	int					numGroups;
	stuffGroup_t **		groups;
	float				(*wind)[4];
	int					showStuff;
	float				fadeStart;
	float				fadeEnd;
} etqwStuffView_t;

static void R_ETQW_StuffMaterialInfo( const idMaterial *material, stuffGroup_t *group ) {
	group->image = NULL;
	group->alphaRef = 0.0f;
	group->halfLambert = material->TestMaterialFlag( MF_ETQW_GRASS );
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *stage = material->GetStage( i );
		if ( !stage->texture.image || stage->newStage ) {
			continue;
		}
		if ( stage->lighting == SL_DIFFUSE || ( stage->lighting == SL_AMBIENT && !group->image ) ) {
			group->image = stage->texture.image;
			if ( stage->hasAlphaTest ) {
				const float *regs = material->ConstantRegisters();
				group->alphaRef = regs != NULL ? regs[ stage->alphaTestRegister ] : 0.5f;
			}
		}
	}
	if ( group->halfLambert ) {
		group->alphaRef = 0.4f;
	}
	if ( material->Coverage() == MC_PERFORATED && group->alphaRef == 0.0f ) {
		group->alphaRef = 0.5f;
	}
	if ( !group->image ) {
		group->image = globalImages->whiteImage;
	}
}

static void R_ETQW_FreeStuffCell( etqwStuff_t *stuff, stuffCell_t *cell ) {
	for ( int g = 0; g < cell->groups.Num(); g++ ) {
		stuffGroup_t *group = cell->groups[g];
		stuffBuffers_t *buffers = group->buffers;
		if ( buffers ) {
			R_RunOnGLThread( [buffers]() {
				if ( buffers->vbo ) {
					const GLuint names[2] = { buffers->vbo, buffers->ibo };
					qglDeleteBuffersARB( 2, names );
				}
				delete buffers;
			} );
		}
		delete group;
	}
	cell->groups.Clear();
	stuff->totalBytes -= cell->bytes;
	cell->bytes = 0;
	cell->built = false;
}

static void R_ETQW_BuildStuffCell( etqwStuff_t *stuff, stuffCell_t *cell ) {
	for ( int i = 0; i < cell->instances.Num(); i++ ) {
		const stuffLayer_t *layer = stuff->layers[ cell->instances[i] >> 24 ];
		const etqwStuffInstance_t &inst = layer->instances[ cell->instances[i] & 0xffffff ];
		const idRenderModel *model = layer->models[ inst.model ];
		const signed char scale = (signed char)Min( 127, idMath::Ftoi( layer->sqrtScale * 32.0f ) );
		for ( int s = 0; s < Min( model->NumSurfaces(), 1 ); s++ ) {
			const modelSurface_t *surf = model->Surface( s );
			const srfTriangles_t *tri = surf->geometry;
			if ( !tri || !tri->numIndexes || !surf->shader || !surf->shader->IsDrawn() ) {
				continue;
			}
			stuffGroup_t *group = NULL;
			for ( int g = 0; g < cell->groups.Num(); g++ ) {
				if ( cell->groups[g]->material == surf->shader && cell->groups[g]->verts.Num() + tri->numVerts < 65536 ) {
					group = cell->groups[g];
					break;
				}
			}
			if ( !group ) {
				group = new stuffGroup_t;
				group->material = surf->shader;
				group->buffers = NULL;
				group->numVerts = group->numIndexes = 0;
				group->verts.SetGranularity( 4096 );
				group->indexes.SetGranularity( 8192 );
				R_ETQW_StuffMaterialInfo( surf->shader, group );
				cell->groups.Append( group );
			}
			const bool up = surf->shader->TestMaterialFlag( MF_ETQW_CLUSTERTRANSFORM );
			const idVec3 upNormal = idVec3( 0.0f, 0.0f, 1.0f ) * inst.axis;
			const int first = group->verts.Num();
			for ( int v = 0; v < tri->numVerts; v++ ) {
				const idDrawVert &src = tri->verts[v];
				stuffVert_t &dst = group->verts.Alloc();
				const idVec3 xyz = inst.origin + src.xyz * inst.axis;
				dst.xyz[0] = xyz.x;
				dst.xyz[1] = xyz.y;
				dst.xyz[2] = xyz.z;
				dst.st[0] = src.st.x;
				dst.st[1] = src.st.y;
				idVec3 n = up ? upNormal : src.normal * inst.axis;
				n.Normalize();
				dst.normal[0] = (signed char)idMath::Ftoi( n.x * 127.0f );
				dst.normal[1] = (signed char)idMath::Ftoi( n.y * 127.0f );
				dst.normal[2] = (signed char)idMath::Ftoi( n.z * 127.0f );
				dst.normal[3] = scale;
				dst.color[0] = inst.color[0];
				dst.color[1] = inst.color[1];
				dst.color[2] = inst.color[2];
				dst.color[3] = src.color[0];
			}
			for ( int k = 0; k < tri->numIndexes; k++ ) {
				group->indexes.Append( first + tri->indexes[k] );
			}
		}
	}
	cell->bytes = 0;
	for ( int g = 0; g < cell->groups.Num(); g++ ) {
		stuffGroup_t *group = cell->groups[g];
		group->numVerts = group->verts.Num();
		group->numIndexes = group->indexes.Num();
		cell->bytes += group->numVerts * sizeof( stuffVert_t ) + group->numIndexes * sizeof( int );
		stuffBuffers_t *buffers = new stuffBuffers_t;
		buffers->vbo = buffers->ibo = 0;
		group->buffers = buffers;
		idList<stuffVert_t> *verts = new idList<stuffVert_t>;
		idList<int> *indexes = new idList<int>;
		verts->Swap( group->verts );
		indexes->Swap( group->indexes );
		R_RunOnGLThread( [buffers, verts, indexes]() {
			if ( indexes->Num() ) {
				qglGenBuffersARB( 1, &buffers->vbo );
				qglGenBuffersARB( 1, &buffers->ibo );
				qglBindBufferARB( GL_ARRAY_BUFFER_ARB, buffers->vbo );
				qglBufferDataARB( GL_ARRAY_BUFFER_ARB, verts->Num() * sizeof( stuffVert_t ), verts->Ptr(), GL_STATIC_DRAW_ARB );
				qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, buffers->ibo );
				qglBufferDataARB( GL_ELEMENT_ARRAY_BUFFER_ARB, indexes->Num() * sizeof( int ), indexes->Ptr(), GL_STATIC_DRAW_ARB );
				qglBindBufferARB( GL_ARRAY_BUFFER_ARB, 0 );
				qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, 0 );
			}
			delete verts;
			delete indexes;
		} );
	}
	stuff->totalBytes += cell->bytes;
	cell->built = true;
}

void R_ETQW_FreeStuff( idRenderWorldLocal *world ) {
	etqwStuff_t *stuff = world->etqwStuff;
	if ( !stuff ) {
		return;
	}
	R_SMP_WaitIdle();
	for ( int c = 0; c < stuff->cells.Num(); c++ ) {
		R_ETQW_FreeStuffCell( stuff, stuff->cells[c] );
	}
	stuff->cells.DeleteContents( true );
	stuff->layers.DeleteContents( true );
	delete stuff;
	world->etqwStuff = NULL;
}

void R_ETQW_PurgeStuffBuffers( void ) {
	for ( int w = 0; w < tr.worlds.Num(); w++ ) {
		etqwStuff_t *stuff = tr.worlds[w]->etqwStuff;
		if ( !stuff ) {
			continue;
		}
		for ( int c = 0; c < stuff->cells.Num(); c++ ) {
			if ( stuff->cells[c]->built ) {
				R_ETQW_FreeStuffCell( stuff, stuff->cells[c] );
			}
		}
	}
}

void idRenderWorldLocal::SetEtqwStuff( const etqwStuffLayer_t *layers, int numLayers ) {
	R_ETQW_FreeStuff( this );
	if ( !numLayers ) {
		return;
	}
	etqwStuff_t *stuff = new etqwStuff_t;
	stuff->totalBytes = 0;
	stuff->frame = 0;

	idHashIndex cellHash( 1024, 1024 );
	int numInstances = 0;
	for ( int l = 0; l < numLayers && l < 255; l++ ) {
		const etqwStuffLayer_t &src = layers[l];
		if ( src.numModels <= 0 || src.numInstances <= 0 ) {
			continue;
		}
		stuffLayer_t *layer = new stuffLayer_t;
		layer->numModels = Min( src.numModels, 16 );
		for ( int m = 0; m < layer->numModels; m++ ) {
			layer->models[m] = src.models[m];
		}
		layer->sqrtScale = idMath::Sqrt( Max( src.distanceScale, 0.01f ) );
		layer->instances.SetNum( Min( src.numInstances, 0xffffff ) );
		const int layerIndex = stuff->layers.Append( layer );

		for ( int i = 0; i < layer->instances.Num(); i++ ) {
			etqwStuffInstance_t &inst = layer->instances[i];
			inst = src.instances[i];
			if ( inst.model >= layer->numModels ) {
				inst.model = 0;
			}
			const int cx = idMath::FtoiFast( idMath::Floor( inst.origin.x / STUFF_CELL_SIZE ) );
			const int cy = idMath::FtoiFast( idMath::Floor( inst.origin.y / STUFF_CELL_SIZE ) );
			const int key = cellHash.GenerateKey( cx, cy );
			stuffCell_t *cell = NULL;
			for ( int c = cellHash.First( key ); c != -1; c = cellHash.Next( c ) ) {
				if ( stuff->cells[c]->x == cx && stuff->cells[c]->y == cy ) {
					cell = stuff->cells[c];
					break;
				}
			}
			if ( !cell ) {
				cell = new stuffCell_t;
				cell->x = cx;
				cell->y = cy;
				cell->bounds.Clear();
				cell->minSqrtScale = 1e9f;
				cell->built = false;
				cell->lastUsed = 0;
				cell->bytes = 0;
				cell->instances.SetGranularity( 1024 );
				cellHash.Add( key, stuff->cells.Append( cell ) );
			}
			idBounds b;
			b.FromTransformedBounds( layer->models[ inst.model ]->Bounds(), inst.origin, inst.axis );
			cell->bounds.AddBounds( b );
			cell->minSqrtScale = Min( cell->minSqrtScale, layer->sqrtScale );
			cell->instances.Append( ( layerIndex << 24 ) | i );
			numInstances++;
		}
	}
	etqwStuff = stuff;
	common->Printf( "stuff: %d layers, %d instances in %d cells\n", stuff->layers.Num(), numInstances, stuff->cells.Num() );
}

void R_ETQW_AddStuff( void ) {
	viewDef_t *view = tr.viewDef;
	view->etqwStuff = NULL;
	if ( !R_ETQW_MapView( view ) || r_skipStuff.GetBool() || view->isSubview || view->isMirror ) {
		return;
	}
	etqwStuff_t *stuff = view->renderWorld->etqwStuff;
	if ( !stuff || !view->viewEntitys ) {
		return;
	}
	stuff->frame++;

	const idVec3 &eye = view->renderView.vieworg;
	const float fadeStart = r_stuffFadeStart.GetFloat();
	const float fadeEnd = Max( r_stuffFadeEnd.GetFloat(), fadeStart + 1.0f );

	static idList<stuffGroup_t *> groups;
	groups.SetNum( 0, false );
	static idList<stuffCell_t *> pending;
	static idList<float> pendingDist;
	pending.SetNum( 0, false );
	pendingDist.SetNum( 0, false );
	int numCells = 0, numOccluded = 0, numBuilt = 0;
	const double t0 = Sys_MillisecondsPrecise();
	for ( int c = 0; c < stuff->cells.Num(); c++ ) {
		stuffCell_t *cell = stuff->cells[c];
		const float range = fadeEnd / cell->minSqrtScale;
		idVec3 closest;
		for ( int k = 0; k < 3; k++ ) {
			closest[k] = idMath::ClampFloat( cell->bounds[0][k], cell->bounds[1][k], eye[k] );
		}
		const float distSqr = ( closest - eye ).LengthSqr();
		if ( distSqr > range * range ) {
			continue;
		}
		cell->lastUsed = stuff->frame;
		const bool visible = !R_CullLocalBox( cell->bounds, mat4_identity.ToFloatPtr(), 5, view->frustum );
		if ( !cell->built ) {
			const float solid = fadeStart / cell->minSqrtScale;
			if ( !visible || distSqr > solid * solid ) {
				pending.Append( cell );
				pendingDist.Append( distSqr );
				continue;
			}
		}
		if ( !visible ) {
			continue;
		}
		if ( R_MOC_TestBounds( cell->bounds ) ) {
			numOccluded++;
			continue;
		}
		if ( !cell->built ) {
			R_ETQW_BuildStuffCell( stuff, cell );
			numBuilt++;
		}
		numCells++;
		for ( int g = 0; g < cell->groups.Num(); g++ ) {
			groups.Append( cell->groups[g] );
		}
	}
	for ( int n = 0; n < r_stuffBuildsPerFrame.GetInteger() && pending.Num(); n++ ) {
		int best = 0;
		for ( int k = 1; k < pending.Num(); k++ ) {
			if ( pendingDist[k] < pendingDist[best] ) {
				best = k;
			}
		}
		R_ETQW_BuildStuffCell( stuff, pending[best] );
		numBuilt++;
		pending[best] = pending[pending.Num() - 1];
		pendingDist[best] = pendingDist[pending.Num() - 1];
		pending.SetNum( pending.Num() - 1, false );
		pendingDist.SetNum( pending.Num(), false );
	}
	const double buildMsec = Sys_MillisecondsPrecise() - t0;

	const int budget = r_stuffCacheMegs.GetInteger() * 1024 * 1024;
	if ( stuff->totalBytes > budget ) {
		for ( int c = 0; c < stuff->cells.Num() && stuff->totalBytes > budget; c++ ) {
			stuffCell_t *cell = stuff->cells[c];
			if ( cell->built && cell->lastUsed < stuff->frame - 60 ) {
				R_ETQW_FreeStuffCell( stuff, cell );
			}
		}
	}

	if ( r_showStuff.GetBool() ) {
		common->Printf( "stuff: %d cells (%d occluded, %d built, %d waiting, %.2f msec), %d groups, %d KB cached\n", numCells, numOccluded, numBuilt, pending.Num(), buildMsec, groups.Num(), stuff->totalBytes >> 10 );
	}
	if ( !groups.Num() ) {
		return;
	}

	std::sort( groups.Ptr(), groups.Ptr() + groups.Num(), []( const stuffGroup_t *a, const stuffGroup_t *b ) { return a->image < b->image; } );

	etqwStuffView_t *sv = (etqwStuffView_t *)R_FrameAlloc( sizeof( *sv ) );
	sv->numGroups = groups.Num();
	sv->groups = (stuffGroup_t **)R_FrameAlloc( groups.Num() * sizeof( stuffGroup_t * ) );
	memcpy( sv->groups, groups.Ptr(), groups.Num() * sizeof( stuffGroup_t * ) );
	sv->fadeStart = fadeStart;
	sv->fadeEnd = fadeEnd;
	sv->showStuff = r_showStuff.GetInteger();
	sv->wind = (float (*)[4])R_FrameAlloc( groups.Num() * sizeof( sv->wind[0] ) );
	const idMaterial *windMaterial = NULL;
	float wind[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	for ( int i = 0; i < groups.Num(); i++ ) {
		const stuffGroup_t *group = groups[i];
		if ( group->material != windMaterial ) {
			windMaterial = group->material;
			wind[0] = wind[1] = wind[2] = wind[3] = 0.0f;
			if ( group->halfLambert ) {
				float *regs = (float *)_alloca( Max( 1, windMaterial->GetNumRegisters() ) * sizeof( float ) );
				float parms[MAX_ENTITY_SHADER_PARMS];
				for ( int k = 0; k < MAX_ENTITY_SHADER_PARMS; k++ ) {
					parms[k] = 1.0f;
				}
				windMaterial->EvaluateRegisters( regs, parms, view, NULL );
				float times[4];
				if ( windMaterial->GetEtqwGrassTimes( regs, times ) ) {
					wind[0] = times[0];
					wind[3] = times[3];
				} else {
					wind[0] = view->floatTime * 0.14f;
				}
				wind[2] = r_stuffWind.GetFloat();
			}
			if ( sv->showStuff == 3 ) {
				common->Printf( "STUFFWIND %s lambert %d wind %.3f %.3f %.3f %.4f\n", windMaterial->GetName(), group->halfLambert, wind[0], wind[1], wind[2], wind[3] );
			}
		}
		memcpy( sv->wind[i], wind, sizeof( wind ) );
	}
	view->etqwStuff = sv;
}

void RB_ETQW_DrawStuff( void ) {
	const etqwStuffView_t *sv = backEnd.viewDef->etqwStuff;
	if ( !sv ) {
		return;
	}

	backEnd.currentSpace = &backEnd.viewDef->worldSpace;
	qglLoadMatrixf( backEnd.viewDef->worldSpace.modelViewMatrix );

	RB_SetViewScissor();
	GL_State( GLS_DEPTHFUNC_LESS );
	GL_Cull( CT_TWO_SIDED );

	qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, VPROG_ETQW_STUFF );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, FPROG_ETQW_STUFF );
	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );

	const idVec3 &eye = backEnd.viewDef->renderView.vieworg;
	float parm[4];
	parm[0] = eye.x; parm[1] = eye.y; parm[2] = eye.z; parm[3] = 1.0f;
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 0, parm );
	parm[0] = sv->fadeStart;
	parm[1] = 1.0f / ( sv->fadeEnd - sv->fadeStart );
	parm[2] = parm[3] = 0.0f;
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 1, parm );

	GL_SelectTexture( 2 );
	etqwDitherImage->Bind();
	GL_SelectTexture( 3 );
	etqwDiffusionImage->Bind();
	GL_SelectTexture( 6 );
	globalImages->ambientNormalMap->Bind();
	RB_ETQW_BindSunShadowAtlas();
	RB_ETQW_SunShadowsOff();
	GL_SelectTexture( 0 );

	qglDisableClientState( GL_NORMAL_ARRAY );
	qglEnableClientState( GL_COLOR_ARRAY );
	qglEnableClientState( GL_TEXTURE_COORD_ARRAY );
	qglEnableVertexAttribArrayARB( 9 );

	const idImage *bound = NULL;
	float boundRef = -1.0f;
	bool boundLambert = false;
	for ( int i = 0; i < sv->numGroups; i++ ) {
		stuffGroup_t *group = sv->groups[i];
		if ( !group->numIndexes ) {
			continue;
		}
		if ( !group->buffers || !group->buffers->vbo ) {
			continue;
		}
		if ( group->image != bound ) {
			group->image->Bind();
			bound = group->image;
		}
		if ( i == 0 || memcmp( sv->wind[i], sv->wind[i - 1], sizeof( sv->wind[i] ) ) ) {
			qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 2, sv->wind[i] );
		}
		if ( group->alphaRef != boundRef || group->halfLambert != boundLambert ) {
			parm[0] = group->alphaRef;
			parm[1] = group->halfLambert ? 0.5f : 1.0f;
			parm[2] = group->halfLambert ? 0.5f : 0.0f;
			parm[3] = group->halfLambert ? 0.0f : 1.0f;
			qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, parm );
			boundRef = group->alphaRef;
			boundLambert = group->halfLambert;
		}
		qglBindBufferARB( GL_ARRAY_BUFFER_ARB, group->buffers->vbo );
		qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, group->buffers->ibo );
		qglVertexPointer( 3, GL_FLOAT, sizeof( stuffVert_t ), (void *)offsetof( stuffVert_t, xyz ) );
		qglTexCoordPointer( 2, GL_FLOAT, sizeof( stuffVert_t ), (void *)offsetof( stuffVert_t, st ) );
		qglColorPointer( 4, GL_UNSIGNED_BYTE, sizeof( stuffVert_t ), (void *)offsetof( stuffVert_t, color ) );
		qglVertexAttribPointerARB( 9, 4, GL_BYTE, true, sizeof( stuffVert_t ), (void *)offsetof( stuffVert_t, normal ) );
		qglDrawElements( GL_TRIANGLES, group->numIndexes, GL_UNSIGNED_INT, NULL );
		backEnd.pc.c_drawElements++;
		backEnd.pc.c_drawIndexes += group->numIndexes;
		backEnd.pc.c_drawVertexes += group->numVerts;
	}

	if ( sv->showStuff == 2 ) {
		common->Printf( "stuff back end: %d groups\n", sv->numGroups );
	}
	qglBindBufferARB( GL_ARRAY_BUFFER_ARB, 0 );
	qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, 0 );
	qglDisableVertexAttribArrayARB( 9 );
	qglDisableClientState( GL_COLOR_ARRAY );

	GL_SelectTexture( 7 );
	globalImages->BindNull();
	GL_SelectTexture( 6 );
	globalImages->BindNull();
	GL_SelectTexture( 3 );
	globalImages->BindNull();
	GL_SelectTexture( 2 );
	globalImages->BindNull();
	GL_SelectTexture( 0 );

	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	GL_Cull( CT_FRONT_SIDED );
	backEnd.currentSpace = NULL;
}
