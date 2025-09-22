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
#include "renderer/Image.h"

static idCVar r_etqwGlare( "r_etqwGlare", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "ETQW glare and color correction (postProcessParms of the atmosphere)" );

static GLuint	postTexnums[3];
static GLuint	postFBOs[2];
static bool		postFramebuffers;
static int		postWidth, postHeight;

static void RB_ETQW_PostTexture( int i, int w, int h ) {
	if ( !postTexnums[i] ) {
		qglGenTextures( 1, &postTexnums[i] );
	}
	qglBindTexture( GL_TEXTURE_2D, postTexnums[i] );
	qglTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
}

static void RB_ETQW_PostFramebuffers( void ) {
	postFramebuffers = etqwGL.framebuffers;
	if ( !postFramebuffers ) {
		return;
	}
	for ( int i = 0; i < 2; i++ ) {
		if ( !postFBOs[i] ) {
			etqwGL.GenFramebuffers( 1, &postFBOs[i] );
		}
		etqwGL.BindFramebuffer( GL_FRAMEBUFFER, postFBOs[i] );
		etqwGL.FramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, postTexnums[i + 1], 0 );
		if ( etqwGL.CheckFramebufferStatus( GL_FRAMEBUFFER ) != GL_FRAMEBUFFER_COMPLETE ) {
			postFramebuffers = false;
		}
	}
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
}

static void RB_ETQW_PostBeginQuarter( int target, int x0, int y0, int qw, int qh ) {
	if ( postFramebuffers ) {
		etqwGL.BindFramebuffer( GL_FRAMEBUFFER, postFBOs[target - 1] );
		qglViewport( 0, 0, qw, qh );
		qglScissor( 0, 0, qw, qh );
	} else {
		qglViewport( x0, y0, qw, qh );
	}
}

static void RB_ETQW_PostEndQuarter( int target, int x0, int y0, int qw, int qh ) {
	if ( !postFramebuffers ) {
		qglBindTexture( GL_TEXTURE_2D, postTexnums[target] );
		qglCopyTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, x0, y0, qw, qh );
	}
}

static void RB_ETQW_PostQuad( float s, float t ) {
	qglBegin( GL_QUADS );
	qglTexCoord2f( 0, 0 ); qglVertex2f( 0, 0 );
	qglTexCoord2f( s, 0 ); qglVertex2f( 1, 0 );
	qglTexCoord2f( s, t ); qglVertex2f( 1, 1 );
	qglTexCoord2f( 0, t ); qglVertex2f( 0, 1 );
	qglEnd();
}

static bool RB_ETQW_PostActive( void ) {
	const viewDef_t *view = backEnd.viewDef;
	return r_etqwGlare.GetBool() && backEnd.atmo.atmospherePostValid && view && view->viewEntitys && !view->isSubview && R_ETQW_MapView( view ) &&
		tr.backEndRenderer == BE_ARB2 && glConfig.ARBFragmentProgramAvailable;
}

void RB_ETQW_ClearGlareMask( void ) {
	if ( !RB_ETQW_PostActive() || RB_DepthOnlyPrepass() ) {
		return;
	}
	RB_SetViewScissor();
	qglColorMask( GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE );
	qglClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
	qglClear( GL_COLOR_BUFFER_BIT );
	const int bits = backEnd.glState.glStateBits;
	qglColorMask( ( bits & GLS_REDMASK ) ? GL_FALSE : GL_TRUE, ( bits & GLS_GREENMASK ) ? GL_FALSE : GL_TRUE,
		( bits & GLS_BLUEMASK ) ? GL_FALSE : GL_TRUE, ( bits & GLS_ALPHAMASK ) ? GL_FALSE : GL_TRUE );
}

void RB_ETQW_PostProcess( void ) {
	if ( !RB_ETQW_PostActive() ) {
		return;
	}
	const idRenderSystem::etqwAtmospherePost_t &post = backEnd.atmo.atmospherePost;
	const idScreenRect &vp = backEnd.viewDef->viewport;
	const int x0 = tr.viewportOffset[0] + vp.x1;
	const int y0 = tr.viewportOffset[1] + vp.y1;
	const int w = vp.x2 - vp.x1 + 1;
	const int h = vp.y2 - vp.y1 + 1;
	const int qw = Max( 1, w / 4 );
	const int qh = Max( 1, h / 4 );

	if ( w != postWidth || h != postHeight || !postTexnums[0] ) {
		RB_ETQW_PostTexture( 0, w, h );
		RB_ETQW_PostTexture( 1, qw, qh );
		RB_ETQW_PostTexture( 2, qw, qh );
		RB_ETQW_PostFramebuffers();
		postWidth = w;
		postHeight = h;
	}

	GL_SelectTexture( 1 );
	globalImages->BindNull();
	GL_SelectTexture( 0 );
	globalImages->BindNull();
	GL_State( GLS_DEPTHFUNC_ALWAYS | GLS_DEPTHMASK );
	GL_Cull( CT_TWO_SIDED );
	qglDisable( GL_STENCIL_TEST );
	qglDisable( GL_DEPTH_TEST );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	qglDisableClientState( GL_COLOR_ARRAY );
	qglColor4f( 1, 1, 1, 1 );
	qglScissor( x0, y0, w, h );

	qglMatrixMode( GL_PROJECTION );
	qglPushMatrix();
	qglLoadIdentity();
	qglOrtho( 0, 1, 0, 1, -1, 1 );
	qglMatrixMode( GL_MODELVIEW );
	qglPushMatrix();
	qglLoadIdentity();

	qglActiveTextureARB( GL_TEXTURE0_ARB );
	qglEnable( GL_TEXTURE_2D );
	qglBindTexture( GL_TEXTURE_2D, postTexnums[0] );
	qglCopyTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, x0, y0, w, h );
	RB_GPUTime( "glarecopy" );

	float parm[4];
	parm[0] = 1.0f / w;
	parm[1] = 1.0f / h;
	parm[2] = parm[3] = 0.0f;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_POST_TEXEL, parm );
	const float threshold = post.glareParms.z;
	parm[0] = threshold;
	parm[1] = 1.0f / Max( 1.0f - threshold, 1e-4f );
	parm[2] = post.glareParms.w;
	parm[3] = 0.0f;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_POST_GLARE, parm );
	RB_ETQW_PostBeginQuarter( 1, x0, y0, qw, qh );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, FPROG_ETQW_GLARE_DOWN );
	RB_ETQW_PostQuad( 1.0f, 1.0f );
	RB_ETQW_PostEndQuarter( 1, x0, y0, qw, qh );

	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, FPROG_ETQW_GLARE_BLUR );
	for ( int pass = 0; pass < 2; pass++ ) {
		parm[0] = pass == 0 ? 1.0f / qw : 0.0f;
		parm[1] = pass == 1 ? 1.0f / qh : 0.0f;
		qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_POST_BLUR, parm );
		const int target = pass == 0 ? 2 : 1;
		RB_ETQW_PostBeginQuarter( target, x0, y0, qw, qh );
		qglBindTexture( GL_TEXTURE_2D, postTexnums[ pass == 0 ? 1 : 2 ] );
		RB_ETQW_PostQuad( 1.0f, 1.0f );
		RB_ETQW_PostEndQuarter( target, x0, y0, qw, qh );
	}

	RB_GPUTime( "glareblur" );

	if ( postFramebuffers ) {
		etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
		qglScissor( x0, y0, w, h );
	}
	qglViewport( x0, y0, w, h );
	parm[0] = post.glareParms.x;
	parm[1] = post.glareParms.y;
	parm[2] = parm[3] = 0.0f;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_POST_SCALES, parm );
	parm[0] = post.saturation;
	parm[1] = post.contrast;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_POST_COLOR, parm );
	parm[0] = post.tint.x;
	parm[1] = post.tint.y;
	parm[2] = post.tint.z;
	parm[3] = 1.0f;
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_POST_TINT, parm );
	qglBindTexture( GL_TEXTURE_2D, postTexnums[0] );
	qglActiveTextureARB( GL_TEXTURE1_ARB );
	qglEnable( GL_TEXTURE_2D );
	qglBindTexture( GL_TEXTURE_2D, postTexnums[1] );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, FPROG_ETQW_GLARE_COMP );
	RB_ETQW_PostQuad( 1.0f, 1.0f );

	qglBindTexture( GL_TEXTURE_2D, 0 );
	qglDisable( GL_TEXTURE_2D );
	qglActiveTextureARB( GL_TEXTURE0_ARB );
	qglBindTexture( GL_TEXTURE_2D, 0 );
	qglDisable( GL_TEXTURE_2D );
	backEnd.glState.tmu[0].current2DMap = -1;
	backEnd.glState.tmu[1].current2DMap = -1;
	backEnd.glState.tmu[0].textureType = TT_DISABLED;
	backEnd.glState.tmu[1].textureType = TT_DISABLED;
	backEnd.glState.currenttmu = 0;
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	qglMatrixMode( GL_PROJECTION );
	qglPopMatrix();
	qglMatrixMode( GL_MODELVIEW );
	qglPopMatrix();
	qglEnable( GL_DEPTH_TEST );
	GL_Cull( CT_FRONT_SIDED );
	backEnd.currentSpace = NULL;
}

void R_ETQW_PostShutdown( void ) {
	memset( postTexnums, 0, sizeof( postTexnums ) );
	memset( postFBOs, 0, sizeof( postFBOs ) );
	postFramebuffers = false;
	postWidth = postHeight = 0;
}
