#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aassurf.h"
#include "tools/ja/ja_aasareas.h"
#include "tools/ja/ja_aaslog.h"
#include <math.h>

int jaAASStore::FindPlane( const float plane[4], float normalEps, float distEps ) {
	int base = (int)( idMath::Fabs( -plane[3] ) * 0.125f );
	if ( planeHeads.Num() != 0 ) {
		for ( int k = -1; k < 2; k++ ) {
			for ( int i = planeHeads[( base + k ) & 0x3ff]; i != -1; i = planeChain[i] ) {
				const idVec4 &p = planes[i];
				if ( idMath::Fabs( p[3] - plane[3] ) <= distEps && idMath::Fabs( p[0] - plane[0] ) <= normalEps &&
						idMath::Fabs( p[1] - plane[1] ) <= normalEps && idMath::Fabs( p[2] - plane[2] ) <= normalEps ) {
					return i;
				}
			}
		}
	}
	if ( planes.Num() > 0xfffe ) {
		common->Error( "more than %d planes", 0xffff );
	}
	planes.Append( idVec4( plane[0], plane[1], plane[2], plane[3] ) );
	int n = planes.Num() - 1;
	if ( planeHeads.Num() == 0 ) {
		JA_AASListSetNum( planeHeads, 1024 );
		memset( planeHeads.Ptr(), 0xff, 1024 * sizeof( int ) );
	}
	if ( planeChain.Num() <= n ) {
		JA_AASListGrow( planeChain, n + 1 );
	}
	planeChain[n] = planeHeads[base & 0x3ff];
	planeHeads[base & 0x3ff] = n;
	return n;
}

static int JA_AASFileEdgeFlags( int f ) {
	int r = 0;
	if ( f & 0x10 ) {
		r |= 1;
	}
	if ( f & 0x20 ) {
		r |= 2;
	}
	if ( f & 0x40 ) {
		r |= 4;
	}
	if ( f & 0x80 ) {
		r |= 8;
	}
	if ( f & 0x100 ) {
		r |= 0x10;
	}
	if ( f & 0x200 ) {
		r |= 0x20;
	}
	if ( f & 0x400 ) {
		r |= 0x100;
	}
	return r;
}

int jaAASStore::FindEdge( int v0, int v1, int bspFlags ) {
	if ( v0 == v1 ) {
		return 0;
	}
	int key = ( v0 + v1 ) & ( edgeHeads.Num() != 0 ? 0x3fff : 0x3ff );
	if ( edgeHeads.Num() != 0 ) {
		for ( int i = edgeHeads[key]; i != -1; i = edgeChain[i] ) {
			jaAASFileEdge &e = edges[i];
			if ( e.verts[0] == v1 && e.verts[1] == v0 ) {
				e.flags |= JA_AASFileEdgeFlags( bspFlags );
				return -i;
			}
			if ( e.verts[0] == v0 && e.verts[1] == v1 ) {
				e.flags |= JA_AASFileEdgeFlags( bspFlags );
				return i;
			}
		}
	}
	int n = edges.Num();
	if ( edgeHeads.Num() == 0 ) {
		JA_AASListSetNum( edgeHeads, 0x4000 );
		memset( edgeHeads.Ptr(), 0xff, 0x4000 * sizeof( int ) );
	}
	if ( edgeChain.Num() <= n ) {
		JA_AASListGrow( edgeChain, n + 1 );
	}
	edgeChain[n] = edgeHeads[key];
	edgeHeads[key] = n;
	const float *p0 = vertices[v0].ToFloatPtr();
	const float *p1 = vertices[v1].ToFloatPtr();
	float d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
	float t = (float)( ( (long double)d[1] * up[1] + (long double)d[0] * up[0] ) + (long double)d[2] * up[2] );
	float q[3];
	for ( int i = 0; i < 3; i++ ) {
		float s = t * up[i];
		q[i] = d[i] - s;
	}
	float sq = (float)( ( (long double)q[0] * q[0] + (long double)q[1] * q[1] ) + (long double)q[2] * q[2] );
	jaAASFileEdge ne;
	ne.verts[0] = v0;
	ne.verts[1] = v1;
	ne.flags = ( sq < 1.0f ? 0x40 : 0 ) | JA_AASFileEdgeFlags( bspFlags );
	edges.Append( ne );
	return n;
}

bool jaAASStore::StoreArea( jaAASEdgeBSP &bsp, jaAASBSPNode *node, int *out ) {
	if ( node->areaNum != 0 ) {
		*out = -node->areaNum;
		return true;
	}
	if ( node->edges.Num() == 0 ) {
		return false;
	}
	idList<int> list;
	for ( int i = 0; i < node->edges.Num(); i++ ) {
		if ( list.Num() > 0x7ff ) {
			common->Error( "MAX_AREA_EDGES" );
		}
		int e = node->edges[i];
		const jaAASBSPEdge &be = bsp.edges[abs( e )];
		int fe = FindEdge( be.verts[e < 0 ? 1 : 0], be.verts[e < 0 ? 0 : 1], be.flags );
		if ( fe != 0 ) {
			list.Append( fe );
		}
	}
	if ( list.Num() <= 2 ) {
		return false;
	}
	jaAASFileArea a;
	memset( &a, 0, sizeof( a ) );
	a.numEdges = list.Num();
	a.firstEdge = edgeIndex.Num();
	for ( int i = 0; i < list.Num(); i++ ) {
		edgeIndex.Append( list[i] );
	}
	int f = node->flags;
	unsigned short af = 2;
	if ( f & 8 ) {
		af = 6;
	}
	if ( f & 0x10 ) {
		af |= 8;
	}
	if ( f & 1 ) {
		af |= 0x200;
	}
	if ( f & 2 ) {
		af |= 0x400;
	}
	if ( f & 4 ) {
		af |= 0x800;
	}
	a.flags = af;
	a.travelFlags = ( af & 0x200 ) ? 0x10 : 8;
	*out = -areas.Num();
	node->areaNum = areas.Num();
	areas.Append( a );
	return true;
}

int jaAASStore::StoreNode( jaAASEdgeBSP &bsp, jaAASBSPNode *node ) {
	if ( node == NULL ) {
		return 0;
	}
	int out;
	if ( node->children[0] == NULL && node->children[1] == NULL && StoreArea( bsp, node, &out ) ) {
		return out;
	}
	int flags = ( node->type == 1 ) ? 1 : 0;
	if ( node->height != 1e30f ) {
		int h = (int)node->height + 0x2000;
		if ( h < 0 ) {
			h = 0;
		} else if ( h > 0x3fff ) {
			h = 0x3fff;
		}
		flags |= h * 4 | 2;
	}
	float plane[4];
	for ( int i = 0; i < 4; i++ ) {
		plane[i] = (float)node->plane[i];
	}
	int planeNum = FindPlane( plane, 1e-05f, 0.01f );
	int idx = nodes.Num();
	jaAASFileNode n;
	n.planeNum = (unsigned short)planeNum;
	n.flags = (unsigned short)flags;
	n.children[0] = 0;
	n.children[1] = 0;
	nodes.Append( n );
	if ( node->children[0] != NULL || node->children[1] != NULL || ( flags & 2 ) == 0 ) {
		int c0 = StoreNode( bsp, node->children[0] );
		nodes[idx].children[0] = c0;
		int c1 = StoreNode( bsp, node->children[1] );
		nodes[idx].children[1] = c1;
		if ( c0 == 0 && c1 == 0 ) {
			nodes.SetNum( nodes.Num() - 1, false );
			return 0;
		}
	}
	return idx;
}

void jaAASStore::Store( jaAASEdgeBSP &bsp, const float invGravityDir[3] ) {
	JA_AASLog( "[Storing AAS]\n" );
	memcpy( up, invGravityDir, sizeof( up ) );
	jaAASFileEdge e0;
	memset( &e0, 0, sizeof( e0 ) );
	edges.Append( e0 );
	jaAASFileArea a0;
	memset( &a0, 0, sizeof( a0 ) );
	areas.Append( a0 );
	jaAASFileNode n0;
	memset( &n0, 0, sizeof( n0 ) );
	nodes.Append( n0 );
	for ( int i = 0; i < bsp.vertices.Num(); i++ ) {
		vertices.Append( bsp.vertices[i] );
	}
	StoreNode( bsp, bsp.root );
	JA_AASLog( "%6d areas\n", areas.Num() );
}

void jaAASStore::EdgeBounds( int e, float b[6] ) const {
	const jaAASFileEdge &edge = edges[abs( e )];
	const float *v0 = vertices[edge.verts[0]].ToFloatPtr();
	const float *v1 = vertices[edge.verts[1]].ToFloatPtr();
	for ( int i = 0; i < 3; i++ ) {
		b[i] = v1[i] <= v0[i] ? v1[i] : v0[i];
		b[3 + i] = v1[i] <= v0[i] ? v0[i] : v1[i];
	}
}

void jaAASStore::AreaBounds( int a, float b[6] ) const {
	for ( int i = 0; i < 3; i++ ) {
		b[i] = 1e30f;
		b[3 + i] = -1e30f;
	}
	const jaAASFileArea &area = areas[a];
	for ( int i = 0; i < area.numEdges; i++ ) {
		float eb[6];
		EdgeBounds( edgeIndex[area.firstEdge + i], eb );
		for ( int k = 0; k < 3; k++ ) {
			if ( eb[k] <= b[k] ) {
				b[k] = eb[k];
			}
			if ( b[3 + k] <= eb[3 + k] ) {
				b[3 + k] = eb[3 + k];
			}
		}
	}
}

int jaAASStore::PointAreaNum( const float p[3] ) const {
	int n = 1;
	while ( 1 ) {
		const jaAASFileNode &node = nodes[n];
		const float *pl = planes[node.planeNum].ToFloatPtr();
		float d = (float)( ( ( (long double)pl[1] * p[1] + (long double)pl[0] * p[0] ) + (long double)pl[2] * p[2] ) + pl[3] );
		if ( d > 0.0f ) {
			n = node.children[0];
		} else {
			n = node.children[1];
		}
		if ( n < 0 ) {
			return -n;
		}
		if ( n == 0 ) {
			return 0;
		}
	}
}

void jaAASStore::LinkReach() {
	for ( int i = 0; i < areas.Num(); i++ ) {
		areas[i].reach = 0;
		areas[i].revReach = 0;
	}
	for ( int i = 0; i < reach.Num(); i++ ) {
		jaAASReach &r = reach[i];
		r.next = areas[r.fromAreaNum].reach;
		areas[r.fromAreaNum].reach = i + 1;
		r.revNext = areas[r.toAreaNum].revReach;
		areas[r.toAreaNum].revReach = i + 1;
	}
}

void JA_AASDebugWriteStore( const char *name, const jaAASStore &store ) {
	const char *dir = getenv( "JA_AASDEBUG" );
	if ( dir == NULL ) {
		return;
	}
	idFile *f = fileSystem->OpenExplicitFileWrite( va( "%s/%s.store", dir, name ) );
	if ( f == NULL ) {
		return;
	}
	f->WriteInt( store.planes.Num() );
	f->Write( store.planes.Ptr(), store.planes.Num() * 16 );
	f->WriteInt( store.vertices.Num() );
	f->Write( store.vertices.Ptr(), store.vertices.Num() * 12 );
	f->WriteInt( store.edges.Num() );
	f->Write( store.edges.Ptr(), store.edges.Num() * 12 );
	f->WriteInt( store.edgeIndex.Num() );
	f->Write( store.edgeIndex.Ptr(), store.edgeIndex.Num() * 4 );
	f->WriteInt( store.areas.Num() );
	f->Write( store.areas.Ptr(), store.areas.Num() * 28 );
	f->WriteInt( store.nodes.Num() );
	f->Write( store.nodes.Ptr(), store.nodes.Num() * 12 );
	fileSystem->CloseFile( f );
}
