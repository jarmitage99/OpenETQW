#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwProficiency.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwTasks.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"

using etqwScript::sdProgram;
using etqwScript::EventArgInt;
using etqwScript::EventArgFloat;
using etqwScript::EventArgBool;
using etqwScript::EventArgString;

void Etqw_ProficiencyGiveClass( idPlayer* player, float count, const char* reason );

idCVar si_noProficiency( "si_noProficiency", "0", CVAR_GAME | CVAR_SERVERINFO | CVAR_ARCHIVE | CVAR_BOOL, "enable/disable XP" );

static const int MAX_PROFICIENCY_TYPES = 16;

struct etqwProficiencyType_t {
	idStr					name;
	idList< int >			levelCosts;
};

struct etqwProficiencyTable_t {
	float					points[ MAX_PROFICIENCY_TYPES ];
	float					basePoints[ MAX_PROFICIENCY_TYPES ];
	int						levels[ MAX_PROFICIENCY_TYPES ];
	int						spawnLevels[ MAX_PROFICIENCY_TYPES ];
	int						rank;
};

static idList< etqwProficiencyType_t >	types;
static bool								typesLoaded;
static etqwProficiencyTable_t			tables[ MAX_CLIENTS ];

static idStr DeclText( const idDecl* decl ) {
	idStr text;
	text.Fill( ' ', decl->GetTextLength() + 1 );
	decl->GetText( &text[ 0 ] );
	return text.c_str();
}

static void LoadTypes( void ) {
	if ( typesLoaded ) {
		return;
	}
	typesLoaded = true;
	declType_t type = declManager->GetDeclTypeFromName( "proficiencyType" );
	if ( type == DECL_MAX_TYPES ) {
		return;
	}
	for ( int i = 0; i < declManager->GetNumDecls( type ) && i < MAX_PROFICIENCY_TYPES; i++ ) {
		const idDecl* decl = declManager->DeclByIndex( type, i );
		etqwProficiencyType_t& entry = types.Alloc();
		entry.name = decl->GetName();
		idStr text = DeclText( decl );
		idLexer src( text.c_str(), text.Length(), decl->GetName(), DECL_LEXER_FLAGS );
		idToken token;
		src.SkipUntilString( "{" );
		while ( src.ReadToken( &token ) && token != "}" ) {
			if ( !token.Icmp( "level" ) ) {
				entry.levelCosts.Append( src.ParseInt() );
			}
		}
	}
}

int Etqw_ProficiencyTypeIndex( const char* name ) {
	LoadTypes();
	for ( int i = 0; i < types.Num(); i++ ) {
		if ( !types[ i ].name.Icmp( name ) ) {
			return i;
		}
	}
	return -1;
}

int Etqw_ProficiencyNumTypes( void ) {
	LoadTypes();
	return types.Num();
}

int Etqw_ProficiencyNumLevels( int typeIndex ) {
	LoadTypes();
	return typeIndex >= 0 && typeIndex < types.Num() ? types[ typeIndex ].levelCosts.Num() : 0;
}

int Etqw_ProficiencyLevelCost( int typeIndex, int level ) {
	if ( level < 0 || level >= Etqw_ProficiencyNumLevels( typeIndex ) ) {
		return 0;
	}
	return types[ typeIndex ].levelCosts[ level ];
}

static bool ValidIndex( int clientNum, int typeIndex ) {
	LoadTypes();
	return clientNum >= 0 && clientNum < MAX_CLIENTS && typeIndex >= 0 && typeIndex < types.Num();
}

float Etqw_ProficiencyPoints( int clientNum, int typeIndex ) {
	return ValidIndex( clientNum, typeIndex ) ? tables[ clientNum ].points[ typeIndex ] : 0.0f;
}

float Etqw_ProficiencyBasePoints( int clientNum, int typeIndex ) {
	return ValidIndex( clientNum, typeIndex ) ? tables[ clientNum ].basePoints[ typeIndex ] : 0.0f;
}

int Etqw_ProficiencyLevel( int clientNum, int typeIndex ) {
	return ValidIndex( clientNum, typeIndex ) ? tables[ clientNum ].levels[ typeIndex ] : 0;
}

int Etqw_ProficiencySpawnLevel( int clientNum, int typeIndex ) {
	return ValidIndex( clientNum, typeIndex ) ? tables[ clientNum ].spawnLevels[ typeIndex ] : 0;
}

float Etqw_ProficiencyXP( int clientNum ) {
	LoadTypes();
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return 0.0f;
	}
	float xp = 0.0f;
	for ( int i = 0; i < types.Num(); i++ ) {
		xp += tables[ clientNum ].points[ i ];
	}
	return xp;
}

static const idDeclEtqwGeneric* RankDecl( int index ) {
	declType_t type = declManager->GetDeclTypeFromName( "rankDef" );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		return NULL;
	}
	return static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, index ) );
}

int Etqw_ProficiencyRank( int clientNum ) {
	return clientNum >= 0 && clientNum < MAX_CLIENTS ? tables[ clientNum ].rank : -1;
}

const char* Etqw_ProficiencyRankTitle( int clientNum, bool shortTitle ) {
	const idDeclEtqwGeneric* rank = RankDecl( Etqw_ProficiencyRank( clientNum ) );
	return rank != NULL ? rank->dict.GetString( shortTitle ? "shortTitle" : "title" ) : "";
}

static void CallPlayer( idPlayer* player, const char* name, etqwScript::sdScriptHelper& helper ) {
	etqwScript::idScriptObject* object = player->GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction* func = object != NULL ? object->GetFunction( name ) : NULL;
	if ( func != NULL ) {
		object->CallNonBlockingScriptEvent( func, helper );
	}
}

static void UpdateRank( int clientNum ) {
	etqwProficiencyTable_t& table = tables[ clientNum ];
	float xp = Etqw_ProficiencyXP( clientNum );
	declType_t type = declManager->GetDeclTypeFromName( "rankDef" );
	int best = -1;
	float bestCost = -1.0f;
	for ( int i = 0; type != DECL_MAX_TYPES && i < declManager->GetNumDecls( type ); i++ ) {
		float cost = RankDecl( i )->dict.GetFloat( "cost" );
		if ( xp >= cost && cost >= bestCost ) {
			best = i;
			bestCost = cost;
		}
	}
	if ( best != table.rank ) {
		table.rank = best;
		idEntity* ent = gameLocal.entities[ clientNum ];
		if ( ent != NULL && ent->IsType( idPlayer::Type ) ) {
			etqwScript::sdScriptHelper helper;
			helper.Push( static_cast< float >( best ) );
			CallPlayer( static_cast< idPlayer* >( ent ), "OnRankChanged", helper );
		}
	}
}

static void LevelReward( idPlayer* player, int typeIndex, int level ) {
	const idDeclEtqwGeneric* playerClass = Etqw_FindGenericDecl( "playerClass", player->spawnArgs.GetString( "etqw_class" ) );
	if ( playerClass == NULL ) {
		return;
	}
	idStr text = DeclText( playerClass );
	idLexer src( text.c_str(), text.Length(), playerClass->GetName(), DECL_LEXER_FLAGS );
	idToken token, name;
	while ( src.ReadToken( &token ) ) {
		if ( token.Icmp( "proficiency" ) || !src.ReadToken( &name ) || name.Icmp( types[ typeIndex ].name ) || !src.CheckTokenString( "{" ) ) {
			continue;
		}
		int depth = 1;
		while ( depth > 0 && src.ReadToken( &token ) ) {
			if ( token == "{" ) {
				depth++;
			} else if ( token == "}" ) {
				depth--;
			} else if ( depth == 1 && !token.Icmp( "level" ) ) {
				int number = src.ParseInt();
				if ( number != level || !src.CheckTokenString( "{" ) ) {
					continue;
				}
				depth++;
				idStr upgradeText;
				idStr upgradeIcon;
				idStr upgradeSound;
				while ( src.ReadToken( &token ) && token != "}" ) {
					idToken value;
					src.ReadToken( &value );
					if ( !token.Icmp( "text" ) ) {
						Etqw_HudAddMessage( player, Etqw_Localize( value ), false );
						upgradeText = value;
					} else if ( !token.Icmp( "icon" ) ) {
						upgradeIcon = value;
					} else if ( !token.Icmp( "sound" ) ) {
						upgradeSound = value;
					}
				}
				UI_HookProficiencyLevelGain( player, typeIndex, upgradeText, upgradeIcon, upgradeSound );
				depth--;
			}
		}
		return;
	}
}

static void UpdateLevel( idPlayer* player, int typeIndex ) {
	etqwProficiencyTable_t& table = tables[ player->entityNumber ];
	int oldLevel = table.levels[ typeIndex ];
	int level = 0;
	float cost = 0.0f;
	const idList< int >& costs = types[ typeIndex ].levelCosts;
	for ( int i = 0; i < costs.Num() && !si_noProficiency.GetBool(); i++ ) {
		cost += costs[ i ];
		if ( table.points[ typeIndex ] < cost ) {
			break;
		}
		level = i + 1;
	}
	table.levels[ typeIndex ] = level;
	for ( int i = oldLevel + 1; i <= level; i++ ) {
		LevelReward( player, typeIndex, i );
	}
}

void Etqw_ProficiencyGive( idPlayer* player, int typeIndex, float count, const char* reason ) {
	etqwGameRules* rules = Etqw_GetRules();
	if ( player == NULL || !ValidIndex( player->entityNumber, typeIndex ) || rules == NULL || rules->GetState() != etqwGameRules::GS_GAMEON ) {
		return;
	}
	tables[ player->entityNumber ].points[ typeIndex ] += count;
	UpdateLevel( player, typeIndex );
	UpdateRank( player->entityNumber );
	idEntity* proxy = player->GetBindMaster();
	int sharerNum = proxy != NULL ? proxy->spawnArgs.GetInt( "etqw_xp_share_client", "-1" ) : -1;
	idEntity* sharer = sharerNum >= 0 && sharerNum < MAX_CLIENTS ? gameLocal.entities[ sharerNum ] : NULL;
	if ( sharer != NULL && sharer != player && sharer->IsType( idPlayer::Type ) ) {
		Etqw_ProficiencyGiveClass( static_cast< idPlayer* >( sharer ), count * proxy->spawnArgs.GetFloat( "etqw_xp_share_scale" ), reason );
	}
}

void Etqw_ProficiencyWriteSnapshot( const idPlayer* player, idBitMsgDelta& msg ) {
	LoadTypes();
	for ( int i = 0; i < types.Num(); i++ ) {
		msg.WriteFloat( tables[ player->entityNumber ].points[ i ] );
	}
}

void Etqw_ProficiencyReadSnapshot( idPlayer* player, const idBitMsgDelta& msg ) {
	LoadTypes();
	float* points = tables[ player->entityNumber ].points;
	for ( int i = 0; i < types.Num(); i++ ) {
		float value = msg.ReadFloat();
		if ( value != points[ i ] ) {
			points[ i ] = value;
			UpdateLevel( player, i );
			UpdateRank( player->entityNumber );
		}
	}
}

static int ClassProficiency( idPlayer* player ) {
	const idDeclEtqwGeneric* playerClass = Etqw_FindGenericDecl( "playerClass", player->spawnArgs.GetString( "etqw_class" ) );
	if ( playerClass == NULL ) {
		return -1;
	}
	idStr text = DeclText( playerClass );
	idLexer src( text.c_str(), text.Length(), playerClass->GetName(), DECL_LEXER_FLAGS );
	idToken token, name;
	while ( src.ReadToken( &token ) ) {
		if ( !token.Icmp( "proficiency" ) && src.ReadToken( &name ) ) {
			return Etqw_ProficiencyTypeIndex( name );
		}
	}
	return -1;
}

void Etqw_ProficiencyGiveClass( idPlayer* player, float count, const char* reason ) {
	if ( player != NULL ) {
		Etqw_ProficiencyGive( player, ClassProficiency( player ), count, reason );
	}
}

void Etqw_ProficiencySetSpawnLevels( idPlayer* player ) {
	LoadTypes();
	etqwProficiencyTable_t& table = tables[ player->entityNumber ];
	for ( int i = 0; i < types.Num(); i++ ) {
		table.spawnLevels[ i ] = table.levels[ i ];
	}
}

void Etqw_ProficiencyClear( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	memset( &tables[ clientNum ], 0, sizeof( tables[ clientNum ] ) );
	tables[ clientNum ].rank = -1;
	UpdateRank( clientNum );
}

void Etqw_ProficiencyMapShutdown( void ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( Etqw_RulesKeepProficiency() ) {
			Etqw_ProficiencyStoreBasePoints( i );
		} else {
			Etqw_ProficiencyClear( i );
		}
	}
}

void Etqw_ProficiencyStoreBasePoints( int clientNum ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	for ( int i = 0; i < MAX_PROFICIENCY_TYPES; i++ ) {
		tables[ clientNum ].basePoints[ i ] = tables[ clientNum ].points[ i ];
	}
}

void Etqw_ProficiencyResetToBasePoints( void ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		for ( int j = 0; j < MAX_PROFICIENCY_TYPES; j++ ) {
			tables[ i ].points[ j ] = tables[ i ].basePoints[ j ];
		}
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		for ( int j = 0; j < types.Num(); j++ ) {
			UpdateLevel( static_cast< idPlayer* >( ent ), j );
		}
		UpdateRank( i );
	}
}

ETQW_OBJECT_EVENT( idPlayer, giveProficiency ) {
	declType_t type = declManager->GetDeclTypeFromName( "proficiencyItem" );
	int index = EventArgInt( args, 0 );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		return;
	}
	const idDeclEtqwGeneric* item = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, index ) );
	Etqw_ProficiencyGive( self, Etqw_ProficiencyTypeIndex( item->dict.GetString( "type" ) ), item->dict.GetFloat( "count" ) * EventArgFloat( args, 1 ), EventArgString( args, 3 ) );
}

ETQW_OBJECT_EVENT( idPlayer, giveClassProficiency ) {
	Etqw_ProficiencyGiveClass( self, EventArgFloat( args, 0 ), EventArgString( args, 1 ) );
}

ETQW_OBJECT_EVENT( idPlayer, getProficiency ) {
	sdProgram::ReturnInteger( Etqw_ProficiencyLevel( self->entityNumber, EventArgInt( args, 0 ) ) );
}

ETQW_OBJECT_EVENT( idPlayer, getXP ) {
	int index = EventArgInt( args, 0 );
	if ( index == -1 ) {
		sdProgram::ReturnFloat( Etqw_ProficiencyXP( self->entityNumber ) );
		return;
	}
	if ( !ValidIndex( self->entityNumber, index ) ) {
		sdProgram::ReturnFloat( 0.0f );
		return;
	}
	const etqwProficiencyTable_t& table = tables[ self->entityNumber ];
	sdProgram::ReturnFloat( EventArgBool( args, 1 ) ? table.points[ index ] - table.basePoints[ index ] : table.points[ index ] );
}

int Etqw_LocStrHandle( const char* name );

ETQW_OBJECT_EVENT( idPlayer, getRankName ) {
	sdProgram::ReturnHandle( Etqw_LocStrHandle( Etqw_ProficiencyRankTitle( self->entityNumber, false ) ) );
}

ETQW_OBJECT_EVENT( idPlayer, getShortRankName ) {
	sdProgram::ReturnHandle( Etqw_LocStrHandle( Etqw_ProficiencyRankTitle( self->entityNumber, true ) ) );
}

ETQW_OBJECT_EVENT( idEntity, setXPShareInfo ) {
	idEntity* sharer = etqwScript::EventArgEntity( args, 0 );
	self->spawnArgs.SetInt( "etqw_xp_share_client", sharer != NULL && sharer->IsType( idPlayer::Type ) ? sharer->entityNumber : -1 );
	self->spawnArgs.SetFloat( "etqw_xp_share_scale", EventArgFloat( args, 1 ) );
}

ETQW_OBJECT_EVENT( etqwPlayerTask, giveObjectiveProficiency ) {
	if ( !self->IsObjective() ) {
		return;
	}
	const char* team = self->GetDict().GetString( "team" );
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || !ent->IsType( idPlayer::Type ) || idStr::Icmp( ent->spawnArgs.GetString( "etqw_team" ), team ) ) {
			continue;
		}
		Etqw_ProficiencyGiveClass( static_cast< idPlayer* >( ent ), EventArgFloat( args, 0 ), EventArgString( args, 1 ) );
	}
}
