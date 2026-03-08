#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UIList.h"
#include "etqw/ui/UiLists.h"
#include "etqw/ui/UiGame.h"

#include "Player.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwVotes.h"
#include "etqw/EtqwAdmin.h"
#include "etqw/EtqwBots.h"

struct etqwFireTeam_t;
etqwFireTeam_t* Etqw_PlayerFireTeam( int clientNum );
bool Etqw_FireTeamInfo( int team, int index, idStr& name, bool& isPrivate, idList< int >& members );

enum uiFireTeamListType_t {
	FIRETEAMLIST_MYFIRETEAM = 0,
	FIRETEAMLIST_MAIN,
	FIRETEAMLIST_JOIN,
	FIRETEAMLIST_INVITE,
	FIRETEAMLIST_KICK,
	FIRETEAMLIST_PROMOTE,
	FIRETEAMLIST_MANAGE
};

static const int FIRETEAMLIST_PAGE_NUM_PLAYERS = 8;
static const int MAX_MISSION_TEAM_PLAYERS = 8;

struct uiFireTeam_t {
	idStr			name;
	bool			isPrivate;
	idList< int >	members;
};

static bool TeamFireTeam( etqwTeamInfo* team, int index, uiFireTeam_t& fireTeam ) {
	if ( team == NULL ) {
		return false;
	}
	return Etqw_FireTeamInfo( team->GetIndex(), index, fireTeam.name, fireTeam.isPrivate, fireTeam.members );
}

static bool PlayerFireTeam( idPlayer* player, uiFireTeam_t& fireTeam ) {
	if ( Etqw_PlayerFireTeam( player->entityNumber ) == NULL ) {
		return false;
	}
	for ( int i = 0; TeamFireTeam( player->etqwGameTeam, i, fireTeam ); i++ ) {
		if ( fireTeam.members.FindIndex( player->entityNumber ) >= 0 ) {
			return true;
		}
	}
	return false;
}

static bool FireTeamIsMember( const uiFireTeam_t& fireTeam, const idPlayer* player ) {
	return fireTeam.members.FindIndex( player->entityNumber ) >= 0;
}

static bool FireTeamIsCommander( const uiFireTeam_t& fireTeam, const idPlayer* player ) {
	return fireTeam.members.Num() > 0 && fireTeam.members[ 0 ] == player->entityNumber;
}

static idStr PlayerCleanName( idPlayer* player ) {
	idStr cleanName = UI_PlayerName( player );
	cleanName.RemoveColors();
	return cleanName;
}

static void CreateFireTeamListEntry( sdUIList* list, int index, idPlayer* player ) {
	static const idVec4 noDraw( 0.0f, 0.0f, 0.0f, 0.0f );

	sdUIList::InsertItem( list, L"", index, 0 );

	const char* className = UI_PlayerClassName( player );
	if ( className[ 0 ] != '\0' ) {
		sdUIList::SetItemIcon( list, className, index, 0 );
	}

	idStr rankTitle;
	idStr rankMaterial;
	if ( UI_PlayerRank( player->entityNumber, rankTitle, rankMaterial ) ) {
		sdUIList::SetItemIcon( list, rankMaterial.c_str(), index, 1 );
		sdUIList::SetItemForeColor( list, colorWhite, index, 1 );
	} else {
		sdUIList::SetItemForeColor( list, noDraw, index, 1 );
	}

	idWStr cleanPlayerName = va( L"%hs", PlayerCleanName( player ).c_str() );
	sdUIList::CleanUserInput( cleanPlayerName );

	sdUIList::SetItemText( list, cleanPlayerName.c_str(), index, 2 );

	if ( player->IsInLimbo() ) {
		sdUIList::SetItemForeColor( list, colorBlack, index, 2 );
	} else {
		float healthFrac = player->health / ( float )UI_PlayerMaxHealth( player );
		healthFrac = idMath::ClampFloat( 0.0f, 1.0f, healthFrac );
		idVec4 healthColor( 1.0f - healthFrac, healthFrac, 0.0f, 1.0f );
		sdUIList::SetItemForeColor( list, healthColor, index, 2 );
	}
}

static void CreateFireTeamList_MyFireTeam( sdUIList* list ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	uiFireTeam_t fireTeam;
	if ( PlayerFireTeam( localPlayer, fireTeam ) ) {
		int index = 0;
		for ( int i = 0; i < fireTeam.members.Num(); i++ ) {
			idPlayer* player = uiGame.GetClient( fireTeam.members[ i ] );
			if ( player == NULL ) {
				continue;
			}
			CreateFireTeamListEntry( list, index, player );
			index++;
		}
	} else {
		etqwTeamInfo* localTeam = localPlayer->etqwGameTeam;
		if ( localTeam == NULL ) {
			return;
		}

		const etqwPlayerTask* localTask = Etqw_HudPlayerActiveTask( localPlayer );

		idStaticList< idPlayer*, MAX_CLIENTS > playerList;

		for ( int i = 0; i < MAX_CLIENTS; i++ ) {
			idPlayer* player = uiGame.GetClient( i );
			if ( player == NULL ) {
				continue;
			}

			if ( player->etqwGameTeam != localTeam ) {
				continue;
			}

			if ( Etqw_PlayerFireTeam( i ) != NULL ) {
				continue;
			}

			if ( Etqw_HudPlayerActiveTask( player ) != localTask ) {
				continue;
			}

			playerList.Append( player );
		}

		for ( int i = 0; i < playerList.Num() && i < MAX_MISSION_TEAM_PLAYERS; i++ ) {
			CreateFireTeamListEntry( list, i, playerList[ i ] );
		}
	}
}

static void CreateFireTeamList_Main( sdUIList* list ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();

	bool canJoin = false;
	bool canCreate = false;
	uiFireTeam_t fireTeam;
	for ( int i = 0; TeamFireTeam( localPlayer->etqwGameTeam, i, fireTeam ); i++ ) {
		if ( fireTeam.members.Num() > 0 ) {
			if ( !fireTeam.isPrivate ) {
				if ( MAX_MISSION_TEAM_PLAYERS - fireTeam.members.Num() > 0 ) {
					canJoin = true;
				}
			}
		} else {
			canCreate = true;
		}
	}

	if ( canJoin ) {
		sdUIList::InsertItem( list, va( L" 1. %ls\tcanjoin", UI_LocalizeText( "guis/hud/fireteam/menu/join" ).c_str() ), 0, 0 );
	} else {
		sdUIList::InsertItem( list, va( L" 1. ^1%ls\tcannot", UI_LocalizeText( "guis/hud/fireteam/menu/join" ).c_str() ), 0, 0 );
	}

	if ( canCreate ) {
		sdUIList::InsertItem( list, va( L" 2. %ls\tcancreate", UI_LocalizeText( "guis/hud/fireteam/menu/create" ).c_str() ), 1, 0 );
	} else {
		sdUIList::InsertItem( list, va( L" 2. ^1%ls\tcannot", UI_LocalizeText( "guis/hud/fireteam/menu/create" ).c_str() ), 1, 0 );
	}
}

static void CreateFireTeamList_Join( sdUIList* list ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();

	int num = 0;
	uiFireTeam_t fireTeam;
	for ( int i = 0; TeamFireTeam( localPlayer->etqwGameTeam, i, fireTeam ); i++ ) {
		if ( !fireTeam.isPrivate ) {
			if ( fireTeam.members.Num() > 0 && MAX_MISSION_TEAM_PLAYERS - fireTeam.members.Num() > 0 ) {
				sdUIList::InsertItem( list, va( L" %i. %hs\t%i", num + 1, fireTeam.name.c_str(), i ), i, 0 );
				num++;
			}
		}
	}
}

static void CreateFireTeamList_Invite( sdUIList* list ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	uiFireTeam_t fireTeam;
	if ( !PlayerFireTeam( localPlayer, fireTeam ) ) {
		return;
	}

	int page = 0;
	if ( sdUserInterfaceLocal* ui = list->GetUI() ) {
		ui->PopScriptVar( page );
	}

	assert( page >= 0 && page <= 1 );

	int numAdded = 0;
	int numFound = 0;
	if ( MAX_MISSION_TEAM_PLAYERS - fireTeam.members.Num() >= 1 ) {
		for ( int i = 0; i < MAX_CLIENTS; i++ ) {
			idPlayer* p = uiGame.GetClient( i );
			if ( p != NULL && p->etqwGameTeam == localPlayer->etqwGameTeam ) {
				if ( Etqw_PlayerFireTeam( i ) == NULL ) {
					numFound++;
					if ( numFound > FIRETEAMLIST_PAGE_NUM_PLAYERS * page && numAdded < FIRETEAMLIST_PAGE_NUM_PLAYERS ) {
						idStr cleanName = PlayerCleanName( p );
						sdUIList::InsertItem( list, va( L" %i. %hs\t%hs", numAdded + 1, cleanName.c_str(), cleanName.c_str() ), numAdded, 0 );
						numAdded++;
					}
				}
			}
		}
	}

	if ( numFound != numAdded ) {
		if ( page == 1 ) {
			sdUIList::InsertItem( list, va( L" %i. %ls\tprevpage", numAdded + 1, UI_LocalizeText( "guis/hud/fireteam/menu/prevpage" ).c_str() ), numAdded, 0 );
		} else {
			sdUIList::InsertItem( list, va( L" %i. %ls\tnextpage", numAdded + 1, UI_LocalizeText( "guis/hud/fireteam/menu/nextpage" ).c_str() ), numAdded, 0 );
		}
		numAdded++;
	}
}

static void CreateFireTeamList_Kick( sdUIList* list ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	uiFireTeam_t fireTeam;
	if ( !PlayerFireTeam( localPlayer, fireTeam ) ) {
		return;
	}

	int numAdded = 0;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* p = uiGame.GetClient( i );
		if ( p != NULL && p != localPlayer && FireTeamIsMember( fireTeam, p ) ) {
			idStr cleanName = PlayerCleanName( p );
			sdUIList::InsertItem( list, va( L" %i. %hs\t%hs", numAdded + 1, cleanName.c_str(), cleanName.c_str() ), numAdded, 0 );
			numAdded++;
		}
	}
}

static void CreateFireTeamList_Promote( sdUIList* list ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	uiFireTeam_t fireTeam;
	if ( !PlayerFireTeam( localPlayer, fireTeam ) ) {
		return;
	}

	int numAdded = 0;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* p = uiGame.GetClient( i );
		if ( p != NULL && p != localPlayer && FireTeamIsMember( fireTeam, p ) ) {
			if ( !Etqw_IsBot( i ) ) {
				idStr cleanName = PlayerCleanName( p );
				sdUIList::InsertItem( list, va( L" %i. %hs\t%hs", numAdded + 1, cleanName.c_str(), cleanName.c_str() ), numAdded, 0 );
				numAdded++;
			}
		}
	}
}

static void CreateFireTeamList_Manage( sdUIList* list ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	uiFireTeam_t fireTeam;
	if ( !PlayerFireTeam( localPlayer, fireTeam ) ) {
		return;
	}

	int index = 0;

	if ( FireTeamIsCommander( fireTeam, localPlayer ) ) {
		bool canInvite = false;
		if ( MAX_MISSION_TEAM_PLAYERS - fireTeam.members.Num() > 0 ) {
			for ( int i = 0; i < MAX_CLIENTS; i++ ) {
				idPlayer* p = uiGame.GetClient( i );
				if ( p != NULL && p->etqwGameTeam == localPlayer->etqwGameTeam ) {
					if ( Etqw_PlayerFireTeam( i ) == NULL ) {
						canInvite = true;
						break;
					}
				}
			}
		}

		if ( canInvite ) {
			sdUIList::InsertItem( list, va( L" %i. %ls\tcaninvite", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/invite" ).c_str() ), index, 0 );
		} else {
			sdUIList::InsertItem( list, va( L" %i. ^1%ls\tcannot", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/invite" ).c_str() ), index, 0 );
		}
		index++;

		if ( fireTeam.members.Num() > 1 ) {
			sdUIList::InsertItem( list, va( L" %i. %ls\tcankick", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/kick" ).c_str() ), index, 0 );
		} else {
			sdUIList::InsertItem( list, va( L" %i. ^1%ls\tcannot", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/kick" ).c_str() ), index, 0 );
		}
		index++;

		sdUIList::InsertItem( list, va( L" %i. %ls\tdisband", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/disband" ).c_str() ), index, 0 );
		index++;

		sdUIList::InsertItem( list, va( L" %i. %ls\tleave", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/leave" ).c_str() ), index, 0 );
		index++;

		int numPromote = 0;
		for ( int i = 0; i < MAX_CLIENTS; i++ ) {
			idPlayer* p = uiGame.GetClient( i );
			if ( p != NULL && p != localPlayer && FireTeamIsMember( fireTeam, p ) ) {
				if ( !Etqw_IsBot( i ) ) {
					numPromote++;
				}
			}
		}
		if ( numPromote > 0 ) {
			sdUIList::InsertItem( list, va( L" %i. %ls\tcanpromote", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/promote" ).c_str() ), index, 0 );
		} else {
			sdUIList::InsertItem( list, va( L" %i. ^1%ls\tcannot", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/promote" ).c_str() ), index, 0 );
		}
		index++;

		if ( fireTeam.isPrivate ) {
			sdUIList::InsertItem( list, va( L" %i. %ls\tpublic", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/makepublic" ).c_str() ), index, 0 );
		} else {
			sdUIList::InsertItem( list, va( L" %i. %ls\tprivate", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/makeprivate" ).c_str() ), index, 0 );
		}
		index++;

		sdUIList::InsertItem( list, va( L" %i. %ls\trename", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/rename" ).c_str() ), index, 0 );
		index++;
	} else {
		bool canPropose = false;
		if ( MAX_MISSION_TEAM_PLAYERS - fireTeam.members.Num() >= 1 ) {
			for ( int i = 0; i < MAX_CLIENTS; i++ ) {
				idPlayer* p = uiGame.GetClient( i );
				if ( p != NULL && p->etqwGameTeam == localPlayer->etqwGameTeam ) {
					if ( Etqw_PlayerFireTeam( i ) == NULL ) {
						canPropose = true;
					}
				}
			}
		}

		if ( canPropose ) {
			sdUIList::InsertItem( list, va( L" %i. %ls\tcanpropose", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/propose" ).c_str() ), index, 0 );
		} else {
			sdUIList::InsertItem( list, va( L" %i. ^1%ls\tcannot", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/propose" ).c_str() ), index, 0 );
		}
		index++;

		sdUIList::InsertItem( list, va( L" %i. %ls\tleave", index + 1, UI_LocalizeText( "guis/hud/fireteam/menu/leave" ).c_str() ), index, 0 );
		index++;
	}
}

void UI_CreateFireTeamList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	int listType = -1;
	if ( sdUserInterfaceLocal* ui = list->GetUI() ) {
		ui->PopScriptVar( listType );
	}

	if ( Etqw_GetRules() == NULL ) {
		return;
	}

	if ( gameLocal.GetLocalPlayer() == NULL ) {
		return;
	}

	if ( listType == FIRETEAMLIST_MYFIRETEAM ) {
		CreateFireTeamList_MyFireTeam( list );
	} else if ( listType == FIRETEAMLIST_MAIN ) {
		CreateFireTeamList_Main( list );
	} else if ( listType == FIRETEAMLIST_JOIN ) {
		CreateFireTeamList_Join( list );
	} else if ( listType == FIRETEAMLIST_INVITE ) {
		CreateFireTeamList_Invite( list );
	} else if ( listType == FIRETEAMLIST_KICK ) {
		CreateFireTeamList_Kick( list );
	} else if ( listType == FIRETEAMLIST_PROMOTE ) {
		CreateFireTeamList_Promote( list );
	} else if ( listType == FIRETEAMLIST_MANAGE ) {
		CreateFireTeamList_Manage( list );
	} else {
		assert( 0 );
	}
}

static int SortPlayersFunc( idPlayer* const* a, idPlayer* const* b ) {
	return idMath::Ftoi( Etqw_ProficiencyXP( ( *b )->entityNumber ) ) - idMath::Ftoi( Etqw_ProficiencyXP( ( *a )->entityNumber ) );
}

static void SortTeamPlayers( etqwTeamInfo* team, idList< idPlayer* >& list ) {
	list.Clear();

	idList< idPlayer* > specList;

	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* p = uiGame.GetClient( i );
		if ( p == NULL ) {
			continue;
		}

		if ( p->etqwGameTeam != team ) {
			idPlayer* specClient = p->spectating ? uiGame.GetClient( p->spectator ) : NULL;
			if ( specClient == NULL || specClient == p ) {
				continue;
			}
			if ( specClient->etqwGameTeam != team ) {
				continue;
			}
			specList.Append( p );
			continue;
		}

		list.Append( p );
	}

	list.Sort( SortPlayersFunc );

	specList.Sort( SortPlayersFunc );
	list.Append( specList );
}

static int InsertScoreboardPlayer( sdUIList* list, idPlayer* player, const uiFireTeam_t* fireTeam, const wchar_t* noMissionText, bool showClass, float& averagePing, float& averageXP, int& numInGamePlayers, int index ) {
	static idVec4 noDraw( 0, 0, 0, 0 );
	index = sdUIList::InsertItem( list, L"", index, 0 );
	bool spectating = UI_IsSpectator( player );
	int clientNum = player->entityNumber;

	if ( showClass ) {
		const char* className = player->spawnArgs.GetString( "etqw_class" );
		if ( className[ 0 ] != '\0' ) {
			sdUIList::SetItemIcon( list, className, index, 0 );
			sdUIList::SetItemForeColor( list, colorWhite, index, 0 );
		}
	}

	idStr rankTitle;
	idStr rankMaterial;
	if ( spectating ) {
		sdUIList::SetItemIcon( list, "spectating", index, 1 );
		sdUIList::SetItemForeColor( list, colorWhite, index, 1 );
	} else if ( UI_PlayerRank( clientNum, rankTitle, rankMaterial ) ) {
		bool isBot = Etqw_IsBot( clientNum );
		bool shouldCheckReady = !isBot && UI_RulesNeedsReady();

		if ( shouldCheckReady && !UI_IsReady( player ) ) {
			sdUIList::SetItemIcon( list, "notready", index, 1 );
			sdUIList::SetItemForeColor( list, colorWhite, index, 1 );
		} else {
			if ( Etqw_PlayerCarryingObjective( player ) ) {
				sdUIList::SetItemIcon( list, "documents", index, 1 );
				sdUIList::SetItemForeColor( list, colorWhite, index, 1 );
			} else {
				if ( isBot ) {
					sdUIList::SetItemIcon( list, "bot", index, 1 );
					sdUIList::SetItemForeColor( list, colorWhite, index, 1 );
				} else {
					sdUIList::SetItemIcon( list, rankMaterial.c_str(), index, 1 );
					sdUIList::SetItemForeColor( list, colorWhite, index, 1 );
				}
			}
		}
	} else {
		bool isBot = Etqw_IsBot( clientNum );
		if ( isBot ) {
			sdUIList::SetItemIcon( list, "bot", index, 1 );
			sdUIList::SetItemForeColor( list, colorWhite, index, 1 );
		} else {
			sdUIList::SetItemForeColor( list, noDraw, index, 1 );
		}
	}

	if ( fireTeam != NULL ) {
		sdUIList::SetItemText( list, va( L"%hs", fireTeam->name.c_str() ), index, 2 );
	}

	idWStr cleanPlayerName = va( L"%hs", UI_PlayerName( player ) );
	sdUIList::CleanUserInput( cleanPlayerName );

	sdUIList::SetItemText( list, cleanPlayerName.c_str(), index, 3 );

	if ( !spectating && ( fireTeam == NULL || FireTeamIsCommander( *fireTeam, player ) ) ) {
		const etqwPlayerTask* task = NULL;
		if ( fireTeam != NULL ) {
			if ( idPlayer* commander = uiGame.GetClient( fireTeam->members[ 0 ] ) ) {
				task = Etqw_HudPlayerActiveTask( commander );
			}
		} else {
			task = Etqw_HudPlayerActiveTask( player );
		}

		if ( task != NULL ) {
			sdUIList::SetItemText( list, UI_TaskTitle( const_cast< etqwPlayerTask* >( task ) ).c_str(), index, 4 );
		} else {
			sdUIList::SetItemText( list, noMissionText, index, 4 );
		}
	}

	int ping = gameLocal.mpGame.GetPlayerPing( clientNum );
	float xp = Etqw_ProficiencyXP( clientNum );

	if ( !spectating ) {
		sdUIList::SetItemText( list, va( L"%i", idMath::Ftoi( xp ) ), index, 5 );
	}
	sdUIList::SetItemText( list, va( L"%i", ping ), index, 6 );

	list->SetItemDataInt( clientNum, index, 7 );

	if ( !spectating ) {
		numInGamePlayers++;
		averagePing += ping;
		averageXP += xp;
	}
	if ( player == gameLocal.GetLocalPlayer() ) {
		list->SelectItem( index );
	}

	return index;
}

static void UpdateScoreboard( sdUIList* list, const char* teamName ) {
	sdUIList::ClearItems( list );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();

	int index = UI_TeamIndexForName( teamName );

	if ( index <= 0 ) {
		list->GetUI()->PushScriptVar( 0.0f );
		list->GetUI()->PushScriptVar( 0.0f );
		list->GetUI()->PushScriptVar( 0.0f );
		return;
	}

	etqwTeamInfo* teamInfo = Etqw_GetTeam( index - 1 );

	etqwTeamInfo* localTeam = localPlayer == NULL ? NULL : localPlayer->etqwGameTeam;

	bool showClass = localTeam == NULL ? true : localTeam == teamInfo;

	idList< idPlayer* > players;
	SortTeamPlayers( teamInfo, players );

	float averageXP = 0.0f;
	float averagePing = 0.0f;

	idWStr noMissionText;
	etqwPlayerTask* objectiveTask = UI_TeamObjectiveTask( teamInfo );
	if ( objectiveTask != NULL ) {
		noMissionText = UI_TaskTitle( objectiveTask );
	} else {
		noMissionText = UI_LocalizeText( "guis/game/scoreboard/nomission" );
	}

	int numInGamePlayers = 0;

	for ( int i = 0; i < players.Num(); i++ ) {
		idPlayer* player = players[ i ];

		uiFireTeam_t fireTeam;
		const uiFireTeam_t* ft = PlayerFireTeam( player, fireTeam ) ? &fireTeam : NULL;

		InsertScoreboardPlayer( list, player, ft, noMissionText.c_str(), showClass, averagePing, averageXP, numInGamePlayers, -1 );
	}

	if ( numInGamePlayers > 0 ) {
		averagePing /= numInGamePlayers;
		averageXP /= numInGamePlayers;
	}

	list->GetUI()->PushScriptVar( averageXP );
	list->GetUI()->PushScriptVar( averagePing );
	list->GetUI()->PushScriptVar( numInGamePlayers );
}

void UI_CreateScoreboardList( sdUIList* list ) {
	if ( Etqw_GetRules() != NULL ) {
		idStr teamName;
		if ( sdUserInterfaceLocal* ui = list->GetUI() ) {
			ui->PopScriptVar( teamName );
		}
		UpdateScoreboard( list, teamName );
	} else {
		if ( sdUserInterfaceLocal* ui = list->GetUI() ) {
			idStr name;
			ui->PopScriptVar( name );
			ui->PushScriptVar( 0.0f );
			ui->PushScriptVar( 0.0f );
			ui->PushScriptVar( 0.0f );
		}
	}
}

void UI_CreateSpawnLocationList( sdUIList* list ) {
	sdUIList::ClearItems( list );
	idStr team;
	list->GetUI()->PopScriptVar( team );

	etqwTeamInfo* info = Etqw_FindTeam( team.c_str() );
	if ( info == NULL ) {
		return;
	}

	idList< idEntity* > spawnLocations;
	for ( int i = 0; i < info->spawnPoints.Num(); i++ ) {
		idEntity* spawn = info->spawnPoints[ i ].GetEntity();
		if ( spawn != NULL ) {
			spawnLocations.Append( spawn );
		}
	}

	int currentSpawn = -1;
	int defaultSpawn = -1;

	int numLocs = spawnLocations.Num();
	idList< int > spawnCounts;
	spawnCounts.AssureSize( numLocs, 0 );

	const idEntity* defaultSpawnLocation = info->GetDefaultSpawn();
	const idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = uiGame.GetClient( i );
		if ( player == NULL || player->etqwGameTeam != info ) {
			continue;
		}
		const idEntity* playerSpawnLoc = Etqw_GetPlayerSpawnPoint( i );
		for ( int si = 0; si < numLocs; si++ ) {
			const idEntity* spawn = spawnLocations[ si ];
			if ( playerSpawnLoc == NULL && spawn == defaultSpawnLocation ) {
				defaultSpawn = si;
				spawnCounts[ defaultSpawn ]++;
				break;
			}
			if ( spawn == playerSpawnLoc ) {
				spawnCounts[ si ]++;

				if ( player == localPlayer ) {
					currentSpawn = si;
				}
				break;
			}
		}
	}

	idWStr loc;
	for ( int i = 0; i < numLocs; i++ ) {
		const idEntity* spawn = spawnLocations[ i ];

		loc = UI_LocationText( spawn->GetPhysics()->GetOrigin() );
		int index = sdUIList::InsertItem( list, va( L"%ls\t%i\t%hs", loc.c_str(), spawnCounts[ i ], spawn->GetName() ), -1, 0 );
		if ( i == currentSpawn ) {
			list->SelectItem( index );
		}
	}
	int index = sdUIList::InsertItem( list, L"<loc = 'guis/mainmenu/defaultspawn'>\t\t", -1, 0 );
	if ( currentSpawn == -1 ) {
		list->SelectItem( index );
	}
}

void UI_CreateCallVoteList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		return;
	}

	for ( int voteIndex = 0; voteIndex < Etqw_NumCallVotes(); voteIndex++ ) {
		if ( !Etqw_CanUseCallVote( voteIndex, localPlayer ) ) {
			continue;
		}

		idWStr temp = va( L"%hs", Etqw_CallVoteTitle( voteIndex ).c_str() );
		int index = sdUIList::InsertItem( list, temp.c_str(), -1, 0 );
		list->SetItemDataInt( voteIndex, index, 0 );
	}
}

void UI_CreateCallVoteOptionList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	int voteIndex;
	list->GetUI()->PopScriptVar( voteIndex );

	if ( voteIndex < 0 || voteIndex >= Etqw_NumCallVotes() ) {
		return;
	}

	idStrList titles;
	idStrList values;
	idStrList images;
	Etqw_CallVoteOptions( voteIndex, titles, values );
	Etqw_CallVoteOptionImages( voteIndex, images );

	const char* aspect = idStr::Icmp( Etqw_CallVoteCommand( voteIndex ), "setcampaign" ) == 0 ? "1.333" : "1.7777";

	for ( int i = 0; i < titles.Num(); i++ ) {
		idWStr text;
		if ( i < images.Num() ) {
			text = va( L"%hs\t%hs\t%hs", titles[ i ].c_str(), images[ i ].c_str(), aspect );
		} else {
			text = va( L"%hs", titles[ i ].c_str() );
		}
		int index = sdUIList::InsertItem( list, text.c_str(), -1, 0 );
		list->SetItemDataInt( i, index, 0 );
	}
}

void UI_CreateLifeStatsList( sdUIList* list ) {
	sdUIList::ClearItems( list );
}

void UI_CreatePlayerAdminList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	idWStr cleanPlayerName;
	int index = 0;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = uiGame.GetClient( i );
		if ( player == NULL ) {
			continue;
		}

		idPlayer* groupPlayer = player;
		if ( !gameLocal.isClient && player == gameLocal.GetLocalPlayer() ) {
			groupPlayer = NULL;
		}
		bool superUser = false;
		const char* groupName = Etqw_AdminPlayerGroupName( groupPlayer, superUser );

		cleanPlayerName = va( L"%hs", PlayerCleanName( player ).c_str() );
		sdUIList::CleanUserInput( cleanPlayerName );
		sdUIList::InsertItem( list, cleanPlayerName.c_str(), index, 0 );

		if ( superUser ) {
			sdUIList::SetItemText( list, L"<loc = 'guis/admin/superuser'>", index, 1 );
		} else {
			sdUIList::SetItemText( list, va( L"%hs", groupName ), index, 1 );
		}

		index++;
	}
}

void UI_CreateUserGroupList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		return;
	}

	idPlayer* groupPlayer = gameLocal.isClient ? localPlayer : NULL;

	int index = 0;
	for ( int i = 1; i < Etqw_AdminNumUserGroups(); i++ ) {
		if ( !Etqw_AdminCanControlGroup( groupPlayer, i ) ) {
			continue;
		}

		sdUIList::InsertItem( list, va( L"%hs", Etqw_AdminUserGroupName( i ) ), index, 0 );
		index++;
	}
}

void UI_CreateServerConfigList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	idStrList configs;
	Etqw_ServerConfigNames( configs );
	for ( int i = 0; i < configs.Num(); i++ ) {
		sdUIList::InsertItem( list, va( L"%hs", configs[ i ].c_str() ), i, 0 );
	}
}
