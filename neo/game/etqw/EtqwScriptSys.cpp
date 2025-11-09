#include "sys/platform.h"
#include "framework/DeclEntityDef.h"
#include "framework/DeclTable.h"
#include "framework/async/NetworkSystem.h"
#include "Game_local.h"
#include "Entity.h"
#include "Player.h"

#include "etqw/EtqwScriptSys.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/EtqwBots.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_Thread.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Program.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgBool;
using etqwScript::EventArgString;
using etqwScript::EventArgVector;
using etqwScript::EventArgEntity;

static idStrList	locStrings;
static float		cachedRoots[ 2 ];

static idAngles ArgAngles( const intptr_t* args, int i ) {
	const idVec3& v = EventArgVector( args, i );
	return idAngles( v[ 0 ], v[ 1 ], v[ 2 ] );
}

CLASS_DECLARATION( idClass, etqwCVarWrapper )
END_CLASS

static idList< etqwCVarWrapper* > cvarWrappers;

etqwCVarWrapper::etqwCVarWrapper( void ) {
	cvar = NULL;
	scriptObject = NULL;
	callbackFunction = NULL;
}

etqwCVarWrapper::~etqwCVarWrapper( void ) {
	if ( etqwScript::gameProgram != NULL ) {
		etqwScript::gameProgram->FreeScriptObject( scriptObject );
	}
}

void etqwCVarWrapper::Init( const char* cvarName, const char* defaultValue ) {
	cvar = cvarSystem->Find( cvarName );
	if ( cvar == NULL ) {
		cvarSystem->SetCVarString( cvarName, defaultValue, CVAR_GAME );
		cvar = cvarSystem->Find( cvarName );
		if ( cvar == NULL ) {
			gameLocal.Error( "etqwCVarWrapper::Init failed to create cvar '%s'", cvarName );
		}
	}
	scriptObject = etqwScript::gameProgram->AllocScriptObject( this, "cvar" );
}

void etqwCVarWrapper::SetCallback( const char* callback ) {
	callbackFunction = etqwScript::gameProgram->FindFunction( callback );
	if ( callbackFunction == NULL ) {
		gameLocal.Warning( "etqwCVarWrapper::SetCallback failed to find callback '%s'", callback );
		return;
	}
	lastValue = cvar->GetString();
}

void etqwCVarWrapper::CheckCallback( void ) {
	if ( callbackFunction == NULL || lastValue.Cmp( cvar->GetString() ) == 0 ) {
		return;
	}
	lastValue = cvar->GetString();
	Etqw_CallFrameCommand( callbackFunction );
}

void Etqw_ScriptSysThink( void ) {
	for ( int i = 0; i < cvarWrappers.Num(); i++ ) {
		cvarWrappers[ i ]->CheckCallback();
	}
}

void Etqw_ScriptStatsClear( void );

void Etqw_ScriptSysShutdown( void ) {
	Etqw_ScriptStatsClear();
	cvarWrappers.DeleteContents( true );
	locStrings.Clear();
}

void Etqw_CallFrameCommand( const sdProgram::sdFunction* function ) {
	etqwScript::sdProgramThread* thread = etqwScript::gameProgram->CreateThread();
	thread->SetName( function->GetName() );
	thread->CallFunction( function );
	thread->DelayedStart( 0 );
}

int Etqw_LocStrHandle( const char* name ) {
	int index = locStrings.FindIndex( name );
	if ( index < 0 ) {
		index = locStrings.Append( name );
	}
	return index;
}

int Etqw_LocStrCount( void ) {
	return locStrings.Num();
}

const char* Etqw_LocStrName( int handle ) {
	if ( handle < 0 || handle >= locStrings.Num() ) {
		return "";
	}
	return locStrings[ handle ];
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, getFloatValue ) {
	sdProgram::ReturnFloat( self->GetCVar()->GetFloat() );
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, getStringValue ) {
	sdProgram::ReturnString( self->GetCVar()->GetString() );
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, getVectorValue ) {
	idVec3 value( vec3_zero );
	sscanf( self->GetCVar()->GetString(), "%f %f %f", &value.x, &value.y, &value.z );
	sdProgram::ReturnVector( value );
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, getIntValue ) {
	sdProgram::ReturnInteger( self->GetCVar()->GetInteger() );
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, getBoolValue ) {
	sdProgram::ReturnBoolean( self->GetCVar()->GetBool() );
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, setFloatValue ) {
	self->GetCVar()->SetFloat( EventArgFloat( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, setStringValue ) {
	self->GetCVar()->SetString( EventArgString( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, setVectorValue ) {
	const idVec3& v = EventArgVector( args, 0 );
	self->GetCVar()->SetString( va( "%f %f %f", v.x, v.y, v.z ) );
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, setIntValue ) {
	self->GetCVar()->SetInteger( EventArgInt( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, setBoolValue ) {
	self->GetCVar()->SetBool( EventArgBool( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwCVarWrapper, setCallback ) {
	self->SetCallback( EventArgString( args, 0 ) );
}

ETQW_SYS_EVENT( terminate ) {
	etqwScript::gameProgram->KillThread( EventArgInt( args, 0 ) );
}

ETQW_SYS_EVENT( wait ) {
	thread->Wait( EventArgFloat( args, 0 ) );
}

ETQW_SYS_EVENT( waitFrame ) {
	thread->WaitFrame();
}

ETQW_SYS_EVENT( print ) {
	gameLocal.Printf( "%s", EventArgString( args, 0 ) );
}

ETQW_SYS_EVENT( println ) {
	gameLocal.Printf( "%s\n", EventArgString( args, 0 ) );
}

ETQW_SYS_EVENT( stackTrace ) {
	thread->StackTrace();
}

ETQW_SYS_EVENT( assert ) {
	if ( !EventArgBool( args, 0 ) ) {
		thread->Assert();
	}
}

ETQW_SYS_EVENT( random ) {
	sdProgram::ReturnFloat( EventArgFloat( args, 0 ) * gameLocal.random.RandomFloat() );
}

ETQW_SYS_EVENT( getTime ) {
	sdProgram::ReturnFloat( MS2SEC( gameLocal.time ) );
}

ETQW_SYS_EVENT( killThread ) {
	etqwScript::gameProgram->KillThread( EventArgString( args, 0 ) );
}

ETQW_SYS_EVENT( threadName ) {
	thread->SetName( EventArgString( args, 0 ) );
}

ETQW_SYS_EVENT( angToForward ) {
	sdProgram::ReturnVector( ArgAngles( args, 0 ).ToForward() );
}

ETQW_SYS_EVENT( angToRight ) {
	idVec3 vec;
	ArgAngles( args, 0 ).ToVectors( NULL, &vec );
	sdProgram::ReturnVector( vec );
}

ETQW_SYS_EVENT( angToUp ) {
	idVec3 vec;
	ArgAngles( args, 0 ).ToVectors( NULL, NULL, &vec );
	sdProgram::ReturnVector( vec );
}

ETQW_SYS_EVENT( sin ) {
	sdProgram::ReturnFloat( idMath::Sin( DEG2RAD( EventArgFloat( args, 0 ) ) ) );
}

ETQW_SYS_EVENT( cos ) {
	sdProgram::ReturnFloat( idMath::Cos( DEG2RAD( EventArgFloat( args, 0 ) ) ) );
}

ETQW_SYS_EVENT( getRoot ) {
	sdProgram::ReturnFloat( cachedRoots[ EventArgInt( args, 0 ) == 0 ? 0 : 1 ] );
}

ETQW_SYS_EVENT( solveRoots ) {
	float a = EventArgFloat( args, 0 );
	float b = EventArgFloat( args, 1 );
	float c = EventArgFloat( args, 2 );
	float d = Square( b ) - ( 4 * a * c );
	if ( d < 0 ) {
		sdProgram::ReturnInteger( 0 );
		return;
	}
	if ( d == 0 ) {
		cachedRoots[ 0 ] = -b / ( 2 * a );
		sdProgram::ReturnInteger( 1 );
		return;
	}
	d = idMath::Sqrt( d );
	float x = 1 / ( 2 * a );
	cachedRoots[ 0 ] = ( -b + d ) * x;
	cachedRoots[ 1 ] = ( -b - d ) * x;
	sdProgram::ReturnInteger( 2 );
}

ETQW_SYS_EVENT( atan ) {
	sdProgram::ReturnFloat( RAD2DEG( atan( EventArgFloat( args, 0 ) ) ) );
}

ETQW_SYS_EVENT( atan2 ) {
	sdProgram::ReturnFloat( RAD2DEG( atan2( EventArgFloat( args, 0 ), EventArgFloat( args, 1 ) ) ) );
}

ETQW_SYS_EVENT( acos ) {
	sdProgram::ReturnFloat( RAD2DEG( idMath::ACos( EventArgFloat( args, 0 ) ) ) );
}

ETQW_SYS_EVENT( asin ) {
	sdProgram::ReturnFloat( RAD2DEG( idMath::ASin( EventArgFloat( args, 0 ) ) ) );
}

ETQW_SYS_EVENT( angleNormalize180 ) {
	sdProgram::ReturnFloat( idMath::AngleNormalize180( EventArgFloat( args, 0 ) ) );
}

ETQW_SYS_EVENT( fabs ) {
	sdProgram::ReturnFloat( idMath::Fabs( EventArgFloat( args, 0 ) ) );
}

ETQW_SYS_EVENT( floor ) {
	sdProgram::ReturnFloat( idMath::Floor( EventArgFloat( args, 0 ) ) );
}

ETQW_SYS_EVENT( ceil ) {
	sdProgram::ReturnFloat( idMath::Ceil( EventArgFloat( args, 0 ) ) );
}

ETQW_SYS_EVENT( mod ) {
	int mod = EventArgInt( args, 1 );
	if ( mod == 0 ) {
		thread->Warning( "sys.mod by zero" );
		sdProgram::ReturnInteger( 0 );
		return;
	}
	sdProgram::ReturnInteger( EventArgInt( args, 0 ) % mod );
}

ETQW_SYS_EVENT( fmod ) {
	sdProgram::ReturnFloat( fmodf( EventArgFloat( args, 0 ), EventArgFloat( args, 1 ) ) );
}

ETQW_SYS_EVENT( sqrt ) {
	sdProgram::ReturnFloat( idMath::Sqrt( EventArgFloat( args, 0 ) ) );
}

ETQW_SYS_EVENT( vecNormalize ) {
	idVec3 n = EventArgVector( args, 0 );
	n.Normalize();
	sdProgram::ReturnVector( n );
}

ETQW_SYS_EVENT( vecLength ) {
	sdProgram::ReturnFloat( EventArgVector( args, 0 ).Length() );
}

ETQW_SYS_EVENT( vecLengthSquared ) {
	sdProgram::ReturnFloat( EventArgVector( args, 0 ).LengthSqr() );
}

ETQW_SYS_EVENT( crossProduct ) {
	sdProgram::ReturnVector( EventArgVector( args, 0 ).Cross( EventArgVector( args, 1 ) ) );
}

ETQW_SYS_EVENT( vecToAngles ) {
	idAngles ang = EventArgVector( args, 0 ).ToAngles();
	sdProgram::ReturnVector( idVec3( ang[ 0 ], ang[ 1 ], ang[ 2 ] ) );
}

ETQW_SYS_EVENT( rotateVecByAngles ) {
	sdProgram::ReturnVector( ArgAngles( args, 1 ).ToMat3() * EventArgVector( args, 0 ) );
}

ETQW_SYS_EVENT( rotateAngles ) {
	idMat3 m = ArgAngles( args, 0 ).ToMat3() * ArgAngles( args, 1 ).ToMat3();
	idAngles r = m.ToAngles();
	sdProgram::ReturnVector( idVec3( r.pitch, r.yaw, r.roll ) );
}

ETQW_SYS_EVENT( rotateVec ) {
	idVec3 axis = EventArgVector( args, 1 );
	axis.Normalize();
	idRotation rotation( vec3_origin, axis, EventArgFloat( args, 2 ) );
	sdProgram::ReturnVector( rotation.ToMat3() * EventArgVector( args, 0 ) );
}

ETQW_SYS_EVENT( warning ) {
	thread->Warning( "%s", EventArgString( args, 0 ) );
}

idCVar g_etqwScriptErrorsFatal( "g_etqwScriptErrorsFatal", "0", CVAR_GAME | CVAR_BOOL, "sys.error in an ETQW script ends the map like retail (0: it ends only the script thread)" );

ETQW_SYS_EVENT( error ) {
	if ( g_etqwScriptErrorsFatal.GetBool() ) {
		gameLocal.Error( "%s", EventArgString( args, 0 ) );
	}
	thread->Warning( "sys.error: %s", EventArgString( args, 0 ) );
	thread->StackTrace();
	thread->End();
}

ETQW_SYS_EVENT( strLength ) {
	sdProgram::ReturnInteger( idStr::Length( EventArgString( args, 0 ) ) );
}

ETQW_SYS_EVENT( strLeft ) {
	const char* string = EventArgString( args, 0 );
	int num = EventArgInt( args, 1 );
	if ( num < 0 ) {
		sdProgram::ReturnString( "" );
		return;
	}
	if ( idStr::Length( string ) < num ) {
		sdProgram::ReturnString( string );
		return;
	}
	idStr result( string, 0, num );
	sdProgram::ReturnString( result );
}

ETQW_SYS_EVENT( strRight ) {
	const char* string = EventArgString( args, 0 );
	int num = EventArgInt( args, 1 );
	if ( num < 0 ) {
		sdProgram::ReturnString( "" );
		return;
	}
	int len = idStr::Length( string );
	if ( len < num ) {
		sdProgram::ReturnString( string );
		return;
	}
	sdProgram::ReturnString( string + len - num );
}

ETQW_SYS_EVENT( strSkip ) {
	const char* string = EventArgString( args, 0 );
	int num = EventArgInt( args, 1 );
	if ( num < 0 ) {
		sdProgram::ReturnString( string );
		return;
	}
	if ( idStr::Length( string ) < num ) {
		sdProgram::ReturnString( "" );
		return;
	}
	sdProgram::ReturnString( string + num );
}

ETQW_SYS_EVENT( strMid ) {
	const char* string = EventArgString( args, 0 );
	int start = EventArgInt( args, 1 );
	int num = EventArgInt( args, 2 );
	if ( num < 0 ) {
		sdProgram::ReturnString( "" );
		return;
	}
	if ( start < 0 ) {
		start = 0;
	}
	int len = idStr::Length( string );
	if ( start > len ) {
		start = len;
	}
	if ( start + num > len ) {
		num = len - start;
	}
	idStr result( string, start, start + num );
	sdProgram::ReturnString( result );
}

ETQW_SYS_EVENT( strToFloat ) {
	sdProgram::ReturnFloat( static_cast< float >( atof( EventArgString( args, 0 ) ) ) );
}

ETQW_SYS_EVENT( isClient ) {
	sdProgram::ReturnBoolean( gameLocal.isClient );
}

ETQW_SYS_EVENT( isServer ) {
	sdProgram::ReturnBoolean( !gameLocal.isClient );
}

ETQW_SYS_EVENT( doClientSideStuff ) {
	sdProgram::ReturnBoolean( true );
}

ETQW_SYS_EVENT( isNewFrame ) {
	sdProgram::ReturnBoolean( gameLocal.isNewFrame );
}

ETQW_SYS_EVENT( getFrameTime ) {
	sdProgram::ReturnFloat( MS2SEC( gameLocal.msec ) );
}

ETQW_SYS_EVENT( getTicsPerSecond ) {
	sdProgram::ReturnFloat( static_cast< float >( USERCMD_HZ ) );
}

ETQW_SYS_EVENT( getDeclType ) {
	declType_t type = declManager->GetDeclTypeFromName( EventArgString( args, 0 ) );
	sdProgram::ReturnInteger( type == DECL_MAX_TYPES ? -1 : static_cast< int >( type ) );
}

ETQW_SYS_EVENT( getDeclIndex ) {
	int type = EventArgInt( args, 0 );
	if ( type < 0 ) {
		sdProgram::ReturnInteger( -1 );
		return;
	}
	const idDecl* decl = declManager->FindType( static_cast< declType_t >( type ), EventArgString( args, 1 ), false );
	sdProgram::ReturnInteger( decl ? decl->Index() : -1 );
}

ETQW_SYS_EVENT( getDeclName ) {
	int type = EventArgInt( args, 0 );
	if ( type < 0 ) {
		sdProgram::ReturnString( "" );
		return;
	}
	const idDecl* decl = declManager->DeclByIndex( static_cast< declType_t >( type ), EventArgInt( args, 1 ), false );
	sdProgram::ReturnString( decl ? decl->GetName() : "" );
}

ETQW_SYS_EVENT( getDeclCount ) {
	int type = EventArgInt( args, 0 );
	if ( type < 0 ) {
		sdProgram::ReturnInteger( 0 );
		return;
	}
	sdProgram::ReturnInteger( declManager->GetNumDecls( static_cast< declType_t >( type ) ) );
}

static const idDeclTable* ArgTable( const intptr_t* args, int i ) {
	int index = EventArgInt( args, i );
	if ( index < 0 || index >= declManager->GetNumDecls( DECL_TABLE ) ) {
		return NULL;
	}
	return static_cast< const idDeclTable* >( declManager->DeclByIndex( DECL_TABLE, index ) );
}

ETQW_SYS_EVENT( getTableCount ) {
	const idDeclTable* table = ArgTable( args, 0 );
	sdProgram::ReturnInteger( table ? table->NumValues() : 0 );
}

ETQW_SYS_EVENT( getTableValue ) {
	const idDeclTable* table = ArgTable( args, 0 );
	sdProgram::ReturnFloat( table ? table->GetValue( EventArgInt( args, 1 ) ) : 0.0f );
}

float Etqw_TableLookup( const idDeclTable* table, float index ) {
	int domain = table->NumValues() - 1;
	if ( domain <= 1 ) {
		return 1.0f;
	}
	int iIndex;
	float iFrac;
	if ( table->IsClamp() ) {
		index *= ( domain - 1 );
		if ( index >= domain - 1 ) {
			return table->GetValue( domain - 1 );
		} else if ( index <= 0 ) {
			return table->GetValue( 0 );
		}
		iIndex = idMath::Ftoi( index );
		iFrac = index - iIndex;
	} else {
		index *= domain;
		if ( index < 0 ) {
			index += domain * idMath::Ceil( -index / domain );
		}
		iIndex = idMath::FtoiFast( idMath::Floor( index ) );
		iFrac = index - iIndex;
		iIndex = iIndex % domain;
	}
	if ( !table->IsSnap() ) {
		return table->GetValue( iIndex ) * ( 1.0f - iFrac ) + table->GetValue( iIndex + 1 ) * iFrac;
	}
	return table->GetValue( iIndex );
}

ETQW_SYS_EVENT( getTableValueExact ) {
	const idDeclTable* table = ArgTable( args, 0 );
	sdProgram::ReturnFloat( table ? Etqw_TableLookup( table, EventArgFloat( args, 1 ) ) : 0.0f );
}

idTypeInfo* Etqw_ScriptClassType( const char* typeName );

ETQW_SYS_EVENT( getTypeHandle ) {
	idTypeInfo* type = Etqw_ScriptClassType( EventArgString( args, 0 ) );
	sdProgram::ReturnInteger( type ? type->typeNum : -1 );
}

ETQW_SYS_EVENT( getEntity ) {
	const char* name = EventArgString( args, 0 );
	if ( name[ 0 ] == '*' ) {
		int entnum = atoi( &name[ 1 ] );
		if ( entnum < 0 || entnum >= MAX_GENTITIES ) {
			gameLocal.Error( "Entity number in string out of range." );
		}
		sdProgram::ReturnEntity( gameLocal.entities[ entnum ] );
		return;
	}
	sdProgram::ReturnEntity( gameLocal.FindEntity( name ) );
}

static const idDeclEntityDef* ArgEntityDef( const intptr_t* args, int i ) {
	int index = EventArgInt( args, i );
	if ( index < 0 || index >= declManager->GetNumDecls( DECL_ENTITYDEF ) ) {
		return NULL;
	}
	return static_cast< const idDeclEntityDef* >( declManager->DeclByIndex( DECL_ENTITYDEF, index ) );
}

ETQW_SYS_EVENT( getEntityDefKey ) {
	const idDeclEntityDef* def = ArgEntityDef( args, 0 );
	sdProgram::ReturnString( def ? def->dict.GetString( EventArgString( args, 1 ) ) : "" );
}

ETQW_SYS_EVENT( getEntityDefIntKey ) {
	const idDeclEntityDef* def = ArgEntityDef( args, 0 );
	sdProgram::ReturnInteger( def ? def->dict.GetInt( EventArgString( args, 1 ) ) : 0 );
}

ETQW_SYS_EVENT( getEntityDefFloatKey ) {
	const idDeclEntityDef* def = ArgEntityDef( args, 0 );
	sdProgram::ReturnFloat( def ? def->dict.GetFloat( EventArgString( args, 1 ) ) : 0.0f );
}

ETQW_SYS_EVENT( getEntityDefVectorKey ) {
	const idDeclEntityDef* def = ArgEntityDef( args, 0 );
	sdProgram::ReturnVector( def ? def->dict.GetVector( EventArgString( args, 1 ) ) : vec3_zero );
}

ETQW_SYS_EVENT( getWorldMins ) {
	sdProgram::ReturnVector( gameLocal.clip.GetWorldBounds()[ 0 ] );
}

ETQW_SYS_EVENT( getWorldMaxs ) {
	sdProgram::ReturnVector( gameLocal.clip.GetWorldBounds()[ 1 ] );
}

ETQW_SYS_EVENT( getMaxClients ) {
	sdProgram::ReturnInteger( MAX_CLIENTS );
}

ETQW_SYS_EVENT( getClient ) {
	int index = EventArgInt( args, 0 );
	if ( index < 0 || index >= MAX_CLIENTS ) {
		sdProgram::ReturnEntity( NULL );
		return;
	}
	sdProgram::ReturnEntity( gameLocal.entities[ index ] );
}

ETQW_SYS_EVENT( getLocalPlayer ) {
	sdProgram::ReturnEntity( gameLocal.GetLocalPlayer() );
}

ETQW_SYS_EVENT( handleToString ) {
	int handle = *reinterpret_cast< const int* >( &args[ 0 ] );
	const char* name = Etqw_LocStrName( handle );
	sdProgram::ReturnString( name[ 0 ] != '\0' ? name : va( "%x", handle ) );
}

ETQW_SYS_EVENT( stringToHandle ) {
	const char* text = EventArgString( args, 0 );
	if ( strchr( text, '/' ) != NULL ) {
		sdProgram::ReturnHandle( Etqw_LocStrHandle( text ) );
		return;
	}
	sdProgram::ReturnHandle( static_cast< int >( strtoul( text, NULL, 16 ) ) );
}

ETQW_SYS_EVENT( toWStr ) {
	wchar_t text[ MAX_STRING_LEN ];
	etqwScript::idWStr::FromStr( text, EventArgString( args, 0 ), MAX_STRING_LEN );
	sdProgram::ReturnWString( text );
}

ETQW_SYS_EVENT( localizeString ) {
	const char* name = EventArgString( args, 0 );
	if ( name[ 0 ] == '\0' ) {
		thread->Warning( "Tried to localize an empty string" );
		name = "_default";
	}
	sdProgram::ReturnHandle( Etqw_LocStrHandle( name ) );
}

static idCmdArgs actionArgs;

void Etqw_SetActionCommand( const char* action ) {
	actionArgs.TokenizeString( action, false );
}

ETQW_SYS_EVENT( argc ) {
	sdProgram::ReturnInteger( actionArgs.Argc() );
}

ETQW_SYS_EVENT( argv ) {
	sdProgram::ReturnString( actionArgs.Argv( EventArgInt( args, 0 ) ) );
}

ETQW_SYS_EVENT( argvf ) {
	sdProgram::ReturnFloat( static_cast< float >( atof( actionArgs.Argv( EventArgInt( args, 0 ) ) ) ) );
}

ETQW_SYS_EVENT( setActionCommand ) {
	Etqw_SetActionCommand( EventArgString( args, 0 ) );
}

ETQW_SYS_EVENT( getCVar ) {
	etqwCVarWrapper* wrapper = new etqwCVarWrapper;
	wrapper->Init( EventArgString( args, 0 ), EventArgString( args, 1 ) );
	cvarWrappers.Append( wrapper );
	sdProgram::ReturnObject( wrapper->GetEtqwScriptObject() );
}

extern idCVar g_trainingMode;

struct etqwStat_t {
	idStr	name;
	float	values[ MAX_CLIENTS ];
	float	baseLine[ MAX_CLIENTS ];
};

static idList< etqwStat_t* >	stats;
static idStrList				targetTimerNames;
static idList< int >			targetTimerValues;

static int AllocStat( const char* name ) {
	for ( int i = 0; i < stats.Num(); i++ ) {
		if ( stats[ i ]->name.Icmp( name ) == 0 ) {
			return i;
		}
	}
	etqwStat_t* stat = new etqwStat_t;
	stat->name = name;
	memset( stat->values, 0, sizeof( stat->values ) );
	memset( stat->baseLine, 0, sizeof( stat->baseLine ) );
	return stats.Append( stat );
}

void Etqw_IncreaseStat( const char* name, int player, float value ) {
	if ( player < 0 || player >= MAX_CLIENTS ) {
		return;
	}
	stats[ AllocStat( name ) ]->values[ player ] += value;
}

static etqwStat_t* ArgStat( const intptr_t* args, int handleIndex, int playerIndex, int& player ) {
	int handle = *reinterpret_cast< const int* >( &args[ handleIndex ] );
	player = EventArgInt( args, playerIndex );
	if ( handle < 0 || handle >= stats.Num() || player < 0 || player >= MAX_CLIENTS ) {
		gameLocal.Warning( "invalid stat handle %d or player %d", handle, player );
		return NULL;
	}
	return stats[ handle ];
}

void Etqw_ClearStats( int player ) {
	if ( player < 0 || player >= MAX_CLIENTS ) {
		return;
	}
	for ( int i = 0; i < stats.Num(); i++ ) {
		stats[ i ]->values[ player ] = 0.0f;
		stats[ i ]->baseLine[ player ] = 0.0f;
	}
}

void Etqw_ClearAllStats( void ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		Etqw_ClearStats( i );
	}
}

void Etqw_ScriptStatsClear( void ) {
	stats.DeleteContents( true );
	targetTimerNames.Clear();
	targetTimerValues.Clear();
}

ETQW_SYS_EVENT( getStat ) {
	for ( int i = 0; i < stats.Num(); i++ ) {
		if ( stats[ i ]->name.Icmp( EventArgString( args, 0 ) ) == 0 ) {
			sdProgram::ReturnHandle( i );
			return;
		}
	}
	sdProgram::ReturnHandle( -1 );
}

ETQW_SYS_EVENT( allocStatInt ) {
	sdProgram::ReturnHandle( AllocStat( EventArgString( args, 0 ) ) );
}

ETQW_SYS_EVENT( allocStatFloat ) {
	sdProgram::ReturnHandle( AllocStat( EventArgString( args, 0 ) ) );
}

ETQW_SYS_EVENT( increaseStatInt ) {
	int player;
	etqwStat_t* stat = ArgStat( args, 0, 1, player );
	if ( stat != NULL ) {
		stat->values[ player ] += EventArgInt( args, 2 );
	}
}

ETQW_SYS_EVENT( increaseStatFloat ) {
	int player;
	etqwStat_t* stat = ArgStat( args, 0, 1, player );
	if ( stat != NULL ) {
		stat->values[ player ] += EventArgFloat( args, 2 );
	}
}

ETQW_SYS_EVENT( getStatValue ) {
	int player;
	etqwStat_t* stat = ArgStat( args, 0, 1, player );
	sdProgram::ReturnFloat( stat != NULL ? stat->values[ player ] : 0.0f );
}

ETQW_SYS_EVENT( getStatDelta ) {
	int player;
	etqwStat_t* stat = ArgStat( args, 0, 1, player );
	sdProgram::ReturnFloat( stat != NULL ? stat->values[ player ] - stat->baseLine[ player ] : 0.0f );
}

static void SetStatBaseLine( int player ) {
	if ( player < 0 || player >= MAX_CLIENTS ) {
		return;
	}
	for ( int i = 0; i < stats.Num(); i++ ) {
		stats[ i ]->baseLine[ player ] = stats[ i ]->values[ player ];
	}
}

ETQW_SYS_EVENT( setStatBaseLine ) {
	SetStatBaseLine( EventArgInt( args, 0 ) );
}

static etqwStat_t* FindStat( const char* name ) {
	for ( int i = 0; i < stats.Num(); i++ ) {
		if ( stats[ i ]->name.Icmp( name ) == 0 ) {
			return stats[ i ];
		}
	}
	return NULL;
}

static void SendLifeStat( idPlayer* player, const char* text, float oldValue, float newValue ) {
	if ( player->entityNumber == gameLocal.localClientNum ) {
		UI_HookLifeStat( player, text, oldValue, newValue );
		return;
	}
	if ( !gameLocal.isServer || Etqw_IsBot( player->entityNumber ) ) {
		return;
	}
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	msg.Init( buffer, sizeof( buffer ) );
	msg.BeginWriting();
	msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_LIFESTAT );
	msg.WriteString( text );
	msg.WriteFloat( oldValue );
	msg.WriteFloat( newValue );
	networkSystem->ServerSendReliableMessage( player->entityNumber, msg );
}

void Etqw_LifeStatClientMessage( const idBitMsg& msg ) {
	char text[ MAX_STRING_CHARS ];
	msg.ReadString( text, sizeof( text ) );
	const float oldValue = msg.ReadFloat();
	const float newValue = msg.ReadFloat();
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player == NULL ) {
		return;
	}
	UI_HookLifeStat( player, text, oldValue, newValue );
}

void Etqw_CalcLifeStats( idPlayer* player ) {
	if ( gameLocal.isClient ) {
		return;
	}
	int clientNum = player->entityNumber;
	etqwGameRules* rules = Etqw_GetRules();
	const idDeclEtqwStringMap* data = static_cast< const idDeclEtqwStringMap* >( declManager->FindType( DECL_ETQW_STRINGMAP, "life_stats_data", false ) );
	bool gameOn = rules != NULL && rules->GetState() == etqwGameRules::GS_GAMEON;
	if ( player->etqwGameTeam != NULL && gameOn && data != NULL && ( gameLocal.GetLocalPlayer() == NULL || !g_trainingMode.GetBool() ) ) {
		idStrList improvedTexts;
		idList< float > improvedOld;
		idList< float > improvedNew;
		const idKeyValue* kv = NULL;
		while ( ( kv = data->dict.MatchPrefix( "life_stat_", kv ) ) != NULL ) {
			const char* statName = kv->GetValue().c_str();
			if ( statName[ 0 ] == '\0' ) {
				continue;
			}
			etqwStat_t* stat = FindStat( statName );
			if ( stat == NULL ) {
				continue;
			}
			float newValue = stat->values[ clientNum ] - stat->baseLine[ clientNum ];
			etqwStat_t* lifeStat = stats[ AllocStat( va( "lifestat_%s", statName ) ) ];
			float oldValue = lifeStat->values[ clientNum ];
			if ( idMath::Ceil( newValue ) > idMath::Ceil( oldValue ) ) {
				lifeStat->values[ clientNum ] = newValue;
				if ( oldValue > 0.0f ) {
					improvedTexts.Append( va( "%s_long", data->dict.GetString( va( "text_%s", kv->GetKey().c_str() ) ) ) );
					improvedOld.Append( oldValue );
					improvedNew.Append( newValue );
				}
			}
		}
		if ( improvedTexts.Num() > 0 ) {
			int index = gameLocal.random.RandomInt( improvedTexts.Num() );
			SendLifeStat( player, improvedTexts[ index ].c_str(), improvedOld[ index ], improvedNew[ index ] );
		}
	}
	SetStatBaseLine( clientNum );
}

ETQW_SYS_EVENT( allocTargetTimer ) {
	int index = targetTimerNames.FindIndex( EventArgString( args, 0 ) );
	if ( index < 0 ) {
		index = targetTimerNames.Append( EventArgString( args, 0 ) );
		for ( int i = 0; i < MAX_CLIENTS; i++ ) {
			targetTimerValues.Append( 0 );
		}
	}
	sdProgram::ReturnInteger( index );
}

int Etqw_TargetTimerValue( const char* name, int clientNum ) {
	int index = targetTimerNames.FindIndex( name );
	if ( index < 0 || clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return 0;
	}
	return targetTimerValues[ index * MAX_CLIENTS + clientNum ];
}

static int TargetTimerSlot( const intptr_t* args ) {
	int handle = EventArgInt( args, 0 );
	idEntity* ent = EventArgEntity( args, 1 );
	if ( handle < 0 || handle >= targetTimerNames.Num() || ent == NULL || !ent->IsType( idPlayer::Type ) || ent->entityNumber >= MAX_CLIENTS ) {
		return -1;
	}
	return handle * MAX_CLIENTS + ent->entityNumber;
}

ETQW_SYS_EVENT( getTargetTimerValue ) {
	int slot = TargetTimerSlot( args );
	sdProgram::ReturnFloat( slot < 0 ? -1.0f : MS2SEC( targetTimerValues[ slot ] ) );
}

ETQW_SYS_EVENT( setTargetTimerValue ) {
	int slot = TargetTimerSlot( args );
	if ( slot >= 0 ) {
		targetTimerValues[ slot ] = SEC2MS( EventArgFloat( args, 2 ) );
	}
}
