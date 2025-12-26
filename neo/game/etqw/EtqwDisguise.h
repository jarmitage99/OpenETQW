#ifndef __GAME_ETQW_DISGUISE_H__
#define __GAME_ETQW_DISGUISE_H__

#include "Entity.h"
#include "physics/Physics_Monster.h"

class idPlayer;
class etqwTeamInfo;

bool				Etqw_PlayerIsDisguised( const idPlayer* player );
idPlayer*			Etqw_PlayerDisguiseClient( const idPlayer* player );
const idEntity*		Etqw_DisguiseEntity( const idEntity* ent );
const char*			Etqw_PlayerDisguiseClass( const idPlayer* player );
etqwTeamInfo*		Etqw_PlayerDisguiseTeam( const idPlayer* player );
const char*			Etqw_PlayerDisguiseName( const idPlayer* player );
void				Etqw_PlayerDropDisguise( idPlayer* player );
void				Etqw_PlayerMeleeDamageDealt( idPlayer* player );
void				Etqw_PlayerCreateBody( idPlayer* player );
void				Etqw_DisguiseMapShutdown( void );

class etqwPlayerBody : public idAnimatedEntity {
public:
	CLASS_PROTOTYPE( etqwPlayerBody );

							etqwPlayerBody( void );
	virtual					~etqwPlayerBody( void );

	void					Spawn( void );
	virtual void			Think( void );
	virtual bool			GetPhysicsToVisualTransform( idVec3& origin, idMat3& axis );

	void					Init( idPlayer* player );
	virtual void			WriteToSnapshot( idBitMsgDelta &msg ) const;
	virtual void			ReadFromSnapshot( const idBitMsgDelta &msg );
	virtual void			ClientPredictionThink( void );
	idPlayer*				GetClient( void ) const;
	const char*				GetClassName( void ) const { return className.c_str(); }
	etqwTeamInfo*			GetTeam( void ) const { return team; }
	const idMat3&			GetViewAxis( void ) const { return viewAxis; }

private:
	void					LinkCombat( void );
	void					SetupBody( void );

	idEntityPtr< idPlayer >	client;
	idStr					className;
	etqwTeamInfo*			team;
	int						creationTime;
	float					viewYaw;
	idMat3					viewAxis;
	int						torsoAnimNum;
	int						torsoAnimStartTime;
	int						legsAnimNum;
	int						legsAnimStartTime;
	int						netTeamIndex;
	bool					netSetupPending;
	idClipModel*			combatModel;
	idPhysics_Monster		physicsObj;
};

#endif
