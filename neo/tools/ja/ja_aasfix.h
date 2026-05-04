#ifndef __JA_AASFIX_H__
#define __JA_AASFIX_H__

#include "tools/ja/ja_aassurf.h"

struct jaAASFixEdge {
	int				verts[2];
	int				tris[2];
	int				numTris;
};

struct jaAASFixIsland {
	int				id;
	int				numTris;
	bool			closed;
};

struct jaAASFixCandidate {
	float			cost;
	int				edge;
	int				side;
};

struct jaAASFixNode {
	int				tri;
	int				next;
};

enum {
	AASFIX_NUM_TRIS,
	AASFIX_OPEN_EDGES,
	AASFIX_NONMANIFOLD_EDGES,
	AASFIX_DUPLICATES,
	AASFIX_DANGLING,
	AASFIX_SLIVERS,
	AASFIX_ISLANDS,
	AASFIX_HOLES,
	AASFIX_NONMANIFOLD,
	AASFIX_FOLDS = 9,
	AASFIX_PLANAR_VERTS = 10,
	AASFIX_PLANAR_TRIS = 11,
	AASFIX_QUADS = 12,
	AASFIX_NUM_STATS = 13
};

class jaAASFixer {
public:
	bool			Fix( jaAASSurface *surf, int stats[AASFIX_NUM_STATS] );

private:
	typedef bool ( jaAASFixer::*edgeTest_t )( int e, float dotLimit, float distLimit ) const;

	const float *	Pos( int v ) const { return surf->verts[v].xyz; }
	int				HeadTri( int e, int side ) const { return nodes[edges[e].tris[side]].tri; }

	void			Build( jaAASSurface *s );
	void			Rebuild();
	void			AddTris( int first, int num );
	void			AddTri( int a, int b, int c );
	void			Check( int stats[AASFIX_NUM_STATS] );
	void			Simplify( int stats[AASFIX_NUM_STATS] );

	int				AllocNode( int tri, int next );
	void			RemoveTriFromEdge( int e, int side, int tri );
	void			ReplaceTriInEdge( int e, int side, int from, int to );
	void			UnlinkEdge( int e );
	void			LinkEdge( int e );
	void			FlipTriEdgeSign( int tri, int e );
	int				FindEdge( int a, int b ) const;
	int				OtherEdgeAtVertex( int v, int e ) const;
	void			TriOtherEdges( int tri, int e, int *a, int *b ) const;
	int				OppositeVertex( int e, int side ) const;
	void			MergeEdges( int a, int b );
	void			RemoveTri( int tri );
	void			RelabelVertex( int e, int side );
	void			RemoveEdgeTris( int e );
	int				CollapseEdge( int e, int side );
	void			FixDegenerateEdges( int v, const idList<int> &head, const idList<int> &next );
	void			CollapseAndFix( int e, int side );

	void			TriNormal( int tri, float n[3] ) const;
	bool			IsFlat( int e, float epsilon ) const;
	bool			IsCoplanar( int e, float epsilon ) const;
	bool			IsRidge( int e, float dotLimit, float distLimit ) const;
	bool			IsCrease( int e, float dotLimit, float distLimit ) const;
	bool			IsFold( int e, float dotLimit, float distLimit ) const;
	bool			FoldDistances( int e, float dotLimit, float *d1, float *d2 ) const;
	bool			TriHasFeatureEdge( int tri ) const;
	bool			TriFlipsWhenMoved( int tri, int v, int w ) const;
	float			NormalChange( int tri, int v, int w ) const;
	float			MovedTriQuality( int tri, int v, int w ) const;
	bool			CanCollapse( int e, int side, int tri ) const;
	float			CollapseCost( int e, int side ) const;
	float			VertexScore( int e, int side ) const;
	int				PlanarVertexCandidate( int e, int side ) const;
	void			ChainWalk( int e, int side, edgeTest_t test, float dotLimit, float distLimit, float flatEpsilon, idList<int> &list ) const;
	void			SortChain( idList<int> &list ) const;
	bool			FlipQuad( int e, float epsilon );

	void			RemoveSlivers( int stats[AASFIX_NUM_STATS] );
	void			RemoveFolds( int stats[AASFIX_NUM_STATS] );
	void			RemovePlanarVerts( int stats[AASFIX_NUM_STATS] );
	void			OptimizeQuads( int stats[AASFIX_NUM_STATS] );

	bool			IsManifold( int e ) const;
	bool			IsOpen( int e ) const;
	int				ClassifyTri( int tri ) const;
	void			RemoveDuplicateTris( int stats[AASFIX_NUM_STATS] );
	void			RemoveDanglingTris( int stats[AASFIX_NUM_STATS] );
	void			BuildIslands();
	void			RemoveIslands( int stats[AASFIX_NUM_STATS] );
	bool			HoleNormal( const idList<int> &poly, float normal[3] ) const;
	bool			EarIsConvex( const idList<int> &poly, const float normal[3], int i ) const;
	float			EarScore( const idList<int> &poly, int i ) const;
	bool			EarIsClear( const idList<int> &poly, const float normal[3], int a, int b ) const;
	bool			TriangulateHole( idList<int> &poly );
	void			PatchHoles( int stats[AASFIX_NUM_STATS] );
	float			NonManifoldCost( int e, int side, const idList<int> &head, const idList<int> &next ) const;
	bool			RingRemapped( int e, const idList<int> &remap ) const;
	void			ApplyRemap( const idList<int> &remap );
	void			CollapseNonManifold( int stats[AASFIX_NUM_STATS] );

	jaAASSurface *	surf;
	idList<int>				indexes;
	idList<int>				triFlags;
	idList<jaAASFixEdge>	edges;
	idList<int>				edgeIndexes;
	idList<int>				head0;
	idList<int>				next0;
	idList<int>				head1;
	idList<int>				next1;
	idList<int>				triIsland;
	idList<jaAASFixIsland>	islands;
	idList<jaAASFixNode>	nodes;
	int						freeNode;
};

#endif
