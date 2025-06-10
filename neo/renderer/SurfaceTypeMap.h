#ifndef __SURFACETYPEMAP_H__
#define __SURFACETYPEMAP_H__

#include "idlib/Str.h"
#include "idlib/containers/List.h"
#include "idlib/containers/StrList.h"
#include "idlib/math/Vector.h"

class idSurfaceTypeMap {
public:
	const char *			GetName() const { return name.c_str(); }
	const char *			GetSurfaceType( const idVec2 &tc, idVec3 *color = NULL ) const;

	static const idSurfaceTypeMap *	Find( const char *name );

private:
	bool					Load( const char *fileName );

	idStr					name;
	int						width;
	int						height;
	idStrList				surfaceTypes;
	idList<byte>			map;
	idList<byte>			colors;
};

#endif
