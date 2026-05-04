#ifndef __JA_AASAREAS_H__
#define __JA_AASAREAS_H__

#include "tools/ja/ja_aassurf.h"

enum {
	AASSET_MAXSTEPHEIGHT,
	AASSET_MAXBARRIERHEIGHT,
	AASSET_MAXWATERJUMPHEIGHT,
	AASSET_MAXFALLHEIGHT,
	AASSET_MINFLOORCOS,
	AASSET_MINHIGHCEILING,
	AASSET_GROUNDSPEED,
	AASSET_WATERSPEED,
	AASSET_LADDERSPEED,
	AASSET_WALLCORNEREDGERADIUS,
	AASSET_LEDGECORNEREDGERADIUS,
	AASSET_OBSTACLEPVSRADIUS
};

struct jaAASSettings {
	int				type;
	float			bbox[6];
	int				primitiveMode[4];
	float			gravity[3];
	float			gravityDir[3];
	float			invGravityDir[3];
	float			gravityValue;
	float			f[12];
	int				tt[4];
	idStr			fileExtension;
};

struct jaAASBSPNode {
	double			plane[4];
	jaAASBSPNode *	parent;
	jaAASBSPNode *	children[2];
	jaAASSurface *	surface;
	float			cullBounds[6];
	int				areaNum;
	int				floorColor;
	idList<int>		edges;
	int				type;
	int				flags;
	float			height;
	int				nodeNum;
};

struct jaAASBSPEdge {
	int				flags;
	int				verts[2];
	jaAASBSPNode *	nodes[2];
};

struct jaAASFloor {
	int				index;
	float			area;
	float			min;
	float			max;
	bool			isOutside;
	bool			hasHighCeiling;
	idList<int>		triangles;
	idList<int>		edges;
	jaAASSurface *	surface;
};

class jaAASEdgeBSP {
public:
					jaAASEdgeBSP();
					~jaAASEdgeBSP();

	void			Build( jaAASSurface *surface, const float up[3], int walkFlag, int ignoreFlag, int edgeFlag, float minFloorThickness, float minCornerArea, float minHighCeiling );
	void			StitchEdges( float epsilon );
	void			MergeColinearEdges( const float up[3], float normalEpsilon, float lineEpsilon );
	void			CleanFloors();
	void			MergeFloors( float epsilon );
	void			CompactVertices();
	void			AssignFloorColors( int numColors, int minDelta );

	float			bounds[6];
	float			normal[3];
	int				edgeFlag;
	int				walkFlag;
	int				ignoreFlag;
	float			minFloorThickness;
	float			minCornerArea;
	float			minHighCeiling;
	jaAASBSPNode *	root;
	idList<jaAASBSPNode *> nodes;
	idList<jaAASBSPNode *> dead;
	int				numSplits;
	int				numStitchedEdges;
	int				numMergedColinearEdges;
	int				numCollapsedFloors;
	int				numPairwiseMergedFloors;
	int				numThreeTwoMergedFloors;
	int				numPairwiseAfterThreeTwoMergedFloors;
	int				numPrunedNodes;
	idList<idVec3>	vertices;
	idHashIndex		vertexHash;
	float			boxMins[3];
	float			boxInvSize[3];
	float			boxHalfSize[3];
	idList<jaAASBSPEdge> edges;
	idList<int>		firstVertexEdges;
	idList<int>		firstVertexEdgeChain;
	idList<int>		secondVertexEdges;
	idList<int>		secondVertexEdgeChain;

private:
	jaAASBSPNode *	AllocNode();
	int				FindSplitter( jaAASSurface *s );
	void			BuildNode( jaAASBSPNode *node );
	void			ProcessLeaf( jaAASBSPNode *node );
	int				FindVertex( const float v[3], float epsilon );
	void			LinkEdge( int e );
	int				FindOrCreateEdge( jaAASBSPNode *node, int v0, int v1, int flags );
	void			FloorNodeEdges( jaAASBSPNode *node, const jaAASSurface *surf, const jaAASFloor *floor );
	void			FloorHeights( const jaAASSurface *surf, jaAASFloor *floor );
	void			UnlinkEdge( int e );
	void			CollectVertices( jaAASBSPNode *node, const float bounds[6], idList<int> &list );
	int				SplitEdgeAtVertex( int e, int v );
	int				FindMergeableEdge( int e ) const;
	void			MergeEdge( int e, int other );
	void			MergeDuplicateEdges();
	bool			MergeColinear( int e1, int e2, const float up[3], float normalEpsilon, float lineEpsilon );
	void			ClearEdgeNode( int signedEdge );
	void			RemoveBackTracks();
	bool			HasDuplicateEdge( int e ) const;
	void			CollapseFloors();
	jaAASBSPNode *	OtherNode( int signedEdge ) const;
	bool			CanMergeFloors( jaAASBSPNode *a, jaAASBSPNode *b, float epsilon ) const;
	void			ExtractSharedEdges( jaAASBSPNode *a, jaAASBSPNode *b, idList<int> &shared );
	void			ReplaceNode( jaAASBSPNode *node, const float bounds[6], jaAASBSPNode *from, jaAASBSPNode *to );
	void			MergeFloorPair( jaAASBSPNode *a, jaAASBSPNode *b );
	void			MergeFloorPairs( float epsilon );
	jaAASBSPNode *	OwnerNode( int signedEdge ) const;
	void			EdgeStartPos( int signedEdge, float out[3] ) const;
	void			EdgeEndPos( int signedEdge, float out[3] ) const;
	void			EdgeVerticalPlane( int signedEdge, double plane[4] ) const;
	void			ClassifyNode( jaAASBSPNode *node, const double plane[4], idList<double> &dists, idList<int> &sides, int counts[3] ) const;
	bool			SideRatio( jaAASBSPNode *node, const double plane[4], float *ratio ) const;
	int				SplitFloorNode( jaAASBSPNode *node, const double plane[4], jaAASBSPNode **newNode );
	bool			MergeThreeFloors( jaAASBSPNode *a, jaAASBSPNode *b, jaAASBSPNode *c );
	bool			ThreeTwo( jaAASBSPNode *a, jaAASBSPNode *b, jaAASBSPNode *c, idList<jaAASBSPNode *> &list, float epsilon );
	bool			TryThreeTwo( jaAASBSPNode *node, idList<jaAASBSPNode *> &list, float epsilon );
	void			RepairAfterThreeTwo( idList<jaAASBSPNode *> &list, float epsilon );
	void			MergeColinearNode( jaAASBSPNode *node, const float up[3], float normalEpsilon, float lineEpsilon );
};

struct jaAASFileEdge {
	int				verts[2];
	int				flags;
};

struct jaAASFileArea {
	unsigned short	travelFlags;
	unsigned short	flags;
	int				numEdges;
	int				firstEdge;
	short			cluster;
	unsigned short	clusterAreaNum;
	int				obstaclePVSOffset;
	int				reach;
	int				revReach;
};

struct jaAASFileNode {
	unsigned short	planeNum;
	unsigned short	flags;
	int				children[2];
};

struct jaAASReach {
	unsigned short	travelFlags;
	unsigned short	travelTime;
	unsigned short	fromAreaNum;
	unsigned short	toAreaNum;
	short			start[3];
	short			end[3];
	int				areaTTOfsAndNumber;
	int				next;
	int				revNext;
};

struct jaAASPortal {
	unsigned short	areaNum;
	short			clusters[2];
	unsigned short	clusterAreaNum[2];
	unsigned short	maxAreaTravelTime;
};

struct jaAASCluster {
	int				numAreas;
	int				numReachableAreas;
	int				numPortals;
	int				firstPortal;
};

struct jaAASReachName {
	char			name[128];
	int				index;
};

class jaAASStore {
public:
	jaAASSettings			settings;
	idList<idVec4>			planes;
	idList<idVec3>			vertices;
	idList<jaAASFileEdge>	edges;
	idList<int>				edgeIndex;
	idList<jaAASFileArea>	areas;
	idList<jaAASFileNode>	nodes;
	idList<jaAASReach>		reach;
	idList<jaAASPortal>		portals;
	idList<int>				portalIndex;
	idList<jaAASCluster>	clusters;
	idList<byte>			obstaclePVS;
	idList<jaAASReachName>	reachNames;
	float					up[3];

	void			Store( jaAASEdgeBSP &bsp, const float invGravityDir[3] );
	void			EdgeBounds( int e, float b[6] ) const;
	void			AreaBounds( int a, float b[6] ) const;
	int				PointAreaNum( const float p[3] ) const;
	void			LinkReach();

private:
	idList<int>		planeHeads;
	idList<int>		planeChain;
	idList<int>		edgeHeads;
	idList<int>		edgeChain;

	int				FindPlane( const float plane[4], float normalEps, float distEps );
	int				FindEdge( int v0, int v1, int bspFlags );
	bool			StoreArea( jaAASEdgeBSP &bsp, jaAASBSPNode *node, int *out );
	int				StoreNode( jaAASEdgeBSP &bsp, jaAASBSPNode *node );
};

bool		JA_AASReadSettings( const char *path, jaAASSettings &s );
void		JA_AASReachability( jaAASStore &file, const jaAASSurface &surf, const char *reachPath );
void		JA_AASClusters( jaAASStore &file, int &leakArea, idList<idVec3> &leakPath );
void		JA_AASObstaclePVS( jaAASStore &file );
bool		JA_AASWriteFile( const jaAASStore &file, const char *name );
void		JA_AASFileStats( const jaAASStore &file );
long double	JA_AASPlaneDistX( const float *v, const double *p );
bool		JA_AASTriNormalX( const float *v0, const float *v1, const float *v2, double stored[3], long double n[3], const float **pivot );
void		JA_AASDebugWrite( const char *name, const jaAASSurface *const *surfs, int num );
void		JA_AASDebugWriteBSP( const char *name, const jaAASEdgeBSP &bsp );
void		JA_AASDebugWriteStore( const char *name, const jaAASStore &store );

#endif
