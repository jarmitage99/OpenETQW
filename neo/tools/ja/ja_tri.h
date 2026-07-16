#ifndef __JA_TRI_H__
#define __JA_TRI_H__

#include "idlib/bv/Bounds.h"

struct jaIndexTreeNode {
	idBounds			bounds;
	int					firstIndex;
	int					endIndex;
	int					kids[2];
};

void	JA_OrderIndexes( int numIndexes, int *indexes );
void	JA_GenerateIndexTree( const idVec3 *xyz, int numIndexes, int *indexes, idList<jaIndexTreeNode> &tree );

#endif
