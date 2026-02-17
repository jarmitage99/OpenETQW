#ifndef __GAME_ETQW_TURRET_H__
#define __GAME_ETQW_TURRET_H__

#include "etqw/EtqwEntities.h"
#include "etqw/EtqwVehicleView.h"

class etqwDefenceTurret : public etqwScriptEntity {
public:
	CLASS_PROTOTYPE( etqwDefenceTurret );

							etqwDefenceTurret( void );
	virtual					~etqwDefenceTurret( void );

	void					Spawn( void );
	virtual void			PostThink( void );
	virtual void			WriteToSnapshot( idBitMsgDelta &msg ) const;
	virtual void			ReadFromSnapshot( const idBitMsgDelta &msg );
	virtual void			ClientPredictionThink( void );
	virtual void			OnPlayerEntered( idPlayer* player, int index );
	virtual void			OnPlayerExited( idPlayer* player, int index );

	void					SetTargetEntity( idEntity* entity );
	idEntity*				GetTargetEntity( void ) const { return target.GetEntity(); }
	void					SetStartTurn( int time ) { startTurn = time; }
	void					SetDisabled( bool value );
	bool					IsDisabled( void ) const { return disabled; }
	static idVec3			GetTargetPosition( idEntity* entity );

private:
	void					UpdateTarget( void );
	void					UpdatePlayerTarget( idPlayer* player );
	bool					ValidateTarget( void );
	bool					InFiringRange( const idVec3& targetPos );
	void					AcquireTarget( void );
	void					BeginAttack( void );
	void					EndAttack( void );

	etqwTurretAimer			aimer;
	idEntityPtr< idEntity >	target;
	bool					disabled;
	bool					hasTarget;
	bool					attacking;
	int						acquireWaitTime;
	int						startTurn;
	int						nextTargetAcquireTime;
	int						netTargetSpawnId;
};

#endif
