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
#include "framework/FileSystem.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/Image.h"

#include <thread>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <atomic>

static idCVar r_megaTextureSize( "r_megaTextureSize", "4096", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "maximum size of the decoded ETQW megatexture level used for terrain, needs vid_restart or reloadImages", 256, 16384 );

static const int	MEGA_MAGIC			= 1095189837;
static const int	MEGA_TILE_SIZE		= 128;
static const int	MEGA_MAX_LEVELS		= 16;

enum {
	MEGA_FORMAT_NONE	= 0,
	MEGA_FORMAT_RGB		= 1,
	MEGA_FORMAT_RGBA	= 2,
	MEGA_FORMAT_LUM		= 3
};

static const byte megaZigZag[64] = {
	0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
	12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
	58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

static const byte megaLuminanceQuant[64] = {
	16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55,
	14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
	18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92,
	49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99
};

static const byte megaChrominanceQuant[64] = {
	17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99,
	24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
	99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
	99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99
};

static const byte megaBitsYDC[17] = { 0, 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 };
static const byte megaBitsCDC[17] = { 0, 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0 };
static const byte megaValuesDC[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };

static const byte megaBitsYAC[17] = { 0, 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125 };
static const byte megaValuesYAC[162] = {
	0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
	0x22,0x71,0x14,0x32,0x81,0x91,0xA1,0x08,0x23,0x42,0xB1,0xC1,0x15,0x52,0xD1,0xF0,
	0x24,0x33,0x62,0x72,0x82,0x09,0x0A,0x16,0x17,0x18,0x19,0x1A,0x25,0x26,0x27,0x28,
	0x29,0x2A,0x34,0x35,0x36,0x37,0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
	0x4A,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5A,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
	0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
	0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,0xA4,0xA5,0xA6,0xA7,
	0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,0xB5,0xB6,0xB7,0xB8,0xB9,0xBA,0xC2,0xC3,0xC4,0xC5,
	0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,0xE1,0xE2,
	0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF1,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,
	0xF9,0xFA
};

static const byte megaBitsCAC[17] = { 0, 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 119 };
static const byte megaValuesCAC[162] = {
	0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,
	0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xA1,0xB1,0xC1,0x09,0x23,0x33,0x52,0xF0,
	0x15,0x62,0x72,0xD1,0x0A,0x16,0x24,0x34,0xE1,0x25,0xF1,0x17,0x18,0x19,0x1A,0x26,
	0x27,0x28,0x29,0x2A,0x35,0x36,0x37,0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,
	0x49,0x4A,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5A,0x63,0x64,0x65,0x66,0x67,0x68,
	0x69,0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x82,0x83,0x84,0x85,0x86,0x87,
	0x88,0x89,0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,0xA4,0xA5,
	0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,0xB5,0xB6,0xB7,0xB8,0xB9,0xBA,0xC2,0xC3,
	0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,
	0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,
	0xF9,0xFA
};

ID_INLINE static byte MegaClampByte( int v ) {
	return ( v < 0 ) ? 0 : ( ( v > 255 ) ? 255 : (byte)v );
}

class idMegaHuffman {
public:
	void			Init( const byte *bits, const byte *values );

	int				maxCode[17];
	int				valueOffset[17];
	byte			symbols[256];
};

void idMegaHuffman::Init( const byte *bits, const byte *values ) {
	int code = 0;
	int index = 0;
	for ( int length = 1; length <= 16; length++ ) {
		maxCode[length] = -1;
		valueOffset[length] = 0;
		if ( bits[length] ) {
			valueOffset[length] = index - code;
			for ( int i = 0; i < bits[length]; i++ ) {
				symbols[index] = values[index];
				index++;
				code++;
			}
			maxCode[length] = code - 1;
		}
		code <<= 1;
	}
}

class idMegaDctDecoder {
public:
					idMegaDctDecoder();

	void			SetQuality( const byte quality[3] );
	void			Begin( const byte *data, int size );
	bool			Failed() const { return error; }

	bool			DecodeColorTile( byte *out, int stride, bool alpha );
	bool			DecodeLuminanceTile( byte *out, int stride );

private:
	int				GetBits( int count );
	int				DecodeSymbol( const idMegaHuffman &table );
	void			DecodeBlock( const idMegaHuffman &dc, const idMegaHuffman &ac, int &lastDC, const float *quant, short *out );

	const byte *	data;
	int				dataSize;
	int				dataOffset;
	unsigned int	bitBuffer;
	int				bitCount;
	bool			error;

	float			quantY[64];
	float			quantC[64];
	float			quantA[64];
	float			basis[8][8];

	idMegaHuffman	huffYDC;
	idMegaHuffman	huffYAC;
	idMegaHuffman	huffCDC;
	idMegaHuffman	huffCAC;
};

idMegaDctDecoder::idMegaDctDecoder() {
	huffYDC.Init( megaBitsYDC, megaValuesDC );
	huffYAC.Init( megaBitsYAC, megaValuesYAC );
	huffCDC.Init( megaBitsCDC, megaValuesDC );
	huffCAC.Init( megaBitsCAC, megaValuesCAC );

	for ( int f = 0; f < 8; f++ ) {
		const float scale = ( f == 0 ) ? idMath::SQRT_1OVER2 : 1.0f;
		for ( int p = 0; p < 8; p++ ) {
			basis[f][p] = scale * idMath::Cos( ( 2 * p + 1 ) * f * idMath::PI / 16.0f );
		}
	}
	data = NULL;
	dataSize = dataOffset = 0;
	bitBuffer = 0;
	bitCount = 0;
	error = false;
	const byte defaultQuality[3] = { 75, 75, 75 };
	SetQuality( defaultQuality );
}

static void MegaScaleQuant( float *out, const byte *standard, int quality ) {
	int scale;
	if ( quality <= 0 ) {
		scale = 5000;
	} else if ( quality >= 100 ) {
		scale = 0;
	} else if ( quality < 50 ) {
		scale = 5000 / quality;
	} else {
		scale = 2 * ( 100 - quality );
	}
	for ( int i = 0; i < 64; i++ ) {
		out[i] = (float)idMath::ClampInt( 1, 255, standard[i] * scale / 100 );
	}
}

void idMegaDctDecoder::SetQuality( const byte quality[3] ) {
	MegaScaleQuant( quantY, megaLuminanceQuant, quality[0] );
	MegaScaleQuant( quantC, megaChrominanceQuant, quality[1] );
	MegaScaleQuant( quantA, megaLuminanceQuant, quality[2] );
}

void idMegaDctDecoder::Begin( const byte *d, int size ) {
	data = d;
	dataSize = size;
	dataOffset = 0;
	bitBuffer = 0;
	bitCount = 0;
	error = false;
}

ID_INLINE int idMegaDctDecoder::GetBits( int count ) {
	if ( count == 0 ) {
		return 0;
	}
	while ( bitCount < count ) {
		if ( dataOffset < dataSize ) {
			bitBuffer = ( bitBuffer << 8 ) | data[dataOffset++];
		} else {
			bitBuffer <<= 8;
			error = true;
		}
		bitCount += 8;
	}
	bitCount -= count;
	return ( bitBuffer >> bitCount ) & ( ( 1u << count ) - 1u );
}

ID_INLINE int idMegaDctDecoder::DecodeSymbol( const idMegaHuffman &table ) {
	int code = 0;
	for ( int length = 1; length <= 16; length++ ) {
		code = ( code << 1 ) | GetBits( 1 );
		if ( code <= table.maxCode[length] ) {
			return table.symbols[ ( code + table.valueOffset[length] ) & 255 ];
		}
	}
	error = true;
	return 0;
}

static ID_INLINE int MegaExtend( int value, int category ) {
	if ( category == 0 ) {
		return 0;
	}
	return ( value < ( 1 << ( category - 1 ) ) ) ? value + 1 - ( 1 << category ) : value;
}

void idMegaDctDecoder::DecodeBlock( const idMegaHuffman &dc, const idMegaHuffman &ac, int &lastDC, const float *quant, short *out ) {
	float coef[64];
	float temp[64];

	memset( coef, 0, sizeof( coef ) );

	int category = DecodeSymbol( dc );
	lastDC += MegaExtend( GetBits( category ), category );
	coef[0] = lastDC * quant[0];

	for ( int k = 1; k < 64; ) {
		const int symbol = DecodeSymbol( ac );
		const int run = symbol >> 4;
		category = symbol & 15;
		if ( category == 0 ) {
			if ( run != 15 ) {
				break;
			}
			k += 16;
			continue;
		}
		k += run;
		if ( k >= 64 ) {
			error = true;
			break;
		}
		const int z = megaZigZag[k];
		coef[z] = MegaExtend( GetBits( category ), category ) * quant[z];
		k++;
	}

	for ( int v = 0; v < 8; v++ ) {
		const float *row = &coef[v * 8];
		for ( int x = 0; x < 8; x++ ) {
			float sum = 0.0f;
			for ( int u = 0; u < 8; u++ ) {
				sum += basis[u][x] * row[u];
			}
			temp[v * 8 + x] = sum;
		}
	}
	for ( int y = 0; y < 8; y++ ) {
		for ( int x = 0; x < 8; x++ ) {
			float sum = 0.0f;
			for ( int v = 0; v < 8; v++ ) {
				sum += basis[v][y] * temp[v * 8 + x];
			}
			out[y * 8 + x] = (short)idMath::FtoiFast( floorf( sum * 0.25f + 0.5f ) );
		}
	}
}

bool idMegaDctDecoder::DecodeColorTile( byte *out, int stride, bool alpha ) {
	int dcY = 0, dcCo = 0, dcCg = 0, dcA = 0;
	short blocks[10][64];

	for ( int my = 0; my < MEGA_TILE_SIZE; my += 16 ) {
		for ( int mx = 0; mx < MEGA_TILE_SIZE; mx += 16 ) {
			for ( int i = 0; i < 4; i++ ) {
				DecodeBlock( huffYDC, huffYAC, dcY, quantY, blocks[i] );
			}
			DecodeBlock( huffCDC, huffCAC, dcCo, quantC, blocks[4] );
			DecodeBlock( huffCDC, huffCAC, dcCg, quantC, blocks[5] );
			if ( alpha ) {
				for ( int i = 0; i < 4; i++ ) {
					DecodeBlock( huffYDC, huffYAC, dcA, quantA, blocks[6 + i] );
				}
			}
			if ( error ) {
				return false;
			}
			for ( int y = 0; y < 16; y++ ) {
				byte *pixel = out + ( my + y ) * stride + mx * 4;
				for ( int x = 0; x < 16; x++, pixel += 4 ) {
					const int b = ( ( y >> 3 ) << 1 ) + ( x >> 3 );
					const int yi = ( y & 7 ) * 8 + ( x & 7 );
					const int ci = ( y >> 1 ) * 8 + ( x >> 1 );
					pixel[0] = MegaClampByte( blocks[b][yi] + 128 );
					pixel[1] = MegaClampByte( blocks[4][ci] + 128 );
					pixel[2] = MegaClampByte( blocks[5][ci] + 128 );
					pixel[3] = alpha ? MegaClampByte( blocks[6 + b][yi] + 128 ) : 255;
				}
			}
		}
	}
	return true;
}

bool idMegaDctDecoder::DecodeLuminanceTile( byte *out, int stride ) {
	int dcY = 0;
	short block[64];

	for ( int by = 0; by < MEGA_TILE_SIZE; by += 8 ) {
		for ( int bx = 0; bx < MEGA_TILE_SIZE; bx += 8 ) {
			DecodeBlock( huffYDC, huffYAC, dcY, quantY, block );
			if ( error ) {
				return false;
			}
			for ( int y = 0; y < 8; y++ ) {
				byte *pixel = out + ( by + y ) * stride + bx * 4;
				for ( int x = 0; x < 8; x++, pixel += 4 ) {
					pixel[0] = MegaClampByte( pixel[0] + block[y * 8 + x] + 128 );
				}
			}
		}
	}
	return true;
}

class idMegaTextureFile {
public:
					idMegaTextureFile();
					~idMegaTextureFile();

	bool			Open( const char *fileName );
	int				NumLevels() const { return numLevels; }
	int				LevelSize( int level ) const { return resolution >> level; }
	int				LevelFormat( int level ) const { return levelFormat[level]; }

	byte *			DecodeLevel( int level );

	bool			DecodeTile( int level, int tx, int ty, byte *out, const byte *parent );

	const char *	GetName() const { return name.c_str(); }

private:
	bool			ReadTile( int tileNum );
	void			UpsampleQuadrant( const byte *src, int srcStride, byte *dst, int dstStride );

	idFile *		file;
	idStr			name;
	int				resolution;
	int				numLevels;
	int				levelFormat[MEGA_MAX_LEVELS];
	int				levelTileBase[MEGA_MAX_LEVELS];
	idList<int>		tileOffsets;
	idList<int>		tileSizes;
	idList<byte>	tileBuffer;
	idMegaDctDecoder decoder;
	int				badTiles;
};

idMegaTextureFile::idMegaTextureFile() {
	file = NULL;
	resolution = 0;
	numLevels = 0;
	badTiles = 0;
}

idMegaTextureFile::~idMegaTextureFile() {
	if ( file ) {
		fileSystem->CloseFile( file );
	}
}

bool idMegaTextureFile::Open( const char *fileName ) {
	int header[4];

	name = fileName;
	file = fileSystem->OpenFileRead( fileName );
	if ( !file ) {
		return false;
	}
	if ( file->Read( header, sizeof( header ) ) != sizeof( header ) ) {
		common->Warning( "megatexture '%s' is truncated", fileName );
		return false;
	}
	for ( int i = 0; i < 4; i++ ) {
		header[i] = LittleInt( header[i] );
	}
	const int version = header[1];
	resolution = header[2];
	if ( header[0] != MEGA_MAGIC || ( version != 8 && version != 9 ) ) {
		common->Warning( "megatexture '%s' has a bad header (magic %d, version %d)", fileName, header[0], version );
		return false;
	}
	if ( resolution < 2048 || ( resolution & ( resolution - 1 ) ) != 0 ) {
		common->Warning( "megatexture '%s' has a bad resolution %d", fileName, resolution );
		return false;
	}

	numLevels = 1;
	for ( int r = resolution / 2048; r > 1; r >>= 1 ) {
		numLevels++;
	}
	if ( numLevels > MEGA_MAX_LEVELS ) {
		return false;
	}

	int maxSizes[MEGA_MAX_LEVELS];
	file->Read( levelFormat, numLevels * sizeof( int ) );
	file->Read( maxSizes, ( version == 8 ? 1 : numLevels ) * sizeof( int ) );

	int total = 0;
	for ( int i = 0; i < numLevels; i++ ) {
		levelFormat[i] = LittleInt( levelFormat[i] );
		levelTileBase[i] = total;
		const int tilesPerAxis = ( resolution >> i ) / MEGA_TILE_SIZE;
		total += tilesPerAxis * tilesPerAxis;
	}

	idList<int> index;
	index.SetNum( total * 2 );
	if ( file->Read( index.Ptr(), total * 2 * sizeof( int ) ) != total * 2 * (int)sizeof( int ) ) {
		common->Warning( "megatexture '%s' has a truncated tile index", fileName );
		return false;
	}
	tileOffsets.SetNum( total );
	tileSizes.SetNum( total );
	const int length = file->Length();
	for ( int i = 0; i < total; i++ ) {
		tileOffsets[i] = LittleInt( index[i * 2 + 0] );
		tileSizes[i] = LittleInt( index[i * 2 + 1] );
		if ( tileOffsets[i] < 0 || tileSizes[i] < 0 || tileOffsets[i] + tileSizes[i] + 3 > length ) {
			tileSizes[i] = -1;
		}
	}
	return true;
}

bool idMegaTextureFile::ReadTile( int tileNum ) {
	const int size = tileSizes[tileNum];
	if ( size < 0 ) {
		return false;
	}
	tileBuffer.SetNum( size + 3, false );
	file->Seek( tileOffsets[tileNum], FS_SEEK_SET );
	if ( file->Read( tileBuffer.Ptr(), size + 3 ) != size + 3 ) {
		return false;
	}
	decoder.SetQuality( tileBuffer.Ptr() );
	decoder.Begin( tileBuffer.Ptr() + 3, size );
	return true;
}

static void MegaCubicWeights( float t, float a, float w[4] ) {
	const double T = t, A = a;
	const double ta = T * A, a2 = A + A;
	const double at2 = T * ta, at3 = T * at2;
	w[0] = (float)( ( ta - ( T * a2 ) * T ) + at3 );
	w[1] = (float)( ( 1.0 - ( ( A + 3.0 ) * T ) * T ) + ( ( ( A + 2.0 ) * T ) * T ) * T );
	w[2] = (float)( ( T * ( ( a2 + 3.0 ) * T ) - ta ) - ( ( ( A + 2.0 ) * T ) * T ) * T );
	w[3] = (float)( at2 - at3 );
}

void idMegaTextureFile::UpsampleQuadrant( const byte *src, int srcStride, byte *dst, int dstStride ) {
	static float table[4][16];
	static bool init = false;
	if ( !init ) {
		float wt[2][4];
		MegaCubicWeights( 0.8f, -0.75f, wt[0] );
		MegaCubicWeights( 0.2f, -0.75f, wt[1] );
		for ( int i = 0; i < 2; i++ ) {
			for ( int j = 0; j < 2; j++ ) {
				for ( int k = 0; k < 4; k++ ) {
					for ( int l = 0; l < 4; l++ ) {
						table[ ( i << 1 ) | j ][ k * 4 + l ] = (float)( (double)wt[i][k] * wt[j][l] );
					}
				}
			}
		}
		init = true;
	}
	const int n = MEGA_TILE_SIZE / 2;
	for ( int y = 0; y < n * 2; y++ ) {
		const int sy0 = ( ( y - 1 ) >> 1 ) - 1;
		byte *d = dst + (size_t)y * dstStride * 4;
		for ( int x = 0; x < n * 2; x++ ) {
			const float *T = table[ ( ( y & 1 ) << 1 ) | ( x & 1 ) ];
			const int sx = ( x - 1 ) >> 1;
			float sum[4] = { 0, 0, 0, 0 };
			for ( int k = 0; k < 4; k++ ) {
				const byte *row = src + (size_t)idMath::ClampInt( 0, n - 1, sy0 + k ) * srcStride * 4;
				for ( int l = 0; l < 4; l++ ) {
					const byte *p = row + idMath::ClampInt( 0, n - 1, sx - 1 + l ) * 4;
					for ( int c = 0; c < 4; c++ ) {
						sum[c] = (float)( (double)p[c] * T[k * 4 + l] + sum[c] );
					}
				}
			}
			for ( int c = 0; c < 4; c++ ) {
				const float v = sum[c] < 0.0f ? 0.0f : ( sum[c] > 255.0f ? 255.0f : sum[c] );
				d[x * 4 + c] = (byte)(int)v;
			}
		}
	}
}

byte *idMegaTextureFile::DecodeLevel( int level ) {
	const int size = LevelSize( level );
	const int tilesPerAxis = size / MEGA_TILE_SIZE;
	const int stride = size * 4;
	const int format = levelFormat[level];
	byte *pic;

	if ( format == MEGA_FORMAT_LUM ) {
		if ( level + 1 >= numLevels ) {
			return NULL;
		}
		byte *parent = DecodeLevel( level + 1 );
		if ( !parent ) {
			return NULL;
		}
		pic = (byte *)R_StaticAlloc( (size_t)size * size * 4 );
		const int half = MEGA_TILE_SIZE / 2;
		for ( int ty = 0; ty < tilesPerAxis; ty++ ) {
			for ( int tx = 0; tx < tilesPerAxis; tx++ ) {
				UpsampleQuadrant( parent + ( (size_t)ty * half * ( size / 2 ) + tx * half ) * 4, size / 2,
					pic + (size_t)ty * MEGA_TILE_SIZE * stride + tx * MEGA_TILE_SIZE * 4, size );
			}
		}
		R_StaticFree( parent );
	} else {
		pic = (byte *)R_StaticAlloc( (size_t)size * size * 4 );
	}

	for ( int ty = 0; ty < tilesPerAxis; ty++ ) {
		for ( int tx = 0; tx < tilesPerAxis; tx++ ) {
			byte *out = pic + (size_t)ty * MEGA_TILE_SIZE * stride + tx * MEGA_TILE_SIZE * 4;
			const int tileNum = levelTileBase[level] + ty * tilesPerAxis + tx;
			bool ok = ReadTile( tileNum );
			if ( ok ) {
				switch( format ) {
				case MEGA_FORMAT_RGB:
				case MEGA_FORMAT_RGBA:
					ok = decoder.DecodeColorTile( out, stride, format == MEGA_FORMAT_RGBA );
					break;
				case MEGA_FORMAT_LUM:
					ok = decoder.DecodeLuminanceTile( out, stride );
					break;
				default:
					ok = tileSizes[tileNum] >= MEGA_TILE_SIZE * MEGA_TILE_SIZE * 4;
					if ( ok ) {
						const byte *src = tileBuffer.Ptr() + 3;
						for ( int y = 0; y < MEGA_TILE_SIZE; y++ ) {
							for ( int x = 0; x < MEGA_TILE_SIZE; x++, src += 4 ) {
								byte *p = out + y * stride + x * 4;
								p[0] = MegaClampByte( ( src[0] + 2 * src[1] + src[2] + 2 ) >> 2 );
								p[1] = MegaClampByte( ( ( src[0] - src[2] ) >> 1 ) + 128 );
								p[2] = MegaClampByte( ( ( 2 * src[1] - src[0] - src[2] ) >> 2 ) + 128 );
								p[3] = src[3];
							}
						}
					}
					break;
				}
			}
			if ( !ok && format != MEGA_FORMAT_LUM ) {
				badTiles++;
				for ( int y = 0; y < MEGA_TILE_SIZE; y++ ) {
					for ( int x = 0; x < MEGA_TILE_SIZE; x++ ) {
						byte *p = out + y * stride + x * 4;
						p[0] = 128; p[1] = 128; p[2] = 128; p[3] = 255;
					}
				}
			} else if ( !ok ) {
				badTiles++;
			}
		}
	}
	if ( badTiles ) {
		common->Warning( "megatexture '%s': %d tiles failed to decode", name.c_str(), badTiles );
		badTiles = 0;
	}
	return pic;
}

bool idMegaTextureFile::DecodeTile( int level, int tx, int ty, byte *out, const byte *parent ) {
	const int size = LevelSize( level );
	const int tilesPerAxis = size / MEGA_TILE_SIZE;
	const int stride = MEGA_TILE_SIZE * 4;
	const int format = levelFormat[level];

	if ( tx < 0 || ty < 0 || tx >= tilesPerAxis || ty >= tilesPerAxis ) {
		return false;
	}

	if ( format == MEGA_FORMAT_LUM ) {
		if ( !parent ) {
			return false;
		}
		const int parentSize = size / 2;
		const int half = MEGA_TILE_SIZE / 2;
		UpsampleQuadrant( parent + ( (size_t)ty * half * parentSize + tx * half ) * 4, parentSize, out, MEGA_TILE_SIZE );
	}

	const int tileNum = levelTileBase[level] + ty * tilesPerAxis + tx;
	if ( !ReadTile( tileNum ) ) {
		return false;
	}
	switch( format ) {
	case MEGA_FORMAT_RGB:
	case MEGA_FORMAT_RGBA:
		return decoder.DecodeColorTile( out, stride, format == MEGA_FORMAT_RGBA );
	case MEGA_FORMAT_LUM:
		return decoder.DecodeLuminanceTile( out, stride );
	default:
		if ( tileSizes[tileNum] < MEGA_TILE_SIZE * MEGA_TILE_SIZE * 4 ) {
			return false;
		} else {
			const byte *src = tileBuffer.Ptr() + 3;
			for ( int i = 0; i < MEGA_TILE_SIZE * MEGA_TILE_SIZE; i++, src += 4 ) {
				byte *p = out + i * 4;
				p[0] = MegaClampByte( ( src[0] + 2 * src[1] + src[2] + 2 ) >> 2 );
				p[1] = MegaClampByte( ( ( src[0] - src[2] ) >> 1 ) + 128 );
				p[2] = MegaClampByte( ( ( 2 * src[1] - src[0] - src[2] ) >> 2 ) + 128 );
				p[3] = src[3];
			}
		}
		return true;
	}
}

void R_MegaTextureDump_f( const idCmdArgs &args ) {
	if ( args.Argc() < 4 ) {
		common->Printf( "usage: megaTextureDump <file.mega> <level> <out.tga>\n" );
		return;
	}
	idMegaTextureFile mega;
	if ( !mega.Open( args.Argv( 1 ) ) ) {
		common->Warning( "couldn't open megatexture '%s'", args.Argv( 1 ) );
		return;
	}
	const int level = atoi( args.Argv( 2 ) );
	if ( level < 0 || level >= mega.NumLevels() ) {
		common->Warning( "level %d out of range (%d levels)", level, mega.NumLevels() );
		return;
	}
	byte *data = mega.DecodeLevel( level );
	if ( !data ) {
		common->Warning( "couldn't decode level %d", level );
		return;
	}
	const int size = mega.LevelSize( level );
	for ( size_t i = 0; i < (size_t)size * size; i++ ) {
		byte *p = data + i * 4;
		const int y = p[0], co = p[1] - 128, cg = p[2] - 128;
		p[0] = MegaClampByte( y + co - cg );
		p[1] = MegaClampByte( y + cg );
		p[2] = MegaClampByte( y - co - cg );
	}
	R_WriteTGA( args.Argv( 3 ), data, size, size );
	R_StaticFree( data );
	common->Printf( "wrote %s (%dx%d)\n", args.Argv( 3 ), size, size );
}

static void R_MegaTextureBaseName( const char *megaName, idStr &base ) {
	base = megaName;
	base.BackSlashesToSlashes();
	base.StripFileExtension();
	if ( !base.Icmpn( "megatextures/", 13 ) ) {
		base = base.c_str() + 13;
	}
}

static void R_MegaTextureFileName( const char *megaName, idStr &fileName ) {
	idStr base;
	R_MegaTextureBaseName( megaName, base );
	fileName = "megatextures/";
	fileName += base;
	fileName += ".mega";
}

void R_MegaTextureImageName( const char *megaName, idStr &imageName ) {
	idStr base;
	R_MegaTextureBaseName( megaName, base );
	imageName = MEGATEXTURE_IMAGE_PREFIX;
	imageName += base;
}

void R_LoadMegaTextureImage( const char *imageName, byte **pic, int *width, int *height, ID_TIME_T *timestamp ) {
	idStr fileName;

	if ( pic ) {
		*pic = NULL;
	}
	R_MegaTextureFileName( imageName + strlen( MEGATEXTURE_IMAGE_PREFIX ), fileName );

	if ( timestamp ) {
		fileSystem->ReadFile( fileName, NULL, timestamp );
	}
	if ( !pic ) {
		return;
	}

	idMegaTextureFile mega;
	if ( !mega.Open( fileName ) ) {
		common->Warning( "couldn't load megatexture '%s'", fileName.c_str() );
		if ( timestamp ) {
			*timestamp = FILE_NOT_FOUND_TIMESTAMP;
		}
		return;
	}

	int maxSize = r_megaTextureSize.GetInteger();
	if ( glConfig.maxTextureSize > 0 && maxSize > glConfig.maxTextureSize ) {
		maxSize = glConfig.maxTextureSize;
	}
	int level = 0;
	while ( level < mega.NumLevels() - 1 && mega.LevelSize( level ) > maxSize ) {
		level++;
	}

	const int start = Sys_Milliseconds();
	byte *data = mega.DecodeLevel( level );
	if ( !data ) {
		common->Warning( "megatexture '%s': couldn't decode level %d", fileName.c_str(), level );
		return;
	}

	const int size = mega.LevelSize( level );
	const size_t numPixels = (size_t)size * size;
	for ( size_t i = 0; i < numPixels; i++ ) {
		byte *p = data + i * 4;
		const int y = p[0];
		const int co = p[1] - 128;
		const int cg = p[2] - 128;
		p[0] = MegaClampByte( y + co - cg );
		p[1] = MegaClampByte( y + cg );
		p[2] = MegaClampByte( y - co - cg );
	}

	common->Printf( "megatexture %s: level %d (%dx%d) decoded in %d msec\n", fileName.c_str(), level, size, size, Sys_Milliseconds() - start );

	*pic = data;
	if ( width ) {
		*width = size;
	}
	if ( height ) {
		*height = size;
	}
}

static idCVar r_megaTextureClip( "r_megaTextureClip", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "stream the finer ETQW megatexture levels around the viewer" );
static idCVar r_megaTextureClipThreads( "r_megaTextureClipThreads", "2", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "threads decoding the streamed megatexture tiles (map restart)", 1, 4 );
static idCVar r_megaTextureClipTiles( "r_megaTextureClipTiles", "4", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER, "megatexture tiles decoded per frame while streaming", 1, 256 );

static idCVar r_megaTextureDetail( "r_megaTextureDetail", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "draws the detail texture on the megatexture terrain" );
static idCVar r_megaTextureDetailRatio( "r_megaTextureDetailRatio", "4", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "detail texels per megatexture texel" );
static idCVar r_megaTextureDetailFade( "r_megaTextureDetailFade", "3000", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT, "distance at which the terrain detail texture has faded out" );
static idCVar r_megaTextureClipDebug( "r_megaTextureClipDebug", "0", CVAR_RENDERER | CVAR_BOOL, "tints the streamed megatexture windows red (coarse), green and blue (finest)" );

static const int	MEGA_CLIP_LEVELS	= 3;
static const int	MEGA_CLIP_TILES		= 16;
static const int	MEGA_CLIP_SIZE		= MEGA_CLIP_TILES * MEGA_TILE_SIZE;

static void R_MegaTextureAnisotropy( void ) {
	if ( glConfig.anisotropicAvailable ) {
		qglTexParameterf( GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, Min( 16.0f, glConfig.maxTextureAnisotropy ) );
	}
}

static std::atomic<int> megaClipImageGeneration[MEGA_CLIP_LEVELS];

static void R_MegaClipImage( idImage *image ) {
	const int index = image->imgName[ image->imgName.Length() - 1 ] - '0';
	if ( index >= 0 && index < MEGA_CLIP_LEVELS ) {
		megaClipImageGeneration[index]++;
	}
	byte *data = (byte *)R_StaticAlloc( MEGA_CLIP_SIZE * MEGA_CLIP_SIZE * 4 );
	memset( data, 0, MEGA_CLIP_SIZE * MEGA_CLIP_SIZE * 4 );
	image->GenerateImage( data, MEGA_CLIP_SIZE, MEGA_CLIP_SIZE, TF_DEFAULT, false, TR_REPEAT, TD_HIGH_QUALITY );
	R_StaticFree( data );
}

class idMegaClipETQW {
public:
					idMegaClipETQW();
					~idMegaClipETQW();

	void			Preload( idImage *baseImage );
	void			FrontEnd( viewDef_t *view, idImage *baseImage );
	void			Bind( const viewDef_t *view, idImage *baseImage );
	void			Unbind();
	void			Clear();

private:
	struct clipLevel_t {
		int			level;
		int			tilesPerAxis;
		idImage *	image;
		int			imageGeneration;
		int			slotTile[MEGA_CLIP_TILES * MEGA_CLIP_TILES];
		int			x0, y0;
		int			vx0, vy0, vx1, vy1;
	};

	bool			Open( const char *fileName );
	void			Update( const idVec2 &center );
	byte *			DecodeTile( int worker, int level, int tx, int ty );
	void			UploadTile( clipLevel_t &cl, int tx, int ty, byte *data );
	idVec2			ViewCenter( const viewDef_t *view ) const;

	struct tileJob_t {
		int			clipIndex;
		int			tx, ty;
		int			generation;
		byte *		data;
	};
	void			StartWorker();
	void			StopWorker();
	void			WorkerThread( int worker );
	bool			RequestTile( int clipIndex, int tx, int ty );

	static const int MAX_WORKERS = 4;
	std::thread		workers[MAX_WORKERS];
	idMegaTextureFile *workerFiles[MAX_WORKERS];
	int				numWorkers;
	bool			workerRunning;
	bool			workerQuit;
	int				busyWorkers;
	std::mutex		jobMutex;
	std::condition_variable jobCond;
	std::deque<tileJob_t> jobs;
	std::deque<tileJob_t> done;
	int				generation;
	int				requested[MEGA_CLIP_LEVELS][MEGA_CLIP_TILES * MEGA_CLIP_TILES];

	idStr			fileName;
	idImage *		preloaded;
	idMegaTextureFile *file;
	bool			failed;
	int				numClipLevels;
	clipLevel_t		clip[MEGA_CLIP_LEVELS];
	byte *			parent;
	int				parentLevel;
	int				lastFrame;
	idVec2			lastCenter;
	idImage *		detailImage;
	idImage *		detailMaskImage;
};

static idMegaClipETQW megaClip;

idMegaClipETQW::idMegaClipETQW() {
	file = NULL;
	parent = NULL;
	preloaded = NULL;
	failed = false;
	numClipLevels = 0;
	parentLevel = -1;
	lastFrame = -1;
	lastCenter.Zero();
	memset( clip, 0, sizeof( clip ) );
	detailImage = detailMaskImage = NULL;
	workerRunning = false;
	workerQuit = false;
	busyWorkers = 0;
	numWorkers = 0;
	generation = 0;
	memset( requested, -1, sizeof( requested ) );
}

idMegaClipETQW::~idMegaClipETQW() {
}

void idMegaClipETQW::Clear() {
	StopWorker();
	delete file;
	file = NULL;
	if ( parent ) {
		R_StaticFree( parent );
		parent = NULL;
	}
	fileName.Clear();
	preloaded = NULL;
	failed = false;
	numClipLevels = 0;
	lastFrame = -1;
	detailImage = detailMaskImage = NULL;
}

bool idMegaClipETQW::Open( const char *name ) {
	Clear();
	fileName = name;

	idStr base = name;
	base.StripFileExtension();
	detailImage = globalImages->ImageFromFile( base + "_detail", TF_DEFAULT, false, TR_REPEAT, TD_HIGH_QUALITY );
	detailMaskImage = globalImages->ImageFromFile( base + "_detailmask", TF_DEFAULT, false, TR_CLAMP, TD_HIGH_QUALITY );

	file = new idMegaTextureFile;
	if ( !file->Open( name ) ) {
		failed = true;
		return false;
	}

	int maxSize = r_megaTextureSize.GetInteger();
	if ( glConfig.maxTextureSize > 0 && maxSize > glConfig.maxTextureSize ) {
		maxSize = glConfig.maxTextureSize;
	}
	int baseLevel = 0;
	while ( baseLevel < file->NumLevels() - 1 && file->LevelSize( baseLevel ) > maxSize ) {
		baseLevel++;
	}

	numClipLevels = Min( baseLevel, MEGA_CLIP_LEVELS );
	for ( int i = 0; i < numClipLevels; i++ ) {
		clipLevel_t &cl = clip[i];
		cl.level = baseLevel - 1 - i;
		cl.tilesPerAxis = file->LevelSize( cl.level ) / MEGA_TILE_SIZE;
		cl.image = globalImages->ImageFromFunction( va( "_megaClip%d", i ), R_MegaClipImage );
		cl.imageGeneration = -1;
		cl.x0 = cl.y0 = 0;
		cl.vx0 = cl.vy0 = cl.vx1 = cl.vy1 = 0;
		for ( int j = 0; j < MEGA_CLIP_TILES * MEGA_CLIP_TILES; j++ ) {
			cl.slotTile[j] = -1;
		}
	}

	parentLevel = -1;
	for ( int i = 0; i < numClipLevels; i++ ) {
		if ( file->LevelFormat( clip[i].level ) == MEGA_FORMAT_LUM ) {
			if ( clip[i].level + 1 != baseLevel ) {
				common->Warning( "megatexture '%s': luminance level %d is not supported", name, clip[i].level );
				for ( int j = 0; j <= i; j++ ) {
					clip[j].tilesPerAxis = 0;
				}
				continue;
			}
			const int start = Sys_Milliseconds();
			parent = file->DecodeLevel( baseLevel );
			parentLevel = baseLevel;
			common->Printf( "megatexture %s: parent level %d decoded in %d msec\n", name, baseLevel, Sys_Milliseconds() - start );
		}
	}
	StartWorker();
	return true;
}

void idMegaClipETQW::StartWorker() {
	if ( workerRunning ) {
		return;
	}
	workerQuit = false;
	busyWorkers = 0;
	numWorkers = 0;
	generation++;
	memset( requested, -1, sizeof( requested ) );
	workerFiles[0] = file;
	numWorkers = 1;
	const int wanted = idMath::ClampInt( 1, MAX_WORKERS, r_megaTextureClipThreads.GetInteger() );
	while ( numWorkers < wanted ) {
		idMegaTextureFile *f = new idMegaTextureFile;
		if ( !f->Open( fileName ) ) {
			delete f;
			break;
		}
		workerFiles[numWorkers++] = f;
	}
	for ( int i = 0; i < numWorkers; i++ ) {
		workers[i] = std::thread( [this, i]() { WorkerThread( i ); } );
	}
	workerRunning = true;
}

void idMegaClipETQW::StopWorker() {
	if ( !workerRunning ) {
		return;
	}
	{
		std::unique_lock<std::mutex> lock( jobMutex );
		jobs.clear();
		workerQuit = true;
		jobCond.notify_all();
	}
	for ( int i = 0; i < numWorkers; i++ ) {
		workers[i].join();
		if ( i > 0 ) {
			delete workerFiles[i];
		}
		workerFiles[i] = NULL;
	}
	numWorkers = 0;
	busyWorkers = 0;
	workerRunning = false;
	for ( size_t i = 0; i < done.size(); i++ ) {
		free( done[i].data );
	}
	done.clear();
	generation++;
	memset( requested, -1, sizeof( requested ) );
}

void idMegaClipETQW::WorkerThread( int worker ) {
	std::unique_lock<std::mutex> lock( jobMutex );
	while ( 1 ) {
		jobCond.wait( lock, [this]() { return workerQuit || !jobs.empty(); } );
		if ( workerQuit ) {
			break;
		}
		tileJob_t job = jobs.front();
		jobs.pop_front();
		busyWorkers++;
		lock.unlock();

		job.data = DecodeTile( worker, clip[job.clipIndex].level, job.tx, job.ty );

		lock.lock();
		busyWorkers--;
		done.push_back( job );
	}
}

bool idMegaClipETQW::RequestTile( int clipIndex, int tx, int ty ) {
	const int slot = ( ty & ( MEGA_CLIP_TILES - 1 ) ) * MEGA_CLIP_TILES + ( tx & ( MEGA_CLIP_TILES - 1 ) );
	const int key = tx | ( ty << 16 );
	if ( requested[clipIndex][slot] == key ) {
		return false;
	}
	tileJob_t job;
	job.clipIndex = clipIndex;
	job.tx = tx;
	job.ty = ty;
	job.generation = generation;
	job.data = NULL;
	{
		std::unique_lock<std::mutex> lock( jobMutex );
		jobs.push_back( job );
		jobCond.notify_one();
	}
	requested[clipIndex][slot] = key;
	return true;
}

idVec2 idMegaClipETQW::ViewCenter( const viewDef_t *view ) const {
	const idRenderWorldLocal *world = view->renderWorld;
	const idVec3 &origin = view->renderView.vieworg;
	idVec2 center( 0.5f, 0.5f );
	if ( !world || world->megaTextureGridWidth < 2 || world->megaTextureGridHeight < 2 ) {
		return center;
	}
	const idBounds &b = world->megaTextureBounds;
	const float width = b[1][0] - b[0][0];
	const float height = b[1][1] - b[0][1];
	if ( width <= 0.0f || height <= 0.0f ) {
		return center;
	}
	const int gw = world->megaTextureGridWidth;
	const int gh = world->megaTextureGridHeight;
	const float gx = idMath::ClampFloat( 0.0f, gw - 1.0f, ( origin[0] - b[0][0] ) * ( gw - 1 ) / width );
	const float gy = idMath::ClampFloat( 0.0f, gh - 1.0f, ( origin[1] - b[0][1] ) * ( gh - 1 ) / height );
	const int x0 = idMath::FtoiFast( gx );
	const int y0 = idMath::FtoiFast( gy );
	const int x1 = Min( x0 + 1, gw - 1 );
	const int y1 = Min( y0 + 1, gh - 1 );
	const float fx = gx - x0;
	const float fy = gy - y0;
	const idVec2 &p00 = world->megaTextureGrid[y0 * gw + x0];
	const idVec2 &p10 = world->megaTextureGrid[y0 * gw + x1];
	const idVec2 &p01 = world->megaTextureGrid[y1 * gw + x0];
	const idVec2 &p11 = world->megaTextureGrid[y1 * gw + x1];
	center[0] = 0.5f * ( ( p00[0] * ( 1.0f - fx ) + p10[0] * fx ) + ( p01[0] * ( 1.0f - fx ) + p11[0] * fx ) );
	center[1] = 0.5f * ( ( p00[1] * ( 1.0f - fy ) + p01[1] * fy ) + ( p10[1] * ( 1.0f - fy ) + p11[1] * fy ) );
	return center;
}

byte *idMegaClipETQW::DecodeTile( int worker, int level, int tx, int ty ) {
	int total = 0;
	for ( int size = MEGA_TILE_SIZE; size >= 1; size >>= 1 ) {
		total += size * size * 4;
	}
	byte *data = (byte *)malloc( total );
	byte *tile = data;

	if ( !workerFiles[worker]->DecodeTile( level, tx, ty, tile, parent ) ) {
		for ( int i = 0; i < MEGA_TILE_SIZE * MEGA_TILE_SIZE; i++ ) {
			tile[i * 4 + 0] = 128; tile[i * 4 + 1] = 128; tile[i * 4 + 2] = 128; tile[i * 4 + 3] = 255;
		}
	}

	for ( int i = 0; i < MEGA_TILE_SIZE * MEGA_TILE_SIZE; i++ ) {
		byte *p = tile + i * 4;
		const int y = p[0];
		const int co = p[1] - 128;
		const int cg = p[2] - 128;
		p[0] = MegaClampByte( y + co - cg );
		p[1] = MegaClampByte( y + cg );
		p[2] = MegaClampByte( y - co - cg );
		p[3] = 255;
	}

	byte *src = tile;
	for ( int size = MEGA_TILE_SIZE / 2; size >= 1; size >>= 1 ) {
		const int srcSize = size * 2;
		byte *dst = src + srcSize * srcSize * 4;
		for ( int y = 0; y < size; y++ ) {
			for ( int x = 0; x < size; x++ ) {
				const byte *s0 = src + ( ( y * 2 ) * srcSize + x * 2 ) * 4;
				const byte *s1 = s0 + srcSize * 4;
				byte *d = dst + ( y * size + x ) * 4;
				for ( int c = 0; c < 4; c++ ) {
					d[c] = ( s0[c] + s0[4 + c] + s1[c] + s1[4 + c] + 2 ) >> 2;
				}
			}
		}
		src = dst;
	}
	return data;
}

void idMegaClipETQW::UploadTile( clipLevel_t &cl, int tx, int ty, byte *data ) {
	const int sx = ( tx & ( MEGA_CLIP_TILES - 1 ) ) * MEGA_TILE_SIZE;
	const int sy = ( ty & ( MEGA_CLIP_TILES - 1 ) ) * MEGA_TILE_SIZE;
	idImage *image = cl.image;
	R_RunOnGLThread( [image, data, sx, sy]() {
		GL_SelectTexture( 0 );
		image->Bind();
		const byte *level = data;
		for ( int size = MEGA_TILE_SIZE, m = 0; size >= 1; size >>= 1, m++ ) {
			qglTexSubImage2D( GL_TEXTURE_2D, m, sx >> m, sy >> m, size, size, GL_RGBA, GL_UNSIGNED_BYTE, level );
			level += size * size * 4;
		}
		free( data );
	} );
	cl.slotTile[ ( ty & ( MEGA_CLIP_TILES - 1 ) ) * MEGA_CLIP_TILES + ( tx & ( MEGA_CLIP_TILES - 1 ) ) ] = tx | ( ty << 16 );
}

void idMegaClipETQW::Update( const idVec2 &center ) {
	std::deque<tileJob_t> finished;
	int outstanding;
	{
		std::unique_lock<std::mutex> lock( jobMutex );
		finished.swap( done );
		outstanding = (int)jobs.size() + busyWorkers;
	}
	for ( size_t i = 0; i < finished.size(); i++ ) {
		tileJob_t &job = finished[i];
		clipLevel_t &cl = clip[job.clipIndex];
		const int slot = ( job.ty & ( MEGA_CLIP_TILES - 1 ) ) * MEGA_CLIP_TILES + ( job.tx & ( MEGA_CLIP_TILES - 1 ) );
		const int key = job.tx | ( job.ty << 16 );
		const bool inWindow = job.tx >= cl.x0 && job.ty >= cl.y0 && job.tx < cl.x0 + MEGA_CLIP_TILES && job.ty < cl.y0 + MEGA_CLIP_TILES;
		if ( job.generation == generation && requested[job.clipIndex][slot] == key && inWindow && job.data ) {
			UploadTile( cl, job.tx, job.ty, job.data );
		} else {
			free( job.data );
		}
		if ( requested[job.clipIndex][slot] == key ) {
			requested[job.clipIndex][slot] = -1;
		}
	}

	{
		std::unique_lock<std::mutex> lock( jobMutex );
		for ( size_t i = 0; i < jobs.size(); ) {
			const tileJob_t &job = jobs[i];
			const clipLevel_t &cl = clip[job.clipIndex];
			const int slot = ( job.ty & ( MEGA_CLIP_TILES - 1 ) ) * MEGA_CLIP_TILES + ( job.tx & ( MEGA_CLIP_TILES - 1 ) );
			const int key = job.tx | ( job.ty << 16 );
			const bool inWindow = job.tx >= cl.x0 && job.ty >= cl.y0 && job.tx < cl.x0 + MEGA_CLIP_TILES && job.ty < cl.y0 + MEGA_CLIP_TILES;
			if ( job.generation == generation && requested[job.clipIndex][slot] == key && inWindow ) {
				i++;
				continue;
			}
			if ( requested[job.clipIndex][slot] == key ) {
				requested[job.clipIndex][slot] = -1;
			}
			jobs.erase( jobs.begin() + i );
			outstanding--;
		}
	}

	int budget = r_megaTextureClipTiles.GetInteger();
	const int maxOutstanding = 48;

	for ( int i = 0; i < numClipLevels; i++ ) {
		clipLevel_t &cl = clip[i];
		if ( cl.tilesPerAxis < MEGA_CLIP_TILES ) {
			continue;
		}
		const int imageGeneration = megaClipImageGeneration[i].load();
		if ( cl.imageGeneration != imageGeneration && cl.image->texnum != idImage::TEXTURE_NOT_LOADED ) {
			cl.imageGeneration = imageGeneration;
			for ( int j = 0; j < MEGA_CLIP_TILES * MEGA_CLIP_TILES; j++ ) {
				cl.slotTile[j] = -1;
			}
			cl.vx0 = cl.vy0 = cl.vx1 = cl.vy1 = 0;
		}

		const int cx = idMath::FtoiFast( center[0] * cl.tilesPerAxis );
		const int cy = idMath::FtoiFast( center[1] * cl.tilesPerAxis );
		const int wx = idMath::ClampInt( 0, cl.tilesPerAxis - MEGA_CLIP_TILES, cx - MEGA_CLIP_TILES / 2 );
		const int wy = idMath::ClampInt( 0, cl.tilesPerAxis - MEGA_CLIP_TILES, cy - MEGA_CLIP_TILES / 2 );
		if ( cl.vx1 <= cl.vx0 || abs( wx - cl.x0 ) > 2 || abs( wy - cl.y0 ) > 2 ) {
			if ( wx != cl.x0 || wy != cl.y0 ) {
				cl.x0 = wx;
				cl.y0 = wy;
				cl.vx0 = Max( cl.vx0, wx );
				cl.vy0 = Max( cl.vy0, wy );
				cl.vx1 = Min( cl.vx1, wx + MEGA_CLIP_TILES );
				cl.vy1 = Min( cl.vy1, wy + MEGA_CLIP_TILES );
			}
		}

		const bool empty = cl.vx1 <= cl.vx0 || cl.vy1 <= cl.vy0;
		bool complete = true;
		int loadedRings = 0;
		for ( int ring = 0; ring < MEGA_CLIP_TILES * 2; ring++ ) {
			const bool before = complete;
			for ( int y = cy - ring; y <= cy + ring; y++ ) {
				for ( int x = cx - ring; x <= cx + ring; x++ ) {
					if ( abs( x - cx ) != ring && abs( y - cy ) != ring ) {
						continue;
					}
					if ( x < cl.x0 || y < cl.y0 || x >= cl.x0 + MEGA_CLIP_TILES || y >= cl.y0 + MEGA_CLIP_TILES ) {
						continue;
					}
					const int slot = ( y & ( MEGA_CLIP_TILES - 1 ) ) * MEGA_CLIP_TILES + ( x & ( MEGA_CLIP_TILES - 1 ) );
					const int key = x | ( y << 16 );
					if ( cl.slotTile[slot] == key ) {
						continue;
					}
					complete = false;
					if ( requested[i][slot] == key ) {
						continue;
					}
					if ( ( budget <= 0 && !empty ) || outstanding >= maxOutstanding ) {
						continue;
					}
					if ( RequestTile( i, x, y ) ) {
						budget--;
						outstanding++;
					}
				}
			}
			if ( before && complete ) {
				loadedRings = ring + 1;
			}
		}
		if ( complete ) {
			cl.vx0 = cl.x0;
			cl.vy0 = cl.y0;
			cl.vx1 = cl.x0 + MEGA_CLIP_TILES;
			cl.vy1 = cl.y0 + MEGA_CLIP_TILES;
		} else if ( loadedRings > 0 ) {
			const int rx0 = Max( cl.x0, cx - loadedRings + 1 );
			const int ry0 = Max( cl.y0, cy - loadedRings + 1 );
			const int rx1 = Min( cl.x0 + MEGA_CLIP_TILES, cx + loadedRings );
			const int ry1 = Min( cl.y0 + MEGA_CLIP_TILES, cy + loadedRings );
			const int area = ( rx1 - rx0 ) * ( ry1 - ry0 );
			const int kept = cl.vx1 > cl.vx0 && cl.vy1 > cl.vy0 ? ( cl.vx1 - cl.vx0 ) * ( cl.vy1 - cl.vy0 ) : 0;
			if ( area > kept ) {
				cl.vx0 = rx0;
				cl.vy0 = ry0;
				cl.vx1 = rx1;
				cl.vy1 = ry1;
			}
		}
	}
}

void idMegaClipETQW::Preload( idImage *baseImage ) {
	if ( baseImage == preloaded ) {
		return;
	}
	idStr name;
	R_MegaTextureFileName( baseImage->imgName.c_str() + strlen( MEGATEXTURE_IMAGE_PREFIX ), name );
	if ( name.Icmp( fileName ) != 0 ) {
		Open( name );
	}
	preloaded = baseImage;
}

void idMegaClipETQW::FrontEnd( viewDef_t *view, idImage *baseImage ) {
	const bool enabled = r_megaTextureClip.GetBool() && !view->isSubview;
	Preload( baseImage );

	if ( enabled && !failed && lastFrame != tr.frameCount ) {
		lastFrame = tr.frameCount;
		Update( ViewCenter( view ) );
		if ( r_megaTextureClipDebug.GetBool() && ( tr.frameCount % 60 ) == 0 ) {
			const idVec2 c = ViewCenter( view );
			common->Printf( "megaclip %s center %.4f %.4f levels %d\n", fileName.c_str(), c.x, c.y, numClipLevels );
			for ( int i = 0; i < numClipLevels; i++ ) {
				common->Printf( "  level %d tiles %d window %d %d valid %d %d - %d %d\n", clip[i].level, clip[i].tilesPerAxis, clip[i].x0, clip[i].y0, clip[i].vx0, clip[i].vy0, clip[i].vx1, clip[i].vy1 );
			}
		}
	}

	etqwMegaView_t *mv = (etqwMegaView_t *)R_ClearedFrameAlloc( sizeof( *mv ) );
	for ( int i = 0; i < MEGA_CLIP_LEVELS; i++ ) {
		float *region = mv->region[i];
		float *scale = mv->scale[i];
		region[0] = region[1] = 2.0f;
		region[2] = region[3] = -2.0f;
		scale[0] = scale[1] = 1.0f;
		scale[2] = scale[3] = 0.0f;
		const int c = i - ( MEGA_CLIP_LEVELS - numClipLevels );
		if ( enabled && !failed && c >= 0 && clip[c].tilesPerAxis >= MEGA_CLIP_TILES && clip[c].vx1 > clip[c].vx0 ) {
			const clipLevel_t &cl = clip[c];
			const float inv = 1.0f / cl.tilesPerAxis;
			region[0] = cl.vx0 * inv;
			region[1] = cl.vy0 * inv;
			region[2] = cl.vx1 * inv;
			region[3] = cl.vy1 * inv;
			scale[0] = (float)cl.tilesPerAxis / MEGA_CLIP_TILES;
			scale[1] = (float)cl.tilesPerAxis;
			mv->image[i] = cl.image;
		}
		if ( r_megaTextureClipDebug.GetBool() ) {
			scale[2] = 1.0f;
		}
	}

	const bool detail = r_megaTextureDetail.GetBool() && detailImage && detailMaskImage && !detailImage->defaulted && !detailMaskImage->defaulted;
	mv->detailParms[0] = 1.0f;
	if ( detail ) {
		const float size = file && file->LevelSize( 0 ) > 0 ? (float)file->LevelSize( 0 ) : 32768.0f;
		const float width = detailImage->uploadWidth > 0 ? (float)detailImage->uploadWidth : 512.0f;
		mv->detailParms[0] = size / width * r_megaTextureDetailRatio.GetFloat();
		mv->detailParms[1] = 1.0f / Max( 1.0f, r_megaTextureDetailFade.GetFloat() );
		mv->detailStrength[0] = 1.0f;
		mv->detailImage = detailImage;
		mv->detailMaskImage = detailMaskImage;
	}
	view->etqwMega = mv;
}

void idMegaClipETQW::Bind( const viewDef_t *view, idImage *baseImage ) {
	const etqwMegaView_t *mv = view->etqwMega;

	GL_SelectTexture( 0 );
	baseImage->Bind();
	R_MegaTextureAnisotropy();

	for ( int i = 0; i < MEGA_CLIP_LEVELS; i++ ) {
		static const float emptyRegion[4] = { 2.0f, 2.0f, -2.0f, -2.0f };
		static const float emptyScale[4] = { 1.0f, 1.0f, 0.0f, 0.0f };
		GL_SelectTexture( 1 + i );
		if ( mv && mv->image[i] ) {
			mv->image[i]->Bind();
			R_MegaTextureAnisotropy();
		} else {
			globalImages->blackImage->Bind();
		}
		qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_MEGA_REGION0 + i * 2, mv ? mv->region[i] : emptyRegion );
		qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_MEGA_REGION0 + i * 2 + 1, mv ? mv->scale[i] : emptyScale );
	}

	static const float noDetail[4] = { 1.0f, 0.0f, 0.0f, 0.0f };
	static const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	const bool detail = mv && mv->detailImage;
	GL_SelectTexture( 1 + MEGA_CLIP_LEVELS );
	if ( detail ) {
		mv->detailImage->Bind();
	} else {
		globalImages->blackImage->Bind();
	}
	GL_SelectTexture( 2 + MEGA_CLIP_LEVELS );
	if ( detail ) {
		mv->detailMaskImage->Bind();
	} else {
		globalImages->blackImage->Bind();
	}
	qglProgramEnvParameter4fvARB( GL_VERTEX_PROGRAM_ARB, PP_ETQW_MEGA_DETAIL, detail ? mv->detailParms : noDetail );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_MEGA_DETAIL, detail ? mv->detailStrength : zero );
	GL_SelectTexture( 0 );
}

void idMegaClipETQW::Unbind() {
	for ( int i = MEGA_CLIP_LEVELS + 2; i >= 1; i-- ) {
		GL_SelectTexture( i );
		globalImages->BindNull();
	}
	GL_SelectTexture( 0 );
}

void R_EtqwMegaClip_FrontEnd( viewDef_t *view, idImage *baseImage ) {
	megaClip.FrontEnd( view, baseImage );
}

void RB_ETQW_BindTerrain( const drawSurf_t *surf, idImage *baseImage ) {
	const float inside[4] = { surf->space->etqwInside ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f };
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_TERRAIN_INSIDE, inside );
	megaClip.Bind( backEnd.viewDef, baseImage );
	RB_ETQW_BindSunShadowAtlas();
	RB_ETQW_SetSunProjection();
	GL_SelectTexture( 6 );
	RB_ETQW_BindSunProjection();
	GL_SelectTexture( 0 );
}

void RB_ETQW_UnbindTerrain( void ) {
	megaClip.Unbind();
	GL_SelectTexture( 7 );
	globalImages->BindNull();
	GL_SelectTexture( 6 );
	globalImages->BindNull();
	GL_SelectTexture( 0 );
}

void R_EtqwMegaClip_Preload( idImage *baseImage ) {
	megaClip.Preload( baseImage );
}

void R_EtqwMegaClip_Clear( void ) {
	megaClip.Clear();
}
