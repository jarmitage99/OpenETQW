#ifndef __ETQW_UI_UILISTS_H__
#define __ETQW_UI_UILISTS_H__

class sdUIList;

int		UI_GetWeaponSelectionItemIndex( void );

void	UI_CreateChatList( sdUIList* list );

void	UI_CreateWeaponSwitchList( sdUIList* list );
void	UI_CreateInventoryList( sdUIList* list );
void	UI_CreateVehiclePlayerList( sdUIList* list );
void	UI_CreateActiveTaskList( sdUIList* list );
void	UI_CreatePredictedUpgradesList( sdUIList* list );
void	UI_CreateUpgradesReviewList( sdUIList* list );
void	UI_CreateCrosshairList( sdUIList* list );
void	UI_CreateColorList( sdUIList* list );
void	UI_CreateKeyBindingList( sdUIList* list );
void	UI_CreateCampaignList( sdUIList* list );
void	UI_CreateMapList( sdUIList* list );

void	UI_CreateFireTeamList( sdUIList* list );
void	UI_CreateScoreboardList( sdUIList* list );
void	UI_CreateSpawnLocationList( sdUIList* list );
void	UI_CreateCallVoteList( sdUIList* list );
void	UI_CreateCallVoteOptionList( sdUIList* list );
void	UI_CreateLifeStatsList( sdUIList* list );
void	UI_CreatePlayerAdminList( sdUIList* list );
void	UI_CreateUserGroupList( sdUIList* list );
void	UI_CreateServerConfigList( sdUIList* list );

#endif
