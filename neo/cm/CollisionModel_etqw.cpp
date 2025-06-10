#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "renderer/Material.h"

#include "cm/CollisionModel_local.h"

static int CM_DominantAxis( const idVec3 &n ) {
	float a = idMath::Fabs( n.x ), b = idMath::Fabs( n.y ), c = idMath::Fabs( n.z );
	if ( a >= b && a >= c ) {
		return 0;
	}
	if ( b >= c ) {
		return 1;
	}
	return 2;
}

void CM_SetPolygonTexture( cm_polygon_t *p, const idFixedWinding &w ) {
	p->texAxis[0] = p->texAxis[1] = p->texAxis[2] = p->texAxis[3] = 0.0f;
	p->texOffset[0] = p->texOffset[1] = 0;
	const int n = w.GetNumPoints();
	if ( n < 3 ) {
		return;
	}
	const int k = CM_DominantAxis( p->plane.Normal() );
	const int iu = ( k + 1 ) % 3, iv = ( k + 2 ) % 3;

	int best[3] = { 0, 1, 2 };
	float bestArea = 0.0f;
	for ( int i = 1; i < n - 1; i++ ) {
		for ( int j = i + 1; j < n; j++ ) {
			float area = ( w[i][iu] - w[0][iu] ) * ( w[j][iv] - w[0][iv] ) - ( w[j][iu] - w[0][iu] ) * ( w[i][iv] - w[0][iv] );
			if ( idMath::Fabs( area ) > idMath::Fabs( bestArea ) ) {
				bestArea = area;
				best[1] = i;
				best[2] = j;
			}
		}
	}
	if ( idMath::Fabs( bestArea ) < 1e-6f ) {
		return;
	}
	const idVec5 &p0 = w[best[0]], &p1 = w[best[1]], &p2 = w[best[2]];
	const double du1 = p1[iu] - p0[iu], dv1 = p1[iv] - p0[iv];
	const double du2 = p2[iu] - p0[iu], dv2 = p2[iv] - p0[iv];
	const double det = du1 * dv2 - du2 * dv1;
	for ( int c = 0; c < 2; c++ ) {
		const int sc = 3 + c;
		const double d1 = p1[sc] - p0[sc], d2 = p2[sc] - p0[sc];
		const double au = ( d1 * dv2 - d2 * dv1 ) / det;
		const double av = ( du1 * d2 - du2 * d1 ) / det;
		double offset = p0[sc] - au * p0[iu] - av * p0[iv];
		p->texAxis[c] = (float)au;
		p->texAxis[2 + c] = (float)av;
		offset -= floor( offset );
		int o = (int)( offset * 65536.0 + 0.5 );
		p->texOffset[c] = (unsigned short)( o & 0xffff );
	}
}
