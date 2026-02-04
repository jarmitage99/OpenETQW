#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/DeclEntityDef.h"
#include "framework/DeclSkin.h"

#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwInventory.h"
#include "etqw/ui/UiMain.h"
#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwTeams.h"
#include "etqw/script/Script_Interface.h"
#include "etqw/EtqwAtmosphere.h"
#include "etqw/EtqwEntities.h"
#include "etqw/EtqwDecals.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwClasses.h"

static bool ParseDictBlock( idLexer &src, idDict &dict ) {
	idToken key, value;
	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	while ( src.ReadToken( &key ) ) {
		if ( key == "}" ) {
			return true;
		}
		if ( !src.ReadToken( &value ) ) {
			return false;
		}
		if ( value == "{" ) {
			src.UnreadToken( &value );
			src.SkipBracedSection();
			continue;
		}
		dict.Set( key, value );
	}
	return false;
}

void idDeclEtqwInvItem::FreeData( void ) {
	itemType.Clear();
	slot.Clear();
	displayName.Clear();
	model.Clear();
	joint.Clear();
	data.Clear();
	clip.Clear();
}

bool idDeclEtqwInvItem::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token, value;
	bool haveClip = false;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "data" ) ) {
			ParseDictBlock( src, data );
			continue;
		}
		if ( !token.Icmp( "clip" ) ) {
			idDict dict;
			ParseDictBlock( src, dict );
			if ( !haveClip ) {
				clip = dict;
				haveClip = true;
			} else if ( !clip.FindKey( "alt_projectile" ) ) {
				clip.Set( "alt_projectile", dict.GetString( "projectile" ) );
			}
			continue;
		}
		if ( !src.ReadToken( &value ) ) {
			break;
		}
		if ( value == "{" ) {
			src.UnreadToken( &value );
			src.SkipBracedSection();
			continue;
		}
		if ( !token.Icmp( "type" ) ) {
			itemType = value;
		} else if ( !token.Icmp( "slot" ) ) {
			slot = value;
		} else if ( !token.Icmp( "name" ) ) {
			displayName = value;
		} else if ( !token.Icmp( "model" ) ) {
			model = value;
		} else if ( !token.Icmp( "joint" ) ) {
			joint = value;
		}
	}
	return true;
}

bool idDeclEtqwStringMap::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken key, value;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );
	while ( src.ReadToken( &key ) && key != "}" ) {
		if ( !src.ReadToken( &value ) ) {
			break;
		}
		dict.Set( key, value );
	}
	return true;
}

void Etqw_RegisterDeclTypes( void ) {
	Etqw_RegisterGenericDecls();
	declManager->RegisterDeclType( "invItemDef", DECL_ETQW_INVITEM, idDeclAllocator<idDeclEtqwInvItem> );
	declManager->RegisterDeclType( "stringMap", DECL_ETQW_STRINGMAP, idDeclAllocator<idDeclEtqwStringMap> );
	declManager->RegisterDeclFolder( "mapinfo", ".md", DECL_ETQW_STRINGMAP );
	Etqw_RegisterAtmosphereDecls();
	Etqw_RegisterImposterDecls();
	Etqw_RegisterDecalDecls();
	Etqw_RegisterVehicleDecls();
	Etqw_UIRegisterDecls();
}

bool Etqw_GetInvItemData( const char *itemName, idDict &data, idDict &clip ) {
	const idDeclEtqwInvItem *item = static_cast<const idDeclEtqwInvItem *>( declManager->FindType( DECL_ETQW_INVITEM, itemName, false ) );
	if ( !item ) {
		return false;
	}
	data.Clear();
	clip.Clear();

	idList<const idDeclEtqwInvItem *> chain;
	while ( item && chain.Num() < 16 ) {
		chain.Append( item );
		const char *parent = item->data.GetString( "inherit" );
		item = parent[0] ? static_cast<const idDeclEtqwInvItem *>( declManager->FindType( DECL_ETQW_INVITEM, parent, false ) ) : NULL;
	}
	for ( int i = chain.Num() - 1; i >= 0; i-- ) {
		data.Copy( chain[i]->data );
		if ( chain[i]->clip.GetNumKeyVals() ) {
			clip = chain[i]->clip;
		}
	}
	data.Delete( "inherit" );
	data.Set( "etqw_item_type", chain[0]->itemType );
	data.Set( "etqw_item_slot", chain[0]->slot );
	data.Set( "etqw_item_name", chain[0]->displayName );
	return true;
}

const char *Etqw_WeaponDefForInvItem( const char *itemName ) {
	static idStrList created;
	idStr defName = va( "etqwweapon/%s", itemName );

	if ( created.FindIndex( defName ) >= 0 ) {
		return created[ created.FindIndex( defName ) ].c_str();
	}

	idDict data, clip;
	if ( !Etqw_GetInvItemData( itemName, data, clip ) ) {
		gameLocal.Warning( "unknown ETQW inventory item '%s'", itemName );
		return NULL;
	}

	data.Set( "spawnclass", "idWeapon" );
	data.Set( "etqw_native", "1" );
	data.Set( "etqw_item", itemName );
	data.Set( "inv_name", data.GetString( "etqw_item_name" ) );
	if ( !data.GetBool( "clip_based", "1" ) || clip.GetInt( "max_ammo", "0" ) < 0 ) {
		data.Set( "clipSize", "0" );
	} else {
		data.Set( "clipSize", clip.GetString( "max_ammo", "0" ) );
	}
	data.Set( "ammoRequired", clip.GetString( "ammo_per_shot", "0" ) );
	data.Set( "lowAmmo", data.GetString( "low_ammo", "0" ) );
	data.Set( "etqw_ammo_type", clip.GetString( "type", "" ) );
	if ( clip.GetString( "projectile" )[0] ) {
		data.Set( "def_projectile", clip.GetString( "projectile" ) );
	}
	if ( clip.GetString( "alt_projectile" )[0] ) {
		data.Set( "def_alt_projectile", clip.GetString( "alt_projectile" ) );
	}
	if ( !data.GetString( "weapon_scriptobject" )[0] ) {
		data.Set( "weapon_scriptobject", "etqw_native" );
	}

	idStr text = "{\n";
	for ( int i = 0; i < data.GetNumKeyVals(); i++ ) {
		const idKeyValue *kv = data.GetKeyVal( i );
		idStr value = kv->GetValue();
		value.Replace( "\"", "'" );
		text += va( "\t\"%s\"\t\"%s\"\n", kv->GetKey().c_str(), value.c_str() );
	}
	text += "}\n";

	idDecl *decl = declManager->CreateNewDecl( DECL_ENTITYDEF, defName, "def/etqwport_generated.def" );
	idStr fullText = "entityDef " + defName + " " + text;
	decl->SetText( fullText );
	decl->Invalidate();

	created.Append( defName );
	return created[ created.Num() - 1 ].c_str();
}

bool Etqw_ScriptWeaponsForTools( void ) {
	idCVar *cvar = cvarSystem->Find( "g_etqwScriptWeapons" );
	return etqwScript::gameProgram != NULL && cvar != NULL && cvar->GetInteger() > 0;
}

void Etqw_SetupPlayerWeapons( idDict &spawnArgs, idDict &ammo, idPlayer *player ) {
	static const char *gdf[] = {
		"inventory/weapons/knife",
		"inventory/weapons/pistol",
		"inventory/weapons/machinepistol",
		"inventory/weapons/assaultrifle",
		"inventory/weapons/shotgun",
		"inventory/weapons/gpmg",
		"inventory/weapons/sniperrifle",
		"inventory/weapons/law",
		"inventory/weapons/grenades/frag",
		"inventory/weapons/assaultrifle/scoped",
		NULL
	};
	static const char *strogg[] = {
		"inventory/weapons/spikes",
		"inventory/weapons/blaster",
		"inventory/weapons/lightningpistol",
		"inventory/weapons/lacerator",
		"inventory/weapons/nailgun",
		"inventory/weapons/hyperblaster",
		"inventory/weapons/railgun",
		"inventory/weapons/obliterator",
		"inventory/weapons/grenades/shrap",
		"inventory/weapons/lacerator/scoped",
		NULL
	};

	idStr slots[ MAX_WEAPONS ];
	int currentWeapon = 3;
	idStrList items;
	ammo.Clear();
	const idDeclEtqwGeneric *playerClass = Etqw_FindPlayerClass( spawnArgs.GetString( "etqw_class" ), spawnArgs.GetString( "etqw_team" ) );
	const idDeclEtqwGeneric *disguiseClass = NULL;
	if ( player != NULL && Etqw_PlayerIsDisguised( player ) ) {
		etqwTeamInfo *disguiseTeam = Etqw_PlayerDisguiseTeam( player );
		disguiseClass = Etqw_FindPlayerClass( Etqw_PlayerDisguiseClass( player ), disguiseTeam != NULL ? disguiseTeam->GetLookupName() : "" );
	}
	bool loadout = false;
	if ( disguiseClass != NULL ) {
		loadout = Etqw_GetDisguiseLoadout( disguiseClass, items, player );
	} else if ( playerClass != NULL ) {
		loadout = Etqw_GetClassLoadout( playerClass, spawnArgs.GetInt( "etqw_class_option" ), items, ammo, player );
	}
	if ( loadout ) {
		idStrList overflow;
		for ( int i = 0; i < items.Num(); i++ ) {
			idDict data, clip;
			if ( !Etqw_GetInvItemData( items[i], data, clip ) ) {
				continue;
			}
			const idDeclEtqwGeneric *slot = Etqw_FindGenericDecl( "invSlotDef", data.GetString( "etqw_item_slot" ) );
			int index = slot != NULL ? slot->dict.GetInt( "bank" ) - 1 : -1;
			if ( index < 0 || index > ( Etqw_ScriptWeaponsForTools() ? 6 : 3 ) ) {
				continue;
			}
			if ( slots[index].IsEmpty() ) {
				slots[index] = items[i];
			} else {
				overflow.Append( items[i] );
			}
		}
		for ( int i = 0; i < overflow.Num(); i++ ) {
			for ( int j = Etqw_ScriptWeaponsForTools() ? 7 : 4; j < MAX_WEAPONS; j++ ) {
				if ( slots[j].IsEmpty() ) {
					slots[j] = overflow[i];
					break;
				}
			}
		}
		currentWeapon = !slots[2].IsEmpty() ? 2 : ( !slots[1].IsEmpty() ? 1 : 0 );
	} else {
		const char **list = !idStr::Icmp( spawnArgs.GetString( "etqw_team" ), "strogg" ) ? strogg : gdf;
		for ( int i = 0; list[i] && i < MAX_WEAPONS; i++ ) {
			slots[i] = list[i];
		}
	}

	idStr given;
	for ( int i = 0; i < MAX_WEAPONS; i++ ) {
		spawnArgs.Delete( va( "def_weapon%d", i ) );
	}
	for ( int i = 0; i < MAX_WEAPONS; i++ ) {
		if ( slots[i].IsEmpty() ) {
			continue;
		}
		const char *def = Etqw_WeaponDefForInvItem( slots[i] );
		if ( !def ) {
			continue;
		}
		spawnArgs.Set( va( "def_weapon%d", i ), def );
		spawnArgs.Set( va( "weapon%d_cycle", i ), "1" );
		spawnArgs.Set( va( "weapon%d_toggle", i ), "0" );
		spawnArgs.Set( va( "weapon%d_allowempty", i ), "1" );
		if ( given.Length() ) {
			given += ",";
		}
		given += def;
	}
	spawnArgs.Set( "weapon", given );
	spawnArgs.SetInt( "current_weapon", currentWeapon );
}

const idDeclSkin *Etqw_ClimateSkin( const char *key ) {
	if ( !key || !key[0] ) {
		return NULL;
	}
	idStr mapName = gameLocal.GetMapName();
	mapName.StripPath();
	mapName.StripFileExtension();
	const idDeclEtqwStringMap *map = static_cast<const idDeclEtqwStringMap *>( declManager->FindType( DECL_ETQW_STRINGMAP, va( "climate_skins_%s", mapName.c_str() ), false ) );
	if ( !map || !map->dict.GetString( va( "skin_%s", key ) )[0] ) {
		map = static_cast<const idDeclEtqwStringMap *>( declManager->FindType( DECL_ETQW_STRINGMAP, "climate_skins_temperate", false ) );
	}
	if ( !map ) {
		return NULL;
	}
	const char *skin = map->dict.GetString( va( "skin_%s", key ) );
	return skin[0] ? declManager->FindSkin( skin, false ) : NULL;
}
