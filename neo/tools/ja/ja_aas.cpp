#include "tools/ja/ja_common.h"
#include "tools/ja/ja_world.h"
#include "tools/ja/ja_entities.h"
#include "tools/ja/ja_cm.h"
#include "tools/ja/ja_mesh.h"
#include "tools/ja/ja_aassurf.h"
#include "tools/ja/ja_aaslog.h"
#include "idlib/hashing/MD5.h"
#include "idlib/geometry/Winding.h"
#include "idlib/geometry/Surface_Patch.h"
#include "idlib/MapFile.h"
#include "idlib/containers/HashIndex.h"
#include "framework/DeclManager.h"
#include "renderer/Material.h"
#include <math.h>

enum {
	AAS_PRIM_DEFAULT,
	AAS_PRIM_NEVER,
	AAS_PRIM_ALWAYS,
	AAS_PRIM_EXPLICIT
};

static const int AAS_SOLID = 0x100;
static const int AAS_WATER = 0x200;
static const int AAS_CLUSTERPORTAL = 0x400;
static const int AAS_OBSTACLE = 0x800;

struct jaAASSettings {
	int				type;
	idStr			fileExtension;
	float			bbox[6];
	int				primitiveMode[4];
	float			gravity[3];
	float			gravityDir[3];
	float			invGravityDir[3];
	float			gravityValue;
	float			values[12];
	int				tt[4];
};

static const char *jaAASValueNames[12] = {
	"maxStepHeight", "maxBarrierHeight", "maxWaterJumpHeight", "maxFallHeight", "minFloorCos", "minHighCeiling",
	"groundSpeed", "waterSpeed", "ladderSpeed", "wallCornerEdgeRadius", "ledgeCornerEdgeRadius", "obstaclePVSRadius"
};
static const char *jaAASTTNames[4] = { "tt_barrierJump", "tt_waterJump", "tt_startWalkOffLedge", "tt_startLadderClimb" };
static const char *jaAASModeNames[4] = { "primitiveModeBrush", "primitiveModePatch", "primitiveModeModel", "primitiveModeTerrain" };

struct jaAASPlane {
	float			p[4];
	int				flags;
};

struct jaAASBrush {
	float			bounds[6];
	idList<jaAASPlane> planes;
	int				triangles;
};

struct jaAASCell {
	int				index;
	idStr			name;
	float			bounds[6];
	float			split[4];
	idList<const jaAASBrush *> brushes;
	idList<int>		indexes;
	jaAASCell *		children[2];
					jaAASCell() : index( -1 ) {
						memset( split, 0, sizeof( split ) );
						children[0] = children[1] = NULL;
					}
					~jaAASCell() {
						delete children[0];
						delete children[1];
					}
};

struct jaAASXform {
	float			m[3][3];
	float			o[3];
	void			Identity() {
						memset( this, 0, sizeof( *this ) );
						m[0][0] = m[1][1] = m[2][2] = 1.0f;
					}
	void			Set( const jaTransform &t ) {
						for ( int i = 0; i < 3; i++ ) {
							for ( int j = 0; j < 3; j++ ) {
								m[i][j] = t.axis[i][j];
							}
							o[i] = t.origin[i];
						}
					}
	jaAASXform		Compose( const jaAASXform &p ) const {
						jaAASXform r;
						for ( int i = 0; i < 3; i++ ) {
							for ( int j = 0; j < 3; j++ ) {
								r.m[i][j] = (float)( ( (double)m[i][0] * p.m[0][j] + (double)m[i][1] * p.m[1][j] ) + (double)m[i][2] * p.m[2][j] );
							}
						}
						for ( int j = 0; j < 3; j++ ) {
							float t = (float)( ( (double)o[0] * p.m[0][j] + (double)o[1] * p.m[1][j] ) + (double)o[2] * p.m[2][j] );
							r.o[j] = p.o[j] + t;
						}
						return r;
					}
	jaAASXform		Primitive( const jaTransform &t ) const {
						jaAASXform r;
						for ( int j = 0; j < 3; j++ ) {
							float d = (float)( ( (double)t.origin.x * m[0][j] + (double)t.origin.y * m[1][j] ) + (double)t.origin.z * m[2][j] );
							r.o[j] = (float)( (double)o[j] + d );
						}
						for ( int i = 0; i < 3; i++ ) {
							for ( int j = 0; j < 3; j++ ) {
								r.m[i][j] = (float)( ( (double)m[2][j] * t.axis[i][2] + (double)m[0][j] * t.axis[i][0] ) + (double)t.axis[i][1] * m[1][j] );
							}
						}
						return r;
					}
};

class jaAASExport {
public:
					jaAASExport() : numBrushes( 0 ), numPatches( 0 ), numModels( 0 ), numTerrains( 0 ), root( NULL ) {}
					~jaAASExport();
	bool			LoadSettings( const char *name );
	bool			WriteSettings( const char *path ) const;
	int				AASFlags( int contents ) const;
	bool			Include( int contents, int mode, const char *expandAAS ) const;
	void			AddBrush( const jaPrimitive &p, const jaAASXform &stack );
	void			AddPatch( const jaPrimitive &p, const jaAASXform &stack );
	void			AddTerrain( const char *modelName );
	bool			Build( const char *dir );
	jaAASSettings	settings;
	int				numBrushes;
	int				numPatches;
	int				numModels;
	int				numTerrains;
private:
	idList<jaAASBrush *> convexes;
	idList<jaAASBrush *> obstacles;
	idList<jaAASBrush *> clusterPortals;
	idList<idVec3>	verts;
	idList<int>		indexes;
	jaAASCell *		root;
	idList<jaAASCell *> cells;
	void			BrushBounds( jaAASBrush &b ) const;
	void			RootBounds();
	void			BuildCell( jaAASCell *cell );
	void			Distribute( jaAASCell *cell, int axis, float split );
	void			CellName( jaAASCell *cell ) const;
	bool			WriteCell( const char *path, const jaAASCell *cell ) const;
	bool			WriteFinishList( const char *dir ) const;
	bool			WritePolytopes( const char *path, const idList<jaAASBrush *> &list ) const;
};

jaAASExport::~jaAASExport() {
	convexes.DeleteContents( true );
	obstacles.DeleteContents( true );
	clusterPortals.DeleteContents( true );
	delete root;
}

static idStr JA_AASFloat( float f ) {
	idStr s = JA_FormatFixed( f, 10 );
	if ( s.Find( '.' ) >= 0 ) {
		s.StripTrailing( '0' );
		s.StripTrailing( '.' );
	}
	return s;
}

static void JA_AASWriteFloat( idFile *f, float v ) {
	f->WriteFloat( idMath::Fabs( v ) < idMath::FLT_EPSILON ? 0.0f : v );
}

static void JA_AASPrint( idFile *f, const char *fmt, ... ) {
	char buf[4096];
	va_list argptr;
	va_start( argptr, fmt );
	idStr::vsnPrintf( buf, sizeof( buf ), fmt, argptr );
	va_end( argptr );
	f->Write( buf, (int)strlen( buf ) );
}

static bool JA_AASReadVec( const char *text, float *out, int n ) {
	idLexer src( text, (int)strlen( text ), "aas settings", LEXFL_NOERRORS | LEXFL_NOWARNINGS );
	for ( int i = 0; i < n; i++ ) {
		idToken token;
		if ( !src.ReadToken( &token ) ) {
			return false;
		}
		if ( token == "(" || token == ")" ) {
			i--;
			continue;
		}
		float sign = 1.0f;
		if ( token == "-" ) {
			if ( !src.ReadToken( &token ) ) {
				return false;
			}
			if ( token.type != TT_NUMBER ) {
				i--;
				continue;
			}
			sign = -1.0f;
		}
		out[i] = sign * token.GetFloatValue();
	}
	return true;
}

bool jaAASExport::LoadSettings( const char *name ) {
	const idDecl *decl = declManager->FindType( DECL_ETQW_STRINGMAP, name, false );
	if ( !decl ) {
		JA_Warning( "ja: couldn't find the stringMap '%s' (def/aas.def)", name );
		return false;
	}
	idList<char> text;
	text.SetNum( decl->GetTextLength() + 1 );
	decl->GetText( text.Ptr() );
	idDict dict;
	idLexer src( text.Ptr(), (int)strlen( text.Ptr() ), name, DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );
	idToken key, value;
	while ( src.ReadToken( &key ) && key != "}" ) {
		if ( !src.ReadToken( &value ) ) {
			break;
		}
		dict.Set( key, value );
	}
	settings.type = idStr::Icmp( dict.GetString( "type" ), "vehicle" ) ? 0 : 1;
	settings.fileExtension = dict.GetString( "fileExtensionAAS" );
	if ( !JA_AASReadVec( dict.GetString( "bbox" ), settings.bbox, 6 ) ) {
		JA_Warning( "ja: invalid 'bbox' in '%s'", name );
		return false;
	}
	for ( int i = 0; i < 4; i++ ) {
		const char *m = dict.GetString( jaAASModeNames[i] );
		if ( !idStr::Icmp( m, "never" ) ) {
			settings.primitiveMode[i] = AAS_PRIM_NEVER;
		} else if ( !idStr::Icmp( m, "always" ) ) {
			settings.primitiveMode[i] = AAS_PRIM_ALWAYS;
		} else if ( !idStr::Icmp( m, "explicit" ) ) {
			settings.primitiveMode[i] = AAS_PRIM_EXPLICIT;
		} else {
			settings.primitiveMode[i] = AAS_PRIM_DEFAULT;
		}
	}
	JA_AASReadVec( dict.GetString( "gravity", "0 0 -1066" ), settings.gravity, 3 );
	float gx = settings.gravity[0], gy = settings.gravity[1], gz = settings.gravity[2];
	settings.gravityValue = idMath::Sqrt( gx * gx + gy * gy + gz * gz );
	JA_Normalize( gx, gy, gz );
	settings.gravityDir[0] = gx;
	settings.gravityDir[1] = gy;
	settings.gravityDir[2] = gz;
	settings.invGravityDir[0] = -gx;
	settings.invGravityDir[1] = -gy;
	settings.invGravityDir[2] = -gz;
	for ( int i = 0; i < 12; i++ ) {
		settings.values[i] = dict.GetFloat( jaAASValueNames[i] );
	}
	for ( int i = 0; i < 4; i++ ) {
		settings.tt[i] = dict.GetInt( jaAASTTNames[i] );
	}
	return true;
}

bool jaAASExport::WriteSettings( const char *path ) const {
	idFile *f = fileSystem->OpenFileWrite( path );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", path );
		return false;
	}
	JA_AASPrint( f, "settings {\n" );
	JA_AASPrint( f, "\ttype = %s\n", settings.type ? "vehicle" : "player" );
	JA_AASPrint( f, "\tfileExtensionAAS = \"%s\"\n", settings.fileExtension.c_str() );
	JA_AASPrint( f, "\tbbox = (%s %s %s)-(%s %s %s)\n", JA_AASFloat( settings.bbox[0] ).c_str(), JA_AASFloat( settings.bbox[1] ).c_str(),
		JA_AASFloat( settings.bbox[2] ).c_str(), JA_AASFloat( settings.bbox[3] ).c_str(), JA_AASFloat( settings.bbox[4] ).c_str(),
		JA_AASFloat( settings.bbox[5] ).c_str() );
	for ( int i = 0; i < 4; i++ ) {
		JA_AASPrint( f, "\t%s = %d\n", jaAASModeNames[i], settings.primitiveMode[i] );
	}
	JA_AASPrint( f, "\tgravity = (%s %s %s)\n", JA_AASFloat( settings.gravity[0] ).c_str(), JA_AASFloat( settings.gravity[1] ).c_str(),
		JA_AASFloat( settings.gravity[2] ).c_str() );
	for ( int i = 0; i < 12; i++ ) {
		JA_AASPrint( f, "\t%s = %s\n", jaAASValueNames[i], JA_AASFloat( settings.values[i] ).c_str() );
	}
	for ( int i = 0; i < 4; i++ ) {
		JA_AASPrint( f, "\t%s = %d\n", jaAASTTNames[i], settings.tt[i] );
	}
	JA_AASPrint( f, "}\n" );
	fileSystem->CloseFile( f );
	return true;
}

int jaAASExport::AASFlags( int contents ) const {
	if ( settings.type == 0 ) {
		if ( contents & 9 ) {
			return AAS_SOLID;
		}
		if ( contents & 0x1000000 ) {
			return ( contents & 4 ) ? AAS_WATER : AAS_SOLID;
		}
	} else {
		if ( contents & 0x2001 ) {
			return AAS_SOLID;
		}
		if ( contents & 0x3000000 ) {
			return ( contents & 4 ) ? AAS_WATER : AAS_SOLID;
		}
	}
	int flags = 0;
	if ( contents & 4 ) {
		flags = AAS_WATER;
	}
	if ( contents & 0x8000000 ) {
		flags |= AAS_OBSTACLE;
	}
	if ( contents & 0x4000000 ) {
		flags |= AAS_CLUSTERPORTAL;
	}
	return flags;
}

bool jaAASExport::Include( int contents, int mode, const char *expandAAS ) const {
	if ( mode == AAS_PRIM_NEVER ) {
		return false;
	}
	if ( mode == AAS_PRIM_ALWAYS ) {
		return AASFlags( contents ) != 0;
	}
	if ( expandAAS ) {
		if ( idStr::Icmp( expandAAS, "1" ) ) {
			return false;
		}
		return AASFlags( contents ) != 0;
	}
	if ( mode == AAS_PRIM_EXPLICIT ) {
		return false;
	}
	return AASFlags( contents ) != 0;
}

static void JA_AASBaseForPlane( idFixedWinding &w, const float *n, float dist, float maxCoord ) {
	float left[2];
	const float d = (float)( (double)n[0] * n[0] + (double)n[1] * n[1] );
	if ( d == 0.0f ) {
		left[0] = 1.0f;
		left[1] = 0.0f;
	} else {
		const float s = (float)sqrt( (double)d );
		const float inv = (float)( 1.0 / s );
		left[0] = (float)( (double)inv * -n[1] );
		left[1] = (float)( (double)inv * n[0] );
	}
	const float up[3] = { maxCoord * left[0], maxCoord * left[1], maxCoord * 0.0f };
	const float c0 = (float)( (double)left[1] * n[2] - (double)n[1] * 0.0 );
	const float c1 = (float)( (double)n[0] * 0.0 - (double)left[0] * n[2] );
	const float c2 = (float)( (double)n[1] * left[0] - (double)n[0] * left[1] );
	const float down[3] = { c0 * maxCoord, c1 * maxCoord, maxCoord * c2 };
	const float org[3] = { dist * n[0], n[1] * dist, dist * n[2] };
	float om[3], op[3];
	for ( int i = 0; i < 3; i++ ) {
		om[i] = org[i] - down[i];
		op[i] = org[i] + down[i];
	}
	w.Clear();
	idVec5 p;
	p.s = p.t = 0.0f;
	p.x = up[0] + om[0];
	p.y = up[1] + om[1];
	p.z = up[2] + om[2];
	w.AddPoint( p );
	p.x = op[0] + up[0];
	p.y = op[1] + up[1];
	p.z = op[2] + up[2];
	w.AddPoint( p );
	p.x = op[0] - up[0];
	p.y = op[1] - up[1];
	p.z = op[2] - up[2];
	w.AddPoint( p );
	p.x = om[0] - up[0];
	p.y = om[1] - up[1];
	p.z = om[2] - up[2];
	w.AddPoint( p );
}

static bool JA_AASClipInPlace( idFixedWinding &w, const float *plane, float epsilon ) {
	const int n = w.GetNumPoints();
	double dists[MAX_POINTS_ON_WINDING + 4];
	byte sides[MAX_POINTS_ON_WINDING + 4];
	int counts[3] = { 0, 0, 0 };
	const float negEps = -epsilon;
	for ( int i = 0; i < n; i++ ) {
		const idVec5 &p = w[i];
		const float d = (float)( ( ( (double)p.z * plane[2] + (double)p.y * plane[1] ) + (double)p.x * plane[0] ) + plane[3] );
		dists[i] = d;
		const float t1 = negEps - d;
		const float t2 = epsilon - d;
		const int back = !( *(const unsigned int *)&t1 >> 31 );
		const int notFront = !( *(const unsigned int *)&t2 >> 31 );
		sides[i] = (byte)( ( ( notFront ^ back ) << 1 ) | back );
		counts[ sides[i] ]++;
	}
	sides[n] = sides[0];
	dists[n] = dists[0];
	if ( !counts[SIDE_FRONT] ) {
		if ( !counts[SIDE_BACK] ) {
			return true;
		}
		w.Clear();
		return false;
	}
	if ( !counts[SIDE_BACK] ) {
		return true;
	}
	idFixedWinding out;
	for ( int i = 0; i < n; i++ ) {
		const idVec5 &p1 = w[i];
		if ( sides[i] == SIDE_ON ) {
			out.AddPoint( p1 );
			continue;
		}
		if ( sides[i] == SIDE_FRONT ) {
			out.AddPoint( p1 );
		}
		if ( sides[i + 1] == SIDE_ON || sides[i + 1] == sides[i] ) {
			continue;
		}
		const idVec5 &p2 = w[ ( i + 1 ) % n ];
		const idVec5 &from = sides[i] == SIDE_FRONT ? p1 : p2;
		const idVec5 &to = sides[i] == SIDE_FRONT ? p2 : p1;
		const double dFrom = sides[i] == SIDE_FRONT ? dists[i] : dists[i + 1];
		const double dTo = sides[i] == SIDE_FRONT ? dists[i + 1] : dists[i];
		const double dot = dFrom / ( dFrom - dTo );
		idVec5 mid;
		for ( int j = 0; j < 3; j++ ) {
			if ( plane[j] == 1.0f ) {
				mid[j] = -plane[3];
			} else if ( plane[j] == -1.0f ) {
				mid[j] = plane[3];
			} else {
				mid[j] = (float)( ( (double)to[j] - (double)from[j] ) * dot + (double)from[j] );
			}
		}
		mid.s = (float)( ( (double)to.s - (double)from.s ) * dot + (double)from.s );
		mid.t = (float)( ( (double)to.t - (double)from.t ) * dot + (double)from.t );
		out.AddPoint( mid );
	}
	w = out;
	return true;
}

void jaAASExport::BrushBounds( jaAASBrush &b ) const {
	idList<jaAASPlane> used;
	for ( int i = 0; i < b.planes.Num(); i++ ) {
		const float *p = b.planes[i].p;
		idFixedWinding w;
		JA_AASBaseForPlane( w, p, -p[3], 131072.0f );
		for ( int j = 0; j < b.planes.Num(); j++ ) {
			if ( j == i ) {
				continue;
			}
			if ( !JA_AASClipInPlace( w, b.planes[j].p, 0.1f ) ) {
				break;
			}
		}
		if ( w.GetNumPoints() ) {
			used.Append( b.planes[i] );
		}
	}
	b.planes = used;
	b.triangles = 0;
	for ( int i = 0; i < 3; i++ ) {
		b.bounds[i] = idMath::INFINITY;
		b.bounds[3 + i] = -idMath::INFINITY;
	}
	for ( int i = 0; i < b.planes.Num(); i++ ) {
		const float *p = b.planes[i].p;
		idFixedWinding w;
		JA_AASBaseForPlane( w, p, -p[3], 131072.0f );
		for ( int j = 0; j < b.planes.Num(); j++ ) {
			if ( j == i ) {
				continue;
			}
			if ( !JA_AASClipInPlace( w, b.planes[j].p, 0.1f ) ) {
				break;
			}
		}
		b.triangles += w.GetNumPoints() - 2;
		for ( int k = 0; k < w.GetNumPoints(); k++ ) {
			const idVec5 &v = w[k];
			for ( int a = 0; a < 3; a++ ) {
				if ( !( b.bounds[a] < v[a] ) ) {
					b.bounds[a] = v[a];
				}
			}
			for ( int a = 0; a < 3; a++ ) {
				if ( !( v[a] > b.bounds[3 + a] ) ) {
					continue;
				}
				b.bounds[3 + a] = v[a];
			}
		}
	}
}

static void JA_AASSnapPlane( float &x, float &y, float &z, float &d ) {
	bool snap = false;
	bool general = false;
	float nx = x;
	if ( x == 0.0f ) {
		if ( y != 0.0f && z != 0.0f ) {
			general = true;
		} else if ( y != 0.0f ) {
			if ( y <= 0.0f ) {
				if ( y != -1.0f ) {
					y = -1.0f;
					snap = true;
				}
			} else if ( y != 1.0f ) {
				y = 1.0f;
				snap = true;
			}
		} else if ( z <= 0.0f ) {
			if ( z != -1.0f ) {
				z = -1.0f;
				snap = true;
			}
		} else if ( z != 1.0f ) {
			z = 1.0f;
			snap = true;
		}
	} else if ( y != 0.0f || z != 0.0f ) {
		general = true;
	} else if ( x <= 0.0f ) {
		nx = -1.0f;
		snap = x != -1.0f;
	} else {
		nx = 1.0f;
		snap = x != 1.0f;
	}
	if ( general ) {
		if ( idMath::Fabs( x ) == 1.0f ) {
			if ( y == 0.0f && z == 0.0f ) {
				return;
			}
			y = 0.0f;
			z = 0.0f;
			snap = true;
		} else if ( idMath::Fabs( y ) == 1.0f ) {
			if ( x == 0.0f && z == 0.0f ) {
				return;
			}
			z = 0.0f;
			nx = 0.0f;
			snap = true;
		} else {
			if ( idMath::Fabs( z ) != 1.0f || ( x == 0.0f && y == 0.0f ) ) {
				return;
			}
			y = 0.0f;
			nx = 0.0f;
			snap = true;
		}
	}
	if ( !snap ) {
		return;
	}
	x = nx;
	double r = floor( (double)d + 0.5 );
	if ( fabs( (double)d - (double)(float)r ) < 0.0001 ) {
		d = (float)r;
	}
}

void jaAASExport::AddBrush( const jaPrimitive &p, const jaAASXform &stack ) {
	int contents = 0;
	idList<int> surfaceFlags;
	for ( int i = 0; i < p.faces.Num(); i++ ) {
		int c, s;
		JA_MaterialFlags( declManager->FindMaterial( p.faces[i].material ), c, s );
		contents |= c;
		surfaceFlags.Append( s );
	}
	const char *expandAAS = p.dict.FindKey( "expandAAS" ) ? p.dict.GetString( "expandAAS" ) : NULL;
	if ( !Include( contents, settings.primitiveMode[0], expandAAS ) ) {
		return;
	}
	const int flags = AASFlags( contents );
	numBrushes++;
	const jaAASXform xf = stack.Primitive( p.transform );
	const float *R = &xf.m[0][0];
	const float *O = xf.o;
	jaAASBrush *b = new jaAASBrush;
	for ( int i = 0; i < p.faces.Num(); i++ ) {
		const idPlane &src = p.faces[i].plane;
		float x = -src[0], y = -src[1], z = -src[2], d = -src[3];
		JA_AASSnapPlane( x, y, z, d );
		const float tx = (float)( ( (double)z * R[6] + (double)R[0] * x ) + (double)y * R[3] );
		const float ty = (float)( ( (double)z * R[7] + (double)y * R[4] ) + (double)R[1] * x );
		const float tz = (float)( ( (double)R[5] * y + (double)R[2] * x ) + (double)R[8] * z );
		const float dot = (float)( ( (double)tz * O[2] + (double)tx * O[0] ) + (double)O[1] * ty );
		jaAASPlane &pl = b->planes.Alloc();
		pl.p[0] = tx;
		pl.p[1] = ty;
		pl.p[2] = tz;
		const float zG = (float)( (double)z * 0.0 );
		double nd = ( ( (double)d + zG ) + 0.0 * (double)y ) + 0.0 * (double)x;
		nd -= ( (double)tz * 0.0 + (double)ty * 0.0 ) + (double)tx * 0.0;
		pl.p[3] = (float)( nd - dot );
		pl.flags = 0;
		if ( surfaceFlags[i] & 0x800 ) {
			pl.flags = 0x20;
		}
		if ( surfaceFlags[i] & 8 ) {
			pl.flags = 0x200;
		}
	}
	BrushBounds( *b );
	if ( flags & AAS_SOLID ) {
		convexes.Append( b );
		return;
	}
	if ( flags & AAS_WATER ) {
		const float *inv = settings.invGravityDir;
		const float cx = ( b->bounds[0] + b->bounds[3] ) * 0.5f;
		const float cy = ( b->bounds[4] + b->bounds[1] ) * 0.5f;
		const float cz = ( b->bounds[5] + b->bounds[2] ) * 0.5f;
		double s = fabs( (double)inv[1] * ( (double)b->bounds[4] - cy ) ) + fabs( ( (double)b->bounds[3] - cx ) * inv[0] );
		s += fabs( (double)inv[2] * ( (double)b->bounds[5] - cz ) );
		s += (double)cz * inv[2];
		s += (double)inv[1] * cy;
		s += (double)inv[0] * cx;
		jaAASPlane &pl = b->planes.Alloc();
		pl.p[0] = -inv[0];
		pl.p[1] = -inv[1];
		pl.p[2] = -inv[2];
		pl.p[3] = (float)( s - 48.0 );
		pl.flags = AAS_SOLID;
		convexes.Append( b );
		return;
	}
	if ( flags & AAS_OBSTACLE ) {
		obstacles.Append( b );
		return;
	}
	clusterPortals.Append( b );
}

void jaAASExport::AddPatch( const jaPrimitive &p, const jaAASXform &stack ) {
	const jaPatch *src = p.patch;
	if ( !src->verts.Num() ) {
		return;
	}
	int contents, surfaceFlags;
	JA_MaterialFlags( declManager->FindMaterial( src->material ), contents, surfaceFlags );
	const char *expandAAS = src->dict.FindKey( "expandAAS" ) ? src->dict.GetString( "expandAAS" ) : NULL;
	if ( !Include( contents, settings.primitiveMode[1], expandAAS ) ) {
		return;
	}
	if ( !( AASFlags( contents ) & AAS_SOLID ) ) {
		return;
	}
	numPatches++;
	idSurface_Patch sp( src->width, src->height );
	sp.SetSize( src->width, src->height );
	for ( int i = 0; i < src->width * src->height; i++ ) {
		sp[i] = src->verts[i];
	}
	if ( src->useExplicitSubdivisions ) {
		sp.SubdivideExplicit( src->explicitSubdivisions[0], src->explicitSubdivisions[1], false );
	} else {
		sp.Subdivide( DEFAULT_CURVE_MAX_ERROR, DEFAULT_CURVE_MAX_ERROR, DEFAULT_CURVE_MAX_LENGTH, false );
	}
	const jaAASXform xf = stack.Primitive( src->transform );
	const float *R = &xf.m[0][0];
	const float *O = xf.o;
	const int first = verts.Num();
	for ( int i = 0; i < sp.GetNumVertices(); i++ ) {
		const idVec3 &v = sp[i].xyz;
		idVec3 &out = verts.Alloc();
		out.x = (float)( ( ( (double)O[0] + (double)v.z * R[6] ) + (double)v.y * R[3] ) + (double)v.x * R[0] );
		out.y = (float)( ( ( (double)v.z * R[7] + (double)R[1] * v.x ) + (double)v.y * R[4] ) + O[1] );
		out.z = (float)( ( ( (double)O[2] + (double)v.z * R[8] ) + (double)v.y * R[5] ) + (double)v.x * R[2] );
	}
	const int *idx = sp.GetIndexes();
	for ( int i = 0; i + 2 < sp.GetNumIndexes(); i += 3 ) {
		const int a = idx[i], b = idx[i + 1], c = idx[i + 2];
		if ( a == b || a == c || b == c ) {
			continue;
		}
		const idVec3 &va = sp[a].xyz, &vb = sp[b].xyz, &vc = sp[c].xyz;
		if ( ( va - vb ).LengthSqr() < 0.010000001f || ( va - vc ).LengthSqr() < 0.010000001f || ( vb - vc ).LengthSqr() < 0.010000001f ) {
			continue;
		}
		indexes.Append( first + a );
		indexes.Append( first + b );
		indexes.Append( first + c );
	}
}

void jaAASExport::AddTerrain( const char *modelName ) {
	if ( !Include( 1, settings.primitiveMode[3], NULL ) ) {
		return;
	}
	jaMesh mesh;
	if ( !mesh.LoadLWO( modelName ) ) {
		return;
	}
	numTerrains++;
	idHashIndex hash;
	idList<int> uniqPoint;
	idList<idVec2> uniqST;
	const int first = verts.Num();
	for ( int i = 0; i < mesh.verts.Num(); i++ ) {
		const jaMeshVert &v = mesh.verts[i];
		int found = -1;
		for ( int h = hash.First( v.point ); h >= 0; h = hash.Next( h ) ) {
			if ( uniqPoint[h] == v.point && uniqST[h] == v.st ) {
				found = h;
				break;
			}
		}
		if ( found < 0 ) {
			hash.Add( v.point, uniqPoint.Num() );
			uniqPoint.Append( v.point );
			uniqST.Append( v.st );
			idVec3 &out = verts.Alloc();
			out.x = (float)( ( ( 0.0 + (double)v.xyz.z * 0.0 ) + (double)v.xyz.y * 0.0 ) + 1.0 * (double)v.xyz.x );
			out.y = (float)( ( ( 0.0 * (double)v.xyz.z + (double)v.xyz.x * 0.0 ) + (double)v.xyz.y * 1.0 ) + 0.0 );
			out.z = (float)( ( ( (double)v.xyz.z * 1.0 + 0.0 * (double)v.xyz.x ) + (double)v.xyz.y * 0.0 ) + 0.0 );
		}
	}
	mesh.EngineOrder();
	for ( int i = 0; i + 2 < mesh.verts.Num(); i += 3 ) {
		int tri[3];
		for ( int k = 0; k < 3; k++ ) {
			const jaMeshVert &v = mesh.verts[i + k];
			tri[k] = -1;
			for ( int h = hash.First( v.point ); h >= 0; h = hash.Next( h ) ) {
				if ( uniqPoint[h] == v.point && uniqST[h] == v.st ) {
					tri[k] = h;
					break;
				}
			}
		}
		const idVec3 &a = verts[ first + tri[0] ], &b = verts[ first + tri[1] ], &c = verts[ first + tri[2] ];
		if ( tri[0] == tri[1] || tri[0] == tri[2] || tri[1] == tri[2] ) {
			continue;
		}
		if ( ( a - b ).LengthSqr() < 0.010000001f || ( a - c ).LengthSqr() < 0.010000001f || ( b - c ).LengthSqr() < 0.010000001f ) {
			continue;
		}
		for ( int k = 0; k < 3; k++ ) {
			indexes.Append( first + tri[k] );
		}
	}
}

void jaAASExport::RootBounds() {
	float *b = root->bounds;
	for ( int i = 0; i < 3; i++ ) {
		b[i] = idMath::INFINITY;
		b[3 + i] = -idMath::INFINITY;
	}
	for ( int i = 0; i < verts.Num(); i++ ) {
		for ( int a = 0; a < 3; a++ ) {
			if ( verts[i][a] < b[a] ) {
				b[a] = verts[i][a];
			}
			if ( verts[i][a] > b[3 + a] ) {
				b[3 + a] = verts[i][a];
			}
		}
	}
	for ( int i = 0; i < root->brushes.Num(); i++ ) {
		const float *bb = root->brushes[i]->bounds;
		for ( int a = 0; a < 3; a++ ) {
			if ( bb[a] <= b[a] ) {
				b[a] = bb[a];
			}
			if ( b[3 + a] <= bb[3 + a] ) {
				b[3 + a] = bb[3 + a];
			}
		}
	}
	const float g = (float)(int)root->split[3];
	for ( int a = 0; a < 3; a++ ) {
		b[a] = g * (float)floor( ( ( (double)b[a] - settings.bbox[3 + a] ) + 1.0 ) / g );
		b[3 + a] = g * (float)ceil( ( ( (double)b[3 + a] - settings.bbox[a] ) - 1.0 ) / g );
	}
}

void jaAASExport::Distribute( jaAASCell *cell, int axis, float split ) {
	const float eps = 0.1f;
	const float low = (float)( ( (double)settings.bbox[axis] + split ) - eps );
	const float high = (float)( ( (double)split + settings.bbox[3 + axis] ) + eps );
	jaAASCell *upper = cell->children[0];
	jaAASCell *lower = cell->children[1];
	for ( int i = 0; i < cell->brushes.Num(); i++ ) {
		const jaAASBrush *b = cell->brushes[i];
		if ( b->bounds[axis] <= high ) {
			if ( low <= b->bounds[3 + axis] ) {
				upper->brushes.Append( b );
				lower->brushes.Append( b );
			} else {
				lower->brushes.Append( b );
			}
		} else {
			upper->brushes.Append( b );
		}
	}
	for ( int i = 0; i + 2 < cell->indexes.Num(); i += 3 ) {
		const float v0 = verts[ cell->indexes[i] ][axis];
		const float v1 = verts[ cell->indexes[i + 1] ][axis];
		const float v2 = verts[ cell->indexes[i + 2] ][axis];
		if ( low < v0 || low < v1 || low < v2 ) {
			upper->indexes.Append( cell->indexes[i] );
			upper->indexes.Append( cell->indexes[i + 1] );
			upper->indexes.Append( cell->indexes[i + 2] );
		}
		if ( v0 < high || v1 < high || v2 < high ) {
			lower->indexes.Append( cell->indexes[i] );
			lower->indexes.Append( cell->indexes[i + 1] );
			lower->indexes.Append( cell->indexes[i + 2] );
		}
	}
	cell->brushes.Clear();
	cell->indexes.Clear();
}

void jaAASExport::CellName( jaAASCell *cell ) const {
	const int cx = ( (int)cell->bounds[3] - (int)cell->bounds[0] ) / 2 + (int)cell->bounds[0];
	const int cy = ( (int)cell->bounds[4] - (int)cell->bounds[1] ) / 2 + (int)cell->bounds[1];
	const int cz = ( (int)cell->bounds[5] - (int)cell->bounds[2] ) / 2 + (int)cell->bounds[2];
	int x = 0, y = 0, z = 0;
	int step = 0x40000;
	cell->name.Clear();
	for ( int i = 0; i < 18; i++ ) {
		if ( x == cx && y == cy && z == cz ) {
			return;
		}
		cell->name += (char)( '0' + ( ( ( x < cx ) << 2 ) | ( ( y < cy ) << 1 ) | ( z < cz ) ) );
		const int half = step / 2;
		y += ( y < cy ) * step - half;
		x += ( x < cx ) * step - half;
		z += ( z < cz ) * step - half;
		step = half;
	}
}

void jaAASExport::BuildCell( jaAASCell *cell ) {
	if ( !cell->brushes.Num() && !cell->indexes.Num() ) {
		return;
	}
	const float g = cell->split[3];
	float half[3];
	for ( int a = 0; a < 3; a++ ) {
		half[a] = ( cell->bounds[3 + a] - cell->bounds[a] ) * 0.5f;
	}
	int axis;
	float split = 0.0f;
	for ( axis = 0; axis < 3; axis++ ) {
		double f;
		if ( half[axis] <= g ) {
			f = floor( (double)cell->bounds[axis] / g );
		} else {
			f = floor( ( (double)cell->bounds[axis] + half[axis] ) / g );
		}
		split = (float)( (double)g * ( (double)(float)f + 1.0 ) );
		if ( (double)cell->bounds[axis] + 1.0 < split && split < (double)cell->bounds[3 + axis] - 1.0 ) {
			break;
		}
	}
	if ( axis == 3 ) {
		CellName( cell );
		cell->index = cells.Num();
		cells.Append( cell );
		return;
	}
	split = (float)(int)split;
	for ( int k = 0; k < 2; k++ ) {
		jaAASCell *c = new jaAASCell;
		memcpy( c->bounds, cell->bounds, sizeof( c->bounds ) );
		c->split[3] = g;
		cell->children[k] = c;
	}
	cell->children[0]->bounds[axis] = split;
	cell->children[1]->bounds[3 + axis] = split;
	Distribute( cell, axis, split );
	BuildCell( cell->children[0] );
	BuildCell( cell->children[1] );
}

bool jaAASExport::WriteCell( const char *path, const jaAASCell *cell ) const {
	idList<int> remap;
	remap.SetNum( verts.Num() );
	for ( int i = 0; i < verts.Num(); i++ ) {
		remap[i] = 0;
	}
	for ( int i = 0; i < cell->indexes.Num(); i++ ) {
		remap[ cell->indexes[i] ] = 1;
	}
	idList<idVec3> cellVerts;
	for ( int i = 0; i < verts.Num(); i++ ) {
		if ( remap[i] ) {
			remap[i] = cellVerts.Num();
			cellVerts.Append( verts[i] );
		}
	}
	idList<int> cellIndexes;
	for ( int i = 0; i < cell->indexes.Num(); i++ ) {
		cellIndexes.Append( remap[ cell->indexes[i] ] );
	}
	unsigned int crc = 0;
	for ( int i = 0; i < cell->brushes.Num(); i++ ) {
		const jaAASBrush *b = cell->brushes[i];
		crc ^= MD5_BlockChecksum( b->planes.Ptr(), b->planes.Num() * (int)sizeof( jaAASPlane ) );
	}
	crc ^= MD5_BlockChecksum( cellIndexes.Ptr(), cellIndexes.Num() * 4 ) ^ MD5_BlockChecksum( cellVerts.Ptr(), cellVerts.Num() * 12 );
	idFile *f = fileSystem->OpenFileWrite( path );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", path );
		return false;
	}
	f->WriteInt( 0x4d4f4547 );
	f->WriteInt( 1 );
	f->WriteInt( (int)crc );
	f->WriteString( cell->name );
	f->WriteInt( cell->index );
	JA_AASWriteFloat( f, cell->split[3] );
	for ( int i = 0; i < 6; i++ ) {
		JA_AASWriteFloat( f, settings.bbox[i] );
	}
	for ( int i = 0; i < 4; i++ ) {
		JA_AASWriteFloat( f, 0.0f );
	}
	for ( int i = 0; i < 6; i++ ) {
		JA_AASWriteFloat( f, cell->bounds[i] );
	}
	for ( int i = 0; i < 3; i++ ) {
		JA_AASWriteFloat( f, 0.0f );
	}
	f->WriteInt( cell->brushes.Num() );
	for ( int i = 0; i < cell->brushes.Num(); i++ ) {
		const jaAASBrush *b = cell->brushes[i];
		for ( int k = 0; k < 6; k++ ) {
			JA_AASWriteFloat( f, b->bounds[k] );
		}
		f->WriteInt( b->planes.Num() );
		for ( int k = 0; k < b->planes.Num(); k++ ) {
			for ( int j = 0; j < 4; j++ ) {
				JA_AASWriteFloat( f, b->planes[k].p[j] );
			}
			f->WriteInt( b->planes[k].flags );
		}
	}
	f->WriteInt( cellVerts.Num() );
	for ( int i = 0; i < cellVerts.Num(); i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			JA_AASWriteFloat( f, cellVerts[i][j] );
		}
	}
	f->WriteInt( cellIndexes.Num() );
	for ( int i = 0; i < cellIndexes.Num(); i++ ) {
		f->WriteInt( cellIndexes[i] );
	}
	fileSystem->CloseFile( f );
	return true;
}

bool jaAASExport::WriteFinishList( const char *dir ) const {
	idStr path = va( "%saas_cspace_finish.txt", dir );
	idFile *f = fileSystem->OpenFileWrite( path );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", path.c_str() );
		return false;
	}
	JA_AASPrint( f, "%s %s %s %s %s %s\r\n", JA_AASFloat( settings.bbox[0] ).c_str(), JA_AASFloat( settings.bbox[1] ).c_str(),
		JA_AASFloat( settings.bbox[2] ).c_str(), JA_AASFloat( settings.bbox[3] ).c_str(), JA_AASFloat( settings.bbox[4] ).c_str(),
		JA_AASFloat( settings.bbox[5] ).c_str() );
	JA_AASPrint( f, "%s\r\n", JA_AASFloat( root->split[3] ).c_str() );
	JA_AASPrint( f, "%d\r\n", cells.Num() );
	for ( int i = 0; i < cells.Num(); i++ ) {
		JA_AASPrint( f, "\"%sexpand_%s.cellgeom\"\r\n", dir, cells[i]->name.c_str() );
	}
	fileSystem->CloseFile( f );
	return true;
}

bool jaAASExport::WritePolytopes( const char *path, const idList<jaAASBrush *> &list ) const {
	idFile *f = fileSystem->OpenFileWrite( path );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", path );
		return false;
	}
	f->WriteInt( list.Num() );
	for ( int i = 0; i < list.Num(); i++ ) {
		const jaAASBrush *b = list[i];
		idList<float> planes;
		idList<int> flags;
		for ( int j = 0; j < b->planes.Num(); j++ ) {
			for ( int k = 0; k < 4; k++ ) {
				planes.Append( b->planes[j].p[k] );
			}
			flags.Append( b->planes[j].flags );
		}
		jaAASSurface *s = new jaAASSurface;
		JA_AASBrushSurface( *s, planes.Ptr(), flags.Ptr(), b->planes.Num(), settings.bbox, 0.1f );
		s->Write( f );
		delete s;
	}
	fileSystem->CloseFile( f );
	return true;
}

bool jaAASExport::Build( const char *dir ) {
	int start = Sys_Milliseconds();
	int triangles = indexes.Num() / 3;
	for ( int i = 0; i < convexes.Num(); i++ ) {
		triangles += convexes[i]->triangles;
	}
	JA_AASLog( "%d convexes, %d triangles (%d total triangles)\n", convexes.Num(), indexes.Num() / 3, triangles );
	JA_AASLog( "Building Grid (%1.0f)...\n", 1024.0 );
	WritePolytopes( va( "%saas_obstacle.bspsurf", dir ), obstacles );
	WritePolytopes( va( "%saas_clusterportal.bspsurf", dir ), clusterPortals );
	if ( !convexes.Num() && !indexes.Num() ) {
		return false;
	}
	root = new jaAASCell;
	root->split[3] = 1024.0f;
	for ( int i = 0; i < convexes.Num(); i++ ) {
		root->brushes.Append( convexes[i] );
	}
	root->indexes = indexes;
	RootBounds();
	JA_AASLog( "bounds = (%1.0f, %1.0f, %1.0f) - (%1.0f, %1.0f, %1.0f)\n", root->bounds[0], root->bounds[1], root->bounds[2],
		root->bounds[3], root->bounds[4], root->bounds[5] );
	BuildCell( root );
	JA_AASLog( "Writing %d Grid Cells...\n", cells.Num() );
	for ( int i = 0; i < cells.Num(); i++ ) {
		if ( !WriteCell( va( "%sexpand_%s.cellgeom", dir, cells[i]->name.c_str() ), cells[i] ) ) {
			return false;
		}
	}
	JA_AASLog( "... %1.1f seconds\n", JA_AASSeconds( start ) );
	return WriteFinishList( dir );
}

static void JA_AASGather( jaAASExport &aas, const jaEntityCompiler &ents, const char *terrainModel ) {
	for ( int i = 0; i < ents.entities.Num(); i++ ) {
		const jaCompiledEntity &ce = *ents.entities[i];
		const jaWorldEntity &e = *ce.source;
		if ( !e.primitives.Num() || ce.lodLevel >= 0 ) {
			continue;
		}
		jaAASXform stack;
		stack.Identity();
		jaTransform ref;
		ref.origin = ce.refOrigin;
		ref.axis = ce.refAxis;
		jaAASXform r;
		r.Set( ref );
		stack = r.Compose( stack );
		bool isWorld = ce.eclass && ce.eclass->kind == jaEntityClass::WORLDSPAWN;
		if ( !isWorld ) {
			const char *expandAAS = NULL;
			if ( e.dict.FindKey( "expandAAS" ) ) {
				expandAAS = e.dict.GetString( "expandAAS" );
			} else if ( ce.eclass && ce.eclass->def && ce.eclass->def->FindKey( "expandAAS" ) ) {
				expandAAS = ce.eclass->def->GetString( "expandAAS" );
			}
			if ( !expandAAS || idStr::Cmp( expandAAS, "1" ) ) {
				continue;
			}
		}
		if ( !isWorld && e.hasTransform ) {
			jaAASXform t;
			t.Set( e.transform );
			stack = t.Compose( stack );
		}
		for ( int j = 0; j < e.primitives.Num(); j++ ) {
			const jaPrimitive &p = *e.primitives[j];
			if ( !p.patch && !p.faces.Num() ) {
				continue;
			}
			bool lod = false;
			for ( int g = 0; g < p.object.groups.Num() && !lod; g++ ) {
				const jaWorldGroup *grp = ce.world->FindGroup( p.object.groups[g] );
				lod = grp && !grp->object.kind.Icmp( "sdLODGroup_Level" );
			}
			if ( lod ) {
				continue;
			}
			if ( p.patch ) {
				aas.AddPatch( p, stack );
			} else {
				aas.AddBrush( p, stack );
			}
		}
	}
	if ( terrainModel && terrainModel[0] ) {
		aas.AddTerrain( terrainModel );
	}
}

void JA_AAS_f( const idCmdArgs &args ) {
	jaOptions opts;
	opts.Parse( args );
	if ( !opts.positional.Num() ) {
		common->Printf( "usage: jaAAS [-vehicle] [-exportOnly] [-debugModels] maps/name.world\n" );
		return;
	}
	JA_ResetWarnings();
	JA_AASLogClear();
	int start = Sys_Milliseconds();
	idStr path = opts.positional[0];
	path.BackSlashesToSlashes();
	if ( path.Icmpn( "maps/", 5 ) ) {
		path = "maps/" + path;
	}
	path.SetFileExtension( "world" );
	idStr mapBase = path;
	mapBase.StripFileExtension();

	jaAASExport aas;
	if ( !aas.LoadSettings( opts.Has( "vehicle" ) ? "aas_vehicle" : "aas_player" ) ) {
		return;
	}
	JA_Printf( "--- jaAAS %s (%s) ---\n", path.c_str(), aas.settings.fileExtension.c_str() );
	jaEntityCompiler ents;
	ents.fullCompile = false;
	if ( !ents.Compile( path ) ) {
		JA_Warning( "ja: couldn't load %s", path.c_str() );
		return;
	}
	idStr terrainModel;
	if ( ents.mainWorld && ents.mainWorld->terrainFiles.Num() ) {
		jaDocument sft;
		if ( sft.LoadFile( mapBase + ".sft" ) ) {
			for ( int i = 0; i < sft.root.block.Num(); i++ ) {
				const jaStatement *s = sft.root.block[i];
				if ( !s->NumTokens() && s->hasBlock ) {
					terrainModel = s->GetString( "model" );
					break;
				}
			}
		}
	}
	idStr dir = va( "generated/aas2/%s/%s/", mapBase.c_str(), aas.settings.fileExtension.c_str() );
	aas.WriteSettings( dir + "aas_settings.txt" );
	idFile *reach = fileSystem->OpenFileWrite( dir + "aas_reach.txt" );
	if ( reach ) {
		fileSystem->CloseFile( reach );
	}
	JA_AASGather( aas, ents, terrainModel );
	JA_AASLog( "---------------------------\n" );
	JA_AASLog( "%6d brushes\n%6d patches\n%6d models\n%6d terrains\n", aas.numBrushes, aas.numPatches, aas.numModels, aas.numTerrains );
	JA_AASLog( "---------------------------\n" );
	if ( !aas.Build( dir ) ) {
		JA_Printf( "--- jaAAS FAILED in %d ms, %d warnings ---\n", Sys_Milliseconds() - start, JA_NumWarnings() );
		return;
	}
	int warnings = JA_NumWarnings();
	if ( !opts.Has( "exportOnly" ) ) {
		idStr stageDir = dir;
		stageDir.StripTrailing( '/' );
		idStr output = mapBase + "." + aas.settings.fileExtension;
		fileSystem->RemoveFile( dir + "aas_cspace.bspsurf" );
		fileSystem->RemoveFile( output );
		fileSystem->RemoveFile( output + "b" );
		void ( *stages[3] )( const idCmdArgs & ) = { JA_AASExpand_f, JA_AASFinish_f, JA_AASAreas_f };
		const char *names[3] = { "jaAASExpand", "jaAASFinish", "jaAASAreas" };
		for ( int i = 0; i < 3; i++ ) {
			idCmdArgs stageArgs( va( "%s %s%s", names[i], i == 2 && opts.Has( "debugModels" ) ? "-debugModels " : "", stageDir.c_str() ), true );
			stages[i]( stageArgs );
			warnings += JA_NumWarnings();
			if ( i == 1 ) {
				JA_AASLog( "---------------------------\n" );
				JA_AASLog( "... %1.1f seconds total\n", JA_AASSeconds( start ) );
				JA_AASLogWrite( stageDir, "expand" );
				JA_AASLogClear();
			}
		}
		if ( fileSystem->ReadFile( output + "b", NULL ) <= 0 ) {
			JA_Printf( "--- jaAAS FAILED in %d ms, %d warnings ---\n", Sys_Milliseconds() - start, warnings );
			return;
		}
	}
	JA_Printf( "--- jaAAS done in %d ms, %d warnings ---\n", Sys_Milliseconds() - start, warnings );
}
