#include "tools/ja/ja_mesh.h"

namespace {

struct lwoReader {
	const byte *	data;
	int				size;
	int				pos;

	bool			End() const { return pos >= size; }
	int				U16() { int v = ( data[pos] << 8 ) | data[pos + 1]; pos += 2; return v; }
	int				U32() { int v = ( data[pos] << 24 ) | ( data[pos + 1] << 16 ) | ( data[pos + 2] << 8 ) | data[pos + 3]; pos += 4; return v; }
	float			F32() { int v = U32(); float f; memcpy( &f, &v, 4 ); return f; }
	int				VX() { return data[pos] == 0xff ? ( U32() & 0xffffff ) : U16(); }
	idStr			S0() {
		idStr s;
		int start = pos;
		while ( pos < size && data[pos] ) {
			s += (char)data[pos++];
		}
		pos++;
		if ( ( pos - start ) & 1 ) {
			pos++;
		}
		return s;
	}
};

}

bool jaMesh::LoadLWO( const char *path ) {
	verts.Clear();
	bounds.Clear();
	byte *buffer;
	int len = fileSystem->ReadFile( path, (void **)&buffer );
	if ( len < 12 ) {
		JA_Warning( "ja: couldn't load %s", path );
		return false;
	}
	if ( memcmp( buffer, "FORM", 4 ) || memcmp( buffer + 8, "LWO2", 4 ) ) {
		JA_Warning( "ja: %s is not an LWO2 file", path );
		fileSystem->FreeFile( buffer );
		return false;
	}
	idList<idVec3> points;
	idList<idVec2> pointUV;
	idHashIndex vmadHash;
	idList<int> vmadPoint, vmadPoly;
	idList<idVec2> vmadUV;
	idList<int> polyStart, polyIndexes;
	points.SetGranularity( 65536 );
	vmadPoint.SetGranularity( 65536 );
	vmadPoly.SetGranularity( 65536 );
	vmadUV.SetGranularity( 65536 );
	polyStart.SetGranularity( 65536 );
	polyIndexes.SetGranularity( 65536 );
	verts.SetGranularity( 65536 );

	lwoReader r = { buffer, len, 12 };
	while ( r.pos + 8 <= len ) {
		char tag[5];
		memcpy( tag, buffer + r.pos, 4 );
		tag[4] = 0;
		r.pos += 4;
		int chunkSize = r.U32();
		int chunkEnd = r.pos + chunkSize;
		if ( chunkEnd > len ) {
			break;
		}
		lwoReader c = { buffer, chunkEnd, r.pos };
		if ( !strcmp( tag, "PNTS" ) && !points.Num() ) {
			while ( c.pos + 12 <= chunkEnd ) {
				idVec3 p;
				p.x = c.F32();
				p.z = c.F32();
				p.y = c.F32();
				points.Append( p );
			}
			pointUV.SetNum( points.Num() );
			for ( int i = 0; i < points.Num(); i++ ) {
				pointUV[i].Zero();
			}
		} else if ( !strcmp( tag, "VMAP" ) || !strcmp( tag, "VMAD" ) ) {
			bool discontinuous = tag[3] == 'D';
			if ( memcmp( buffer + c.pos, "TXUV", 4 ) ) {
				r.pos = chunkEnd + ( chunkSize & 1 );
				continue;
			}
			c.pos += 4;
			int dim = c.U16();
			c.S0();
			while ( !c.End() ) {
				int v = c.VX();
				int poly = discontinuous ? c.VX() : -1;
				idVec2 uv( 0, 0 );
				for ( int d = 0; d < dim; d++ ) {
					float f = c.F32();
					if ( d < 2 ) {
						uv[d] = f;
					}
				}
				if ( discontinuous ) {
					vmadHash.Add( v * 31 + poly, vmadPoint.Num() );
					vmadPoint.Append( v );
					vmadPoly.Append( poly );
					vmadUV.Append( uv );
				} else if ( v < pointUV.Num() ) {
					pointUV[v] = uv;
				}
			}
		} else if ( !strcmp( tag, "POLS" ) && !memcmp( buffer + c.pos, "FACE", 4 ) ) {
			c.pos += 4;
			while ( !c.End() ) {
				int n = c.U16() & 0x3ff;
				polyStart.Append( polyIndexes.Num() );
				for ( int i = 0; i < n; i++ ) {
					polyIndexes.Append( c.VX() );
				}
			}
		}
		r.pos = chunkEnd + ( chunkSize & 1 );
	}
	fileSystem->FreeFile( buffer );

	for ( int p = 0; p < polyStart.Num(); p++ ) {
		int first = polyStart[p];
		int n = ( p + 1 < polyStart.Num() ? polyStart[p + 1] : polyIndexes.Num() ) - first;
		jaMeshVert pv[64];
		if ( n < 3 || n > 64 ) {
			continue;
		}
		bool ok = true;
		for ( int i = 0; i < n; i++ ) {
			int v = polyIndexes[first + i];
			if ( v >= points.Num() ) {
				ok = false;
				break;
			}
			idVec2 uv = pointUV[v];
			for ( int h = vmadHash.First( v * 31 + p ); h >= 0; h = vmadHash.Next( h ) ) {
				if ( vmadPoint[h] == v && vmadPoly[h] == p ) {
					uv = vmadUV[h];
					break;
				}
			}
			pv[i].xyz = points[v];
			pv[i].point = v;
			pv[i].st.Set( uv.x, 1.0f - uv.y );
		}
		if ( !ok ) {
			continue;
		}
		for ( int i = 2; i < n; i++ ) {
			verts.Append( pv[0] );
			verts.Append( pv[i - 1] );
			verts.Append( pv[i] );
		}
	}
	for ( int i = 0; i < points.Num(); i++ ) {
		bounds.AddPoint( points[i] );
	}
	idList<idVec3> pointNormals;
	pointNormals.SetNum( points.Num() );
	for ( int i = 0; i < points.Num(); i++ ) {
		pointNormals[i].Zero();
	}
	for ( int i = 0; i + 2 < verts.Num(); i += 3 ) {
		const idVec3 &a = verts[i].xyz, &b = verts[i + 1].xyz, &c = verts[i + 2].xyz;
		idVec3 n = ( c - a ).Cross( b - a );
		n.Normalize();
		for ( int k = 0; k < 3; k++ ) {
			pointNormals[ verts[i + k].point ] += n;
		}
	}
	for ( int i = 0; i < points.Num(); i++ ) {
		pointNormals[i].Normalize();
	}
	for ( int i = 0; i < verts.Num(); i++ ) {
		verts[i].normal = pointNormals[ verts[i].point ];
	}
	return verts.Num() > 0;
}

static float JA_VertexScore( int numActive, int cachePos ) {
	if ( numActive == 0 ) {
		return -1.0f;
	}
	float s = 0.0f;
	if ( cachePos >= 0 ) {
		if ( cachePos < 3 ) {
			s = 0.75f;
		} else {
			const float b = (float)( 1.0 - ( cachePos - 3 ) * 0.03448275849223137 );
			s = (float)pow( (double)b, 1.5 );
		}
	}
	const float v = (float)pow( (double)numActive, -0.5 );
	return (float)( (double)v + v + s );
}

static void JA_ForsythOrder( const idList<int> &idx, int numVerts, idList<int> &out ) {
	const int numTris = idx.Num() / 3;
	idList<int> numActive, cachePos, triStart, triList;
	idList<float> score, triScore;
	numActive.SetNum( numVerts );
	cachePos.SetNum( numVerts );
	triStart.SetNum( numVerts + 1 );
	score.SetNum( numVerts );
	for ( int v = 0; v < numVerts; v++ ) {
		numActive[v] = 0;
		cachePos[v] = -1;
	}
	for ( int i = 0; i < idx.Num(); i++ ) {
		numActive[ idx[i] ]++;
	}
	int sum = 0;
	for ( int v = 0; v < numVerts; v++ ) {
		triStart[v] = sum;
		sum += numActive[v];
	}
	triStart[numVerts] = sum;
	triList.SetNum( idx.Num() );
	idList<int> fill;
	fill.SetNum( numVerts );
	for ( int v = 0; v < numVerts; v++ ) {
		fill[v] = 0;
	}
	for ( int i = 0; i < idx.Num(); i++ ) {
		const int v = idx[i];
		triList[ triStart[v] + fill[v]++ ] = i / 3;
	}
	const idList<int> numTrisOf = fill;
	for ( int v = 0; v < numVerts; v++ ) {
		score[v] = JA_VertexScore( numActive[v], -1 );
	}
	triScore.SetNum( numTris );
	for ( int i = 0; i < idx.Num(); i++ ) {
		if ( i % 3 == 0 ) {
			triScore[ i / 3 ] = 0.0f;
		}
		triScore[ i / 3 ] = score[ idx[i] ] + triScore[ i / 3 ];
	}
	auto bestAll = [&]() {
		int best = -1;
		float bs = 0.0f;
		for ( int t = 0; t < numTris; t++ ) {
			const float s = triScore[t];
			if ( s < 0.0f ) {
				continue;
			}
			if ( bs < s || best == -1 ) {
				best = t;
				bs = s;
			}
		}
		return best;
	};
	int entries[128];
	int count = 0, maxCount = 0;
	out.Clear();
	int best = bestAll();
	while ( best != -1 ) {
		const int *tv = &idx[ best * 3 ];
		for ( int k = 0; k < 3; k++ ) {
			const int v = tv[k];
			int e = cachePos[v];
			if ( e == -1 ) {
				e = count++;
			}
			for ( ; e > 0; e-- ) {
				entries[e] = entries[e - 1];
			}
			entries[0] = v;
			if ( count > maxCount ) {
				maxCount = count;
			}
			for ( int i = 0; i < count; i++ ) {
				cachePos[ entries[i] ] = i;
			}
		}
		out.Append( tv[0] );
		out.Append( tv[1] );
		out.Append( tv[2] );
		for ( int k = 0; k < 3; k++ ) {
			const int v = tv[k];
			for ( int j = 0; j < numTrisOf[v]; j++ ) {
				if ( triList[ triStart[v] + j ] == best ) {
					triList[ triStart[v] + j ] = -1;
					numActive[v]--;
				}
			}
		}
		triScore[best] = -1.0f;
		for ( int i = 0; i < count; i++ ) {
			cachePos[ entries[i] ] = i;
		}
		if ( count > 32 ) {
			for ( int i = 32; i < count; i++ ) {
				cachePos[ entries[i] ] = -1;
			}
			count = 32;
		}
		for ( int i = 0; i < count; i++ ) {
			score[ entries[i] ] = JA_VertexScore( numActive[ entries[i] ], cachePos[ entries[i] ] );
		}
		int cand = -1;
		float cs = 0.0f;
		for ( int i = 0; i < maxCount; i++ ) {
			const int c = entries[i];
			for ( int j = 0; j < numTrisOf[c]; j++ ) {
				const int t = triList[ triStart[c] + j ];
				if ( t == -1 ) {
					continue;
				}
				float s = 0.0f;
				s = score[ idx[ t * 3 + 0 ] ] + s;
				s = score[ idx[ t * 3 + 1 ] ] + s;
				s = score[ idx[ t * 3 + 2 ] ] + s;
				triScore[t] = s;
				if ( cs < s || cand == -1 ) {
					cand = t;
					cs = s;
				}
			}
		}
		if ( cand != -1 && !( triScore[cand] < 1.0f ) ) {
			best = cand;
			continue;
		}
		for ( int i = 0; i < idx.Num(); i++ ) {
			const int t = i / 3;
			if ( triScore[t] < 0.0f ) {
				continue;
			}
			if ( i % 3 == 0 ) {
				triScore[t] = 0.0f;
			}
			triScore[t] = score[ idx[i] ] + triScore[t];
		}
		best = bestAll();
	}
}

static void JA_OrderIndexes( const idList<int> &old, int numVerts, idList<int> &out ) {
	const int numTris = old.Num() / 3;
	idList<bool> used;
	used.SetNum( numTris );
	for ( int t = 0; t < numTris; t++ ) {
		used[t] = false;
	}
	idList<int> head, next;
	head.SetNum( numVerts );
	next.SetNum( old.Num() );
	for ( int v = 0; v < numVerts; v++ ) {
		head[v] = -1;
	}
	for ( int i = 0; i < old.Num(); i++ ) {
		next[i] = head[ old[i] ];
		head[ old[i] ] = i;
	}
	out.Clear();
	int start = 0;
	while ( out.Num() != old.Num() ) {
		while ( used[start] ) {
			start++;
		}
		int tri = start;
		while ( 1 ) {
			const int *b = &old[ tri * 3 ];
			out.Append( b[0] );
			out.Append( b[1] );
			out.Append( b[2] );
			used[tri] = true;
			int found = -1;
			for ( int i = 0; i < 3 && found < 0; i++ ) {
				const int v1 = b[i], v2 = b[ ( i + 1 ) % 3 ];
				for ( int r = head[v1]; r >= 0; r = next[r] ) {
					const int t = r / 3;
					if ( used[t] ) {
						continue;
					}
					if ( old[ t * 3 ] == v2 || old[ t * 3 + 1 ] == v2 || old[ t * 3 + 2 ] == v2 ) {
						found = t;
						break;
					}
				}
			}
			if ( found < 0 ) {
				break;
			}
			tri = found;
		}
	}
}

static int JA_MeshCost( const idList<int> &idx ) {
	int cache[24];
	for ( int i = 0; i < 24; i++ ) {
		cache[i] = -1;
	}
	int fifo = 0, loads = 0;
	for ( int i = 0; i < idx.Num(); i++ ) {
		int j;
		for ( j = 0; j < 24; j++ ) {
			if ( cache[ ( j + fifo ) % 24 ] == idx[i] ) {
				break;
			}
		}
		if ( j == 24 ) {
			loads++;
			cache[ fifo % 24 ] = idx[i];
			fifo++;
		}
	}
	return loads;
}

void jaMesh::EngineOrder() {
	idList<jaMeshVert> uniq;
	idList<int> idx;
	idHashIndex hash;
	for ( int i = 0; i < verts.Num(); i++ ) {
		const jaMeshVert &v = verts[i];
		const int key = v.point;
		int found = -1;
		for ( int h = hash.First( key ); h >= 0; h = hash.Next( h ) ) {
			if ( uniq[h].point == v.point && uniq[h].st == v.st ) {
				found = h;
				break;
			}
		}
		if ( found < 0 ) {
			found = uniq.Num();
			hash.Add( key, found );
			uniq.Append( v );
		}
		idx.Append( found );
	}
	idList<int> forsyth, ordered;
	JA_ForsythOrder( idx, uniq.Num(), forsyth );
	JA_OrderIndexes( idx, uniq.Num(), ordered );
	const idList<int> &order = JA_MeshCost( forsyth ) < JA_MeshCost( ordered ) ? forsyth : ordered;

	idList<idVec3> tan, bitan;
	tan.SetNum( uniq.Num() );
	bitan.SetNum( uniq.Num() );
	for ( int i = 0; i < uniq.Num(); i++ ) {
		tan[i].Zero();
		bitan[i].Zero();
	}
	for ( int i = 0; i + 2 < order.Num(); i += 3 ) {
		const jaMeshVert &a = uniq[ order[i] ], &b = uniq[ order[i + 1] ], &c = uniq[ order[i + 2] ];
		const idVec3 d0 = b.xyz - a.xyz, d1 = c.xyz - a.xyz;
		const float s0 = b.st.x - a.st.x, t0 = b.st.y - a.st.y, s1 = c.st.x - a.st.x, t1 = c.st.y - a.st.y;
		const float area = s0 * t1 - t0 * s1;
		const float inva = area < 0.0f ? -1.0f : 1.0f;
		idVec3 tv = ( d0 * t1 - d1 * t0 ) * inva;
		idVec3 bv = ( d1 * s0 - d0 * s1 ) * inva;
		tv.Normalize();
		bv.Normalize();
		for ( int k = 0; k < 3; k++ ) {
			tan[ order[i + k] ] += tv;
			bitan[ order[i + k] ] += bv;
		}
	}
	for ( int i = 0; i < uniq.Num(); i++ ) {
		const idVec3 &n = uniq[i].normal;
		idVec3 t = tan[i] - n * ( tan[i] * n );
		t.Normalize();
		uniq[i].tangent.ToVec3() = t;
		uniq[i].tangent.w = n.Cross( t ) * bitan[i] < 0.0f ? -1.0f : 1.0f;
	}
	verts.SetNum( order.Num() );
	for ( int i = 0; i < order.Num(); i++ ) {
		verts[i] = uniq[ order[i] ];
	}
}
