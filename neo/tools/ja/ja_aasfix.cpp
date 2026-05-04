#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aasfix.h"
#include <math.h>

static inline int JA_AASFixAbs( int x ) {
	return x < 0 ? -x : x;
}

static inline float JA_AASFixPlaneDist( const float n[3], float d, const float p[3] ) {
	return (float)( ( ( (double)n[0] * p[0] + (double)n[1] * p[1] ) + (double)n[2] * p[2] ) + d );
}

static void JA_AASFixDegenerateNormal( float n[3] ) {
	if ( n[0] == 0.0f ) {
		if ( n[1] == 0.0f ) {
			n[2] = n[2] > 0.0f ? 1.0f : -1.0f;
			return;
		}
		if ( n[2] == 0.0f ) {
			n[1] = n[1] > 0.0f ? 1.0f : -1.0f;
			return;
		}
	} else if ( n[1] == 0.0f && n[2] == 0.0f ) {
		n[0] = n[0] > 0.0f ? 1.0f : -1.0f;
		return;
	}
	if ( fabs( n[0] ) == 1.0f ) {
		if ( n[1] != 0.0f || n[2] != 0.0f ) {
			n[1] = 0.0f;
			n[2] = 0.0f;
		}
		return;
	}
	if ( fabs( n[1] ) == 1.0f ) {
		if ( n[0] != 0.0f || n[2] != 0.0f ) {
			n[0] = 0.0f;
			n[2] = 0.0f;
		}
		return;
	}
	if ( fabs( n[2] ) == 1.0f ) {
		if ( n[0] != 0.0f || n[1] != 0.0f ) {
			n[0] = 0.0f;
			n[1] = 0.0f;
		}
	}
}

static bool JA_AASFixPointNearLine( const float *a, const float *b, const float *p, float epsilon ) {
	float d[3], v[3], w[3];
	JA_AASSub3( b, a, d );
	JA_AASSub3( p, a, v );
	float dot = JA_AASDot3( v, d );
	float lenSqr = JA_AASDot3( d, d );
	float t = (float)( (double)dot / lenSqr );
	for ( int i = 0; i < 3; i++ ) {
		float s = d[i] * t;
		w[i] = v[i] - s;
	}
	return (double)JA_AASDot3( w, w ) <= (double)epsilon * epsilon;
}

static void JA_AASFixRawNormal( const float *p0, const float *p1, const float *p2, double n[3] ) {
	float a[3], b[3];
	JA_AASSub3( p2, p0, a );
	JA_AASSub3( p1, p0, b );
	n[0] = (float)( (double)a[2] * b[1] - (double)a[1] * b[2] );
	n[1] = (double)a[0] * b[2] - (double)b[0] * a[2];
	n[2] = (double)b[0] * a[1] - (double)a[0] * b[1];
}

int jaAASFixer::AllocNode( int tri, int next ) {
	int n;
	if ( freeNode != -1 ) {
		n = freeNode;
		freeNode = nodes[n].next;
	} else {
		jaAASFixNode node;
		JA_AASListReserve( nodes, nodes.Num() + 1 );
		n = nodes.Append( node );
	}
	nodes[n].tri = tri;
	nodes[n].next = next;
	return n;
}

void jaAASFixer::Build( jaAASSurface *s ) {
	surf = s;
	indexes = s->indexes;
	if ( s->hasTriInfo ) {
		JA_AASListSetNum( triFlags, s->triInfo.Num() );
		for ( int i = 0; i < s->triInfo.Num(); i++ ) {
			triFlags[i] = s->triInfo[i].flags;
		}
	} else {
		triFlags.SetNum( 0, false );
		JA_AASListSetNum( triFlags, s->indexes.Num() / 3 );
	}
}

void jaAASFixer::AddTris( int first, int num ) {
	for ( int t = 0; t < num; t += 3 ) {
		for ( int k = 0; k < 3; k++ ) {
			int a = indexes[first + t + k];
			int b = indexes[first + t + ( k + 1 ) % 3];
			int v0 = a < b ? a : b;
			int v1 = a < b ? b : a;
			int e = head0[v0];
			while ( e != 0 && edges[e].verts[1] != v1 ) {
				e = next0[e];
			}
			if ( e == 0 ) {
				jaAASFixEdge edge;
				edge.verts[0] = v0;
				edge.verts[1] = v1;
				edge.tris[0] = -1;
				edge.tris[1] = -1;
				edge.numTris = 0;
				JA_AASListReserve( edges, edges.Num() + 1 );
				e = edges.Append( edge );
				next0[e] = head0[v0];
				head0[v0] = e;
				next1[e] = head1[v1];
				head1[v1] = e;
			}
			if ( a == v0 ) {
				edges[e].tris[0] = AllocNode( t, edges[e].tris[0] );
				edges[e].numTris++;
				edgeIndexes[t + k] = e;
			} else {
				edges[e].tris[1] = AllocNode( t, edges[e].tris[1] );
				edges[e].numTris++;
				edgeIndexes[t + k] = -e;
			}
		}
	}
}

void jaAASFixer::AddTri( int a, int b, int c ) {
	int first = indexes.Num();
	JA_AASListReserve( triFlags, triFlags.Num() + 1 );
	triFlags.Append( 0 );
	JA_AASListReserve( indexes, indexes.Num() + 3 );
	indexes.Append( a );
	indexes.Append( b );
	indexes.Append( c );
	JA_AASListGrow( edgeIndexes, indexes.Num() );
	JA_AASListGrow( next0, indexes.Num() + 1 );
	JA_AASListGrow( next1, indexes.Num() + 1 );
	AddTris( first, 3 );
}

void jaAASFixer::Rebuild() {
	nodes.SetNum( 0, false );
	freeNode = -1;
	edges.SetNum( 0, false );
	jaAASFixEdge dummy;
	dummy.verts[0] = -1;
	dummy.verts[1] = -1;
	dummy.tris[0] = -1;
	dummy.tris[1] = -1;
	dummy.numTris = 0;
	edges.Append( dummy );
	JA_AASListSetNum( edgeIndexes, indexes.Num() );
	int numVerts = surf->verts.Num();
	head0.SetNum( 0, false );
	JA_AASListSetNum( head0, numVerts );
	head1.SetNum( 0, false );
	JA_AASListSetNum( head1, numVerts );
	next0.SetNum( 0, false );
	JA_AASListSetNum( next0, indexes.Num() + 1 );
	next1.SetNum( 0, false );
	JA_AASListSetNum( next1, indexes.Num() + 1 );
	AddTris( 0, indexes.Num() );
}

void jaAASFixer::Check( int stats[AASFIX_NUM_STATS] ) {
	stats[AASFIX_NUM_TRIS] = indexes.Num() / 3;
	stats[AASFIX_OPEN_EDGES] = 0;
	stats[AASFIX_NONMANIFOLD_EDGES] = 0;
	Rebuild();
	for ( int e = 1; e < edges.Num(); e++ ) {
		int f = edges[e].tris[0];
		int b = edges[e].tris[1];
		if ( f != -1 && nodes[f].next == -1 && b != -1 && nodes[b].next == -1 ) {
			continue;
		}
		if ( ( f == -1 ) == ( b == -1 ) ) {
			stats[AASFIX_NONMANIFOLD_EDGES]++;
		} else {
			stats[AASFIX_OPEN_EDGES]++;
		}
	}
}

void jaAASFixer::RemoveTriFromEdge( int e, int side, int tri ) {
	int *link = &edges[e].tris[side];
	while ( *link != -1 ) {
		int n = *link;
		if ( nodes[n].tri == tri ) {
			*link = nodes[n].next;
			nodes[n].next = freeNode;
			freeNode = n;
			break;
		}
		link = &nodes[n].next;
	}
	edges[e].numTris--;
}

void jaAASFixer::ReplaceTriInEdge( int e, int side, int from, int to ) {
	for ( int n = edges[e].tris[side]; n != -1; n = nodes[n].next ) {
		if ( nodes[n].tri == from ) {
			nodes[n].tri = to;
			return;
		}
	}
}

void jaAASFixer::UnlinkEdge( int e ) {
	int *link = &head0[edges[e].verts[0]];
	while ( *link != 0 ) {
		if ( *link == e ) {
			*link = next0[e];
			break;
		}
		link = &next0[*link];
	}
	link = &head1[edges[e].verts[1]];
	while ( *link != 0 ) {
		if ( *link == e ) {
			*link = next1[e];
			break;
		}
		link = &next1[*link];
	}
}

void jaAASFixer::FlipTriEdgeSign( int tri, int e ) {
	for ( int k = 0; k < 3; k++ ) {
		if ( JA_AASFixAbs( edgeIndexes[tri + k] ) == e ) {
			edgeIndexes[tri + k] = -edgeIndexes[tri + k];
		}
	}
}

void jaAASFixer::LinkEdge( int e ) {
	jaAASFixEdge &E = edges[e];
	if ( E.verts[1] < E.verts[0] ) {
		int tmp = E.verts[0];
		E.verts[0] = E.verts[1];
		E.verts[1] = tmp;
		tmp = E.tris[0];
		E.tris[0] = E.tris[1];
		E.tris[1] = tmp;
		FlipTriEdgeSign( HeadTri( e, 0 ), e );
		FlipTriEdgeSign( HeadTri( e, 1 ), e );
	}
	next0[e] = head0[E.verts[0]];
	head0[E.verts[0]] = e;
	next1[e] = head1[E.verts[1]];
	head1[E.verts[1]] = e;
}

int jaAASFixer::FindEdge( int a, int b ) const {
	int lo = a < b ? a : b;
	int hi = a < b ? b : a;
	for ( int e = head0[lo]; e != 0; e = next0[e] ) {
		if ( edges[e].verts[1] == hi ) {
			return a < b ? e : -e;
		}
	}
	return 0;
}

int jaAASFixer::OtherEdgeAtVertex( int v, int e ) const {
	int ae = JA_AASFixAbs( e );
	int list = edges[ae].tris[e < 0 ? 1 : 0];
	if ( list == -1 ) {
		return 0;
	}
	int t = nodes[list].tri;
	for ( int k = 0; k < 3; k++ ) {
		int x = edgeIndexes[t + k];
		int ax = JA_AASFixAbs( x );
		if ( ax != ae && ( edges[ax].verts[0] == v || edges[ax].verts[1] == v ) ) {
			return x;
		}
	}
	return 0;
}

void jaAASFixer::TriOtherEdges( int tri, int e, int *a, int *b ) const {
	int ae = JA_AASFixAbs( e );
	int k = ( JA_AASFixAbs( edgeIndexes[tri + 1] ) == ae ? 1 : 0 ) | ( JA_AASFixAbs( edgeIndexes[tri + 2] ) == ae ? 2 : 0 );
	*a = edgeIndexes[tri + ( k + 1 ) % 3];
	*b = edgeIndexes[tri + ( k + 2 ) % 3];
}

int jaAASFixer::OppositeVertex( int e, int side ) const {
	int t = HeadTri( e, side );
	for ( int k = 0; k < 3; k++ ) {
		int x = indexes[t + k];
		if ( x != edges[e].verts[0] && x != edges[e].verts[1] ) {
			return x;
		}
	}
	return -1;
}

void jaAASFixer::MergeEdges( int a, int b ) {
	int aa = JA_AASFixAbs( a );
	int ab = JA_AASFixAbs( b );
	if ( aa == ab ) {
		UnlinkEdge( aa );
		return;
	}
	int bs = b >= 0 ? 1 : 0;
	int list = edges[ab].tris[bs];
	int t = nodes[list].tri;
	edges[aa].tris[a < 0 ? 1 : 0] = list;
	edges[ab].tris[bs] = -1;
	for ( int k = 0; k < 3; k++ ) {
		if ( JA_AASFixAbs( edgeIndexes[t + k] ) == ab ) {
			edgeIndexes[t + k] = a;
			break;
		}
	}
	UnlinkEdge( ab );
}

void jaAASFixer::RemoveTri( int tri ) {
	if ( edgeIndexes.Num() == indexes.Num() ) {
		for ( int k = 0; k < 3; k++ ) {
			int x = edgeIndexes[tri + k];
			RemoveTriFromEdge( JA_AASFixAbs( x ), x < 0 ? 1 : 0, tri );
		}
		int last = indexes.Num() - 3;
		if ( tri < edgeIndexes.Num() - 3 ) {
			for ( int k = 0; k < 3; k++ ) {
				edgeIndexes[tri + k] = edgeIndexes[last + k];
			}
			for ( int k = 0; k < 3; k++ ) {
				int x = edgeIndexes[tri + k];
				ReplaceTriInEdge( JA_AASFixAbs( x ), x < 0 ? 1 : 0, last, tri );
			}
		}
		edgeIndexes.SetNum( edgeIndexes.Num() - 3, false );
	}
	int ti = tri / 3;
	if ( triIsland.Num() * 3 == indexes.Num() ) {
		if ( ti < triIsland.Num() - 1 ) {
			triIsland[ti] = triIsland[triIsland.Num() - 1];
		}
		triIsland.SetNum( triIsland.Num() - 1, false );
	}
	if ( ti < triFlags.Num() - 1 ) {
		triFlags[ti] = triFlags[triFlags.Num() - 1];
	}
	triFlags.SetNum( triFlags.Num() - 1, false );
	if ( tri < indexes.Num() - 3 ) {
		for ( int k = 0; k < 3; k++ ) {
			indexes[tri + k] = indexes[indexes.Num() - 3 + k];
		}
	}
	indexes.SetNum( indexes.Num() - 3, false );
}

void jaAASFixer::RelabelVertex( int e, int side ) {
	int v = edges[e].verts[side];
	int w = edges[e].verts[side == 0 ? 1 : 0];
	int s = OtherEdgeAtVertex( v, e );
	while ( JA_AASFixAbs( s ) != e ) {
		int next = OtherEdgeAtVertex( v, -s );
		int as = JA_AASFixAbs( s );
		UnlinkEdge( as );
		edges[as].verts[edges[as].verts[1] == v ? 1 : 0] = w;
		for ( int k = 0; k < 2; k++ ) {
			int t = HeadTri( as, k );
			for ( int j = 0; j < 3; j++ ) {
				if ( indexes[t + j] == v ) {
					indexes[t + j] = w;
				}
			}
		}
		LinkEdge( as );
		s = next;
	}
}

void jaAASFixer::RemoveEdgeTris( int e ) {
	int c, d, f, g;
	int t1 = HeadTri( e, 0 );
	TriOtherEdges( t1, e, &c, &d );
	TriOtherEdges( HeadTri( e, 1 ), e, &f, &g );
	RemoveTri( t1 );
	RemoveTri( HeadTri( e, 1 ) );
	MergeEdges( c, d );
	MergeEdges( f, g );
}

int jaAASFixer::CollapseEdge( int e, int side ) {
	int a1, b1, a2, b2;
	int t1 = HeadTri( e, 0 );
	TriOtherEdges( t1, e, &a1, &b1 );
	TriOtherEdges( HeadTri( e, 1 ), e, &a2, &b2 );
	if ( JA_AASFixAbs( a1 ) != JA_AASFixAbs( b2 ) && JA_AASFixAbs( b1 ) != JA_AASFixAbs( a2 ) ) {
		int kept = edges[e].verts[side == 0 ? 1 : 0];
		if ( edges[e].verts[0] != edges[e].verts[1] ) {
			RelabelVertex( e, side );
		}
		RemoveEdgeTris( e );
		UnlinkEdge( e );
		return kept;
	}
	RemoveTri( t1 );
	RemoveTri( HeadTri( e, 1 ) );
	if ( JA_AASFixAbs( a1 ) == JA_AASFixAbs( b2 ) ) {
		UnlinkEdge( JA_AASFixAbs( a1 ) );
	} else {
		MergeEdges( a1, b2 );
	}
	if ( JA_AASFixAbs( b1 ) == JA_AASFixAbs( a2 ) ) {
		UnlinkEdge( JA_AASFixAbs( b1 ) );
	} else {
		MergeEdges( b1, a2 );
	}
	UnlinkEdge( e );
	return -1;
}

void jaAASFixer::FixDegenerateEdges( int v, const idList<int> &head, const idList<int> &next ) {
	for ( int e = head[v]; e != 0; e = next[e] ) {
		if ( edges[e].tris[0] != -1 && edges[e].tris[1] != -1 && edges[e].verts[0] == edges[e].verts[1] ) {
			CollapseEdge( e, 0 );
		}
	}
}

void jaAASFixer::CollapseAndFix( int e, int side ) {
	int kept = CollapseEdge( e, side );
	if ( kept != -1 ) {
		FixDegenerateEdges( kept, head0, next0 );
		FixDegenerateEdges( kept, head1, next1 );
	}
}

void jaAASFixer::TriNormal( int tri, float n[3] ) const {
	const float *p[3] = { Pos( indexes[tri + 2] ), Pos( indexes[tri + 1] ), Pos( indexes[tri] ) };
	float d[3];
	JA_AASSub3( p[2], p[1], d );
	float l0 = JA_AASDot3( d, d );
	JA_AASSub3( p[0], p[2], d );
	float l1 = JA_AASDot3( d, d );
	JA_AASSub3( p[1], p[0], d );
	float l2 = JA_AASDot3( d, d );
	int idx;
	if ( l0 <= l1 ) {
		idx = l1 <= l2 ? 2 : 1;
	} else {
		idx = l0 <= l2 ? 2 : 0;
	}
	float a[3], b[3];
	JA_AASSub3( p[( idx + 1 ) % 3], p[idx], a );
	JA_AASSub3( p[( idx + 2 ) % 3], p[idx], b );
	JA_AASCross3( a, b, n );
	JA_AASNormalizeFloat( n );
	JA_AASFixDegenerateNormal( n );
}

bool jaAASFixer::IsFlat( int e, float epsilon ) const {
	if ( edges[e].tris[0] == -1 || edges[e].tris[1] == -1 ) {
		return false;
	}
	float n1[3], n2[3];
	TriNormal( HeadTri( e, 0 ), n1 );
	TriNormal( HeadTri( e, 1 ), n2 );
	return (double)JA_AASDot3( n1, n2 ) >= 1.0 - (double)epsilon;
}

bool jaAASFixer::FoldDistances( int e, float dotLimit, float *d1, float *d2 ) const {
	if ( edges[e].tris[0] == -1 || edges[e].tris[1] == -1 ) {
		return false;
	}
	int t1 = HeadTri( e, 0 );
	int t2 = HeadTri( e, 1 );
	float n1[3], n2[3];
	TriNormal( t1, n1 );
	TriNormal( t2, n2 );
	float dd1 = -JA_AASDot3( n1, Pos( indexes[t1 + 2] ) );
	float dd2 = -JA_AASDot3( n2, Pos( indexes[t2 + 2] ) );
	float dot = JA_AASDot3( n1, n2 );
	if ( !( dot < dotLimit ) ) {
		return false;
	}
	*d1 = JA_AASFixPlaneDist( n1, dd1, Pos( OppositeVertex( e, 1 ) ) );
	*d2 = JA_AASFixPlaneDist( n2, dd2, Pos( OppositeVertex( e, 0 ) ) );
	return true;
}

bool jaAASFixer::IsCoplanar( int e, float epsilon ) const {
	if ( edges[e].tris[0] == -1 || edges[e].tris[1] == -1 ) {
		return false;
	}
	int t1 = HeadTri( e, 0 );
	int t2 = HeadTri( e, 1 );
	float n1[3], n2[3];
	TriNormal( t1, n1 );
	TriNormal( t2, n2 );
	float dd1 = -JA_AASDot3( n1, Pos( indexes[t1 + 2] ) );
	float dd2 = -JA_AASDot3( n2, Pos( indexes[t2 + 2] ) );
	float dot = JA_AASDot3( n1, n2 );
	if ( (double)dot < 1.0 - (double)epsilon ) {
		return false;
	}
	if ( fabs( JA_AASFixPlaneDist( n1, dd1, Pos( OppositeVertex( e, 1 ) ) ) ) < epsilon ) {
		return true;
	}
	return fabs( JA_AASFixPlaneDist( n2, dd2, Pos( OppositeVertex( e, 0 ) ) ) ) < epsilon;
}

bool jaAASFixer::IsRidge( int e, float dotLimit, float distLimit ) const {
	float d1, d2;
	if ( !FoldDistances( e, dotLimit, &d1, &d2 ) ) {
		return false;
	}
	return d1 > distLimit && d2 > distLimit;
}

bool jaAASFixer::IsCrease( int e, float dotLimit, float distLimit ) const {
	float d1, d2;
	if ( !FoldDistances( e, dotLimit, &d1, &d2 ) ) {
		return false;
	}
	return d1 < -distLimit && d2 < -distLimit;
}

bool jaAASFixer::IsFold( int e, float dotLimit, float distLimit ) const {
	float d1, d2;
	if ( !FoldDistances( e, dotLimit, &d1, &d2 ) ) {
		return false;
	}
	return fabs( d1 ) < distLimit && fabs( d2 ) < distLimit;
}

bool jaAASFixer::TriHasFeatureEdge( int tri ) const {
	int e[3];
	for ( int k = 0; k < 3; k++ ) {
		e[k] = JA_AASFixAbs( edgeIndexes[tri + k] );
	}
	for ( int k = 0; k < 3; k++ ) {
		if ( IsFold( e[k], -0.866f, 0.5f ) ) {
			return true;
		}
	}
	for ( int k = 0; k < 3; k++ ) {
		if ( IsCrease( e[k], -0.866f, 0.0001f ) ) {
			return true;
		}
	}
	for ( int k = 0; k < 3; k++ ) {
		if ( IsRidge( e[k], -0.866f, 0.0001f ) ) {
			return true;
		}
	}
	return false;
}

bool jaAASFixer::TriFlipsWhenMoved( int tri, int v, int w ) const {
	int c[3] = { indexes[tri], indexes[tri + 1], indexes[tri + 2] };
	double n0[3], n1[3];
	JA_AASFixRawNormal( Pos( c[0] ), Pos( c[1] ), Pos( c[2] ), n0 );
	c[( c[2] == v ? 2 : 0 ) | ( c[1] == v ? 1 : 0 )] = w;
	JA_AASFixRawNormal( Pos( c[0] ), Pos( c[1] ), Pos( c[2] ), n1 );
	double dot = ( n1[2] * n0[2] + n1[0] * n0[0] ) + n1[1] * n0[1];
	return dot <= 0.0;
}

float jaAASFixer::MovedTriQuality( int tri, int v, int w ) const {
	int c[3] = { indexes[tri], indexes[tri + 1], indexes[tri + 2] };
	double n0[3], n1[3];
	JA_AASFixRawNormal( Pos( c[0] ), Pos( c[1] ), Pos( c[2] ), n0 );
	c[( c[2] == v ? 2 : 0 ) | ( c[1] == v ? 1 : 0 )] = w;
	JA_AASFixRawNormal( Pos( c[0] ), Pos( c[1] ), Pos( c[2] ), n1 );
	double dot = ( n1[2] * n0[2] + n1[0] * n0[0] ) + n1[1] * n0[1];
	if ( !( 0.0 < dot ) ) {
		return 0.0f;
	}
	float d[3][3];
	JA_AASSub3( Pos( c[1] ), Pos( c[0] ), d[0] );
	JA_AASSub3( Pos( c[2] ), Pos( c[1] ), d[1] );
	JA_AASSub3( Pos( c[0] ), Pos( c[2] ), d[2] );
	for ( int i = 0; i < 3; i++ ) {
		JA_AASNormalizeFloat( d[i] );
	}
	return JA_AASTriQuality( d[0], d[1], d[2] );
}

float jaAASFixer::NormalChange( int tri, int v, int w ) const {
	int c[3] = { indexes[tri], indexes[tri + 1], indexes[tri + 2] };
	float a[3], b[3], n1[3], n2[3];
	JA_AASSub3( Pos( c[1] ), Pos( c[0] ), a );
	JA_AASSub3( Pos( c[2] ), Pos( c[0] ), b );
	JA_AASCross3( a, b, n1 );
	JA_AASNormalizeFloat( n1 );
	c[( c[2] == v ? 2 : 0 ) | ( c[1] == v ? 1 : 0 )] = w;
	JA_AASSub3( Pos( c[1] ), Pos( c[0] ), a );
	JA_AASSub3( Pos( c[2] ), Pos( c[0] ), b );
	JA_AASCross3( a, b, n2 );
	JA_AASNormalizeFloat( n2 );
	float dot = JA_AASDot3( n2, n1 );
	JA_AASSub3( Pos( w ), Pos( v ), a );
	float len = (float)sqrt( (double)JA_AASDot3( a, a ) );
	return (float)( ( 1.0 - dot ) * 0.5 * len );
}

bool jaAASFixer::CanCollapse( int e, int side, int tri ) const {
	int v = edges[e].verts[side];
	int w = edges[e].verts[side == 0 ? 1 : 0];
	int f = HeadTri( e, 0 );
	int b = HeadTri( e, 1 );
	int s = OtherEdgeAtVertex( v, e );
	while ( JA_AASFixAbs( s ) != e ) {
		int as = JA_AASFixAbs( s );
		int ta = HeadTri( as, 0 );
		int tb = HeadTri( as, 1 );
		if ( ta != tri && tb != tri && !IsFlat( as, 0.1f ) ) {
			return false;
		}
		if ( ta != f && ta != b && TriFlipsWhenMoved( ta, v, w ) ) {
			return false;
		}
		if ( tb != f && tb != b && TriFlipsWhenMoved( tb, v, w ) ) {
			return false;
		}
		s = OtherEdgeAtVertex( v, -s );
	}
	return true;
}

float jaAASFixer::CollapseCost( int e, int side ) const {
	int v = edges[e].verts[side];
	int w = edges[e].verts[side == 0 ? 1 : 0];
	float cost = 0.0f;
	int s = OtherEdgeAtVertex( v, e );
	while ( JA_AASFixAbs( s ) != e ) {
		int as = JA_AASFixAbs( s );
		for ( int k = 0; k < 2; k++ ) {
			int t = HeadTri( as, k );
			if ( !TriHasFeatureEdge( t ) ) {
				float c = NormalChange( t, v, w );
				if ( cost < c ) {
					cost = c;
				}
			}
		}
		s = OtherEdgeAtVertex( v, -s );
	}
	return cost;
}

float jaAASFixer::VertexScore( int e, int side ) const {
	int v = edges[e].verts[side];
	int w = edges[e].verts[side == 0 ? 1 : 0];
	int f = HeadTri( e, 0 );
	int b = HeadTri( e, 1 );
	float best = 1.0f;
	int s = OtherEdgeAtVertex( v, e );
	while ( JA_AASFixAbs( s ) != e ) {
		int as = JA_AASFixAbs( s );
		for ( int k = 0; k < 2; k++ ) {
			int t = HeadTri( as, k );
			if ( t != f && t != b ) {
				float q = MovedTriQuality( t, v, w );
				if ( q < best ) {
					best = q;
				}
			}
		}
		s = OtherEdgeAtVertex( v, -s );
	}
	return best;
}

int jaAASFixer::PlanarVertexCandidate( int e, int side ) const {
	int v = edges[e].verts[side];
	int count = 1;
	int numFeatures = 0;
	int features[2];
	bool featureCoplanar[2];
	int s = e;
	for ( int i = 0; s != e || i < 1; i++ ) {
		int as = JA_AASFixAbs( s );
		bool coplanar = IsCoplanar( as, 0.1f );
		if ( triFlags[HeadTri( as, 0 ) / 3] != triFlags[HeadTri( as, 1 ) / 3] || !coplanar ) {
			if ( numFeatures > 1 ) {
				return 0;
			}
			features[numFeatures] = as;
			featureCoplanar[numFeatures] = coplanar;
			numFeatures++;
		}
		s = OtherEdgeAtVertex( v, -s );
		count++;
	}
	if ( count <= 3 || numFeatures == 1 ) {
		return 0;
	}
	float best = 0.0f;
	int bestEdge = 0;
	int bestSide = 0;
	if ( numFeatures == 2 ) {
		if ( featureCoplanar[0] || featureCoplanar[1] ) {
			return 0;
		}
		for ( int i = 0; i < 2; i++ ) {
			int as = features[i];
			int sd = edges[as].verts[1] == v ? 1 : 0;
			float score = VertexScore( as, sd );
			if ( best < score ) {
				best = score;
				bestEdge = as;
				bestSide = sd;
			}
		}
	} else {
		s = e;
		for ( int i = 0; s != e || i < 1; i++ ) {
			int as = JA_AASFixAbs( s );
			int sd = edges[as].verts[1] == v ? 1 : 0;
			float score = VertexScore( as, sd );
			if ( best < score ) {
				best = score;
				bestEdge = as;
				bestSide = sd;
			}
			s = OtherEdgeAtVertex( v, -s );
		}
	}
	if ( 0.0f < best ) {
		return bestSide ? -bestEdge : bestEdge;
	}
	return 0;
}

void jaAASFixer::ChainWalk( int e, int side, edgeTest_t test, float dotLimit, float distLimit, float flatEpsilon, idList<int> &list ) const {
	while ( 1 ) {
		int v = edges[e].verts[side];
		int found = 0;
		int s = OtherEdgeAtVertex( v, e );
		while ( JA_AASFixAbs( s ) != e ) {
			int as = JA_AASFixAbs( s );
			if ( list.FindIndex( as ) == -1 ) {
				if ( ( this->*test )( as, dotLimit, distLimit ) ) {
					if ( found != 0 ) {
						return;
					}
					found = s;
				} else if ( !IsFlat( as, flatEpsilon ) ) {
					return;
				}
			}
			s = OtherEdgeAtVertex( v, -s );
		}
		if ( found == 0 ) {
			return;
		}
		e = JA_AASFixAbs( found );
		side = edges[e].verts[0] == v ? 1 : 0;
		list.Append( e );
	}
}

void jaAASFixer::SortChain( idList<int> &list ) const {
	idList<float> cost;
	JA_AASListSetNum( cost, list.Num() );
	for ( int i = 0; i < list.Num(); i++ ) {
		int ae = JA_AASFixAbs( list[i] );
		float c0 = CollapseCost( ae, 0 );
		float c1 = CollapseCost( ae, 1 );
		if ( c1 <= c0 ) {
			cost[i] = c1;
			list[i] = -ae;
		} else {
			cost[i] = c0;
			list[i] = ae;
		}
	}
	for ( int i = 0; i < list.Num() - 1; i++ ) {
		for ( int j = i + 1; j < list.Num(); j++ ) {
			if ( cost[j] < cost[i] ) {
				float tc = cost[i];
				cost[i] = cost[j];
				cost[j] = tc;
				int te = list[i];
				list[i] = list[j];
				list[j] = te;
			}
		}
	}
}

bool jaAASFixer::FlipQuad( int e, float epsilon ) {
	if ( edges[e].tris[0] == -1 || edges[e].tris[1] == -1 ) {
		return false;
	}
	int t1 = HeadTri( e, 0 );
	int t2 = HeadTri( e, 1 );
	if ( triFlags[t1 / 3] != triFlags[t2 / 3] ) {
		return false;
	}
	if ( !IsCoplanar( e, epsilon ) ) {
		return false;
	}
	int v0 = edges[e].verts[0];
	int v1 = edges[e].verts[1];
	int a = OppositeVertex( e, 0 );
	int b = OppositeVertex( e, 1 );
	if ( FindEdge( a, b ) != 0 ) {
		return false;
	}
	const float *p0 = Pos( v0 );
	const float *p1 = Pos( v1 );
	const float *pa = Pos( a );
	const float *pb = Pos( b );
	float dirs[6][3], n1[3], n2[3];
	JA_AASSub3( p1, p0, dirs[0] );
	JA_AASSub3( pb, pa, dirs[1] );
	JA_AASCross3( dirs[0], dirs[1], n1 );
	JA_AASCross3( dirs[1], n1, n2 );
	JA_AASNormalizeFloat( n2 );
	float dd = -JA_AASDot3( n2, pa );
	float d0 = JA_AASFixPlaneDist( n2, dd, p0 );
	float d1 = JA_AASFixPlaneDist( n2, dd, p1 );
	if ( !( epsilon <= d0 ) && !( d1 >= epsilon ) ) {
		return false;
	}
	if ( -epsilon < d0 && d1 > -epsilon ) {
		return false;
	}
	JA_AASSub3( pa, p1, dirs[2] );
	JA_AASSub3( p0, pa, dirs[3] );
	JA_AASSub3( pb, p0, dirs[4] );
	JA_AASSub3( p1, pb, dirs[5] );
	for ( int i = 0; i < 6; i++ ) {
		JA_AASNormalizeFloat( dirs[i] );
	}
	float neg[3];
	float q1 = JA_AASTriQuality( dirs[2], dirs[3], dirs[0] );
	neg[0] = -dirs[0][0];
	neg[1] = -dirs[0][1];
	neg[2] = -dirs[0][2];
	float q2 = JA_AASTriQuality( dirs[4], dirs[5], neg );
	float q3 = JA_AASTriQuality( dirs[5], dirs[2], dirs[1] );
	neg[0] = -dirs[1][0];
	neg[1] = -dirs[1][1];
	neg[2] = -dirs[1][2];
	float q4 = JA_AASTriQuality( dirs[3], dirs[4], neg );
	float oldMin = q1 < q2 ? q1 : q2;
	float newMin = q3 < q4 ? q3 : q4;
	if ( !( newMin > oldMin ) ) {
		return false;
	}
	UnlinkEdge( e );
	edges[e].verts[0] = b;
	edges[e].verts[1] = a;
	int k1 = ( JA_AASFixAbs( edgeIndexes[t1 + 1] ) == e ? 1 : 0 ) | ( JA_AASFixAbs( edgeIndexes[t1 + 2] ) == e ? 2 : 0 );
	int k2 = ( JA_AASFixAbs( edgeIndexes[t2 + 1] ) == e ? 1 : 0 ) | ( JA_AASFixAbs( edgeIndexes[t2 + 2] ) == e ? 2 : 0 );
	int x1 = edgeIndexes[t1 + ( k1 + 1 ) % 3];
	int y1 = edgeIndexes[t1 + ( k1 + 2 ) % 3];
	int x2 = edgeIndexes[t2 + ( k2 + 1 ) % 3];
	int y2 = edgeIndexes[t2 + ( k2 + 2 ) % 3];
	indexes[t1] = a;
	indexes[t1 + 1] = v0;
	indexes[t1 + 2] = b;
	indexes[t2] = b;
	indexes[t2 + 1] = v1;
	indexes[t2 + 2] = a;
	int se = e;
	if ( edges[e].verts[1] < edges[e].verts[0] ) {
		edges[e].verts[0] = a;
		edges[e].verts[1] = b;
		int tmp = edges[e].tris[0];
		edges[e].tris[0] = edges[e].tris[1];
		edges[e].tris[1] = tmp;
		se = -e;
	}
	edgeIndexes[t1] = y1;
	edgeIndexes[t1 + 1] = x2;
	edgeIndexes[t1 + 2] = se;
	nodes[edges[JA_AASFixAbs( x2 )].tris[x2 < 0 ? 1 : 0]].tri = t1;
	edgeIndexes[t2] = y2;
	edgeIndexes[t2 + 1] = x1;
	edgeIndexes[t2 + 2] = -se;
	nodes[edges[JA_AASFixAbs( x1 )].tris[x1 < 0 ? 1 : 0]].tri = t2;
	LinkEdge( e );
	return true;
}

void jaAASFixer::RemoveSlivers( int stats[AASFIX_NUM_STATS] ) {
	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		int e[3];
		float len[3];
		for ( int k = 0; k < 3; k++ ) {
			e[k] = JA_AASFixAbs( edgeIndexes[t + k] );
			float d[3];
			JA_AASSub3( Pos( edges[e[k]].verts[1] ), Pos( edges[e[k]].verts[0] ), d );
			len[k] = JA_AASDot3( d, d );
		}
		int longE = e[0];
		int midE = e[1];
		float longL = len[0];
		float otherL = len[1];
		if ( len[0] < len[1] ) {
			longE = e[1];
			midE = e[0];
			otherL = len[0];
			longL = len[1];
		}
		int shortE = e[2];
		if ( otherL < len[2] ) {
			shortE = midE;
			midE = e[2];
			otherL = len[2];
		}
		if ( longL < otherL ) {
			int tmp = longE;
			longE = midE;
			midE = tmp;
			longL = otherL;
		}
		const jaAASFixEdge &L = edges[longE];
		int opp = indexes[t];
		if ( opp == L.verts[0] || opp == L.verts[1] ) {
			opp = indexes[t + 1];
			if ( opp == L.verts[0] || opp == L.verts[1] ) {
				opp = indexes[t + 2];
			}
		}
		if ( !( longL <= 1.0f ) && !JA_AASFixPointNearLine( Pos( L.verts[0] ), Pos( L.verts[1] ), Pos( opp ), 1.0f ) ) {
			continue;
		}
		int midSide = edges[midE].verts[1] == opp ? 1 : 0;
		int shortSide = edges[shortE].verts[1] == opp ? 1 : 0;
		int ce = 0;
		int cs = 0;
		if ( CanCollapse( shortE, shortSide, t ) ) {
			ce = shortE;
			cs = shortSide;
		} else if ( CanCollapse( midE, midSide, t ) ) {
			ce = midE;
			cs = midSide;
		}
		if ( ce != 0 ) {
			CollapseAndFix( ce, cs );
			stats[AASFIX_SLIVERS]++;
			t -= 3;
		}
	}
}

void jaAASFixer::RemoveFolds( int stats[AASFIX_NUM_STATS] ) {
	idList<int> list;
	bool changed;
	do {
		changed = false;
		if ( edges.Num() < 2 ) {
			break;
		}
		for ( int e = 1; e < edges.Num(); e++ ) {
			if ( edges[e].tris[0] == -1 || edges[e].tris[1] == -1 ) {
				continue;
			}
			list.SetNum( 0, false );
			list.Append( e );
			edgeTest_t test;
			float dist;
			if ( IsRidge( e, -0.866f, 0.0001f ) ) {
				test = &jaAASFixer::IsRidge;
				dist = 0.0001f;
			} else if ( IsCrease( e, -0.866f, 0.0001f ) ) {
				test = &jaAASFixer::IsCrease;
				dist = 0.0001f;
			} else if ( IsFold( e, -0.866f, 0.5f ) ) {
				test = &jaAASFixer::IsFold;
				dist = 0.5f;
			} else {
				continue;
			}
			ChainWalk( e, 0, test, -0.866f, dist, 0.1f, list );
			ChainWalk( e, 1, test, -0.866f, dist, 0.1f, list );
			if ( list.Num() < 2 ) {
				continue;
			}
			changed = true;
			while ( list.Num() > 1 ) {
				SortChain( list );
				int se = list[0];
				CollapseAndFix( JA_AASFixAbs( se ), se < 0 ? 1 : 0 );
				stats[AASFIX_FOLDS]++;
				for ( int i = 0; i < list.Num(); i++ ) {
					int ae = JA_AASFixAbs( list[i] );
					if ( edges[ae].tris[0] == -1 || edges[ae].tris[1] == -1 ) {
						list.RemoveIndex( i );
						i--;
					}
				}
			}
		}
	} while ( changed );
}

void jaAASFixer::RemovePlanarVerts( int stats[AASFIX_NUM_STATS] ) {
	int startIndexes = indexes.Num();
	bool changed;
	do {
		changed = false;
		if ( edges.Num() < 2 ) {
			break;
		}
		for ( int e = 1; e < edges.Num(); e++ ) {
			if ( edges[e].tris[0] == -1 || edges[e].tris[1] == -1 ) {
				continue;
			}
			for ( int side = 0; side < 2; side++ ) {
				int r = PlanarVertexCandidate( e, side );
				if ( r != 0 ) {
					CollapseAndFix( JA_AASFixAbs( r ), r < 0 ? 1 : 0 );
					stats[AASFIX_PLANAR_VERTS]++;
					e--;
					changed = true;
					break;
				}
			}
		}
	} while ( changed );
	stats[AASFIX_PLANAR_TRIS] += ( startIndexes - indexes.Num() ) / 3;
}

void jaAASFixer::OptimizeQuads( int stats[AASFIX_NUM_STATS] ) {
	bool changed;
	do {
		changed = false;
		if ( edges.Num() < 2 ) {
			return;
		}
		for ( int e = 1; e < edges.Num(); e++ ) {
			if ( FlipQuad( e, 0.1f ) ) {
				stats[AASFIX_QUADS]++;
				changed = true;
			}
		}
	} while ( changed );
}

void jaAASFixer::Simplify( int stats[AASFIX_NUM_STATS] ) {
	Rebuild();
	RemoveSlivers( stats );
	for ( int i = 0; i < 2; i++ ) {
		RemoveFolds( stats );
		RemoveSlivers( stats );
	}
	RemovePlanarVerts( stats );
	OptimizeQuads( stats );
}

bool jaAASFixer::IsManifold( int e ) const {
	int f = edges[e].tris[0];
	int b = edges[e].tris[1];
	return f != -1 && nodes[f].next == -1 && b != -1 && nodes[b].next == -1;
}

bool jaAASFixer::IsOpen( int e ) const {
	return ( edges[e].tris[0] == -1 ) != ( edges[e].tris[1] == -1 );
}

int jaAASFixer::ClassifyTri( int tri ) const {
	int e[3];
	for ( int k = 0; k < 3; k++ ) {
		e[k] = JA_AASFixAbs( edgeIndexes[tri + k] );
	}
	if ( IsManifold( e[0] ) || IsManifold( e[1] ) || IsManifold( e[2] ) ) {
		return 0;
	}
	if ( IsOpen( e[0] ) || IsOpen( e[1] ) || IsOpen( e[2] ) ) {
		return 2;
	}
	return 1;
}

void jaAASFixer::RemoveDuplicateTris( int stats[AASFIX_NUM_STATS] ) {
	Rebuild();
	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		int r = ClassifyTri( t );
		if ( r == 0 ) {
			continue;
		}
		if ( r == 1 ) {
			stats[AASFIX_DUPLICATES]++;
		} else {
			stats[AASFIX_DANGLING]++;
		}
		RemoveTri( t );
		t -= 3;
	}
}

void jaAASFixer::RemoveDanglingTris( int stats[AASFIX_NUM_STATS] ) {
	Rebuild();
	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		int count = 0;
		for ( int k = 0; k < 3; k++ ) {
			if ( !IsManifold( JA_AASFixAbs( edgeIndexes[t + k] ) ) ) {
				count++;
			}
		}
		if ( count > 1 ) {
			stats[AASFIX_DANGLING]++;
			RemoveTri( t );
			t -= 3;
		}
	}
}

void jaAASFixer::BuildIslands() {
	jaAASFixIsland island;
	island.numTris = 0;
	island.closed = false;
	islands.SetNum( 0, false );
	island.id = islands.Num();
	islands.Append( island );
	int numTris = indexes.Num() / 3;
	triIsland.SetNum( numTris );
	for ( int i = 0; i < numTris; i++ ) {
		triIsland[i] = -1;
	}
	idList<int> queue;
	JA_AASListSetNum( queue, numTris );
	for ( int t = 0; t < numTris; t++ ) {
		if ( triIsland[t] != -1 ) {
			continue;
		}
		int id = islands.Num() - 1;
		queue[0] = t;
		triIsland[t] = id;
		islands[id].numTris++;
		int num = 1;
		if ( IsManifold( JA_AASFixAbs( edgeIndexes[t * 3] ) ) && IsManifold( JA_AASFixAbs( edgeIndexes[t * 3 + 1] ) ) && IsManifold( JA_AASFixAbs( edgeIndexes[t * 3 + 2] ) ) ) {
			islands[id].closed = true;
		}
		for ( int q = 0; q < num; q++ ) {
			int cur = queue[q];
			for ( int k = 0; k < 3; k++ ) {
				int x = edgeIndexes[cur * 3 + k];
				int ax = JA_AASFixAbs( x );
				if ( !IsManifold( ax ) ) {
					continue;
				}
				int other = HeadTri( ax, x >= 0 ? 1 : 0 ) / 3;
				if ( triIsland[other] != -1 ) {
					continue;
				}
				queue[num++] = other;
				triIsland[other] = id;
				islands[id].numTris++;
				int o = other * 3;
				if ( IsManifold( JA_AASFixAbs( edgeIndexes[o] ) ) && IsManifold( JA_AASFixAbs( edgeIndexes[o + 1] ) ) && IsManifold( JA_AASFixAbs( edgeIndexes[o + 2] ) ) ) {
					islands[id].closed = true;
				}
			}
		}
		island.id = islands.Num();
		islands.Append( island );
	}
}

void jaAASFixer::RemoveIslands( int stats[AASFIX_NUM_STATS] ) {
	Rebuild();
	BuildIslands();
	for ( int k = 0; k < islands.Num(); k++ ) {
		if ( islands[k].closed && islands[k].numTris >= 12 ) {
			continue;
		}
		int numTris = indexes.Num() / 3;
		for ( int i = 0; i < numTris; i++ ) {
			if ( triIsland[i] == k ) {
				RemoveTri( i * 3 );
				i--;
				numTris--;
			}
		}
		stats[AASFIX_ISLANDS]++;
	}
}

bool jaAASFixer::HoleNormal( const idList<int> &poly, float normal[3] ) const {
	int n = poly.Num();
	idList<float> normals;
	JA_AASListSetNum( normals, n * 3 );
	bool ok = true;
	for ( int i = 0; i < n && ok; i++ ) {
		int a = poly[i];
		int b = poly[( i + 1 ) % n];
		int e = FindEdge( a, b );
		if ( e == 0 || !IsOpen( JA_AASFixAbs( e ) ) ) {
			ok = false;
			break;
		}
		int ae = JA_AASFixAbs( e );
		int t = HeadTri( ae, edges[ae].tris[0] == -1 ? 1 : 0 );
		float pa[3], pb[3];
		JA_AASSub3( Pos( indexes[t] ), Pos( indexes[t + 1] ), pa );
		JA_AASSub3( Pos( indexes[t + 2] ), Pos( indexes[t + 1] ), pb );
		JA_AASCross3( pb, pa, &normals[i * 3] );
	}
	if ( ok ) {
		for ( int i = 0; i < n && ok; i++ ) {
			for ( int j = i + 1; j < n; j++ ) {
				if ( JA_AASDot3( &normals[i * 3], &normals[j * 3] ) < 0.70710677f ) {
					ok = false;
					break;
				}
			}
		}
	}
	normal[0] = 0.0f;
	normal[1] = 0.0f;
	normal[2] = 0.0f;
	if ( ok ) {
		for ( int i = 0; i < n; i++ ) {
			normal[0] = normals[i * 3] + normal[0];
			normal[1] = normals[i * 3 + 1] + normal[1];
			normal[2] = normals[i * 3 + 2] + normal[2];
		}
		JA_AASNormalizeFloat( normal );
		return true;
	}
	for ( int i = 0; i < n; i++ ) {
		const float *p = Pos( poly[( i + n - 1 ) % n] );
		const float *c = Pos( poly[i] );
		normal[0] = (float)( ( (double)p[1] - c[1] ) * ( (double)p[2] + c[2] ) + normal[0] );
		normal[1] = (float)( ( (double)c[0] + p[0] ) * ( (double)p[2] - c[2] ) + normal[1] );
		normal[2] = (float)( ( (double)c[1] + p[1] ) * ( (double)p[0] - c[0] ) + normal[2] );
	}
	float len = (float)sqrt( (double)JA_AASDot3( normal, normal ) );
	if ( !( 1.1920929e-07f <= len ) ) {
		return false;
	}
	float inv = (float)( 1.0 / len );
	normal[0] = inv * normal[0];
	normal[1] = inv * normal[1];
	normal[2] = inv * normal[2];
	return len != 0.0f;
}

static double JA_AASFixCornerSide( const float *base, const float *a, const float *b, const float n[3] ) {
	double u[3], v[3];
	for ( int i = 0; i < 3; i++ ) {
		u[i] = (double)a[i] - base[i];
		v[i] = (double)b[i] - base[i];
	}
	double c0 = u[1] * v[2] - u[2] * v[1];
	double c1 = u[2] * v[0] - u[0] * v[2];
	double c2 = u[0] * v[1] - u[1] * v[0];
	return ( c2 * n[2] + c1 * n[1] ) + n[0] * c0;
}

bool jaAASFixer::EarIsConvex( const idList<int> &poly, const float normal[3], int i ) const {
	int n = poly.Num();
	const float *c = Pos( poly[i] );
	const float *p = Pos( poly[( n - 1 + i ) % n] );
	const float *x = Pos( poly[( i + 1 ) % n] );
	if ( !( 0.0 < JA_AASFixCornerSide( p, c, x, normal ) ) ) {
		return false;
	}
	if ( !( 0.0 < JA_AASFixCornerSide( c, x, p, normal ) ) ) {
		return false;
	}
	return 0.0 < JA_AASFixCornerSide( x, p, c, normal );
}

float jaAASFixer::EarScore( const idList<int> &poly, int i ) const {
	int n = poly.Num();
	const float *c = Pos( poly[i] );
	const float *p = Pos( poly[( n - 1 + i ) % n] );
	const float *x = Pos( poly[( i + 1 ) % n] );
	float d[3], v[3];
	JA_AASSub3( x, p, d );
	JA_AASSub3( c, p, v );
	float lenSqr = JA_AASDot3( d, d );
	if ( lenSqr <= 0.0f ) {
		return JA_AASDot3( v, v );
	}
	float t = (float)( (double)JA_AASDot3( v, d ) / lenSqr );
	for ( int k = 0; k < 3; k++ ) {
		float s = t * d[k];
		v[k] = v[k] - s;
	}
	return JA_AASDot3( v, v );
}

static int JA_AASFixHoleSide( const float n[3], float d, const float *p ) {
	float dist = JA_AASFixPlaneDist( n, d, p );
	if ( dist <= 0.1 ) {
		return dist >= -0.1 ? 2 : 1;
	}
	return 0;
}

bool jaAASFixer::EarIsClear( const idList<int> &poly, const float normal[3], int a, int b ) const {
	float d[3], n[3];
	JA_AASSub3( Pos( b ), Pos( a ), d );
	JA_AASCross3( normal, d, n );
	JA_AASNormalizeFloat( n );
	JA_AASFixDegenerateNormal( n );
	float dd = -JA_AASDot3( n, Pos( a ) );
	int num = poly.Num();
	for ( int i = 0; i < num; i++ ) {
		int p = poly[i];
		int q = poly[( i + 1 ) % num];
		if ( p == a || p == b || q == a || q == b ) {
			continue;
		}
		int s1 = JA_AASFixHoleSide( n, dd, Pos( p ) );
		int s2 = JA_AASFixHoleSide( n, dd, Pos( q ) );
		if ( s1 != s2 || s1 == 2 || s2 == 2 ) {
			return false;
		}
	}
	return true;
}

bool jaAASFixer::TriangulateHole( idList<int> &poly ) {
	while ( 1 ) {
		int n = poly.Num();
		if ( n < 4 ) {
			AddTri( poly[0], poly[1], poly[2] );
			return true;
		}
		float normal[3];
		if ( !HoleNormal( poly, normal ) ) {
			return false;
		}
		int best = -1;
		float bestScore = -1.0f;
		for ( int i = 0; i < n; i++ ) {
			if ( !EarIsConvex( poly, normal, i ) ) {
				continue;
			}
			float score = EarScore( poly, i );
			if ( bestScore <= score && EarIsClear( poly, normal, poly[( n - 1 + i ) % n], poly[( i + 1 ) % n] ) ) {
				best = i;
				bestScore = score;
			}
		}
		if ( best == -1 ) {
			return false;
		}
		AddTri( poly[( n - 1 + best ) % n], poly[best], poly[( best + 1 ) % n] );
		poly.RemoveIndex( best );
	}
}

void jaAASFixer::PatchHoles( int stats[AASFIX_NUM_STATS] ) {
	idList<int> poly;
	Rebuild();
	for ( int e = 1; e < edges.Num(); e++ ) {
		if ( !IsOpen( e ) ) {
			continue;
		}
		int fwdEmpty = edges[e].tris[0] == -1 ? 1 : 0;
		poly.SetNum( 0, false );
		poly.Append( edges[e].verts[fwdEmpty ? 0 : 1] );
		poly.Append( edges[e].verts[fwdEmpty] );
		int count;
		do {
			int cur = poly[poly.Num() - 1];
			int prev = poly[poly.Num() - 2];
			bool closed = false;
			int cand = -1;
			count = 0;
			for ( int x = head0[cur]; x != 0 && !closed; x = next0[x] ) {
				if ( IsOpen( x ) && edges[x].verts[1] != prev ) {
					cand = edges[x].verts[1];
					closed = cand == poly[0];
					count++;
				}
			}
			if ( !closed ) {
				for ( int x = head1[cur]; x != 0 && !closed; x = next1[x] ) {
					if ( IsOpen( x ) && edges[x].verts[0] != prev ) {
						cand = edges[x].verts[0];
						closed = cand == poly[0];
						count++;
					}
				}
			}
			if ( closed ) {
				if ( TriangulateHole( poly ) ) {
					stats[AASFIX_HOLES]++;
				}
				break;
			}
			poly.Append( cand );
		} while ( count == 1 );
	}
}

float jaAASFixer::NonManifoldCost( int e, int side, const idList<int> &head, const idList<int> &next ) const {
	int f = edges[e].tris[0] == -1 ? -1 : HeadTri( e, 0 );
	int b = edges[e].tris[1] == -1 ? -1 : HeadTri( e, 1 );
	int v = edges[e].verts[side];
	int w = edges[e].verts[side == 0 ? 1 : 0];
	float cost = 0.0f;
	for ( int x = head[v]; x != 0; x = next[x] ) {
		if ( x == e ) {
			continue;
		}
		for ( int k = 0; k < 2; k++ ) {
			if ( edges[x].tris[k] == -1 ) {
				continue;
			}
			int t = HeadTri( x, k );
			if ( t != f && t != b ) {
				float c = NormalChange( t, v, w );
				if ( cost < c ) {
					cost = c;
				}
			}
		}
	}
	return cost;
}

bool jaAASFixer::RingRemapped( int e, const idList<int> &remap ) const {
	for ( int s = 0; s < 2; s++ ) {
		int v = edges[e].verts[s];
		if ( remap[v] != v ) {
			return true;
		}
		for ( int x = head0[v]; x != 0; x = next0[x] ) {
			if ( remap[edges[x].verts[0]] != edges[x].verts[0] || remap[edges[x].verts[1]] != edges[x].verts[1] ) {
				return true;
			}
		}
		for ( int x = head1[v]; x != 0; x = next1[x] ) {
			if ( remap[edges[x].verts[0]] != edges[x].verts[0] || remap[edges[x].verts[1]] != edges[x].verts[1] ) {
				return true;
			}
		}
	}
	return false;
}

void jaAASFixer::ApplyRemap( const idList<int> &remap ) {
	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		for ( int k = 0; k < 3; k++ ) {
			indexes[t + k] = remap[indexes[t + k]];
		}
		if ( indexes[t] == indexes[t + 1] || indexes[t] == indexes[t + 2] || indexes[t + 1] == indexes[t + 2] ) {
			RemoveTri( t );
			t -= 3;
		}
	}
}

void jaAASFixer::CollapseNonManifold( int stats[AASFIX_NUM_STATS] ) {
	idList<int> remap;
	idList<jaAASFixCandidate> cands;
	JA_AASListSetNum( remap, surf->verts.Num() );
	while ( 1 ) {
		Rebuild();
		for ( int i = 0; i < remap.Num(); i++ ) {
			remap[i] = i;
		}
		cands.SetNum( 0, false );
		if ( edges.Num() < 2 ) {
			break;
		}
		for ( int e = 1; e < edges.Num(); e++ ) {
			if ( IsManifold( e ) ) {
				continue;
			}
			jaAASFixCandidate c;
			c.edge = e;
			float d[3];
			JA_AASSub3( Pos( edges[e].verts[0] ), Pos( edges[e].verts[1] ), d );
			if ( 0.25f <= JA_AASDot3( d, d ) ) {
				float c0 = NonManifoldCost( e, 0, head1, next1 );
				float c0b = NonManifoldCost( e, 0, head0, next0 );
				if ( c0 < c0b ) {
					c0 = c0b;
				}
				float c1 = NonManifoldCost( e, 1, head1, next1 );
				float c1b = NonManifoldCost( e, 1, head0, next0 );
				if ( c1 < c1b ) {
					c1 = c1b;
				}
				if ( c1 <= c0 ) {
					c.cost = c1;
					c.side = 1;
				} else {
					c.cost = c0;
					c.side = 0;
				}
			} else {
				c.cost = 0.0f;
				c.side = 1;
			}
			int pos = cands.Num();
			for ( int i = 0; i < cands.Num(); i++ ) {
				if ( c.cost < cands[i].cost ) {
					pos = i;
					break;
				}
			}
			cands.Insert( c, pos );
		}
		if ( cands.Num() == 0 ) {
			break;
		}
		for ( int i = 0; i < cands.Num(); i++ ) {
			const jaAASFixCandidate &c = cands[i];
			if ( RingRemapped( c.edge, remap ) ) {
				continue;
			}
			remap[edges[c.edge].verts[c.side == 0 ? 1 : 0]] = remap[edges[c.edge].verts[c.side]];
			stats[AASFIX_NONMANIFOLD]++;
		}
		ApplyRemap( remap );
	}
}

bool jaAASFixer::Fix( jaAASSurface *s, int stats[AASFIX_NUM_STATS] ) {
	memset( stats, 0, AASFIX_NUM_STATS * sizeof( int ) );
	triIsland.SetNum( 0, false );
	Build( s );
	Check( stats );
	if ( stats[AASFIX_OPEN_EDGES] == 0 && stats[AASFIX_NONMANIFOLD_EDGES] == 0 ) {
		Simplify( stats );
		s->SetIndexes( indexes.Ptr(), indexes.Num() );
		if ( s->hasTriInfo ) {
			s->SetTriPlanes( triFlags.Ptr(), triFlags.Num() );
		}
		return true;
	}
	for ( int i = 0; i < 3; i++ ) {
		RemoveDuplicateTris( stats );
		RemoveDanglingTris( stats );
		RemoveIslands( stats );
		PatchHoles( stats );
	}
	CollapseNonManifold( stats );
	Simplify( stats );
	CollapseNonManifold( stats );
	Check( stats );
	s->SetIndexes( indexes.Ptr(), indexes.Num() );
	if ( s->hasTriInfo ) {
		s->SetTriPlanes( triFlags.Ptr(), triFlags.Num() );
	}
	return stats[AASFIX_OPEN_EDGES] == 0 && stats[AASFIX_NONMANIFOLD_EDGES] == 0;
}
