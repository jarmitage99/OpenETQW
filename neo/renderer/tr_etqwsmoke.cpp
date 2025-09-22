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

idCVar r_etqwSoftSmoke( "r_etqwSoftSmoke", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "the ETQW lit smoke fades where it nears the scene (retail sfx/cheap_litsmoke_depth)" );
static idCVar r_etqwSmokeHalfRes( "r_etqwSmokeHalfRes", "1", CVAR_RENDERER | CVAR_BOOL, "draw the ETQW lit smoke (sfx/cheap_litsmoke) at half resolution and blend it over the view" );

static GLuint			smokeFBO;
static GLuint			smokeTexnum;
static GLuint			smokeDepthTexnum;
static int				smokeWidth, smokeHeight;
static bool				smokeFailed;

static const viewDef_t *depthCopyView;
static int				depthCopyFrame;

void RB_ETQW_DepthCopied( void ) {
	depthCopyView = backEnd.viewDef;
	depthCopyFrame = backEnd.frameCount;
}

void RB_ETQW_EnsureDepthCopy( void ) {
	const viewDef_t *view = backEnd.viewDef;
	if ( depthCopyView == view && depthCopyFrame == backEnd.frameCount ) {
		return;
	}
	const int viewWidth = view->viewport.x2 - view->viewport.x1 + 1;
	const int viewHeight = view->viewport.y2 - view->viewport.y1 + 1;
	globalImages->currentDepthImage->CopyDepthbuffer( view->viewport.x1, view->viewport.y1, viewWidth, viewHeight, true );
	RB_ETQW_DepthCopied();
	const float recip[4] = { 1.0f / globalImages->currentDepthImage->uploadWidth, 1.0f / globalImages->currentDepthImage->uploadHeight, 1.0f, 1.0f };
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_CURDEPTH_RECIPR, recip );
}

bool RB_ETQW_SmokeLowResActive( void ) {
	const viewDef_t *view = backEnd.viewDef;
	return r_etqwSmokeHalfRes.GetBool() && !smokeFailed && view && view->viewEntitys && !view->isSubview &&
		tr.backEndRenderer == BE_ARB2 && glConfig.ARBFragmentProgramAvailable && etqwGL.framebuffers;
}

static bool RB_ETQW_SmokeBuffer( int width, int height ) {
	if ( smokeFBO && smokeWidth == width && smokeHeight == height ) {
		return true;
	}
	if ( !smokeTexnum ) {
		qglGenTextures( 1, &smokeTexnum );
	}
	GL_SelectTexture( 0 );
	qglBindTexture( GL_TEXTURE_2D, smokeTexnum );
	backEnd.glState.tmu[0].current2DMap = -1;
	qglTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	if ( !smokeDepthTexnum ) {
		qglGenTextures( 1, &smokeDepthTexnum );
	}
	qglBindTexture( GL_TEXTURE_2D, smokeDepthTexnum );
	qglTexImage2D( GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	if ( !smokeFBO ) {
		etqwGL.GenFramebuffers( 1, &smokeFBO );
	}
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, smokeFBO );
	etqwGL.FramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, smokeTexnum, 0 );
	etqwGL.FramebufferTexture2D( GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, smokeDepthTexnum, 0 );
	const GLenum status = etqwGL.CheckFramebufferStatus( GL_FRAMEBUFFER );
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
	if ( status != GL_FRAMEBUFFER_COMPLETE ) {
		common->Warning( "half resolution smoke buffer incomplete (0x%x), drawn at full resolution", status );
		smokeFailed = true;
		return false;
	}
	smokeWidth = width;
	smokeHeight = height;
	return true;
}

static void RB_ETQW_SmokeQuadNoMatrix( float s, float t ) {
	qglBegin( GL_QUADS );
	qglTexCoord2f( 0, 0 ); qglVertex2f( 0, 0 );
	qglTexCoord2f( s, 0 ); qglVertex2f( 1, 0 );
	qglTexCoord2f( s, t ); qglVertex2f( 1, 1 );
	qglTexCoord2f( 0, t ); qglVertex2f( 0, 1 );
	qglEnd();
}

static void RB_ETQW_SmokeQuad( float s, float t ) {
	qglMatrixMode( GL_PROJECTION );
	qglPushMatrix();
	qglLoadIdentity();
	qglOrtho( 0, 1, 0, 1, -1, 1 );
	qglMatrixMode( GL_MODELVIEW );
	qglPushMatrix();
	qglLoadIdentity();
	RB_ETQW_SmokeQuadNoMatrix( s, t );
	qglMatrixMode( GL_PROJECTION );
	qglPopMatrix();
	qglMatrixMode( GL_MODELVIEW );
	qglPopMatrix();
}

void RB_ETQW_DrawSmoke( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	const viewDef_t *view = backEnd.viewDef;
	const int viewWidth = view->viewport.x2 - view->viewport.x1 + 1;
	const int viewHeight = view->viewport.y2 - view->viewport.y1 + 1;
	const int width = ( viewWidth + 1 ) / 2;
	const int height = ( viewHeight + 1 ) / 2;
	if ( !RB_ETQW_SmokeBuffer( width, height ) ) {
		for ( int i = 0; i < numDrawSurfs; i++ ) {
			if ( drawSurfs[i]->material->IsEtqwLitSmoke() && drawSurfs[i]->material->GetSort() < SS_POST_PROCESS ) {
				RB_STD_T_RenderShaderPasses( drawSurfs[i] );
			}
		}
		return;
	}

	RB_ETQW_EnsureDepthCopy();
	const float recip[4] = { 1.0f / globalImages->currentDepthImage->uploadWidth, 1.0f / globalImages->currentDepthImage->uploadHeight, 1.0f, 1.0f };
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_CURDEPTH_RECIPR, recip );

	RB_GPUTime( "translucent" );

	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, smokeFBO );
	qglViewport( 0, 0, width, height );
	qglDisable( GL_SCISSOR_TEST );
	GL_State( GLS_DEFAULT );
	qglClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
	qglClear( GL_COLOR_BUFFER_BIT );
	GL_State( GLS_DEPTHFUNC_ALWAYS | GLS_REDMASK | GLS_GREENMASK | GLS_BLUEMASK | GLS_ALPHAMASK );
	GL_Cull( CT_TWO_SIDED );
	GL_SelectTexture( 0 );
	globalImages->currentDepthImage->Bind();
	qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, VPROG_ETQW_DEPTHDOWN );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, FPROG_ETQW_DEPTHDOWN );
	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	RB_ETQW_SmokeQuad( 1.0f, 1.0f );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );

	backEnd.etqwSmokeLowRes = true;
	backEnd.currentSpace = NULL;
	for ( int i = 0; i < numDrawSurfs; i++ ) {
		const idMaterial *material = drawSurfs[i]->material;
		if ( material->IsEtqwLitSmoke() && material->GetSort() < SS_POST_PROCESS && !material->SuppressInSubview() ) {
			RB_STD_T_RenderShaderPasses( drawSurfs[i] );
		}
	}
	backEnd.etqwSmokeLowRes = false;
	backEnd.currentSpace = NULL;
	RB_GPUTime( "smoke" );

	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
	qglViewport( tr.viewportOffset[0] + view->viewport.x1, tr.viewportOffset[1] + view->viewport.y1, viewWidth, viewHeight );
	qglEnable( GL_SCISSOR_TEST );
	RB_SetViewScissor();

	const bool blendFuncSeparate = etqwGL.BlendFuncSeparate != NULL;
	GL_State( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHMASK | GLS_DEPTHFUNC_ALWAYS | ( blendFuncSeparate ? 0 : GLS_ALPHAMASK ) );
	GL_Cull( CT_TWO_SIDED );
	GL_SelectTexture( 2 );
	globalImages->currentDepthImage->Bind();
	GL_SelectTexture( 1 );
	qglBindTexture( GL_TEXTURE_2D, smokeDepthTexnum );
	backEnd.glState.tmu[1].current2DMap = -1;
	GL_SelectTexture( 0 );
	qglBindTexture( GL_TEXTURE_2D, smokeTexnum );
	backEnd.glState.tmu[0].current2DMap = -1;
	qglColor4f( 1.0f, 1.0f, 1.0f, 1.0f );
	qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, VPROG_ETQW_SMOKE_COMP );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, FPROG_ETQW_SMOKE_COMP );
	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	const float upsample[4] = { (float)( tr.viewportOffset[0] + view->viewport.x1 ), (float)( tr.viewportOffset[1] + view->viewport.y1 ), 1.0f / width, 1.0f / height };
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, upsample );

	qglMatrixMode( GL_PROJECTION );
	qglPushMatrix();
	qglLoadIdentity();
	qglOrtho( 0, 1, 0, 1, -1, 1 );
	qglMatrixMode( GL_MODELVIEW );
	qglPushMatrix();
	qglLoadIdentity();
	const float s = (float)viewWidth / ( width * 2 );
	const float t = (float)viewHeight / ( height * 2 );
	if ( blendFuncSeparate ) {
		etqwGL.BlendFuncSeparate( GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA );
		RB_ETQW_SmokeQuadNoMatrix( s, t );
		qglBlendFunc( GL_ONE, GL_ONE_MINUS_SRC_ALPHA );
	} else {
		RB_ETQW_SmokeQuadNoMatrix( s, t );
		GL_State( GLS_SRCBLEND_ZERO | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHMASK | GLS_DEPTHFUNC_ALWAYS |
			GLS_REDMASK | GLS_GREENMASK | GLS_BLUEMASK );
		RB_ETQW_SmokeQuadNoMatrix( s, t );
	}
	qglMatrixMode( GL_PROJECTION );
	qglPopMatrix();
	qglMatrixMode( GL_MODELVIEW );
	qglPopMatrix();

	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	GL_SelectTexture( 2 );
	globalImages->BindNull();
	GL_SelectTexture( 1 );
	globalImages->BindNull();
	GL_SelectTexture( 0 );
	globalImages->BindNull();
	GL_Cull( CT_FRONT_SIDED );
	RB_GPUTime( "smokecomposite" );
}

void R_ETQW_SmokeShutdown( void ) {
	smokeFBO = 0;
	smokeTexnum = 0;
	smokeDepthTexnum = 0;
	smokeWidth = smokeHeight = 0;
}
