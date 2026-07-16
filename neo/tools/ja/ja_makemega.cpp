#include "tools/ja/ja_common.h"
#include "tools/ja/ja_megaenc.h"
#include "idlib/math/Math.h"

#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>

static const int JA_MEGA_MAGIC = 1095189837;
static const int JA_MEGA_TILE = 128;
static const int JA_MEGA_TILE_BYTES = JA_MEGA_TILE * JA_MEGA_TILE * 4;

static double JA_Bessel0( double x ) {
	long double xh = (long double)x * 0.5L, sum = 1, pw = 1, ds;
	int i = 0;
	do {
		i++;
		pw = pw * ( xh / i );
		ds = pw * pw;
		sum += ds;
	} while ( ds > sum * 1e-16L );
	return (double)sum;
}

static void JA_KaiserKernel( float k[10] ) {
	const int n = 10;
	const float half = (float)( n / 2 );
	const double alpha = 4.0, b0 = JA_Bessel0( alpha );
	for ( int i = 0; i < n; i++ ) {
		float xf = (float)( (long double)i + ( -half ) + 0.5L );
		long double x = (long double)xf * 0.5f, sinc;
		if ( x == 0 ) {
			sinc = 1;
		} else {
			long double px = x * (long double)3.1415927410125732;
			sinc = sinl( px ) / px;
		}
		long double r = x / half;
		r = 1 - r * r;
		long double v = JA_Bessel0( (double)( alpha * sqrtl( r ) ) ) / b0 * sinc;
		k[i] = (float)v;
	}
	float s = 0;
	for ( int i = 0; i < n; i++ ) {
		s = (float)( (long double)s + k[i] );
	}
	if ( s != 0 ) {
		for ( int i = 0; i < n; i++ ) {
			k[i] = (float)( (long double)k[i] / s );
		}
	}
}

static void JA_KaiserTile( const byte *src, int srcStride, byte *dst, int dstStride, const float k[10] ) {
	const int w = JA_MEGA_TILE, h = JA_MEGA_TILE;
	static float in[JA_MEGA_TILE * JA_MEGA_TILE * 4], tmp[JA_MEGA_TILE * JA_MEGA_TILE * 4];
	static float toLinear[256];
	static bool init = false;
	if ( !init ) {
		for ( int i = 0; i < 256; i++ ) {
			toLinear[i] = (float)pow( (float)( i / 255.0L ), 2.200000047683716 );
		}
		init = true;
	}
	for ( int y = 0; y < h; y++ ) {
		for ( int x = 0; x < w; x++ ) {
			const byte *p = src + y * srcStride * 4 + x * 4;
			float *o = &in[ ( y * w + x ) * 4 ];
			o[0] = toLinear[ p[0] ];
			o[1] = toLinear[ p[1] ];
			o[2] = toLinear[ p[2] ];
			o[3] = (float)( p[3] / 255.0L );
		}
	}
	for ( int y = 0; y < h; y++ ) {
		for ( int x = 0; x < w; x += 2 ) {
			for ( int c = 0; c < 4; c++ ) {
				float s = 0;
				for ( int t = 0; t < 10; t++ ) {
					int sx = x - 4 + t;
					if ( sx < 0 ) {
						sx = -sx;
					}
					if ( sx >= w ) {
						sx = 2 * w - sx - 1;
					}
					s = (float)( (long double)in[ ( y * w + sx ) * 4 + c ] * k[t] + s );
				}
				tmp[ ( y * w + x / 2 ) * 4 + c ] = s;
			}
		}
	}
	for ( int x = 0; x < w / 2; x++ ) {
		for ( int y = 0; y < h; y += 2 ) {
			for ( int c = 0; c < 4; c++ ) {
				float s = 0;
				for ( int t = 0; t < 10; t++ ) {
					int sy = y - 4 + t;
					if ( sy < 0 ) {
						sy = -sy;
					}
					if ( sy >= h ) {
						sy = 2 * h - sy - 1;
					}
					s = (float)( (long double)tmp[ ( sy * w + x ) * 4 + c ] * k[t] + s );
				}
				float v = s;
				if ( c != 3 ) {
					if ( v < 0 ) {
						v = 0;
					}
					if ( v > 1 ) {
						v = 1;
					}
					v = (float)pow( v, 0.45454543828964233 );
				}
				float yv = (float)( (long double)v * 255.0L );
				if ( yv < 0 ) {
					yv = 0;
				} else if ( yv > 255 ) {
					yv = 255;
				}
				dst[ ( ( y / 2 ) * dstStride + x ) * 4 + c ] = (byte)(int)yv;
			}
		}
	}
}

static void JA_BoxTile( const byte *src, int srcStride, byte *dst, int dstStride ) {
	for ( int y = 0; y < JA_MEGA_TILE / 2; y++ ) {
		for ( int x = 0; x < JA_MEGA_TILE / 2; x++ ) {
			for ( int c = 0; c < 4; c++ ) {
				const byte *p = src + ( ( 2 * y ) * srcStride + 2 * x ) * 4 + c;
				dst[ ( y * dstStride + x ) * 4 + c ] = ( p[0] + p[4] + p[srcStride * 4] + p[srcStride * 4 + 4] ) >> 2;
			}
		}
	}
}

static void JA_TileErrors( const byte *a, const byte *b, int numPixels, int err[3] ) {
	err[0] = err[1] = err[2] = 0;
	for ( int i = 0; i < numPixels; i++, a += 4, b += 4 ) {
		int ya = ( a[0] + 2 * a[1] + a[2] + 2 ) >> 2;
		int yb = ( b[0] + 2 * b[1] + b[2] + 2 ) >> 2;
		int coa = ( 2 * a[0] + 514 - 2 * a[2] ) >> 2, cob = ( 2 * b[0] + 514 - 2 * b[2] ) >> 2;
		int cga = ( 2 * a[1] + 514 - a[2] - a[0] ) >> 2, cgb = ( 2 * b[1] + 514 - b[2] - b[0] ) >> 2;
		err[0] = Max( err[0], abs( ya - yb ) );
		err[1] = Max( err[1], abs( cga - cgb ) + abs( coa - cob ) );
		err[2] = Max( err[2], abs( a[3] - b[3] ) );
	}
}


class jaMegaTileStore {
public:
					jaMegaTileStore() : file( NULL ), numTiles( 0 ) {}
					~jaMegaTileStore() { Shutdown(); }

	bool			Init( int numTiles, const char *scratchName );
	void			Shutdown();
	bool			Read( int tile, byte *dst );
	bool			Write( int tile, const byte *src );

private:
	FILE *			file;
	idStr			osPath;
	int				numTiles;
	idList< idList<byte> > mem;
};

bool jaMegaTileStore::Init( int num, const char *scratchName ) {
	Shutdown();
	numTiles = num;
	if ( (long long)num * JA_MEGA_TILE_BYTES <= 512ll * 1024 * 1024 ) {
		mem.SetNum( num );
		return true;
	}
	osPath = fileSystem->RelativePathToOSPath( scratchName, "fs_savepath" );
	fileSystem->CreateOSPath( osPath );
	file = fopen( osPath, "w+b" );
	if ( !file ) {
		JA_Warning( "ja: couldn't open %s for writing", osPath.c_str() );
		return false;
	}
	return true;
}

void jaMegaTileStore::Shutdown() {
	if ( file ) {
		fclose( file );
		remove( osPath );
		file = NULL;
	}
	mem.Clear();
	numTiles = 0;
}

bool jaMegaTileStore::Read( int tile, byte *dst ) {
	if ( tile < 0 || tile >= numTiles ) {
		return false;
	}
	if ( !file ) {
		if ( mem[tile].Num() != JA_MEGA_TILE_BYTES ) {
			memset( dst, 0, JA_MEGA_TILE_BYTES );
			return true;
		}
		memcpy( dst, mem[tile].Ptr(), JA_MEGA_TILE_BYTES );
		return true;
	}
	if ( fseeko( file, (off_t)tile * JA_MEGA_TILE_BYTES, SEEK_SET ) != 0 || fread( dst, JA_MEGA_TILE_BYTES, 1, file ) != 1 ) {
		memset( dst, 0, JA_MEGA_TILE_BYTES );
		return false;
	}
	return true;
}

bool jaMegaTileStore::Write( int tile, const byte *src ) {
	if ( tile < 0 || tile >= numTiles ) {
		return false;
	}
	if ( !file ) {
		mem[tile].SetNum( JA_MEGA_TILE_BYTES );
		memcpy( mem[tile].Ptr(), src, JA_MEGA_TILE_BYTES );
		return true;
	}
	return fseeko( file, (off_t)tile * JA_MEGA_TILE_BYTES, SEEK_SET ) == 0 && fwrite( src, JA_MEGA_TILE_BYTES, 1, file ) == 1;
}

static bool JA_FindOSPath( const char *relativePath, idStr &osPath ) {
	static const char *bases[] = { "fs_savepath", "fs_devpath", "fs_cdpath", "fs_basepath" };
	for ( int i = 0; i < 4; i++ ) {
		if ( !cvarSystem->GetCVarString( bases[i] )[0] ) {
			continue;
		}
		idStr p = fileSystem->RelativePathToOSPath( relativePath, bases[i] );
		struct stat st;
		if ( stat( p, &st ) == 0 && S_ISREG( st.st_mode ) ) {
			osPath = p;
			return true;
		}
	}
	return false;
}

static bool JA_StoreImageTiles( jaMegaTileStore &store, const byte *rgba, int w, int h, int x0, int y0, int size ) {
	static byte tile[JA_MEGA_TILE_BYTES];
	const int n = size / JA_MEGA_TILE;
	for ( int ty = 0; ty < h / JA_MEGA_TILE; ty++ ) {
		for ( int tx = 0; tx < w / JA_MEGA_TILE; tx++ ) {
			for ( int y = 0; y < JA_MEGA_TILE; y++ ) {
				memcpy( tile + y * JA_MEGA_TILE * 4, rgba + ( (size_t)( ty * JA_MEGA_TILE + y ) * w + tx * JA_MEGA_TILE ) * 4, JA_MEGA_TILE * 4 );
			}
			const int gx = x0 / JA_MEGA_TILE + tx, gy = y0 / JA_MEGA_TILE + ty;
			if ( !store.Write( gy * n + gx, tile ) ) {
				JA_Warning( "ja: failed to write the scratch tiles, out of disk space?" );
				return false;
			}
		}
	}
	return true;
}

static void JA_ToRGBA( const jaImage &img, idList<byte> &rgba ) {
	rgba.SetNum( img.width * img.height * 4 );
	for ( int i = 0; i < img.width * img.height; i++ ) {
		const byte *s = &img.data[ i * img.channels ];
		byte *d = &rgba[ i * 4 ];
		if ( img.channels == 1 ) {
			d[0] = d[1] = d[2] = s[0];
			d[3] = 255;
		} else {
			d[0] = s[0];
			d[1] = s[1];
			d[2] = s[2];
			d[3] = img.channels == 4 ? s[3] : 255;
		}
	}
}

struct jaTGAHeader {
	int		type, w, h, bits, desc, dataOffset;
};

static bool JA_ReadTGAHeader( FILE *f, jaTGAHeader &h ) {
	byte p[18];
	if ( fread( p, 18, 1, f ) != 1 ) {
		return false;
	}
	h.type = p[2];
	h.w = p[12] | ( p[13] << 8 );
	h.h = p[14] | ( p[15] << 8 );
	h.bits = p[16];
	h.desc = p[17];
	h.dataOffset = 18 + p[0];
	return p[1] == 0;
}

static bool JA_MegaSourceSize( const char *base, int &size, int &tileSize, int &numTiles, idStr &osPath ) {
	tileSize = 0;
	numTiles = 0;
	if ( JA_FindOSPath( va( "%s.tga", base ), osPath ) ) {
		FILE *f = fopen( osPath, "rb" );
		jaTGAHeader h;
		if ( !f || !JA_ReadTGAHeader( f, h ) ) {
			if ( f ) {
				fclose( f );
			}
			JA_Warning( "ja: couldn't read %s.tga", base );
			return false;
		}
		fclose( f );
		if ( h.w != h.h ) {
			JA_Warning( "ja: Invalid size for %s.tga, Only square TGA files supported", base );
			return false;
		}
		size = h.w;
		return true;
	}
	jaImage t;
	if ( !t.LoadTGA( va( "%s_0_0.tga", base ), true ) ) {
		JA_Warning( "ja: Couldn't find source texture(s) %s", base );
		return false;
	}
	if ( t.width != t.height ) {
		JA_Warning( "ja: Invalid size for %s_0_0.tga, Only square TGA files supported", base );
		return false;
	}
	tileSize = t.width;
	numTiles = 1;
	while ( fileSystem->ReadFile( va( "%s_0_%d.tga", base, numTiles ), NULL ) > 0 ) {
		numTiles++;
	}
	size = tileSize * numTiles;
	return true;
}

static bool JA_LoadMegaSource( const char *base, int size, int tileSize, int numTiles, const idStr &osPath, jaMegaTileStore &store ) {
	if ( !tileSize ) {
		JA_Printf( "Opening %s.tga.\n", base );
		FILE *f = fopen( osPath, "rb" );
		jaTGAHeader h;
		if ( !f || !JA_ReadTGAHeader( f, h ) ) {
			if ( f ) {
				fclose( f );
			}
			return false;
		}
		if ( ( h.type == 2 && ( h.bits == 24 || h.bits == 32 ) ) || ( h.type == 3 && h.bits == 8 ) ) {
			const int bpp = h.bits / 8;
			const bool topDown = ( h.desc & 0x20 ) != 0;
			idList<byte> raw, band;
			raw.SetNum( size * bpp );
			band.SetNum( size * JA_MEGA_TILE * 4 );
			for ( int y0 = 0; y0 < size; y0 += JA_MEGA_TILE ) {
				for ( int y = 0; y < JA_MEGA_TILE; y++ ) {
					const int fileRow = topDown ? y0 + y : size - 1 - ( y0 + y );
					if ( fseeko( f, (off_t)h.dataOffset + (off_t)fileRow * size * bpp, SEEK_SET ) != 0 || fread( raw.Ptr(), size * bpp, 1, f ) != 1 ) {
						fclose( f );
						JA_Warning( "ja: %s.tga: incomplete file", base );
						return false;
					}
					byte *d = band.Ptr() + (size_t)y * size * 4;
					const byte *s = raw.Ptr();
					for ( int x = 0; x < size; x++, d += 4, s += bpp ) {
						if ( bpp == 1 ) {
							d[0] = d[1] = d[2] = s[0];
							d[3] = 255;
						} else {
							d[0] = s[2];
							d[1] = s[1];
							d[2] = s[0];
							d[3] = bpp == 4 ? s[3] : 255;
						}
					}
				}
				if ( !JA_StoreImageTiles( store, band.Ptr(), size, JA_MEGA_TILE, 0, y0, size ) ) {
					fclose( f );
					return false;
				}
			}
			fclose( f );
			return true;
		}
		fclose( f );
		jaImage img;
		if ( !img.LoadTGA( va( "%s.tga", base ) ) ) {
			return false;
		}
		idList<byte> rgba;
		JA_ToRGBA( img, rgba );
		return JA_StoreImageTiles( store, rgba.Ptr(), size, size, 0, 0, size );
	}
	for ( int ty = 0; ty < numTiles; ty++ ) {
		for ( int tx = 0; tx < numTiles; tx++ ) {
			jaImage t;
			if ( !t.LoadTGA( va( "%s_%d_%d.tga", base, ty, tx ) ) ) {
				return false;
			}
			if ( t.width != tileSize || t.height != tileSize ) {
				JA_Warning( "ja: Invalid size for %s_%d_%d.tga", base, ty, tx );
				return false;
			}
			idList<byte> rgba;
			JA_ToRGBA( t, rgba );
			if ( !JA_StoreImageTiles( store, rgba.Ptr(), tileSize, tileSize, tx * tileSize, ty * tileSize, size ) ) {
				return false;
			}
		}
	}
	JA_Printf( "Opening %d x %d tiles of %s.\n", numTiles, numTiles, base );
	return true;
}

static bool JA_BuildMips( jaMegaTileStore &store, int size, int numLevels, const idList<int> &levelBase, bool boxFilter ) {
	float k[10];
	JA_KaiserKernel( k );
	static byte src[JA_MEGA_TILE_BYTES], dst[JA_MEGA_TILE_BYTES];
	for ( int l = 1; l < numLevels; l++ ) {
		const int n = ( size >> l ) / JA_MEGA_TILE;
		const int pn = n * 2;
		const bool kaiser = l >= 2 && !boxFilter;
		JA_Printf( "generating %i x %i tile mip level\n", n, n );
		for ( int ty = 0; ty < n; ty++ ) {
			for ( int tx = 0; tx < n; tx++ ) {
				for ( int q = 0; q < 4; q++ ) {
					const int sx = tx * 2 + ( q & 1 ), sy = ty * 2 + ( q >> 1 );
					store.Read( levelBase[l - 1] + sy * pn + sx, src );
					byte *d = dst + ( ( q >> 1 ) * ( JA_MEGA_TILE / 2 ) * JA_MEGA_TILE + ( q & 1 ) * ( JA_MEGA_TILE / 2 ) ) * 4;
					if ( kaiser ) {
						JA_KaiserTile( src, JA_MEGA_TILE, d, JA_MEGA_TILE, k );
					} else {
						JA_BoxTile( src, JA_MEGA_TILE, d, JA_MEGA_TILE );
					}
				}
				if ( !store.Write( levelBase[l] + ty * n + tx, dst ) ) {
					JA_Warning( "ja: failed to write the scratch tiles, out of disk space?" );
					return false;
				}
			}
		}
	}
	return true;
}

struct jaMakeMegaOptions {
	bool			optimize;
	int				maxError[3];
	bool			rgb;
	bool			luminance;
	bool			boxFilter;
	bool			smallTiles;
	bool			dither;
	bool			scaleQuality;
	float			levelScale[3];
	bool			useMask;
	idStr			maskName;
	float			maskScale;
	int				maskWidth, maskHeight;
	idList<float>	mask;
};

static float JA_TileScale( const jaMakeMegaOptions &o, int tx, int ty, int level, int n ) {
	float maskScale = 1.0f, levelScale = 1.0f;
	if ( o.useMask ) {
		const float nf = (float)n;
		const float fx = (float)( (double)tx * ( (double)o.maskWidth / nf ) );
		const int mx = (int)(float)floor( (double)fx );
		const float fy = (float)( (double)o.maskHeight / nf * (double)ty );
		const int my = (int)(float)floor( (double)fy );
		const int i = o.maskWidth * my + mx;
		if ( i >= 0 && i < o.mask.Num() ) {
			maskScale = o.mask[i];
		}
	}
	if ( o.scaleQuality ) {
		if ( level >= 4 ) {
			levelScale = o.levelScale[2];
		} else if ( level >= 3 ) {
			levelScale = o.levelScale[1];
		} else if ( level >= 2 ) {
			levelScale = o.levelScale[0];
		}
	}
	return (float)( (double)levelScale * maskScale );
}

static void JA_DitherTile( byte *p, int w, int h ) {
	idList<float> a, b;
	a.SetNum( ( w + 2 ) * 3 );
	b.SetNum( ( w + 2 ) * 3 );
	memset( a.Ptr(), 0, a.Num() * sizeof( float ) );
	memset( b.Ptr(), 0, b.Num() * sizeof( float ) );
	float *cur = a.Ptr(), *next = b.Ptr();
	static const int mask[3] = { 0xf8, 0xfc, 0xf8 };
	for ( int y = 0; y < h; y++ ) {
		for ( int x = 0; x < w; x++ ) {
			byte *px = p + ( y * w + x ) * 4;
			float e[3];
			for ( int c = 0; c < 3; c++ ) {
				const int orig = px[c];
				int v = (int)cur[ ( x + 1 ) * 3 + c ] + orig;
				v = v < 0 ? 0 : ( v > 255 ? 255 : v );
				const int nv = v & mask[c];
				px[c] = (byte)nv;
				e[c] = (float)( orig - nv );
			}
			for ( int c = 0; c < 3; c++ ) {
				cur[ ( x + 2 ) * 3 + c ] += e[c] * 0.4375f;
				next[ x * 3 + c ] += e[c] * 0.1875f;
				next[ ( x + 1 ) * 3 + c ] += e[c] * 0.3125f;
				next[ ( x + 2 ) * 3 + c ] += e[c] * 0.0625f;
			}
		}
		float *t = cur;
		cur = next;
		next = t;
		memset( next, 0, ( w + 2 ) * 3 * sizeof( float ) );
	}
}

static void JA_CubicWeights( float t, float a, float w[4] ) {
	const double T = t, A = a;
	const double ta = T * A, a2 = A + A;
	const double at2 = T * ta, at3 = T * at2;
	w[0] = (float)( ( ta - ( T * a2 ) * T ) + at3 );
	w[1] = (float)( ( 1.0 - ( ( A + 3.0 ) * T ) * T ) + ( ( ( A + 2.0 ) * T ) * T ) * T );
	w[2] = (float)( ( T * ( ( a2 + 3.0 ) * T ) - ta ) - ( ( ( A + 2.0 ) * T ) * T ) * T );
	w[3] = (float)( at2 - at3 );
}

static void JA_UpsampleLuminance( const byte *src, int w, int h, int stride, byte *dst ) {
	static float table[4][16];
	static bool init = false;
	if ( !init ) {
		float wt[2][4];
		JA_CubicWeights( 0.8f, -0.75f, wt[0] );
		JA_CubicWeights( 0.2f, -0.75f, wt[1] );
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
	for ( int y = 0; y < h * 2; y++ ) {
		const int sy0 = ( ( y - 1 ) >> 1 ) - 1;
		for ( int x = 0; x < w * 2; x++ ) {
			const float *T = table[ ( ( y & 1 ) << 1 ) | ( x & 1 ) ];
			const int sx = ( x - 1 ) >> 1;
			float sum = 0.0f;
			for ( int k = 0; k < 4; k++ ) {
				const int ry = idMath::ClampInt( 0, h - 1, sy0 + k );
				const byte *row = src + (size_t)ry * stride * 4;
				for ( int l = 0; l < 4; l++ ) {
					const int rx = idMath::ClampInt( 0, w - 1, sx - 1 + l );
					sum = (float)( (double)row[rx * 4] * T[k * 4 + l] + sum );
				}
			}
			const float v = sum < 0.0f ? 0.0f : ( sum > 255.0f ? 255.0f : sum );
			dst[ ( y * w * 2 + x ) * 4 ] = (byte)(int)v;
		}
	}
}

static void JA_EncodeTile( jaMegaEncoder &enc, byte *tile, const jaMakeMegaOptions &o, int format, float scale, const idList<byte> *parent, int quadrant, idList<byte> &record ) {
	idList<byte> data;
	if ( o.dither ) {
		JA_DitherTile( tile, JA_MEGA_TILE, JA_MEGA_TILE );
	}
	int q[3];
	if ( o.optimize && format != 3 ) {
		const bool alpha = format == 2;
		static const int minQ[3] = { 40, 40, 40 };
		static const int maxQ[3] = { 75, 75, 80 };
		int target[3];
		for ( int c = 0; c < 3; c++ ) {
			target[c] = (int)(float)( 100.0 - (double)( 100 - o.maxError[c] ) * scale );
		}
		const int maxSize = ( o.smallTiles && !alpha ) ? 0x1400 : 0;
		int low[3], high[3];
		for ( int c = 0; c < 3; c++ ) {
			q[c] = minQ[c];
			low[c] = minQ[c];
			high[c] = maxQ[c];
		}
		static byte decoded[JA_MEGA_TILE_BYTES];
		for ( int iter = 0; iter < 8; iter++ ) {
			enc.SetQuality( q[0], q[1], q[2] );
			int size = enc.EncodeRGBA( tile, JA_MEGA_TILE, JA_MEGA_TILE, alpha, data );
			enc.DecodeRGBA( data.Ptr(), data.Num(), JA_MEGA_TILE, JA_MEGA_TILE, alpha, decoded );
			int err[3];
			JA_TileErrors( tile, decoded, JA_MEGA_TILE * JA_MEGA_TILE, err );
			for ( int c = 0; c < 3; c++ ) {
				if ( err[c] > target[c] && ( maxSize <= 0 || size < maxSize ) ) {
					int nq = q[c] + ( ( high[c] - q[c] + 1 ) >> 1 );
					low[c] = q[c];
					q[c] = nq;
				} else {
					int d = ( q[c] - low[c] + 1 ) >> 1;
					high[c] = q[c];
					q[c] -= d;
				}
			}
		}
		enc.SetQuality( q[0], q[1], q[2] );
		enc.EncodeRGBA( tile, JA_MEGA_TILE, JA_MEGA_TILE, alpha, data );
	} else {
		const float lq = (float)( (double)scale * 78.0 );
		q[0] = (int)lq;
		q[1] = (int)lq;
		q[2] = (int)(float)( (double)scale * 27.0 );
		enc.SetQuality( q[0], q[1], q[2] );
		if ( format == 3 ) {
			static byte decodedParent[JA_MEGA_TILE_BYTES], predicted[JA_MEGA_TILE_BYTES];
			jaMegaEncoder dec;
			dec.SetQuality( (*parent)[0], (*parent)[1], (*parent)[2] );
			dec.DecodeYCoCg( parent->Ptr() + 3, parent->Num() - 3, JA_MEGA_TILE, JA_MEGA_TILE, decodedParent );
			const int qx = quadrant & 1, qy = quadrant >> 1;
			JA_UpsampleLuminance( decodedParent + ( qy * ( JA_MEGA_TILE / 2 ) * JA_MEGA_TILE + qx * ( JA_MEGA_TILE / 2 ) ) * 4,
				JA_MEGA_TILE / 2, JA_MEGA_TILE / 2, JA_MEGA_TILE, predicted );
			for ( int i = 0; i < JA_MEGA_TILE * JA_MEGA_TILE; i++ ) {
				byte *p = tile + i * 4;
				const int r = p[0], g = p[1], b = p[2];
				p[0] = (byte)idMath::ClampInt( 0, 255, ( r + 2 * g + b + 2 ) >> 2 );
				p[1] = (byte)idMath::ClampInt( 0, 255, ( 2 * r + 0x202 - 2 * b ) >> 2 );
				p[2] = (byte)idMath::ClampInt( 0, 255, ( 2 * g + 0x202 - b - r ) >> 2 );
			}
			enc.EncodeLuminanceResidual( tile, predicted, JA_MEGA_TILE, JA_MEGA_TILE, data );
		} else {
			enc.EncodeRGBA( tile, JA_MEGA_TILE, JA_MEGA_TILE, format == 2, data );
		}
	}
	record.SetNum( data.Num() + 3 );
	record[0] = (byte)q[0];
	record[1] = (byte)q[1];
	record[2] = (byte)q[2];
	memcpy( record.Ptr() + 3, data.Ptr(), data.Num() );
}

static void JA_MortonOrder( int start, int size, int stride, idList<int> &out, int &count ) {
	while ( size != 1 ) {
		const int half = size / 2;
		JA_MortonOrder( start, half, stride, out, count );
		JA_MortonOrder( start + half, half, stride, out, count );
		JA_MortonOrder( start + half * stride, half, stride, out, count );
		start += ( stride + 1 ) * half;
		size = half;
	}
	out[count++] = start;
}

static bool JA_ParseMegaOptions( const idCmdArgs &args, jaMakeMegaOptions &o ) {
	o.optimize = false;
	o.maxError[0] = 16;
	o.maxError[1] = 48;
	o.maxError[2] = 48;
	o.rgb = false;
	o.luminance = false;
	o.boxFilter = false;
	o.smallTiles = false;
	o.dither = false;
	o.scaleQuality = false;
	o.levelScale[0] = 0.9f;
	o.levelScale[1] = 0.65f;
	o.levelScale[2] = 0.45f;
	o.useMask = false;
	o.maskScale = 1.0f;
	o.maskWidth = o.maskHeight = 0;
	const int argc = args.Argc();
	if ( argc < 2 ) {
		return false;
	}
	int i;
	for ( i = 1; i < argc - 1; i++ ) {
		const char *a = args.Argv( i );
		if ( a[0] == '-' ) {
			a++;
			if ( !a[0] ) {
				continue;
			}
		}
		if ( !idStr::Icmp( a, "v" ) || !idStr::Icmp( a, "quitOnSuccess" ) || !idStr::Icmp( a, "dump" ) || !idStr::Icmp( a, "keepScratch" ) ) {
			continue;
		} else if ( !idStr::Icmp( a, "q" ) ) {
			for ( int c = 0; c < 3; c++ ) {
				o.maxError[c] = idMath::ClampInt( 0, 100, atoi( args.Argv( i + 1 + c ) ) );
			}
			o.optimize = true;
			i += 3;
			JA_Printf( "optimize quality = true, max errors %d %d %d\n", o.maxError[0], o.maxError[1], o.maxError[2] );
		} else if ( !idStr::Icmp( a, "m" ) ) {
			o.maskName = args.Argv( i + 1 );
			o.useMask = true;
			i++;
		} else if ( !idStr::Icmp( a, "ms" ) ) {
			o.maskScale = (float)atof( args.Argv( i + 1 ) );
			i++;
		} else if ( !idStr::Icmp( a, "rgb" ) ) {
			o.rgb = true;
		} else if ( !idStr::Icmp( a, "l" ) ) {
			o.luminance = true;
		} else if ( !idStr::Icmp( a, "boxfilter" ) ) {
			o.boxFilter = true;
		} else if ( !idStr::Icmp( a, "fS" ) ) {
			o.dither = true;
		} else if ( !idStr::Icmp( a, "sh" ) ) {
			o.smallTiles = true;
		} else if ( !idStr::Icmp( a, "sq" ) ) {
			o.scaleQuality = true;
		} else if ( !idStr::Icmp( a, "sqm" ) ) {
			for ( int c = 0; c < 3; c++ ) {
				const float v = (float)atof( args.Argv( i + 1 + c ) );
				o.levelScale[c] = v < 0.0f ? 0.0f : ( v > 1.0f ? 1.0f : v );
			}
			o.scaleQuality = true;
			i += 3;
		} else {
			JA_Warning( "ja: Unknown option \"%s\"", a );
			return false;
		}
	}
	return i == argc - 1;
}

static bool JA_LoadMask( jaMakeMegaOptions &o ) {
	JA_Printf( "variable compression mask scale = %f\n", o.maskScale );
	jaImage img;
	if ( !img.LoadTGA( o.maskName ) ) {
		JA_Warning( "ja: Failed to read variable compression mask '%s'", o.maskName.c_str() );
		return false;
	}
	o.maskWidth = img.width;
	o.maskHeight = img.height;
	o.mask.SetNum( img.width * img.height );
	for ( int i = 0; i < o.mask.Num(); i++ ) {
		const int r = img.data[ i * img.channels ];
		o.mask[i] = (float)( ( 255.0 - (double)( 255 - r ) * o.maskScale ) / 255.0 );
	}
	return true;
}

void JA_MakeMegaTexture_f( const idCmdArgs &args ) {
	jaMakeMegaOptions o;
	if ( !JA_ParseMegaOptions( args, o ) ) {
		common->Printf( "usage: jaMakeMegaTexture [-q lum chrom alpha] [-m mask.tga] [-ms scale] [-rgb] [-l] [-sh] [-sq] [-sqm l2 l3 l4] [-boxfilter] [-fS] megatextures/name\n" );
		return;
	}
	int start = Sys_Milliseconds();
	JA_ResetWarnings();

	if ( o.useMask && !JA_LoadMask( o ) ) {
		return;
	}

	idStr base = args.Argv( args.Argc() - 1 );
	base.BackSlashesToSlashes();
	base.StripFileExtension();

	int size, tileSize, numSourceTiles;
	idStr sourcePath;
	if ( !JA_MegaSourceSize( base, size, tileSize, numSourceTiles, sourcePath ) ) {
		return;
	}
	if ( size < 2048 || ( size & ( size - 1 ) ) ) {
		JA_Warning( "ja: megatexture size %d is not a power of two >= 2048", size );
		return;
	}
	int numLevels = 1;
	for ( int r = size / 2048; r > 1; r >>= 1 ) {
		numLevels++;
	}
	int totalTiles = 0;
	idList<int> levelBase;
	for ( int l = 0; l < numLevels; l++ ) {
		levelBase.Append( totalTiles );
		int n = ( size >> l ) / JA_MEGA_TILE;
		totalTiles += n * n;
	}

	jaMegaTileStore store;
	if ( !store.Init( totalTiles, "megatextures/_jascratch" ) ) {
		return;
	}
	if ( !JA_LoadMegaSource( base, size, tileSize, numSourceTiles, sourcePath, store ) ) {
		return;
	}
	if ( !JA_BuildMips( store, size, numLevels, levelBase, o.boxFilter ) ) {
		return;
	}

	const int fileFormat = o.rgb ? 1 : 2;
	idList<int> formats;
	for ( int l = 0; l < numLevels; l++ ) {
		formats.Append( ( o.luminance && fileFormat == 1 && numLevels >= 3 && l == numLevels - 3 ) ? 3 : fileFormat );
	}
	const int lumLevel = ( o.luminance && fileFormat == 1 && numLevels >= 3 ) ? numLevels - 3 : -1;

	idStr megaName = base + ".mega";
	idFile *f = fileSystem->OpenFileWrite( megaName );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", megaName.c_str() );
		return;
	}
	f->WriteInt( JA_MEGA_MAGIC );
	f->WriteInt( 9 );
	f->WriteInt( size );
	f->WriteInt( fileFormat );
	for ( int l = 0; l < numLevels * 2 + totalTiles * 2; l++ ) {
		f->WriteInt( 0 );
	}
	int offset = 16 + numLevels * 8 + totalTiles * 8;

	idList<int> tileOffset, tileDataSize;
	tileOffset.SetNum( totalTiles );
	tileDataSize.SetNum( totalTiles );
	idList<int> maxSize;
	maxSize.SetNum( numLevels );
	for ( int l = 0; l < numLevels; l++ ) {
		maxSize[l] = 0;
	}
	idList< idList<byte> > parentRecords;
	if ( lumLevel >= 0 ) {
		const int pn = ( size >> ( lumLevel + 1 ) ) / JA_MEGA_TILE;
		parentRecords.SetNum( pn * pn );
	}

	idList<int> order, order0;
	order.SetNum( totalTiles );
	order0.SetNum( totalTiles );
	for ( int i = 0; i < totalTiles; i++ ) {
		order[i] = i;
		order0[i] = i;
	}

	jaMegaEncoder enc;
	static byte tile[JA_MEGA_TILE_BYTES];
	idList<byte> rec;
	bool ok = true;
	auto writeTile = [&]( int level, int idx ) {
		const int n = ( size >> level ) / JA_MEGA_TILE;
		const int tx = idx % n, ty = idx / n;
		store.Read( levelBase[level] + idx, tile );
		const float scale = JA_TileScale( o, tx, ty, level, n );
		const idList<byte> *parent = NULL;
		if ( formats[level] == 3 ) {
			parent = &parentRecords[ ( ty / 2 ) * ( n / 2 ) + tx / 2 ];
		}
		JA_EncodeTile( enc, tile, o, formats[level], scale, parent, ( ( ty & 1 ) << 1 ) | ( tx & 1 ), rec );
		if ( f->Write( rec.Ptr(), rec.Num() ) != rec.Num() ) {
			ok = false;
		}
		tileOffset[ levelBase[level] + idx ] = offset;
		tileDataSize[ levelBase[level] + idx ] = rec.Num() - 3;
		offset += rec.Num();
		maxSize[level] = Max( maxSize[level], rec.Num() );
		if ( level == lumLevel + 1 && lumLevel >= 0 ) {
			parentRecords[idx] = rec;
		}
	};
	for ( int level = numLevels - 1; numLevels > 4 ? level > 0 : level >= 0; level-- ) {
		const int n = ( size >> level ) / JA_MEGA_TILE;
		JA_Printf( "writing level %d%s\n", level, ( level == 1 && numLevels > 4 ) ? " & level 0" : "" );
		if ( numLevels - level > 3 ) {
			int count = 0;
			JA_MortonOrder( 0, n, n, order, count );
		}
		if ( level == 1 && numLevels > 4 ) {
			int count = 0;
			JA_MortonOrder( 0, n * 2, n * 2, order0, count );
		}
		for ( int i = 0; i < n * n && ok; i++ ) {
			writeTile( level, order[i] );
			if ( level == 1 && numLevels > 4 ) {
				for ( int k = 0; k < 4; k++ ) {
					writeTile( 0, order0[ i * 4 + k ] );
				}
			}
		}
	}
	if ( ok ) {
		f->Seek( 16, FS_SEEK_SET );
		for ( int l = 0; l < numLevels; l++ ) {
			f->WriteInt( formats[l] );
		}
		for ( int l = 0; l < numLevels; l++ ) {
			f->WriteInt( maxSize[l] );
		}
		for ( int i = 0; i < totalTiles; i++ ) {
			f->WriteInt( tileOffset[i] );
			f->WriteInt( tileDataSize[i] );
		}
	}
	fileSystem->CloseFile( f );
	if ( !ok ) {
		fileSystem->RemoveFile( megaName );
		JA_Warning( "ja: Failed to write files. Out of disk space?" );
		return;
	}
	JA_Printf( "writing %s\n", megaName.c_str() );
	for ( int l = 0; l < numLevels; l++ ) {
		JA_Printf( "level %d (format %d): largest tile record %d bytes\n", l, formats[l], maxSize[l] );
	}

	idFile *pf = fileSystem->OpenFileWrite( base + "_preview.tga" );
	if ( pf ) {
		byte header[18];
		memset( header, 0, sizeof( header ) );
		header[2] = 2;
		header[13] = 2048 >> 8;
		header[15] = 2048 >> 8;
		header[16] = 32;
		header[17] = 0x20;
		pf->Write( header, sizeof( header ) );
		const int pn = 2048 / JA_MEGA_TILE;
		idList<byte> rows;
		rows.SetNum( 2048 * JA_MEGA_TILE * 4 );
		for ( int ty = 0; ty < pn; ty++ ) {
			for ( int tx = 0; tx < pn; tx++ ) {
				store.Read( levelBase[numLevels - 1] + ty * pn + tx, tile );
				for ( int y = 0; y < JA_MEGA_TILE; y++ ) {
					for ( int x = 0; x < JA_MEGA_TILE; x++ ) {
						const byte *s = tile + ( y * JA_MEGA_TILE + x ) * 4;
						byte *d = &rows[ ( y * 2048 + tx * JA_MEGA_TILE + x ) * 4 ];
						d[0] = s[2];
						d[1] = s[1];
						d[2] = s[0];
						d[3] = s[3];
					}
				}
			}
			pf->Write( rows.Ptr(), rows.Num() );
		}
		fileSystem->CloseFile( pf );
	}
	JA_Printf( "Creating %s_preview.tga.\n", base.c_str() );

	JA_Printf( "--- jaMakeMegaTexture done in %d ms, %d warnings ---\n", Sys_Milliseconds() - start, JA_NumWarnings() );
}
