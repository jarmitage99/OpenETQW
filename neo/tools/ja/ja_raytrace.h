#ifndef __JA_RAYTRACE_H__
#define __JA_RAYTRACE_H__

#include "tools/ja/ja_mesh.h"

struct jaTraceVert {
	idVec3			xyz;
	byte			color[4];
	idVec3			normal;
	byte			color2[4];
	float			tangent[4];
	idVec2			st;
	float			pad[2];
};

class jaTerrainTrace {
public:
							jaTerrainTrace() : size( 0 ), built( false ) {}

	bool					Build( const jaMesh &mesh, int gridSize = 128, const byte *color = NULL );
	bool					IsBuilt() const { return built; }

	bool					Trace( const idVec3 &start, const idVec3 &end, jaTraceVert &out ) const;

	float					meshMins[3];
	float					meshMaxs[3];

private:
	void					DeriveTangents( const jaMesh &mesh );

	idList<jaTraceVert>		verts;
	idList<float>			planes;
	float					mins[3];
	float					maxs[3];
	float					cellSize[3];
	float					invCellSize[3];
	int						size;
	idList<int>				grid;
	idList<int>				entryTri;
	idList<int>				entryNext;
	bool					built;
};

bool		JA_LWOSurfaceColor( const char *path, byte color[4] );

float		JA_TokenFloat( const char *s );

void		JA_ControlPointAxes( idVec3 &fwd, idVec3 &left, idVec3 &up );

void		JA_DeriveTangents( jaTraceVert *verts, int numVerts, const int *indexes, int numIndexes );

idVec3		JA_RoadUp( const idVec3 up[4], float t );

void		JA_RoadRay( const idVec3 &p, const idVec3 &up, idVec3 &start, idVec3 &end );

idVec3		JA_RoadMegaXY( const jaTerrainTrace &trace, const idVec2 &st );

#endif
