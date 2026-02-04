#ifndef __GAME_ETQW_DAMAGE_H__
#define __GAME_ETQW_DAMAGE_H__

class idEntity;
typedef struct etqwDamage_s etqwDamage_t;

const etqwDamage_t*	Etqw_FindDamage( const char* name );
const etqwDamage_t*	Etqw_DamageByIndex( int index );
float				Etqw_DamageAmount( const etqwDamage_t* damage, const idEntity* ent, bool& noScale );
void				Etqw_ApplyDamage( idEntity* ent, idEntity* inflictor, idEntity* attacker, const idVec3& dir, const etqwDamage_t* damage, float damageScale, const trace_t* collision );
void				Etqw_ApplyDamageAmount( idEntity* ent, idEntity* inflictor, idEntity* attacker, const idVec3& dir, float amount, int location );
void				Etqw_ApplyFatalDamage( idEntity* ent, idEntity* inflictor, idEntity* attacker, const idVec3& dir, const etqwDamage_t* damage );
void				Etqw_RadiusDamage( const idVec3& origin, idEntity* inflictor, idEntity* attacker, idEntity* ignoreDamage, idEntity* ignorePush, const etqwDamage_t* damage, float dmgPower, float radiusScale );
void				Etqw_DamageShutdown( void );
void				Etqw_DamageStats( idEntity* victim, idEntity* inflictor, idEntity* attacker, int oldHealth, int newHealth );
float				Etqw_BulletRangeScale( const idDict& projectileDict, float fraction );
bool				Etqw_RecordsHitStats( const idDict& projectileDict, const idEntity* owner );
const char*			Etqw_CurrentPlayerDamage( void );
void				Etqw_ClientHealthChanged( idEntity* ent, int oldHealth, int newHealth );
bool				Etqw_TargetFilterMatches( const char* name, const idEntity* ent );
void				Etqw_DamageVehicleParts( idEntity* ent, idEntity* attacker, float damage, bool noScale, bool checkTeam, const trace_t& collision );
float				Etqw_VehicleArmorScale( const idEntity* ent );

#endif
