#ifndef __JA_WORLD_H__
#define __JA_WORLD_H__

#include "tools/ja/ja_common.h"
#include "tools/ja/ja_text.h"

struct jaObject {
	idStr					kind;
	idStr					name;
	idStrList				groups;
	bool					hidden;
	int						flags;
	const jaStatement *		body;

							jaObject() : hidden( false ), flags( 0 ), body( NULL ) {}
};

float JA_LexFloat( const char *text );

void JA_ReadObjects( const jaStatement &block, idList<jaObject> &objects );

struct jaTransform {
	idVec3					origin;
	idMat3					axis;
	bool					hasTranslation;
	bool					hasRotation;

							jaTransform() : origin( vec3_origin ), axis( mat3_identity ), hasTranslation( false ), hasRotation( false ) {}
	void					Read( const jaStatement *body );
	idVec3					Apply( const idVec3 &v ) const { return origin + v * axis; }
};

struct jaBrushFace {
	idPlane					plane;
	float					texMatrix[2][3];
	float					texBounds[2][2];
	idStr					material;
};

struct jaPatch {
	idDict					dict;
	jaTransform				transform;
	bool					allowThicken;
	bool					allowCap;
	bool					thickenAllEdges;
	bool					useExplicitSubdivisions;
	int						explicitSubdivisions[2];
	float					texMatrix[2][3];
	float					texBounds[2][2];
	idStr					material;
	int						width;
	int						height;
	idList<idDrawVert>		verts;
};

struct jaPrimitive {
	jaObject				object;
	jaTransform				transform;
	idList<jaBrushFace>		faces;
	idDict					dict;
	jaPatch *				patch;

							jaPrimitive() : patch( NULL ) {}
};

struct jaWorldEntity {
	jaObject				object;
	idStr					classname;
	idDict					dict;
	idStrList				keys;
	idStrList				values;
	jaTransform				transform;
	bool					hasTransform;
	idList<jaPrimitive *>	primitives;

							jaWorldEntity() : hasTransform( false ) {}
							~jaWorldEntity();
};

struct jaWorldGroup {
	jaObject				object;
	int						state;
	idDict					properties;
	idStrList				levels;
};

struct jaWorldReference {
	jaObject				object;
	jaTransform				transform;
	idStr					url;
	idStr					path;
};

class jaWorld {
public:
							jaWorld() : version( 0 ) {}
							~jaWorld();

	bool					Load( const char *path );

	idStr					fileName;
	int						version;
	idDict					settings;
	idList<jaWorldGroup>	groups;
	idList<jaWorldEntity *>	entities;
	idList<jaWorldReference> references;
	idStrList				terrainFiles;
	jaDocument				document;

	const jaWorldGroup *	FindGroup( const char *name ) const;
};

#endif
