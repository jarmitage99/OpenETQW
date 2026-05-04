#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aassurf.h"
#include "tools/ja/ja_aasareas.h"
#include "tools/ja/ja_aaslog.h"
#include <math.h>

enum {
	AASTRAVEL_WALK = 0x20,
	AASTRAVEL_WALKOFFLEDGE = 0x40,
	AASTRAVEL_WALKOFFBARRIER = 0x80,
	AASTRAVEL_BARRIERJUMP = 0x100,
	AASTRAVEL_JUMP = 0x200,
	AASTRAVEL_LADDER = 0x400,
	AASTRAVEL_TELEPORT = 0x2000,
	AASAREA_VISITED = 0x8000
};

class jaAASTracer {
public:
	void			Init( const jaAASSurface *s, int n, float epsilon );
	int				First( const float start[3], const float dir[3], const float ray[6], int state[6] ) const;
	int				Next( const float start[3], const float dir[3], const float ray[6], int state[6] ) const;

private:
	const jaAASSurface *surf;
	float			bounds[6];
	float			cellSize[3];
	float			invCellSize[3];
	int				numCells;
	float			epsilon;
	idList<int>		cellHeads;
	idList<int>		entryTri;
	idList<int>		entryNext;
	idList<float>	pluecker;

	void			AddTriangle( int t );
	bool			TriangleHit( int t, const float ray[6] ) const;
	int				Walk( const float start[3], const float dir[3], const float ray[6], int state[6], bool resume ) const;
};

void jaAASTracer::Init( const jaAASSurface *s, int n, float eps ) {
	surf = s;
	for ( int i = 0; i < 3; i++ ) {
		bounds[i] = 1e30f;
		bounds[3 + i] = -1e30f;
	}
	for ( int v = 0; v < s->verts.Num(); v++ ) {
		const float *p = s->verts[v].xyz;
		for ( int i = 0; i < 3; i++ ) {
			if ( p[i] <= bounds[i] ) {
				bounds[i] = p[i];
			}
			if ( p[i] > bounds[3 + i] ) {
				bounds[3 + i] = p[i];
			}
		}
	}
	for ( int i = 0; i < 3; i++ ) {
		bounds[i] = bounds[i] - eps;
		bounds[3 + i] = eps + bounds[3 + i];
	}
	numCells = n;
	epsilon = eps;
	for ( int i = 0; i < 3; i++ ) {
		cellSize[i] = (float)( ( (long double)bounds[3 + i] - bounds[i] ) / (float)n );
		if ( cellSize[i] <= 0.0f ) {
			common->Warning( "idBSPSurfaceTracerHashed::CreateHash: bad bounds" );
		}
		invCellSize[i] = (float)( 1.0L / cellSize[i] );
	}
	cellHeads.SetNum( n * n * n );
	for ( int i = 0; i < cellHeads.Num(); i++ ) {
		cellHeads[i] = -1;
	}
	for ( int t = 0; t < s->indexes.Num(); t += 3 ) {
		AddTriangle( t );
	}
	pluecker.SetNum( s->edges.Num() * 6 );
	for ( int e = 1; e < s->edges.Num(); e++ ) {
		const float *v0 = s->verts[s->edges[e].verts[0]].xyz;
		const float *v1 = s->verts[s->edges[e].verts[1]].xyz;
		float *p = &pluecker[e * 6];
		p[0] = (float)( (long double)v1[1] * v0[0] - (long double)v1[0] * v0[1] );
		p[1] = (float)( (long double)v1[2] * v0[0] - (long double)v1[0] * v0[2] );
		p[2] = v0[0] - v1[0];
		p[3] = (float)( (long double)v1[2] * v0[1] - (long double)v1[1] * v0[2] );
		p[4] = v0[2] - v1[2];
		p[5] = v1[1] - v0[1];
	}
}

void jaAASTracer::AddTriangle( int t ) {
	float b[6];
	const float *p0 = surf->verts[surf->indexes[t]].xyz;
	for ( int i = 0; i < 3; i++ ) {
		b[i] = p0[i];
		b[3 + i] = p0[i];
	}
	const float *p1 = surf->verts[surf->indexes[t + 1]].xyz;
	for ( int i = 0; i < 3; i++ ) {
		if ( p1[i] <= b[i] ) {
			b[i] = p1[i];
		}
		if ( p1[i] > b[3 + i] ) {
			b[3 + i] = p1[i];
		}
	}
	const float *p2 = surf->verts[surf->indexes[t + 2]].xyz;
	for ( int i = 0; i < 3; i++ ) {
		if ( p2[i] <= b[i] ) {
			b[i] = p2[i];
		}
		if ( p2[i] > b[3 + i] ) {
			b[3 + i] = p2[i];
		}
	}
	int c[6];
	for ( int i = 0; i < 3; i++ ) {
		float lo = (float)( ( ( (long double)b[i] - bounds[i] ) - epsilon ) * invCellSize[i] );
		c[i] = (int)lo;
		if ( c[i] < 0 ) {
			c[i] = 0;
		} else if ( c[i] >= numCells ) {
			c[i] = numCells - 1;
		}
		float hi = (float)( ( ( (long double)b[3 + i] - bounds[i] ) + epsilon ) * invCellSize[i] );
		c[3 + i] = (int)hi;
		if ( c[3 + i] < 0 ) {
			c[3 + i] = 0;
		} else if ( c[3 + i] >= numCells ) {
			c[3 + i] = numCells - 1;
		}
	}
	for ( int x = c[0]; x <= c[3]; x++ ) {
		for ( int y = c[1]; y <= c[4]; y++ ) {
			for ( int z = c[2]; z <= c[5]; z++ ) {
				int &head = cellHeads[( x * numCells + y ) * numCells + z];
				JA_AASListReserve( entryTri, entryTri.Num() + 1 );
				JA_AASListReserve( entryNext, entryNext.Num() + 1 );
				entryTri.Append( t );
				entryNext.Append( head );
				head = entryTri.Num() - 1;
			}
		}
	}
}

static inline unsigned int JA_AASFloatBits( float f ) {
	unsigned int u;
	memcpy( &u, &f, 4 );
	return u;
}

bool jaAASTracer::TriangleHit( int t, const float r[6] ) const {
	int side[3];
	for ( int k = 0; k < 3; k++ ) {
		int e = surf->edgeIndexes[t + k];
		const float *p = &pluecker[abs( e ) * 6];
		float d = (float)( ( ( ( ( (long double)p[4] * r[0] + (long double)p[5] * r[1] ) + (long double)p[3] * r[2] ) + (long double)p[0] * r[4] ) + (long double)p[1] * r[5] ) + (long double)p[2] * r[3] );
		unsigned int bits = JA_AASFloatBits( d );
		side[k] = ( (int)( bits ^ (unsigned int)e ) < 0 && ( bits & 0x7fffffff ) != 0 ) ? 1 : 0;
	}
	return ( ( side[0] | side[1] | side[2] ) ^ ( side[0] & side[1] & side[2] ) ) == 0;
}

int jaAASTracer::Walk( const float start[3], const float dir[3], const float ray[6], int state[6], bool resume ) const {
	while ( 1 ) {
		if ( !resume ) {
			if ( ( ~( numCells - 1 ) & ( state[0] | state[1] | state[2] ) ) == 0 ) {
				state[5] = cellHeads[( state[0] * numCells + state[1] ) * numCells + state[2]];
			} else {
				state[5] = -1;
			}
		}
		resume = false;
		while ( state[5] != -1 ) {
			int t = entryTri[state[5]];
			if ( TriangleHit( t, ray ) ) {
				return t;
			}
			state[5] = entryNext[state[5]];
		}
		int s[3];
		float d[3];
		for ( int i = 0; i < 3; i++ ) {
			s[i] = (int)( JA_AASFloatBits( dir[i] ) >> 31 );
			d[i] = (float)( ( (long double)( ( s[i] ^ 1 ) + state[i] ) * cellSize[i] + bounds[i] ) - start[i] );
		}
		float a = (float)( (long double)dir[0] * d[1] - (long double)dir[1] * d[0] );
		float b = (float)( (long double)dir[0] * d[2] - (long double)d[0] * dir[2] );
		float c = (float)( (long double)d[2] * dir[1] - (long double)d[1] * dir[2] );
		int bb = (int)( JA_AASFloatBits( b ) >> 31 ) ^ s[2] ^ s[0];
		int ba = (int)( JA_AASFloatBits( a ) >> 31 ) ^ s[1] ^ s[0];
		int bc = (int)( JA_AASFloatBits( c ) >> 31 ) ^ s[2] ^ s[1];
		int axis = ( ( bc & bb ) * 2 ) | ( ( bc ^ 1 ) & ba );
		state[axis] += 1 - 2 * s[axis];
		state[3] = axis;
		int di = (int)d[axis];
		state[4] = di;
		float ad = fabsf( (float)di );
		float ar = fabsf( dir[axis] );
		if ( ar < ad ) {
			return -1;
		}
	}
}

int jaAASTracer::First( const float start[3], const float dir[3], const float ray[6], int state[6] ) const {
	for ( int i = 0; i < 3; i++ ) {
		float c = (float)( ( (long double)start[i] - bounds[i] ) * invCellSize[i] );
		state[i] = (int)c;
	}
	state[3] = 0;
	state[4] = 0;
	state[5] = -1;
	return Walk( start, dir, ray, state, false );
}

int jaAASTracer::Next( const float start[3], const float dir[3], const float ray[6], int state[6] ) const {
	state[5] = entryNext[state[5]];
	return Walk( start, dir, ray, state, true );
}

struct jaAASTraceResult {
	float			fraction;
	float			point[3];
	float			normal[3];
	int				flags;
};

class jaAASReachBuilder {
public:
					jaAASReachBuilder( jaAASStore &f, const jaAASSurface &s );
	void			Build( const char *reachPath );

private:
	jaAASStore &	file;
	const jaAASSurface &surf;
	jaAASTracer		tracer;
	idList<float>	areaBounds;
	idList<jaAASReach> pool;
	idList<int>		poolNext;
	idList<int>		heads;
	idList<int>		visited;

	const float *	Up() const { return file.settings.invGravityDir; }
	const float *	Vert( int v ) const { return file.vertices[v].ToFloatPtr(); }
	int				EdgeStartVert( int e ) const { return e < 0 ? file.edges[-e].verts[1] : file.edges[e].verts[0]; }
	int				EdgeEndVert( int e ) const { return e < 0 ? file.edges[-e].verts[0] : file.edges[e].verts[1]; }
	int				NewReach( int flags, int time, int from, int to );
	void			SetStart( int r, const float p[3], const float off[3] );
	void			SetEnd( int r, const float p[3], const float off[3] );
	void			Link( int r, int area );
	bool			ReachExists( int from, int to, const float p[3], float radius ) const;
	bool			Trace( jaAASTraceResult &res, const float start[3], const float end[3] ) const;
	void			ManualReach( const char *path );
	void			WalkReach( int area );
	void			PairReach( int a1, int a2 );
	void			LedgeReach( int area );
	bool			NearLedge( const float p[3], int area, float radius );
	int				TravelTime( float h ) const;
};

jaAASReachBuilder::jaAASReachBuilder( jaAASStore &f, const jaAASSurface &s ) : file( f ), surf( s ) {
}

int jaAASReachBuilder::NewReach( int flags, int time, int from, int to ) {
	jaAASReach r;
	memset( &r, 0, sizeof( r ) );
	r.travelFlags = (unsigned short)flags;
	r.travelTime = (unsigned short)time;
	r.fromAreaNum = (unsigned short)from;
	r.toAreaNum = (unsigned short)to;
	pool.Append( r );
	poolNext.Append( -1 );
	return pool.Num() - 1;
}

void jaAASReachBuilder::SetStart( int r, const float p[3], const float off[3] ) {
	for ( int i = 0; i < 3; i++ ) {
		float t = (float)( (long double)off[i] + 0.5 );
		float fl = (float)floor( (double)t );
		float v = fl + p[i];
		pool[r].start[i] = (short)(int)v;
	}
}

void jaAASReachBuilder::SetEnd( int r, const float p[3], const float off[3] ) {
	for ( int i = 0; i < 3; i++ ) {
		float t = (float)( (long double)off[i] + 0.5 );
		float fl = (float)floor( (double)t );
		float v = fl + p[i];
		pool[r].end[i] = (short)(int)v;
	}
}

void jaAASReachBuilder::Link( int r, int area ) {
	jaAASReach &reach = pool[r];
	if ( reach.fromAreaNum == reach.toAreaNum || reach.fromAreaNum != area ) {
		return;
	}
	poolNext[r] = heads[area];
	heads[area] = r;
}

bool jaAASReachBuilder::ReachExists( int from, int to, const float p[3], float radius ) const {
	float r2 = radius * radius;
	for ( int r = heads[from]; r != -1; r = poolNext[r] ) {
		const jaAASReach &reach = pool[r];
		if ( reach.toAreaNum != to ) {
			continue;
		}
		float dx = (float)reach.start[0] - p[0];
		float dy = (float)reach.start[1] - p[1];
		float dz = (float)reach.start[2] - p[2];
		float d = (float)( ( (long double)dz * dz + (long double)dy * dy ) + (long double)dx * dx );
		if ( d < r2 ) {
			return true;
		}
	}
	return false;
}

bool jaAASReachBuilder::Trace( jaAASTraceResult &res, const float s[3], const float e[3] ) const {
	res.fraction = 1.0f;
	res.normal[0] = 0.0f;
	res.normal[1] = 0.0f;
	res.normal[2] = 0.0f;
	res.point[0] = e[0];
	res.point[1] = e[1];
	res.point[2] = e[2];
	res.flags = 0;
	float ray[6];
	ray[0] = (float)( (long double)e[1] * s[0] - (long double)e[0] * s[1] );
	ray[1] = (float)( (long double)s[0] * e[2] - (long double)s[2] * e[0] );
	ray[2] = s[0] - e[0];
	ray[3] = (float)( (long double)s[1] * e[2] - (long double)e[1] * s[2] );
	ray[4] = s[2] - e[2];
	ray[5] = e[1] - s[1];
	float dir[3] = { e[0] - s[0], e[1] - s[1], e[2] - s[2] };
	int state[6];
	for ( int t = tracer.First( s, dir, ray, state ); t != -1; t = tracer.Next( s, dir, ray, state ) ) {
		const jaAASSurfTri &tri = surf.triInfo[t / 3];
		const double *pl = surf.planes[tri.planeNum].p;
		float denom = (float)( ( (long double)dir[0] * pl[0] + (long double)dir[1] * pl[1] ) + (long double)dir[2] * pl[2] );
		if ( denom == 0.0f ) {
			continue;
		}
		float num = (float)( ( ( (long double)s[0] * pl[0] + (long double)s[1] * pl[1] ) + (long double)s[2] * pl[2] ) + pl[3] );
		float frac = (float)-( (long double)num / denom );
		if ( frac < 0.0f ) {
			continue;
		}
		if ( frac < res.fraction ) {
			res.fraction = frac;
			res.normal[0] = (float)pl[0];
			res.normal[1] = (float)pl[1];
			res.normal[2] = (float)pl[2];
			res.flags = tri.flags;
		}
	}
	if ( !( res.fraction < 1.0f ) ) {
		return false;
	}
	float dot = (float)( ( (long double)res.normal[1] * dir[1] + (long double)res.normal[0] * dir[0] ) + (long double)res.normal[2] * dir[2] );
	if ( dot > 0.0f ) {
		res.fraction = 0.0f;
		res.point[0] = s[0];
		res.point[1] = s[1];
		res.point[2] = s[2];
		return true;
	}
	res.point[0] = (float)( (long double)s[0] + (long double)res.fraction * dir[0] );
	res.point[1] = (float)( (long double)res.fraction * dir[1] + s[1] );
	res.point[2] = (float)( (long double)s[2] + (long double)dir[2] * res.fraction );
	return true;
}

static bool JA_AASNormalizeF( float n[3] ) {
	float sq = (float)( ( (long double)n[0] * n[0] + (long double)n[1] * n[1] ) + (long double)n[2] * n[2] );
	float len = (float)(double)sqrtl( (long double)sq );
	if ( len >= 1.1920929e-07f ) {
		float inv = (float)( 1.0L / len );
		n[0] = inv * n[0];
		n[1] = n[1] * inv;
		n[2] = inv * n[2];
		return true;
	}
	return false;
}

static void JA_AASFixDegenerate( float n[3] ) {
	idVec3 v( n[0], n[1], n[2] );
	v.FixDegenerateNormal();
	n[0] = v.x;
	n[1] = v.y;
	n[2] = v.z;
}

int jaAASReachBuilder::TravelTime( float h ) const {
	float t = (float)( ( (long double)h * 50.0 ) / file.settings.gravityValue + file.settings.tt[2] );
	return (int)t;
}

void jaAASReachBuilder::WalkReach( int area ) {
	const jaAASFileArea &a = file.areas[area];
	const float *b1 = &areaBounds[area * 6];
	const float *g = Up();
	for ( int other = 1; other < file.areas.Num(); other++ ) {
		if ( other == area ) {
			continue;
		}
		const float *b2 = &areaBounds[other * 6];
		bool overlap = true;
		for ( int i = 0; i < 3; i++ ) {
			if ( !( b2[i] - 2.0f <= b1[3 + i] && b1[i] <= b2[3 + i] + 2.0f ) ) {
				overlap = false;
			}
		}
		if ( !overlap ) {
			continue;
		}
		const jaAASFileArea &o = file.areas[other];
		int shared = 0;
		int k;
		for ( k = 0; k < a.numEdges; k++ ) {
			shared = file.edgeIndex[a.firstEdge + k];
			int j;
			for ( j = 0; j < o.numEdges; j++ ) {
				if ( abs( shared ) == abs( file.edgeIndex[o.firstEdge + j] ) ) {
					break;
				}
			}
			if ( j < o.numEdges ) {
				break;
			}
		}
		if ( k >= a.numEdges ) {
			continue;
		}
		const float *p0 = Vert( EdgeStartVert( shared ) );
		const float *p1 = Vert( EdgeEndVert( shared ) );
		float d[3] = { p0[0] - p1[0], p0[1] - p1[1], p0[2] - p1[2] };
		float n[3];
		n[0] = (float)( (long double)d[1] * g[2] - (long double)d[2] * g[1] );
		n[1] = (float)( (long double)g[0] * d[2] - (long double)d[0] * g[2] );
		n[2] = (float)( (long double)g[1] * d[0] - (long double)d[1] * g[0] );
		JA_AASNormalizeF( n );
		float dsq = (float)( ( (long double)d[0] * d[0] + (long double)d[1] * d[1] ) + (long double)d[2] * d[2] );
		float len = (float)(double)sqrtl( (long double)dsq );
		int num = (int)( len * 0.001953125f ) + 1;
		if ( num > 8 ) {
			num = 8;
		}
		float off0[3] = { n[0] * 0.0f, n[1] * 0.0f, n[2] * 0.0f };
		float off5[3] = { n[0] * 5.0f, n[1] * 5.0f, n[2] * 5.0f };
		for ( int i = 0; i < num; i++ ) {
			float t = (float)( ( (long double)(float)i + 1.0 ) / ( (long double)(float)num + 1.0 ) );
			float p[3];
			for ( int j = 0; j < 3; j++ ) {
				float dd = p1[j] - p0[j];
				float m = dd * t;
				p[j] = m + p0[j];
			}
			int r = NewReach( AASTRAVEL_WALK, 5, area, other );
			SetStart( r, p, off0 );
			SetEnd( r, p, off5 );
			pool[r].areaTTOfsAndNumber = -1;
			Link( r, area );
		}
	}
}

static inline bool JA_AASGE( float x, double c ) {
	return (double)x >= c;
}

static inline bool JA_AASCross( float a, float b ) {
	return ( JA_AASGE( a, -0.01 ) && (double)b <= 0.01 ) || ( (double)a <= 0.01 && JA_AASGE( b, -0.01 ) );
}

void jaAASReachBuilder::PairReach( int a1, int a2 ) {
	const float *b1 = &areaBounds[a1 * 6];
	const float *b2 = &areaBounds[a2 * 6];
	for ( int i = 0; i < 2; i++ ) {
		if ( (long double)b2[3 + i] + 2.0 < b1[i] ) {
			return;
		}
		if ( (long double)b2[i] - 2.0 > b1[3 + i] ) {
			return;
		}
	}
	const jaAASSettings &st = file.settings;
	const float *g = Up();
	const jaAASFileArea &area1 = file.areas[a1];
	const jaAASFileArea &area2 = file.areas[a2];
	for ( int k1 = 0; k1 < area1.numEdges; k1++ ) {
		int e1 = file.edgeIndex[area1.firstEdge + k1];
		const jaAASFileEdge &edge1 = file.edges[abs( e1 )];
		const float *s = Vert( EdgeStartVert( e1 ) );
		const float *e = Vert( EdgeEndVert( e1 ) );
		float d[3] = { s[0] - e[0], s[1] - e[1], s[2] - e[2] };
		float n[3];
		n[0] = (float)( (long double)d[1] * g[2] - (long double)d[2] * g[1] );
		n[1] = (float)( (long double)g[0] * d[2] - (long double)d[0] * g[2] );
		n[2] = (float)( (long double)g[1] * d[0] - (long double)d[1] * g[0] );
		bool ok = JA_AASNormalizeF( n );
		JA_AASFixDegenerate( n );
		if ( !ok ) {
			continue;
		}
		float dist1 = (float)-( ( (long double)n[2] * s[2] + (long double)n[1] * s[1] ) + (long double)n[0] * s[0] );
		float n2[3];
		n2[0] = (float)( (long double)n[1] * g[2] - (long double)n[2] * g[1] );
		n2[1] = (float)( (long double)g[0] * n[2] - (long double)n[0] * g[2] );
		n2[2] = (float)( (long double)n[0] * g[1] - (long double)g[0] * n[1] );
		bool ok2 = JA_AASNormalizeF( n2 );
		JA_AASFixDegenerate( n2 );
		float dist2 = 0.0f;
		if ( ok2 ) {
			dist2 = (float)-( ( (long double)n2[2] * s[2] + (long double)n2[1] * s[1] ) + (long double)n2[0] * s[0] );
		}
		float n3[3] = { -n2[0], -n2[1], -n2[2] };
		float dist3 = (float)-( ( (long double)e[0] * n3[0] + (long double)e[1] * n3[1] ) + (long double)e[2] * n3[2] );
		for ( int k2 = 0; k2 < area2.numEdges; k2++ ) {
			int e2 = abs( file.edgeIndex[area2.firstEdge + k2] );
			const jaAASFileEdge &edge2 = file.edges[e2];
			const float *pa = Vert( edge2.verts[0] );
			const float *pb = Vert( edge2.verts[1] );
			long double da = ( ( (long double)dist1 + (long double)pa[2] * n[2] ) + (long double)n[0] * pa[0] ) + (long double)n[1] * pa[1];
			long double db = ( ( (long double)dist1 + (long double)pb[2] * n[2] ) + (long double)pb[0] * n[0] ) + (long double)pb[1] * n[1];
			if ( !( fabsl( da ) <= 0.2 && fabsl( db ) <= 0.2 ) ) {
				continue;
			}
			float fa2 = (float)( ( ( (long double)pa[2] * n2[2] + (long double)pa[1] * n2[1] ) + (long double)pa[0] * n2[0] ) + dist2 );
			float fb2 = (float)( ( ( (long double)pb[2] * n2[2] + (long double)pb[1] * n2[1] ) + (long double)pb[0] * n2[0] ) + dist2 );
			float fa3 = (float)( ( ( (long double)pa[2] * n3[2] + (long double)pa[1] * n3[1] ) + (long double)pa[0] * n3[0] ) + dist3 );
			float fb3 = (float)( ( ( (long double)pb[2] * n3[2] + (long double)pb[1] * n3[1] ) + (long double)pb[0] * n3[0] ) + dist3 );
			if ( !( fa2 > 0.0f || fb2 > 0.0f ) ) {
				continue;
			}
			if ( !( fa3 > 0.0f || fb3 > 0.0f ) ) {
				continue;
			}
			if ( !( fabsl( (long double)fa2 - fb2 ) >= 0.01 ) ) {
				continue;
			}
			if ( !( fabsl( (long double)fa3 - fb3 ) >= 0.01 ) ) {
				continue;
			}
			const float *q0 = pa;
			const float *q1 = pb;
			float f20 = fa2, f21 = fb2, f30 = fa3, f31 = fb3;
			if ( fb2 < fa2 ) {
				q0 = pb;
				q1 = pa;
				f20 = fb2;
				f21 = fa2;
				f30 = fb3;
				f31 = fa3;
			}
			float c0[3] = { q0[0], q0[1], q0[2] };
			if ( JA_AASCross( f20, f21 ) ) {
				float t = (float)( (long double)f20 / ( (long double)f20 - f21 ) );
				for ( int i = 0; i < 3; i++ ) {
					float dd = q1[i] - q0[i];
					float m = t * dd;
					c0[i] = m + q0[i];
				}
			}
			float c1[3] = { q1[0], q1[1], q1[2] };
			if ( JA_AASCross( f30, f31 ) ) {
				float t = (float)( (long double)f30 / ( (long double)f30 - f31 ) );
				for ( int i = 0; i < 3; i++ ) {
					float dd = q1[i] - q0[i];
					float m = t * dd;
					c1[i] = m + q0[i];
				}
			}
			float pd2 = (float)-( ( (long double)n2[0] * q0[0] + (long double)n2[1] * q0[1] ) + (long double)n2[2] * q0[2] );
			float pd3 = (float)-( ( (long double)q1[0] * n3[0] + (long double)n3[1] * q1[1] ) + (long double)n3[2] * q1[2] );
			float gs2 = (float)( ( ( (long double)pd2 + (long double)s[0] * n2[0] ) + (long double)s[1] * n2[1] ) + (long double)s[2] * n2[2] );
			float ge2 = (float)( ( ( (long double)n2[2] * e[2] + (long double)n2[1] * e[1] ) + (long double)e[0] * n2[0] ) + pd2 );
			float gs3 = (float)( ( ( (long double)pd3 + (long double)n3[2] * s[2] ) + (long double)n3[1] * s[1] ) + (long double)s[0] * n3[0] );
			float ge3 = (float)( ( ( (long double)pd3 + (long double)e[0] * n3[0] ) + (long double)e[1] * n3[1] ) + (long double)e[2] * n3[2] );
			if ( !( gs2 > 0.0f || ge2 > 0.0f ) || !( gs3 > 0.0f || ge3 > 0.0f ) ) {
				continue;
			}
			float d0[3] = { s[0], s[1], s[2] };
			if ( JA_AASCross( gs2, ge2 ) ) {
				float t = (float)( (long double)gs2 / ( (long double)gs2 - ge2 ) );
				for ( int i = 0; i < 3; i++ ) {
					float dd = e[i] - s[i];
					float m = t * dd;
					d0[i] = m + s[i];
				}
			}
			float d1[3] = { e[0], e[1], e[2] };
			if ( JA_AASCross( gs3, ge3 ) ) {
				float t = (float)( (long double)gs3 / ( (long double)gs3 - ge3 ) );
				for ( int i = 0; i < 3; i++ ) {
					float dd = e[i] - s[i];
					float m = t * dd;
					d1[i] = m + s[i];
				}
			}
			float v0[3] = { c0[0] - d0[0], c0[1] - d0[1], c0[2] - d0[2] };
			float h0 = (float)( ( (long double)g[2] * v0[2] + (long double)g[0] * v0[0] ) + (long double)g[1] * v0[1] );
			float v1[3] = { c1[0] - d1[0], c1[1] - d1[1], c1[2] - d1[2] };
			float h1 = (float)( ( (long double)g[2] * v1[2] + (long double)g[0] * v1[0] ) + (long double)g[1] * v1[1] );
			long double x0 = fabsl( (long double)h0 ) - 0.01;
			long double x1 = fabsl( (long double)h1 ) - 0.01;
			float rs[3];
			float re[3];
			float h;
			if ( x0 <= x1 - 1.0 || x1 + 1.0 <= x0 ) {
				if ( x1 <= x0 ) {
					memcpy( rs, d1, sizeof( rs ) );
					memcpy( re, c1, sizeof( re ) );
					h = h1;
				} else {
					memcpy( rs, d0, sizeof( rs ) );
					memcpy( re, c0, sizeof( re ) );
					h = h0;
				}
			} else {
				for ( int i = 0; i < 3; i++ ) {
					float sd = d1[i] + d0[i];
					rs[i] = sd * 0.5f;
					float sc = c1[i] + c0[i];
					re[i] = sc * 0.5f;
				}
				h = (float)( ( (long double)h1 + h0 ) * 0.5 );
			}
			if ( ReachExists( a1, a2, rs, 128.0f ) ) {
				continue;
			}
			int f1 = edge1.flags;
			int f2 = edge2.flags;
			float off0[3] = { n[0] * 0.0f, n[1] * 0.0f, n[2] * 0.0f };
			float off5[3] = { n[0] * 5.0f, n[1] * 5.0f, n[2] * 5.0f };
			int r = -1;
			if ( ( f1 & 0x100 ) == 0 || ( f2 & 0x100 ) == 0 ) {
				if ( h < 0.0f || st.f[AASSET_MAXSTEPHEIGHT] <= h ) {
					if ( area1.flags & 0x200 ) {
						continue;
					}
					if ( h <= 0.0f || (long double)st.f[AASSET_MAXBARRIERHEIGHT] + 0.1 < h ) {
						if ( 0.0f <= h ) {
							continue;
						}
						if ( -st.f[AASSET_MAXSTEPHEIGHT] < h ) {
							r = NewReach( AASTRAVEL_WALK, 5, a1, a2 );
						} else if ( h <= -st.f[AASSET_MAXBARRIERHEIGHT] ) {
							if ( ( f1 & 2 ) == 0 || !( -st.f[AASSET_MAXFALLHEIGHT] < h ) ) {
								continue;
							}
							float t0[3], t1[3];
							for ( int i = 0; i < 3; i++ ) {
								float u = n[i] + rs[i];
								t0[i] = u + g[i];
								float w = n[i] + re[i];
								t1[i] = w + g[i];
							}
							jaAASTraceResult tr;
							Trace( tr, t0, t1 );
							if ( tr.fraction < 1.0f ) {
								continue;
							}
							r = NewReach( AASTRAVEL_WALKOFFLEDGE, TravelTime( fabsf( h ) ), a1, a2 );
						} else {
							r = NewReach( AASTRAVEL_WALKOFFBARRIER, st.tt[2], a1, a2 );
						}
					} else {
						r = NewReach( AASTRAVEL_BARRIERJUMP, st.tt[0], a1, a2 );
					}
				} else {
					r = NewReach( AASTRAVEL_WALK, 5, a1, a2 );
				}
				SetStart( r, rs, off0 );
				SetEnd( r, re, off5 );
			} else {
				if ( ( f1 & 1 ) != 0 && ( f2 & 2 ) != 0 ) {
					int lr = NewReach( AASTRAVEL_LADDER, (short)st.tt[3] + (short)(int)fabsf( h ), a1, a2 );
					float o0[3], o1[3];
					for ( int i = 0; i < 3; i++ ) {
						float gz = g[i] * 0.0f;
						float nz = n[i] * 0.0f;
						o0[i] = nz + gz;
						float g80 = g[i] * 80.0f;
						float n40 = n[i] * 40.0f;
						o1[i] = n40 + g80;
					}
					SetStart( lr, rs, o0 );
					SetEnd( lr, re, o1 );
					pool[lr].areaTTOfsAndNumber = -1;
					Link( lr, a1 );
				}
				if ( ( f1 & 2 ) == 0 || ( f2 & 1 ) == 0 ) {
					continue;
				}
				r = NewReach( AASTRAVEL_WALKOFFLEDGE, TravelTime( fabsf( h ) ), a1, a2 );
				SetStart( r, rs, off0 );
				SetEnd( r, re, off5 );
			}
			pool[r].areaTTOfsAndNumber = -1;
			Link( r, a1 );
		}
	}
}

void jaAASReachBuilder::LedgeReach( int area ) {
	const jaAASFileArea &a = file.areas[area];
	const jaAASSettings &st = file.settings;
	const float *g = Up();
	for ( int k = 0; k < a.numEdges; k++ ) {
		int e = file.edgeIndex[a.firstEdge + k];
		if ( ( file.edges[abs( e )].flags & 2 ) == 0 ) {
			continue;
		}
		const float *pa = Vert( EdgeStartVert( e ) );
		const float *pb = Vert( EdgeEndVert( e ) );
		float d[3] = { pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2] };
		float n[3];
		n[0] = (float)( (long double)d[2] * g[1] - (long double)d[1] * g[2] );
		n[1] = (float)( (long double)d[0] * g[2] - (long double)g[0] * d[2] );
		n[2] = (float)( (long double)g[0] * d[1] - (long double)d[0] * g[1] );
		JA_AASNormalizeF( n );
		float mid[3];
		for ( int i = 0; i < 3; i++ ) {
			float sum = pa[i] + pb[i];
			mid[i] = sum * 0.5f;
		}
		float off5[3] = { n[0] * 5.0f, n[1] * 5.0f, n[2] * 5.0f };
		float t0[3] = { off5[0] + mid[0], off5[1] + mid[1], off5[2] + mid[2] };
		float fall = st.f[AASSET_MAXFALLHEIGHT] + 1.0f;
		float gf[3] = { fall * g[0], g[1] * fall, fall * g[2] };
		float t1[3] = { t0[0] - gf[0], t0[1] - gf[1], t0[2] - gf[2] };
		jaAASTraceResult tr;
		Trace( tr, t0, t1 );
		if ( !( tr.fraction < 1.0f ) || !( 0.0f < tr.fraction ) ) {
			continue;
		}
		float dot = (float)( ( (long double)g[2] * tr.normal[2] + (long double)g[0] * tr.normal[0] ) + (long double)g[1] * tr.normal[1] );
		if ( !( st.f[AASSET_MINFLOORCOS] <= dot ) || ( tr.flags & 0x20 ) != 0 ) {
			continue;
		}
		float hit[3];
		for ( int i = 0; i < 3; i++ ) {
			float dd = t1[i] - t0[i];
			float m = dd * tr.fraction;
			hit[i] = m + t0[i];
		}
		int to = file.PointAreaNum( hit );
		if ( to == 0 || to == area || ReachExists( area, to, mid, 128.0f ) ) {
			continue;
		}
		float h = st.f[AASSET_MAXFALLHEIGHT] * tr.fraction;
		float end[3];
		for ( int i = 0; i < 3; i++ ) {
			float gh = h * g[i];
			end[i] = mid[i] - gh;
		}
		int r = NewReach( AASTRAVEL_WALKOFFLEDGE, TravelTime( h ), area, to );
		float off0[3] = { n[0] * 0.0f, n[1] * 0.0f, n[2] * 0.0f };
		SetStart( r, mid, off0 );
		SetEnd( r, end, off5 );
		pool[r].areaTTOfsAndNumber = -1;
		Link( r, area );
	}
}

bool jaAASReachBuilder::NearLedge( const float p[3], int area, float radius ) {
	float r2 = radius * radius;
	file.areas[area].flags |= AASAREA_VISITED;
	visited.Append( area );
	const jaAASFileArea &a = file.areas[area];
	for ( int k = 0; k < a.numEdges; k++ ) {
		const jaAASFileEdge &edge = file.edges[abs( file.edgeIndex[a.firstEdge + k] )];
		if ( ( edge.flags & 2 ) == 0 ) {
			continue;
		}
		const float *v0 = Vert( edge.verts[0] );
		const float *v1 = Vert( edge.verts[1] );
		float d[3] = { v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2] };
		float w[3] = { p[0] - v0[0], p[1] - v0[1], p[2] - v0[2] };
		float t = (float)( ( ( (long double)w[2] * d[2] + (long double)w[0] * d[0] ) + (long double)w[1] * d[1] ) / ( ( (long double)d[2] * d[2] + (long double)d[0] * d[0] ) + (long double)d[1] * d[1] ) );
		if ( 0.0f <= t ) {
			if ( 1.0f < t ) {
				t = 1.0f;
			}
		} else {
			t = 0.0f;
		}
		float x[3];
		for ( int i = 0; i < 3; i++ ) {
			x[i] = (float)( (long double)w[i] - (long double)t * d[i] );
		}
		float dist = (float)( ( (long double)x[2] * x[2] + (long double)x[0] * x[0] ) + (long double)x[1] * x[1] );
		if ( dist < r2 ) {
			return true;
		}
	}
	for ( int r = heads[area]; r != -1; r = poolNext[r] ) {
		const jaAASReach &reach = pool[r];
		if ( reach.travelFlags != AASTRAVEL_WALK ) {
			continue;
		}
		int to = reach.toAreaNum;
		if ( file.areas[to].flags & AASAREA_VISITED ) {
			continue;
		}
		const float *b = &areaBounds[to * 6];
		bool overlap = true;
		for ( int i = 0; i < 3; i++ ) {
			float lo = ( p[i] - radius ) - 0.01f;
			float hi = ( p[i] + radius ) + 0.01f;
			if ( !( lo <= b[3 + i] && b[i] <= hi ) ) {
				overlap = false;
			}
		}
		if ( overlap && NearLedge( p, to, radius ) ) {
			return true;
		}
	}
	return false;
}

void jaAASReachBuilder::ManualReach( const char *path ) {
	idLexer src( LEXFL_NOSTRINGCONCAT | LEXFL_NOSTRINGESCAPECHARS | LEXFL_ALLOWPATHNAMES );
	if ( !src.LoadFile( path ) ) {
		return;
	}
	idToken token;
	while ( src.ReadToken( &token ) ) {
		jaAASReachName name;
		memset( &name, 0, sizeof( name ) );
		idStr::Copynz( name.name, token.c_str(), sizeof( name.name ) );
		name.index = -1;
		src.ExpectTokenString( ":" );
		idToken type;
		src.ReadToken( &type );
		float start[3];
		float end[3];
		src.Parse1DMatrix( 3, start );
		src.Parse1DMatrix( 3, end );
		int time = src.ParseInt();
		int mode = src.ParseInt();
		bool keep;
		if ( src.CheckTokenString( "player" ) ) {
			keep = file.settings.type == 0;
		} else if ( src.CheckTokenString( "vehicle" ) ) {
			keep = file.settings.type == 1;
		} else {
			keep = true;
		}
		if ( !keep ) {
			continue;
		}
		int flags = AASTRAVEL_JUMP;
		if ( type == "walk" ) {
			flags = AASTRAVEL_WALK;
		} else if ( type == "walkoffledge" ) {
			flags = AASTRAVEL_WALKOFFLEDGE;
		} else if ( type == "walkoffbarrier" ) {
			flags = AASTRAVEL_WALKOFFBARRIER;
		} else if ( type == "barrierjump" ) {
			flags = AASTRAVEL_BARRIERJUMP;
		} else if ( type == "jump" ) {
			flags = AASTRAVEL_JUMP;
		} else if ( type == "ladder" ) {
			flags = AASTRAVEL_LADDER;
		} else if ( type == "teleport" ) {
			flags = AASTRAVEL_TELEPORT;
		}
		if ( mode == 0 ) {
			flags |= 2;
		} else if ( mode == 1 ) {
			flags |= 4;
		} else if ( mode == 2 ) {
			flags |= 1;
		}
		int from = file.PointAreaNum( start );
		int to = file.PointAreaNum( end );
		if ( from == 0 ) {
			JA_AASLog( "Warning: manual reachability '%s' does not start in a valid area\n", name.name );
			continue;
		}
		if ( to == 0 ) {
			JA_AASLog( "Warning: manual reachability '%s' does not lead to a valid area\n", name.name );
			continue;
		}
		int r = NewReach( flags, time, from, to );
		float zero[3] = { 0.0f, 0.0f, 0.0f };
		SetStart( r, start, zero );
		SetEnd( r, end, zero );
		file.reachNames.Append( name );
		pool[r].areaTTOfsAndNumber = file.reachNames.Num() - 1;
		Link( r, from );
	}
}

void jaAASReachBuilder::Build( const char *reachPath ) {
	JA_AASLog( "[Calculating Reachability]\n" );
	tracer.Init( &surf, 16, 0.2f );
	file.reach.Clear();
	file.reachNames.Clear();
	int numAreas = file.areas.Num();
	areaBounds.SetNum( numAreas * 6 );
	memset( areaBounds.Ptr(), 0, areaBounds.Num() * sizeof( float ) );
	for ( int i = 1; i < numAreas; i++ ) {
		file.AreaBounds( i, &areaBounds[i * 6] );
	}
	heads.SetNum( numAreas );
	for ( int i = 0; i < numAreas; i++ ) {
		heads[i] = -1;
	}
	ManualReach( reachPath );
	for ( int i = 1; i < numAreas; i++ ) {
		if ( file.areas[i].flags & 2 ) {
			WalkReach( i );
		}
	}
	for ( int i = 1; i < numAreas; i++ ) {
		if ( ( file.areas[i].flags & 2 ) == 0 ) {
			continue;
		}
		for ( int j = 0; j < numAreas; j++ ) {
			if ( i != j && ( file.areas[j].flags & 2 ) != 0 ) {
				PairReach( i, j );
			}
		}
		LedgeReach( i );
	}
	const float *bb = file.settings.bbox;
	float wx = bb[3] - bb[0];
	float wy = bb[4] - bb[1];
	float sq = (float)( (long double)wx * wx + (long double)wy * wy );
	float radius = (float)(double)sqrtl( (long double)sq );
	radius = radius * 0.5f;
	for ( int i = 1; i < numAreas; i++ ) {
		for ( int r = heads[i]; r != -1; r = poolNext[r] ) {
			jaAASReach &reach = pool[r];
			if ( reach.travelFlags != AASTRAVEL_WALK ) {
				continue;
			}
			float end[3] = { (float)reach.end[0], (float)reach.end[1], (float)reach.end[2] };
			visited.SetNum( 0, false );
			if ( NearLedge( end, reach.toAreaNum, radius ) ) {
				reach.travelTime += 100;
			}
			for ( int k = 0; k < visited.Num(); k++ ) {
				file.areas[visited[k]].flags &= ~AASAREA_VISITED;
			}
		}
	}
	for ( int i = 1; i < numAreas; i++ ) {
		for ( int r = heads[i]; r != -1; r = poolNext[r] ) {
			file.reach.Append( pool[r] );
		}
	}
	for ( int i = 0; i < file.reach.Num(); i++ ) {
		int n = file.reach[i].areaTTOfsAndNumber;
		if ( n >= 0 ) {
			file.reachNames[n].index = i;
		}
	}
	file.LinkReach();
	int counts[11];
	static const int types[10] = { AASTRAVEL_WALK, AASTRAVEL_WALKOFFLEDGE, AASTRAVEL_WALKOFFBARRIER, AASTRAVEL_BARRIERJUMP, AASTRAVEL_JUMP, AASTRAVEL_LADDER, 0x800, 0x1000, AASTRAVEL_TELEPORT, 0x4000 };
	static const char *names[10] = { "walk", "walk off ledge", "walk off barrier", "barrier jump", "jump", "ladder", "swim", "water jump", "teleport", "elevator" };
	for ( int k = 0; k < 10; k++ ) {
		counts[k] = 0;
		for ( int i = 0; i < file.reach.Num(); i++ ) {
			if ( file.reach[i].travelFlags & types[k] ) {
				counts[k]++;
			}
		}
		JA_AASLog( "%6d %s\n", counts[k], names[k] );
	}
	JA_AASLog( "%6d total reachabilities\n", file.reach.Num() );
}

void JA_AASReachability( jaAASStore &file, const jaAASSurface &surf, const char *reachPath ) {
	jaAASReachBuilder builder( file, surf );
	builder.Build( reachPath );
}
