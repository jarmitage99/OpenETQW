#ifndef __GAME_ETQW_INVENTORY_H__
#define __GAME_ETQW_INVENTORY_H__

#include "framework/DeclManager.h"
#include "framework/DeclSkin.h"

class idDeclEtqwInvItem : public idDecl {
public:
	virtual size_t			Size( void ) const { return sizeof( idDeclEtqwInvItem ); }
	virtual const char *	DefaultDefinition( void ) const { return "{ }"; }
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	idStr					itemType;
	idStr					slot;
	idStr					displayName;
	idStr					model;
	idStr					joint;
	idDict					data;
	idDict					clip;
};

class idDeclEtqwStringMap : public idDecl {
public:
	virtual size_t			Size( void ) const { return sizeof( idDeclEtqwStringMap ); }
	virtual const char *	DefaultDefinition( void ) const { return "{ }"; }
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void ) { dict.Clear(); }

	idDict					dict;
};

void			Etqw_RegisterDeclTypes( void );

bool			Etqw_GetInvItemData( const char *itemName, idDict &data, idDict &clip );

const char *	Etqw_WeaponDefForInvItem( const char *itemName );

const idDeclSkin *	Etqw_ClimateSkin( const char *key );

bool			Etqw_ScriptWeaponsForTools( void );
class idPlayer;
void			Etqw_SetupPlayerWeapons( idDict &spawnArgs, idDict &ammo, idPlayer *player = NULL );

#endif
