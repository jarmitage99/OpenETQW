#ifndef __JA_PROCB_H__
#define __JA_PROCB_H__

#include "tools/ja/ja_world.h"

struct jaCompileOptions {
	bool		noFlood;
	bool		noCurves;
	bool		verbose;
	bool		noCM;

				jaCompileOptions() : noFlood( false ), noCurves( false ), verbose( false ), noCM( false ) {}
};

class jaEntityCompiler;

bool JA_CompileProcb( const jaWorld &world, const char *mapBase, const char *terrainModel, const jaCompileOptions &options, const jaEntityCompiler *ents = NULL );

#endif
