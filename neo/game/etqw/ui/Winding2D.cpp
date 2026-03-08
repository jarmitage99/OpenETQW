#include "etqw/ui/UiLib.h"

#include "etqw/ui/Winding2D.h"

#define	EDGE_LENGTH		0.2f

void sdWinding2D::Rotation( const idVec2& org, float angle ) {
	float s, c;
	idMath::SinCos( angle, s, c );
	idMat2 mat( c, s, -s, c );

	int i;
	for ( i = 0; i < numPoints; i++ ) {
		p[ i ] -= org;
		p[ i ] *= mat;
		p[ i ] += org;
	}
}

void sdWinding2D::RotationST( const idVec2& org, float angle ) {
	float s, c;
	idMath::SinCos( angle, s, c );
	idMat2 mat( c, s, -s, c );

	int i;
	for ( i = 0; i < numPoints; i++ ) {
		st[ i ] -= org;
		st[ i ] *= mat;
		st[ i ] += org;
	}
}

bool sdWinding2D::ClipByBounds( const sdBounds2D& bounds, const float epsilon ) {
	sdBounds2D boundsLocal;
	GetBounds( boundsLocal );
	if( !boundsLocal.IntersectsBounds( bounds )) {
		Clear();
		return true;
	}

	if( bounds.ContainsBounds( boundsLocal ) ) {
		return false;
	}

	for( int plane = 0; plane < 4; plane++ ) {
		int axis = plane >> 1;
		float sign = ( plane & 1 ) ? -1.0f : 1.0f;
		float limit = ( plane & 1 ) ? bounds.GetMaxs()[ axis ] : bounds.GetMins()[ axis ];

		idVec2 verts[ MAX_POINTS ];
		idVec2 sts[ MAX_POINTS ];
		int count = numPoints;
		for( int i = 0; i < count; i++ ) {
			verts[ i ] = p[ i ];
			sts[ i ] = st[ i ];
		}

		Clear();
		for( int i = 0; i < count; i++ ) {
			int j = ( i + 1 ) % count;
			float dist0 = sign * ( verts[ i ][ axis ] - limit );
			float dist1 = sign * ( verts[ j ][ axis ] - limit );
			if ( dist0 >= 0.0f && numPoints < MAX_POINTS ) {
				AddPoint( verts[ i ], sts[ i ] );
			}
			if ( ( dist0 < 0.0f ) != ( dist1 < 0.0f ) && numPoints < MAX_POINTS ) {
				float frac = dist0 / ( dist0 - dist1 );
				AddPoint( verts[ i ] + frac * ( verts[ j ] - verts[ i ] ), sts[ i ] + frac * ( sts[ j ] - sts[ i ] ) );
			}
		}
	}

	return numPoints == 0;
}
