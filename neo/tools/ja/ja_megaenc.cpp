#include "tools/ja/ja_megaenc.h"
#include "idlib/math/Math.h"

static const byte jaZigZag[64] = {
	0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};
static const unsigned short jaStdQuantY[64] = {
	16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
	18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99
};
static const unsigned short jaStdQuantC[64] = {
	17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
	99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99
};
static const byte jaBitsYDC[17] = { 0, 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 };
static const byte jaBitsCDC[17] = { 0, 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0 };
static const byte jaValsDC[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
static const byte jaBitsYAC[17] = { 0, 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125 };
static const byte jaValsYAC[162] = {
	0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,0x91,0xA1,0x08,
	0x23,0x42,0xB1,0xC1,0x15,0x52,0xD1,0xF0,0x24,0x33,0x62,0x72,0x82,0x09,0x0A,0x16,0x17,0x18,0x19,0x1A,0x25,0x26,0x27,0x28,
	0x29,0x2A,0x34,0x35,0x36,0x37,0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,0x55,0x56,0x57,0x58,0x59,
	0x5A,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
	0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,0xB5,0xB6,
	0xB7,0xB8,0xB9,0xBA,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,0xE1,0xE2,
	0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF1,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA
};
static const byte jaBitsCAC[17] = { 0, 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 119 };
static const byte jaValsCAC[162] = {
	0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,
	0xA1,0xB1,0xC1,0x09,0x23,0x33,0x52,0xF0,0x15,0x62,0x72,0xD1,0x0A,0x16,0x24,0x34,0xE1,0x25,0xF1,0x17,0x18,0x19,0x1A,0x26,
	0x27,0x28,0x29,0x2A,0x35,0x36,0x37,0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,0x55,0x56,0x57,0x58,
	0x59,0x5A,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x82,0x83,0x84,0x85,0x86,0x87,
	0x88,0x89,0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,
	0xB5,0xB6,0xB7,0xB8,0xB9,0xBA,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,
	0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA
};

static const float JA_TAN1 = 0.198912367f;
static const float JA_TAN2 = 0.414213568f;
static const float JA_TAN3 = 0.668178678f;
static const float JA_COS4 = 0.707106769f;
static const float jaRowTabs[4][32] = {
	{ 0.124999993f,0.163320363f,0.124999993f,0.067649506f,0.124999993f,-0.067649506f,-0.124999993f,0.163320363f,0.124999993f,0.067649506f,-0.124999993f,-0.163320363f,0.124999993f,-0.163320363f,0.124999993f,-0.067649506f,0.173379973f,0.146984443f,0.0982118621f,0.0344874151f,0.0982118621f,-0.173379973f,0.0344874151f,0.146984443f,0.146984443f,-0.0344874151f,-0.173379973f,-0.0982118621f,0.0344874151f,-0.0982118621f,0.146984443f,-0.173379973f },
	{ 0.173379973f,0.226531863f,0.173379973f,0.0938325599f,0.173379973f,-0.0938325599f,-0.173379973f,0.226531863f,0.173379973f,0.0938325599f,-0.173379973f,-0.226531863f,0.173379973f,-0.226531863f,0.173379973f,-0.0938325599f,0.240484938f,0.203873292f,0.136223778f,0.0478354208f,0.136223778f,-0.240484938f,0.0478354208f,0.203873292f,0.203873292f,-0.0478354208f,-0.240484938f,-0.136223778f,0.0478354208f,-0.136223778f,0.203873292f,-0.240484938f },
	{ 0.163320363f,0.213388339f,0.163320363f,0.0883883387f,0.163320363f,-0.0883883387f,-0.163320363f,0.213388339f,0.163320363f,0.0883883387f,-0.163320363f,-0.213388339f,0.163320363f,-0.213388339f,0.163320363f,-0.0883883387f,0.226531863f,0.192044437f,0.128319979f,0.045059979f,0.128319979f,-0.226531863f,0.045059979f,0.192044437f,0.192044437f,-0.045059979f,-0.226531863f,-0.128319979f,0.045059979f,-0.128319979f,0.192044437f,-0.226531863f },
	{ 0.146984443f,0.192044437f,0.146984443f,0.0795474052f,0.146984443f,-0.0795474052f,-0.146984443f,0.192044437f,0.146984443f,0.0795474052f,-0.146984443f,-0.192044437f,0.146984443f,-0.192044437f,0.146984443f,-0.0795474052f,0.203873292f,0.172835425f,0.115484938f,0.0405529104f,0.115484938f,-0.203873292f,0.0405529104f,0.172835425f,0.172835425f,-0.0405529104f,-0.203873292f,-0.115484938f,0.0405529104f,-0.115484938f,0.172835425f,-0.203873292f },
};
static const float *jaRowTab[8] = { jaRowTabs[0], jaRowTabs[1], jaRowTabs[2], jaRowTabs[3], jaRowTabs[0], jaRowTabs[3], jaRowTabs[2], jaRowTabs[1] };

static void JA_ScaleQuant( unsigned short *out, const unsigned short *standard, int quality ) {
	int q;
	if ( quality <= 0 ) {
		q = 5000;
	} else {
		if ( quality > 100 ) {
			quality = 100;
		}
		q = quality < 50 ? 5000 / quality : 2 * ( 100 - quality );
	}
	int s = ( q << 8 ) / 100;
	for ( int i = 0; i < 64; i++ ) {
		int v = ( standard[i] * 256 * s ) >> 16;
		out[i] = v < 1 ? 1 : ( v > 255 ? 255 : v );
	}
}

static void JA_ForwardDctQuant( const short *in, const unsigned short *q, short *out ) {
	float t[8][8];
	for ( int col = 0; col < 8; col++ ) {
		float s07 = (float)(short)( in[0*8+col] + in[7*8+col] ), s34 = (float)( in[3*8+col] + in[4*8+col] );
		float s16 = (float)( in[1*8+col] + in[6*8+col] ), s25 = (float)( in[2*8+col] + in[5*8+col] );
		float tp03 = s07 + s34, tm03 = s07 - s34, tp12 = s16 + s25, tm12 = s16 - s25;
		t[0][col] = tp03 + tp12;
		t[4][col] = tp03 - tp12;
		t[2][col] = tm12 * JA_TAN2 + tm03;
		t[6][col] = tm03 * JA_TAN2 - tm12;
		float d25 = (float)( in[2*8+col] - in[5*8+col] ), d16 = (float)( in[1*8+col] - in[6*8+col] );
		float u0 = ( d16 + d25 ) * JA_COS4, u1 = ( d16 - d25 ) * JA_COS4;
		float d34 = (float)( in[3*8+col] - in[4*8+col] ), d07 = (float)( in[0*8+col] - in[7*8+col] );
		float p0 = d07 + u0, m0 = d07 - u0, p1 = d34 + u1, m1 = d34 - u1;
		t[1][col] = p1 * JA_TAN1 + p0;
		t[7][col] = p0 * JA_TAN1 - p1;
		t[5][col] = m0 * JA_TAN3 + m1;
		t[3][col] = m0 - m1 * JA_TAN3;
	}
	for ( int row = 0; row < 8; row++ ) {
		const float *T = jaRowTab[row];
		const float *r = t[row];
		float a[4], b[4], E[4], O[4];
		for ( int i = 0; i < 4; i++ ) {
			a[i] = r[i] + r[7 - i];
			b[i] = r[i] - r[7 - i];
		}
		for ( int i = 0; i < 4; i++ ) {
			E[i] = ( a[3] * T[12 + i] + a[1] * T[8 + i] ) + ( a[0] * T[0 + i] + a[2] * T[4 + i] );
			O[i] = ( b[0] * T[16 + i] + b[2] * T[20 + i] ) + ( b[3] * T[28 + i] + b[1] * T[24 + i] );
		}
		const float o8[8] = { E[0], O[0], E[1], O[1], E[2], O[2], E[3], O[3] };
		for ( int i = 0; i < 8; i++ ) {
			float v = o8[i] / (float)q[row * 8 + i];
			long iv = lrintf( v );
			out[row * 8 + i] = iv > 32767 ? 32767 : ( iv < -32768 ? -32768 : (short)iv );
		}
	}
}

jaMegaEncoder::jaMegaEncoder() {
	const struct { huffTable_t *t; const byte *bits; const byte *vals; } tables[4] = {
		{ &ydc, jaBitsYDC, jaValsDC }, { &yac, jaBitsYAC, jaValsYAC }, { &cdc, jaBitsCDC, jaValsDC }, { &cac, jaBitsCAC, jaValsCAC }
	};
	for ( int t = 0; t < 4; t++ ) {
		huffTable_t *h = tables[t].t;
		memset( h, 0, sizeof( *h ) );
		int k = 0, code = 0;
		for ( int l = 1; l <= 16; l++ ) {
			for ( int i = 0; i < tables[t].bits[l]; i++ ) {
				h->code[ tables[t].vals[k] ] = code++;
				h->size[ tables[t].vals[k] ] = l;
				k++;
			}
			code <<= 1;
		}
	}
	outData = NULL;
	acc = 0;
	numBits = 0;
	SetQuality( 78, 78, 27 );
}

void jaMegaEncoder::SetQuality( int lum, int chrom, int alpha ) {
	quality[0] = lum;
	quality[1] = chrom;
	quality[2] = alpha;
	JA_ScaleQuant( quantY, jaStdQuantY, lum );
	JA_ScaleQuant( quantC, jaStdQuantC, chrom );
	JA_ScaleQuant( quantA, jaStdQuantY, alpha );
}

void jaMegaEncoder::PutBits( unsigned int v, int n ) {
	numBits += n;
	v &= ( 1u << n ) - 1;
	acc |= v << ( 24 - numBits );
	while ( numBits >= 8 ) {
		outData->Append( (byte)( acc >> 16 ) );
		acc <<= 8;
		numBits -= 8;
	}
}

void jaMegaEncoder::FlushBits() {
	if ( numBits > 0 ) {
		outData->Append( (byte)( acc >> 16 ) );
	}
	acc = 0;
	numBits = 0;
}

void jaMegaEncoder::EncodeBlock( const short *c, const huffTable_t &dc, const huffTable_t &ac, int &lastDC ) {
	int t = c[0] - lastDC, t2 = t;
	lastDC = c[0];
	if ( t < 0 ) {
		t = -t;
		t2--;
	}
	int nb = 0;
	while ( t ) {
		nb++;
		t >>= 1;
	}
	PutBits( dc.code[nb], dc.size[nb] );
	if ( nb ) {
		PutBits( t2, nb );
	}
	int run = 0;
	for ( int k = 1; k < 64; k++ ) {
		int v = c[ jaZigZag[k] ];
		if ( !v ) {
			run++;
			continue;
		}
		while ( run > 15 ) {
			PutBits( ac.code[0xf0], ac.size[0xf0] );
			run -= 16;
		}
		int a = v, v2 = v;
		if ( a < 0 ) {
			a = -a;
			v2--;
		}
		nb = 1;
		while ( a >>= 1 ) {
			nb++;
		}
		int s = ( run << 4 ) + nb;
		PutBits( ac.code[s], ac.size[s] );
		PutBits( v2, nb );
		run = 0;
	}
	if ( run > 0 ) {
		PutBits( ac.code[0], ac.size[0] );
	}
}

int jaMegaEncoder::EncodeRGBA( const byte *src, int w, int h, bool alpha, idList<byte> &out ) {
	out.SetNum( 0, false );
	outData = &out;
	acc = 0;
	numBits = 0;
	int dcY = 0, dcCo = 0, dcCg = 0, dcA = 0;
	short blk[10][64], coef[64];
	const int stride = w * 4;
	for ( int my = 0; my < ( h + 15 ) >> 4; my++ ) {
		for ( int mx = 0; mx < ( w + 15 ) >> 4; mx++ ) {
			const byte *mb = src + (size_t)my * 16 * stride + mx * 64;
			for ( int y = 0; y < 16; y++ ) {
				for ( int x = 0; x < 16; x++ ) {
					const byte *p = mb + y * stride + x * 4;
					int b = ( ( y >> 3 ) << 1 ) | ( x >> 3 ), i = ( y & 7 ) * 8 + ( x & 7 );
					blk[b][i] = (short)( ( ( p[0] + 2 * p[1] + p[2] + 2 ) >> 2 ) - 128 );
					if ( alpha ) {
						blk[6 + b][i] = (short)( p[3] - 128 );
					}
				}
			}
			for ( int y = 0; y < 8; y++ ) {
				for ( int x = 0; x < 8; x++ ) {
					int sco = 0, scg = 0;
					for ( int dy = 0; dy < 2; dy++ ) {
						for ( int dx = 0; dx < 2; dx++ ) {
							const byte *p = mb + ( 2 * y + dy ) * stride + ( 2 * x + dx ) * 4;
							sco += 2 * p[0] + 512 - 2 * p[2];
							scg += 2 * p[1] + 512 - p[2] - p[0];
						}
					}
					blk[4][y * 8 + x] = (short)( ( ( ( sco >> 2 ) + 2 ) >> 2 ) - 128 );
					blk[5][y * 8 + x] = (short)( ( ( ( scg >> 2 ) + 2 ) >> 2 ) - 128 );
				}
			}
			for ( int b = 0; b < 4; b++ ) {
				JA_ForwardDctQuant( blk[b], quantY, coef );
				EncodeBlock( coef, ydc, yac, dcY );
			}
			JA_ForwardDctQuant( blk[4], quantC, coef );
			EncodeBlock( coef, cdc, cac, dcCo );
			JA_ForwardDctQuant( blk[5], quantC, coef );
			EncodeBlock( coef, cdc, cac, dcCg );
			if ( alpha ) {
				for ( int b = 0; b < 4; b++ ) {
					JA_ForwardDctQuant( blk[6 + b], quantA, coef );
					EncodeBlock( coef, ydc, yac, dcA );
				}
			}
		}
	}
	FlushBits();
	outData = NULL;
	return out.Num();
}

static void JA_ForwardDctQuantX87( const short *in, const unsigned short *q, short *out ) {
	const double tan1 = JA_TAN1, tan2 = JA_TAN2, tan3 = JA_TAN3, cos4 = JA_COS4;
	float t[8][8];
	for ( int col = 0; col < 8; col++ ) {
		int r[8];
		for ( int k = 0; k < 8; k++ ) {
			r[k] = in[k * 8 + col];
		}
		const float s07 = (float)( r[0] + r[7] ), s16 = (float)( r[1] + r[6] ), s25 = (float)( r[2] + r[5] ), s34 = (float)( r[3] + r[4] );
		const float d34 = (float)( r[3] - r[4] ), d25 = (float)( r[2] - r[5] ), d16 = (float)( r[1] - r[6] ), d07 = (float)( r[0] - r[7] );
		const float tp03 = (float)( (double)s34 + s07 ), tm03 = (float)( (double)s07 - s34 );
		const float tp12 = (float)( (double)s25 + s16 ), tm12 = (float)( (double)s16 - s25 );
		t[0][col] = (float)( (double)tp12 + tp03 );
		t[4][col] = (float)( (double)tp03 - tp12 );
		t[2][col] = (float)( tan2 * tm12 + tm03 );
		t[6][col] = (float)( (double)tm03 * tan2 - tm12 );
		const float u0 = (float)( ( (double)d16 + d25 ) * cos4 );
		const float u1 = (float)( ( (double)d16 - d25 ) * cos4 );
		const float p0 = (float)( (double)u0 + d07 ), m0 = (float)( (double)d07 - u0 );
		const float p1 = (float)( (double)u1 + d34 ), m1 = (float)( (double)d34 - u1 );
		t[1][col] = (float)( tan1 * p1 + p0 );
		t[7][col] = (float)( (double)p0 * tan1 - p1 );
		t[5][col] = (float)( tan3 * m0 + m1 );
		t[3][col] = (float)( (double)m0 - (double)m1 * tan3 );
	}
	for ( int row = 0; row < 8; row++ ) {
		const float *T = jaRowTab[row];
		const float *r = t[row];
		const float a0 = (float)( (double)r[7] + r[0] ), a1 = (float)( (double)r[1] + r[6] );
		const float a2 = (float)( (double)r[5] + r[2] ), a3 = (float)( (double)r[4] + r[3] );
		const float b0 = (float)( (double)r[0] - r[7] ), b1 = (float)( (double)r[1] - r[6] );
		const float b2 = (float)( (double)r[2] - r[5] ), b3 = (float)( (double)r[3] - r[4] );
		float E[4], O[4];
		for ( int i = 0; i < 4; i++ ) {
			E[i] = (float)( ( ( (double)T[4 + i] * a2 + (double)T[i] * a0 ) + (double)T[8 + i] * a1 ) + (double)T[12 + i] * a3 );
			O[i] = (float)( ( ( (double)T[20 + i] * b2 + (double)T[16 + i] * b0 ) + (double)T[24 + i] * b1 ) + (double)T[28 + i] * b3 );
		}
		const float o8[8] = { E[0], O[0], E[1], O[1], E[2], O[2], E[3], O[3] };
		for ( int i = 0; i < 8; i++ ) {
			double v = (double)o8[i] / (double)q[row * 8 + i];
			v = o8[i] < 0.0f ? v - 0.5 : v + 0.5;
			out[row * 8 + i] = (short)(int)v;
		}
	}
}

int jaMegaEncoder::EncodeLuminanceResidual( const byte *ycocg, const byte *predicted, int w, int h, idList<byte> &out ) {
	out.SetNum( 0, false );
	outData = &out;
	acc = 0;
	numBits = 0;
	int dcY = 0;
	short blk[64], coef[64];
	for ( int by = 0; by < h; by += 8 ) {
		for ( int bx = 0; bx < w; bx += 8 ) {
			for ( int y = 0; y < 8; y++ ) {
				for ( int x = 0; x < 8; x++ ) {
					const int o = ( ( by + y ) * w + bx + x ) * 4;
					blk[y * 8 + x] = (short)( ycocg[o] - predicted[o] - 128 );
				}
			}
			JA_ForwardDctQuantX87( blk, quantY, coef );
			EncodeBlock( coef, ydc, yac, dcY );
		}
	}
	FlushBits();
	outData = NULL;
	return out.Num();
}

struct jaHuffDecode_t {
	int		maxCode[17];
	int		valueOffset[17];
	byte	symbols[256];
};

static void JA_InitHuffDecode( jaHuffDecode_t &h, const byte *bits, const byte *values ) {
	int code = 0, index = 0;
	for ( int length = 1; length <= 16; length++ ) {
		h.maxCode[length] = -1;
		h.valueOffset[length] = 0;
		if ( bits[length] ) {
			h.valueOffset[length] = index - code;
			for ( int i = 0; i < bits[length]; i++ ) {
				h.symbols[index] = values[index];
				index++;
				code++;
			}
			h.maxCode[length] = code - 1;
		}
		code <<= 1;
	}
}

class jaMegaBitReader {
public:
	const byte *	data;
	int				size, pos;
	unsigned int	buffer;
	int				count;
	bool			error;

	int GetBits( int n ) {
		if ( !n ) {
			return 0;
		}
		while ( count < n ) {
			buffer = ( buffer << 8 ) | ( pos < size ? data[pos] : 0 );
			if ( pos >= size ) {
				error = true;
			}
			pos++;
			count += 8;
		}
		count -= n;
		return ( buffer >> count ) & ( ( 1u << n ) - 1u );
	}
	int Decode( const jaHuffDecode_t &t ) {
		int code = 0;
		for ( int l = 1; l <= 16; l++ ) {
			code = ( code << 1 ) | GetBits( 1 );
			if ( code <= t.maxCode[l] ) {
				return t.symbols[ ( code + t.valueOffset[l] ) & 255 ];
			}
		}
		error = true;
		return 0;
	}
};

static int JA_Extend( int v, int cat ) {
	return cat == 0 ? 0 : ( v < ( 1 << ( cat - 1 ) ) ? v + 1 - ( 1 << cat ) : v );
}

static const float jaIdctTabs[4][32] = {
	{ 0.124999993f,0.124999993f,0.124999993f,0.124999993f,0.163320363f,0.067649506f,-0.067649506f,-0.163320363f,0.124999993f,-0.124999993f,-0.124999993f,0.124999993f,0.067649506f,-0.163320363f,0.163320363f,-0.067649506f,0.173379973f,0.146984443f,0.0982118621f,0.0344874151f,0.146984443f,-0.0344874151f,-0.173379973f,-0.0982118621f,0.0982118621f,-0.173379973f,0.0344874151f,0.146984443f,0.0344874151f,-0.0982118621f,0.146984443f,-0.173379973f },
	{ 0.173379973f,0.173379973f,0.173379973f,0.173379973f,0.226531863f,0.0938325599f,-0.0938325599f,-0.226531863f,0.173379973f,-0.173379973f,-0.173379973f,0.173379973f,0.0938325599f,-0.226531863f,0.226531863f,-0.0938325599f,0.240484938f,0.203873292f,0.136223778f,0.0478354208f,0.203873292f,-0.0478354208f,-0.240484938f,-0.136223778f,0.136223778f,-0.240484938f,0.0478354208f,0.203873292f,0.0478354208f,-0.136223778f,0.203873292f,-0.240484938f },
	{ 0.163320363f,0.163320363f,0.163320363f,0.163320363f,0.213388339f,0.0883883387f,-0.0883883387f,-0.213388339f,0.163320363f,-0.163320363f,-0.163320363f,0.163320363f,0.0883883387f,-0.213388339f,0.213388339f,-0.0883883387f,0.226531863f,0.192044437f,0.128319979f,0.045059979f,0.192044437f,-0.045059979f,-0.226531863f,-0.128319979f,0.128319979f,-0.226531863f,0.045059979f,0.192044437f,0.045059979f,-0.128319979f,0.192044437f,-0.226531863f },
	{ 0.146984443f,0.146984443f,0.146984443f,0.146984443f,0.192044437f,0.0795474052f,-0.0795474052f,-0.192044437f,0.146984443f,-0.146984443f,-0.146984443f,0.146984443f,0.0795474052f,-0.192044437f,0.192044437f,-0.0795474052f,0.203873292f,0.172835425f,0.115484938f,0.0405529104f,0.172835425f,-0.0405529104f,-0.203873292f,-0.115484938f,0.115484938f,-0.203873292f,0.0405529104f,0.172835425f,0.0405529104f,-0.115484938f,0.172835425f,-0.203873292f },
};
static const float *jaIdctTab[8] = { jaIdctTabs[0], jaIdctTabs[1], jaIdctTabs[2], jaIdctTabs[3], jaIdctTabs[0], jaIdctTabs[3], jaIdctTabs[2], jaIdctTabs[1] };

static void JA_DecodeCoefs( jaMegaBitReader &r, const jaHuffDecode_t &dc, const jaHuffDecode_t &ac, int &lastDC, short *coef ) {
	memset( coef, 0, 64 * sizeof( short ) );
	int cat = r.Decode( dc );
	lastDC += JA_Extend( r.GetBits( cat ), cat );
	coef[0] = (short)lastDC;
	for ( int k = 1; k < 64; ) {
		int sym = r.Decode( ac );
		int run = sym >> 4;
		cat = sym & 15;
		if ( !cat ) {
			if ( run != 15 ) {
				break;
			}
			k += 16;
			continue;
		}
		k += run;
		if ( k >= 64 ) {
			r.error = true;
			break;
		}
		coef[ jaZigZag[k] ] = (short)JA_Extend( r.GetBits( cat ), cat );
		k++;
	}
}

static inline short JA_RoundX87( double v ) {
	v = v <= 0.0 ? v - 0.5 : v + 0.5;
	return (short)(int)v;
}

static void JA_InverseDctX87( const short *in, const unsigned short *q, short *out ) {
	const double tan1 = JA_TAN1, tan2 = JA_TAN2, tan3 = JA_TAN3, cos4 = JA_COS4;
	float t[8][8];
	for ( int row = 0; row < 8; row++ ) {
		const float *T = jaIdctTab[row];
		float c[8];
		for ( int k = 0; k < 8; k++ ) {
			c[k] = (float)( in[row * 8 + k] * (int)q[row * 8 + k] );
		}
		float X[4], Y[4];
		for ( int i = 0; i < 4; i++ ) {
			X[i] = (float)( ( ( (double)T[4 + i] * c[2] + (double)T[i] * c[0] ) + (double)T[8 + i] * c[4] ) + (double)T[12 + i] * c[6] );
			Y[i] = (float)( ( ( (double)T[20 + i] * c[3] + (double)T[16 + i] * c[1] ) + (double)T[24 + i] * c[5] ) + (double)T[28 + i] * c[7] );
		}
		for ( int i = 0; i < 4; i++ ) {
			t[row][i] = (float)( (double)X[i] + Y[i] );
			t[row][7 - i] = (float)( (double)X[i] - Y[i] );
		}
	}
	for ( int col = 0; col < 8; col++ ) {
		float r[8];
		for ( int k = 0; k < 8; k++ ) {
			r[k] = t[k][col];
		}
		const float A = (float)( (double)r[7] * tan1 + r[1] );
		const float B = (float)( (double)r[1] * tan1 - r[7] );
		const float C = (float)( (double)r[5] * tan3 + r[3] );
		const float D = (float)( (double)r[5] - (double)r[3] * tan3 );
		const float E = (float)( (double)A + C ), F = (float)( (double)A - C );
		const float G = (float)( (double)B + D ), H = (float)( (double)B - D );
		const float I = (float)( ( (double)F + H ) * cos4 );
		const float J = (float)( ( (double)F - H ) * cos4 );
		const float P = (float)( (double)r[4] + r[0] ), Q = (float)( (double)r[0] - r[4] );
		const float R = (float)( (double)r[6] * tan2 + r[2] );
		const float S = (float)( (double)r[2] * tan2 - r[6] );
		const float U = (float)( (double)P + R ), V = (float)( (double)P - R );
		const float W = (float)( (double)Q + S ), X = (float)( (double)Q - S );
		out[0 * 8 + col] = JA_RoundX87( (double)U + E );
		out[1 * 8 + col] = JA_RoundX87( (double)W + I );
		out[2 * 8 + col] = JA_RoundX87( (double)X + J );
		out[3 * 8 + col] = JA_RoundX87( (double)V + G );
		out[4 * 8 + col] = JA_RoundX87( (double)V - G );
		out[5 * 8 + col] = JA_RoundX87( (double)X - J );
		out[6 * 8 + col] = JA_RoundX87( (double)W - I );
		out[7 * 8 + col] = JA_RoundX87( (double)U - E );
	}
}

static byte JA_RangeLimit( int v ) {
	if ( v < -384 ) {
		v = -384;
	} else if ( v > 1023 ) {
		v = 1023;
	}
	if ( v < -128 ) {
		return 0;
	}
	if ( v < 128 ) {
		return (byte)( v + 128 );
	}
	if ( v < 512 ) {
		return 255;
	}
	if ( v < 896 ) {
		return 0;
	}
	return (byte)( v - 896 );
}

bool jaMegaEncoder::DecodeYCoCg( const byte *data, int size, int w, int h, byte *out ) {
	static jaHuffDecode_t hydc, hyac, hcdc, hcac;
	static bool init = false;
	if ( !init ) {
		JA_InitHuffDecode( hydc, jaBitsYDC, jaValsDC );
		JA_InitHuffDecode( hyac, jaBitsYAC, jaValsYAC );
		JA_InitHuffDecode( hcdc, jaBitsCDC, jaValsDC );
		JA_InitHuffDecode( hcac, jaBitsCAC, jaValsCAC );
		init = true;
	}
	jaMegaBitReader r;
	r.data = data;
	r.size = size;
	r.pos = 0;
	r.buffer = 0;
	r.count = 0;
	r.error = false;
	int dcY = 0, dcCo = 0, dcCg = 0;
	short coef[64], blk[6][64];
	for ( int my = 0; my < h; my += 16 ) {
		for ( int mx = 0; mx < w; mx += 16 ) {
			for ( int i = 0; i < 4; i++ ) {
				JA_DecodeCoefs( r, hydc, hyac, dcY, coef );
				JA_InverseDctX87( coef, quantY, blk[i] );
			}
			JA_DecodeCoefs( r, hcdc, hcac, dcCo, coef );
			JA_InverseDctX87( coef, quantC, blk[4] );
			JA_DecodeCoefs( r, hcdc, hcac, dcCg, coef );
			JA_InverseDctX87( coef, quantC, blk[5] );
			for ( int y = 0; y < 16; y++ ) {
				for ( int x = 0; x < 16; x++ ) {
					const int b = ( ( y >> 3 ) << 1 ) + ( x >> 3 );
					const int ci = ( y >> 1 ) * 8 + ( x >> 1 );
					byte *p = out + ( ( my + y ) * w + mx + x ) * 4;
					p[0] = JA_RangeLimit( blk[b][ ( y & 7 ) * 8 + ( x & 7 ) ] );
					p[1] = JA_RangeLimit( blk[4][ci] );
					p[2] = JA_RangeLimit( blk[5][ci] );
					p[3] = 255;
				}
			}
		}
	}
	return !r.error;
}

static const short jaIdctRowA[32] = { 16384, 21407, 16384, 8867, 16384, -8867, 16384, -21407, 16384, 8867, -16384, -21407, -16384, 21407, 16384, -8867, 22725, 19266, 19266, -4520, 12873, -22725, 4520, -12873, 12873, 4520, -22725, -12873, 4520, 19266, 19266, -22725 };
static const short jaIdctRowB[32] = { 22725, 29692, 22725, 12299, 22725, -12299, 22725, -29692, 22725, 12299, -22725, -29692, -22725, 29692, 22725, -12299, 31521, 26722, 26722, -6270, 17855, -31521, 6270, -17855, 17855, 6270, -31521, -17855, 6270, 26722, 26722, -31521 };
static const short jaIdctRowC[32] = { 21407, 27969, 21407, 11585, 21407, -11585, 21407, -27969, 21407, 11585, -21407, -27969, -21407, 27969, 21407, -11585, 29692, 25172, 25172, -5906, 16819, -29692, 5906, -16819, 16819, 5906, -29692, -16819, 5906, 25172, 25172, -29692 };
static const short jaIdctRowD[32] = { 19266, 25172, 19266, 10426, 19266, -10426, 19266, -25172, 19266, 10426, -19266, -25172, -19266, 25172, 19266, -10426, 26722, 22654, 22654, -5315, 15137, -26722, 5315, -15137, 15137, 5315, -26722, -15137, 5315, 22654, 22654, -26722 };
static const short *jaIdctRowTab[8] = { jaIdctRowA, jaIdctRowB, jaIdctRowC, jaIdctRowD, jaIdctRowA, jaIdctRowD, jaIdctRowC, jaIdctRowB };
static const int jaIdctRounder[8] = { 65536, 2901, 2260, 1704, 1024, 455, 512, 374 };

static inline short JA_Sat16( int v ) {
	return (short)( v < -32768 ? -32768 : ( v > 32767 ? 32767 : v ) );
}
static inline short JA_AddS( short a, short b ) {
	return JA_Sat16( a + b );
}
static inline short JA_SubS( short a, short b ) {
	return JA_Sat16( a - b );
}
static inline short JA_MulHi( short a, short b ) {
	return (short)( ( (int)a * (int)b ) >> 16 );
}

static void JA_InverseDctSSE2( const short *in, const unsigned short *q, short *out ) {
	short t[8][8];
	for ( int row = 0; row < 8; row++ ) {
		const short *T = jaIdctRowTab[row];
		short x[8];
		for ( int k = 0; k < 8; k++ ) {
			x[k] = (short)( in[row * 8 + k] * q[row * 8 + k] );
		}
		for ( int i = 0; i < 4; i++ ) {
			const int a = (int)( (unsigned int)( x[0] * T[2 * i] + x[2] * T[2 * i + 1] ) + (unsigned int)jaIdctRounder[row]
				+ (unsigned int)( x[4] * T[8 + 2 * i] + x[6] * T[8 + 2 * i + 1] ) );
			const int b = (int)( (unsigned int)( x[5] * T[24 + 2 * i] + x[7] * T[24 + 2 * i + 1] )
				+ (unsigned int)( x[1] * T[16 + 2 * i] + x[3] * T[16 + 2 * i + 1] ) );
			t[row][i] = JA_Sat16( (int)( (unsigned int)a + (unsigned int)b ) >> 11 );
			t[row][7 - i] = JA_Sat16( (int)( (unsigned int)a - (unsigned int)b ) >> 11 );
		}
	}
	const short C1 = 13036, C2 = 27146, C3 = -21746, C4 = -19195;
	for ( int c = 0; c < 8; c++ ) {
		const short r0 = t[0][c], r1 = t[1][c], r2 = t[2][c], r3 = t[3][c], r4 = t[4][c], r5 = t[5][c], r6 = t[6][c], r7 = t[7][c];
		short x0 = JA_MulHi( r5, C3 );
		short x1 = JA_AddS( JA_MulHi( C3, r3 ), r3 );
		short x4 = JA_MulHi( r7, C1 );
		short x5 = JA_SubS( JA_MulHi( C1, r1 ), r7 );
		short x6 = x5;
		x4 = JA_AddS( x4, r1 );
		x0 = JA_AddS( x0, r5 );
		x0 = JA_AddS( x0, r3 );
		short x2 = JA_SubS( r5, x1 );
		x1 = x0;
		short x7 = JA_MulHi( r6, C2 );
		short x3 = JA_MulHi( C2, r2 );
		x0 = JA_AddS( x0, x4 );
		x4 = JA_SubS( x4, x1 );
		const short tmp7 = x0;
		x5 = JA_SubS( x5, x2 );
		x6 = JA_AddS( x6, x2 );
		const short tmp3 = x6;
		x1 = x4;
		x4 = JA_AddS( x4, x5 );
		x1 = JA_SubS( x1, x5 );
		x7 = JA_AddS( x7, r2 );
		x3 = JA_SubS( x3, r6 );
		x6 = r0;
		x0 = JA_MulHi( C4, x1 );
		x5 = JA_AddS( r4, x6 );
		x6 = JA_SubS( x6, r4 );
		x2 = JA_MulHi( C4, x4 );
		x4 = JA_AddS( x4, x2 );
		x2 = JA_SubS( x5, x7 );
		x0 = JA_AddS( x0, x1 );
		x5 = JA_AddS( x5, x7 );
		x1 = x6;
		out[0 * 8 + c] = JA_AddS( tmp7, x5 ) >> 6;
		x6 = JA_AddS( x6, x3 );
		x1 = JA_SubS( x1, x3 );
		x7 = x1;
		x3 = x6;
		out[1 * 8 + c] = JA_AddS( x6, x4 ) >> 6;
		out[2 * 8 + c] = JA_AddS( x1, x0 ) >> 6;
		out[5 * 8 + c] = JA_SubS( x7, x0 ) >> 6;
		out[7 * 8 + c] = JA_SubS( x5, tmp7 ) >> 6;
		out[6 * 8 + c] = JA_SubS( x3, x4 ) >> 6;
		out[3 * 8 + c] = JA_AddS( tmp3, x2 ) >> 6;
		out[4 * 8 + c] = JA_SubS( x2, tmp3 ) >> 6;
	}
}

static inline byte JA_SatU8( short v ) {
	return (byte)( v < 0 ? 0 : ( v > 255 ? 255 : v ) );
}

bool jaMegaEncoder::DecodeRGBA( const byte *data, int size, int w, int h, bool alpha, byte *rgba ) {
	static jaHuffDecode_t hydc, hyac, hcdc, hcac;
	static bool init = false;
	if ( !init ) {
		JA_InitHuffDecode( hydc, jaBitsYDC, jaValsDC );
		JA_InitHuffDecode( hyac, jaBitsYAC, jaValsYAC );
		JA_InitHuffDecode( hcdc, jaBitsCDC, jaValsDC );
		JA_InitHuffDecode( hcac, jaBitsCAC, jaValsCAC );
		init = true;
	}
	jaMegaBitReader r;
	r.data = data;
	r.size = size;
	r.pos = 0;
	r.buffer = 0;
	r.count = 0;
	r.error = false;
	int dcY = 0, dcCo = 0, dcCg = 0, dcA = 0;
	short coef[64], blk[10][64];
	for ( int my = 0; my < h; my += 16 ) {
		for ( int mx = 0; mx < w; mx += 16 ) {
			for ( int i = 0; i < 4; i++ ) {
				JA_DecodeCoefs( r, hydc, hyac, dcY, coef );
				JA_InverseDctSSE2( coef, quantY, blk[i] );
			}
			JA_DecodeCoefs( r, hcdc, hcac, dcCo, coef );
			JA_InverseDctSSE2( coef, quantC, blk[4] );
			JA_DecodeCoefs( r, hcdc, hcac, dcCg, coef );
			JA_InverseDctSSE2( coef, quantC, blk[5] );
			if ( alpha ) {
				for ( int i = 0; i < 4; i++ ) {
					JA_DecodeCoefs( r, hydc, hyac, dcA, coef );
					JA_InverseDctSSE2( coef, quantA, blk[6 + i] );
				}
			}
			for ( int y = 0; y < 16; y++ ) {
				for ( int x = 0; x < 16; x++ ) {
					const int b = ( ( y >> 3 ) << 1 ) + ( x >> 3 );
					const int yi = ( y & 7 ) * 8 + ( x & 7 );
					const int ci = ( y >> 1 ) * 8 + ( x >> 1 );
					const short co = blk[4][ci], cg = blk[5][ci];
					const short Y = JA_AddS( blk[b][yi], 128 );
					byte *p = rgba + ( ( my + y ) * w + mx + x ) * 4;
					p[0] = JA_SatU8( JA_AddS( JA_SubS( co, cg ), Y ) );
					p[1] = JA_SatU8( JA_AddS( cg, Y ) );
					p[2] = JA_SatU8( JA_SubS( Y, JA_AddS( co, cg ) ) );
					p[3] = alpha ? JA_SatU8( JA_AddS( blk[6 + b][yi], 128 ) ) : 255;
				}
			}
		}
	}
	return !r.error;
}

