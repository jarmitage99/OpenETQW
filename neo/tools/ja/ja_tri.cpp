#include "tools/ja/ja_common.h"
#include "idlib/bv/Bounds.h"
#include "tools/ja/ja_tri.h"

#include <math.h>

static int JA_MeshCost( int numIndexes, const int *indexes ) {
	int cache[24];
	for ( int i = 0; i < 24; i++ ) {
		cache[i] = -1;
	}
	int fifo = 0, loads = 0;
	for ( int i = 0; i < numIndexes; i++ ) {
		int v = indexes[i];
		int j;
		for ( j = 0; j < 24; j++ ) {
			if ( cache[ ( j + fifo ) % 24 ] == v ) {
				break;
			}
		}
		if ( j == 24 ) {
			loads++;
			cache[ fifo % 24 ] = v;
			fifo++;
		}
	}
	return loads;
}

static void JA_OrderIndexesId( int numIndexes, int *indexes ) {
	if ( numIndexes <= 0 ) {
		return;
	}
	idList<int> old;
	old.SetNum( numIndexes );
	memcpy( old.Ptr(), indexes, numIndexes * sizeof( int ) );
	int numTris = numIndexes / 3;
	idList<bool> used;
	used.SetNum( numTris );
	memset( used.Ptr(), 0, numTris * sizeof( bool ) );
	int maxVert = 0;
	for ( int i = 0; i < numIndexes; i++ ) {
		maxVert = Max( maxVert, old[i] );
	}
	idList<int> head, next, tri;
	head.SetNum( maxVert + 1 );
	for ( int i = 0; i <= maxVert; i++ ) {
		head[i] = -1;
	}
	next.SetNum( numIndexes );
	tri.SetNum( numIndexes );
	for ( int i = 0; i < numIndexes; i++ ) {
		tri[i] = i / 3;
		next[i] = head[ old[i] ];
		head[ old[i] ] = i;
	}
	int numOut = 0;
	while ( numOut != numIndexes ) {
		int t;
		for ( t = 0; t < numTris; t++ ) {
			if ( !used[t] ) {
				break;
			}
		}
		if ( t == numTris ) {
			JA_Warning( "R_OrderIndexes: ran out of unused tris" );
			break;
		}
		int k;
		do {
			const int *base = &old[ t * 3 ];
			indexes[ numOut + 0 ] = base[0];
			indexes[ numOut + 1 ] = base[1];
			indexes[ numOut + 2 ] = base[2];
			numOut += 3;
			used[t] = true;
			for ( k = 0; k < 3; k++ ) {
				int v2 = base[ ( k + 1 ) % 3 ];
				int e;
				for ( e = head[ base[k] ]; e != -1; e = next[e] ) {
					int u = tri[e];
					if ( !used[u] && ( old[u * 3] == v2 || old[u * 3 + 1] == v2 || old[u * 3 + 2] == v2 ) ) {
						t = u;
						break;
					}
				}
				if ( e != -1 ) {
					break;
				}
			}
		} while ( k != 3 );
	}
	if ( JA_MeshCost( numOut, old.Ptr() ) < JA_MeshCost( numOut, indexes ) ) {
		memcpy( indexes, old.Ptr(), numOut * sizeof( int ) );
	}
}

struct jaVCacheVertex {
	int		maxActiveTris;
	int		numActiveTris;
	int		cacheTag;
	float	score;
	int *	tris;
};

static float JA_FindVertexScore( const jaVCacheVertex &v ) {
	if ( v.numActiveTris == 0 ) {
		return -1.0f;
	}
	float score = 0.0f;
	if ( v.cacheTag >= 0 ) {
		if ( v.cacheTag < 3 ) {
			score = 0.75f;
		} else {
			float s = (float)( 1.0 - (double)( v.cacheTag - 3 ) * 0.03448275849223137 );
			score = (float)pow( (double)s, 1.5 );
		}
	}
	float valence = (float)pow( (double)v.numActiveTris, -0.5 );
	return (float)( (double)valence + (double)valence + (double)score );
}

static int JA_FindBestTri( int numTris, const float *scores ) {
	int best = -1;
	float bestScore = 0.0f;
	for ( int i = 0; i < numTris; i++ ) {
		if ( scores[i] >= 0.0f && ( bestScore < scores[i] || best == -1 ) ) {
			bestScore = scores[i];
			best = i;
		}
	}
	return best;
}

void JA_OrderIndexes( int numIndexes, int *indexes ) {
	if ( numIndexes == 0 ) {
		return;
	}
	int maxVert = 0;
	for ( int i = 0; i < numIndexes; i++ ) {
		maxVert = Max( maxVert, indexes[i] );
	}
	int numVerts = maxVert + 1;
	int numTris = numIndexes / 3;
	idList<int> forsyth;
	forsyth.SetNum( numIndexes );
	idList<jaVCacheVertex> verts;
	verts.SetNum( numVerts );
	for ( int i = 0; i < numVerts; i++ ) {
		verts[i].maxActiveTris = 0;
		verts[i].numActiveTris = 0;
		verts[i].cacheTag = -1;
		verts[i].score = 0.0f;
		verts[i].tris = NULL;
	}
	idList<float> triScores;
	triScores.SetNum( Max( numTris, 1 ) );
	idList<int> triLists;
	triLists.SetNum( numIndexes );
	for ( int i = 0; i < numIndexes; i++ ) {
		verts[ indexes[i] ].maxActiveTris++;
	}
	int ofs = 0;
	for ( int i = 0; i < numVerts; i++ ) {
		verts[i].tris = triLists.Ptr() + ofs;
		ofs += verts[i].maxActiveTris;
	}
	for ( int i = 0; i < numIndexes; i++ ) {
		jaVCacheVertex &v = verts[ indexes[i] ];
		v.tris[ v.numActiveTris++ ] = i / 3;
	}
	for ( int i = 0; i < numVerts; i++ ) {
		verts[i].score = JA_FindVertexScore( verts[i] );
	}
	for ( int i = 0; i < numIndexes; i++ ) {
		int t = i / 3;
		if ( i % 3 == 0 ) {
			triScores[t] = 0.0f;
		}
		triScores[t] = verts[ indexes[i] ].score + triScores[t];
	}

	int cache[64];
	int entries = 0, maxEntries = 0;
	int numOut = 0;
	int best = JA_FindBestTri( numTris, triScores.Ptr() );
	while ( best != -1 ) {
		const int *tv = indexes + best * 3;
		for ( int k = 0; k < 3; k++ ) {
			int v = tv[k];
			int pos = verts[v].cacheTag;
			if ( pos == -1 ) {
				pos = entries++;
			}
			for ( ; pos > 0; pos-- ) {
				cache[pos] = cache[pos - 1];
			}
			cache[0] = v;
			if ( maxEntries < entries ) {
				maxEntries = entries;
			}
			for ( int i = 0; i < entries; i++ ) {
				verts[ cache[i] ].cacheTag = i;
			}
		}
		forsyth[ numOut + 0 ] = tv[0];
		forsyth[ numOut + 1 ] = tv[1];
		forsyth[ numOut + 2 ] = tv[2];
		numOut += 3;
		for ( int k = 0; k < 3; k++ ) {
			jaVCacheVertex &v = verts[ tv[k] ];
			for ( int i = 0; i < v.maxActiveTris; i++ ) {
				if ( v.tris[i] == best ) {
					v.tris[i] = -1;
					v.numActiveTris--;
				}
			}
		}
		triScores[best] = -1.0f;
		for ( int i = 0; i < entries; i++ ) {
			verts[ cache[i] ].cacheTag = i;
		}
		if ( entries > 32 ) {
			for ( int i = 32; i < entries; i++ ) {
				verts[ cache[i] ].cacheTag = -1;
			}
			entries = 32;
		}
		for ( int i = 0; i < entries; i++ ) {
			verts[ cache[i] ].score = JA_FindVertexScore( verts[ cache[i] ] );
		}
		int cand = -1;
		float candScore = 0.0f;
		for ( int c = 0; c < maxEntries; c++ ) {
			const jaVCacheVertex &v = verts[ cache[c] ];
			for ( int i = 0; i < v.maxActiveTris; i++ ) {
				int t = v.tris[i];
				if ( t == -1 ) {
					continue;
				}
				float s = 0.0f;
				s = verts[ indexes[t * 3 + 0] ].score + s;
				s = verts[ indexes[t * 3 + 1] ].score + s;
				s = verts[ indexes[t * 3 + 2] ].score + s;
				triScores[t] = s;
				if ( candScore < s || cand == -1 ) {
					cand = t;
					candScore = s;
				}
			}
		}
		best = cand;
		if ( best == -1 || triScores[best] < 1.0f ) {
			for ( int i = 0; i < numIndexes; i++ ) {
				int t = i / 3;
				if ( triScores[t] >= 0.0f ) {
					if ( i % 3 == 0 ) {
						triScores[t] = 0.0f;
					}
					triScores[t] = verts[ indexes[i] ].score + triScores[t];
				}
			}
			best = JA_FindBestTri( numTris, triScores.Ptr() );
		}
	}

	JA_OrderIndexesId( numIndexes, indexes );
	if ( JA_MeshCost( numIndexes, forsyth.Ptr() ) < JA_MeshCost( numIndexes, indexes ) ) {
		memcpy( indexes, forsyth.Ptr(), numIndexes * sizeof( int ) );
	}
}

struct jaSubdivTri {
	idBounds	bb;
	idVec3		mid;
	int			idx;
};

static int JA_TriCompare( const jaSubdivTri &a, const jaSubdivTri &b, int axis ) {
	if ( a.mid[axis] < b.mid[axis] ) {
		return -1;
	}
	if ( a.mid[axis] > b.mid[axis] ) {
		return 1;
	}
	return 0;
}

static void JA_MsvcQsort( jaSubdivTri *base, int num, int axis ) {
	if ( num < 2 ) {
		return;
	}
	int lostk[64], histk[64];
	int stkptr = 0;
	int lo = 0, hi = num - 1;
	for ( ;; ) {
		int size = hi - lo + 1;
		if ( size <= 8 ) {
			int h = hi;
			while ( h > lo ) {
				int mx = lo;
				for ( int p = lo + 1; p <= h; p++ ) {
					if ( JA_TriCompare( base[p], base[mx], axis ) > 0 ) {
						mx = p;
					}
				}
				idSwap( base[mx], base[h] );
				h--;
			}
		} else {
			int mid = lo + size / 2;
			if ( JA_TriCompare( base[lo], base[mid], axis ) > 0 ) {
				idSwap( base[lo], base[mid] );
			}
			if ( JA_TriCompare( base[lo], base[hi], axis ) > 0 ) {
				idSwap( base[lo], base[hi] );
			}
			if ( JA_TriCompare( base[mid], base[hi], axis ) > 0 ) {
				idSwap( base[mid], base[hi] );
			}
			int loguy = lo, higuy = hi;
			for ( ;; ) {
				if ( mid > loguy ) {
					do {
						loguy++;
					} while ( loguy < mid && JA_TriCompare( base[loguy], base[mid], axis ) <= 0 );
				}
				if ( mid <= loguy ) {
					do {
						loguy++;
					} while ( loguy <= hi && JA_TriCompare( base[loguy], base[mid], axis ) <= 0 );
				}
				do {
					higuy--;
				} while ( higuy > mid && JA_TriCompare( base[higuy], base[mid], axis ) > 0 );
				if ( higuy < loguy ) {
					break;
				}
				idSwap( base[loguy], base[higuy] );
				if ( mid == higuy ) {
					mid = loguy;
				}
			}
			higuy++;
			if ( mid < higuy ) {
				do {
					higuy--;
				} while ( higuy > mid && JA_TriCompare( base[higuy], base[mid], axis ) == 0 );
			}
			if ( mid >= higuy ) {
				do {
					higuy--;
				} while ( higuy > lo && JA_TriCompare( base[higuy], base[mid], axis ) == 0 );
			}
			if ( higuy - lo >= hi - loguy ) {
				if ( lo < higuy ) {
					lostk[stkptr] = lo;
					histk[stkptr] = higuy;
					stkptr++;
				}
				if ( loguy < hi ) {
					lo = loguy;
					continue;
				}
			} else {
				if ( loguy < hi ) {
					lostk[stkptr] = loguy;
					histk[stkptr] = hi;
					stkptr++;
				}
				if ( lo < higuy ) {
					hi = higuy;
					continue;
				}
			}
		}
		if ( --stkptr < 0 ) {
			return;
		}
		lo = lostk[stkptr];
		hi = histk[stkptr];
	}
}

static idBounds JA_CalcBB( const jaSubdivTri *tris, int start, int end ) {
	idBounds b;
	b[0].Set( 1e30f, 1e30f, 1e30f );
	b[1].Set( -1e30f, -1e30f, -1e30f );
	for ( int i = start; i < end; i++ ) {
		for ( int k = 0; k < 3; k++ ) {
			b[0][k] = b[0][k] < tris[i].bb[0][k] ? b[0][k] : tris[i].bb[0][k];
			b[1][k] = b[1][k] > tris[i].bb[1][k] ? b[1][k] : tris[i].bb[1][k];
		}
	}
	return b;
}

static double JA_SurfaceArea( const idBounds &b ) {
	float dx = b[1].x - b[0].x;
	float dy = b[1].y - b[0].y;
	float dz = b[1].z - b[0].z;
	return ( (double)dx * dy + (double)dz * dx ) + (double)dz * dy;
}

static int JA_Subdiv( idList<jaIndexTreeNode> &tree, jaSubdivTri *tris, int start, int end ) {
	int count = end - start;
	int me = tree.Num();
	tree.Alloc();
	idBounds bb = JA_CalcBB( tris, start, end );
	int kid0 = -1, kid1 = -1;
	if ( count > 300 ) {
		float d[3] = { bb[1].x - bb[0].x, bb[1].y - bb[0].y, bb[1].z - bb[0].z };
		int axis = d[0] < d[1] ? 1 : 0;
		if ( d[axis] < d[2] ) {
			axis = 2;
		}
		JA_MsvcQsort( tris + start, count, axis );

		float total = (float)( JA_SurfaceArea( bb ) * 2.0 );
		int mid = ( end + start ) / 2;
		int lo = mid - count / 3;
		int hi = mid + count / 3;
		idList<idBounds> rights;
		rights.SetNum( hi - lo );
		idBounds acc = JA_CalcBB( tris, hi, end );
		for ( int i = hi - 1; i >= lo; i-- ) {
			acc.AddBounds( tris[i].bb );
			rights[i - lo] = acc;
		}
		idBounds l = JA_CalcBB( tris, start, lo );
		int best = -1;
		float bestCost = 0.0f;
		for ( int i = lo; i < hi; i++ ) {
			if ( i > lo ) {
				l.AddBounds( tris[i - 1].bb );
			}
			const idBounds &r = rights[i - lo];
			float la = (float)( JA_SurfaceArea( l ) * 2.0 );
			double lc = (double)la * (double)( i - start ) / (double)total;
			float ra = (float)( JA_SurfaceArea( r ) * 2.0 );
			double rc = (double)ra * (double)( end - i ) / (double)total;
			float cost = (float)( lc + rc );
			if ( bestCost <= cost && best != -1 ) {
				continue;
			}
			bestCost = cost;
			best = i;
		}
		if ( bestCost <= (float)count ) {
			kid0 = JA_Subdiv( tree, tris, start, best );
			kid1 = JA_Subdiv( tree, tris, best, end );
		}
	}
	jaIndexTreeNode &n = tree[me];
	n.bounds = bb;
	n.firstIndex = start * 3;
	n.endIndex = end * 3;
	n.kids[0] = kid0;
	n.kids[1] = kid1;
	return me;
}

void JA_GenerateIndexTree( const idVec3 *xyz, int numIndexes, int *indexes, idList<jaIndexTreeNode> &tree ) {
	tree.Clear();
	if ( numIndexes < 0x385 ) {
		return;
	}
	int numTris = numIndexes / 3;
	idList<jaSubdivTri> tris;
	tris.SetNum( numTris );
	for ( int i = 0; i < numTris; i++ ) {
		jaSubdivTri &t = tris[i];
		t.idx = i;
		t.bb[0].Set( 1e30f, 1e30f, 1e30f );
		t.bb[1].Set( -1e30f, -1e30f, -1e30f );
		for ( int j = 0; j < 3; j++ ) {
			const idVec3 &p = xyz[ indexes[ i * 3 + j ] ];
			for ( int k = 0; k < 3; k++ ) {
				if ( p[k] <= t.bb[0][k] ) {
					t.bb[0][k] = p[k];
				}
				if ( t.bb[1][k] <= p[k] ) {
					t.bb[1][k] = p[k];
				}
			}
		}
		for ( int k = 0; k < 3; k++ ) {
			t.mid[k] = ( t.bb[0][k] + t.bb[1][k] ) * 0.5f;
		}
	}
	JA_Subdiv( tree, tris.Ptr(), 0, numTris );

	idList<int> old;
	old.SetNum( numIndexes );
	memcpy( old.Ptr(), indexes, numIndexes * sizeof( int ) );
	for ( int i = 0; i < numTris; i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			indexes[ i * 3 + j ] = old[ tris[i].idx * 3 + j ];
		}
	}
	for ( int i = 0; i < tree.Num(); i++ ) {
		if ( tree[i].kids[0] == -1 ) {
			JA_OrderIndexes( tree[i].endIndex - tree[i].firstIndex, indexes + tree[i].firstIndex );
		}
	}
}
