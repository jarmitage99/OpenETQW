#ifndef __GAME_ETQW_CLASSES_H__
#define __GAME_ETQW_CLASSES_H__

class idDeclEtqwGeneric;
class idCmdArgs;

const idDeclEtqwGeneric*	Etqw_FindPlayerClass( const char* name, const char* team );
const idDeclEtqwGeneric*	Etqw_SelectPlayerClass( const idDict& playerArgs, const char* className );
void						Etqw_SetPlayerClassArgs( idDict& playerArgs, const char* className, int option );
const char*					Etqw_ClientClass( int clientNum );
int							Etqw_ClientClassOption( int clientNum );
class idPlayer;
void						Etqw_GivenPlayerClass( idPlayer* player, idStr& className, int& option );
void						Etqw_GivePlayerClass( idPlayer* player, const char* className, int option );
bool						Etqw_GetDisguiseLoadout( const idDeclEtqwGeneric* playerClass, idStrList& items, idPlayer* player );
bool						Etqw_GetClassLoadout( const idDeclEtqwGeneric* playerClass, int option, idStrList& items, idDict& ammo, idPlayer* player = NULL );
bool						Etqw_GetPackageConsumables( const char* name, idPlayer* player, idDict& ammo, int& health );
bool						Etqw_GetPackageItems( const char* name, idPlayer* player, idStrList& items );
void						Etqw_GetClassOptions( const idDeclEtqwGeneric* playerClass, idList< idStrList >& options );
bool						Etqw_ClassHasAbility( const idDeclEtqwGeneric* playerClass, const char* ability );
void						Etqw_ListClasses_f( const idCmdArgs& args );
void						Etqw_GetTeamClasses( const char* team, idList< const idDeclEtqwGeneric* >& classes );

#endif
