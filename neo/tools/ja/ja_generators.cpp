#include "tools/ja/ja_generators.h"

#include <math.h>

typedef long double jaX;

class jaGenNoise {
public:
	void			Init( unsigned int seed );
	float			Noise2( float vx, float vy ) const;

private:
	unsigned int	randState;
	int				p[0x100 + 0x100 + 2];
	float			g1[0x100 + 0x100 + 2];
	float			g2[0x100 + 0x100 + 2][2];
	float			g3[0x100 + 0x100 + 2][3];

	int				Rand() { randState = randState * 214013u + 2531011u; return ( randState >> 16 ) & 0x7fff; }
	float			RandGrad() { return (float)( (jaX)( Rand() % 512 - 256 ) * (jaX)0.00390625 ); }
};

void jaGenNoise::Init( unsigned int seed ) {
	randState = seed;
	for ( int i = 0; i < 0x100; i++ ) {
		p[i] = i;
		g1[i] = RandGrad();
		g2[i][0] = RandGrad();
		g2[i][1] = RandGrad();
		{
			float sq = (float)( (jaX)g2[i][0] * g2[i][0] + (jaX)g2[i][1] * g2[i][1] );
			float s = (float)sqrtl( (jaX)sq );
			g2[i][0] = (float)( (jaX)g2[i][0] / s );
			g2[i][1] = (float)( (jaX)g2[i][1] / s );
		}
		g3[i][0] = RandGrad();
		g3[i][1] = RandGrad();
		g3[i][2] = RandGrad();
		{
			jaX x = g3[i][0], y = g3[i][1], z = g3[i][2];
			float sq = (float)( x * x + y * y + z * z );
			float s = (float)sqrtl( (jaX)sq );
			g3[i][0] = (float)( (jaX)g3[i][0] / s );
			g3[i][1] = (float)( (jaX)g3[i][1] / s );
			g3[i][2] = (float)( (jaX)g3[i][2] / s );
		}
	}
	for ( int i = 0; i < 0x100; i++ ) {
		int k = p[i];
		int j = Rand() & 0xff;
		p[i] = p[j];
		p[j] = k;
	}
	for ( int i = 0; i < 0x100 + 2; i++ ) {
		p[0x100 + i] = p[i];
		g1[0x100 + i] = g1[i];
		g2[0x100 + i][0] = g2[i][0];
		g2[0x100 + i][1] = g2[i][1];
		g3[0x100 + i][0] = g3[i][0];
		g3[0x100 + i][1] = g3[i][1];
		g3[0x100 + i][2] = g3[i][2];
	}
}

float jaGenNoise::Noise2( float vx, float vy ) const {
	float tx = (float)( (jaX)vx + (jaX)4096.0 );
	int ix = (int)tx;
	int bx0 = ix & 0xff;
	int bx1 = ( bx0 + 1 ) & 0xff;
	float rx0 = (float)( (jaX)tx - (jaX)ix );
	float rx1 = (float)( (jaX)rx0 - (jaX)1 );

	float ty = (float)( (jaX)vy + (jaX)4096.0 );
	int iy = (int)ty;
	int by0 = iy & 0xff;
	int by1 = ( by0 + 1 ) & 0xff;
	float ry0 = (float)( (jaX)ty - (jaX)iy );
	float ry1 = (float)( (jaX)ry0 - (jaX)1 );

	int i = p[bx0];
	int j = p[bx1];
	int b00 = p[i + by0];
	int b10 = p[j + by0];
	int b01 = p[i + by1];
	int b11 = p[j + by1];

	jaX x0 = rx0, x1 = rx1, y0 = ry0, y1 = ry1;
	float sx = (float)( ( x0 * x0 ) * ( (jaX)3 - (jaX)2 * x0 ) );
	const float *q;
	q = g2[b00];
	float u = (float)( (jaX)q[1] * y0 + (jaX)q[0] * x0 );
	q = g2[b10];
	float v = (float)( (jaX)q[1] * y0 + (jaX)q[0] * x1 );
	float a = (float)( (jaX)u + (jaX)sx * ( (jaX)v - (jaX)u ) );
	q = g2[b01];
	u = (float)( (jaX)q[0] * x0 + (jaX)q[1] * y1 );
	q = g2[b11];
	v = (float)( (jaX)q[0] * x1 + (jaX)q[1] * y1 );
	float b = (float)( (jaX)u + (jaX)sx * ( (jaX)v - (jaX)u ) );
	float sy = (float)( ( y0 * y0 ) * ( (jaX)3 - (jaX)2 * y0 ) );
	return (float)( (jaX)a + ( (jaX)b - (jaX)a ) * (jaX)sy );
}

enum jaGenType_t {
	JA_GEN_NONE,
	JA_GEN_MARBLE,
	JA_GEN_ROCKY,
	JA_GEN_RAWNOISE
};

class jaGenerator {
public:
	jaGenType_t		type;
	int				resolution;
	unsigned int	seed;
	float			bias;
	float			gain;
	float			frequency[2];
	int				octaves;
	float			persistence;
	float			scaleFactor[3];

	bool			hang;

	void			Setup();
	float			Pixel( int x, int y );

private:
	jaGenNoise		noise;
	float			invResolution;

	float			TileNoise( float u, float v, float f ) const;
	float			Turbulence( float u, float v, float f, int res );
	static float	Bias( float a, float b );
	static float	BiasGain( float v, float b, float g );
};

void jaGenerator::Setup() {
	invResolution = (float)( (jaX)1 / (jaX)resolution );
	noise.Init( seed );
	hang = false;
}

float jaGenerator::TileNoise( float u, float v, float f ) const {
	float U = (float)( (jaX)u * (jaX)f );
	float V = (float)( (jaX)v * (jaX)f );
	float Um = (float)( (jaX)U - (jaX)f );
	double hV = (double)( (jaX)f - (jaX)V );
	float n = noise.Noise2( Um, V );
	double acc = (double)( (jaX)n * (jaX)U * (jaX)hV );
	double wU = (double)( (jaX)f - (jaX)U );
	n = noise.Noise2( U, V );
	acc = (double)( (jaX)n * (jaX)wU * (jaX)hV + (jaX)acc );
	float Vm = (float)( (jaX)V - (jaX)f );
	n = noise.Noise2( Um, Vm );
	acc = (double)( (jaX)n * (jaX)U * (jaX)V + (jaX)acc );
	n = noise.Noise2( U, Vm );
	jaX r = (jaX)n * (jaX)wU * (jaX)V + (jaX)acc;
	jaX ff = f;
	return (float)( r / ( ff * ff ) );
}

float jaGenerator::Turbulence( float u, float v, float f, int res ) {
	float sum = -0.5f;
	jaX limit = (jaX)( res / 12 );
	if ( !( (jaX)f < limit ) ) {
		return sum;
	}
	if ( !( f > 0.0f ) ) {
		hang = true;
		return sum;
	}
	do {
		float t = (float)( (jaX)TileNoise( u, v, f ) / (jaX)f );
		t = fabsf( t );
		sum = (float)( (jaX)t + (jaX)sum );
		f = (float)( (jaX)f + (jaX)f );
	} while ( (jaX)f < limit );
	if ( sum > 1.0f ) {
		return 1.0f;
	}
	if ( -1.0f > sum ) {
		return -1.0f;
	}
	return sum;
}

float jaGenerator::Bias( float a, float b ) {
	float lb = (float)log( (double)b );
	float lh = (float)log( 0.5 );
	float e = (float)( (jaX)lb / (jaX)lh );
	return (float)pow( (double)a, (double)e );
}

float jaGenerator::BiasGain( float v, float b, float g ) {
	float omg = (float)( (jaX)1 - (jaX)g );
	jaX r;
	if ( v < 0.5f ) {
		r = Bias( (float)( (jaX)v + (jaX)v ), omg );
	} else {
		r = (jaX)2 - (jaX)Bias( (float)( (jaX)2 - (jaX)2 * (jaX)v ), omg );
	}
	float G = (float)( r * (jaX)0.5 );
	return Bias( G, b );
}

float jaGenerator::Pixel( int x, int y ) {
	float A = (float)( (jaX)x * (jaX)invResolution );
	float B = (float)( (jaX)y * (jaX)invResolution );
	float sum = 0.0f;
	float amp = 1.0f;
	if ( type == JA_GEN_MARBLE ) {
		float fx = frequency[0];
		float fy = frequency[1];
		for ( int o = 0; o < octaves; o++ ) {
			float r = Turbulence( A, B, fx, resolution );
			float t = (float)( (jaX)r * (jaX)scaleFactor[2] + (jaX)A );
			t = (float)( ( (jaX)fy + (jaX)fy ) * (jaX)3.1415927410125732 * (jaX)t );
			float s = (float)sin( (double)t );
			float m = (float)( (jaX)s * (jaX)0.5 + (jaX)0.5 );
			float w = (float)( (jaX)m * (jaX)m - (jaX)0.5 );
			sum = (float)( (jaX)w * (jaX)amp + (jaX)sum );
			amp = (float)( (jaX)amp * (jaX)persistence );
			fx = (float)( (jaX)fx * (jaX)scaleFactor[0] );
			fy = (float)( (jaX)scaleFactor[1] * (jaX)fy );
		}
		if ( octaves > 0 ) {
			if ( sum < -1.0f ) {
				sum = -1.0f;
			} else if ( 1.0f < sum ) {
				sum = 1.0f;
			}
		}
	} else {
		float f = frequency[0];
		for ( int o = 0; o < octaves; o++ ) {
			float r;
			if ( type == JA_GEN_ROCKY ) {
				r = Turbulence( A, B, f, resolution );
			} else {
				r = TileNoise( A, B, f );
			}
			sum = (float)( (jaX)r * (jaX)amp + (jaX)sum );
			amp = (float)( (jaX)amp * (jaX)persistence );
			f = (float)( (jaX)scaleFactor[0] * (jaX)f );
		}
	}
	float value = (float)( ( (jaX)sum + (jaX)1.0 ) * (jaX)0.5 );
	return BiasGain( value, bias, gain );
}

static jaGenType_t JA_GeneratorType( const char *type ) {
	if ( type == NULL ) {
		return JA_GEN_NONE;
	}
	idStr t = type;
	t.StripTrailing( "_Properties" );
	if ( !t.Icmp( "sdImage_Generator_Marble" ) || !t.Icmp( "marble" ) ) {
		return JA_GEN_MARBLE;
	}
	if ( !t.Icmp( "sdImage_Generator_Rocky" ) || !t.Icmp( "rocky" ) ) {
		return JA_GEN_ROCKY;
	}
	if ( !t.Icmp( "sdImage_Generator_RawNoise" ) || !t.Icmp( "rawNoise" ) ) {
		return JA_GEN_RAWNOISE;
	}
	return JA_GEN_NONE;
}

bool JA_IsGeneratorType( const char *type ) {
	return JA_GeneratorType( type ) != JA_GEN_NONE;
}

static bool JA_GenParseFloats( const char *text, float *out, int num ) {
	const char *s = text;
	for ( int i = 0; i < num; i++ ) {
		while ( *s == ' ' || *s == '\t' || *s == '(' || *s == ')' ) {
			s++;
		}
		char *end;
		double d = strtod( s, &end );
		if ( end == s ) {
			return false;
		}
		out[i] = (float)d;
		s = end;
	}
	while ( *s == ' ' || *s == '\t' || *s == '(' || *s == ')' ) {
		s++;
	}
	return *s == '\0';
}

static bool JA_GenParseInt( const char *text, int &out ) {
	float f;
	const char *s = text;
	while ( *s == ' ' || *s == '\t' ) {
		s++;
	}
	char *end;
	long long v = strtoll( s, &end, 10 );
	if ( end != s && ( *end == '\0' || *end == ' ' ) ) {
		out = (int)(unsigned int)v;
		return true;
	}
	if ( !JA_GenParseFloats( text, &f, 1 ) ) {
		return false;
	}
	out = (int)f;
	return true;
}

static bool JA_GenFloats( const idDict &props, const char *key, float *out, int num ) {
	const idKeyValue *kv = props.FindKey( key );
	if ( kv == NULL ) {
		return true;
	}
	if ( !JA_GenParseFloats( kv->GetValue(), out, num ) ) {
		JA_Warning( "generator: bad value '%s' for '%s'", kv->GetValue().c_str(), key );
		return false;
	}
	return true;
}

static bool JA_GenInt( const idDict &props, const char *key, int &out ) {
	const idKeyValue *kv = props.FindKey( key );
	if ( kv == NULL ) {
		return true;
	}
	if ( !JA_GenParseInt( kv->GetValue(), out ) ) {
		JA_Warning( "generator: bad value '%s' for '%s'", kv->GetValue().c_str(), key );
		return false;
	}
	return true;
}

bool JA_GenerateImage( const char *type, const idDict &props, jaImage &out ) {
	jaGenType_t t = JA_GeneratorType( type );
	if ( t == JA_GEN_NONE ) {
		return false;
	}

	jaGenerator *gen = new jaGenerator;
	gen->type = t;
	gen->resolution = 256;
	gen->seed = 0;
	gen->bias = 0.5f;
	gen->gain = 0.5f;
	gen->frequency[0] = 1.0f;
	gen->frequency[1] = 1.6f;
	gen->octaves = 8;
	gen->persistence = 0.25f;
	gen->scaleFactor[0] = 2.0f;
	gen->scaleFactor[1] = ( t == JA_GEN_MARBLE ) ? 1.0f : 2.0f;
	gen->scaleFactor[2] = 2.0f;

	int seed = 0;
	bool ok = true;
	ok &= JA_GenInt( props, "resolution", gen->resolution );
	ok &= JA_GenInt( props, "seed", seed );
	ok &= JA_GenFloats( props, "bias", &gen->bias, 1 );
	ok &= JA_GenFloats( props, "gain", &gen->gain, 1 );
	ok &= JA_GenFloats( props, "frequency", gen->frequency, t == JA_GEN_MARBLE ? 2 : 1 );
	ok &= JA_GenInt( props, "octaves", gen->octaves );
	ok &= JA_GenFloats( props, "persistence", &gen->persistence, 1 );
	ok &= JA_GenFloats( props, "scaleFactor", gen->scaleFactor, t == JA_GEN_MARBLE ? 3 : 1 );
	gen->seed = (unsigned int)seed;
	if ( !ok ) {
		delete gen;
		return false;
	}
	if ( gen->resolution <= 0 ) {
		JA_Warning( "generator: invalid resolution %d", gen->resolution );
		delete gen;
		return false;
	}

	gen->Setup();
	const int res = gen->resolution;
	out.Alloc( res, res, 1 );
	byte *dst = out.data.Ptr();
	for ( int y = 0; y < res && !gen->hang; y++ ) {
		for ( int x = 0; x < res; x++ ) {
			jaX v = (jaX)gen->Pixel( x, y ) * (jaX)-255.0;
			int i = 0;
			if ( v > (jaX)-2147483649.0 && v < (jaX)2147483648.0 ) {
				i = (int)v;
			}
			*dst++ = (byte)( i & 0xff );
		}
	}
	bool hang = gen->hang;
	delete gen;
	if ( hang ) {
		JA_Warning( "generator %s: frequency <= 0 (the original never terminates)", type );
		out = jaImage();
		return false;
	}
	return true;
}

void JA_GenImage_f( const idCmdArgs &args ) {
	if ( args.Argc() < 3 ) {
		common->Printf( "usage: jaGenImage <sdImage_Generator_*_Properties> <out.tga|out.raw> [key value ...]\n" );
		return;
	}
	idDict props;
	for ( int i = 3; i + 1 < args.Argc(); i += 2 ) {
		props.Set( args.Argv( i ), args.Argv( i + 1 ) );
	}
	jaImage img;
	int start = Sys_Milliseconds();
	if ( !JA_GenerateImage( args.Argv( 1 ), props, img ) ) {
		JA_Warning( "jaGenImage: failed" );
		return;
	}
	idStr path = args.Argv( 2 );
	idStr ext;
	path.ExtractFileExtension( ext );
	if ( !ext.Icmp( "raw" ) ) {
		fileSystem->WriteFile( path, img.data.Ptr(), img.data.Num(), "fs_savepath" );
	} else {
		img.WriteTGA( path, true );
	}
	JA_Printf( "jaGenImage: %s %dx%d in %d ms\n", path.c_str(), img.width, img.height, Sys_Milliseconds() - start );
}
