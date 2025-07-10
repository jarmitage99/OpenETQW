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
#include "renderer/RenderWorld_local.h"
#include "renderer/Image.h"

static idCVar r_etqwTerrainClouds( "r_etqwTerrainClouds", "0", CVAR_RENDERER | CVAR_FLOAT, "strength of the moving cloud pattern on the terrain (0 = none, like retail; the sun color stays)" );

bool R_ETQW_MapView( const viewDef_t *view ) {
	return view != NULL && view->renderWorld != NULL && !view->renderWorld->mapName.IsEmpty();
}

void R_ETQW_SetupViewParms( viewDef_t *view ) {
	etqwViewParms_t &p = view->etqwParms;
	memset( &p, 0, sizeof( p ) );
	const bool mapView = R_ETQW_MapView( view );

	R_ETQW_SunLightShader();

	for ( int i = 0; i < 3; i++ ) {
		p.sunColor[i] = tr.sunValid && mapView ? tr.sunColor[i] * r_lightScale.GetFloat() : 0.0f;
	}
	p.sunColor[3] = 1.0f;
	p.imposterParms[1] = view->renderView.fov_x * ( 1.0f / 90.0f ) / Max( r_maxVisDistScale.GetFloat(), 0.01f );
	p.imposterParms[2] = Max( r_etqwImposterFade.GetFloat(), 0.001f );
	p.imposterParms[3] = r_etqwImposterDebug.GetBool() ? 1.0f : 0.0f;
	p.terrainClouds[0] = r_etqwTerrainClouds.GetFloat();

	p.sunCloudRows[0][3] = p.sunCloudRows[1][3] = 0.5f;
	const idMaterial *material = tr.atmospherePostValid ? tr.atmospherePost.sunMaterial : NULL;
	if ( !material || material->GetNumStages() <= 0 || !material->GetStage( 0 )->texture.image ) {
		return;
	}
	const shaderStage_t *stage = material->GetStage( 0 );
	p.sunCloudImage = stage->texture.image;
	const float radius = 50000.0f;
	const idVec3 &o = tr.atmospherePost.skyOrigin;
	float s[4] = { 0.5f / radius, 0, 0, 0.5f - o.x * 0.5f / radius };
	float t[4] = { 0, 0.5f / radius, 0, 0.5f - o.y * 0.5f / radius };
	if ( !stage->texture.hasMatrix ) {
		memcpy( p.sunCloudRows[0], s, sizeof( s ) );
		memcpy( p.sunCloudRows[1], t, sizeof( t ) );
		return;
	}
	float entityParms[MAX_ENTITY_SHADER_PARMS];
	for ( int i = 0; i < MAX_ENTITY_SHADER_PARMS; i++ ) {
		entityParms[i] = 1.0f;
	}
	entityParms[SHADERPARM_TIMEOFFSET] = 0.0f;
	float *regs = (float *)_alloca( Max( 1, material->GetNumRegisters() ) * sizeof( float ) );
	material->EvaluateRegisters( regs, entityParms, view, NULL );
	float m[16];
	RB_GetShaderTextureMatrix( regs, &stage->texture, m );
	for ( int i = 0; i < 4; i++ ) {
		const float q = ( i == 3 ) ? 1.0f : 0.0f;
		p.sunCloudRows[0][i] = m[0] * s[i] + m[4] * t[i] + m[12] * q;
		p.sunCloudRows[1][i] = m[1] * s[i] + m[5] * t[i] + m[13] * q;
	}
}

void RB_ETQW_SetSunProjection( void ) {
	static const viewDef_t *lastView;
	static int lastFrame = -1;
	if ( lastView == backEnd.viewDef && lastFrame == backEnd.frameCount ) {
		return;
	}
	lastView = backEnd.viewDef;
	lastFrame = backEnd.frameCount;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_CLOUD_S, backEnd.viewDef->etqwParms.sunCloudRows[0] );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_CLOUD_T, backEnd.viewDef->etqwParms.sunCloudRows[1] );
}

void RB_ETQW_BindSunProjection( void ) {
	if ( backEnd.viewDef->etqwParms.sunCloudImage ) {
		backEnd.viewDef->etqwParms.sunCloudImage->Bind();
	} else {
		globalImages->whiteImage->Bind();
	}
}

static const char *SKY_GRADIENT_PREFIX = "_etqwSkyGradient/";

static void R_ETQW_SkyGradientImage( idImage *image ) {
	const char *name = image->imgName.c_str() + strlen( SKY_GRADIENT_PREFIX );
	byte *pic = NULL;
	int width = 0, height = 0;
	R_LoadImageProgram( name, &pic, &width, &height, NULL );
	if ( !pic || width <= 0 || height <= 0 ) {
		common->Warning( "couldn't load the sky gradient %s", name );
		if ( pic ) {
			R_StaticFree( pic );
		}
		image->MakeDefault();
		return;
	}
	const int size = 64;
	static byte faces[6][size][size][4];
	const byte *pics[6];
	for ( int f = 0; f < 6; f++ ) {
		for ( int y = 0; y < size; y++ ) {
			for ( int x = 0; x < size; x++ ) {
				const float s = 2.0f * ( x + 0.5f ) / size - 1.0f;
				const float t = 2.0f * ( y + 0.5f ) / size - 1.0f;
				idVec3 dir;
				switch( f ) {
					case 0: dir.Set( 1.0f, -t, -s ); break;
					case 1: dir.Set( -1.0f, -t, s ); break;
					case 2: dir.Set( s, 1.0f, t ); break;
					case 3: dir.Set( s, -1.0f, -t ); break;
					case 4: dir.Set( s, -t, 1.0f ); break;
					default: dir.Set( -s, -t, -1.0f ); break;
				}
				dir.Normalize();
				const float z = idMath::Fabs( dir.z );
				const float theta = z >= 1.0f ? 0.0f : idMath::ACos( z );
				const float phi = idMath::ATan( dir.y, dir.x );
				const int column = idMath::Ftoi( idMath::Floor( ( phi / idMath::PI * 0.5f + 0.5f ) * ( width - 1 ) ) ) % width;
				const int row = idMath::Ftoi( idMath::Floor( theta / idMath::PI * 2.0f * ( height - 1 ) ) ) % height;
				memcpy( faces[f][y][x], pic + ( row * width + column ) * 4, 4 );
			}
		}
		pics[f] = faces[f][0][0];
	}
	R_StaticFree( pic );
	image->GenerateCubeImage( pics, size, TF_LINEAR, false, TD_HIGH_QUALITY );
}

idImage *idRenderSystemLocal::EtqwSkyGradient( const char *name ) {
	if ( !name || !name[0] ) {
		return NULL;
	}
	R_SMP_TakeContext();
	return globalImages->ImageFromFunction( va( "%s%s", SKY_GRADIENT_PREFIX, name ), R_ETQW_SkyGradientImage );
}

void RB_ETQW_SetSunParms( void ) {
	RB_ETQW_ResetAmbientCube();
	RB_ETQW_SetSunParmsAmbient( backEnd.atmo.sunAmbientScale );
	const idVec3 &shadow = backEnd.atmo.atmospherePostValid ? backEnd.atmo.atmospherePost.minSpecShadowColor : idVec3( 0.75f, 0.75f, 0.75f );
	const float shadowColor[4] = { shadow.x, shadow.y, shadow.z, 1.0f };
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_SHADOWCOLOR, shadowColor );
	const idVec3 &amb = backEnd.atmo.atmospherePost.minSpecAmbientColor;
	const float ambient[4] = { amb.x, amb.y, amb.z, 0.0f };
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_AMBIENT, ambient );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_TERRAIN_CLOUDS, backEnd.viewDef->etqwParms.terrainClouds );
	const idVec4 &bases = backEnd.atmo.atmospherePost.glareBases;
	const float glare[4] = { backEnd.atmo.atmospherePostValid ? bases.x : 0.0f, backEnd.atmo.atmospherePostValid ? bases.y : 0.0f, 0.0f, 0.0f };
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_GLARE_BASES, glare );
	float fogDepths[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	if ( backEnd.atmo.atmospherePostValid && backEnd.atmo.atmospherePost.fogEnd > backEnd.atmo.atmospherePost.fogStart ) {
		fogDepths[0] = backEnd.atmo.atmospherePost.fogStart;
		fogDepths[1] = backEnd.atmo.atmospherePost.fogEnd;
		fogDepths[2] = 1.0f / ( fogDepths[1] - fogDepths[0] );
		fogDepths[3] = -fogDepths[0] * fogDepths[2];
	}
	qglProgramEnvParameter4fvARB( GL_VERTEX_PROGRAM_ARB, PP_ETQW_FOG_DEPTHS, fogDepths );
	const float fogColor[4] = { backEnd.atmo.atmosphereFogColor.x, backEnd.atmo.atmosphereFogColor.y, backEnd.atmo.atmosphereFogColor.z, 1.0f };
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_FOG_COLOR, fogColor );

}

void RB_ETQW_SetSunParmsAmbient( float ambientScale ) {
	const etqwViewParms_t &p = backEnd.viewDef->etqwParms;
	const float dir[4] = { backEnd.atmo.sunDirection.x, backEnd.atmo.sunDirection.y, backEnd.atmo.sunDirection.z, 0.0f };
	const float parms[4] = { ambientScale, p.imposterParms[1], p.imposterParms[2], p.imposterParms[3] };
	qglProgramEnvParameter4fvARB( GL_VERTEX_PROGRAM_ARB, PP_ETQW_SUN_DIR, dir );
	qglProgramEnvParameter4fvARB( GL_VERTEX_PROGRAM_ARB, PP_ETQW_SUN_COLOR, p.sunColor );
	qglProgramEnvParameter4fvARB( GL_VERTEX_PROGRAM_ARB, PP_ETQW_SUN_PARMS, parms );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_DIR, dir );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_COLOR, p.sunColor );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_PARMS, parms );
}

bool RB_ETQW_AtmosphereFogActive( void ) {
	return backEnd.atmo.atmosphereFog && backEnd.viewDef->viewEntitys && !backEnd.viewDef->isSubview && R_ETQW_MapView( backEnd.viewDef ) && r_useAtmosphereFog.GetBool();
}

idCVar r_etqwFogLinear( "r_etqwFogLinear", "1", CVAR_RENDERER | CVAR_BOOL, "ETQW fog: 1 = linear between fogStart and fogEnd (retail r_megaDrawMethod 3), 0 = the height and distance extinction of r_megaDrawMethod 0" );

void RB_ETQW_AtmosphereFog( void ) {
	const viewDef_t *view = backEnd.viewDef;

	globalImages->currentDepthImage->CopyDepthbuffer( view->viewport.x1, view->viewport.y1,
		view->viewport.x2 - view->viewport.x1 + 1, view->viewport.y2 - view->viewport.y1 + 1, true );
	RB_ETQW_DepthCopied();
	RB_GPUTime( "fogdepthcopy" );

	float parm[4];
	parm[0] = 1.0f / globalImages->currentDepthImage->uploadWidth;
	parm[1] = 1.0f / globalImages->currentDepthImage->uploadHeight;
	parm[2] = parm[3] = 1.0f;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_CURDEPTH_RECIPR, parm );
	parm[0] = backEnd.atmo.atmosphereFogColor.x;
	parm[1] = backEnd.atmo.atmosphereFogColor.y;
	parm[2] = backEnd.atmo.atmosphereFogColor.z;
	parm[3] = 1.0f;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_FOG_COLOR, parm );
	parm[0] = 1.0f / backEnd.atmo.atmosphereFogDistHalf;
	parm[1] = r_atmosphereFogSkyDistance.GetFloat();
	parm[2] = 1.0f / backEnd.atmo.atmosphereFogHeightHalf;
	parm[3] = backEnd.atmo.atmosphereFogHeightOffset;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_FOG_PARMS, parm );
	const idVec3 &eye = view->renderView.vieworg;
	parm[0] = eye.x;
	parm[1] = eye.y;
	parm[2] = eye.z;
	parm[3] = 1.0f;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_FOG_EYE, parm );
	parm[0] = parm[1] = parm[2] = 0.0f;
	if ( r_etqwFogLinear.GetBool() && backEnd.atmo.atmospherePostValid && backEnd.atmo.atmospherePost.fogEnd > backEnd.atmo.atmospherePost.fogStart ) {
		parm[0] = 1.0f / ( backEnd.atmo.atmospherePost.fogEnd - backEnd.atmo.atmospherePost.fogStart );
		parm[1] = -backEnd.atmo.atmospherePost.fogStart * parm[0];
		parm[2] = 1.0f;
	}
	parm[3] = view->projectionMatrix[14] < 0.0f ? -2.0f / view->projectionMatrix[14] : 1.0f / 3.0f;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_FOG_LINEAR, parm );

	const idMat3 &axis = view->renderView.viewaxis;
	const float tanX = idMath::Tan( DEG2RAD( view->renderView.fov_x * 0.5f ) );
	const float tanY = idMath::Tan( DEG2RAD( view->renderView.fov_y * 0.5f ) );
	idVec3 rays[4];
	rays[0] = axis[0] + axis[1] * tanX - axis[2] * tanY;
	rays[1] = axis[0] - axis[1] * tanX - axis[2] * tanY;
	rays[2] = axis[0] - axis[1] * tanX + axis[2] * tanY;
	rays[3] = axis[0] + axis[1] * tanX + axis[2] * tanY;

	idImage *gradient = backEnd.atmo.atmospherePostValid ? backEnd.atmo.atmospherePost.skyGradient : NULL;
	GL_SelectTexture( 1 );
	if ( gradient ) {
		gradient->Bind();
	} else {
		globalImages->ambientNormalMap->Bind();
	}

	GL_SelectTexture( 0 );
	globalImages->currentDepthImage->Bind();

	RB_SetViewScissor();
	GL_State( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHMASK | GLS_DEPTHFUNC_ALWAYS | GLS_ALPHAMASK );
	GL_Cull( CT_TWO_SIDED );

	qglMatrixMode( GL_PROJECTION );
	qglPushMatrix();
	qglLoadIdentity();
	qglOrtho( 0, 1, 0, 1, -1, 1 );
	qglMatrixMode( GL_MODELVIEW );
	qglPushMatrix();
	qglLoadIdentity();

	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, VPROG_ETQW_FOG );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, FPROG_ETQW_FOG );
	parm[0] = gradient ? 1.0f : 0.0f;
	parm[1] = parm[2] = parm[3] = 0.0f;
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, parm );

	qglBegin( GL_QUADS );
	qglTexCoord3fv( rays[0].ToFloatPtr() );
	qglVertex2f( 0, 0 );
	qglTexCoord3fv( rays[1].ToFloatPtr() );
	qglVertex2f( 1, 0 );
	qglTexCoord3fv( rays[2].ToFloatPtr() );
	qglVertex2f( 1, 1 );
	qglTexCoord3fv( rays[3].ToFloatPtr() );
	qglVertex2f( 0, 1 );
	qglEnd();

	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	GL_SelectTexture( 1 );
	globalImages->BindNull();
	GL_SelectTexture( 0 );

	qglMatrixMode( GL_PROJECTION );
	qglPopMatrix();
	qglMatrixMode( GL_MODELVIEW );
	qglPopMatrix();

	GL_Cull( CT_FRONT_SIDED );
	backEnd.currentSpace = NULL;

	RB_SetProgramEnvironment( false );
}
