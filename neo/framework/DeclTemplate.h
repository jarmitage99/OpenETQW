#ifndef __DECLTEMPLATE_H__
#define __DECLTEMPLATE_H__

#include "idlib/containers/StrList.h"
#include "framework/DeclManager.h"

class idDeclTemplate : public idDecl {
public:
							idDeclTemplate( void );
	virtual					~idDeclTemplate( void );

	virtual size_t			Size( void ) const;
	virtual const char *	DefaultDefinition( void ) const;
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	bool					Evaluate( const idStrList &arguments, idStr &output ) const;
	const char *			GetParameterValue( const idStrList &arguments, const char *name ) const;

	class Command {
	public:
		virtual				~Command( void ) {}
		virtual void		Evaluate( const idStrList &arguments, idStr &output ) const = 0;
	};

private:
	bool					ParseParameters( idLexer &src );
	bool					ParseCommands( idLexer &src, idList<Command *> &list );
	void					ExpandArguments( idStrList &arguments ) const;

	idStrList				paramNames;
	idStrList				paramDefaults;
	idList<bool>			paramHasDefault;
	int						numDefault;
	idStr					text;
	idList<Command *>		commands;
};

bool DeclTemplate_Expand( const char *declName, const char *text, idStr &out );

#endif
