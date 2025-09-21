#include "sys/platform.h"
#include "renderer/tr_local.h"

idCVar r_etqwLodFade( "r_etqwLodFade", "1", CVAR_RENDERER | CVAR_BOOL, "dissolve entities near their ETQW maxVisDist / minVisDist instead of popping" );
idCVar r_etqwLodFadeMin( "r_etqwLodFadeMin", "0.03", CVAR_RENDERER | CVAR_FLOAT, "shortest fade, as a part of the visible distance (the retail LOD pairs switch over a few units)" );

idCVar r_etqwImposterFade( "r_etqwImposterFade", "0.1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "trees dissolve into their billboards over this part of the switch distance (needs a map restart)" );

idCVar r_etqwImposterDebug( "r_etqwImposterDebug", "0", CVAR_RENDERER | CVAR_BOOL, "draw the imposters red" );

idImage *etqwDitherImage;
idImage *etqwDiffusionImage;

static byte	ditherRank[16][16];
static bool	ditherInitialized;
static byte	stipple[2][257][128];

extern const byte etqwDiffusionMask[256];

static void R_ETQW_InitDither( void ) {
	if ( ditherInitialized ) {
		return;
	}
	for ( int y = 0; y < 16; y++ ) {
		for ( int x = 0; x < 16; x++ ) {
			ditherRank[y][x] = etqwDiffusionMask[y * 16 + x];
		}
	}
	memset( stipple, 0, sizeof( stipple ) );
	for ( int comp = 0; comp < 2; comp++ ) {
		for ( int level = 0; level <= 256; level++ ) {
			for ( int y = 0; y < 32; y++ ) {
				for ( int x = 0; x < 32; x++ ) {
					const int k = ditherRank[y & 15][x & 15];
					const bool draw = comp ? ( k >= 256 - level ) : ( k < level );
					if ( draw ) {
						stipple[comp][level][y * 4 + ( x >> 3 )] |= 0x80 >> ( x & 7 );
					}
				}
			}
		}
	}
	ditherInitialized = true;
}

static void R_ETQW_DitherImage( idImage *image ) {
	R_ETQW_InitDither();
	byte data[16][16][4];
	for ( int y = 0; y < 16; y++ ) {
		for ( int x = 0; x < 16; x++ ) {
			const byte v = ditherRank[y][x];
			data[y][x][0] = data[y][x][1] = data[y][x][2] = data[y][x][3] = v;
		}
	}
	image->GenerateImage( (byte *)data, 16, 16, TF_NEAREST, false, TR_REPEAT, TD_HIGH_QUALITY );
}

const byte etqwDiffusionMask[256] = {
	192,  11, 183, 125,  26, 145,  44, 244,   8, 168, 139,  38, 174,  27, 141,  43,
	115, 211, 150,  68, 194,  88, 177, 131,  61, 222,  87, 238,  74, 224, 100, 235,
	 59,  33,  96, 239,  51, 232,  16, 210, 117,  32, 187,   1, 157, 121,  14, 165,
	248, 128, 217,   2, 163, 105, 154,  81, 247, 149,  97, 205,  52, 182, 209,  84,
	 20, 172,  80, 140, 202,  41, 185,  55,  24, 197,  65, 129, 252,  35,  70, 147,
	201,  63, 189,  28,  90, 254, 116, 219, 137, 107, 231,  17, 144, 119, 228, 109,
	 46, 245, 103, 229, 134,  13,  67, 162,   6, 170,  47, 178,  76, 193,   4, 167,
	133,   9, 159,  54, 175, 124, 225,  93, 242,  79, 214,  99, 241,  56, 221,  92,
	186, 218,  78, 208,  37, 196,  25, 188,  42, 142,  29, 158,  21, 130, 156,  40,
	102,  31, 148, 111, 234,  85, 151, 120, 207, 113, 254,  86, 184, 212,  69, 236,
	176,  73, 253,   0, 138,  58, 249,  71,  10, 173,  62, 200,  50, 114,  12, 123,
	 23, 204, 118, 191,  91, 181,  19, 164, 216, 101, 233,   3, 135, 169, 246, 152,
	223,  60, 143,  48, 240,  34, 220,  82, 132,  36, 146, 106, 227,  30,  95,  49,
	 83, 166,  18, 199,  98, 155, 122,  53, 237, 179,  57, 190,  77, 195, 127, 180,
	230, 108, 215,  64, 171,   5, 206, 161,  22,  94, 251,  15, 153,  45, 243,   7,
	 72, 136,  39, 250, 104, 226,  75, 112, 198, 126,  66, 213, 110, 203,  89, 160
};

static void R_ETQW_DiffusionImage( idImage *image ) {
	byte data[256][4];
	for ( int i = 0; i < 256; i++ ) {
		data[i][0] = data[i][1] = data[i][2] = 255;
		data[i][3] = etqwDiffusionMask[i];
	}
	image->GenerateImage( (byte *)data, 16, 16, TF_LINEAR, false, TR_REPEAT, TD_HIGH_QUALITY );
}

void R_ETQW_InitDitherImage( void ) {
	R_ETQW_InitDither();
	etqwDitherImage = globalImages->ImageFromFunction( "_etqwDither", R_ETQW_DitherImage );
	etqwDiffusionImage = globalImages->ImageFromFunction( "_diffusionMask", R_ETQW_DiffusionImage );
}

int R_ETQW_DistanceDither( const idRenderEntityLocal *def, const viewDef_t *view, bool *culled ) {
	*culled = false;
	const renderEntity_t &parms = def->parms;
	const idVec3 center = parms.origin + def->referenceBounds.GetCenter() * parms.axis;
	const float dist = ( view->renderView.vieworg - center ).Length() * ( view->renderView.fov_x * ( 1.0f / 90.0f ) );
	const float scale = r_maxVisDistScale.GetFloat();
	const float maxD = parms.maxVisDist * scale;
	const float minD = parms.minVisDist * scale;
	const bool fade = r_etqwLodFade.GetBool();
	const float minFalloff = Max( r_etqwLodFadeMin.GetFloat(), 0.0f );

	if ( dist > maxD ) {
		*culled = true;
		return 0;
	}
	const float fadeIn = fade ? minD * Max( parms.minVisDistFalloff, minFalloff ) : 0.0f;
	if ( dist < minD - fadeIn ) {
		*culled = true;
		return 0;
	}
	if ( !fade ) {
		return 0;
	}

	float falloff = parms.visDistFalloff > 0.0f ? parms.visDistFalloff : 0.25f;
	falloff = Max( falloff, minFalloff );
	float coverage = ( maxD - dist ) / ( falloff * maxD );
	int dither = 0;
	if ( coverage < 1.0f ) {
		dither = idMath::Ftoi( coverage * 256.0f + 0.5f );
	}
	if ( minD > 0.0f && dist < minD ) {
		const float in = fadeIn > 0.0f ? ( dist - ( minD - fadeIn ) ) / fadeIn : 1.0f;
		dither = -idMath::Ftoi( in * 256.0f + 0.5f );
	}
	if ( dither == 0 ) {
		if ( coverage < 1.0f || ( minD > 0.0f && dist < minD ) ) {
			*culled = true;
		}
		return 0;
	}
	if ( dither >= 256 || dither <= -256 ) {
		return 0;
	}
	return dither;
}

void RB_ETQW_SetDither( int dither ) {
	static int uploaded;
	if ( backEnd.etqwNoDither ) {
		dither = 0;
	}
	if ( dither == 0 ) {
		if ( backEnd.etqwDither ) {
			qglDisable( GL_POLYGON_STIPPLE );
			backEnd.etqwDither = 0;
		}
		return;
	}
	if ( dither != uploaded ) {
		R_ETQW_InitDither();
		const int level = dither > 0 ? dither : -dither;
		qglPolygonStipple( stipple[ dither < 0 ][ Min( level, 256 ) ] );
		uploaded = dither;
	}
	if ( !backEnd.etqwDither ) {
		qglEnable( GL_POLYGON_STIPPLE );
	}
	backEnd.etqwDither = dither;
}
