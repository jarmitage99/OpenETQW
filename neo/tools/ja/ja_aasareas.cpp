#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aassurf.h"
#include "tools/ja/ja_aasareas.h"
#include "tools/ja/ja_aasdebug.h"
#include "tools/ja/ja_aaslog.h"
#include <math.h>

bool JA_AASReadSettings( const char *path, jaAASSettings &s ) {
	idLexer src( LEXFL_NOSTRINGCONCAT | LEXFL_NOSTRINGESCAPECHARS | LEXFL_ALLOWPATHNAMES );
	if ( !src.LoadFile( path ) ) {
		return false;
	}
	if ( !src.ExpectTokenString( "settings" ) || !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	static const char *floatNames[12] = {
		"maxStepHeight", "maxBarrierHeight", "maxWaterJumpHeight", "maxFallHeight", "minFloorCos", "minHighCeiling",
		"groundSpeed", "waterSpeed", "ladderSpeed", "wallCornerEdgeRadius", "ledgeCornerEdgeRadius", "obstaclePVSRadius"
	};
	static const char *intNames[4] = { "tt_barrierJump", "tt_waterJump", "tt_startWalkOffLedge", "tt_startLadderClimb" };
	static const char *primNames[4] = { "primitiveModeBrush", "primitiveModePatch", "primitiveModeModel", "primitiveModeTerrain" };
	idToken token;
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !src.ExpectTokenString( "=" ) ) {
			return false;
		}
		if ( token == "type" ) {
			idToken t;
			src.ReadToken( &t );
			s.type = ( t == "vehicle" ) ? 1 : 0;
		} else if ( token == "fileExtensionAAS" ) {
			idToken t;
			src.ReadToken( &t );
			s.fileExtension = t;
		} else if ( token == "bbox" ) {
			src.ExpectTokenString( "(" );
			for ( int i = 0; i < 3; i++ ) {
				s.bbox[i] = src.ParseFloat();
			}
			src.ExpectTokenString( ")" );
			src.ExpectTokenString( "-" );
			src.ExpectTokenString( "(" );
			for ( int i = 0; i < 3; i++ ) {
				s.bbox[3 + i] = src.ParseFloat();
			}
			src.ExpectTokenString( ")" );
		} else if ( token == "gravity" ) {
			src.ExpectTokenString( "(" );
			for ( int i = 0; i < 3; i++ ) {
				s.gravity[i] = src.ParseFloat();
			}
			src.ExpectTokenString( ")" );
			for ( int i = 0; i < 3; i++ ) {
				s.gravityDir[i] = s.gravity[i];
			}
			float len = (float)(double)sqrtl( ( (long double)s.gravity[0] * s.gravity[0] + (long double)s.gravity[1] * s.gravity[1] ) + (long double)s.gravity[2] * s.gravity[2] );
			if ( len >= 1.1920929e-07f ) {
				float inv = 1.0f / len;
				s.gravityDir[0] = inv * s.gravityDir[0];
				s.gravityDir[1] = s.gravityDir[1] * inv;
				s.gravityDir[2] = inv * s.gravityDir[2];
			} else {
				len = 0.0f;
			}
			s.gravityValue = len;
			for ( int i = 0; i < 3; i++ ) {
				s.invGravityDir[i] = -s.gravityDir[i];
			}
		} else {
			bool found = false;
			for ( int i = 0; i < 4 && !found; i++ ) {
				if ( token == primNames[i] ) {
					s.primitiveMode[i] = src.ParseInt();
					found = true;
				}
			}
			for ( int i = 0; i < 12 && !found; i++ ) {
				if ( token == floatNames[i] ) {
					s.f[i] = src.ParseFloat();
					found = true;
				}
			}
			for ( int i = 0; i < 4 && !found; i++ ) {
				if ( token == intNames[i] ) {
					s.tt[i] = src.ParseInt();
					found = true;
				}
			}
			if ( !found ) {
				return false;
			}
		}
	}
	return true;
}

static bool JA_AASReadPolytopes( const char *path, idList<jaAASSurface *> &list ) {
	idFile *f = fileSystem->OpenFileRead( path );
	if ( !f ) {
		JA_Warning( "Couldn't load file: '%s'", path );
		return false;
	}
	int num;
	f->ReadInt( num );
	bool ok = true;
	for ( int i = 0; ok && i < num; i++ ) {
		jaAASSurface *s = new jaAASSurface();
		ok = s->Read( f );
		list.Append( s );
	}
	fileSystem->CloseFile( f );
	return ok;
}

long double JA_AASPlaneDistX( const float *v, const double *p ) {
	return ( ( (long double)v[1] * p[1] + (long double)v[0] * p[0] ) + (long double)v[2] * p[2] ) + p[3];
}

bool JA_AASTriNormalX( const float *v0, const float *v1, const float *v2, double stored[3], long double n[3], const float **pivot ) {
	const float *l[3] = { v2, v1, v0 };
	float d[3];
	for ( int i = 0; i < 3; i++ ) {
		d[i] = v0[i] - v1[i];
	}
	float len01 = (float)( ( (long double)d[0] * d[0] + (long double)d[1] * d[1] ) + (long double)d[2] * d[2] );
	for ( int i = 0; i < 3; i++ ) {
		d[i] = v2[i] - v0[i];
	}
	float len20 = (float)( ( (long double)d[0] * d[0] + (long double)d[1] * d[1] ) + (long double)d[2] * d[2] );
	for ( int i = 0; i < 3; i++ ) {
		d[i] = v1[i] - v2[i];
	}
	float len12 = (float)( ( (long double)d[0] * d[0] + (long double)d[1] * d[1] ) + (long double)d[2] * d[2] );
	int k;
	if ( len01 <= len20 ) {
		k = ( len20 <= len12 ) ? 2 : 1;
	} else {
		k = ( len01 <= len12 ) ? 2 : 0;
	}
	const float *p = l[k];
	const float *pa = l[( k + 1 ) % 3];
	const float *pb = l[( k + 2 ) % 3];
	long double a[3], b[3];
	for ( int i = 0; i < 3; i++ ) {
		a[i] = (long double)pa[i] - p[i];
		b[i] = (long double)pb[i] - p[i];
	}
	long double n0 = b[2] * a[1] - b[1] * a[2];
	long double n1 = a[2] * b[0] - b[2] * a[0];
	long double n2 = a[0] * b[1] - a[1] * b[0];
	stored[0] = (double)n0;
	stored[1] = (double)n1;
	stored[2] = (double)n2;
	long double len = (double)sqrtl( ( n0 * n0 + n1 * n1 ) + n2 * n2 );
	*pivot = p;
	if ( len >= (long double)1.1920929e-07f ) {
		long double inv = 1.0L / len;
		n[0] = stored[0] * inv;
		n[1] = stored[1] * inv;
		n[2] = stored[2] * inv;
		return true;
	}
	n[0] = stored[0];
	n[1] = stored[1];
	n[2] = stored[2];
	return false;
}

static const float *JA_AASTriVert( const jaAASSurface &s, int t, int k ) {
	return s.verts[s.indexes[t + k]].xyz;
}

static void JA_AASMarkWalkable( jaAASSurface &s, const float up[3], float minFloorCos, int flag ) {
	for ( int i = 0; i < s.triInfo.Num(); i++ ) {
		int t = i * 3;
		double stored[3];
		long double n[3];
		const float *p;
		JA_AASTriNormalX( JA_AASTriVert( s, t, 0 ), JA_AASTriVert( s, t, 1 ), JA_AASTriVert( s, t, 2 ), stored, n, &p );
		long double dot = ( n[1] * up[1] + (long double)up[0] * n[0] ) + (long double)up[2] * n[2];
		if ( (long double)minFloorCos < dot ) {
			s.triInfo[i].flags |= flag;
		}
	}
}

static int JA_AASOppositeVertexAfter( const jaAASSurface &s, int e, int side ) {
	int ae = s.AbsEdge( e );
	int t = s.edges[ae].tris[side];
	int mask = t >> 31;
	t &= ~mask;
	int ei0 = s.edgeIndexes[t];
	int ei1 = s.edgeIndexes[t + 1];
	int sel = ( ( abs( ei1 ) == ae ) ? 2 : 0 ) | ( ( abs( ei0 ) == ae ) ? 1 : 0 );
	int ne = s.edgeIndexes[t + sel];
	return s.EdgeEnd( ne ) | mask;
}

static bool JA_AASEdgeIsConcave( const jaAASSurface &s, int e ) {
	int t = ( e >= 0 ) ? s.edges[e].tris[0] : s.edges[-e].tris[1];
	double stored[3];
	long double n[3];
	const float *p;
	JA_AASTriNormalX( JA_AASTriVert( s, t, 0 ), JA_AASTriVert( s, t, 1 ), JA_AASTriVert( s, t, 2 ), stored, n, &p );
	long double d = -( ( (long double)p[1] * n[1] + (long double)p[0] * n[0] ) + (long double)p[2] * n[2] );
	int v = JA_AASOppositeVertexAfter( s, e, e >= 0 ? 1 : 0 );
	const float *q = s.verts[v].xyz;
	long double dist = ( ( (long double)q[1] * n[1] + (long double)q[0] * n[0] ) + (long double)q[2] * n[2] ) + d;
	return dist > 0.0L;
}

static bool JA_AASBoundsLineIntersection( const float b[6], const float *start, const float *end ) {
	float center[3], extents[3], lineDir[3], dir[3], ld[3];
	for ( int i = 0; i < 3; i++ ) {
		center[i] = ( b[i] + b[i + 3] ) * 0.5f;
		extents[i] = b[i + 3] - center[i];
		lineDir[i] = ( end[i] - start[i] ) * 0.5f;
		dir[i] = ( lineDir[i] + start[i] ) - center[i];
		ld[i] = idMath::Fabs( lineDir[i] );
	}
	for ( int i = 0; i < 3; i++ ) {
		if ( extents[i] + ld[i] < idMath::Fabs( dir[i] ) ) {
			return false;
		}
	}
	float c = idMath::Fabs( dir[2] * lineDir[1] - dir[1] * lineDir[2] );
	if ( ld[2] * extents[1] + ld[1] * extents[2] < c ) {
		return false;
	}
	c = idMath::Fabs( dir[0] * lineDir[2] - dir[2] * lineDir[0] );
	if ( !( c <= ld[0] * extents[2] + extents[0] * ld[2] ) ) {
		return false;
	}
	c = idMath::Fabs( dir[1] * lineDir[0] - lineDir[1] * dir[0] );
	if ( !( c <= extents[0] * ld[1] + extents[1] * ld[0] ) ) {
		return false;
	}
	return true;
}

static void JA_AASCollectPlaneEdges( jaAASSurface &s, int e, const double plane[4], float front, float back, const float bounds[6], int stopFlag, idList<int> &list ) {
	int sign = e >> 31;
	int ae = s.AbsEdge( e );
	list.Append( ae );
	s.edges[ae].flags |= 0x1000;
	const jaAASSurfEdge &edge = s.edges[ae];
	int t = sign ? edge.tris[1] : edge.tris[0];
	if ( ( stopFlag & edge.flags ) != 0 || t == -1 ) {
		return;
	}
	int v = 0;
	for ( int k = 0; k < 3; k++ ) {
		v = s.indexes[t + k];
		if ( v != edge.verts[0] && v != edge.verts[1] ) {
			break;
		}
	}
	long double d = JA_AASPlaneDistX( s.verts[v].xyz, plane );
	if ( !( d <= front ) || !( -back <= d ) ) {
		return;
	}
	for ( int k = 0; k < 3; k++ ) {
		int ne = s.edgeIndexes[t + k];
		int ane = s.AbsEdge( ne );
		const jaAASSurfEdge &other = s.edges[ane];
		if ( ( other.flags & 0x1000 ) == 0 && JA_AASBoundsLineIntersection( bounds, s.verts[other.verts[0]].xyz, s.verts[other.verts[1]].xyz ) ) {
			JA_AASCollectPlaneEdges( s, -ne, plane, front, back, bounds, stopFlag, list );
		}
	}
}

static int JA_AASSplitEdgeByPlane( jaAASSurface &s, int e, const double plane[4], float epsilon ) {
	const jaAASSurfEdge &edge = s.edges[s.AbsEdge( e )];
	long double d0 = JA_AASPlaneDistX( s.verts[edge.verts[0]].xyz, plane );
	double sd0 = (double)d0;
	long double d1 = JA_AASPlaneDistX( s.verts[edge.verts[1]].xyz, plane );
	int s0 = ( d0 > epsilon ) ? 0 : ( ( -epsilon <= d0 ) ? 2 : 1 );
	int s1 = ( d1 > epsilon ) ? 0 : ( ( -epsilon <= d1 ) ? 2 : 1 );
	if ( s1 == s0 || ( ( s1 | s0 ) & 2 ) != 0 ) {
		if ( s0 == 1 && s1 == 1 ) {
			return 0;
		}
		return e;
	}
	float point[3];
	int out[3];
	s.EdgeSplitPoint( e, sd0, (double)d1, point );
	s.SplitEdge( e, point, out );
	if ( d0 < 0.0L ) {
		return out[2];
	}
	return e;
}

static void JA_AASPlaneThrough( double out[4], long double n0, long double n1, long double n2, const float *p ) {
	out[0] = (double)n0;
	out[1] = (double)n1;
	out[2] = (double)n2;
	out[3] = (double)-( ( (long double)p[1] * n1 + (long double)p[0] * n0 ) + (long double)p[2] * n2 );
}

static void JA_AASNormalizeX( long double n[3], double stored[3] ) {
	stored[0] = (double)n[0];
	stored[1] = (double)n[1];
	stored[2] = (double)n[2];
	long double len = (double)sqrtl( ( n[0] * n[0] + n[1] * n[1] ) + n[2] * n[2] );
	if ( len >= (long double)1.1920929e-07f ) {
		long double inv = 1.0L / len;
		for ( int i = 0; i < 3; i++ ) {
			n[i] = stored[i] * inv;
			stored[i] = (double)n[i];
		}
	} else {
		for ( int i = 0; i < 3; i++ ) {
			n[i] = stored[i];
		}
	}
}

static bool JA_AASStepCross( long double d0, long double d1, long double ne, float eps, bool symmetric ) {
	if ( ne <= d0 && d1 <= eps ) {
		return true;
	}
	if ( symmetric ) {
		return d0 <= eps && ne <= d1;
	}
	return d0 <= eps && eps <= d1;
}

static bool JA_AASStepPoint( const float *ref, const float *p, const float *q, long double d0, long double d1, const float up[3], float eps, bool keepRef,
		int index, float &minH, float &maxH, int &minI, int &maxI, float minP[3], float maxP[3] ) {
	long double t0;
	if ( keepRef ) {
		t0 = d0 / ( d0 - d1 );
	} else if ( index == 0 ) {
		t0 = d0 / ( d0 - (double)d1 );
	} else {
		t0 = (double)d0 / ( (double)d0 - d1 );
	}
	float t = (float)t0;
	float x[3];
	float h3[3];
	for ( int i = 0; i < 3; i++ ) {
		float dq = q[i] - p[i];
		float m = t * dq;
		x[i] = m + p[i];
		if ( keepRef ) {
			h3[i] = x[i] - ref[i];
		} else {
			h3[i] = ref[i] - x[i];
		}
	}
	float h = (float)( ( (long double)h3[1] * up[1] + (long double)h3[0] * up[0] ) + (long double)h3[2] * up[2] );
	if ( h < -eps ) {
		return false;
	}
	const float *pt = keepRef ? ref : x;
	if ( h < minH ) {
		minI = index;
		memcpy( minP, pt, sizeof( float ) * 3 );
		minH = h;
	}
	if ( maxH < h || ( maxH <= h && minI == maxI ) ) {
		maxI = index;
		memcpy( maxP, pt, sizeof( float ) * 3 );
		maxH = h;
	}
	return true;
}

static void JA_AASFindSteps( jaAASSurface &s, int e, const float up[3], float maxStep, float eps, int walkFlag, int silFlag, int wallFlag, int ledgeFlag, int stepFlag, int stepWallFlag ) {
	float stepEps = maxStep + eps;
	while ( 1 ) {
		idList<int> list;
		e = abs( e );
		if ( ( s.triInfo[s.edges[e].tris[0] / 3].flags & walkFlag ) == 0 ) {
			e = -e;
		}
		float a[3], b[3];
		memcpy( a, s.verts[s.EdgeStart( e )].xyz, sizeof( a ) );
		memcpy( b, s.verts[s.EdgeEnd( e )].xyz, sizeof( b ) );
		float dab[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
		long double n1[3];
		n1[0] = (long double)dab[1] * up[2] - (long double)dab[2] * up[1];
		n1[1] = (long double)up[0] * dab[2] - (long double)dab[0] * up[2];
		n1[2] = (long double)up[1] * dab[0] - (long double)up[0] * dab[1];
		double planeA[4];
		JA_AASNormalizeX( n1, planeA );
		planeA[3] = (double)-( ( (long double)a[1] * n1[1] + (long double)a[0] * n1[0] ) + (long double)a[2] * n1[2] );
		long double n2[3];
		n2[0] = n1[1] * up[2] - n1[2] * up[1];
		n2[1] = n1[2] * up[0] - (long double)up[2] * n1[0];
		n2[2] = (long double)up[1] * n1[0] - n1[1] * up[0];
		double planeB[4];
		JA_AASNormalizeX( n2, planeB );
		planeB[3] = (double)-( ( (long double)a[1] * n2[1] + (long double)a[0] * n2[0] ) + (long double)a[2] * n2[2] );
		double planeC[4];
		JA_AASPlaneThrough( planeC, -n2[0], -n2[1], -n2[2], b );
		float bounds[6];
		for ( int i = 0; i < 3; i++ ) {
			bounds[i] = ( a[i] <= b[i] ) ? a[i] : b[i];
			bounds[i + 3] = ( b[i] <= a[i] ) ? a[i] : b[i];
		}
		for ( int i = 0; i < 3; i++ ) {
			bounds[i] = bounds[i] - stepEps;
			bounds[i + 3] = bounds[i + 3] + stepEps;
		}
		JA_AASCollectPlaneEdges( s, -e, planeA, 0.5f, 0.5f, bounds, wallFlag, list );
		for ( int i = 0; i < list.Num(); i++ ) {
			s.edges[list[i]].flags &= ~0x1000;
		}
		int found = -1;
		double stepB[4], stepC[4], stepB2[4], stepC2[4];
		for ( int li = 0; li < list.Num() && found == -1; li++ ) {
			int we = list[li];
			const jaAASSurfEdge &wedge = s.edges[we];
			if ( ( wedge.flags & wallFlag ) == 0 ) {
				continue;
			}
			if ( ( s.triInfo[wedge.tris[0] / 3].flags & walkFlag ) != 0 ) {
				we = -we;
			}
			float p[3], q[3];
			memcpy( p, s.verts[s.EdgeStart( we )].xyz, sizeof( p ) );
			memcpy( q, s.verts[s.EdgeEnd( we )].xyz, sizeof( q ) );
			float minH = 1e30f;
			float maxH = -1e30f;
			int minI = -1;
			int maxI = -1;
			float minP[3], maxP[3];
			long double bp = JA_AASPlaneDistX( p, planeB );
			long double bq = JA_AASPlaneDistX( q, planeB );
			long double cp = JA_AASPlaneDistX( p, planeC );
			long double cq = JA_AASPlaneDistX( q, planeC );
			if ( !( ( eps < bp || eps < bq ) && ( eps < cp || eps < cq ) ) ) {
				continue;
			}
			long double ne = -eps;
			if ( !JA_AASStepCross( bp, bq, ne, eps, false ) ) {
			} else if ( !JA_AASStepPoint( a, p, q, bp, bq, up, eps, false, 0, minH, maxH, minI, maxI, minP, maxP ) ) {
				continue;
			}
			if ( !JA_AASStepCross( cp, cq, ne, eps, true ) ) {
			} else if ( !JA_AASStepPoint( b, p, q, cp, cq, up, eps, false, 1, minH, maxH, minI, maxI, minP, maxP ) ) {
				continue;
			}
			double planeB2[4], planeC2[4];
			memcpy( planeB2, planeB, sizeof( planeB2 ) );
			memcpy( planeC2, planeC, sizeof( planeC2 ) );
			planeB2[3] = (double)-( ( (long double)p[1] * planeB[1] + (long double)p[0] * planeB[0] ) + (long double)p[2] * planeB[2] );
			planeC2[3] = (double)-( ( (long double)q[1] * planeC[1] + (long double)q[0] * planeC[0] ) + (long double)q[2] * planeC[2] );
			if ( !( JA_AASPlaneDistX( q, planeB2 ) > 0.0L ) || !( JA_AASPlaneDistX( p, planeC2 ) > 0.0L ) ) {
				continue;
			}
			long double ab2 = JA_AASPlaneDistX( a, planeB2 );
			long double bb2 = JA_AASPlaneDistX( b, planeB2 );
			long double ac2 = JA_AASPlaneDistX( a, planeC2 );
			long double bc2 = JA_AASPlaneDistX( b, planeC2 );
			if ( !( ( eps < ab2 || eps < bb2 ) && ( eps < ac2 || eps < bc2 ) ) ) {
				continue;
			}
			if ( JA_AASStepCross( ab2, bb2, ne, eps, true ) && !JA_AASStepPoint( p, a, b, ab2, bb2, up, eps, true, 0, minH, maxH, minI, maxI, minP, maxP ) ) {
				continue;
			}
			if ( JA_AASStepCross( ac2, bc2, ne, eps, true ) && !JA_AASStepPoint( q, a, b, ac2, bc2, up, eps, true, 1, minH, maxH, minI, maxI, minP, maxP ) ) {
				continue;
			}
			if ( !( minH <= maxStep ) || !( minH <= maxStep - eps || maxH <= stepEps ) ) {
				continue;
			}
			memcpy( stepB, planeB, sizeof( stepB ) );
			memcpy( stepC, planeC, sizeof( stepC ) );
			memcpy( stepB2, planeB2, sizeof( stepB2 ) );
			memcpy( stepC2, planeC2, sizeof( stepC2 ) );
			if ( stepEps < maxH ) {
				float t = ( minH - maxStep ) / ( ( minH - maxStep ) - ( maxH - maxStep ) );
				float x[3];
				x[0] = t * ( maxP[0] - minP[0] ) + minP[0];
				x[1] = minP[1] + ( maxP[1] - minP[1] ) * t;
				x[2] = minP[2] + t * ( maxP[2] - minP[2] );
				double *pw = ( maxI == 0 ) ? stepB : stepC;
				double *pl = ( maxI == 0 ) ? stepB2 : stepC2;
				pw[3] = (double)-( ( (long double)x[1] * pw[1] + (long double)x[0] * pw[0] ) + (long double)x[2] * pw[2] );
				pl[3] = (double)-( ( (long double)x[1] * pl[1] + (long double)x[0] * pl[0] ) + (long double)x[2] * pl[2] );
			}
			found = li;
		}
		if ( found == -1 ) {
			return;
		}
		int wallEdge = list[found];
		int le = JA_AASSplitEdgeByPlane( s, e, stepB2, eps );
		le = JA_AASSplitEdgeByPlane( s, le, stepC2, eps );
		int we = JA_AASSplitEdgeByPlane( s, wallEdge, stepB, eps );
		we = JA_AASSplitEdgeByPlane( s, we, stepC, eps );
		jaAASSurfEdge &ledge = s.edges[abs( le )];
		jaAASSurfEdge &wedge = s.edges[abs( we )];
		ledge.flags &= ~( silFlag | ledgeFlag );
		wedge.flags &= ~( silFlag | wallFlag );
		ledge.flags |= stepFlag;
		wedge.flags |= stepWallFlag;
	}
}

static void JA_AASClassifyEdges( jaAASSurface &s, const float up[3], float maxStep, float eps, int walkFlag, int ignoreFlag, int silFlag, int wallFlag, int ledgeFlag, int stepFlag, int stepWallFlag, int ladderTriFlag, int ladderEdgeFlag ) {
	for ( int e = 1; e < s.edges.Num(); e++ ) {
		jaAASSurfEdge &edge = s.edges[e];
		if ( ( edge.flags & 1 ) == 0 || edge.tris[0] == -1 || edge.tris[1] == -1 ) {
			continue;
		}
		if ( s.hasTriInfo ) {
			bool i0 = ( s.triInfo[edge.tris[0] / 3].flags & ignoreFlag ) != 0;
			bool i1 = ( s.triInfo[edge.tris[1] / 3].flags & ignoreFlag ) != 0;
			if ( i0 && i1 ) {
				continue;
			}
			if ( i0 != i1 ) {
				edge.flags |= silFlag;
			}
		}
		bool w0 = ( s.triInfo[edge.tris[0] / 3].flags & walkFlag ) != 0;
		bool w1 = ( s.triInfo[edge.tris[1] / 3].flags & walkFlag ) != 0;
		if ( w0 != w1 ) {
			edge.flags |= silFlag;
			int f = edge.flags;
			bool concave = JA_AASEdgeIsConcave( s, w0 ? e : -e );
			s.edges[e].flags = f | ( concave ? wallFlag : ledgeFlag );
		}
	}
	for ( int e = 1; e < s.edges.Num(); e++ ) {
		const jaAASSurfEdge &edge = s.edges[e];
		if ( ( edge.flags & ledgeFlag ) == 0 ) {
			continue;
		}
		if ( s.hasTriInfo ) {
			bool i0 = ( s.triInfo[edge.tris[0] / 3].flags & ignoreFlag ) != 0;
			bool i1 = ( s.triInfo[edge.tris[1] / 3].flags & ignoreFlag ) != 0;
			if ( i0 != i1 ) {
				continue;
			}
		}
		JA_AASFindSteps( s, e, up, maxStep, eps, walkFlag, silFlag, wallFlag, ledgeFlag, stepFlag, stepWallFlag );
	}
	if ( s.hasTriInfo ) {
		for ( int e = 1; e < s.edges.Num(); e++ ) {
			jaAASSurfEdge &edge = s.edges[e];
			if ( ( s.triInfo[edge.tris[0] / 3].flags & ladderTriFlag ) != 0 || ( s.triInfo[edge.tris[1] / 3].flags & ladderTriFlag ) != 0 ) {
				edge.flags |= ladderEdgeFlag;
			}
		}
	}
}

static void JA_AASMarkFlagChangeEdges( jaAASSurface &s, int triFlag, int diffFlag, int edgeFlag ) {
	for ( int e = 1; e < s.edges.Num(); e++ ) {
		jaAASSurfEdge &edge = s.edges[e];
		if ( ( edge.flags & 1 ) == 0 || edge.numTris != 2 ) {
			continue;
		}
		int f0 = s.triInfo[edge.tris[0] / 3].flags;
		int f1 = s.triInfo[edge.tris[1] / 3].flags;
		if ( ( ( f0 & triFlag ) != 0 || ( f1 & triFlag ) != 0 ) && ( diffFlag & ( f1 ^ f0 ) ) != 0 ) {
			edge.flags |= edgeFlag;
		}
	}
}

static int JA_AASTriSide( const jaAASSurface &s, int t, const double plane[4], float eps, long double d[3] ) {
	int side[3];
	for ( int k = 0; k < 3; k++ ) {
		d[k] = JA_AASPlaneDistX( JA_AASTriVert( s, t, k ), plane );
		side[k] = ( d[k] > eps ) ? 0 : ( ( -eps <= d[k] ) ? 2 : 1 );
	}
	if ( ( side[0] & side[1] & side[2] & 2 ) != 0 ) {
		return 2;
	}
	if ( side[0] != 1 && side[1] != 1 && side[2] != 1 ) {
		return 0;
	}
	if ( side[0] == 0 || side[1] == 0 || side[2] == 0 ) {
		return 3;
	}
	return 1;
}

static void JA_AASSplitTriByPlane( jaAASSurface &s, int t, const double plane[4], float eps ) {
	double d[3];
	int side[3];
	for ( int k = 0; k < 3; k++ ) {
		long double x = JA_AASPlaneDistX( JA_AASTriVert( s, t, k ), plane );
		d[k] = (double)x;
		side[k] = ( x > eps ) ? 0 : ( ( -eps <= x ) ? 2 : 1 );
	}
	int c01 = ( side[1] == side[0] || ( ( side[1] | side[0] ) & 2 ) != 0 ) ? 0 : 1;
	int c12 = ( side[2] == side[1] || ( ( side[2] | side[1] ) & 2 ) != 0 ) ? 0 : 1;
	int c20 = ( side[2] == side[0] || ( ( side[2] | side[0] ) & 2 ) != 0 ) ? 0 : 1;
	int code = ( c20 * 2 | c12 ) * 2 | c01;
	int e[3] = { s.edgeIndexes[t], s.edgeIndexes[t + 1], s.edgeIndexes[t + 2] };
	float point[3];
	int out[3];
	for ( int k = 0; k < 3; k++ ) {
		if ( ( code & ( 1 << k ) ) == 0 ) {
			continue;
		}
		int n = ( k + 1 ) % 3;
		s.EdgeSplitPoint( e[k], e[k] < 0 ? d[n] : d[k], e[k] < 0 ? d[k] : d[n], point );
		s.SplitEdge( e[k], point, out );
	}
}

static bool JA_AASMarkPolytope( jaAASSurface &s, const jaAASSurface &poly, int triFlag, float eps ) {
	bool any = false;
	for ( int t = 0; t < s.indexes.Num(); t += 3 ) {
		long double d[3];
		int side = 1;
		bool inside = true;
		for ( int p = 0; p < poly.planes.Num(); p++ ) {
			side = JA_AASTriSide( s, t, poly.planes[p].p, eps, d );
			if ( side == 0 ) {
				inside = false;
				break;
			}
		}
		if ( !inside || side == 0 ) {
			continue;
		}
		for ( int p = 0; p < poly.planes.Num() && inside; p++ ) {
			JA_AASSplitTriByPlane( s, t, poly.planes[p].p, eps );
			if ( JA_AASTriSide( s, t, poly.planes[p].p, eps, d ) == 0 ) {
				inside = false;
			}
		}
		if ( !inside ) {
			continue;
		}
		s.triInfo[t / 3].flags |= triFlag;
		any = true;
	}
	return any;
}

static void JA_AASMarkPolytopes( jaAASSurface &s, const idList<jaAASSurface *> &polys, int walkFlag, int triFlag, int edgeFlag ) {
	for ( int i = 0; i < polys.Num(); i++ ) {
		JA_AASMarkPolytope( s, *polys[i], triFlag, 0.1f );
	}
	JA_AASMarkFlagChangeEdges( s, walkFlag, triFlag, edgeFlag );
	for ( int i = 0; i < s.triInfo.Num(); i++ ) {
		if ( ( s.triInfo[i].flags & walkFlag ) == 0 ) {
			s.triInfo[i].flags &= ~triFlag;
		}
	}
}

static int JA_AASCountTris( const jaAASSurface &s, int flag ) {
	int n = 0;
	for ( int i = 0; i < s.triInfo.Num(); i++ ) {
		if ( s.triInfo[i].flags & flag ) {
			n++;
		}
	}
	return n;
}

static int JA_AASCountEdges( const jaAASSurface &s, int flag ) {
	int n = 0;
	for ( int i = 0; i < s.edges.Num(); i++ ) {
		if ( ( s.edges[i].flags & 1 ) && ( s.edges[i].flags & flag ) ) {
			n++;
		}
	}
	return n;
}

static void JA_AASAnalyzeSurface( jaAASSurface &s, const jaAASSettings &settings, const char *dir ) {
	JA_AASLog( "[Analyzing Surface]\n" );
	idList<jaAASSurface *> portals;
	idList<jaAASSurface *> obstacles;
	JA_AASReadPolytopes( va( "%s/aas_clusterportal.bspsurf", dir ), portals );
	JA_AASReadPolytopes( va( "%s/aas_obstacle.bspsurf", dir ), obstacles );
	JA_AASLog( "%6d cluster portal polytopes\n", portals.Num() );
	JA_AASLog( "%6d obstacle polytopes\n", obstacles.Num() );
	s.ClearEdgeFlags( 0x33c );
	JA_AASMarkWalkable( s, settings.invGravityDir, settings.f[AASSET_MINFLOORCOS], 0x10 );
	JA_AASClassifyEdges( s, settings.invGravityDir, settings.f[AASSET_MAXSTEPHEIGHT], 0.1f, 0x10, 0x20, 8, 0x10, 0x20, 0x100, 0x200, 0x200, 0x400 );
	JA_AASMarkFlagChangeEdges( s, 0x10, 0x100, 8 );
	JA_AASMarkPolytopes( s, portals, 0x10, 0x40, 8 );
	JA_AASMarkPolytopes( s, obstacles, 0x10, 0x80, 8 );
	portals.DeleteContents( true );
	obstacles.DeleteContents( true );
	JA_AASLog( "%6d triangles\n", s.indexes.Num() / 3 );
	JA_AASLog( "%6d walkable triangles\n", JA_AASCountTris( s, 0x10 ) );
	JA_AASLog( "%6d cluster portal triangles\n", JA_AASCountTris( s, 0x40 ) );
	JA_AASLog( "%6d obstacle triangles\n", JA_AASCountTris( s, 0x80 ) );
	JA_AASLog( "%6d silhouette edges\n", JA_AASCountEdges( s, 8 ) );
	JA_AASLog( "%6d wall edges\n", JA_AASCountEdges( s, 0x10 ) );
	JA_AASLog( "%6d ledge edges\n", JA_AASCountEdges( s, 0x20 ) );
	JA_AASLog( "%6d step edges\n", JA_AASCountEdges( s, 0x100 ) );
	JA_AASLog( "%6d ladder edges\n", JA_AASCountEdges( s, 0x400 ) );
}

void JA_AASDebugWrite( const char *name, const jaAASSurface *const *surfs, int num ) {
	const char *dir = getenv( "JA_AASDEBUG" );
	if ( dir == NULL ) {
		return;
	}
	idFile *f = fileSystem->OpenExplicitFileWrite( va( "%s/%s.cellsurf", dir, name ) );
	if ( f == NULL ) {
		return;
	}
	f->WriteInt( 0x46525553 );
	f->WriteInt( 1 );
	f->WriteInt( 0 );
	f->WriteInt( num );
	for ( int i = 0; i < num; i++ ) {
		surfs[i]->Write( f );
	}
	fileSystem->CloseFile( f );
}

static void JA_AASCollectAreaSurfaces( jaAASBSPNode *node, idList<jaAASSurface *> &list ) {
	while ( 1 ) {
		if ( node->surface != NULL ) {
			int n = node->areaNum + 1;
			if ( list.NumAllocated() < n ) {
				int old = list.NumAllocated();
				list.SetNum( old, false );
				list.Resize( n );
				for ( int i = old; i < n; i++ ) {
					list.Ptr()[i] = NULL;
				}
			}
			list.SetNum( n, false );
			list[node->areaNum] = node->surface;
		}
		jaAASBSPNode *c0 = node->children[0];
		if ( c0 != NULL && c0->parent == node ) {
			JA_AASCollectAreaSurfaces( c0, list );
		}
		jaAASBSPNode *c1 = node->children[1];
		if ( c1 == NULL || c1->parent != node ) {
			return;
		}
		node = c1;
	}
}

static idStr JA_AASMapName( const char *dir ) {
	idStr mapName = dir;
	if ( mapName.Icmpn( "generated/aas2/", 15 ) == 0 ) {
		mapName = mapName.c_str() + 15;
	}
	mapName.StripFilename();
	return mapName;
}

static bool JA_AASAreas( const char *dir, bool debugModels ) {
	JA_AASLog( "compiling AAS for '%s'\n", JA_AASMapName( dir ).c_str() );
	int start = Sys_Milliseconds();
	jaAASSettings settings;
	if ( !JA_AASReadSettings( va( "%s/aas_settings.txt", dir ), settings ) ) {
		JA_Warning( "ja: couldn't read %s/aas_settings.txt", dir );
		return false;
	}
	JA_AASResetSurfacePool();
	jaAASSurface *cspace = new jaAASSurface();
	idFile *f = fileSystem->OpenFileRead( va( "%s/aas_cspace.bspsurf", dir ) );
	if ( !f ) {
		JA_Warning( "ja: couldn't read %s/aas_cspace.bspsurf", dir );
		delete cspace;
		return false;
	}
	bool ok = cspace->Read( f );
	fileSystem->CloseFile( f );
	if ( !ok ) {
		delete cspace;
		return false;
	}
	JA_AASAnalyzeSurface( *cspace, settings, dir );
	if ( debugModels ) {
		JA_AASDebugTris( dir, *cspace );
	}
	JA_AASDebugWrite( "analyzed", &cspace, 1 );
	jaAASEdgeBSP bsp;
	float thickness = (float)( (long double)( settings.bbox[5] - settings.bbox[2] ) * 0.1 );
	float width = settings.bbox[3] - settings.bbox[0];
	float cornerArea = (float)( (long double)width * width * 0.25 );
	bsp.Build( cspace, settings.invGravityDir, 0x10, 0x20, 8, thickness, cornerArea, settings.f[AASSET_MINHIGHCEILING] );
	JA_AASDebugWriteBSP( "built", bsp );
	bsp.StitchEdges( 0.1f );
	JA_AASDebugWriteBSP( "stitched", bsp );
	bsp.MergeColinearEdges( settings.invGravityDir, 0.001f, 0.01f );
	JA_AASDebugWriteBSP( "merged1", bsp );
	bsp.CleanFloors();
	JA_AASDebugWriteBSP( "cleaned", bsp );
	bsp.MergeFloors( 0.1f );
	JA_AASDebugWriteBSP( "pairs", bsp );
	bsp.MergeColinearEdges( settings.invGravityDir, 0.001f, 0.01f );
	bsp.CompactVertices();
	bsp.AssignFloorColors( 0xff, 0x19 );
	JA_AASDebugWriteBSP( "final", bsp );
	jaAASStore store;
	store.Store( bsp, settings.invGravityDir );
	JA_AASDebugWriteStore( "stored", store );
	idList<jaAASSurface *> areaSurfaces;
	JA_AASCollectAreaSurfaces( bsp.root, areaSurfaces );
	idStr areasPath = va( "%s/aas_cspace_areas.bspsurf", dir );
	f = fileSystem->OpenFileWrite( areasPath );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", areasPath.c_str() );
		return false;
	}
	f->WriteInt( areaSurfaces.Num() );
	for ( int i = 1; i < areaSurfaces.Num(); i++ ) {
		areaSurfaces[i]->Write( f );
	}
	fileSystem->CloseFile( f );
	if ( debugModels ) {
		JA_AASDebugBSP( dir, bsp );
	}
	store.settings = settings;
	jaAASSurface *traceSurf = new jaAASSurface();
	f = fileSystem->OpenFileRead( va( "%s/aas_cspace.bspsurf", dir ) );
	if ( !f ) {
		delete traceSurf;
		return false;
	}
	ok = traceSurf->Read( f );
	fileSystem->CloseFile( f );
	if ( !ok ) {
		delete traceSurf;
		return false;
	}
	JA_AASReachability( store, *traceSurf, va( "%s/aas_reach.txt", dir ) );
	delete traceSurf;
	int leakArea = 0;
	idList<idVec3> leakPath;
	JA_AASClusters( store, leakArea, leakPath );
	JA_AASObstaclePVS( store );
	idStr mapName = JA_AASMapName( dir );
	mapName += ".";
	mapName += settings.fileExtension;
	if ( !JA_AASWriteFile( store, mapName ) ) {
		return false;
	}
	JA_AASFileStats( store );
	JA_AASLog( "compiled '%s' in %1.1f seconds\n", mapName.c_str(), JA_AASSeconds( start ) );
	if ( debugModels ) {
		JA_AASDebugClusters( dir, store, leakArea, leakPath );
	}
	JA_AASLogWrite( dir, "aas" );
	JA_AASLogClear();
	return true;
}

void JA_AASAreas_f( const idCmdArgs &args ) {
	jaOptions opts;
	opts.Parse( args );
	if ( opts.positional.Num() != 1 ) {
		common->Printf( "usage: jaAASAreas [-debugModels] generated/aas2/maps/NAME/aas_TYPE\n" );
		return;
	}
	JA_ResetWarnings();
	JA_Printf( "--- jaAASAreas ---\n" );
	int start = Sys_Milliseconds();
	idStr dir = opts.positional[0];
	dir.BackSlashesToSlashes();
	dir.StripTrailing( '/' );
	if ( !JA_AASAreas( dir, opts.Has( "debugModels" ) ) ) {
		JA_Printf( "--- jaAASAreas FAILED ---\n" );
		return;
	}
	JA_Printf( "--- jaAASAreas done in %d ms ---\n", Sys_Milliseconds() - start );
}
