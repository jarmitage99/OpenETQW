#ifndef __JA_AASSURF_H__
#define __JA_AASSURF_H__

#include "idlib/containers/List.h"

struct jaAASSurfVert {
	float			xyz[3];
	int				flags;
};

struct jaAASSurfEdge {
	int				verts[2];
	int				tris[2];
	int				numTris;
	int				flags;
};

struct jaAASSurfTri {
	int				flags;
	int				planeNum;
};

struct jaAASSurfPlane {
	double			p[4];
};

enum {
	AASSURF_VERT_USED = 1,
	AASSURF_EDGE_USED = 1,
	AASSURF_EDGE_MARK = 2,
	AASSURF_EDGE_FLIP = 0x800
};

struct jaAASLoopRecord {
	int				plane;
	idList<int>		edges;
};

template< class type >
void JA_AASListSetNum( idList<type> &list, int num ) {
	int old = list.Num();
	if ( num > list.NumAllocated() ) {
		list.Resize( num );
	}
	list.SetNum( num, false );
	if ( num > old ) {
		memset( list.Ptr() + old, 0, ( num - old ) * sizeof( type ) );
	}
}

template< class type >
void JA_AASListReserve( idList<type> &list, int num ) {
	if ( num > list.NumAllocated() ) {
		list.Resize( Max( num, list.NumAllocated() * 2 ) );
	}
}

template< class type >
void JA_AASListGrow( idList<type> &list, int num ) {
	JA_AASListReserve( list, num );
	JA_AASListSetNum( list, num );
}

class jaAASSurface {
public:
					jaAASSurface( int granularity = 1024 );
					~jaAASSurface();

	void			Swap( jaAASSurface &other );
	void			Copy( const jaAASSurface &other );

	void			Write( idFile *f ) const;
	bool			Read( idFile *f );
	unsigned int	Checksum() const;

	int				AbsEdge( int e ) const { return e < 0 ? -e : e; }
	int				EdgeStart( int e ) const { return e < 0 ? edges[-e].verts[1] : edges[e].verts[0]; }
	int				EdgeEnd( int e ) const { return e < 0 ? edges[-e].verts[0] : edges[e].verts[1]; }

	void			InitBox( const float box[6], bool planes );
	void			ResetEdges();
	void			AddTriangleEdges( int firstIndex, int numIndexes );
	void			SetIndexes( const int *list, int num );
	void			SetTriPlanes( const int *flags, int numTris );
	void			Compact();
	void			MarkUsedVerts();
	void			RemoveEdge( int e );
	void			ReplaceEdgeFlags( int from, int to );
	void			ClearVertFlags( int mask );
	void			ClearEdgeFlags( int mask );
	void			MarkTriFlagEdges( int triMask, int edgeFlag );
	void			MarkEdgeVerts( int edgeFlag, int vertFlag );
	void			CalcBounds();
	int				FindEdge( int v0, int v1 ) const;
	int				OppositeVertex( int e, int side ) const;
	int				NextEdgeAroundVertex( int v, int e ) const;
	void			EdgeSplitPoint( int e, long double d0, long double d1, float out[3] ) const;
	void			ClassifyVerts( const double plane[4], float epsilon, double *dists, unsigned char *sides, int counts[3] ) const;
	float			MaxPlaneDistance( const double plane[4] ) const;
	void			RemoveDoubleSidedEdges( idList<int> &loop ) const;
	void			MarkTrisInsideLoop( const idList<int> &loop, int triFlag );
	int				AddTriangle( int v0, int v1, int v2 );
	void			TriangulatePolygon( const int *poly, int numPoints, const double plane[4], int triFlag, float epsilon );
	void			RemoveTriangle( int tri );
	int				ReplaceEdgeVertex( int e, int side, int v );
	int				CollapseEdge( int e1, int e2 );
	bool			TriangleDegeneratesWhenMoved( int tri, int v, int to, float epsilon ) const;
	bool			CanCollapseEdge( int e1, int e2, float epsilon, bool allowOpen ) const;
	void			CollapseLoopEdges( idList<int> &loop, float epsilon );
	int				SortEdgeLoops( idList<int> &loop );
	bool			FlipEdge( int e, float epsilon );
	void			FlipEdges( float epsilon );
	int				ClipByPlane( const double plane[4], float epsilon, int triFlag, bool noLoopFlag, idList<int> *loopOut );
	void			MarkFlippableEdges( float epsilon );
	void			ChainEdgeLoop( idList<int> &loop ) const;
	int				BoundsPlaneSide( const float plane[4], float epsilon ) const;
	int				KeepFront( const double plane[4], float epsilon, bool keepOn, idList<int> *loop );
	void			RemoveTriangles( const bool *remove );
	int				AddVertex( const float xyz[3] );
	void			Append( const jaAASSurface &src, idList<int> &hashHeads, idList<int> &hashChain, bool copyEdgeFlags, bool copyTriInfo );
	int				Split( const double plane[4], float epsilon, bool keepOn, jaAASSurface **front, jaAASSurface **back, idList<int> *frontLoop, idList<int> *backLoop ) const;
	int				SplitEdgeFront( int e, const float point[3], int out[3] );
	int				SplitEdgeBack( int e, const float point[3], int out[3] );
	int				SplitEdgeTwoSided( int e, const float point[3], int out[3] );
	void			SplitEdge( int e, const float point[3], int out[3] );
	bool			CollapseFold( int e, int *keep );
	int				RemoveEdgeVertex( int e );
	float			VertexRemovalScore( int e, float epsilon ) const;
	void			CollapseCoplanarEdges( float epsilon );
	void			MarkVertexRing( int v, int e, idList<int> &vertStamp, int stamp ) const;
	int				RemoveFlatVertices( float epsilon );
	bool			FixAgainst( const jaAASSurface &other, const jaAASLoopRecord &record, int triFlag, float epsilon );
	int				SplitCapped( const double plane[4], float epsilon, int triFlag, jaAASSurface **front, jaAASSurface **back, idList<int> *frontLoop, idList<int> *backLoop );
	bool			Subtract( const jaAASSurface &other, int triFlag, float epsilon, idList<jaAASSurface *> &frags, idList<jaAASLoopRecord> &records, bool *touch );
	void			SplitEdgesAtVerts( const jaAASSurface &other, int edgeFlag, int vertFlag, float epsilon );
	void			FixTJunctions( jaAASSurface &other, int edgeFlag, int vertFlag, float epsilon );

	idList<jaAASSurfVert>	verts;
	idList<int>				indexes;
	idList<jaAASSurfEdge>	edges;
	idList<int>				edgeIndexes;
	idList<int>				vertexEdges;
	idList<int>				vertexEdgeChain;
	idList<jaAASSurfTri>	triInfo;
	idList<jaAASSurfPlane>	planes;
	int						userData;
	float					bounds[6];
	int						granularity;
	bool					hasTriInfo;
	bool					boundsValid;
	int						boundsStale;
	int						heapHandle;
};

class jaAASHeapTrace {
public:
	idList<int>				ops;
	int						numAllocs;
};

struct jaAASHeapStale {
	unsigned char			bytes[24];
};

inline float JA_AASDot3( const float *a, const float *b ) {
	return (float)( ( (double)a[0] * b[0] + (double)a[1] * b[1] ) + (double)a[2] * b[2] );
}

inline void JA_AASSub3( const float *a, const float *b, float *out ) {
	out[0] = a[0] - b[0];
	out[1] = a[1] - b[1];
	out[2] = a[2] - b[2];
}

inline void JA_AASCross3( const float *a, const float *b, float *out ) {
	out[0] = (float)( (double)a[1] * b[2] - (double)a[2] * b[1] );
	out[1] = (float)( (double)a[2] * b[0] - (double)a[0] * b[2] );
	out[2] = (float)( (double)a[0] * b[1] - (double)a[1] * b[0] );
}

void	JA_AASResetSurfacePool();
int		JA_AASHeapAlloc( int size );
int		JA_AASHeapAllocAligned( int size );
void	JA_AASHeapFree( int handle );
void	JA_AASHeapStore( int handle, int offset, const void *data, int bytes );
void	JA_AASHeapStoreAligned( int handle, int firstByte, const void *data, int bytes );
void	JA_AASHeapFreeAligned( int handle, const void *data, int bytes );
void	JA_AASHeapBeginTrace( jaAASHeapTrace *trace );
void	JA_AASHeapEndTrace();
void	JA_AASHeapReplay( const jaAASHeapTrace &trace, idList<jaAASHeapStale> &stale );
bool	JA_AASPointNearLine( const float a[3], const float b[3], const float p[3], float epsilon, float *distSqr );
void	JA_AASExpandPlane( double out[4], const double plane[4], const float bbox[6] );
void	JA_AASTrianglePlane( const float *v0, const float *v1, const float *v2, double out[4] );
float	JA_AASTriQuality( const float *a, const float *b, const float *c );
void	JA_AASNormalizeFloat( float *v );
bool	JA_AASBrushSurface( jaAASSurface &s, const float *planes, const int *flags, int numPlanes, const float bbox[6], float epsilon );

#endif
