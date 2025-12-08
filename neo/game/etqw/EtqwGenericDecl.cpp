#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/FileSystem.h"
#include "Game_local.h"

#include "etqw/EtqwGenericDecl.h"

static const char* genericDeclTypes[] = {
	"mapInfoDef", "campaignDef", "deployObject", "damageFilter", "damageDef", "toolTip", "itemPackageDef",
	"vehiclePath", "deployMask", "heightMap", "proficiencyItem", "playerClass", "task", "ammoDef",
	"areaOfRelevance", "invItemTypeDef", "invSlotDef", "proficiencyType", "rankDef", "ratingDef",
	"requirement", "targetInfo", "teamInfo", "quickChatDef", "locString", "keybindings", NULL
};

static idStrList	templateNames;
static idStrList	templateBodies;
static bool			templatesLoaded = false;

static void LoadTemplates( void ) {
	templatesLoaded = true;
	idFileList* files = fileSystem->ListFilesTree( "def", ".include", true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		char* buffer = NULL;
		if ( fileSystem->ReadFile( files->GetFile( i ), ( void** )&buffer ) < 0 || buffer == NULL ) {
			continue;
		}
		idStr text = buffer;
		fileSystem->FreeFile( buffer );
		int start = 0;
		while ( ( start = text.Find( "$template", true, start ) ) >= 0 ) {
			int lineEnd = text.Find( '\n', start );
			int end = text.Find( "$endtemplate", true, start );
			if ( lineEnd < 0 || end < 0 ) {
				break;
			}
			idStr header = text.Mid( start + 9, lineEnd - start - 9 );
			header.StripLeading( ' ' );
			header.StripLeading( '\t' );
			header.StripTrailingWhitespace();
			if ( header.Find( '(' ) < 0 ) {
				templateNames.Append( header );
				templateBodies.Append( text.Mid( lineEnd + 1, end - lineEnd - 1 ) );
			}
			start = end + 12;
		}
	}
	fileSystem->FreeFileList( files );
}

static bool ExpandTemplate( const char* name, idDict& dict ) {
	if ( !templatesLoaded ) {
		LoadTemplates();
	}
	int index = templateNames.FindIndex( name );
	if ( index < 0 ) {
		return false;
	}
	idLexer src( templateBodies[ index ].c_str(), templateBodies[ index ].Length(), name, DECL_LEXER_FLAGS );
	idToken key, value;
	while ( src.ReadToken( &key ) ) {
		if ( ExpandTemplate( key, dict ) ) {
			continue;
		}
		if ( !src.ReadToken( &value ) ) {
			break;
		}
		dict.Set( key, value );
	}
	return true;
}

static bool ParseGenericBlock( idLexer& src, idDict& dict ) {
	idToken key, value;
	while ( src.ReadToken( &key ) ) {
		if ( key == "}" ) {
			return true;
		}
		if ( key == "{" ) {
			src.UnreadToken( &key );
			src.SkipBracedSection();
			continue;
		}
		if ( key.type != TT_STRING && ExpandTemplate( key, dict ) ) {
			continue;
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

bool idDeclEtqwGeneric::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken key, value;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );
	while ( src.ReadToken( &key ) && key != "}" ) {
		if ( key == "{" ) {
			src.UnreadToken( &key );
			src.SkipBracedSection();
			continue;
		}
		if ( !src.ReadToken( &value ) ) {
			dict.Set( key, "1" );
			break;
		}
		if ( value.linesCrossed > 0 && value != "{" ) {
			dict.Set( key, "1" );
			src.UnreadToken( &value );
			continue;
		}
		if ( value == "{" ) {
			idDict block;
			if ( !ParseGenericBlock( src, block ) ) {
				break;
			}
			int index = blockNames.FindIndex( key );
			if ( index < 0 ) {
				blockNames.Append( key );
				index = blocks.Append( new idDict );
			}
			blocks[ index ]->Copy( block );
			instanceNames.Append( key );
			instances.Append( new idDict( block ) );
			continue;
		}
		dict.Set( key, value );
	}
	return true;
}

void idDeclEtqwGeneric::FreeData( void ) {
	dict.Clear();
	blockNames.Clear();
	blocks.DeleteContents( true );
	instanceNames.Clear();
	instances.DeleteContents( true );
}

const idDict* idDeclEtqwGeneric::FindBlock( const char* name ) const {
	for ( int i = 0; i < blockNames.Num(); i++ ) {
		if ( blockNames[ i ].Icmp( name ) == 0 ) {
			return blocks[ i ];
		}
	}
	return NULL;
}

int idDeclEtqwGeneric::NumBlockInstances( const char* name ) const {
	int count = 0;
	for ( int i = 0; i < instanceNames.Num(); i++ ) {
		if ( instanceNames[ i ].Icmp( name ) == 0 ) {
			count++;
		}
	}
	return count;
}

const idDict* idDeclEtqwGeneric::FindBlockInstance( const char* name, int index ) const {
	for ( int i = 0; i < instanceNames.Num(); i++ ) {
		if ( instanceNames[ i ].Icmp( name ) != 0 ) {
			continue;
		}
		if ( index == 0 ) {
			return instances[ i ];
		}
		index--;
	}
	return NULL;
}

const char* Etqw_GenericDeclTemplate( const char* name ) {
	if ( !templatesLoaded ) {
		LoadTemplates();
	}
	int index = templateNames.FindIndex( name );
	return index >= 0 ? templateBodies[ index ].c_str() : NULL;
}

void Etqw_RegisterGenericDecls( void ) {
	for ( int i = 0; genericDeclTypes[ i ] != NULL; i++ ) {
		declManager->RegisterDeclType( genericDeclTypes[ i ], static_cast< declType_t >( DECL_ETQW_GENERIC_FIRST + i ), idDeclAllocator<idDeclEtqwGeneric> );
	}
	declManager->RegisterDeclFolder( "localization/locstr", ".locstr", declManager->GetDeclTypeFromName( "locString" ) );
	declManager->RegisterDeclFolder( "quickchat", ".qc", declManager->GetDeclTypeFromName( "quickChatDef" ) );
	declManager->RegisterDeclFolder( "bindings", ".binding", declManager->GetDeclTypeFromName( "keybindings" ) );
}

const idDeclEtqwGeneric* Etqw_FindGenericDecl( const char* typeName, const char* name ) {
	declType_t type = declManager->GetDeclTypeFromName( typeName );
	if ( type == DECL_MAX_TYPES ) {
		return NULL;
	}
	return static_cast< const idDeclEtqwGeneric* >( declManager->FindType( type, name, false ) );
}
