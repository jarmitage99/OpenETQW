#ifndef __JA_SFT_H__
#define __JA_SFT_H__

#include "tools/ja/ja_common.h"
#include "tools/ja/ja_text.h"

enum jaImageSlot_t {
	JA_IMG_HEIGHTMAP,
	JA_IMG_DIFFUSE,
	JA_IMG_LOCAL,
	JA_IMG_DISTRIBUTION,
	JA_IMG_DISTRIBUTIONPATTERN,
	JA_IMG_GLOBALMASK,
	JA_IMG_PROJECTIONPATTERN,
	JA_IMG_COUNT
};

struct jaSftImage {
	idStr			type;
	idStr			name;
	idDict			props;
	bool			IsSet() const { return name.Length() || type.Icmp( "sdTextureTGA_Properties" ); }
};

struct jaSftLayer {
	jaSftImage		images[JA_IMG_COUNT];
	float			alpha;
	idVec3			color;
	idVec2			texScale;
	float			rampWidth;
	float			rotation;
	float			maskRotation;
	idVec2			rotationCenter;
	idStr			surfaceType;
	float			surfaceTypeThreshold;
	idVec2			distributionPatternTexScale;
	float			distributionPatternRotation;
	idStr			blend;
	idVec4			blendParms;
	int				detailTextureType;
	bool			propagateDistribution;
	bool			inverseAlpha;
	bool			clamp;
};

struct jaSftNode {
	idStr					name;
	bool					visible;
	idStr					renderer;
	jaSftLayer				layer;
	const jaStatement *		extra;
	idList<jaSftNode *>		children;
	jaSftNode *				parent;

							jaSftNode() : visible( true ), extra( NULL ), parent( NULL ) {}
							~jaSftNode() { children.DeleteContents( true ); }
};

class jaSurfaceTree {
public:
							jaSurfaceTree() : version( 0 ), root( NULL ) {}
							~jaSurfaceTree() { delete root; }

	bool					Load( const char *path );

	int						version;
	idStr					model;
	idStr					stModel;
	idStr					overlayImage;
	float					overlayImageAlpha;
	idStr					detailTextures[4];
	jaSftNode *				root;
	jaDocument				document;
};

#endif
