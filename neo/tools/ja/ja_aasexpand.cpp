#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aassurf.h"
#include "tools/ja/ja_aasfix.h"
#include "tools/ja/ja_aasexpand.h"
#include "tools/ja/ja_aaslog.h"
#include <math.h>
#include <thread>
#include <mutex>
#include <condition_variable>

struct jaAASGeomPlane {
	float			p[4];
	int				flags;
};

struct jaAASGeomBrush {
	float			bounds[6];
	idList<jaAASGeomPlane> planes;
};

struct jaAASCellGeom {
	idStr			name;
	int				cellIndex;
	float			cellSize;
	float			bbox[6];
	float			unused0[4];
	float			bounds[6];
	float			unused1[3];
	idList<jaAASGeomBrush> brushes;
	idList<idVec3>	verts;
	idList<int>		indexes;
};

static bool JA_AASReadCellGeom( const char *path, jaAASCellGeom &geom ) {
	idFile *f = fileSystem->OpenFileRead( path );
	if ( !f ) {
		return false;
	}
	int magic, version, crc;
	f->ReadInt( magic );
	f->ReadInt( version );
	f->ReadInt( crc );
	if ( magic != 0x4d4f4547 || version != 1 ) {
		fileSystem->CloseFile( f );
		return false;
	}
	f->ReadString( geom.name );
	f->ReadInt( geom.cellIndex );
	f->ReadFloat( geom.cellSize );
	for ( int i = 0; i < 6; i++ ) {
		f->ReadFloat( geom.bbox[i] );
	}
	for ( int i = 0; i < 4; i++ ) {
		f->ReadFloat( geom.unused0[i] );
	}
	for ( int i = 0; i < 6; i++ ) {
		f->ReadFloat( geom.bounds[i] );
	}
	for ( int i = 0; i < 3; i++ ) {
		f->ReadFloat( geom.unused1[i] );
	}
	int num;
	f->ReadInt( num );
	geom.brushes.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		jaAASGeomBrush &b = geom.brushes[i];
		for ( int k = 0; k < 6; k++ ) {
			f->ReadFloat( b.bounds[k] );
		}
		int np;
		f->ReadInt( np );
		b.planes.SetNum( np );
		for ( int k = 0; k < np; k++ ) {
			for ( int j = 0; j < 4; j++ ) {
				f->ReadFloat( b.planes[k].p[j] );
			}
			f->ReadInt( b.planes[k].flags );
		}
	}
	f->ReadInt( num );
	geom.verts.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		f->ReadFloat( geom.verts[i].x );
		f->ReadFloat( geom.verts[i].y );
		f->ReadFloat( geom.verts[i].z );
	}
	f->ReadInt( num );
	geom.indexes.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		f->ReadInt( geom.indexes[i] );
	}
	fileSystem->CloseFile( f );
	return true;
}

struct jaAASStalePatch {
	int				offset;
	int				stale;
};

static void JA_AASWriteCellSurfData( idFile *f, const idList<jaAASSurface *> &surfaces, idList<jaAASStalePatch> *patches ) {
	unsigned int crc = 0;
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		crc ^= surfaces[i]->Checksum();
	}
	f->WriteInt( 0x46525553 );
	f->WriteInt( 1 );
	f->WriteInt( (int)crc );
	f->WriteInt( surfaces.Num() );
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		surfaces[i]->Write( f );
		if ( patches != NULL && surfaces[i]->boundsStale >= 0 ) {
			jaAASStalePatch &p = patches->Alloc();
			p.offset = f->Tell() - (int)sizeof( surfaces[i]->bounds ) - 6;
			p.stale = surfaces[i]->boundsStale;
		}
	}
}

static bool JA_AASWriteCellSurf( const char *path, const idList<jaAASSurface *> &surfaces ) {
	idFile *f = fileSystem->OpenFileWrite( path );
	if ( !f ) {
		return false;
	}
	JA_AASWriteCellSurfData( f, surfaces, NULL );
	fileSystem->CloseFile( f );
	return true;
}

bool JA_AASReadCellSurf( const char *path, idList<jaAASSurface *> &surfaces ) {
	idFile *f = fileSystem->OpenFileRead( path );
	if ( !f ) {
		return false;
	}
	int magic, version, crc, num;
	f->ReadInt( magic );
	f->ReadInt( version );
	f->ReadInt( crc );
	f->ReadInt( num );
	bool ok = magic == 0x46525553 && version == 1 && num >= 0;
	for ( int i = 0; ok && i < num; i++ ) {
		jaAASSurface *s = new jaAASSurface();
		ok = s->Read( f );
		surfaces.Append( s );
	}
	fileSystem->CloseFile( f );
	return ok;
}

class jaAASWinding {
public:
	int				numPoints;
	float			p[64][3];

	void			BaseForPlane( const float normal[3], float dist, float maxCoord );
	bool			ClipInPlace( const float plane[4], float epsilon, bool keepOn );
	bool			IsHuge( float maxCoord ) const;
};

void jaAASWinding::BaseForPlane( const float normal[3], float dist, float maxCoord ) {
	float left[2];
	float d = (float)( (double)normal[0] * normal[0] + (double)normal[1] * normal[1] );
	if ( d == 0.0f ) {
		left[0] = 1.0f;
		left[1] = 0.0f;
	} else {
		float inv = (float)( 1.0 / (float)sqrt( (double)d ) );
		left[0] = inv * -normal[1];
		left[1] = inv * normal[0];
	}
	float up[3] = { maxCoord * left[0], maxCoord * left[1], maxCoord * 0.0f };
	float down[3];
	down[0] = (float)( (double)left[1] * normal[2] - (double)normal[1] * 0.0f ) * maxCoord;
	down[1] = (float)( (double)normal[0] * 0.0f - (double)left[0] * normal[2] ) * maxCoord;
	down[2] = maxCoord * (float)( (double)normal[1] * left[0] - (double)normal[0] * left[1] );
	float org[3] = { dist * normal[0], normal[1] * dist, dist * normal[2] };
	float om[3], op[3];
	for ( int i = 0; i < 3; i++ ) {
		om[i] = org[i] - down[i];
		op[i] = org[i] + down[i];
	}
	numPoints = 4;
	for ( int i = 0; i < 3; i++ ) {
		p[0][i] = up[i] + om[i];
		p[1][i] = op[i] + up[i];
		p[2][i] = op[i] - up[i];
		p[3][i] = om[i] - up[i];
	}
}

bool jaAASWinding::ClipInPlace( const float plane[4], float epsilon, bool keepOn ) {
	double dists[68];
	unsigned char sides[68];
	int counts[3] = { 0, 0, 0 };
	float negEps = -epsilon;
	for ( int i = 0; i < numPoints; i++ ) {
		float d = (float)( ( ( (double)p[i][0] * plane[0] + (double)p[i][1] * plane[1] ) + (double)p[i][2] * plane[2] ) + plane[3] );
		dists[i] = d;
		float a = negEps - d;
		float b = epsilon - d;
		int na = ( a < 0.0f || ( a == 0.0f && signbit( a ) ) ) ? 0 : 1;
		int nb = ( b < 0.0f || ( b == 0.0f && signbit( b ) ) ) ? 0 : 1;
		sides[i] = (unsigned char)( ( ( na ^ nb ) << 1 ) | na );
		counts[sides[i]]++;
	}
	sides[numPoints] = sides[0];
	dists[numPoints] = dists[0];
	if ( keepOn ) {
		if ( counts[0] == 0 ) {
			if ( counts[1] == 0 ) {
				return true;
			}
			numPoints = 0;
			return false;
		}
	} else if ( counts[0] == 0 ) {
		numPoints = 0;
		return false;
	}
	if ( counts[1] == 0 ) {
		return true;
	}
	float out[68][3];
	int n = 0;
	for ( int i = 0; i < numPoints; i++ ) {
		const float *p1 = p[i];
		if ( sides[i] == 2 ) {
			memcpy( out[n++], p1, sizeof( float ) * 3 );
			continue;
		}
		if ( sides[i] == 0 ) {
			memcpy( out[n++], p1, sizeof( float ) * 3 );
		}
		if ( sides[i + 1] == 2 || sides[i + 1] == sides[i] ) {
			continue;
		}
		const float *p2 = p[( i + 1 ) % numPoints];
		const float *from = sides[i] == 0 ? p1 : p2;
		const float *to = sides[i] == 0 ? p2 : p1;
		double t = sides[i] == 0 ? dists[i] / ( dists[i] - dists[i + 1] ) : dists[i + 1] / ( dists[i + 1] - dists[i] );
		for ( int k = 0; k < 3; k++ ) {
			if ( plane[k] == 1.0f ) {
				out[n][k] = -plane[3];
			} else if ( plane[k] == -1.0f ) {
				out[n][k] = plane[3];
			} else {
				out[n][k] = (float)( ( (double)to[k] - from[k] ) * t + from[k] );
			}
		}
		n++;
	}
	numPoints = n;
	memcpy( p, out, n * sizeof( float ) * 3 );
	return true;
}

bool jaAASWinding::IsHuge( float maxCoord ) const {
	for ( int i = 0; i < numPoints; i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			if ( p[i][j] <= -maxCoord || p[i][j] >= maxCoord ) {
				return true;
			}
		}
	}
	return false;
}

static void JA_AASSpreadBevelFlags( jaAASSurface &s, int bevelFlag ) {
	idList<int> group;
	for ( int t = 0; t < s.indexes.Num() / 3; t++ ) {
		if ( !( s.triInfo[t].flags & bevelFlag ) ) {
			continue;
		}
		int common = -1;
		group.SetNum( 0, false );
		group.Append( t );
		s.triInfo[t].flags &= ~bevelFlag;
		for ( int g = 0; g < group.Num(); g++ ) {
			for ( int j = 0; j < 3; j++ ) {
				int e = s.edgeIndexes[group[g] * 3 + j];
				int nt = s.edges[s.AbsEdge( e )].tris[e < 0 ? 0 : 1] / 3;
				int f = s.triInfo[nt].flags;
				if ( !( f & bevelFlag ) ) {
					common &= f;
				} else {
					group.Append( nt );
					s.triInfo[nt].flags &= ~bevelFlag;
				}
			}
		}
		for ( int g = 0; g < group.Num(); g++ ) {
			s.triInfo[group[g]].flags = common;
		}
	}
}

bool JA_AASBrushSurface( jaAASSurface &s, const float *planes, const int *flags, int numPlanes, const float bbox[6], float epsilon ) {
	float bounds[6] = { 1e30f, 1e30f, 1e30f, -1e30f, -1e30f, -1e30f };
	idList<jaAASWinding> windings;
	windings.SetNum( numPlanes );
	for ( int i = 0; i < numPlanes; i++ ) {
		jaAASWinding &w = windings[i];
		const float *pl = planes + i * 4;
		w.BaseForPlane( pl, -pl[3], 131072.0f );
		for ( int j = 0; j < numPlanes; j++ ) {
			if ( j != i && !w.ClipInPlace( planes + j * 4, epsilon, true ) ) {
				break;
			}
		}
		if ( w.IsHuge( 131072.0f ) ) {
			return false;
		}
		for ( int k = 0; k < w.numPoints; k++ ) {
			for ( int j = 0; j < 3; j++ ) {
				if ( w.p[k][j] <= bounds[j] ) {
					bounds[j] = w.p[k][j];
				}
				if ( !( w.p[k][j] <= bounds[j + 3] ) ) {
					bounds[j + 3] = w.p[k][j];
				}
			}
		}
	}
	if ( !( bounds[3] >= bounds[0] ) ) {
		return false;
	}
	for ( int i = 0; i < 3; i++ ) {
		bounds[i] = bounds[i] - bbox[i + 3];
		bounds[i + 3] = bounds[i + 3] - bbox[i];
	}
	s.InitBox( bounds, true );
	for ( int i = 0; i < numPlanes; i++ ) {
		const float *pl = planes + i * 4;
		double p[4] = { pl[0], pl[1], pl[2], pl[3] };
		double e[4];
		JA_AASExpandPlane( e, p, bbox );
		s.ClipByPlane( e, epsilon, flags ? flags[i] : 0, false, NULL );
	}
	int bevelFlag = flags ? 8 : 0;
	for ( int i = 0; i < numPlanes; i++ ) {
		const jaAASWinding &w = windings[i];
		for ( int k = 0; k < w.numPoints; k++ ) {
			const float *p0 = w.p[k];
			const float *p1 = w.p[( k + 1 ) % w.numPoints];
			float dir[3] = { p0[0] - p1[0], p0[1] - p1[1], p0[2] - p1[2] };
			for ( int axis = 0; axis < 3; axis++ ) {
				float c[3] = { 0.0f, 0.0f, 0.0f };
				c[axis] = 1.0f;
				double n[4];
				n[0] = (double)c[2] * dir[1] - (double)c[1] * dir[2];
				n[1] = (double)c[0] * dir[2] - (double)dir[0] * c[2];
				n[2] = (double)c[1] * dir[0] - (double)c[0] * dir[1];
				double len = (double)sqrtl( ( (long double)n[0] * n[0] + (long double)n[1] * n[1] ) + (long double)n[2] * n[2] );
				if ( !( len >= (double)1.1920929e-07f ) ) {
					continue;
				}
				long double inv = 1.0L / len;
				long double nx = n[0] * inv;
				long double ny = n[1] * inv;
				long double nz = n[2] * inv;
				n[0] = (double)nx;
				n[1] = (double)ny;
				n[2] = (double)nz;
				long double nd = -( ( (long double)p0[1] * ny + (long double)p0[0] * nx ) + (long double)p0[2] * nz );
				n[3] = (double)nd;
				float mins = 1e30f;
				float maxs = -1e30f;
				for ( int x = 0; x < numPlanes; x++ ) {
					const jaAASWinding &o = windings[x];
					for ( int y = 0; y < o.numPoints; y++ ) {
						float d = (float)( ( ( (long double)o.p[y][1] * ny + (long double)o.p[y][0] * nx ) + (long double)o.p[y][2] * nz ) + nd );
						if ( d < mins ) {
							mins = d;
						}
						if ( maxs < d ) {
							maxs = d;
						}
					}
				}
				double bevel[4];
				if ( mins <= -epsilon ) {
					if ( epsilon <= maxs ) {
						continue;
					}
					bevel[0] = -n[0];
					bevel[1] = -n[1];
					bevel[2] = -n[2];
					bevel[3] = -n[3];
				} else {
					memcpy( bevel, n, sizeof( bevel ) );
				}
				double e[4];
				JA_AASExpandPlane( e, bevel, bbox );
				s.ClipByPlane( e, epsilon, bevelFlag, true, NULL );
			}
		}
	}
	if ( flags ) {
		JA_AASSpreadBevelFlags( s, bevelFlag );
	}
	return true;
}



static float JA_AASLenSqr( const float *a, const float *b ) {
	float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
	return (float)( ( (double)d[0] * d[0] + (double)d[1] * d[1] ) + (double)d[2] * d[2] );
}

static bool JA_AASTriangleSurface( jaAASSurface &s, const float *p1, const float *p2, const float *p3, const float bbox[6], float epsilon ) {
	const float *v[3] = { p1, p2, p3 };
	float mins[3], maxs[3];
	for ( int i = 0; i < 3; i++ ) {
		mins[i] = p2[i] <= p1[i] ? p2[i] : p1[i];
		maxs[i] = p2[i] <= p1[i] ? p1[i] : p2[i];
		if ( p3[i] <= mins[i] ) {
			mins[i] = p3[i];
		}
		if ( !( p3[i] <= maxs[i] ) ) {
			maxs[i] = p3[i];
		}
	}
	float box[6];
	for ( int i = 0; i < 3; i++ ) {
		box[i] = mins[i] - bbox[i + 3];
		box[i + 3] = maxs[i] - bbox[i];
	}
	s.InitBox( box, true );
	float l12 = JA_AASLenSqr( p3, p2 );
	float l20 = JA_AASLenSqr( p1, p3 );
	float l01 = JA_AASLenSqr( p2, p1 );
	int pivot;
	if ( l12 <= l20 ) {
		pivot = l01 < l20 ? 1 : 2;
	} else {
		pivot = l01 < l12 ? 0 : 2;
	}
	const float *p = v[pivot];
	const float *pa = v[( pivot + 1 ) % 3];
	const float *pb = v[( pivot + 2 ) % 3];
	long double a[3], b[3];
	for ( int i = 0; i < 3; i++ ) {
		a[i] = (long double)pa[i] - p[i];
		b[i] = (long double)pb[i] - p[i];
	}
	long double nx[3];
	nx[0] = b[2] * a[1] - b[1] * a[2];
	nx[1] = b[0] * a[2] - b[2] * a[0];
	nx[2] = b[1] * a[0] - b[0] * a[1];
	double n[4] = { (double)nx[0], (double)nx[1], (double)nx[2], 0.0 };
	long double len = (double)sqrtl( ( nx[0] * nx[0] + nx[1] * nx[1] ) + nx[2] * nx[2] );
	if ( len >= (long double)1.1920929e-07f ) {
		long double inv = 1.0L / len;
		for ( int i = 0; i < 3; i++ ) {
			nx[i] = n[i] * inv;
			n[i] = (double)nx[i];
		}
	} else {
		for ( int i = 0; i < 3; i++ ) {
			nx[i] = n[i];
		}
	}
	n[3] = (double)-( ( (long double)p1[1] * nx[1] + (long double)p1[0] * nx[0] ) + (long double)p1[2] * nx[2] );
	double e[4];
	JA_AASExpandPlane( e, n, bbox );
	s.ClipByPlane( e, epsilon, 0, false, NULL );
	double neg[4] = { -n[0], -n[1], -n[2], -n[3] };
	JA_AASExpandPlane( e, neg, bbox );
	s.ClipByPlane( e, epsilon, 0, false, NULL );
	for ( int i = 0; i < 3; i++ ) {
		const float *v0 = v[i];
		const float *v1 = v[( i + 1 ) % 3];
		const float *o = v[( i + 2 ) % 3];
		float dir[3] = { v0[0] - v1[0], v0[1] - v1[1], v0[2] - v1[2] };
		for ( int axis = 0; axis < 3; axis++ ) {
			float c[3] = { 0.0f, 0.0f, 0.0f };
			c[axis] = 1.0f;
			long double bx[3];
			bx[0] = (long double)c[2] * dir[1] - (long double)c[1] * dir[2];
			bx[1] = (long double)c[0] * dir[2] - (long double)dir[0] * c[2];
			bx[2] = (long double)c[1] * dir[0] - (long double)c[0] * dir[1];
			double bn[4] = { (double)bx[0], (double)bx[1], (double)bx[2], 0.0 };
			long double bl = (double)sqrtl( ( bx[0] * bx[0] + bx[1] * bx[1] ) + bx[2] * bx[2] );
			if ( !( bl >= (long double)1.1920929e-07f ) ) {
				continue;
			}
			long double inv = 1.0L / bl;
			for ( int k = 0; k < 3; k++ ) {
				bx[k] = bn[k] * inv;
				bn[k] = (double)bx[k];
			}
			long double bd = -( ( (long double)v0[1] * bx[1] + (long double)v0[0] * bx[0] ) + (long double)v0[2] * bx[2] );
			bn[3] = (double)bd;
			float d = (float)( ( ( (long double)o[1] * bx[1] + (long double)o[0] * bx[0] ) + (long double)o[2] * bx[2] ) + bd );
			double use[4];
			if ( d <= epsilon ) {
				if ( -epsilon <= d ) {
					continue;
				}
				for ( int k = 0; k < 4; k++ ) {
					use[k] = -bn[k];
				}
			} else {
				memcpy( use, bn, sizeof( use ) );
			}
			JA_AASExpandPlane( e, use, bbox );
			s.ClipByPlane( e, epsilon, 0, false, NULL );
		}
	}
	return true;
}

void jaAASGrid::Init( const float b[6], float avg ) {
	memcpy( bounds, b, sizeof( bounds ) );
	for ( int i = 0; i < 3; i++ ) {
		float range = bounds[i + 3] - bounds[i];
		int n = (int)(float)( range / avg );
		if ( n < 2 ) {
			n = 2;
		} else if ( n > 128 ) {
			n = 128;
		}
		dims[i] = n;
		cellSize[i] = (float)( range / n );
		invCellSize[i] = (float)( 1.0 / cellSize[i] );
	}
	numCells = dims[0] * dims[1] * dims[2];
	JA_AASListSetNum( links.items, numCells );
	for ( int i = 0; i < numCells; i++ ) {
		jaAASGridLink &l = links.items[i];
		l.entry = -1;
		l.next = -1;
		l.prev = -1;
		l.nextOfEntry = -1;
	}
	surfaces.Clear();
	stamp = 0;
}

int jaAASGrid::Add( jaAASSurface *s ) {
	if ( !s->boundsValid ) {
		s->CalcBounds();
	}
	int e = entries.Alloc();
	jaAASGridEntry &entry = Entry( e );
	entry.stamp = -1;
	entry.firstLink = -1;
	entry.surf = s;
	entry.listIndex = surfaces.Append( e );
	float lo[3], hi[3];
	for ( int i = 0; i < 3; i++ ) {
		lo[i] = s->bounds[i] - 1.0f;
		hi[i] = s->bounds[i + 3] + 1.0f;
	}
	int imin[3], imax[3];
	for ( int i = 0; i < 3; i++ ) {
		int a = (int)(float)( ( ( (double)lo[i] - bounds[i] ) - (double)0.001f ) * invCellSize[i] );
		if ( a < 0 ) {
			a = 0;
		} else if ( a >= dims[i] ) {
			a = dims[i] - 1;
		}
		imin[i] = a;
		int b = (int)(float)( ( ( (double)hi[i] - bounds[i] ) + (double)0.001f ) * invCellSize[i] );
		if ( b < 0 ) {
			b = 0;
		} else if ( b >= dims[i] ) {
			b = dims[i] - 1;
		}
		imax[i] = b;
	}
	for ( int x = imin[0]; x <= imax[0]; x++ ) {
		for ( int y = imin[1]; y <= imax[1]; y++ ) {
			for ( int z = imin[2]; z <= imax[2]; z++ ) {
				int cell = CellLink( x, y, z );
				int l = links.Alloc();
				jaAASGridLink &link = Link( l );
				link.entry = e;
				link.next = Link( cell ).next;
				link.prev = cell;
				if ( link.next != -1 ) {
					Link( link.next ).prev = l;
				}
				link.nextOfEntry = Entry( e ).firstLink;
				Entry( e ).firstLink = l;
				Link( cell ).next = l;
			}
		}
	}
	return e;
}

void jaAASGrid::Remove( int e ) {
	int l = Entry( e ).firstLink;
	while ( l != -1 ) {
		jaAASGridLink &link = Link( l );
		int next = link.nextOfEntry;
		if ( link.next != -1 ) {
			Link( link.next ).prev = link.prev;
		}
		if ( link.prev != -1 ) {
			Link( link.prev ).next = link.next;
		}
		links.Free( l );
		l = next;
	}
	Entry( e ).firstLink = -1;
	int idx = Entry( e ).listIndex;
	surfaces[idx] = surfaces[surfaces.Num() - 1];
	Entry( surfaces[idx] ).listIndex = idx;
	surfaces.SetNum( surfaces.Num() - 1, false );
	entries.Free( e );
}

void jaAASGridIter::Start( jaAASGrid &grid, int entry ) {
	int l = grid.Entry( entry ).firstLink;
	fwd = grid.Link( l ).next;
	back = grid.Link( l ).prev;
	nextLink = grid.Link( l ).nextOfEntry;
}

int jaAASGridIter::Next( jaAASGrid &grid, int self, int stamp ) {
	while ( 1 ) {
		int cand;
		if ( fwd != -1 ) {
			cand = grid.Link( fwd ).entry;
			fwd = grid.Link( fwd ).next;
		} else if ( back != -1 ) {
			cand = grid.Link( back ).entry;
			back = grid.Link( back ).prev;
		} else {
			if ( nextLink == -1 ) {
				return -1;
			}
			fwd = grid.Link( nextLink ).next;
			back = grid.Link( nextLink ).prev;
			nextLink = grid.Link( nextLink ).nextOfEntry;
			continue;
		}
		if ( cand == -1 || grid.Entry( cand ).stamp == stamp || cand == self ) {
			continue;
		}
		grid.Entry( cand ).stamp = stamp;
		return cand;
	}
}

static int JA_AASBoxPlanesTest( jaAASSurface &box, const jaAASSurface &planes, float epsilon, bool checkInside ) {
	bool inside = true;
	for ( int i = 0; i < planes.planes.Num(); i++ ) {
		if ( !box.boundsValid ) {
			box.CalcBounds();
		}
		const double *pl = planes.planes[i].p;
		const float *b = box.bounds;
		float c[3];
		for ( int k = 0; k < 3; k++ ) {
			float s = b[k] + b[k + 3];
			c[k] = (float)( (double)s * 0.5 );
		}
		double dist = ( ( (double)c[0] * pl[0] + (double)c[1] * pl[1] ) + (double)c[2] * pl[2] ) + pl[3];
		double r = ( fabs( ( (double)b[3] - c[0] ) * pl[0] ) + fabs( ( (double)b[4] - c[1] ) * pl[1] ) ) + fabs( ( (double)b[5] - c[2] ) * pl[2] );
		if ( epsilon < dist - r ) {
			return -1;
		}
		if ( checkInside && -(double)epsilon <= dist + r ) {
			inside = false;
		}
	}
	return checkInside && inside ? 1 : 0;
}

bool JA_AASBoundsOverlap( const jaAASSurface &a, const jaAASSurface &b, float epsilon ) {
	for ( int i = 0; i < 3; i++ ) {
		if ( !( a.bounds[i + 3] >= b.bounds[i] - epsilon ) ) {
			return false;
		}
		if ( !( a.bounds[i] <= b.bounds[i + 3] + epsilon ) ) {
			return false;
		}
	}
	return true;
}

struct jaAASCellExpand {
	jaAASCellGeom	geom;
	float			origin[3];
	idList<jaAASSurface *> surfaces;
	jaAASGrid		grid;

	void			Run();
	void			InitGrid();
	void			BuildSurfaces();
	void			CSG();
	void			FixTJunctions();
	void			FixSurfaces();
	void			ClipToCell();
};

static void JA_AASFreeSurfaces( idList<jaAASSurface *> &list ) {
	for ( int i = 0; i < list.Num(); i++ ) {
		delete list[i];
		list[i] = NULL;
	}
	list.Clear();
}

void jaAASCellExpand::InitGrid() {
	float sum = 0.0f;
	int count = geom.brushes.Num();
	for ( int i = 0; i < geom.brushes.Num(); i++ ) {
		const float *b = geom.brushes[i].bounds;
		sum = (float)( sum + ( (double)b[3] - b[0] ) );
		sum = (float)( sum + ( (double)b[4] - b[1] ) );
		sum = (float)( sum + ( (double)b[5] - b[2] ) );
	}
	for ( int t = 0; t + 2 < geom.indexes.Num(); t += 3 ) {
		float mins[3], maxs[3];
		for ( int k = 0; k < 3; k++ ) {
			mins[k] = maxs[k] = geom.verts[geom.indexes[t]][k];
			for ( int j = 1; j < 3; j++ ) {
				float v = geom.verts[geom.indexes[t + j]][k];
				if ( v < mins[k] ) {
					mins[k] = v;
				}
				if ( v > maxs[k] ) {
					maxs[k] = v;
				}
			}
		}
		for ( int k = 0; k < 3; k++ ) {
			sum = (float)( sum + ( (double)maxs[k] - mins[k] ) );
		}
		count++;
	}
	float avg = 1.0f;
	if ( count != 0 ) {
		avg = (float)( sum / ( count * 3.0 ) );
	}
	float b[6];
	for ( int i = 0; i < 3; i++ ) {
		b[i] = geom.bounds[i] - origin[i];
		b[i + 3] = geom.bounds[i + 3] - origin[i];
	}
	grid.Init( b, avg );
}

void jaAASCellExpand::CSG() {
	idList<jaAASSurface *> fragsA, fragsB, done;
	idList<jaAASLoopRecord> recA, recB;
	bool touchA = false;
	bool touchB = false;
	while ( grid.surfaces.Num() > 0 ) {
		int ea = grid.surfaces[0];
		jaAASSurface *as = grid.Entry( ea ).surf;
		int stamp = grid.stamp++;
		jaAASGridIter it;
		it.Start( grid, ea );
		bool aGone = false;
		while ( !aGone ) {
			int eb = it.Next( grid, ea, stamp );
			if ( eb == -1 ) {
				break;
			}
			jaAASSurface *bs = grid.Entry( eb ).surf;
			if ( !JA_AASBoundsOverlap( *as, *bs, 1.0f ) ) {
				continue;
			}
			int t = JA_AASBoxPlanesTest( *bs, *as, 1.0f, true );
			if ( t == -1 ) {
				continue;
			}
			if ( t == 1 ) {
				grid.Remove( eb );
				delete bs;
				continue;
			}
			t = JA_AASBoxPlanesTest( *as, *bs, 1.0f, true );
			if ( t == -1 ) {
				continue;
			}
			if ( t == 1 ) {
				grid.Remove( ea );
				delete as;
				aGone = true;
				break;
			}
			if ( !as->Subtract( *bs, 1, 0.05f, fragsA, recA, &touchA ) ) {
				if ( recA.Num() ) {
					bs->FixAgainst( *as, recA[0], 1, 0.05f );
					if ( !bs->Subtract( *as, 1, 0.05f, fragsB, recB, &touchB ) ) {
						if ( recB.Num() ) {
							as->FixAgainst( *bs, recB[0], 1, 0.05f );
						}
					} else {
						for ( int i = 0; i < fragsB.Num(); i++ ) {
							as->FixAgainst( *fragsB[i], recB[i], 1, 0.05f );
						}
						JA_AASFreeSurfaces( fragsB );
					}
				}
				continue;
			}
			if ( fragsA.Num() == 0 ) {
				grid.Remove( ea );
				delete as;
				aGone = true;
				break;
			}
			if ( !bs->Subtract( *as, 1, 0.05f, fragsB, recB, &touchB ) ) {
				JA_AASFreeSurfaces( fragsA );
				if ( recB.Num() ) {
					as->FixAgainst( *bs, recB[0], 1, 0.05f );
					if ( !as->Subtract( *bs, 1, 0.05f, fragsA, recA, &touchA ) ) {
						if ( recA.Num() ) {
							bs->FixAgainst( *as, recA[0], 1, 0.05f );
						}
					} else {
						for ( int i = 0; i < fragsA.Num(); i++ ) {
							bs->FixAgainst( *fragsA[i], recA[i], 1, 0.05f );
						}
						JA_AASFreeSurfaces( fragsA );
					}
				}
				continue;
			}
			if ( fragsB.Num() == 0 ) {
				JA_AASFreeSurfaces( fragsA );
				grid.Remove( eb );
				delete bs;
				continue;
			}
			if ( touchA && touchB ) {
				JA_AASFreeSurfaces( fragsA );
				JA_AASFreeSurfaces( fragsB );
				continue;
			}
			if ( fragsB.Num() <= fragsA.Num() ) {
				for ( int i = 0; i < fragsB.Num(); i++ ) {
					as->FixAgainst( *fragsB[i], recB[i], 1, 0.05f );
				}
				JA_AASFreeSurfaces( fragsA );
				grid.Remove( eb );
				delete bs;
				for ( int i = 0; i < fragsB.Num(); i++ ) {
					fragsB[i]->Compact();
					grid.Add( fragsB[i] );
				}
				fragsB.SetNum( 0, false );
				continue;
			}
			for ( int i = 0; i < fragsA.Num(); i++ ) {
				bs->FixAgainst( *fragsA[i], recA[i], 1, 0.05f );
			}
			JA_AASFreeSurfaces( fragsB );
			grid.Remove( ea );
			delete as;
			for ( int i = 0; i < fragsA.Num(); i++ ) {
				fragsA[i]->Compact();
				grid.Add( fragsA[i] );
			}
			fragsA.SetNum( 0, false );
			aGone = true;
		}
		if ( !aGone ) {
			grid.Remove( ea );
			done.Append( as );
		}
	}
	for ( int i = 0; i < done.Num(); i++ ) {
		grid.Add( done[i] );
	}
}

void jaAASCellExpand::FixTJunctions() {
	idList<jaAASSurface *> done;
	while ( grid.surfaces.Num() > 0 ) {
		int ea = grid.surfaces[0];
		jaAASSurface *as = grid.Entry( ea ).surf;
		int stamp = grid.stamp++;
		jaAASGridIter it;
		it.Start( grid, ea );
		while ( 1 ) {
			int eb = it.Next( grid, ea, stamp );
			if ( eb == -1 ) {
				break;
			}
			jaAASSurface *bs = grid.Entry( eb ).surf;
			if ( !JA_AASBoundsOverlap( *as, *bs, 1.0f ) ) {
				continue;
			}
			if ( JA_AASBoxPlanesTest( *as, *bs, 1.0f, false ) == -1 ) {
				continue;
			}
			if ( JA_AASBoxPlanesTest( *bs, *as, 1.0f, false ) == -1 ) {
				continue;
			}
			as->FixTJunctions( *bs, 8, 4, 0.1f );
		}
		grid.Remove( ea );
		done.Append( as );
	}
	for ( int i = 0; i < done.Num(); i++ ) {
		grid.Add( done[i] );
	}
}

static int JA_AASFindRoot( idList<int> &parent, int i ) {
	while ( parent[i] != i ) {
		i = parent[i];
	}
	return i;
}

struct jaAASWeldKey {
	float			x;
	int				index;
};

static int JA_AASWeldKeyCompare( const jaAASWeldKey *a, const jaAASWeldKey *b ) {
	if ( a->x < b->x ) {
		return -1;
	}
	if ( b->x < a->x ) {
		return 1;
	}
	return a->index - b->index;
}

void JA_AASWeldVerts( idList<jaAASSurface *> &surfaces, float epsilon, float snap ) {
	idList<float *> pts;
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		jaAASSurface *s = surfaces[i];
		for ( int v = 0; v < s->verts.Num(); v++ ) {
			if ( ( s->verts[v].flags & 1 ) && ( s->verts[v].flags & 4 ) ) {
				pts.Append( s->verts[v].xyz );
			}
		}
	}
	int n = pts.Num();
	idList<jaAASWeldKey> keys;
	keys.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		keys[i].x = pts[i][0];
		keys[i].index = i;
	}
	keys.Sort( JA_AASWeldKeyCompare );
	idList<int> parent;
	parent.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		parent[i] = i;
	}
	for ( int p = 0; p < n; p++ ) {
		const float *a = pts[keys[p].index];
		for ( int q = p + 1; q < n; q++ ) {
			const float *b = pts[keys[q].index];
			if ( epsilon < fabs( b[0] - a[0] ) ) {
				break;
			}
			if ( epsilon < fabs( a[1] - b[1] ) || epsilon < fabs( a[2] - b[2] ) ) {
				continue;
			}
			int ra = JA_AASFindRoot( parent, keys[p].index );
			int rb = JA_AASFindRoot( parent, keys[q].index );
			if ( ra != rb ) {
				parent[ra] = rb;
			}
		}
	}
	idList<int> root;
	root.SetNum( n );
	idList<float> box;
	box.SetNum( n * 6 );
	for ( int i = 0; i < n; i++ ) {
		root[i] = JA_AASFindRoot( parent, i );
		float *b = box.Ptr() + i * 6;
		for ( int k = 0; k < 3; k++ ) {
			b[k] = 1e30f;
			b[k + 3] = -1e30f;
		}
	}
	for ( int i = 0; i < n; i++ ) {
		float *b = box.Ptr() + root[i] * 6;
		for ( int k = 0; k < 3; k++ ) {
			if ( pts[i][k] < b[k] ) {
				b[k] = pts[i][k];
			}
			if ( b[k + 3] < pts[i][k] ) {
				b[k + 3] = pts[i][k];
			}
		}
	}
	for ( int r = 0; r < n; r++ ) {
		if ( root[r] != r ) {
			continue;
		}
		float *b = box.Ptr() + r * 6;
		for ( int k = 0; k < 3; k++ ) {
			float sum = b[k] + b[k + 3];
			float c = (float)( (double)sum * 0.5 );
			float h = (float)( (double)c + 0.5 );
			float rounded = (float)floor( (double)h );
			float d = (float)fabs( (float)( c - rounded ) );
			if ( d < snap ) {
				c = rounded;
			}
			b[k] = c;
		}
	}
	for ( int i = 0; i < n; i++ ) {
		const float *c = box.Ptr() + root[i] * 6;
		pts[i][0] = c[0];
		pts[i][1] = c[1];
		pts[i][2] = c[2];
	}
}

void JA_AASGridToList( jaAASGrid &grid, idList<jaAASSurface *> &surfaces ) {
	surfaces.SetNum( 0, false );
	for ( int i = 0; i < grid.surfaces.Num(); i++ ) {
		surfaces.Append( grid.Entry( grid.surfaces[i] ).surf );
	}
}

void JA_AASMergeSurfaces( idList<jaAASSurface *> &surfaces ) {
	jaAASSurface *merged = new jaAASSurface( 1024 );
	idList<int> heads, chain;
	int numVerts = 0;
	int numIndexes = 0;
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		numVerts += surfaces[i]->verts.Num();
		numIndexes += surfaces[i]->indexes.Num();
	}
	JA_AASListReserve( merged->verts, numVerts );
	JA_AASListReserve( merged->vertexEdges, numVerts );
	JA_AASListReserve( chain, numVerts );
	JA_AASListReserve( merged->indexes, numIndexes );
	JA_AASListReserve( merged->edgeIndexes, numIndexes );
	JA_AASListReserve( merged->edges, numIndexes + 1 );
	JA_AASListReserve( merged->vertexEdgeChain, numIndexes + 5 );
	JA_AASListReserve( merged->triInfo, numIndexes / 3 );
	JA_AASListReserve( merged->planes, numIndexes / 3 );
	while ( surfaces.Num() > 0 ) {
		jaAASSurface *s = surfaces[0];
		if ( s->hasTriInfo ) {
			idList<bool> remove;
			JA_AASListSetNum( remove, s->indexes.Num() / 3 );
			for ( int t = 0; t < s->indexes.Num() / 3; t++ ) {
				remove[t] = ( s->triInfo[t].flags & 1 ) != 0;
			}
			s->RemoveTriangles( remove.Ptr() );
		}
		merged->Append( *s, heads, chain, true, true );
		surfaces[0] = surfaces[surfaces.Num() - 1];
		surfaces.SetNum( surfaces.Num() - 1, false );
		delete s;
	}
	if ( !merged->boundsValid ) {
		merged->CalcBounds();
	}
	surfaces.Append( merged );
}

void jaAASCellExpand::FixSurfaces() {
	jaAASFixer fixer;
	int stats[AASFIX_NUM_STATS];
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		fixer.Fix( surfaces[i], stats );
	}
}

void jaAASCellExpand::ClipToCell() {
	float local[6];
	for ( int i = 0; i < 3; i++ ) {
		local[i] = geom.bounds[i] - origin[i];
		local[i + 3] = geom.bounds[i + 3] - origin[i];
	}
	float planes[6][4] = {
		{ 1.0f, 0.0f, 0.0f, -local[0] }, { 0.0f, 1.0f, 0.0f, -local[1] }, { 0.0f, 0.0f, 1.0f, -local[2] },
		{ -1.0f, 0.0f, 0.0f, local[3] }, { 0.0f, -1.0f, 0.0f, local[4] }, { 0.0f, 0.0f, -1.0f, local[5] }
	};
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		jaAASSurface *s = surfaces[i];
		s->MarkFlippableEdges( 0.05f );
		bool removed = false;
		for ( int k = 0; k < 6; k++ ) {
			if ( !s->boundsValid ) {
				s->CalcBounds();
			}
			int side = s->BoundsPlaneSide( planes[k], 1.0f );
			if ( side == 0 ) {
				continue;
			}
			if ( side == 3 ) {
				double p[4] = { planes[k][0], planes[k][1], planes[k][2], planes[k][3] };
				idList<int> loop;
				side = s->KeepFront( p, 0.05f, true, &loop );
				if ( loop.Num() ) {
					s->RemoveDoubleSidedEdges( loop );
					s->ChainEdgeLoop( loop );
					s->CollapseLoopEdges( loop, 0.1f );
				}
			}
			if ( side == 1 ) {
				removed = true;
				break;
			}
		}
		if ( removed ) {
			surfaces[i] = surfaces[surfaces.Num() - 1];
			surfaces.SetNum( surfaces.Num() - 1, false );
			delete s;
			i--;
		}
	}
}

void jaAASCellExpand::BuildSurfaces() {
	idList<float> planes;
	idList<int> flags;
	for ( int b = 0; b < geom.brushes.Num(); b++ ) {
		const jaAASGeomBrush &brush = geom.brushes[b];
		planes.SetNum( brush.planes.Num() * 4 );
		flags.SetNum( brush.planes.Num() );
		for ( int i = 0; i < brush.planes.Num(); i++ ) {
			const float *p = brush.planes[i].p;
			planes[i * 4 + 0] = p[0];
			planes[i * 4 + 1] = p[1];
			planes[i * 4 + 2] = p[2];
			float t = (float)( ( (double)p[1] * -origin[1] + (double)p[0] * -origin[0] ) + (double)-origin[2] * p[2] );
			planes[i * 4 + 3] = p[3] - t;
			flags[i] = brush.planes[i].flags;
		}
		jaAASSurface *s = new jaAASSurface( 128 );
		if ( !JA_AASBrushSurface( *s, planes.Ptr(), flags.Ptr(), brush.planes.Num(), geom.bbox, 0.1f ) ) {
			delete s;
			continue;
		}
		grid.Add( s );
	}
	for ( int t = 0; t + 2 < geom.indexes.Num(); t += 3 ) {
		float p[3][3];
		for ( int j = 0; j < 3; j++ ) {
			const idVec3 &w = geom.verts[geom.indexes[t + j]];
			for ( int k = 0; k < 3; k++ ) {
				float x = w[k] - origin[k];
				float h = (float)( (double)x + 0.5 );
				p[j][k] = (float)floor( (double)h );
			}
		}
		jaAASSurface *s = new jaAASSurface( 128 );
		JA_AASTriangleSurface( *s, p[2], p[1], p[0], geom.bbox, 0.1f );
		grid.Add( s );
	}
}

void jaAASCellExpand::Run() {
	for ( int i = 0; i < 3; i++ ) {
		float c = (float)( ( (double)geom.bounds[i + 3] + geom.bounds[i] ) * 0.5 );
		origin[i] = (float)(int)c;
	}
	InitGrid();
	BuildSurfaces();
	CSG();
	JA_AASGridToList( grid, surfaces );
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		jaAASSurface *s = surfaces[i];
		s->ClearEdgeFlags( 0xc );
		s->ClearVertFlags( 4 );
	}
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		jaAASSurface *s = surfaces[i];
		s->MarkTriFlagEdges( 1, 8 );
		s->MarkEdgeVerts( 8, 4 );
	}
	if ( getenv( "JA_PREFIX" ) ) {
		JA_AASWriteCellSurf( va( "%s/%s.precsg", getenv( "JA_PREFIX" ), geom.name.c_str() ), surfaces );
	}
	FixTJunctions();
	JA_AASGridToList( grid, surfaces );
	if ( getenv( "JA_PREFIX" ) ) {
		JA_AASWriteCellSurf( va( "%s/%s.pretj", getenv( "JA_PREFIX" ), geom.name.c_str() ), surfaces );
	}
	JA_AASWeldVerts( surfaces, 0.2f, 0.01f );
	JA_AASMergeSurfaces( surfaces );
	if ( getenv( "JA_PREFIX" ) ) {
		JA_AASWriteCellSurf( va( "%s/%s.prefix", getenv( "JA_PREFIX" ), geom.name.c_str() ), surfaces );
	}
	FixSurfaces();
	if ( getenv( "JA_PREFIX" ) ) {
		JA_AASWriteCellSurf( va( "%s/%s.postfix", getenv( "JA_PREFIX" ), geom.name.c_str() ), surfaces );
	}
	ClipToCell();
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		jaAASSurface *s = surfaces[i];
		s->ClearEdgeFlags( 0x808 );
		s->ClearVertFlags( 4 );
		s->ReplaceEdgeFlags( 4, 8 );
		s->MarkEdgeVerts( 8, 4 );
	}
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		jaAASSurface *s = surfaces[i];
		for ( int v = 0; v < s->verts.Num(); v++ ) {
			for ( int k = 0; k < 3; k++ ) {
				s->verts[v].xyz[k] = origin[k] + s->verts[v].xyz[k];
			}
		}
		if ( s->hasTriInfo ) {
			for ( int p = 0; p < s->planes.Num(); p++ ) {
				double *pl = s->planes[p].p;
				long double t = ( (long double)origin[1] * pl[1] + (long double)origin[0] * pl[0] ) + (long double)origin[2] * pl[2];
				pl[3] = (double)( pl[3] - t );
			}
		}
		s->boundsValid = false;
	}
}

static bool JA_AASExpandFile( const char *path ) {
	idStr out = path;
	out.SetFileExtension( "cellsurf" );
	jaAASCellExpand cell;
	if ( !JA_AASReadCellGeom( path, cell.geom ) ) {
		JA_Warning( "ja: couldn't read %s", path );
		return false;
	}
	cell.Run();
	bool ok = JA_AASWriteCellSurf( out, cell.surfaces );
	cell.surfaces.DeleteContents( true );
	if ( !ok ) {
		JA_Warning( "ja: couldn't write %s", out.c_str() );
	}
	return ok;
}

struct jaAASExpandJob {
	idStr			path;
	jaAASCellExpand *cell;
	idFile_Memory *	file;
	jaAASHeapTrace	trace;
	idList<jaAASStalePatch> patches;
	int				cost;
	bool			started;
	bool			done;
};

struct jaAASExpandQueue {
	idList<jaAASExpandJob *> jobs;
	std::mutex		mutex;
	std::condition_variable cond;
	int				numStarted;
	int				replayed;
};

static const int AASEXPAND_MAX_AHEAD = 256;

static void JA_AASExpandWorker( jaAASExpandQueue *q ) {
	while ( 1 ) {
		int k;
		{
			std::unique_lock<std::mutex> lock( q->mutex );
			while ( 1 ) {
				if ( q->numStarted >= q->jobs.Num() ) {
					return;
				}
				k = -1;
				int end = Min( q->jobs.Num(), q->replayed + AASEXPAND_MAX_AHEAD );
				for ( int i = q->replayed; i < end; i++ ) {
					if ( !q->jobs[i]->started && ( k == -1 || q->jobs[i]->cost > q->jobs[k]->cost ) ) {
						k = i;
					}
				}
				if ( k != -1 ) {
					break;
				}
				q->cond.wait( lock );
			}
			q->jobs[k]->started = true;
			q->numStarted++;
		}
		jaAASExpandJob *job = q->jobs[k];
		if ( job->cell != NULL ) {
			JA_AASHeapBeginTrace( &job->trace );
			job->cell->Run();
			JA_AASWriteCellSurfData( job->file, job->cell->surfaces, &job->patches );
			job->cell->surfaces.DeleteContents( true );
			JA_AASHeapEndTrace();
		}
		{
			std::unique_lock<std::mutex> lock( q->mutex );
			job->done = true;
		}
		q->cond.notify_all();
	}
}

static int JA_AASExpandParallel( const idStrList &files, const idList<int> &order ) {
	jaAASExpandQueue q;
	q.numStarted = 0;
	q.replayed = 0;
	for ( int k = 0; k < order.Num(); k++ ) {
		jaAASExpandJob *job = new jaAASExpandJob;
		job->path = files[order[k]];
		job->cell = new jaAASCellExpand;
		if ( !JA_AASReadCellGeom( job->path, job->cell->geom ) ) {
			delete job->cell;
			job->cell = NULL;
		}
		job->file = new idFile_Memory();
		job->cost = job->cell != NULL ? job->cell->geom.indexes.Num() : 0;
		job->started = false;
		job->done = false;
		q.jobs.Append( job );
	}
	int numThreads = Min( Max( 1, (int)std::thread::hardware_concurrency() ), q.jobs.Num() );
	idList<std::thread *> threads;
	for ( int i = 0; i < numThreads; i++ ) {
		threads.Append( new std::thread( JA_AASExpandWorker, &q ) );
	}
	int failed = 0;
	for ( int k = 0; k < q.jobs.Num(); k++ ) {
		jaAASExpandJob *job = q.jobs[k];
		{
			std::unique_lock<std::mutex> lock( q.mutex );
			while ( !job->done ) {
				q.cond.wait( lock );
			}
		}
		if ( job->cell == NULL ) {
			JA_Warning( "ja: couldn't read %s", job->path.c_str() );
			failed++;
		} else {
			idList<jaAASHeapStale> stale;
			JA_AASHeapReplay( job->trace, stale );
			char *data = const_cast<char *>( job->file->GetDataPtr() );
			for ( int i = 0; i < job->patches.Num(); i++ ) {
				memcpy( data + job->patches[i].offset, stale[job->patches[i].stale].bytes, sizeof( stale[0].bytes ) );
			}
			idStr out = job->path;
			out.SetFileExtension( "cellsurf" );
			idFile *f = fileSystem->OpenFileWrite( out );
			if ( f == NULL ) {
				JA_Warning( "ja: couldn't write %s", out.c_str() );
				failed++;
			} else {
				f->Write( data, job->file->Length() );
				fileSystem->CloseFile( f );
			}
		}
		delete job->cell;
		delete job->file;
		{
			std::unique_lock<std::mutex> lock( q.mutex );
			delete job;
			q.jobs[k] = NULL;
			q.replayed = k + 1;
		}
		q.cond.notify_all();
	}
	for ( int i = 0; i < threads.Num(); i++ ) {
		threads[i]->join();
		delete threads[i];
	}
	return failed;
}

void JA_AASExpand_f( const idCmdArgs &args ) {
	jaOptions opts;
	opts.Parse( args );
	if ( !opts.positional.Num() ) {
		common->Printf( "usage: jaAASExpand path/expand_X.cellgeom [...]\n" );
		return;
	}
	JA_ResetWarnings();
	JA_Printf( "--- jaAASExpand ---\n" );
	int start = Sys_Milliseconds();
	JA_AASLog( "Processing Grid Cells...\n" );
		int failed = 0;
	idStrList files;
	for ( int i = 0; i < opts.positional.Num(); i++ ) {
		idStr path = opts.positional[i];
		path.BackSlashesToSlashes();
		if ( path.Right( 9 ).Icmp( ".cellgeom" ) == 0 ) {
			files.Append( path );
			continue;
		}
		path.StripTrailing( '/' );
		idFileList *list = fileSystem->ListFiles( path, ".cellgeom", true );
		for ( int j = 0; j < list->GetNumFiles(); j++ ) {
			files.Append( path + "/" + list->GetFile( j ) );
		}
		fileSystem->FreeFileList( list );
	}
	idList<int> order;
	idList<int> cellIndexes;
	for ( int i = 0; i < files.Num(); i++ ) {
		jaAASCellGeom geom;
		cellIndexes.Append( JA_AASReadCellGeom( files[i], geom ) ? geom.cellIndex : -1 );
		int j = order.Num();
		while ( j > 0 && cellIndexes[order[j - 1]] > cellIndexes[i] ) {
			j--;
		}
		order.Insert( i, j );
	}
	JA_AASResetSurfacePool();
	if ( getenv( "JA_PREFIX" ) ) {
		for ( int k = 0; k < order.Num(); k++ ) {
			int i = order[k];
			if ( !JA_AASExpandFile( files[i] ) ) {
				failed++;
			}
		}
	} else {
		failed = JA_AASExpandParallel( files, order );
	}
	JA_Printf( "jaAASExpand: %d files\n", files.Num() );
	if ( failed ) {
		JA_Printf( "--- jaAASExpand FAILED (%d files) ---\n", failed );
		return;
	}
	JA_AASLog( "... %1.1f seconds\n", JA_AASSeconds( start ) );
	JA_Printf( "--- jaAASExpand done in %d ms ---\n", Sys_Milliseconds() - start );
}
