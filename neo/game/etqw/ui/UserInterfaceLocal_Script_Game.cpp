#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/PlayerProperties.h"
#include "etqw/ui/LimboProperties.h"

#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UserInterfaceExpressions.h"
#include "etqw/ui/UserInterfaceManagerLocal.h"


#include "Player.h"
#include "Weapon.h"


using namespace sdProperties;

void sdUserInterfaceLocal::Script_GetTeamPlayerCount( sdUIFunctionStack& stack ) {
	idStr teamName;
	stack.Pop( teamName );

	int index = UI_TeamIndexForName( teamName );
	if( index == -1 ) {
		stack.Push( 0 );
		return;
	}

	sdTeamInfo* team = NULL;
	if( index > 0 ) {
		team = Etqw_GetTeam( index - 1 );
	}

	int count = 0;
	for( int i = 0; i < gameLocal.numClients; i++ ) {
		idPlayer* client = uiGame.GetClient( i );
		if( !client || client->etqwGameTeam != team )  {
			continue;
		}

		count++;
	}
	stack.Push( count );
}

idCVar g_debugSpecatorList( "g_debugSpecatorList", "0", CVAR_GAME | CVAR_INTEGER, "fills the spectator list with fake players" );

void sdUserInterfaceLocal::Script_GetSpecatorList( sdUIFunctionStack& stack ) {
	sdStringBuilder_Heap spectators;
	for( int i = 0; i < g_debugSpecatorList.GetInteger(); i++ ) {
		if( spectators.Length() > 0 ) {
			spectators += ", ";
		}
		spectators += va( "Spectator %i", i );
	}

	idStaticList< idPlayer*, 32 > players;

	for( int i = 0; i < gameLocal.numClients; i++ ) {
		idPlayer* client = uiGame.GetClient( i );
		if( !client || !client->spectating )  {
			continue;
		}
		if( UI_PlayerName( client )[ 0 ] == '\0' ) {
			continue;
		}

		players.Append( client );
	}

	for( int i = 0; i < players.Num(); i++ ) {
		if( spectators.Length() > 0 ) {
			spectators += ", ";
		}
		spectators += UI_PlayerName( players[ i ] );
	}
	stack.Push( spectators.c_str() );
}

void sdUserInterfaceLocal::Script_UpdateLimboProficiency( sdUIFunctionStack& stack ) {
	idStr className;
	stack.Pop( className );

	uiGame.limboProperties.SetProficiencySource( className );
}

void sdUserInterfaceLocal::EnumerateItemsForBank( idList< itemBankPair_t >& items, const char* className, int slot, int package ) {
	items.Clear();

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		return;
	}

	UI_EnumerateClassItems( localPlayer, className, slot, package, items );
}

void sdUserInterfaceLocal::Script_GetWeaponData( sdUIFunctionStack& stack ) {
	idStr className;
	int slot;
	int item;
	int package;
	idStr key;
	stack.Pop( className );
	stack.Pop( slot );
	stack.Pop( item );
	stack.Pop( package );
	stack.Pop( key );

	idList< itemBankPair_t > items;
	EnumerateItemsForBank( items, className, slot, package );

	if ( item >= 0 && item < items.Num() ) {
		idDict data;
		idDict clip;
		Etqw_GetInvItemData( items[ item ].first->GetName(), data, clip );
		stack.Push( data.GetString( key ) );
	} else {
		stack.Push( "" );
	}
}

void sdUserInterfaceLocal::Script_GetWeaponBankForName( sdUIFunctionStack& stack ) {
	idStr name;
	stack.Pop( name );

	int bankNum = -1;
	if ( name.Length() > 0 ) {
		int bank = UI_InvSlotBank( name );
		if( bank != -2 ) {
			bankNum = bank + 1;
		}
	}
	if( bankNum == -1 ) {
		gameLocal.Warning( "sdUserInterfaceLocal::Script_GetWeaponBankForName: '%s' unknown inventory slot '%s'", GetName(), name.c_str() );
	}
	stack.Push( bankNum );
}

void sdUserInterfaceLocal::Script_GetNumWeaponPackages( sdUIFunctionStack& stack ) {
	idStr className;
	stack.Pop( className );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		stack.Push( 0 );
		return;
	}

	stack.Push( UI_NumWeaponPackages( localPlayer, className ) );
}

void sdUserInterfaceLocal::Script_GetRoleCountForTeam( sdUIFunctionStack& stack ) {
	idStr teamName;
	idStr roleName;
	stack.Pop( teamName );
	stack.Pop( roleName );

	sdTeamInfo* team = Etqw_FindTeam( teamName );
	if( !team ) {
		gameLocal.Warning( "sdUserInterfaceLocal::Script_GetRoleCountForTeam: '%s' Unknown team '%s'", GetName(), teamName.c_str() );
		return;
	}

	int count = 0;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = uiGame.GetClient( i );
		if ( player == NULL ) {
			continue;
		}

		if ( player->etqwGameTeam != team ) {
			continue;
		}

		const char* playerClass = UI_PlayerClassName( player );
		if( playerClass[ 0 ] != '\0' && roleName.Icmp( playerClass ) == 0 ) {
			count++;
		}
	}

	stack.Push( count );
}

void sdUserInterfaceLocal::Script_GetEquivalentClass( sdUIFunctionStack& stack ) {
	idStr currentTeam;
	idStr targetTeam;
	idStr currentClass;

	stack.Pop( currentTeam );
	stack.Pop( targetTeam );
	stack.Pop( currentClass );

	if( targetTeam.IsEmpty() ) {
		stack.Push( "" );
		return;
	}

	int srcIndex = UI_TeamIndexForName( currentTeam );
	int targetIndex = UI_TeamIndexForName( targetTeam );

	if( srcIndex == 0 || ( srcIndex == -1 && targetIndex > 0 ) ) {
		stack.Push( UI_TeamDefaultClass( Etqw_GetTeam( targetIndex - 1 ) ) );
		return;
	}
	if( srcIndex == 0 || targetIndex == 0 ) {
		stack.Push( "" );
		return;
	}

	sdTeamInfo* srcTeamObj = Etqw_GetTeam( srcIndex - 1 );
	sdTeamInfo* targetTeamObj = Etqw_GetTeam( targetIndex - 1 );

	idStr className = currentClass;
	if( Etqw_FindGenericDecl( "playerClass", className ) == NULL ) {
		className = UI_TeamDefaultClass( srcTeamObj );
		if( className.IsEmpty() ) {
			return;
		}
	}

	idStr remappedClass = Etqw_EquivalentClass( className, srcTeamObj, targetTeamObj );
	if( Etqw_FindGenericDecl( "playerClass", remappedClass ) == NULL ) {
		gameLocal.Warning( "sdUserInterfaceLocal::Script_GetEquivalentClass: could not find equivalent class for '%s' on team '%s'", currentClass.c_str(), targetTeam.c_str() );
		stack.Push( "" );
	}

	stack.Push( remappedClass.c_str() );
}

void sdUserInterfaceLocal::Script_GetClassSkin( sdUIFunctionStack& stack ) {
	idStr className;
	stack.Pop( className );

	stack.Push( UI_ClassSkin( className ) );
}

void sdUserInterfaceLocal::Script_ToggleReady( sdUIFunctionStack& stack ) {
	if( gameLocal.GetLocalPlayer() != NULL ) {
		cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "_ready\n" );
	}
}

void sdUserInterfaceLocal::Script_ExecVote( sdUIFunctionStack& stack ) {
	UI_ExecVote( this );
}

void sdUserInterfaceLocal::Script_GetCommandMapTitle( sdUIFunctionStack& stack ) {
	int id;
	stack.Pop( id );

	const char* title = UI_ChoosablePlayZoneTitle( id );
	if( title == NULL || title[ 0 ] == '\0' ) {
		stack.Push( declHolder.declLocStrType.LocalFind( "blank" )->Index() );
		return;
	}
	stack.Push( declHolder.declLocStrType.LocalFind( title )->Index() );
}

void sdUserInterfaceLocal::Script_GetPersistentRankInfo( sdUIFunctionStack& stack ) {
	idStr type;
	stack.Pop( type );

	idStr title;
	idStr material;
	if ( UI_FindRankForLevel( 0, title, material ) ) {
		if( !type.Icmp( "title" ) ) {
			stack.Push( title.c_str() );
			return;
		} else if( !type.Icmp( "material" ) ) {
			stack.Push( material.c_str() );
			return;
		} else if( !type.Icmpn( "next", 4 ) ) {
			if( !idStr::Icmp( type.c_str() + 4, "achievementAvailable" )) {
				stack.Push( "0" );
				return;
			}
			stack.Push( "" );
			return;
		}
	}

	gameLocal.Warning( "Script_GetPersistentRankInfo: unknown rank info type '%s' for rank index '%i'", type.c_str(), 0 );
	stack.Push( "" );
}

void sdUserInterfaceLocal::Script_SetSpawnPoint( sdUIFunctionStack& stack ) {
	idStr name;
	stack.Pop( name );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if( localPlayer == NULL ) {
		return;
	}

	if( name.IsEmpty() ) {
		UI_SetLocalSpawnPoint( NULL );
		return;
	}

	idEntity* spawnPoint = gameLocal.FindEntity( name.c_str() );
	if( spawnPoint == NULL ) {
		gameLocal.Warning( "Script_SetSpawnPoint: could not find '%s'", name.c_str() );
		return;
	}

	UI_SetLocalSpawnPoint( spawnPoint );
}

void sdUserInterfaceLocal::Script_HighlightSpawnPoint( sdUIFunctionStack& stack ) {
	idStr name;
	stack.Pop( name );

	idStr teamName;
	stack.Pop( teamName );

	bool setHighlight;
	stack.Pop( setHighlight );

	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if( localPlayer == NULL ) {
		return;
	}

	sdTeamInfo* info = Etqw_FindTeam( teamName.c_str() );
	if( info == NULL ) {
		return;
	}

	idEntity* spawnPoint = NULL;

	if( name.IsEmpty() ) {
		spawnPoint = info->GetDefaultSpawn();
		if( spawnPoint == NULL ) {
			return;
		}
	} else {
		spawnPoint = gameLocal.FindEntity( name.c_str() );
		if( spawnPoint == NULL ) {
			gameLocal.Warning( "Script_HighlightSpawnPoint: could not find '%s'", name.c_str() );
			return;
		}
	}

	etqwScript::idScriptObject* obj = spawnPoint->GetEtqwScriptObject();
	if ( obj != NULL ) {
		const etqwScript::sdProgram::sdFunction* function = obj->GetFunction( "OnHighlight" );
		if ( function != NULL ) {
			etqwScript::sdScriptHelper h1;
			h1.Push( setHighlight ? 1.0f : 0.0f );
			obj->CallNonBlockingScriptEvent( function, h1 );
		}
	}
}

void sdUserInterfaceLocal::Script_MutePlayer( sdUIFunctionStack& stack ) {
	idStr playerName;
	bool mute;
	stack.Pop( playerName );
	stack.Pop( mute );

	idPlayer* player = UI_GetClientByName( playerName );
	if( player == NULL ) {
		return;
	}

	UI_MutePlayerLocal( player->entityNumber, mute );
}

void sdUserInterfaceLocal::Script_MutePlayerQuickChat( sdUIFunctionStack& stack ) {
	idStr playerName;
	bool mute;
	stack.Pop( playerName );
	stack.Pop( mute );

	idPlayer* player = UI_GetClientByName( playerName );
	if( player == NULL ) {
		return;
	}

	UI_MutePlayerQuickChatLocal( player->entityNumber, mute );
}

void sdUserInterfaceLocal::Script_SpectateClient( sdUIFunctionStack& stack ) {
	int spectateeNum;
	stack.Pop( spectateeNum );

	assert( spectateeNum >= 0 && spectateeNum < MAX_CLIENTS );

	UI_ChangeLocalSpectateClient( spectateeNum );
}

void sdUserInterfaceLocal::Script_ChatCommand( sdUIFunctionStack& stack ) {
	idStr chatCommand;
	idWStr text;

	stack.Pop( chatCommand );
	stack.Pop( text );

	if ( chatCommand.Icmp( "say" ) == 0 ) {
		UI_ChatSay( text, "say" );
	} else if ( chatCommand.Icmp( "sayteam" ) == 0 ) {
		UI_ChatSay( text, "sayTeam" );
	} else if ( chatCommand.Icmp( "sayfireteam" ) == 0 ) {
		UI_ChatSay( text, "sayFireteam" );
	} else {
		gameLocal.Warning( "sdUserInterfaceLocal::Script_ChatCommand Invalid Chat Command '%s'", chatCommand.c_str() );
	}
}
