#include "tools/ja/ja_procb.h"
#include "tools/ja/ja_tri.h"
#include "tools/ja/ja_mesh.h"
#include "tools/ja/ja_raytrace.h"
#include "tools/ja/ja_cm.h"
#include "idlib/geometry/Surface_Patch.h"
#include "tools/ja/ja_entities.h"
#include "tools/compilers/dmap/dmap.h"
#include "renderer/Model.h"
#include "renderer/ModelManager.h"
#include "idlib/containers/VectorSet.h"
#include "framework/DeclTemplate.h"

void	ResetDmapGlobals( void );
bool	ProcessModels( void );
int		PruneNodes_r( node_t *node );

static const int	JA_TERRAIN_GRID			= 6;
static const float	JA_MEGA_GRID_SPACING	= 256.0f;

static idPlane JA_TransformPlane( const idPlane &plane, const jaTransform &t ) {
	idVec3 n = t.hasRotation ? plane.Normal() * t.axis : plane.Normal();
	idPlane out;
	out.SetNormal( n );
	out[3] = plane[3] - n * t.origin;
	return out;
}

static void JA_AxisBase( const idVec3 &normal, idVec3 &texX, idVec3 &texY ) {
	idMapBrushSide side;
	idPlane plane;
	plane.SetNormal( normal );
	plane.SetDist( 0.0f );
	side.SetPlane( plane );
	const idVec3 identity[2] = { idVec3( 1, 0, 0 ), idVec3( 0, 1, 0 ) };
	side.SetTextureMatrix( identity );
	idVec4 v[2];
	side.GetTextureVectors( v );
	texX = v[0].ToVec3();
	texY = v[1].ToVec3();
	for ( int i = 0; i < 3; i++ ) {
		for ( int j = 0; j < 2; j++ ) {
			float &c = j ? texY[i] : texX[i];
			if ( idMath::Fabs( c ) < 1e-6f ) {
				c = 0.0f;
			} else if ( idMath::Fabs( c - 1.0f ) < 1e-6f ) {
				c = 1.0f;
			} else if ( idMath::Fabs( c + 1.0f ) < 1e-6f ) {
				c = -1.0f;
			}
		}
	}
}

static void JA_AddBrush( idMapEntity *me, const jaPrimitive &p, const jaTransform *chain, int numChain, const jaTransform *entityWorld, const idVec3 &texOrigin ) {
	if ( p.faces.Num() < 4 ) {
		JA_Warning( "ja: brush '%s' with %d faces skipped", p.object.name.c_str(), p.faces.Num() );
		return;
	}
	idMapBrush *brush = new idMapBrush;
	for ( int i = 0; i < p.faces.Num(); i++ ) {
		const jaBrushFace &f = p.faces[i];

		idPlane plane = JA_TransformPlane( f.plane, p.transform );
		idVec3 texX, texY;
		JA_AxisBase( plane.Normal(), texX, texY );
		idVec3 v[2];
		float offset[2];
		for ( int j = 0; j < 2; j++ ) {
			v[j] = texX * f.texMatrix[j][0] + texY * f.texMatrix[j][1];
			offset[j] = f.texMatrix[j][2];
		}

		for ( int c = 0; c < numChain; c++ ) {
			plane = JA_TransformPlane( plane, chain[c] );
			for ( int j = 0; j < 2; j++ ) {
				v[j] = v[j] * chain[c].axis;
			}
		}

		idVec3 wX, wY;
		JA_AxisBase( plane.Normal(), wX, wY );
		idVec3 mat[2];
		for ( int j = 0; j < 2; j++ ) {
			float o = offset[j];
			if ( texOrigin != vec3_origin ) {
				o -= ( entityWorld ? v[j] * entityWorld->axis : v[j] ) * texOrigin;
			}
			if ( entityWorld ) {
				o += ( v[j] * entityWorld->axis ) * entityWorld->origin;
			}
			mat[j].Set( v[j] * wX, v[j] * wY, o );
		}

		const idMaterial *material = declManager->FindMaterial( f.material, false );
		if ( material && material->HasEtqwMegaTextureStage() ) {
			JA_Warning( "ja: megatexture material '%s' on a brush face is not supported (the SDK tessellates it), use a terrain model", f.material.c_str() );
		}
		idMapBrushSide *side = new idMapBrushSide;
		side->SetPlane( plane );
		side->SetMaterial( f.material );
		side->SetTextureMatrix( mat );
		brush->AddSide( side );
	}
	me->AddPrimitive( brush );
}

static void JA_AddPatch( idMapEntity *me, const jaPrimitive &p, const jaTransform *chain, int numChain ) {
	const jaPatch *src = p.patch;
	if ( !src || src->verts.Num() == 0 ) {
		return;
	}
	idMapPatch *patch = new idMapPatch( src->width, src->height );
	patch->SetSize( src->width, src->height );
	patch->SetMaterial( src->material );
	if ( src->useExplicitSubdivisions ) {
		patch->SetExplicitlySubdivided( true );
		patch->SetHorzSubdivisions( src->explicitSubdivisions[0] );
		patch->SetVertSubdivisions( src->explicitSubdivisions[1] );
	}
	for ( int y = 0; y < src->height; y++ ) {
		for ( int x = 0; x < src->width; x++ ) {
			idDrawVert dv = src->verts[ y * src->width + x ];
			dv.xyz = src->transform.Apply( dv.xyz );
			for ( int c = 0; c < numChain; c++ ) {
				dv.xyz = chain[c].Apply( dv.xyz );
			}
			(*patch)[ y * src->width + x ] = dv;
		}
	}
	me->AddPrimitive( patch );
}

struct jaProcbSlot {
	int			entity;
	int			lodLevel;
};

static void JA_AddPrimitives( idMapEntity *me, const jaWorldEntity &e, const jaTransform *chain, int numChain, const jaTransform *entityWorld, const idVec3 &texOrigin ) {
	for ( int j = 0; j < e.primitives.Num(); j++ ) {
		const jaPrimitive &p = *e.primitives[j];
		if ( p.patch ) {
			JA_AddPatch( me, p, chain, numChain );
		} else {
			JA_AddBrush( me, p, chain, numChain, entityWorld, texOrigin );
		}
	}
}

static idMapFile *JA_BuildMapFile( const jaWorld &world, const jaEntityCompiler *ents, idList<jaProcbSlot> &slots ) {
	idMapFile *mf = new idMapFile;
	slots.Clear();
	if ( !ents ) {
		for ( int i = 0; i < world.entities.Num(); i++ ) {
			const jaWorldEntity &e = *world.entities[i];
			idMapEntity *me = new idMapEntity;
			me->epairs.Copy( e.dict );
			me->epairs.Set( "classname", e.classname );
			bool isWorld = !e.classname.Icmp( "worldspawn" );
			if ( !isWorld ) {
				me->epairs.Set( "name", e.object.name );
			}
			if ( !isWorld && e.hasTransform ) {
				me->epairs.SetVector( "origin", e.transform.origin );
			}
			JA_AddPrimitives( me, e, NULL, 0, !isWorld && e.hasTransform ? &e.transform : NULL, vec3_origin );
			jaProcbSlot &slot = slots.Alloc();
			slot.entity = mf->GetNumEntities();
			slot.lodLevel = -1;
			mf->AddEntity( me );
		}
		return mf;
	}

	idMapEntity *worldMe = new idMapEntity;
	mf->AddEntity( worldMe );
	jaProcbSlot &worldSlot = slots.Alloc();
	worldSlot.entity = 0;
	worldSlot.lodLevel = -1;
	bool haveWorldDict = false;
	idList<bool> lodPlaced;
	lodPlaced.SetNum( ents->lodLevels.Num() );
	for ( int i = 0; i < lodPlaced.Num(); i++ ) {
		lodPlaced[i] = false;
	}
	for ( int i = 0; i < ents->entities.Num(); i++ ) {
		const jaCompiledEntity &ce = *ents->entities[i];
		const jaWorldEntity &e = *ce.source;
		jaTransform ref;
		ref.origin = ce.refOrigin;
		ref.axis = ce.refAxis;
		ref.hasRotation = !ce.refAxis.Compare( mat3_identity );
		ref.hasTranslation = ce.refOrigin != vec3_origin;
		const bool hasRef = ref.hasRotation || ref.hasTranslation;
		if ( ce.lodLevel >= 0 ) {
			const jaLodLevel &lod = ents->lodLevels[ ce.lodLevel ];
			if ( lod.hasModel && !lodPlaced[ ce.lodLevel ] ) {
				lodPlaced[ ce.lodLevel ] = true;
				jaProcbSlot &slot = slots.Alloc();
				slot.entity = -1;
				slot.lodLevel = ce.lodLevel;
			}
			if ( e.primitives.Num() ) {
				JA_Warning( "ja: LOD member '%s%s': brushes and patches in LOD levels are not compiled yet", ce.prefix.c_str(), e.object.name.c_str() );
			}
			continue;
		}
		const bool isWorld = ce.eclass && ce.eclass->kind == jaEntityClass::WORLDSPAWN;
		const bool merge = atoi( e.dict.GetString( "mergecm", "0" ) ) || atoi( e.dict.GetString( "inlineCollisionModel", "0" ) );
		if ( isWorld || merge ) {
			if ( isWorld && !haveWorldDict ) {
				haveWorldDict = true;
				worldMe->epairs.Copy( e.dict );
				worldMe->epairs.Set( "classname", "worldspawn" );
			}
			jaTransform chain[2];
			int n = 0;
			if ( !isWorld && e.hasTransform ) {
				chain[n++] = e.transform;
			}
			if ( hasRef ) {
				chain[n++] = ref;
			}
			JA_AddPrimitives( worldMe, e, chain, n, NULL, ce.refOrigin );
			continue;
		}
		if ( !ce.out ) {
			continue;
		}
		idMapEntity *me = new idMapEntity;
		for ( int k = 0; k < ce.out->Num(); k++ ) {
			me->epairs.Set( ce.out->keys[k], ce.out->values[k] );
		}
		jaTransform entityWorld;
		entityWorld.axis = ( e.hasTransform ? e.transform.axis : mat3_identity ) * ce.refAxis;
		entityWorld.origin = ce.refOrigin + ( e.hasTransform ? e.transform.origin : vec3_origin ) * ce.refAxis;
		entityWorld.hasRotation = !entityWorld.axis.Compare( mat3_identity );
		entityWorld.hasTranslation = entityWorld.origin != vec3_origin;
		JA_AddPrimitives( me, e, NULL, 0, &entityWorld, ce.refOrigin );
		jaProcbSlot &slot = slots.Alloc();
		slot.entity = mf->GetNumEntities();
		slot.lodLevel = -1;
		mf->AddEntity( me );
	}
	if ( !haveWorldDict ) {
		worldMe->epairs.Set( "classname", "worldspawn" );
	}
	return mf;
}

struct jaTerrainTri {
	idDrawVert	v[3];
	int			area;
	int			cell;
	const idMaterial *material;
};

static int JA_PointArea( const node_t *node, const idVec3 &p ) {
	while ( node->planenum != PLANENUM_LEAF ) {
		const idPlane &plane = dmapGlobals.mapPlanes[ node->planenum ];
		node = node->children[ plane.Distance( p ) >= 0.0f ? 0 : 1 ];
	}
	return node->opaque ? -1 : node->area;
}

static void JA_ClipTerrainTri_r( idWinding *w, const node_t *node, idList<idWinding *> &frags, idList<int> &areas, bool &opaque ) {
	if ( !w ) {
		return;
	}
	if ( node->planenum != PLANENUM_LEAF ) {
		idWinding *front, *back;
		w->Split( dmapGlobals.mapPlanes[ node->planenum ], ON_EPSILON, &front, &back );
		delete w;
		JA_ClipTerrainTri_r( front, node->children[0], frags, areas, opaque );
		JA_ClipTerrainTri_r( back, node->children[1], frags, areas, opaque );
		return;
	}
	if ( node->opaque || node->area < 0 ) {
		opaque = true;
		delete w;
		return;
	}
	frags.Append( w );
	areas.Append( node->area );
}

static idDrawVert JA_TerrainVert( const jaTerrainTri &t, const idVec3 &p ) {
	const idVec3 e1 = t.v[1].xyz - t.v[0].xyz;
	const idVec3 e2 = t.v[2].xyz - t.v[0].xyz;
	const idVec3 d = p - t.v[0].xyz;
	const float d00 = e1 * e1, d01 = e1 * e2, d11 = e2 * e2, d20 = d * e1, d21 = d * e2;
	const float den = d00 * d11 - d01 * d01;
	const float b1 = den != 0.0f ? ( d11 * d20 - d01 * d21 ) / den : 0.0f;
	const float b2 = den != 0.0f ? ( d00 * d21 - d01 * d20 ) / den : 0.0f;
	const float b0 = 1.0f - b1 - b2;
	idDrawVert v = t.v[0];
	v.xyz = p;
	v.st = t.v[0].st * b0 + t.v[1].st * b1 + t.v[2].st * b2;
	v.normal = t.v[0].normal * b0 + t.v[1].normal * b1 + t.v[2].normal * b2;
	v.normal.Normalize();
	for ( int k = 0; k < 2; k++ ) {
		v.tangents[k] = t.v[0].tangents[k] * b0 + t.v[1].tangents[k] * b1 + t.v[2].tangents[k] * b2;
		v.tangents[k].Normalize();
	}
	for ( int k = 0; k < 4; k++ ) {
		v.color[k] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( t.v[0].color[k] * b0 + t.v[1].color[k] * b1 + t.v[2].color[k] * b2 + 0.5f ) );
	}
	return v;
}

static bool JA_GatherTerrain( const char *modelName, const uEntity_t &world, idList<jaTerrainTri> &tris, idBounds &bounds ) {
	idRenderModel *model = renderModelManager->FindModel( modelName );
	if ( !model || model->IsDefaultModel() ) {
		JA_Warning( "ja: couldn't load terrain model %s", modelName );
		return false;
	}
	idBounds mb = model->Bounds();
	int first = tris.Num();
	int numTris = 0;
	for ( int s = 0; s < model->NumSurfaces(); s++ ) {
		numTris += model->Surface( s )->geometry ? model->Surface( s )->geometry->numIndexes / 3 : 0;
	}
	tris.Resize( first + numTris );
	for ( int s = 0; s < model->NumSurfaces(); s++ ) {
		const modelSurface_t *surf = model->Surface( s );
		const srfTriangles_t *tri = surf->geometry;
		if ( !tri || !surf->shader ) {
			continue;
		}
		idList<int> order;
		order.SetNum( tri->numIndexes );
		for ( int i = 0; i < tri->numIndexes; i++ ) {
			order[i] = tri->indexes[i];
		}
		JA_OrderIndexes( order.Num(), order.Ptr() );
		for ( int i = 0; i < tri->numIndexes; i += 3 ) {
			jaTerrainTri &t = tris.Alloc();
			for ( int k = 0; k < 3; k++ ) {
				t.v[k] = tri->verts[ order[ i + ( k + 2 ) % 3 ] ];
			}
			t.material = surf->shader;
			idVec3 c = ( t.v[0].xyz + t.v[1].xyz + t.v[2].xyz ) * ( 1.0f / 3.0f );
			t.area = world.tree ? JA_PointArea( world.tree->headnode, c ) : 0;
			t.cell = JA_TERRAIN_GRID * JA_TERRAIN_GRID;
			for ( int k = 0; k < 3; k++ ) {
				const idVec3 &p = t.v[k].xyz;
				int cx = idMath::ClampInt( 0, JA_TERRAIN_GRID - 1, (int)( ( p.x - mb[0].x ) / ( mb[1].x - mb[0].x ) * JA_TERRAIN_GRID ) );
				int cy = idMath::ClampInt( 0, JA_TERRAIN_GRID - 1, (int)( ( p.y - mb[0].y ) / ( mb[1].y - mb[0].y ) * JA_TERRAIN_GRID ) );
				t.cell = Min( t.cell, cx * JA_TERRAIN_GRID + cy );
			}
		}
	}
	for ( int i = first; i < tris.Num(); i++ ) {
		for ( int k = 0; k < 3; k++ ) {
			bounds.AddPoint( tris[i].v[k].xyz );
		}
	}

	const idVec3 hashMins = bounds[0] - idVec3( 1, 1, 1 ), hashMaxs = bounds[1] + idVec3( 1, 1, 1 );
	const float minExtent = Min( hashMaxs.x - hashMins.x, Min( hashMaxs.y - hashMins.y, hashMaxs.z - hashMins.z ) );
	int hashBoxes = 128;
	while ( hashBoxes > 1 && hashBoxes * 0.02f > minExtent ) {
		hashBoxes >>= 1;
	}
	idVectorSet<idVec3, 3> positions( hashMins, hashMaxs, hashBoxes, 1024 );
	idList<idVec3> sums;
	idList<int> vertPos;
	vertPos.SetNum( ( tris.Num() - first ) * 3 );
	for ( int i = first; i < tris.Num(); i++ ) {
		const jaTerrainTri &t = tris[i];
		idVec3 fn = ( t.v[2].xyz - t.v[0].xyz ).Cross( t.v[1].xyz - t.v[0].xyz );
		fn.Normalize();
		for ( int k = 0; k < 3; k++ ) {
			int p = positions.FindVector( t.v[k].xyz, 0.01f );
			if ( p >= sums.Num() ) {
				sums.SetNum( p + 1 );
				sums[p].Zero();
			}
			sums[p] += fn;
			vertPos[ ( i - first ) * 3 + k ] = p;
		}
	}
	for ( int i = first; i < tris.Num(); i++ ) {
		for ( int k = 0; k < 3; k++ ) {
			idVec3 n = sums[ vertPos[ ( i - first ) * 3 + k ] ];
			n.Normalize();
			if ( !getenv( "JA_LWONORMALS" ) ) tris[i].v[k].normal = n;
		}
	}
	if ( world.tree ) {
		const int num = tris.Num();
		for ( int i = first; i < num; i++ ) {
			const idVec3 corners[3] = { tris[i].v[0].xyz, tris[i].v[1].xyz, tris[i].v[2].xyz };
			idList<idWinding *> frags;
			idList<int> areas;
			bool opaque = false;
			JA_ClipTerrainTri_r( new idWinding( corners, 3 ), world.tree->headnode, frags, areas, opaque );
			if ( opaque ) {
				const jaTerrainTri src = tris[i];
				tris[i].area = -1;
				for ( int f = 0; f < frags.Num(); f++ ) {
					const idWinding &w = *frags[f];
					for ( int k = 2; k < w.GetNumPoints(); k++ ) {
						jaTerrainTri &t = tris.Alloc();
						t = src;
						t.area = areas[f];
						t.v[0] = JA_TerrainVert( src, w[0].ToVec3() );
						t.v[1] = JA_TerrainVert( src, w[k - 1].ToVec3() );
						t.v[2] = JA_TerrainVert( src, w[k].ToVec3() );
					}
				}
			}
			frags.DeleteContents( true );
		}
	}
	for ( int i = first; i < tris.Num(); i++ ) {
		for ( int k = 0; k < 3; k++ ) {
			idVec3 &p = tris[i].v[k].xyz;
			for ( int j = 0; j < 3; j++ ) {
				p[j] = (float)(int)floor( ( p[j] + 0.5 / 32 ) * 32 ) / 32.0f;
			}
		}
	}
	return true;
}

class jaProcbWriter {
public:
	idList<byte>	data;

	void			Int( int v ) { v = LittleInt( v ); Raw( &v, 4 ); }
	void			Float( float v ) { v = LittleFloat( v ); Raw( &v, 4 ); }
	void			Byte( byte v ) { Raw( &v, 1 ); }
	void			Raw( const void *p, int n ) {
		if ( n <= 0 ) {
			return;
		}
		const int o = data.Num();
		if ( o + n > data.NumAllocated() ) {
			data.Resize( Max( o + n, data.NumAllocated() * 2 + 65536 ) );
		}
		data.SetNum( o + n, false );
		memcpy( &data[o], p, n );
	}
	void			String( const char *s ) { int n = strlen( s ); Int( n ); Raw( s, n ); }
	void			Vec( const float *v, int n ) { Int( n ); for ( int i = 0; i < n; i++ ) Float( v[i] ); }
	static float	Clean( float x ) {
		if ( x > -1.1920928955078125e-07f && x < 1.1920928955078125e-07f ) {
			return 0.0f;
		}
		unsigned int bits;
		memcpy( &bits, &x, 4 );
		if ( ( bits & 0x7f800000 ) == 0x7f800000 || ( ( bits & 0x7f800000 ) == 0 && ( bits & 0x7fffff ) ) ) {
			return 0.0f;
		}
		return x;
	}
	void			CleanFloat( float v ) { Float( Clean( v ) ); }
	void			CleanVec( const float *v, int n ) { Int( n ); for ( int i = 0; i < n; i++ ) CleanFloat( v[i] ); }
	int				BeginChunk( const char *name ) { String( name ); Int( 0 ); return data.Num(); }
	void			EndChunk( int start ) { int len = LittleInt( data.Num() - start ); memcpy( &data[ start - 4 ], &len, 4 ); }
};

struct jaOutSurface {
	const idMaterial *	material;
	srfTriangles_t *	tri;
	bool				vertexColors;

						jaOutSurface() : material( NULL ), tri( NULL ), vertexColors( false ) {}
};

class jaProcbCompiler {
public:
	jaProcbWriter			out;
	idStrList				materials;
	idHashIndex				materialHash;

	int						MaterialIndex( const idMaterial *m );
	void					WriteModel( const char *name, const idList<jaOutSurface> &surfs, const idList<int> &fixedAreas );
	void					AreaSurfaces( int entityNum, int areaNum, idList<jaOutSurface> &surfs );
	void					LodSurfaces( void *tag, idList<jaOutSurface> &surfs, idList<int> &fixedAreas );
	void					EmitSurface( mapTri_t *tris, idList<jaOutSurface> &surfs );

	idList<void *>			lodTags;
	void					WritePortals( const uEntity_t &e );
	void					WriteNodes( node_t *head );
	void					WriteNode_r( node_t *node );
};

int jaProcbCompiler::MaterialIndex( const idMaterial *m ) {
	const char *name = m->GetName();
	int hash = materialHash.GenerateKey( name, false );
	for ( int i = materialHash.First( hash ); i != -1; i = materialHash.Next( i ) ) {
		if ( !materials[i].Icmp( name ) ) {
			return i;
		}
	}
	materialHash.Add( hash, materials.Num() );
	return materials.Append( name );
}

static bool JA_GroupsAreSurfaceCompatible( const optimizeGroup_t *a, const optimizeGroup_t *b ) {
	return a->material == b->material && a->mergeGroup == b->mergeGroup;
}

void jaProcbCompiler::AreaSurfaces( int entityNum, int areaNum, idList<jaOutSurface> &surfs ) {
	uArea_t *area = &dmapGlobals.uEntities[entityNum].areas[areaNum];
	idList<optimizeGroup_t *> groups;
	for ( optimizeGroup_t *group = area->groups; group; group = group->nextGroup ) {
		groups.Append( group );
	}
	idList<int> nextCompatible;
	nextCompatible.SetNum( groups.Num() );
	idHashIndex hash( 4096, Max( 1, groups.Num() ) );
	for ( int i = groups.Num() - 1; i >= 0; i-- ) {
		const int key = hash.GenerateKey( (int)(intptr_t)groups[i]->material, (int)(intptr_t)groups[i]->mergeGroup );
		int j;
		for ( j = hash.First( key ); j != -1; j = hash.Next( j ) ) {
			if ( JA_GroupsAreSurfaceCompatible( groups[i], groups[j] ) ) {
				break;
			}
		}
		nextCompatible[i] = j;
		hash.Add( key, i );
	}
	for ( int i = 0; i < groups.Num(); i++ ) {
		if ( groups[i]->surfaceEmited || lodTags.FindIndex( groups[i]->mergeGroup ) >= 0 ) {
			continue;
		}
		mapTri_t *ambient = NULL;
		mapTri_t **tail = &ambient;
		for ( int j = i; j != -1; j = nextCompatible[j] ) {
			if ( groups[j]->surfaceEmited ) {
				continue;
			}
			*tail = CopyTriList( groups[j]->triList );
			while ( *tail ) {
				tail = &( *tail )->next;
			}
			groups[j]->surfaceEmited = true;
		}
		EmitSurface( ambient, surfs );
	}
}

void jaProcbCompiler::LodSurfaces( void *tag, idList<jaOutSurface> &surfs, idList<int> &fixedAreas ) {
	const uEntity_t &world = dmapGlobals.uEntities[0];
	idList<optimizeGroup_t *> groups;
	for ( int a = 0; a < world.numAreas; a++ ) {
		for ( optimizeGroup_t *group = world.areas[a].groups; group; group = group->nextGroup ) {
			if ( group->mergeGroup == tag && !group->surfaceEmited ) {
				groups.Append( group );
				fixedAreas.AddUnique( a );
			}
		}
	}
	for ( int i = 0; i < groups.Num(); i++ ) {
		if ( groups[i]->surfaceEmited ) {
			continue;
		}
		mapTri_t *ambient = NULL;
		mapTri_t **tail = &ambient;
		for ( int j = i; j < groups.Num(); j++ ) {
			if ( groups[j]->surfaceEmited || !JA_GroupsAreSurfaceCompatible( groups[i], groups[j] ) ) {
				continue;
			}
			*tail = CopyTriList( groups[j]->triList );
			while ( *tail ) {
				tail = &( *tail )->next;
			}
			groups[j]->surfaceEmited = true;
		}
		EmitSurface( ambient, surfs );
	}
	fixedAreas.Sort();
}

void jaProcbCompiler::EmitSurface( mapTri_t *tris, idList<jaOutSurface> &surfs ) {
	if ( !tris ) {
		return;
	}
	jaOutSurface &s = surfs.Alloc();
	s.material = tris->material;
	s.vertexColors = true;
	s.tri = ShareMapTriVerts( tris );
	FreeTriList( tris );
	R_RangeCheckIndexes( s.tri );
	R_CreateSilIndexes( s.tri );
	R_RemoveDegenerateTriangles( s.tri );
	R_FreeStaticTriSurfSilIndexes( s.tri );
	for ( int i = 0; i < s.tri->numVerts; i++ ) {
		s.tri->verts[i].color[0] = s.tri->verts[i].color[1] = s.tri->verts[i].color[2] = s.tri->verts[i].color[3] = 255;
	}
}

static void JA_DeriveTangents( srfTriangles_t *tri ) {
	for ( int i = 0; i < tri->numVerts; i++ ) {
		tri->verts[i].tangents[0].Zero();
		tri->verts[i].tangents[1].Zero();
	}
	for ( int i = 0; i < tri->numIndexes; i += 3 ) {
		idDrawVert *v[3];
		for ( int k = 0; k < 3; k++ ) {
			v[k] = &tri->verts[ tri->indexes[i + k] ];
		}
		idVec3 d0 = v[1]->xyz - v[0]->xyz;
		idVec3 d1 = v[2]->xyz - v[0]->xyz;
		float s0 = v[1]->st.x - v[0]->st.x, t0 = v[1]->st.y - v[0]->st.y;
		float s1 = v[2]->st.x - v[0]->st.x, t1 = v[2]->st.y - v[0]->st.y;
		float area = s0 * t1 - s1 * t0;
		if ( idMath::Fabs( area ) < 1e-20f ) {
			continue;
		}
		float inv = 1.0f / area;
		idVec3 tangent = ( d0 * t1 - d1 * t0 ) * inv;
		idVec3 bitangent = ( d1 * s0 - d0 * s1 ) * inv;
		tangent.Normalize();
		bitangent.Normalize();
		for ( int k = 0; k < 3; k++ ) {
			v[k]->tangents[0] += tangent;
			v[k]->tangents[1] += bitangent;
		}
	}
	for ( int i = 0; i < tri->numVerts; i++ ) {
		idDrawVert &v = tri->verts[i];
		v.tangents[0] -= v.normal * ( v.tangents[0] * v.normal );
		v.tangents[0].Normalize();
	}
}

void jaProcbCompiler::WriteModel( const char *name, const idList<jaOutSurface> &surfs, const idList<int> &fixedAreas ) {
	int chunk = out.BeginChunk( "model" );
	out.String( name );
	out.Int( surfs.Num() );
	out.Int( fixedAreas.Num() );
	for ( int i = 0; i < fixedAreas.Num(); i++ ) {
		out.Int( fixedAreas[i] );
	}
	for ( int i = 0; i < surfs.Num(); i++ ) {
		const jaOutSurface &s = surfs[i];
		srfTriangles_t *tri = s.tri;
		idList<jaIndexTreeNode> tree;
		{
			idList<idVec3> xyz;
			xyz.SetNum( tri->numVerts );
			for ( int j = 0; j < tri->numVerts; j++ ) {
				xyz[j] = tri->verts[j].xyz;
			}
			JA_GenerateIndexTree( xyz.Ptr(), tri->numIndexes, tri->indexes, tree );
		}
		JA_DeriveTangents( tri );
		idBounds b;
		b.Clear();
		for ( int j = 0; j < tri->numVerts; j++ ) {
			b.AddPoint( tri->verts[j].xyz );
		}
		out.Int( MaterialIndex( s.material ) );
		out.Byte( 1 );
		for ( int j = 0; j < 3; j++ ) {
			out.Float( b[0][j] );
		}
		for ( int j = 0; j < 3; j++ ) {
			out.Float( b[1][j] );
		}
		out.Int( tri->numVerts );
		out.Int( tri->numIndexes );
		out.Int( tree.Num() );
		for ( int j = 0; j < tri->numVerts; j++ ) {
			const idDrawVert &v = tri->verts[j];
			float vec[12];
			vec[0] = v.xyz.x; vec[1] = v.xyz.y; vec[2] = v.xyz.z;
			vec[3] = v.st.x; vec[4] = v.st.y;
			vec[5] = v.normal.x; vec[6] = v.normal.y; vec[7] = v.normal.z;
			vec[8] = v.tangents[0].x; vec[9] = v.tangents[0].y; vec[10] = v.tangents[0].z;
			vec[11] = ( v.normal.Cross( v.tangents[0] ) * v.tangents[1] ) < 0.0f ? -1.0f : 1.0f;
			out.Vec( vec, 12 );
			out.Int( 4 );
			out.Raw( v.color, 4 );
		}
		for ( int j = 0; j < tri->numIndexes; j++ ) {
			out.Int( tri->indexes[j] );
		}
		for ( int j = 0; j < tree.Num(); j++ ) {
			const jaIndexTreeNode &n = tree[j];
			for ( int k = 0; k < 3; k++ ) {
				out.Float( n.bounds[0][k] );
			}
			for ( int k = 0; k < 3; k++ ) {
				out.Float( n.bounds[1][k] );
			}
			out.Int( n.firstIndex );
			out.Int( n.endIndex );
			out.Int( n.kids[0] );
			out.Int( n.kids[1] );
		}
	}
	out.EndChunk( chunk );
}

void jaProcbCompiler::WritePortals( const uEntity_t &e ) {
	int chunk = out.BeginChunk( "interAreaPortals" );
	out.Int( e.numAreas );
	out.Int( numInterAreaPortals );
	for ( int i = 0; i < numInterAreaPortals; i++ ) {
		const interAreaPortal_t &iap = interAreaPortals[i];
		const idWinding *w = iap.w ? iap.w : iap.side->winding;
		out.Int( w->GetNumPoints() );
		out.Int( iap.area0 );
		out.Int( iap.area1 );
		out.Int( iap.side->material ? iap.side->material->GetEtqwPortalFlags() : 0 );
		out.Int( 0 );
		const float color[3] = { 1.0f, 1.0f, 1.0f };
		out.Vec( color, 3 );
		for ( int j = 0; j < w->GetNumPoints(); j++ ) {
			out.CleanVec( (*w)[j].ToFloatPtr(), 3 );
		}
	}
	out.EndChunk( chunk );
}

static int JA_NumberNodes_r( node_t *node, int nextNumber ) {
	if ( node->planenum == PLANENUM_LEAF ) {
		return nextNumber;
	}
	node->nodeNumber = nextNumber++;
	nextNumber = JA_NumberNodes_r( node->children[0], nextNumber );
	return JA_NumberNodes_r( node->children[1], nextNumber );
}

void jaProcbCompiler::WriteNode_r( node_t *node ) {
	int child[2];
	for ( int i = 0; i < 2; i++ ) {
		if ( node->children[i]->planenum == PLANENUM_LEAF ) {
			child[i] = -1 - node->children[i]->area;
		} else {
			child[i] = node->children[i]->nodeNumber;
		}
	}
	out.CleanVec( dmapGlobals.mapPlanes[ node->planenum ].ToFloatPtr(), 4 );
	out.Int( child[0] );
	out.Int( child[1] );
	if ( child[0] > 0 ) {
		WriteNode_r( node->children[0] );
	}
	if ( child[1] > 0 ) {
		WriteNode_r( node->children[1] );
	}
}

void jaProcbCompiler::WriteNodes( node_t *head ) {
	PruneNodes_r( head );
	int numNodes = JA_NumberNodes_r( head, 0 );
	int chunk = out.BeginChunk( "nodes" );
	if ( head->planenum == PLANENUM_LEAF ) {
		out.Int( 1 );
		const float zero[4] = { 0, 0, 0, 0 };
		out.Vec( zero, 4 );
		out.Int( -1 );
		out.Int( -1 );
	} else {
		out.Int( numNodes );
		WriteNode_r( head );
	}
	out.EndChunk( chunk );
}

static void JA_TerrainSurfaces( const idList<jaTerrainTri> &tris, int area, idList<jaOutSurface> &surfs ) {
	for ( int cell = JA_TERRAIN_GRID * JA_TERRAIN_GRID - 1; cell >= 0; cell-- ) {
		idList<int> sel;
		for ( int i = 0; i < tris.Num(); i++ ) {
			if ( tris[i].area == area && tris[i].cell == cell ) {
				sel.Append( i );
			}
		}
		if ( !sel.Num() ) {
			continue;
		}
		idList<const idMaterial *> mats;
		for ( int i = 0; i < sel.Num(); i++ ) {
			mats.AddUnique( tris[ sel[i] ].material );
		}
		for ( int m = 0; m < mats.Num(); m++ ) {
			idList<int> tsel;
			for ( int i = 0; i < sel.Num(); i++ ) {
				if ( tris[ sel[i] ].material == mats[m] ) {
					tsel.Append( sel[i] );
				}
			}
			srfTriangles_t *tri = R_AllocStaticTriSurf();
			R_AllocStaticTriSurfVerts( tri, tsel.Num() * 3 );
			R_AllocStaticTriSurfIndexes( tri, tsel.Num() * 3 );
			idHashIndex hash( 1024, Max( 1024, tsel.Num() * 3 ) );
			for ( int i = 0; i < tsel.Num(); i++ ) {
				const jaTerrainTri &t = tris[ tsel[i] ];
				for ( int k = 0; k < 3; k++ ) {
					const idDrawVert &v = t.v[k];
					int key = hash.GenerateKey( v.xyz );
					int j;
					for ( j = hash.First( key ); j >= 0; j = hash.Next( j ) ) {
						const idDrawVert &o = tri->verts[j];
						if ( o.xyz == v.xyz && o.st == v.st && o.normal == v.normal && !memcmp( o.color, v.color, 4 ) ) {
							break;
						}
					}
					if ( j < 0 ) {
						j = tri->numVerts++;
						tri->verts[j] = v;
						hash.Add( key, j );
					}
					tri->indexes[ tri->numIndexes++ ] = j;
				}
			}
			jaOutSurface &s = surfs.Alloc();
			s.material = mats[m];
			s.vertexColors = true;
			s.tri = tri;
		}
	}
}

static void JA_WriteMegaTextureInfo( jaProcbWriter &out, const char *modelName, const idBounds &bounds ) {
	int w = (int)( ( bounds[1].x - bounds[0].x ) / JA_MEGA_GRID_SPACING ) + 1;
	int h = (int)( ( bounds[1].y - bounds[0].y ) / JA_MEGA_GRID_SPACING ) + 1;
	idList<idVec2> grid;
	grid.SetNum( w * h );
	for ( int i = 0; i < w * h; i++ ) {
		grid[i].Zero();
	}
	jaMesh mesh;
	jaTerrainTrace trace;
	if ( !mesh.LoadLWO( modelName ) ) {
		JA_Warning( "ja: megaTextureInfo: couldn't load %s", modelName );
	} else if ( w < 2 || h < 2 ) {
		JA_Warning( "ja: GenerateMegaTextureSTGrid: one or more dimensions is too small (%ix%i)", w, h );
	} else {
		mesh.EngineOrder();
		trace.Build( mesh, 16 );
		const double invW = 1.0 / (double)(float)( w - 1 );
		const double invH = 1.0 / (double)(float)( h - 1 );
		const float sizeX = (float)( (double)bounds[1].x - bounds[0].x );
		const float sizeY = (float)( (double)bounds[1].y - bounds[0].y );
		const float centerX = (float)( (double)bounds[0].x + ( (double)bounds[1].x - bounds[0].x ) * 0.5 );
		const float centerY = (float)( (double)bounds[0].y + ( (double)bounds[1].y - bounds[0].y ) * 0.5 );
		int outOfRange = 0;
		for ( int y = 0; y < h; y++ ) {
			const float gy = (float)( invH * (double)(float)y );
			for ( int x = 0; x < w; x++ ) {
				const float gx = (float)( (double)(float)x * invW );
				const float px = (float)( (double)sizeX * gx + bounds[0].x );
				const float py = (float)( (double)sizeY * gy + bounds[0].y );
				idVec3 start, end;
				start.x = (float)( centerX <= px ? (double)px - 2.0 : (double)px + 2.0 );
				start.y = (float)( centerY <= py ? (double)py - 2.0 : (double)py + 2.0 );
				start.z = (float)( (double)bounds[1].z + 16.0 );
				end.x = start.x;
				end.y = start.y;
				end.z = (float)( (double)bounds[0].z - 16.0 );
				jaTraceVert hit;
				idVec2 &g = grid[ y * w + x ];
				if ( trace.Trace( start, end, hit ) ) {
					if ( hit.st.x < 0.0f || hit.st.x > 1.0f || hit.st.y < 0.0f || hit.st.y > 1.0f ) {
						outOfRange++;
					}
					g = hit.st;
				} else {
					g.Set( gx, (float)( 1.0 - gy ) );
				}
			}
		}
		if ( outOfRange ) {
			JA_Warning( "ja: GenerateMegaTextureSTGrid: %d st coords not in 0->1 range", outOfRange );
		}
	}

	int chunk = out.BeginChunk( "megaTextureInfo" );
	out.Vec( bounds[0].ToFloatPtr(), 3 );
	out.Vec( bounds[1].ToFloatPtr(), 3 );
	out.Int( w );
	out.Int( h );
	for ( int i = 0; i < w * h; i++ ) {
		out.Vec( grid[i].ToFloatPtr(), 2 );
	}
	out.EndChunk( chunk );
}

static bool JA_AtmosphereSunDir( const char *name, idVec3 &sunDir ) {
	bool found = false;
	idFileList *files = fileSystem->ListFiles( "atmosphere", ".atm", true );
	for ( int f = 0; f < files->GetNumFiles() && !found; f++ ) {
		jaDocument doc;
		if ( !doc.LoadFile( va( "atmosphere/%s", files->GetFile( f ) ), true ) ) {
			continue;
		}
		for ( int i = 0; i < doc.root.block.Num(); i++ ) {
			const jaStatement *st = doc.root.block[i];
			if ( st->Is( "atmosphere" ) && !idStr::Icmp( st->Token( 1 ), name ) && st->hasBlock ) {
				sunDir.Set( 0.0f, 0.0f, 1.0f );
				st->GetVec( "sunDir", sunDir.ToFloatPtr(), 3 );
				found = true;
				break;
			}
		}
	}
	fileSystem->FreeFileList( files );
	if ( found ) {
		JA_Normalize( sunDir.x, sunDir.y, sunDir.z );
		JA_Normalize( sunDir.x, sunDir.y, sunDir.z );
	}
	return found;
}

static float JA_EdgeDistance2D( const idVec3 &p, const idVec3 &a, const idVec3 &b ) {
	float ey = b.y - a.y;
	float ez = b.z - a.z;
	const float lenSqr = (float)( ( 0.0L + (long double)ey * ey ) + (long double)ez * ez );
	const float len = (float)sqrt( (double)lenSqr );
	if ( 1.1920929e-07f <= len ) {
		const float inv = (float)( 1.0L / len );
		ey = ey * inv;
		ez = ez * inv;
	}
	return (float)( ( (long double)p.y - a.y ) * ez - ( (long double)p.z - a.z ) * ey );
}

static const int JA_ATMOS_MAP = 256;

static void JA_WriteAtmosLightProjection( jaProcbWriter &out, int lightIndex, const idVec3 &sunDir, const idList<idVec3> &tris ) {
	idMat3 axis;
	const idVec3 dir = -sunDir;
	axis[0] = dir;
	if ( dir.x * dir.x + dir.y * dir.y == 0.0f ) {
		axis[1].Set( 1.0f, 0.0f, 0.0f );
	} else {
		const float inv = 1.0f / (float)sqrt( (double)( dir.x * dir.x + dir.y * dir.y ) );
		axis[1].Set( inv * -dir.y, inv * dir.x, 0.0f );
	}
	axis[2].Set( dir.y * axis[1].z - dir.z * axis[1].y, dir.z * axis[1].x - dir.x * axis[1].z, dir.x * axis[1].y - axis[1].x * dir.y );

	typedef long double X;
	idList<idVec3> ls;
	idList<X> third;
	ls.SetNum( tris.Num() );
	third.SetNum( tris.Num() );
	idBounds bounds;
	bounds[0].Set( 1e30f, 1e30f, 1e30f );
	bounds[1].Set( -1e30f, -1e30f, -1e30f );
	for ( int i = 0; i < tris.Num(); i++ ) {
		for ( int k = 0; k < 3; k++ ) {
			const X v = (X)axis[k][0] * tris[i].x + (X)axis[k][1] * tris[i].y + (X)axis[k][2] * tris[i].z;
			third[i] = k == 0 ? v : third[i];
			ls[i][k] = (float)v;
			bounds[0][k] = Min( bounds[0][k], ls[i][k] );
			bounds[1][k] = Max( bounds[1][k], ls[i][k] );
		}
	}
	const float cellY = ( bounds[1].y - bounds[0].y ) * ( 1.0f / JA_ATMOS_MAP );
	const float cellZ = ( bounds[1].z - bounds[0].z ) * ( 1.0f / JA_ATMOS_MAP );
	const float radius = Max( cellZ, cellY ) * 0.71f;
	idList<float> depth;
	depth.SetNum( JA_ATMOS_MAP * JA_ATMOS_MAP );
	for ( int i = 0; i < depth.Num(); i++ ) {
		depth[i] = bounds[0].x;
	}
	for ( int t = 0; t + 2 < ls.Num(); t += 3 ) {
		const idVec3 &a = ls[t], &b = ls[t + 1], &c = ls[t + 2];
		X cx[3];
		for ( int k = 0; k < 3; k++ ) {
			cx[k] = (X)axis[k][0] * tris[t + 2].x + (X)axis[k][1] * tris[t + 2].y + (X)axis[k][2] * tris[t + 2].z;
		}
		const float e0[3] = { a.x - b.x, a.y - b.y, a.z - b.z };
		const float e1[3] = { (float)( cx[0] - b.x ), (float)( cx[1] - b.y ), (float)( cx[2] - b.z ) };
		idVec3 n( (float)( (X)e1[2] * e0[1] - (X)e1[1] * e0[2] ), (float)( (X)e1[0] * e0[2] - (X)e0[0] * e1[2] ), (float)( (X)e0[0] * e1[1] - (X)e1[0] * e0[1] ) );
		const float len = (float)sqrt( (double)(float)( (X)n.x * n.x + (X)n.y * n.y + (X)n.z * n.z ) );
		float dist = 0.0f;
		if ( 1.1920929e-07f <= len ) {
			const float inv = (float)( 1.0L / len );
			n.Set( inv * n.x, inv * n.y, inv * n.z );
			n.FixDegenerateNormal();
			dist = (float)-( (X)b.x * n.x + (X)b.y * n.y + (X)b.z * n.z );
		} else {
			n.FixDegenerateNormal();
		}
		const float loY = (float)Min( (X)Min( a.y, b.y ), cx[1] );
		const float loZ = (float)Min( (X)Min( a.z, b.z ), cx[2] );
		const X hiY = Max( (X)Max( a.y, b.y ), cx[1] );
		const X hiZ = Max( (X)Max( a.z, b.z ), cx[2] );
		const X deepest = Max( (X)Max( a.x, b.x ), cx[0] );
		const int y0 = idMath::ClampInt( 0, JA_ATMOS_MAP - 1, (int)floorl( ( (X)loY - bounds[0].y ) / cellY ) );
		const int z0 = idMath::ClampInt( 0, JA_ATMOS_MAP - 1, (int)floorl( ( (X)loZ - bounds[0].z ) / cellZ ) );
		const int y1 = idMath::ClampInt( 0, JA_ATMOS_MAP - 1, (int)ceill( ( hiY - bounds[0].y ) / cellY ) );
		const int z1 = idMath::ClampInt( 0, JA_ATMOS_MAP - 1, (int)ceill( ( hiZ - bounds[0].z ) / cellZ ) );
		const idVec3 center( (float)( ( (X)c.x + b.x + a.x ) * 0.33333334f ), (float)( ( (X)c.y + b.y + a.y ) * 0.33333334f ), (float)( ( (X)c.z + b.z + a.z ) * 0.33333334f ) );
		const bool flip = 0.0f < JA_EdgeDistance2D( center, a, b );
		for ( int z = z0; z < z1; z++ ) {
			const X cz0 = (X)(double)( (X)cellZ * (float)z ) + bounds[0].z;
			const float cz1 = (float)( (X)bounds[0].z + (double)( (X)cellZ * (float)( z + 1 ) ) );
			for ( int y = y0; y < y1; y++ ) {
				const float cy0 = (float)( (X)bounds[0].y + (X)cellY * (float)y );
				const float cy1 = (float)( (X)(float)( y + 1 ) * cellY + bounds[0].y );
				float d = (float)deepest;
				if ( 0.0001f < idMath::Fabs( n.x ) ) {
					const X ey0 = -(X)dist - (X)n.y * cy0;
					const X ey1 = -(X)dist - (X)cy1 * n.y;
					const X nz0 = (X)n.z * cz0;
					const X c00 = ( ey0 - nz0 ) / n.x;
					const float c10 = (float)( ( ey1 - nz0 ) / n.x );
					const X c11 = ( ey1 - (X)cz1 * n.z ) / n.x;
					d = (float)( ( ey0 - (X)cz1 * n.z ) / n.x );
					if ( d < c11 ) {
						d = (float)c11;
					}
					if ( d < c10 ) {
						d = c10;
					}
					if ( d < c00 ) {
						d = (float)c00;
					}
					if ( deepest < d ) {
						d = (float)deepest;
					}
				}
				const idVec3 p( 0.0f, (float)( ( (X)cy1 + cy0 ) * 0.5f ), (float)( ( (X)cz1 + cz0 ) * 0.5f ) );
				float de[3] = { JA_EdgeDistance2D( p, a, b ), JA_EdgeDistance2D( p, b, c ), JA_EdgeDistance2D( p, c, a ) };
				if ( flip ) {
					de[0] = -de[0];
					de[1] = -de[1];
					de[2] = -de[2];
				}
				if ( de[0] < radius && de[1] < radius && de[2] < radius ) {
					float &cell = depth[ z * JA_ATMOS_MAP + y ];
					cell = Max( cell, d );
				}
			}
		}
	}
	float minDepth = depth[0], maxDepth = depth[0];
	for ( int i = 0; i < depth.Num(); i++ ) {
		minDepth = Min( minDepth, depth[i] );
		maxDepth = Max( maxDepth, depth[i] );
	}
	idList<byte> map;
	map.SetNum( depth.Num() );
	for ( int i = 0; i < depth.Num(); i++ ) {
		map[i] = maxDepth > minDepth ? (byte)idMath::ClampInt( 0, 255, (int)ceill( ( (X)depth[i] - minDepth ) / ( (X)maxDepth - minDepth ) * 255.0L ) ) : 0;
	}
	bounds[0].x = minDepth;
	bounds[1].x = maxDepth;

	int chunk = out.BeginChunk( "atmosLightProjection" );
	out.Int( lightIndex );
	out.Int( JA_ATMOS_MAP );
	const idMat3 t = axis.Transpose();
	for ( int i = 0; i < 9; i++ ) {
		out.Float( t.ToFloatPtr()[i] );
	}
	const float b6[6] = { bounds[0].x, bounds[0].y, bounds[0].z, bounds[1].x, bounds[1].y, bounds[1].z };
	out.Vec( b6, 6 );
	out.Raw( map.Ptr(), map.Num() );
	out.EndChunk( chunk );
}

static void JA_CollectProcNodes_r( node_t *node, idList<jaCMProcNode> &nodes ) {
	jaCMProcNode &n = nodes.Alloc();
	for ( int i = 0; i < 2; i++ ) {
		if ( node->children[i]->planenum == PLANENUM_LEAF ) {
			n.children[i] = -1 - node->children[i]->area;
		} else {
			n.children[i] = node->children[i]->nodeNumber;
		}
	}
	const idPlane &plane = dmapGlobals.mapPlanes[ node->planenum ];
	for ( int i = 0; i < 4; i++ ) {
		n.plane[i] = jaProcbWriter::Clean( plane[i] );
	}
	int c0 = n.children[0], c1 = n.children[1];
	if ( c0 > 0 ) {
		JA_CollectProcNodes_r( node->children[0], nodes );
	}
	if ( c1 > 0 ) {
		JA_CollectProcNodes_r( node->children[1], nodes );
	}
}

static void JA_CollectProcNodes( node_t *head, idList<jaCMProcNode> &nodes ) {
	nodes.Clear();
	PruneNodes_r( head );
	JA_NumberNodes_r( head, 0 );
	if ( head->planenum == PLANENUM_LEAF ) {
		return;
	}
	JA_CollectProcNodes_r( head, nodes );
}

struct jaXform {
	float	m[3][3];
	float	o[3];

	void	Identity() { memset( this, 0, sizeof( *this ) ); m[0][0] = m[1][1] = m[2][2] = 1.0f; }
	void	Set( const jaTransform &t ) {
		for ( int i = 0; i < 3; i++ ) {
			for ( int j = 0; j < 3; j++ ) {
				m[i][j] = t.axis[i][j];
			}
			o[i] = t.origin[i];
		}
	}
	jaXform	Compose( const jaXform &p ) const {
		jaXform r;
		for ( int i = 0; i < 3; i++ ) {
			for ( int j = 0; j < 3; j++ ) {
				r.m[i][j] = (float)( ( (double)m[i][0] * p.m[0][j] + (double)m[i][1] * p.m[1][j] ) + (double)m[i][2] * p.m[2][j] );
			}
		}
		for ( int j = 0; j < 3; j++ ) {
			float t = (float)( ( (double)o[0] * p.m[0][j] + (double)o[1] * p.m[1][j] ) + (double)o[2] * p.m[2][j] );
			r.o[j] = p.o[j] + t;
		}
		return r;
	}
	idVec3	Apply( const idVec3 &v ) const {
		idVec3 r;
		for ( int j = 0; j < 3; j++ ) {
			float q = (float)( ( (double)v[0] * m[0][j] + (double)v[1] * m[1][j] ) + (double)v[2] * m[2][j] );
			r[j] = q + o[j];
		}
		return r;
	}
};

static jaXform JA_StackXform( const jaPrimitive &p, const jaTransform *parents, int numParents ) {
	jaXform stack;
	stack.Identity();
	for ( int k = numParents - 1; k >= 0; k-- ) {
		jaXform t;
		t.Set( parents[k] );
		stack = t.Compose( stack );
	}
	jaXform prim;
	prim.Set( p.transform );
	return prim.Compose( stack );
}

static void JA_CMBrushSides( const jaPrimitive &p, const jaTransform *parents, int numParents, jaCMEntity &ent ) {
	int first = ent.sides.Num();
	const jaXform xf = JA_StackXform( p, parents, numParents );
	idBounds bounds;
	bounds.Clear();
	for ( int i = 0; i < p.faces.Num(); i++ ) {
		const jaBrushFace &f = p.faces[i];
		idFixedWinding w;
		static int mode = getenv( "JA_CMBRUSH" ) ? atoi( getenv( "JA_CMBRUSH" ) ) : 0;
		if ( !( mode & 16 ) ) {
			JA_BaseForPlane( w, f.plane.Normal(), f.plane.Dist(), 262144.0f );
			for ( int j = 0; j < p.faces.Num() && w.GetNumPoints(); j++ ) {
				if ( j == i ) {
					continue;
				}
				if ( !JA_ClipInPlace( w, -p.faces[j].plane, 0.1f, true ) ) {
					break;
				}
			}
		} else {
			w.BaseForPlane( f.plane );
			for ( int j = 0; j < p.faces.Num() && w.GetNumPoints(); j++ ) {
				if ( j == i ) {
					continue;
				}
				w.ClipInPlace( -p.faces[j].plane, 0.0f );
			}
		}
		idVec3 texX, texY;
		JA_AxisBase( f.plane.Normal(), texX, texY );
		idVec3 v[2];
		for ( int j = 0; j < 2; j++ ) {
			v[j] = texX * f.texMatrix[j][0] + texY * f.texMatrix[j][1];
		}
		jaCMSide &side = ent.sides.Alloc();
		side.material = declManager->FindMaterial( f.material );
		side.contentsAdd = side.contentsRemove = 0;
		for ( int k = 0; k < w.GetNumPoints(); k++ ) {
			const idVec3 local = w[k].ToVec3();
			idVec5 pt;
			pt.ToVec3() = xf.Apply( local );
			idVec3 wv[2] = { v[0], v[1] };
			if ( p.transform.hasRotation ) {
				wv[0] = v[0] * p.transform.axis;
				wv[1] = v[1] * p.transform.axis;
			}
			pt.s = wv[0] * pt.ToVec3() + f.texMatrix[0][2];
			pt.t = wv[1] * pt.ToVec3() + f.texMatrix[1][2];
			side.winding.AddPoint( pt );
			bounds.AddPoint( pt.ToVec3() );
		}
		idPlane facePlane = JA_TransformPlane( f.plane, p.transform );
		for ( int k = 0; k < numParents; k++ ) {
			facePlane = JA_TransformPlane( facePlane, parents[k] );
		}
		if ( side.winding.GetNumPoints() >= 3 ) {
			idFixedWinding fw;
			fw = side.winding;
			idPlane wp;
			JA_GetPlane( fw, wp );
			side.plane = wp.Normal() * facePlane.Normal() < 0.0f ? -wp : wp;
		} else {
			side.plane = facePlane;
		}
	}
	ent.brushFirstSide.Append( first );
	ent.brushEndSide.Append( ent.sides.Num() );
	if ( ent.bounds.IsCleared() ) {
		ent.bounds = bounds;
	} else {
		ent.bounds.AddBounds( bounds );
	}
}

static void JA_CMPatch( const jaPrimitive &p, const jaTransform *parents, int numParents, jaCMEntity &ce ) {
	const jaPatch *src = p.patch;
	if ( !src || !src->verts.Num() ) {
		return;
	}
	idSurface_Patch sp( src->width, src->height );
	sp.SetSize( src->width, src->height );
	for ( int i = 0; i < src->width * src->height; i++ ) {
		sp[i] = src->verts[i];
	}
	if ( src->useExplicitSubdivisions ) {
		sp.SubdivideExplicit( src->explicitSubdivisions[0], src->explicitSubdivisions[1], false );
	} else {
		sp.Subdivide( DEFAULT_CURVE_MAX_ERROR, DEFAULT_CURVE_MAX_ERROR, DEFAULT_CURVE_MAX_LENGTH, false );
	}
	const jaXform xf = JA_StackXform( p, parents, numParents );
	jaCMPatch &cp = ce.patches.Alloc();
	cp.width = sp.GetWidth();
	cp.height = sp.GetHeight();
	cp.material = declManager->FindMaterial( src->material );
	cp.contentsAdd = cp.contentsRemove = 0;
	cp.verts.SetNum( sp.GetNumVertices() );
	for ( int i = 0; i < sp.GetNumVertices(); i++ ) {
		idDrawVert v = sp[i];
		v.xyz = xf.Apply( v.xyz );
		cp.verts[i] = v;
		ce.bounds.AddPoint( v.xyz );
	}
}

static void JA_CMPrimitives( const jaWorldEntity &e, const jaTransform *parents, int numParents, jaCMEntity &ce ) {
	if ( !e.dict.GetBool( "compiler_solid", "1" ) ) {
		return;
	}
	for ( int j = 0; j < e.primitives.Num(); j++ ) {
		const jaPrimitive &p = *e.primitives[j];
		if ( p.patch ) {
			JA_CMPatch( p, parents, numParents, ce );
			continue;
		}
		bool aas = false;
		for ( int k = 0; k < p.faces.Num() && !aas; k++ ) {
			const idMaterial *m = declManager->FindMaterial( p.faces[k].material );
			if ( m ) {
				idList<char> buf;
				buf.SetNum( m->GetTextLength() + 1 );
				m->GetText( buf.Ptr() );
				idStr expanded;
				DeclTemplate_Expand( m->GetName(), buf.Ptr(), expanded );
				if ( expanded.Find( "aassolid", false ) >= 0 ) {
					aas = true;
				}
			}
		}
		if ( aas ) {
			continue;
		}
		JA_CMBrushSides( p, parents, numParents, ce );
	}
}

static void JA_BuildCollisionEntities( const jaWorld &world, const char *terrainModel, const jaEntityCompiler *ents, idList<jaCMEntity *> &cmEnts ) {
	jaCMEntity *worldEnt = new jaCMEntity;
	worldEnt->name = "worldspawn";
	worldEnt->bounds.Clear();
	cmEnts.Append( worldEnt );
	if ( ents ) {
		for ( int i = 0; i < ents->entities.Num(); i++ ) {
			const jaCompiledEntity &ce = *ents->entities[i];
			const jaWorldEntity &e = *ce.source;
			bool merge = atoi( e.dict.GetString( "mergecm", "0" ) ) || atoi( e.dict.GetString( "inlineCollisionModel", "0" ) );
			if ( ce.lodLevel >= 0 && !atoi( e.dict.GetString( "noclipmodel", "0" ) )
				&& ents->lodLevels[ ce.lodLevel ].level->properties.GetInt( "inlinecollisionmodel", "1" ) ) {
				merge = true;
			}
			idStr modelName = e.dict.GetString( "model" );
			idStr ext;
			modelName.ExtractFileExtension( ext );
			if ( merge && ( !ext.Icmp( "lwo" ) || !ext.Icmp( "ase" ) || !ext.Icmp( "obj" ) ) && e.dict.GetBool( "compiler_solid", "1" ) ) {
				jaCMMesh &m = worldEnt->meshes.Alloc();
				m.modelName = modelName;
				idMat3 axis = e.hasTransform ? e.transform.axis : mat3_identity;
				idVec3 origin = e.hasTransform ? e.transform.origin : vec3_origin;
				m.axis = axis * ce.refAxis;
				m.origin = ce.refOrigin + origin * ce.refAxis;
				m.contentsAdd = m.contentsRemove = 0;
			}
			if ( !e.primitives.Num() ) {
				continue;
			}
			jaTransform parents[2];
			int numParents = 0;
			if ( e.hasTransform ) {
				parents[numParents++] = e.transform;
			}
			jaTransform ref;
			ref.origin = ce.refOrigin;
			ref.axis = ce.refAxis;
			ref.hasRotation = !ce.refAxis.Compare( mat3_identity );
			ref.hasTranslation = ce.refOrigin != vec3_origin;
			bool isWorld = ce.eclass && ce.eclass->kind == jaEntityClass::WORLDSPAWN;
			if ( isWorld || merge ) {
				jaTransform chain[2];
				int n = 0;
				if ( !isWorld && e.hasTransform ) {
					chain[n++] = e.transform;
				}
				if ( ref.hasRotation || ref.hasTranslation ) {
					chain[n++] = ref;
				}
				JA_CMPrimitives( e, chain, n, *worldEnt );
				continue;
			}
			jaCMEntity *cent = new jaCMEntity;
			cent->name = ce.out ? ce.out->Get( "name" ) : va( "%s%s", ce.prefix.c_str(), e.object.name.c_str() );
			cent->bounds.Clear();
			for ( int k = 0; k < e.keys.Num(); k++ ) {
				cent->epairs.Set( e.keys[k], e.values[k] );
			}
			JA_CMPrimitives( e, NULL, 0, *cent );
			cmEnts.Append( cent );
		}
	} else {
		for ( int i = 0; i < world.entities.Num(); i++ ) {
			const jaWorldEntity &e = *world.entities[i];
			bool isWorld = !e.classname.Icmp( "worldspawn" );
			if ( isWorld ) {
				JA_CMPrimitives( e, NULL, 0, *worldEnt );
				continue;
			}
			if ( !e.primitives.Num() ) {
				continue;
			}
			jaCMEntity *cent = new jaCMEntity;
			cent->name = e.object.name.c_str();
			cent->epairs.Copy( e.dict );
			cent->bounds.Clear();
			JA_CMPrimitives( e, NULL, 0, *cent );
			cmEnts.Append( cent );
		}
	}
	if ( terrainModel && terrainModel[0] ) {
		jaCMMesh &m = worldEnt->meshes.Alloc();
		m.modelName = terrainModel;
		m.origin.Zero();
		m.axis.Identity();
		m.contentsAdd = m.contentsRemove = 0;
	}
}

static void JA_AddModelTris( uEntity_t &world, const char *modelName, const idMat3 &axis, const idVec3 &origin, void *mergeGroup, const char *owner ) {
	idRenderModel *model = renderModelManager->FindModel( modelName );
	if ( !model || model->IsDefaultModel() ) {
		JA_Warning( "ja: '%s': couldn't load model %s", owner, modelName );
		return;
	}
	for ( int s = 0; s < model->NumSurfaces(); s++ ) {
		const modelSurface_t *surface = model->Surface( s );
		const srfTriangles_t *tri = surface->geometry;
		if ( !tri || !surface->shader || ( !surface->shader->IsDrawn() && !surface->shader->SurfaceCastsShadow() ) ) {
			continue;
		}
		primitive_t *prim = (primitive_t *)Mem_Alloc( sizeof( *prim ) );
		memset( prim, 0, sizeof( *prim ) );
		prim->next = world.primitives;
		world.primitives = prim;
		mapTri_t **tail = &prim->tris;
		for ( int j = 0; j + 2 < tri->numIndexes; j += 3 ) {
			mapTri_t *mt = AllocTri();
			mt->material = surface->shader;
			mt->mergeGroup = mergeGroup ? mergeGroup : ( surface->shader->IsDiscrete() ? (void *)surface : NULL );
			for ( int k = 0; k < 3; k++ ) {
				const idDrawVert &v = tri->verts[ tri->indexes[j + k] ];
				mt->v[k].xyz = v.xyz * axis + origin;
				mt->v[k].normal = v.normal * axis;
				mt->v[k].st = v.st;
			}
			*tail = mt;
			tail = &mt->next;
		}
	}
}

static idList<void *> jaTJunctionTags;
static void *JA_TJunctionKey( const optimizeGroup_t *group ) {
	return jaTJunctionTags.FindIndex( group->mergeGroup ) >= 0 ? group->mergeGroup : NULL;
}

static void JA_AddModelMaterials( const char *modelName, idStrList &used ) {
	if ( !modelName || !modelName[0] ) {
		return;
	}
	idRenderModel *model = renderModelManager->CheckModel( modelName );
	if ( !model ) {
		return;
	}
	for ( int s = 0; s < model->NumSurfaces(); s++ ) {
		if ( model->Surface( s )->shader ) {
			used.AddUnique( model->Surface( s )->shader->GetName() );
		}
	}
}

static void JA_InjectModels( const jaEntityCompiler *ents, idList<void *> &lodTags, idStrList &megaModels ) {
	uEntity_t &world = dmapGlobals.uEntities[0];
	for ( int i = 0; i < ents->entities.Num(); i++ ) {
		const jaCompiledEntity &ce = *ents->entities[i];
		const jaWorldEntity &e = *ce.source;
		void *tag = NULL;
		if ( ce.lodLevel >= 0 ) {
			const jaLodLevel &lod = ents->lodLevels[ ce.lodLevel ];
			if ( lod.hasModel ) {
				tag = (void *)&lod;
				lodTags.AddUnique( tag );
			}
		} else if ( !ce.eclass || ce.eclass->kind != jaEntityClass::STATICMODEL ) {
			continue;
		}
		const char *modelName = e.dict.GetString( "model" );
		idStr ext;
		idStr( modelName ).ExtractFileExtension( ext );
		if ( ext.Icmp( "lwo" ) && ext.Icmp( "ase" ) && ext.Icmp( "obj" ) && ext.Icmp( "ma" ) ) {
			continue;
		}
		const idMat3 axis = ( e.hasTransform ? e.transform.axis : mat3_identity ) * ce.refAxis;
		const idVec3 origin = ce.refOrigin + ( e.hasTransform ? e.transform.origin : vec3_origin ) * ce.refAxis;
		const idRenderModel *model = renderModelManager->FindModel( modelName );
		bool mega = false;
		for ( int s = 0; model && s < model->NumSurfaces() && !mega; s++ ) {
			mega = model->Surface( s )->shader && model->Surface( s )->shader->HasEtqwMegaTextureStage();
		}
		if ( mega && !tag ) {
			if ( !axis.Compare( mat3_identity ) || origin != vec3_origin ) {
				JA_Warning( "ja: '%s%s': transformed megatexture models are not supported, compiled untransformed", ce.prefix.c_str(), e.object.name.c_str() );
			}
			megaModels.AddUnique( modelName );
			continue;
		}
		JA_AddModelTris( world, modelName, axis, origin, tag, va( "%s%s", ce.prefix.c_str(), e.object.name.c_str() ) );
	}
}

bool JA_CompileProcb( const jaWorld &world, const char *mapBase, const char *terrainModel, const jaCompileOptions &options, const jaEntityCompiler *ents ) {
	ResetDmapGlobals();
	dmapGlobals.fullCarve = true;
	dmapGlobals.noLightCarve = true;
	dmapGlobals.multiSidePortals = true;
	dmapGlobals.blockSize[0] = dmapGlobals.blockSize[1] = dmapGlobals.blockSize[2] = 8192;
	for ( int i = 0; i < world.entities.Num(); i++ ) {
		const jaWorldEntity &e = *world.entities[i];
		if ( e.classname.Icmp( "worldspawn" ) ) {
			continue;
		}
		const char *keys[3] = { "_blocksize", "blocksize", "chopsize" };
		for ( int k = 0; k < 3; k++ ) {
			const char *v = e.dict.GetString( keys[k] );
			if ( v[0] ) {
				int b[3];
				int n = sscanf( v, "%d %d %d", &b[0], &b[1], &b[2] );
				if ( n == 1 ) {
					b[1] = b[2] = b[0];
				}
				if ( n == 1 || n == 3 ) {
					for ( int j = 0; j < 3; j++ ) {
						dmapGlobals.blockSize[j] = b[j];
					}
				}
				break;
			}
		}
		break;
	}
	dmapGlobals.shadowOptLevel = SO_NONE;
	dmapGlobals.noFlood = options.noFlood;
	dmapGlobals.noCurves = options.noCurves;
	dmapGlobals.verbose = options.verbose;
	idStr::Copynz( dmapGlobals.mapFileBase, mapBase, sizeof( dmapGlobals.mapFileBase ) );

	{
		idStrList used;
		idList<const jaWorldEntity *> sources;
		if ( ents ) {
			for ( int i = 0; i < ents->entities.Num(); i++ ) {
				sources.AddUnique( ents->entities[i]->source );
			}
		} else {
			for ( int i = 0; i < world.entities.Num(); i++ ) {
				sources.Append( world.entities[i] );
			}
		}
		for ( int i = 0; i < sources.Num(); i++ ) {
			for ( int j = 0; j < sources[i]->primitives.Num(); j++ ) {
				const jaPrimitive &p = *sources[i]->primitives[j];
				for ( int k = 0; k < p.faces.Num(); k++ ) {
					used.AddUnique( p.faces[k].material );
				}
				if ( p.patch ) {
					used.AddUnique( p.patch->material );
				}
			}
			JA_AddModelMaterials( sources[i]->dict.GetString( "model" ), used );
		}
		JA_AddModelMaterials( terrainModel, used );
		JA_DefineSDKMaterials( used );
	}
	idList<jaProcbSlot> slots;
	if ( !LoadDMapFromMapFile( JA_BuildMapFile( world, ents, slots ), false ) ) {
		return false;
	}
	idList<void *> lodTags;
	idStrList megaModels;
	if ( ents ) {
		JA_InjectModels( ents, lodTags, megaModels );
	}
	jaTJunctionTags = lodTags;
	dmapGlobals.tjunctionKey = lodTags.Num() ? JA_TJunctionKey : NULL;
	bool ok = ProcessModels();
	if ( !ok ) {
		JA_Warning( "ja: %s leaked, no geometry written: %s.lin has the path from the entity to the void (or compile with -noFlood)", mapBase, mapBase );
		FreeDMapFile();
		return false;
	}

	uEntity_t &worldEnt = dmapGlobals.uEntities[0];

	idList<jaTerrainTri> terrain;
	idBounds megaBounds;
	megaBounds.Clear();
	idList< idList<jaTerrainTri> > megaModelTris;
	megaModelTris.SetNum( megaModels.Num() );
	for ( int i = 0; i < megaModels.Num(); i++ ) {
		JA_GatherTerrain( megaModels[i], worldEnt, megaModelTris[i], megaBounds );
	}
	if ( terrainModel && terrainModel[0] ) {
		JA_GatherTerrain( terrainModel, worldEnt, terrain, megaBounds );
		JA_Printf( "MegaTexture Bounds: %g %g %g to %g %g %g\n", megaBounds[0].x, megaBounds[0].y, megaBounds[0].z,
			megaBounds[1].x, megaBounds[1].y, megaBounds[1].z );
	}

	jaProcbCompiler pc;
	pc.lodTags = lodTags;

	if ( worldEnt.numAreas > 1 ) {
		pc.WritePortals( worldEnt );
		pc.WriteNodes( worldEnt.tree->headnode );
	}

	idList<bool> outsideArea;
	outsideArea.SetNum( Max( 1, worldEnt.numAreas ) );
	for ( int a = 0; a < outsideArea.Num(); a++ ) {
		outsideArea[a] = worldEnt.numAreas <= 1;
	}
	for ( int i = 0; i < numInterAreaPortals; i++ ) {
		const interAreaPortal_t &iap = interAreaPortals[i];
		if ( iap.side && iap.side->material && ( iap.side->material->GetEtqwPortalFlags() & 2 ) ) {
			outsideArea[ iap.area0 ] = true;
			outsideArea[ iap.area1 ] = true;
		}
	}
	idList<idVec3> sunTris;
	sunTris.SetGranularity( 65536 );

	idList<int> noAreas;
	for ( int si = slots.Num() - 1; si >= 0; si-- ) {
		if ( slots[si].lodLevel >= 0 ) {
			idList<jaOutSurface> surfs;
			idList<int> fixedAreas;
			pc.LodSurfaces( (void *)&ents->lodLevels[ slots[si].lodLevel ], surfs, fixedAreas );
			pc.WriteModel( va( "_lodentity_%d", ents->lodLevels[ slots[si].lodLevel ].modelIndex ), surfs, fixedAreas );
			for ( int s = 0; s < surfs.Num(); s++ ) {
				R_FreeStaticTriSurf( surfs[s].tri );
			}
			continue;
		}
		const int i = slots[si].entity;
		uEntity_t &e = dmapGlobals.uEntities[i];
		if ( !e.primitives ) {
			continue;
		}
		if ( i != 0 && e.numAreas > 1 ) {
			e.numAreas = 1;
		}
		for ( int a = 0; a < e.numAreas; a++ ) {
			idList<jaOutSurface> surfs;
			pc.AreaSurfaces( i, a, surfs );
			idStr name;
			if ( i == 0 ) {
				idList<jaOutSurface> ordered;
				for ( int k = 0; k < surfs.Num(); k++ ) {
					if ( surfs[k].material->GetEtqwPortalFlags() ) {
						ordered.Append( surfs[k] );
					}
				}
				for ( int m = 0; m < megaModelTris.Num(); m++ ) {
					JA_TerrainSurfaces( megaModelTris[m], a, ordered );
				}
				for ( int k = 0; k < surfs.Num(); k++ ) {
					if ( !surfs[k].material->GetEtqwPortalFlags() ) {
						ordered.Append( surfs[k] );
					}
				}
				surfs = ordered;
				JA_TerrainSurfaces( terrain, a, surfs );
				name = va( "_area%d", a );
			} else {
				name = e.mapEntity->epairs.GetString( "name" );
			}
			pc.WriteModel( name, surfs, noAreas );
			for ( int s = 0; s < surfs.Num(); s++ ) {
				const srfTriangles_t *tri = surfs[s].tri;
				if ( i == 0 && a < outsideArea.Num() && outsideArea[a] && surfs[s].material->IsDrawn() ) {
					for ( int j = 0; j < tri->numIndexes; j++ ) {
						sunTris.Append( tri->verts[ tri->indexes[j] ].xyz );
					}
				}
				R_FreeStaticTriSurf( surfs[s].tri );
			}
		}
	}

	if ( ents ) {
		int entityNum = 0;
		for ( int i = 0; i < ents->outputs.Num(); i++ ) {
			const jaEntDict *d = ents->outputs[i];
			if ( d->skip ) {
				continue;
			}
			if ( !idStr::Icmp( d->Get( "classname" ), "atmosphere" ) ) {
				idVec3 sunDir;
				if ( JA_AtmosphereSunDir( d->Get( "atmospheredecl" ), sunDir ) ) {
					JA_WriteAtmosLightProjection( pc.out, entityNum, sunDir, sunTris );
				} else {
					JA_Warning( "ja: atmosphere '%s' not found", d->Get( "atmospheredecl" ) );
				}
			}
			entityNum++;
		}
	}

	if ( terrain.Num() ) {
		JA_WriteMegaTextureInfo( pc.out, terrainModel, megaBounds );
	}

	jaProcbWriter file;
	file.String( "mapProcFile010" );
	file.String( "materials" );
	file.Int( pc.materials.Num() );
	for ( int i = 0; i < pc.materials.Num(); i++ ) {
		file.String( pc.materials[i] );
	}
	file.Raw( pc.out.data.Ptr(), pc.out.data.Num() );

	idStr path = va( "%s.procb", mapBase );
	JA_Printf( "writing %s\n", path.c_str() );
	ok = fileSystem->WriteFile( path, file.data.Ptr(), file.data.Num() ) >= 0;
	if ( !ok ) {
		JA_Warning( "ja: couldn't write %s", path.c_str() );
	}

	if ( !options.noCM ) {
		idList<jaCMEntity *> cmEnts;
		JA_BuildCollisionEntities( world, terrainModel, ents, cmEnts );
		idList<jaCMProcNode> procNodes;
		if ( worldEnt.tree ) {
			JA_CollectProcNodes( worldEnt.tree->headnode, procNodes );
		}
		JA_CompileCollision( mapBase, cmEnts, procNodes );
		cmEnts.DeleteContents( true );
	}

	FreeDMapFile();
	return ok;
}
