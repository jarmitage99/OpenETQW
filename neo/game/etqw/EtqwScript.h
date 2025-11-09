#ifndef __GAME_ETQW_SCRIPT_H__
#define __GAME_ETQW_SCRIPT_H__

void	Etqw_ScriptInit( void );
void	Etqw_ScriptShutdown( void );
void	Etqw_ScriptThink( void );
void	Etqw_ScriptClientThink( void );
void	Etqw_ScriptMapLoad( void );
void	Etqw_ScriptMapStart( void );
void	Etqw_ScriptMapShutdown( void );

class idEntity;
void	Etqw_EntityConstructScriptObject( idEntity* ent );
void	Etqw_EntityDestructScriptObject( idEntity* ent );
void	Etqw_EntityRunConstructor( idEntity* ent );
bool	Etqw_EntityCallScriptFunction( idEntity* ent, const char* name );

#endif
