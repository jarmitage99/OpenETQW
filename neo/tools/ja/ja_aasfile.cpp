#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aassurf.h"
#include "tools/ja/ja_aasareas.h"
#include "tools/ja/ja_aaslog.h"
#include <math.h>

enum {
	AASAREA_REACHABLE = 2,
	AASAREA_PORTAL = 0x400,
	AASAREA_REMOVED = 0x8000
};

class jaAASClusterBuilder {
public:
					jaAASClusterBuilder( jaAASStore &f ) : file( f ), leakArea( 0 ) {}
	void			Build();

	int				leakArea;
	idList<idVec3>	leakPath;

private:
	jaAASStore &	file;

	void			Reset();
	void			FindPortals();
	bool			CreateClusters();
	bool			Flood( int area, int cluster );
	bool			PortalTouch( int area, int cluster );
	void			RemovePortal( int area, int reason );
	void			FloodNeighbors( const idList<int> &neighbors, idList<int> &ids, int area, int id ) const;
	idVec3			AreaCenter( int area ) const;
	float			LeakPath( int target, int source, idList<idVec3> &path ) const;
	void			NumberCluster( int cluster );
	bool			ValidatePortals();
};

void jaAASClusterBuilder::Reset() {
	file.portals.Clear();
	file.portalIndex.Clear();
	file.clusters.Clear();
	jaAASPortal p;
	memset( &p, 0, sizeof( p ) );
	file.portals.Append( p );
	jaAASCluster c;
	memset( &c, 0, sizeof( c ) );
	file.clusters.Append( c );
}

void jaAASClusterBuilder::FindPortals() {
	for ( int i = 1; i < file.areas.Num(); i++ ) {
		if ( file.areas[i].flags & AASAREA_PORTAL ) {
			jaAASPortal p;
			memset( &p, 0, sizeof( p ) );
			p.areaNum = (unsigned short)i;
			file.portals.Append( p );
		}
	}
}

void jaAASClusterBuilder::FloodNeighbors( const idList<int> &neighbors, idList<int> &ids, int area, int id ) const {
	int i = neighbors.FindIndex( area );
	if ( i < 0 || ids[i] == id ) {
		return;
	}
	ids[i] = id;
	for ( int r = file.areas[area].reach; r != 0; r = file.reach[r - 1].next ) {
		FloodNeighbors( neighbors, ids, file.reach[r - 1].toAreaNum, id );
	}
	for ( int r = file.areas[area].revReach; r != 0; r = file.reach[r - 1].revNext ) {
		FloodNeighbors( neighbors, ids, file.reach[r - 1].fromAreaNum, id );
	}
}

idVec3 jaAASClusterBuilder::AreaCenter( int area ) const {
	const jaAASFileArea &a = file.areas[area];
	idVec3 c( 0.0f, 0.0f, 0.0f );
	if ( a.numEdges <= 0 ) {
		return c;
	}
	for ( int k = 0; k < a.numEdges; k++ ) {
		const jaAASFileEdge &e = file.edges[abs( file.edgeIndex[a.firstEdge + k] )];
		const idVec3 &v0 = file.vertices[e.verts[0]];
		const idVec3 &v1 = file.vertices[e.verts[1]];
		float sum[3] = { v1[0] + v0[0], v1[1] + v0[1], v1[2] + v0[2] };
		c[0] = c[0] + sum[0] * 0.5f;
		c[1] = sum[1] * 0.5f + c[1];
		c[2] = sum[2] * 0.5f + c[2];
	}
	float inv = (float)( 1.0L / (long double)a.numEdges );
	c[0] = inv * c[0];
	c[1] = c[1] * inv;
	c[2] = inv * c[2];
	return c;
}

static float JA_AASLeakLength( const float a[3], const float b[3] ) {
	float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
	float sq = (float)( ( (long double)d[0] * d[0] + (long double)d[1] * d[1] ) + (long double)d[2] * d[2] );
	return (float)sqrtl( (long double)sq );
}

struct jaAASLeakNode {
	bool			queued;
	float			cost;
	float			pos[3];
};

float jaAASClusterBuilder::LeakPath( int target, int source, idList<idVec3> &path ) const {
	idList<jaAASLeakNode> nodes;
	JA_AASListSetNum( nodes, file.areas.Num() );
	for ( int i = 0; i < nodes.Num(); i++ ) {
		nodes[i].queued = false;
		nodes[i].cost = 1e30f;
		nodes[i].pos[0] = 0.0f;
		nodes[i].pos[1] = 0.0f;
		nodes[i].pos[2] = 0.0f;
	}
	idList<int> queue;
	queue.Append( source );
	nodes[source].queued = true;
	nodes[source].cost = 0.0f;
	idVec3 center = AreaCenter( source );
	nodes[source].pos[0] = center[0];
	nodes[source].pos[1] = center[1];
	nodes[source].pos[2] = center[2];
	for ( int q = 0; q < queue.Num(); q++ ) {
		int cur = queue[q];
		for ( int pass = 0; pass < 2; pass++ ) {
			int r = pass == 0 ? file.areas[cur].reach : file.areas[cur].revReach;
			while ( r != 0 ) {
				const jaAASReach &reach = file.reach[r - 1];
				int other = pass == 0 ? reach.toAreaNum : reach.fromAreaNum;
				const short *inCur = pass == 0 ? reach.start : reach.end;
				const short *inOther = pass == 0 ? reach.end : reach.start;
				r = pass == 0 ? reach.next : reach.revNext;
				if ( file.areas[other].flags & ( AASAREA_PORTAL | AASAREA_REMOVED ) ) {
					continue;
				}
				float p[3] = { (float)inCur[0], (float)inCur[1], (float)inCur[2] };
				float e[3] = { (float)inOther[0], (float)inOther[1], (float)inOther[2] };
				float len1 = JA_AASLeakLength( nodes[cur].pos, p );
				float len2 = JA_AASLeakLength( e, p );
				float cost = (float)( ( (long double)nodes[cur].cost + len1 ) + len2 );
				jaAASLeakNode &n = nodes[other];
				if ( !( cost < n.cost ) ) {
					continue;
				}
				n.cost = cost;
				n.pos[0] = e[0];
				n.pos[1] = e[1];
				n.pos[2] = e[2];
				if ( !n.queued ) {
					queue.Append( other );
					n.queued = true;
				}
			}
		}
		nodes[cur].queued = false;
	}
	if ( nodes[target].cost == 1e30f ) {
		return -1.0f;
	}
	int cur = target;
	while ( cur != source ) {
		path.Append( vec3_origin );
		path.Append( vec3_origin );
		int n = path.Num();
		float best = 1e30f;
		int next = 0;
		for ( int pass = 0; pass < 2; pass++ ) {
			int r = pass == 0 ? file.areas[cur].reach : file.areas[cur].revReach;
			while ( r != 0 ) {
				const jaAASReach &reach = file.reach[r - 1];
				int other = pass == 0 ? reach.toAreaNum : reach.fromAreaNum;
				const short *inCur = pass == 0 ? reach.start : reach.end;
				const short *inOther = pass == 0 ? reach.end : reach.start;
				r = pass == 0 ? reach.next : reach.revNext;
				if ( !( nodes[other].cost < best ) ) {
					continue;
				}
				best = nodes[other].cost;
				next = other;
				path[n - 2].Set( (float)inCur[0], (float)inCur[1], (float)inCur[2] );
				path[n - 1].Set( (float)inOther[0], (float)inOther[1], (float)inOther[2] );
			}
		}
		cur = next;
	}
	return nodes[target].cost;
}

void jaAASClusterBuilder::RemovePortal( int area, int reason ) {
	file.areas[area].flags &= ~AASAREA_PORTAL;
	file.areas[area].flags |= AASAREA_REMOVED;
	if ( reason != 0 || leakArea != 0 ) {
		return;
	}
	leakArea = area;
	idList<int> neighbors;
	for ( int r = file.areas[area].reach; r != 0; r = file.reach[r - 1].next ) {
		neighbors.AddUnique( file.reach[r - 1].toAreaNum );
	}
	for ( int r = file.areas[area].revReach; r != 0; r = file.reach[r - 1].revNext ) {
		neighbors.AddUnique( file.reach[r - 1].fromAreaNum );
	}
	idList<int> ids;
	JA_AASListSetNum( ids, neighbors.Num() );
	for ( int i = 0; i < ids.Num(); i++ ) {
		ids[i] = -1;
	}
	idList<int> groups;
	for ( int i = 0; i < neighbors.Num(); i++ ) {
		if ( ids[i] == -1 ) {
			groups.Append( neighbors[i] );
			FloodNeighbors( neighbors, ids, neighbors[i], groups.Num() );
		}
	}
	idVec3 center = AreaCenter( area );
	for ( int i = 0; i < groups.Num() - 1; i++ ) {
		for ( int j = i + 1; j < groups.Num(); j++ ) {
			idList<idVec3> path;
			path.Append( center );
			if ( LeakPath( groups[i], groups[j], path ) > 0.0f ) {
				leakPath = path;
			}
		}
	}
	leakPath.Append( center );
}

bool jaAASClusterBuilder::PortalTouch( int area, int cluster ) {
	int p;
	for ( p = 1; p < file.portals.Num(); p++ ) {
		if ( file.portals[p].areaNum == area ) {
			break;
		}
	}
	if ( p >= file.portals.Num() ) {
		common->Warning( "no portal for area %d", area );
		return true;
	}
	jaAASPortal &portal = file.portals[p];
	if ( portal.clusters[0] == cluster || portal.clusters[1] == cluster ) {
		return true;
	}
	if ( portal.clusters[0] == 0 ) {
		portal.clusters[0] = (short)cluster;
	} else if ( portal.clusters[1] != 0 ) {
		RemovePortal( area, 1 );
		return false;
	} else {
		portal.clusters[1] = (short)cluster;
	}
	file.areas[area].cluster = (short)-p;
	file.portalIndex.Append( p );
	file.clusters[cluster].numPortals++;
	return true;
}

bool jaAASClusterBuilder::Flood( int area, int cluster ) {
	jaAASFileArea &a = file.areas[area];
	if ( a.cluster > 0 ) {
		if ( a.cluster != cluster ) {
			common->Warning( "cluster %d touched cluster %d at area %d", cluster, a.cluster, area );
			return false;
		}
		return true;
	}
	if ( a.flags & AASAREA_PORTAL ) {
		return PortalTouch( area, cluster );
	}
	a.cluster = (short)cluster;
	for ( int r = file.areas[area].reach; r != 0; r = file.reach[r - 1].next ) {
		if ( !Flood( file.reach[r - 1].toAreaNum, cluster ) ) {
			return false;
		}
	}
	for ( int r = file.areas[area].revReach; r != 0; r = file.reach[r - 1].revNext ) {
		if ( !Flood( file.reach[r - 1].fromAreaNum, cluster ) ) {
			return false;
		}
	}
	return true;
}

void jaAASClusterBuilder::NumberCluster( int cluster ) {
	jaAASCluster &c = file.clusters[cluster];
	c.numAreas = 0;
	c.numReachableAreas = 0;
	for ( int pass = 0; pass < 2; pass++ ) {
		int want = pass == 0 ? AASAREA_REACHABLE : 0;
		for ( int i = 1; i < file.areas.Num(); i++ ) {
			jaAASFileArea &a = file.areas[i];
			if ( a.cluster == cluster && ( a.flags & AASAREA_REACHABLE ) == want ) {
				a.clusterAreaNum = (unsigned short)c.numAreas;
				c.numAreas++;
				if ( pass == 0 ) {
					c.numReachableAreas++;
				}
			}
		}
		for ( int i = 0; i < c.numPortals; i++ ) {
			jaAASPortal &p = file.portals[file.portalIndex[c.firstPortal + i]];
			if ( ( file.areas[p.areaNum].flags & AASAREA_REACHABLE ) != want ) {
				continue;
			}
			if ( p.clusters[0] == cluster ) {
				p.clusterAreaNum[0] = (unsigned short)c.numAreas;
			} else {
				p.clusterAreaNum[1] = (unsigned short)c.numAreas;
			}
			c.numAreas++;
			if ( pass == 0 ) {
				c.numReachableAreas++;
			}
		}
	}
}

bool jaAASClusterBuilder::CreateClusters() {
	for ( int i = 1; i < file.areas.Num(); i++ ) {
		file.areas[i].cluster = 0;
	}
	for ( int i = 1; i < file.areas.Num(); i++ ) {
		const jaAASFileArea &a = file.areas[i];
		if ( a.cluster != 0 || ( a.flags & AASAREA_REACHABLE ) == 0 || ( a.flags & AASAREA_PORTAL ) != 0 ) {
			continue;
		}
		jaAASCluster c;
		memset( &c, 0, sizeof( c ) );
		c.firstPortal = file.portalIndex.Num();
		int index = file.clusters.Num();
		file.clusters.Append( c );
		if ( !Flood( i, index ) ) {
			return false;
		}
		NumberCluster( index );
	}
	return true;
}

bool jaAASClusterBuilder::ValidatePortals() {
	bool ok = true;
	for ( int p = 1; p < file.portals.Num(); p++ ) {
		const jaAASPortal &portal = file.portals[p];
		int area = portal.areaNum;
		if ( ( file.areas[area].flags & AASAREA_PORTAL ) == 0 ) {
			continue;
		}
		bool skip = false;
		for ( int r = file.areas[area].reach; r != 0 && !skip; r = file.reach[r - 1].next ) {
			const jaAASFileArea &t = file.areas[file.reach[r - 1].toAreaNum];
			if ( ( t.flags & AASAREA_PORTAL ) == 0 && t.cluster < 0 ) {
				skip = true;
			}
		}
		for ( int r = file.areas[area].revReach; r != 0 && !skip; r = file.reach[r - 1].revNext ) {
			const jaAASFileArea &t = file.areas[file.reach[r - 1].toAreaNum];
			if ( ( t.flags & AASAREA_PORTAL ) == 0 && t.cluster < 0 ) {
				skip = true;
			}
		}
		if ( skip ) {
			continue;
		}
		if ( portal.clusters[0] == 0 || portal.clusters[1] == 0 ) {
			RemovePortal( area, 0 );
			ok = false;
			continue;
		}
		for ( int r = file.areas[area].reach; r != 0; r = file.reach[r - 1].next ) {
			int to = file.reach[r - 1].toAreaNum;
			const jaAASFileArea &t = file.areas[to];
			if ( ( t.flags & AASAREA_PORTAL ) == 0 ) {
				continue;
			}
			int reason = 0;
			if ( t.cluster < 1 ) {
				const jaAASPortal &q = file.portals[-t.cluster];
				unsigned short c0 = (unsigned short)portal.clusters[0];
				unsigned short c1 = (unsigned short)portal.clusters[1];
				unsigned short q0 = (unsigned short)q.clusters[0];
				unsigned short q1 = (unsigned short)q.clusters[1];
				if ( ( q0 == c0 || q0 == c1 ) && ( q1 == c0 || q1 == c1 ) ) {
					continue;
				}
				reason = 2;
			}
			RemovePortal( to, reason );
			ok = false;
		}
	}
	return ok;
}

void jaAASClusterBuilder::Build() {
	JA_AASLog( "[Creating Clusters]\n" );
	while ( 1 ) {
		do {
			Reset();
			FindPortals();
		} while ( !CreateClusters() );
		if ( ValidatePortals() ) {
			break;
		}
	}
	for ( int i = 0; i < file.areas.Num(); i++ ) {
		file.areas[i].flags &= ~AASAREA_REMOVED;
	}
	JA_AASLog( "%6d portals\n", file.portals.Num() - 1 );
	JA_AASLog( "%6d clusters\n", file.clusters.Num() - 1 );
	for ( int i = 1; i < file.clusters.Num(); i++ ) {
		JA_AASLog( "%6d areas in cluster %d\n", file.clusters[i].numReachableAreas, i );
	}
	int ideal = (int)(float)sqrt( (double)file.areas.Num() );
	JA_AASLog( "%6d clusters would be ideal\n", ideal );
	JA_AASLog( "%6d areas per cluster would be ideal\n", file.areas.Num() / ideal + 1 );
}

void JA_AASClusters( jaAASStore &file, int &leakArea, idList<idVec3> &leakPath ) {
	jaAASClusterBuilder builder( file );
	builder.Build();
	leakArea = builder.leakArea;
	leakPath = builder.leakPath;
}

static unsigned int JA_AASBits( float f ) {
	unsigned int u;
	memcpy( &u, &f, 4 );
	return u;
}

static bool JA_AASEdgesBlock( const jaAASStore &file, int e1, int e2, const float *b1, const float *b2, float height ) {
	const jaAASFileEdge &edge1 = file.edges[abs( e1 )];
	const jaAASFileEdge &edge2 = file.edges[abs( e2 )];
	int a0 = edge1.verts[0];
	int a1 = edge1.verts[1];
	int c0 = edge2.verts[0];
	int c1 = edge2.verts[1];
	if ( a0 == c0 || a0 == c1 || a1 == c0 || a1 == c1 ) {
		return false;
	}
	const float *p0 = file.vertices[a0].ToFloatPtr();
	const float *p1 = file.vertices[a1].ToFloatPtr();
	const float *q0 = file.vertices[c0].ToFloatPtr();
	const float *q1 = file.vertices[c1].ToFloatPtr();
	float la = p0[1] - p1[1];
	float lb = p1[0] - p0[0];
	float lc = (float)-( (long double)la * p0[0] + (long double)lb * p0[1] );
	float dq0 = (float)( ( (long double)q0[1] * lb + (long double)q0[0] * la ) + lc );
	float dq1 = (float)( ( (long double)q1[1] * lb + (long double)q1[0] * la ) + lc );
	if ( fabsf( dq0 ) < 0.1 && fabsf( dq1 ) < 0.1 ) {
		if ( (long double)height < (long double)b1[2] - b2[5] ) {
			return true;
		}
		long double z = (long double)b2[2] - b1[5];
		return !( z < height || z == height );
	}
	if ( (int)( JA_AASBits( dq1 ) ^ JA_AASBits( dq0 ) ) >= 0 ) {
		return false;
	}
	float ma = q0[1] - q1[1];
	float mb = q1[0] - q0[0];
	float mc = (float)-( (long double)ma * q0[0] + (long double)mb * q0[1] );
	float dp0 = (float)( ( (long double)p0[0] * ma + (long double)mb * p0[1] ) + mc );
	float dp1 = (float)( ( (long double)ma * p1[0] + (long double)mb * p1[1] ) + mc );
	if ( (int)( JA_AASBits( dp1 ) ^ JA_AASBits( dp0 ) ) >= 0 ) {
		return false;
	}
	float t = (float)( (long double)dq0 / ( (long double)dq0 - dq1 ) );
	float zq = (float)( (long double)t * ( (long double)q1[2] - q0[2] ) + q0[2] );
	float u = (float)( (long double)dp0 / ( (long double)dp0 - dp1 ) );
	float zp = (float)( (long double)u * ( (long double)p1[2] - p0[2] ) + p0[2] );
	float z = (float)( (long double)zq - zp );
	z = fabsf( z );
	return height < z;
}

struct jaAASEdgeGrid {
	float			mins[2];
	float			invSize[2];
	idList<idList<int> > cells;

	void			Init( const idList<float> &edgeBounds, int numEdges );
	void			Range( const float *b, int r[4] ) const;
	void			Insert( int j, const float *b );
	void			Remove( const float *b );
};

static const int AASEDGEGRID_SIZE = 128;

void jaAASEdgeGrid::Init( const idList<float> &edgeBounds, int numEdges ) {
	float maxs[2];
	for ( int i = 0; i < 2; i++ ) {
		mins[i] = 1e30f;
		maxs[i] = -1e30f;
	}
	for ( int e = 0; e < numEdges; e++ ) {
		for ( int i = 0; i < 2; i++ ) {
			mins[i] = Min( mins[i], edgeBounds[e * 6 + i] );
			maxs[i] = Max( maxs[i], edgeBounds[e * 6 + 3 + i] );
		}
	}
	for ( int i = 0; i < 2; i++ ) {
		float size = maxs[i] - mins[i];
		invSize[i] = size > 0.0f ? AASEDGEGRID_SIZE / size : 0.0f;
	}
	cells.SetNum( AASEDGEGRID_SIZE * AASEDGEGRID_SIZE );
}

void jaAASEdgeGrid::Range( const float *b, int r[4] ) const {
	for ( int i = 0; i < 2; i++ ) {
		r[i] = idMath::ClampInt( 0, AASEDGEGRID_SIZE - 1, (int)( ( b[i] - mins[i] ) * invSize[i] ) );
		r[2 + i] = idMath::ClampInt( 0, AASEDGEGRID_SIZE - 1, (int)( ( b[3 + i] - mins[i] ) * invSize[i] ) );
	}
}

void jaAASEdgeGrid::Insert( int j, const float *b ) {
	int r[4];
	Range( b, r );
	for ( int x = r[0]; x <= r[2]; x++ ) {
		for ( int y = r[1]; y <= r[3]; y++ ) {
			cells[x * AASEDGEGRID_SIZE + y].Append( j );
		}
	}
}

void jaAASEdgeGrid::Remove( const float *b ) {
	int r[4];
	Range( b, r );
	for ( int x = r[0]; x <= r[2]; x++ ) {
		for ( int y = r[1]; y <= r[3]; y++ ) {
			idList<int> &c = cells[x * AASEDGEGRID_SIZE + y];
			c.SetNum( c.Num() - 1, false );
		}
	}
}

void JA_AASObstaclePVS( jaAASStore &file ) {
	JA_AASLog( "[Creating Obstacle PVS]\n" );
	file.obstaclePVS.Clear();
	file.obstaclePVS.SetGranularity( 0x400 );
	int numAreas = file.areas.Num();
	int numEdges = file.edges.Num();
	idList<float> edgeBounds;
	edgeBounds.SetNum( numEdges * 6 );
	for ( int i = 0; i < numEdges; i++ ) {
		file.EdgeBounds( i, &edgeBounds[i * 6] );
	}
	idList<float> areaBounds;
	areaBounds.SetNum( numAreas * 6 );
	for ( int i = 0; i < numAreas; i++ ) {
		file.AreaBounds( i, &areaBounds[i * 6] );
	}
	float height = file.settings.bbox[5] - file.settings.bbox[2];
	float radius = file.settings.f[AASSET_OBSTACLEPVSRADIUS];
	idList<byte> queued;
	idList<byte> visible;
	idList<int> queue;
	idList<int> edgeList;
	queued.SetNum( numAreas );
	visible.SetNum( numAreas );
	queue.SetNum( numAreas );
	edgeList.SetNum( numEdges );
	idList<int> listPos;
	idList<int> stamp;
	listPos.SetNum( numEdges * 2 );
	memset( listPos.Ptr(), 0xff, listPos.Num() * sizeof( int ) );
	stamp.SetNum( numEdges );
	memset( stamp.Ptr(), 0xff, stamp.Num() * sizeof( int ) );
	jaAASEdgeGrid grid;
	grid.Init( edgeBounds, numEdges );
	int query = 0;
	int numList = 0;
	int totalVisible = 0;
	for ( int start = 0; start < numAreas; start++ ) {
		float box[6];
		for ( int i = 0; i < 3; i++ ) {
			box[i] = areaBounds[start * 6 + i] - radius;
			box[3 + i] = areaBounds[start * 6 + 3 + i] + radius;
		}
		memset( queued.Ptr(), 0, numAreas );
		memset( visible.Ptr(), 0, numAreas );
		queue[0] = start;
		queued[start] = 1;
		visible[start] = 1;
		int numQueued = 0;
		int head = -1;
		while ( numList > 0 ) {
			numList--;
			grid.Remove( &edgeBounds[abs( edgeList[numList] ) * 6] );
		}
		int cur = start;
		do {
			const float *ab = &areaBounds[cur * 6];
			bool inside = true;
			for ( int i = 0; i < 3; i++ ) {
				if ( !( ab[i] <= box[3 + i] && box[i] <= ab[3 + i] ) ) {
					inside = false;
				}
			}
			if ( inside ) {
				const jaAASFileArea &a = file.areas[cur];
				int saved = numList;
				bool blocked = false;
				for ( int k = 0; k < a.numEdges && !blocked; k++ ) {
					int ue = file.edgeIndex[a.firstEdge + k];
					int ae = abs( ue );
					int f = file.edges[ae].flags & 3;
					const float *eb = &edgeBounds[ae * 6];
					int key = ae * 2 + ( ue < 0 ? 1 : 0 );
					int limit = listPos[key];
					bool found = limit >= 0 && limit < numList && edgeList[limit] == ue;
					if ( !found ) {
						limit = numList;
					}
					query++;
					int r[4];
					grid.Range( eb, r );
					for ( int x = r[0]; x <= r[2] && !blocked; x++ ) {
						for ( int y = r[1]; y <= r[3] && !blocked; y++ ) {
							const idList<int> &c = grid.cells[x * AASEDGEGRID_SIZE + y];
							for ( int i = 0; i < c.Num(); i++ ) {
								int j = c[i];
								if ( j >= limit ) {
									break;
								}
								int u2 = edgeList[j];
								int a2 = abs( u2 );
								if ( stamp[a2] == query ) {
									continue;
								}
								stamp[a2] = query;
								if ( f != 0 && f != ( file.edges[a2].flags & 3 ) ) {
									continue;
								}
								const float *ob = &edgeBounds[a2 * 6];
								if ( eb[0] <= ob[3] && eb[1] <= ob[4] && ob[0] <= eb[3] && ob[1] <= eb[4] && JA_AASEdgesBlock( file, ue, u2, eb, ob, height ) ) {
									blocked = true;
									break;
								}
							}
						}
					}
					if ( blocked || found ) {
						continue;
					}
					if ( f != 0 ) {
						listPos[key] = numList;
						edgeList[numList++] = ue;
						grid.Insert( numList - 1, eb );
					}
				}
				if ( blocked ) {
					while ( numList > saved ) {
						numList--;
						grid.Remove( &edgeBounds[abs( edgeList[numList] ) * 6] );
					}
				} else {
					visible[cur] = 1;
					for ( int r = a.reach; r != 0; r = file.reach[r - 1].next ) {
						const jaAASReach &reach = file.reach[r - 1];
						if ( ( reach.travelFlags & 0x20 ) != 0 && queued[reach.toAreaNum] == 0 ) {
							queue[numQueued++] = reach.toAreaNum;
							queued[reach.toAreaNum] = 1;
						}
					}
				}
			}
			cur = queue[head + 1];
			head++;
		} while ( head < numQueued );
		file.areas[start].obstaclePVSOffset = file.obstaclePVS.Num();
		for ( int i = 0; i < numAreas; i++ ) {
			totalVisible += visible[i];
		}
		int i = 0;
		while ( i < numAreas ) {
			int run = 0;
			for ( int k = i; k < numAreas && visible[k] == 0; k++ ) {
				run++;
			}
			if ( run < 7 ) {
				int bits = 0;
				for ( int k = 0; k < 7 && i + k < numAreas; k++ ) {
					if ( visible[i + k] ) {
						bits |= 1 << k;
					}
				}
				file.obstaclePVS.Append( (byte)bits );
				i += 7;
			} else if ( run < 0x41 ) {
				file.obstaclePVS.Append( (byte)( ( run - 1 ) | 0x80 ) );
				i += run;
			} else {
				if ( run > 0x4000 ) {
					run = 0x4000;
				}
				file.obstaclePVS.Append( (byte)( ( ( run - 1 ) & 0xff ) | 0xc0 ) );
				file.obstaclePVS.Append( (byte)( ( run - 1 ) >> 6 ) );
				i += run;
			}
		}
	}
	int pvsSize = file.obstaclePVS.Num();
	JA_AASLog( "%d kB in obstacle PVS\n", pvsSize >> 10 );
	JA_AASLog( "%d:1 compression ratio\n", pvsSize > 0 ? ( numAreas * numAreas / 8 + pvsSize / 2 ) / pvsSize : 0 );
	JA_AASLog( "%d areas visible on average\n", numAreas > 1 ? totalVisible / ( numAreas - 1 ) : 0 );
}

static void JA_AASFloatStr( idStr &out, float v ) {
	char buf[128];
	idStr::snPrintf( buf, sizeof( buf ), "%.60f", (double)v );
	char *dot = strchr( buf, '.' );
	idStr digits;
	bool neg = buf[0] == '-';
	const char *start = neg ? buf + 1 : buf;
	digits.Append( start, dot - start );
	digits.Append( dot + 1, 10 );
	bool up = dot[11] >= '5';
	if ( up ) {
		int k = digits.Length() - 1;
		while ( k >= 0 ) {
			if ( digits[k] == '9' ) {
				digits[k] = '0';
				k--;
				continue;
			}
			digits[k] = digits[k] + 1;
			break;
		}
		if ( k < 0 ) {
			digits.Insert( '1', 0 );
		}
	}
	idStr s;
	if ( neg ) {
		s = "-";
	}
	int intLen = digits.Length() - 10;
	s.Append( digits.c_str(), intLen );
	s += ".";
	s += digits.c_str() + intLen;
	int len = s.Length();
	while ( len > 0 && s[len - 1] == '0' ) {
		len--;
	}
	while ( len > 0 && s[len - 1] == '.' ) {
		len--;
	}
	s.CapLength( len );
	out += s;
}

static void JA_AASAppendf( idStr &out, const char *fmt, ... ) {
	char buf[1024];
	va_list ap;
	va_start( ap, fmt );
	idStr::vsnPrintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	out += buf;
}

static void JA_AASFloats( idStr &out, const float *v, int n, const char *sep ) {
	for ( int i = 0; i < n; i++ ) {
		if ( i > 0 ) {
			out += sep;
		}
		JA_AASFloatStr( out, v[i] );
	}
}

static void JA_AASWriteText( const jaAASStore &file, idStr &out ) {
	const jaAASSettings &st = file.settings;
	static const char *floatNames[12] = {
		"maxStepHeight", "maxBarrierHeight", "maxWaterJumpHeight", "maxFallHeight", "minFloorCos", "minHighCeiling",
		"groundSpeed", "waterSpeed", "ladderSpeed", "wallCornerEdgeRadius", "ledgeCornerEdgeRadius", "obstaclePVSRadius"
	};
	static const char *intNames[4] = { "tt_barrierJump", "tt_waterJump", "tt_startWalkOffLedge", "tt_startLadderClimb" };
	static const char *primNames[4] = { "primitiveModeBrush", "primitiveModePatch", "primitiveModeModel", "primitiveModeTerrain" };
	out = "ETQWAAS \"2.2\"\n\n0\n\nsettings {\n";
	JA_AASAppendf( out, "\ttype = %s\n", st.type == 1 ? "vehicle" : "player" );
	JA_AASAppendf( out, "\tfileExtensionAAS = \"%s\"\n", st.fileExtension.c_str() );
	out += "\tbbox = (";
	JA_AASFloats( out, st.bbox, 3, " " );
	out += ")-(";
	JA_AASFloats( out, st.bbox + 3, 3, " " );
	out += ")\n";
	for ( int i = 0; i < 4; i++ ) {
		JA_AASAppendf( out, "\t%s = %d\n", primNames[i], st.primitiveMode[i] );
	}
	out += "\tgravity = (";
	JA_AASFloats( out, st.gravity, 3, " " );
	out += ")\n";
	for ( int i = 0; i < 12; i++ ) {
		JA_AASAppendf( out, "\t%s = ", floatNames[i] );
		JA_AASFloatStr( out, st.f[i] );
		out += "\n";
	}
	for ( int i = 0; i < 4; i++ ) {
		JA_AASAppendf( out, "\t%s = %d\n", intNames[i], st.tt[i] );
	}
	JA_AASAppendf( out, "}\nplanes %d {\n", file.planes.Num() );
	for ( int i = 0; i < file.planes.Num(); i++ ) {
		float p[4] = { file.planes[i][0], file.planes[i][1], file.planes[i][2], -file.planes[i][3] };
		JA_AASAppendf( out, "\t%d ( ", i );
		JA_AASFloats( out, p, 4, " " );
		out += " )\n";
	}
	JA_AASAppendf( out, "}\nvertices %d {\n", file.vertices.Num() );
	for ( int i = 0; i < file.vertices.Num(); i++ ) {
		JA_AASAppendf( out, "\t%d ( ", i );
		JA_AASFloats( out, file.vertices[i].ToFloatPtr(), 3, " " );
		out += " )\n";
	}
	JA_AASAppendf( out, "}\nedges %d {\n", file.edges.Num() );
	for ( int i = 0; i < file.edges.Num(); i++ ) {
		const jaAASFileEdge &e = file.edges[i];
		JA_AASAppendf( out, "\t%d ( %d %d %d )\n", i, e.verts[0], e.verts[1], e.flags );
	}
	JA_AASAppendf( out, "}\nedgeIndex %d {\n", file.edgeIndex.Num() );
	for ( int i = 0; i < file.edgeIndex.Num(); i++ ) {
		JA_AASAppendf( out, "\t%d ( %d )\n", i, file.edgeIndex[i] );
	}
	JA_AASAppendf( out, "}\nreachabilities %d {\n", file.reach.Num() );
	for ( int i = 0; i < file.reach.Num(); i++ ) {
		const jaAASReach &r = file.reach[i];
		JA_AASAppendf( out, "\t%d ( %d %d %d %d (%d %d %d) (%d %d %d) )\n", i, r.travelFlags, r.travelTime, r.fromAreaNum, r.toAreaNum,
			r.start[0], r.start[1], r.start[2], r.end[0], r.end[1], r.end[2] );
	}
	JA_AASAppendf( out, "}\nareas %d {\n", file.areas.Num() );
	for ( int i = 0; i < file.areas.Num(); i++ ) {
		const jaAASFileArea &a = file.areas[i];
		JA_AASAppendf( out, "\t%d ( %d %d %d %d %d %d %d )\n", i, a.flags, a.travelFlags, a.numEdges, a.firstEdge, a.cluster, a.clusterAreaNum, a.obstaclePVSOffset );
	}
	JA_AASAppendf( out, "}\nnodes %d {\n", file.nodes.Num() );
	for ( int i = 0; i < file.nodes.Num(); i++ ) {
		const jaAASFileNode &n = file.nodes[i];
		JA_AASAppendf( out, "\t%d ( %d %d %d %d )\n", i, n.planeNum, n.flags, n.children[0], n.children[1] );
	}
	JA_AASAppendf( out, "}\nportals %d {\n", file.portals.Num() );
	for ( int i = 0; i < file.portals.Num(); i++ ) {
		const jaAASPortal &p = file.portals[i];
		JA_AASAppendf( out, "\t%d ( %d %d %d %d %d )\n", i, p.areaNum, p.clusters[0], p.clusters[1], p.clusterAreaNum[0], p.clusterAreaNum[1] );
	}
	JA_AASAppendf( out, "}\nportalIndex %d {\n", file.portalIndex.Num() );
	for ( int i = 0; i < file.portalIndex.Num(); i++ ) {
		JA_AASAppendf( out, "\t%d ( %d )\n", i, file.portalIndex[i] );
	}
	JA_AASAppendf( out, "}\nclusters %d {\n", file.clusters.Num() );
	for ( int i = 0; i < file.clusters.Num(); i++ ) {
		const jaAASCluster &c = file.clusters[i];
		JA_AASAppendf( out, "\t%d ( %d %d %d %d )\n", i, c.numAreas, c.numReachableAreas, c.firstPortal, c.numPortals );
	}
	JA_AASAppendf( out, "}\nobstaclePVS %d {\n", file.clusters.Num() );
	for ( int i = 0; i < file.clusters.Num(); i++ ) {
		JA_AASAppendf( out, "\t%d ( %d )\n", i, file.obstaclePVS[i] );
	}
	JA_AASAppendf( out, "}\nreachNames %d {\n", file.reachNames.Num() );
	for ( int i = 0; i < file.reachNames.Num(); i++ ) {
		JA_AASAppendf( out, "\"%s\" %d\n", file.reachNames[i].name, file.reachNames[i].index );
	}
	out += "}\n";
}

static const unsigned int JA_AAS_REACH_BASE = 0x10000000;

static unsigned int JA_AASReachPointer( int index ) {
	return index == 0 ? 0 : JA_AAS_REACH_BASE + 32 * ( index - 1 );
}

static void JA_AASWriteString( idFile *f, const char *s ) {
	int len = (int)strlen( s );
	f->WriteInt( len );
	f->Write( s, len );
}

static void JA_AASWriteBinary( const jaAASStore &file, idFile *f ) {
	const jaAASSettings &st = file.settings;
	JA_AASWriteString( f, "ETQWAASB" );
	JA_AASWriteString( f, "2.2" );
	f->WriteInt( 0 );
	f->WriteInt( st.type );
	JA_AASWriteString( f, st.fileExtension.c_str() );
	f->Write( st.bbox, 24 );
	f->Write( st.primitiveMode, 16 );
	f->Write( st.gravity, 12 );
	f->Write( st.gravityDir, 12 );
	f->Write( st.invGravityDir, 12 );
	f->Write( st.f, 48 );
	f->Write( st.tt, 16 );
	f->WriteInt( file.planes.Num() );
	f->Write( file.planes.Ptr(), file.planes.Num() * 16 );
	f->WriteInt( file.vertices.Num() );
	f->Write( file.vertices.Ptr(), file.vertices.Num() * 12 );
	f->WriteInt( file.edges.Num() );
	f->Write( file.edges.Ptr(), file.edges.Num() * 12 );
	f->WriteInt( file.edgeIndex.Num() );
	f->Write( file.edgeIndex.Ptr(), file.edgeIndex.Num() * 4 );
	f->WriteInt( file.reach.Num() );
	for ( int i = 0; i < file.reach.Num(); i++ ) {
		jaAASReach r = file.reach[i];
		r.next = (int)JA_AASReachPointer( r.next );
		r.revNext = (int)JA_AASReachPointer( r.revNext );
		f->Write( &r, 32 );
	}
	f->WriteInt( file.areas.Num() );
	for ( int i = 0; i < file.areas.Num(); i++ ) {
		jaAASFileArea a = file.areas[i];
		a.reach = (int)JA_AASReachPointer( a.reach );
		a.revReach = (int)JA_AASReachPointer( a.revReach );
		f->Write( &a, 28 );
	}
	f->WriteInt( file.nodes.Num() );
	f->Write( file.nodes.Ptr(), file.nodes.Num() * 12 );
	f->WriteInt( file.portals.Num() );
	f->Write( file.portals.Ptr(), file.portals.Num() * 12 );
	f->WriteInt( file.portalIndex.Num() );
	f->Write( file.portalIndex.Ptr(), file.portalIndex.Num() * 4 );
	f->WriteInt( file.clusters.Num() );
	f->Write( file.clusters.Ptr(), file.clusters.Num() * 16 );
	f->WriteInt( file.obstaclePVS.Num() );
	f->Write( file.obstaclePVS.Ptr(), file.obstaclePVS.Num() );
	f->WriteInt( file.reachNames.Num() );
	f->Write( file.reachNames.Ptr(), file.reachNames.Num() * 132 );
}

bool JA_AASWriteFile( const jaAASStore &file, const char *name ) {
	JA_Printf( "[Writing AAS]\n" );
	idStr text;
	JA_AASWriteText( file, text );
	idFile *f = fileSystem->OpenFileWrite( name );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", name );
		return false;
	}
	f->Write( text.c_str(), text.Length() );
	fileSystem->CloseFile( f );
	idStr binName = name;
	binName += "b";
	f = fileSystem->OpenFileWrite( binName );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", binName.c_str() );
		return false;
	}
	JA_AASWriteBinary( file, f );
	fileSystem->CloseFile( f );
	return true;
}

void JA_AASFileStats( const jaAASStore &file ) {
	JA_AASLog( "[AAS File]\n" );
	JA_AASLog( "%6d planes (%d kB)\n", file.planes.Num(), ( file.planes.Num() * 16 ) >> 10 );
	JA_AASLog( "%6d vertices (%d kB)\n", file.vertices.Num(), ( file.vertices.Num() * 12 ) >> 10 );
	JA_AASLog( "%6d edges (%d kB)\n", file.edges.Num() - 1, ( file.edges.Num() * 12 ) >> 10 );
	JA_AASLog( "%6d edge indices (%d kB)\n", file.edgeIndex.Num(), ( file.edgeIndex.Num() * 4 ) >> 10 );
	JA_AASLog( "%6d reachabilities (%d kB)\n", file.reach.Num(), ( file.reach.Num() * 32 ) >> 10 );
	JA_AASLog( "%6d areas (%d kB)\n", file.areas.Num() - 1, ( file.areas.Num() * 28 ) >> 10 );
	JA_AASLog( "%6d nodes (%d kB)\n", file.nodes.Num() - 1, ( file.nodes.Num() * 12 ) >> 10 );
	JA_AASLog( "%6d portals (%d kB)\n", file.portals.Num() - 1, ( file.portals.Num() * 12 ) >> 10 );
	JA_AASLog( "%6d portal indices (%d kB)\n", file.portalIndex.Num(), ( file.portalIndex.Num() * 4 ) >> 10 );
	JA_AASLog( "%6d clusters (%d kB)\n", file.clusters.Num() - 1, ( file.clusters.Num() * 16 ) >> 10 );
	JA_AASLog( "%6d obstacle PVS (%d kB)\n", file.obstaclePVS.Num(), file.obstaclePVS.Num() >> 10 );
	JA_AASLog( "----------------\n" );
	int size = ( ( file.portals.Num() + file.nodes.Num() + file.edges.Num() + 15 + file.vertices.Num() ) * 3 +
		( file.clusters.Num() + file.reach.Num() * 2 + file.planes.Num() ) * 4 + file.areas.Num() * 7 + file.portalIndex.Num() +
		file.edgeIndex.Num() ) * 4 + file.obstaclePVS.Num();
	JA_AASLog( "%6d kB file size\n", (unsigned int)size >> 10 );
	int travelTimes = 0;
	for ( int i = 0; i < file.areas.Num(); i++ ) {
		const jaAASFileArea &a = file.areas[i];
		if ( ( a.flags & 2 ) == 0 ) {
			continue;
		}
		int numReach = 0;
		for ( int r = a.reach; r != 0; r = file.reach[r - 1].next ) {
			numReach++;
		}
		int numRev = 0;
		for ( int r = a.revReach; r != 0; r = file.reach[r - 1].revNext ) {
			numRev++;
		}
		travelTimes += numReach * numRev;
	}
	JA_AASLog( "%6d kB area travel time cache\n", (unsigned int)( travelTimes * 2 ) >> 10 );
	int sum = 0;
	int sumSqr = 0;
	for ( int i = 0; i < file.clusters.Num(); i++ ) {
		int n = file.clusters[i].numReachableAreas;
		sum += n;
		sumSqr += n * n;
	}
	JA_AASLog( "%6d MB max routing cache\n", (unsigned int)( ( file.portals.Num() * sum + sumSqr ) * 3 ) >> 20 );
}
