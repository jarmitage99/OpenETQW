#include "tools/ja/ja_raytrace.h"

namespace {

typedef double X;

inline float F( X d ) { return (float)d; }

inline int SignBit( float f ) {
	unsigned int u;
	memcpy( &u, &f, 4 );
	return (int)( u >> 31 );
}

inline float Length3( float x, float y, float z ) {
	const float sq = F( ( (X)x * x + (X)y * y ) + (X)z * z );
	return F( sqrt( (X)sq ) );
}

inline void Cross( const float a[3], const float b[3], float out[3] ) {
	out[0] = F( (X)a[1] * b[2] - (X)a[2] * b[1] );
	out[1] = F( (X)a[2] * b[0] - (X)a[0] * b[2] );
	out[2] = F( (X)a[0] * b[1] - (X)a[1] * b[0] );
}

idVec3 Normalized( const idVec3 &v ) {
	const float len = Length3( v.x, v.y, v.z );
	if ( 1.1920929e-07f > len ) {
		return v;
	}
	const float inv = F( 1.0 / len );
	return idVec3( F( (X)v.x * inv ), F( (X)v.y * inv ), F( (X)v.z * inv ) );
}

inline float RSqrt( float x ) {
	int i;
	memcpy( &i, &x, 4 );
	i = 0x5f3759df - ( i >> 1 );
	float y;
	memcpy( &y, &i, 4 );
	const float x2 = F( (X)x * 0.5 );
	return F( (X)y * ( 1.5 - ( (X)y * y ) * x2 ) );
}

}

void jaTerrainTrace::DeriveTangents( const jaMesh &mesh ) {
	const int numIndexes = verts.Num();
	idList<int> index;
	idList<int> uniq;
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
	idList<jaTraceVert> uv;
	uv.SetNum( uniq.Num() );
	for ( int i = 0; i < uniq.Num(); i++ ) {
		uv[i] = verts[ uniq[i] ];
	}
	JA_DeriveTangents( uv.Ptr(), uv.Num(), index.Ptr(), numIndexes );
	for ( int i = 0; i < numIndexes; i++ ) {
		verts[i].normal = uv[ index[i] ].normal;
		for ( int k = 0; k < 4; k++ ) {
			verts[i].tangent[k] = uv[ index[i] ].tangent[k];
		}
	}
}

void JA_DeriveTangents( jaTraceVert *verts, int numVerts, const int *indexes, int numIndexes ) {
	idList<float> buf;
	buf.SetNum( numVerts * 9 );
	for ( int i = 0; i < buf.Num(); i++ ) {
		buf[i] = 0.0f;
	}
	for ( int i = 0; i + 2 < numIndexes; i += 3 ) {
		const jaTraceVert &a = verts[ indexes[i] ], &b = verts[ indexes[i + 1] ], &c = verts[ indexes[i + 2] ];
		const float d0[5] = { F( (X)b.xyz.x - a.xyz.x ), F( (X)b.xyz.y - a.xyz.y ), F( (X)b.xyz.z - a.xyz.z ), F( (X)b.st.x - a.st.x ), F( (X)b.st.y - a.st.y ) };
		const float d1[5] = { F( (X)c.xyz.x - a.xyz.x ), F( (X)c.xyz.y - a.xyz.y ), F( (X)c.xyz.z - a.xyz.z ), F( (X)c.st.x - a.st.x ), F( (X)c.st.y - a.st.y ) };
		float n[3];
		n[0] = F( (X)d1[1] * d0[2] - (X)d1[2] * d0[1] );
		n[1] = F( (X)d1[2] * d0[0] - (X)d0[2] * d1[0] );
		n[2] = F( (X)d1[0] * d0[1] - (X)d0[0] * d1[1] );
		float len = Length3( n[0], n[1], n[2] );
		if ( !( 1.1920929e-07f > len ) ) {
			const float inv = F( 1.0 / len );
			n[0] = F( (X)n[0] * inv );
			n[1] = F( (X)n[1] * inv );
			n[2] = F( (X)inv * n[2] );
		}
		const float area = F( (X)d1[4] * d0[3] - (X)d1[3] * d0[4] );
		if ( fabs( area ) < 9.999999682655225e-21f ) {
			continue;
		}
		const X sign = 0.0f < area || 0.0f == area ? 1.0 : -1.0;
		float t[3], bt[3];
		for ( int k = 0; k < 3; k++ ) {
			t[k] = F( ( (X)d1[4] * d0[k] - (X)d1[k] * d0[4] ) * sign );
		}
		len = Length3( t[0], t[1], t[2] );
		if ( !( 1.1920929e-07f > len ) ) {
			const float inv = F( 1.0 / len );
			for ( int k = 0; k < 3; k++ ) {
				t[k] = F( (X)inv * t[k] );
			}
		}
		for ( int k = 0; k < 3; k++ ) {
			bt[k] = F( ( (X)d1[k] * d0[3] - (X)d1[3] * d0[k] ) * sign );
		}
		len = Length3( bt[0], bt[1], bt[2] );
		if ( !( 1.1920929e-07f > len ) ) {
			const float inv = F( 1.0 / len );
			for ( int k = 0; k < 3; k++ ) {
				bt[k] = F( (X)inv * bt[k] );
			}
		}
		for ( int v = 0; v < 3; v++ ) {
			float *o = &buf[ indexes[i + v] * 9 ];
			for ( int k = 0; k < 3; k++ ) {
				o[k] = F( (X)o[k] + n[k] );
				o[3 + k] = F( (X)o[3 + k] + t[k] );
				o[6 + k] = F( (X)o[6 + k] + bt[k] );
			}
		}
	}
	for ( int vi = 0; vi < numVerts; vi++ ) {
		float *o = &buf[ vi * 9 ];
		float len = Length3( o[0], o[1], o[2] );
		if ( !( 1.1920929e-07f > len ) ) {
			const float inv = F( 1.0 / len );
			for ( int k = 0; k < 3; k++ ) {
				o[k] = F( (X)o[k] * inv );
			}
		}
		for ( int j = 1; j <= 2; j++ ) {
			float *tv = &o[ j * 3 ];
			float d = F( ( (X)tv[1] * o[1] + (X)o[0] * tv[0] ) + (X)tv[2] * o[2] );
			if ( !( 1.1920929e-07f < F( fabs( d ) ) ) ) {
				d = 0.0f;
			}
			for ( int k = 0; k < 3; k++ ) {
				tv[k] = F( (X)tv[k] - F( (X)o[k] * d ) );
			}
			len = Length3( tv[0], tv[1], tv[2] );
			if ( !( 1.1920929e-07f > len ) ) {
				const float inv = F( 1.0 / len );
				for ( int k = 0; k < 3; k++ ) {
					tv[k] = F( (X)inv * tv[k] );
				}
			}
		}
	}
	for ( int i = 0; i < numVerts; i++ ) {
		const float *o = &buf[ i * 9 ];
		jaTraceVert &v = verts[i];
		v.normal.Set( o[0], o[1], o[2] );
		v.tangent[0] = o[3];
		v.tangent[1] = o[4];
		v.tangent[2] = o[5];
		const float c[3] = {
			F( (X)o[1] * o[5] - (X)o[2] * o[4] ),
			F( (X)o[2] * o[3] - (X)o[0] * o[5] ),
			F( (X)o[0] * o[4] - (X)o[3] * o[1] ) };
		const X dot = ( (X)o[7] * c[1] + (X)o[6] * c[0] ) + (X)o[8] * c[2];
		v.tangent[3] = dot < 0.0 || dot == 0.0 ? -1.0f : 1.0f;
	}
}

bool jaTerrainTrace::Build( const jaMesh &mesh, int gridSize, const byte *color ) {
	built = false;
	verts.Clear();
	planes.Clear();
	grid.Clear();
	entryTri.Clear();
	entryNext.Clear();
	const int numTris = mesh.verts.Num() / 3;
	if ( numTris <= 0 ) {
		return false;
	}
	verts.SetNum( numTris * 3 );
	for ( int i = 0; i < numTris * 3; i++ ) {
		const jaMeshVert &m = mesh.verts[i];
		jaTraceVert &v = verts[i];
		memset( &v, 0, sizeof( v ) );
		v.xyz = m.xyz;
		v.normal = m.normal;
		for ( int k = 0; k < 4; k++ ) {
			v.tangent[k] = m.tangent[k];
			v.color[k] = color ? color[k] : 255;
		}
		v.st = m.st;
	}

	DeriveTangents( mesh );

	int n = gridSize;
	if ( ( n & ( n - 1 ) ) != 0 || n <= 0 ) {
		int m = n - 1;
		m |= m >> 1;
		m |= m >> 2;
		m |= m >> 4;
		m |= m >> 8;
		m |= m >> 16;
		n = ( m + 1 ) >> 1;
	}
	size = n;

	for ( int a = 0; a < 3; a++ ) {
		meshMins[a] = idMath::INFINITY;
		meshMaxs[a] = -idMath::INFINITY;
	}
	for ( int i = 0; i < verts.Num(); i++ ) {
		for ( int a = 0; a < 3; a++ ) {
			meshMins[a] = Min( meshMins[a], verts[i].xyz[a] );
			meshMaxs[a] = Max( meshMaxs[a], verts[i].xyz[a] );
		}
	}
	for ( int a = 0; a < 3; a++ ) {
		mins[a] = F( (X)meshMins[a] - 64.0 );
		maxs[a] = F( (X)meshMaxs[a] + 64.0 );
	}

	planes.SetNum( numTris * 4 );
	for ( int t = 0; t < numTris; t++ ) {
		const idVec3 &a = verts[t * 3 + 0].xyz, &b = verts[t * 3 + 1].xyz, &c = verts[t * 3 + 2].xyz;
		const float d0[3] = { F( (X)b.x - a.x ), F( (X)b.y - a.y ), F( (X)b.z - a.z ) };
		const float d1[3] = { F( (X)c.x - a.x ), F( (X)c.y - a.y ), F( (X)c.z - a.z ) };
		float nx = F( (X)d1[1] * d0[2] - (X)d1[2] * d0[1] );
		float ny = F( (X)d1[2] * d0[0] - (X)d1[0] * d0[2] );
		float nz = F( (X)d1[0] * d0[1] - (X)d1[1] * d0[0] );
		const float sq = F( ( (X)nx * nx + (X)ny * ny ) + (X)nz * nz );
		const float r = RSqrt( sq );
		nx = F( (X)nx * r );
		ny = F( (X)ny * r );
		nz = F( (X)nz * r );
		float *p = &planes[t * 4];
		p[0] = nx;
		p[1] = ny;
		p[2] = nz;
		p[3] = -F( ( (X)nx * a.x + (X)ny * a.y ) + (X)nz * a.z );
	}

	for ( int a = 0; a < 3; a++ ) {
		const float cs = F( ( (X)maxs[a] - mins[a] ) / size );
		cellSize[a] = cs;
		if ( !( cs > 0.0f ) ) {
			JA_Warning( "ja: CreateTriHash: bad bounds: (%f %f %f) to (%f %f %f)", mins[0], mins[1], mins[2], maxs[0], maxs[1], maxs[2] );
			return false;
		}
		invCellSize[a] = F( 1.0 / cs );
	}
	grid.SetNum( size * size * size );
	for ( int i = 0; i < grid.Num(); i++ ) {
		grid[i] = -1;
	}
	const X eps = 0.0010000000474974513;
	for ( int t = 0; t < numTris; t++ ) {
		float tmin[3], tmax[3];
		for ( int a = 0; a < 3; a++ ) {
			tmin[a] = 1e30f;
			tmax[a] = -1e30f;
		}
		for ( int k = 0; k < 3; k++ ) {
			const idVec3 &p = verts[t * 3 + k].xyz;
			for ( int a = 0; a < 3; a++ ) {
				tmin[a] = tmin[a] < p[a] ? tmin[a] : p[a];
				tmax[a] = p[a] > tmax[a] ? p[a] : tmax[a];
			}
		}
		int lo[3], hi[3];
		for ( int a = 0; a < 3; a++ ) {
			lo[a] = (int)F( ( ( (X)tmin[a] - mins[a] ) - eps ) * invCellSize[a] );
			if ( lo[a] < 0 ) {
				lo[a] = 0;
			} else if ( lo[a] >= size ) {
				lo[a] = size - 1;
			}
			hi[a] = (int)F( ( ( (X)tmax[a] - mins[a] ) + eps ) * invCellSize[a] );
			if ( hi[a] < 0 ) {
				hi[a] = 0;
			} else if ( hi[a] >= size ) {
				hi[a] = size - 1;
			}
		}
		for ( int x = lo[0]; x <= hi[0]; x++ ) {
			for ( int y = lo[1]; y <= hi[1]; y++ ) {
				for ( int z = lo[2]; z <= hi[2]; z++ ) {
					int &cell = grid[ ( x * size + y ) * size + z ];
					entryTri.Append( t );
					entryNext.Append( cell );
					cell = entryTri.Num() - 1;
				}
			}
		}
	}
	built = true;
	return true;
}

bool jaTerrainTrace::Trace( const idVec3 &start, const idVec3 &end, jaTraceVert &out ) const {
	memset( &out, 0, sizeof( out ) );
	if ( !built ) {
		return false;
	}
	const float s[3] = { start.x, start.y, start.z };
	const float d[3] = { F( (X)end.x - start.x ), F( (X)end.y - start.y ), F( (X)end.z - start.z ) };
	float n[3] = { d[0], d[1], d[2] };
	float L;
	const float len = Length3( d[0], d[1], d[2] );
	if ( !( 1.1920929e-07f > len ) ) {
		const float inv = F( 1.0 / len );
		n[0] = F( (X)d[0] * inv );
		n[1] = F( (X)d[1] * inv );
		n[2] = F( (X)d[2] * inv );
		L = len;
	} else {
		L = 0.0f;
	}
	float best = L;
	float idir[3];
	for ( int a = 0; a < 3; a++ ) {
		idir[a] = n[a] != 0.0f ? F( 1.0 / n[a] ) : 1.0f;
	}
	const float stepsF = F( ( ( (X)F( fabs( n[0] ) ) * invCellSize[0] + (X)F( fabs( n[1] ) ) * invCellSize[1] ) + (X)F( fabs( n[2] ) ) * invCellSize[2] ) * L );
	const unsigned int maxSteps = (unsigned int)( (int)stepsF + 1 );
	int cell[3];
	for ( int a = 0; a < 3; a++ ) {
		const float rel = F( (X)s[a] - mins[a] );
		const float sc = F( (X)invCellSize[a] * rel );
		cell[a] = (int)F( floor( (X)sc ) );
	}
	float tb = 0.0f;
	int axis = 0;
	bool entered = false;
	const X epsDot = 9.999999747378752e-05;
	const float epsEdge = -0.0010000000474974513f;
	const X epsSum = 1.100000023841858;

	for ( unsigned int step = 0; step < maxSteps; ) {
		if ( ( cell[0] | cell[1] | cell[2] ) & ~( size - 1 ) ) {
			if ( entered ) {
				break;
			}
		} else {
			entered = true;
			if ( !( L < best || L == best ) ) {
				const X v = (X)idir[axis] * tb;
				if ( !( v < best || v == best ) ) {
					break;
				}
			}
			for ( int e = grid[ ( cell[0] * size + cell[1] ) * size + cell[2] ]; e != -1; e = entryNext[e] ) {
				const int tri = entryTri[e];
				const float *pl = &planes[ tri * 4 ];
				const float dn = F( ( (X)pl[1] * n[1] + (X)pl[0] * n[0] ) + (X)n[2] * pl[2] );
				const float negdn = -dn;
				if ( negdn < epsDot || negdn == epsDot ) {
					continue;
				}
				const float dist = F( ( ( (X)pl[0] * s[0] + (X)s[1] * pl[1] ) + (X)s[2] * pl[2] ) + pl[3] );
				const float lim = F( (X)negdn * L );
				if ( lim < dist || lim == dist ) {
					continue;
				}
				const jaTraceVert &v0 = verts[ tri * 3 + 0 ], &v1 = verts[ tri * 3 + 1 ], &v2 = verts[ tri * 3 + 2 ];
				const float e1[3] = { F( (X)v0.xyz.x - s[0] ), F( (X)v0.xyz.y - s[1] ), F( (X)v0.xyz.z - s[2] ) };
				const float e2[3] = { F( (X)v1.xyz.x - s[0] ), F( (X)v1.xyz.y - s[1] ), F( (X)v1.xyz.z - s[2] ) };
				float c[3];
				c[0] = F( (X)e2[2] * e1[1] - (X)e2[1] * e1[2] );
				c[1] = F( (X)e1[2] * e2[0] - (X)e2[2] * e1[0] );
				c[2] = F( (X)e2[1] * e1[0] - (X)e1[1] * e2[0] );
				if ( F( ( (X)c[0] * n[0] + (X)c[1] * n[1] ) + (X)c[2] * n[2] ) < epsEdge ) {
					continue;
				}
				const float e3[3] = { F( (X)v2.xyz.x - s[0] ), F( (X)v2.xyz.y - s[1] ), F( (X)v2.xyz.z - s[2] ) };
				c[0] = F( (X)e3[2] * e2[1] - (X)e3[1] * e2[2] );
				c[1] = F( (X)e2[2] * e3[0] - (X)e3[2] * e2[0] );
				c[2] = F( (X)e3[1] * e2[0] - (X)e2[1] * e3[0] );
				if ( F( ( (X)c[0] * n[0] + (X)c[1] * n[1] ) + (X)c[2] * n[2] ) < epsEdge ) {
					continue;
				}
				c[0] = F( (X)e3[1] * e1[2] - (X)e3[2] * e1[1] );
				c[1] = F( (X)e3[2] * e1[0] - (X)e1[2] * e3[0] );
				c[2] = F( (X)e1[1] * e3[0] - (X)e3[1] * e1[0] );
				if ( F( ( (X)c[0] * n[0] + (X)c[1] * n[1] ) + (X)c[2] * n[2] ) < epsEdge ) {
					continue;
				}
				const float t = F( (X)dist / negdn );
				float hit[3];
				for ( int a = 0; a < 3; a++ ) {
					hit[a] = F( (X)F( (X)n[a] * t ) + s[a] );
				}
				const float A[3] = { F( (X)v1.xyz.x - v0.xyz.x ), F( (X)v1.xyz.y - v0.xyz.y ), F( (X)v1.xyz.z - v0.xyz.z ) };
				const float B[3] = { F( (X)v2.xyz.x - v0.xyz.x ), F( (X)v2.xyz.y - v0.xyz.y ), F( (X)v2.xyz.z - v0.xyz.z ) };
				float N[3];
				Cross( A, B, N );
				const float area = F( (X)Length3( N[0], N[1], N[2] ) * 0.5 );
				const float invArea = F( 1.0 / area );
				const float P[3] = { F( (X)v1.xyz.x - hit[0] ), F( (X)v1.xyz.y - hit[1] ), F( (X)v1.xyz.z - hit[2] ) };
				const float Q[3] = { F( (X)v2.xyz.x - hit[0] ), F( (X)v2.xyz.y - hit[1] ), F( (X)v2.xyz.z - hit[2] ) };
				Cross( P, Q, N );
				const float w0 = F( (X)F( (X)Length3( N[0], N[1], N[2] ) * 0.5 ) * invArea );
				const float R[3] = { F( (X)hit[0] - v0.xyz.x ), F( (X)hit[1] - v0.xyz.y ), F( (X)hit[2] - v0.xyz.z ) };
				Cross( R, B, N );
				const float w1 = F( (X)F( (X)Length3( N[0], N[1], N[2] ) * 0.5 ) * invArea );
				Cross( A, R, N );
				const float w2 = F( (X)F( (X)Length3( N[0], N[1], N[2] ) * 0.5 ) * invArea );
				if ( ( (X)w0 + w1 ) + w2 > epsSum ) {
					continue;
				}
				out.xyz.Set( hit[0], hit[1], hit[2] );
				out.st.x = F( ( (X)v1.st.x * w1 + (X)v0.st.x * w0 ) + (X)v2.st.x * w2 );
				out.st.y = F( ( (X)v1.st.y * w1 + (X)v0.st.y * w0 ) + (X)v2.st.y * w2 );
				for ( int a = 0; a < 3; a++ ) {
					out.normal[a] = F( ( (X)v1.normal[a] * w1 + (X)v0.normal[a] * w0 ) + (X)v2.normal[a] * w2 );
				}
				const float nl = Length3( out.normal.x, out.normal.y, out.normal.z );
				if ( !( 1.1920929e-07f > nl ) ) {
					const float inv = F( 1.0 / nl );
					out.normal.x = F( (X)inv * out.normal.x );
					out.normal.y = F( (X)inv * out.normal.y );
					out.normal.z = F( (X)inv * out.normal.z );
				}
				for ( int k = 0; k < 4; k++ ) {
					out.tangent[k] = F( ( (X)v1.tangent[k] * w1 + (X)v0.tangent[k] * w0 ) + (X)v2.tangent[k] * w2 );
				}
				for ( int k = 0; k < 4; k++ ) {
					const float cf = F( ( (X)v1.color[k] * w1 + (X)v0.color[k] * w0 ) + (X)v2.color[k] * w2 );
					int ci = (int)lrintf( cf );
					out.color[k] = (byte)( ci < 0 ? 0 : ( ci > 255 ? 255 : ci ) );
				}
				best = t;
			}
		}
		const int sg[3] = { SignBit( n[0] ), SignBit( n[1] ), SignBit( n[2] ) };
		float bnd[3];
		for ( int a = 0; a < 3; a++ ) {
			bnd[a] = F( ( (X)( cell[a] + ( sg[a] ^ 1 ) ) * cellSize[a] + mins[a] ) - s[a] );
		}
		step++;
		const float c0 = F( (X)bnd[1] * n[0] - (X)bnd[0] * n[1] );
		const float c1 = F( (X)bnd[2] * n[0] - (X)bnd[0] * n[2] );
		const float c2 = F( (X)bnd[2] * n[1] - (X)bnd[1] * n[2] );
		const int s0 = SignBit( c0 ) ^ sg[1] ^ sg[0];
		const int s1 = SignBit( c1 ) ^ sg[2] ^ sg[0];
		const int s2 = SignBit( c2 ) ^ sg[2] ^ sg[1];
		axis = ( ( s2 & s1 ) << 1 ) | ( ( s2 ^ 1 ) & s0 );
		cell[axis] += 1 - 2 * sg[axis];
		tb = bnd[axis];
	}
	const float nl = Length3( out.normal.x, out.normal.y, out.normal.z );
	if ( !( 1.1920929e-07f > nl ) ) {
		const float inv = F( 1.0 / nl );
		out.normal.x = F( (X)out.normal.x * inv );
		out.normal.y = F( (X)out.normal.y * inv );
		out.normal.z = F( (X)out.normal.z * inv );
	}
	return L > best;
}

idVec3 JA_RoadUp( const idVec3 up[4], float t ) {
	const float s = t;
	const float s2 = F( (X)s * s );
	const float s3 = F( (X)s2 * s );
	const float w0 = F( 3.0 * s2 - s3 - 3.0 * s + 1.0 );
	const float w1 = F( 3.0 * s3 - 6.0 * s2 + 3.0 * s );
	const float w2 = F( 3.0 * s2 - 3.0 * s3 );
	const float w3 = s3;
	idVec3 r;
	for ( int c = 0; c < 3; c++ ) {
		float acc = F( (X)F( (X)up[0][c] * w0 ) + F( (X)up[1][c] * w1 ) );
		acc = F( (X)acc + F( (X)up[2][c] * w2 ) );
		r[c] = F( (X)acc + F( (X)up[3][c] * w3 ) );
	}
	return r;
}

void JA_RoadRay( const idVec3 &p, const idVec3 &up, idVec3 &start, idVec3 &end ) {
	for ( int c = 0; c < 3; c++ ) {
		const float d = F( (X)up[c] * 5120.0 );
		start[c] = F( (X)p[c] + d );
		end[c] = F( (X)p[c] - d );
	}
}

idVec3 JA_RoadMegaXY( const jaTerrainTrace &trace, const idVec2 &st ) {
	idVec3 r;
	r.x = F( (X)trace.meshMins[0] + (X)F( (X)trace.meshMaxs[0] - trace.meshMins[0] ) * st.x );
	r.y = F( (X)trace.meshMins[1] + (X)F( (X)trace.meshMaxs[1] - trace.meshMins[1] ) * st.y );
	r.z = 0.0f;
	return r;
}

bool JA_LWOSurfaceColor( const char *path, byte color[4] ) {
	color[0] = color[1] = color[2] = color[3] = 255;
	byte *buf;
	const int len = fileSystem->ReadFile( path, (void **)&buf );
	if ( len < 12 ) {
		return false;
	}
	bool found = false;
	int pos = 12;
	while ( !found && pos + 8 <= len ) {
		const int size = ( buf[pos + 4] << 24 ) | ( buf[pos + 5] << 16 ) | ( buf[pos + 6] << 8 ) | buf[pos + 7];
		const int end = Min( len, pos + 8 + size );
		if ( !memcmp( buf + pos, "SURF", 4 ) ) {
			int p = pos + 8;
			for ( int k = 0; k < 2; k++ ) {
				const int start = p;
				while ( p < end && buf[p] ) {
					p++;
				}
				p++;
				if ( ( p - start ) & 1 ) {
					p++;
				}
			}
			while ( p + 6 <= end ) {
				const int sub = ( buf[p + 4] << 8 ) | buf[p + 5];
				if ( !memcmp( buf + p, "COLR", 4 ) && p + 18 <= end ) {
					for ( int c = 0; c < 3; c++ ) {
						const int bits = ( buf[p + 6 + c * 4] << 24 ) | ( buf[p + 7 + c * 4] << 16 ) | ( buf[p + 8 + c * 4] << 8 ) | buf[p + 9 + c * 4];
						float f;
						memcpy( &f, &bits, 4 );
						const int v = (int)( f * 255.0f );
						color[c] = (byte)( v < 0 ? 0 : ( v > 255 ? 255 : v ) );
					}
					found = true;
					break;
				}
				p += 6 + sub + ( sub & 1 );
			}
		}
		pos += 8 + size + ( size & 1 );
	}
	fileSystem->FreeFile( buf );
	return found;
}

float JA_TokenFloat( const char *s ) {
	double v = 0.0;
	const char *p = s;
	while ( *p && *p != '.' && *p != 'e' ) {
		v = v * 10.0 + (double)( *p - '0' );
		p++;
	}
	if ( *p == '.' ) {
		p++;
		for ( double m = 0.1f; *p && *p != 'e'; p++ ) {
			v = v + (double)( *p - '0' ) * m;
			m *= 0.1;
		}
	}
	if ( *p == 'e' ) {
		p++;
		bool div = false;
		if ( *p == '-' ) {
			div = true;
			p++;
		} else if ( *p == '+' ) {
			p++;
		}
		int pow = 0;
		for ( ; *p; p++ ) {
			pow = pow * 10 + ( *p - '0' );
		}
		double m = 1.0;
		for ( int i = 0; i < pow; i++ ) {
			m *= 10.0;
		}
		v = div ? v / m : v * m;
	}
	return (float)v;
}

void JA_ControlPointAxes( idVec3 &fwd, idVec3 &left, idVec3 &up ) {
	fwd = Normalized( fwd );
	up = Normalized( idVec3( F( (X)fwd.y * left.z - (X)fwd.z * left.y ),
		F( (X)fwd.z * left.x - (X)fwd.x * left.z ),
		F( (X)fwd.x * left.y - (X)fwd.y * left.x ) ) );
	left = Normalized( idVec3( F( (X)up.y * fwd.z - (X)up.z * fwd.y ),
		F( (X)up.z * fwd.x - (X)up.x * fwd.z ),
		F( (X)up.x * fwd.y - (X)up.y * fwd.x ) ) );
}

namespace {

struct jaTestCP {
	idVec3		pos, fwd, left, up;
	float		width, in, out;
};

void TestColumn( const jaTestCP &p0, const jaTestCP &p1, float offset, idVec3 b[4], idVec3 up[4] ) {
	const idVec3 f0 = Normalized( p0.fwd );
	const idVec3 u0 = Normalized( idVec3( F( (X)f0.y * p0.left.z - (X)f0.z * p0.left.y ),
		F( (X)f0.z * p0.left.x - (X)f0.x * p0.left.z ),
		F( (X)f0.x * p0.left.y - (X)f0.y * p0.left.x ) ) );
	const idVec3 l0 = Normalized( idVec3( F( (X)u0.y * f0.z - (X)u0.z * f0.y ),
		F( (X)u0.z * f0.x - (X)u0.x * f0.z ),
		F( (X)u0.x * f0.y - (X)u0.y * f0.x ) ) );
	const float x0 = F( (X)p0.width * 0.5 * offset );
	const float x1 = F( (X)p1.width * 0.5 * offset );
	for ( int c = 0; c < 3; c++ ) {
		b[0][c] = p0.pos[c] - l0[c] * x0;
		b[1][c] = b[0][c] + f0[c] * p0.out;
		b[3][c] = p1.pos[c] - p1.left[c] * x1;
		b[2][c] = b[3][c] - p1.fwd[c] * p1.in;
	}
	up[0] = up[1] = u0;
	up[2] = up[3] = p1.up;
}

idVec3 TestPos( const idVec3 b[4], float t ) {
	const float s = t;
	const float s2 = s * s;
	const float s3 = s2 * s;
	const float w0 = F( 3.0 * s2 - s3 - 3.0 * s + 1.0 );
	const float w1 = F( 3.0 * s3 - 6.0 * s2 + 3.0 * s );
	const float w2 = F( 3.0 * s2 - 3.0 * s3 );
	const float w3 = s3;
	idVec3 r;
	for ( int c = 0; c < 3; c++ ) {
		r[c] = ( ( w0 * b[0][c] + w1 * b[1][c] ) + w2 * b[2][c] ) + w3 * b[3][c];
	}
	return r;
}

}

void JA_TraceTest_f( const idCmdArgs &args ) {
	if ( args.Argc() < 4 ) {
		common->Printf( "usage: jaTraceTest <mesh.lwo> <in.txt> <out.bin>\n" );
		return;
	}
	jaMesh mesh;
	if ( !mesh.LoadLWO( args.Argv( 1 ) ) ) {
		return;
	}
	mesh.EngineOrder();
	byte color[4];
	JA_LWOSurfaceColor( args.Argv( 1 ), color );
	jaTerrainTrace trace;
	if ( !trace.Build( mesh, 128, color ) ) {
		return;
	}
	char *text;
	if ( fileSystem->ReadFile( args.Argv( 2 ), (void **)&text ) <= 0 ) {
		JA_Warning( "ja: couldn't read %s", args.Argv( 2 ) );
		return;
	}
	idList<float> nums;
	for ( const char *p = text; *p; ) {
		bool neg = false;
		if ( *p == '-' ) {
			neg = true;
			p++;
		}
		if ( !( *p >= '0' && *p <= '9' ) ) {
			p++;
			continue;
		}
		const char *b = p;
		while ( ( *p >= '0' && *p <= '9' ) || *p == '.' ) {
			p++;
		}
		const idStr tok( b, 0, p - b );
		const float f = JA_TokenFloat( tok.c_str() );
		nums.Append( neg ? -f : f );
	}
	fileSystem->FreeFile( text );
	if ( nums.Num() < 2 + 30 ) {
		JA_Warning( "ja: jaTraceTest: not enough numbers" );
		return;
	}
	const float offX = nums[0], offY = nums[1];
	idList<jaTestCP> cps;
	for ( int i = 2; i + 15 <= nums.Num(); i += 15 ) {
		jaTestCP cp;
		cp.pos.Set( nums[i], nums[i + 1], nums[i + 2] );
		cp.fwd.Set( nums[i + 3], nums[i + 4], nums[i + 5] );
		cp.left.Set( nums[i + 6], nums[i + 7], nums[i + 8] );
		cp.up.Set( nums[i + 9], nums[i + 10], nums[i + 11] );
		JA_ControlPointAxes( cp.fwd, cp.left, cp.up );
		cp.width = nums[i + 12];
		cp.in = nums[i + 13];
		cp.out = nums[i + 14];
		cps.Append( cp );
	}
	idList<jaTraceVert> outVerts;
	int hits = 0;
	for ( int sg = 0; sg + 1 < cps.Num(); sg++ ) {
		idVec3 b[4][4], up[4][4];
		for ( int k = 0; k < 4; k++ ) {
			const float o = F( ( (X)offY - offX ) / 3 * k + offX );
			TestColumn( cps[sg], cps[sg + 1], o, b[k], up[k] );
		}
		for ( int r = 0; r <= 32; r++ ) {
			const float t = F( r * 0.03125 );
			for ( int k = 0; k < 4; k++ ) {
				const idVec3 p = TestPos( b[k], t );
				const idVec3 u = JA_RoadUp( up[k], t );
				idVec3 start, end;
				JA_RoadRay( p, u, start, end );
				jaTraceVert v;
				if ( trace.Trace( start, end, v ) ) {
					hits++;
				} else {
					memset( &v, 0, sizeof( v ) );
					v.xyz = p;
				}
				v.xyz = JA_RoadMegaXY( trace, v.st );
				outVerts.Append( v );
			}
		}
	}
	fileSystem->WriteFile( args.Argv( 3 ), outVerts.Ptr(), outVerts.Num() * sizeof( jaTraceVert ) );
	JA_Printf( "jaTraceTest: %d vertices, %d hits -> %s\n", outVerts.Num(), hits, args.Argv( 3 ) );
}

void JA_TangentTest_f( const idCmdArgs &args ) {
	if ( args.Argc() < 4 ) {
		common->Printf( "usage: jaTangentTest <verts.bin> <indexes.bin> <out.bin>\n" );
		return;
	}
	void *vb, *ib;
	const int vlen = fileSystem->ReadFile( args.Argv( 1 ), &vb );
	const int ilen = fileSystem->ReadFile( args.Argv( 2 ), &ib );
	if ( vlen < 64 || ilen < 12 ) {
		JA_Warning( "ja: jaTangentTest: couldn't read the inputs" );
		return;
	}
	idList<jaTraceVert> v;
	v.SetNum( vlen / 64 );
	memcpy( v.Ptr(), vb, v.Num() * 64 );
	idList<int> idx;
	idx.SetNum( ilen / 4 );
	memcpy( idx.Ptr(), ib, idx.Num() * 4 );
	fileSystem->FreeFile( vb );
	fileSystem->FreeFile( ib );
	for ( int i = 0; i < v.Num(); i++ ) {
		v[i].normal.Zero();
		for ( int k = 0; k < 4; k++ ) {
			v[i].tangent[k] = 0.0f;
		}
	}
	JA_DeriveTangents( v.Ptr(), v.Num(), idx.Ptr(), idx.Num() );
	fileSystem->WriteFile( args.Argv( 3 ), v.Ptr(), v.Num() * 64 );
	JA_Printf( "jaTangentTest: %d vertices -> %s\n", v.Num(), args.Argv( 3 ) );
}
