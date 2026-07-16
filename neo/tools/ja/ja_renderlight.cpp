#include "tools/ja/ja_common.h"
#include "tools/ja/ja_text.h"
#include "tools/ja/ja_mesh.h"
#include "tools/ja/ja_raytrace.h"

namespace {

const int JA_RL_BLOCK = 4096;
const int JA_RL_PAD = 4;

typedef float jaF;
inline float F( double d ) { return (float)d; }

struct rlTemplate_t {
	idStr		mesh, diffuse, bump, out, map, atmosphere;
};

struct rlAmbientLight_t {
	idVec3		color;
	idVec3		dir;
};

struct rlTile_t {
	int				width, height;
	idList<byte>	bgr;
};

bool JA_LoadTile( const char *path, rlTile_t &tile ) {
	byte *buffer;
	int len = fileSystem->ReadFile( path, (void **)&buffer );
	if ( len < 18 ) {
		return false;
	}
	const int idLen = buffer[0];
	const int type = buffer[2];
	tile.width = buffer[12] | ( buffer[13] << 8 );
	tile.height = buffer[14] | ( buffer[15] << 8 );
	const int bpp = buffer[16];
	const bool topDown = ( buffer[17] & 0x20 ) != 0;
	if ( type != 2 || ( bpp != 24 && bpp != 32 ) || len < 18 + idLen + tile.width * tile.height * ( bpp / 8 ) ) {
		JA_Warning( "ja: renderLight: %s is not an uncompressed 24/32 bit TGA", path );
		fileSystem->FreeFile( buffer );
		return false;
	}
	const byte *src = buffer + 18 + idLen;
	const int bytes = bpp / 8;
	tile.bgr.SetNum( tile.width * tile.height * 3 );
	for ( int y = 0; y < tile.height; y++ ) {
		const byte *row = src + ( topDown ? y : tile.height - 1 - y ) * tile.width * bytes;
		byte *dst = &tile.bgr[ y * tile.width * 3 ];
		for ( int x = 0; x < tile.width; x++ ) {
			dst[x * 3 + 0] = row[x * bytes + 0];
			dst[x * 3 + 1] = row[x * bytes + 1];
			dst[x * 3 + 2] = row[x * bytes + 2];
		}
	}
	fileSystem->FreeFile( buffer );
	return true;
}

idStr JA_StripTGA( const char *name ) {
	idStr s = name;
	s.BackSlashesToSlashes();
	if ( s.Length() > 4 && !idStr::Icmp( s.Right( 4 ), ".tga" ) ) {
		s = s.Left( s.Length() - 4 );
	}
	return s;
}

class jaRenderLight {
public:
	bool			Run( const char *name, int flags );

private:
	bool			LoadTemplate( const char *name );
	bool			LoadAtmosphere();
	void			BuildAmbientCube();
	const float *	AmbientLookup( float x, float y, float z ) const;
	void			RasterizeTriangle( int tri, int bx, int by, const rlTile_t &diffuse, const rlTile_t &bump, byte *out );

	rlTemplate_t	tmpl;
	jaMesh			mesh;
	int				resolution;
	int				flags;
	idVec3			sunDir;
	idVec3			sunColor;
	idList<rlAmbientLight_t> ambientLights;
	idList<float>	ambientCube;
	idList<float>	px, py;
};

enum {
	RL_VERBOSE = 1,
	RL_MESHNORMALS = 2,
	RL_DEBUGBLOCKS = 4,
	RL_PREMULLIGHTING = 8,
	RL_PREMULAMBIENT = 16,
	RL_RAYTRACE = 32,
	RL_NOLIGHT = 128
};

bool jaRenderLight::LoadTemplate( const char *name ) {
	idStr path = name;
	path.BackSlashesToSlashes();
	if ( path.Icmpn( "renderlight/", 12 ) ) {
		path = "renderlight/" + path;
	}
	path.SetFileExtension( "rlt" );
	jaDocument doc;
	if ( !doc.LoadFile( path ) ) {
		JA_Warning( "ja: renderLight: couldn't load template: '%s'", path.c_str() );
		return false;
	}
	const jaStatement *b = NULL;
	for ( int i = 0; i < doc.root.block.Num(); i++ ) {
		if ( !doc.root.block[i]->NumTokens() && doc.root.block[i]->hasBlock ) {
			b = doc.root.block[i];
			break;
		}
	}
	if ( !b ) {
		JA_Warning( "ja: renderLight: no template block in %s", path.c_str() );
		return false;
	}
	tmpl.mesh = b->GetString( "mesh" );
	tmpl.diffuse = b->GetString( "diffuse" );
	tmpl.bump = b->GetString( "bump" );
	tmpl.out = b->GetString( "out" );
	tmpl.map = b->GetString( "map" );
	tmpl.atmosphere = b->GetString( "atmosphere" );
	static const char *obsolete[] = { "ambientCubeMap", "ambientScale", "shadowMap", "ambientMap", "radiosityMap", "ambientWidth",
		"ambientHeight", "shadowMapWidth", "shadowMapHeight", "radiosityWidth", "radiosityHeight", "ambientRays", "sunColor", "sunDir", NULL };
	for ( int i = 0; obsolete[i]; i++ ) {
		if ( b->Find( obsolete[i] ) ) {
			JA_Printf( "%s is not used anymore, please remove!\n", obsolete[i] );
		}
	}
	if ( !tmpl.map.Length() ) {
		JA_Warning( "ja: renderLight: Missing world file in template." );
		return false;
	}
	if ( !tmpl.mesh.Length() ) {
		JA_Warning( "ja: renderLight: Missing mesh in template." );
		return false;
	}
	if ( !tmpl.diffuse.Length() ) {
		JA_Warning( "ja: renderLight: Missing diffuse texture in template." );
		return false;
	}
	if ( !tmpl.bump.Length() ) {
		JA_Warning( "ja: renderLight: Missing bump texture in template." );
		return false;
	}
	if ( !tmpl.out.Length() ) {
		JA_Warning( "ja: renderLight: Missing output in template." );
		return false;
	}
	return true;
}

bool jaRenderLight::LoadAtmosphere() {
	sunDir.Set( 0, 0, 1 );
	sunColor.Set( 1, 1, 1 );
	if ( !tmpl.atmosphere.Length() ) {
		return true;
	}
	idFileList *files = fileSystem->ListFiles( "atmosphere", ".atm", true );
	idStr cubeName;
	bool found = false;
	idList<jaDocument *> docs;
	for ( int f = 0; f < files->GetNumFiles(); f++ ) {
		jaDocument *doc = new jaDocument;
		if ( !doc->LoadFile( va( "atmosphere/%s", files->GetFile( f ) ), true ) ) {
			delete doc;
			continue;
		}
		docs.Append( doc );
		for ( int i = 0; i < doc->root.block.Num() && !found; i++ ) {
			const jaStatement *s = doc->root.block[i];
			if ( s->Is( "atmosphere" ) && !idStr::Icmp( s->Token( 1 ), tmpl.atmosphere ) && s->hasBlock ) {
				found = true;
				s->GetVec( "sunDir", sunDir.ToFloatPtr(), 3 );
				s->GetVec( "sunColor", sunColor.ToFloatPtr(), 3 );
				cubeName = s->GetString( "ambientCubeMap" );
			}
		}
	}
	fileSystem->FreeFileList( files );
	if ( !found ) {
		JA_Warning( "ja: renderLight: Atmosphere '%s' not found", tmpl.atmosphere.c_str() );
		docs.DeleteContents( true );
		return false;
	}
	for ( int d = 0; d < docs.Num() && cubeName.Length(); d++ ) {
		for ( int i = 0; i < docs[d]->root.block.Num(); i++ ) {
			const jaStatement *s = docs[d]->root.block[i];
			if ( !s->Is( "ambientCubemap" ) || idStr::Icmp( s->Token( 1 ), cubeName ) ) {
				continue;
			}
			for ( int j = 0; j < s->block.Num(); j++ ) {
				const jaStatement *l = s->block[j];
				if ( !l->Is( "ambientLight" ) ) {
					continue;
				}
				rlAmbientLight_t al;
				al.color.Zero();
				al.dir.Set( 0, 0, 1 );
				l->GetVec( "color", al.color.ToFloatPtr(), 3 );
				l->GetVec( "direction", al.dir.ToFloatPtr(), 3 );
				ambientLights.Append( al );
			}
			cubeName.Clear();
			break;
		}
	}
	docs.DeleteContents( true );
	JA_Normalize( sunDir.x, sunDir.y, sunDir.z );
	JA_Normalize( sunDir.x, sunDir.y, sunDir.z );
	return true;
}

static const float jaCubeAxis[6][3][3] = {
	{ { 1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
	{ { -1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } },
	{ { 0, 1, 0 }, { -1, 0, 0 }, { 0, 0, -1 } },
	{ { 0, -1, 0 }, { -1, 0, 0 }, { 0, 0, 1 } },
	{ { 0, 0, 1 }, { -1, 0, 0 }, { 0, 1, 0 } },
	{ { 0, 0, -1 }, { 1, 0, 0 }, { 0, 1, 0 } }
};

void jaRenderLight::BuildAmbientCube() {
	ambientCube.SetNum( 6 * 64 * 64 * 3 );
	memset( ambientCube.Ptr(), 0, ambientCube.Num() * sizeof( float ) );
	for ( int l = 0; l < ambientLights.Num(); l++ ) {
		const rlAmbientLight_t &al = ambientLights[l];
		for ( int f = 0; f < 6; f++ ) {
			const float ( *ax )[3] = jaCubeAxis[f];
			for ( int i = 0; i < 64; i++ ) {
				const float a = F( -( i * 2.0 / 63.0 - 1.0 ) );
				for ( int j = 0; j < 64; j++ ) {
					const float b = F( -( j * 2.0 / 63.0 - 1.0 ) );
					float d[3];
					for ( int c = 0; c < 3; c++ ) {
						const float p = F( ax[0][c] + F( (double)ax[1][c] * a ) );
						d[c] = F( p + F( (double)ax[2][c] * b ) );
					}
					JA_Normalize( d[0], d[1], d[2] );
					const float dot = F( ( (double)d[1] * al.dir.y + (double)d[0] * al.dir.x ) + (double)d[2] * al.dir.z );
					if ( !( dot > 0.0f ) ) {
						continue;
					}
					float *t = &ambientCube[ ( ( f * 64 + j ) * 64 + i ) * 3 ];
					for ( int c = 0; c < 3; c++ ) {
						const float v = F( (double)al.color[c] * dot + t[c] );
						t[c] = v > 1.0f ? 1.0f : v;
					}
				}
			}
		}
	}
}

const float *jaRenderLight::AmbientLookup( float x, float y, float z ) const {
	const float ax = idMath::Fabs( x ), ay = idMath::Fabs( y ), az = idMath::Fabs( z );
	int face;
	float sc, tc, ma;
	if ( ay < ax && az < ax ) {
		face = x > 0.0f ? 0 : 1;
		sc = x > 0.0f ? -z : z;
		tc = -y;
		ma = ax;
	} else if ( ax < ay && az < ay ) {
		face = y > 0.0f ? 2 : 3;
		sc = x;
		tc = y > 0.0f ? z : -z;
		ma = ay;
	} else {
		face = z > 0.0f ? 4 : 5;
		sc = z > 0.0f ? x : -x;
		tc = -y;
		ma = az;
	}
	const float s = (float)( ( (double)sc / ma + 1.0 ) * 0.5 );
	const float t = (float)( ( (double)tc / ma + 1.0 ) * 0.5 );
	int si, ti;
	if ( s <= 0.0f ) {
		si = 0;
	} else if ( 1.0f <= s ) {
		si = 63;
	} else {
		si = (int)floor( (double)(float)( (double)s * 64.0 ) );
	}
	if ( t <= 0.0f ) {
		ti = 0;
	} else if ( 1.0f <= t ) {
		ti = 63;
	} else {
		ti = (int)floor( (double)(float)( (double)t * 64.0 ) );
	}
	return &ambientCube[ ( ( face * 64 + ti ) * 64 + si ) * 3 ];
}

static float JA_Area( const float a[2], const float b[2], const float c[2] ) {
	const float d1x = F( (double)b[0] - a[0] ), d1y = F( (double)b[1] - a[1] );
	const float d2x = F( (double)c[0] - a[0] ), d2y = F( (double)c[1] - a[1] );
	const float cz = F( (double)d1x * d2y - (double)d2x * d1y );
	const float lenSqr = F( (double)cz * cz );
	const float len = F( sqrt( (double)lenSqr ) );
	const float area = F( len * 0.5 );
	return 0.0f < cz ? area : -area;
}

void jaRenderLight::RasterizeTriangle( int tri, int bx, int by, const rlTile_t &diffuse, const rlTile_t &bump, byte *out ) {
	const jaMeshVert *v = &mesh.verts[ tri * 3 ];
	const float p[3][2] = { { px[tri * 3], py[tri * 3] }, { px[tri * 3 + 1], py[tri * 3 + 1] }, { px[tri * 3 + 2], py[tri * 3 + 2] } };
	float edge[3][3];
	for ( int i = 0; i < 3; i++ ) {
		const int j = ( i + 1 ) % 3;
		const float dy = F( (double)p[j][1] - p[i][1] );
		const float mdx = F( (double)p[i][0] - p[j][0] );
		const float len = F( sqrt( (double)F( (double)dy * dy + (double)mdx * mdx ) ) );
		const float inv = F( 1.0 / len );
		const float A = F( (double)dy * inv );
		const float B = F( (double)mdx * inv );
		edge[i][0] = A;
		edge[i][1] = B;
		edge[i][2] = F( -( (double)A * p[i][0] + (double)B * p[i][1] ) );
	}
	float mins[2] = { 1e30f, 1e30f }, maxs[2] = { -1e30f, -1e30f };
	for ( int k = 0; k < 3; k++ ) {
		for ( int a = 0; a < 2; a++ ) {
			mins[a] = Min( mins[a], p[k][a] );
			maxs[a] = Max( maxs[a], p[k][a] );
		}
	}
	const int x0 = (int)floor( (double)F( (double)mins[0] - JA_RL_PAD ) );
	const int x1 = (int)ceil( (double)F( (double)maxs[0] + JA_RL_PAD ) );
	const int y0 = (int)floor( (double)F( (double)mins[1] - JA_RL_PAD ) );
	const int y1 = (int)ceil( (double)F( (double)maxs[1] + JA_RL_PAD ) );
	const int bx0 = bx * JA_RL_BLOCK, by0 = by * JA_RL_BLOCK;
	const int bx1 = bx0 + JA_RL_BLOCK, by1 = by0 + JA_RL_BLOCK;

	float bt[3][3];
	for ( int k = 0; k < 3; k++ ) {
		const idVec3 &n = v[k].normal;
		const idVec4 &t = v[k].tangent;
		bt[k][0] = F( F( (double)n.y * t.z - (double)n.z * t.y ) * (double)t.w );
		bt[k][1] = F( F( (double)t.x * n.z - (double)t.z * n.x ) * (double)t.w );
		bt[k][2] = F( F( (double)t.y * n.x - (double)t.x * n.y ) * (double)t.w );
	}
	const float total = JA_Area( p[0], p[1], p[2] );
	for ( int y = y0; y < y1; y++ ) {
		if ( y < by0 || y >= by1 ) {
			continue;
		}
		for ( int x = x0; x < x1; x++ ) {
			if ( x < bx0 || x >= bx1 ) {
				continue;
			}
			const float fx = (float)x, fy = (float)y;
			float e[3];
			for ( int i = 0; i < 3; i++ ) {
				e[i] = F( ( (double)fx * edge[i][0] + (double)fy * edge[i][1] ) + edge[i][2] );
			}
			const bool inA = e[0] >= -4.0f && e[1] >= -4.0f && e[2] >= -4.0f;
			const bool inB = e[0] <= 4.0f && e[1] <= 4.0f && e[2] <= 4.0f;
			if ( !inA && !inB ) {
				continue;
			}
			const float pt[2] = { fx, fy };
			const float inv = F( 1.0 / total );
			float bc[3];
			bc[0] = F( (double)JA_Area( pt, p[1], p[2] ) * inv );
			bc[1] = F( (double)JA_Area( p[0], pt, p[2] ) * inv );
			bc[2] = F( (double)JA_Area( p[0], p[1], pt ) * inv );
			const float sum = F( ( (double)bc[1] + bc[0] ) + bc[2] );
			if ( sum < 0.99000001f || sum > 1.00999999f ) {
				continue;
			}
			float N[3] = { 0, 0, 0 }, T[3] = { 0, 0, 0 }, B[3] = { 0, 0, 0 };
			for ( int k = 0; k < 3; k++ ) {
				const float w = bc[k];
				for ( int c = 0; c < 3; c++ ) {
					N[c] = F( F( (double)w * v[k].normal[c] ) + (double)N[c] );
				}
				for ( int c = 0; c < 3; c++ ) {
					T[c] = F( F( (double)w * v[k].tangent[c] ) + (double)T[c] );
				}
				for ( int c = 0; c < 3; c++ ) {
					B[c] = F( F( (double)w * bt[k][c] ) + (double)B[c] );
				}
			}
			JA_Normalize( N[0], N[1], N[2] );
			JA_Normalize( T[0], T[1], T[2] );
			JA_Normalize( B[0], B[1], B[2] );

			const int lx = ( x - bx0 ) & ( diffuse.width - 1 ), ly = ( y - by0 ) & ( diffuse.height - 1 );
			const byte *dp = &diffuse.bgr[ ( ly * diffuse.width + lx ) * 3 ];
			const byte *bp = &bump.bgr[ ( ly * bump.width + lx ) * 3 ];
			const float dR = F( dp[2] / 255.0 ), dG = F( dp[1] / 255.0 ), dB = F( dp[0] / 255.0 );
			float l[3];
			l[0] = F( (double)F( bp[2] / 255.0 ) * 2.0 - 1.0 );
			l[1] = F( (double)F( bp[1] / 255.0 ) * 2.0 - 1.0 );
			l[2] = F( (double)F( bp[0] / 255.0 ) * 2.0 - 1.0 );
			JA_Normalize( l[0], l[1], l[2] );
			float n[3];
			n[0] = F( ( (double)B[0] * l[1] + (double)l[0] * T[0] ) + (double)l[2] * N[0] );
			n[1] = F( ( (double)T[1] * l[0] + (double)B[1] * l[1] ) + (double)l[2] * N[1] );
			n[2] = F( ( (double)l[1] * B[2] + (double)l[0] * T[2] ) + (double)l[2] * N[2] );
			JA_Normalize( n[0], n[1], n[2] );
			float d = F( ( (double)sunDir.y * n[1] + (double)sunDir.x * n[0] ) + (double)sunDir.z * n[2] );
			if ( d < 0.0f ) {
				d = 0.0f;
			} else if ( 1.0f < d ) {
				d = 1.0f;
			}
			byte *o = &out[ ( ( y - by0 ) * JA_RL_BLOCK + ( x - bx0 ) ) * 4 ];
			if ( !( flags & ( RL_PREMULLIGHTING | RL_PREMULAMBIENT ) ) ) {
				o[0] = dp[0];
				o[1] = dp[1];
				o[2] = dp[2];
				float a = F( (double)d * 255.0 );
				a = a < 0.0f ? 0.0f : ( a > 255.0f ? 255.0f : a );
				o[3] = (byte)(int)a;
				continue;
			}
			float c[3];
			if ( flags & RL_PREMULAMBIENT ) {
				const float *amb = AmbientLookup( n[0], n[1], n[2] );
				c[0] = F( (double)dR * amb[0] );
				c[1] = F( (double)amb[1] * dG );
				c[2] = F( (double)amb[2] * dB );
				if ( flags & RL_PREMULLIGHTING ) {
					const float dd[3] = { dR, dG, dB };
					for ( int k = 0; k < 3; k++ ) {
						float s = F( (double)dd[k] * d + c[k] );
						c[k] = s < 0.0f ? 0.0f : ( s > 1.0f ? 1.0f : s );
					}
				}
			} else {
				c[0] = F( (double)d * dR );
				c[1] = F( (double)d * dG );
				c[2] = F( (double)d * dB );
			}
			for ( int k = 0; k < 3; k++ ) {
				float s = F( (double)c[k] * 255.0 );
				s = s < 0.0f ? 0.0f : ( s > 255.0f ? 255.0f : s );
				o[2 - k] = (byte)(int)s;
			}
			o[3] = 255;
		}
	}
}

bool jaRenderLight::Run( const char *name, int runFlags ) {
	flags = runFlags;
	if ( !LoadTemplate( name ) || !LoadAtmosphere() ) {
		return false;
	}
	if ( flags & RL_PREMULAMBIENT ) {
		BuildAmbientCube();
	}
	if ( !mesh.LoadLWO( tmpl.mesh ) ) {
		JA_Warning( "ja: renderLight: couldn't load mesh %s", tmpl.mesh.c_str() );
		return false;
	}
	mesh.EngineOrder();
	{
		const int numIndexes = mesh.verts.Num();
		idList<int> index, uniq;
		index.SetNum( numIndexes );
		idHashIndex hash;
		for ( int i = 0; i < numIndexes; i++ ) {
			const jaMeshVert &m = mesh.verts[i];
			int found = -1;
			for ( int h = hash.First( m.point ); h >= 0; h = hash.Next( h ) ) {
				const jaMeshVert &u = mesh.verts[ uniq[h] ];
				if ( u.point == m.point && u.st == m.st ) {
					found = h;
					break;
				}
			}
			if ( found < 0 ) {
				found = uniq.Num();
				hash.Add( m.point, found );
				uniq.Append( i );
			}
			index[i] = found;
		}
		idList<jaTraceVert> tv;
		tv.SetNum( uniq.Num() );
		memset( tv.Ptr(), 0, tv.Num() * sizeof( jaTraceVert ) );
		for ( int i = 0; i < uniq.Num(); i++ ) {
			tv[i].xyz = mesh.verts[ uniq[i] ].xyz;
			tv[i].st = mesh.verts[ uniq[i] ].st;
		}
		JA_DeriveTangents( tv.Ptr(), tv.Num(), index.Ptr(), numIndexes );
		for ( int i = 0; i < numIndexes; i++ ) {
			const jaTraceVert &v = tv[ index[i] ];
			mesh.verts[i].normal = v.normal;
			mesh.verts[i].tangent.Set( v.tangent[0], v.tangent[1], v.tangent[2], v.tangent[3] );
		}
	}
	JA_Printf( "  loaded %s\n", tmpl.mesh.c_str() );

	const idStr diffuseBase = JA_StripTGA( tmpl.diffuse ), bumpBase = JA_StripTGA( tmpl.bump ), outBase = JA_StripTGA( tmpl.out );
	rlTile_t first;
	if ( !JA_LoadTile( va( "%s_0_0.tga", diffuseBase.c_str() ), first ) ) {
		JA_Warning( "ja: renderLight: couldn't load %s_0_0.tga", diffuseBase.c_str() );
		return false;
	}
	int tiles = 1;
	while ( fileSystem->ReadFile( va( "%s_0_%d.tga", diffuseBase.c_str(), tiles ), NULL ) > 0 ) {
		tiles++;
	}
	resolution = first.width * tiles;
	JA_Printf( "  diffuse '%s'\n  resolution = %d\n  local '%s'\n  out '%s'\n", diffuseBase.c_str(), resolution, bumpBase.c_str(), outBase.c_str() );
	const int blocks = resolution / JA_RL_BLOCK;
	if ( blocks < 1 ) {
		JA_Warning( "ja: renderLight: resolution %d is below one %d block", resolution, JA_RL_BLOCK );
		return false;
	}

	const int numTris = mesh.verts.Num() / 3;
	px.SetNum( mesh.verts.Num() );
	py.SetNum( mesh.verts.Num() );
	const float res = (float)resolution;
	for ( int i = 0; i < mesh.verts.Num(); i++ ) {
		px[i] = F( (double)mesh.verts[i].st.x * res - 0.5 );
		py[i] = F( (double)mesh.verts[i].st.y * res - 0.5 );
	}

	JA_Printf( "Rasterizing blocks...\n" );
	idList<byte> out;
	out.SetNum( JA_RL_BLOCK * JA_RL_BLOCK * 4 );
	for ( int by = 0; by < blocks; by++ ) {
		for ( int bx = 0; bx < blocks; bx++ ) {
			JA_Printf( "\tblock %d of %d:\n", by * blocks + bx + 1, blocks * blocks );
			rlTile_t diffuse, bump;
			if ( !JA_LoadTile( va( "%s_%d_%d.tga", diffuseBase.c_str(), by, bx ), diffuse ) ||
				!JA_LoadTile( va( "%s_%d_%d.tga", bumpBase.c_str(), by, bx ), bump ) ) {
				JA_Warning( "ja: renderLight: missing tiles for block %d %d", bx, by );
				continue;
			}
			if ( diffuse.width != JA_RL_BLOCK || diffuse.height != JA_RL_BLOCK || bump.width != JA_RL_BLOCK || bump.height != JA_RL_BLOCK ) {
				JA_Warning( "ja: renderLight: tiles must be %d x %d", JA_RL_BLOCK, JA_RL_BLOCK );
				continue;
			}
			memset( out.Ptr(), 0, out.Num() );
			const int bx0 = bx * JA_RL_BLOCK, by0 = by * JA_RL_BLOCK;
			for ( int t = 0; t < numTris; t++ ) {
				float mins[2] = { 1e30f, 1e30f }, maxs[2] = { -1e30f, -1e30f };
				for ( int k = 0; k < 3; k++ ) {
					mins[0] = Min( mins[0], px[t * 3 + k] );
					mins[1] = Min( mins[1], py[t * 3 + k] );
					maxs[0] = Max( maxs[0], px[t * 3 + k] );
					maxs[1] = Max( maxs[1], py[t * 3 + k] );
				}
				const int x0 = (int)floor( (double)F( (double)mins[0] - JA_RL_PAD ) );
				const int x1 = (int)ceil( (double)F( (double)maxs[0] + JA_RL_PAD ) );
				const int y0 = (int)floor( (double)F( (double)mins[1] - JA_RL_PAD ) );
				const int y1 = (int)ceil( (double)F( (double)maxs[1] + JA_RL_PAD ) );
				if ( bx0 > x1 || bx0 + JA_RL_BLOCK < x0 || by0 > y1 || by0 + JA_RL_BLOCK < y0 ) {
					continue;
				}
				RasterizeTriangle( t, bx, by, diffuse, bump, out.Ptr() );
			}
			idStr outName = va( "%s_%d_%d.tga", outBase.c_str(), by, bx );
			idFile *f = fileSystem->OpenFileWrite( outName );
			if ( !f ) {
				JA_Warning( "ja: renderLight: couldn't write %s", outName.c_str() );
				continue;
			}
			byte header[18];
			memset( header, 0, sizeof( header ) );
			header[2] = 2;
			header[12] = JA_RL_BLOCK & 255;
			header[13] = JA_RL_BLOCK >> 8;
			header[14] = JA_RL_BLOCK & 255;
			header[15] = JA_RL_BLOCK >> 8;
			header[16] = 32;
			header[17] = 0x20;
			f->Write( header, 18 );
			f->Write( out.Ptr(), out.Num() );
			fileSystem->CloseFile( f );
			JA_Printf( "\twrote %s\n", outName.c_str() );
		}
	}
	JA_Printf( "Done.\n" );
	return true;
}

}

void JA_RenderLight_f( const idCmdArgs &args ) {
	jaOptions opts;
	opts.Parse( args );
	if ( !opts.positional.Num() ) {
		common->Printf( "usage: jaRenderLight [-preMulLighting] [-preMulAmbient] [-noLight] [-verbose] <template>\n" );
		return;
	}
	int flags = 0;
	if ( opts.Has( "verbose" ) ) flags |= RL_VERBOSE;
	if ( opts.Has( "preMulLighting" ) ) flags |= RL_PREMULLIGHTING;
	if ( opts.Has( "preMulAmbient" ) ) flags |= RL_PREMULAMBIENT;
	if ( opts.Has( "noLight" ) ) flags |= RL_NOLIGHT;
	if ( opts.Has( "raytrace" ) ) {
		JA_Printf( "raytrace lighting\n" );
	}
	JA_ResetWarnings();
	if ( flags & RL_NOLIGHT ) {
		JA_Printf( "Skipping light\n" );
		return;
	}
	const int start = Sys_Milliseconds();
	JA_Printf( "---- jaRenderLight ----\n" );
	jaRenderLight rl;
	rl.Run( opts.positional[0], flags );
	JA_Printf( "--- jaRenderLight done in %d ms, %d warnings ---\n", Sys_Milliseconds() - start, JA_NumWarnings() );
}
