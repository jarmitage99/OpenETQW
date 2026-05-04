#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aasdebug.h"
#include "tools/ja/ja_aaslog.h"

static void JA_AASFixedF( char *out, int size, double v ) {
	char buf[128];
	idStr::snPrintf( buf, sizeof( buf ), "%.30f", v );
	const char *dot = strchr( buf, '.' );
	bool neg = buf[0] == '-';
	const char *start = neg ? buf + 1 : buf;
	idStr digits;
	digits.Append( start, dot - start );
	digits.Append( dot + 1, 6 );
	if ( dot[7] >= '5' ) {
		int k = digits.Length() - 1;
		while ( k >= 0 && digits[k] == '9' ) {
			digits[k] = '0';
			k--;
		}
		if ( k < 0 ) {
			digits.Insert( '1', 0 );
		} else {
			digits[k] = digits[k] + 1;
		}
	}
	int intLen = digits.Length() - 6;
	idStr::snPrintf( out, size, "%s%.*s.%s", neg ? "-" : "", intLen, digits.c_str(), digits.c_str() + intLen );
}

static void JA_AASPut( idFile *f, const char *fmt, ... ) {
	char text[512];
	va_list argptr;
	va_start( argptr, fmt );
	int len = idStr::vsnPrintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );
	f->Write( text, len );
}

bool JA_AASWriteDebugModel( const char *dir, const char *name, const char *material, const jaAASSurface &surf ) {
	idStr rel = dir;
	if ( rel.Icmpn( "generated/aas2/", 15 ) == 0 ) {
		rel = rel.c_str() + 15;
	}
	idStr path = va( "models/aas2/%s/%s.model", rel.c_str(), name );
	JA_AASLog( "writing '%s'...\n", path.c_str() );
	idFile *f = fileSystem->OpenFileWrite( path );
	if ( !f ) {
		JA_AASLog( "Couldn't open '%s'\n", path.c_str() );
		return false;
	}
	JA_AASPut( f, "%i\n", 1 );
	JA_AASPut( f, "{\n\"%s\" %i %i\n", material, surf.verts.Num(), surf.indexes.Num() );
	for ( int i = 0; i < surf.verts.Num(); i++ ) {
		const jaAASSurfVert &v = surf.verts[i];
		float color = (float)( ( ( v.flags >> 16 ) & 0xff ) / 255.0 );
		char x[64], y[64], z[64], s[64], t[64];
		JA_AASFixedF( x, sizeof( x ), v.xyz[0] );
		JA_AASFixedF( y, sizeof( y ), v.xyz[1] );
		JA_AASFixedF( z, sizeof( z ), v.xyz[2] );
		JA_AASFixedF( s, sizeof( s ), 0.0 );
		JA_AASFixedF( t, sizeof( t ), color );
		JA_AASPut( f, "( %s %s %s %s %s 0 0 0 ) ", x, y, z, s, t );
		if ( i % 3 == 2 ) {
			JA_AASPut( f, "\n" );
		}
	}
	JA_AASPut( f, "\n" );
	for ( int i = 0; i < surf.indexes.Num(); i++ ) {
		JA_AASPut( f, "%i ", surf.indexes[i] );
		if ( i % 20 == 19 ) {
			JA_AASPut( f, "\n" );
		}
	}
	JA_AASPut( f, "}\n" );
	fileSystem->CloseFile( f );
	return true;
}

static bool JA_AASWriteDebugSurface( const char *dir, const char *name, jaAASSurface &surf ) {
	idFile *f = fileSystem->OpenFileWrite( va( "%s/%s.bspsurf", dir, name ) );
	if ( !f ) {
		return false;
	}
	surf.Write( f );
	fileSystem->CloseFile( f );
	if ( !surf.boundsValid ) {
		surf.CalcBounds();
	}
	return JA_AASWriteDebugModel( dir, name, "textures/common/colorrange", surf );
}

static void JA_AASDebugTrisFlag( const char *dir, const char *name, const jaAASSurface &src, int flag ) {
	jaAASSurface surf;
	for ( int i = 0; i < src.triInfo.Num(); i++ ) {
		if ( ( src.triInfo[i].flags & flag ) == 0 ) {
			continue;
		}
		int v[3];
		for ( int k = 0; k < 3; k++ ) {
			v[k] = surf.AddVertex( src.verts[src.indexes[i * 3 + k]].xyz );
			surf.verts[v[k]].flags |= 0x800000;
		}
		surf.AddTriangle( v[0], v[1], v[2] );
	}
	JA_AASWriteDebugSurface( dir, name, surf );
}

void JA_AASDebugTris( const char *dir, const jaAASSurface &cspace ) {
	JA_AASLog( "[Writing Debug Models]\n" );
	JA_AASDebugTrisFlag( dir, "debug_tris_water", cspace, 0x100 );
	JA_AASDebugTrisFlag( dir, "debug_tris_clusterportal", cspace, 0x40 );
	JA_AASDebugTrisFlag( dir, "debug_tris_obstacle", cspace, 0x80 );
}

static void JA_AASDebugCollect( jaAASBSPNode *node, idList<jaAASBSPNode *> &list ) {
	while ( 1 ) {
		list.Append( node );
		jaAASBSPNode *c0 = node->children[0];
		if ( c0 != NULL && c0->parent == node ) {
			JA_AASDebugCollect( c0, list );
		}
		jaAASBSPNode *c1 = node->children[1];
		if ( c1 == NULL || c1->parent != node ) {
			return;
		}
		node = c1;
	}
}

static void JA_AASDebugAreasCS( const char *dir, const idList<jaAASBSPNode *> &nodes ) {
	jaAASSurface surf;
	for ( int n = 0; n < nodes.Num(); n++ ) {
		const jaAASBSPNode *node = nodes[n];
		const jaAASSurface *src = node->surface;
		if ( src == NULL ) {
			continue;
		}
		idList<int> remap;
		JA_AASListSetNum( remap, src->verts.Num() );
		for ( int i = 0; i < src->verts.Num(); i++ ) {
			remap[i] = surf.AddVertex( src->verts[i].xyz );
			surf.verts[remap[i]].flags |= ( node->floorColor & 0xff ) << 16;
		}
		for ( int i = 0; i < src->indexes.Num(); i += 3 ) {
			surf.AddTriangle( remap[src->indexes[i]], remap[src->indexes[i + 1]], remap[src->indexes[i + 2]] );
		}
	}
	JA_AASWriteDebugSurface( dir, "debug_areas_cs", surf );
}

static void JA_AASDebugFan( jaAASSurface &surf, const idList<idVec3> &points, int color ) {
	int n = points.Num();
	idList<int> v;
	JA_AASListSetNum( v, n + 1 );
	float sum[3] = { 0.0f, 0.0f, 0.0f };
	for ( int i = 0; i < n; i++ ) {
		sum[0] = sum[0] + points[i][0];
		sum[1] = points[i][1] + sum[1];
		sum[2] = points[i][2] + sum[2];
		v[i] = surf.AddVertex( points[i].ToFloatPtr() );
		surf.verts[v[i]].flags |= ( color & 0xff ) << 16;
	}
	float inv = 1.0f / (float)n;
	float center[3] = { inv * sum[0], sum[1] * inv, inv * sum[2] };
	v[n] = surf.AddVertex( center );
	surf.verts[v[n]].flags |= ( color & 0xff ) << 16;
	for ( int i = 0; i < n; i++ ) {
		surf.AddTriangle( v[i], v[( i + 1 ) % n], v[n] );
	}
}

static void JA_AASDebugAreas( const char *dir, const jaAASEdgeBSP &bsp, const idList<jaAASBSPNode *> &nodes ) {
	jaAASSurface surf;
	for ( int n = 0; n < nodes.Num(); n++ ) {
		const jaAASBSPNode *node = nodes[n];
		if ( node->edges.Num() <= 2 ) {
			continue;
		}
		idList<idVec3> points;
		for ( int i = 0; i < node->edges.Num(); i++ ) {
			int e = node->edges[i];
			points.Append( bsp.vertices[bsp.edges[abs( e )].verts[e < 0 ? 1 : 0]] );
		}
		JA_AASDebugFan( surf, points, node->floorColor );
	}
	JA_AASWriteDebugSurface( dir, "debug_areas", surf );
}

static void JA_AASWindingBase( idList<idVec5> &w, const float n[3], float dist, float maxCoord ) {
	float left[2];
	float d = (float)( (long double)n[0] * n[0] + (long double)n[1] * n[1] );
	if ( d == 0.0f ) {
		left[0] = 1.0f;
		left[1] = 0.0f;
	} else {
		float len = (float)sqrtl( d );
		float inv = (float)( 1.0L / len );
		left[0] = (float)( -n[1] * (long double)inv );
		left[1] = (float)( inv * (long double)n[0] );
	}
	float c[3];
	c[0] = (float)( (long double)left[1] * n[2] - (long double)n[1] * 0.0f );
	c[1] = (float)( (long double)n[0] * 0.0f - (long double)left[0] * n[2] );
	c[2] = (float)( (long double)n[1] * left[0] - (long double)n[0] * left[1] );
	float up[3] = { maxCoord * left[0], maxCoord * left[1], maxCoord * 0.0f };
	float down[3] = { c[0] * maxCoord, c[1] * maxCoord, maxCoord * c[2] };
	float org[3] = { n[0] * dist, n[1] * dist, dist * n[2] };
	float om[3], op[3];
	for ( int i = 0; i < 3; i++ ) {
		om[i] = org[i] - down[i];
		op[i] = org[i] + down[i];
	}
	w.SetNum( 4 );
	for ( int i = 0; i < 3; i++ ) {
		w[0][i] = om[i] + up[i];
		w[1][i] = op[i] + up[i];
		w[2][i] = op[i] - up[i];
		w[3][i] = om[i] - up[i];
	}
	for ( int k = 0; k < 4; k++ ) {
		w[k][3] = 0.0f;
		w[k][4] = 0.0f;
	}
}

static bool JA_AASWindingClip( idList<idVec5> &w, const float plane[4], float epsilon ) {
	int n = w.Num();
	idList<double> dists;
	idList<int> sides;
	JA_AASListSetNum( dists, n + 1 );
	JA_AASListSetNum( sides, n + 1 );
	int counts[3] = { 0, 0, 0 };
	float negEps = -epsilon;
	for ( int i = 0; i < n; i++ ) {
		float d = (float)( ( ( (long double)w[i][0] * plane[0] + (long double)w[i][1] * plane[1] ) + (long double)w[i][2] * plane[2] ) + plane[3] );
		dists[i] = d;
		float t1 = negEps - d;
		float t2 = epsilon - d;
		int back = !( *(const unsigned int *)&t1 >> 31 );
		int notFront = !( *(const unsigned int *)&t2 >> 31 );
		sides[i] = ( ( notFront ^ back ) << 1 ) | back;
		counts[sides[i]]++;
	}
	sides[n] = sides[0];
	dists[n] = dists[0];
	if ( counts[0] == 0 ) {
		w.SetNum( 0 );
		return false;
	}
	if ( counts[1] == 0 ) {
		return true;
	}
	idList<idVec5> out;
	for ( int i = 0; i < n; i++ ) {
		const idVec5 &p1 = w[i];
		if ( sides[i] == 2 ) {
			out.Append( p1 );
			continue;
		}
		if ( sides[i] == 0 ) {
			out.Append( p1 );
		}
		if ( sides[i + 1] == 2 || sides[i + 1] == sides[i] ) {
			continue;
		}
		const idVec5 &p2 = w[( i + 1 ) % n];
		const idVec5 &from = sides[i] == 0 ? p1 : p2;
		const idVec5 &to = sides[i] == 0 ? p2 : p1;
		long double dFrom = sides[i] == 0 ? dists[i] : dists[i + 1];
		long double dTo = sides[i] == 0 ? dists[i + 1] : dists[i];
		long double dot = dFrom / ( dFrom - dTo );
		idVec5 mid;
		for ( int j = 0; j < 3; j++ ) {
			if ( plane[j] == 1.0f ) {
				mid[j] = -plane[3];
			} else if ( plane[j] == -1.0f ) {
				mid[j] = plane[3];
			} else {
				mid[j] = (float)( ( (long double)to[j] - from[j] ) * dot + from[j] );
			}
		}
		for ( int j = 3; j < 5; j++ ) {
			mid[j] = (float)( ( (long double)to[j] - from[j] ) * dot + from[j] );
		}
		out.Append( mid );
	}
	w = out;
	return true;
}

static bool JA_AASDebugWinding( idList<idVec5> &w, const float plane[4], const idList<const jaAASBSPNode *> &path ) {
	float n[3] = { plane[0], plane[1], plane[2] };
	JA_AASWindingBase( w, n, -plane[3], 262144.0f );
	for ( int i = 0; i < path.Num(); i++ ) {
		const jaAASBSPNode *p = path[i];
		if ( p->type != 0 ) {
			break;
		}
		const jaAASBSPNode *next = i + 1 < path.Num() ? path[i + 1] : NULL;
		float clip[4];
		for ( int k = 0; k < 4; k++ ) {
			clip[k] = p->children[0] == next ? (float)p->plane[k] : -(float)p->plane[k];
		}
		JA_AASWindingClip( w, clip, 0.0f );
	}
	return w.Num() != 0;
}

static void JA_AASDebugPolygon( jaAASSurface &surf, const idList<idVec5> &w, int color ) {
	idList<int> v;
	JA_AASListSetNum( v, w.Num() );
	for ( int i = 0; i < w.Num(); i++ ) {
		v[i] = surf.AddVertex( w[i].ToFloatPtr() );
		surf.verts[v[i]].flags |= color << 16;
	}
	for ( int i = 1; i + 1 < w.Num(); i++ ) {
		surf.AddTriangle( v[0], v[i], v[( i + 1 ) % w.Num()] );
	}
}

static void JA_AASDebugFloorPlanes( jaAASSurface &surf, const jaAASBSPNode *node, const jaAASBSPNode *planeNode, idList<const jaAASBSPNode *> &path ) {
	path.Append( node );
	if ( node->type == 2 ) {
		float plane[4];
		for ( int k = 0; k < 4; k++ ) {
			plane[k] = (float)planeNode->plane[k];
		}
		idList<idVec5> w;
		if ( JA_AASDebugWinding( w, plane, path ) ) {
			JA_AASDebugPolygon( surf, w, node->floorColor & 0xff );
		}
	}
	const jaAASBSPNode *c0 = node->children[0];
	if ( c0 != NULL && c0->parent == node ) {
		JA_AASDebugFloorPlanes( surf, c0, node, path );
	}
	const jaAASBSPNode *c1 = node->children[1];
	if ( c1 != NULL && c1->parent == node ) {
		JA_AASDebugFloorPlanes( surf, c1, planeNode, path );
	}
	path.SetNum( path.Num() - 1 );
}

static void JA_AASDebugHeightmap( jaAASSurface &surf, const jaAASBSPNode *node, idList<const jaAASBSPNode *> &path, unsigned int &seed ) {
	path.Append( node );
	if ( node->height != 1e30f ) {
		float plane[4] = { 0.0f, 0.0f, 1.0f, -node->height };
		idList<idVec5> w;
		if ( JA_AASDebugWinding( w, plane, path ) ) {
			seed = seed * 0x10dcd + 1;
			JA_AASDebugPolygon( surf, w, (int)( seed & 0x7fff ) % 0xff );
		}
	}
	const jaAASBSPNode *c0 = node->children[0];
	if ( c0 != NULL && c0->parent == node ) {
		JA_AASDebugHeightmap( surf, c0, path, seed );
	}
	const jaAASBSPNode *c1 = node->children[1];
	if ( c1 != NULL && c1->parent == node ) {
		JA_AASDebugHeightmap( surf, c1, path, seed );
	}
	path.SetNum( path.Num() - 1 );
}

static void JA_AASDebugBox( jaAASSurface &surf, const float c[3], const float a[3], const float b[3], const float e[3], int color ) {
	static const int signs[8][3] = { { -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 }, { -1, -1, 1 }, { 1, -1, 1 }, { 1, 1, 1 }, { -1, 1, 1 } };
	static const int tris[36] = { 2, 3, 0, 1, 2, 0, 5, 1, 0, 4, 5, 0, 7, 4, 0, 3, 7, 0, 1, 5, 6, 2, 1, 6, 3, 2, 6, 7, 3, 6, 4, 7, 6, 5, 4, 6 };
	int base = surf.verts.Num();
	for ( int i = 0; i < 8; i++ ) {
		jaAASSurfVert v;
		for ( int k = 0; k < 3; k++ ) {
			float x = signs[i][0] > 0 ? c[k] + a[k] : c[k] - a[k];
			x = signs[i][1] > 0 ? x + b[k] : x - b[k];
			v.xyz[k] = signs[i][2] > 0 ? x + e[k] : x - e[k];
		}
		v.flags = 1 | ( ( color & 0xff ) << 16 );
		surf.verts.Append( v );
		surf.vertexEdges.Append( 0 );
	}
	int first = surf.indexes.Num();
	for ( int i = 0; i < 36; i++ ) {
		surf.indexes.Append( base + tris[i] );
	}
	int firstEdge = surf.edges.Num();
	JA_AASListSetNum( surf.edgeIndexes, surf.indexes.Num() );
	JA_AASListSetNum( surf.vertexEdgeChain, surf.edges.Num() + 37 );
	surf.AddTriangleEdges( first, 36 );
	for ( int i = firstEdge; i < surf.edges.Num(); i++ ) {
		jaAASSurfEdge &edge = surf.edges[i];
		if ( ( edge.tris[0] - first ) / 6 == ( edge.tris[1] - first ) / 6 ) {
			edge.flags |= 0x800;
		}
	}
}

static void JA_AASDebugEdgeBox( jaAASSurface &surf, const float *p1, const float *p2, float size, int color ) {
	float sum[3] = { p1[0] + p2[0], p1[1] + p2[1], p1[2] + p2[2] };
	float center[3] = { sum[0] * 0.5f, sum[1] * 0.5f, sum[2] * 0.5f };
	float dir[3] = { p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2] };
	float dot = (float)( ( (long double)dir[0] * dir[0] + (long double)dir[1] * dir[1] ) + (long double)dir[2] * dir[2] );
	float len = (float)sqrtl( dot );
	if ( len >= 1.1920929e-07f ) {
		float inv = (float)( 1.0L / len );
		for ( int k = 0; k < 3; k++ ) {
			dir[k] = (float)( dir[k] * (long double)inv );
		}
	} else {
		len = 0.0f;
	}
	float left[2];
	float d2 = (float)( (long double)dir[0] * dir[0] + (long double)dir[1] * dir[1] );
	if ( d2 == 0.0f ) {
		left[0] = 1.0f;
		left[1] = 0.0f;
	} else {
		float s = (float)sqrtl( d2 );
		float inv = (float)( 1.0L / s );
		left[0] = (float)( -dir[1] * (long double)inv );
		left[1] = (float)( dir[0] * (long double)inv );
	}
	float cross[3];
	cross[0] = (float)( (long double)left[1] * dir[2] - (long double)dir[1] * 0.0f );
	cross[1] = (float)( (long double)dir[0] * 0.0f - (long double)dir[2] * left[0] );
	cross[2] = (float)( (long double)dir[1] * left[0] - (long double)left[1] * dir[0] );
	float half[3];
	for ( int k = 0; k < 3; k++ ) {
		half[k] = ( dir[k] * len ) * 0.5f;
	}
	float a[3] = { left[0] * size, left[1] * size, 0.0f * size };
	float b[3] = { cross[0] * size, cross[1] * size, cross[2] * size };
	JA_AASDebugBox( surf, center, a, b, half, color );
}

static int JA_AASDebugEdgeColor( int flags ) {
	if ( flags & 0x400 ) {
		return 0x20;
	}
	if ( flags & 0x50 ) {
		return 0x40;
	}
	if ( flags & 0xa0 ) {
		return 0x80;
	}
	return 0;
}

static void JA_AASDebugEdges( const char *dir, const idList<jaAASBSPNode *> &nodes, int mask ) {
	jaAASSurface surf;
	for ( int n = 0; n < nodes.Num(); n++ ) {
		const jaAASSurface *src = nodes[n]->surface;
		if ( src == NULL ) {
			continue;
		}
		for ( int i = 0; i < src->edges.Num(); i++ ) {
			const jaAASSurfEdge &edge = src->edges[i];
			int color = JA_AASDebugEdgeColor( edge.flags );
			if ( ( edge.flags & mask ) == 0 || color == 0 ) {
				continue;
			}
			bool rev = edge.tris[0] == -1 && i != 0;
			const float *p1 = src->verts[edge.verts[rev ? 1 : 0]].xyz;
			const float *p2 = src->verts[edge.verts[rev ? 0 : 1]].xyz;
			JA_AASDebugEdgeBox( surf, p1, p2, 0.5f, color );
		}
	}
	JA_AASWriteDebugSurface( dir, "debug_edges", surf );
}

static void JA_AASDebugCorners( const char *dir, const jaAASEdgeBSP &bsp, const idList<jaAASBSPNode *> &nodes, int mask ) {
	jaAASSurface surf;
	for ( int n = 0; n < nodes.Num(); n++ ) {
		const jaAASBSPNode *node = nodes[n];
		if ( node->surface == NULL ) {
			continue;
		}
		for ( int i = 0; i < node->edges.Num(); i++ ) {
			const jaAASBSPEdge &edge = bsp.edges[abs( node->edges[i] )];
			int color = JA_AASDebugEdgeColor( edge.flags );
			if ( ( edge.flags & mask ) == 0 || color == 0 ) {
				continue;
			}
			JA_AASDebugEdgeBox( surf, bsp.vertices[edge.verts[0]].ToFloatPtr(), bsp.vertices[edge.verts[1]].ToFloatPtr(), 0.5f, color );
		}
	}
	JA_AASWriteDebugSurface( dir, "debug_corners", surf );
}

void JA_AASDebugBSP( const char *dir, const jaAASEdgeBSP &bsp ) {
	JA_AASLog( "[Writing Debug Models]\n" );
	idList<jaAASBSPNode *> nodes;
	JA_AASDebugCollect( bsp.root, nodes );
	JA_AASDebugAreasCS( dir, nodes );
	JA_AASDebugAreas( dir, bsp, nodes );
	jaAASSurface floors;
	idList<const jaAASBSPNode *> path;
	JA_AASDebugFloorPlanes( floors, bsp.root, NULL, path );
	JA_AASWriteDebugSurface( dir, "debug_floorplanes", floors );
	jaAASSurface heights;
	unsigned int seed = 0;
	JA_AASDebugHeightmap( heights, bsp.root, path, seed );
	JA_AASWriteDebugSurface( dir, "debug_heightmap", heights );
	JA_AASDebugEdges( dir, nodes, 0x30 );
	JA_AASDebugCorners( dir, bsp, nodes, 0xc0 );
}

static void JA_AASDebugAreaFan( jaAASSurface &surf, const jaAASStore &file, int areaNum, int color ) {
	const jaAASFileArea &area = file.areas[areaNum];
	idList<idVec3> points;
	for ( int k = 0; k < area.numEdges; k++ ) {
		int e = file.edgeIndex[area.firstEdge + k];
		points.Append( file.vertices[file.edges[abs( e )].verts[e < 0 ? 1 : 0]] );
	}
	JA_AASDebugFan( surf, points, color );
}

void JA_AASDebugClusters( const char *dir, const jaAASStore &file, int leakArea, const idList<idVec3> &leakPath ) {
	JA_AASLog( "[Writing Debug Models]\n" );
	jaAASSurface clusters;
	for ( int i = 0; i < file.areas.Num(); i++ ) {
		const jaAASFileArea &area = file.areas[i];
		if ( area.numEdges == 0 ) {
			continue;
		}
		JA_AASDebugAreaFan( clusters, file, i, area.cluster < 0 ? 0x20 : ( area.cluster * 0x45 ) % 0xdf + 0x20 );
	}
	JA_AASWriteDebugSurface( dir, "debug_cluster", clusters );
	jaAASSurface leaks;
	if ( leakArea != 0 ) {
		JA_AASDebugAreaFan( leaks, file, leakArea, 0x80 );
		for ( int i = 0; i < leakPath.Num() - 1; i++ ) {
			float p1[3] = { leakPath[i][0] + 0.0f, leakPath[i][1] + 0.0f, leakPath[i][2] + 8.0f };
			float p2[3] = { leakPath[i + 1][0] + 0.0f, leakPath[i + 1][1] + 0.0f, leakPath[i + 1][2] + 8.0f };
			JA_AASDebugEdgeBox( leaks, p1, p2, 0.2f, 0x40 );
		}
	}
	JA_AASWriteDebugSurface( dir, "debug_leaks", leaks );
}
