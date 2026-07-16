#ifndef __JA_RPROG_H__
#define __JA_RPROG_H__

#include "tools/ja/ja_common.h"

const int JA_MAX_BLEND_PARMS = 9;

struct jaRenderProgram {
	idStr			name;
	idStr			vertexText;
	idStr			fragmentText;
	unsigned int	vertexProgram;
	unsigned int	fragmentProgram;
	int				fragmentParmSlot[JA_MAX_BLEND_PARMS];
};

struct jaBlendDecl {
	idStr			name;
	bool			colorMod;
	bool			heightMap;
	bool			normalMod;
	bool			hasBlendFunc;
	unsigned int	blendSrc, blendDst;
	idStr			program;
	int				numParms;
	int				parmIndex[2];
	idStr			parmExprs[2][4];
};

class jaRenderProgs {
public:
	bool				LoadMegaGen();

	const jaRenderProgram *	FindProgram( const char *name );
	const jaBlendDecl *		FindBlend( const char *name ) const;

	bool				Bind( const jaRenderProgram *prog );
	void				FreeGL();

	static float		EvalExpression( const char *expr, const float parms[4] );

private:
	struct template_t {
		idStr			name;
		idStrList		parms;
		idStrList		defaults;
		idStr			text;
	};
	struct rawProgram_t {
		idStr			name;
		idStr			vertex, fragment;
		idStr			vertexRef, fragmentRef;
	};

	bool				ParseFile( const char *path );
	idStr				Preprocess( const char *text, bool vertex, idStrList &defines, int depth );
	idStr				ExpandTemplates( const char *text, int depth );
	static void			BindParms( idStr &text, int *slotOfParm );

	idList<template_t>			templates;
	idList<rawProgram_t>		raw;
	idList<jaRenderProgram *>	programs;
	idList<jaBlendDecl>			blends;
};

#endif
