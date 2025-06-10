#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/Common.h"
#include "framework/DeclManager.h"

#include "framework/DeclTemplate.h"

static void StripOuterBraces( idStr &value ) {
	value.StripTrailingWhitespace();
	value.StripLeadingOnce( "{" );
	value.StripLeading( ' ' );
	value.StripLeading( '\n' );
	value.StripLeading( '\t' );
	value.StripTrailingOnce( "}" );
	value.StripTrailingWhitespace();
	value.StripLeadingOnce( "<%" );
	value.StripTrailingOnce( "%>" );
}

class idTemplateAppendCommand : public idDeclTemplate::Command {
public:
						idTemplateAppendCommand( const idStr &value ) : text( value ) {}
	virtual void		Evaluate( const idStrList &arguments, idStr &output ) const {
							if ( output.Length() && output[ output.Length() - 1 ] != '\n' ) {
								output.Append( '\n' );
							}
							output.Append( text );
						}
private:
	idStr				text;
};

class idTemplateConditionalCommand : public idDeclTemplate::Command {
public:
						idTemplateConditionalCommand( const idDeclTemplate *owner ) : owner( owner ), equality( true ), lookupLhs( true ), lookupRhs( true ) {}
	virtual				~idTemplateConditionalCommand( void ) { commands.DeleteContents( true ); }
	virtual void		Evaluate( const idStrList &arguments, idStr &output ) const {
							const char *left = lookupLhs ? owner->GetParameterValue( arguments, lhs ) : lhs.c_str();
							const char *right = lookupRhs ? owner->GetParameterValue( arguments, rhs ) : rhs.c_str();
							bool equal = idStr::Icmp( left, right ) == 0;
							if ( equal != equality ) {
								return;
							}
							for ( int i = 0; i < commands.Num(); i++ ) {
								commands[i]->Evaluate( arguments, output );
							}
						}

	const idDeclTemplate *				owner;
	idStr								lhs;
	idStr								rhs;
	bool								equality;
	bool								lookupLhs;
	bool								lookupRhs;
	idList<idDeclTemplate::Command *>	commands;
};

idDeclTemplate::idDeclTemplate( void ) {
	numDefault = 0;
}

idDeclTemplate::~idDeclTemplate( void ) {
	FreeData();
}

size_t idDeclTemplate::Size( void ) const {
	return sizeof( idDeclTemplate );
}

const char *idDeclTemplate::DefaultDefinition( void ) const {
	return "{ text { } }";
}

void idDeclTemplate::FreeData( void ) {
	paramNames.Clear();
	paramDefaults.Clear();
	paramHasDefault.Clear();
	numDefault = 0;
	text.Clear();
	commands.DeleteContents( true );
}

bool idDeclTemplate::ParseParameters( idLexer &src ) {
	idToken token;
	if ( !src.ExpectTokenString( "<" ) ) {
		return false;
	}
	while ( 1 ) {
		if ( !src.ReadToken( &token ) ) {
			return false;
		}
		if ( token == ">" ) {
			return true;
		}
		if ( token == "," ) {
			continue;
		}
		paramNames.Append( token );
		if ( !src.ReadToken( &token ) ) {
			return false;
		}
		if ( token == "=" ) {
			if ( !src.ReadToken( &token ) ) {
				return false;
			}
			paramDefaults.Append( token );
			paramHasDefault.Append( true );
			numDefault++;
			if ( !src.ReadToken( &token ) ) {
				return false;
			}
		} else {
			paramDefaults.Append( "" );
			paramHasDefault.Append( false );
		}
		if ( token == ">" ) {
			return true;
		}
		if ( token != "," ) {
			src.Warning( "template: expected ',' or '>', found '%s'", token.c_str() );
			return false;
		}
	}
}

bool idDeclTemplate::ParseCommands( idLexer &src, idList<Command *> &list ) {
	idToken token;
	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		if ( !token.Icmp( "append" ) ) {
			idStr appendText;
			if ( !src.ParseBracedSectionExact( appendText, -1 ) ) {
				return false;
			}
			StripOuterBraces( appendText );
			list.Append( new idTemplateAppendCommand( appendText ) );
		} else if ( !token.Icmp( "if" ) ) {
			if ( !src.ExpectTokenString( "(" ) ) {
				return false;
			}
			idTemplateConditionalCommand *cmd = new idTemplateConditionalCommand( this );
			src.ReadToken( &token );
			cmd->lhs = token;
			cmd->lookupLhs = token.type != TT_STRING;
			src.ReadToken( &token );
			if ( token != "==" && token != "!=" ) {
				delete cmd;
				return false;
			}
			cmd->equality = ( token == "==" );
			src.ReadToken( &token );
			cmd->rhs = token;
			cmd->lookupRhs = token.type != TT_STRING;
			if ( !src.ExpectTokenString( ")" ) || !ParseCommands( src, cmd->commands ) ) {
				delete cmd;
				return false;
			}
			list.Append( cmd );
		} else {
			src.Warning( "template: unknown command '%s'", token.c_str() );
			return false;
		}
	}
	return false;
}

bool idDeclTemplate::Parse( const char *srcText, const int textLength ) {
	idLexer src;
	idToken token;

	src.LoadMemory( srcText, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		if ( !token.Icmp( "parameters" ) ) {
			if ( !ParseParameters( src ) ) {
				MakeDefault();
				return false;
			}
		} else if ( !token.Icmp( "text" ) ) {
			if ( !src.ParseBracedSectionExact( text, -1 ) ) {
				MakeDefault();
				return false;
			}
			StripOuterBraces( text );
		} else if ( !token.Icmp( "commands" ) ) {
			if ( !ParseCommands( src, commands ) ) {
				MakeDefault();
				return false;
			}
		} else {
			src.Warning( "template '%s': unknown token '%s'", GetName(), token.c_str() );
			MakeDefault();
			return false;
		}
	}
	return true;
}

const char *idDeclTemplate::GetParameterValue( const idStrList &arguments, const char *name ) const {
	for ( int i = 0; i < paramNames.Num() && i < arguments.Num(); i++ ) {
		if ( paramNames[i] == name ) {
			return arguments[i].c_str();
		}
	}
	return name;
}

void idDeclTemplate::ExpandArguments( idStrList &arguments ) const {
	while ( arguments.Num() < paramNames.Num() ) {
		int index = arguments.Num();
		idStr value = paramHasDefault[index] ? paramDefaults[index] : "";
		for ( int i = 0; i < arguments.Num(); i++ ) {
			value.Replace( paramNames[i], arguments[i] );
		}
		arguments.Append( value );
	}
}

bool idDeclTemplate::Evaluate( const idStrList &inputArguments, idStr &output ) const {
	int minimum = paramNames.Num() - numDefault;
	if ( inputArguments.Num() < minimum || inputArguments.Num() > paramNames.Num() ) {
		common->Warning( "template '%s' expected %d arguments (%d optional), received %d", GetName(), paramNames.Num(), numDefault, inputArguments.Num() );
		return false;
	}
	idStrList arguments = inputArguments;
	ExpandArguments( arguments );
	output = text;
	for ( int i = 0; i < commands.Num(); i++ ) {
		commands[i]->Evaluate( arguments, output );
	}
	for ( int i = 0; i < paramNames.Num(); i++ ) {
		output.Replace( paramNames[i], arguments[i] );
	}
	return true;
}

bool DeclTemplate_Expand( const char *declName, const char *text, idStr &out ) {
	idStr source = text;

	for ( int iteration = 0; iteration < 100; iteration++ ) {
		int start = source.Find( "useTemplate", false );
		if ( start < 0 ) {
			out = source;
			return true;
		}

		idLexer lexer;
		lexer.SetFlags( DECL_LEXER_FLAGS );
		lexer.LoadMemory( source.c_str() + start, source.Length() - start, declName );

		idToken token;
		lexer.ReadToken( &token );
		if ( !lexer.ReadToken( &token ) ) {
			return false;
		}
		const idDeclTemplate *decl = static_cast<const idDeclTemplate *>( declManager->FindType( DECL_TEMPLATE, token, false ) );
		if ( !decl ) {
			common->Warning( "could not find template '%s' while parsing '%s'", token.c_str(), declName );
			return false;
		}
		if ( !lexer.ExpectTokenString( "<" ) ) {
			return false;
		}
		idStrList arguments;
		bool closed = false;
		while ( lexer.ReadToken( &token ) ) {
			if ( token == ">" ) {
				closed = true;
				break;
			}
			if ( token == "," ) {
				continue;
			}
			arguments.Append( token );
		}
		if ( !closed ) {
			return false;
		}

		idStr evaluated;
		if ( !decl->Evaluate( arguments, evaluated ) ) {
			return false;
		}

		int end = start + lexer.GetFileOffset();
		idStr replacement = source.Left( start );
		replacement += " ";
		replacement += evaluated;
		replacement += " ";
		replacement += source.Mid( end, source.Length() - end );
		source = replacement;
	}
	common->Warning( "too many nested templates in '%s'", declName );
	return false;
}
