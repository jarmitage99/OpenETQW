/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#ifndef __MATERIALETQW_H__
#define __MATERIALETQW_H__

struct etqwStageParse_t {
	idStr				program;
	idStr				bumpName;
	idStr				specularName;
	idStr				diffuseName;
	idStr				bumpDetailName;
	idStr				specDetailName;
	idStr				diffuseDetailName;
	idStr				detailWeightName;
	int					detailMult[4];
	idStr				parameters;
	int					deformScroll[2];
	int					deformMagnitude;
	int					forceFieldParms[2][4];
	int					waterTint[3];
	int					waterDistortion[4];
	int					waterFresnel;
	int					waterGlare;
	int					waterLerp;
	bool				filter;
	const char *		programFile;
	int					programFlags;
	int					programParms[3][4];
	textureStage_t		secondMatrix;
	textureStage_t		thirdMatrix;
	int					skyMatrix[2][4];
	bool				hasEnvironmentCube;
	int					cull;

						etqwStageParse_t();
};

void					R_ParseImageOptions( idLexer &src, textureFilter_t &tf, textureRepeat_t &trp, textureDepth_t &td, bool &allowPicmip, cubeFiles_t *cubeMap );
newShaderStage_t *		R_AllocNewStage( const newShaderStage_t &stage );
bool					R_EtqwProgramIsOnePass( const char *program );

#endif
