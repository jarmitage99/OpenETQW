#ifndef __GAME_ETQW_TEAMS_H__
#define __GAME_ETQW_TEAMS_H__

#include "gamesys/Class.h"

class idDeclEtqwGeneric;

class etqwTeamInfo : public idClass {
public:
	CLASS_PROTOTYPE( etqwTeamInfo );

								etqwTeamInfo( void );
	virtual						~etqwTeamInfo( void );

	void						Init( int index, const idDeclEtqwGeneric* decl );
	const char*					GetLookupName( void ) const;
	int							GetIndex( void ) const { return index; }
	const idDict&				GetDict( void ) const;
	void						RegisterSpawnPoint( idEntity* other );
	void						UnRegisterSpawnPoint( idEntity* other );
	idEntity*					GetDefaultSpawn( void ) const;
	bool						AllowRespawn( idEntity* player );
	int							GetTeamRespawnTime( void );
	bool						HasSpawnPoint( idEntity* other ) const;
	void						Reset( void );

	idList< idEntityPtr< idEntity > >	spawnPoints;
	idList< idEntityPtr< idEntity > >	deployables;

	virtual etqwScript::idScriptObject*	GetEtqwScriptObject( void ) const { return scriptObject; }

private:
	int							index;
	const idDeclEtqwGeneric*	decl;
	etqwScript::idScriptObject*	scriptObject;
};

void			Etqw_TeamsInit( void );
void			Etqw_TeamsShutdown( void );
void			Etqw_TeamsMapStart( void );
void			Etqw_TeamsMapShutdown( void );
int				Etqw_NumTeams( void );
etqwTeamInfo*	Etqw_GetTeam( int index );
etqwTeamInfo*	Etqw_FindTeam( const char* name );
void			Etqw_SetEntityTeam( idEntity* self, etqwTeamInfo* team );

#endif
