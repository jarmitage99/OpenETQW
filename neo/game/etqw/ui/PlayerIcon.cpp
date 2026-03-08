#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/PlayerIcon.h"
#include "Player.h"
#include "etqw/ui/WorldToScreen.h"

void sdPlayerIconSet::GetPosition( idPlayer *player, jointHandle_t joint, float offset, idVec3& origin ) {
	if ( UI_GetPlayerIconProxyPosition( player, origin ) ) {
		return;
	}

	if ( joint != INVALID_JOINT ) {
		idMat3 tempAxis;
		player->GetJointWorldTransform( joint, gameLocal.time, origin, tempAxis );
	} else {
		origin = player->GetRenderEntity()->origin;
		origin.z += player->GetPhysics()->GetBounds()[ 1 ].z;
	}

	origin.z += offset;
}
