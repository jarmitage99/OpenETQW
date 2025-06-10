#include "sys/platform.h"
#include "renderer/Material.h"
#include "renderer/SurfaceTypeMap.h"

#include "cm/CollisionModel_local.h"

const char *idCollisionModelManagerLocal::GetSurfaceType( const contactInfo_t &contact, idVec3 *color ) {
	if ( color ) {
		color->Set( 1.0f, 1.0f, 1.0f );
	}
	const idMaterial *material = contact.material;
	if ( !material ) {
		return "";
	}
	const idSurfaceTypeMap *stm = material->GetSurfaceTypeMap();
	const cm_polygon_t *poly = contact.polygon;
	if ( stm && poly ) {
		const idVec3 &n = poly->plane.Normal();
		int k = 0;
		if ( idMath::Fabs( n.y ) > idMath::Fabs( n.x ) ) {
			k = 1;
		}
		if ( idMath::Fabs( n.z ) > idMath::Fabs( n[k] ) ) {
			k = 2;
		}
		const float u = contact.point[ ( k + 1 ) % 3 ], v = contact.point[ ( k + 2 ) % 3 ];
		idVec2 tc;
		tc.x = poly->texAxis[0] * u + poly->texAxis[2] * v + poly->texOffset[0] * ( 1.0f / 65536.0f );
		tc.y = poly->texAxis[1] * u + poly->texAxis[3] * v + poly->texOffset[1] * ( 1.0f / 65536.0f );
		const char *type = stm->GetSurfaceType( tc, color );
		if ( type ) {
			return type;
		}
	}
	return material->GetSurfaceTypeName();
}
