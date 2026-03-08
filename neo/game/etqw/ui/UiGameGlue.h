#ifndef __ETQW_UI_UIGAMEGLUE_H__
#define __ETQW_UI_UIGAMEGLUE_H__

class sdCrosshairInfo;
class sdPlayerDisplayIcon;
class sdWorldToScreenConverter;

class sdEntityDisplayIconInfo {
public:
	static int SortByDistance( const sdEntityDisplayIconInfo* a, const sdEntityDisplayIconInfo* b ) {
		return ( b->distance - a->distance ) > 0.0f ? 1 : -1;
	}

	idVec2				size;
	const idMaterial*	material;
	idVec4				color;
	idVec2				origin;
	float				distance;
};

sdCrosshairInfo&		UI_GetCrosshairInfo( idPlayer* player );
void					UI_GetEntityDisplayIcons( idPlayer* viewPlayer, sdWorldToScreenConverter& converter, idList< sdEntityDisplayIconInfo >& icons );
bool					UI_GetPlayerIcon( idPlayer* player, idPlayer* viewer, sdPlayerDisplayIcon& icon, const sdWorldToScreenConverter& converter );
bool					UI_IsBeingBriefed( idPlayer* player );
bool					UI_GetPlayerIconProxyPosition( idPlayer* player, idVec3& origin );
bool					UI_IsVisibleOcclusionTest( idEntity* entity );
const idBounds&			UI_GetWayPointBounds( idEntity* entity );
const idVec3&			UI_GetWayPointOrigin( idEntity* entity );
const idMat3&			UI_GetWayPointAxis( idEntity* entity );
const idVec4&			UI_ColorForAllegiance( int allegiance );

class sdUserInterfaceLocal;
class sdUIWindow;
class idDeclEtqwInvItem;

int						UI_TeamIndexForName( const char* name );
const char*				UI_PlayerName( idPlayer* player );
idWStr					UI_PlayerWideName( idPlayer* player );
const char*				UI_PlayerClassName( idPlayer* player );
const char*				UI_TeamDefaultClass( etqwTeamInfo* team );
const char*				UI_ClassSkin( const char* className );
void					UI_EnumerateClassItems( idPlayer* player, const char* className, int slot, int package, idList< sdPair< const idDeclEtqwInvItem*, int > >& items );
int						UI_InvSlotBank( const char* slotName );
int						UI_NumWeaponPackages( idPlayer* player, const char* className );
void					UI_ExecVote( sdUserInterfaceLocal* ui );
const char*				UI_ChoosablePlayZoneTitle( int id );
bool					UI_FindRankForLevel( int level, idStr& title, idStr& material );
void					UI_SetLocalSpawnPoint( idEntity* spawnPoint );
idPlayer*				UI_GetClientByName( const char* name );
void					UI_MutePlayerLocal( int clientNum, bool mute );
void					UI_MutePlayerQuickChatLocal( int clientNum, bool mute );
void					UI_ChangeLocalSpectateClient( int clientNum );
void					UI_ChatSay( const idWStr& text, const char* command );
int						UI_NumChoosablePlayZones( void );
int						UI_ChoosablePlayZoneForPoint( const idVec3& origin );
bool					UI_PlayerSelectedClass( idPlayer* player, idStr& className, int& classOption );
bool					UI_PlayerRank( int clientNum, idStr& titleLocStr, idStr& material );
int						UI_NumProficiencyTypes( void );
bool					UI_ClassProficiencies( const char* className, idList< int >& proficiencyTypes );
etqwTeamInfo*			UI_ClassTeam( const char* className );
bool					UI_ProficiencyTypeInfo( int index, idStr& lookupTitle, idStr& name, int& numLevels );
float					UI_ProficiencyPercent( int clientNum, int index );
idWStr					UI_LocationText( const idVec3& origin );
void					UI_SetClientWeaponLock( idPlayer* player, bool altAttack );
void					UI_RaiseWeapon( idPlayer* player );
bool					UI_IsGamePaused( void );
bool					UI_HasAtmosphere( void );
bool					UI_DeployableAllowRotation( const idDeclEtqwGeneric* object );
void					UI_DeployMenuUpdateVisuals( idPlayer* player, const idDeclEtqwGeneric* object, int state, bool rotateMode, float& rotation, idVec3& position );
void					UI_DeployMenuFreeVisuals( void );
void					UI_SendEntityGuiCommand( idPlayer* player, idEntity* entity, const char* command, bool network );
void					UI_RegisterListEnumerators( void );
void					UI_DrawLocalPlayerCommandMapInfo( sdUserInterfaceLocal* ui, float x, float y, float w, float h );
void					UI_DrawLocalPlayerCommandMapInfo_Icons( sdUserInterfaceLocal* ui, float x, float y, float w, float h );
void					UI_DrawLocalPlayerAttitude( sdUserInterfaceLocal* ui, float x, float y, float w, float h );
void					UI_DrawPostProcess( sdUserInterfaceLocal* ui, float x, float y, float w, float h );
bool					UI_HandleLocalPlayerCommandMapInput( sdUIWindow* window, const sdSysEvent* event );

struct uiVehicleHudInfo_t {
	float				speed = 0.0f;
	float				empRemaining = 0.0f;
	float				weaponEmpRemaining = 0.0f;
	bool				siegeMode = false;
	bool				thirdPerson = false;
	bool				allowWeapon = true;
	float				health = 0.0f;
	float				destructTime = 0.0f;
	bool				wrongDirection = false;
	int					kickDistance = -1;
	bool				showCrosshair = true;
	bool				hideDecoyInfo = false;
	bool				showTargetingInfo = false;
	idStr				weaponTitle;
	idStr				weaponLookupName;
};

struct uiWeaponHudInfo_t {
	int					clip = -1;
	int					shotsPerClip = -1;
	int					totalClip = 0;
	bool				needsAmmo = false;
	int					shotsAvailable = 0;
	int					slot = 0;
	idStr				title;
	idStr				lookupName;
};

struct uiProficiencyUpgrade_t {
	int					level;
	idStr				text;
	idStr				title;
	idStr				materialInfo;
};

struct uiProficiencyCategory_t {
	int					index;
	idList< uiProficiencyUpgrade_t >	upgrades;
};

bool					UI_DoClientSideStuff( void );
void					UI_SetupCommandMapZoom( void );
bool					UI_IsSpectator( idPlayer* player );
bool					UI_IsDead( idPlayer* player );
bool					UI_WantRespawn( idPlayer* player );
bool					UI_IsReady( idPlayer* player );
bool					UI_IsLagged( idPlayer* player );
float					UI_TargetIdRange( idPlayer* player );
bool					UI_IsSinglePlayerToolTipPlaying( idPlayer* player );
bool					UI_TakeDamageDealt( idPlayer* player, int& damageType );
void					UI_GetLastDamageEvent( idPlayer* player, int& time, float& damage );
bool					UI_LagOMeterEnabled( void );
int						UI_PlayerMaxHealth( idPlayer* player );
const char*				UI_ClassTitle( const char* className );
idEntity*				UI_PlayerProxyEntity( idPlayer* player );
int						UI_PlayerProxyPositionId( idPlayer* player );
float					UI_WeaponSpreadFraction( idPlayer* player );
int						UI_NextCallVoteTime( idPlayer* player );
bool					UI_RulesNeedsReady( void );
bool					UI_RulesIsWarmup( void );
bool					UI_RulesIsEndGame( void );
bool					UI_RulesIsGameOn( void );
idWStr					UI_RulesStatusText( void );
idWStr					UI_RulesTypeText( void );
idStr					UI_RulesWinningReason( void );
int						UI_RulesNextStateTime( void );
bool					UI_IsVehicle( idEntity* entity );
void					UI_GetVehicleHudInfo( idEntity* vehicle, idPlayer* player, uiVehicleHudInfo_t& info );
bool					UI_GetWeaponHudInfo( idPlayer* player, int clipIndex, uiWeaponHudInfo_t& info );
void					UI_VehicleUpdateHud( idEntity* vehicle, idPlayer* player, guiHandle_t handle );
const char*				UI_VehicleOverlayGui( idEntity* vehicle );
int						UI_VehicleNumPositions( idEntity* vehicle );
idPlayer*				UI_VehiclePlayerAtPosition( idEntity* vehicle, int position );
const char*				UI_VehiclePositionTitle( idEntity* vehicle, int position );
const char*				UI_TeamTitle( etqwTeamInfo* team );
const char*				UI_TeamWinString( etqwTeamInfo* team );
const char*				UI_TeamWinMusic( etqwTeamInfo* team );
float					UI_MapInfoFloat( const char* key, float defaultValue );
const idDict*			UI_FindMapMetaData( const char* mapName );
bool					UI_HasDeploymentRequest( idPlayer* player );
bool					UI_VotingAllowed( void );
bool					UI_GetActiveVote( idPlayer* player, idWStr& text, int& yesCount, int& noCount );
bool					UI_ClassProficiencyCategories( const char* className, idList< uiProficiencyCategory_t >& categories );
bool					UI_PlayerFireTeam( idPlayer* player, idStr& name, bool& isLeader );
int						UI_NumObjectives( void );
bool					UI_GetTargetingInfo( idPlayer* player, idEntity*& target, bool& previous, bool& locked, float& percent );
const idBounds*			UI_GetSelectionBounds( idEntity* entity );
void					UI_CallScriptFunction( etqwScript::idScriptObject* object, const char* name, etqwScript::sdScriptHelper& helper );
etqwScript::idScriptObject*	UI_TaskScriptObject( etqwPlayerTask* task );
bool					UI_TaskIsMission( etqwPlayerTask* task );
bool					UI_TaskIsObjective( etqwPlayerTask* task );
idWStr					UI_TaskTitle( etqwPlayerTask* task );
idWStr					UI_TaskCompletedTitle( etqwPlayerTask* task );
etqwPlayerTask*			UI_TaskForHandle( int handle );
int						UI_TaskHandle( etqwPlayerTask* task );
void					UI_TaskShowWayPoint( etqwPlayerTask* task, bool show );
void					UI_TaskSelectWayPoints( etqwPlayerTask* task, int time );
void					UI_TaskUpdateWayPoint( etqwPlayerTask* task, int index );
void					UI_TaskFlashWayPoints( etqwPlayerTask* task, int time );
void					UI_UpdateTaskWayPoints( void );
etqwPlayerTask*			UI_TeamObjectiveTask( etqwTeamInfo* team );
idEntity*				UI_GetActiveViewProxy( void );
void					UI_SetActiveViewProxy( idEntity* entity );
idClass*				UI_VehicleActiveWeaponEntity( idPlayer* player );

#endif
