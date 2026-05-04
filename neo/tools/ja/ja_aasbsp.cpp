#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aassurf.h"
#include "tools/ja/ja_aasareas.h"
#include "tools/ja/ja_aaslog.h"
#include <math.h>

jaAASEdgeBSP::jaAASEdgeBSP() {
	root = NULL;
	numSplits = 0;
	numStitchedEdges = 0;
	numMergedColinearEdges = 0;
	numCollapsedFloors = 0;
	numPairwiseMergedFloors = 0;
	numThreeTwoMergedFloors = 0;
	numPairwiseAfterThreeTwoMergedFloors = 0;
	numPrunedNodes = 0;
}

jaAASEdgeBSP::~jaAASEdgeBSP() {
	for ( int i = 0; i < nodes.Num(); i++ ) {
		delete nodes[i]->surface;
		delete nodes[i];
	}
	for ( int i = 0; i < dead.Num(); i++ ) {
		delete dead[i];
	}
}

jaAASBSPNode *jaAASEdgeBSP::AllocNode() {
	jaAASBSPNode *n = new jaAASBSPNode;
	memset( n->plane, 0, sizeof( n->plane ) );
	n->parent = NULL;
	n->children[0] = NULL;
	n->children[1] = NULL;
	n->surface = NULL;
	for ( int i = 0; i < 3; i++ ) {
		n->cullBounds[i] = 1e30f;
		n->cullBounds[i + 3] = -1e30f;
	}
	n->areaNum = 0;
	n->floorColor = -1;
	n->type = 0;
	n->flags = 0;
	n->height = 1e30f;
	n->nodeNum = 0;
	nodes.Append( n );
	return n;
}

static bool JA_AASEdgePlane( const jaAASSurface &s, const float up[3], int e, double plane[4] ) {
	const float *v0 = s.verts[s.edges[e].verts[0]].xyz;
	const float *v1 = s.verts[s.edges[e].verts[1]].xyz;
	float d[3] = { v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2] };
	plane[0] = (double)( (long double)d[2] * up[1] - (long double)up[2] * d[1] );
	plane[1] = (double)( (long double)up[2] * d[0] - (long double)d[2] * up[0] );
	long double nz = (long double)d[1] * up[0] - (long double)d[0] * up[1];
	plane[2] = (double)nz;
	long double len = (double)sqrtl( ( (long double)plane[0] * plane[0] + (long double)plane[1] * plane[1] ) + nz * nz );
	if ( !( len >= (long double)1.1920929e-07f ) ) {
		plane[3] = (double)-( ( (long double)v1[1] * plane[1] + (long double)v1[0] * plane[0] ) + (long double)v1[2] * plane[2] );
		return false;
	}
	long double inv = 1.0L / len;
	long double n0 = plane[0] * inv;
	long double n1 = plane[1] * inv;
	long double n2 = plane[2] * inv;
	plane[0] = (double)n0;
	plane[1] = (double)n1;
	plane[2] = (double)n2;
	plane[3] = (double)-( ( (long double)v1[1] * n1 + (long double)v1[0] * n0 ) + (long double)v1[2] * n2 );
	return true;
}

int jaAASEdgeBSP::FindSplitter( jaAASSurface *s ) {
	for ( int i = 0; i < s->verts.Num(); i++ ) {
		s->verts[i].flags &= ~4;
	}
	idList<int> silEdges;
	for ( int e = 1; e < s->edges.Num(); e++ ) {
		jaAASSurfEdge &edge = s->edges[e];
		if ( ( edgeFlag & edge.flags ) != 0 && ( edge.flags & 4 ) == 0 ) {
			silEdges.Append( e );
			s->verts[edge.verts[0]].flags |= 4;
			s->verts[edge.verts[1]].flags |= 4;
		}
	}
	idList<int> silVerts;
	for ( int v = 0; v < s->verts.Num(); v++ ) {
		if ( s->verts[v].flags & 4 ) {
			silVerts.Append( v );
		}
	}
	idList<unsigned char> sides;
	JA_AASListSetNum( sides, s->verts.Num() );
	int best = -1;
	int bestScore = s->edges.Num() * -100;
	for ( int i = 0; i < silEdges.Num(); i++ ) {
		int e = silEdges[i];
		double plane[4];
		if ( !JA_AASEdgePlane( *s, normal, e, plane ) ) {
			continue;
		}
		for ( int k = 0; k < silVerts.Num(); k++ ) {
			long double d = JA_AASPlaneDistX( s->verts[silVerts[k]].xyz, plane );
			int hi = ( d + 0.10000000149011612 ) < 0.0L ? 1 : 0;
			int lo = ( d - 0.10000000149011612 ) < 0.0L ? 1 : 0;
			sides[silVerts[k]] = ( ( lo ^ hi ) << 1 ) | hi;
		}
		int counts[4] = { 0, 0, 0, 0 };
		for ( int k = 0; k < silEdges.Num(); k++ ) {
			const jaAASSurfEdge &edge = s->edges[silEdges[k]];
			int s0 = sides[edge.verts[0]];
			int s1 = sides[edge.verts[1]];
			counts[( s0 | s1 ) & 1]++;
			counts[2] += ( ( s0 & s1 ) ^ ( s0 | s1 ) ) & 1;
			counts[3] += ( s0 & s1 ) >> 1;
		}
		int score = ( counts[3] * 15 - counts[2] * 10 ) - abs( counts[0] - counts[1] );
		if ( bestScore < score ) {
			best = e;
			bestScore = score;
		}
	}
	return best;
}

void jaAASEdgeBSP::BuildNode( jaAASBSPNode *node ) {
	int e = FindSplitter( node->surface );
	while ( e != -1 ) {
		node->surface->edges[e].flags |= 4;
		JA_AASEdgePlane( *node->surface, normal, e, node->plane );
		node->children[0] = AllocNode();
		node->children[0]->parent = node;
		node->children[1] = AllocNode();
		node->children[1]->parent = node;
		jaAASSurface *front, *back;
		int r = node->surface->Split( node->plane, 0.1f, true, &front, &back, NULL, NULL );
		if ( r == 0 ) {
			node->children[0]->surface = node->surface;
			node->surface = NULL;
			node = node->children[0];
		} else if ( r == 1 ) {
			node->children[1]->surface = node->surface;
			node->surface = NULL;
			node = node->children[1];
		} else {
			node->children[0]->surface = front;
			node->children[1]->surface = back;
			numSplits++;
			delete node->surface;
			node->surface = NULL;
			BuildNode( node->children[0] );
			node = node->children[1];
		}
		e = FindSplitter( node->surface );
	}
	memset( node->plane, 0, sizeof( node->plane ) );
	node->children[0] = NULL;
	node->children[1] = NULL;
	node->areaNum = 0;
	ProcessLeaf( node );
}

int jaAASEdgeBSP::FindVertex( const float v[3], float epsilon ) {
	int part[3];
	for ( int i = 0; i < 3; i++ ) {
		part[i] = (int)( ( ( (long double)v[i] - boxMins[i] ) - boxHalfSize[i] ) * boxInvSize[i] );
	}
	for ( int b = 0; b < 8; b++ ) {
		int key = ( ( ( b & 1 ) + part[0] ) * 128 + part[1] + ( ( b >> 1 ) & 1 ) ) * 128 + part[2] + ( ( b >> 2 ) & 1 );
		for ( int j = vertexHash.First( key ); j != -1; j = vertexHash.Next( j ) ) {
			const idVec3 &o = vertices[j];
			int k;
			for ( k = 0; k < 3; k++ ) {
				if ( epsilon < idMath::Fabs( o[k] - v[k] ) ) {
					break;
				}
			}
			if ( k == 3 ) {
				return j;
			}
		}
	}
	int key = 0;
	for ( int i = 0; i < 3; i++ ) {
		key = key * 128 + (int)( ( (long double)v[i] - boxMins[i] ) * boxInvSize[i] );
	}
	int n = vertices.Num();
	vertexHash.Add( key, n );
	vertices.Append( idVec3( v[0], v[1], v[2] ) );
	return n;
}

void jaAASEdgeBSP::LinkEdge( int e ) {
	if ( firstVertexEdgeChain.Num() <= e ) {
		JA_AASListGrow( firstVertexEdgeChain, e + 1 );
	}
	firstVertexEdgeChain[e] = firstVertexEdges[edges[e].verts[0]];
	firstVertexEdges[edges[e].verts[0]] = e;
	if ( secondVertexEdgeChain.Num() <= e ) {
		JA_AASListGrow( secondVertexEdgeChain, e + 1 );
	}
	secondVertexEdgeChain[e] = secondVertexEdges[edges[e].verts[1]];
	secondVertexEdges[edges[e].verts[1]] = e;
}

int jaAASEdgeBSP::FindOrCreateEdge( jaAASBSPNode *node, int v0, int v1, int flags ) {
	int lo = v0;
	int hi = v1;
	if ( v1 <= v0 ) {
		lo = v1;
		hi = v0;
	}
	int side = ( v1 <= v0 ) ? 1 : 0;
	int e;
	for ( e = firstVertexEdges[lo]; e != 0; e = firstVertexEdgeChain[e] ) {
		const jaAASBSPEdge &edge = edges[e];
		if ( edge.verts[1] == hi && edge.nodes[side] == NULL && edge.nodes[side ^ 1] != node ) {
			break;
		}
	}
	if ( e == 0 ) {
		jaAASBSPEdge edge;
		edge.flags = flags;
		edge.verts[0] = lo;
		edge.verts[1] = hi;
		edge.nodes[0] = NULL;
		edge.nodes[1] = NULL;
		edges.Append( edge );
		e = edges.Num() - 1;
		LinkEdge( e );
	}
	edges[e].flags |= flags;
	edges[e].nodes[side] = node;
	return side ? -e : e;
}

void jaAASEdgeBSP::FloorNodeEdges( jaAASBSPNode *node, const jaAASSurface *surf, const jaAASFloor *floor ) {
	idList<int> v;
	for ( int i = 0; i < floor->edges.Num(); i++ ) {
		v.Append( FindVertex( surf->verts[surf->EdgeStart( floor->edges[i] )].xyz, 0.1f ) );
		JA_AASListGrow( firstVertexEdges, vertices.Num() + 1 );
		JA_AASListGrow( secondVertexEdges, vertices.Num() + 1 );
	}
	int first = v[0];
	v.Append( first );
	node->edges.SetNum( 0, false );
	for ( int i = 0; i < floor->edges.Num(); i++ ) {
		int se = floor->edges[i];
		if ( v[i] != v[i + 1] ) {
			node->edges.Append( FindOrCreateEdge( node, v[i], v[i + 1], surf->edges[surf->AbsEdge( se )].flags & 0x730 ) );
		}
	}
}

struct jaAASFloorEdge {
	int					verts[2];
	int					edgeNum;
	jaAASFloorEdge *	next;
	bool				isVertical;
};

struct jaAASFloorSeq {
	jaAASFloorEdge *	first;
	jaAASFloorEdge *	last;
	int					numEdges;
	bool				isClosed;
};

static void JA_AASChainSequences( idList<jaAASFloorSeq> &seqs ) {
	for ( int i = 0; i < seqs.Num(); i++ ) {
		int j;
		for ( j = i + 1; j < seqs.Num(); j++ ) {
			if ( seqs[i].first->verts[0] == seqs[j].last->verts[1] ) {
				seqs[j].last->next = seqs[i].first;
				seqs[i].first = seqs[j].first;
				seqs[i].numEdges += seqs[j].numEdges;
				break;
			}
			if ( seqs[i].last->verts[1] == seqs[j].first->verts[0] ) {
				seqs[i].last->next = seqs[j].first;
				seqs[i].last = seqs[j].last;
				seqs[i].numEdges += seqs[j].numEdges;
				break;
			}
		}
		if ( j < seqs.Num() ) {
			seqs.RemoveIndex( j );
			if ( seqs[i].last->verts[1] == seqs[i].first->verts[0] ) {
				seqs[i].isClosed = true;
			} else {
				i--;
			}
		}
	}
}

static void JA_AASSortFloorEdges( const jaAASSurface *surf, jaAASFloor *floor ) {
	idList<jaAASFloorEdge> pool;
	pool.SetNum( floor->edges.Num() );
	idList<jaAASFloorSeq> seqs;
	for ( int i = 0; i < floor->edges.Num(); i++ ) {
		int e = floor->edges[i];
		jaAASFloorEdge &fe = pool[i];
		fe.verts[0] = surf->EdgeStart( e );
		fe.verts[1] = surf->EdgeEnd( e );
		fe.edgeNum = e;
		fe.next = NULL;
		fe.isVertical = false;
		jaAASFloorSeq seq;
		seq.first = &fe;
		seq.last = &fe;
		seq.numEdges = 1;
		seq.isClosed = false;
		seqs.Append( seq );
	}
	JA_AASChainSequences( seqs );
	for ( int i = 0; i < seqs.Num() - 1; i++ ) {
		for ( int j = i + 1; j < seqs.Num(); j++ ) {
			if ( seqs[i].numEdges < seqs[j].numEdges ) {
				jaAASFloorSeq t = seqs[i];
				seqs[i] = seqs[j];
				seqs[j] = t;
			}
		}
	}
	floor->edges.SetNum( 0, false );
	for ( jaAASFloorEdge *fe = seqs[0].first; fe != NULL; fe = fe->next ) {
		floor->edges.Append( fe->edgeNum );
	}
}

static void JA_AASFloorSurface( const jaAASSurface *surf, jaAASFloor *floor ) {
	jaAASSurface *s = new jaAASSurface();
	s->Copy( *surf );
	s->userData = 0;
	floor->surface = s;
	idList<bool> remove;
	JA_AASListSetNum( remove, s->indexes.Num() / 3 );
	for ( int i = 0; i < remove.Num(); i++ ) {
		remove[i] = true;
	}
	for ( int i = 0; i < floor->triangles.Num(); i++ ) {
		remove[floor->triangles[i]] = false;
	}
	s->RemoveTriangles( remove.Ptr() );
}

static float JA_AASDotUp( const float *v, const float up[3] ) {
	return (float)( ( (long double)v[1] * up[1] + (long double)v[0] * up[0] ) + (long double)v[2] * up[2] );
}

void jaAASEdgeBSP::FloorHeights( const jaAASSurface *surf, jaAASFloor *floor ) {
	floor->min = 1e30f;
	floor->max = -1e30f;
	const jaAASSurface *fs = floor->surface;
	for ( int i = 0; i < fs->verts.Num(); i++ ) {
		float h = JA_AASDotUp( fs->verts[i].xyz, normal );
		if ( h < floor->min ) {
			floor->min = h;
		}
		if ( floor->max < h ) {
			floor->max = h;
		}
	}
	float ceiling = 1e30f;
	for ( int t = 0; t < surf->indexes.Num(); t += 3 ) {
		const double *n = surf->planes[surf->triInfo[t / 3].planeNum].p;
		long double d = ( (long double)normal[1] * n[1] + (long double)normal[0] * n[0] ) + (long double)normal[2] * n[2];
		if ( !( d <= -0.10000000149011612L ) ) {
			continue;
		}
		for ( int k = 0; k < 3; k++ ) {
			float h = JA_AASDotUp( surf->verts[surf->indexes[t + k]].xyz, normal ) - floor->max;
			if ( minFloorThickness < h && h < ceiling ) {
				ceiling = h;
			}
		}
	}
	floor->isOutside = ( ceiling == 1e30f );
	floor->hasHighCeiling = minHighCeiling < ceiling;
}

static void JA_AASFitPlane( const float *points, int num, float plane[4] ) {
	if ( num == 1 ) {
		plane[0] = 0.0f;
		plane[1] = 0.0f;
		plane[2] = 1.0f;
		plane[3] = -points[2];
		return;
	}
	idVec3 n;
	float c[3];
	if ( num == 2 ) {
		float d[3] = { points[3] - points[0], points[4] - points[1], points[5] - points[2] };
		float a0 = (float)( (long double)d[1] - (long double)d[2] * 0.0f );
		float a1 = (float)( (long double)d[2] * 0.0f - d[0] );
		float a2 = (float)( (long double)d[0] * 0.0f - (long double)d[1] * 0.0f );
		n[0] = (float)( (long double)a1 * d[2] - (long double)a2 * d[1] );
		n[1] = (float)( (long double)a2 * d[0] - (long double)a0 * d[2] );
		n[2] = (float)( (long double)d[1] * a0 - (long double)a1 * d[0] );
		float sum = (float)( ( (long double)n[0] * n[0] + (long double)n[1] * n[1] ) + (long double)n[2] * n[2] );
		float len = (float)(double)sqrtl( sum );
		if ( 1.1920929e-07f <= len ) {
			float inv = (float)( 1.0L / len );
			n[0] = inv * n[0];
			n[1] = n[1] * inv;
			n[2] = inv * n[2];
		}
		n.FixDegenerateNormal();
		plane[0] = n[0];
		plane[1] = n[1];
		plane[2] = n[2];
		plane[3] = -(float)( ( (long double)points[0] * n[0] + (long double)points[1] * n[1] ) + (long double)points[2] * n[2] );
		return;
	}
	float sum[3] = { 0.0f, 0.0f, 0.0f };
	for ( int i = 0; i < num; i++ ) {
		sum[0] = points[i * 3 + 0] + sum[0];
		sum[1] = points[i * 3 + 1] + sum[1];
		sum[2] = sum[2] + points[i * 3 + 2];
	}
	float inv = (float)( 1.0L / num );
	for ( int i = 0; i < 3; i++ ) {
		c[i] = inv * sum[i];
	}
	float sxx = 0.0f, sxy = 0.0f, sxz = 0.0f, syy = 0.0f, syz = 0.0f;
	for ( int i = 0; i < num; i++ ) {
		float dx = points[i * 3 + 0] - c[0];
		float dy = points[i * 3 + 1] - c[1];
		float dz = points[i * 3 + 2] - c[2];
		sxx = (float)( (long double)dx * dx + sxx );
		sxy = (float)( (long double)dy * dx + sxy );
		sxz = (float)( (long double)dz * dx + sxz );
		syy = (float)( (long double)dy * dy + syy );
		syz = (float)( (long double)dy * dz + syz );
	}
	float m[4] = { sxx, sxy, sxy, syy };
	long double det = (long double)m[0] * m[3] - (long double)m[2] * m[1];
	if ( idMath::Fabs( (float)det ) < 1e-14f ) {
		plane[0] = 0.0f;
		plane[1] = 0.0f;
		plane[2] = 1.0f;
		plane[3] = -points[2];
		return;
	}
	long double invDet = 1.0L / det;
	float m00 = (float)( m[3] * invDet );
	float m01 = (float)( -m[1] * invDet );
	float m10 = (float)( -m[2] * invDet );
	float m11 = (float)( m[0] * invDet );
	float nsxz = -sxz;
	n[0] = (float)( (long double)m00 * nsxz - (long double)m01 * syz );
	n[1] = (float)( (long double)nsxz * m10 - (long double)syz * m11 );
	n[2] = 1.0f;
	float len = (float)(double)sqrtl( (float)( ( (long double)n[0] * n[0] + (long double)n[1] * n[1] ) + 1.0L ) );
	if ( 1.1920929e-07f <= len ) {
		float il = (float)( 1.0L / len );
		n[0] = il * n[0];
		n[1] = il * n[1];
		n[2] = il;
	}
	n.FixDegenerateNormal();
	plane[0] = n[0];
	plane[1] = n[1];
	plane[2] = n[2];
	plane[3] = -(float)( ( (long double)c[0] * n[0] + (long double)n[1] * c[1] ) + (long double)c[2] * n[2] );
}

static void JA_AASFloorPlane( const jaAASFloor *floor, double plane[4] ) {
	const jaAASSurface *s = floor->surface;
	idList<float> pts;
	for ( int i = 0; i < s->verts.Num(); i++ ) {
		if ( s->verts[i].flags & 1 ) {
			pts.Append( s->verts[i].xyz[0] );
			pts.Append( s->verts[i].xyz[1] );
			pts.Append( s->verts[i].xyz[2] );
		}
	}
	float p[4];
	JA_AASFitPlane( pts.Ptr(), pts.Num() / 3, p );
	for ( int i = 0; i < 4; i++ ) {
		plane[i] = p[i];
	}
}

static void JA_AASAdjustFloorPlane( const jaAASFloor *floor, float thickness, double plane[4] ) {
	const jaAASSurface *s = floor->surface;
	for ( int i = 0; i < s->verts.Num(); i++ ) {
		if ( !( s->verts[i].flags & 1 ) ) {
			continue;
		}
		const float *v = s->verts[i].xyz;
		long double d = ( (long double)v[1] * plane[1] + (long double)v[0] * plane[0] ) + (long double)v[2] * plane[2];
		if ( (float)( d + plane[3] ) < 0.0f ) {
			plane[3] = (double)-d;
		}
	}
	plane[3] = (double)( (long double)thickness / plane[2] + plane[3] );
}

static bool JA_AASFloorsSeparated( const jaAASFloor *below, const jaAASFloor *above, const double plane[4] ) {
	const jaAASSurface *s = below->surface;
	for ( int i = 0; i < s->verts.Num(); i++ ) {
		if ( ( s->verts[i].flags & 1 ) && JA_AASPlaneDistX( s->verts[i].xyz, plane ) > 0.0L ) {
			return false;
		}
	}
	s = above->surface;
	for ( int i = 0; i < s->verts.Num(); i++ ) {
		if ( ( s->verts[i].flags & 1 ) && JA_AASPlaneDistX( s->verts[i].xyz, plane ) < 0.0L ) {
			return false;
		}
	}
	return true;
}

static int JA_AASFloorFlags( const jaAASFloor *floor ) {
	int f = 0;
	const jaAASSurface *s = floor->surface;
	for ( int i = 0; i < s->triInfo.Num(); i++ ) {
		int tf = s->triInfo[i].flags;
		if ( tf & 0x100 ) {
			f |= 1;
		}
		if ( tf & 0x40 ) {
			f |= 2;
		}
		if ( tf & 0x80 ) {
			f |= 4;
		}
	}
	if ( floor->isOutside ) {
		f |= 8;
	}
	if ( floor->hasHighCeiling ) {
		f |= 0x10;
	}
	return f;
}

static void JA_AASFindFloors( const jaAASSurface *s, int walkFlag, int ignoreFlag, idList<jaAASFloor *> &floors ) {
	jaAASFloor *floor = new jaAASFloor;
	floor->index = floors.Num();
	floors.Append( floor );
	int numTris = s->indexes.Num() / 3;
	idList<int> visited;
	JA_AASListSetNum( visited, numTris );
	for ( int i = 0; i < numTris; i++ ) {
		visited[i] = -1;
	}
	idList<int> queue;
	JA_AASListSetNum( queue, numTris );
	for ( int t = 0; t < numTris; t++ ) {
		int tf = s->triInfo[t].flags;
		if ( visited[t] != -1 || ( walkFlag & tf ) == 0 || ( ignoreFlag & tf ) != 0 ) {
			continue;
		}
		queue[0] = t;
		visited[t] = floor->index;
		int num = 1;
		floor->triangles.Append( t );
		for ( int q = 0; q < num; q++ ) {
			int cur = queue[q];
			for ( int k = 0; k < 3; k++ ) {
				int e = s->edgeIndexes[cur * 3 + k];
				const jaAASSurfEdge &edge = s->edges[s->AbsEdge( e )];
				if ( edge.flags & 4 ) {
					floor->edges.Append( e );
					continue;
				}
				int other = ( e < 0 ) ? edge.tris[0] : edge.tris[1];
				if ( other == -1 ) {
					floor->edges.Append( e );
					continue;
				}
				other /= 3;
				if ( visited[other] == -1 ) {
					queue[num++] = other;
					visited[other] = floor->index;
					floor->triangles.Append( other );
				}
			}
		}
		floor = new jaAASFloor;
		floor->index = floors.Num();
		floors.Append( floor );
	}
	if ( floor->triangles.Num() == 0 ) {
		delete floor;
		floors.SetNum( floors.Num() - 1, false );
	}
}

void jaAASEdgeBSP::ProcessLeaf( jaAASBSPNode *node ) {
	jaAASSurface *surf = node->surface;
	if ( !surf->boundsValid ) {
		surf->CalcBounds();
	}
	node->surface = NULL;
	float cull[6];
	for ( int i = 0; i < 3; i++ ) {
		cull[i] = surf->bounds[i] - 8.0f;
		cull[i + 3] = surf->bounds[i + 3] + 8.0f;
	}
	memcpy( node->cullBounds, cull, sizeof( cull ) );
	node->type = 1;
	node->flags = 0;
	float h = -1e30f;
	for ( int i = 0; i < surf->verts.Num(); i++ ) {
		float d = JA_AASDotUp( surf->verts[i].xyz, normal );
		if ( h < d ) {
			h = d;
		}
	}
	node->height = h;
	node->plane[0] = 0.0;
	node->plane[1] = 0.0;
	node->plane[2] = 1.0;
	node->plane[3] = -h;
	idList<jaAASFloor *> floors;
	JA_AASFindFloors( surf, walkFlag, ignoreFlag, floors );
	if ( floors.Num() == 0 ) {
		delete surf;
		return;
	}
	for ( int i = 0; i < floors.Num(); i++ ) {
		JA_AASSortFloorEdges( surf, floors[i] );
		JA_AASFloorSurface( surf, floors[i] );
		FloorHeights( surf, floors[i] );
	}
	for ( int i = 0; i < floors.Num() - 1; i++ ) {
		for ( int j = i + 1; j < floors.Num(); j++ ) {
			if ( floors[j]->min < floors[i]->min ) {
				jaAASFloor *t = floors[i];
				floors[i] = floors[j];
				floors[j] = t;
			}
		}
	}
	int last = floors.Num() - 1;
	node->height = floors[last]->max;
	JA_AASFloorPlane( floors[0], node->plane );
	JA_AASAdjustFloorPlane( floors[0], minFloorThickness, node->plane );
	for ( int c = 0; c < 2; c++ ) {
		jaAASBSPNode *n = AllocNode();
		node->children[c] = n;
		n->parent = node;
		memcpy( n->cullBounds, cull, sizeof( cull ) );
		n->type = 1;
	}
	jaAASBSPNode *cur = node->children[0];
	for ( int i = 0; i < last; i++ ) {
		jaAASFloor *f0 = floors[i];
		jaAASFloor *f1 = floors[i + 1];
		JA_AASFloorPlane( f1, cur->plane );
		JA_AASAdjustFloorPlane( f1, minFloorThickness, cur->plane );
		if ( !JA_AASFloorsSeparated( f0, f1, cur->plane ) ) {
			JA_AASFloorPlane( f0, cur->plane );
			JA_AASAdjustFloorPlane( f1, minFloorThickness, cur->plane );
		}
		jaAASBSPNode *n0 = AllocNode();
		cur->children[0] = n0;
		n0->parent = cur;
		memcpy( n0->cullBounds, cull, sizeof( cull ) );
		n0->type = 1;
		jaAASBSPNode *n1 = AllocNode();
		cur->children[1] = n1;
		n1->parent = cur;
		n1->surface = f0->surface;
		memcpy( n1->cullBounds, cull, sizeof( cull ) );
		FloorNodeEdges( n1, surf, f0 );
		n1->type = 2;
		n1->flags = JA_AASFloorFlags( f0 );
		cur = n0;
	}
	cur->surface = floors[last]->surface;
	FloorNodeEdges( cur, surf, floors[last] );
	cur->type = 2;
	cur->flags = JA_AASFloorFlags( floors[last] );
	floors.DeleteContents( true );
	delete surf;
}

void jaAASEdgeBSP::Build( jaAASSurface *surface, const float up[3], int walkFlag, int ignoreFlag, int edgeFlag, float minFloorThickness, float minCornerArea, float minHighCeiling ) {
	JA_AASLog( "[Building BSP]\n" );
	if ( !surface->boundsValid ) {
		surface->CalcBounds();
	}
	memcpy( bounds, surface->bounds, sizeof( bounds ) );
	memcpy( normal, up, sizeof( normal ) );
	this->walkFlag = walkFlag;
	this->ignoreFlag = ignoreFlag;
	this->edgeFlag = edgeFlag;
	this->minFloorThickness = minFloorThickness;
	this->minCornerArea = minCornerArea;
	this->minHighCeiling = minHighCeiling;
	vertexHash.Clear( 2097152, 1024 );
	for ( int i = 0; i < 3; i++ ) {
		boxMins[i] = bounds[i];
		float size = ( bounds[i + 3] - bounds[i] ) * 0.0078125f;
		boxInvSize[i] = 1.0f / size;
		boxHalfSize[i] = size * 0.5f;
	}
	jaAASBSPEdge dummy;
	memset( &dummy, 0, sizeof( dummy ) );
	edges.Append( dummy );
	firstVertexEdges.Append( 0 );
	secondVertexEdges.Append( 0 );
	root = AllocNode();
	root->surface = surface;
	int numSil = 0;
	for ( int i = 0; i < surface->edges.Num(); i++ ) {
		if ( ( surface->edges[i].flags & 1 ) && ( surface->edges[i].flags & edgeFlag ) ) {
			numSil++;
		}
	}
	JA_AASLog( "%6d silhouette edges\n", numSil );
	BuildNode( root );
	JA_AASLog( "%6d splits\n", numSplits );
}

void jaAASEdgeBSP::UnlinkEdge( int e ) {
	int *p = &firstVertexEdges[edges[e].verts[0]];
	while ( *p != 0 ) {
		if ( *p == e ) {
			*p = firstVertexEdgeChain[e];
			break;
		}
		p = &firstVertexEdgeChain[*p];
	}
	p = &secondVertexEdges[edges[e].verts[1]];
	while ( *p != 0 ) {
		if ( *p == e ) {
			*p = secondVertexEdgeChain[e];
			return;
		}
		p = &secondVertexEdgeChain[*p];
	}
}

void jaAASEdgeBSP::CollectVertices( jaAASBSPNode *node, const float b[6], idList<int> &list ) {
	while ( node != NULL ) {
		for ( int i = 0; i < node->edges.Num(); i++ ) {
			const jaAASBSPEdge &edge = edges[abs( node->edges[i] )];
			for ( int k = 0; k < 2; k++ ) {
				int v = edge.verts[k];
				const idVec3 &p = vertices[v];
				if ( !( b[0] <= p[0] && p[0] <= b[3] && b[1] <= p[1] && p[1] <= b[4] && b[2] <= p[2] && p[2] <= b[5] ) ) {
					continue;
				}
				if ( list.FindIndex( v ) == -1 ) {
					list.Append( v );
				}
			}
		}
		float c[3];
		c[0] = (float)( b[0] + b[3] ) * 0.5f;
		c[1] = (float)( b[4] + b[1] ) * 0.5f;
		c[2] = (float)( b[5] + b[2] ) * 0.5f;
		const double *pl = node->plane;
		long double d = ( ( (long double)c[1] * pl[1] + (long double)c[0] * pl[0] ) + (long double)c[2] * pl[2] ) + pl[3];
		long double r = ( fabsl( ( (long double)b[3] - c[0] ) * pl[0] ) + fabsl( ( (long double)b[4] - c[1] ) * pl[1] ) ) + fabsl( ( (long double)b[5] - c[2] ) * pl[2] );
		if ( d - r > 0.10000000149011612L ) {
			node = node->children[0];
		} else if ( !( -0.10000000149011612L <= d + r ) ) {
			node = node->children[1];
		} else {
			CollectVertices( node->children[0], b, list );
			node = node->children[1];
		}
	}
}

static bool JA_AASVertexNearSegment( const float *a, const float *b, const float *p, float epsilon ) {
	float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	float sum = (float)( ( (long double)d[0] * d[0] + (long double)d[1] * d[1] ) + (long double)d[2] * d[2] );
	float len = (float)(double)sqrtl( sum );
	float dir[3] = { d[0], d[1], d[2] };
	if ( 1.1920929e-07f <= len ) {
		float inv = (float)( 1.0L / len );
		dir[0] = d[0] * inv;
		dir[1] = d[1] * inv;
		dir[2] = d[2] * inv;
	} else {
		len = 0.0f;
	}
	if ( !( epsilon <= len ) ) {
		return false;
	}
	float v[3] = { p[0] - a[0], p[1] - a[1], p[2] - a[2] };
	float t = (float)( ( (long double)v[1] * dir[1] + (long double)v[0] * dir[0] ) + (long double)v[2] * dir[2] );
	float w[3];
	for ( int i = 0; i < 3; i++ ) {
		float s = t * dir[i];
		w[i] = v[i] - s;
	}
	float distSqr = (float)( ( (long double)w[0] * w[0] + (long double)w[1] * w[1] ) + (long double)w[2] * w[2] );
	float epsSqr = epsilon * epsilon;
	if ( !( distSqr < epsSqr ) || !( epsilon < t ) ) {
		return false;
	}
	return t < (long double)len - epsilon;
}

int jaAASEdgeBSP::SplitEdgeAtVertex( int e, int v ) {
	jaAASBSPEdge old = edges[e];
	jaAASBSPEdge ne;
	ne.flags = old.flags;
	ne.verts[0] = v;
	ne.verts[1] = old.verts[1];
	ne.nodes[0] = old.nodes[0];
	ne.nodes[1] = old.nodes[1];
	if ( old.verts[1] < v ) {
		ne.verts[0] = old.verts[1];
		ne.verts[1] = v;
		ne.nodes[0] = old.nodes[1];
		ne.nodes[1] = old.nodes[0];
	}
	edges.Append( ne );
	int n = edges.Num() - 1;
	LinkEdge( n );
	UnlinkEdge( e );
	edges[e].verts[0] = old.verts[0];
	edges[e].verts[1] = v;
	if ( edges[e].verts[1] < edges[e].verts[0] ) {
		int t = edges[e].verts[0];
		edges[e].verts[0] = edges[e].verts[1];
		edges[e].verts[1] = t;
		jaAASBSPNode *tn = edges[e].nodes[0];
		edges[e].nodes[0] = edges[e].nodes[1];
		edges[e].nodes[1] = tn;
	}
	LinkEdge( e );
	for ( int k = 0; k < 2; k++ ) {
		jaAASBSPNode *node = edges[e].nodes[k];
		if ( node == NULL ) {
			continue;
		}
		for ( int i = 0; i < node->edges.Num(); i++ ) {
			int x = node->edges[i];
			if ( abs( x ) != e ) {
				continue;
			}
			node->edges[i] = ( edges[e].nodes[0] == node ) ? e : -e;
			int ins = ( edges[n].nodes[0] == node ) ? n : -n;
			node->edges.Insert( ins, x >= 0 ? i + 1 : i );
			break;
		}
	}
	return n;
}

int jaAASEdgeBSP::FindMergeableEdge( int e ) const {
	const jaAASBSPEdge &a = edges[e];
	for ( int o = firstVertexEdges[a.verts[0]]; o != 0; o = firstVertexEdgeChain[o] ) {
		const jaAASBSPEdge &b = edges[o];
		if ( b.verts[1] != a.verts[1] ) {
			continue;
		}
		if ( a.nodes[0] == NULL && b.nodes[1] == NULL && a.nodes[1] != b.nodes[0] ) {
			return o;
		}
		if ( a.nodes[1] == NULL && b.nodes[0] == NULL && a.nodes[0] != b.nodes[1] ) {
			return o;
		}
	}
	return 0;
}

void jaAASEdgeBSP::MergeEdge( int e, int other ) {
	jaAASBSPNode *node = NULL;
	if ( edges[e].nodes[0] == NULL && edges[other].nodes[1] == NULL ) {
		node = edges[other].nodes[0];
		edges[e].nodes[0] = node;
	}
	if ( edges[e].nodes[1] == NULL && edges[other].nodes[0] == NULL ) {
		node = edges[other].nodes[1];
		edges[e].nodes[1] = node;
	}
	edges[e].flags |= edges[other].flags;
	for ( int i = 0; i < node->edges.Num(); i++ ) {
		if ( abs( node->edges[i] ) == other ) {
			node->edges[i] = ( edges[other].nodes[0] != node ) ? -e : e;
			break;
		}
	}
	UnlinkEdge( other );
	edges[other].nodes[0] = NULL;
	edges[other].nodes[1] = NULL;
}

void jaAASEdgeBSP::MergeDuplicateEdges() {
	for ( int e = 1; e < edges.Num(); e++ ) {
		if ( ( edges[e].nodes[0] == NULL ) == ( edges[e].nodes[1] == NULL ) ) {
			continue;
		}
		int o = FindMergeableEdge( e );
		if ( o != 0 ) {
			MergeEdge( e, o );
		}
	}
	for ( int e = 1; e < edges.Num(); e++ ) {
		if ( edges[e].nodes[0] == NULL && edges[e].nodes[1] == NULL ) {
			continue;
		}
		int f = edges[e].flags;
		for ( int o = firstVertexEdges[edges[e].verts[0]]; o != 0; o = firstVertexEdgeChain[o] ) {
			if ( edges[o].verts[1] == edges[e].verts[1] ) {
				edges[o].flags |= f;
			}
		}
	}
}

void jaAASEdgeBSP::StitchEdges( float epsilon ) {
	JA_AASLog( "[Stitching Edges]\n" );
	for ( int e = 1; e < edges.Num(); e++ ) {
		if ( ( edges[e].nodes[0] == NULL ) == ( edges[e].nodes[1] == NULL ) ) {
			continue;
		}
		const idVec3 &p0 = vertices[edges[e].verts[0]];
		const idVec3 &p1 = vertices[edges[e].verts[1]];
		float b[6];
		for ( int i = 0; i < 3; i++ ) {
			b[i] = ( p1[i] <= p0[i] ) ? p1[i] : p0[i];
			b[i + 3] = ( p1[i] <= p0[i] ) ? p0[i] : p1[i];
		}
		for ( int i = 0; i < 3; i++ ) {
			b[i] = b[i] - 1.0f;
			b[i + 3] = b[i + 3] + 1.0f;
		}
		idList<int> list;
		CollectVertices( root, b, list );
		for ( int i = 0; i < list.Num(); i++ ) {
			int v = list[i];
			int v0 = edges[e].verts[0];
			int v1 = edges[e].verts[1];
			if ( v == v0 || v == v1 ) {
				continue;
			}
			if ( JA_AASVertexNearSegment( vertices[v0].ToFloatPtr(), vertices[v1].ToFloatPtr(), vertices[v].ToFloatPtr(), epsilon ) ) {
				SplitEdgeAtVertex( e, v );
				numStitchedEdges++;
			}
		}
	}
	MergeDuplicateEdges();
	JA_AASLog( "%6d edges stitched\n", numStitchedEdges );
}

bool jaAASEdgeBSP::MergeColinear( int e1, int e2, const float up[3], float normalEpsilon, float lineEpsilon ) {
	int a1 = abs( e1 );
	int a2 = abs( e2 );
	if ( a1 == a2 ) {
		return false;
	}
	const jaAASBSPEdge &x = edges[a1];
	const jaAASBSPEdge &y = edges[a2];
	if ( x.verts[0] == y.verts[0] && x.verts[1] == y.verts[1] ) {
		return false;
	}
	if ( x.flags != y.flags ) {
		return false;
	}
	if ( !( x.nodes[0] == y.nodes[0] && x.nodes[1] == y.nodes[1] ) && !( x.nodes[1] == y.nodes[0] && x.nodes[0] == y.nodes[1] ) ) {
		return false;
	}
	for ( int k = 0; k < 2; k++ ) {
		jaAASBSPNode *node = x.nodes[k];
		if ( node == NULL ) {
			continue;
		}
		int n = node->edges.Num();
		for ( int i = 0; i < n; i++ ) {
			if ( abs( node->edges[i] ) != a1 ) {
				continue;
			}
			if ( abs( node->edges[( n - 1 + i ) % n] ) != a2 && abs( node->edges[( i + 1 ) % n] ) != a2 ) {
				return false;
			}
		}
	}
	int other1, other2, sharedSlot;
	if ( x.verts[0] == y.verts[0] ) {
		other1 = x.verts[1];
		other2 = y.verts[1];
		sharedSlot = 0;
	} else if ( x.verts[0] == y.verts[1] ) {
		other1 = x.verts[1];
		other2 = y.verts[0];
		sharedSlot = 0;
	} else if ( x.verts[1] == y.verts[0] ) {
		other1 = x.verts[0];
		other2 = y.verts[1];
		sharedSlot = 1;
	} else if ( x.verts[1] == y.verts[1] ) {
		other1 = x.verts[0];
		other2 = y.verts[0];
		sharedSlot = 1;
	} else {
		return false;
	}
	const float *po = vertices[other1].ToFloatPtr();
	const float *ps = vertices[x.verts[sharedSlot]].ToFloatPtr();
	const float *p2 = vertices[other2].ToFloatPtr();
	float a[3] = { ps[0] - po[0], ps[1] - po[1], ps[2] - po[2] };
	float bdir[3] = { p2[0] - po[0], p2[1] - po[1], p2[2] - po[2] };
	JA_AASNormalizeFloat( bdir );
	float n[3];
	n[0] = (float)( (long double)a[2] * up[1] - (long double)a[1] * up[2] );
	n[1] = (float)( (long double)a[0] * up[2] - (long double)up[0] * a[2] );
	n[2] = (float)( (long double)up[0] * a[1] - (long double)a[0] * up[1] );
	JA_AASNormalizeFloat( n );
	long double dn = fabsl( ( (long double)n[2] * bdir[2] + (long double)n[1] * bdir[1] ) + (long double)n[0] * bdir[0] );
	if ( !( dn <= normalEpsilon ) ) {
		return false;
	}
	float m[3];
	m[0] = (float)( (long double)a[2] * n[1] - (long double)a[1] * n[2] );
	m[1] = (float)( (long double)a[0] * n[2] - (long double)n[0] * a[2] );
	m[2] = (float)( (long double)a[1] * n[0] - (long double)n[1] * a[0] );
	JA_AASNormalizeFloat( m );
	long double dm = fabsl( ( (long double)m[2] * bdir[2] + (long double)m[1] * bdir[1] ) + (long double)m[0] * bdir[0] );
	if ( !( dm <= lineEpsilon ) ) {
		return false;
	}
	UnlinkEdge( a1 );
	edges[a1].verts[sharedSlot] = other2;
	bool swapped = edges[a1].verts[1] < edges[a1].verts[0];
	if ( swapped ) {
		int t = edges[a1].verts[0];
		edges[a1].verts[0] = edges[a1].verts[1];
		edges[a1].verts[1] = t;
		jaAASBSPNode *tn = edges[a1].nodes[0];
		edges[a1].nodes[0] = edges[a1].nodes[1];
		edges[a1].nodes[1] = tn;
	}
	LinkEdge( a1 );
	for ( int k = 0; k < 2; k++ ) {
		jaAASBSPNode *node = edges[a1].nodes[k];
		if ( node == NULL ) {
			continue;
		}
		for ( int i = 0; i < node->edges.Num(); i++ ) {
			if ( abs( node->edges[i] ) == a2 ) {
				node->edges.RemoveIndex( i );
				break;
			}
		}
		if ( swapped ) {
			for ( int i = 0; i < node->edges.Num(); i++ ) {
				if ( abs( node->edges[i] ) == a1 ) {
					node->edges[i] = -node->edges[i];
					break;
				}
			}
		}
	}
	UnlinkEdge( a2 );
	edges[a2].nodes[0] = NULL;
	edges[a2].nodes[1] = NULL;
	return true;
}

void jaAASEdgeBSP::MergeColinearNode( jaAASBSPNode *node, const float up[3], float normalEpsilon, float lineEpsilon ) {
	for ( ; node != NULL; node = node->children[1] ) {
		for ( int i = 0; i < node->edges.Num(); i++ ) {
			int j = ( i + 1 ) % node->edges.Num();
			if ( MergeColinear( node->edges[i], node->edges[j], up, normalEpsilon, lineEpsilon ) ) {
				numMergedColinearEdges++;
				i--;
			}
		}
		MergeColinearNode( node->children[0], up, normalEpsilon, lineEpsilon );
	}
}

void jaAASEdgeBSP::MergeColinearEdges( const float up[3], float normalEpsilon, float lineEpsilon ) {
	JA_AASLog( "[Merging Colinear Edges]\n" );
	MergeColinearNode( root, up, normalEpsilon, lineEpsilon );
	JA_AASLog( "%6d edges merged\n", numMergedColinearEdges );
}

void jaAASEdgeBSP::ClearEdgeNode( int signedEdge ) {
	int e = abs( signedEdge );
	edges[e].nodes[signedEdge < 0 ? 1 : 0] = NULL;
	if ( edges[e].nodes[0] == NULL && edges[e].nodes[1] == NULL ) {
		UnlinkEdge( e );
	}
}

void jaAASEdgeBSP::RemoveBackTracks() {
	for ( int ni = 0; ni < nodes.Num(); ni++ ) {
		jaAASBSPNode *node = nodes[ni];
		if ( node->type != 2 ) {
			continue;
		}
		while ( node->edges.Num() > 2 ) {
			int n = node->edges.Num();
			int stop = n;
			for ( int i = 0; i < n; i++ ) {
				int j = ( i + 1 ) % n;
				int ei = node->edges[i];
				int ej = node->edges[j];
				if ( edges[abs( ei )].verts[ei < 0 ? 1 : 0] != edges[abs( ej )].verts[ej < 0 ? 0 : 1] ) {
					continue;
				}
				ClearEdgeNode( ei );
				ClearEdgeNode( ej );
				node->edges.RemoveIndex( i < j ? j : i );
				node->edges.RemoveIndex( i < j ? i : j );
				stop = i;
				break;
			}
			if ( stop >= node->edges.Num() ) {
				break;
			}
		}
	}
}

bool jaAASEdgeBSP::HasDuplicateEdge( int e ) const {
	int n = 0;
	for ( int o = firstVertexEdges[edges[e].verts[0]]; o != 0; o = firstVertexEdgeChain[o] ) {
		if ( edges[o].verts[1] == edges[e].verts[1] ) {
			n++;
		}
	}
	return n > 1;
}

void jaAASEdgeBSP::CollapseFloors() {
	for ( int ni = 0; ni < nodes.Num(); ni++ ) {
		jaAASBSPNode *node = nodes[ni];
		if ( node->type != 2 ) {
			continue;
		}
		int n = node->edges.Num();
		if ( n > 2 ) {
			int i;
			for ( i = 0; i < node->edges.Num(); i++ ) {
				if ( !HasDuplicateEdge( i ) ) {
					break;
				}
			}
			if ( i < node->edges.Num() ) {
				continue;
			}
		}
		for ( int i = 0; i < node->edges.Num(); i++ ) {
			int f = edges[abs( node->edges[i] )].flags;
			for ( int j = 0; j < node->edges.Num(); j++ ) {
				edges[abs( node->edges[j] )].flags |= f;
			}
		}
		for ( int i = 0; i < node->edges.Num(); i++ ) {
			ClearEdgeNode( node->edges[i] );
		}
		node->edges.Clear();
		delete node->surface;
		node->surface = NULL;
		jaAASBSPNode *removed = NULL;
		jaAASBSPNode *parent = node->parent;
		if ( parent->children[1] == node ) {
			jaAASBSPNode *gp = parent->parent;
			removed = gp;
			parent->height = gp->height;
			jaAASBSPNode *ggp = gp->parent;
			ggp->children[ggp->children[1] == gp ? 1 : 0] = parent;
			parent->children[1] = gp->children[1];
			parent->children[1]->parent = parent;
			parent->parent = gp->parent;
		} else {
			jaAASBSPNode *gp = parent->parent;
			if ( gp->type == 0 ) {
				parent->children[0] = NULL;
			} else {
				gp->children[gp->children[1] == parent ? 1 : 0] = parent->children[1];
				parent->children[1]->parent = parent->parent;
				removed = parent;
			}
		}
		int last = nodes.Num() - 1;
		nodes[ni] = nodes[last];
		nodes.SetNum( last, false );
		int next = ni - 1;
		if ( removed != NULL ) {
			int ri = nodes.FindIndex( removed );
			if ( ri != -1 ) {
				last = nodes.Num() - 1;
				nodes[ri] = nodes[last];
				nodes.SetNum( last, false );
			}
			delete removed->surface;
			removed->surface = NULL;
			removed->edges.Clear();
			if ( ri <= next ) {
				next = ni - 2;
			}
			dead.Append( removed );
		}
		dead.Append( node );
		ni = next;
		numCollapsedFloors++;
	}
}

void jaAASEdgeBSP::CleanFloors() {
	JA_AASLog( "[Cleaning Floors]\n" );
	RemoveBackTracks();
	CollapseFloors();
	MergeDuplicateEdges();
	JA_AASLog( "%6d floors collapsed\n", numCollapsedFloors );
}

jaAASBSPNode *jaAASEdgeBSP::OtherNode( int signedEdge ) const {
	return edges[abs( signedEdge )].nodes[signedEdge < 0 ? 0 : 1];
}

static void JA_AASFixDegenerateNormal( float n[3] ) {
	idVec3 v( n[0], n[1], n[2] );
	v.FixDegenerateNormal();
	n[0] = v[0];
	n[1] = v[1];
	n[2] = v[2];
}

bool jaAASEdgeBSP::CanMergeFloors( jaAASBSPNode *a, jaAASBSPNode *b, float epsilon ) const {
	if ( a == b ) {
		return false;
	}
	int n = a->edges.Num();
	if ( n < 1 ) {
		return false;
	}
	int entry = 0;
	int exit = 0;
	for ( int i = 0; i < n; i++ ) {
		int e = a->edges[i];
		int f = a->edges[( i + 1 ) % n];
		if ( OtherNode( e ) == b ) {
			if ( OtherNode( f ) != b ) {
				if ( exit != 0 ) {
					return false;
				}
				exit = f;
			}
		} else if ( OtherNode( f ) == b ) {
			if ( entry != 0 ) {
				return false;
			}
			entry = e;
		}
	}
	if ( entry == 0 || exit == 0 ) {
		return false;
	}
	const float *s0 = vertices[edges[abs( entry )].verts[entry < 0 ? 1 : 0]].ToFloatPtr();
	const float *s1 = vertices[edges[abs( entry )].verts[entry < 0 ? 0 : 1]].ToFloatPtr();
	const float *t0 = vertices[edges[abs( exit )].verts[exit < 0 ? 1 : 0]].ToFloatPtr();
	const float *t1 = vertices[edges[abs( exit )].verts[exit < 0 ? 0 : 1]].ToFloatPtr();
	float d1[3] = { s0[0] - s1[0], s0[1] - s1[1], s0[2] - s1[2] };
	float d2[3] = { t0[0] - t1[0], t0[1] - t1[1], t0[2] - t1[2] };
	JA_AASNormalizeFloat( d1 );
	JA_AASNormalizeFloat( d2 );
	const float *up = normal;
	if ( fabsl( ( (long double)d1[1] * up[1] + (long double)d1[0] * up[0] ) + (long double)d1[2] * up[2] ) > 0.9L ) {
		return false;
	}
	if ( fabsl( ( (long double)up[2] * d2[2] + (long double)up[0] * d2[0] ) + (long double)up[1] * d2[1] ) > 0.9L ) {
		return false;
	}
	float n1[3], n2[3];
	n1[0] = (float)( (long double)up[1] * d1[2] - (long double)up[2] * d1[1] );
	n1[1] = (float)( (long double)up[2] * d1[0] - (long double)up[0] * d1[2] );
	n1[2] = (float)( (long double)d1[1] * up[0] - (long double)up[1] * d1[0] );
	JA_AASNormalizeFloat( n1 );
	JA_AASFixDegenerateNormal( n1 );
	n2[0] = (float)( (long double)d2[2] * up[1] - (long double)d2[1] * up[2] );
	n2[1] = (float)( (long double)d2[0] * up[2] - (long double)up[0] * d2[2] );
	n2[2] = (float)( (long double)up[0] * d2[1] - (long double)d2[0] * up[1] );
	JA_AASNormalizeFloat( n2 );
	JA_AASFixDegenerateNormal( n2 );
	long double dd1 = -( ( (long double)n1[1] * s0[1] + (long double)s0[0] * n1[0] ) + (long double)s0[2] * n1[2] );
	long double dd2 = -( ( (long double)n2[2] * t0[2] + (long double)n2[1] * t0[1] ) + (long double)t0[0] * n2[0] );
	for ( int i = 0; i < b->edges.Num(); i++ ) {
		int g = b->edges[i];
		const float *v = vertices[edges[abs( g )].verts[g < 0 ? 0 : 1]].ToFloatPtr();
		long double x = ( ( (long double)v[2] * n1[2] + (long double)v[0] * n1[0] ) + (long double)v[1] * n1[1] ) + dd1;
		if ( x < -epsilon ) {
			return false;
		}
		x = ( ( (long double)v[2] * n2[2] + (long double)v[0] * n2[0] ) + (long double)v[1] * n2[1] ) + dd2;
		if ( x < -epsilon ) {
			return false;
		}
	}
	return true;
}

void jaAASEdgeBSP::ExtractSharedEdges( jaAASBSPNode *a, jaAASBSPNode *b, idList<int> &shared ) {
	int n = a->edges.Num();
	int before = -1;
	int after = -1;
	for ( int i = 0; i < n; i++ ) {
		int e = a->edges[i];
		int f = a->edges[( i + 1 ) % n];
		if ( OtherNode( e ) == b ) {
			if ( OtherNode( f ) != b ) {
				after = ( i + 1 ) % n;
			}
		} else if ( OtherNode( f ) == b ) {
			before = i;
		}
	}
	int k = before;
	for ( int c = 0; c < n; c++ ) {
		k++;
		if ( k % n == after ) {
			break;
		}
		int e = abs( a->edges[k % n] );
		if ( shared.FindIndex( e ) == -1 ) {
			shared.Append( e );
		}
	}
	idList<int> kept;
	for ( int c = 0; c < n; c++ ) {
		int idx = ( after + c ) % n;
		kept.Append( a->edges[idx] );
		if ( idx == before ) {
			break;
		}
	}
	a->edges = kept;
}

void jaAASEdgeBSP::ReplaceNode( jaAASBSPNode *node, const float b[6], jaAASBSPNode *from, jaAASBSPNode *to ) {
	while ( node != NULL ) {
		if ( node->children[0] == from ) {
			node->children[0] = to;
		}
		if ( node->children[1] == from ) {
			node->children[1] = to;
		}
		if ( node->children[0] == NULL && node->children[1] == NULL ) {
			return;
		}
		jaAASBSPNode *front = node->children[0];
		float c[3];
		c[0] = (float)( b[0] + b[3] ) * 0.5f;
		c[1] = (float)( b[4] + b[1] ) * 0.5f;
		c[2] = (float)( b[5] + b[2] ) * 0.5f;
		const double *pl = node->plane;
		long double d = ( ( (long double)c[1] * pl[1] + (long double)c[0] * pl[0] ) + (long double)c[2] * pl[2] ) + pl[3];
		long double r = ( fabsl( ( (long double)b[3] - c[0] ) * pl[0] ) + fabsl( ( (long double)b[4] - c[1] ) * pl[1] ) ) + fabsl( ( (long double)b[5] - c[2] ) * pl[2] );
		if ( d - r > 0.10000000149011612L ) {
			node = front;
		} else if ( !( -0.10000000149011612L <= d + r ) ) {
			node = node->children[1];
		} else {
			ReplaceNode( front, b, from, to );
			node = node->children[1];
		}
	}
}

static void JA_AASBuildVertexHash( const jaAASSurface &s, idList<int> &heads, idList<int> &chain ) {
	heads.Clear();
	chain.Clear();
	for ( int i = 0; i < s.verts.Num(); i++ ) {
		const jaAASSurfVert &v = s.verts[i];
		if ( !( v.flags & 1 ) ) {
			continue;
		}
		if ( heads.Num() == 0 ) {
			JA_AASListSetNum( heads, 1024 );
			memset( heads.Ptr(), 0xff, 1024 * sizeof( int ) );
		}
		if ( chain.Num() <= i ) {
			int old = chain.Num();
			JA_AASListGrow( chain, i + 1 );
			memset( chain.Ptr() + old, 0xff, ( i + 1 - old ) * sizeof( int ) );
		}
		int key = ( (int)v.xyz[2] + (int)v.xyz[1] + (int)v.xyz[0] ) & 0x3ff;
		chain[i] = heads[key];
		heads[key] = i;
	}
}

void jaAASEdgeBSP::MergeFloorPair( jaAASBSPNode *a, jaAASBSPNode *b ) {
	idList<int> shared;
	ExtractSharedEdges( a, b, shared );
	ExtractSharedEdges( b, a, shared );
	for ( int i = 0; i < shared.Num(); i++ ) {
		UnlinkEdge( shared[i] );
		edges[shared[i]].nodes[0] = NULL;
		edges[shared[i]].nodes[1] = NULL;
	}
	for ( int i = 0; i < b->edges.Num(); i++ ) {
		a->edges.Append( b->edges[i] );
	}
	for ( int i = 0; i < a->edges.Num(); i++ ) {
		int e = a->edges[i];
		edges[abs( e )].nodes[e < 0 ? 1 : 0] = a;
	}
	idList<int> heads, chain;
	JA_AASBuildVertexHash( *a->surface, heads, chain );
	a->surface->Append( *b->surface, heads, chain, true, true );
	for ( int i = 0; i < 3; i++ ) {
		if ( b->cullBounds[i] <= a->cullBounds[i] ) {
			a->cullBounds[i] = b->cullBounds[i];
		}
		if ( a->cullBounds[i + 3] <= b->cullBounds[i + 3] ) {
			a->cullBounds[i + 3] = b->cullBounds[i + 3];
		}
	}
	a->flags &= b->flags;
	ReplaceNode( root, b->cullBounds, b, a );
	int bi = nodes.FindIndex( b );
	if ( bi != -1 ) {
		int last = nodes.Num() - 1;
		nodes[bi] = nodes[last];
		nodes.SetNum( last, false );
	}
	delete b->surface;
	b->surface = NULL;
	b->edges.Clear();
	dead.Append( b );
}

void jaAASEdgeBSP::MergeFloorPairs( float epsilon ) {
	bool changed;
	do {
		changed = false;
		for ( int e = 1; e < edges.Num(); e++ ) {
			jaAASBSPNode *a = edges[e].nodes[0];
			jaAASBSPNode *b = edges[e].nodes[1];
			if ( a == NULL || b == NULL ) {
				continue;
			}
			if ( ( ( a->flags ^ b->flags ) & ~0x10 ) != 0 ) {
				continue;
			}
			if ( CanMergeFloors( a, b, epsilon ) && CanMergeFloors( b, a, epsilon ) ) {
				MergeFloorPair( a, b );
				numPairwiseMergedFloors++;
				changed = true;
			}
		}
	} while ( changed );
}

void jaAASEdgeBSP::MergeFloors( float epsilon ) {
	JA_AASLog( "[Merging Floors]\n" );
	MergeFloorPairs( epsilon );
	JA_AASLog( "%6d pairs merged\n", numPairwiseMergedFloors );
	idList<jaAASBSPNode *> list;
	for ( int pass = 0; pass < 2; pass++ ) {
		for ( int i = 0; i < nodes.Num(); i++ ) {
			jaAASBSPNode *node = nodes[i];
			if ( node->type != 2 || node->edges.Num() <= 0 ) {
				continue;
			}
			if ( TryThreeTwo( node, list, epsilon ) ) {
				numThreeTwoMergedFloors++;
				RepairAfterThreeTwo( list, epsilon );
			}
		}
	}
	JA_AASLog( "%6d three-two merged\n", numThreeTwoMergedFloors );
	JA_AASLog( "%6d pairs after three-two merged\n", numPairwiseAfterThreeTwoMergedFloors );
	JA_AASLog( "%6d floors merged\n", numPairwiseMergedFloors + numThreeTwoMergedFloors + numPairwiseAfterThreeTwoMergedFloors );
	JA_AASLog( "%6d nodes pruned\n", numPrunedNodes );
}

struct jaAASWindings {
	idList<jaAASFloorSeq>		seqs;
	idList<jaAASFloorEdge *>	pool;
	idList<int>					shared;

								~jaAASWindings() { pool.DeleteContents( true ); }
};

static bool JA_AASFindJoin( const idList<jaAASFloorSeq> &seqs, int i, int &j, jaAASFloorEdge *&a, jaAASFloorEdge *&b ) {
	for ( j = i + 1; j < seqs.Num(); j++ ) {
		for ( a = seqs[i].first; a != NULL; a = a->next ) {
			for ( b = seqs[j].first; b != NULL; b = b->next ) {
				if ( a->verts[1] == b->verts[0] ) {
					return true;
				}
			}
		}
	}
	return false;
}

static void JA_AASChainByVertex( idList<jaAASFloorSeq> &seqs ) {
	if ( seqs.Num() == 1 ) {
		return;
	}
	for ( int i = 0; i < seqs.Num() - 1; i++ ) {
		int j;
		jaAASFloorEdge *a, *b;
		if ( !JA_AASFindJoin( seqs, i, j, a, b ) ) {
			continue;
		}
		jaAASFloorEdge *tail = b;
		while ( tail->next != NULL ) {
			tail = tail->next;
		}
		jaAASFloorEdge *p = seqs[j].first;
		tail->next = p;
		jaAASFloorEdge *prev = tail;
		while ( p != b ) {
			prev = p;
			p = p->next;
		}
		prev->next = a->next;
		a->next = b;
		seqs[i].numEdges += seqs[j].numEdges;
		seqs.RemoveIndex( j );
		i--;
	}
}

static void JA_AASBuildWindings( const jaAASEdgeBSP &bsp, jaAASBSPNode *const floors[3], jaAASWindings &w ) {
	for ( int k = 0; k < 3; k++ ) {
		jaAASBSPNode *f = floors[k];
		for ( int i = 0; i < f->edges.Num(); i++ ) {
			int e = f->edges[i];
			int ae = abs( e );
			jaAASBSPNode *other = bsp.edges[ae].nodes[e < 0 ? 0 : 1];
			if ( other == floors[( k + 1 ) % 3] || other == floors[( k + 2 ) % 3] ) {
				if ( w.shared.FindIndex( ae ) == -1 ) {
					w.shared.Append( ae );
				}
				continue;
			}
			jaAASFloorEdge *fe = new jaAASFloorEdge;
			fe->verts[0] = bsp.edges[ae].verts[e < 0 ? 1 : 0];
			fe->verts[1] = bsp.edges[ae].verts[e < 0 ? 0 : 1];
			fe->edgeNum = e;
			fe->next = NULL;
			fe->isVertical = false;
			w.pool.Append( fe );
			jaAASFloorSeq seq;
			seq.first = fe;
			seq.last = fe;
			seq.numEdges = 1;
			seq.isClosed = false;
			w.seqs.Append( seq );
		}
	}
	JA_AASChainSequences( w.seqs );
}

jaAASBSPNode *jaAASEdgeBSP::OwnerNode( int signedEdge ) const {
	return edges[abs( signedEdge )].nodes[signedEdge < 0 ? 1 : 0];
}

void jaAASEdgeBSP::EdgeStartPos( int e, float out[3] ) const {
	const idVec3 &v = vertices[edges[abs( e )].verts[e < 0 ? 1 : 0]];
	out[0] = v[0];
	out[1] = v[1];
	out[2] = v[2];
}

void jaAASEdgeBSP::EdgeEndPos( int e, float out[3] ) const {
	const idVec3 &v = vertices[edges[abs( e )].verts[e < 0 ? 0 : 1]];
	out[0] = v[0];
	out[1] = v[1];
	out[2] = v[2];
}

void jaAASEdgeBSP::EdgeVerticalPlane( int e, double plane[4] ) const {
	float s[3], t[3];
	EdgeStartPos( e, s );
	EdgeEndPos( e, t );
	float d[3] = { s[0] - t[0], s[1] - t[1], s[2] - t[2] };
	JA_AASNormalizeFloat( d );
	const float *up = normal;
	plane[0] = (double)( (long double)d[2] * up[1] - (long double)d[1] * up[2] );
	plane[1] = (double)( (long double)d[0] * up[2] - (long double)up[0] * d[2] );
	long double nz = (long double)up[0] * d[1] - (long double)d[0] * up[1];
	plane[2] = (double)nz;
	long double len = (double)sqrtl( ( (long double)plane[0] * plane[0] + (long double)plane[1] * plane[1] ) + nz * nz );
	if ( !( len >= (long double)1.1920929e-07f ) ) {
		plane[3] = (double)-( ( (long double)s[2] * plane[2] + (long double)s[1] * plane[1] ) + (long double)s[0] * plane[0] );
		return;
	}
	long double inv = 1.0L / len;
	long double n0 = plane[0] * inv;
	long double n1 = plane[1] * inv;
	long double n2 = plane[2] * inv;
	plane[0] = (double)n0;
	plane[1] = (double)n1;
	plane[2] = (double)n2;
	plane[3] = (double)-( ( (long double)s[1] * n1 + (long double)s[0] * n0 ) + (long double)s[2] * n2 );
}

void jaAASEdgeBSP::ClassifyNode( jaAASBSPNode *node, const double plane[4], idList<double> &dists, idList<int> &sides, int counts[3] ) const {
	int n = node->edges.Num();
	JA_AASListSetNum( dists, n + 1 );
	JA_AASListSetNum( sides, n + 1 );
	counts[0] = counts[1] = counts[2] = 0;
	for ( int i = 0; i < n; i++ ) {
		float p[3];
		EdgeStartPos( node->edges[i], p );
		long double d = JA_AASPlaneDistX( p, plane );
		int hi = ( d + 0.10000000149011612 ) < 0.0L ? 1 : 0;
		int lo = ( d - 0.10000000149011612 ) < 0.0L ? 1 : 0;
		int side = ( ( lo ^ hi ) << 1 ) | hi;
		dists[i] = (double)d;
		sides[i] = side;
		counts[side]++;
	}
	if ( n > 0 ) {
		dists[n] = dists[0];
		sides[n] = sides[0];
	}
}

bool jaAASEdgeBSP::SideRatio( jaAASBSPNode *node, const double plane[4], float *ratio ) const {
	idList<double> dists;
	idList<int> sides;
	int counts[3];
	ClassifyNode( node, plane, dists, sides, counts );
	float mn = 1e30f;
	float mx = -1e30f;
	for ( int i = 0; i < node->edges.Num(); i++ ) {
		float d = (float)dists[i];
		if ( d < mn ) {
			mn = d;
		}
		if ( mx < d ) {
			mx = d;
		}
	}
	if ( counts[1] == 0 ) {
		*ratio = -1.0f;
		return false;
	}
	float nm = -mn;
	float lo = ( nm < mx ) ? nm : mx;
	float hi = ( mx < nm ) ? nm : mx;
	*ratio = lo / hi;
	return true;
}

static int JA_AASSplitClass( const idList<int> &sides, int n, const int counts[3] ) {
	if ( counts[0] == 0 ) {
		return counts[1] != 0 ? 1 : 2;
	}
	if ( counts[1] == 0 ) {
		return 0;
	}
	int crossings = 0;
	for ( int i = 0; i < n; i++ ) {
		int a = sides[i];
		int b = sides[i + 1];
		if ( ( b != a && ( ( b | a ) & 2 ) == 0 ) || ( a == 2 && b != 2 ) ) {
			crossings++;
		}
	}
	if ( n > 0 && crossings == 2 ) {
		return 3;
	}
	return counts[0] <= counts[1] ? 1 : 0;
}

int jaAASEdgeBSP::SplitFloorNode( jaAASBSPNode *node, const double plane[4], jaAASBSPNode **newNode ) {
	if ( newNode != NULL ) {
		*newNode = NULL;
	}
	idList<double> dists;
	idList<int> sides;
	int counts[3];
	ClassifyNode( node, plane, dists, sides, counts );
	if ( counts[2] > 2 ) {
		return counts[0] <= counts[1] ? 1 : 0;
	}
	int r = JA_AASSplitClass( sides, node->edges.Num(), counts );
	if ( r != 3 ) {
		return r;
	}
	for ( int i = 0; i < node->edges.Num(); i++ ) {
		int a = sides[i];
		int b = sides[i + 1];
		if ( a == b || ( ( a | b ) & 2 ) != 0 ) {
			continue;
		}
		int e = node->edges[i];
		int ae = abs( e );
		int vs = edges[ae].verts[e < 0 ? 1 : 0];
		int ve = edges[ae].verts[e < 0 ? 0 : 1];
		const float *ps = vertices[vs].ToFloatPtr();
		const float *pe = vertices[ve].ToFloatPtr();
		float t = (float)( (long double)dists[i] / ( (long double)dists[i] - (long double)dists[i + 1] ) );
		float p[3];
		p[0] = t * ( pe[0] - ps[0] ) + ps[0];
		p[1] = ( pe[1] - ps[1] ) * t + ps[1];
		p[2] = ps[2] + t * ( pe[2] - ps[2] );
		int v = FindVertex( p, 0.1f );
		JA_AASListGrow( firstVertexEdges, vertices.Num() + 1 );
		JA_AASListGrow( secondVertexEdges, vertices.Num() + 1 );
		if ( v == vs ) {
			counts[sides[i]]--;
			counts[2]++;
			sides[i] = 2;
		} else if ( v == ve ) {
			counts[sides[i + 1]]--;
			counts[2]++;
			sides[i + 1] = 2;
		} else {
			SplitEdgeAtVertex( ae, v );
			i++;
			dists.Insert( 0.0, i );
			sides.Insert( 2, i );
		}
	}
	r = JA_AASSplitClass( sides, node->edges.Num(), counts );
	if ( r != 3 ) {
		return r;
	}
	jaAASSurface *front, *back;
	r = node->surface->Split( plane, 0.1f, true, &front, &back, NULL, NULL );
	if ( r != 3 ) {
		return r;
	}
	delete node->surface;
	node->surface = NULL;
	idList<int> old = node->edges;
	node->edges.SetNum( 0, false );
	int frontStart = 0;
	int backStart = 0;
	int frontLast = -1;
	int backLast = -1;
	jaAASBSPNode *nb = AllocNode();
	for ( int i = 0; i < old.Num(); i++ ) {
		int e = old[i];
		int ae = abs( e );
		int vs = edges[ae].verts[e < 0 ? 1 : 0];
		int ve = edges[ae].verts[e < 0 ? 0 : 1];
		if ( sides[i] == 0 || sides[i + 1] == 0 ) {
			if ( node->edges.Num() > 0 && frontLast != vs ) {
				frontStart = node->edges.Num();
			}
			frontLast = ve;
			node->edges.Append( e );
			edges[ae].nodes[e < 0 ? 1 : 0] = node;
		} else {
			if ( nb->edges.Num() > 0 && backLast != vs ) {
				backStart = nb->edges.Num();
			}
			backLast = ve;
			nb->edges.Append( e );
			edges[ae].nodes[e < 0 ? 1 : 0] = nb;
		}
	}
	int fn = node->edges.Num();
	int bn = nb->edges.Num();
	int f0 = node->edges[( fn - 1 + frontStart ) % fn];
	int f1 = node->edges[frontStart];
	int b0 = nb->edges[( bn - 1 + backStart ) % bn];
	int b1 = nb->edges[backStart];
	int va = edges[abs( f0 )].verts[f0 < 0 ? 0 : 1];
	int vb = edges[abs( f1 )].verts[f1 < 0 ? 1 : 0];
	if ( va == edges[abs( b1 )].verts[b1 < 0 ? 1 : 0] && vb == edges[abs( b0 )].verts[b0 < 0 ? 0 : 1] ) {
		jaAASBSPEdge ne;
		ne.flags = 0;
		int signedNew;
		if ( vb < va ) {
			ne.verts[0] = vb;
			ne.verts[1] = va;
			ne.nodes[0] = nb;
			ne.nodes[1] = node;
			edges.Append( ne );
			signedNew = -( edges.Num() - 1 );
		} else {
			ne.verts[0] = va;
			ne.verts[1] = vb;
			ne.nodes[0] = node;
			ne.nodes[1] = nb;
			edges.Append( ne );
			signedNew = edges.Num() - 1;
		}
		LinkEdge( abs( signedNew ) );
		node->edges.Insert( signedNew, frontStart );
		nb->edges.Insert( -signedNew, backStart );
	}
	jaAASBSPNode *parent = AllocNode();
	ReplaceNode( root, node->cullBounds, node, parent );
	parent->parent = node->parent;
	parent->children[0] = node;
	parent->children[1] = nb;
	memcpy( parent->plane, plane, sizeof( parent->plane ) );
	parent->areaNum = 0;
	parent->type = 0;
	parent->flags = 0;
	node->parent = parent;
	node->surface = front;
	nb->parent = parent;
	memset( nb->plane, 0, sizeof( nb->plane ) );
	nb->surface = back;
	memcpy( nb->cullBounds, node->cullBounds, sizeof( nb->cullBounds ) );
	nb->areaNum = 0;
	nb->type = 2;
	nb->flags = node->flags;
	if ( newNode != NULL ) {
		*newNode = nb;
	}
	return 3;
}

bool jaAASEdgeBSP::MergeThreeFloors( jaAASBSPNode *a, jaAASBSPNode *b, jaAASBSPNode *c ) {
	jaAASBSPNode *floors[3] = { a, b, c };
	jaAASWindings w;
	JA_AASBuildWindings( *this, floors, w );
	if ( w.seqs.Num() != 1 ) {
		JA_AASChainByVertex( w.seqs );
		if ( w.seqs.Num() != 1 ) {
			return false;
		}
	}
	for ( int i = 0; i < w.shared.Num(); i++ ) {
		UnlinkEdge( w.shared[i] );
		edges[w.shared[i]].nodes[0] = NULL;
		edges[w.shared[i]].nodes[1] = NULL;
	}
	a->edges.SetNum( 0, false );
	for ( jaAASFloorEdge *fe = w.seqs[0].first; fe != NULL; fe = fe->next ) {
		a->edges.Append( fe->edgeNum );
	}
	for ( int i = 0; i < a->edges.Num(); i++ ) {
		int e = a->edges[i];
		edges[abs( e )].nodes[e < 0 ? 1 : 0] = a;
	}
	idList<int> heads, chain;
	JA_AASBuildVertexHash( *a->surface, heads, chain );
	a->surface->Append( *b->surface, heads, chain, true, true );
	a->surface->Append( *c->surface, heads, chain, true, true );
	for ( int k = 1; k < 3; k++ ) {
		jaAASBSPNode *o = floors[k];
		for ( int i = 0; i < 3; i++ ) {
			if ( o->cullBounds[i] <= a->cullBounds[i] ) {
				a->cullBounds[i] = o->cullBounds[i];
			}
			if ( a->cullBounds[i + 3] <= o->cullBounds[i + 3] ) {
				a->cullBounds[i + 3] = o->cullBounds[i + 3];
			}
		}
	}
	a->flags &= b->flags;
	a->flags &= c->flags;
	ReplaceNode( root, b->cullBounds, b, a );
	ReplaceNode( root, c->cullBounds, c, a );
	for ( int k = 1; k < 3; k++ ) {
		jaAASBSPNode *o = floors[k];
		int oi = nodes.FindIndex( o );
		if ( oi != -1 ) {
			int last = nodes.Num() - 1;
			nodes[oi] = nodes[last];
			nodes.SetNum( last, false );
		}
	}
	for ( int k = 1; k < 3; k++ ) {
		delete floors[k]->surface;
		floors[k]->surface = NULL;
		floors[k]->edges.Clear();
		dead.Append( floors[k] );
	}
	return true;
}

static jaAASFloorEdge *JA_AASNextEdge( jaAASFloorEdge *fe, const jaAASWindings &w ) {
	return fe->next != NULL ? fe->next : w.seqs[0].first;
}

static jaAASFloorEdge *JA_AASNextNonVertical( jaAASFloorEdge *fe, const jaAASWindings &w ) {
	do {
		fe = JA_AASNextEdge( fe, w );
	} while ( fe->isVertical );
	return fe;
}

bool jaAASEdgeBSP::ThreeTwo( jaAASBSPNode *a, jaAASBSPNode *b, jaAASBSPNode *c, idList<jaAASBSPNode *> &list, float epsilon ) {
	list.SetNum( 0, false );
	int fa = a->flags & ~0x10;
	if ( ( b->flags & ~0x10 ) != fa || ( c->flags & ~0x10 ) != fa ) {
		return false;
	}
	jaAASBSPNode *floors[3] = { a, b, c };
	jaAASWindings w;
	JA_AASBuildWindings( *this, floors, w );
	if ( w.seqs.Num() != 1 ) {
		return false;
	}
	const float *up = normal;
	for ( jaAASFloorEdge *fe = w.seqs[0].first; fe != NULL; fe = fe->next ) {
		float s[3], t[3];
		EdgeStartPos( fe->edgeNum, s );
		EdgeEndPos( fe->edgeNum, t );
		float d[3] = { s[0] - t[0], s[1] - t[1], s[2] - t[2] };
		JA_AASNormalizeFloat( d );
		float dot = (float)fabsl( ( (long double)d[2] * up[2] + (long double)d[1] * up[1] ) + (long double)d[0] * up[0] );
		fe->isVertical = 0.9 < dot;
	}
	idList<jaAASFloorEdge *> cand;
	for ( jaAASFloorEdge *fe = w.seqs[0].first; fe != NULL; fe = fe->next ) {
		if ( fe->isVertical ) {
			continue;
		}
		jaAASFloorEdge *nx = JA_AASNextNonVertical( fe, w );
		if ( OwnerNode( fe->edgeNum ) == OwnerNode( nx->edgeNum ) ) {
			continue;
		}
		double plane[4];
		EdgeVerticalPlane( fe->edgeNum, plane );
		float p[3];
		EdgeEndPos( nx->edgeNum, p );
		float d = (float)JA_AASPlaneDistX( p, plane );
		if ( -epsilon <= d ) {
			if ( !( d < epsilon ) ) {
				continue;
			}
			float va[3], vb[3], s0[3], s1[3];
			EdgeStartPos( fe->edgeNum, s0 );
			EdgeEndPos( fe->edgeNum, s1 );
			va[0] = s1[0] - s0[0];
			va[1] = s1[1] - s0[1];
			va[2] = s1[2] - s0[2];
			EdgeStartPos( nx->edgeNum, s0 );
			EdgeEndPos( nx->edgeNum, s1 );
			vb[0] = s1[0] - s0[0];
			vb[1] = s1[1] - s0[1];
			vb[2] = s1[2] - s0[2];
			float dot = (float)( ( (long double)vb[2] * va[2] + (long double)vb[0] * va[0] ) + (long double)vb[1] * va[1] );
			if ( !( dot < 0.0f ) ) {
				continue;
			}
		}
		cand.Append( fe );
	}
	if ( cand.Num() >= 3 ) {
		return false;
	}
	jaAASBSPNode *target = NULL;
	double plane[4];
	if ( cand.Num() == 1 ) {
		double p2[4], p4[4];
		EdgeVerticalPlane( cand[0]->edgeNum, p2 );
		jaAASFloorEdge *nx = JA_AASNextNonVertical( cand[0], w );
		EdgeVerticalPlane( nx->edgeNum, p4 );
		bool r1[3], r2[3];
		float q1[3], q2[3];
		for ( int k = 0; k < 3; k++ ) {
			r1[k] = SideRatio( floors[k], p2, &q1[k] );
			r2[k] = SideRatio( floors[k], p4, &q2[k] );
		}
		int n1 = (int)r1[0] + (int)r1[1] + (int)r1[2];
		int n2 = (int)r2[0] + (int)r2[1] + (int)r2[2];
		if ( n1 == 0 || n2 == 0 ) {
			return false;
		}
		int k1 = r1[0] ? 0 : ( r1[1] ? 1 : 2 );
		int k2 = r2[0] ? 0 : ( r2[1] ? 1 : 2 );
		float ratio1 = q1[k1];
		float ratio2 = q2[k2];
		if ( n1 == 1 && floors[k1] == OwnerNode( nx->edgeNum ) ) {
			memcpy( plane, p2, sizeof( plane ) );
			target = floors[k1];
		}
		if ( n2 == 1 && ( target == NULL || ratio1 < ratio2 ) && floors[k2] == OwnerNode( cand[0]->edgeNum ) ) {
			memcpy( plane, p4, sizeof( plane ) );
			target = floors[k2];
		}
		if ( target == NULL ) {
			return false;
		}
		for ( int i = 0; i < target->edges.Num(); i++ ) {
			int g = target->edges[i];
			jaAASBSPNode *o = OtherNode( g );
			if ( o != a && o != b && o != c ) {
				continue;
			}
			float p[3];
			EdgeEndPos( g, p );
			if ( (float)JA_AASPlaneDistX( p, plane ) < -epsilon ) {
				return false;
			}
		}
	} else if ( cand.Num() == 2 ) {
		jaAASFloorEdge *first = JA_AASNextEdge( cand[0], w );
		for ( jaAASFloorEdge *fe = first; fe != cand[1]; fe = JA_AASNextEdge( fe, w ) ) {
			if ( OwnerNode( fe->edgeNum ) != OwnerNode( first->edgeNum ) ) {
				jaAASFloorEdge *t = cand[0];
				cand[0] = cand[1];
				cand[1] = t;
				break;
			}
		}
		jaAASFloorEdge *c0 = cand[0];
		jaAASFloorEdge *fe = JA_AASNextEdge( c0, w );
		target = OwnerNode( fe->edgeNum );
		for ( ; fe != cand[1]; fe = JA_AASNextEdge( fe, w ) ) {
			if ( OwnerNode( fe->edgeNum ) != target ) {
				return false;
			}
		}
		float p0[3], p1[3];
		EdgeEndPos( c0->edgeNum, p0 );
		EdgeEndPos( cand[1]->edgeNum, p1 );
		float d[3] = { p0[0] - p1[0], p0[1] - p1[1], p0[2] - p1[2] };
		JA_AASNormalizeFloat( d );
		float dot = (float)fabsl( ( (long double)d[0] * up[0] + (long double)d[1] * up[1] ) + (long double)d[2] * up[2] );
		if ( !( dot <= 0.9f ) ) {
			return false;
		}
		plane[0] = (double)( (long double)d[2] * up[1] - (long double)d[1] * up[2] );
		plane[1] = (double)( (long double)d[0] * up[2] - (long double)up[0] * d[2] );
		plane[2] = (double)( (long double)up[0] * d[1] - (long double)up[1] * d[0] );
		long double len = (double)sqrtl( ( (long double)plane[0] * plane[0] + (long double)plane[1] * plane[1] ) + (long double)plane[2] * plane[2] );
		long double n0 = plane[0], n1 = plane[1], n2 = plane[2];
		if ( (long double)1.1920929e-07f <= len ) {
			long double inv = 1.0L / len;
			n0 = plane[0] * inv;
			n1 = plane[1] * inv;
			n2 = plane[2] * inv;
			plane[0] = (double)n0;
			plane[1] = (double)n1;
			plane[2] = (double)n2;
		}
		long double dd = -( ( (long double)p0[1] * n1 + (long double)p0[0] * n0 ) + (long double)p0[2] * n2 );
		plane[3] = (double)dd;
		for ( fe = JA_AASNextEdge( c0, w ); fe != cand[1]; fe = JA_AASNextEdge( fe, w ) ) {
			float p[3];
			EdgeEndPos( fe->edgeNum, p );
			float x = (float)( ( ( (long double)p[2] * n2 + (long double)p[0] * n0 ) + (long double)p[1] * n1 ) + dd );
			if ( -epsilon < x ) {
				return false;
			}
		}
		bool r[3];
		float q[3];
		for ( int k = 0; k < 3; k++ ) {
			r[k] = SideRatio( floors[k], plane, &q[k] );
		}
		if ( (int)r[0] + (int)r[1] + (int)r[2] != 1 ) {
			return false;
		}
		jaAASBSPNode *backFloor = r[0] ? a : ( r[1] ? b : c );
		if ( target != backFloor ) {
			return false;
		}
	}
	if ( target != NULL ) {
		jaAASBSPNode *nn;
		if ( SplitFloorNode( target, plane, &nn ) != 3 ) {
			return false;
		}
		list.Append( nn );
	}
	MergeThreeFloors( a, b, c );
	list.Append( a );
	return true;
}

bool jaAASEdgeBSP::TryThreeTwo( jaAASBSPNode *node, idList<jaAASBSPNode *> &list, float epsilon ) {
	idList<jaAASBSPNode *> nb;
	for ( int i = 0; i < node->edges.Num(); i++ ) {
		jaAASBSPNode *o = OtherNode( node->edges[i] );
		if ( o != NULL && nb.FindIndex( o ) == -1 ) {
			nb.Append( o );
		}
	}
	for ( int i = 0; i < nb.Num(); i++ ) {
		for ( int j = i + 1; j < nb.Num(); j++ ) {
			if ( ThreeTwo( node, nb[i], nb[j], list, epsilon ) ) {
				return true;
			}
		}
	}
	return false;
}

void jaAASEdgeBSP::RepairAfterThreeTwo( idList<jaAASBSPNode *> &list, float epsilon ) {
	for ( int c = 0; c < list.Num(); c++ ) {
		jaAASBSPNode *node = list[c];
		idList<jaAASBSPNode *> nb;
		for ( int i = 0; i < node->edges.Num(); i++ ) {
			jaAASBSPNode *o = OtherNode( node->edges[i] );
			if ( o != NULL && nb.FindIndex( o ) == -1 ) {
				nb.Append( o );
			}
		}
		for ( int i = 0; i < nb.Num(); i++ ) {
			jaAASBSPNode *o = nb[i];
			if ( ( node->flags & ~0x10 ) != ( o->flags & ~0x10 ) ) {
				continue;
			}
			if ( !CanMergeFloors( node, o, epsilon ) || !CanMergeFloors( o, node, epsilon ) ) {
				continue;
			}
			MergeFloorPair( node, o );
			int oi = list.FindIndex( o );
			if ( oi != -1 ) {
				list.RemoveIndex( oi );
			}
			numPairwiseAfterThreeTwoMergedFloors++;
			c--;
			break;
		}
	}
}

void jaAASEdgeBSP::CompactVertices() {
	idList<int> remap;
	JA_AASListSetNum( remap, vertices.Num() );
	for ( int i = 0; i < remap.Num(); i++ ) {
		remap[i] = -1;
	}
	for ( int e = 1; e < edges.Num(); e++ ) {
		if ( edges[e].nodes[0] != NULL || edges[e].nodes[1] != NULL ) {
			remap[edges[e].verts[0]] = 1;
			remap[edges[e].verts[1]] = 1;
		}
	}
	int n = 0;
	for ( int i = 0; i < vertices.Num(); i++ ) {
		if ( remap[i] < 0 ) {
			continue;
		}
		vertices[n] = vertices[i];
		remap[i] = n++;
	}
	vertices.SetNum( n, false );
	for ( int e = 1; e < edges.Num(); e++ ) {
		if ( edges[e].nodes[0] != NULL || edges[e].nodes[1] != NULL ) {
			edges[e].verts[0] = remap[edges[e].verts[0]];
			edges[e].verts[1] = remap[edges[e].verts[1]];
		}
	}
}

void jaAASEdgeBSP::AssignFloorColors( int numColors, int minDelta ) {
	unsigned int state = 0;
	for ( int ni = 0; ni < nodes.Num(); ni++ ) {
		jaAASBSPNode *node = nodes[ni];
		if ( node->edges.Num() <= 0 ) {
			continue;
		}
		int tries = 0;
		int i;
		do {
			int color = 0;
			if ( numColors != 0 ) {
				state = state * 0x10dcd + 1;
				color = (int)( (long long)( state & 0x7fff ) % (long long)numColors );
			}
			node->floorColor = color;
			for ( i = 0; i < node->edges.Num(); i++ ) {
				jaAASBSPNode *o = OtherNode( node->edges[i] );
				if ( o != NULL && o->floorColor >= 0 && abs( o->floorColor - color ) < minDelta ) {
					break;
				}
			}
		} while ( i < edges.Num() && ++tries < 100 );
	}
}

static int JA_AASNodeIndex( const jaAASEdgeBSP &bsp, const jaAASBSPNode *n ) {
	if ( n == NULL ) {
		return -1;
	}
	return bsp.nodes.FindIndex( const_cast<jaAASBSPNode *>( n ) );
}

void JA_AASDebugWriteBSP( const char *name, const jaAASEdgeBSP &bsp ) {
	const char *dir = getenv( "JA_AASDEBUG" );
	if ( dir == NULL ) {
		return;
	}
	idFile *f = fileSystem->OpenExplicitFileWrite( va( "%s/%s.bsp", dir, name ) );
	if ( f == NULL ) {
		return;
	}
	f->WriteInt( bsp.vertices.Num() );
	for ( int i = 0; i < bsp.vertices.Num(); i++ ) {
		f->Write( bsp.vertices[i].ToFloatPtr(), 12 );
	}
	f->WriteInt( bsp.edges.Num() );
	for ( int i = 0; i < bsp.edges.Num(); i++ ) {
		const jaAASBSPEdge &e = bsp.edges[i];
		f->WriteInt( e.flags );
		f->WriteInt( e.verts[0] );
		f->WriteInt( e.verts[1] );
		f->WriteInt( JA_AASNodeIndex( bsp, e.nodes[0] ) );
		f->WriteInt( JA_AASNodeIndex( bsp, e.nodes[1] ) );
	}
	f->WriteInt( bsp.nodes.Num() );
	idList<const jaAASSurface *> surfs;
	for ( int i = 0; i < bsp.nodes.Num(); i++ ) {
		const jaAASBSPNode *n = bsp.nodes[i];
		f->Write( n->plane, 32 );
		f->WriteInt( JA_AASNodeIndex( bsp, n->parent ) );
		f->WriteInt( JA_AASNodeIndex( bsp, n->children[0] ) );
		f->WriteInt( JA_AASNodeIndex( bsp, n->children[1] ) );
		f->WriteInt( n->surface != NULL ? 1 : 0 );
		f->Write( n->cullBounds, 24 );
		f->WriteInt( n->areaNum );
		f->WriteInt( n->floorColor );
		f->WriteInt( n->type );
		f->WriteInt( n->flags );
		f->Write( &n->height, 4 );
		f->WriteInt( n->nodeNum );
		f->WriteInt( n->edges.Num() );
		for ( int j = 0; j < n->edges.Num(); j++ ) {
			f->WriteInt( n->edges[j] );
		}
		if ( n->surface != NULL ) {
			surfs.Append( n->surface );
		}
	}
	fileSystem->CloseFile( f );
	JA_AASDebugWrite( va( "%s.bsp", name ), surfs.Ptr(), surfs.Num() );
}
