#include "sys/platform.h"
#include "idlib/hashing/MD4.h"
#include "framework/FileSystem.h"
#include "Game_local.h"
#include "Entity.h"

#include "etqw/script/Script_Program.h"
#include "etqw/script/Script_Compiler.h"
#include "etqw/script/Script_Thread.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_ScriptObject.h"

namespace etqwScript {

const int SCRIPT_TYPE_PTR_SIZE = sizeof( int );

idTypeDef	type_void( ev_void, &def_void, "void", 0, NULL );
idTypeDef	type_scriptevent( ev_scriptevent, &def_scriptevent, "scriptevent", SCRIPT_TYPE_PTR_SIZE, NULL );
idTypeDef	type_namespace( ev_namespace, &def_namespace, "namespace", SCRIPT_TYPE_PTR_SIZE, NULL );
idTypeDef	type_string( ev_string, &def_string, "string", MAX_STRING_LEN, NULL );
idTypeDef	type_wstring( ev_wstring, &def_wstring, "wstring", MAX_STRING_LEN * sizeof( wchar_t ), NULL );
idTypeDef	type_float( ev_float, &def_float, "float", sizeof( float ), NULL );
idTypeDef	type_vector( ev_vector, &def_vector, "vector", sizeof( idVec3 ), NULL );
idTypeDef	type_field( ev_field, &def_field, "field", SCRIPT_TYPE_PTR_SIZE, NULL );
idTypeDef	type_function( ev_function, &def_function, "function", sizeof( void * ), &type_void );
idTypeDef	type_virtualfunction( ev_virtualfunction, &def_virtualfunction, "virtual function", sizeof( int ), NULL );
idTypeDef	type_pointer( ev_pointer, &def_pointer, "pointer", sizeof( void * ), NULL );

idTypeDef	type_object( ev_object, &def_object, "object", SCRIPT_TYPE_PTR_SIZE, NULL );

idTypeDef	type_jumpoffset( ev_jumpoffset, &def_jumpoffset, "<jump>", sizeof( int ), NULL );
idTypeDef	type_argsize( ev_argsize, &def_argsize, "<argsize>", sizeof( int ), NULL );
idTypeDef	type_boolean( ev_boolean, &def_boolean, "boolean", sizeof( int ), NULL );
idTypeDef	type_internalscriptevent( ev_internalscriptevent, &def_internalscriptevent, "virtual", SCRIPT_TYPE_PTR_SIZE, NULL );

idVarDef	def_void( &type_void );
idVarDef	def_scriptevent( &type_scriptevent );
idVarDef	def_namespace( &type_namespace );
idVarDef	def_string( &type_string );
idVarDef	def_wstring( &type_wstring );
idVarDef	def_float( &type_float );
idVarDef	def_vector( &type_vector );
idVarDef	def_field( &type_field );
idVarDef	def_function( &type_function );
idVarDef	def_virtualfunction( &type_virtualfunction );
idVarDef	def_pointer( &type_pointer );
idVarDef	def_object( &type_object );
idVarDef	def_jumpoffset( &type_jumpoffset );
idVarDef	def_argsize( &type_argsize );
idVarDef	def_boolean( &type_boolean );
idVarDef	def_internalscriptevent( &type_internalscriptevent );

function_t::function_t() {
	Clear();
}

size_t function_t::Allocated( void ) const {
	return name.Allocated() + parmSize.Allocated();
}

void function_t::SetName( const char *name ) {
	this->name = name;
}

const char *function_t::Name( void ) const {
	return name;
}

void function_t::Clear( void ) {
	eventdef		= NULL;
	def				= NULL;
	type			= NULL;
	firstStatement	= 0;
	numStatements	= 0;
	parmTotal		= 0;
	locals			= 0;
	filenum			= 0;
	name.Clear();
	parmSize.Clear();
	virtualIndex	= -1;
}

idTypeDef::idTypeDef( void ) {
	program = NULL;
	parmTypes.SetGranularity( 1 );
	parmNames.SetGranularity( 1 );
	functions.SetGranularity( 1 );
	globalVirtuals.SetGranularity( 1 );
}

idTypeDef::idTypeDef( const idTypeDef &other ) {
	program = NULL;

	*this = other;
}

idTypeDef::idTypeDef( etype_t etype, idVarDef *edef, const char *ename, int esize, idTypeDef *aux ) {
	name		= ename;
	type		= etype;
	def			= edef;
	size		= esize;
	auxType		= aux;
	program		= NULL;

	parmTypes.SetGranularity( 1 );
	parmNames.SetGranularity( 1 );
	functions.SetGranularity( 1 );
	globalVirtuals.SetGranularity( 1 );
}

idTypeDef::~idTypeDef( void ) {
	if ( program != NULL ) {
		program->RemoveFromHash( this );
	}
}

void idTypeDef::Init( etype_t etype, idVarDef *edef, const char *ename, int esize, idTypeDef *aux ) {
	name		= ename;
	type		= etype;
	def			= edef;
	size		= esize;
	auxType		= aux;
}

void idTypeDef::operator=( const idTypeDef& other ) {
	if ( program != NULL ) {
		SetName( NULL, "" );
	}

	type			= other.type;
	def				= other.def;
	size			= other.size;
	auxType			= other.auxType;
	parmTypes		= other.parmTypes;
	parmNames		= other.parmNames;
	functions		= other.functions;
	globalVirtuals	= other.globalVirtuals;

	SetName( other.program, other.name );
}

size_t idTypeDef::Allocated( void ) const {
	size_t memsize;
	int i;

	memsize = name.Allocated() + parmTypes.Allocated() + parmNames.Allocated() + functions.Allocated();
	for( i = 0; i < parmTypes.Num(); i++ ) {
		memsize += parmNames[ i ].Allocated();
	}

	return memsize;
}

bool idTypeDef::Inherits( const idTypeDef *basetype ) const {
	idTypeDef *superType;

	if ( type != ev_object ) {
		return false;
	}

	if ( this == basetype ) {
		return true;
	}
	for( superType = auxType; superType != NULL; superType = superType->auxType ) {
		if ( superType == basetype ) {
			return true;
		}
	}

	return false;
}

bool idTypeDef::MatchesType( const idTypeDef &matchtype ) const {
	int i;

	if ( this == &matchtype ) {
		return true;
	}

	if ( ( type != matchtype.type ) || ( auxType != matchtype.auxType ) ) {
		return false;
	}

	if ( parmTypes.Num() != matchtype.parmTypes.Num() ) {
		return false;
	}

	for( i = 0; i < matchtype.parmTypes.Num(); i++ ) {
		if ( parmTypes[ i ] != matchtype.parmTypes[ i ] ) {
			return false;
		}
	}

	return true;
}

bool idTypeDef::MatchesVirtualFunction( const idTypeDef &matchfunc ) const {
	int i;

	if ( this == &matchfunc ) {
		return true;
	}

	if ( ( type != matchfunc.type ) || ( auxType != matchfunc.auxType ) ) {
		return false;
	}

	if ( parmTypes.Num() != matchfunc.parmTypes.Num() ) {
		return false;
	}

	if ( parmTypes.Num() > 0 ) {
		if ( !parmTypes[ 0 ]->Inherits( matchfunc.parmTypes[ 0 ] ) ) {
			return false;
		}
	}

	for( i = 1; i < matchfunc.parmTypes.Num(); i++ ) {
		if ( parmTypes[ i ] != matchfunc.parmTypes[ i ] ) {
			return false;
		}
	}

	return true;
}

void idTypeDef::AddFunctionParm( idTypeDef *parmtype, const char *name ) {
	if ( type != ev_function ) {
		throw idCompileError( "idTypeDef::AddFunctionParm : tried to add parameter on non-function type" );
	}

	parmTypes.Append( parmtype );
	idStr &parmName = parmNames.Alloc();
	parmName = name;
}

void idTypeDef::AddField( idTypeDef *fieldtype, const char *name ) {
	if ( type != ev_object ) {
		throw idCompileError( "idTypeDef::AddField : tried to add field to non-object type" );
	}

	parmTypes.Append( fieldtype );
	idStr &parmName = parmNames.Alloc();
	parmName = name;

	if ( fieldtype->FieldType()->Inherits( &type_object ) ) {
		size += type_object.Size();
	} else {
		size += fieldtype->FieldType()->Size();
	}
}

void idTypeDef::SetName( idProgram* _program, const char* newname ) {
	bool wasInHash = false;
	if ( program != NULL ) {
		wasInHash = program->RemoveFromHash( this );
	}

	name = newname;

	if ( wasInHash ) {
		if ( _program != NULL ) {
			_program->AddToHash( this );
		}
	}
}

const char *idTypeDef::Name( void ) const {
	return name;
}

etype_t idTypeDef::Type( void ) const {
	return type;
}

int idTypeDef::Size( void ) const {
	return size;
}

idTypeDef *idTypeDef::SuperClass( void ) const {
	if ( type != ev_object ) {
		throw idCompileError( "idTypeDef::SuperClass : tried to get superclass of a non-object type" );
	}

	return auxType;
}

idTypeDef *idTypeDef::ReturnType( void ) const {
	if ( type != ev_function ) {
		throw idCompileError( "idTypeDef::ReturnType: tried to get return type on non-function type" );
	}

	return auxType;
}

idTypeDef *idTypeDef::FieldType( void ) const {
	if ( type != ev_field ) {
		throw idCompileError( "idTypeDef::FieldType: tried to get field type on non-field type" );
	}

	return auxType;
}

void idTypeDef::SetFieldType( idTypeDef *fieldtype ) {
	if ( type != ev_field ) {
		throw idCompileError( "idTypeDef::SetFieldType: tried to set return type on non-function type" );
	}

	auxType = fieldtype;
}

idTypeDef *idTypeDef::PointerType( void ) const {
	if ( type != ev_pointer ) {
		throw idCompileError( "idTypeDef::PointerType: tried to get pointer type on non-pointer" );
	}

	return auxType;
}

void idTypeDef::SetPointerType( idTypeDef *pointertype ) {
	if ( type != ev_pointer ) {
		throw idCompileError( "idTypeDef::SetPointerType: tried to set type on non-pointer" );
	}

	auxType = pointertype;
}

int idTypeDef::NumParameters( void ) const {
	return parmTypes.Num();
}

idTypeDef *idTypeDef::GetParmType( int parmNumber ) const {
	assert( parmNumber >= 0 );
	assert( parmNumber < parmTypes.Num() );
	return parmTypes[ parmNumber ];
}

const char *idTypeDef::GetParmName( int parmNumber ) const {
	assert( parmNumber >= 0 );
	assert( parmNumber < parmTypes.Num() );
	return parmNames[ parmNumber ];
}

int idTypeDef::NumFunctions( void ) const {
	return functions.Num();
}

int idTypeDef::GetFunctionNumber( const function_t *func ) const {
	int i;

	for( i = 0; i < functions.Num(); i++ ) {
		if ( functions[ i ] == func ) {
			return i;
		}
	}
	return -1;
}

const function_t *idTypeDef::GetFunction( int funcNumber ) const {
	assert( funcNumber >= 0 );
	assert( funcNumber < functions.Num() );
	return functions[ funcNumber ];
}

const function_t *idTypeDef::GetVirtualFunction( int funcNumber ) const {
	int index = globalVirtuals.First( funcNumber );
	if ( index == -1 ) {
		return NULL;
	}
	return GetFunction( index );
}

void idTypeDef::AddFunction( const function_t* func, idProgram& program ) {
	int i;

	for( i = 0; i < functions.Num(); i++ ) {
		if ( !idStr::Cmp( functions[ i ]->def->Name(), func->def->Name() ) ) {
			if ( func->def->TypeDef()->MatchesVirtualFunction( *functions[ i ]->def->TypeDef() ) ) {
				functions[ i ] = func;
				return;
			}
		}
	}

	int index = functions.Append( func );

	int globalVirtualIndex = program.MatchesVirtualFunction( *func->def->TypeDef() );
	if ( globalVirtualIndex != -1 ) {
		globalVirtuals.Add( globalVirtualIndex, index );
	}
}

idVarDef::idVarDef( idTypeDef *typeptr ) {
	typeDef		= typeptr;
	scope		= NULL;
	numUsers	= 0;
	settings.initialized	= idVarDef::uninitialized;
	settings.isReturn		= false;
	memset( &value, 0, sizeof( value ) );
	name		= NULL;
	next		= NULL;
}

idVarDef::~idVarDef() {
	if ( name ) {
		name->RemoveDef( this );
	}
}

void idVarDef::Init( idTypeDef *typeptr ) {
	typeDef		= typeptr;
	scope		= NULL;
	numUsers	= 0;
	settings.initialized	= idVarDef::uninitialized;
	settings.isReturn		= false;
	memset( &value, 0, sizeof( value ) );
	name		= NULL;
	next		= NULL;
}

void idVarDef::Clear() {
	if ( name ) {
		name->RemoveDef( this );
	}
}

const char *idVarDef::Name( void ) const {
	return name->Name();
}

const char *idVarDef::GlobalName( void ) const {
	if ( scope != &def_namespace ) {
		return va( "%s::%s", scope->GlobalName(), name->Name() );
	} else {
		return name->Name();
	}
}

int idVarDef::DepthOfScope( const idVarDef *otherScope ) const {
	const idVarDef *def;
	int depth;

	depth = 1;
	for( def = otherScope; def != NULL; def = def->scope ) {
		if ( def == scope ) {
			return depth;
		}
		depth++;
	}

	return 0;
}

void idVarDef::SetFunction( function_t *func ) {
	assert( typeDef );
	settings.initialized	= initializedConstant;
	settings.isReturn		= false;
	assert( typeDef->Type() == ev_function );
	value.functionPtr = func;
}

void idVarDef::SetObject( idScriptObject* object ) {
	assert( typeDef );
	settings.initialized	= initializedVariable;
	settings.isReturn		= false;
	assert( typeDef->Inherits( &type_object ) );
	*value.objectId = object ? object->GetHandle() : 0;
}

void idVarDef::SetValue( const eval_t &_value, bool constant ) {
	assert( typeDef );
	if ( constant ) {
		settings.initialized = initializedConstant;
	} else {
		settings.initialized = initializedVariable;
	}
	settings.isReturn = false;

	switch( typeDef->Type() ) {
	case ev_pointer :
		memset( value.bytePtr, 0, typeDef->Size() );
		*value.intPtr = _value._int;
		break;

	case ev_boolean :
	case ev_field :
		*value.intPtr = _value._int;
		break;

	case ev_jumpoffset :
		value.jumpOffset = _value._int;
		break;

	case ev_argsize :
		value.argSize = _value._int;
		break;

	case ev_object :
		*value.objectId = _value._objectId;
		break;

	case ev_string :
		idStr::Copynz( value.stringPtr, _value.stringPtr, MAX_STRING_LEN );
		break;

	case ev_wstring :
		idWStr::Copynz( value.wstringPtr, _value.wstringPtr, MAX_STRING_LEN );
		break;

	case ev_float :
		*value.floatPtr = _value._float;
		break;

	case ev_vector :
		value.vectorPtr->x = _value.vector[ 0 ];
		value.vectorPtr->y = _value.vector[ 1 ];
		value.vectorPtr->z = _value.vector[ 2 ];
		break;

	case ev_function :
		value.functionPtr = _value.function;
		break;

	case ev_virtualfunction :
		value.virtualFunction = _value._int;
		break;

	default :
		throw idCompileError( va( "weird type on '%s'", Name() ) );
		break;
	}
}

void idVarDef::SetString( const char *string, bool constant ) {
	if ( constant ) {
		settings.initialized = initializedConstant;
	} else {
		settings.initialized = initializedVariable;
	}
	settings.isReturn = false;

	assert( typeDef && ( typeDef->Type() == ev_string ) );
	idStr::Copynz( value.stringPtr, string, MAX_STRING_LEN );
}

void idVarDef::PrintInfo( const idProgram& program, idFile *file, int instructionPointer ) const {
	const statement_t	*jumpst;
	int			jumpto;
	etype_t		etype;
	int			i;
	int			len;
	const char	*ch;

	if ( settings.initialized == initializedConstant ) {
		file->Printf( "const " );
	}

	etype = typeDef->Type();
	switch( etype ) {
	case ev_jumpoffset :
		jumpto = instructionPointer + value.jumpOffset;
		jumpst = &program.GetStatement( jumpto );
		file->Printf( "address %d [%s(%d)]", jumpto, program.GetFilename( jumpst->file ), jumpst->linenumber );
		break;

	case ev_function :
		if ( value.functionPtr->eventdef ) {
			file->Printf( "event %s", GlobalName() );
		} else {
			file->Printf( "function %s", GlobalName() );
		}
		break;

	case ev_field :
		file->Printf( "field %d", value.ptrOffset );
		break;

	case ev_argsize:
		file->Printf( "args %d", value.argSize );
		break;

	default:
		file->Printf( "%s ", typeDef->Name() );
		if ( settings.initialized == initializedConstant ) {
			switch( etype ) {
			case ev_string :
				file->Printf( "\"" );
				len = idStr::Length( value.stringPtr );
				ch = value.stringPtr;
				for( i = 0; i < len; i++, ch++ ) {
					if ( idStr::CharIsPrintable( *ch ) ) {
						file->Printf( "%c", *ch );
					} else if ( *ch == '\n' ) {
						file->Printf( "\\n" );
					} else {
						file->Printf( "\\x%.2x", static_cast<int>( *ch ) );
					}
				}
				file->Printf( "\"" );
				break;

			case ev_wstring :
				assert( false );
				break;

			case ev_vector :
				file->Printf( "'%s'", value.vectorPtr->ToString() );
				break;

			case ev_float :
                file->Printf( "%f", *value.floatPtr );
				break;

			case ev_virtualfunction :
				file->Printf( "vtable[ %d ]", value.virtualFunction );
				break;

			default :
				file->Printf( "%d", *value.intPtr );
				break;
			}
		} else if ( settings.initialized == stackVariable ) {
			file->Printf( "stack[%d]", value.stackOffset );
		} else {
			file->Printf( "global[%d]", program.GetVarDefIndex( this ) );
		}
		break;
	}
}

void idVarDefName::AddDef( idVarDef *def ) {
	assert( def->Next() == NULL );
	def->SetName( this );
	def->SetNext( defs );
	defs = def;
}

void idVarDefName::RemoveDef( idVarDef *def ) {
	if ( defs == def ) {
		defs = def->Next();
	} else {
		for ( idVarDef* d = defs; d->Next() != NULL; d = d->Next() ) {
			if ( d->Next() == def ) {
				d->SetNext( def->Next() );
				break;
			}
		}
	}
	def->SetNext( NULL );
	def->SetName( NULL );
}

idTypeDef *idProgram::AllocType( idTypeDef &type ) {
	idTypeDef* newtype = typeDefAllocator.Alloc();
	*newtype = type;

	int index = types.Append( newtype );

	AddToHash( newtype, index );

	return newtype;
}

idTypeDef *idProgram::AllocType( etype_t etype, idVarDef *edef, const char *ename, int esize, idTypeDef *aux ) {
	idTypeDef *newtype;

	newtype	= typeDefAllocator.Alloc();
	newtype->Init( etype, edef, ename, esize, aux );
	int index = types.Append( newtype );

	AddToHash( newtype, index );

	return newtype;
}

bool idProgram::RemoveFromHash( idTypeDef* type ) {
	int key = typeHash.GenerateKey( type->Name() );

	for ( int index = typeHash.First( key ); index != -1; index = typeHash.Next( index ) ) {
		if ( types[ index ] != type ) {
			continue;
		}

		typeHash.Remove( key, index );
		return true;
	}

	return false;
}

void idProgram::AddToHash( idTypeDef* type, int index ) {
	if ( index == -1 ) {
		for ( int i = 0; i < types.Num(); i++ ) {
			if ( types[ i ] != type ) {
				continue;
			}

			index = i;
			break;
		}
	}

	if ( index != -1 ) {
		type->SetProgram( this );
		int key = typeHash.GenerateKey( type->Name() );
		typeHash.Add( key, index );
	}
}

idTypeDef *idProgram::GetType( idTypeDef &type, bool allocate ) {

	int key = typeHash.GenerateKey( type.Name() );
	for ( int index = typeHash.First( key ); index != -1; index = typeHash.Next( index ) ) {

		if ( types[ index ]->MatchesType( type ) && !idStr::Cmp( types[ index ]->Name(), type.Name() ) ) {
			return types[ index ];
		}
	}

	if ( !allocate ) {
		return NULL;
	}

	return AllocType( type );
}

idTypeDef *idProgram::FindType( const char *name ) {
	idTypeDef	*check;
	int			i;

	for( i = types.Num() - 1; i >= 0; i-- ) {
		check = types[ i ];
		if ( !idStr::Cmp( check->Name(), name ) ) {
			return check;
		}
	}

	return NULL;
}

idVarDef *idProgram::GetDefList( const char *name ) const {
	int i, hash;

	hash = varDefNameHash.GenerateKey( name, true );
	for ( i = varDefNameHash.First( hash ); i != -1; i = varDefNameHash.Next( i ) ) {
		if ( idStr::Cmp( varDefNames[i]->Name(), name ) == 0 ) {
			return varDefNames[i]->GetDefs();
		}
	}
	return NULL;
}

void idProgram::AddDefToNameList( idVarDef *def, const char *name ) {
	int i, hash;

	hash = varDefNameHash.GenerateKey( name, true );
	for ( i = varDefNameHash.First( hash ); i != -1; i = varDefNameHash.Next( i ) ) {
		if ( idStr::Cmp( varDefNames[i]->Name(), name ) == 0 ) {
			break;
		}
	}
	if ( i == -1 ) {
		idVarDefName* varDefName = varDefNameAllocator.Alloc();
		varDefName->Init( name );
		i = varDefNames.Append( varDefName );
		varDefNameHash.Add( hash, i );
	}
	varDefNames[i]->AddDef( def );
}

idVarDef *idProgram::AllocDef( idTypeDef *type, const char *name, idVarDef *scope ) {
	idVarDef	*def;
	idStr		element;
	idVarDef	*def_x;
	idVarDef	*def_y;
	idVarDef	*def_z;

	def = varDefAllocator.Alloc();
	def->Init( type );
	def->scope		= scope;
	def->numUsers	= 1;
	varDefs.Alloc() = def;

	AddDefToNameList( def, name );

	if ( ( type->Type() == ev_vector ) || ( ( type->Type() == ev_field ) && ( type->FieldType()->Type() == ev_vector ) ) ) {

		if ( !idStr::Cmp( name, RESULT_STRING ) ) {

			assert( scope->Type() == ev_function );
			def->value.stackOffset	= scope->value.functionPtr->locals;
			def->settings.initialized		= idVarDef::stackVariable;
			scope->value.functionPtr->locals += type->Size();
		} else if ( scope->TypeDef()->Inherits( &type_object ) ) {
			idTypeDef	newtype( ev_field, NULL, "float field", 0, &type_float );
			idTypeDef	*type = GetType( newtype, true );

			def->value.ptrOffset = scope->TypeDef()->Size();

			sprintf( element, "%s_x", def->Name() );
			def_x = AllocDef( type, element, scope );

			sprintf( element, "%s_y", def->Name() );
			def_y = AllocDef( type, element, scope );
			def_y->value.ptrOffset = def_x->value.ptrOffset + type_float.Size();

			sprintf( element, "%s_z", def->Name() );
			def_z = AllocDef( type, element, scope );
			def_z->value.ptrOffset = def_y->value.ptrOffset + type_float.Size();
		} else {

			sprintf( element, "%s_x", def->Name() );
			def_x = AllocDef( &type_float, element, scope );

			sprintf( element, "%s_y", def->Name() );
			def_y = AllocDef( &type_float, element, scope );

			sprintf( element, "%s_z", def->Name() );
			def_z = AllocDef( &type_float, element, scope );

			def->value					= def_x->value;
			def->settings.initialized	= def_x->settings.initialized;
			def->settings.isReturn		= def_x->settings.isReturn;
		}
	} else if ( scope->TypeDef()->Inherits( &type_object ) ) {

		def->value.ptrOffset = scope->TypeDef()->Size();
	} else if ( scope->Type() == ev_function ) {

		def->value.stackOffset			= scope->value.functionPtr->locals;
		def->settings.initialized		= idVarDef::stackVariable;

		if ( type->Inherits( &type_object ) ) {

			scope->value.functionPtr->locals += type_object.Size();
		} else {
			scope->value.functionPtr->locals += type->Size();
		}
	} else {

		int size;
		if ( def->TypeDef()->Inherits( &type_object ) ) {
			size = type_object.Size();
		} else {
			size = def->TypeDef()->Size();
		}
		def->value.bytePtr = &variables[ numVariables ];
		numVariables += size;
		if ( numVariables > sizeof( variables ) ) {
			throw idCompileError( va( "Exceeded global memory size (%zu bytes)", sizeof( variables ) ) );
		}

		memset( def->value.bytePtr, 0, size );
	}

	return def;
}

idVarDef *idProgram::GetDef( const idTypeDef *type, const char *name, const idVarDef *scope ) const {
	idVarDef		*def;
	idVarDef		*bestDef;
	int				bestDepth;
	int				depth;

	bestDepth = 0;
	bestDef = NULL;
	for( def = GetDefList( name ); def != NULL; def = def->Next() ) {
		if ( type && ( def->Type() == ev_function ) ) {
			if ( def->value.functionPtr->virtualIndex != -1 ) {
				continue;
			}
		}

		if ( def->scope->Type() == ev_namespace ) {
			depth = def->DepthOfScope( scope );
			if ( !depth ) {

				continue;
			}
		} else if ( def->scope != scope ) {

			continue;
		} else {
			depth = 1;
		}

		if ( !bestDef || ( depth < bestDepth ) ) {
			bestDepth = depth;
			bestDef = def;
		}
	}

	if ( bestDef && type && ( bestDef->TypeDef() != type ) ) {
		throw idCompileError( va( "Type mismatch on redeclaration of %s", name ) );
	}

	return bestDef;
}

void idProgram::FreeDef( idVarDef *def, const idVarDef *scope ) {
	if ( def->Type() == ev_vector ) {
		idVarDef* e;

		e = GetDef( NULL, va( "%s_x", def->Name() ), scope );
		if ( e ) {
			FreeDef( e, scope );
		}

		e = GetDef( NULL, va( "%s_y", def->Name() ), scope );
		if ( e ) {
			FreeDef( e, scope );
		}

		e = GetDef( NULL, va( "%s_z", def->Name() ), scope );
		if ( e ) {
			FreeDef( e, scope );
		}
	}

	if ( def->settings.isReturn ) {
		GetScopeReturn( def->scope ).returns.Remove( def );
	}

	varDefs.Remove( def );

	def->Clear();
	varDefAllocator.Free( def );
}

scopeReturn_t& idProgram::GetScopeReturn( idVarDef* scope ) {
	int key = scopeReturnsHash.GenerateKey( static_cast< int >( reinterpret_cast< intptr_t >( scope ) >> 3 ), 0 );

	for ( int index = scopeReturnsHash.First( key ); index != -1; index = scopeReturnsHash.Next( index ) ) {
		if ( scopeReturns[ index ].scope != scope ) {
			continue;
		}

		return scopeReturns[ index ];
	}

	scopeReturnsHash.Add( key, scopeReturns.Num() );

	scopeReturn_t& r = scopeReturns.Alloc();
	r.scope = scope;
	return r;
}

idVarDef *idProgram::FindFreeResultDef( idTypeDef *type, idVarDef *scope, const idVarDef *a, const idVarDef *b ) {
	scopeReturn_t& r = GetScopeReturn( scope );

	for ( int i = 0; i < r.returns.Num(); i++ ) {
		idVarDef* def = r.returns[ i ];

		if ( def == a || def == b ) {
			continue;
		}
		if ( def->TypeDef() != type ) {
			continue;
		}
		if ( def->numUsers <= 1 ) {
			continue;
		}
		return def;
	}

	idVarDef* newResultDef = AllocDef( type, RESULT_STRING, scope );
	newResultDef->settings.isReturn = true;

	r.returns.Alloc() = newResultDef;
	return newResultDef;
}

function_t* idProgram::FindFunctionInternal( const char *name ) const {
	int			start;
	int			pos;
	idVarDef	*namespaceDef;
	idVarDef	*def;

	assert( name );

	idStr fullname = name;
	start = 0;
	namespaceDef = &def_namespace;
	do {
		pos = fullname.Find( "::", true, start );
		if ( pos < 0 ) {
			break;
		}

		idStr namespaceName = fullname.Mid( start, pos - start );
		def = GetDef( NULL, namespaceName, namespaceDef );
		if ( !def ) {

			return NULL;
		}
		namespaceDef = def;

		start = pos + 2;
	} while( def->Type() == ev_namespace );

	idStr funcName = fullname.Right( fullname.Length() - start );
	def = GetDef( NULL, funcName, namespaceDef );
	if ( !def ) {

		return NULL;
	}

	if ( ( def->Type() == ev_function ) && ( def->value.functionPtr->eventdef == NULL ) ) {
		return def->value.functionPtr;
	}

	return NULL;
}

function_t* idProgram::FindFunctionInternal( const char *name, const idTypeDef *type ) const {
	const idVarDef	*tdef;
	const idVarDef	*def;

	def = NULL;
	for( tdef = type->def; tdef != &def_object; tdef = tdef->TypeDef()->SuperClass()->def ) {
		def = GetDef( NULL, name, tdef );
		if ( def ) {
			if ( def->Type() == ev_function ) {
				if ( def->value.functionPtr->virtualIndex != -1 ) {
					continue;
				}
				return def->value.functionPtr;
			} else {
				return NULL;
			}
		}
	}

	return NULL;
}

function_t* idProgram::FindFunctionLocal( const char *name, const idTypeDef *type ) const {

	const idVarDef* def = GetDef( NULL, name, type->def );
	if ( def ) {
		if ( def->Type() == ev_function ) {
			return def->value.functionPtr;
		} else {
			return NULL;
		}
	}

	return NULL;
}

int idProgram::MatchesVirtualFunction( const idTypeDef& match ) const {
	int i;

	for ( i = 0; i < globalVirtualFunctions.Num(); i++ ) {
		const function_t* function = globalVirtualFunctions[ i ];

		const idTypeDef& other = *function->def->TypeDef();

		if ( idStr::Cmp( match.Name(), other.Name() ) ) {
			continue;
		}

		if ( ( other.Type() != match.Type() ) || ( other.ReturnType() != match.ReturnType() ) ) {
			continue;
		}

		if ( ( other.NumParameters() + 1 ) != match.NumParameters() ) {
			continue;
		}

		int j;
		for( j = 1; j < match.NumParameters(); j++ ) {
			if ( other.GetParmType( j - 1 ) != match.GetParmType( j ) ) {
				continue;
			}
		}

		return i;
	}

	return -1;
}

function_t &idProgram::AllocVirtualFunction( idVarDef *def ) {
	if ( functions.Num() >= functions.Max() ) {
		throw idCompileError( va( "Exceeded maximum allowed number of functions (%d)", functions.Max() ) );
	}

	function_t &func	= *functions.Alloc();
	func.eventdef		= NULL;
	func.def			= def;
	func.type			= def->TypeDef();
	func.firstStatement	= 0;
	func.numStatements	= 0;
	func.parmTotal		= 0;
	func.locals			= 0;
	func.filenum		= filenum;
	func.parmSize.SetGranularity( 1 );
	func.SetName( def->GlobalName() );
	func.virtualIndex	= globalVirtualFunctions.Append( &func );

	def->SetFunction( &func );

	return func;
}

function_t &idProgram::AllocFunction( idVarDef *def ) {
	if ( functions.Num() >= functions.Max() ) {
		throw idCompileError( va( "Exceeded maximum allowed number of functions (%d)", functions.Max() ) );
	}

	function_t &func	= *functions.Alloc();
	func.eventdef		= NULL;
	func.def			= def;
	func.type			= def->TypeDef();
	func.firstStatement	= 0;
	func.numStatements	= 0;
	func.parmTotal		= 0;
	func.locals			= 0;
	func.filenum		= filenum;
	func.parmSize.SetGranularity( 1 );
	func.SetName( def->GlobalName() );
	func.virtualIndex	= -1;

	def->SetFunction( &func );

	return func;
}

statement_t *idProgram::AllocStatement( void ) {
	if ( statements.Num() >= statements.Max() ) {
		throw idCompileError( va( "Exceeded maximum allowed number of statements (%d)", statements.Max() ) );
	}
	return statements.Alloc();
}

void idProgram::BeginCompilation( void ) {
	statement_t	*statement;

	FreeData();

	types.SetGranularity( 2048 );
	varDefs.SetGranularity( 4096 );
	varDefNames.SetGranularity( 2048 );
	scopeReturns.SetGranularity( 128 );
	scopeReturnsHash.SetGranularity( 128 );

	scopeReturns.Clear();
	scopeReturnsHash.Clear();

	try {

		statement = AllocStatement();
		statement->linenumber	= 0;
		statement->file 		= 0;
		statement->op			= OP_RETURN;
		statement->a			= NULL;
		statement->b			= NULL;
		statement->c			= NULL;

		returnDef = AllocDef( &type_vector, "<RETURN>", &def_namespace );

		returnStringDef = AllocDef( &type_string, "<RETURN>", &def_namespace );

		sysDef = AllocDef( &type_void, "sys", &def_namespace );
	}

	catch( idCompileError &err ) {
		gameLocal.Error( "%s", err.error );
	}
}

void idProgram::DisassembleStatement( idFile *file, int instructionPointer ) const {
	opcode_t			*op;
	const statement_t	*statement;

	statement = &statements[ instructionPointer ];
	op = &idCompiler::opcodes[ statement->op ];
	file->Printf( "%20s(%d):\t%6d: %15s\t", fileList[ statement->file ].c_str(), statement->linenumber, instructionPointer, op->opname );

	if ( statement->a ) {
		file->Printf( "\ta: " );
		statement->a->PrintInfo( *this, file, instructionPointer );
	}

	if ( statement->b ) {
		file->Printf( "\tb: " );
		statement->b->PrintInfo( *this, file, instructionPointer );
	}

	if ( statement->c ) {
		file->Printf( "\tc: " );
		statement->c->PrintInfo( *this, file, instructionPointer );
	}

	file->Printf( "\n" );
}

void idProgram::Disassemble( void ) const {
	int					i;
	int					instructionPointer;
	const function_t	*func;
	idFile				*file;

	file = fileSystem->OpenFileWrite( "script/etqw_disasm.txt" );

	for( i = 0; i < functions.Num(); i++ ) {
		func = &functions[ i ];
		if ( func->eventdef ) {

			continue;
		}

		file->Printf( "\nfunction %s() %d stack used, %d parms, %d locals {\n", func->Name(), func->locals, func->parmTotal, func->locals - func->parmTotal );

		for( instructionPointer = 0; instructionPointer < func->numStatements; instructionPointer++ ) {
			DisassembleStatement( file, func->firstStatement + instructionPointer );
		}

		file->Printf( "}\n" );
	}

	fileSystem->CloseFile( file );
}

void idProgram::FinishCompilation( void ) {
	compiled = true;

	types.Condense();
	varDefs.Condense();
	varDefNames.Condense();

	variableDefaults.Clear();
	variableDefaults.SetNum( numVariables );

	for( int i = 0; i < numVariables; i++ ) {
		variableDefaults[ i ] = variables[ i ];
	}

	scopeReturns.Clear();
	scopeReturnsHash.Clear();
}

void idProgram::CompileStats( void ) {
	size_t	memused;
	size_t	memallocated;
	size_t	stringspace;
	size_t funcMem;
	int	i;

	gameLocal.DPrintf( "---------- Compile stats ----------\n" );
	gameLocal.DPrintf( "Files loaded:\n" );

	stringspace = 0;
	for ( i = 0; i < fileList.Num(); i++ ) {
		gameLocal.DPrintf( "   %s\n", fileList[ i ].c_str() );
		stringspace += fileList[ i ].Allocated();
	}
	stringspace += fileList.Size();

	memused = varDefAllocator.GetTotalCount() * sizeof( idVarDef );
	memused = varDefNameAllocator.GetTotalCount() * sizeof( idVarDefName );
	memused += typeDefAllocator.GetTotalCount() * sizeof( idTypeDef );
	memused += stringspace;

	for ( i = 0; i < types.Num(); i++ ) {
		memused += types[ i ]->Allocated();
	}

	funcMem = functions.MemoryUsed();
	for ( i = 0; i < functions.Num(); i++ ) {
		funcMem += functions[ i ].Allocated();
	}

	memallocated = funcMem + memused + sizeof( idProgram );

	memused += statements.MemoryUsed();
	memused += functions.MemoryUsed();
	memused += sizeof( variables );

	gameLocal.DPrintf( "\nMemory usage:\n" );
	gameLocal.DPrintf( "     Strings: %d, %zu bytes\n", fileList.Num(), stringspace );
	gameLocal.DPrintf( "  Statements: %d, %zu bytes\n", statements.Num(), statements.MemoryUsed() );
	gameLocal.DPrintf( "   Functions: %d, %zu bytes\n", functions.Num(), funcMem );
	gameLocal.DPrintf( "   Variables: %d bytes\n", numVariables );
	gameLocal.DPrintf( "    Mem used: %zu bytes\n", memused );
	gameLocal.DPrintf( " Static data: %zu bytes\n", sizeof( idProgram ) );
	gameLocal.DPrintf( "   Allocated: %zu bytes\n", memallocated );
	gameLocal.DPrintf( " Thread size: %zu bytes\n\n", sizeof( idThread ) );
}

idCVar g_etqwDisasm( "g_etqwDisasm", "0", CVAR_GAME | CVAR_BOOL, "disassemble the ETQW scripts into script/etqw_disasm.txt after compiling" );
idCVar g_etqwShowCompileStats( "g_etqwShowCompileStats", "0", CVAR_BOOL | CVAR_GAME, "sets whether to show stats at the end of compilation or not" );

bool idProgram::CompileText( const char *source, const char *text ) {
	idCompiler	compiler( this );
	int			i;
	idVarDef	*def;

	filenum = GetFilenum( source );

	try {
		compiler.CompileFile( text, filename );

		for( i = 0; i < varDefs.Num(); i++ ) {
			def = varDefs[ i ];
			if ( ( def->Type() == ev_function ) && ( ( def->scope->Type() == ev_namespace ) || def->scope->TypeDef()->Inherits( &type_object ) ) ) {
				if ( ( def->value.functionPtr->virtualIndex == -1 ) && ( !def->value.functionPtr->eventdef && !def->value.functionPtr->firstStatement ) ) {
					throw idCompileError( va( "function %s was not defined", def->GlobalName() ) );
				}
			}
		}
	}

	catch( idCompileError &err ) {
		gameLocal.Error( "%s", err.error );
	};

	defaultType = FindType( "default" );

	if ( g_etqwShowCompileStats.GetBool() ) {
		CompileStats();
	}

	return true;
}

void idProgram::CompileFile( const char* filename ) {
	char *src;
	bool result;

	if ( fileSystem->ReadFile( filename, ( void ** )&src, NULL ) < 0 ) {
		gameLocal.Error( "Couldn't load %s", filename );
	}

	result = CompileText( filename, src );

	fileSystem->FreeFile( src );

	if ( g_etqwDisasm.GetBool() ) {
		Disassemble();
	}

	if ( !result ) {
		gameLocal.Error( "Compile failed in file %s.", filename );
	}
}

int idProgram::GetVarDefIndex( const idVarDef* varDef ) const {
	for ( int i = 0; i < varDefs.Num(); i++ ) {
		if ( varDefs[ i ] == varDef ) {
			return i;
		}
	}
	return -1;
}

struct etqwVariableCache_t {
	int								offset;
	etype_t							etype;
};

static idHashTable< etqwVariableCache_t >	variableCache;

void idProgram::FreeData( void ) {

	functionCache.Clear();
	variableCache.Clear();
	varDefs.Clear();
	varDefNames.Clear();
	varDefNameHash.Free();
	varDefAllocator.Shutdown();
	varDefNameAllocator.Shutdown();

	returnDef		= NULL;
	returnStringDef = NULL;
	sysDef			= NULL;

	types.Clear();
	typeHash.Free();
	typeDefAllocator.Shutdown();

	filenum = 0;

	numVariables = 0;
	memset( variables, 0, sizeof( variables ) );

	for( int i = 0; i < functions.Num(); i++ ) {
		functions[ i ].Clear();
	}

	FreeScriptObjects();

	idThread::Restart();

	filename.Clear();
	fileList.Clear();
	statements.Clear();
	globalVirtualFunctions.Clear();
	functions.Clear();

	filename = "";

	compiled = false;

	for ( int i = 0; i < MAX_SCRIPT_STACK_SIZE_COUNT; i++ ) {
		freeStacks[ i ].DeleteContents( true );
	}
}

void idProgram::Startup( const char* defaultScript ) {
	compiled = false;

	gameLocal.Printf( "Initializing scripts\n" );

	idThread::Restart();

	BeginCompilation();

	CompileFile( defaultScript );

	FinishCompilation();
}

void idProgram::Restart( void ) {
	idThread::Restart();

	functionCache.Clear();
	variableCache.Clear();

	for( int i = 0; i < types.Num(); i++ ) {
		typeDefAllocator.Free( types[ i ] );
	}
	types.SetNum( 0, false );
	typeHash.Clear();

	for( int i = 0; i < varDefs.Num(); i++ ) {
		varDefs[ i ]->Clear();
		varDefAllocator.Free( varDefs[ i ] );
	}
	varDefs.SetNum( 0, false );

	for( int i = 0; i < functions.Num(); i++ ) {
		functions[ i ].Clear();
	}
	functions.SetNum( 0	);

	statements.SetNum( 0 );
	fileList.SetNum( 0, false );
	filename.Clear();

	numVariables = variableDefaults.Num();
	for( int  i = 0; i < numVariables; i++ ) {
		variables[ i ] = variableDefaults[ i ];
	}
}

int idProgram::GetFilenum( const char *name ) {
	if ( filename == name ) {
		return filenum;
	}

	filenum = fileList.AddUnique( name );
	filename = name;

	return filenum;
}

idProgram::idProgram() {
	compiled = false;
}

idProgram::~idProgram() {
	FreeData();
}

void idProgram::ReturnEntityInternal( idEntity* ent ) {
	ReturnObjectInternal( ent ? ent->GetEtqwScriptObject() : NULL );
}

void idProgram::ReturnObjectInternal( idScriptObject* object ) {
	*returnDef->value.objectId = object ? object->GetHandle() : 0;
}

bool idProgram::Init( void ) {
	Startup( "script/main.script" );
	return true;
}

void idProgram::Shutdown( void ) {
	FreeData();
}

sdProgramThread* idProgram::CreateThread( void ) {
	idThread* thread = idThread::AllocThread();
	return thread;
}

sdProgramThread* idProgram::CreateThread( const sdScriptHelper& h ) {
	const function_t* function = reinterpret_cast< const function_t* >( h.GetFunction() );

	if ( function->parmTotal != h.GetSize() ) {
		gameLocal.Warning( "idProgram::CreateThread Function '%s' Called With Incorrect Number Of Arguments", function->GetName() );
		assert( false );
		return NULL;
	}

	idThread* thread = reinterpret_cast< idThread* >( CreateThread() );

	thread->ManualDelete();
	thread->ManualControl();

	thread->GetInterpreter().PushParm( h.GetObject()->GetHandle() );

	const sdScriptHelper::parmsList_t& args = h.GetArgs();
	for ( int i = 0; i < args.Num(); i++ ) {
		if ( args[ i ].string ) {
			thread->GetInterpreter().PushParm( args[ i ].string );
		} else {
			thread->GetInterpreter().PushParm( args[ i ].integer );
		}
	}

	thread->GetInterpreter().EnterFunction( function, false );

	return thread;
}

void idProgram::FreeThread( sdProgramThread* thread ) {
	idThread::FreeThread( ( idThread* )thread );
}

const sdProgram::sdFunction* idProgram::FindFunction( const char* name ) {
	return FindFunctionInternal( name );
}

const sdProgram::sdFunction* idProgram::FindFunction( const char* name, const sdProgram::sdTypeObject* object ) {
	const idTypeDef* type = reinterpret_cast< const idProgramTypeObject* >( object )->GetType();
	const char* key = va( "%p %s", static_cast< const void* >( type ), name );
	function_t** cached;
	if ( functionCache.Get( key, &cached ) ) {
		return *cached;
	}
	function_t* func = FindFunctionInternal( name, type );
	functionCache.Set( key, func );
	return func;
}

void idProgram::KillThread( int number ) {
	idThread::KillThread( number );
}

void idProgram::KillThread( const char* name ) {
	idThread::KillThread( name );
}

sdProgramThread* idProgram::GetCurrentThread( void ) {
	return idThread::CurrentThread();
}

sdProgram::sdTypeObject* idProgram::AllocType( sdProgram::sdTypeObject* oldType, const char* typeName ) {
	idTypeDef* typeDef = FindType( typeName );
	if ( typeDef == NULL ) {
		FreeType( oldType );
		gameLocal.Warning( "idProgram::AllocType: Unknown type '%s'", typeName );
		return NULL;
	}

	return AllocType( oldType, typeDef );
}

void idProgram::FreeType( sdProgram::sdTypeObject* oldType ) {
	delete oldType;
}

sdProgram::sdTypeObject* idProgram::AllocType( sdProgram::sdTypeObject* oldType, const sdProgram::sdTypeInfo* typeInfo ) {
	idProgramTypeObject* oldT = reinterpret_cast< idProgramTypeObject* >( oldType );

	assert( typeInfo );

	const idTypeDef* typeDef = reinterpret_cast< const idTypeDef* >( typeInfo );
	if ( !typeDef->Inherits( &type_object ) ) {
		FreeType( oldType );
		gameLocal.Warning( "idProgram::AllocType: Can't create object of type '%s'.  Must be an object type.", typeDef->Name() );
		return NULL;
	}

	idProgramTypeObject* newT = NULL;

	if ( oldT != NULL ) {
		if ( typeDef == oldT->GetType() ) {
			newT = oldT;
		} else {
			FreeType( oldType );
		}
	}

	if ( newT == NULL ) {
		newT = new idProgramTypeObject( typeDef );
	}

	newT->Clear();

	return newT;
}

const sdProgram::sdTypeInfo* idProgram::FindTypeInfo( const char *name ) {
	return FindType( name );
}

int idProgram::GetNumClasses( void ) const {
	int count = 0;
	for ( int i = 0; i < types.Num(); i++ ) {
		if ( types[ i ]->Type() == ev_object ) {
			count++;
		}
	}
	return count;
}

const sdProgram::sdTypeInfo* idProgram::GetClass( int index ) const {
	int count = 0;
	for ( int i = 0; i < types.Num(); i++ ) {
		if ( types[ i ]->Type() == ev_object ) {
			if ( count == index ) {
				return types[ i ];
			}
			count++;
		}
	}
	return NULL;
}

void idProgram::PruneThreads( void ) {
	idThread::PruneThreads();
}

byte* idProgram::AllocStack( int size ) {
	assert( ( ( size % 1024 ) == 0 ) && size <= 6144 );

	const int index = ( size / 1024 ) - 1;

	int num = freeStacks[ index ].Num();
	if ( num > 0 ) {
		byte* stack = freeStacks[ index ][ num - 1 ];
		freeStacks[ index ].SetNum( num - 1, false );
		return stack;
	}

	return new byte[ size ];
}

void idProgram::FreeStack( byte* stack, int size ) {
	if ( stack == NULL ) {
		return;
	}

	assert( ( ( size % 1024 ) == 0 ) && size <= 6144 );

	const int index = ( size / 1024 ) - 1;

	freeStacks[ index ].Alloc() = stack;
}

bool idProgram::OnError( const char* text ) {
	idThread* thread = idThread::CurrentThread();
	if ( thread == NULL ) {
		return false;
	}

	thread->Error( text );
	return true;
}

etype_t idProgramTypeObject::GetVariable( const char *name, byte** _data ) const {
	*_data = NULL;

	const char* key = va( "%p %s", static_cast< const void* >( type ), name );
	etqwVariableCache_t* cached;
	if ( variableCache.Get( key, &cached ) ) {
		if ( cached->etype != ev_error ) {
			*_data = &data[ cached->offset ];
		}
		return cached->etype;
	}
	etqwVariableCache_t entry;
	entry.etype = FindVariable( name, entry.offset );
	variableCache.Set( key, entry );
	if ( entry.etype != ev_error ) {
		*_data = &data[ entry.offset ];
	}
	return entry.etype;
}

etype_t idProgramTypeObject::FindVariable( const char *name, int& offset ) const {
	offset = 0;

	const idTypeDef* t = type;
	do {
		int pos;
		if ( t->SuperClass() != &type_object ) {
			pos = t->SuperClass()->Size();
		} else {
			pos = 0;
		}
		for( int i = 0; i < t->NumParameters(); i++ ) {
			const idTypeDef* parm = t->GetParmType( i );
			if ( !strcmp( t->GetParmName( i ), name ) ) {
				offset = pos;
				return parm->FieldType()->Type();
			}

			if ( parm->FieldType()->Inherits( &type_object ) ) {
				pos += type_object.Size();
			} else {
				pos += parm->FieldType()->Size();
			}
		}
		t = t->SuperClass();
	} while( t && ( t != &type_object ) );

	return ev_error;
}

bool idProgramTypeObject::ValidateCall( const sdProgram::sdFunction* func ) const {
	const function_t* f = reinterpret_cast< const function_t* >( func );

	return type->Inherits( f->type->GetParmType( 0 ) );
}

}
