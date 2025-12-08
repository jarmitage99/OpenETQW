#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/CmdSystem.h"
#include "Game_local.h"

#include "Player.h"
#include "etqw/EtqwClasses.h"
#include "etqw/EtqwRequirements.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwBots.h"

idCVar g_etqwClass( "g_etqwClass", "", CVAR_GAME | CVAR_ARCHIVE | CVAR_USERINFO, "player class of the local player (soldier, medic, engineer, fieldops, covertops, aggressor, technician, constructor, oppressor, infiltrator), used from the next spawn; empty or a class of the other team gives the team's default class" );
idCVar g_etqwClassOption( "g_etqwClassOption", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER | CVAR_USERINFO, "weapon option of the player class (the entries of its first option list), used from the next spawn" );

struct etqwPackageNode_t {
	idStrList							requirements;
	idStrList							items;
	idDict								ammo;
	int									health;
	idList< etqwPackageNode_t* >		nodes;

										etqwPackageNode_t( void ) { health = 0; }
										~etqwPackageNode_t( void ) { nodes.DeleteContents( true ); }
};

static idStr DeclText( const idDecl* decl ) {
	idStr text;
	text.Fill( ' ', decl->GetTextLength() + 1 );
	decl->GetText( &text[ 0 ] );
	return text.c_str();
}

static bool ParsePackageNode( idLexer& src, etqwPackageNode_t& node ) {
	idToken token, value, amount;
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		if ( token == "{" ) {
			etqwPackageNode_t* child = new etqwPackageNode_t;
			node.nodes.Append( child );
			if ( !ParsePackageNode( src, *child ) ) {
				return false;
			}
		} else if ( token.Icmp( "item" ) == 0 ) {
			if ( !src.ReadToken( &value ) ) {
				return false;
			}
			node.items.Append( value );
		} else if ( token.Icmp( "require" ) == 0 ) {
			if ( !src.ReadToken( &value ) ) {
				return false;
			}
			node.requirements.Append( value );
		} else if ( token.Icmp( "consumable" ) == 0 ) {
			if ( !src.ReadToken( &value ) ) {
				return false;
			}
			if ( value.Icmp( "ammo" ) == 0 ) {
				if ( !src.ReadToken( &value ) || !src.ReadToken( &amount ) ) {
					return false;
				}
				node.ammo.SetInt( value, node.ammo.GetInt( value ) + amount.GetIntValue() );
			} else if ( !src.ReadToken( &amount ) ) {
				return false;
			} else if ( value.Icmp( "health" ) == 0 ) {
				node.health += amount.GetIntValue();
			}
		}
	}
	return false;
}

static void AddPackageNode( const etqwPackageNode_t& node, idStrList& items, idDict& ammo, idPlayer* player, int* health = NULL ) {
	for ( int i = 0; i < node.requirements.Num(); i++ ) {
		if ( !Etqw_CheckRequirements( node.requirements[ i ], player, NULL ) ) {
			return;
		}
	}
	if ( health != NULL ) {
		*health += node.health;
	}
	for ( int i = 0; i < node.items.Num(); i++ ) {
		items.Append( node.items[ i ] );
	}
	for ( int i = 0; i < node.ammo.GetNumKeyVals(); i++ ) {
		const idKeyValue* kv = node.ammo.GetKeyVal( i );
		ammo.SetInt( kv->GetKey(), ammo.GetInt( kv->GetKey() ) + atoi( kv->GetValue() ) );
	}
	for ( int i = 0; i < node.nodes.Num(); i++ ) {
		AddPackageNode( *node.nodes[ i ], items, ammo, player, health );
	}
}

static bool AddPackage( const char* name, idStrList& items, idDict& ammo, idPlayer* player, int* health = NULL ) {
	const idDeclEtqwGeneric* package = Etqw_FindGenericDecl( "itemPackageDef", name );
	if ( package == NULL ) {
		gameLocal.Warning( "unknown ETQW item package '%s'", name );
		return false;
	}
	idStr text = DeclText( package );
	idLexer src( text, text.Length(), package->GetName(), DECL_LEXER_FLAGS );
	if ( !src.SkipUntilString( "{" ) ) {
		return false;
	}
	etqwPackageNode_t root;
	if ( !ParsePackageNode( src, root ) ) {
		gameLocal.Warning( "bad ETQW item package '%s'", name );
		return false;
	}
	AddPackageNode( root, items, ammo, player, health );
	return true;
}

bool Etqw_GetPackageConsumables( const char* name, idPlayer* player, idDict& ammo, int& health ) {
	idStrList items;
	ammo.Clear();
	health = 0;
	return AddPackage( name, items, ammo, player, &health );
}

bool Etqw_GetPackageItems( const char* name, idPlayer* player, idStrList& items ) {
	idDict ammo;
	items.Clear();
	return AddPackage( name, items, ammo, player );
}

static void ParseClassOptions( const idDeclEtqwGeneric* playerClass, idList< idStrList >& options ) {
	idStr text = DeclText( playerClass );
	idLexer src( text, text.Length(), playerClass->GetName(), DECL_LEXER_FLAGS );
	idToken token;
	if ( !src.SkipUntilString( "{" ) ) {
		return;
	}
	int depth = 1;
	while ( depth > 0 && src.ReadToken( &token ) ) {
		if ( token == "{" ) {
			depth++;
		} else if ( token == "}" ) {
			depth--;
		} else if ( depth == 1 && token.Icmp( "option" ) == 0 ) {
			if ( !src.ExpectTokenString( "{" ) ) {
				return;
			}
			idStrList& list = options.Alloc();
			while ( src.ReadToken( &token ) && token != "}" ) {
				list.Append( token );
			}
		}
	}
}

static void ParseClassList( const idDeclEtqwGeneric* playerClass, const char* blockName, idStrList& list ) {
	idStr text = DeclText( playerClass );
	idLexer src( text, text.Length(), playerClass->GetName(), DECL_LEXER_FLAGS );
	idToken token;
	if ( !src.SkipUntilString( "{" ) ) {
		return;
	}
	int depth = 1;
	while ( depth > 0 && src.ReadToken( &token ) ) {
		if ( token == "{" ) {
			depth++;
		} else if ( token == "}" ) {
			depth--;
		} else if ( depth == 1 && token.Icmp( blockName ) == 0 ) {
			if ( !src.ExpectTokenString( "{" ) ) {
				return;
			}
			while ( src.ReadToken( &token ) && token != "}" ) {
				list.Append( token );
			}
		}
	}
}

void Etqw_GetClassOptions( const idDeclEtqwGeneric* playerClass, idList< idStrList >& options ) {
	options.Clear();
	ParseClassOptions( playerClass, options );
}

bool Etqw_ClassHasAbility( const idDeclEtqwGeneric* playerClass, const char* ability ) {
	if ( playerClass == NULL ) {
		return false;
	}
	idStrList abilities;
	ParseClassList( playerClass, "abilities", abilities );
	for ( int i = 0; i < abilities.Num(); i++ ) {
		if ( abilities[ i ].Icmp( ability ) == 0 ) {
			return true;
		}
	}
	return false;
}

static const char* ClassTeam( const idDeclEtqwGeneric* playerClass ) {
	const idDict* info = playerClass->FindBlock( "info" );
	return info != NULL ? info->GetString( "team" ) : "";
}

const char* Etqw_ClientClass( int clientNum ) {
	if ( Etqw_IsBot( clientNum ) ) {
		return Etqw_BotClass( clientNum );
	}
	if ( clientNum == gameLocal.localClientNum || clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return g_etqwClass.GetString();
	}
	return gameLocal.userInfo[ clientNum ].GetString( "g_etqwClass" );
}

int Etqw_ClientClassOption( int clientNum ) {
	if ( Etqw_IsBot( clientNum ) ) {
		return Etqw_BotClassOption( clientNum );
	}
	if ( clientNum == gameLocal.localClientNum || clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return g_etqwClassOption.GetInteger();
	}
	return gameLocal.userInfo[ clientNum ].GetInt( "g_etqwClassOption" );
}

const idDeclEtqwGeneric* Etqw_FindPlayerClass( const char* name, const char* team ) {
	if ( name == NULL || name[ 0 ] == '\0' ) {
		return NULL;
	}
	const idDeclEtqwGeneric* playerClass = Etqw_FindGenericDecl( "playerClass", name );
	if ( playerClass == NULL || playerClass->FindBlock( "info" ) == NULL || idStr::Icmp( ClassTeam( playerClass ), team ) != 0 ) {
		return NULL;
	}
	return playerClass;
}

const idDeclEtqwGeneric* Etqw_SelectPlayerClass( const idDict& playerArgs, const char* className ) {
	const char* team = playerArgs.GetString( "etqw_team" );
	const idDeclEtqwGeneric* playerClass = Etqw_FindPlayerClass( className, team );
	if ( playerClass == NULL ) {
		playerClass = Etqw_FindPlayerClass( playerArgs.GetString( "etqw_default_class" ), team );
	}
	return playerClass;
}

void Etqw_SetPlayerClassArgs( idDict& playerArgs, const char* className, int option ) {
	const idDeclEtqwGeneric* playerClass = Etqw_SelectPlayerClass( playerArgs, className );
	if ( playerClass == NULL ) {
		return;
	}
	playerArgs.Set( "etqw_class", playerClass->GetName() );
	playerArgs.SetInt( "etqw_class_option", option );
	const idDict* info = playerClass->FindBlock( "info" );
	const char* model = info->GetString( "model" );
	if ( model[ 0 ] != '\0' ) {
		playerArgs.Set( "model", model );
	}
	for ( int i = 0; i < info->GetNumKeyVals(); i++ ) {
		const idKeyValue* kv = info->GetKeyVal( i );
		if ( !kv->GetKey().Cmpn( "snd_", 4 ) || !kv->GetKey().Cmpn( "fx_footstep", 11 ) ) {
			playerArgs.Set( kv->GetKey(), kv->GetValue() );
		}
	}
}

bool Etqw_GetDisguiseLoadout( const idDeclEtqwGeneric* playerClass, idStrList& items, idPlayer* player ) {
	items.Clear();
	idDict ammo;
	return AddPackage( playerClass->FindBlock( "info" )->GetString( "items_disguised" ), items, ammo, player );
}

bool Etqw_GetClassLoadout( const idDeclEtqwGeneric* playerClass, int option, idStrList& items, idDict& ammo, idPlayer* player ) {
	items.Clear();
	ammo.Clear();
	if ( !AddPackage( playerClass->FindBlock( "info" )->GetString( "items" ), items, ammo, player ) ) {
		return false;
	}
	idList< idStrList > options;
	ParseClassOptions( playerClass, options );
	for ( int i = 0; i < options.Num(); i++ ) {
		if ( options[ i ].Num() == 0 ) {
			continue;
		}
		int index = i == 0 ? option : 0;
		if ( i > 0 && player != NULL && idStr::Icmp( player->spawnArgs.GetString( "etqw_class_options_for" ), playerClass->GetName() ) == 0 ) {
			index = player->spawnArgs.GetInt( va( "etqw_class_option_%d", i ) );
		}
		if ( index < 0 || index >= options[ i ].Num() ) {
			index = 0;
		}
		AddPackage( options[ i ][ index ], items, ammo, player );
	}
	return true;
}

void Etqw_GetTeamClasses( const char* team, idList< const idDeclEtqwGeneric* >& classes ) {
	classes.Clear();
	declType_t type = declManager->GetDeclTypeFromName( "playerClass" );
	if ( type == DECL_MAX_TYPES ) {
		return;
	}
	for ( int i = 0; i < declManager->GetNumDecls( type ); i++ ) {
		const idDeclEtqwGeneric* playerClass = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, i ) );
		if ( playerClass->FindBlock( "info" ) == NULL || idStr::Icmp( ClassTeam( playerClass ), team ) != 0 ) {
			continue;
		}
		classes.Append( playerClass );
	}
}

void Etqw_ListClasses_f( const idCmdArgs& args ) {
	declType_t type = declManager->GetDeclTypeFromName( "playerClass" );
	if ( type == DECL_MAX_TYPES ) {
		return;
	}
	for ( int i = 0; i < declManager->GetNumDecls( type ); i++ ) {
		const idDeclEtqwGeneric* playerClass = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, i ) );
		if ( playerClass->FindBlock( "info" ) == NULL ) {
			continue;
		}
		idList< idStrList > options;
		ParseClassOptions( playerClass, options );
		idStr optionText;
		if ( options.Num() > 0 ) {
			for ( int j = 0; j < options[ 0 ].Num(); j++ ) {
				optionText += va( " %d:%s", j, options[ 0 ][ j ].c_str() );
			}
		}
		gameLocal.Printf( "%s (%s) options%s\n", playerClass->GetName(), ClassTeam( playerClass ), optionText.c_str() );
	}
}
