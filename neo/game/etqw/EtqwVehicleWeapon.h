#ifndef __GAME_ETQW_VEHICLEWEAPON_H__
#define __GAME_ETQW_VEHICLEWEAPON_H__

#include "etqw/EtqwVehicleView.h"

class etqwVehicle;

namespace etqwScript {
class idScriptObject;
class idThread;
}

class etqwVehicleWeapon : public idClass {
public:
	CLASS_PROTOTYPE( etqwVehicleWeapon );

							etqwVehicleWeapon( void );
	virtual					~etqwVehicleWeapon( void );

	bool					Setup( etqwVehicle* vehicle, int position, const idDict& weaponParms, const etqwVehicleWeaponInfo_t& info );
	bool					Update( float msec );
	void					OnPlayerChanged( void );
	void					SetState( const char* state );
	void					SetTarget( const idVec3& target, bool enabled );

	idPlayer*				GetPlayer( void ) const;
	etqwVehicle*			GetVehicle( void ) const { return vehicle; }
	int						GetPosition( void ) const { return position; }
	const idDict&			GetParms( void ) const { return parms; }
	const char*				GetName( void ) const { return name.c_str(); }

	virtual etqwScript::idScriptObject*	GetEtqwScriptObject( void ) const { return scriptObject; }

private:
	void					UpdateScript( void );

	etqwVehicle*			vehicle;
	int						position;
	idDict					parms;
	idStr					name;
	etqwScript::idScriptObject*	scriptObject;
	etqwScript::idThread*	thread;
	idStr					idealState;
	bool					hasAimer;
	etqwTurretAimer			aimer;
	bool					manualTarget;
	idVec3					manualTargetPos;
};

#endif
