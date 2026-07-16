#ifndef __JA_CM_H__
#define __JA_CM_H__

#include "idlib/geometry/Winding.h"
#include "idlib/bv/Bounds.h"
#include "idlib/math/Plane.h"

class idMaterial;

struct jaCMSide {
	idPlane					plane;
	const idMaterial *		material;
	idWinding				winding;
	int						contentsAdd;
	int						contentsRemove;
};

struct jaCMMesh {
	idStr					modelName;
	idVec3					origin;
	idMat3					axis;
	int						contentsAdd;
	int						contentsRemove;
};

struct jaCMPatch {
	int						width, height;
	idList<idDrawVert>		verts;
	const idMaterial *		material;
	int						contentsAdd;
	int						contentsRemove;
};

struct jaCMEntity {
	idStr					name;
	idDict					epairs;
	idBounds				bounds;
	idList<jaCMSide>		sides;
	idList<int>				brushFirstSide;
	idList<int>				brushEndSide;
	idList<jaCMPatch>		patches;
	idList<jaCMMesh>		meshes;
};

struct jaCMProcNode {
	idPlane					plane;
	int						children[2];
};

void	JA_BaseForPlane( idFixedWinding &w, const idVec3 &normal, const float dist, const float maxCoord );
bool	JA_ClipInPlace( idFixedWinding &w, const idPlane &plane, float epsilon, bool keepOn );
int		JA_SplitInPlace( idFixedWinding &w, const idPlane &plane, float epsilon, idFixedWinding &back );
void	JA_GetPlane( const idFixedWinding &w, idPlane &plane );

void	JA_MaterialFlags( const idMaterial *m, int &contents, int &surfaceFlags );

bool JA_CompileCollision( const char *fileBase, const idList<jaCMEntity *> &entities, const idList<jaCMProcNode> &procNodes );

void JA_DefineSDKMaterials( const idStrList &names );

#endif
