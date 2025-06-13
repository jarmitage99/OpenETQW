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

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/Material.h"
#include "renderer/MaterialETQW.h"

idCVar r_etqwShowUnhandledPrograms( "r_etqwShowUnhandledPrograms", "0", CVAR_RENDERER | CVAR_BOOL, "print the unlit stages with an ETQW render program the port doesn't have" );

etqwStageParse_t::etqwStageParse_t() {
	for ( int p = 0; p < 2; p++ ) {
		for ( int i = 0; i < 4; i++ ) {
			forceFieldParms[p][i] = -1;
		}
	}
	for ( int i = 0; i < 3; i++ ) {
		waterTint[i] = -1;
	}
	for ( int i = 0; i < 4; i++ ) {
		waterDistortion[i] = -1;
	}
	waterFresnel = waterGlare = waterLerp = -1;
	for ( int i = 0; i < 4; i++ ) {
		detailMult[i] = -1;
	}
	deformScroll[0] = deformScroll[1] = deformMagnitude = -1;
	filter = false;
	programFile = NULL;
	programFlags = 0;
	for ( int p = 0; p < 3; p++ ) {
		for ( int i = 0; i < 4; i++ ) {
			programParms[p][i] = -1;
		}
	}
	memset( &secondMatrix, 0, sizeof( secondMatrix ) );
	memset( &thirdMatrix, 0, sizeof( thirdMatrix ) );
	for ( int i = 0; i < 4; i++ ) {
		skyMatrix[0][i] = skyMatrix[1][i] = -1;
	}
	hasEnvironmentCube = false;
	cull = 0;
}

enum {
	EP_AMBIENT_CUBE		= BIT( 0 ),
	EP_ENV_OR_AMBIENT	= BIT( 1 ),
	EP_CURRENT_RENDER	= BIT( 2 ),
	EP_DEPTH_ALWAYS		= BIT( 3 ),
	EP_WATER			= BIT( 4 ),
	EP_TREE_SHADOW		= BIT( 5 ),
	EP_SKY_GRADIENT		= BIT( 6 )
};

typedef struct {
	const char *		name;
	const char *		file;
	int					flags;
} etqwProgramFile_t;

static const etqwProgramFile_t etqwProgramFiles[] = {
	{ "trivialFogout",						"etqw_fogout.vfp",			0 },
	{ "trivialFogged",						"etqw_fogged.vfp",			0 },
	{ "trivialDetailmap",					"etqw_detailmap.vfp",		0 },
	{ "trivialBlendy",						"etqw_blendy.vfp",			0 },
	{ "trivialRGBWithTextureMatrix",		"etqw_rgb.vfp",				0 },
	{ "trivialEdgeFade",					"etqw_edgefade.vfp",		0 },
	{ "trivial_distance",					"etqw_distance.vfp",		0 },
	{ "sfx/foggyWaterSurface",				"etqw_foggywater.vfp",		0 },
	{ "sfx/deploy",							"etqw_deploy.vfp",			0 },
	{ "sfx/displace",						"etqw_displace.vfp",		0 },
	{ "sfx/visor",							"etqw_visor.vfp",			EP_ENV_OR_AMBIENT },
	{ "game/scopeModel",					"etqw_scopemodel.vfp",		EP_CURRENT_RENDER },
	{ "game/scope",							"etqw_scope.vfp",			EP_CURRENT_RENDER },
	{ "sfx/blendDecalBlendFade",			"etqw_decalfade.vfp",		0 },
	{ "sfx/blendFilterFade",				"etqw_filterfade.vfp",		0 },
	{ "sfx/fadeedge",						"etqw_fadeedge.vfp",		0 },
	{ "sfx/desaturate",						"etqw_desaturate.vfp",		0 },
	{ "sfx/ambsunDecal",					"etqw_ambsun.vfp",			EP_AMBIENT_CUBE },
	{ "sfx/ambsunDecalAlways",				"etqw_ambsun.vfp",			EP_AMBIENT_CUBE | EP_DEPTH_ALWAYS },
	{ "sfx/horizon",						"etqw_horizon.vfp",			EP_AMBIENT_CUBE },
	{ "sfx/feAmbDecal",						"etqw_feambdecal.vfp",		EP_AMBIENT_CUBE },
	{ "sfx/feAmbDecal_cloud",				"etqw_feambdecal_cloud.vfp",	EP_AMBIENT_CUBE },
	{ "sfx/atmos",							"etqw_atmos.vfp",			0 },
	{ "water/shoreline_wetshine",			"etqw_wetshine.vfp",		EP_WATER },
	{ "water/runningwater",					"etqw_runningwater.vfp",	EP_WATER | EP_CURRENT_RENDER },
	{ "water/runningwaterEnv",				"etqw_runningwaterenv.vfp",	EP_WATER | EP_CURRENT_RENDER | EP_ENV_OR_AMBIENT },
	{ "water/wake_cube",					"etqw_wakecube.vfp",		EP_WATER | EP_CURRENT_RENDER | EP_ENV_OR_AMBIENT },
	{ "filterVertexColorWithTextureMatrix",	"etqw_filtermatrix.vfp",	0 },
	{ "filterVertexColorCoverageFogged",	"etqw_filterfogged.vfp",	0 },
	{ "addVertexColorCoverageFogged",		"etqw_addfogged.vfp",		0 },
	{ "trivialMaskImage",					"etqw_maskimage.vfp",		0 },
	{ "trivialMaskImageScreen",				"etqw_maskscreen.vfp",		0 },
	{ "skies/cloud_cube",					"etqw_cloudcube.vfp",		0 },
	{ "skies/fog_overlay",					"etqw_skygradient.vfp",		EP_SKY_GRADIENT },
	{ "skies/skycolor",						"etqw_skygradient.vfp",		EP_SKY_GRADIENT },
	{ "skies/cloud_mediumalt",				"etqw_cloudmedium.vfp",		0 },
	{ "skies/cloud_tiled",					"etqw_cloudtiled.vfp",		0 },
	{ "skies/cloud_bump",					"etqw_cloudbump.vfp",		EP_AMBIENT_CUBE },
	{ "blendLightTreeShadow",				"etqw_treeshadow.vfp",		EP_TREE_SHADOW },
	{ "blendLightTreeShadowFixedFallOff",	"etqw_treeshadowfixed.vfp",	EP_TREE_SHADOW },
	{ NULL,									NULL,						0 }
};

static const etqwProgramFile_t *R_EtqwProgramEntry( const char *program ) {
	for ( int i = 0; etqwProgramFiles[i].name; i++ ) {
		if ( !idStr::Icmp( program, etqwProgramFiles[i].name ) ) {
			return &etqwProgramFiles[i];
		}
	}
	return NULL;
}

bool R_EtqwProgramIsOnePass( const char *program ) {
	return R_EtqwProgramEntry( program ) != NULL;
}

static void R_EtqwMatrixParms( const textureStage_t &ts, int s[4], int t[4], int zero, int one ) {
	if ( ts.hasMatrix ) {
		s[0] = ts.matrix[0][0];
		s[1] = ts.matrix[0][1];
		s[3] = ts.matrix[0][2];
		t[0] = ts.matrix[1][0];
		t[1] = ts.matrix[1][1];
		t[3] = ts.matrix[1][2];
	} else {
		s[0] = one;
		s[1] = zero;
		s[3] = zero;
		t[0] = zero;
		t[1] = one;
		t[3] = zero;
	}
	s[2] = zero;
	t[2] = zero;
}

newShaderStage_t *R_AllocNewStage( const newShaderStage_t &stage ) {
	newShaderStage_t *copy = (newShaderStage_t *)Mem_Alloc( sizeof( stage ) );
	*copy = stage;
	return copy;
}

bool idMaterial::ParseEtqwProgramToken( idLexer &src, const idToken &token, etqwStageParse_t &e, newShaderStage_t &newStage, char *imageName ) {
	const char *str;

	if ( !token.Icmp( "cullFace" ) ) {
		idToken face;
		src.ReadTokenOnLine( &face );
		if ( !face.Icmp( "front" ) ) {
			e.cull = CT_BACK_SIDED + 1;
		} else if ( !face.Icmp( "back" ) ) {
			e.cull = CT_FRONT_SIDED + 1;
		} else if ( !face.Icmp( "none" ) ) {
			e.cull = CT_TWO_SIDED + 1;
		}
		return true;
	}

	if ( R_EtqwProgramEntry( e.program ) ) {
		int unit = -1;
		if ( !token.Icmp( "mask" ) ) {
			unit = 1;
		} else if ( !token.Icmp( "environmentCubeMap" ) || !token.Icmp( "skies_cloudCube" ) ) {
			unit = 2;
		} else if ( !token.Icmp( "bumpMap" ) ) {
			unit = 3;
		} else if ( !token.Icmp( "diffuseMap" ) ) {
			unit = 4;
		} else if ( !token.Icmp( "specularMap" ) ) {
			unit = 5;
		} else if ( !token.Icmp( "selfIllumMap" ) ) {
			unit = 6;
		}
		if ( unit >= 0 ) {
			textureFilter_t	ptf = TF_DEFAULT;
			textureRepeat_t	ptrp = unit == 2 ? TR_CLAMP : TR_REPEAT;
			textureDepth_t	ptd = unit == 3 ? TD_BUMP : TD_DEFAULT;
			bool ppicmip = unit != 2;
			cubeFiles_t pcube = CF_2D;
			R_ParseImageOptions( src, ptf, ptrp, ptd, ppicmip, unit == 2 ? &pcube : NULL );
			str = R_ParsePastImageProgram( src );
			if ( unit == 2 ) {
				newStage.fragmentProgramImages[2] = globalImages->ImageFromFile( str, ptf, false, TR_CLAMP, TD_HIGH_QUALITY, pcube == CF_2D ? CF_NATIVE : pcube );
				e.hasEnvironmentCube = true;
			} else {
				newStage.fragmentProgramImages[unit] = globalImages->ImageFromFile( str, ptf, ppicmip, ptrp, unit == 3 ? TD_BUMP : TD_DEFAULT );
			}
			return true;
		}
		int *parms = NULL;
		int numParms = 4;
		if ( !token.Icmp( "parameters" ) || !token.Icmp( "water_distortion" ) || !token.Icmp( "skies_cloudColor" ) ) {
			parms = e.programParms[0];
		} else if ( !token.Icmp( "parameters2" ) || !token.Icmp( "detailMult" ) ) {
			parms = e.programParms[1];
		} else if ( !token.Icmp( "water_tint" ) ) {
			parms = e.programParms[2];
			numParms = 3;
		} else if ( !token.Icmp( "water_glare" ) ) {
			parms = &e.programParms[1][0];
			numParms = 1;
		} else if ( !token.Icmp( "water_fresnel" ) ) {
			parms = &e.programParms[1][1];
			numParms = 1;
		}
		if ( parms ) {
			for ( int i = 0; i < numParms; i++ ) {
				parms[i] = ParseExpression( src );
				if ( !src.CheckTokenString( "," ) ) {
					break;
				}
			}
			return true;
		}
		if ( !token.Icmpn( "water_", 6 ) ) {
			src.SkipRestOfLine();
			return true;
		}
		if ( !token.Icmp( "matrix" ) ) {
			for ( int i = 0; i < 6; i++ ) {
				e.skyMatrix[i / 3][i % 3] = ParseExpression( src );
				if ( i < 5 && !src.CheckTokenString( "," ) ) {
					break;
				}
			}
			e.skyMatrix[0][3] = e.skyMatrix[1][3] = GetExpressionConstant( 0.0f );
			return true;
		}
		if ( !token.Icmp( "fillMode" ) ) {
			idToken mode;
			src.ReadTokenOnLine( &mode );
			newStage.etqwFillLines = !mode.Icmp( "lines" );
			src.SkipRestOfLine();
			return true;
		}
		if ( !token.Icmp( "textureMatrix" ) ) {
			idToken name;
			src.ReadToken( &name );
			if ( name.Icmp( "bumpMatrix" ) && name.Icmp( "maskMatrix" ) && name.Icmp( "maskMatrix2" ) ) {
				src.UnreadToken( &name );
				return false;
			}
			if ( !src.ExpectTokenString( "{" ) ) {
				return true;
			}
			textureStage_t *matrix = !name.Icmp( "maskMatrix2" ) ? &e.thirdMatrix : &e.secondMatrix;
			idToken transform;
			while ( src.ReadToken( &transform ) && transform != "}" ) {
				if ( !ParseTextureTransform( transform, src, matrix ) ) {
					src.SkipRestOfLine();
				}
			}
			return true;
		}
	}

	if ( !e.program.Icmpn( "imposters/", 10 ) && !token.Icmp( "diffuseMap" ) ) {
		textureFilter_t	itf = TF_DEFAULT;
		textureRepeat_t	itrp = TR_CLAMP;
		textureDepth_t	itd = TD_DIFFUSE;
		bool ipicmip = false;
		R_ParseImageOptions( src, itf, itrp, itd, ipicmip, NULL );
		str = R_ParsePastImageProgram( src );
		idStr::Copynz( imageName, str, MAX_IMAGE_NAME );
		newStage.fragmentProgramImages[0] = globalImages->ImageFromFile( str, itf, false, TR_CLAMP, TD_DIFFUSE );
		return true;
	}

	if ( !e.program.Icmpn( "heatHaze", 8 ) ) {
		if ( !token.Icmp( "bumpMap" ) || !token.Icmp( "mask" ) ) {
			const int unit = !token.Icmp( "bumpMap" ) ? 1 : 2;
			textureFilter_t	htf = TF_DEFAULT;
			textureRepeat_t	htrp = TR_REPEAT;
			textureDepth_t	htd = unit == 1 ? TD_BUMP : TD_DEFAULT;
			bool hpicmip = true;
			R_ParseImageOptions( src, htf, htrp, htd, hpicmip, NULL );
			str = R_ParsePastImageProgram( src );
			newStage.fragmentProgramImages[unit] = globalImages->ImageFromFile( str, htf, hpicmip, htrp, htd );
			return true;
		}
		if ( !token.Icmp( "deformScroll" ) ) {
			e.deformScroll[0] = ParseExpression( src );
			if ( src.CheckTokenString( "," ) ) {
				e.deformScroll[1] = ParseExpression( src );
			}
			return true;
		}
		if ( !token.Icmp( "deformMagnitude" ) ) {
			e.deformMagnitude = ParseExpression( src );
			return true;
		}
	}

	if ( !e.program.Icmpn( "sfx/windowglass", 15 ) || !e.program.Icmp( "sfx/cubemap" ) ) {
		const bool isMask = !token.Icmp( "mask" );
		if ( !token.Icmp( "diffuseMap" ) || !token.Icmp( "bumpMap" ) || !token.Icmp( "environmentCubeMap" ) || isMask ) {
			const bool maskProgram = !e.program.Icmp( "sfx/windowglass_mask" );
			if ( !token.Icmp( "diffuseMap" ) && maskProgram ) {
				textureFilter_t	gtf = TF_DEFAULT; textureRepeat_t gtrp = TR_REPEAT; textureDepth_t gtd = TD_DEFAULT; bool gpic = false;
				R_ParseImageOptions( src, gtf, gtrp, gtd, gpic, NULL );
				R_ParsePastImageProgram( src );
				return true;
			}
			const int unit = !token.Icmp( "bumpMap" ) ? 1 : ( !token.Icmp( "environmentCubeMap" ) ? 2 : 0 );
			textureFilter_t	gtf = TF_DEFAULT;
			textureRepeat_t	gtrp = TR_REPEAT;
			textureDepth_t	gtd = unit == 1 ? TD_BUMP : TD_HIGH_QUALITY;
			bool gpic = false;
			cubeFiles_t gcube = CF_2D;
			R_ParseImageOptions( src, gtf, gtrp, gtd, gpic, unit == 2 ? &gcube : NULL );
			str = R_ParsePastImageProgram( src );
			if ( unit == 2 ) {
				newStage.fragmentProgramImages[2] = globalImages->ImageFromFile( str, gtf, false, TR_CLAMP, TD_HIGH_QUALITY, gcube == CF_2D ? CF_NATIVE : gcube );
			} else {
				newStage.fragmentProgramImages[unit] = globalImages->ImageFromFile( str, gtf, false, gtrp, unit == 1 ? TD_BUMP : TD_DEFAULT );
			}
			return true;
		}
		if ( !token.Icmp( "parameters" ) ) {
			for ( int i = 0; i < 4; i++ ) {
				e.forceFieldParms[0][i] = ParseExpression( src );
				if ( !src.CheckTokenString( "," ) ) {
					break;
				}
			}
			return true;
		}
	}

	if ( !e.program.Icmp( "sfx/stroggForceField" ) ) {
		if ( !token.Icmp( "mask" ) || !token.Icmp( "diffuseMap" ) ) {
			const int unit = !token.Icmp( "mask" ) ? 1 : 2;
			textureFilter_t	ftf = TF_DEFAULT;
			textureRepeat_t	ftrp = TR_REPEAT;
			textureDepth_t	ftd = TD_HIGH_QUALITY;
			bool fpicmip = false;
			R_ParseImageOptions( src, ftf, ftrp, ftd, fpicmip, NULL );
			str = R_ParsePastImageProgram( src );
			newStage.fragmentProgramImages[unit] = globalImages->ImageFromFile( str, ftf, false, ftrp, TD_HIGH_QUALITY );
			return true;
		}
		if ( !token.Icmp( "parameters" ) || !token.Icmp( "parameters2" ) ) {
			const int parm = !token.Icmp( "parameters" ) ? 0 : 1;
			for ( int i = 0; i < 4; i++ ) {
				e.forceFieldParms[parm][i] = ParseExpression( src );
				if ( !src.CheckTokenString( "," ) ) {
					break;
				}
			}
			return true;
		}
	}

	if ( !e.program.Icmpn( "water/simple_cube", 17 ) ) {
		if ( !token.Icmp( "bumpMap" ) || !token.Icmp( "bumpMap2" ) ) {
			const int unit = token.Icmp( "bumpMap" ) ? 1 : 0;
			textureFilter_t	wtf = TF_DEFAULT;
			textureRepeat_t	wtrp = TR_REPEAT;
			textureDepth_t	wtd = TD_BUMP;
			bool wpicmip = true;
			R_ParseImageOptions( src, wtf, wtrp, wtd, wpicmip, NULL );
			str = R_ParsePastImageProgram( src );
			newStage.fragmentProgramImages[unit] = globalImages->ImageFromFile( str, wtf, wpicmip, wtrp, TD_BUMP );
			return true;
		}
		if ( !token.Icmp( "environmentCubeMap" ) ) {
			textureFilter_t	wtf = TF_DEFAULT;
			textureRepeat_t	wtrp = TR_CLAMP;
			textureDepth_t	wtd = TD_HIGH_QUALITY;
			bool wpicmip = false;
			cubeFiles_t wcube = CF_NATIVE;
			R_ParseImageOptions( src, wtf, wtrp, wtd, wpicmip, &wcube );
			str = R_ParsePastImageProgram( src );
			newStage.fragmentProgramImages[2] = globalImages->ImageFromFile( str, wtf, wpicmip, TR_CLAMP, TD_HIGH_QUALITY, wcube == CF_2D ? CF_NATIVE : wcube );
			return true;
		}
		int *waterRegs = NULL;
		int numWaterRegs = 0;
		if ( !token.Icmp( "water_tint" ) ) {
			waterRegs = e.waterTint;
			numWaterRegs = 3;
		} else if ( !token.Icmp( "water_distortion" ) ) {
			waterRegs = e.waterDistortion;
			numWaterRegs = 4;
		} else if ( !token.Icmp( "water_fresnel" ) ) {
			waterRegs = &e.waterFresnel;
			numWaterRegs = 1;
		} else if ( !token.Icmp( "water_glare" ) ) {
			waterRegs = &e.waterGlare;
			numWaterRegs = 1;
		} else if ( !token.Icmp( "water_lerp" ) ) {
			waterRegs = &e.waterLerp;
			numWaterRegs = 1;
		}
		if ( waterRegs ) {
			for ( int i = 0; i < numWaterRegs; i++ ) {
				waterRegs[i] = ParseExpression( src );
				if ( i + 1 < numWaterRegs && !src.CheckTokenString( "," ) ) {
					break;
				}
			}
			return true;
		}
	}

	return false;
}

void idMaterial::FinishEtqwProgramStage( etqwStageParse_t &e, shaderStage_t *ss, newShaderStage_t &newStage, char *imageName, int lightingMapSelect, int lightingMapCount ) {
	if ( e.program.Find( "_detail", false ) >= 0 && ( e.bumpDetailName.Length() || e.specDetailName.Length() ) ) {
		ss->etqwBumpDetail = e.bumpDetailName.Length() ? globalImages->ImageFromFile( e.bumpDetailName, TF_DEFAULT, true, TR_REPEAT, TD_BUMP ) : globalImages->flatNormalMap;
		ss->etqwSpecDetail = e.specDetailName.Length() ? globalImages->ImageFromFile( e.specDetailName, TF_DEFAULT, true, TR_REPEAT, TD_DEFAULT ) : globalImages->grayImage;
		ss->etqwDiffuseDetail = globalImages->grayImage;
		if ( !e.program.Icmpn( "interaction/basic_detail", 24 ) && e.diffuseDetailName.Length() ) {
			ss->etqwDiffuseDetail = globalImages->ImageFromFile( e.diffuseDetailName, TF_DEFAULT, true, TR_REPEAT, TD_DEFAULT );
		}
		ss->etqwDetailWeight = globalImages->whiteImage;
		if ( e.program.Find( "_detailwm", false ) >= 0 && e.detailWeightName.Length() ) {
			ss->etqwDetailWeight = globalImages->ImageFromFile( e.detailWeightName, TF_DEFAULT, true, TR_REPEAT, TD_DEFAULT );
		}
		for ( int i = 0; i < 4; i++ ) {
			ss->etqwDetailMult[i] = e.detailMult[i] >= 0 ? e.detailMult[i] : GetExpressionConstant( 0.0f );
		}
	}
	const etqwProgramFile_t *file = R_EtqwProgramEntry( e.program );
	if ( file && !newStage.fragmentProgram && !newStage.vertexProgram ) {
		newStage.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, file->file );
		newStage.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, file->file );
		idImage *defaults[MAX_FRAGMENT_IMAGES] = { globalImages->whiteImage, globalImages->whiteImage, globalImages->ambientNormalMap, globalImages->flatNormalMap,
			globalImages->whiteImage, globalImages->blackImage, globalImages->blackImage, ( file->flags & EP_CURRENT_RENDER ) ? globalImages->currentRenderImage : globalImages->blackImage };
		for ( int i = 0; i < MAX_FRAGMENT_IMAGES; i++ ) {
			if ( !newStage.fragmentProgramImages[i] ) {
				newStage.fragmentProgramImages[i] = defaults[i];
			}
		}
		if ( newStage.fragmentProgramImages[3] == globalImages->flatNormalMap && e.bumpName.Length() ) {
			newStage.fragmentProgramImages[3] = globalImages->ImageFromFile( e.bumpName, TF_DEFAULT, true, TR_REPEAT, TD_BUMP );
		}
		if ( newStage.fragmentProgramImages[4] == globalImages->whiteImage && e.diffuseName.Length() ) {
			newStage.fragmentProgramImages[4] = globalImages->ImageFromFile( e.diffuseName, TF_DEFAULT, true, TR_REPEAT, TD_DEFAULT );
		}
		if ( newStage.fragmentProgramImages[5] == globalImages->blackImage && e.specularName.Length() ) {
			newStage.fragmentProgramImages[5] = globalImages->ImageFromFile( e.specularName, TF_DEFAULT, true, TR_REPEAT, TD_DEFAULT );
		}
		if ( e.programParms[0][0] < 0 && e.parameters.Length() ) {
			idLexer parms( LEXFL_NOFATALERRORS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES );
			parms.LoadMemory( e.parameters.c_str(), e.parameters.Length(), GetName() );
			for ( int i = 0; i < 4; i++ ) {
				e.programParms[0][i] = ParseExpression( parms );
				if ( !parms.CheckTokenString( "," ) ) {
					break;
				}
			}
		}
		newStage.numFragmentProgramImages = MAX_FRAGMENT_IMAGES;
		newStage.etqwCull = e.cull;
		if ( ( file->flags & EP_AMBIENT_CUBE ) || ( ( file->flags & EP_ENV_OR_AMBIENT ) && !e.hasEnvironmentCube ) ) {
			newStage.etqwLitTrail = true;
		}
		if ( ( file->flags & EP_CURRENT_RENDER ) && sort < SS_POST_PROCESS ) {
			etqwWater = true;
		}
		if ( file->flags & EP_SKY_GRADIENT ) {
			newStage.etqwSkyGradient = true;
		}
		if ( file->flags & EP_TREE_SHADOW ) {
			ss->drawStateBits = GLS_SRCBLEND_ZERO | GLS_DSTBLEND_ONE_MINUS_SRC_COLOR | GLS_ALPHAMASK;
		}
		if ( file->flags & EP_DEPTH_ALWAYS ) {
			ss->drawStateBits |= GLS_DEPTHFUNC_ALWAYS;
		}
		ss->lighting = SL_AMBIENT;
		e.programFile = file->file;
		e.programFlags = file->flags;
	}

	if ( e.program.Find( "foliage", false ) >= 0 ) {
		if ( ss->vertexColor == SVC_IGNORE ) {
			ss->vertexColor = SVC_MODULATE;
		}
		etqwFoliage = true;
	}

	if ( ss->hasAlphaTest && ( ss->lighting == SL_BUMP || ss->lighting == SL_SPECULAR ) ) {
		ss->hasAlphaTest = false;
	}

	e.filter = !e.program.Icmpn( "filter", 6 ) && !newStage.fragmentProgram && !newStage.vertexProgram;

	if ( !e.program.Icmpn( "imposters/", 10 ) && newStage.fragmentProgramImages[0] ) {
		newStage.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, "etqw_imposter.vfp" );
		newStage.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, "etqw_imposter.vfp" );
		newStage.fragmentProgramImages[1] = globalImages->ambientNormalMap;
		newStage.fragmentProgramImages[2] = etqwDitherImage;
		newStage.numFragmentProgramImages = 3;
		newStage.etqwImposter = true;
		cullType = CT_TWO_SIDED;
		ss->lighting = SL_AMBIENT;
		ss->hasAlphaTest = false;
		ss->drawStateBits = 0;
		SetMaterialFlag( MF_NOSHADOWS );
	}

	if ( !e.program.Icmpn( "sfx/windowglass", 15 ) || !e.program.Icmp( "sfx/cubemap" ) ) {
		const bool plainCube = !e.program.Icmp( "sfx/cubemap" );
		newStage.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, "etqw_windowglass.vfp" );
		newStage.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, "etqw_windowglass.vfp" );
		if ( !newStage.fragmentProgramImages[0] ) {
			newStage.fragmentProgramImages[0] = globalImages->whiteImage;
		}
		if ( !newStage.fragmentProgramImages[1] ) {
			newStage.fragmentProgramImages[1] = globalImages->flatNormalMap;
		}
		if ( !newStage.fragmentProgramImages[2] ) {
			newStage.fragmentProgramImages[2] = globalImages->ambientNormalMap;
			newStage.etqwEnvironmentCube = true;
		}
		newStage.numFragmentProgramImages = 3;
		static const float defaults[4] = { 2.0f, 1.0f, 0.5f, 0.0f };
		static const float cubeDefaults[4] = { 0.0f, 1.0f, 0.0f, 0.0f };
		for ( int i = 0; i < 4; i++ ) {
			newStage.vertexParms[0][i] = ( !plainCube && e.forceFieldParms[0][i] >= 0 ) ? e.forceFieldParms[0][i] : GetExpressionConstant( plainCube ? cubeDefaults[i] : defaults[i] );
		}
		newStage.numVertexParms = 1;
		ss->lighting = SL_AMBIENT;
		if ( !plainCube ) {
			ss->drawStateBits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHMASK;
		}
	}

	if ( !e.program.Icmpn( "water/simple_cube", 17 ) ) {
		newStage.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, "etqw_water.vfp" );
		newStage.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, "etqw_water.vfp" );
		if ( !newStage.fragmentProgramImages[0] ) {
			newStage.fragmentProgramImages[0] = globalImages->flatNormalMap;
		}
		if ( !newStage.fragmentProgramImages[1] ) {
			newStage.fragmentProgramImages[1] = newStage.fragmentProgramImages[0];
		}
		if ( !newStage.fragmentProgramImages[2] ) {
			newStage.fragmentProgramImages[2] = globalImages->ambientNormalMap;
		}
		newStage.numFragmentProgramImages = 3;
		const int zero = GetExpressionConstant( 0.0f );
		const int one = GetExpressionConstant( 1.0f );
		newStage.vertexParms[0][0] = ss->texture.hasMatrix ? ss->texture.matrix[0][2] : zero;
		newStage.vertexParms[0][1] = ss->texture.hasMatrix ? ss->texture.matrix[1][2] : zero;
		newStage.vertexParms[0][2] = e.waterLerp >= 0 ? e.waterLerp : zero;
		newStage.vertexParms[0][3] = e.waterGlare >= 0 ? e.waterGlare : one;
		for ( int i = 0; i < 4; i++ ) {
			newStage.vertexParms[1][i] = e.waterDistortion[i] >= 0 ? e.waterDistortion[i] : zero;
		}
		for ( int i = 0; i < 3; i++ ) {
			newStage.vertexParms[2][i] = e.waterTint[i] >= 0 ? e.waterTint[i] : one;
		}
		newStage.vertexParms[2][3] = e.waterFresnel >= 0 ? e.waterFresnel : GetExpressionConstant( 5.0f );
		newStage.numVertexParms = 3;
		newStage.fragmentProgramImages[3] = globalImages->currentRenderImage;
		newStage.fragmentProgramImages[4] = imageName[0] ? globalImages->ImageFromFile( imageName, TF_DEFAULT, false, TR_CLAMP, TD_HIGH_QUALITY ) : globalImages->blackImage;
		if ( imageName[0] ) {
			ss->texture.image = newStage.fragmentProgramImages[4];
			imageName[0] = 0;
		}
		newStage.numFragmentProgramImages = 5;
		etqwWater = true;
		ss->lighting = SL_AMBIENT;
		ss->drawStateBits = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ZERO | GLS_DEPTHMASK;
	}

	if ( !e.program.Icmpn( "sfx/cheap_litsmoke", 18 ) && !newStage.fragmentProgram && !newStage.vertexProgram && imageName[0] ) {
		newStage.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, "etqw_litsmoke.vfp" );
		newStage.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, "etqw_litsmoke.vfp" );
		newStage.fragmentProgramImages[0] = globalImages->ImageFromFile( imageName, TF_DEFAULT, true, TR_REPEAT, TD_DEFAULT );
		newStage.numFragmentProgramImages = 1;
		newStage.etqwLitSmoke = true;
		etqwLitSmoke = true;
		ss->texture.image = newStage.fragmentProgramImages[0];
		ss->lighting = SL_AMBIENT;
		imageName[0] = 0;
	}

	if ( ( !e.program.Icmp( "sfx/littrail" ) || !e.program.Icmpn( "sfx/litsmoke", 12 ) ) && !newStage.fragmentProgram && !newStage.vertexProgram && e.diffuseName.Length() ) {
		newStage.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, "etqw_littrail.vfp" );
		newStage.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, "etqw_littrail.vfp" );
		newStage.fragmentProgramImages[0] = globalImages->ImageFromFile( e.diffuseName, TF_DEFAULT, true, TR_REPEAT, TD_DEFAULT );
		newStage.fragmentProgramImages[1] = e.bumpName.Length() ? globalImages->ImageFromFile( e.bumpName, TF_DEFAULT, true, TR_REPEAT, TD_BUMP ) : globalImages->flatNormalMap;
		newStage.numFragmentProgramImages = 2;
		newStage.vertexParms[0][0] = newStage.vertexParms[0][1] = newStage.vertexParms[0][2] = newStage.vertexParms[0][3] = GetExpressionConstant( 0.0f );
		if ( !e.program.Icmp( "sfx/littrail" ) && e.parameters.Length() ) {
			idLexer parms( LEXFL_NOFATALERRORS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES );
			parms.LoadMemory( e.parameters.c_str(), e.parameters.Length(), GetName() );
			for ( int i = 0; i < 2; i++ ) {
				newStage.vertexParms[0][i] = ParseExpression( parms );
				if ( !parms.CheckTokenString( "," ) ) {
					break;
				}
			}
		}
		newStage.numVertexParms = 1;
		newStage.etqwLitTrail = true;
		ss->texture.image = newStage.fragmentProgramImages[0];
		ss->lighting = SL_AMBIENT;
		imageName[0] = 0;
	}

	if ( !e.program.Icmpn( "heatHaze", 8 ) && !newStage.fragmentProgram && !newStage.vertexProgram && newStage.fragmentProgramImages[1] ) {
		const bool vertex = e.program.Find( "Vertex", false ) >= 0;
		const bool mask = e.program.Find( "Mask", false ) >= 0;
		const char *program = vertex ? "heatHazeWithMaskAndVertex.vfp" : ( mask ? "heatHazeWithMask.vfp" : "heatHaze.vfp" );
		if ( !e.program.Icmp( "heatHazeMatrix" ) ) {
			program = "etqw_heathaze_matrix.vfp";
		}
		newStage.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, program );
		newStage.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, program );
		newStage.fragmentProgramImages[0] = globalImages->currentRenderImage;
		if ( !newStage.fragmentProgramImages[2] ) {
			newStage.fragmentProgramImages[2] = globalImages->whiteImage;
		}
		newStage.numFragmentProgramImages = 3;
		const int zero = GetExpressionConstant( 0.0f );
		newStage.vertexParms[0][0] = e.deformScroll[0] >= 0 ? e.deformScroll[0] : zero;
		newStage.vertexParms[0][1] = e.deformScroll[1] >= 0 ? e.deformScroll[1] : zero;
		newStage.vertexParms[0][2] = newStage.vertexParms[0][3] = zero;
		newStage.vertexParms[1][0] = newStage.vertexParms[1][1] = newStage.vertexParms[1][2] = newStage.vertexParms[1][3] = e.deformMagnitude >= 0 ? e.deformMagnitude : GetExpressionConstant( 1.0f );
		newStage.numVertexParms = 2;
		ss->texture.image = newStage.fragmentProgramImages[1];
		ss->lighting = SL_AMBIENT;
		imageName[0] = 0;
		if ( sort != SS_PORTAL_SKY ) {
			sort = SS_POST_PROCESS;
		}
	}

	if ( !e.program.Icmpn( "interaction/strogg", 18 ) && lightingMapSelect >= 0 && lightingMapSelect == lightingMapCount && !ss->newStage ) {
		memset( &newStage, 0, sizeof( newStage ) );
		newStage.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, "etqw_strogg.vfp" );
		newStage.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, "etqw_strogg.vfp" );
		newStage.fragmentProgramImages[0] = e.bumpName.Length() ? globalImages->ImageFromFile( e.bumpName, TF_DEFAULT, true, TR_REPEAT, TD_BUMP ) : globalImages->flatNormalMap;
		newStage.fragmentProgramImages[1] = e.specularName.Length() ? globalImages->ImageFromFile( e.specularName, TF_DEFAULT, true, TR_REPEAT, TD_DEFAULT ) : globalImages->blackImage;
		newStage.fragmentProgramImages[2] = globalImages->ImageFromFile( "textures/effects/stroggshell2", TF_DEFAULT, false, TR_CLAMP, TD_HIGH_QUALITY );
		newStage.numFragmentProgramImages = 3;
		const float modulate = ss->vertexColor == SVC_MODULATE ? 1.0f : 0.0f;
		newStage.vertexParms[0][0] = GetExpressionConstant( modulate );
		newStage.vertexParms[0][1] = GetExpressionConstant( 0.0f );
		newStage.vertexParms[0][2] = GetExpressionConstant( 0.0f );
		newStage.vertexParms[0][3] = GetExpressionConstant( 0.0f );
		newStage.numVertexParms = 1;
		ss->lighting = SL_AMBIENT;
		ss->drawStateBits = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL;
		ss->hasAlphaTest = false;
		imageName[0] = 0;
	}
}

void idMaterial::FinishEtqwImageStage( const etqwStageParse_t &e, shaderStage_t *ss, const newShaderStage_t &newStage ) {
	textureStage_t *ts = &ss->texture;

	if ( !e.program.Icmp( "heatHazeMatrix" ) && ss->newStage != NULL ) {
		newShaderStage_t *haze = ss->newStage;
		const int zero = GetExpressionConstant( 0.0f );
		const int one = GetExpressionConstant( 1.0f );
		if ( ts->hasMatrix ) {
			haze->vertexParms[0][0] = ts->matrix[0][0];
			haze->vertexParms[0][1] = ts->matrix[0][1];
			haze->vertexParms[0][3] = ts->matrix[0][2];
			haze->vertexParms[2][0] = ts->matrix[1][0];
			haze->vertexParms[2][1] = ts->matrix[1][1];
			haze->vertexParms[2][3] = ts->matrix[1][2];
		} else {
			haze->vertexParms[0][0] = one;
			haze->vertexParms[0][1] = zero;
			haze->vertexParms[0][3] = zero;
			haze->vertexParms[2][0] = zero;
			haze->vertexParms[2][1] = one;
			haze->vertexParms[2][3] = zero;
		}
		haze->vertexParms[0][2] = zero;
		haze->vertexParms[2][2] = zero;
		haze->numVertexParms = 3;
	}

	if ( !e.program.Icmpn( "trivialWithTextureMatrixAlways", 30 ) ) {
		ss->drawStateBits |= GLS_DEPTHFUNC_ALWAYS;
	}

	if ( !e.program.Icmp( "sfx/stroggForceField" ) && ts->image && !ss->newStage ) {
		newShaderStage_t field = newStage;
		field.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, "etqw_forcefield.vfp" );
		field.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, "etqw_forcefield.vfp" );
		field.numVertexParms = 2;
		for ( int p = 0; p < 2; p++ ) {
			for ( int i = 0; i < 4; i++ ) {
				field.vertexParms[p][i] = e.forceFieldParms[p][i] >= 0 ? e.forceFieldParms[p][i] : GetExpressionConstant( 0.0f );
			}
		}
		field.fragmentProgramImages[0] = ts->image;
		if ( !field.fragmentProgramImages[1] ) {
			field.fragmentProgramImages[1] = globalImages->whiteImage;
		}
		if ( !field.fragmentProgramImages[2] ) {
			field.fragmentProgramImages[2] = ts->image;
		}
		field.numFragmentProgramImages = 3;
		ss->newStage = R_AllocNewStage( field );
	}

	if ( !e.program.Icmpn( "trivialMakeAlpha", 16 ) && ts->image && !ss->newStage && !newStage.fragmentProgram && !newStage.vertexProgram ) {
		newShaderStage_t makeAlpha;
		memset( &makeAlpha, 0, sizeof( makeAlpha ) );
		const char *makeAlphaProgram = "etqw_makealpha.vfp";
		if ( !e.program.Icmp( "trivialMakeAlphaWithTextureMatrix" ) ) {
			makeAlphaProgram = "etqw_makealpha_matrix.vfp";
			R_EtqwMatrixParms( *ts, makeAlpha.vertexParms[0], makeAlpha.vertexParms[1], GetExpressionConstant( 0.0f ), GetExpressionConstant( 1.0f ) );
			makeAlpha.numVertexParms = 2;
		}
		makeAlpha.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, makeAlphaProgram );
		makeAlpha.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, makeAlphaProgram );
		makeAlpha.fragmentProgramImages[0] = ts->image;
		makeAlpha.numFragmentProgramImages = 1;
		ss->newStage = R_AllocNewStage( makeAlpha );
	}

	if ( e.programFile && ss->newStage ) {
		newShaderStage_t *ns = ss->newStage;
		const int zero = GetExpressionConstant( 0.0f );
		const int one = GetExpressionConstant( 1.0f );
		ns->fragmentProgramImages[0] = ts->image ? ts->image : globalImages->whiteImage;
		R_EtqwMatrixParms( *ts, ns->vertexParms[0], ns->vertexParms[1], zero, one );
		if ( e.skyMatrix[0][0] >= 0 ) {
			for ( int i = 0; i < 4; i++ ) {
				ns->vertexParms[0][i] = e.skyMatrix[0][i] >= 0 ? e.skyMatrix[0][i] : zero;
				ns->vertexParms[1][i] = e.skyMatrix[1][i] >= 0 ? e.skyMatrix[1][i] : zero;
			}
		}
		for ( int i = 0; i < 4; i++ ) {
			ns->vertexParms[2][i] = ss->color.registers[i];
		}
		ns->vertexParms[3][0] = ss->vertexColor == SVC_IGNORE ? zero : ( ss->vertexColor == SVC_MODULATE ? one : GetExpressionConstant( -1.0f ) );
		ns->vertexParms[3][1] = ss->vertexColor == SVC_MODULATE ? zero : one;
		ns->vertexParms[3][2] = zero;
		ns->vertexParms[3][3] = zero;
		for ( int p = 0; p < 2; p++ ) {
			for ( int i = 0; i < 4; i++ ) {
				ns->vertexParms[4 + p][i] = e.programParms[p][i] >= 0 ? e.programParms[p][i] : zero;
			}
		}
		if ( ( e.programFlags & EP_WATER ) && e.programParms[1][0] < 0 ) {
			ns->vertexParms[5][0] = one;
		}
		if ( ( e.programFlags & EP_WATER ) && e.programParms[1][1] < 0 ) {
			ns->vertexParms[5][1] = GetExpressionConstant( 5.0f );
		}
		R_EtqwMatrixParms( e.secondMatrix, ns->vertexParms[6], ns->vertexParms[7], zero, one );
		R_EtqwMatrixParms( e.thirdMatrix, ns->vertexParms[8], ns->vertexParms[9], zero, one );
		for ( int i = 0; i < 4; i++ ) {
			ns->vertexParms[10][i] = e.programParms[2][i] >= 0 ? e.programParms[2][i] : one;
		}
		ns->numVertexParms = 11;
	}

	if ( r_etqwShowUnhandledPrograms.GetBool() && e.program.Length() && !ss->newStage && !e.filter && ss->lighting == SL_AMBIENT ) {
		common->Printf( "UNHANDLED program %s in %s\n", e.program.c_str(), GetName() );
	}

	if ( e.filter && ts->image ) {
		float mode[4] = { 1.0f, 0.0f, 0.0f, 0.0f };
		if ( !e.program.Icmpn( "filterVertexColorAlpha", 22 ) ) {
			mode[0] = 0.0f; mode[1] = 1.0f;
		} else if ( !e.program.Icmpn( "filterAlpha", 11 ) ) {
			mode[0] = 0.0f; mode[2] = 1.0f;
		} else if ( !e.program.Icmpn( "filterCoverage", 14 ) ) {
			mode[0] = 0.0f; mode[3] = 1.0f;
		}
		newShaderStage_t filter;
		memset( &filter, 0, sizeof( filter ) );
		filter.vertexProgram = R_FindARBProgram( GL_VERTEX_PROGRAM_ARB, "etqw_filter.vfp" );
		filter.fragmentProgram = R_FindARBProgram( GL_FRAGMENT_PROGRAM_ARB, "etqw_filter.vfp" );
		filter.numVertexParms = 1;
		for ( int i = 0; i < 4; i++ ) {
			filter.vertexParms[0][i] = GetExpressionConstant( mode[i] );
		}
		filter.fragmentProgramImages[0] = ts->image;
		filter.numFragmentProgramImages = 1;
		ss->newStage = R_AllocNewStage( filter );
	}
}
