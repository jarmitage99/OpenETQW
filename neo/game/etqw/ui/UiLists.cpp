#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UserInterfaceManagerLocal.h"
#include "etqw/ui/PlayerProperties.h"
#include "etqw/ui/UIList.h"
#include "etqw/ui/UiLists.h"

#include "Player.h"
#include "Weapon.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/EtqwUiHooks.h"

static const int UI_MAX_CHOOSABLE_TASKS = 5;

static int weaponSelectionItemIndex = -1;

int UI_GetWeaponSelectionItemIndex( void ) {
	return weaponSelectionItemIndex;
}

struct uiWeaponElement_t {
	int				weapon;
	int				slot;
	int				bank;
	const idDict*	dict;
};

static const idDict* WeaponSlotDict( idPlayer* player, int weapon ) {
	const char* def = player->spawnArgs.GetString( va( "def_weapon%d", weapon ) );
	if ( def[ 0 ] == '\0' ) {
		return NULL;
	}
	return gameLocal.FindEntityDefDict( def, false );
}

static bool WeaponHasAmmo( idPlayer* player, const idDict* dict ) {
	int ammoPerShot = dict->GetInt( "ammoRequired" );
	const char* ammoType = dict->GetString( "etqw_ammo_type" );
	if ( ammoPerShot <= 0 || ammoType[ 0 ] == '\0' ) {
		return true;
	}
	return player->etqwAmmo.GetInt( ammoType ) >= ammoPerShot;
}

void UI_CreateWeaponSwitchList( sdUIList* list ) {
	sdUIList::ClearItems( list );
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		return;
	}

	const int currentWeapon = localPlayer->EtqwCurrentWeapon();
	const int switchingWeapon = UI_HookSwitchingWeapon( localPlayer );
	if ( currentWeapon == -1 || switchingWeapon == -1 ) {
		return;
	}

	idStaticList< uiWeaponElement_t, 10 > items;
	for ( int i = 0; i < MAX_WEAPONS; i++ ) {
		if ( ( localPlayer->inventory.weapons & ( 1 << i ) ) == 0 ) {
			continue;
		}
		if ( !Etqw_PlayerCanSelectWeapon( localPlayer, i ) ) {
			continue;
		}
		const idDict* dict = WeaponSlotDict( localPlayer, i );
		if ( dict == NULL ) {
			continue;
		}
		const idDeclEtqwGeneric* slotDecl = Etqw_FindGenericDecl( "invSlotDef", dict->GetString( "etqw_item_slot" ) );
		if ( slotDecl == NULL ) {
			continue;
		}
		uiWeaponElement_t element;
		element.weapon = i;
		element.slot = slotDecl->Index();
		element.bank = slotDecl->dict.GetInt( "bank" );
		element.dict = dict;

		int j = 0;
		while ( j < items.Num() ) {
			if ( element.slot < items[ j ].slot ) {
				break;
			}
			if ( element.bank < items[ j ].bank ) {
				break;
			}
			j++;
		}
		if ( items.Num() < items.Max() ) {
			items.Insert( element, j );
		}
	}

	for ( int i = 0; i < items.Num(); i++ ) {
		int bankNumber = i;
		const idDict* dict = items[ i ].dict;
		const bool available = WeaponHasAmmo( localPlayer, dict ) || dict->GetBool( "select_when_empty", "0" );
		const char* material = dict->GetString( "mtr_weaponmenu", "_default" );
		const int title = Etqw_LocStrHandle( dict->GetString( "etqw_item_name" ) );
		float weaponAmmo = -1.0f;

		int ammoPerShot = dict->GetInt( "ammoRequired" );
		if ( ammoPerShot > 0 ) {
			float ammo;
			float totalAmmo;
			const char* ammoType = dict->GetString( "etqw_ammo_type" );
			if ( dict->GetBool( "show_all_ammo", "0" ) ) {
				ammo = localPlayer->etqwAmmo.GetInt( ammoType ) / ammoPerShot;
				totalAmmo = Etqw_PlayerMaxAmmo( localPlayer, ammoType ) / ammoPerShot;
			} else {
				idWeapon* weapon = localPlayer->weapon.GetEntity();
				if ( items[ i ].weapon == currentWeapon && weapon != NULL ) {
					ammo = weapon->AmmoInClip();
					totalAmmo = weapon->ClipSize();
				} else {
					ammo = localPlayer->inventory.clip[ items[ i ].weapon ];
					totalAmmo = dict->GetInt( "clipSize" );
				}
			}
			if ( totalAmmo > 0.0f ) {
				weaponAmmo = idMath::ClampFloat( 0.0f, 1.0f, ammo / totalAmmo );
			}
		}

		int index = sdUIList::InsertItem( list, va( L"%i\t<material = '::%hs'>\t%f\t%i\t%i", items[ i ].slot, material, weaponAmmo, title, available ), -1, 0 );

		if ( items[ i ].weapon == switchingWeapon ) {
			list->SelectItem( index );
			weaponSelectionItemIndex = bankNumber;
		}
	}
}

void UI_CreateInventoryList( sdUIList* list ) {
	sdUserInterfaceLocal* ui = list->GetUI();

	idStr classname;
	int bank;
	int package;

	ui->PopScriptVar( classname );
	ui->PopScriptVar( bank );
	ui->PopScriptVar( package );

	idList< itemBankPair_t > items;
	ui->EnumerateItemsForBank( items, classname, bank, package );

	for ( int i = 0; i < items.Num(); i++ ) {
		const idDeclEtqwInvItem* item = items[ i ].first;
		idDict data;
		idDict clip;
		Etqw_GetInvItemData( item->GetName(), data, clip );
		const wchar_t* formatString = va( L"<material = '::%hs'>\t<align = top><loc = '%hs'>", data.GetString( "mtr_weaponmenu", "default" ), item->displayName.c_str() );
		int index = sdUIList::InsertItem( list, formatString, -1, 0 );
		list->SetItemDataInt( items[ i ].second, index, 0 );
	}
}

void UI_CreateVehiclePlayerList( sdUIList* list ) {
	idPlayer* localPlayer = uiGame.GetLocalViewPlayer();
	if ( localPlayer == NULL ) {
		return;
	}

	sdUIList::ClearItems( list );

	idEntity* proxy = UI_PlayerProxyEntity( localPlayer );
	if ( proxy == NULL ) {
		return;
	}

	int numPositions = UI_VehicleNumPositions( proxy );
	if ( numPositions <= 0 ) {
		return;
	}

	int selIndex = -1;
	idWStr cleanPlayerName;
	for ( int i = 0; i < numPositions; i++ ) {
		idPlayer* player = UI_VehiclePlayerAtPosition( proxy, i );
		if ( player == NULL ) {
			continue;
		}
		const char* className = UI_PlayerClassName( player );
		if ( className[ 0 ] == '\0' ) {
			continue;
		}
		cleanPlayerName = va( L"%hs", UI_PlayerName( player ) );
		sdUIList::CleanUserInput( cleanPlayerName );
		int index = sdUIList::InsertItem( list, va( L"<material = \"%hs\" >\t%ls", className, cleanPlayerName.c_str() ), -1, 0 );
		if ( player == localPlayer ) {
			selIndex = index;
		}
	}
	list->SelectItem( selIndex );
}

static int InsertTask( sdUIList* list, const etqwPlayerTask* task ) {
	const char* iconMat = "guis/nodraw";
	const idDict* wayPoint = task->GetDecl()->FindBlockInstance( "waypoint", 0 );
	if ( wayPoint != NULL ) {
		const char* material = wayPoint->GetString( "mtr_icon" );
		if ( material[ 0 ] != '\0' && declManager->FindMaterial( material, false ) != NULL ) {
			iconMat = material;
		}
	}

	idWStr xpString = va( L"%hs", Etqw_Localize( task->GetDict().GetString( "xp_string", "game/tasks/empty" ) ) );
	sdUIList::CleanUserInput( xpString );

	idWStr title = UI_TaskTitle( const_cast< etqwPlayerTask* >( task ) );
	return sdUIList::InsertItem( list, va( L"<material = \"::%hs\">\t%ls\t<align = right>%ls", iconMat, title.c_str(), xpString.c_str() ), -1, 0 );
}

void UI_CreateActiveTaskList( sdUIList* list ) {
	sdUIList::ClearItems( list );
	bool showAll;
	list->GetUI()->PopScriptVar( showAll );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	idPlayer* localPlayerView = uiGame.GetLocalViewPlayer();
	if ( localPlayerView == NULL ) {
		return;
	}

	etqwTeamInfo* team = localPlayerView->etqwGameTeam;
	if ( team == NULL ) {
		return;
	}

	bool canSelect = true;
	const etqwPlayerTask* activeTask = NULL;

	idPlayer* commander = Etqw_HudTaskFireTeamLeader( localPlayerView );
	if ( commander != NULL ) {
		activeTask = Etqw_HudPlayerActiveTask( commander );
		canSelect = commander == localPlayer;
	} else {
		activeTask = Etqw_HudPlayerActiveTask( localPlayerView );
	}

	const etqwPlayerTask* objectiveTask = UI_TeamObjectiveTask( team );
	if ( ( showAll || activeTask == NULL ) && objectiveTask != NULL ) {
		int index = InsertTask( list, objectiveTask );
		if ( activeTask == NULL ) {
			list->SelectItem( index );
		}
	}

	uiGame.localPlayerProperties.SetHasTask( !showAll && canSelect && ( activeTask != NULL || objectiveTask != NULL ) );

	if ( showAll && canSelect && localPlayerView == localPlayer ) {
		idList< const etqwPlayerTask* > miniList;
		Etqw_HudBuildTaskList( localPlayer, miniList );
		int num = Min( UI_MAX_CHOOSABLE_TASKS, miniList.Num() );

		for ( int i = 0; i < num; i++ ) {
			int index = InsertTask( list, miniList[ i ] );
			if ( activeTask == miniList[ i ] ) {
				list->SelectItem( index );
			}
		}

		idWStrList args( 1 );
		keyInputManager->KeysFromBinding( uiGame.GetDefaultBindContext(), "_taskmenu", true, args.Alloc() );
		const idWStr localized = UI_LocalizeText( "guis/hud/tasks_are_available", args );
		sdUIList::InsertItem( list, localized.c_str(), -1, 1 );
		return;
	}

	if ( activeTask != NULL ) {
		int index = InsertTask( list, activeTask );
		list->SelectItem( index );
	}

	if ( localPlayerView != localPlayer ) {
		return;
	}

	idList< const etqwPlayerTask* > miniList;
	Etqw_HudBuildTaskList( localPlayer, miniList );

	int numAvailableTasks = miniList.Num();
	if ( objectiveTask != NULL ) {
		numAvailableTasks++;
	}

	if ( numAvailableTasks > 1 && canSelect ) {
		idWStrList args( 1 );
		keyInputManager->KeysFromBinding( uiGame.GetDefaultBindContext(), "_taskmenu", true, args.Alloc() );
		const idWStr localized = UI_LocalizeText( "guis/hud/tasks_are_available", args );
		sdUIList::InsertItem( list, localized.c_str(), -1, 1 );
	}

	if ( list->GetNumItems() == 0 ) {
		const idWStr localized = UI_LocalizeText( "guis/hud/no_tasks" );
		sdUIList::InsertItem( list, localized.c_str(), -1, 1 );
	}
}

struct uiUpgradeCategory_t {
	uiProficiencyCategory_t		category;
	float						percent;
};

static void GatherTeamCategories( idPlayer* player, idList< uiUpgradeCategory_t >& categories ) {
	idList< const idDeclEtqwGeneric* > classes;
	if ( player->etqwGameTeam != NULL ) {
		Etqw_GetTeamClasses( player->etqwGameTeam->GetLookupName(), classes );
	} else {
		Etqw_GetTeamClasses( "gdf", classes );
		Etqw_GetTeamClasses( "strogg", classes );
	}
	for ( int i = 0; i < classes.Num(); i++ ) {
		idList< uiProficiencyCategory_t > classCategories;
		if ( !UI_ClassProficiencyCategories( classes[ i ]->GetName(), classCategories ) ) {
			continue;
		}
		for ( int j = 0; j < classCategories.Num(); j++ ) {
			int k;
			for ( k = 0; k < categories.Num(); k++ ) {
				if ( categories[ k ].category.index == classCategories[ j ].index ) {
					break;
				}
			}
			if ( k < categories.Num() ) {
				continue;
			}
			uiUpgradeCategory_t& entry = categories.Alloc();
			entry.category = classCategories[ j ];
			entry.percent = UI_ProficiencyPercent( player->entityNumber, classCategories[ j ].index );
		}
	}
}

static int SortCategories( const void* a, const void* b ) {
	const uiUpgradeCategory_t* lhs = static_cast< const uiUpgradeCategory_t* >( a );
	const uiUpgradeCategory_t* rhs = static_cast< const uiUpgradeCategory_t* >( b );
	return idMath::Ftoi( rhs->percent * 100 ) - idMath::Ftoi( lhs->percent * 100 );
}

void UI_CreatePredictedUpgradesList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		return;
	}

	idList< uiUpgradeCategory_t > all;
	GatherTeamCategories( localPlayer, all );

	idList< uiUpgradeCategory_t > bestCategories;
	for ( int i = 0; i < all.Num(); i++ ) {
		if ( all[ i ].percent >= 1.0f ) {
			continue;
		}
		bestCategories.Append( all[ i ] );
	}

	if ( bestCategories.Num() > 1 ) {
		qsort( bestCategories.Ptr(), bestCategories.Num(), sizeof( uiUpgradeCategory_t ), SortCategories );
	}

	int numAdded = 0;
	for ( int i = 0; i < bestCategories.Num() && numAdded < 2; i++ ) {
		const uiProficiencyCategory_t& category = bestCategories[ i ].category;
		int currentLevel = Etqw_ProficiencyLevel( localPlayer->entityNumber, category.index );
		if ( currentLevel >= category.upgrades.Num() ) {
			continue;
		}
		idStr typeName;
		idStr lookupTitle;
		int numLevels;
		UI_ProficiencyTypeInfo( category.index, lookupTitle, typeName, numLevels );

		const uiProficiencyUpgrade_t& upgrade = category.upgrades[ currentLevel ];
		int index = sdUIList::InsertItem( list, va( L"<material = '%hs'>\t<loc = '%hs'>\t<flags customdraw>%hs",
			upgrade.materialInfo.c_str(),
			upgrade.title.c_str(),
			typeName.c_str() ),
			-1, 0 );

		list->SetItemDataInt( bestCategories[ i ].percent * 100, index, 0, true );
		list->SetItemDataInt( currentLevel, index, 1, true );
		numAdded++;
	}
}

void UI_CreateUpgradesReviewList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		return;
	}

	idList< uiUpgradeCategory_t > categories;
	GatherTeamCategories( localPlayer, categories );

	for ( int i = 0; i < categories.Num(); i++ ) {
		const uiProficiencyCategory_t& category = categories[ i ].category;
		int currentLevel = Etqw_ProficiencyLevel( localPlayer->entityNumber, category.index );
		for ( int level = 0; level < currentLevel && level < category.upgrades.Num(); level++ ) {
			const uiProficiencyUpgrade_t& upgrade = category.upgrades[ level ];
			sdUIList::InsertItem( list, va( L"<material = '%hs'>\t<loc = '%hs'>",
				upgrade.materialInfo.c_str(),
				upgrade.title.c_str() ),
				-1, 0 );
		}
	}
}

void UI_CreateCrosshairList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	int num = declManager->GetNumDecls( DECL_ETQW_STRINGMAP );
	for ( int i = 0; i < num; i++ ) {
		const idDecl* decl = declManager->DeclByIndex( DECL_ETQW_STRINGMAP, i, false );
		if ( idStr::Icmpn( decl->GetName(), "crosshairs", 10 ) != 0 ) {
			continue;
		}
		const idDeclEtqwStringMap* map = static_cast< const idDeclEtqwStringMap* >( declManager->DeclByIndex( DECL_ETQW_STRINGMAP, i, true ) );
		const idDict& dict = map->dict;
		for ( int j = 0; j < dict.GetNumKeyVals(); j++ ) {
			const idKeyValue* kv = dict.GetKeyVal( j );
			sdUIList::InsertItem( list, va( L"<material = 'literal: %hs'>\t%hs\t%hs", kv->GetValue().c_str(), map->GetName(), kv->GetKey().c_str() ), -1, 0 );
		}
	}
}

void UI_CreateColorList( sdUIList* list ) {
	idVec4 customColor;
	list->GetUI()->PopScriptVar( customColor );

	idStr currentColorStr;
	list->GetUI()->PopScriptVar( currentColorStr );

	idVec4 currentColor = colorWhite;
	if ( !currentColorStr.IsEmpty() ) {
		currentColor = sdTypeFromString< idVec4 >( currentColorStr.c_str() );
	}

	bool refreshOnly;
	list->GetUI()->PopScriptVar( refreshOnly );

	if ( refreshOnly == false ) {
		sdUIList::ClearItems( list );
	}

	idWStr str;
	idWStr colorSymbol;
	idStr color;

	bool customMatchesDefault = false;
	int toSelect = -1;
	static const float COLOR_EPSILON = 0.001f;

	if ( refreshOnly == false || list->GetNumItems() == 0 ) {
		for ( int i = 1; i < W_COLOR_BITS + 1; i++ ) {
			const idVec4& c = idWStr::ColorForIndex( i );
			if ( c.ToVec3().Compare( customColor.ToVec3(), COLOR_EPSILON ) ) {
				customMatchesDefault = true;
			}
			colorSymbol = va( L"^%c", static_cast< wchar_t >( L'0' + i ) );
			sdUIList::CleanUserInput( colorSymbol );
			color = c.ToString( 2 );
			str = va( L"<fore = %hs><material = '::guis/assets/white'>\t%ls\t%hs", color.c_str(), colorSymbol.c_str(), color.c_str() );
			int index = sdUIList::InsertItem( list, str.c_str(), -1, 0 );

			if ( currentColor.ToVec3().Compare( c.ToVec3(), COLOR_EPSILON ) ) {
				toSelect = index;
			}
		}
	} else {
		for ( int i = 0; i < list->GetNumItems(); i++ ) {
			idVec4 c = sdTypeFromString< idVec4 >( va( "%ls", list->GetItemText( i, 2, true ) ) );
			if ( c.ToVec3().Compare( customColor.ToVec3(), COLOR_EPSILON ) ) {
				customMatchesDefault = true;
			}
			if ( currentColor.ToVec3().Compare( c.ToVec3(), COLOR_EPSILON ) ) {
				toSelect = i;
			}
		}
	}

	if ( !customMatchesDefault ) {
		str = va( L"<fore = %hs><material = '::guis/assets/white'>\t%\t%hs", customColor.ToString( 2 ), customColor.ToString( 2 ) );
		int index = sdUIList::InsertItem( list, str.c_str(), -1, 0 );
		if ( currentColor.ToVec3().Compare( customColor.ToVec3(), COLOR_EPSILON ) ) {
			toSelect = index;
		}
	}
	list->SelectItem( toSelect );
}

void UI_CreateKeyBindingList( sdUIList* list ) {
	using namespace sdProperties;
	idStr category;
	if ( sdProperty* property = list->GetScope().GetProperties().GetProperty( "bindCategory", PT_STRING ) ) {
		category = *property->value.stringValue;
	}

	sdUIList::ClearItems( list );
	const idDeclEtqwGeneric* bind = Etqw_FindGenericDecl( "keybindings", category );
	if ( bind == NULL ) {
		return;
	}
	const idDict* keys = bind->FindBlock( "keys" );
	if ( keys == NULL ) {
		return;
	}

	idWStr text;
	for ( int i = 0; i < keys->GetNumKeyVals(); i++ ) {
		const idKeyValue* kv = keys->GetKeyVal( i );
		int item = sdUIList::InsertItem( list, va( L"<loc = '%hs'>", kv->GetKey().c_str() ), -1, 0 );

		int numKeys = 0;
		keyInputManager->KeysFromBinding( uiGame.GetDefaultBindContext(), kv->GetValue(), numKeys, NULL );

		idList< idKey* > keyList;
		keyList.SetNum( Max( numKeys, 1 ) );
		if ( numKeys > 0 ) {
			keyInputManager->KeysFromBinding( uiGame.GetDefaultBindContext(), kv->GetValue(), numKeys, keyList.Ptr() );
		}

		if ( numKeys > 0 ) {
			keyList[ 0 ]->GetLocalizedText( text );
			sdUIList::CleanUserInput( text );
			sdUIList::SetItemText( list, text.c_str(), item, 1 );
		} else {
			sdUIList::SetItemText( list, L"<loc = 'guis/mainmenu/bindings/unbound'>", item, 1 );
		}
		if ( numKeys > 1 ) {
			keyList[ 1 ]->GetLocalizedText( text );
			sdUIList::CleanUserInput( text );
			sdUIList::SetItemText( list, text.c_str(), item, 2 );
		} else {
			sdUIList::SetItemText( list, L"<loc = 'guis/mainmenu/bindings/unbound'>", item, 2 );
		}
		sdUIList::SetItemText( list, va( L"%hs", kv->GetValue().c_str() ), item, 3 );
	}
}

struct uiVideoMode_t {
	int		index;
	int		width;
	int		height;
	int		aspect;
};

static int VideoModeAspect( int width, int height ) {
	static const float ratios[ 4 ] = { 4.0f / 3.0f, 16.0f / 9.0f, 16.0f / 10.0f, 5.0f / 4.0f };
	float ratio = static_cast< float >( width ) / height;
	for ( int i = 0; i < 4; i++ ) {
		if ( idMath::Fabs( ratio - ratios[ i ] ) < 0.02f ) {
			return i;
		}
	}
	return -1;
}

static int SortVideoModes( const uiVideoMode_t* a, const uiVideoMode_t* b ) {
	if ( a->width == b->width ) {
		return a->height - b->height;
	}
	return a->width - b->width;
}

void UI_CreateVideoModeList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	bool fullScreen;
	list->GetUI()->PopScriptVar( fullScreen );

	int aspect;
	list->GetUI()->PopScriptVar( aspect );

	static const char* ratios[ 4 ] = { "(4:3)", "(16:9)", "(16:10)", "(5:4)" };

	int currentMode = cvarSystem->GetCVarInteger( "r_mode" );
	idList< uiVideoMode_t > modes;
	for ( int i = 3; i < renderSystem->GetNumVideoModes(); i++ ) {
		uiVideoMode_t mode;
		mode.index = i;
		if ( !renderSystem->GetVideoMode( i, mode.width, mode.height ) ) {
			continue;
		}
		mode.aspect = VideoModeAspect( mode.width, mode.height );
		if ( mode.aspect == -1 ) {
			continue;
		}
		if ( aspect != -1 && aspect != mode.aspect ) {
			continue;
		}
		modes.Append( mode );
	}
	modes.Sort( SortVideoModes );

	int currentWidth = cvarSystem->GetCVarInteger( "r_customWidth" );
	if ( currentMode != -1 ) {
		int currentHeight;
		renderSystem->GetVideoMode( currentMode, currentWidth, currentHeight );
	}

	int selIndex = -1;
	int nextBestMode = -1;
	int nextBestModeWidth = -1;
	for ( int i = 0; i < modes.Num(); i++ ) {
		int index = sdUIList::InsertItem( list, va( L"%ix%i %hs\t%i", modes[ i ].width, modes[ i ].height, ratios[ modes[ i ].aspect ], modes[ i ].index ), -1, 0 );
		if ( modes[ i ].index == currentMode ) {
			selIndex = index;
		}
		if ( modes[ i ].width < currentWidth && modes[ i ].width > nextBestModeWidth ) {
			nextBestMode = index;
			nextBestModeWidth = modes[ i ].width;
		}
	}

	if ( selIndex != -1 ) {
		list->SelectItem( selIndex );
	} else if ( nextBestMode != -1 ) {
		list->SelectItem( nextBestMode );
	}
}

void UI_CreateMSAAList( sdUIList* list ) {
	int maxSamples = renderSystem->GetMaxMultiSamples();
	for ( int samples = 2; samples <= maxSamples; samples *= 2 ) {
		int index = sdUIList::InsertItem( list, va( L"%dx", samples ), -1, 0 );
		list->SetItemDataInt( samples, index, 0, true );
	}
}

static void CreateSoundDeviceList( sdUIList* list, const idStrList& devices ) {
	sdUIList::ClearItems( list );
	for ( int i = 0; i < devices.Num(); i++ ) {
		sdUIList::InsertItem( list, va( L"%hs\t%hs", devices[ i ].c_str(), devices[ i ].c_str() ), -1, 0 );
	}
}

void UI_CreateSoundPlaybackList( sdUIList* list ) {
	idStrList devices;
	soundSystem->ListPlaybackDevices( devices );
	CreateSoundDeviceList( list, devices );
}

void UI_CreateModList( sdUIList* list ) {
	sdUIList::ClearItems( list );
	idModList* mods = fileSystem->ListMods();
	if ( mods == NULL ) {
		return;
	}
	for ( int i = 0; i < mods->GetNumMods(); i++ ) {
		sdUIList::InsertItem( list, va( L"%hs\t%hs", mods->GetDescription( i ), mods->GetMod( i ) ), -1, 0 );
	}
	fileSystem->FreeModList( mods );
}

void UI_CreateDemoList( sdUIList* list ) {
	sdUIList::ClearItems( list );
}

void UI_RegisterListEnumerators( void ) {
	etqwUiManager->RegisterListEnumerationCallback( "lifeStatsList", UI_CreateLifeStatsList );
	etqwUiManager->RegisterListEnumerationCallback( "predictedUpgradesList", UI_CreatePredictedUpgradesList );
	etqwUiManager->RegisterListEnumerationCallback( "reviewUpgradesList", UI_CreateUpgradesReviewList );
	etqwUiManager->RegisterListEnumerationCallback( "crosshairs", UI_CreateCrosshairList );
	etqwUiManager->RegisterListEnumerationCallback( "keyBindings", UI_CreateKeyBindingList );
	etqwUiManager->RegisterListEnumerationCallback( "campaignList", UI_CreateCampaignList );
	etqwUiManager->RegisterListEnumerationCallback( "mapList", UI_CreateMapList );
	etqwUiManager->RegisterListEnumerationCallback( "videoModeList", UI_CreateVideoModeList );
	etqwUiManager->RegisterListEnumerationCallback( "availableMSAA", UI_CreateMSAAList );
	etqwUiManager->RegisterListEnumerationCallback( "soundOutput", UI_CreateSoundPlaybackList );
	etqwUiManager->RegisterListEnumerationCallback( "modList", UI_CreateModList );
	etqwUiManager->RegisterListEnumerationCallback( "demoList", UI_CreateDemoList );
	etqwUiManager->RegisterListEnumerationCallback( "vehiclePlayerList", UI_CreateVehiclePlayerList );
	etqwUiManager->RegisterListEnumerationCallback( "activeTaskList", UI_CreateActiveTaskList );
	etqwUiManager->RegisterListEnumerationCallback( "fireTeamList", UI_CreateFireTeamList );
	etqwUiManager->RegisterListEnumerationCallback( "inventoryList", UI_CreateInventoryList );
	etqwUiManager->RegisterListEnumerationCallback( "scoreboardList", UI_CreateScoreboardList );
	etqwUiManager->RegisterListEnumerationCallback( "playerAdminList", UI_CreatePlayerAdminList );
	etqwUiManager->RegisterListEnumerationCallback( "userGroupList", UI_CreateUserGroupList );
	etqwUiManager->RegisterListEnumerationCallback( "serverConfigList", UI_CreateServerConfigList );
	etqwUiManager->RegisterListEnumerationCallback( "weaponSwitchList", UI_CreateWeaponSwitchList );
	etqwUiManager->RegisterListEnumerationCallback( "callVoteList", UI_CreateCallVoteList );
	etqwUiManager->RegisterListEnumerationCallback( "callVoteListOptions", UI_CreateCallVoteOptionList );
	etqwUiManager->RegisterListEnumerationCallback( "colors", UI_CreateColorList );
	etqwUiManager->RegisterListEnumerationCallback( "spawnLocations", UI_CreateSpawnLocationList );
	etqwUiManager->RegisterListEnumerationCallback( "chatHistory", UI_CreateChatList );
}
