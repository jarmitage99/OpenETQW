#include "etqw/ui/UiPrecompiled.h"
#include "framework/async/NetworkSystem.h"
#include "etqw/ui/PlayerProperties.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/WayPointManager.h"

#include "Player.h"
#include "etqw/EtqwVotes.h"
#include "etqw/EtqwMenus.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwDeploy.h"

struct etqwFireTeam_t;
etqwFireTeam_t* Etqw_PlayerFireTeam( int clientNum );
bool Etqw_FireTeamInfo( int team, int index, idStr& name, bool& isPrivate, idList< int >& members );

extern idCVar g_commandMapZoom;

static idStr DeclText( const idDecl* decl ) {
	idStr text;
	text.Fill( ' ', decl->GetTextLength() + 1 );
	decl->GetText( &text[ 0 ] );
	return text.c_str();
}

static const idDeclEtqwGeneric* FindClass( const char* className ) {
	if ( className == NULL || className[ 0 ] == '\0' ) {
		return NULL;
	}
	const idDeclEtqwGeneric* playerClass = Etqw_FindGenericDecl( "playerClass", className );
	if ( playerClass == NULL || playerClass->FindBlock( "info" ) == NULL ) {
		return NULL;
	}
	return playerClass;
}

static const idDeclEtqwGeneric* RankByIndex( int index ) {
	declType_t type = declManager->GetDeclTypeFromName( "rankDef" );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		return NULL;
	}
	return static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, index ) );
}

static void ParseProficiencyCategory( idLexer& src, uiProficiencyCategory_t& category ) {
	idToken token;
	idToken value;
	if ( !src.CheckTokenString( "{" ) ) {
		return;
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return;
		}
		if ( token == "{" ) {
			src.UnreadToken( &token );
			src.SkipBracedSection();
			continue;
		}
		if ( token.Icmp( "text" ) == 0 ) {
			src.ReadToken( &value );
			continue;
		}
		if ( token.Icmp( "level" ) != 0 ) {
			continue;
		}
		uiProficiencyUpgrade_t& upgrade = category.upgrades.Alloc();
		upgrade.level = src.ParseInt();
		upgrade.text.Clear();
		upgrade.title.Clear();
		upgrade.materialInfo.Clear();
		if ( !src.CheckTokenString( "{" ) ) {
			continue;
		}
		while ( src.ReadToken( &token ) && token != "}" ) {
			if ( !src.ReadToken( &value ) ) {
				return;
			}
			if ( token.Icmp( "text" ) == 0 ) {
				upgrade.text = value;
			} else if ( token.Icmp( "title" ) == 0 ) {
				upgrade.title = value;
			} else if ( token.Icmp( "icon" ) == 0 ) {
				upgrade.materialInfo = value;
			}
		}
	}
}

static void ParseClassProficiencies( idLexer& src, idList< uiProficiencyCategory_t >& categories ) {
	idToken token;
	idToken name;
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return;
		}
		if ( token == "{" ) {
			src.UnreadToken( &token );
			src.SkipBracedSection();
			continue;
		}
		if ( token.Icmp( "proficiency" ) == 0 ) {
			if ( !src.ReadToken( &name ) ) {
				return;
			}
			int index = Etqw_ProficiencyTypeIndex( name );
			if ( index < 0 ) {
				if ( src.ReadToken( &token ) && token == "{" ) {
					src.UnreadToken( &token );
					src.SkipBracedSection();
				}
				continue;
			}
			uiProficiencyCategory_t& category = categories.Alloc();
			category.index = index;
			category.upgrades.Clear();
			ParseProficiencyCategory( src, category );
			continue;
		}
		const char* body = Etqw_GenericDeclTemplate( token );
		if ( body != NULL ) {
			idLexer templateSrc( body, idStr::Length( body ), token, DECL_LEXER_FLAGS );
			ParseClassProficiencies( templateSrc, categories );
		}
	}
}

static const idDict& TaskInfo( etqwPlayerTask* task ) {
	const idDict* data = task->GetDecl()->FindBlock( "data" );
	return data != NULL ? *data : task->GetDict();
}

static bool TaskInfoIsObjective( etqwPlayerTask* task ) {
	const idDict& info = TaskInfo( task );
	return !info.GetBool( "task" ) && info.GetBool( "objective" );
}

static bool TaskInfoIsMission( etqwPlayerTask* task ) {
	const idDict& info = TaskInfo( task );
	return !info.GetBool( "task" ) && !info.GetBool( "objective" );
}

static const char* TaskLocStr( const idDict& info, const char* key, const char* fallback ) {
	const char* name = info.GetString( key );
	if ( declHolder.declLocStrType.LocalFind( name, false ) == NULL ) {
		return fallback;
	}
	return name;
}

static idWStr TaskTimeLimit( etqwPlayerTask* task ) {
	float time = TaskInfo( task ).GetFloat( "time_limit" );
	int ms = 0;
	if ( time <= 0.0f ) {
		etqwGameRules* rules = Etqw_GetRules();
		if ( rules != NULL ) {
			ms = rules->GetGameTime();
		}
	} else {
		ms = SEC2MS( time ) - ( gameLocal.time - task->GetCreationTime() );
	}
	return va( L"%hs", UI_MS2HMS( ms ) );
}

static idWStr ProcessTaskTitle( etqwPlayerTask* task, const wchar_t* text ) {
	idWStr output;
	const wchar_t* p = text;
	while ( *p != L'\0' ) {
		if ( *p != L'%' ) {
			output += *p;
			p++;
			continue;
		}
		p++;
		if ( *p == L'\0' ) {
			break;
		}
		if ( *p == L'%' ) {
			output += L'%';
			p++;
		} else if ( *p == L'r' ) {
			idEntity* other = task->GetEntity();
			idPlayer* player = gameLocal.GetLocalPlayer();
			if ( other == NULL || player == NULL ) {
				output += L"???";
			} else {
				float range = ( player->GetPhysics()->GetOrigin() - other->GetPhysics()->GetOrigin() ).Length();
				output += va( L"%im", static_cast< int >( InchesToMetres( range ) ) );
			}
			p++;
		} else if ( *p == L'n' ) {
			idEntity* other = task->GetEntity();
			if ( other != NULL ) {
				const sdDeclLocStr* name = declHolder.declLocStrType.LocalFind( other->spawnArgs.GetString( "task_name" ), false );
				if ( name != NULL ) {
					output += name->GetText();
				}
			}
			p++;
		} else if ( *p == L'm' ) {
			idWStr timeLimit = TaskTimeLimit( task );
			timeLimit += L" ";
			if ( timeLimit.Find( L':' ) != idWStr::INVALID_POSITION ) {
				timeLimit += UI_LocalizeText( "game/tasks/min" );
			} else {
				timeLimit += UI_LocalizeText( "game/tasks/sec" );
			}
			output += timeLimit;
			p++;
		} else {
			output += L'%';
		}
	}
	return output;
}

static void AddBankItems( const idStrList& names, int slot, int packageIndex, idList< sdPair< const idDeclEtqwInvItem*, int > >& items ) {
	for ( int i = 0; i < names.Num(); i++ ) {
		const idDeclEtqwInvItem* item = static_cast< const idDeclEtqwInvItem* >( declManager->FindType( DECL_ETQW_INVITEM, names[ i ], false ) );
		if ( item == NULL ) {
			continue;
		}
		idDict data;
		idDict clip;
		Etqw_GetInvItemData( names[ i ], data, clip );
		if ( data.GetBool( "weapon_menu_ignore" ) ) {
			continue;
		}
		const idDeclEtqwGeneric* slotDecl = Etqw_FindGenericDecl( "invSlotDef", item->slot );
		int itemSlot = slotDecl != NULL ? slotDecl->Index() : -1;
		if ( itemSlot != slot ) {
			continue;
		}
		items.Append( sdPair< const idDeclEtqwInvItem*, int >( item, packageIndex ) );
	}
}

int UI_TeamIndexForName( const char* name ) {
	int index = -1;
	if ( !idStr::Icmp( name, "s" ) || !idStr::Icmp( name, "spec" ) || !idStr::Icmp( name, "spectator" ) ) {
		index = 0;
	} else {
		for ( int i = 0; i < Etqw_NumTeams(); i++ ) {
			if ( !idStr::Icmp( name, Etqw_GetTeam( i )->GetLookupName() ) ) {
				index = i + 1;
			}
		}
	}
	return index;
}

const char* UI_PlayerName( idPlayer* player ) {
	return va( "%s", Etqw_UserInfoName( player->entityNumber, "" ).c_str() );
}

idWStr UI_PlayerWideName( idPlayer* player ) {
	return va( L"%hs", UI_PlayerName( player ) );
}

const char* UI_PlayerClassName( idPlayer* player ) {
	if ( player->etqwGameTeam == NULL ) {
		return "";
	}
	return player->spawnArgs.GetString( "etqw_class" );
}

const char* UI_TeamDefaultClass( etqwTeamInfo* team ) {
	if ( team == NULL ) {
		return "";
	}
	const idDeclEtqwGeneric* playerClass = Etqw_FindGenericDecl( "playerClass", team->GetDict().GetString( "pc_default" ) );
	return playerClass != NULL ? playerClass->GetName() : "";
}

const char* UI_ClassSkin( const char* className ) {
	const idDeclEtqwGeneric* playerClass = FindClass( className );
	if ( playerClass == NULL ) {
		return "";
	}
	const idDeclSkin* skin = Etqw_ClimateSkin( playerClass->FindBlock( "info" )->GetString( "climate_skin_key" ) );
	return skin != NULL ? skin->GetName() : "";
}

void UI_EnumerateClassItems( idPlayer* player, const char* className, int slot, int package, idList< sdPair< const idDeclEtqwInvItem*, int > >& items ) {
	const idDeclEtqwGeneric* playerClass = FindClass( className );
	if ( playerClass == NULL ) {
		return;
	}

	idStrList names;
	if ( !Etqw_GetPackageItems( playerClass->FindBlock( "info" )->GetString( "items" ), player, names ) ) {
		return;
	}
	AddBankItems( names, slot, -1, items );

	idList< idStrList > options;
	Etqw_GetClassOptions( playerClass, options );
	if ( options.Num() == 0 ) {
		return;
	}
	const idStrList& packageOptions = options[ 0 ];
	if ( package < 0 ) {
		for ( int i = 0; i < packageOptions.Num(); i++ ) {
			Etqw_GetPackageItems( packageOptions[ i ], player, names );
			AddBankItems( names, slot, i, items );
		}
	} else if ( package < packageOptions.Num() ) {
		Etqw_GetPackageItems( packageOptions[ package ], player, names );
		AddBankItems( names, slot, package, items );
	}
}

int UI_InvSlotBank( const char* slotName ) {
	const idDeclEtqwGeneric* slot = Etqw_FindGenericDecl( "invSlotDef", slotName );
	if ( slot == NULL ) {
		return -2;
	}
	return slot->dict.GetInt( "bank", "0" ) - 1;
}

int UI_NumWeaponPackages( idPlayer* player, const char* className ) {
	const idDeclEtqwGeneric* playerClass = FindClass( className );
	if ( playerClass == NULL ) {
		return 0;
	}
	idList< idStrList > options;
	Etqw_GetClassOptions( playerClass, options );
	if ( options.Num() == 0 ) {
		return 0;
	}
	int count = 0;
	for ( int i = 0; i < options[ 0 ].Num(); i++ ) {
		idStrList names;
		if ( Etqw_GetPackageItems( options[ 0 ][ i ], player, names ) && names.Num() > 0 ) {
			count++;
		}
	}
	return count;
}

void UI_ExecVote( sdUserInterfaceLocal* ui ) {
	int voteIndex;
	ui->PopScriptVar( voteIndex );

	int voteKey;
	ui->PopScriptVar( voteKey );

	if ( voteIndex < 0 || voteIndex >= Etqw_NumCallVotes() ) {
		return;
	}

	idStrList titles;
	idStrList values;
	Etqw_CallVoteOptions( voteIndex, titles, values );
	if ( values.Num() == 0 ) {
		Etqw_ExecCallVote( voteIndex, "" );
		return;
	}
	if ( voteKey < 0 || voteKey >= values.Num() ) {
		return;
	}
	Etqw_ExecCallVote( voteIndex, values[ voteKey ] );
}

const char* UI_ChoosablePlayZoneTitle( int id ) {
	return Etqw_ChoosablePlayZoneTitle( id );
}

bool UI_FindRankForLevel( int level, idStr& title, idStr& material ) {
	declType_t type = declManager->GetDeclTypeFromName( "rankDef" );
	if ( type == DECL_MAX_TYPES ) {
		return false;
	}
	int highestRankLevel = -1;
	const idDeclEtqwGeneric* highestRank = NULL;
	const idDeclEtqwGeneric* rank = NULL;
	for ( int i = 0; i < declManager->GetNumDecls( type ); i++ ) {
		const idDeclEtqwGeneric* testRank = RankByIndex( i );
		int testLevel = testRank->dict.GetInt( "level", "-1" );
		if ( level == testLevel ) {
			rank = testRank;
			break;
		}
		if ( testLevel > highestRankLevel ) {
			highestRankLevel = testLevel;
			highestRank = testRank;
		}
	}
	if ( rank == NULL ) {
		rank = highestRank;
	}
	if ( rank == NULL ) {
		return false;
	}
	title = rank->dict.GetString( "title" );
	material = rank->dict.GetString( "material" );
	return true;
}

void UI_SetLocalSpawnPoint( idEntity* spawnPoint ) {
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( localPlayer == NULL ) {
		return;
	}

	if ( gameLocal.isClient ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		if ( spawnPoint == NULL ) {
			msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_SPAWNPOINT );
			msg.WriteInt( -1 );
			networkSystem->ClientSendReliableMessage( msg );
			return;
		}
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_CMCLICK );
		msg.WriteInt( gameLocal.GetSpawnId( spawnPoint ) );
		msg.WriteString( "selectspawn" );
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}

	if ( Etqw_GetPlayerSpawnPoint( localPlayer->entityNumber ) == spawnPoint ) {
		return;
	}
	Etqw_SetPlayerSpawnPoint( localPlayer->entityNumber, spawnPoint );
	uiGame.localPlayerProperties.OnSpawnChanged();
}

idPlayer* UI_GetClientByName( const char* name ) {
	idStr cleanName = name;
	cleanName.RemoveColors();
	cleanName.StripTrailingWhitespace();

	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		idPlayer* player = uiGame.GetClient( i );
		if ( player == NULL ) {
			continue;
		}
		idStr playerName = Etqw_UserInfoName( i, "" );
		playerName.RemoveColors();
		playerName.StripTrailingWhitespace();
		if ( cleanName.Icmp( playerName ) == 0 ) {
			return player;
		}
	}
	return NULL;
}

void UI_MutePlayerLocal( int clientNum, bool mute ) {
}

void UI_MutePlayerQuickChatLocal( int clientNum, bool mute ) {
	Etqw_SetQuickChatMuted( clientNum, mute );
}

void UI_ChangeLocalSpectateClient( int clientNum ) {
	if ( gameLocal.isClient ) {
		return;
	}
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	idPlayer* spectatee = uiGame.GetClient( clientNum );
	if ( localPlayer == NULL || spectatee == NULL ) {
		return;
	}
	if ( localPlayer->spectating ) {
		localPlayer->spectator = clientNum;
	}
}

void UI_ChatSay( const idWStr& text, const char* command ) {
	if ( text.LengthWithoutColors() == 0 ) {
		return;
	}
	idStr message = va( "%ls", text.c_str() );
	if ( message.Length() > 0 && message[ message.Length() - 1 ] == '\n' ) {
		message.CapLength( message.Length() - 1 );
	}
	cmdSystem->BufferCommandText( CMD_EXEC_NOW, va( "%s \"%s\"", command, message.c_str() ) );
}

int UI_NumChoosablePlayZones( void ) {
	return Etqw_NumChoosablePlayZones();
}

int UI_ChoosablePlayZoneForPoint( const idVec3& origin ) {
	return Etqw_ChoosablePlayZoneIndex( origin );
}

bool UI_PlayerSelectedClass( idPlayer* player, idStr& className, int& classOption ) {
	if ( player->etqwGameTeam == NULL ) {
		return false;
	}
	const char* teamName = player->etqwGameTeam->GetLookupName();

	const idDeclEtqwGeneric* pending = Etqw_FindPlayerClass( Etqw_ClientClass( player->entityNumber ), teamName );
	if ( pending != NULL ) {
		className = pending->GetName();
		classOption = Etqw_ClientClassOption( player->entityNumber );
		return true;
	}

	const idDeclEtqwGeneric* current = Etqw_FindPlayerClass( player->spawnArgs.GetString( "etqw_class" ), teamName );
	if ( current != NULL ) {
		className = current->GetName();
		classOption = player->spawnArgs.GetInt( "etqw_class_option" );
		return true;
	}
	return false;
}

bool UI_PlayerRank( int clientNum, idStr& titleLocStr, idStr& material ) {
	const idDeclEtqwGeneric* rank = RankByIndex( Etqw_ProficiencyRank( clientNum ) );
	if ( rank == NULL ) {
		return false;
	}
	titleLocStr = rank->dict.GetString( "title" );
	material = rank->dict.GetString( "material" );
	return true;
}

int UI_NumProficiencyTypes( void ) {
	return Etqw_ProficiencyNumTypes();
}

bool UI_ClassProficiencyCategories( const char* className, idList< uiProficiencyCategory_t >& categories ) {
	categories.Clear();
	const idDeclEtqwGeneric* playerClass = FindClass( className );
	if ( playerClass == NULL ) {
		return false;
	}
	idStr text = DeclText( playerClass );
	idLexer src( text.c_str(), text.Length(), playerClass->GetName(), DECL_LEXER_FLAGS );
	if ( !src.SkipUntilString( "{" ) ) {
		return true;
	}
	ParseClassProficiencies( src, categories );
	return true;
}

bool UI_ClassProficiencies( const char* className, idList< int >& proficiencyTypes ) {
	proficiencyTypes.Clear();
	idList< uiProficiencyCategory_t > categories;
	if ( !UI_ClassProficiencyCategories( className, categories ) ) {
		return false;
	}
	for ( int i = 0; i < categories.Num(); i++ ) {
		proficiencyTypes.Append( categories[ i ].index );
	}
	return true;
}

etqwTeamInfo* UI_ClassTeam( const char* className ) {
	const idDeclEtqwGeneric* playerClass = FindClass( className );
	if ( playerClass == NULL ) {
		return NULL;
	}
	return Etqw_FindTeam( playerClass->FindBlock( "info" )->GetString( "team" ) );
}

bool UI_ProficiencyTypeInfo( int index, idStr& lookupTitle, idStr& name, int& numLevels ) {
	declType_t type = declManager->GetDeclTypeFromName( "proficiencyType" );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= Etqw_ProficiencyNumTypes() ) {
		return false;
	}
	const idDeclEtqwGeneric* decl = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, index ) );
	lookupTitle = decl->dict.GetString( "name" );
	name = decl->GetName();
	numLevels = Etqw_ProficiencyNumLevels( index );
	return true;
}

float UI_ProficiencyPercent( int clientNum, int index ) {
	int level = Etqw_ProficiencyLevel( clientNum, index );

	float currentCost = 0.0f;
	int maxLevel = Min( level + 1, Etqw_ProficiencyNumLevels( index ) );
	for ( int i = 0; i < maxLevel; i++ ) {
		currentCost += Etqw_ProficiencyLevelCost( index, i );
	}

	float baseCost = 0.0f;
	for ( int i = 0; i < level; i++ ) {
		baseCost += Etqw_ProficiencyLevelCost( index, i );
	}

	if ( currentCost > 0.0f && currentCost > baseCost ) {
		return idMath::ClampFloat( 0.0f, 1.0f, ( Etqw_ProficiencyPoints( clientNum, index ) - baseCost ) / ( currentCost - baseCost ) );
	}
	return 0.0f;
}

idWStr UI_LocationText( const idVec3& origin ) {
	return va( L"%hs", Etqw_LocationText( origin ).c_str() );
}

bool UI_IsGamePaused( void ) {
	return false;
}

bool UI_HasAtmosphere( void ) {
	return etqwAtmosphere::CurrentDecl() != NULL;
}

bool UI_DeployableAllowRotation( const idDeclEtqwGeneric* object ) {
	return object->dict.GetBool( "allow_rotation", "1" );
}

bool UI_DoClientSideStuff( void ) {
	return cvarSystem->GetCVarInteger( "net_serverDedicated" ) == 0;
}

void UI_SetupCommandMapZoom( void ) {
	sdUserInterfaceScope* scope = uiGame.globalProperties.GetSubScope( "gameHud" );
	if ( scope == NULL ) {
		gameLocal.Warning( "idPlayer::ZoomInCommandMap: Couldn't find global 'gameHud' scope in guiGlobals." );
		return;
	}

	sdProperties::sdProperty* prop = scope->GetProperty( "newMapZoomLevel", sdProperties::PT_FLOAT );
	if ( prop != NULL ) {
		*prop->value.floatValue = g_commandMapZoom.GetFloat();
	}
}

const char* UI_ClassTitle( const char* className ) {
	const idDeclEtqwGeneric* playerClass = FindClass( className );
	if ( playerClass == NULL ) {
		return "";
	}
	return playerClass->FindBlock( "info" )->GetString( "title" );
}

int UI_NextCallVoteTime( idPlayer* player ) {
	return Etqw_NextCallVoteTime( player->entityNumber );
}

bool UI_RulesNeedsReady( void ) {
	etqwGameRules* rules = Etqw_GetRules();
	return rules != NULL && rules->GetState() == etqwGameRules::GS_WARMUP && !gameLocal.serverInfo.GetBool( "si_adminStart" );
}

bool UI_RulesIsWarmup( void ) {
	etqwGameRules* rules = Etqw_GetRules();
	return rules != NULL && ( rules->GetState() == etqwGameRules::GS_WARMUP || rules->GetState() == etqwGameRules::GS_COUNTDOWN );
}

bool UI_RulesIsEndGame( void ) {
	etqwGameRules* rules = Etqw_GetRules();
	return rules != NULL && rules->GetState() == etqwGameRules::GS_GAMEREVIEW;
}

bool UI_RulesIsGameOn( void ) {
	etqwGameRules* rules = Etqw_GetRules();
	return rules != NULL && rules->GetState() == etqwGameRules::GS_GAMEON;
}

idWStr UI_RulesStatusText( void ) {
	etqwGameRules* rules = Etqw_GetRules();
	if ( rules == NULL || rules->GetState() == etqwGameRules::GS_INACTIVE ) {
		return L"";
	}
	if ( rules->GetState() == etqwGameRules::GS_WARMUP ) {
		return UI_LocalizeText( rules->GetWarmupStatus() );
	}
	if ( rules->GetState() == etqwGameRules::GS_COUNTDOWN ) {
		return UI_LocalizeText( "game/warmup" );
	}
	return UI_LocalizeText( "guis/hud/in_progress" );
}

idWStr UI_RulesTypeText( void ) {
	const char* rulesName = gameLocal.serverInfo.GetString( "si_rules" );
	if ( idStr::Icmp( rulesName, "sdGameRulesStopWatch" ) == 0 ) {
		return UI_LocalizeText( "game/gametype/stopwatch" );
	}
	if ( idStr::Icmp( rulesName, "sdGameRulesCampaign" ) == 0 ) {
		return UI_LocalizeText( "game/gametype/campaign" );
	}
	return UI_LocalizeText( "game/gametype/objective" );
}

idStr UI_RulesWinningReason( void ) {
	return "";
}

int UI_RulesNextStateTime( void ) {
	etqwGameRules* rules = Etqw_GetRules();
	if ( rules == NULL ) {
		return 0;
	}
	return rules->GetNextStateTime();
}

const char* UI_TeamTitle( etqwTeamInfo* team ) {
	if ( team == NULL ) {
		return "";
	}
	return team->GetDict().GetString( "name" );
}

const char* UI_TeamWinString( etqwTeamInfo* team ) {
	if ( team == NULL ) {
		return "";
	}
	return team->GetDict().GetString( "match_win_string" );
}

const char* UI_TeamWinMusic( etqwTeamInfo* team ) {
	if ( team == NULL ) {
		return "";
	}
	return team->GetDict().GetString( "snd_music_won" );
}

float UI_MapInfoFloat( const char* key, float defaultValue ) {
	const idDict* data = Etqw_RulesMapInfo();
	if ( data == NULL ) {
		return defaultValue;
	}
	return data->GetFloat( key, va( "%f", defaultValue ) );
}

bool UI_HasDeploymentRequest( idPlayer* player ) {
	return player != NULL && Etqw_PlayerHasDeployRequest( player );
}

bool UI_VotingAllowed( void ) {
	return !gameLocal.serverInfo.GetBool( "si_disableVoting" );
}

bool UI_GetActiveVote( idPlayer* player, idWStr& text, int& yesCount, int& noCount ) {
	etqwPlayerVote* vote = Etqw_GetActiveVote( player );
	if ( vote == NULL ) {
		return false;
	}
	text = va( L"%hs", vote->GetFinalText() );
	yesCount = vote->GetYesCount();
	noCount = vote->GetNoCount();
	return true;
}

bool UI_PlayerFireTeam( idPlayer* player, idStr& name, bool& isLeader ) {
	if ( Etqw_PlayerFireTeam( player->entityNumber ) == NULL || player->etqwGameTeam == NULL ) {
		return false;
	}
	idStr fireTeamName;
	bool isPrivate = false;
	idList< int > members;
	for ( int i = 0; Etqw_FireTeamInfo( player->etqwGameTeam->GetIndex(), i, fireTeamName, isPrivate, members ); i++ ) {
		if ( members.FindIndex( player->entityNumber ) < 0 ) {
			continue;
		}
		name = fireTeamName;
		isLeader = members[ 0 ] == player->entityNumber;
		return true;
	}
	return false;
}

int UI_NumObjectives( void ) {
	if ( Etqw_GetObjectiveManager() == NULL ) {
		return 0;
	}
	return etqwObjectiveManager::MAX_OBJECTIVES;
}

void UI_CallScriptFunction( etqwScript::idScriptObject* object, const char* name, etqwScript::sdScriptHelper& helper ) {
	if ( object == NULL ) {
		return;
	}
	object->CallNonBlockingScriptEvent( object->GetFunction( name ), helper );
}

etqwScript::idScriptObject* UI_TaskScriptObject( etqwPlayerTask* task ) {
	if ( task == NULL ) {
		return NULL;
	}
	return task->GetEtqwScriptObject();
}

bool UI_TaskIsMission( etqwPlayerTask* task ) {
	return TaskInfoIsMission( task ) && !task->IsUserCreated();
}

bool UI_TaskIsObjective( etqwPlayerTask* task ) {
	return TaskInfoIsObjective( task );
}

idWStr UI_TaskTitle( etqwPlayerTask* task ) {
	const idDict& info = TaskInfo( task );
	const char* title = info.GetString( "title" );
	const char* name = title;
	if ( TaskInfoIsObjective( task ) ) {
		name = TaskLocStr( info, "title_friend", title );
		idPlayer* player = gameLocal.GetLocalPlayer();
		if ( player != NULL && Etqw_TaskEligible( task, player ) ) {
			name = title;
		}
	}
	return ProcessTaskTitle( task, UI_LocalizeText( name ).c_str() );
}

idWStr UI_TaskCompletedTitle( etqwPlayerTask* task ) {
	const idDict& info = TaskInfo( task );
	const char* title = info.GetString( "title" );
	const char* completedTitle = TaskLocStr( info, "title_completed", title );
	const char* name = completedTitle;
	if ( TaskInfoIsObjective( task ) ) {
		idPlayer* player = gameLocal.GetLocalPlayer();
		if ( player == NULL ) {
			return L"";
		}
		if ( !Etqw_TaskEligible( task, player ) ) {
			name = TaskLocStr( info, "title_friend_completed", completedTitle );
		}
	}
	return ProcessTaskTitle( task, UI_LocalizeText( name ).c_str() );
}

etqwPlayerTask* UI_TaskForHandle( int handle ) {
	etqwTaskManager* manager = Etqw_GetTaskManager();
	if ( manager == NULL || handle < 0 || handle >= etqwTaskManager::MAX_TASKS ) {
		return NULL;
	}
	return manager->GetTask( handle );
}

int UI_TaskHandle( etqwPlayerTask* task ) {
	if ( task == NULL ) {
		return -1;
	}
	return task->GetHandle();
}

static void ShowTaskWayPoint( etqwPlayerTask* task, int index ) {
	etqwPlayerTask::wayPoint_t& info = task->GetWayPoint( index );
	if ( info.wayPoint != NULL || !info.enabled ) {
		return;
	}

	const idDict* data = task->GetDecl()->FindBlockInstance( "waypoint", index );
	const char* materialName = data->GetString( task->IsUserCreated() ? "mtr_user_waypoint" : "mtr_waypoint" );
	const char* offScreenMaterialName = data->GetString( task->IsUserCreated() ? "mtr_user_waypoint_offscreen" : "mtr_waypoint_offscreen" );

	const idMaterial* material = materialName[ 0 ] != '\0' ? declManager->FindMaterial( materialName, false ) : NULL;
	if ( material == NULL ) {
		gameLocal.Warning( "sdPlayerTask::ShowWayPoint Invalid Material '%s'", materialName );
		return;
	}

	const idMaterial* offScreenMaterial = offScreenMaterialName[ 0 ] != '\0' ? declManager->FindMaterial( offScreenMaterialName, false ) : NULL;
	if ( offScreenMaterial == NULL ) {
		gameLocal.Warning( "sdPlayerTask::ShowWayPoint Invalid Offscreen Material '%s'", offScreenMaterialName );
		return;
	}

	sdWayPoint* wayPoint = sdWayPointManager::GetInstance().AllocWayPoint();
	if ( wayPoint == NULL ) {
		return;
	}
	info.wayPoint = wayPoint;

	if ( info.fixed ) {
		wayPoint->SetOrigin( info.position );
	}
	wayPoint->SetOwner( task->GetEntity() );

	wayPoint->SetMinRange( data->GetFloat( "min_range", "320" ) );

	wayPoint->SetMaterial( material );
	wayPoint->SetOffScreenMaterial( offScreenMaterial );

	if ( task->IsUserCreated() ) {
		float range;
		if ( data->GetFloat( "range", "", range ) ) {
			wayPoint->SetRange( range );
		}
	} else {
		wayPoint->SetAlwaysActive();
	}

	if ( data->GetBool( "team_colored" ) ) {
		wayPoint->SetTeamColored();
	}

	if ( TaskInfoIsObjective( task ) || UI_TaskIsMission( task ) || !TaskInfo( task ).GetBool( "los_check", "1" ) ) {
		wayPoint->SetCheckLineOfSight( false );
	}

	wayPoint->SetBracketed( data->GetBool( "bracketed" ) );
	if ( data->GetBool( "bracket_use_rendermodel" ) ) {
		wayPoint->UseRenderModel();
	}

	idVec3 mins, maxs;
	if ( data->GetVector( "bracket_mins", NULL, mins ) && data->GetVector( "bracket_maxs", NULL, maxs ) ) {
		wayPoint->SetBounds( idBounds( mins, maxs ) );
	}
}

static void HideTaskWayPoint( etqwPlayerTask::wayPoint_t& info ) {
	if ( info.wayPoint == NULL ) {
		return;
	}
	sdWayPointManager::GetInstance().FreeWayPoint( info.wayPoint );
	info.wayPoint = NULL;
}

void UI_TaskShowWayPoint( etqwPlayerTask* task, bool show ) {
	task->SetWayPointsShown( show );
	for ( int i = 0; i < task->NumWayPoints(); i++ ) {
		if ( show ) {
			ShowTaskWayPoint( task, i );
		} else {
			HideTaskWayPoint( task->GetWayPoint( i ) );
		}
	}
}

void UI_TaskUpdateWayPoint( etqwPlayerTask* task, int index ) {
	if ( index < 0 || index >= task->NumWayPoints() ) {
		return;
	}
	etqwPlayerTask::wayPoint_t& info = task->GetWayPoint( index );
	if ( !info.enabled ) {
		HideTaskWayPoint( info );
		return;
	}
	if ( info.wayPoint == NULL ) {
		if ( task->WayPointsShown() ) {
			ShowTaskWayPoint( task, index );
		}
		return;
	}
	if ( info.fixed ) {
		info.wayPoint->SetOrigin( info.position );
	}
}

void UI_TaskSelectWayPoints( etqwPlayerTask* task, int time ) {
	for ( int i = 0; i < task->NumWayPoints(); i++ ) {
		sdWayPoint* wayPoint = task->GetWayPoint( i ).wayPoint;
		if ( wayPoint != NULL ) {
			wayPoint->SetSelected( time );
		}
	}
}

void UI_TaskFlashWayPoints( etqwPlayerTask* task, int time ) {
	for ( int i = 0; i < task->NumWayPoints(); i++ ) {
		sdWayPoint* wayPoint = task->GetWayPoint( i ).wayPoint;
		if ( wayPoint != NULL ) {
			wayPoint->SetFlashEndTime( uiGame.ToGuiTime( gameLocal.time ) + time );
		}
	}
}

void UI_UpdateTaskWayPoints( void ) {
	etqwTaskManager* manager = Etqw_GetTaskManager();
	idPlayer* localPlayer = gameLocal.GetLocalPlayer();
	if ( manager == NULL || localPlayer == NULL ) {
		return;
	}
	for ( int i = 0; i < etqwTaskManager::MAX_TASKS; i++ ) {
		etqwPlayerTask* task = manager->GetTask( i );
		if ( task == NULL ) {
			continue;
		}
		if ( TaskInfo( task ).GetBool( "show_eligible" ) || task->IsUserCreated() ) {
			UI_TaskShowWayPoint( task, Etqw_HudTaskAvailable( task, localPlayer ) || Etqw_TaskEligible( task, localPlayer ) );
		} else if ( TaskInfoIsObjective( task ) ) {
			etqwTeamInfo* team = localPlayer->etqwGameTeam;
			UI_TaskShowWayPoint( task, team != NULL && idStr::Icmp( TaskInfo( task ).GetString( "team" ), team->GetLookupName() ) == 0 );
		}
		for ( int j = 0; j < task->NumWayPoints(); j++ ) {
			sdWayPoint* wayPoint = task->GetWayPoint( j ).wayPoint;
			if ( wayPoint != NULL ) {
				wayPoint->SetText( UI_TaskTitle( task ).c_str() );
			}
		}
	}
}

etqwPlayerTask* UI_TeamObjectiveTask( etqwTeamInfo* team ) {
	etqwTaskManager* manager = Etqw_GetTaskManager();
	if ( manager == NULL || team == NULL ) {
		return NULL;
	}
	for ( int i = 0; i < etqwTaskManager::MAX_TASKS; i++ ) {
		etqwPlayerTask* task = manager->GetTask( i );
		if ( task == NULL || !TaskInfoIsObjective( task ) ) {
			continue;
		}
		if ( idStr::Icmp( TaskInfo( task ).GetString( "team" ), team->GetLookupName() ) != 0 ) {
			continue;
		}
		return task;
	}
	return NULL;
}
