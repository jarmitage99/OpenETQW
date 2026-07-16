#ifndef __JA_MESH_H__
#define __JA_MESH_H__

#include "tools/ja/ja_common.h"
#include "idlib/bv/Bounds.h"

struct jaMeshVert {
	idVec3			xyz;
	idVec2			st;
	idVec3			normal;
	idVec4			tangent;
	int				point;
};

class jaMesh {
public:
	bool					LoadLWO( const char *path );

	void					EngineOrder();

	idList<jaMeshVert>		verts;
	idBounds				bounds;
};

#endif
