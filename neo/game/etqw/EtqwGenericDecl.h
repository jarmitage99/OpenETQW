#ifndef __GAME_ETQW_GENERICDECL_H__
#define __GAME_ETQW_GENERICDECL_H__

#include "framework/DeclManager.h"

class idDeclEtqwGeneric : public idDecl {
public:
	virtual size_t			Size( void ) const { return sizeof( idDeclEtqwGeneric ); }
	virtual const char *	DefaultDefinition( void ) const { return "{ }"; }
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	const idDict*			FindBlock( const char* name ) const;
	int						NumBlockInstances( const char* name ) const;
	const idDict*			FindBlockInstance( const char* name, int index ) const;

	idDict					dict;

private:
	idStrList				blockNames;
	idList< idDict* >		blocks;
	idStrList				instanceNames;
	idList< idDict* >		instances;
};

void					Etqw_RegisterGenericDecls( void );
const idDeclEtqwGeneric*	Etqw_FindGenericDecl( const char* typeName, const char* name );
const char*				Etqw_GenericDeclTemplate( const char* name );

#endif
