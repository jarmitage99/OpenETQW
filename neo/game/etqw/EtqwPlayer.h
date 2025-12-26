#ifndef __GAME_ETQW_PLAYER_H__
#define __GAME_ETQW_PLAYER_H__

class idPlayer;
class idEntity;

const int	ETQW_LIMBO_FORCE_HEALTH = -100;

void		Etqw_PlayerInit( void );
void		Etqw_PlayerSpawned( idPlayer* player, bool revived, bool parachute );
bool		Etqw_PlayerTurningFrozen( const idPlayer* player );
bool		Etqw_PlayerTeleporting( const idPlayer* player );
bool		Etqw_PlayerTeleportView( const idPlayer* player, idVec3& origin, idMat3& axis );
void		Etqw_PlayerTeleportKilled( idPlayer* player );
void		Etqw_PlayerUpdateTargetLock( idPlayer* player );
idEntity*	Etqw_PlayerLockedTarget( const idPlayer* player );
void		Etqw_PlayerClearTargetLock( idPlayer* player );
bool		Etqw_PlayerTargetingInfo( const idPlayer* player, idEntity*& target, bool& previous, bool& locked, float& percent );
idEntity*	Etqw_PlayerProxy( const idPlayer* player );
class idEntity;
idEntity*	Etqw_PlayerRemoteCamera( const idPlayer* player );
bool		Etqw_PlayerIsSprinting( const idPlayer* player );
void		Etqw_PlayerWriteMoveSnapshot( const idPlayer* player, idBitMsgDelta& msg );
bool		Etqw_PlayerReadMoveSnapshot( const idPlayer* player, const idBitMsgDelta& msg );
void		Etqw_PlayerCallAnimScript( idPlayer* player, const char* name );
void		Etqw_PlayerDisableSprint( const idPlayer* player, bool disable );
bool		Etqw_PlayerRemoteCameraView( const idPlayer* player, idVec3& origin, idMat3& axis );
void		Etqw_PlayerAdjustSpeed( idPlayer* player, float& speedFwd, float& speedBack, float& speedSide, float& crouchSpeed, float& bobFrac );
void		Etqw_PlayerKilled( idPlayer* player, idEntity* inflictor, idEntity* attacker, int damage, const idVec3& dir, int location );
void		Etqw_PlayerPain( idPlayer* player, idEntity* inflictor, idEntity* attacker, int damage, const idVec3& dir, int location, const idDict& damageDict );
void		Etqw_PlayerFullyKilled( idPlayer* player );
void		Etqw_PlayerEvaluateRespawn( idPlayer* player );
bool		Etqw_PlayerIsInvulnerable( const idPlayer* player );
void		Etqw_PlayerUpdateCrosshair( idPlayer* player );
void		Etqw_CrosshairTraceIgnore( bool ignore );
idEntity*	Etqw_PlayerCrosshairUseEntity( idPlayer* player, float& distance );
void		Etqw_PlayerActivate( idPlayer* player );
void		Etqw_PlayerActivateHeld( idPlayer* player );
void		Etqw_PlayerJumpHeld( idPlayer* player );
bool		Etqw_PlayerWeaponUsed( idPlayer* player );
bool		Etqw_PlayerWeaponWheel( idPlayer* player, bool next );
bool		Etqw_PlayerPushPlayer( idPlayer* player, idPlayer* other, float distance );
void		Etqw_PlayerUpdateReload( idPlayer* player, bool reloading );
void		Etqw_PlayerUpdateConditions( idPlayer* player );
void		Etqw_PlayerUpdateSight( idPlayer* player, const renderView_t* view );
void		Etqw_PlayerSightMapShutdown( void );
void		Etqw_PlayerUpdateAnimPrefixes( idPlayer* player );
void		Etqw_PlayerSetAnimState( idPlayer* player, int channel, const char* stateName, int blendFrames );
bool		Etqw_PlayerFootstepsDisabled( const idPlayer* player );
int			Etqw_ContentsFromScript( int etqwContents );
int			Etqw_ScriptSurfaceFlags( const class idMaterial* material );
enum {
	ETQW_TA_FRIEND = 0,
	ETQW_TA_NEUTRAL = 1,
	ETQW_TA_ENEMY = 2,
	ETQW_TA_FLAG_FRIEND = 1,
	ETQW_TA_FLAG_NEUTRAL = 2,
	ETQW_TA_FLAG_ENEMY = 4
};

int			Etqw_EntityAllegiance( const idEntity* self, const idEntity* other );
void		Etqw_PlayerEventsReset( idPlayer* player );
bool		Etqw_PlayerCarryingObjective( const idPlayer* player );
void		Etqw_PlayerAddDamageEvent( idPlayer* player, int time, float angle, float damage, bool updateDirection );

static const int ETQW_MAX_DAMAGE_EVENTS = 16;

struct etqwDamageEvent_t {
	int						hitTime;
	float					hitAngle;
	float					hitDamage;
	bool					updateDirection;
};

const etqwDamageEvent_t*	Etqw_PlayerDamageEvents( idPlayer* player, int& count );

extern idCVar g_damageIndicatorFadeTime;
extern idCVar g_damageIndicatorWidth;
extern idCVar g_damageIndicatorHeight;
extern idCVar g_damageIndicatorColor;
extern idCVar g_damageIndicatorAlphaScale;
extern idCVar g_repairIndicatorColor;
extern idCVar g_repairIndicatorAlphaScale;
void		Etqw_PlayerDamageFeedback( idPlayer* player, float damage, const idVec3& dir, bool noDirection );
bool		Etqw_PlayerNoFallingDamage( const idPlayer* player );
int			Etqw_PlayerMaxAmmo( const idPlayer* player, const char* name );
bool		Etqw_PlayerGivePackage( idPlayer* player, const char* package );
bool		Etqw_ItemGiveToPlayer( idEntity* item, idPlayer* player, const char* package );
void		Etqw_ItemOnPickup( idEntity* item, idPlayer* player );
void		Etqw_PlayerStanceSpawned( idPlayer* player );
bool		Etqw_PlayerInhibitProne( idPlayer* player );
void		Etqw_PlayerProneFailed( idPlayer* player );
void		Etqw_PlayerTryProne( idPlayer* player );
bool		Etqw_PlayerCanSelectWeapon( idPlayer* player, int num );
bool		Etqw_PlayerWeaponChangeAllowed( idPlayer* player );
bool		Etqw_PlayerSlotHasAmmo( idPlayer* player, int slot );
int			Etqw_PlayerFindBestWeapon( idPlayer* player, bool allowCurrent );
idStr		Etqw_UserInfoName( int clientNum, const char* defaultName );
bool		Etqw_PlayerUpdateStanceEye( idPlayer* player, float newEyeHeight );
float		Etqw_PlayerEyeForward( const idPlayer* player );
void		Etqw_PlayerOrientModel( idPlayer* player, idMat3& viewAxis );
idVec3		Etqw_PlayerProneModelOffset( const idPlayer* player );
void		Etqw_PlayerClampProneAngles( idPlayer* player, idAngles& viewAngles, const idAngles& oldViewAngles );
void		Etqw_PlayerLeanView( const idPlayer* player, idVec3& origin, idAngles& angles );

#endif
