#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aassurf.h"
#include "idlib/hashing/MD5.h"
#include <math.h>

static const float AASSURF_NORMAL_EPSILON = 1.1920929e-07f;

static const int AASHEAP_GROUP_BLOCKS = 31;
static const int AASHEAP_STALE_FIRST = 0x84;
static const int AASHEAP_STALE_SIZE = 24;
static const int AASHEAP_ALIGNED_OFFSET = 16;

struct jaAASHeapGroup {
	bool			used[AASHEAP_GROUP_BLOCKS];
	unsigned char	stale[AASHEAP_GROUP_BLOCKS][AASHEAP_STALE_SIZE];
	int				numUsed;
	bool			detached;
};

static idList<jaAASHeapGroup *> jaAASHeapGroups;
static idList<int> jaAASHeapFreeGroups;
static int jaAASHeapCurrent = -1;

static thread_local jaAASHeapTrace *jaAASHeapTracing = NULL;

enum {
	AASHEAP_OP_ALLOC,
	AASHEAP_OP_ALLOC_SURFACE,
	AASHEAP_OP_FREE,
	AASHEAP_OP_STORE,
	AASHEAP_OP_STORE_STALE
};

static void JA_AASHeapPush( int value ) {
	idList<int> &ops = jaAASHeapTracing->ops;
	JA_AASListReserve( ops, ops.Num() + 1 );
	ops.Append( value );
}

static int JA_AASHeapTraceAlloc( int op, int size ) {
	JA_AASHeapPush( op );
	JA_AASHeapPush( size );
	return jaAASHeapTracing->numAllocs++;
}

void JA_AASResetSurfacePool() {
	jaAASHeapGroups.DeleteContents( true );
	jaAASHeapFreeGroups.Clear();
	jaAASHeapCurrent = -1;
}

void JA_AASHeapBeginTrace( jaAASHeapTrace *trace ) {
	trace->ops.SetNum( 0, false );
	trace->numAllocs = 0;
	jaAASHeapTracing = trace;
}

void JA_AASHeapEndTrace() {
	jaAASHeapTracing = NULL;
}

int JA_AASHeapAlloc( int size ) {
	int blockSize = ( ( size < 8 ? 8 : size ) + 8 + 7 ) & ~7;
	if ( blockSize <= 160 || blockSize > 176 ) {
		return -1;
	}
	if ( jaAASHeapTracing ) {
		return JA_AASHeapTraceAlloc( AASHEAP_OP_ALLOC, size );
	}
	if ( jaAASHeapCurrent < 0 ) {
		if ( jaAASHeapFreeGroups.Num() ) {
			jaAASHeapCurrent = jaAASHeapFreeGroups[jaAASHeapFreeGroups.Num() - 1];
			jaAASHeapFreeGroups.SetNum( jaAASHeapFreeGroups.Num() - 1, false );
		} else {
			jaAASHeapGroup *g = new jaAASHeapGroup;
			memset( g, 0, sizeof( *g ) );
			jaAASHeapCurrent = jaAASHeapGroups.Append( g );

		}
	}
	jaAASHeapGroup *g = jaAASHeapGroups[jaAASHeapCurrent];
	int i = 0;
	while ( g->used[i] ) {
		i++;
	}
	g->used[i] = true;
	g->numUsed++;
	int handle = jaAASHeapCurrent * AASHEAP_GROUP_BLOCKS + i;
	if ( g->numUsed == AASHEAP_GROUP_BLOCKS ) {
		g->detached = true;
		jaAASHeapCurrent = -1;
	}
	return handle;
}

int JA_AASHeapAllocAligned( int size ) {
	if ( size == 0 ) {
		return -1;
	}
	return JA_AASHeapAlloc( size + 20 );
}

void JA_AASHeapFree( int handle ) {
	if ( handle < 0 ) {
		return;
	}
	if ( jaAASHeapTracing ) {
		JA_AASHeapPush( AASHEAP_OP_FREE );
		JA_AASHeapPush( handle );
		return;
	}
	int gi = handle / AASHEAP_GROUP_BLOCKS;
	jaAASHeapGroup *g = jaAASHeapGroups[gi];
	g->used[handle % AASHEAP_GROUP_BLOCKS] = false;
	g->numUsed--;
	if ( g->detached && g->numUsed == 0 ) {
		g->detached = false;
		if ( jaAASHeapCurrent < 0 ) {
			jaAASHeapCurrent = gi;
		} else {
			jaAASHeapFreeGroups.Append( gi );
		}
	}
}

void JA_AASHeapStore( int handle, int offset, const void *data, int bytes ) {
	if ( handle < 0 ) {
		return;
	}
	int first = Max( offset, AASHEAP_STALE_FIRST );
	int last = Min( offset + bytes, AASHEAP_STALE_FIRST + AASHEAP_STALE_SIZE );
	if ( jaAASHeapTracing ) {
		if ( first >= last ) {
			return;
		}
		JA_AASHeapPush( AASHEAP_OP_STORE );
		JA_AASHeapPush( handle );
		JA_AASHeapPush( first );
		JA_AASHeapPush( last - first );
		int words[AASHEAP_STALE_SIZE / 4] = { 0 };
		memcpy( words, (const unsigned char *)data + first - offset, last - first );
		for ( int i = 0; i < ( last - first + 3 ) / 4; i++ ) {
			JA_AASHeapPush( words[i] );
		}
		return;
	}
	unsigned char *stale = jaAASHeapGroups[handle / AASHEAP_GROUP_BLOCKS]->stale[handle % AASHEAP_GROUP_BLOCKS];
	for ( int i = first; i < last; i++ ) {
		stale[i - AASHEAP_STALE_FIRST] = ( (const unsigned char *)data )[i - offset];
	}
}

void JA_AASHeapStoreAligned( int handle, int firstByte, const void *data, int bytes ) {
	JA_AASHeapStore( handle, AASHEAP_ALIGNED_OFFSET + firstByte, data, bytes );
}

void JA_AASHeapFreeAligned( int handle, const void *data, int bytes ) {
	JA_AASHeapStoreAligned( handle, 0, data, bytes );
	JA_AASHeapFree( handle );
}

void JA_AASHeapReplay( const jaAASHeapTrace &trace, idList<jaAASHeapStale> &stale ) {
	idList<int> handles;
	JA_AASListSetNum( handles, trace.numAllocs );
	JA_AASListSetNum( stale, trace.numAllocs );
	const int *ops = trace.ops.Ptr();
	int id = 0;
	int i = 0;
	while ( i < trace.ops.Num() ) {
		switch ( ops[i] ) {
			case AASHEAP_OP_ALLOC:
				handles[id++] = JA_AASHeapAlloc( ops[i + 1] );
				i += 2;
				break;
			case AASHEAP_OP_ALLOC_SURFACE: {
				int h = JA_AASHeapAlloc( ops[i + 1] );
				handles[id] = h;
				memcpy( stale[id].bytes, jaAASHeapGroups[h / AASHEAP_GROUP_BLOCKS]->stale[h % AASHEAP_GROUP_BLOCKS], AASHEAP_STALE_SIZE );
				id++;
				i += 2;
				break;
			}
			case AASHEAP_OP_FREE:
				JA_AASHeapFree( handles[ops[i + 1]] );
				i += 2;
				break;
			case AASHEAP_OP_STORE:
				JA_AASHeapStore( handles[ops[i + 1]], ops[i + 2], ops + i + 4, ops[i + 3] );
				i += 4 + ( ops[i + 3] + 3 ) / 4;
				break;
			default:
				JA_AASHeapStore( handles[ops[i + 1]], AASHEAP_STALE_FIRST, stale[ops[i + 2]].bytes, AASHEAP_STALE_SIZE );
				i += 3;
				break;
		}
	}
}

jaAASSurface::jaAASSurface( int granularity ) {
	this->granularity = granularity;
	userData = 0;
	hasTriInfo = false;
	boundsValid = false;
	if ( jaAASHeapTracing ) {
		heapHandle = JA_AASHeapTraceAlloc( AASHEAP_OP_ALLOC_SURFACE, 0xa4 );
		memset( bounds, 0, sizeof( bounds ) );
		boundsStale = heapHandle;
		return;
	}
	heapHandle = JA_AASHeapAlloc( 0xa4 );
	memcpy( bounds, jaAASHeapGroups[heapHandle / AASHEAP_GROUP_BLOCKS]->stale[heapHandle % AASHEAP_GROUP_BLOCKS], sizeof( bounds ) );
	boundsStale = -1;
}

jaAASSurface::~jaAASSurface() {
	if ( jaAASHeapTracing && boundsStale >= 0 ) {
		JA_AASHeapPush( AASHEAP_OP_STORE_STALE );
		JA_AASHeapPush( heapHandle );
		JA_AASHeapPush( boundsStale );
	} else {
		JA_AASHeapStore( heapHandle, AASHEAP_STALE_FIRST, bounds, sizeof( bounds ) );
	}
	JA_AASHeapFree( heapHandle );
}

void jaAASSurface::Swap( jaAASSurface &other ) {
	verts.Swap( other.verts );
	indexes.Swap( other.indexes );
	edges.Swap( other.edges );
	edgeIndexes.Swap( other.edgeIndexes );
	vertexEdges.Swap( other.vertexEdges );
	vertexEdgeChain.Swap( other.vertexEdgeChain );
	triInfo.Swap( other.triInfo );
	planes.Swap( other.planes );
	idSwap( userData, other.userData );
	for ( int i = 0; i < 6; i++ ) {
		idSwap( bounds[i], other.bounds[i] );
	}
	idSwap( hasTriInfo, other.hasTriInfo );
	idSwap( boundsValid, other.boundsValid );
	idSwap( boundsStale, other.boundsStale );
}

void jaAASSurface::Copy( const jaAASSurface &other ) {
	verts = other.verts;
	indexes = other.indexes;
	edges = other.edges;
	edgeIndexes = other.edgeIndexes;
	vertexEdges = other.vertexEdges;
	vertexEdgeChain = other.vertexEdgeChain;
	triInfo = other.triInfo;
	planes = other.planes;
	userData = other.userData;
	memcpy( bounds, other.bounds, sizeof( bounds ) );
	granularity = other.granularity;
	hasTriInfo = other.hasTriInfo;
	boundsValid = other.boundsValid;
	boundsStale = other.boundsStale;
}

template< class type >
static void JA_AASWriteList( idFile *f, const idList<type> &list ) {
	f->WriteInt( list.Num() );
	if ( list.Num() > 0 ) {
		f->Write( list.Ptr(), list.Num() * (int)sizeof( type ) );
	}
}

template< class type >
static bool JA_AASReadList( idFile *f, idList<type> &list ) {
	int num;
	if ( f->ReadInt( num ) != 4 || num < 0 ) {
		return false;
	}
	JA_AASListSetNum( list, num );
	if ( num > 0 && f->Read( list.Ptr(), num * (int)sizeof( type ) ) != num * (int)sizeof( type ) ) {
		return false;
	}
	return true;
}

void jaAASSurface::Write( idFile *f ) const {
	JA_AASWriteList( f, verts );
	JA_AASWriteList( f, indexes );
	JA_AASWriteList( f, edges );
	JA_AASWriteList( f, edgeIndexes );
	JA_AASWriteList( f, vertexEdges );
	JA_AASWriteList( f, vertexEdgeChain );
	JA_AASWriteList( f, triInfo );
	JA_AASWriteList( f, planes );
	for ( int i = 0; i < 6; i++ ) {
		f->WriteFloat( bounds[i] );
	}
	f->WriteInt( granularity );
	f->WriteBool( hasTriInfo );
	f->WriteBool( boundsValid );
}

bool jaAASSurface::Read( idFile *f ) {
	if ( !JA_AASReadList( f, verts ) || !JA_AASReadList( f, indexes ) || !JA_AASReadList( f, edges ) || !JA_AASReadList( f, edgeIndexes ) ) {
		return false;
	}
	if ( !JA_AASReadList( f, vertexEdges ) || !JA_AASReadList( f, vertexEdgeChain ) || !JA_AASReadList( f, triInfo ) || !JA_AASReadList( f, planes ) ) {
		return false;
	}
	for ( int i = 0; i < 6; i++ ) {
		f->ReadFloat( bounds[i] );
	}
	boundsStale = -1;
	f->ReadInt( granularity );
	f->ReadBool( hasTriInfo );
	f->ReadBool( boundsValid );
	return true;
}

unsigned int jaAASSurface::Checksum() const {
	unsigned int a = MD5_BlockChecksum( indexes.Ptr(), indexes.Num() * 4 );
	unsigned int b = MD5_BlockChecksum( verts.Ptr(), verts.Num() * 16 );
	return b ^ a;
}

bool JA_AASPointNearLine( const float a[3], const float b[3], const float p[3], float epsilon, float *distSqr ) {
	float d[3], v[3], w[3];
	for ( int i = 0; i < 3; i++ ) {
		d[i] = b[i] - a[i];
	}
	float lenSqr = (float)( ( (double)d[0] * d[0] + (double)d[1] * d[1] ) + (double)d[2] * d[2] );
	float epsSqr = epsilon * epsilon;
	if ( !( epsSqr <= lenSqr ) ) {
		return false;
	}
	for ( int i = 0; i < 3; i++ ) {
		v[i] = p[i] - a[i];
	}
	float dot = (float)( ( (double)v[0] * d[0] + (double)v[1] * d[1] ) + (double)v[2] * d[2] );
	float t = dot / lenSqr;
	for ( int i = 0; i < 3; i++ ) {
		float s = d[i] * t;
		w[i] = v[i] - s;
	}
	float dist = (float)( ( (double)w[0] * w[0] + (double)w[1] * w[1] ) + (double)w[2] * w[2] );
	*distSqr = dist;
	return dist <= epsSqr;
}

void JA_AASExpandPlane( double out[4], const double plane[4], const float bbox[6] ) {
	float f[3];
	for ( int i = 0; i < 3; i++ ) {
		f[i] = ( 0.0 <= plane[i] ) ? bbox[3 + i] : bbox[i];
	}
	out[0] = plane[0];
	out[1] = plane[1];
	out[2] = plane[2];
	out[3] = (double)( ( ( (long double)f[0] * plane[0] + plane[3] ) + (long double)f[1] * plane[1] ) + (long double)f[2] * plane[2] );
}

void JA_AASTrianglePlane( const float *v0, const float *v1, const float *v2, double out[4] ) {
	const float *l[3] = { v2, v1, v0 };
	float d[3];
	float len01, len20, len12;
	for ( int i = 0; i < 3; i++ ) {
		d[i] = v0[i] - v1[i];
	}
	len01 = (float)( ( (double)d[0] * d[0] + (double)d[1] * d[1] ) + (double)d[2] * d[2] );
	for ( int i = 0; i < 3; i++ ) {
		d[i] = v2[i] - v0[i];
	}
	len20 = (float)( ( (double)d[0] * d[0] + (double)d[1] * d[1] ) + (double)d[2] * d[2] );
	for ( int i = 0; i < 3; i++ ) {
		d[i] = v1[i] - v2[i];
	}
	len12 = (float)( ( (double)d[0] * d[0] + (double)d[1] * d[1] ) + (double)d[2] * d[2] );
	int pivot;
	if ( len01 <= len20 ) {
		pivot = ( len20 <= len12 ) ? 2 : 1;
	} else {
		pivot = ( len01 <= len12 ) ? 2 : 0;
	}
	const float *p = l[pivot];
	const float *pa = l[( pivot + 1 ) % 3];
	const float *pb = l[( pivot + 2 ) % 3];
	long double a[3], b[3];
	for ( int i = 0; i < 3; i++ ) {
		a[i] = (long double)pa[i] - p[i];
		b[i] = (long double)pb[i] - p[i];
	}
	long double n0 = b[2] * a[1] - b[1] * a[2];
	long double n1 = a[2] * b[0] - b[2] * a[0];
	long double n2 = a[0] * b[1] - a[1] * b[0];
	double s0 = (double)n0;
	double s1 = (double)n1;
	double s2 = (double)n2;
	long double len = (double)sqrtl( ( n0 * n0 + n1 * n1 ) + n2 * n2 );
	if ( len >= (long double)AASSURF_NORMAL_EPSILON ) {
		long double inv = 1.0L / len;
		n0 = s0 * inv;
		n1 = s1 * inv;
		n2 = s2 * inv;
	} else {
		n0 = s0;
		n1 = s1;
		n2 = s2;
	}
	out[0] = (double)n0;
	out[1] = (double)n1;
	out[2] = (double)n2;
	out[3] = (double)-( ( (long double)v2[1] * n1 + (long double)v2[0] * n0 ) + (long double)v2[2] * n2 );
}

void jaAASSurface::ResetEdges() {
	JA_AASListSetNum( vertexEdges, verts.Num() );
	memset( vertexEdges.Ptr(), 0, verts.Num() * sizeof( int ) );
	JA_AASListSetNum( vertexEdgeChain, indexes.Num() + 1 );
	JA_AASListSetNum( edgeIndexes, indexes.Num() );
	edges.SetNum( 0, false );
	jaAASSurfEdge zero;
	memset( &zero, 0, sizeof( zero ) );
	edges.Append( zero );
}

void jaAASSurface::AddTriangleEdges( int firstIndex, int numIndexes ) {
	if ( edges.Num() == 0 ) {
		ResetEdges();
	}
	for ( int t = 0; t < numIndexes; t += 3 ) {
		const int *tri = indexes.Ptr() + firstIndex + t;
		for ( int j = 0; j < 3; j++ ) {
			int a = tri[j];
			int b = tri[( j + 1 ) % 3];
			int v0 = a < b ? a : b;
			int v1 = a < b ? b : a;
			int side = ( a != v0 ) ? 1 : 0;
			int e;
			for ( e = vertexEdges[v0]; e != 0; e = vertexEdgeChain[e] ) {
				if ( edges[e].verts[1] == v1 && edges[e].tris[side] == -1 ) {
					break;
				}
			}
			if ( e == 0 ) {
				jaAASSurfEdge edge;
				edge.verts[0] = v0;
				edge.verts[1] = v1;
				edge.tris[0] = -1;
				edge.tris[1] = -1;
				edge.numTris = 0;
				edge.flags = AASSURF_EDGE_USED;
				JA_AASListReserve( edges, edges.Num() + 1 );
				e = edges.Append( edge );
				vertexEdgeChain[e] = vertexEdges[v0];
				vertexEdges[v0] = e;
			}
			edges[e].tris[side] = firstIndex + t;
			edges[e].flags |= AASSURF_EDGE_USED;
			edges[e].numTris++;
			edgeIndexes[firstIndex + t + j] = side ? -e : e;
		}
	}
}

void jaAASSurface::SetIndexes( const int *list, int num ) {
	JA_AASListSetNum( indexes, num );
	for ( int i = 0; i < num; i++ ) {
		indexes[i] = list[i];
	}
	for ( int i = 0; i < verts.Num(); i++ ) {
		verts[i].flags &= ~AASSURF_VERT_USED;
	}
	for ( int i = 0; i < indexes.Num(); i++ ) {
		verts[indexes[i]].flags |= AASSURF_VERT_USED;
	}
	ResetEdges();
	AddTriangleEdges( 0, indexes.Num() );
}

void jaAASSurface::SetTriPlanes( const int *flags, int numTris ) {
	JA_AASListSetNum( triInfo, numTris );
	JA_AASListSetNum( planes, numTris );
	for ( int i = 0; i < numTris; i++ ) {
		const int *tri = indexes.Ptr() + i * 3;
		JA_AASTrianglePlane( verts[tri[0]].xyz, verts[tri[1]].xyz, verts[tri[2]].xyz, planes[i].p );
		triInfo[i].flags = flags[i];
		triInfo[i].planeNum = i;
	}
}

void jaAASSurface::InitBox( const float box[6], bool withPlanes ) {
	float c[3], h[3];
	for ( int i = 0; i < 3; i++ ) {
		c[i] = (float)( ( (double)box[i] + box[i + 3] ) * 0.5 );
		h[i] = box[i + 3] - c[i];
	}
	float lo[3], hi[3];
	for ( int i = 0; i < 3; i++ ) {
		float nh = -h[i];
		lo[i] = nh + c[i];
		hi[i] = h[i] + c[i];
	}
	static const int corner[8][3] = {
		{ 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 },
		{ 0, 0, 1 }, { 1, 0, 1 }, { 1, 1, 1 }, { 0, 1, 1 }
	};
	JA_AASListSetNum( verts, 8 );
	for ( int i = 0; i < 8; i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			verts[i].xyz[j] = corner[i][j] ? hi[j] : lo[j];
		}
		verts[i].flags = AASSURF_VERT_USED;
	}
	static const int boxIndexes[36] = {
		2, 3, 0, 1, 2, 0, 5, 1, 0, 4, 5, 0, 7, 4, 0, 3, 7, 0,
		1, 5, 6, 2, 1, 6, 3, 2, 6, 7, 3, 6, 4, 7, 6, 5, 4, 6
	};
	JA_AASListSetNum( indexes, 36 );
	for ( int i = 0; i < 36; i++ ) {
		indexes[i] = boxIndexes[i];
	}
	ResetEdges();
	AddTriangleEdges( 0, indexes.Num() );
	for ( int i = 1; i < edges.Num(); i++ ) {
		if ( edges[i].tris[0] / 6 == edges[i].tris[1] / 6 ) {
			edges[i].flags |= AASSURF_EDGE_FLIP;
		}
	}
	if ( withPlanes ) {
		JA_AASListSetNum( planes, 6 );
		static const double normals[6][3] = {
			{ 0, 0, -1 }, { 0, -1, 0 }, { -1, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }
		};
		static const int dist[6] = { 2, 1, 0, 3, 4, 5 };
		for ( int i = 0; i < 6; i++ ) {
			planes[i].p[0] = normals[i][0];
			planes[i].p[1] = normals[i][1];
			planes[i].p[2] = normals[i][2];
			planes[i].p[3] = i < 3 ? (double)box[dist[i]] : (double)-box[dist[i]];
		}
		JA_AASListSetNum( triInfo, 12 );
		for ( int i = 0; i < 12; i++ ) {
			triInfo[i].flags = 0;
			triInfo[i].planeNum = i / 2;
		}
		hasTriInfo = true;
	}
}

void jaAASSurface::Compact() {
	idList<int> vertRemap;
	idList<int> edgeRemap;
	JA_AASListSetNum( vertRemap, verts.Num() );
	memset( vertRemap.Ptr(), 0xff, verts.Num() * sizeof( int ) );
	JA_AASListSetNum( edgeRemap, edges.Num() );
	int n = 0;
	for ( int i = 0; i < verts.Num(); i++ ) {
		if ( verts[i].flags & AASSURF_VERT_USED ) {
			verts[n] = verts[i];
			vertexEdges[n] = vertexEdges[i];
			vertRemap[i] = n;
			n++;
		}
	}
	verts.SetNum( n, false );
	for ( int i = 0; i < indexes.Num(); i++ ) {
		indexes[i] = vertRemap[indexes[i]];
	}
	n = 1;
	for ( int i = 1; i < edges.Num(); i++ ) {
		if ( edges[i].flags & AASSURF_EDGE_USED ) {
			edges[n] = edges[i];
			if ( edges[n].verts[0] != -1 ) {
				edges[n].verts[0] = vertRemap[edges[n].verts[0]];
			}
			if ( edges[n].verts[1] != -1 ) {
				edges[n].verts[1] = vertRemap[edges[n].verts[1]];
			}
			vertexEdgeChain[n] = vertexEdgeChain[i];
			edgeRemap[i] = n;
			n++;
		}
	}
	edges.SetNum( n, false );
	for ( int i = 0; i < verts.Num(); i++ ) {
		if ( vertexEdges[i] != 0 ) {
			vertexEdges[i] = edgeRemap[vertexEdges[i]];
		}
	}
	for ( int i = 1; i < edges.Num(); i++ ) {
		if ( vertexEdgeChain[i] != 0 ) {
			vertexEdgeChain[i] = edgeRemap[vertexEdgeChain[i]];
		}
	}
	for ( int i = 0; i < edgeIndexes.Num(); i++ ) {
		int e = edgeIndexes[i];
		edgeIndexes[i] = e < 1 ? -edgeRemap[-e] : edgeRemap[e];
	}
}

void jaAASSurface::MarkUsedVerts() {
	for ( int i = 0; i < verts.Num(); i++ ) {
		verts[i].flags &= ~AASSURF_VERT_USED;
	}
	for ( int i = 0; i < indexes.Num(); i++ ) {
		verts[indexes[i]].flags |= AASSURF_VERT_USED;
	}
}

void jaAASSurface::RemoveEdge( int e ) {
	int *link = &vertexEdges[edges[e].verts[0]];
	while ( *link != 0 ) {
		if ( *link == e ) {
			*link = vertexEdgeChain[e];
			break;
		}
		link = &vertexEdgeChain[*link];
	}
	edges[e].flags &= ~AASSURF_EDGE_USED;
	edges[e].numTris = 0;
	edges[e].tris[1] = -1;
	edges[e].tris[0] = -1;
}

void jaAASSurface::ReplaceEdgeFlags( int from, int to ) {
	for ( int i = 1; i < edges.Num(); i++ ) {
		if ( edges[i].flags & from ) {
			edges[i].flags &= ~from;
			edges[i].flags |= to;
		}
	}
}

void jaAASSurface::ClearVertFlags( int mask ) {
	for ( int i = 0; i < verts.Num(); i++ ) {
		verts[i].flags &= ~mask;
	}
}

void jaAASSurface::ClearEdgeFlags( int mask ) {
	for ( int i = 1; i < edges.Num(); i++ ) {
		edges[i].flags &= ~mask;
	}
}

void jaAASSurface::MarkTriFlagEdges( int triMask, int edgeFlag ) {
	for ( int i = 1; i < edges.Num(); i++ ) {
		jaAASSurfEdge &e = edges[i];
		if ( ( e.flags & 1 ) && e.numTris == 2 && ( triMask & ( triInfo[e.tris[1] / 3].flags ^ triInfo[e.tris[0] / 3].flags ) ) ) {
			e.flags |= edgeFlag;
		}
	}
}

void jaAASSurface::MarkEdgeVerts( int edgeFlag, int vertFlag ) {
	for ( int i = 1; i < edges.Num(); i++ ) {
		const jaAASSurfEdge &e = edges[i];
		if ( ( e.flags & 1 ) && ( e.flags & edgeFlag ) ) {
			verts[e.verts[0]].flags |= vertFlag;
			verts[e.verts[1]].flags |= vertFlag;
		}
	}
}

void jaAASSurface::CalcBounds() {
	for ( int i = 0; i < 3; i++ ) {
		bounds[i] = 1e30f;
		bounds[i + 3] = -1e30f;
	}
	for ( int i = 0; i < verts.Num(); i++ ) {
		const float *v = verts[i].xyz;
		for ( int j = 0; j < 3; j++ ) {
			if ( v[j] <= bounds[j] ) {
				bounds[j] = v[j];
			}
			if ( !( v[j] <= bounds[j + 3] ) ) {
				bounds[j + 3] = v[j];
			}
		}
	}
	boundsValid = true;
	boundsStale = -1;
}

int jaAASSurface::FindEdge( int v0, int v1 ) const {
	int lo = v0 < v1 ? v0 : v1;
	int hi = v0 < v1 ? v1 : v0;
	for ( int e = vertexEdges[lo]; e != 0; e = vertexEdgeChain[e] ) {
		if ( edges[e].verts[1] == hi ) {
			return v0 < v1 ? e : -e;
		}
	}
	return 0;
}

int jaAASSurface::OppositeVertex( int e, int side ) const {
	int ae = AbsEdge( e );
	int tri = edges[ae].tris[side];
	int neg = tri >> 31;
	tri &= ~neg;
	const int *ei = edgeIndexes.Ptr() + tri;
	int k = ( ( AbsEdge( ei[1] ) == ae ) ? 2 : 0 ) | ( ( AbsEdge( ei[0] ) == ae ) ? 1 : 0 );
	return EdgeEnd( ei[k] ) | neg;
}

int jaAASSurface::NextEdgeAroundVertex( int v, int e ) const {
	int neg = e < 0 ? 1 : 0;
	int ae = AbsEdge( e );
	const jaAASSurfEdge &edge = edges[ae];
	int tri = edge.tris[neg];
	int valid = ~( tri >> 31 );
	tri &= valid;
	int k = neg ^ ( edge.verts[0] == v ? 1 : 0 );
	const int *ei = edgeIndexes.Ptr() + tri;
	int a = ei[1 - k];
	int b = ei[k * 2];
	int idx = ( ( AbsEdge( a ) == ae ) ? 2 : 0 ) | ( ( AbsEdge( b ) == ae ) ? 1 : 0 );
	return ei[idx] & valid;
}

void jaAASSurface::EdgeSplitPoint( int e, long double d0, long double d1, float out[3] ) const {
	long double t = d0 / ( d0 - d1 );
	const jaAASSurfEdge &edge = edges[AbsEdge( e )];
	const float *a = verts[edge.verts[0]].xyz;
	const float *b = verts[edge.verts[1]].xyz;
	for ( int i = 0; i < 3; i++ ) {
		out[i] = (float)( ( (long double)b[i] - a[i] ) * t + a[i] );
	}
}

void jaAASSurface::ClassifyVerts( const double plane[4], float epsilon, double *dists, unsigned char *sides, int counts[3] ) const {
	counts[0] = counts[1] = counts[2] = 0;
	for ( int i = 0; i < verts.Num(); i++ ) {
		const jaAASSurfVert &v = verts[i];
		if ( !( v.flags & 1 ) ) {
			dists[i] = 0.0;
			sides[i] = 2;
			continue;
		}
		long double d = ( ( (long double)v.xyz[1] * plane[1] + (long double)v.xyz[0] * plane[0] ) + (long double)v.xyz[2] * plane[2] ) + plane[3];
		dists[i] = (double)d;
		if ( d > epsilon ) {
			sides[i] = 0;
		} else if ( d < -(long double)epsilon ) {
			sides[i] = 1;
		} else {
			sides[i] = 2;
		}
		counts[sides[i]]++;
	}
}

void jaAASSurface::RemoveDoubleSidedEdges( idList<int> &loop ) const {
	for ( int i = 0; i < loop.Num(); i++ ) {
		if ( edges[AbsEdge( loop[i] )].numTris == 2 ) {
			loop.RemoveIndex( i );
			i--;
		}
	}
}

static float JA_AASTriSideNormalDot( const jaAASSurface &s, int tri, const double plane[4] ) {
	const float *p0 = s.verts[s.indexes[tri]].xyz;
	const float *p1 = s.verts[s.indexes[tri + 1]].xyz;
	const float *p2 = s.verts[s.indexes[tri + 2]].xyz;
	float a[3], b[3], n[3];
	for ( int i = 0; i < 3; i++ ) {
		a[i] = p0[i] - p2[i];
		b[i] = p1[i] - p0[i];
	}
	n[0] = (float)( (long double)a[2] * b[1] - (long double)a[1] * b[2] );
	n[1] = (float)( (long double)a[0] * b[2] - (long double)b[0] * a[2] );
	n[2] = (float)( (long double)b[0] * a[1] - (long double)a[0] * b[1] );
	return (float)( ( (long double)n[1] * plane[1] + (long double)n[0] * plane[0] ) + (long double)n[2] * plane[2] );
}

static void JA_AASAddUniqueEdge( idList<int> *list, int e ) {
	if ( list == NULL ) {
		return;
	}
	int ae = e < 0 ? -e : e;
	for ( int i = 0; i < list->Num(); i++ ) {
		int x = ( *list )[i];
		if ( ( x < 0 ? -x : x ) == ae ) {
			return;
		}
	}
	list->Append( e );
}

int jaAASSurface::Split( const double plane[4], float epsilon, bool keepOn, jaAASSurface **frontOut, jaAASSurface **backOut, idList<int> *frontLoop, idList<int> *backLoop ) const {
	*backOut = NULL;
	*frontOut = NULL;
	if ( frontLoop != NULL ) {
		frontLoop->SetNum( 0, false );
	}
	if ( backLoop != NULL ) {
		backLoop->SetNum( 0, false );
	}
	idList<double> dists;
	idList<unsigned char> sides;
	JA_AASListSetNum( dists, verts.Num() );
	JA_AASListSetNum( sides, verts.Num() );
	int heapDists = JA_AASHeapAllocAligned( verts.Num() * 8 );
	int heapSides = JA_AASHeapAllocAligned( verts.Num() );
	int counts[3];
	ClassifyVerts( plane, epsilon, dists.Ptr(), sides.Ptr(), counts );
	if ( counts[0] == 0 || counts[1] == 0 ) {
		int result;
		idList<int> *loop;
		bool all = false;
		if ( counts[0] == 0 && counts[1] == 0 ) {
			all = true;
			if ( indexes.Num() >= 3 && JA_AASTriSideNormalDot( *this, 0, plane ) < 0.0f ) {
				result = 0;
				loop = frontLoop;
			} else {
				result = 1;
				loop = backLoop;
			}
		} else if ( counts[0] == 0 ) {
			result = 1;
			loop = backLoop;
		} else {
			result = 0;
			loop = frontLoop;
		}
		jaAASSurface *self = const_cast<jaAASSurface *>( this );
		for ( int i = 1; i < edges.Num(); i++ ) {
			jaAASSurfEdge &e = self->edges[i];
			if ( !( e.flags & 1 ) ) {
				continue;
			}
			if ( !all && !( sides[e.verts[0]] & sides[e.verts[1]] & 2 ) ) {
				continue;
			}
			e.flags |= 4;
			if ( loop != NULL ) {
				loop->Append( i );
			}
		}
		JA_AASHeapFreeAligned( heapDists, dists.Ptr(), verts.Num() * 8 );
		JA_AASHeapFreeAligned( heapSides, sides.Ptr(), verts.Num() );
		return result;
	}

	jaAASSurface *out[2];
	out[0] = new jaAASSurface( granularity );
	out[1] = new jaAASSurface( granularity );
	*frontOut = out[0];
	*backOut = out[1];

	idList<int> splitVert;
	JA_AASListSetNum( splitVert, edges.Num() );
	int heapSplitVert = JA_AASHeapAllocAligned( edges.Num() * 4 );
	int numSplit = 0;
	int edgeSideCount[2] = { 0, 0 };
	int numOnEdges = 0;
	for ( int i = 1; i < edges.Num(); i++ ) {
		const jaAASSurfEdge &e = edges[i];
		if ( !( e.flags & 1 ) ) {
			continue;
		}
		int s0 = sides[e.verts[0]];
		int s1 = sides[e.verts[1]];
		if ( s0 == s1 || ( ( s0 | s1 ) & 2 ) ) {
			splitVert[i] = -1;
			edgeSideCount[( s0 | s1 ) & 1]++;
			numOnEdges += ( ( s0 | s1 ) >> 1 ) & 1;
			continue;
		}
		splitVert[i] = numSplit++;
		jaAASSurfVert v;
		EdgeSplitPoint( i, dists[e.verts[0]], dists[e.verts[1]], v.xyz );
		v.flags = 1;
		out[0]->verts.Append( v );
		out[1]->verts.Append( v );
	}

	idList<int> vertMap[2];
	idList<int> newToOld[2];
	idList<int> origin[2];
	idList<int> triMap[2];
	idList<int> onList[2];
	int vertCount[2] = { numSplit, numSplit };
	int heapCount = numOnEdges + numSplit * 4;
	int heapLocal50[2];
	int heapTriMap[2];
	int heapVertMap[2];
	int heapNewToOld[2];
	int heapOrigin[2];
	heapLocal50[0] = JA_AASHeapAllocAligned( ( heapCount + edgeSideCount[0] ) * 8 );
	heapLocal50[1] = JA_AASHeapAllocAligned( ( heapCount + edgeSideCount[1] ) * 8 );
	heapTriMap[0] = JA_AASHeapAllocAligned( ( ( heapCount + edgeSideCount[0] ) * 2 / 3 ) * 4 );
	heapTriMap[1] = JA_AASHeapAllocAligned( ( ( heapCount + edgeSideCount[1] ) * 2 / 3 ) * 4 );
	heapVertMap[0] = JA_AASHeapAllocAligned( verts.Num() * 4 );
	heapVertMap[1] = JA_AASHeapAllocAligned( verts.Num() * 4 );
	heapNewToOld[0] = JA_AASHeapAllocAligned( ( verts.Num() + numSplit ) * 4 );
	heapNewToOld[1] = JA_AASHeapAllocAligned( ( verts.Num() + numSplit ) * 4 );
	heapOrigin[0] = JA_AASHeapAllocAligned( ( ( numOnEdges + numSplit * 2 ) * 2 + 1 ) * 4 );
	heapOrigin[1] = JA_AASHeapAllocAligned( ( ( numOnEdges + numSplit * 2 ) * 2 + 1 ) * 4 );
	for ( int s = 0; s < 2; s++ ) {
		JA_AASListSetNum( vertMap[s], verts.Num() );
		memset( vertMap[s].Ptr(), 0xff, verts.Num() * sizeof( int ) );
		JA_AASListSetNum( newToOld[s], verts.Num() + numSplit );
		out[s]->indexes.SetNum( 0, false );
	}

	struct emitter_t {
		jaAASSurface *	surf[2];
		idList<int> *	vertMap;
		idList<int> *	newToOld;
		idList<int> *	origin;
		idList<int> *	triMap;
		int *			vertCount;
		int				Map( int s, int v ) {
							if ( vertMap[s][v] < 0 ) {
								vertMap[s][v] = vertCount[s]++;
								newToOld[s][vertMap[s][v]] = v;
							}
							return vertMap[s][v];
						}
		void			Tri( int s, int a, int b, int c, int oa, int ob, int oc, int oldTri ) {
							int pos = surf[s]->indexes.Num();
							JA_AASListReserve( surf[s]->indexes, pos + 3 );
							JA_AASListReserve( origin[s], pos + 3 );
							surf[s]->indexes.Append( a );
							surf[s]->indexes.Append( b );
							surf[s]->indexes.Append( c );
							origin[s].Append( oa );
							origin[s].Append( ob );
							origin[s].Append( oc );
							JA_AASListGrow( triMap[s], pos / 3 + 1 );
							triMap[s][pos / 3] = oldTri;
						}
	} em;
	em.surf[0] = out[0];
	em.surf[1] = out[1];
	em.vertMap = vertMap;
	em.newToOld = newToOld;
	em.origin = origin;
	em.triMap = triMap;
	em.vertCount = vertCount;

	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		int e0 = AbsEdge( edgeIndexes[t] );
		int e1 = AbsEdge( edgeIndexes[t + 1] );
		int e2 = AbsEdge( edgeIndexes[t + 2] );
		int v0 = indexes[t];
		int v1 = indexes[t + 1];
		int v2 = indexes[t + 2];
		int sp0 = splitVert[e0];
		int sp1 = splitVert[e1];
		int sp2 = splitVert[e2];
		int c = ( sp0 >= 0 ? 1 : 0 ) | ( sp1 >= 0 ? 2 : 0 ) | ( sp2 >= 0 ? 4 : 0 );
		int oldTri = t / 3;
		int a, b;
		switch ( c ) {
			case 0: {
				int sv0 = sides[v0], sv1 = sides[v1], sv2 = sides[v2];
				int s;
				if ( ( sv0 & sv1 & sv2 & 2 ) == 0 ) {
					s = ( sv0 | sv1 | sv2 ) & 1;
				} else {
					if ( !keepOn ) {
						break;
					}
					s = signbit( JA_AASTriSideNormalDot( *this, t, plane ) ) ? 1 : 0;
				}
				int pos = out[s]->indexes.Num();
				if ( ( sv0 & sv1 ) & 2 ) {
					onList[s].Append( pos );
				}
				if ( ( sv1 & sv2 ) & 2 ) {
					onList[s].Append( pos + 1 );
				}
				if ( ( sv0 & sv2 ) & 2 ) {
					onList[s].Append( pos + 2 );
				}
				int m0 = em.Map( s, v0 );
				int m1 = em.Map( s, v1 );
				int m2 = em.Map( s, v2 );
				em.Tri( s, m0, m1, m2, e0, e1, e2, oldTri );
				break;
			}
			case 1:
				a = sides[v0] & 1;
				b = a ^ 1;
				onList[a].Append( out[a]->indexes.Num() );
				{
					int m2 = em.Map( a, v2 );
					int m0 = em.Map( a, v0 );
					em.Tri( a, sp0, m2, m0, 0, e2, e0, oldTri );
				}
				onList[b].Append( out[b]->indexes.Num() );
				{
					int m2 = em.Map( b, v2 );
					int m1 = em.Map( b, v1 );
					em.Tri( b, m2, sp0, m1, 0, e0, e1, oldTri );
				}
				break;
			case 2:
				a = sides[v1] & 1;
				b = a ^ 1;
				onList[a].Append( out[a]->indexes.Num() );
				{
					int m0 = em.Map( a, v0 );
					int m1 = em.Map( a, v1 );
					em.Tri( a, sp1, m0, m1, 0, e0, e1, oldTri );
				}
				onList[b].Append( out[b]->indexes.Num() );
				{
					int m0 = em.Map( b, v0 );
					int m2 = em.Map( b, v2 );
					em.Tri( b, m0, sp1, m2, 0, e1, e2, oldTri );
				}
				break;
			case 3:
				a = sides[v1] & 1;
				b = a ^ 1;
				onList[a].Append( out[a]->indexes.Num() );
				{
					int m1 = em.Map( a, v1 );
					em.Tri( a, sp1, sp0, m1, 0, e0, e1, oldTri );
				}
				onList[b].Append( out[b]->indexes.Num() );
				{
					int m0 = em.Map( b, v0 );
					int m2 = em.Map( b, v2 );
					em.Tri( b, sp0, sp1, m0, 0, 0, e0, oldTri );
					em.Tri( b, sp1, m2, m0, e1, e2, 0, oldTri );
				}
				break;
			case 4:
				a = sides[v2] & 1;
				b = a ^ 1;
				onList[a].Append( out[a]->indexes.Num() );
				{
					int m1 = em.Map( a, v1 );
					int m2 = em.Map( a, v2 );
					em.Tri( a, sp2, m1, m2, 0, e1, e2, oldTri );
				}
				onList[b].Append( out[b]->indexes.Num() );
				{
					int m1 = em.Map( b, v1 );
					int m0 = em.Map( b, v0 );
					em.Tri( b, m1, sp2, m0, 0, e2, e0, oldTri );
				}
				break;
			case 5:
				a = sides[v0] & 1;
				b = a ^ 1;
				onList[a].Append( out[a]->indexes.Num() );
				{
					int m0 = em.Map( a, v0 );
					em.Tri( a, sp0, sp2, m0, 0, e2, e0, oldTri );
				}
				onList[b].Append( out[b]->indexes.Num() );
				{
					int m1 = em.Map( b, v1 );
					int m2 = em.Map( b, v2 );
					em.Tri( b, sp2, sp0, m1, 0, e0, 0, oldTri );
					em.Tri( b, m1, m2, sp2, e1, e2, 0, oldTri );
				}
				break;
			case 6:
				a = sides[v2] & 1;
				b = a ^ 1;
				onList[a].Append( out[a]->indexes.Num() );
				{
					int m2 = em.Map( a, v2 );
					em.Tri( a, sp2, sp1, m2, 0, e1, e2, oldTri );
				}
				onList[b].Append( out[b]->indexes.Num() );
				{
					int m1 = em.Map( b, v1 );
					int m0 = em.Map( b, v0 );
					em.Tri( b, sp1, sp2, m1, 0, 0, e1, oldTri );
					em.Tri( b, m0, m1, sp2, e0, 0, e2, oldTri );
				}
				break;
			default:
				break;
		}
	}

	for ( int s = 0; s < 2; s++ ) {
		jaAASSurface *o = out[s];
		JA_AASListSetNum( o->verts, vertCount[s] );
		for ( int i = numSplit; i < vertCount[s]; i++ ) {
			o->verts[i] = verts[newToOld[s][i]];
		}
		o->ResetEdges();
		o->AddTriangleEdges( 0, o->indexes.Num() );
		for ( int k = 0; k < o->indexes.Num(); k++ ) {
			jaAASSurfEdge &ne = o->edges[o->AbsEdge( o->edgeIndexes[k] )];
			int org = origin[s][k];
			if ( org == 0 ) {
				if ( ne.numTris == 2 ) {
					ne.flags |= AASSURF_EDGE_FLIP;
				}
			} else {
				ne.flags = edges[org].flags;
			}
		}
		for ( int j = 0; j < onList[s].Num(); j++ ) {
			jaAASSurfEdge &ne = o->edges[o->AbsEdge( o->edgeIndexes[onList[s][j]] )];
			ne.flags = ( ne.flags & ~AASSURF_EDGE_FLIP ) | 4;
		}
	}
	if ( hasTriInfo ) {
		idList<int> planeRemap;
		JA_AASListSetNum( planeRemap, planes.Num() );
		int heapPlaneRemap = JA_AASHeapAllocAligned( planes.Num() * 4 );
		for ( int s = 0; s < 2; s++ ) {
			jaAASSurface *o = out[s];
			memset( planeRemap.Ptr(), 0xff, planes.Num() * sizeof( int ) );
			int numTris = o->indexes.Num() / 3;
			JA_AASListSetNum( o->triInfo, numTris );
			for ( int t = 0; t < numTris; t++ ) {
				int old = triMap[s][t];
				int pn = triInfo[old].planeNum;
				if ( planeRemap[pn] == -1 ) {
					JA_AASListReserve( o->planes, o->planes.Num() + 1 );
					planeRemap[pn] = o->planes.Append( planes[pn] );
				}
				o->triInfo[t].planeNum = planeRemap[pn];
				o->triInfo[t].flags = triInfo[old].flags;
			}
			o->hasTriInfo = true;
		}
		JA_AASHeapFreeAligned( heapPlaneRemap, planeRemap.Ptr(), planes.Num() * 4 );
	}
	idList<int> *loops[2] = { frontLoop, backLoop };
	for ( int s = 0; s < 2; s++ ) {
		if ( loops[s] == NULL ) {
			continue;
		}
		for ( int j = 0; j < onList[s].Num(); j++ ) {
			JA_AASAddUniqueEdge( loops[s], out[s]->edgeIndexes[onList[s][j]] );
		}
	}
	JA_AASHeapFreeAligned( heapDists, dists.Ptr(), verts.Num() * 8 );
	JA_AASHeapFreeAligned( heapSides, sides.Ptr(), verts.Num() );
	for ( int i = 1; i < edges.Num(); i++ ) {
		if ( edges[i].flags & 1 ) {
			JA_AASHeapStoreAligned( heapSplitVert, i * 4, &splitVert[i], 4 );
		}
	}
	JA_AASHeapFree( heapSplitVert );
	JA_AASHeapFree( heapLocal50[0] );
	JA_AASHeapFree( heapLocal50[1] );
	for ( int s = 0; s < 2; s++ ) {
		JA_AASHeapFreeAligned( heapTriMap[s], triMap[s].Ptr(), triMap[s].Num() * 4 );
	}
	JA_AASHeapFreeAligned( heapVertMap[0], vertMap[0].Ptr(), verts.Num() * 4 );
	JA_AASHeapFreeAligned( heapVertMap[1], vertMap[1].Ptr(), verts.Num() * 4 );
	for ( int s = 0; s < 2; s++ ) {
		for ( int i = numSplit; i < vertCount[s]; i++ ) {
			JA_AASHeapStoreAligned( heapNewToOld[s], i * 4, &newToOld[s][i], 4 );
		}
		JA_AASHeapFree( heapNewToOld[s] );
	}
	JA_AASHeapFree( heapOrigin[0] );
	JA_AASHeapFree( heapOrigin[1] );
	return 3;
}

float jaAASSurface::MaxPlaneDistance( const double plane[4] ) const {
	float mins = 1e30f;
	float maxs = -1e30f;
	for ( int i = 0; i < verts.Num(); i++ ) {
		const float *v = verts[i].xyz;
		double d = ( ( (double)v[0] * plane[0] + (double)v[1] * plane[1] ) + (double)v[2] * plane[2] ) + plane[3];
		if ( d < mins ) {
			mins = (float)d;
		}
		if ( maxs < d ) {
			maxs = (float)d;
		}
	}
	if ( fabs( mins ) <= fabs( maxs ) ) {
		return fabs( maxs );
	}
	return fabs( mins );
}

void jaAASSurface::MarkTrisInsideLoop( const idList<int> &loop, int triFlag ) {
	if ( triFlag == 0 ) {
		return;
	}
	for ( int i = 0; i < loop.Num(); i++ ) {
		edges[AbsEdge( loop[i] )].flags |= AASSURF_EDGE_MARK;
	}
	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		int f = edges[AbsEdge( edgeIndexes[t + 2] )].flags & edges[AbsEdge( edgeIndexes[t + 1] )].flags & edges[AbsEdge( edgeIndexes[t] )].flags;
		if ( f & AASSURF_EDGE_MARK ) {
			triInfo[t / 3].flags |= triFlag;
		}
	}
	for ( int i = 0; i < loop.Num(); i++ ) {
		edges[AbsEdge( loop[i] )].flags &= ~AASSURF_EDGE_MARK;
	}
}

int jaAASSurface::AddTriangle( int v0, int v1, int v2 ) {
	int pos = indexes.Num();
	JA_AASListGrow( indexes, pos + 3 );
	JA_AASListGrow( edgeIndexes, pos + 3 );
	JA_AASListGrow( vertexEdgeChain, edges.Num() + 4 );
	indexes[pos] = v0;
	indexes[pos + 1] = v1;
	indexes[pos + 2] = v2;
	verts[v0].flags |= 1;
	verts[v1].flags |= 1;
	verts[v2].flags |= 1;
	AddTriangleEdges( pos, 3 );
	return pos;
}

void jaAASSurface::TriangulatePolygon( const int *polyIn, int numPoints, const double plane[4], int triFlag, float epsilon ) {
	int planeNum = 0;
	if ( hasTriInfo ) {
		jaAASSurfPlane p;
		memcpy( p.p, plane, sizeof( p.p ) );
		planeNum = planes.Append( p );
	}
	idList<int> poly;
	JA_AASListSetNum( poly, numPoints );
	for ( int i = 0; i < numPoints; i++ ) {
		poly[i] = polyIn[i];
	}
	int n = numPoints;
	while ( n > 3 ) {
		float bestScore = -1.0f;
		int best = -1;
		for ( int i = 0; i < n; i++ ) {
			int next = poly[( i + 1 ) % n];
			int prev = poly[( i + n - 1 ) % n];
			float score = 0.0f;
			if ( FindEdge( prev, next ) == 0 ) {
				const float *pn = verts[next].xyz;
				const float *pp = verts[prev].xyz;
				float d[3];
				for ( int k = 0; k < 3; k++ ) {
					d[k] = pp[k] - pn[k];
				}
				float lenSqr = (float)( ( (double)d[0] * d[0] + (double)d[1] * d[1] ) + (double)d[2] * d[2] );
				if ( lenSqr < (double)epsilon * epsilon ) {
					best = i;
					break;
				}
				score = 1e30f;
				for ( int j = 0; j < n - 1; j++ ) {
					if ( j == 1 ) {
						continue;
					}
					const float *q = verts[poly[( i + j ) % n]].xyz;
					float v[3], w[3];
					for ( int k = 0; k < 3; k++ ) {
						v[k] = q[k] - pn[k];
					}
					float dot = (float)( ( (double)v[0] * d[0] + (double)v[1] * d[1] ) + (double)v[2] * d[2] );
					float t = dot / lenSqr;
					for ( int k = 0; k < 3; k++ ) {
						float s = d[k] * t;
						w[k] = v[k] - s;
					}
					float dist = (float)( ( (double)w[0] * w[0] + (double)w[1] * w[1] ) + (double)w[2] * w[2] );
					if ( dist < score ) {
						score = dist;
						if ( dist <= bestScore ) {
							break;
						}
					}
				}
			}
			if ( bestScore < score ) {
				bestScore = score;
				best = i;
			}
		}
		if ( best == -1 ) {
			break;
		}
		int tri = AddTriangle( poly[best], poly[( best + 1 ) % n], poly[( best + n - 1 ) % n] );
		if ( hasTriInfo ) {
			jaAASSurfTri ti;
			ti.flags = triFlag;
			ti.planeNum = planeNum;
			triInfo.Append( ti );
		}
		edges[AbsEdge( edgeIndexes[tri + 1] )].flags |= AASSURF_EDGE_FLIP;
		poly.RemoveIndex( best );
		n--;
	}
	if ( n != 3 ) {
		return;
	}
	AddTriangle( poly[0], poly[1], poly[2] );
	if ( hasTriInfo ) {
		jaAASSurfTri ti;
		ti.flags = triFlag;
		ti.planeNum = planeNum;
		triInfo.Append( ti );
	}
}

void jaAASSurface::RemoveTriangle( int tri ) {
	int last = indexes.Num() - 3;
	if ( tri != last ) {
		for ( int j = 0; j < 3; j++ ) {
			indexes[tri + j] = indexes[last + j];
			edgeIndexes[tri + j] = edgeIndexes[last + j];
			int e = edgeIndexes[tri + j];
			edges[AbsEdge( e )].tris[e < 0 ? 1 : 0] = tri;
		}
	}
	indexes.SetNum( last, false );
	edgeIndexes.SetNum( edgeIndexes.Num() - 3, false );
	if ( hasTriInfo ) {
		if ( tri != last ) {
			triInfo[tri / 3] = triInfo[triInfo.Num() - 1];
		}
		triInfo.SetNum( triInfo.Num() - 1, false );
	}
}

int jaAASSurface::ReplaceEdgeVertex( int e, int side, int v ) {
	int ae = AbsEdge( e );
	int signedE = e;
	int *link = &vertexEdges[edges[ae].verts[0]];
	while ( *link != 0 ) {
		if ( *link == ae ) {
			*link = vertexEdgeChain[ae];
			break;
		}
		link = &vertexEdgeChain[*link];
	}
	jaAASSurfEdge *edge = &edges[ae];
	edge->verts[side] = v;
	if ( edge->verts[1] < edge->verts[0] ) {
		idSwap( edge->verts[0], edge->verts[1] );
		idSwap( edge->tris[0], edge->tris[1] );
		signedE = -e;
	}
	int result = FindEdge( edge->verts[0], edge->verts[1] );
	bool merged = false;
	if ( result != 0 ) {
		jaAASSurfEdge &o = edges[result];
		merged = true;
		if ( o.tris[0] == edge->tris[0] ) {
			o.tris[0] = edge->tris[1];
		} else if ( o.tris[0] == edge->tris[1] ) {
			o.tris[0] = edge->tris[0];
		} else if ( o.tris[1] == edge->tris[0] ) {
			o.tris[1] = edge->tris[1];
		} else if ( o.tris[1] == edge->tris[1] ) {
			o.tris[1] = edge->tris[0];
		} else {
			merged = false;
		}
	}
	if ( merged ) {
		edge->flags &= ~AASSURF_EDGE_USED;
		edge->numTris = 0;
		edge->tris[1] = -1;
		edge->tris[0] = -1;
	} else {
		vertexEdgeChain[ae] = vertexEdges[edge->verts[0]];
		vertexEdges[edge->verts[0]] = ae;
		result = ae;
	}
	for ( int k = 0; k < 2; k++ ) {
		int t = edges[result].tris[k];
		if ( t == -1 ) {
			continue;
		}
		for ( int j = 0; j < 3; j++ ) {
			int x = edgeIndexes[t + j];
			if ( AbsEdge( x ) == ae ) {
				int neg = x < 0 ? 1 : 0;
				indexes[t + ( ( neg ^ side ) + j ) % 3] = v;
				edgeIndexes[t + j] = k == 0 ? result : -result;
				break;
			}
		}
	}
	return signedE < 0 ? -result : result;
}

int jaAASSurface::CollapseEdge( int e1, int e2 ) {
	int a1 = AbsEdge( e1 );
	int a2 = AbsEdge( e2 );
	const jaAASSurfEdge &ed1 = edges[a1];
	const jaAASSurfEdge &ed2 = edges[a2];
	int s1, s2;
	if ( ed1.verts[0] == ed2.verts[0] ) {
		s1 = 0;
		s2 = 0;
	} else if ( ed1.verts[0] == ed2.verts[1] ) {
		s1 = 0;
		s2 = 1;
	} else if ( ed1.verts[1] == ed2.verts[0] ) {
		s1 = 1;
		s2 = 0;
	} else if ( ed1.verts[1] == ed2.verts[1] ) {
		s1 = 1;
		s2 = 1;
	} else {
		return 0;
	}
	int v = edges[a1].verts[s1];
	for ( int k = 0; k < 2; k++ ) {
		if ( edges[a1].tris[k] == -1 ) {
			continue;
		}
		int u = NextEdgeAroundVertex( v, k == 0 ? a1 : -a1 );
		while ( AbsEdge( u ) != a2 ) {
			int next = NextEdgeAroundVertex( v, -u );
			int side = edges[AbsEdge( u )].verts[1] == v ? 1 : 0;
			ReplaceEdgeVertex( u, side, edges[a1].verts[s1 == 0 ? 1 : 0] );
			u = next;
		}
	}
	ReplaceEdgeVertex( a2, s2, edges[a1].verts[s1 == 0 ? 1 : 0] );
	int t0 = edges[a1].tris[0];
	int t1 = edges[a1].tris[1];
	int hi = t0 < t1 ? t1 : t0;
	int lo = t0 < t1 ? t0 : t1;
	if ( hi != -1 ) {
		RemoveTriangle( hi );
	}
	if ( lo != -1 ) {
		RemoveTriangle( lo );
	}
	int *link = &vertexEdges[edges[a1].verts[0]];
	while ( *link != 0 ) {
		if ( *link == a1 ) {
			*link = vertexEdgeChain[a1];
			break;
		}
		link = &vertexEdgeChain[*link];
	}
	jaAASSurfEdge &d = edges[a1];
	d.flags &= ~AASSURF_EDGE_USED;
	d.numTris = 0;
	d.tris[1] = -1;
	d.tris[0] = -1;
	if ( d.verts[s1 == 0 ? 1 : 0] != edges[a2].verts[0] ) {
		return -a2;
	}
	return a2;
}

bool jaAASSurface::TriangleDegeneratesWhenMoved( int tri, int v, int to, float epsilon ) const {
	int c[3] = { indexes[tri], indexes[tri + 1], indexes[tri + 2] };
	float a[3], b[3], n0[3], n1[3];
	JA_AASSub3( verts[c[1]].xyz, verts[c[0]].xyz, a );
	JA_AASSub3( verts[c[2]].xyz, verts[c[0]].xyz, b );
	JA_AASCross3( a, b, n0 );
	int k = ( c[2] == v ? 2 : 0 ) | ( c[1] == v ? 1 : 0 );
	c[k] = to;
	JA_AASSub3( verts[c[1]].xyz, verts[c[0]].xyz, a );
	JA_AASSub3( verts[c[2]].xyz, verts[c[0]].xyz, b );
	JA_AASCross3( a, b, n1 );
	float lenSqr = JA_AASDot3( n1, n1 );
	if ( (double)epsilon * epsilon <= lenSqr ) {
		float d = JA_AASDot3( n0, n1 );
		if ( d > 0.0f ) {
			float dist;
			return JA_AASPointNearLine( verts[c[( k + 1 ) % 3]].xyz, verts[c[( k + 2 ) % 3]].xyz, verts[to].xyz, epsilon, &dist );
		}
	}
	return true;
}

bool jaAASSurface::CanCollapseEdge( int e1, int e2, float epsilon, bool allowOpen ) const {
	int a1 = AbsEdge( e1 );
	int a2 = AbsEdge( e2 );
	const jaAASSurfEdge &ed1 = edges[a1];
	const jaAASSurfEdge &ed2 = edges[a2];
	if ( !( ed1.flags & 1 ) || !( ed2.flags & 1 ) || ed1.numTris != ed2.numTris ) {
		return false;
	}
	int s1;
	bool flip2;
	if ( ed1.verts[0] == ed2.verts[0] ) {
		s1 = 0;
		flip2 = false;
	} else if ( ed1.verts[0] == ed2.verts[1] ) {
		s1 = 0;
		flip2 = true;
	} else if ( ed1.verts[1] == ed2.verts[0] ) {
		s1 = 1;
		flip2 = false;
	} else if ( ed1.verts[1] == ed2.verts[1] ) {
		s1 = 1;
		flip2 = true;
	} else {
		return false;
	}
	int w = ed1.verts[s1 == 0 ? 1 : 0];
	if ( FindEdge( w, ed2.verts[flip2 ? 0 : 1] ) != 0 ) {
		return false;
	}
	int v = ed1.verts[s1];
	float dist;
	if ( !JA_AASPointNearLine( verts[ed1.verts[0]].xyz, verts[ed1.verts[1]].xyz, verts[ed2.verts[ed2.verts[0] == v ? 1 : 0]].xyz, epsilon, &dist ) ) {
		return false;
	}
	for ( int k = 0; k < 2; k++ ) {
		if ( ed1.tris[k] == -1 ) {
			if ( !allowOpen ) {
				return false;
			}
			continue;
		}
		int first = NextEdgeAroundVertex( v, k == 0 ? a1 : -a1 );
		int u = first;
		while ( AbsEdge( u ) != a2 ) {
			if ( u == 0 ) {
				return false;
			}
			const jaAASSurfEdge &eu = edges[AbsEdge( u )];
			if ( eu.numTris != 2 || !( eu.flags & AASSURF_EDGE_FLIP ) ) {
				return false;
			}
			if ( hasTriInfo && triInfo[eu.tris[0] / 3].flags != triInfo[eu.tris[1] / 3].flags ) {
				return false;
			}
			if ( TriangleDegeneratesWhenMoved( eu.tris[u < 0 ? 0 : 1], v, w, epsilon ) ) {
				return false;
			}
			if ( u != first && FindEdge( w, eu.verts[eu.verts[0] == v ? 1 : 0] ) != 0 ) {
				return false;
			}
			u = NextEdgeAroundVertex( v, -u );
		}
	}
	return true;
}

void jaAASSurface::CollapseLoopEdges( idList<int> &loop, float epsilon ) {
	int i = 0;
	int next = 1;
	while ( i < loop.Num() ) {
		int n = loop.Num();
		int e1 = loop[i];
		int e2 = loop[next % n];
		if ( CanCollapseEdge( e1, e2, epsilon, true ) ) {
			loop[next % n] = CollapseEdge( e1, e2 );
			loop.RemoveIndex( i );
			i--;
			next--;
		}
		next++;
		i++;
	}
	MarkUsedVerts();
}

int jaAASSurface::SortEdgeLoops( idList<int> &loop ) {
	if ( loop.Num() < 3 ) {
		loop.SetNum( 0, false );
		return 0;
	}
	for ( int i = 0; i < loop.Num(); i++ ) {
		edges[AbsEdge( loop[i] )].flags |= AASSURF_EDGE_MARK;
	}
	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		int f = edges[AbsEdge( edgeIndexes[t + 2] )].flags & edges[AbsEdge( edgeIndexes[t + 1] )].flags & edges[AbsEdge( edgeIndexes[t] )].flags;
		if ( f & AASSURF_EDGE_MARK ) {
			triInfo[t / 3].flags |= 4;
		}
	}
	int kept = 0;
	for ( int i = 0; i < loop.Num(); i++ ) {
		int ae = AbsEdge( loop[i] );
		jaAASSurfEdge &e = edges[ae];
		e.flags &= ~AASSURF_EDGE_MARK;
		int f0, f1;
		if ( e.tris[0] == -1 ) {
			f1 = triInfo[e.tris[1] / 3].flags;
			f0 = 4;
		} else if ( e.tris[1] == -1 ) {
			f0 = triInfo[e.tris[0] / 3].flags;
			f1 = 4;
		} else {
			f0 = triInfo[e.tris[0] / 3].flags;
			f1 = triInfo[e.tris[1] / 3].flags;
		}
		if ( ( f1 ^ f0 ) & 4 ) {
			loop[kept++] = ( f0 & 4 ) ? -ae : ae;
		}
	}
	loop.SetNum( kept, false );
	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		triInfo[t / 3].flags &= ~4;
	}
	int num = loop.Num();
	if ( num < 3 ) {
		loop.SetNum( 0, false );
		return 0;
	}
	idList<int> seg;
	JA_AASListSetNum( seg, num + 2 );
	int numLoops = 0;
	int cur = 0;
	int start = 0;
	bool first = true;
	int i = 0;
	do {
		if ( first || cur == start ) {
			first = false;
			seg[numLoops++] = i;
			cur = EdgeEnd( loop[i] );
			start = EdgeStart( loop[i] );
			i++;
		}
		if ( i < num ) {
			for ( int j = i; j < num; j++ ) {
				if ( EdgeStart( loop[j] ) == cur ) {
					cur = EdgeEnd( loop[j] );
					idSwap( loop[i], loop[j] );
					break;
				}
			}
		}
		i++;
	} while ( i < num );
	seg[numLoops] = num;
	for ( int k = 1; k <= numLoops; k++ ) {
		int segStart = seg[k - 1];
		int segEnd = seg[k];
		int p, q = 0;
		bool found = false;
		for ( p = segStart; p < segEnd; p++ ) {
			for ( q = p + 1; q < segEnd; q++ ) {
				if ( EdgeStart( loop[p] ) == EdgeEnd( loop[q] ) && p != segStart && q != segEnd - 1 ) {
					found = true;
					break;
				}
			}
			if ( found ) {
				break;
			}
		}
		if ( !found ) {
			continue;
		}
		for ( int r = q + 1; r < segEnd; r++ ) {
			int last = loop[segEnd - 1];
			for ( int x = segEnd - 1; x > segStart; x-- ) {
				loop[x] = loop[x - 1];
			}
			loop[segStart] = last;
		}
		numLoops++;
		for ( int x = numLoops; x > k; x-- ) {
			seg[x] = seg[x - 1];
		}
		seg[k] = p + segEnd - 1 - q;
	}
	if ( numLoops > 1 ) {
		float bestArea = 0.0f;
		int best = 0;
		for ( int k = 0; k < numLoops; k++ ) {
			float area = 0.0f;
			const float *anchor = verts[EdgeStart( loop[seg[k]] )].xyz;
			for ( int x = seg[k] + 1; x < seg[k + 1] - 1; x++ ) {
				const jaAASSurfEdge &e = edges[AbsEdge( loop[x] )];
				float a[3], b[3], c[3];
				JA_AASSub3( verts[e.verts[0]].xyz, anchor, a );
				JA_AASSub3( verts[e.verts[1]].xyz, anchor, b );
				c[0] = (float)( (double)a[1] * b[2] - (double)b[1] * a[2] );
				c[1] = (float)( (double)b[0] * a[2] - (double)a[0] * b[2] );
				c[2] = (float)( (double)a[0] * b[1] - (double)a[1] * b[0] );
				float lenSqr = JA_AASDot3( c, c );
				float half = (float)( sqrt( (double)lenSqr ) * 0.5 );
				area = (float)( (double)half + area );
			}
			if ( bestArea < area ) {
				bestArea = area;
				best = k;
			}
		}
		int len = seg[best + 1] - seg[best];
		for ( int x = 0; x < len; x++ ) {
			loop[x] = loop[seg[best] + x];
		}
		loop.SetNum( len, false );
	}
	return numLoops;
}

float JA_AASTriQuality( const float *a, const float *b, const float *c ) {
	float ab = JA_AASDot3( a, b );
	float bc = JA_AASDot3( b, c );
	float ac = JA_AASDot3( a, c );
	double s = ( (double)bc + ab ) + ac;
	return (float)( -2.0 - ( s + s ) );
}

void JA_AASNormalizeFloat( float *v ) {
	float lenSqr = JA_AASDot3( v, v );
	float len = (float)sqrt( (double)lenSqr );
	if ( AASSURF_NORMAL_EPSILON <= len ) {
		float inv = (float)( 1.0 / len );
		v[0] = inv * v[0];
		v[1] = inv * v[1];
		v[2] = inv * v[2];
	}
}

bool jaAASSurface::FlipEdge( int e, float epsilon ) {
	int ae = AbsEdge( e );
	jaAASSurfEdge *edge = &edges[ae];
	if ( edge->numTris != 2 || !( edge->flags & AASSURF_EDGE_FLIP ) ) {
		return false;
	}
	if ( hasTriInfo && triInfo[edge->tris[0] / 3].flags != triInfo[edge->tris[1] / 3].flags ) {
		return false;
	}
	int v0 = edge->verts[0];
	int v1 = edge->verts[1];
	int a = OppositeVertex( e, 0 );
	int b = OppositeVertex( e, 1 );
	if ( FindEdge( a, b ) != 0 ) {
		return false;
	}
	const float *p0 = verts[v0].xyz;
	const float *p1 = verts[v1].xyz;
	const float *pa = verts[a].xyz;
	const float *pb = verts[b].xyz;
	float d[3], ab[3], n1[3];
	JA_AASSub3( p1, p0, d );
	JA_AASSub3( pb, pa, ab );
	JA_AASCross3( d, ab, n1 );
	double n2[3];
	n2[0] = (double)n1[2] * ab[1] - (double)n1[1] * ab[2];
	n2[1] = (double)n1[0] * ab[2] - (double)ab[0] * n1[2];
	n2[2] = (double)n1[1] * ab[0] - (double)ab[1] * n1[0];
	double len = sqrt( ( n2[0] * n2[0] + n2[1] * n2[1] ) + n2[2] * n2[2] );
	if ( len >= (double)AASSURF_NORMAL_EPSILON ) {
		double inv = 1.0 / len;
		n2[0] *= inv;
		n2[1] *= inv;
		n2[2] *= inv;
	}
	double dd = ( (double)pa[0] * n2[0] + (double)pa[1] * n2[1] ) + (double)pa[2] * n2[2];
	float d0 = (float)( ( ( (double)p0[0] * n2[0] + (double)p0[1] * n2[1] ) + (double)p0[2] * n2[2] ) - dd );
	float d1 = (float)( ( ( (double)p1[0] * n2[0] + (double)p1[1] * n2[1] ) + (double)p1[2] * n2[2] ) - dd );
	if ( !( epsilon <= d0 ) && !( d1 >= epsilon ) ) {
		return false;
	}
	if ( -epsilon < d0 && d1 > -epsilon ) {
		return false;
	}
	float dirs[6][3];
	memcpy( dirs[0], d, sizeof( d ) );
	memcpy( dirs[1], ab, sizeof( ab ) );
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
	int *link = &vertexEdges[edge->verts[0]];
	while ( *link != 0 ) {
		if ( *link == ae ) {
			*link = vertexEdgeChain[ae];
			break;
		}
		link = &vertexEdgeChain[*link];
	}
	edge->verts[0] = b;
	edge->verts[1] = a;
	int t0 = edge->tris[0];
	int t1 = edge->tris[1];
	int k0 = ( AbsEdge( edgeIndexes[t0 + 2] ) == ae ? 2 : 0 ) | ( AbsEdge( edgeIndexes[t0 + 1] ) == ae ? 1 : 0 );
	int k1 = ( AbsEdge( edgeIndexes[t1 + 2] ) == ae ? 2 : 0 ) | ( AbsEdge( edgeIndexes[t1 + 1] ) == ae ? 1 : 0 );
	int e0n = edgeIndexes[t0 + ( k0 + 1 ) % 3];
	int e0p = edgeIndexes[t0 + ( k0 + 2 ) % 3];
	int e1n = edgeIndexes[t1 + ( k1 + 1 ) % 3];
	int e1p = edgeIndexes[t1 + ( k1 + 2 ) % 3];
	indexes[t0] = a;
	indexes[t0 + 1] = v0;
	indexes[t0 + 2] = b;
	indexes[t1] = b;
	indexes[t1 + 1] = v1;
	indexes[t1 + 2] = a;
	int se = ae;
	if ( edge->verts[1] < edge->verts[0] ) {
		idSwap( edge->verts[0], edge->verts[1] );
		idSwap( edge->tris[0], edge->tris[1] );
		se = -ae;
	}
	edgeIndexes[t0] = e0p;
	edgeIndexes[t0 + 1] = e1n;
	edgeIndexes[t0 + 2] = se;
	edges[AbsEdge( e1n )].tris[e1n < 0 ? 1 : 0] = t0;
	edgeIndexes[t1] = e1p;
	edgeIndexes[t1 + 1] = e0n;
	edgeIndexes[t1 + 2] = -se;
	edges[AbsEdge( e0n )].tris[e0n < 0 ? 1 : 0] = t1;
	vertexEdgeChain[ae] = vertexEdges[edge->verts[0]];
	vertexEdges[edge->verts[0]] = ae;
	return true;
}

void jaAASSurface::FlipEdges( float epsilon ) {
	idList<int> vertStamp;
	JA_AASListSetNum( vertStamp, verts.Num() );
	idList<int> edgeStamp;
	JA_AASListSetNum( edgeStamp, edges.Num() );
	for ( int e = 0; e < edgeStamp.Num(); e++ ) {
		edgeStamp[e] = -1;
	}
	int stamp = 0;
	bool any;
	do {
		any = false;
		if ( edges.Num() < 2 ) {
			return;
		}
		for ( int e = 1; e < edges.Num(); e++ ) {
			const jaAASSurfEdge &E = edges[e];
			if ( E.numTris != 2 || !( E.flags & AASSURF_EDGE_FLIP ) ) {
				continue;
			}
			int q[4] = { E.verts[0], E.verts[1], OppositeVertex( e, 0 ), OppositeVertex( e, 1 ) };
			if ( edgeStamp[e] >= vertStamp[q[0]] && edgeStamp[e] >= vertStamp[q[1]] && edgeStamp[e] >= vertStamp[q[2]] && edgeStamp[e] >= vertStamp[q[3]] ) {
				continue;
			}
			edgeStamp[e] = stamp;
			if ( FlipEdge( e, epsilon ) ) {
				any = true;
				stamp++;
				for ( int k = 0; k < 4; k++ ) {
					vertStamp[q[k]] = stamp;
				}
			}
		}
	} while ( any );
}

int jaAASSurface::ClipByPlane( const double plane[4], float epsilon, int triFlag, bool noLoopFlag, idList<int> *loopOut ) {
	idList<int> loop;
	jaAASSurface *front, *back;
	int result = Split( plane, epsilon, false, &front, &back, &loop, NULL );
	if ( result == 3 ) {
		front->MarkTrisInsideLoop( loop, triFlag );
		int numLoops = front->SortEdgeLoops( loop );
		if ( numLoops < 2 ) {
			Swap( *front );
			delete front;
			delete back;
			CollapseLoopEdges( loop, epsilon );
			idList<int> poly;
			for ( int i = loop.Num() - 1; i >= 0; i-- ) {
				poly.Append( EdgeStart( loop[i] ) );
			}
			double flipped[4] = { -plane[0], -plane[1], -plane[2], -plane[3] };
			TriangulatePolygon( poly.Ptr(), poly.Num(), flipped, triFlag, epsilon );
			FlipEdges( epsilon );
			if ( !boundsValid ) {
				CalcBounds();
			}
			if ( loopOut != NULL ) {
				*loopOut = loop;
			}
			return 3;
		}
		float df = front->MaxPlaneDistance( plane );
		float db = back->MaxPlaneDistance( plane );
		delete front;
		delete back;
		return df <= db ? 1 : 0;
	}
	if ( !noLoopFlag ) {
		MarkTrisInsideLoop( loop, triFlag );
	}
	if ( loopOut != NULL ) {
		SortEdgeLoops( loop );
		*loopOut = loop;
	}
	return result;
}

void jaAASSurface::MarkFlippableEdges( float epsilon ) {
	for ( int i = 1; i < edges.Num(); i++ ) {
		jaAASSurfEdge &e = edges[i];
		if ( !( e.flags & 1 ) ) {
			continue;
		}
		bool flat = false;
		if ( e.numTris == 2 ) {
			const int *tri = indexes.Ptr() + e.tris[0];
			double pl[4];
			JA_AASTrianglePlane( verts[tri[0]].xyz, verts[tri[1]].xyz, verts[tri[2]].xyz, pl );
			const float *p = verts[OppositeVertex( i, 1 )].xyz;
			float d = (float)( ( ( (double)p[1] * pl[1] + (double)p[0] * pl[0] ) + (double)p[2] * pl[2] ) + pl[3] );
			flat = fabs( d ) < epsilon;
		}
		if ( flat ) {
			e.flags |= AASSURF_EDGE_FLIP;
		} else {
			e.flags &= ~AASSURF_EDGE_FLIP;
		}
	}
}

void jaAASSurface::ChainEdgeLoop( idList<int> &loop ) const {
	struct node_t {
		int		s, t, e;
		int		next;
	};
	int num = loop.Num();
	idList<node_t> nodes;
	idList<int> heads, tails;
	JA_AASListSetNum( nodes, num );
	JA_AASListSetNum( heads, num );
	JA_AASListSetNum( tails, num );
	for ( int k = 0; k < num; k++ ) {
		nodes[k].s = EdgeStart( loop[k] );
		nodes[k].t = EdgeEnd( loop[k] );
		nodes[k].e = loop[k];
		nodes[k].next = -1;
		heads[k] = k;
		tails[k] = k;
	}
	int n = num;
	for ( int i = 0; i < n; i++ ) {
		for ( int j = i + 1; j < n; j++ ) {
			if ( nodes[heads[i]].s == nodes[tails[j]].t ) {
				nodes[tails[j]].next = heads[i];
				heads[i] = heads[j];
			} else if ( nodes[tails[i]].t == nodes[heads[j]].s ) {
				nodes[tails[i]].next = heads[j];
				tails[i] = tails[j];
			} else {
				continue;
			}
			n--;
			for ( int x = j; x < n; x++ ) {
				heads[x] = heads[x + 1];
				tails[x] = tails[x + 1];
			}
			if ( nodes[tails[i]].t != nodes[heads[i]].s ) {
				i--;
			}
			break;
		}
	}
	loop.SetNum( 0, false );
	for ( int i = 0; i < n; i++ ) {
		for ( int k = heads[i]; k != -1; k = nodes[k].next ) {
			loop.Append( nodes[k].e );
		}
	}
}

int jaAASSurface::BoundsPlaneSide( const float plane[4], float epsilon ) const {
	float c[3];
	for ( int i = 0; i < 3; i++ ) {
		float s = bounds[i + 3] + bounds[i];
		c[i] = (float)( (double)s * 0.5 );
	}
	float d = (float)( ( ( (double)c[1] * plane[1] + (double)c[0] * plane[0] ) + (double)c[2] * plane[2] ) + plane[3] );
	float r1 = fabs( (float)( (double)plane[1] * (float)( bounds[4] - c[1] ) ) );
	float r0 = fabs( (float)( (double)plane[0] * (float)( bounds[3] - c[0] ) ) );
	float r2 = fabs( (float)( (double)(float)( bounds[5] - c[2] ) * plane[2] ) );
	float r = (float)( (double)r1 + r0 );
	r = (float)( (double)r + r2 );
	if ( epsilon < (double)d - r ) {
		return 0;
	}
	if ( -epsilon <= (double)r + d ) {
		return 3;
	}
	return 1;
}

int jaAASSurface::KeepFront( const double plane[4], float epsilon, bool keepOn, idList<int> *loop ) {
	jaAASSurface *front, *back;
	int r = Split( plane, epsilon, keepOn, &front, &back, loop, NULL );
	if ( r == 3 ) {
		Swap( *front );
		delete front;
		delete back;
	}
	return r;
}

int jaAASSurface::AddVertex( const float xyz[3] ) {
	int n = verts.Num();
	JA_AASListGrow( vertexEdges, n + 1 );
	vertexEdges[n] = 0;
	jaAASSurfVert v;
	v.xyz[0] = xyz[0];
	v.xyz[1] = xyz[1];
	v.xyz[2] = xyz[2];
	v.flags = 1;
	JA_AASListReserve( verts, n + 1 );
	verts.Append( v );
	return n;
}

void jaAASSurface::RemoveTriangles( const bool *remove ) {
	idList<int> used;
	JA_AASListSetNum( used, verts.Num() );
	idList<int> oldEdgeIndexes;
	JA_AASListSetNum( oldEdgeIndexes, edgeIndexes.Num() );
	idList<jaAASSurfEdge> oldEdges = edges;
	int n = 0;
	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		if ( remove[t / 3] ) {
			continue;
		}
		for ( int j = 0; j < 3; j++ ) {
			used[indexes[t + j]] = 1;
			indexes[n + j] = indexes[t + j];
			oldEdgeIndexes[n + j] = edgeIndexes[t + j];
		}
		if ( hasTriInfo ) {
			triInfo[n / 3] = triInfo[t / 3];
		}
		n += 3;
	}
	indexes.SetNum( n, false );
	if ( hasTriInfo ) {
		triInfo.SetNum( n / 3, false );
	}
	int nv = 0;
	for ( int i = 0; i < verts.Num(); i++ ) {
		if ( used[i] ) {
			verts[nv] = verts[i];
			used[i] = nv++;
		}
	}
	verts.SetNum( nv, false );
	for ( int i = 0; i < indexes.Num(); i++ ) {
		indexes[i] = used[indexes[i]];
	}
	ResetEdges();
	AddTriangleEdges( 0, indexes.Num() );
	for ( int i = 0; i < edgeIndexes.Num(); i++ ) {
		jaAASSurfEdge &e = edges[AbsEdge( edgeIndexes[i] )];
		e.flags = oldEdges[AbsEdge( oldEdgeIndexes[i] )].flags;
		if ( e.numTris != 2 ) {
			e.flags &= ~AASSURF_EDGE_FLIP;
		}
	}
	if ( hasTriInfo ) {
		idList<int> remap;
		JA_AASListSetNum( remap, planes.Num() );
		for ( int i = 0; i < triInfo.Num(); i++ ) {
			remap[triInfo[i].planeNum] = 1;
		}
		int np = 0;
		for ( int i = 0; i < planes.Num(); i++ ) {
			if ( remap[i] ) {
				remap[i] = np;
				planes[np++] = planes[i];
			}
		}
		planes.SetNum( np, false );
		for ( int i = 0; i < triInfo.Num(); i++ ) {
			triInfo[i].planeNum = remap[triInfo[i].planeNum];
		}
	}
}

void jaAASSurface::Append( const jaAASSurface &src, idList<int> &hashHeads, idList<int> &hashChain, bool copyEdgeFlags, bool copyTriInfo ) {
	if ( copyTriInfo ) {
		hasTriInfo = true;
	}
	idList<int> remap;
	JA_AASListSetNum( remap, src.verts.Num() );
	for ( int i = 0; i < src.verts.Num(); i++ ) {
		const jaAASSurfVert &v = src.verts[i];
		if ( !( v.flags & 1 ) ) {
			remap[i] = -1;
			continue;
		}
		int key = ( (int)v.xyz[2] + (int)v.xyz[1] + (int)v.xyz[0] ) & 0x3ff;
		int found = -1;
		if ( hashHeads.Num() ) {
			for ( int k = hashHeads[key]; k != -1; k = hashChain[k] ) {
				const jaAASSurfVert &o = verts[k];
				if ( ( o.flags & 1 ) && o.xyz[0] == v.xyz[0] && o.xyz[1] == v.xyz[1] && o.xyz[2] == v.xyz[2] ) {
					found = k;
					break;
				}
			}
		}
		if ( found != -1 ) {
			remap[i] = found;
			continue;
		}
		int n = AddVertex( v.xyz );
		remap[i] = n;
		if ( !hashHeads.Num() ) {
			JA_AASListSetNum( hashHeads, 1024 );
			memset( hashHeads.Ptr(), 0xff, 1024 * sizeof( int ) );
		}
		if ( hashChain.Num() <= n ) {
			int old = hashChain.Num();
			JA_AASListGrow( hashChain, n + 1 );
			memset( hashChain.Ptr() + old, 0xff, ( n + 1 - old ) * sizeof( int ) );
		}
		hashChain[n] = hashHeads[key];
		hashHeads[key] = n;
	}
	for ( int t = 0; t < src.indexes.Num(); t += 3 ) {
		int a = remap[src.indexes[t]];
		int b = remap[src.indexes[t + 1]];
		int c = remap[src.indexes[t + 2]];
		if ( a == b || a == c || b == c ) {
			continue;
		}
		int tri = AddTriangle( a, b, c );
		if ( copyTriInfo ) {
			const jaAASSurfTri &st = src.triInfo[t / 3];
			int pn = planes.Append( src.planes[st.planeNum] );
			jaAASSurfTri ti;
			ti.flags = st.flags;
			ti.planeNum = pn;
			triInfo.Append( ti );
		}
		if ( copyEdgeFlags ) {
			for ( int j = 0; j < 3; j++ ) {
				edges[AbsEdge( edgeIndexes[tri + j] )].flags |= src.edges[src.AbsEdge( src.edgeIndexes[t + j] )].flags;
			}
		}
	}
}

static int JA_AASCornerOfEdge( const int *ei, int ae ) {
	int a = ei[2] < 0 ? -ei[2] : ei[2];
	int b = ei[1] < 0 ? -ei[1] : ei[1];
	return ( a == ae ? 2 : 0 ) | ( b == ae ? 1 : 0 );
}

static int JA_AASAppendEdge( jaAASSurface &s, int v0, int v1, int t0, int t1, int numTris, int flags ) {
	jaAASSurfEdge edge;
	edge.verts[0] = v0;
	edge.verts[1] = v1;
	edge.tris[0] = t0;
	edge.tris[1] = t1;
	edge.numTris = numTris;
	edge.flags = flags;
	int e = s.edges.Append( edge );
	s.vertexEdgeChain[e] = s.vertexEdges[v0];
	s.vertexEdges[v0] = e;
	return e;
}

static void JA_AASSetEdgeTri( jaAASSurface &s, int e, int tri ) {
	s.edges[s.AbsEdge( e )].tris[e < 0 ? 1 : 0] = tri;
}

int jaAASSurface::SplitEdgeFront( int e, const float point[3], int out[3] ) {
	int ae = AbsEdge( e );
	int v = AddVertex( point );
	edges[ae].verts[1] = v;
	int t = edges[ae].tris[0];
	int k = JA_AASCornerOfEdge( edgeIndexes.Ptr() + t, ae );
	int nt = indexes.Num();
	JA_AASListGrow( vertexEdgeChain, edges.Num() + 2 );
	int pPrev = ( k + 2 ) % 3 + t;
	int pNext = ( k + 1 ) % 3 + t;
	int e1 = JA_AASAppendEdge( *this, indexes[pPrev], v, nt, t, 2, 0x801 );
	int e2 = JA_AASAppendEdge( *this, indexes[pNext], v, -1, nt, 1, edges[ae].flags );
	JA_AASListGrow( indexes, nt + 3 );
	JA_AASListGrow( edgeIndexes, nt + 3 );
	indexes[nt] = v;
	indexes[nt + 1] = indexes[pNext];
	indexes[nt + 2] = indexes[pPrev];
	edgeIndexes[nt] = -e2;
	edgeIndexes[nt + 1] = edgeIndexes[pNext];
	edgeIndexes[nt + 2] = e1;
	JA_AASSetEdgeTri( *this, edgeIndexes[nt + 1], nt );
	indexes[pNext] = v;
	edgeIndexes[pNext] = -e1;
	if ( hasTriInfo ) {
		jaAASSurfTri ti = triInfo[t / 3];
		triInfo.Append( ti );
	}
	out[0] = e1;
	out[1] = 0;
	out[2] = e2;
	return v;
}

int jaAASSurface::SplitEdgeBack( int e, const float point[3], int out[3] ) {
	int ae = AbsEdge( e );
	int v = AddVertex( point );
	edges[ae].verts[1] = v;
	int t = edges[ae].tris[1];
	int k = JA_AASCornerOfEdge( edgeIndexes.Ptr() + t, ae );
	int nt = indexes.Num();
	JA_AASListGrow( vertexEdgeChain, edges.Num() + 2 );
	int pPrev = ( k + 2 ) % 3 + t;
	int pK = k + t;
	int e1 = JA_AASAppendEdge( *this, indexes[pPrev], v, t, nt, 2, 0x801 );
	int e2 = JA_AASAppendEdge( *this, indexes[pK], v, nt, -1, 1, edges[ae].flags );
	JA_AASListGrow( indexes, nt + 3 );
	JA_AASListGrow( edgeIndexes, nt + 3 );
	indexes[nt] = v;
	indexes[nt + 1] = indexes[pPrev];
	indexes[nt + 2] = indexes[pK];
	edgeIndexes[nt] = -e1;
	edgeIndexes[nt + 1] = edgeIndexes[pPrev];
	edgeIndexes[nt + 2] = e2;
	JA_AASSetEdgeTri( *this, edgeIndexes[nt + 1], nt );
	indexes[pK] = v;
	edgeIndexes[pPrev] = e1;
	if ( hasTriInfo ) {
		jaAASSurfTri ti = triInfo[t / 3];
		triInfo.Append( ti );
	}
	out[0] = 0;
	out[1] = e1;
	out[2] = e2;
	return v;
}

int jaAASSurface::SplitEdgeTwoSided( int e, const float point[3], int out[3] ) {
	int ae = AbsEdge( e );
	int v = AddVertex( point );
	edges[ae].verts[1] = v;
	int t0 = edges[ae].tris[0];
	int k0 = JA_AASCornerOfEdge( edgeIndexes.Ptr() + t0, ae );
	int t1 = edges[ae].tris[1];
	int k1 = JA_AASCornerOfEdge( edgeIndexes.Ptr() + t1, ae );
	int nt = indexes.Num();
	JA_AASListGrow( vertexEdgeChain, edges.Num() + 3 );
	int p0Prev = ( k0 + 2 ) % 3 + t0;
	int p0Next = ( k0 + 1 ) % 3 + t0;
	int p1Prev = ( k1 + 2 ) % 3 + t1;
	int p1K = k1 + t1;
	int e1 = JA_AASAppendEdge( *this, indexes[p0Prev], v, nt, t0, 2, 0x801 );
	int e2 = JA_AASAppendEdge( *this, indexes[p1Prev], v, t1, nt + 3, 2, 0x801 );
	int e3 = JA_AASAppendEdge( *this, indexes[p0Next], v, nt + 3, nt, 2, edges[ae].flags );
	JA_AASListGrow( indexes, nt + 6 );
	JA_AASListGrow( edgeIndexes, nt + 6 );
	indexes[nt] = v;
	indexes[nt + 1] = indexes[p0Next];
	indexes[nt + 2] = indexes[p0Prev];
	edgeIndexes[nt] = -e3;
	edgeIndexes[nt + 1] = edgeIndexes[p0Next];
	edgeIndexes[nt + 2] = e1;
	JA_AASSetEdgeTri( *this, edgeIndexes[nt + 1], nt );
	indexes[p0Next] = v;
	edgeIndexes[p0Next] = -e1;
	indexes[nt + 3] = v;
	indexes[nt + 4] = indexes[p1Prev];
	indexes[nt + 5] = indexes[p1K];
	edgeIndexes[nt + 3] = -e2;
	edgeIndexes[nt + 4] = edgeIndexes[p1Prev];
	edgeIndexes[nt + 5] = e3;
	JA_AASSetEdgeTri( *this, edgeIndexes[nt + 4], nt + 3 );
	indexes[p1K] = v;
	edgeIndexes[p1Prev] = e2;
	if ( hasTriInfo ) {
		jaAASSurfTri ti0 = triInfo[t0 / 3];
		jaAASSurfTri ti1 = triInfo[t1 / 3];
		triInfo.Append( ti0 );
		triInfo.Append( ti1 );
	}
	out[0] = e1;
	out[1] = e2;
	out[2] = e3;
	return v;
}

void jaAASSurface::SplitEdge( int e, const float point[3], int out[3] ) {
	const jaAASSurfEdge &edge = edges[AbsEdge( e )];
	if ( edge.numTris == 2 ) {
		SplitEdgeTwoSided( e, point, out );
		return;
	}
	if ( edge.tris[0] != -1 ) {
		SplitEdgeFront( e, point, out );
		return;
	}
	if ( edge.tris[1] != -1 ) {
		SplitEdgeBack( e, point, out );
		return;
	}
	out[0] = 0;
	out[1] = 0;
	out[2] = 0;
}

bool jaAASSurface::CollapseFold( int e, int *keep ) {
	int ae = AbsEdge( e );
	jaAASSurfEdge &E = edges[ae];
	if ( E.numTris != 2 ) {
		return false;
	}
	int t0 = E.tris[0];
	int t1 = E.tris[1];
	int k0 = JA_AASCornerOfEdge( edgeIndexes.Ptr() + t0, ae );
	int k1 = JA_AASCornerOfEdge( edgeIndexes.Ptr() + t1, ae );
	int a = edgeIndexes[( k0 + 1 ) % 3 + t0];
	int b = edgeIndexes[( k1 + 2 ) % 3 + t1];
	int c = edgeIndexes[( k0 + 2 ) % 3 + t0];
	int d = edgeIndexes[( k1 + 1 ) % 3 + t1];
	int p, q, r;
	if ( AbsEdge( a ) == AbsEdge( b ) ) {
		p = c;
		q = d;
		r = a;
	} else if ( AbsEdge( c ) == AbsEdge( d ) ) {
		p = a;
		q = b;
		r = c;
	} else {
		return false;
	}
	int aq = AbsEdge( q );
	int ap = AbsEdge( p );
	if ( ap == aq ) {
		verts[E.verts[1]].flags &= ~AASSURF_VERT_USED;
		*keep = -1;
	} else {
		int x = edges[aq].tris[q < 0 ? 0 : 1];
		edges[ap].tris[p < 0 ? 1 : 0] = x;
		if ( x != -1 ) {
			int kx = JA_AASCornerOfEdge( edgeIndexes.Ptr() + x, aq );
			edgeIndexes[kx + x] = p;
		}
		verts[E.verts[1]].flags &= ~AASSURF_VERT_USED;
		*keep = E.verts[0];
	}
	int hi = t0 < t1 ? t1 : t0;
	int lo = t0 < t1 ? t0 : t1;
	if ( hi != -1 ) {
		RemoveTriangle( hi );
	}
	if ( lo != -1 ) {
		RemoveTriangle( lo );
	}
	RemoveEdge( ae );
	RemoveEdge( aq );
	RemoveEdge( AbsEdge( r ) );
	return true;
}

int jaAASSurface::RemoveEdgeVertex( int e ) {
	int ae = AbsEdge( e );
	int keep;
	if ( CollapseFold( ae, &keep ) ) {
		return keep;
	}
	int removeSide = e >= 0 ? 1 : 0;
	int vr = edges[ae].verts[removeSide];
	for ( int side = 0; side < 2; side++ ) {
		if ( edges[ae].tris[side] == -1 ) {
			continue;
		}
		int u = NextEdgeAroundVertex( vr, side == 0 ? ae : -ae );
		int last = u;
		while ( AbsEdge( u ) != ae ) {
			if ( u == 0 ) {
				last = 0;
				break;
			}
			int next = NextEdgeAroundVertex( vr, -u );
			ReplaceEdgeVertex( u, edges[AbsEdge( u )].verts[1] == vr ? 1 : 0, edges[ae].verts[1 - removeSide] );
			u = next;
			last = u;
		}
		if ( AbsEdge( last ) == ae ) {
			break;
		}
	}
	int t0 = edges[ae].tris[0];
	int t1 = edges[ae].tris[1];
	int hi = t0 < t1 ? t1 : t0;
	int lo = t0 < t1 ? t0 : t1;
	if ( hi != -1 ) {
		RemoveTriangle( hi );
	}
	if ( lo != -1 ) {
		RemoveTriangle( lo );
	}
	verts[edges[ae].verts[removeSide]].flags &= ~AASSURF_VERT_USED;
	int *link = &vertexEdges[edges[ae].verts[0]];
	while ( *link != 0 ) {
		if ( *link == ae ) {
			*link = vertexEdgeChain[ae];
			break;
		}
		link = &vertexEdgeChain[*link];
	}
	jaAASSurfEdge &d = edges[ae];
	d.flags &= ~AASSURF_EDGE_USED;
	d.numTris = 0;
	d.tris[1] = -1;
	d.tris[0] = -1;
	return d.verts[1 - removeSide];
}

float jaAASSurface::VertexRemovalScore( int e, float epsilon ) const {
	float best = 1.0f;
	int ae = AbsEdge( e );
	const jaAASSurfEdge &E = edges[ae];
	int vr = E.verts[e >= 0 ? 1 : 0];
	int vk = E.verts[e < 0 ? 1 : 0];
	for ( int side = 0; side < 2; side++ ) {
		if ( E.tris[side] == -1 ) {
			continue;
		}
		int first = NextEdgeAroundVertex( vr, side == 0 ? ae : -ae );
		int u = first;
		while ( AbsEdge( u ) != ae && u != 0 ) {
			const jaAASSurfEdge &U = edges[AbsEdge( u )];
			if ( U.tris[0] != E.tris[0] && U.tris[0] != E.tris[1] && U.tris[1] != E.tris[0] && U.tris[1] != E.tris[1] ) {
				int tri = U.tris[u < 0 ? 1 : 0];
				if ( TriangleDegeneratesWhenMoved( tri, vr, vk, epsilon ) ) {
					return 0.0f;
				}
				if ( u != first && FindEdge( vk, U.verts[u >= 0 ? 1 : 0] ) != 0 ) {
					return 0.0f;
				}
				int c[3] = { indexes[tri], indexes[tri + 1], indexes[tri + 2] };
				c[( c[2] == vr ? 2 : 0 ) | ( c[1] == vr ? 1 : 0 )] = vk;
				float d[3][3];
				JA_AASSub3( verts[c[1]].xyz, verts[c[0]].xyz, d[0] );
				JA_AASSub3( verts[c[2]].xyz, verts[c[1]].xyz, d[1] );
				JA_AASSub3( verts[c[0]].xyz, verts[c[2]].xyz, d[2] );
				for ( int i = 0; i < 3; i++ ) {
					JA_AASNormalizeFloat( d[i] );
				}
				float q = JA_AASTriQuality( d[0], d[1], d[2] );
				if ( q < best ) {
					best = q;
				}
			}
			u = NextEdgeAroundVertex( vr, -u );
		}
	}
	return best;
}

void jaAASSurface::MarkVertexRing( int v, int e, idList<int> &vertStamp, int stamp ) const {
	vertStamp[v] = stamp;
	for ( int dir = 0; dir < 2; dir++ ) {
		int u = NextEdgeAroundVertex( v, dir == 0 ? e : -e );
		while ( AbsEdge( u ) != AbsEdge( e ) && u != 0 ) {
			const jaAASSurfEdge &U = edges[AbsEdge( u )];
			vertStamp[U.verts[U.verts[0] == v ? 1 : 0]] = stamp;
			u = NextEdgeAroundVertex( v, -u );
		}
	}
	const jaAASSurfEdge &E = edges[AbsEdge( e )];
	vertStamp[E.verts[E.verts[0] == v ? 1 : 0]] = stamp;
}

void jaAASSurface::CollapseCoplanarEdges( float epsilon ) {
	idList<int> vertStamp;
	JA_AASListSetNum( vertStamp, verts.Num() );
	idList<int> edgeStamp;
	JA_AASListSetNum( edgeStamp, edges.Num() );
	for ( int e = 0; e < edgeStamp.Num(); e++ ) {
		edgeStamp[e] = -1;
	}
	int stamp = 0;
	bool changed;
	do {
		changed = false;
		if ( edges.Num() < 2 ) {
			break;
		}
		for ( int e = 1; e < edges.Num(); e++ ) {
			if ( !( edges[e].flags & 1 ) ) {
				continue;
			}
			if ( edgeStamp[e] >= vertStamp[edges[e].verts[0]] && edgeStamp[e] >= vertStamp[edges[e].verts[1]] ) {
				continue;
			}
			edgeStamp[e] = stamp;
			for ( int side = 0; side < 2; side++ ) {
				const jaAASSurfEdge &E = edges[e];
				const jaAASSurfTri t1 = triInfo[E.tris[side] / 3];
				const jaAASSurfTri t2 = triInfo[E.tris[side ^ 1] / 3];
				int v = E.verts[side];
				int u = NextEdgeAroundVertex( v, e );
				bool found = false;
				while ( AbsEdge( u ) != e && u != 0 ) {
					const jaAASSurfEdge &U = edges[AbsEdge( u )];
					const jaAASSurfTri &p1 = triInfo[U.tris[( u < 0 ? 1 : 0 ) ^ side] / 3];
					const jaAASSurfTri &p2 = triInfo[U.tris[( u >= 0 ? 1 : 0 ) ^ side] / 3];
					if ( t1.planeNum == p1.planeNum && t1.flags == p1.flags && t2.planeNum == p2.planeNum && t2.flags == p2.flags && CanCollapseEdge( e, u, epsilon, false ) ) {
						found = true;
						break;
					}
					u = NextEdgeAroundVertex( v, -u );
				}
				if ( found ) {
					stamp++;
					MarkVertexRing( v, e, vertStamp, stamp );
					CollapseEdge( e, u );
					changed = true;
					break;
				}
			}
		}
	} while ( changed );
	MarkUsedVerts();
}

int jaAASSurface::RemoveFlatVertices( float epsilon ) {
	int count = 0;
	for ( int e = 1; e < edges.Num(); e++ ) {
		int flags = edges[e].flags;
		if ( !( flags & 1 ) || !( flags & AASSURF_EDGE_FLIP ) ) {
			continue;
		}
		for ( int side = 0; side < 2; side++ ) {
			int v = edges[e].verts[side];
			if ( verts[v].flags & 2 ) {
				continue;
			}
			verts[v].flags |= 2;
			int u = NextEdgeAroundVertex( v, e );
			while ( AbsEdge( u ) != e && u != 0 ) {
				const jaAASSurfEdge &U = edges[AbsEdge( u )];
				if ( !( U.flags & AASSURF_EDGE_FLIP ) ) {
					break;
				}
				if ( hasTriInfo && triInfo[U.tris[0] / 3].flags != triInfo[U.tris[1] / 3].flags ) {
					break;
				}
				u = NextEdgeAroundVertex( v, -u );
			}
			if ( AbsEdge( u ) != e ) {
				continue;
			}
			int best = side == 0 ? -e : e;
			float bestScore = VertexRemovalScore( best, epsilon );
			u = NextEdgeAroundVertex( v, e );
			while ( AbsEdge( u ) != e ) {
				int au = AbsEdge( u );
				int cand = edges[au].verts[1] == v ? au : -au;
				float score = VertexRemovalScore( cand, epsilon );
				if ( bestScore < score ) {
					best = cand;
					bestScore = score;
				}
				u = NextEdgeAroundVertex( v, -u );
			}
			if ( 0.0f < bestScore ) {
				RemoveEdgeVertex( best );
				count++;
			}
		}
	}
	ClearVertFlags( 2 );
	return count;
}

static inline long double JA_AASPlaneDist( const float *v, const double *p ) {
	return ( ( (long double)v[1] * p[1] + (long double)v[0] * p[0] ) + (long double)v[2] * p[2] ) + p[3];
}

static inline int JA_AASDistSide( long double d, float epsilon ) {
	if ( d > epsilon ) {
		return 0;
	}
	if ( d < -(long double)epsilon ) {
		return 1;
	}
	return 2;
}

bool jaAASSurface::FixAgainst( const jaAASSurface &other, const jaAASLoopRecord &record, int triFlag, float epsilon ) {
	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		if ( triInfo[t / 3].planeNum != record.plane ) {
			triInfo[t / 3].flags |= 2;
		}
	}
	for ( int l = 0; l < record.edges.Num(); l++ ) {
		int le = record.edges[l];
		int ae = other.AbsEdge( le );
		if ( ae >= other.edges.NumAllocated() ) {
			continue;
		}
		int otri = other.edges.Ptr()[ae].tris[le < 0 ? 1 : 0] / 3;
		if ( otri < 0 || otri >= other.triInfo.NumAllocated() ) {
			continue;
		}
		int opn = other.triInfo.Ptr()[otri].planeNum;
		if ( opn < 0 || opn >= other.planes.NumAllocated() ) {
			continue;
		}
		const double *pl = other.planes.Ptr()[opn].p;
		for ( int e = 1; e < edges.Num(); e++ ) {
			const jaAASSurfEdge &E = edges[e];
			if ( !( E.flags & 1 ) ) {
				continue;
			}
			if ( triInfo[E.tris[1] / 3].flags & triInfo[E.tris[0] / 3].flags & 2 ) {
				continue;
			}
			long double d0 = JA_AASPlaneDist( verts[E.verts[0]].xyz, pl );
			long double d1 = JA_AASPlaneDist( verts[E.verts[1]].xyz, pl );
			int s0 = JA_AASDistSide( d0, epsilon );
			int s1 = JA_AASDistSide( d1, epsilon );
			if ( s0 == s1 || ( ( s0 | s1 ) & 2 ) ) {
				continue;
			}
			float point[3];
			EdgeSplitPoint( e, d0, d1, point );
			int out[3];
			if ( E.numTris == 2 ) {
				SplitEdgeTwoSided( e, point, out );
			} else if ( E.tris[0] == -1 ) {
				if ( E.tris[1] != -1 ) {
					SplitEdgeBack( e, point, out );
				}
			} else {
				SplitEdgeFront( e, point, out );
			}
		}
		for ( int t = 0; t < indexes.Num(); t += 3 ) {
			if ( triInfo[t / 3].flags & 2 ) {
				continue;
			}
			bool behind = false;
			for ( int j = 0; j < 3; j++ ) {
				long double d = JA_AASPlaneDist( verts[indexes[t + j]].xyz, pl );
				if ( d <= epsilon && d < -(long double)epsilon ) {
					behind = true;
				}
			}
			if ( !behind ) {
				triInfo[t / 3].flags |= 2;
			}
		}
	}
	bool any = false;
	for ( int t = 0; t < indexes.Num(); t += 3 ) {
		if ( !( triInfo[t / 3].flags & 2 ) ) {
			triInfo[t / 3].flags |= triFlag;
			any = true;
		}
		triInfo[t / 3].flags &= ~2;
	}
	CollapseCoplanarEdges( epsilon );
	RemoveFlatVertices( epsilon );
	FlipEdges( epsilon );
	return any;
}

int jaAASSurface::SplitCapped( const double plane[4], float epsilon, int triFlag, jaAASSurface **front, jaAASSurface **back, idList<int> *frontLoop, idList<int> *backLoop ) {
	idList<int> loops[2];
	int r = Split( plane, epsilon, false, front, back, &loops[0], &loops[1] );
	if ( r != 3 ) {
		if ( frontLoop != NULL ) {
			SortEdgeLoops( loops[0] );
			*frontLoop = loops[0];
		}
		if ( backLoop != NULL ) {
			SortEdgeLoops( loops[1] );
			*backLoop = loops[1];
		}
		return r;
	}
	int n0 = ( *front )->SortEdgeLoops( loops[0] );
	int n1 = ( *back )->SortEdgeLoops( loops[1] );
	if ( n0 < 2 && n1 < 2 ) {
		jaAASSurface *pieces[2] = { *front, *back };
		for ( int s = 0; s < 2; s++ ) {
			jaAASSurface *p = pieces[s];
			p->CollapseLoopEdges( loops[s], epsilon );
			idList<int> poly;
			for ( int i = loops[s].Num() - 1; i >= 0; i-- ) {
				poly.Append( p->EdgeStart( loops[s][i] ) );
			}
			double pl[4];
			for ( int i = 0; i < 4; i++ ) {
				pl[i] = s == 0 ? -plane[i] : plane[i];
			}
			p->TriangulatePolygon( poly.Ptr(), poly.Num(), pl, triFlag, epsilon );
			p->FlipEdges( epsilon );
			if ( !p->boundsValid ) {
				p->CalcBounds();
			}
		}
		if ( frontLoop != NULL ) {
			*frontLoop = loops[0];
		}
		if ( backLoop != NULL ) {
			*backLoop = loops[1];
		}
		return 3;
	}
	float df = ( *front )->MaxPlaneDistance( plane );
	float db = ( *back )->MaxPlaneDistance( plane );
	delete *front;
	delete *back;
	*front = NULL;
	*back = NULL;
	return df <= db ? 1 : 0;
}

static void JA_AASDeleteSurfaces( idList<jaAASSurface *> &list ) {
	for ( int i = 0; i < list.Num(); i++ ) {
		delete list[i];
		list[i] = NULL;
	}
	list.Clear();
}

bool jaAASSurface::Subtract( const jaAASSurface &other, int triFlag, float epsilon, idList<jaAASSurface *> &frags, idList<jaAASLoopRecord> &records, bool *touch ) {
	records.SetNum( 0, false );
	*touch = false;
	frags.SetNum( 0, false );
	jaAASSurface *cur = this;
	float eps2 = epsilon + epsilon;
	idList<int> loop;
	jaAASSurface *front = NULL;
	jaAASSurface *back = NULL;
	for ( int p = 0; p < other.planes.Num(); p++ ) {
		if ( !cur->boundsValid ) {
			cur->CalcBounds();
		}
		const double *pl = other.planes[p].p;
		const float *b = cur->bounds;
		float c[3];
		for ( int i = 0; i < 3; i++ ) {
			float s = b[i] + b[i + 3];
			c[i] = (float)( (double)s * 0.5 );
		}
		double dist = ( ( (double)c[0] * pl[0] + (double)c[1] * pl[1] ) + (double)c[2] * pl[2] ) + pl[3];
		double r = ( fabs( ( (double)b[3] - c[0] ) * pl[0] ) + fabs( ( (double)b[4] - c[1] ) * pl[1] ) ) + fabs( ( (double)b[5] - c[2] ) * pl[2] );
		if ( eps2 < dist - r ) {
			records.SetNum( 0, false );
			if ( cur != this ) {
				delete cur;
			}
			JA_AASDeleteSurfaces( frags );
			return false;
		}
		if ( !( -eps2 <= dist + r ) ) {
			continue;
		}
		int res = cur->SplitCapped( pl, epsilon, triFlag, &front, &back, &loop, NULL );
		if ( res == 0 ) {
			records.SetNum( 0, false );
			if ( cur == this ) {
				if ( loop.Num() ) {
					jaAASLoopRecord &rec = records.Alloc();
					rec.plane = p;
					rec.edges = loop;
				}
			} else {
				int res2 = SplitCapped( pl, epsilon, triFlag, &front, &back, &loop, NULL );
				if ( res2 == 0 ) {
					if ( loop.Num() ) {
						jaAASLoopRecord &rec = records.Alloc();
						rec.plane = p;
						rec.edges = loop;
					}
				} else {
					if ( front != NULL ) {
						delete front;
					}
					if ( back != NULL ) {
						delete back;
					}
				}
			}
			*touch = true;
			if ( cur != this ) {
				delete cur;
			}
			JA_AASDeleteSurfaces( frags );
			return false;
		}
		if ( res == 1 ) {
			continue;
		}
		frags.Append( front );
		if ( cur != this ) {
			delete cur;
		}
		cur = back;
		jaAASLoopRecord &rec = records.Alloc();
		rec.plane = p;
		rec.edges = loop;
	}
	*touch = true;
	for ( int t = 0; t < cur->indexes.Num(); t += 3 ) {
		if ( !( cur->triInfo[t / 3].flags & triFlag ) ) {
			*touch = false;
			break;
		}
	}
	if ( cur != this && cur != NULL ) {
		delete cur;
	}
	return true;
}

static int JA_AASPointOnSegment( const float *a, const float *b, const float *p, float epsilon, float *distSqr ) {
	float dir[3];
	JA_AASSub3( b, a, dir );
	float len = (float)sqrt( (double)JA_AASDot3( dir, dir ) );
	if ( AASSURF_NORMAL_EPSILON <= len ) {
		float inv = (float)( 1.0 / len );
		dir[0] = inv * dir[0];
		dir[1] = dir[1] * inv;
		dir[2] = inv * dir[2];
	} else {
		len = 0.0f;
	}
	if ( !( epsilon <= len ) ) {
		return 0;
	}
	float v[3], w[3];
	JA_AASSub3( p, a, v );
	float t = JA_AASDot3( v, dir );
	for ( int i = 0; i < 3; i++ ) {
		float s = dir[i] * t;
		w[i] = v[i] - s;
	}
	float d = JA_AASDot3( w, w );
	*distSqr = d;
	int r = 0;
	float epsSqr = epsilon * epsilon;
	if ( d < epsSqr ) {
		r = 1;
		if ( -epsilon < t && t < (double)len + epsilon ) {
			r = 3;
		}
		if ( t < epsilon ) {
			r |= 4;
		}
		if ( (double)len - epsilon < t ) {
			r |= 8;
		}
	}
	return r;
}

void jaAASSurface::SplitEdgesAtVerts( const jaAASSurface &other, int edgeFlag, int vertFlag, float epsilon ) {
	for ( int i = 0; i < other.verts.Num(); i++ ) {
		const jaAASSurfVert &p = other.verts[i];
		if ( !( p.flags & 1 ) || !( p.flags & vertFlag ) || ( p.flags & 2 ) ) {
			continue;
		}
		for ( int e = 1; e < edges.Num(); e++ ) {
			const jaAASSurfEdge &E = edges[e];
			if ( !( E.flags & 1 ) || !( E.flags & edgeFlag ) ) {
				continue;
			}
			float dist;
			int r = JA_AASPointOnSegment( verts[E.verts[0]].xyz, verts[E.verts[1]].xyz, p.xyz, epsilon, &dist );
			if ( !( r & 2 ) ) {
				continue;
			}
			if ( r & 4 ) {
				verts[E.verts[0]].flags |= 2;
			} else if ( r & 8 ) {
				verts[E.verts[1]].flags |= 2;
			} else {
				int out[3];
				float point[3] = { p.xyz[0], p.xyz[1], p.xyz[2] };
				SplitEdge( e, point, out );
				verts[verts.Num() - 1].flags |= 6;
			}
			break;
		}
	}
}

void jaAASSurface::FixTJunctions( jaAASSurface &other, int edgeFlag, int vertFlag, float epsilon ) {
	for ( int i = 0; i < verts.Num(); i++ ) {
		jaAASSurfVert &a = verts[i];
		if ( !( vertFlag & a.flags ) ) {
			continue;
		}
		for ( int j = 0; j < other.verts.Num(); j++ ) {
			jaAASSurfVert &b = other.verts[j];
			if ( !( b.flags & vertFlag ) ) {
				continue;
			}
			float d[3];
			JA_AASSub3( a.xyz, b.xyz, d );
			float dist = JA_AASDot3( d, d );
			float epsSqr = epsilon * epsilon;
			if ( dist < epsSqr ) {
				a.flags |= 2;
				b.flags |= 2;
			}
		}
	}
	SplitEdgesAtVerts( other, edgeFlag, vertFlag, epsilon );
	other.SplitEdgesAtVerts( *this, edgeFlag, vertFlag, epsilon );
	ClearVertFlags( 2 );
	other.ClearVertFlags( 2 );
}
