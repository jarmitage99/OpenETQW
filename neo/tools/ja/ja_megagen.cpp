#include "tools/ja/ja_common.h"
#include "tools/ja/ja_sft.h"
#include "tools/ja/ja_rprog.h"
#include "tools/ja/ja_mesh.h"
#include "tools/ja/ja_generators.h"
#include "tools/ja/ja_raytrace.h"
#include "renderer/tr_local.h"

static const int JA_MG_AREA			= 512;
static const int JA_MG_BLOCK		= 4096;
static const int JA_MG_AREAS		= JA_MG_BLOCK / JA_MG_AREA;

void RB_SetDefaultGLState( void );

struct jaTexCoordRect {
	float	s0, t0, s1, t1;
};

class jaMegaGenGL {
public:
	bool					Init();
	void					Shutdown();

	GLuint					NewTarget( int size = 0 );
	void					BindTarget( GLuint tex, int size = 0 );
	void					ClearTarget( GLuint tex, float r, float g, float b, float a );
	void					DrawQuad( const jaTexCoordRect *tc, int numUnits );
	void					BindTexture( int unit, GLuint tex );
	void					UnbindTextures();
	enum wrap_t { WRAP_REPEAT, WRAP_BORDER, WRAP_EDGE };
	GLuint					Texture( const char *name, wrap_t wrap = WRAP_REPEAT );
	GLuint					Image( const struct jaSftImage &image, wrap_t wrap = WRAP_REPEAT );
	int						TextureWidth( GLuint tex );

	GLuint					fbo;
	int						areaSize;
	idList<GLuint>			targets;
	idStrList				textureNames;
	idList<GLuint>			textures;
};

bool jaMegaGenGL::Init() {
	if ( !etqwGL.framebuffers ) {
		JA_Warning( "ja: megaGen needs framebuffer objects" );
		return false;
	}
	etqwGL.GenFramebuffers( 1, &fbo );
	areaSize = JA_MG_AREA;
	return true;
}

void jaMegaGenGL::Shutdown() {
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
	etqwGL.DeleteFramebuffers( 1, &fbo );
	if ( targets.Num() ) {
		qglDeleteTextures( targets.Num(), targets.Ptr() );
	}
	if ( textures.Num() ) {
		qglDeleteTextures( textures.Num(), textures.Ptr() );
	}
	targets.Clear();
	textures.Clear();
	textureNames.Clear();
}

static void JA_TexParms() {
	qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0 );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 1000 );
	qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT );
	qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT );
}

GLuint jaMegaGenGL::NewTarget( int size ) {
	if ( !size ) {
		size = areaSize;
	}
	GLuint tex;
	qglGenTextures( 1, &tex );
	qglBindTexture( GL_TEXTURE_2D, tex );
	qglTexImage2D( GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
	JA_TexParms();
	targets.Append( tex );
	return tex;
}

void jaMegaGenGL::BindTarget( GLuint tex, int size ) {
	if ( !size ) {
		size = areaSize;
	}
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, fbo );
	etqwGL.FramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0 );
	qglViewport( 0, 0, size, size );
	qglScissor( 0, 0, size, size );
	qglMatrixMode( GL_PROJECTION );
	qglLoadIdentity();
	qglOrtho( 0, 1, 0, 1, -1, 1 );
	qglMatrixMode( GL_MODELVIEW );
	qglLoadIdentity();
}

void jaMegaGenGL::ClearTarget( GLuint tex, float r, float g, float b, float a ) {
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, fbo );
	etqwGL.FramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0 );
	qglClearColor( r, g, b, a );
	qglClear( GL_COLOR_BUFFER_BIT );
}

void jaMegaGenGL::DrawQuad( const jaTexCoordRect *tc, int numUnits ) {
	static const float corners[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
	qglBegin( GL_QUADS );
	for ( int v = 0; v < 4; v++ ) {
		for ( int u = 0; u < numUnits; u++ ) {
			const jaTexCoordRect &r = tc[u];
			qglMultiTexCoord2fARB( GL_TEXTURE0_ARB + u, corners[v][0] ? r.s1 : r.s0, corners[v][1] ? r.t1 : r.t0 );
		}
		qglVertex2f( corners[v][0], corners[v][1] );
	}
	qglEnd();
}

void jaMegaGenGL::BindTexture( int unit, GLuint tex ) {
	qglActiveTextureARB( GL_TEXTURE0_ARB + unit );
	qglEnable( GL_TEXTURE_2D );
	qglBindTexture( GL_TEXTURE_2D, tex );
	qglActiveTextureARB( GL_TEXTURE0_ARB );
}

int jaMegaGenGL::TextureWidth( GLuint tex ) {
	GLint w = 0;
	qglBindTexture( GL_TEXTURE_2D, tex );
	qglGetTexLevelParameteriv( GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w );
	return w;
}

void JA_DisableUpperUnits() {
	for ( int u = 4; u >= 1; u-- ) {
		qglActiveTextureARB( GL_TEXTURE0_ARB + u );
		qglDisable( GL_TEXTURE_2D );
	}
	qglActiveTextureARB( GL_TEXTURE0_ARB );
}

void jaMegaGenGL::UnbindTextures() {
	for ( int u = 4; u >= 0; u-- ) {
		qglActiveTextureARB( GL_TEXTURE0_ARB + u );
		qglBindTexture( GL_TEXTURE_2D, 0 );
		qglDisable( GL_TEXTURE_2D );
	}
}

static bool JA_LoadImage( jaImage &img, const char *name, bool quiet ) {
	if ( img.LoadTGA( name, true ) ) {
		return true;
	}
	idImage *image = globalImages->ImageFromFile( name, TF_DEFAULT, false, TR_REPEAT, TD_HIGH_QUALITY );
	if ( image->texnum == idImage::TEXTURE_NOT_LOADED ) {
		image->ActuallyLoadImage( true, false );
	}
	if ( image->defaulted || image->texnum == idImage::TEXTURE_NOT_LOADED ) {
		if ( !quiet ) {
			JA_Warning( "ja: couldn't load %s", name );
		}
		return false;
	}
	GLint w = 0, h = 0;
	qglBindTexture( GL_TEXTURE_2D, image->texnum );
	qglGetTexLevelParameteriv( GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w );
	qglGetTexLevelParameteriv( GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h );
	img.Alloc( w, h, 4 );
	qglPixelStorei( GL_PACK_ALIGNMENT, 1 );
	qglGetTexImage( GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.data.Ptr() );
	image->PurgeImage();
	return true;
}

GLuint jaMegaGenGL::Texture( const char *name, wrap_t wrap ) {
	if ( !name || !name[0] ) {
		return 0;
	}
	idStr key = wrap == WRAP_BORDER ? va( "%s|border", name ) : ( wrap == WRAP_EDGE ? va( "%s|edge", name ) : name );
	int i = textureNames.FindIndex( key );
	if ( i >= 0 ) {
		return textures[i];
	}
	jaImage img;
	GLuint tex = 0;
	if ( JA_LoadImage( img, name, false ) ) {
		idList<byte> rgb;
		rgb.SetNum( img.width * img.height * 3 );
		for ( int p = 0; p < img.width * img.height; p++ ) {
			const byte *s = &img.data[ p * img.channels ];
			rgb[p * 3 + 0] = s[0];
			rgb[p * 3 + 1] = img.channels >= 3 ? s[1] : s[0];
			rgb[p * 3 + 2] = img.channels >= 3 ? s[2] : s[0];
		}
		qglGenTextures( 1, &tex );
		qglBindTexture( GL_TEXTURE_2D, tex );
		qglTexImage2D( GL_TEXTURE_2D, 0, GL_RGB8, img.width, img.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
		JA_TexParms();
		if ( wrap == WRAP_BORDER ) {
			const float black[4] = { 0, 0, 0, 0 };
			qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER );
			qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER );
			qglTexParameterfv( GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, black );
		} else if ( wrap == WRAP_EDGE ) {
			qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
			qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
		}
		qglPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
		qglTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, img.width, img.height, GL_RGB, GL_UNSIGNED_BYTE, rgb.Ptr() );
	}
	textureNames.Append( key );
	textures.Append( tex );
	return tex;
}

GLuint jaMegaGenGL::Image( const jaSftImage &image, wrap_t wrap ) {
	if ( !JA_IsGeneratorType( image.type ) ) {
		return Texture( image.name, wrap );
	}
	idStr key = "gen|" + image.type;
	for ( int i = 0; i < image.props.GetNumKeyVals(); i++ ) {
		const idKeyValue *kv = image.props.GetKeyVal( i );
		key += va( "|%s=%s", kv->GetKey().c_str(), kv->GetValue().c_str() );
	}
	int i = textureNames.FindIndex( key );
	if ( i >= 0 ) {
		return textures[i];
	}
	jaImage img;
	GLuint tex = 0;
	if ( JA_GenerateImage( image.type, image.props, img ) ) {
		qglGenTextures( 1, &tex );
		qglBindTexture( GL_TEXTURE_2D, tex );
		qglTexImage2D( GL_TEXTURE_2D, 0, GL_LUMINANCE8, img.width, img.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
		JA_TexParms();
		qglPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
		qglTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, img.width, img.height, GL_LUMINANCE, GL_UNSIGNED_BYTE, img.data.Ptr() );
	} else {
		JA_Warning( "ja: megaGen: invalid procedural image %s", image.type.c_str() );
	}
	textureNames.Append( key );
	textures.Append( tex );
	return tex;
}

class jaMegaGen {
public:
	bool					Run( const char *map, const jaOptions &opts );

private:
	enum pass_t {
		PASS_DIFFUSE,
		PASS_LOCAL,
		PASS_HEIGHT
	};

	void					RenderArea( const jaTexCoordRect &areaUV, byte *diffuseOut, byte *localOut );
	void					RenderNode( const jaSftNode *node, pass_t pass );
	void					RenderLayer( const jaSftNode *node, pass_t pass );
	void					GenerateDistribution( const jaSftNode *node, bool plain, int slot );
	int						EffectiveDistribution( const jaSftNode *node, bool plain, int slot );
	struct windingVert_t {
		idVec2				megaUV;
		idVec2				projUV;
	};
	struct winding_t {
		const jaSftNode *	node;
		idList<windingVert_t> verts;
		idVec2				uvMins, uvMaxs;
	};
	const winding_t *		Winding( const jaSftNode *node );
	void					DrawWinding( const winding_t *w );
	idList<winding_t *>		windings;

	struct projection_t {
		GLuint				image;
		GLuint				pattern;
		const idVec2 *		texCoords;
		const winding_t *	winding;
	};
	void					BlendInto( pass_t pass, const jaBlendDecl *blend, const float parms[4], GLuint layer, const projection_t *proj );
	const idVec2 *			ProjectedTexCoords( const jaSftNode *node, bool topDown );
	void					DrawMesh( const idVec2 *texCoords2 );
	bool					LoadMesh();

	struct stampMaterial_t {
		idStr				name;
		idStr				diffuse, local, cover;
		idStr				surfaceType;
		float				surfaceTypeThreshold;
		idStr				detailTexture;
	};
	struct stamp_t {
		idVec2				origin;
		float				angle;
		float				scale;
		int					flags;
		const stampMaterial_t *material;
	};
	struct stampFile_t {
		idStr				name;
		idList<stamp_t>		stamps;
	};
	void					LoadStampMaterials();
	const stampFile_t *		StampFile( const char *name );
	void					RenderStampNode( const jaSftNode *node );
	bool					DrawStamp( const stamp_t &st, bool diffuse, GLuint src, GLuint dst, GLuint origAcc );
	struct roadStage_t {
		idStr				diffuse, local, distribution;
		idVec2				offset;
		idStr				surfaceType;
		idStr				detailTexture;
		bool				tiling;
		idVec2				texScale;
		float				texRotation;
		idStr				blend;
	};
	struct roadTemplate_t {
		idStr				name;
		idList<roadStage_t>	stages;
	};
	struct roadVert_t {
		idVec3				xyz;
		float				pad0;
		idVec3				normal;
		float				pad1;
		idVec4				tangent;
		idVec2				st;
		idVec2				megaST;
	};
	struct roadMesh_t {
		const jaSftNode *	node;
		int					stage;
		int					numSegments;
		idList<roadVert_t>	verts;
		idList<int>			indexes;
	};
	void					LoadRoadTemplates();
	const roadMesh_t *		RoadMesh( const jaSftNode *node, int stage, const roadTemplate_t *tmpl );
	void					RenderRoadNode( const jaSftNode *node );
	void					RenderRoadStage( const roadMesh_t *mesh, const roadStage_t &stage, pass_t pass );
	idList<roadTemplate_t>	roadTemplates;
	bool					roadTemplatesLoaded;
	idList<roadMesh_t *>	roadMeshes;
	jaMesh					traceMesh;
	jaTerrainTrace			terrainTrace;
	GLuint					roadTargets[2];
	const jaRenderProgram *	progRoadFollowing;
	const jaRenderProgram *	progRoadTiling;
	idList<stampMaterial_t>	stampMaterials;
	bool					stampMaterialsLoaded;
	idList<stampFile_t *>	stampFiles;
	GLuint					stampTargets[3];
	void					NewStampTargets();
	void					GenerateMipmaps( GLuint tex );
	void					( APIENTRY *glGenerateMipmapProc )( GLenum target );
	const jaRenderProgram *	progStamp;
	const jaRenderProgram *	progStampNormals;
	GLuint					GeometryTexture( const jaSftNode *node );
	void					CopyTarget( GLuint src, GLuint dst );
	int						AccSlot( pass_t pass ) const { return SLOT_DIFFUSE - pass; }
	void					SwapSlots( int a, int b ) { GLuint t = rt[a]; rt[a] = rt[b]; rt[b] = t; }
	void					Unsupported( const char *what, const char *node );
	void					DebugDump( GLuint tex, const char *what );

	enum maskMode_t {
		MASK_NONE,
		MASK_COLOR,
		MASK_SURFACETYPE,
		MASK_DETAIL
	};
	void					GatherMaskTypes( const jaSftNode *node );
	int						SurfaceTypeIndex( const char *name ) const;
	int						DetailTextureIndex( const char *name, bool remap = true ) const;
	void					BindLayerProgram( pass_t pass, const char *surfaceType, float threshold, int detailType );
	void					RenderMaskPass( const jaTexCoordRect &uv, maskMode_t mode, int index, bool heights, byte *out, GLenum format );
	void					WriteSurfaceTypeMap( const char *map );
	void					WriteDetailMasks( const char *map );
	maskMode_t				maskMode;
	int						maskIndex;
	idStrList				surfaceTypes;
	idStrList				detailTextures;
	const jaRenderProgram *	progSurfaceTypeToAlpha;
	const jaRenderProgram *	progDetailToAlpha;
	const jaRenderProgram *	progStampSurfaceType;
	const jaRenderProgram *	progStampDetail;

	jaSurfaceTree			tree;
	jaRenderProgs			progs;
	jaMegaGenGL				gl;
	bool					renderHidden;
	bool					heightHidden;
	int						debugArea;
	int						onlyArea;
	int						areaIndex;
	int						debugStep;
	jaTexCoordRect			areaUV;
	jaTexCoordRect			layerUV;

	enum {
		SLOT_TEMP,
		SLOT_DIST,
		SLOT_HEIGHT,
		SLOT_LOCAL,
		SLOT_DIFFUSE,
		SLOT_SPARE,
		SLOT_LAYER,
		NUM_SLOTS
	};
	GLuint					physical[NUM_SLOTS];
	GLuint					rt[NUM_SLOTS];
	int						guiScissor[2];
	int						areaTexels;
	int						resolution;

	jaMesh					mesh;
	bool					meshLoaded;
	idList<const jaSftNode *>	projectedNodes;
	idList<idVec2 *>		projectedTexCoords;
	idList<const jaSftNode *>	geometryNodes;
	idList<GLuint>			geometryTextures;
	const jaRenderProgram *	progGeometry;

	const jaRenderProgram *	progGenerate;
	const jaRenderProgram *	progToAlpha;
	const jaRenderProgram *	progMerge;
	idStrList				warned;
};

void jaMegaGen::Unsupported( const char *what, const char *node ) {
	idStr key = va( "%s/%s", what, node );
	if ( warned.FindIndex( key ) < 0 ) {
		warned.Append( key );
		JA_Warning( "ja: megaGen: %s not implemented (node %s)", what, node );
	}
}

void jaMegaGen::DebugDump( GLuint tex, const char *what ) {
	if ( areaIndex != debugArea ) {
		return;
	}
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
	idList<byte> rgba;
	rgba.SetNum( gl.areaSize * gl.areaSize * 4 );
	qglPixelStorei( GL_PACK_ALIGNMENT, 1 );
	qglActiveTextureARB( GL_TEXTURE0_ARB );
	qglBindTexture( GL_TEXTURE_2D, tex );
	qglGetTexImage( GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.Ptr() );
	jaImage img;
	img.Alloc( gl.areaSize, gl.areaSize, 4 );
	memcpy( img.data.Ptr(), rgba.Ptr(), rgba.Num() );
	img.WriteTGA( va( "jadebug/area%d_%03d_%s.tga", areaIndex, debugStep++, what ), true );
}

void jaMegaGen::CopyTarget( GLuint src, GLuint dst ) {
	gl.BindTarget( dst );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	qglBlendFunc( GL_ONE, GL_ZERO );
	JA_DisableUpperUnits();
	gl.BindTexture( 0, src );
	qglColor4f( 1, 1, 1, 1 );
	jaTexCoordRect full = { 0, 0, 1, 1 };
	gl.DrawQuad( &full, 1 );
}

void jaMegaGen::GenerateDistribution( const jaSftNode *node, bool plain, int slot ) {
	const jaSftLayer &l = node->layer;
	const jaSftImage &dist = l.images[JA_IMG_DISTRIBUTION];
	const bool geometry = !dist.type.Icmp( "sdGeometryBased_Properties" );
	if ( !geometry && dist.type.Icmp( "sdTextureTGA_Properties" ) && !JA_IsGeneratorType( dist.type ) ) {
		Unsupported( dist.type, node->name );
	}
	GLuint target = rt[slot];
	const jaMegaGenGL::wrap_t wrap = l.clamp ? jaMegaGenGL::WRAP_EDGE : jaMegaGenGL::WRAP_REPEAT;
	GLuint distTex = geometry ? GeometryTexture( node ) : gl.Image( dist, wrap );
	GLuint patternTex = gl.Image( l.images[JA_IMG_DISTRIBUTIONPATTERN], wrap );
	GLuint globalMaskTex = gl.Image( l.images[JA_IMG_GLOBALMASK], wrap );
	const float maskRot = DEG2RAD( l.maskRotation ), patRot = DEG2RAD( l.distributionPatternRotation );
	gl.BindTarget( target );
	progs.Bind( progGenerate );
	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	qglBlendFunc( GL_ONE, GL_ZERO );
	const float vp0[4] = { idMath::Sin( maskRot ), idMath::Cos( maskRot ), idMath::Sin( patRot ), idMath::Cos( patRot ) };
	const float fp0[4] = { l.alpha, l.inverseAlpha ? -1.0f : 1.0f, ( patternTex && !plain ) ? -1.0f : 1.0f, globalMaskTex ? -1.0f : 1.0f };
	const float w = plain ? 1.0f : l.rampWidth;
	const float fp1[4] = { 0.5f - w * 0.5f, 1.0f / w, 0.5f + w * 0.5f, 0.0f };
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 0, vp0 );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, fp0 );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 1, fp1 );
	gl.BindTexture( 0, distTex );
	if ( patternTex ) {
		gl.BindTexture( 1, patternTex );
	}
	if ( globalMaskTex ) {
		gl.BindTexture( 2, globalMaskTex );
	}
	const idVec2 &ps = l.distributionPatternTexScale;
	jaTexCoordRect tcDist[3] = {
		layerUV,
		{ layerUV.s0 * ps.x, layerUV.t0 * ps.y, layerUV.s1 * ps.x, layerUV.t1 * ps.y },
		globalMaskTex ? areaUV : jaTexCoordRect{ 0, 0, 1, 1 }
	};
	gl.DrawQuad( tcDist, 3 );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	DebugDump( target, va( "dist_%s", node->name.c_str() ) );
}

int jaMegaGen::EffectiveDistribution( const jaSftNode *node, bool plain, int slot ) {
	const jaSftNode *anc = node->parent;
	while ( anc && !( !anc->renderer.Icmp( "sdImageRenderer" ) && anc->layer.propagateDistribution ) ) {
		anc = anc->parent;
	}
	if ( !anc ) {
		GenerateDistribution( node, plain, slot );
		return slot;
	}
	EffectiveDistribution( anc, plain, SLOT_TEMP );
	GenerateDistribution( node, plain, SLOT_DIST );
	GLuint merged = rt[SLOT_SPARE];
	gl.BindTarget( merged );
	progs.Bind( progMerge );
	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	qglBlendFunc( GL_ONE, GL_ZERO );
	gl.BindTexture( 0, rt[SLOT_TEMP] );
	gl.BindTexture( 1, rt[SLOT_DIST] );
	jaTexCoordRect full[1] = { { 0, 0, 1, 1 } };
	gl.DrawQuad( full, 1 );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	DebugDump( merged, va( "merged_%s", node->name.c_str() ) );
	SwapSlots( SLOT_TEMP, SLOT_SPARE );
	return SLOT_TEMP;
}

void jaMegaGen::BlendInto( pass_t pass, const jaBlendDecl *blend, const float parms[4], GLuint layer, const projection_t *proj ) {
	GLuint src = rt[ AccSlot( pass ) ], dst = rt[SLOT_SPARE];
	jaTexCoordRect full[2] = { { 0, 0, 1, 1 }, { 0, 0, 1, 1 } };

	CopyTarget( src, dst );
	if ( blend && blend->program.Length() ) {
		const jaRenderProgram *p = progs.FindProgram( blend->program );
		if ( p ) {
			progs.Bind( p );
			qglDisable( GL_VERTEX_PROGRAM_ARB );
			qglEnable( GL_FRAGMENT_PROGRAM_ARB );
			for ( int pi = 0; pi < blend->numParms; pi++ ) {
				const int n = blend->parmIndex[pi];
				const int slot = n >= 0 && n < JA_MAX_BLEND_PARMS ? p->fragmentParmSlot[n] : -1;
				if ( slot < 0 ) {
					continue;
				}
				float parm[4];
				for ( int i = 0; i < 4; i++ ) {
					parm[i] = blend->parmExprs[pi][i].Length() ? jaRenderProgs::EvalExpression( blend->parmExprs[pi][i], parms ) : 0.0f;
				}
				qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, slot, parm );
			}
			gl.BindTexture( 0, layer );
			gl.BindTexture( 1, src );
			if ( blend->heightMap ) {
				gl.BindTexture( 2, rt[ AccSlot( PASS_HEIGHT ) ] );
			}
			qglBlendFunc( GL_ONE, GL_ZERO );
			qglColor4f( 1, 1, 1, 1 );
			if ( proj && proj->winding ) {
				DrawWinding( proj->winding );
			} else if ( proj ) {
				gl.BindTexture( 3, proj->image );
				if ( proj->pattern ) {
					gl.BindTexture( 4, proj->pattern );
				}
				DrawMesh( proj->texCoords );
			} else {
				gl.DrawQuad( full, 2 );
			}
			qglDisable( GL_FRAGMENT_PROGRAM_ARB );
		}
	} else {
		JA_DisableUpperUnits();
		gl.BindTexture( 0, layer );
		qglBlendFunc( blend && blend->hasBlendFunc ? blend->blendSrc : GL_SRC_ALPHA, blend && blend->hasBlendFunc ? blend->blendDst : GL_ONE_MINUS_SRC_ALPHA );
		qglColor4f( 1, 1, 1, 1 );
		if ( proj && proj->winding ) {
			DrawWinding( proj->winding );
		} else {
			gl.DrawQuad( full, 2 );
		}
	}
	qglBlendFunc( GL_ONE, GL_ZERO );
	SwapSlots( AccSlot( pass ), SLOT_SPARE );
}

bool jaMegaGen::LoadMesh() {
	if ( !meshLoaded ) {
		meshLoaded = true;
		if ( !mesh.LoadLWO( tree.model ) ) {
			JA_Warning( "ja: megaGen: couldn't load the surface tree model %s", tree.model.c_str() );
		}
	}
	return mesh.verts.Num() > 0;
}

static float JA_BSplineFilter( float t ) {
	if ( t < 0.0f ) {
		t = -t;
	}
	if ( t < 1.0f ) {
		const float tt = t * t;
		const float a = 0.5f * tt;
		const float b = a * t;
		const float c = b - tt;
		return c + (float)( 2.0 / 3.0 );
	}
	if ( t < 2.0f ) {
		const float u = 2.0f - t;
		const float uu = u * u;
		const float uuu = uu * u;
		return uuu * (float)( 1.0 / 6.0 );
	}
	return 0.0f;
}

struct jaContrib_t {
	int		pixel;
	float	weight;
};

static void JA_BSplineContribs( int srcSize, int dstSize, idList<idList<jaContrib_t> > &contribs ) {
	const float scale = (float)dstSize / (float)srcSize;
	const float width = 2.0f / scale;
	const float fscale = 1.0f / scale;
	contribs.SetNum( dstSize );
	for ( int i = 0; i < dstSize; i++ ) {
		const float center = (float)i / scale;
		const int left = (int)ceil( (float)( center - width ) );
		const int right = (int)floor( (float)( center + width ) );
		idList<jaContrib_t> &c = contribs[i];
		c.Clear();
		for ( int j = left; j <= right; j++ ) {
			jaContrib_t ct;
			const float d = (float)( center - (float)j ) / fscale;
			ct.weight = JA_BSplineFilter( d ) / fscale;
			ct.pixel = j < 0 ? -j : ( j >= srcSize ? 2 * srcSize - j - 1 : j );
			c.Append( ct );
		}
	}
}

static byte JA_ResamplePixel( const idList<jaContrib_t> &c, const byte *src, int stride ) {
	const byte first = src[ c[0].pixel * stride ];
	bool same = true;
	float sum = 0.0f;
	for ( int k = 0; k < c.Num(); k++ ) {
		const byte v = src[ c[k].pixel * stride ];
		if ( v != first ) {
			same = false;
		}
		sum = (float)( (double)sum + (double)c[k].weight * v );
	}
	if ( same ) {
		return first;
	}
	const float r = floorf( sum + 0.5f );
	return (byte)( r < 0.0f ? 0.0f : ( r > 255.0f ? 255.0f : r ) );
}

static void JA_ResampleBSpline( const byte *src, int srcW, int srcH, byte *dst, int dstW, int dstH ) {
	idList<idList<jaContrib_t> > cx, cy;
	JA_BSplineContribs( srcW, dstW, cx );
	JA_BSplineContribs( srcH, dstH, cy );
	idList<byte> tmp;
	tmp.SetNum( dstW * srcH );
	for ( int y = 0; y < srcH; y++ ) {
		for ( int x = 0; x < dstW; x++ ) {
			tmp[ y * dstW + x ] = JA_ResamplePixel( cx[x], src + y * srcW, 1 );
		}
	}
	for ( int y = 0; y < dstH; y++ ) {
		for ( int x = 0; x < dstW; x++ ) {
			dst[ y * dstW + x ] = JA_ResamplePixel( cy[y], tmp.Ptr() + x, dstW );
		}
	}
}

GLuint jaMegaGen::GeometryTexture( const jaSftNode *node ) {
	int i = geometryNodes.FindIndex( node );
	if ( i >= 0 ) {
		return geometryTextures[i];
	}
	GLuint tex = 0;
	const idDict &props = node->layer.images[JA_IMG_DISTRIBUTION].props;
	const int res = props.GetInt( "resolution", "1024" );
	const int size = res * 2;
	if ( res < 1 || res > 4096 || !progGeometry || !LoadMesh() ) {
		Unsupported( "geometry based distribution", node->name );
	} else {
		const idBounds &b = mesh.bounds;
		float limits[2][2], fuzz[2][2];
		bool enabled[2][2];
		static const char *names[2][2] = { { "minAltitude", "maxAltitude" }, { "minSlope", "maxSlope" } };
		static const float defaults[2][2] = { { 0, 0 }, { 0, 180 } };
		for ( int k = 0; k < 2; k++ ) {
			for ( int m = 0; m < 2; m++ ) {
				idVec2 v( 0, 0 );
				sscanf( props.GetString( names[k][m], "0 0" ), "%f %f", &v.x, &v.y );
				enabled[k][m] = props.GetBool( va( "%sEnabled", names[k][m] ), "0" );
				limits[k][m] = enabled[k][m] ? v.x : ( k == 0 ? b[m].z : defaults[k][m] );
				fuzz[k][m] = enabled[k][m] ? v.y : 0.0f;
			}
		}
		GLuint target = gl.NewTarget( size );
		etqwGL.BindFramebuffer( GL_FRAMEBUFFER, gl.fbo );
		etqwGL.FramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0 );
		qglClearColor( 0, 0, 0, 0 );
		qglClear( GL_COLOR_BUFFER_BIT );
		qglViewport( 0, 0, size, size );
		qglScissor( 0, 0, size, size );
		qglMatrixMode( GL_PROJECTION );
		qglLoadIdentity();
		qglOrtho( b[0].x, b[1].x, b[1].y, b[0].y, -1000000, 1000000 );
		qglMatrixMode( GL_MODELVIEW );
		qglLoadIdentity();
		progs.Bind( progGeometry );
		qglEnable( GL_VERTEX_PROGRAM_ARB );
		qglEnable( GL_FRAGMENT_PROGRAM_ARB );
		qglBlendFunc( GL_ONE, GL_ZERO );
		for ( int k = 0; k < 2; k++ ) {
			const float range = limits[k][1] - limits[k][0];
			for ( int m = 0; m < 2; m++ ) {
				const bool soft = enabled[k][m] && fuzz[k][m] > 0.0f && range > 0.0f;
				const float parm[4] = { limits[k][m], soft ? 1.0f / ( range * fuzz[k][m] ) : 1.0f, 0.0f, soft ? 0.0f : -1.0f };
				qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, k * 3 + m, parm );
			}
		}
		idList<float> data;
		data.SetNum( mesh.verts.Num() * 8 );
		const idVec3 bsize = b[1] - b[0];
		for ( int v = 0; v < mesh.verts.Num(); v++ ) {
			const jaMeshVert &mv = mesh.verts[v];
			float *d = &data[v * 8];
			d[0] = b[0].x + mv.st.x * bsize.x;
			d[1] = b[1].y - mv.st.y * bsize.y;
			d[2] = mv.xyz.z;
			d[3] = mv.normal.x;
			d[4] = mv.normal.y;
			d[5] = mv.normal.z;
			d[6] = mv.st.x;
			d[7] = mv.st.y;
		}
		qglBindBufferARB( GL_ARRAY_BUFFER_ARB, 0 );
		qglEnableClientState( GL_VERTEX_ARRAY );
		qglEnableVertexAttribArrayARB( 8 );
		qglEnableVertexAttribArrayARB( 11 );
		qglVertexPointer( 3, GL_FLOAT, 32, &data[0] );
		qglVertexAttribPointerARB( 8, 2, GL_FLOAT, false, 32, &data[6] );
		qglVertexAttribPointerARB( 11, 3, GL_FLOAT, false, 32, &data[3] );
		qglDrawArrays( GL_TRIANGLES, 0, mesh.verts.Num() );
		qglDisableVertexAttribArrayARB( 8 );
		qglDisableVertexAttribArrayARB( 11 );
		qglDisableClientState( GL_VERTEX_ARRAY );
		qglDisable( GL_VERTEX_PROGRAM_ARB );
		qglDisable( GL_FRAGMENT_PROGRAM_ARB );

		idList<byte> full, half;
		full.SetNum( size * size );
		half.SetNum( res * res );
		qglPixelStorei( GL_PACK_ALIGNMENT, 1 );
		qglReadPixels( 0, 0, size, size, GL_RED, GL_UNSIGNED_BYTE, full.Ptr() );
		etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
		if ( debugArea >= 0 ) {
			fileSystem->WriteFile( va( "jadebug/geometry_%s.raw", node->name.c_str() ), full.Ptr(), full.Num() );
		}
		JA_ResampleBSpline( full.Ptr(), size, size, half.Ptr(), res, res );
		qglDeleteTextures( 1, &target );
		gl.targets.Remove( target );

		qglGenTextures( 1, &tex );
		qglBindTexture( GL_TEXTURE_2D, tex );
		qglPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
		qglTexImage2D( GL_TEXTURE_2D, 0, GL_LUMINANCE8, res, res, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, half.Ptr() );
		JA_TexParms();
		gl.textures.Append( tex );
		gl.textureNames.Append( va( "<geometry %s>", node->name.c_str() ) );
	}
	geometryNodes.Append( node );
	geometryTextures.Append( tex );
	return tex;
}

const jaMegaGen::winding_t *jaMegaGen::Winding( const jaSftNode *node ) {
	for ( int i = 0; i < windings.Num(); i++ ) {
		if ( windings[i]->node == node ) {
			return windings[i];
		}
	}
	winding_t *w = new winding_t;
	w->node = node;
	w->uvMins.Set( 1e30f, 1e30f );
	w->uvMaxs.Set( -1e30f, -1e30f );
	windings.Append( w );
	const jaStatement *e = node->extra;
	if ( !e || !LoadMesh() ) {
		return w;
	}
	const int count = e->GetInt( "projectionWindingCount", 0 );
	if ( count < 3 ) {
		Unsupported( "winding projector with less than 3 vertexes", node->name );
		return w;
	}
	const bool parallel = e->Find( "projectionIsParallel" ) != NULL;
	idList<idVec3> poly;
	idList<idVec2> polyST;
	idVec3 center( 0, 0, 0 );
	float minZ = 1e30f;
	for ( int i = 0; i < count; i++ ) {
		float v[5] = { 0, 0, 0, 0, 0 };
		e->GetVec( va( "projectionWindingVertex%d", i ), v, 5 );
		poly.Append( idVec3( v[0], v[1], v[2] ) );
		polyST.Append( idVec2( v[3], v[4] ) );
		center += poly[i];
		minZ = Min( minZ, v[2] );
	}
	center /= (float)count;
	idVec3 normal = ( poly[1] - center ).Cross( poly[0] - center );
	normal.Normalize();
	normal.FixDegenerateNormal();
	const double planeDist = -( (double)normal.x * poly[0].x + (double)normal.y * poly[0].y + (double)normal.z * poly[0].z );
	idVec3 origin( 0, 0, 0 );
	e->GetVec( "projectionOrigin", origin.ToFloatPtr(), 3 );
	if ( origin.z <= minZ ) {
		origin = center + idVec3( 0, 0, 256 );
	}
	struct edgePlane_t {
		double a[3], n[3], sign;
	};
	idList<edgePlane_t> planes;
	for ( int ei = 0; ei < count; ei++ ) {
		const idVec3 &a = poly[ei], &b = poly[ ( ei + 1 ) % count ];
		const idVec3 dir = parallel ? normal : origin - a;
		const double ex = (double)b.x - a.x, ey = (double)b.y - a.y, ez = (double)b.z - a.z;
		edgePlane_t pl;
		pl.a[0] = a.x;
		pl.a[1] = a.y;
		pl.a[2] = a.z;
		pl.n[0] = ey * dir.z - ez * dir.y;
		pl.n[1] = ez * dir.x - ex * dir.z;
		pl.n[2] = ex * dir.y - ey * dir.x;
		pl.sign = ( ( center.x - a.x ) * pl.n[0] + ( center.y - a.y ) * pl.n[1] + ( center.z - a.z ) * pl.n[2] ) >= 0.0 ? 1.0 : -1.0;
		planes.Append( pl );
	}
	const idVec3 axisS = poly[1] - poly[0], axisT = poly[2] - poly[1];
	const double lenS = (double)axisS.x * axisS.x + (double)axisS.y * axisS.y + (double)axisS.z * axisS.z;
	const double lenT = (double)axisT.x * axisT.x + (double)axisT.y * axisT.y + (double)axisT.z * axisT.z;
	struct cv_t {
		double x, y, z, s, t;
	};
	idList<cv_t> fans;
	for ( int ti = 0; ti + 2 < mesh.verts.Num(); ti += 3 ) {
		idList<cv_t> in, out;
		bool front = false;
		for ( int k = 0; k < 3; k++ ) {
			const jaMeshVert &mv = mesh.verts[ti + k];
			cv_t c = { mv.xyz.x, mv.xyz.y, mv.xyz.z, mv.st.x, mv.st.y };
			in.Append( c );
			if ( normal.x * c.x + normal.y * c.y + normal.z * c.z + planeDist >= -0.1 ) {
				front = true;
			}
		}
		if ( !front ) {
			continue;
		}
		for ( int ei = 0; ei < count && in.Num(); ei++ ) {
			const edgePlane_t &pl = planes[ei];
			out.Clear();
			for ( int k = 0; k < in.Num(); k++ ) {
				const cv_t &p0 = in[k], &p1 = in[ ( k + 1 ) % in.Num() ];
				const double d0 = ( ( p0.x - pl.a[0] ) * pl.n[0] + ( p0.y - pl.a[1] ) * pl.n[1] + ( p0.z - pl.a[2] ) * pl.n[2] ) * pl.sign;
				const double d1 = ( ( p1.x - pl.a[0] ) * pl.n[0] + ( p1.y - pl.a[1] ) * pl.n[1] + ( p1.z - pl.a[2] ) * pl.n[2] ) * pl.sign;
				if ( d0 >= 0.0 ) {
					out.Append( p0 );
				}
				if ( ( d0 >= 0.0 ) != ( d1 >= 0.0 ) ) {
					const double f = d0 / ( d0 - d1 );
					cv_t c = { p0.x + ( p1.x - p0.x ) * f, p0.y + ( p1.y - p0.y ) * f, p0.z + ( p1.z - p0.z ) * f, p0.s + ( p1.s - p0.s ) * f, p0.t + ( p1.t - p0.t ) * f };
					out.Append( c );
				}
			}
			in = out;
		}
		if ( in.Num() < 3 ) {
			continue;
		}
		for ( int k = 2; k < in.Num(); k++ ) {
			fans.Append( in[0] );
			fans.Append( in[k - 1] );
			fans.Append( in[k] );
		}
	}
	for ( int i = 0; i < fans.Num(); i++ ) {
		const cv_t &c = fans[i];
		windingVert_t v;
		v.megaUV.Set( (float)c.s, (float)c.t );
		w->verts.Append( v );
		w->uvMins.x = Min( w->uvMins.x, v.megaUV.x );
		w->uvMins.y = Min( w->uvMins.y, v.megaUV.y );
		w->uvMaxs.x = Max( w->uvMaxs.x, v.megaUV.x );
		w->uvMaxs.y = Max( w->uvMaxs.y, v.megaUV.y );
	}
	const bool meshTexCoords = e->Find( "projectionTexCoordsFromMesh" ) != NULL;
	for ( int i = 0; i < fans.Num(); i++ ) {
		const cv_t &c = fans[i];
		windingVert_t &v = w->verts[i];
		if ( meshTexCoords ) {
			v.projUV.Set( ( v.megaUV.x - w->uvMins.x ) / ( w->uvMaxs.x - w->uvMins.x ), ( v.megaUV.y - w->uvMins.y ) / ( w->uvMaxs.y - w->uvMins.y ) );
		} else {
			const double dx = c.x - poly[0].x, dy = c.y - poly[0].y, dz = c.z - poly[0].z;
			v.projUV.Set( (float)( ( dx * axisS.x + dy * axisS.y + dz * axisS.z ) / lenS + polyST[0].x ),
				(float)( 1.0 - ( ( dx * axisT.x + dy * axisT.y + dz * axisT.z ) / lenT + polyST[0].y ) ) );
		}
	}
	return w;
}

void jaMegaGen::DrawWinding( const winding_t *w ) {
	const idBounds &b = mesh.bounds;
	const idVec3 bsize = b[1] - b[0];
	qglMatrixMode( GL_PROJECTION );
	qglLoadIdentity();
	qglOrtho( b[0].x + areaUV.s0 * bsize.x, b[0].x + areaUV.s1 * bsize.x, b[0].y + areaUV.t0 * bsize.y, b[0].y + areaUV.t1 * bsize.y, -1, 1 );
	qglMatrixMode( GL_MODELVIEW );
	qglLoadIdentity();
	const float scaleS = 1.0f / ( areaUV.s1 - areaUV.s0 ), scaleT = 1.0f / ( areaUV.t1 - areaUV.t0 );
	qglBegin( GL_TRIANGLES );
	for ( int i = 0; i < w->verts.Num(); i++ ) {
		const windingVert_t &v = w->verts[i];
		qglMultiTexCoord2fARB( GL_TEXTURE0_ARB, v.projUV.x, v.projUV.y );
		qglMultiTexCoord2fARB( GL_TEXTURE1_ARB, ( v.megaUV.x - areaUV.s0 ) * scaleS, ( v.megaUV.y - areaUV.t0 ) * scaleT );
		qglMultiTexCoord2fARB( GL_TEXTURE2_ARB, v.megaUV.x, v.megaUV.y );
		qglVertex3f( b[0].x + bsize.x * v.megaUV.x, b[0].y + bsize.y * v.megaUV.y, 0.0f );
	}
	qglEnd();
}

const idVec2 *jaMegaGen::ProjectedTexCoords( const jaSftNode *node, bool topDown ) {
	int i = projectedNodes.FindIndex( node );
	if ( i >= 0 ) {
		return projectedTexCoords[i];
	}
	if ( !LoadMesh() ) {
		return NULL;
	}
	const idVec2 &ts = node->layer.texScale;
	const idBounds &b = mesh.bounds;
	const idVec3 size = b[1] - b[0];
	idVec2 *tc = new idVec2[ mesh.verts.Num() ];
	if ( topDown ) {
		for ( int v = 0; v < mesh.verts.Num(); v++ ) {
			const idVec3 &p = mesh.verts[v].xyz;
			tc[v].x = ( p.x - b[0].x ) / size.x * ts.x;
			tc[v].y = ( 1.0f - ( p.y - b[0].y ) / size.y ) * ts.y;
		}
	} else {
		const float angle = DEG2RAD( node->extra->GetFloat( "projectionAngle", 0.0f ) );
		const idVec2 dir( idMath::Sin( angle ), idMath::Cos( angle ) );
		const idVec2 center( ( b[0].x + b[1].x ) * 0.5f, ( b[0].y + b[1].y ) * 0.5f );
		double kMin = -1e30, kMax = 1e30;
		for ( int a = 0; a < 2; a++ ) {
			if ( idMath::Fabs( dir[a] ) < 1e-6f ) {
				continue;
			}
			double k0 = ( (double)b[0][a] - center[a] ) / dir[a];
			double k1 = ( (double)b[1][a] - center[a] ) / dir[a];
			if ( k0 > k1 ) {
				double t = k0;
				k0 = k1;
				k1 = t;
			}
			kMin = Max( kMin, k0 );
			kMax = Min( kMax, k1 );
		}
		const idVec2 lineEnd( (float)( center.x + dir.x * kMax ), (float)( center.y + dir.y * kMax ) );
		const idVec2 lineStart( (float)( center.x + dir.x * kMin ), (float)( center.y + dir.y * kMin ) );
		const float yaw = DEG2RAD( -node->extra->GetFloat( "projectionAngle", 0.0f ) );
		const idVec2 n( idMath::Cos( yaw ), idMath::Sin( yaw ) );
		const float dist = -( n.x * center.x + n.y * center.y );
		const float ex = lineStart.x - lineEnd.x, ey = lineStart.y - lineEnd.y;
		const float lineLen = (float)sqrt( (double)(float)( (double)ey * ey + (double)ex * ex ) );
		for ( int v = 0; v < mesh.verts.Num(); v++ ) {
			const idVec3 &p = mesh.verts[v].xyz;
			const float d = (float)( (double)n.y * p.y + (double)n.x * p.x + dist );
			const float qx = p.x - (float)( (double)n.x * d );
			const float qy = p.y - (float)( (double)d * n.y );
			const float dx = qx - lineEnd.x, dy = qy - lineEnd.y;
			const float len = (float)sqrt( (double)(float)( (double)dy * dy + (double)dx * dx ) );
			tc[v].x = (float)( 1.0 - (double)len / lineLen ) * ts.x;
			tc[v].y = (float)( 1.0 - ( (double)p.z - b[0].z ) / size.z ) * ts.y;
		}
	}
	projectedNodes.Append( node );
	projectedTexCoords.Append( tc );
	return tc;
}

void jaMegaGen::DrawMesh( const idVec2 *texCoords2 ) {
	qglMatrixMode( GL_PROJECTION );
	qglLoadIdentity();
	qglOrtho( areaUV.s0, areaUV.s1, areaUV.t0, areaUV.t1, -1, 1 );
	qglMatrixMode( GL_MODELVIEW );
	qglLoadIdentity();
	const float scaleS = 1.0f / ( areaUV.s1 - areaUV.s0 ), scaleT = 1.0f / ( areaUV.t1 - areaUV.t0 );
	qglBegin( GL_TRIANGLES );
	for ( int v = 0; v < mesh.verts.Num(); v++ ) {
		const idVec2 &st = mesh.verts[v].st;
		const float s = ( st.x - areaUV.s0 ) * scaleS, t = ( st.y - areaUV.t0 ) * scaleT;
		qglMultiTexCoord2fARB( GL_TEXTURE0_ARB, s, t );
		qglMultiTexCoord2fARB( GL_TEXTURE1_ARB, s, t );
		qglMultiTexCoord2fARB( GL_TEXTURE2_ARB, texCoords2[v].x, texCoords2[v].y );
		qglVertex2fv( st.ToFloatPtr() );
	}
	qglEnd();
}

void jaMegaGen::RenderLayer( const jaSftNode *node, pass_t pass ) {
	const jaSftLayer &l = node->layer;
	static const jaImageSlot_t imageSlots[3] = { JA_IMG_DIFFUSE, JA_IMG_LOCAL, JA_IMG_HEIGHTMAP };
	GLuint colorTex = gl.Image( l.images[ imageSlots[pass] ], l.clamp ? jaMegaGenGL::WRAP_EDGE : jaMegaGenGL::WRAP_REPEAT );
	if ( !colorTex ) {
		return;
	}
	const char *uvType = node->extra ? node->extra->GetString( "uvType" ) : "";
	projection_t proj;
	proj.winding = NULL;
	const projection_t *projection = NULL;
	const bool projector = !node->renderer.Icmp( "sdWindingProjector" );
	if ( projector ) {
		proj.winding = Winding( node );
		proj.image = colorTex;
		proj.pattern = 0;
		proj.texCoords = NULL;
		if ( !proj.winding || !proj.winding->verts.Num() || proj.winding->uvMaxs.x <= areaUV.s0 || proj.winding->uvMins.x >= areaUV.s1 ||
			proj.winding->uvMaxs.y <= areaUV.t0 || proj.winding->uvMins.y >= areaUV.t1 ) {
			return;
		}
		projection = &proj;
		layerUV.s0 = layerUV.t0 = 0.0f;
		layerUV.s1 = layerUV.t1 = 1.0f;
	} else if ( !idStr::Icmp( uvType, "parallelSide" ) || !idStr::Icmp( uvType, "parallelTopDown" ) ) {
		proj.texCoords = ProjectedTexCoords( node, !idStr::Icmp( uvType, "parallelTopDown" ) );
		if ( !proj.texCoords ) {
			return;
		}
		proj.image = colorTex;
		proj.pattern = gl.Image( l.images[JA_IMG_PROJECTIONPATTERN] );
		projection = &proj;
	} else if ( uvType[0] && idStr::Icmp( uvType, "mesh" ) ) {
		Unsupported( va( "uvType %s", uvType ), node->name );
		return;
	}
	GLuint distTarget = rt[ EffectiveDistribution( node, pass == PASS_HEIGHT, SLOT_DIST ) ];

	GLuint layerTarget = rt[SLOT_LAYER];
	gl.ClearTarget( layerTarget, 0.5f, 0, 0, 1 );
	BindLayerProgram( pass, l.surfaceType, l.surfaceTypeThreshold, l.detailTextureType );
	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	qglBlendFunc( GL_ONE, GL_ZERO );
	const float rot = DEG2RAD( l.rotation );
	const float tvp0[4] = { 1, 1, 0, 0 };
	const float tvp1[4] = { idMath::Sin( rot ), idMath::Cos( rot ), 0, 0 };
	const float flag = pass == PASS_LOCAL ? -1.0f : 1.0f;
	const float tfp0[4] = { flag, flag, 1, 0 };
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 0, tvp0 );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 1, tvp1 );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, tfp0 );
	if ( pass == PASS_DIFFUSE ) {
		qglColor4f( l.color.x, l.color.y, l.color.z, 1.0f );
	} else {
		qglColor4f( 1, 1, 1, 1 );
	}
	gl.BindTexture( 0, distTarget );
	gl.BindTexture( 1, colorTex );
	const idVec2 &ts = l.texScale;
	jaTexCoordRect tcLayer[2] = {
		{ 0, 0, 1, 1 },
		{ layerUV.s0 * ts.x, layerUV.t0 * ts.y, layerUV.s1 * ts.x, layerUV.t1 * ts.y }
	};
	gl.DrawQuad( tcLayer, 2 );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	DebugDump( layerTarget, va( "layer%d_%s", (int)pass, node->name.c_str() ) );

	const jaBlendDecl *blend = progs.FindBlend( l.blend.Length() ? l.blend.c_str() : "blend" );
	if ( !blend ) {
		JA_Warning( "ja: megaGen: unknown blend '%s' (node %s)", l.blend.c_str(), node->name.c_str() );
	}
	const float plainParms[4] = { 0, 0, 0, 1 };
	const float *parms = l.blendParms.ToFloatPtr();
	layerUV = areaUV;
	if ( projection && !projection->winding ) {
		const bool heightMap = blend && blend->heightMap;
		const char *base;
		if ( pass == PASS_HEIGHT ) {
			base = "addHeightMaps";
			parms = plainParms;
		} else if ( pass == PASS_LOCAL ) {
			base = heightMap ? "addNormalsWithHeightMaps" : "addNormals";
		} else {
			base = heightMap ? "heightMap" : "blend";
		}
		idStr name = va( "%s%sParallelProjection%s", base, !idStr::Icmp( base, "addNormalsWithHeightMaps" ) ? "And" : "With", proj.pattern ? "AndProjectionPattern" : "" );
		blend = progs.FindBlend( name );
		if ( !blend ) {
			Unsupported( va( "blend %s", name.c_str() ), node->name );
			return;
		}
	} else if ( pass == PASS_DIFFUSE && blend && blend->colorMod && ( maskMode == MASK_SURFACETYPE || maskMode == MASK_DETAIL ) ) {
		blend = progs.FindBlend( "blend" );
	} else if ( pass == PASS_LOCAL && ( !blend || !blend->normalMod ) ) {
		blend = progs.FindBlend( blend && blend->heightMap ? "addNormalsWithHeightMaps" : "addNormals" );
	} else if ( pass == PASS_HEIGHT ) {
		blend = progs.FindBlend( "addHeightMaps" );
	}
	if ( projection && !projection->winding && pass == PASS_DIFFUSE && ( maskMode == MASK_SURFACETYPE || maskMode == MASK_DETAIL ) ) {
		proj.image = layerTarget;
	}
	BlendInto( pass, blend, parms, layerTarget, projection );
	DebugDump( rt[ AccSlot( pass ) ], va( "acc%d_%s", (int)pass, node->name.c_str() ) );
}

static const int JA_ROAD_STEPS = 32;
static const int JA_ROAD_TARGET = 2048;

void jaMegaGen::LoadRoadTemplates() {
	if ( roadTemplatesLoaded ) {
		return;
	}
	roadTemplatesLoaded = true;
	idFileList *files = fileSystem->ListFilesTree( "megagen/roadtemplates", ".rtl", true );
	for ( int f = 0; f < files->GetNumFiles(); f++ ) {
		jaDocument doc;
		if ( !doc.LoadFile( files->GetFile( f ) ) ) {
			continue;
		}
		for ( int i = 0; i < doc.root.block.Num(); i++ ) {
			const jaStatement *st = doc.root.block[i];
			if ( !st->Is( "roadTemplate" ) || !st->hasBlock ) {
				continue;
			}
			roadTemplate_t t;
			t.name = st->Token( 1 );
			for ( int j = 0; j < st->block.Num(); j++ ) {
				const jaStatement *sb = st->block[j];
				if ( sb->NumTokens() || !sb->hasBlock ) {
					continue;
				}
				roadStage_t stage;
				idStr *slots[3] = { &stage.diffuse, &stage.local, &stage.distribution };
				static const char *names[3] = { "diffuse", "local", "distribution" };
				for ( int k = 0; k < 3; k++ ) {
					const jaStatement *img = sb->Find( names[k] );
					if ( img ) {
						*slots[k] = img->GetString( "name" );
						if ( !slots[k]->Icmp( "<none>" ) ) {
							slots[k]->Clear();
						}
					}
				}
				stage.offset.Set( -1, 1 );
				sb->GetVec( "offset", stage.offset.ToFloatPtr(), 2 );
				stage.surfaceType = sb->GetString( "surfaceType" );
				stage.detailTexture = sb->GetString( "detailTexture" );
				stage.tiling = !idStr::Icmp( sb->GetString( "uvType", "following" ), "tiling" );
				stage.texScale.Set( 1, 1 );
				sb->GetVec( "texScale", stage.texScale.ToFloatPtr(), 2 );
				stage.texRotation = sb->GetFloat( "texRotation", 0.0f );
				stage.blend = sb->GetString( "blend" );
				t.stages.Append( stage );
			}
			roadTemplates.Append( t );
		}
	}
	fileSystem->FreeFileList( files );
}

namespace {

struct jaControlPoint {
	idVec3		pos;
	idVec3		fwd, left, up;
	float		width;
	float		in, out;
};

struct jaRoadSegment {
	idVec3			b[4];
	idVec3			up[4];

	static idVec3 Normalized( const idVec3 &v ) {
		const float len = (float)sqrt( (double)(float)( (double)v.z * v.z + ( (double)v.y * v.y + (double)v.x * v.x ) ) );
		if ( !( len > 1.1920929e-07f ) ) {
			return v;
		}
		const float inv = 1.0f / len;
		return idVec3( v.x * inv, v.y * inv, v.z * inv );
	}
	void Set( const jaControlPoint &p0, const jaControlPoint &p1, float offset ) {
		const idVec3 f0 = Normalized( p0.fwd );
		const idVec3 u0 = Normalized( idVec3( (float)( (double)f0.y * p0.left.z - (double)f0.z * p0.left.y ),
			(float)( (double)f0.z * p0.left.x - (double)f0.x * p0.left.z ),
			(float)( (double)f0.x * p0.left.y - (double)f0.y * p0.left.x ) ) );
		const idVec3 l0 = Normalized( idVec3( (float)( (double)u0.y * f0.z - (double)u0.z * f0.y ),
			(float)( (double)u0.z * f0.x - (double)u0.x * f0.z ),
			(float)( (double)u0.x * f0.y - (double)u0.y * f0.x ) ) );
		up[0] = up[1] = u0;
		up[2] = up[3] = p1.up;
		const float x0 = (float)( (double)p0.width * 0.5 * offset );
		const float x1 = (float)( (double)p1.width * 0.5 * offset );
		for ( int c = 0; c < 3; c++ ) {
			b[0][c] = p0.pos[c] - l0[c] * x0;
			b[1][c] = b[0][c] + f0[c] * p0.out;
			b[3][c] = p1.pos[c] - p1.left[c] * x1;
			b[2][c] = b[3][c] - p1.fwd[c] * p1.in;
		}
	}
	idVec3 Pos( float t ) const {
		const float s = t;
		const float s2 = s * s;
		const float s3 = s2 * s;
		const float w0 = (float)( 3.0 * s2 - s3 - 3.0 * s + 1.0 );
		const float w1 = (float)( 3.0 * s3 - 6.0 * s2 + 3.0 * s );
		const float w2 = (float)( 3.0 * s2 - 3.0 * s3 );
		const float w3 = s3;
		idVec3 r;
		for ( int c = 0; c < 3; c++ ) {
			r[c] = ( ( w0 * b[0][c] + w1 * b[1][c] ) + w2 * b[2][c] ) + w3 * b[3][c];
		}
		return r;
	}
	float Length() const {
		float len = 0.0f;
		idVec3 prev = Pos( 0.0f );
		for ( int i = 1; i <= JA_ROAD_STEPS; i++ ) {
			const idVec3 p = Pos( (float)i * ( 1.0f / JA_ROAD_STEPS ) );
			const idVec3 d = p - prev;
			len += (float)sqrt( (double)(float)( (double)d.y * d.y + (double)d.x * d.x + (double)d.z * d.z ) );
			prev = p;
		}
		return len;
	}
};

}

const jaMegaGen::roadMesh_t *jaMegaGen::RoadMesh( const jaSftNode *node, int stageIndex, const roadTemplate_t *tmpl ) {
	for ( int i = 0; i < roadMeshes.Num(); i++ ) {
		if ( roadMeshes[i]->node == node && roadMeshes[i]->stage == stageIndex ) {
			return roadMeshes[i];
		}
	}
	roadMesh_t *rm = new roadMesh_t;
	rm->node = node;
	rm->stage = stageIndex;
	rm->numSegments = 0;
	roadMeshes.Append( rm );
	if ( !LoadMesh() ) {
		return rm;
	}
	const roadStage_t &stage = tmpl->stages[stageIndex];

	idList<jaControlPoint> cps;
	const jaStatement *list = node->extra ? node->extra->Find( "controlPoints" ) : NULL;
	for ( int i = 0; list && i < list->block.Num(); i++ ) {
		const jaStatement *c = list->block[i];
		if ( !c->Is( "sdControlPoint" ) ) {
			continue;
		}
		float v[15];
		int got = 0;
		for ( int ti = 1; ti < c->NumTokens() && got < 15; ti++ ) {
			const idToken &tk = c->tokens[ti];
			if ( tk.type == TT_PUNCTUATION ) {
				continue;
			}
			v[got++] = tk[0] == '-' ? -JA_TokenFloat( tk.c_str() + 1 ) : JA_TokenFloat( tk.c_str() );
		}
		if ( got < 15 ) {
			continue;
		}
		jaControlPoint cp;
		cp.pos.Set( v[0], v[1], v[2] );
		cp.fwd.Set( v[3], v[4], v[5] );
		cp.left.Set( v[6], v[7], v[8] );
		cp.up.Set( v[9], v[10], v[11] );
		JA_ControlPointAxes( cp.fwd, cp.left, cp.up );
		cp.width = v[12];
		cp.in = v[13];
		cp.out = v[14];
		cps.Append( cp );
	}
	if ( cps.Num() < 2 ) {
		return rm;
	}
	float widthSum = 0.0f;
	for ( int i = 0; i < cps.Num(); i++ ) {
		widthSum += cps[i].width;
	}
	const float avgWidth = widthSum / cps.Num();
	idList<jaRoadSegment> segs;
	idList<float> lengths;
	float total = 0.0f;
	for ( int i = 0; i + 1 < cps.Num(); i++ ) {
		jaRoadSegment sg;
		sg.Set( cps[i], cps[i + 1], 0.0f );
		segs.Append( sg );
		lengths.Append( sg.Length() );
		total += lengths[i];
	}
	int texW = -1, texH = -1;
	GLuint tex = gl.Texture( stage.diffuse );
	if ( tex ) {
		texW = gl.TextureWidth( tex );
		qglGetTexLevelParameteriv( GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &texH );
	}
	const float aspect = avgWidth / (float)texW;
	int repeats = (int)(float)floor( (float)( (double)total / ( aspect * (float)texH ) + 0.5 ) );
	if ( repeats < 1 ) {
		repeats = 1;
	}

	if ( !terrainTrace.IsBuilt() ) {
		if ( traceMesh.LoadLWO( tree.model ) ) {
			traceMesh.EngineOrder();
			terrainTrace.Build( traceMesh );
		}
	}
	const int rowVerts = 4;
	rm->numSegments = segs.Num();
	rm->verts.SetNum( segs.Num() * ( JA_ROAD_STEPS + 1 ) * rowVerts );
	float vstart = 0.0f;
	for ( int sgi = 0; sgi < segs.Num(); sgi++ ) {
		const jaRoadSegment &sg = segs[sgi];
		const float span = (float)repeats * ( lengths[sgi] / total );
		float frac = 0.0f;
		roadVert_t *rv = &rm->verts[ sgi * ( JA_ROAD_STEPS + 1 ) * rowVerts ];
		for ( int r = 0; r <= JA_ROAD_STEPS; r++ ) {
			const float t = (float)( r * 0.03125 );
			if ( r > 0 ) {
				const idVec3 d = sg.Pos( (float)( ( r + 1 ) * 0.03125 ) ) - sg.Pos( t );
				const float dist = (float)sqrt( (double)(float)( (double)d.y * d.y + (double)d.x * d.x + (double)d.z * d.z ) );
				frac = (float)( (double)dist / lengths[sgi] + frac );
			}
			const float v = (float)( (double)frac * span + vstart );
			for ( int k = 0; k < rowVerts; k++ ) {
				const float o = (float)( ( (double)stage.offset.y - stage.offset.x ) / ( rowVerts - 1 ) * k + stage.offset.x );
				jaRoadSegment column;
				column.Set( cps[sgi], cps[sgi + 1], o );
				const idVec3 p = column.Pos( t );
				idVec3 start, end;
				JA_RoadRay( p, JA_RoadUp( column.up, t ), start, end );
				jaTraceVert hit;
				terrainTrace.Trace( start, end, hit );
				roadVert_t &vert = rv[ r * rowVerts + k ];
				memset( &vert, 0, sizeof( vert ) );
				vert.xyz = JA_RoadMegaXY( terrainTrace, hit.st );
				vert.normal = hit.normal;
				vert.tangent.Set( hit.tangent[0], hit.tangent[1], hit.tangent[2], hit.tangent[3] );
				vert.megaST = hit.st;
				static const float across[4] = { 0.0f, 1.0f / 3.0f, 2.0f / 3.0f, 1.0f };
				vert.st.Set( across[k], v );
			}
		}
		vstart += span;
	}
	for ( int r = 0; r < JA_ROAD_STEPS; r++ ) {
		for ( int c = 0; c + 1 < rowVerts; c++ ) {
			const int v00 = r * rowVerts + c, v01 = v00 + 1, v10 = v00 + rowVerts, v11 = v10 + 1;
			rm->indexes.Append( v10 );
			rm->indexes.Append( v01 );
			rm->indexes.Append( v00 );
			rm->indexes.Append( v11 );
			rm->indexes.Append( v01 );
			rm->indexes.Append( v10 );
		}
	}
	if ( !stage.tiling ) {
		const int n = ( JA_ROAD_STEPS + 1 ) * rowVerts;
		idList<jaTraceVert> tv;
		tv.SetNum( n );
		for ( int sgi = 0; sgi < rm->numSegments; sgi++ ) {
			roadVert_t *rv = &rm->verts[ sgi * n ];
			memset( tv.Ptr(), 0, tv.Num() * sizeof( jaTraceVert ) );
			for ( int i = 0; i < n; i++ ) {
				tv[i].xyz = rv[i].xyz;
				tv[i].st = rv[i].st;
			}
			JA_DeriveTangents( tv.Ptr(), n, rm->indexes.Ptr(), rm->indexes.Num() );
			for ( int i = 0; i < n; i++ ) {
				rv[i].normal = tv[i].normal;
				rv[i].tangent.Set( tv[i].tangent[0], tv[i].tangent[1], tv[i].tangent[2], tv[i].tangent[3] );
			}
		}
	}
	if ( debugArea >= 0 ) {
		fileSystem->WriteFile( va( "jadebug/road_%s_%d.bin", node->name.c_str(), stageIndex ), rm->verts.Ptr(), rm->verts.Num() * sizeof( roadVert_t ) );
	}
	return rm;
}

void jaMegaGen::RenderRoadStage( const roadMesh_t *rm, const roadStage_t &stage, pass_t pass ) {
	if ( !rm->numSegments ) {
		return;
	}
	const GLuint image = gl.Texture( pass == PASS_DIFFUSE ? stage.diffuse : stage.local );
	const GLuint distTex = gl.Texture( stage.distribution );
	if ( !image ) {
		return;
	}
	if ( !roadTargets[0] ) {
		roadTargets[0] = gl.NewTarget( JA_ROAD_TARGET );
		roadTargets[1] = gl.NewTarget( JA_ROAD_TARGET );
	}
	const GLuint distTarget = roadTargets[1], layerTarget = roadTargets[0];
	jaTexCoordRect full[2] = { { 0, 0, 1, 1 }, { 0, 0, 1, 1 } };

	gl.BindTarget( distTarget, JA_ROAD_TARGET );
	progs.Bind( progGenerate );
	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	qglBlendFunc( GL_ONE, GL_ZERO );
	const float gvp0[4] = { 0, 1, 0, 0 };
	const float gfp0[4] = { 1, 1, 1, 0 };
	const float gfp1[4] = { 0, 1, 1, 0 };
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 0, gvp0 );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, gfp0 );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 1, gfp1 );
	gl.BindTexture( 0, distTex );
	gl.DrawQuad( full, 1 );

	gl.ClearTarget( layerTarget, 0.5f, 0, 0, 1 );
	gl.BindTarget( layerTarget, JA_ROAD_TARGET );
	BindLayerProgram( pass, stage.surfaceType, 0.5f, DetailTextureIndex( stage.detailTexture ) );
	const float tvp0[4] = { 1, 1, 0, 0 };
	const float tvp1[4] = { 0, 1, 0, 0 };
	const float tfp0[4] = { pass == PASS_LOCAL ? -1.0f : 1.0f, 1, 1, 0 };
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 0, tvp0 );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 1, tvp1 );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, tfp0 );
	qglColor4f( 1, 1, 1, 1 );
	gl.BindTexture( 0, distTarget );
	gl.BindTexture( 1, image );
	gl.DrawQuad( full, 2 );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );

	const GLuint src = rt[ AccSlot( pass ) ], dst = rt[SLOT_SPARE];
	CopyTarget( src, dst );
	const idBounds &b = mesh.bounds;
	const idVec3 bsize = b[1] - b[0];
	const float x0 = b[0].x + areaUV.s0 * bsize.x, x1 = b[0].x + areaUV.s1 * bsize.x;
	const float y0 = b[0].y + areaUV.t0 * bsize.y, y1 = b[0].y + areaUV.t1 * bsize.y;
	qglMatrixMode( GL_PROJECTION );
	qglLoadIdentity();
	qglOrtho( x0, x1, y0, y1, -1, 1 );
	qglMatrixMode( GL_MODELVIEW );
	qglLoadIdentity();
	JA_DisableUpperUnits();
	gl.BindTexture( 0, layerTarget );
	qglColor4f( 1, 1, 1, 1 );
	const bool tiling = stage.tiling && progRoadTiling;
	if ( tiling ) {
		gl.BindTexture( 1, src );
		gl.BindTexture( 2, distTarget );
		progs.Bind( progRoadTiling );
		qglEnable( GL_VERTEX_PROGRAM_ARB );
		qglEnable( GL_FRAGMENT_PROGRAM_ARB );
		const float rot = DEG2RAD( stage.texRotation );
		const float vp0[4] = { stage.texScale.x, stage.texScale.y, 0, 0 };
		const float vp1[4] = { idMath::Sin( rot ), idMath::Cos( rot ), idMath::Sin( rot ), idMath::Cos( rot ) };
		const float vp2[4] = { -x0, -y0, 0, 0 };
		const float vp3[4] = { 1.0f / ( x1 - x0 ), 1.0f / ( y1 - y0 ), 0, 0 };
		const float fp0[4] = { pass == PASS_LOCAL ? -1.0f : 1.0f, 0, 0, 0 };
		qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 0, vp0 );
		qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 1, vp1 );
		qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 2, vp2 );
		qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 3, vp3 );
		qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, fp0 );
		if ( pass == PASS_LOCAL ) {
			qglBlendFunc( GL_ONE, GL_ZERO );
		} else {
			qglBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
		}
	} else if ( pass == PASS_LOCAL ) {
		gl.BindTexture( 1, src );
		progs.Bind( progRoadFollowing );
		qglEnable( GL_VERTEX_PROGRAM_ARB );
		qglEnable( GL_FRAGMENT_PROGRAM_ARB );
		const float vp0[4] = { -x0, -y0, 0, 0 };
		const float vp1[4] = { 1.0f / ( x1 - x0 ), 1.0f / ( y1 - y0 ), 0, 0 };
		qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 0, vp0 );
		qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 1, vp1 );
		qglBlendFunc( GL_ONE, GL_ZERO );
	} else {
		const jaBlendDecl *blend = stage.blend.Length() ? progs.FindBlend( stage.blend ) : NULL;
		if ( blend && blend->hasBlendFunc ) {
			qglBlendFunc( blend->blendSrc, blend->blendDst );
		} else {
			qglBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
		}
	}
	qglBindBufferARB( GL_ARRAY_BUFFER_ARB, 0 );
	qglBindBufferARB( GL_ELEMENT_ARRAY_BUFFER_ARB, 0 );
	qglEnableClientState( GL_VERTEX_ARRAY );
	qglClientActiveTextureARB( GL_TEXTURE0_ARB );
	qglEnableClientState( GL_TEXTURE_COORD_ARRAY );
	if ( tiling ) {
		qglEnableVertexAttribArrayARB( 9 );
	} else if ( pass == PASS_LOCAL ) {
		qglEnableVertexAttribArrayARB( 9 );
		qglEnableVertexAttribArrayARB( 10 );
	}
	const int segVerts = ( JA_ROAD_STEPS + 1 ) * 4;
	idList<roadVert_t> tilingVerts;
	if ( tiling ) {
		tilingVerts = rm->verts;
		for ( int i = 0; i < tilingVerts.Num(); i++ ) {
			roadVert_t &v = tilingVerts[i];
			v.st = v.megaST;
		}
	}
	for ( int sgi = 0; sgi < rm->numSegments; sgi++ ) {
		const roadVert_t *rv = tiling ? &tilingVerts[ sgi * segVerts ] : &rm->verts[ sgi * segVerts ];
		qglVertexPointer( 3, GL_FLOAT, sizeof( roadVert_t ), rv->xyz.ToFloatPtr() );
		qglTexCoordPointer( 2, GL_FLOAT, sizeof( roadVert_t ), rv->st.ToFloatPtr() );
		if ( tiling ) {
			qglVertexAttribPointerARB( 9, 2, GL_FLOAT, true, sizeof( roadVert_t ), rm->verts[ sgi * segVerts ].st.ToFloatPtr() );
		} else if ( pass == PASS_LOCAL ) {
			qglVertexAttribPointerARB( 9, 4, GL_FLOAT, false, sizeof( roadVert_t ), rv->tangent.ToFloatPtr() );
			qglVertexAttribPointerARB( 10, 3, GL_FLOAT, false, sizeof( roadVert_t ), rv->normal.ToFloatPtr() );
		}
		qglDrawElements( GL_TRIANGLES, rm->indexes.Num(), GL_UNSIGNED_INT, rm->indexes.Ptr() );
	}
	if ( tiling ) {
		qglDisableVertexAttribArrayARB( 9 );
		qglDisable( GL_VERTEX_PROGRAM_ARB );
		qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	} else if ( pass == PASS_LOCAL ) {
		qglDisableVertexAttribArrayARB( 9 );
		qglDisableVertexAttribArrayARB( 10 );
		qglDisable( GL_VERTEX_PROGRAM_ARB );
		qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	}
	qglDisableClientState( GL_TEXTURE_COORD_ARRAY );
	qglDisableClientState( GL_VERTEX_ARRAY );
	qglBlendFunc( GL_ONE, GL_ZERO );
	SwapSlots( AccSlot( pass ), SLOT_SPARE );
	DebugDump( rt[ AccSlot( pass ) ], va( "road%d", (int)pass ) );
}

void jaMegaGen::RenderRoadNode( const jaSftNode *node ) {
	LoadRoadTemplates();
	const char *name = node->extra ? node->extra->GetString( "template" ) : "";
	const roadTemplate_t *tmpl = NULL;
	for ( int i = 0; i < roadTemplates.Num(); i++ ) {
		if ( !roadTemplates[i].name.Icmp( name ) ) {
			tmpl = &roadTemplates[i];
			break;
		}
	}
	if ( !tmpl || !progRoadFollowing ) {
		Unsupported( va( "road template %s", name ), node->name );
		return;
	}
	for ( int i = 0; i < tmpl->stages.Num(); i++ ) {
		const roadMesh_t *rm = RoadMesh( node, i, tmpl );
		RenderRoadStage( rm, tmpl->stages[i], PASS_DIFFUSE );
		if ( maskMode == MASK_NONE ) {
			RenderRoadStage( rm, tmpl->stages[i], PASS_LOCAL );
		}
	}
}

void jaMegaGen::LoadStampMaterials() {
	if ( stampMaterialsLoaded ) {
		return;
	}
	stampMaterialsLoaded = true;
	idFileList *files = fileSystem->ListFilesTree( "megagen/stamps", ".stamp", true );
	for ( int f = 0; f < files->GetNumFiles(); f++ ) {
		jaDocument doc;
		if ( !doc.LoadFile( files->GetFile( f ) ) ) {
			continue;
		}
		for ( int i = 0; i < doc.root.block.Num(); i++ ) {
			const jaStatement *st = doc.root.block[i];
			if ( !st->Is( "stampMaterial" ) || !st->hasBlock ) {
				continue;
			}
			stampMaterial_t m;
			m.name = st->Token( 1 );
			m.surfaceType = st->GetString( "surfaceType" );
			m.surfaceTypeThreshold = st->GetFloat( "surfaceTypeThreshold", 0.5f );
			m.detailTexture = st->GetString( "detailTexture" );
			idStr *slots[3] = { &m.diffuse, &m.local, &m.cover };
			static const char *names[3] = { "diffuse", "local", "cover" };
			for ( int k = 0; k < 3; k++ ) {
				const jaStatement *img = st->Find( names[k] );
				if ( img ) {
					*slots[k] = img->GetString( "name" );
					if ( !slots[k]->Icmp( "<none>" ) ) {
						slots[k]->Clear();
					}
				}
			}
			stampMaterials.Append( m );
		}
	}
	fileSystem->FreeFileList( files );
}

const jaMegaGen::stampFile_t *jaMegaGen::StampFile( const char *name ) {
	for ( int i = 0; i < stampFiles.Num(); i++ ) {
		if ( !stampFiles[i]->name.Icmp( name ) ) {
			return stampFiles[i];
		}
	}
	LoadStampMaterials();
	stampFile_t *sf = new stampFile_t;
	sf->name = name;
	stampFiles.Append( sf );
	jaDocument doc;
	if ( !doc.LoadFile( name ) ) {
		JA_Warning( "ja: megaGen: couldn't load stamp file %s", name );
		return sf;
	}
	for ( int i = 0; i < doc.root.block.Num(); i++ ) {
		const jaStatement *file = doc.root.block[i];
		if ( !file->Is( "megaStampFile" ) ) {
			continue;
		}
		for ( int j = 0; j < file->block.Num(); j++ ) {
			const jaStatement *ms = file->block[j];
			if ( !ms->Is( "sdMegaStamp" ) ) {
				continue;
			}
			stamp_t st;
			st.origin.Zero();
			ms->GetVec( "origin", st.origin.ToFloatPtr(), 2 );
			st.angle = ms->GetFloat( "angle", 0.0f );
			st.scale = ms->GetFloat( "scale", 1.0f );
			st.flags = ms->GetInt( "flags", 0 );
			st.material = NULL;
			const char *mat = ms->GetString( "material" );
			for ( int m = 0; m < stampMaterials.Num(); m++ ) {
				if ( !stampMaterials[m].name.Icmp( mat ) ) {
					st.material = &stampMaterials[m];
					break;
				}
			}
			if ( !st.material ) {
				Unsupported( va( "stamp material %s", mat ), name );
				continue;
			}
			sf->stamps.Append( st );
		}
	}
	return sf;
}

bool jaMegaGen::DrawStamp( const stamp_t &st, bool diffuse, GLuint src, GLuint dst, GLuint origAcc ) {
	const stampMaterial_t *mat = st.material;
	if ( diffuse ? ( ( st.flags & 1 ) || !mat->diffuse.Length() ) : ( ( st.flags & 2 ) || !mat->local.Length() ) ) {
		return false;
	}
	const bool surfaceTypeMask = diffuse && maskMode == MASK_SURFACETYPE;
	const bool detailMask = diffuse && maskMode == MASK_DETAIL;
	if ( detailMask && DetailTextureIndex( mat->detailTexture, false ) < 0 ) {
		return false;
	}
	const GLuint diffuseTex = gl.Texture( mat->diffuse );
	const int texWidth = diffuseTex ? gl.TextureWidth( diffuseTex ) : 64;
	const int areaSize = gl.areaSize;
	float k = (float)areaTexels / (float)texWidth;
	if ( st.scale != 0.0f ) {
		k /= st.scale;
	}
	const float cx = ( st.origin.x - areaUV.s0 ) / ( areaUV.s1 - areaUV.s0 );
	const float cy = ( st.origin.y - areaUV.t0 ) / ( areaUV.t1 - areaUV.t0 );
	const float a = st.angle * 0.0174532924f;
	const float sa = (float)sin( (double)a ), ca = (float)cos( (double)a );
	float m[8];
	m[0] = ca * k;
	m[1] = sa * k;
	m[2] = 0.0f;
	m[3] = (float)( 0.5 - ( (double)cx * m[0] + (double)cy * m[1] ) );
	m[4] = -m[1];
	m[5] = m[0];
	m[6] = 0.0f;
	m[7] = (float)( 0.5 - ( (double)cx * m[4] + (double)cy * m[5] ) );
	const float det = m[0] * m[5] - m[1] * m[4];
	if ( det == 0.0f ) {
		return false;
	}
	float mins[2] = { idMath::INFINITY, idMath::INFINITY }, maxs[2] = { -idMath::INFINITY, -idMath::INFINITY };
	for ( int i = 0; i < 2; i++ ) {
		for ( int j = 0; j < 2; j++ ) {
			const float u = i - m[3], v = j - m[7];
			const float p[2] = { ( m[5] * u - m[1] * v ) / det * areaSize, ( -m[4] * u + m[0] * v ) / det * areaSize };
			for ( int c = 0; c < 2; c++ ) {
				mins[c] = Min( mins[c], p[c] );
				maxs[c] = Max( maxs[c], p[c] );
			}
		}
	}
	if ( (int)maxs[0] < 0 || (int)maxs[1] < 0 || (int)mins[0] > areaSize || (int)mins[1] > areaSize ) {
		return false;
	}
	float f0[4] = { 1, 0, 0, 0 }, f1[4] = { 0, 1, 0, 0 };
	if ( !( st.flags & 4 ) ) {
		const float len = (float)sqrt( (double)(float)( (double)m[0] * m[0] + (double)m[1] * m[1] ) );
		idMat4 inv( m[0], m[4], 0, 0,  m[1], m[5], 0, 0,  m[2], m[6], 1, 0,  m[3], m[7], 0, 1 );
		inv.InverseSelf();
		f0[0] = inv[0][0] * len;
		f0[1] = inv[1][0] * len;
		f1[0] = inv[0][1] * len;
		f1[1] = inv[1][1] * len;
	}
	const float f2[4] = { ( st.flags & 4 ) ? -1.0f : 1.0f, 0, 0, 0 };
	float f3[4] = { 0, 0, 0, 0 };
	if ( surfaceTypeMask ) {
		f3[0] = mat->surfaceTypeThreshold;
		f3[1] = SurfaceTypeIndex( mat->surfaceType ) / 255.0f;
	} else if ( detailMask ) {
		f3[0] = DetailTextureIndex( mat->detailTexture ) == maskIndex ? 1.0f : 0.0f;
	}
	const GLuint stampTex = ( ( st.flags & 4 ) || surfaceTypeMask || detailMask ) ? origAcc : ( diffuse ? diffuseTex : gl.Texture( mat->local ) );
	const GLuint coverTex = gl.Texture( mat->cover, jaMegaGenGL::WRAP_BORDER );

	gl.BindTarget( dst );
	progs.Bind( surfaceTypeMask ? progStampSurfaceType : detailMask ? progStampDetail : diffuse ? progStamp : progStampNormals );
	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
	qglBlendFunc( GL_ONE, GL_ZERO );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 0, &m[0] );
	qglProgramLocalParameter4fvARB( GL_VERTEX_PROGRAM_ARB, 1, &m[4] );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 0, f0 );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 1, f1 );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 2, f2 );
	qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 3, f3 );
	gl.BindTexture( 0, src );
	gl.BindTexture( 1, coverTex );
	gl.BindTexture( diffuse ? 2 : 3, stampTex );
	qglColor4f( 1, 1, 1, 1 );
	jaTexCoordRect full = { 0, 0, 1, 1 };
	gl.DrawQuad( &full, 1 );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	return true;
}

void jaMegaGen::NewStampTargets() {
	for ( int i = 2; i >= 0; i-- ) {
		stampTargets[i] = gl.NewTarget();
		qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR );
		qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
		qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
		GenerateMipmaps( stampTargets[i] );
	}
}

void jaMegaGen::GenerateMipmaps( GLuint tex ) {
	if ( glGenerateMipmapProc ) {
		etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
		qglActiveTextureARB( GL_TEXTURE0_ARB );
		qglBindTexture( GL_TEXTURE_2D, tex );
		glGenerateMipmapProc( GL_TEXTURE_2D );
	}
}

void jaMegaGen::RenderStampNode( const jaSftNode *node ) {
	const char *fileName = node->extra ? node->extra->GetString( "stampFile" ) : "";
	if ( !fileName[0] || !idStr::Icmp( fileName, "unnamed.megastamp" ) ) {
		return;
	}
	if ( !progStamp || !progStampNormals ) {
		Unsupported( "stamp node without stamp render programs", node->name );
		return;
	}
	const stampFile_t *sf = StampFile( fileName );
	GLuint *list = stampTargets;
	int scratch = 0, d = 1, n = 2;
	for ( int i = 0; i < 3; i++ ) {
		GenerateMipmaps( list[i] );
	}
	const GLuint origD = rt[ AccSlot( PASS_DIFFUSE ) ], origN = rt[ AccSlot( PASS_LOCAL ) ];
	CopyTarget( origD, list[d] );
	if ( maskMode == MASK_NONE || maskMode == MASK_COLOR ) {
		CopyTarget( origN, list[n] );
	}
	for ( int i = 0; i < sf->stamps.Num(); i++ ) {
		if ( DrawStamp( sf->stamps[i], true, list[d], list[scratch], origD ) ) {
			int t = d;
			d = scratch;
			scratch = t;
		}
		if ( ( maskMode == MASK_NONE || maskMode == MASK_COLOR ) && DrawStamp( sf->stamps[i], false, list[n], list[scratch], origN ) ) {
			int t = n;
			n = scratch;
			scratch = t;
		}
	}
	if ( d != 0 ) {
		int *z = scratch == 0 ? &scratch : &n;
		GLuint t = list[*z];
		list[*z] = list[d];
		list[d] = t;
		*z = d;
		d = 0;
	}
	if ( n != 1 ) {
		GLuint t = list[scratch];
		list[scratch] = list[n];
		list[n] = t;
		int ti = n;
		n = scratch;
		scratch = ti;
	}
	GenerateMipmaps( list[d] );
	GenerateMipmaps( list[n] );
	CopyTarget( list[d], rt[SLOT_SPARE] );
	SwapSlots( AccSlot( PASS_DIFFUSE ), SLOT_SPARE );
	if ( maskMode == MASK_NONE || maskMode == MASK_COLOR ) {
		CopyTarget( list[n], rt[SLOT_SPARE] );
		SwapSlots( AccSlot( PASS_LOCAL ), SLOT_SPARE );
	}
	DebugDump( rt[ AccSlot( PASS_DIFFUSE ) ], va( "stamps0_%s", node->name.c_str() ) );
	DebugDump( rt[ AccSlot( PASS_LOCAL ) ], va( "stamps1_%s", node->name.c_str() ) );
}

void jaMegaGen::RenderNode( const jaSftNode *node, pass_t pass ) {
	if ( !node->visible && !renderHidden && !( pass == PASS_HEIGHT && heightHidden ) ) {
		return;
	}
	if ( node->renderer.Length() ) {
		if ( !node->renderer.Icmp( "sdImageRenderer" ) || !node->renderer.Icmp( "sdWindingProjector" ) ) {
			if ( pass == PASS_HEIGHT ) {
				RenderLayer( node, PASS_HEIGHT );
			} else if ( maskMode == MASK_DETAIL && node->layer.detailTextureType < 0 ) {
			} else {
				RenderLayer( node, PASS_DIFFUSE );
				if ( maskMode == MASK_NONE ) {
					RenderLayer( node, PASS_LOCAL );
				}
			}
		} else if ( !node->renderer.Icmp( "sdRoad" ) ) {
			if ( pass == PASS_DIFFUSE ) {
				RenderRoadNode( node );
			}
		} else if ( !node->renderer.Icmp( "sdStampNode" ) ) {
			if ( pass == PASS_DIFFUSE ) {
				RenderStampNode( node );
			}
		} else if ( pass != PASS_HEIGHT ) {
			Unsupported( node->renderer, node->name );
		}
	}
	for ( int i = 0; i < node->children.Num(); i++ ) {
		RenderNode( node->children[i], pass );
	}
}

void jaMegaGen::RenderArea( const jaTexCoordRect &uv, byte *diffuseOut, byte *localOut ) {
	areaUV = uv;
	layerUV = uv;
	memcpy( rt, physical, sizeof( rt ) );
	if ( guiScissor[0] > 0 ) {
		qglScissor( 0, 0, guiScissor[0], guiScissor[1] );
	} else {
		qglScissor( 0, 0, gl.areaSize, gl.areaSize );
	}
	gl.ClearTarget( rt[ AccSlot( PASS_HEIGHT ) ], 0, 0, 0, 1 );
	RenderNode( tree.root, PASS_HEIGHT );
	gl.ClearTarget( rt[ AccSlot( PASS_DIFFUSE ) ], 1, 0.5f, 0, 1 );
	gl.ClearTarget( rt[ AccSlot( PASS_LOCAL ) ], 0.5f, 0.5f, 1, 1 );
	RenderNode( tree.root, PASS_DIFFUSE );
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
	qglPixelStorei( GL_PACK_ALIGNMENT, 1 );
	qglActiveTextureARB( GL_TEXTURE0_ARB );
	qglBindTexture( GL_TEXTURE_2D, rt[ AccSlot( PASS_DIFFUSE ) ] );
	qglGetTexImage( GL_TEXTURE_2D, 0, GL_BGR, GL_UNSIGNED_BYTE, diffuseOut );
	qglBindTexture( GL_TEXTURE_2D, rt[ AccSlot( PASS_LOCAL ) ] );
	qglGetTexImage( GL_TEXTURE_2D, 0, GL_BGR, GL_UNSIGNED_BYTE, localOut );
}

static const int JA_MG_MASK_SIZE = 1024;

static bool JA_WriteTGA32( const char *path, const byte *bgra, int w, int h ) {
	idFile *f = fileSystem->OpenFileWrite( path );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", path );
		return false;
	}
	byte header[18];
	memset( header, 0, sizeof( header ) );
	header[2] = 2;
	header[12] = w & 255;
	header[13] = w >> 8;
	header[14] = h & 255;
	header[15] = h >> 8;
	header[16] = 32;
	header[17] = 0x20;
	f->Write( header, 18 );
	f->Write( bgra, w * h * 4 );
	fileSystem->CloseFile( f );
	return true;
}

void jaMegaGen::GatherMaskTypes( const jaSftNode *node ) {
	if ( !node->visible && !renderHidden ) {
		return;
	}
	idStrList types, details;
	if ( !node->renderer.Icmp( "sdImageRenderer" ) || !node->renderer.Icmp( "sdWindingProjector" ) ) {
		types.Append( node->layer.surfaceType );
		if ( node->layer.detailTextureType >= 4 ) {
			JA_Warning( "ja: megaGen: detailTextureType >= 4 on node %s", node->name.c_str() );
		}
	} else if ( !node->renderer.Icmp( "sdRoad" ) ) {
		LoadRoadTemplates();
		const char *name = node->extra ? node->extra->GetString( "template" ) : "";
		for ( int i = 0; i < roadTemplates.Num(); i++ ) {
			if ( !roadTemplates[i].name.Icmp( name ) ) {
				for ( int j = 0; j < roadTemplates[i].stages.Num(); j++ ) {
					types.Append( roadTemplates[i].stages[j].surfaceType );
					details.Append( roadTemplates[i].stages[j].detailTexture );
				}
				break;
			}
		}
	} else if ( !node->renderer.Icmp( "sdStampNode" ) ) {
		const char *fileName = node->extra ? node->extra->GetString( "stampFile" ) : "";
		if ( fileName[0] ) {
			const stampFile_t *sf = StampFile( fileName );
			for ( int i = 0; i < sf->stamps.Num(); i++ ) {
				types.Append( sf->stamps[i].material->surfaceType );
				details.Append( sf->stamps[i].material->detailTexture );
			}
		}
	}
	for ( int i = 0; i < types.Num(); i++ ) {
		if ( types[i].Length() && SurfaceTypeIndex( types[i] ) < 0 ) {
			surfaceTypes.Append( types[i] );
		}
	}
	for ( int i = 0; i < details.Num(); i++ ) {
		if ( details[i].Length() && DetailTextureIndex( details[i] ) < 0 ) {
			if ( detailTextures.Num() == 4 ) {
				JA_Warning( "ja: megaGen: More than 4 detail textures found, some will be changed to detail texture 0." );
			}
			detailTextures.Append( details[i] );
		}
	}
	for ( int i = 0; i < node->children.Num(); i++ ) {
		GatherMaskTypes( node->children[i] );
	}
}

int jaMegaGen::SurfaceTypeIndex( const char *name ) const {
	if ( !name || !name[0] ) {
		return -1;
	}
	for ( int i = 0; i < surfaceTypes.Num(); i++ ) {
		if ( !surfaceTypes[i].Icmp( name ) ) {
			return i;
		}
	}
	return -1;
}

int jaMegaGen::DetailTextureIndex( const char *name, bool remap ) const {
	if ( !name || !name[0] ) {
		return -1;
	}
	idStr n = name;
	n.BackSlashesToSlashes();
	for ( int i = 0; i < detailTextures.Num(); i++ ) {
		idStr d = detailTextures[i];
		d.BackSlashesToSlashes();
		if ( !d.Icmp( n ) ) {
			return i < 4 ? i : remap ? 0 : -1;
		}
	}
	return -1;
}

void jaMegaGen::BindLayerProgram( pass_t pass, const char *surfaceType, float threshold, int detailType ) {
	if ( pass == PASS_DIFFUSE && maskMode == MASK_SURFACETYPE ) {
		progs.Bind( progSurfaceTypeToAlpha );
		const float fp1[4] = { threshold, SurfaceTypeIndex( surfaceType ) / 255.0f, 0, 0 };
		qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 1, fp1 );
	} else if ( pass == PASS_DIFFUSE && maskMode == MASK_DETAIL ) {
		progs.Bind( progDetailToAlpha );
		const float fp1[4] = { detailType == maskIndex ? 1.0f : 0.0f, 0, 0, 0 };
		qglProgramLocalParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, 1, fp1 );
	} else {
		progs.Bind( progToAlpha );
	}
}

void jaMegaGen::RenderMaskPass( const jaTexCoordRect &uv, maskMode_t mode, int index, bool heights, byte *out, GLenum format ) {
	areaUV = uv;
	layerUV = uv;
	maskMode = mode;
	maskIndex = index;
	if ( heights ) {
		gl.ClearTarget( rt[ AccSlot( PASS_HEIGHT ) ], 0, 0, 0, 1 );
		RenderNode( tree.root, PASS_HEIGHT );
	}
	if ( mode == MASK_DETAIL ) {
		gl.ClearTarget( rt[ AccSlot( PASS_DIFFUSE ) ], 0, 0, 0, 1 );
	} else {
		gl.ClearTarget( rt[ AccSlot( PASS_DIFFUSE ) ], 1, 0.5f, 0, 1 );
	}
	RenderNode( tree.root, PASS_DIFFUSE );
	etqwGL.BindFramebuffer( GL_FRAMEBUFFER, 0 );
	qglPixelStorei( GL_PACK_ALIGNMENT, 1 );
	qglActiveTextureARB( GL_TEXTURE0_ARB );
	qglBindTexture( GL_TEXTURE_2D, rt[ AccSlot( PASS_DIFFUSE ) ] );
	qglGetTexImage( GL_TEXTURE_2D, 0, format, GL_UNSIGNED_BYTE, out );
	maskMode = MASK_NONE;
}

void jaMegaGen::WriteSurfaceTypeMap( const char *map ) {
	JA_Printf( "--- Gathering Surface Types ---\n" );
	surfaceTypes.Clear();
	GatherMaskTypes( tree.root );
	if ( !surfaceTypes.Num() ) {
		JA_Warning( "ja: megaGen: No surface types found." );
		return;
	}
	JA_Printf( "done, %d found:\n", surfaceTypes.Num() );
	for ( int i = 0; i < surfaceTypes.Num(); i++ ) {
		JA_Printf( "  %s\n", surfaceTypes[i].c_str() );
	}
	JA_Printf( "--- Rendering Tree ---\n" );
	const int size = JA_MG_MASK_SIZE;
	idList<byte> colors, types;
	colors.SetNum( size * size * 3 );
	types.SetNum( size * size );
	const jaTexCoordRect uv = { 0, 0, 1, 1 };
	gl.areaSize = size;
	areaTexels = size * ( resolution / JA_MG_AREA );
	for ( int i = 0; i < NUM_SLOTS; i++ ) {
		physical[i] = gl.NewTarget();
	}
	memcpy( rt, physical, sizeof( rt ) );
	NewStampTargets();
	qglScissor( 0, 0, guiScissor[0] > 0 ? guiScissor[0] : size, guiScissor[0] > 0 ? guiScissor[1] : size );
	RenderMaskPass( uv, MASK_COLOR, 0, true, colors.Ptr(), GL_BGR );
	RenderMaskPass( uv, MASK_SURFACETYPE, 0, false, types.Ptr(), GL_RED );

	JA_Printf( "--- Writing Surface Type Mask ---\n" );
	idStr names;
	for ( int i = 0; i < surfaceTypes.Num(); i++ ) {
		names += surfaceTypes[i];
		names.Append( '\0' );
	}
	idStr path = va( "%s.stm", map );
	idFile *f = fileSystem->OpenFileWrite( path );
	if ( !f ) {
		JA_Warning( "ja: megaGen: Failed open output file %s", path.c_str() );
		return;
	}
	const int namesOffset = 8 * 4;
	const int header[8] = { 'I' | ( 'S' << 8 ) | ( 'T' << 16 ) | ( 'M' << 24 ), 2, size, size, surfaceTypes.Num(),
		namesOffset, namesOffset + names.Length(), namesOffset + names.Length() + size * size };
	for ( int i = 0; i < 8; i++ ) {
		f->WriteInt( header[i] );
	}
	f->Write( names.c_str(), names.Length() );
	f->Write( types.Ptr(), types.Num() );
	f->Write( colors.Ptr(), colors.Num() );
	fileSystem->CloseFile( f );
}

void jaMegaGen::WriteDetailMasks( const char *map ) {
	JA_Printf( "--- Gathering Detail Textures ---\n" );
	detailTextures.Clear();
	for ( int i = 0; i < 4; i++ ) {
		if ( tree.detailTextures[i].Length() ) {
			detailTextures.Append( tree.detailTextures[i] );
		}
	}
	GatherMaskTypes( tree.root );
	for ( int i = 0; i < detailTextures.Num(); i++ ) {
		JA_Printf( "  %d: %s\n", i, detailTextures[i].c_str() );
	}
	idStr base = map;
	if ( !base.Icmpn( "maps/", 5 ) ) {
		base = "megatextures/" + base.Right( base.Length() - 5 );
	}

	JA_Printf( "--- Rendering Tree ---\n" );
	const int size = JA_MG_MASK_SIZE;
	idList<byte> masks[4];
	const jaTexCoordRect uv = { 0, 0, 1, 1 };
	gl.areaSize = size;
	areaTexels = size * ( resolution / JA_MG_AREA );
	for ( int i = 0; i < NUM_SLOTS; i++ ) {
		physical[i] = gl.NewTarget();
	}
	memcpy( rt, physical, sizeof( rt ) );
	NewStampTargets();
	JA_Printf( "--- Rendering Heightmap ---\n" );
	qglScissor( 0, 0, guiScissor[0] > 0 ? guiScissor[0] : size, guiScissor[0] > 0 ? guiScissor[1] : size );
	areaUV = uv;
	layerUV = uv;
	gl.ClearTarget( rt[ AccSlot( PASS_HEIGHT ) ], 0, 0, 0, 1 );
	RenderNode( tree.root, PASS_HEIGHT );
	for ( int m = 0; m < 4; m++ ) {
		JA_Printf( "--- Rendering Mask %i ---\n", m );
		masks[m].SetNum( size * size );
		qglScissor( 0, 0, guiScissor[0] > 0 ? guiScissor[0] : size, guiScissor[0] > 0 ? guiScissor[1] : size );
		RenderMaskPass( uv, MASK_DETAIL, m, false, masks[m].Ptr(), GL_RED );
	}
	JA_Printf( "--- Combining Channels ---\n" );
	idList<byte> out;
	out.SetNum( size * size * 4 );
	for ( int i = 0; i < size * size; i++ ) {
		idVec4 v( masks[0][i] / 255.0f, masks[1][i] / 255.0f, masks[2][i] / 255.0f, masks[3][i] / 255.0f );
		const float lenSqr = v * v;
		if ( lenSqr > 0.0f ) {
			v *= 1.0f / idMath::Sqrt( lenSqr );
		}
		byte *p = &out[ i * 4 ];
		p[0] = (byte)( v[2] * 255.0f );
		p[1] = (byte)( v[1] * 255.0f );
		p[2] = (byte)( v[0] * 255.0f );
		p[3] = (byte)( v[3] * 255.0f );
	}
	JA_Printf( "--- Writing Detail Texture Mask ---\n" );
	JA_WriteTGA32( base + "_lit_detailmask.tga", out.Ptr(), size, size );

	JA_Printf( "--- Generating Detail Texture ---\n" );
	jaImage detail[4];
	int w = 0, h = 0;
	for ( int i = 0; i < 4 && i < detailTextures.Num(); i++ ) {
		if ( !JA_LoadImage( detail[i], detailTextures[i], true ) ) {
			JA_Warning( "ja: megaGen: Failed to open detail texture %s", detailTextures[i].c_str() );
			continue;
		}
		if ( !w ) {
			w = detail[i].width;
			h = detail[i].height;
		} else if ( detail[i].width != w || detail[i].height != h ) {
			JA_Warning( "ja: megaGen: detail texture %s is %dx%d, not %dx%d", detailTextures[i].c_str(), detail[i].width, detail[i].height, w, h );
			detail[i] = jaImage();
		}
	}
	if ( !w ) {
		return;
	}
	idList<byte> dt;
	dt.SetNum( w * h * 4 );
	memset( dt.Ptr(), 0, dt.Num() );
	static const int channel[4] = { 2, 1, 0, 3 };
	for ( int i = 0; i < 4; i++ ) {
		if ( detail[i].IsEmpty() ) {
			continue;
		}
		for ( int p = 0; p < w * h; p++ ) {
			dt[ p * 4 + channel[i] ] = detail[i].data[ p * detail[i].channels ];
		}
	}
	JA_WriteTGA32( base + "_lit_detail.tga", dt.Ptr(), w, h );
}

static bool JA_WriteTGA24( const char *path, const byte *bgr, int w, int h ) {
	idFile *f = fileSystem->OpenFileWrite( path );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", path );
		return false;
	}
	byte header[18];
	memset( header, 0, sizeof( header ) );
	header[2] = 2;
	header[12] = w & 255;
	header[13] = w >> 8;
	header[14] = h & 255;
	header[15] = h >> 8;
	header[16] = 24;
	header[17] = 0x20;
	f->Write( header, 18 );
	f->Write( bgr, w * h * 3 );
	fileSystem->CloseFile( f );
	return true;
}

bool jaMegaGen::Run( const char *mapArg, const jaOptions &opts ) {
	idStr map = mapArg;
	map.BackSlashesToSlashes();
	map.StripFileExtension();
	if ( map.Icmpn( "maps/", 5 ) ) {
		map = "maps/" + map;
	}
	renderHidden = opts.Has( "renderHidden" );
	heightHidden = opts.Has( "heightHidden" );
	debugArea = opts.Has( "debugArea" ) ? opts.GetInt( "debugArea", 0, -1 ) : -1;
	onlyArea = opts.Has( "onlyArea" ) ? opts.GetInt( "onlyArea", 0, -1 ) : -1;
	areaIndex = 0;
	meshLoaded = false;
	stampMaterialsLoaded = false;
	roadTemplatesLoaded = false;
	guiScissor[0] = 640;
	guiScissor[1] = 480;
	if ( opts.Has( "guiScissor" ) ) {
		guiScissor[0] = opts.GetInt( "guiScissor", 0, 0 );
		guiScissor[1] = opts.GetInt( "guiScissor", 1, 0 );
	}
	resolution = opts.GetInt( "r", 0, JA_MG_BLOCK );
	areaTexels = JA_MG_AREA;
	if ( resolution < JA_MG_BLOCK || resolution % JA_MG_BLOCK ) {
		resolution = JA_MG_BLOCK;
	}
	const bool stm = opts.Has( "stm" ), dtm = opts.Has( "dtm" ), noTex = opts.Has( "notex" );
	maskMode = MASK_NONE;
	maskIndex = 0;
	if ( stm ) {
		JA_Printf( "generating surface type map\n" );
	}
	if ( dtm ) {
		JA_Printf( "generating detail texture mask\n" );
	}

	if ( opts.Has( "printProgram" ) ) {
		progs.LoadMegaGen();
		const jaRenderProgram *pp = progs.FindProgram( opts.Get( "printProgram" ) );
		if ( pp ) {
			JA_Printf( "%s\n%s\n", pp->vertexText.c_str(), pp->fragmentText.c_str() );
		}
		return true;
	}
	JA_Printf( "--- Loading SurfaceTree ---\n" );
	if ( !tree.Load( map + ".sft" ) ) {
		JA_Warning( "ja: couldn't load surface tree %s.sft", map.c_str() );
		return false;
	}
	if ( !progs.LoadMegaGen() ) {
		JA_Warning( "ja: megaGen render programs not found (renderprogs/tools/megagen)" );
		return false;
	}
	progGenerate = progs.FindProgram( "megagen/generateDistribution" );
	progToAlpha = progs.FindProgram( "megagen/distributionToAlpha" );
	progMerge = progs.FindProgram( "megagen/mergeDistribution" );
	progGeometry = progs.FindProgram( "megagen/geometryBasedDistribution" );
	progStamp = progs.FindProgram( "tools/megaStamp/rasterizeStamp" );
	progRoadFollowing = progs.FindProgram( "megagen/roads/following" );
	progRoadTiling = progs.FindProgram( "megagen/roads/tiling" );
	roadTargets[0] = roadTargets[1] = 0;
	progStampNormals = progs.FindProgram( "tools/megaGen/rasterizeStampAddNormals" );
	progSurfaceTypeToAlpha = progs.FindProgram( "megagen/surfaceTypeMaskToAlpha" );
	progDetailToAlpha = progs.FindProgram( "megagen/detailTextureMaskToAlpha" );
	progStampSurfaceType = progs.FindProgram( "tools/megaGen/rasterizeStampSurfaceType" );
	progStampDetail = progs.FindProgram( "tools/megaGen/rasterizeStampDetailTextureMask" );
	if ( ( stm && ( !progSurfaceTypeToAlpha || !progStampSurfaceType ) ) || ( dtm && ( !progDetailToAlpha || !progStampDetail ) ) ) {
		JA_Warning( "ja: megaGen: surface type / detail mask render programs not found" );
		return false;
	}
	if ( !progGenerate || !progToAlpha || !progMerge ) {
		return false;
	}

	idScopedRenderSync sync;
	RB_SetDefaultGLState();
	if ( !gl.Init() ) {
		return false;
	}
	for ( int i = 0; i < NUM_SLOTS; i++ ) {
		physical[i] = gl.NewTarget();
	}
	glGenerateMipmapProc = (void (APIENTRY *)( GLenum ))GLimp_ExtensionPointer( "glGenerateMipmap" );
	NewStampTargets();

	qglDisable( GL_DEPTH_TEST );
	qglDisable( GL_CULL_FACE );
	qglDisable( GL_STENCIL_TEST );
	qglEnable( GL_BLEND );
	qglEnable( GL_SCISSOR_TEST );
	qglDepthMask( GL_TRUE );
	qglColorMask( 1, 1, 1, 1 );
	qglDisableClientState( GL_VERTEX_ARRAY );
	qglDisableClientState( GL_TEXTURE_COORD_ARRAY );

	const int blocks = noTex ? 0 : resolution / JA_MG_BLOCK;
	JA_Printf( "resolution = %d\nRendering from block ( 0, 0 ) to ( %d, %d )\n", resolution, blocks, blocks );
	idList<byte> diffuseImage, localImage;
	diffuseImage.SetNum( JA_MG_BLOCK * JA_MG_BLOCK * 3 );
	localImage.SetNum( JA_MG_BLOCK * JA_MG_BLOCK * 3 );
	idList<byte> areaDiffuse, areaLocal;
	areaDiffuse.SetNum( JA_MG_AREA * JA_MG_AREA * 3 );
	areaLocal.SetNum( JA_MG_AREA * JA_MG_AREA * 3 );
	for ( int by = 0; by < blocks; by++ ) {
		for ( int bx = 0; bx < blocks; bx++ ) {
			JA_Printf( "--- Rendering block ( %i, %i ) ---\n", by, bx );
			for ( int ay = 0; ay < JA_MG_AREAS; ay++ ) {
				for ( int ax = 0; ax < JA_MG_AREAS; ax++ ) {
					const float scale = 1.0f / ( blocks * JA_MG_AREAS );
					jaTexCoordRect uv;
					uv.s0 = ( bx * JA_MG_AREAS + ax ) * scale;
					uv.t0 = ( by * JA_MG_AREAS + ay ) * scale;
					uv.s1 = ( bx * JA_MG_AREAS + ax + 1 ) * scale;
					uv.t1 = ( by * JA_MG_AREAS + ay + 1 ) * scale;
					debugStep = 0;
					if ( onlyArea < 0 || onlyArea == areaIndex ) {
						RenderArea( uv, areaDiffuse.Ptr(), areaLocal.Ptr() );
					}
					areaIndex++;
					for ( int y = 0; y < JA_MG_AREA; y++ ) {
						size_t o = ( (size_t)( ay * JA_MG_AREA + y ) * JA_MG_BLOCK + ax * JA_MG_AREA ) * 3;
						memcpy( &diffuseImage[o], &areaDiffuse[ y * JA_MG_AREA * 3 ], JA_MG_AREA * 3 );
						memcpy( &localImage[o], &areaLocal[ y * JA_MG_AREA * 3 ], JA_MG_AREA * 3 );
					}
				}
			}
			JA_WriteTGA24( va( "%s_d_%d_%d.tga", map.c_str(), by, bx ), diffuseImage.Ptr(), JA_MG_BLOCK, JA_MG_BLOCK );
			JA_WriteTGA24( va( "%s_local_%d_%d.tga", map.c_str(), by, bx ), localImage.Ptr(), JA_MG_BLOCK, JA_MG_BLOCK );
		}
	}
	if ( stm ) {
		WriteSurfaceTypeMap( map );
	}
	if ( dtm ) {
		WriteDetailMasks( map );
	}

	gl.UnbindTextures();
	progs.FreeGL();
	for ( int i = 0; i < projectedTexCoords.Num(); i++ ) {
		delete[] projectedTexCoords[i];
	}
	projectedTexCoords.Clear();
	projectedNodes.Clear();
	stampFiles.DeleteContents( true );
	roadMeshes.DeleteContents( true );
	windings.DeleteContents( true );
	gl.Shutdown();
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	RB_SetDefaultGLState();
	return true;
}

void JA_MegaGen_f( const idCmdArgs &args ) {
	jaOptions opts;
	opts.Parse( args );
	if ( !opts.positional.Num() ) {
		common->Printf( "usage: jaMegaGen [-r resolution] [-renderHidden] [-heightHidden] [-stm] [-dtm] [-notex] [-guiScissor w h]\n"
			"                 [-debugArea n] [-onlyArea n] [-printProgram name] maps/name\n" );
		return;
	}
	JA_ResetWarnings();
	int start = Sys_Milliseconds();
	JA_Printf( "---- jaMegaGen ----\n" );
	jaMegaGen mg;
	mg.Run( opts.positional[0], opts );
	JA_Printf( "--- jaMegaGen done in %d ms, %d warnings ---\n", Sys_Milliseconds() - start, JA_NumWarnings() );
}
