#ifndef __GAME_ETQW_UIHOOKS_H__
#define __GAME_ETQW_UIHOOKS_H__

class idCmdArgs;
class idEntity;
class idPlayer;
class etqwPlayerTask;
class etqwTeamInfo;

enum {
	UI_HOOK_INPUT_NONE = 0,
	UI_HOOK_INPUT_BUTTONS,
	UI_HOOK_INPUT_BUTTONS_VIEW,
	UI_HOOK_INPUT_INHIBIT
};

void		UI_HookShutdown( void );
bool		UI_HookPlayerIsLocal( const idPlayer* player );
void		UI_HookPlayerInit( idPlayer* player );
void		UI_HookPlayerSpawn( idPlayer* player );
void		UI_HookPlayerDestroyed( idPlayer* player );
void		UI_HookPlayerRespawned( idPlayer* player );
void		UI_HookPlayerThink( idPlayer* player );
void		UI_HookPlayerDamaged( idPlayer* player );
void		UI_HookTeamChanged( idEntity* entity, etqwTeamInfo* oldTeam, etqwTeamInfo* newTeam );
void		UI_HookSpawnPointChanged( int clientNum );
void		UI_SetLocalSpawnPoint( idEntity* spawnPoint );
void		UI_HookDefaultSpawnChanged( etqwTeamInfo* team, idEntity* newSpawn );
void		UI_HookDamageDealt( idPlayer* attacker, idEntity* victim );
idEntity*	UI_DamageDealtVictim( const idPlayer* attacker );
void		UI_HookVehicleOverDrive( idPlayer* driver, float fraction );
void		UI_HookLifeStat( idPlayer* player, const char* text, float oldValue, float newValue );
void		UI_HookObituary( idPlayer* self, idEntity* killer );
void		UI_HookSetClipIndex( idPlayer* player, int index );
bool		UI_HookModuleFov( idPlayer* player, float& fov );
bool		UI_HookInhibitGuiFocus( idPlayer* player );
int			UI_HookMenuInput( void );
void		UI_HookDeploymentMode( idPlayer* player, bool enable );
void		UI_HookEnteredVehicle( idPlayer* player, idEntity* vehicle );
void		UI_HookExitingVehicle( idPlayer* player, idEntity* vehicle, int position );

bool		UI_HookPassiveWeaponSwitch( idPlayer* player );
int			UI_HookSwitchingWeapon( idPlayer* player );
void		UI_HookCycleWeapon( idPlayer* player, int weapon );
void		UI_HookDirectWeaponSelect( idPlayer* player );

void		UI_HookToolTip( int index, const char* text );
void		UI_HookNewTask( etqwPlayerTask* task );
void		UI_HookTaskExpired( etqwPlayerTask* task );
void		UI_HookTaskCompleted( etqwPlayerTask* task );
void		UI_HookTaskSelected( int oldHandle, const etqwPlayerTask* task );
void		UI_TaskShowWayPoint( etqwPlayerTask* task, bool show );
void		UI_TaskUpdateWayPoint( etqwPlayerTask* task, int index );
void		UI_TaskFlashWayPoints( etqwPlayerTask* task, int time );
void		UI_HookTaskIndex( int index, int num );
void		UI_HookSetCriticalClass( int team, int criticalClass );
void		UI_HookProficiencyLevelGain( idPlayer* player, int typeIndex, const char* text, const char* icon, const char* sound );

void		UI_HookLimboMenu( const char* want );
void		UI_HookQuickChatMenu( void );
void		UI_HookContextMenu( void );
idEntity*	UI_ContextEntity( void );
void		UI_HookFireTeamMenu( void );
void		UI_HookMessageMode( const idCmdArgs& args );
void		UI_HookToggleCommandMap( void );

void		UI_HookServerInfoChanged( void );
void		UI_HookCampaignSet( void );
void		UI_HookEndGameStatsReceived( bool ready );
void		UI_HookUpdateCampaignStats( bool allowMedia );

#endif
