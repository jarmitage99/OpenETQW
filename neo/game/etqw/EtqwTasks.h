#ifndef __GAME_ETQW_TASKS_H__
#define __GAME_ETQW_TASKS_H__

#include "gamesys/Class.h"
#include "etqw/script/Script_Interface.h"

class idDeclEtqwGeneric;
class sdWayPoint;

class etqwPlayerTask : public idClass {
public:
	CLASS_PROTOTYPE( etqwPlayerTask );

	static const int			MAX_WAYPOINTS = 8;

	struct wayPoint_t {
		int		index;
		bool	enabled;
		bool	fixed;
		idVec3	position;
		sdWayPoint*	wayPoint;
	};

								etqwPlayerTask( void );
	virtual						~etqwPlayerTask( void );

	void						Create( int handle, const idDeclEtqwGeneric* decl, int entitySpawnId );
	int							GetHandle( void ) const { return handle; }
	const idDict&				GetDict( void ) const;
	const idDeclEtqwGeneric*	GetDecl( void ) const { return decl; }
	bool						IsObjective( void ) const;
	bool						IsMission( void ) const;
	bool						IsComplete( void ) const { return complete; }
	bool						IsUserCreated( void ) const { return userCreated; }
	int							GetCreationTime( void ) const { return creationTime; }
	bool						HasTimedOut( void ) const;
	idEntity*					GetEntity( void ) const { return entity.GetEntity(); }
	void						SetComplete( void );
	void						SetUserCreated( void );
	void						SetTimeout( int duration ) { endTime = gameLocal.time + duration; }
	wayPoint_t&					GetWayPoint( int index );
	int							NumWayPoints( void ) const;
	bool						WayPointsShown( void ) const { return wayPointsShown; }
	void						SetWayPointsShown( bool shown ) { wayPointsShown = shown; }
	void						FlashIcon( int time );
	void						WriteState( idBitMsg& msg ) const;
	void						ReadState( const idBitMsg& msg );

	virtual etqwScript::idScriptObject*	GetEtqwScriptObject( void ) const { return scriptObject; }

private:
	int							handle;
	const idDeclEtqwGeneric*	decl;
	etqwScript::idScriptObject*	scriptObject;
	idEntityPtr< idEntity >		entity;
	bool						complete;
	bool						userCreated;
	int							creationTime;
	int							endTime;
	idList< wayPoint_t >		wayPoints;
	bool						wayPointsShown;
};

class etqwTaskManager : public idClass {
public:
	CLASS_PROTOTYPE( etqwTaskManager );

	static const int			MAX_TASKS = 256;

								etqwTaskManager( void );
	virtual						~etqwTaskManager( void );

	void						Init( void );
	etqwPlayerTask*				AllocTask( const idDeclEtqwGeneric* decl, idEntity* entity );
	etqwPlayerTask*				AllocTask( int handle, const idDeclEtqwGeneric* decl, int entitySpawnId );
	void						FreeTask( int handle );
	void						RemoveTask( int handle );
	void						FreeAllTasks( void );
	void						Think( void );
	etqwPlayerTask*				GetTask( int index ) const { return tasks[ index ]; }

	virtual etqwScript::idScriptObject*	GetEtqwScriptObject( void ) const { return scriptObject; }

private:
	etqwScript::idScriptObject*	scriptObject;
	etqwPlayerTask*				tasks[ MAX_TASKS ];
};

void				Etqw_TasksInit( void );
void				Etqw_TasksShutdown( void );
void				Etqw_TasksMapShutdown( void );
void				Etqw_TasksThink( void );
etqwTaskManager*	Etqw_GetTaskManager( void );
void				Etqw_TasksSendState( int clientNum );
void				Etqw_TasksClientMessage( const idBitMsg& msg );

#endif
