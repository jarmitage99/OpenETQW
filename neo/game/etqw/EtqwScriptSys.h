#ifndef __GAME_ETQW_SCRIPTSYS_H__
#define __GAME_ETQW_SCRIPTSYS_H__

#include "etqw/script/Script_Interface.h"

class idPlayer;

class etqwCVarWrapper : public idClass {
public:
	CLASS_PROTOTYPE( etqwCVarWrapper );

								etqwCVarWrapper( void );
	virtual						~etqwCVarWrapper( void );

	void						Init( const char* cvarName, const char* defaultValue );
	void						SetCallback( const char* callback );
	void						CheckCallback( void );
	idCVar*						GetCVar( void ) const { return cvar; }

	virtual etqwScript::idScriptObject*	GetEtqwScriptObject( void ) const { return scriptObject; }

private:
	idCVar*						cvar;
	etqwScript::idScriptObject*	scriptObject;
	const etqwScript::sdProgram::sdFunction*	callbackFunction;
	idStr						lastValue;
};

void		Etqw_ScriptSysThink( void );
void		Etqw_IncreaseStat( const char* name, int player, float value );
void		Etqw_ClearStats( int player );
void		Etqw_ClearAllStats( void );
void		Etqw_CalcLifeStats( idPlayer* player );
void		Etqw_ScriptSysShutdown( void );
int			Etqw_TargetTimerValue( const char* name, int clientNum );
void		Etqw_CallFrameCommand( const etqwScript::sdProgram::sdFunction* function );
int			Etqw_LocStrHandle( const char* name );
const char*	Etqw_LocStrName( int handle );
int			Etqw_LocStrCount( void );
void		Etqw_SetActionCommand( const char* action );
float		Etqw_TableLookup( const idDeclTable* table, float index );

#endif
