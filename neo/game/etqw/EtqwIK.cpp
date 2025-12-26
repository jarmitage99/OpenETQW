#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "Game_local.h"
#include "Player.h"
#include "gamesys/SysCvar.h"

#include "etqw/EtqwIK.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/script/Script_Events.h"

using etqwScript::EventArgInt;
using etqwScript::EventArgEntity;

static const int ETQW_IK_NUM_ARMS = 2;

static const char* playerArmJointKeys[ ETQW_IK_NUM_ARMS ][ 3 ] = {
	{ "bone_left_shoulder", "bone_left_elbow", "bone_left_hand" },
	{ "bone_right_shoulder", "bone_right_elbow", "bone_right_hand" },
};

static const char* playerArmJointDefaults[ ETQW_IK_NUM_ARMS ][ 3 ] = {
	{ "LeftArm", "LeftForeArm", "LeftHand" },
	{ "RightArm", "RightForeArm", "RightHand" },
};

static bool SolveTwoBones( const idVec3 &startPos, const idVec3 &endPos, const idVec3 &dir, float len0, float len1, idVec3 &jointPos ) {
	idVec3 vec0 = endPos - startPos;
	float lengthSqr = vec0.LengthSqr();
	float lengthInv = idMath::InvSqrt( lengthSqr );
	float length = lengthInv * lengthSqr;
	if ( length > len0 + len1 || length < idMath::Fabs( len0 - len1 ) ) {
		jointPos = startPos + 0.5f * vec0;
		return false;
	}
	vec0 *= lengthInv;
	idVec3 vec1 = dir - vec0 * ( dir * vec0 );
	vec1.Normalize();
	float x = ( length * length + len0 * len0 - len1 * len1 ) * ( 0.5f * lengthInv );
	float y = idMath::Sqrt( len0 * len0 - x * x );
	jointPos = startPos + ( x * vec0 ) + ( y * vec1 );
	return true;
}

static float GetBoneAxis( const idVec3 &startPos, const idVec3 &endPos, const idVec3 &dir, idMat3 &axis ) {
	axis[ 0 ] = endPos - startPos;
	float length = axis[ 0 ].Normalize();
	axis[ 1 ] = dir - ( axis[ 0 ] * ( dir * axis[ 0 ] ) );
	axis[ 1 ].Normalize();
	axis[ 2 ].Cross( axis[ 1 ], axis[ 0 ] );
	return length;
}

static void GetPlayerArmJoints( idPlayer* player, jointHandle_t joints[ ETQW_IK_NUM_ARMS ][ 3 ] ) {
	const idDeclEtqwGeneric* playerClass = Etqw_FindGenericDecl( "playerClass", player->spawnArgs.GetString( "etqw_class" ) );
	const idDict* modelData = playerClass != NULL ? playerClass->FindBlock( "modelData" ) : NULL;
	idAnimator* animator = player->GetAnimator();
	for ( int i = 0; i < ETQW_IK_NUM_ARMS; i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			const char* name = modelData != NULL ? modelData->GetString( playerArmJointKeys[ i ][ j ], playerArmJointDefaults[ i ][ j ] ) : playerArmJointDefaults[ i ][ j ];
			joints[ i ][ j ] = animator->GetJointHandle( name );
		}
	}
}

void Etqw_ClearPlayerIKJoints( idPlayer* player ) {
	jointHandle_t joints[ ETQW_IK_NUM_ARMS ][ 3 ];
	GetPlayerArmJoints( player, joints );
	idAnimator* animator = player->GetAnimator();
	for ( int i = 0; i < ETQW_IK_NUM_ARMS; i++ ) {
		for ( int j = 0; j < 3; j++ ) {
			animator->SetJointAxis( joints[ i ][ j ], JOINTMOD_NONE, mat3_identity );
		}
	}
}

class etqwPlayerArmIK {
public:
							etqwPlayerArmIK( void );
	void					Init( idAnimatedEntity* target, const idDict& parms );
	void					Update( idPlayer* player, idAnimatedEntity* target );
	void					SetTargets( jointHandle_t left, jointHandle_t right ) { armTargets[ 0 ] = left; armTargets[ 1 ] = right; }

private:
	jointHandle_t			armTargets[ ETQW_IK_NUM_ARMS ];
};

etqwPlayerArmIK::etqwPlayerArmIK( void ) {
	for ( int i = 0; i < ETQW_IK_NUM_ARMS; i++ ) {
		armTargets[ i ] = INVALID_JOINT;
	}
}

void etqwPlayerArmIK::Init( idAnimatedEntity* target, const idDict& parms ) {
	idAnimator* animator = target->GetAnimator();
	const char* jointName = parms.GetString( "joint_left" );
	armTargets[ 0 ] = animator->GetJointHandle( jointName );
	if ( armTargets[ 0 ] == INVALID_JOINT ) {
		gameLocal.Warning( "sdPlayerArmIK::Init Invalid Joint '%s'", jointName );
		return;
	}
	jointName = parms.GetString( "joint_right" );
	armTargets[ 1 ] = animator->GetJointHandle( jointName );
	if ( armTargets[ 1 ] == INVALID_JOINT ) {
		gameLocal.Warning( "sdPlayerArmIK::Init Invalid Joint '%s'", jointName );
	}
}

void etqwPlayerArmIK::Update( idPlayer* player, idAnimatedEntity* target ) {
	jointHandle_t joints[ ETQW_IK_NUM_ARMS ][ 3 ];
	idMat3 targetShoulderAxis[ ETQW_IK_NUM_ARMS ];
	idMat3 targetElbowAxis[ ETQW_IK_NUM_ARMS ];
	idMat3 targetHandAxis[ ETQW_IK_NUM_ARMS ];

	Etqw_ClearPlayerIKJoints( player );
	GetPlayerArmJoints( player, joints );

	idAnimator* animator = player->GetAnimator();
	idMat3 tempAxis;
	const idVec3& modelOrigin = player->GetRenderEntity()->origin;
	const idMat3& modelAxis = player->GetRenderEntity()->axis;
	idMat3 transposeModelAxis = modelAxis.Transpose();
	const renderEntity_t* targetEntity = target->GetRenderEntity();

	for ( int i = 0; i < ETQW_IK_NUM_ARMS; i++ ) {
		if ( armTargets[ i ] == INVALID_JOINT ) {
			continue;
		}
		idMat3 handAxis;
		idVec3 handOrigin;
		animator->GetJointTransform( joints[ i ][ 2 ], gameLocal.time, handOrigin, handAxis );
		idMat3 elbowAxis;
		idVec3 elbowOrigin;
		animator->GetJointTransform( joints[ i ][ 1 ], gameLocal.time, elbowOrigin, elbowAxis );
		idMat3 shoulderAxis;
		idVec3 shoulderOrigin;
		animator->GetJointTransform( joints[ i ][ 0 ], gameLocal.time, shoulderOrigin, shoulderAxis );

		idVec3 dir = ( elbowOrigin - shoulderOrigin ) + ( elbowOrigin - handOrigin );
		dir.Normalize();

		float upperArmLength = GetBoneAxis( shoulderOrigin, elbowOrigin, dir, tempAxis );
		idMat3 upperArmToShoulderJoint = shoulderAxis * tempAxis.Transpose();
		float lowerArmLength = GetBoneAxis( elbowOrigin, handOrigin, dir, tempAxis );
		idMat3 lowerArmToElbowJoint = elbowAxis * tempAxis.Transpose();

		idVec3 targetOrigin;
		idMat3 targetAxis;
		target->GetAnimator()->GetJointTransform( armTargets[ i ], gameLocal.time, targetOrigin, targetAxis );
		targetOrigin = targetEntity->origin + targetOrigin * targetEntity->axis;
		targetHandAxis[ i ] = targetAxis * targetEntity->axis * transposeModelAxis;

		idVec3 targetOriginLocal = ( targetOrigin - modelOrigin ) * transposeModelAxis;

		SolveTwoBones( shoulderOrigin, targetOriginLocal, dir, upperArmLength, lowerArmLength, elbowOrigin );

		if ( ik_debug.GetBool() ) {
			idVec3 shoulderWorld = ( shoulderOrigin * modelAxis ) + modelOrigin;
			idVec3 elbowWorld = ( elbowOrigin * modelAxis ) + modelOrigin;
			gameRenderWorld->DebugLine( colorCyan, shoulderWorld, elbowWorld );
			gameRenderWorld->DebugLine( colorRed, elbowWorld, targetOrigin );
			gameRenderWorld->DebugBox( colorYellow, idBox( targetOrigin, idVec3( 2, 2, 2 ), mat3_identity ) );
			gameRenderWorld->DebugLine( colorGreen, elbowWorld, elbowWorld + ( ( dir * modelAxis ) * 8 ) );
		}

		GetBoneAxis( shoulderOrigin, elbowOrigin, dir, tempAxis );
		targetShoulderAxis[ i ] = upperArmToShoulderJoint * tempAxis;
		GetBoneAxis( elbowOrigin, targetOriginLocal, dir, tempAxis );
		targetElbowAxis[ i ] = lowerArmToElbowJoint * tempAxis;
	}

	for ( int i = 0; i < ETQW_IK_NUM_ARMS; i++ ) {
		if ( armTargets[ i ] == INVALID_JOINT ) {
			continue;
		}
		animator->SetJointAxis( joints[ i ][ 0 ], JOINTMOD_WORLD_OVERRIDE, targetShoulderAxis[ i ] );
		animator->SetJointAxis( joints[ i ][ 1 ], JOINTMOD_WORLD_OVERRIDE, targetElbowAxis[ i ] );
		animator->SetJointAxis( joints[ i ][ 2 ], JOINTMOD_WORLD_OVERRIDE, targetHandAxis[ i ] );
	}
	animator->CreateFrame( gameLocal.time, false );
}

void Etqw_PlayerArmIK( idPlayer* player, idAnimatedEntity* target, int left, int right ) {
	etqwPlayerArmIK ik;
	ik.SetTargets( static_cast< jointHandle_t >( left ), static_cast< jointHandle_t >( right ) );
	ik.Update( player, target );
}

class etqwScriptEntityHelper {
public:
	virtual					~etqwScriptEntityHelper( void ) { }
	virtual void			Init( etqwScriptEntity* owner, const idDict& dict ) { this->owner = owner; }
	virtual bool			Update( bool postThink ) = 0;
	virtual void			SetIKTarget( idPlayer* player, int index ) { }
	etqwScriptEntity*		GetOwner( void ) { return owner.GetEntity(); }

protected:
	idEntityPtr< etqwScriptEntity >	owner;
};

class etqwScriptEntityHelper_LegIk : public etqwScriptEntityHelper {
public:
	virtual void			Init( etqwScriptEntity* owner, const idDict& dict );
	virtual bool			Update( bool postThink );

private:
	jointHandle_t			upperLegJoint;
	jointHandle_t			middleLegJoint;
	jointHandle_t			lowerLegJoint;
};

void etqwScriptEntityHelper_LegIk::Init( etqwScriptEntity* owner, const idDict& dict ) {
	etqwScriptEntityHelper::Init( owner, dict );
	idAnimator* animator = owner->GetAnimator();
	upperLegJoint = animator->GetJointHandle( dict.GetString( "joint_upper" ) );
	if ( upperLegJoint == INVALID_JOINT ) {
		gameLocal.Warning( "sdScriptedEntityHelper_LegIk::Init Invalid Upper Leg Joint" );
	}
	middleLegJoint = animator->GetJointHandle( dict.GetString( "joint_middle" ) );
	if ( middleLegJoint == INVALID_JOINT ) {
		gameLocal.Warning( "sdScriptedEntityHelper_LegIk::Init Invalid Middle Leg Joint" );
	}
	lowerLegJoint = animator->GetJointHandle( dict.GetString( "joint_lower" ) );
	if ( lowerLegJoint == INVALID_JOINT ) {
		gameLocal.Warning( "sdScriptedEntityHelper_LegIk::Init Invalid Lower Leg Joint" );
	}
}

bool etqwScriptEntityHelper_LegIk::Update( bool postThink ) {
	if ( postThink ) {
		return true;
	}
	idAnimator* animator = GetOwner()->GetAnimator();
	animator->SetJointAxis( upperLegJoint, JOINTMOD_NONE, mat3_identity );
	animator->SetJointAxis( middleLegJoint, JOINTMOD_NONE, mat3_identity );
	animator->SetJointAxis( lowerLegJoint, JOINTMOD_NONE, mat3_identity );
	return false;
}

class etqwScriptEntityHelper_PlayerIK : public etqwScriptEntityHelper {
public:
	virtual void			Init( etqwScriptEntity* owner, const idDict& dict );
	virtual bool			Update( bool postThink );
	virtual void			SetIKTarget( idPlayer* player, int index );

private:
	int						playerIndex;
	etqwPlayerArmIK			ik;
	idEntityPtr< idPlayer >	target;
};

void etqwScriptEntityHelper_PlayerIK::Init( etqwScriptEntity* owner, const idDict& dict ) {
	etqwScriptEntityHelper::Init( owner, dict );
	playerIndex = dict.GetInt( "player_index", "0" );
	ik.Init( owner, dict );
}

bool etqwScriptEntityHelper_PlayerIK::Update( bool postThink ) {
	idPlayer* player = target.GetEntity();
	if ( !postThink || player == NULL ) {
		return true;
	}
	ik.Update( player, GetOwner() );
	return true;
}

void etqwScriptEntityHelper_PlayerIK::SetIKTarget( idPlayer* player, int index ) {
	if ( playerIndex == index ) {
		target = player;
	}
}

static idList< etqwScriptEntityHelper* > scriptEntityHelpers;

void Etqw_UpdateScriptEntityHelpers( bool postThink ) {
	for ( int i = 0; i < scriptEntityHelpers.Num(); i++ ) {
		etqwScriptEntityHelper* helper = scriptEntityHelpers[ i ];
		if ( helper->GetOwner() != NULL && helper->Update( postThink ) ) {
			continue;
		}
		delete helper;
		scriptEntityHelpers.RemoveIndex( i );
		i--;
	}
}

ETQW_OBJECT_EVENT( etqwScriptEntity, addHelper ) {
	const idDecl *decl = declManager->DeclByIndex( DECL_ETQW_STRINGMAP, EventArgInt( args, 0 ), false );
	if ( decl == NULL ) {
		return;
	}
	const idDict &dict = static_cast<const idDeclEtqwStringMap *>( decl )->dict;
	const char* type = dict.GetString( "helper_type" );
	etqwScriptEntityHelper* helper;
	if ( idStr::Icmp( type, "legIK" ) == 0 ) {
		helper = new etqwScriptEntityHelper_LegIk;
	} else if ( idStr::Icmp( type, "playerIK" ) == 0 ) {
		helper = new etqwScriptEntityHelper_PlayerIK;
	} else {
		return;
	}
	helper->Init( self, dict );
	scriptEntityHelpers.Append( helper );
}

ETQW_OBJECT_EVENT( etqwScriptEntity, setIKTarget ) {
	idEntity* other = EventArgEntity( args, 0 );
	if ( other != NULL && !other->IsType( idPlayer::Type ) ) {
		gameLocal.Error( "sdScriptEntity::Event_SetIKTarget Invalid Player" );
	}
	idPlayer* player = static_cast< idPlayer* >( other );
	int index = EventArgInt( args, 1 );
	for ( int i = 0; i < scriptEntityHelpers.Num(); i++ ) {
		if ( scriptEntityHelpers[ i ]->GetOwner() == self ) {
			scriptEntityHelpers[ i ]->SetIKTarget( player, index );
		}
	}
}
