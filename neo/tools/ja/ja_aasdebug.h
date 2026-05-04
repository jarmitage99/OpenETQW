#ifndef __JA_AASDEBUG_H__
#define __JA_AASDEBUG_H__

#include "tools/ja/ja_aasareas.h"

bool	JA_AASWriteDebugModel( const char *dir, const char *name, const char *material, const jaAASSurface &surf );
void	JA_AASDebugTris( const char *dir, const jaAASSurface &cspace );
void	JA_AASDebugBSP( const char *dir, const jaAASEdgeBSP &bsp );
void	JA_AASDebugClusters( const char *dir, const jaAASStore &file, int leakArea, const idList<idVec3> &leakPath );

#endif
