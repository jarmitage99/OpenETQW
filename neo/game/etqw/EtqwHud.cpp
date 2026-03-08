#include "sys/platform.h"
#include "idlib/LangDict.h"
#include "framework/FileSystem.h"
#include "framework/DeclEntityDef.h"
#include "framework/async/NetworkSystem.h"
#include "Game_local.h"
#include "etqw/EtqwDisguise.h"
#include "Player.h"

#include "etqw/EtqwVotes.h"
#include "etqw/EtqwAdmin.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwHud.h"
#include "etqw/EtqwDamage.h"
#include "etqw/ui/CommandMapInfo.h"
#include "etqw/ui/UiMain.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwGenericDecl.h"
#include "etqw/EtqwScriptSys.h"
#include "etqw/EtqwPathing.h"
#include "etqw/EtqwRequirements.h"
#include "etqw/EtqwProficiency.h"
#include "etqw/EtqwTasks.h"
#include "etqw/EtqwMenus.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Program.h"

using etqwScript::sdProgram;
using etqwScript::EventArgFloat;
using etqwScript::EventArgInt;
using etqwScript::EventArgString;
using etqwScript::EventArgWString;
using etqwScript::EventArgVector;
using etqwScript::EventArgEntity;
using etqwScript::EventArgBool;

idCVar g_friendlyColor( "g_friendlyColor", ".5 .83 0 1", CVAR_GAME | CVAR_ARCHIVE, "color of friendly units" );
idCVar g_neutralColor( "g_neutralColor", "0.75 0.75 0.75", CVAR_GAME | CVAR_ARCHIVE, "color of neutral units" );
idCVar g_tooltipTimeScale( "g_tooltipTimeScale", "1", CVAR_GAME | CVAR_FLOAT | CVAR_ARCHIVE | CVAR_PROFILE, "Scale the amount of time that a tooltip is visible. 0 will disable all tooltips." );
idCVar g_enemyColor( "g_enemyColor", "0.9 0.1 0.1 1", CVAR_GAME | CVAR_ARCHIVE, "color of enemy units" );

idCVar g_commandMapZoom( "g_commandMapZoom", "0.25", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "command map zoom level", 0.125f, 0.75f );
idCVar g_commandMapZoomStep( "g_commandMapZoomStep", "0.125", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "percent to increase/decrease command map zoom by" );
idCVar g_rotateCommandMap( "g_rotateCommandMap", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "Rotate the command map around the player" );
idCVar g_chatLineTimeout( "g_chatLineTimeout", "5", CVAR_GAME | CVAR_FLOAT, "number of seconds that each chat line stays in the history" );

struct etqwFireTeam_t;
etqwFireTeam_t* Etqw_PlayerFireTeam( int clientNum );
bool Etqw_FireTeamInfo( int team, int index, idStr& name, bool& isPrivate, idList< int >& members );

static const int MAX_CROSSHAIR_LINES = 6;
static const int MAX_LOC_ARGS = 9;

struct etqwToolTip_t {
	int			index;
	idStr		text;
	int			length;
};

static idLangDict					langDict;
static bool							langLoaded;
static int							crosshairLineCount;
static idList< etqwToolTip_t >		toolTips;
static idStr						toolTipText;
static int							toolTipIndex = -1;
static idList< int >				toolTipPlayCount;
static idList< int >				toolTipLastUsed;
static int							toolTipEndTime;
static idStrList					locArgs;
static float						crosshairDistance;
static int							kills[ MAX_CLIENTS ];
static int							deaths[ MAX_CLIENTS ];
static idStrList					chatLines;
static const etqwPlayerTask*		activeTask;
static int							activeTaskHandle = -1;
static bool							manualTaskSelection;

static const int MAX_CHAT_LINES = 8;
static const int MAX_CHOOSABLE_TASKS = 5;
static const int MAX_TASK_FIRETEAMS = 8;

enum {
	EI_CENTER = 0,
	EI_ABOVE = 1
};

enum {
	EI_WHITE = 0,
	EI_TEAM = 1
};



struct etqwWorldIcon_t {
	idEntityPtr< idEntity >	owner;
	bool					enabled;
	const idMaterial*		material;
	idVec2					size;
	int						position;
	int						colorMode;
	float					cutoff;
	float					alphaScale;
};

static idList< etqwWorldIcon_t >		worldIcons;

struct etqwPlayerIcon_t {
	const idMaterial*		material;
	int						priority;
	int						timeout;
};

static idList< etqwPlayerIcon_t >		playerIcons[ MAX_CLIENTS ];

static void LoadLanguage( void ) {
	if ( langLoaded ) {
		return;
	}
	langLoaded = true;
	idFileList* files = fileSystem->ListFiles( "localization/english/strings", ".lang", true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		langDict.Load( va( "localization/english/strings/%s", files->GetFile( i ) ), false );
	}
	fileSystem->FreeFileList( files );
}

static idStr StripComments( const char* text ) {
	idStr out;
	int depth = 0;
	for ( int i = 0; text[ i ] != '\0'; i++ ) {
		if ( text[ i ] == '[' ) {
			depth++;
		} else if ( text[ i ] == ']' && depth > 0 ) {
			depth--;
		} else if ( depth == 0 ) {
			out.Append( text[ i ] );
		}
	}
	out.Replace( "&lbr", "[" );
	out.Replace( "&rbr", "]" );
	return out;
}

static idStr ReplaceKeys( const idStr& text ) {
	idStr out;
	int i = 0;
	while ( i < text.Length() ) {
		if ( text[ i ] == '%' && i + 2 < text.Length() && text[ i + 1 ] == 'k' && text[ i + 2 ] == '(' ) {
			int end = text.Find( ')', i + 3 );
			if ( end > 0 ) {
				idStr binding = text.Mid( i + 3, end - i - 3 );
				const char* keys = common->KeysFromBinding( binding );
				out += keys[ 0 ] != '\0' ? keys : binding.c_str();
				i = end + 1;
				continue;
			}
		}
		out.Append( text[ i ] );
		i++;
	}
	return out;
}

static idStr LocalizeWithArgs( const char* name, const idStrList& values ) {
	LoadLanguage();
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "locString", name );
	if ( decl == NULL ) {
		return name;
	}
	const char* key = decl->dict.GetString( "text" );
	if ( idStr::Cmpn( key, STRTABLE_ID, STRTABLE_ID_LENGTH ) != 0 ) {
		return StripComments( key );
	}
	idStr text = StripComments( langDict.GetString( key ) );
	for ( int i = 0; i < values.Num() && i < MAX_LOC_ARGS; i++ ) {
		text.Replace( va( "%%%d", i + 1 ), values[ i ] );
	}
	return ReplaceKeys( text );
}

idStr Etqw_LocalizeRaw( const char* name, bool& found ) {
	LoadLanguage();
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "locString", name );
	found = decl != NULL;
	if ( decl == NULL ) {
		return name;
	}
	const char* key = decl->dict.GetString( "text" );
	if ( idStr::Cmpn( key, STRTABLE_ID, STRTABLE_ID_LENGTH ) != 0 ) {
		return StripComments( key );
	}
	return StripComments( langDict.GetString( key ) );
}

idStr Etqw_LocalizeArgs( const char* name, const idStrList& values ) {
	return LocalizeWithArgs( name, values );
}

static idHashTable< idStr >	localizeCache;

const char* Etqw_Localize( const char* name ) {
	idStr* cached;
	if ( localizeCache.Get( name, &cached ) ) {
		return cached->c_str();
	}
	static idStr result;
	idStrList none;
	result = LocalizeWithArgs( name, none );
	LoadLanguage();
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "locString", name );
	const char* key = decl != NULL ? decl->dict.GetString( "text" ) : "";
	if ( idStr::Cmpn( key, STRTABLE_ID, STRTABLE_ID_LENGTH ) == 0 && idStr::FindText( langDict.GetString( key ), "%k(" ) >= 0 ) {
		return result.c_str();
	}
	localizeCache.Set( name, result );
	localizeCache.Get( name, &cached );
	return cached->c_str();
}

const char* Etqw_LocalizeHandle( int handle ) {
	return Etqw_Localize( Etqw_LocStrName( handle ) );
}

static idStr WideToStr( const wchar_t* text ) {
	idStr out;
	for ( int i = 0; text != NULL && text[ i ] != L'\0'; i++ ) {
		out.Append( text[ i ] < 128 ? static_cast< char >( text[ i ] ) : '?' );
	}
	return out;
}

static void ReturnWide( const char* text ) {
	wchar_t wide[ MAX_STRING_LEN ];
	etqwScript::idWStr::FromStr( wide, text, MAX_STRING_LEN );
	sdProgram::ReturnWString( wide );
}

static int ArgHandle( const intptr_t* args, int i ) {
	return *reinterpret_cast< const int* >( &args[ i ] );
}

ETQW_SYS_EVENT( setGUIFloat ) {
	UI_SetGUIFloat( EventArgInt( args, 0 ), EventArgString( args, 1 ), EventArgFloat( args, 2 ) );
}

ETQW_SYS_EVENT( setGUIInt ) {
	UI_SetGUIInt( EventArgInt( args, 0 ), EventArgString( args, 1 ), EventArgInt( args, 2 ) );
}

ETQW_SYS_EVENT( setGUIString ) {
	UI_SetGUIString( EventArgInt( args, 0 ), EventArgString( args, 1 ), EventArgString( args, 2 ) );
}

ETQW_SYS_EVENT( setGUIWString ) {
	UI_SetGUIWString( EventArgInt( args, 0 ), EventArgString( args, 1 ), EventArgWString( args, 2 ) );
}

ETQW_SYS_EVENT( setGUIHandle ) {
	UI_SetGUIInt( EventArgInt( args, 0 ), EventArgString( args, 1 ), ArgHandle( args, 2 ) );
}

ETQW_SYS_EVENT( setGUIVec2 ) {
	UI_SetGUIVec2( EventArgInt( args, 0 ), EventArgString( args, 1 ), idVec2( EventArgFloat( args, 2 ), EventArgFloat( args, 3 ) ) );
}

ETQW_SYS_EVENT( setGUIVec3 ) {
	UI_SetGUIVec3( EventArgInt( args, 0 ), EventArgString( args, 1 ), idVec3( EventArgFloat( args, 2 ), EventArgFloat( args, 3 ), EventArgFloat( args, 4 ) ) );
}

ETQW_SYS_EVENT( setGUIVec4 ) {
	UI_SetGUIVec4( EventArgInt( args, 0 ), EventArgString( args, 1 ), idVec4( EventArgFloat( args, 2 ), EventArgFloat( args, 3 ), EventArgFloat( args, 4 ), EventArgFloat( args, 5 ) ) );
}

ETQW_SYS_EVENT( setGUITheme ) {
	UI_SetGUITheme( EventArgInt( args, 0 ), EventArgString( args, 1 ) );
}

ETQW_SYS_EVENT( getGUIFloat ) {
	sdProgram::ReturnFloat( UI_GetGUIFloat( EventArgInt( args, 0 ), EventArgString( args, 1 ) ) );
}

ETQW_SYS_EVENT( pushLocString ) {
	locArgs.Append( WideToStr( EventArgWString( args, 0 ) ) );
}

ETQW_SYS_EVENT( pushLocStringIndex ) {
	locArgs.Append( Etqw_LocalizeHandle( ArgHandle( args, 0 ) ) );
}

ETQW_SYS_EVENT( localizeStringArgs ) {
	idStr text = LocalizeWithArgs( EventArgString( args, 0 ), locArgs );
	locArgs.Clear();
	ReturnWide( text );
}

ETQW_SYS_EVENT( localizeStringIndexArgs ) {
	idStr text = LocalizeWithArgs( Etqw_LocStrName( ArgHandle( args, 0 ) ), locArgs );
	locArgs.Clear();
	ReturnWide( text );
}

ETQW_OBJECT_EVENT( idEntity, chSetNumLines ) {
	Etqw_UiCrosshairSetNumLines( EventArgInt( args, 0 ) );
	crosshairLineCount = idMath::ClampInt( 0, MAX_CROSSHAIR_LINES, EventArgInt( args, 0 ) );
}

ETQW_OBJECT_EVENT( idEntity, chAddLine ) {
	Etqw_UiCrosshairAddLine();
	if ( crosshairLineCount < MAX_CROSSHAIR_LINES ) {
		crosshairLineCount++;
	}
	sdProgram::ReturnInteger( crosshairLineCount - 1 );
}

ETQW_OBJECT_EVENT( idEntity, chGetDistance ) {
	sdProgram::ReturnFloat( crosshairDistance );
}

ETQW_OBJECT_EVENT( idEntity, chSetLineText ) {
	Etqw_UiCrosshairSetLineText( EventArgInt( args, 0 ), EventArgWString( args, 1 ) );
}

ETQW_OBJECT_EVENT( idEntity, chSetLineTextIndex ) {
	Etqw_UiCrosshairSetLineTextIndex( EventArgInt( args, 0 ), ArgHandle( args, 1 ) );
}

ETQW_OBJECT_EVENT( idEntity, chSetLineMaterial ) {
	Etqw_UiCrosshairSetLineMaterial( EventArgInt( args, 0 ), EventArgString( args, 1 ) );
}

ETQW_OBJECT_EVENT( idEntity, chSetLineColor ) {
	Etqw_UiCrosshairSetLineColor( EventArgInt( args, 0 ), EventArgVector( args, 1 ), EventArgFloat( args, 2 ) );
}

ETQW_OBJECT_EVENT( idEntity, chSetLineSize ) {
	Etqw_UiCrosshairSetLineSize( EventArgInt( args, 0 ), EventArgFloat( args, 1 ), EventArgFloat( args, 2 ) );
}

ETQW_OBJECT_EVENT( idEntity, chSetLineFraction ) {
	Etqw_UiCrosshairSetLineFraction( EventArgInt( args, 0 ), EventArgFloat( args, 1 ) );
}

ETQW_OBJECT_EVENT( idEntity, chSetLineType ) {
	Etqw_UiCrosshairSetLineType( EventArgInt( args, 0 ), EventArgInt( args, 1 ) );
}

static const idMaterial* MaterialByIndex( int index ) {
	if ( index < 0 || index >= declManager->GetNumDecls( DECL_MATERIAL ) ) {
		return NULL;
	}
	return static_cast< const idMaterial* >( declManager->DeclByIndex( DECL_MATERIAL, index ) );
}

static sdCommandMapInfo* CMIcon( const intptr_t* args ) {
	return sdCommandMapInfoManager::GetInstance().GetInfo( EventArgInt( args, 0 ) );
}

ETQW_SYS_EVENT( allocCMIcon ) {
	sdProgram::ReturnInteger( sdCommandMapInfoManager::GetInstance().Alloc( EventArgEntity( args, 0 ), EventArgInt( args, 1 ) ) );
}

ETQW_SYS_EVENT( freeCMIcon ) {
	int handle = EventArgInt( args, 1 );
	sdCommandMapInfo* icon = sdCommandMapInfoManager::GetInstance().GetInfo( handle );
	if ( icon == NULL ) {
		gameLocal.Warning( "sdSysCallThread::Event_FreeCMIcon Tried to Free Unknown Icon" );
		return;
	}
	if ( icon->GetOwner() != EventArgEntity( args, 0 ) ) {
		gameLocal.Warning( "sdSysCallThread::Event_FreeCMIcon Owner Did Not Match" );
	}
	sdCommandMapInfoManager::GetInstance().Free( handle );
}

ETQW_SYS_EVENT( setCMIconSize ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetSize( EventArgFloat( args, 1 ) );
	}
}

ETQW_SYS_EVENT( setCMIconUnknownSize ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetUnknownSize( EventArgFloat( args, 1 ) );
	}
}

ETQW_SYS_EVENT( setCMIconSize2d ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetSize( idVec2( EventArgFloat( args, 1 ), EventArgFloat( args, 2 ) ) );
	}
}

ETQW_SYS_EVENT( setCMIconUnknownSize2d ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetUnknownSize( idVec2( EventArgFloat( args, 1 ), EventArgFloat( args, 2 ) ) );
	}
}

ETQW_SYS_EVENT( setCMIconOrigin ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetOrigin( EventArgVector( args, 1 ).ToVec2() );
	}
}

ETQW_SYS_EVENT( setCMIconColor ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetColor( EventArgVector( args, 1 ) );
		icon->SetAlpha( EventArgFloat( args, 2 ) );
	}
}

ETQW_SYS_EVENT( setCMIconColorMode ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetColorMode( static_cast< sdCommandMapInfo::colorMode_t >( EventArgInt( args, 1 ) ) );
	}
}

ETQW_SYS_EVENT( setCMIconDrawMode ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetDrawMode( static_cast< sdCommandMapInfo::drawMode_t >( EventArgInt( args, 1 ) ) );
	}
}

ETQW_SYS_EVENT( setCMIconPositionMode ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetPositionMode( static_cast< sdCommandMapInfo::positionMode_t >( EventArgInt( args, 1 ) ) );
	}
}

ETQW_SYS_EVENT( setCMIconSizeMode ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetScaleMode( static_cast< sdCommandMapInfo::scaleMode_t >( EventArgInt( args, 1 ) ) );
	}
}

ETQW_SYS_EVENT( hideCMIcon ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->Hide();
	}
}

ETQW_SYS_EVENT( showCMIcon ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->Show();
	}
}

ETQW_SYS_EVENT( setCMIconAngle ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetAngle( EventArgFloat( args, 1 ) );
	}
}

ETQW_SYS_EVENT( setCMIconShaderParm ) {
	sdCommandMapInfo* icon = CMIcon( args );
	int index = EventArgInt( args, 1 );
	if ( icon != NULL && index >= 4 && index < MAX_ENTITY_SHADER_PARMS ) {
		icon->SetShaderParm( index, EventArgFloat( args, 2 ) );
	}
}

ETQW_SYS_EVENT( setCMIconGuiMessage ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetGuiMessage( EventArgString( args, 1 ) );
	}
}

ETQW_SYS_EVENT( setCMIconArcAngle ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetArcAngle( EventArgFloat( args, 1 ) );
	}
}

ETQW_SYS_EVENT( setCMIconSides ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetSides( EventArgInt( args, 1 ) );
	}
}

ETQW_SYS_EVENT( addCMIconRequirement ) {
	sdCommandMapInfo* icon = CMIcon( args );
	const char* requirement = EventArgString( args, 1 );
	if ( icon == NULL || requirement[ 0 ] == '\0' ) {
		return;
	}
	icon->GetRequirements().Load( requirement );
}

ETQW_SYS_EVENT( setCMIconMaterial ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetMaterial( MaterialByIndex( EventArgInt( args, 1 ) ) );
	}
}

ETQW_SYS_EVENT( setCMIconUnknownMaterial ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetUnknownMaterial( MaterialByIndex( EventArgInt( args, 1 ) ) );
	}
}

ETQW_SYS_EVENT( setCMIconFlag ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetFlag( EventArgInt( args, 1 ) );
	}
}

ETQW_SYS_EVENT( clearCMIconFlag ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->ClearFlag( EventArgInt( args, 1 ) );
	}
}

ETQW_SYS_EVENT( flashCMIcon ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon == NULL ) {
		return;
	}
	icon->Flash( MaterialByIndex( EventArgInt( args, 1 ) ), SEC2MS( EventArgFloat( args, 2 ) ), EventArgInt( args, 3 ) );
}

ETQW_SYS_EVENT( getCMIconFlags ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon == NULL ) {
		gameLocal.Warning( "sdSysCallThread::Event_GetCMIconFlags: Unknown command map icon" );
		sdProgram::ReturnInteger( -1 );
		return;
	}
	sdProgram::ReturnInteger( icon->GetFlags() );
}

ETQW_SYS_EVENT( setCMIconFireteamMaterial ) {
	sdCommandMapInfo* icon = CMIcon( args );
	if ( icon != NULL ) {
		icon->SetFireteamMaterial( MaterialByIndex( EventArgInt( args, 1 ) ) );
	}
}

struct etqwCMView_t {
	idVec2		center;
	float		radius;
	idVec2		camera;
	idVec2		worldSize;
	float		rotation;
	bool		circle;
};

void Etqw_HudEntityGuiMessage( idPlayer* player, idEntity* entity, const char* guiMessage ) {
	etqwScript::idScriptObject* object = entity->GetEtqwScriptObject();
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "OnGuiMessage" ) : NULL;
	if ( func == NULL || player->GetEtqwScriptObject() == NULL ) {
		return;
	}
	Etqw_SetActionCommand( guiMessage );
	etqwScript::sdScriptHelper helper;
	helper.Push( player->GetEtqwScriptObject() );
	object->CallNonBlockingScriptEvent( func, helper );
}

void Etqw_HudEntityGuiScriptServerMessage( int clientNum, const idBitMsg& msg, bool network ) {
	int spawnId = msg.ReadInt();
	char message[ 1024 ];
	msg.ReadString( message, sizeof( message ) );
	idEntity* ent = clientNum >= 0 && clientNum < MAX_CLIENTS ? gameLocal.entities[ clientNum ] : NULL;
	idEntityPtr< idEntity > entityPtr;
	entityPtr.SetSpawnId( spawnId );
	idEntity* entity = entityPtr.GetEntity();
	if ( ent == NULL || entity == NULL || !ent->IsType( idPlayer::Type ) ) {
		return;
	}
	if ( network ) {
		Etqw_EntityNetworkMessage( static_cast< idPlayer* >( ent ), entity, message );
	} else {
		Etqw_HudEntityGuiMessage( static_cast< idPlayer* >( ent ), entity, message );
	}
}

static void CommandMapGuiMessage( idPlayer* player, idEntity* owner, const char* guiMessage ) {
	etqwScript::idScriptObject* object = owner->GetEtqwScriptObject();
	const sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "OnGuiMessage" ) : NULL;
	if ( func == NULL || player->GetEtqwScriptObject() == NULL ) {
		gameLocal.Warning( "Etqw_HudCommandMapClick: Gui Message on Command Map Icon on Entity with no Gui Interface" );
		return;
	}
	Etqw_SetActionCommand( guiMessage );
	etqwScript::sdScriptHelper helper;
	helper.Push( player->GetEtqwScriptObject() );
	object->CallNonBlockingScriptEvent( func, helper );
	gameLocal.Printf( "commandmap click: %s %s\n", owner->GetName(), guiMessage );
}

void Etqw_HudCommandMapServerMessage( int clientNum, const idBitMsg& msg ) {
	int spawnId = msg.ReadInt();
	char guiMessage[ MAX_STRING_CHARS ];
	msg.ReadString( guiMessage, sizeof( guiMessage ) );
	idEntity* ent = clientNum >= 0 && clientNum < MAX_CLIENTS ? gameLocal.entities[ clientNum ] : NULL;
	idEntityPtr< idEntity > ownerPtr;
	ownerPtr.SetSpawnId( spawnId );
	idEntity* owner = ownerPtr.GetEntity();
	if ( ent == NULL || owner == NULL || !ent->IsType( idPlayer::Type ) ) {
		return;
	}
	for ( int i = 0; i < sdCommandMapInfoManagerLocal::MAX_ICONS; i++ ) {
		sdCommandMapInfo* info = sdCommandMapInfoManager::GetInstance().GetInfo( i );
		if ( info != NULL && info->GetOwner() == owner && idStr::Icmp( info->GetGuiMessage(), guiMessage ) == 0 ) {
			CommandMapGuiMessage( static_cast< idPlayer* >( ent ), owner, guiMessage );
			return;
		}
	}
}

void Etqw_HudCommandMapGuiMessage( idPlayer* player, idEntity* owner, const char* guiMessage ) {
	if ( gameLocal.isClient ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_CMCLICK );
		msg.WriteInt( gameLocal.GetSpawnId( owner ) );
		msg.WriteString( guiMessage );
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}
	CommandMapGuiMessage( player, owner, guiMessage );
}

static etqwWorldIcon_t& WorldIcon( idEntity* owner ) {
	for ( int i = 0; i < worldIcons.Num(); i++ ) {
		if ( worldIcons[ i ].owner.GetEntity() == owner ) {
			return worldIcons[ i ];
		}
	}
	for ( int i = 0; i < worldIcons.Num(); i++ ) {
		if ( worldIcons[ i ].owner.GetEntity() == NULL ) {
			worldIcons.RemoveIndex( i );
			i--;
		}
	}
	etqwWorldIcon_t& icon = worldIcons.Alloc();
	icon.owner = owner;
	icon.enabled = false;
	icon.material = NULL;
	icon.size.Set( 16.0f, 16.0f );
	icon.position = EI_CENTER;
	icon.colorMode = EI_WHITE;
	icon.cutoff = 0.0f;
	icon.alphaScale = 1.0f;
	return icon;
}

ETQW_OBJECT_EVENT( idEntity, setIconAlphaScale ) {
	WorldIcon( self ).alphaScale = EventArgFloat( args, 0 );
}

const idMaterial* Etqw_HudActivePlayerIcon( int clientNum ) {
	idList< etqwPlayerIcon_t >& icons = playerIcons[ clientNum ];
	const idMaterial* best = NULL;
	int bestValue = -1;
	for ( int i = 0; i < icons.Num(); i++ ) {
		if ( icons[ i ].timeout != 0 && icons[ i ].timeout < gameLocal.time ) {
			icons[ i ].material = NULL;
		}
		if ( icons[ i ].material != NULL && icons[ i ].priority > bestValue ) {
			best = icons[ i ].material;
			bestValue = icons[ i ].priority;
		}
	}
	return best;
}

ETQW_OBJECT_EVENT( idPlayer, createIcon ) {
	const idMaterial* material = declManager->FindMaterial( EventArgString( args, 0 ), false );
	if ( material == NULL || self->entityNumber >= MAX_CLIENTS ) {
		sdProgram::ReturnInteger( -1 );
		return;
	}
	idList< etqwPlayerIcon_t >& icons = playerIcons[ self->entityNumber ];
	int i;
	for ( i = 0; i < icons.Num(); i++ ) {
		if ( icons[ i ].material == NULL || icons[ i ].material == material ) {
			break;
		}
	}
	if ( i >= icons.Num() ) {
		icons.Alloc();
	}
	int timeout = SEC2MS( EventArgFloat( args, 2 ) );
	icons[ i ].material = material;
	icons[ i ].priority = EventArgInt( args, 1 );
	icons[ i ].timeout = timeout <= 0 ? 0 : gameLocal.time + timeout;
	sdProgram::ReturnInteger( i );
}

ETQW_OBJECT_EVENT( idPlayer, freeIcon ) {
	int handle = EventArgInt( args, 0 );
	if ( self->entityNumber >= MAX_CLIENTS || handle < 0 || handle >= playerIcons[ self->entityNumber ].Num() ) {
		return;
	}
	playerIcons[ self->entityNumber ][ handle ].material = NULL;
}

ETQW_OBJECT_EVENT( idEntity, setIconEnabled ) {
	WorldIcon( self ).enabled = EventArgBool( args, 0 );
}

ETQW_OBJECT_EVENT( idEntity, setIconMaterial ) {
	WorldIcon( self ).material = declManager->FindMaterial( self->spawnArgs.GetString( EventArgString( args, 0 ) ), false );
}

ETQW_OBJECT_EVENT( idEntity, setIconSize ) {
	WorldIcon( self ).size.Set( EventArgFloat( args, 0 ), EventArgFloat( args, 1 ) );
}

ETQW_OBJECT_EVENT( idEntity, setIconColorMode ) {
	WorldIcon( self ).colorMode = EventArgInt( args, 0 );
}

ETQW_OBJECT_EVENT( idEntity, setIconPosition ) {
	WorldIcon( self ).position = EventArgInt( args, 0 );
}

ETQW_OBJECT_EVENT( idEntity, setIconCutoff ) {
	WorldIcon( self ).cutoff = EventArgFloat( args, 0 );
}

int Etqw_HudNumWorldIcons( void ) {
	return worldIcons.Num();
}

bool Etqw_HudWorldIcon( int index, idEntity*& owner, const idMaterial*& material, idVec2& size, bool& above, bool& teamColor, float& cutoff, float& alphaScale ) {
	const etqwWorldIcon_t& icon = worldIcons[ index ];
	owner = icon.owner.GetEntity();
	if ( owner == NULL || !icon.enabled ) {
		return false;
	}
	material = icon.material;
	size = icon.size;
	above = icon.position == EI_ABOVE;
	teamColor = icon.colorMode == EI_TEAM;
	cutoff = icon.cutoff;
	alphaScale = icon.alphaScale;
	return true;
}

void Etqw_HudCrosshairBegin( float distance ) {
	crosshairLineCount = 0;
	crosshairDistance = distance;
}

ETQW_OBJECT_EVENT( idPlayer, sendToolTip ) {
	Etqw_HudSendToolTip( self, EventArgInt( args, 0 ) );
}

void Etqw_HudSendToolTip( idPlayer* self, int index ) {
	if ( g_tooltipTimeScale.GetFloat() <= 0.0f ) {
		return;
	}
	if ( self != gameLocal.GetLocalPlayer() ) {
		return;
	}
	declType_t type = declManager->GetDeclTypeFromName( "toolTip" );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		return;
	}
	const idDeclEtqwGeneric* decl = static_cast< const idDeclEtqwGeneric* >( declManager->DeclByIndex( type, index ) );
	etqwGameRules* rules = Etqw_GetRules();
	if ( rules != NULL && rules->GetState() >= etqwGameRules::GS_GAMEREVIEW ) {
		return;
	}
	if ( index == toolTipIndex && gameLocal.time < toolTipEndTime ) {
		return;
	}
	for ( int i = 0; i < toolTips.Num(); i++ ) {
		if ( toolTips[ i ].index == index ) {
			return;
		}
	}
	if ( toolTipPlayCount.Num() <= index ) {
		int old = toolTipPlayCount.Num();
		toolTipPlayCount.SetNum( index + 1 );
		toolTipLastUsed.SetNum( index + 1 );
		for ( int i = old; i <= index; i++ ) {
			toolTipPlayCount[ i ] = 0;
			toolTipLastUsed[ i ] = -1;
		}
	}
	int maxPlayCount = decl->dict.GetInt( "maxPlayCount", "0" );
	if ( maxPlayCount > 0 && toolTipPlayCount[ index ] >= maxPlayCount ) {
		return;
	}
	int nextShowDelay = SEC2MS( decl->dict.GetFloat( "nextShowDelay", "0" ) );
	if ( toolTipLastUsed[ index ] >= 0 && gameLocal.time - toolTipLastUsed[ index ] < nextShowDelay ) {
		return;
	}
	etqwToolTip_t tip;
	tip.index = index;
	tip.text = Etqw_Localize( decl->dict.GetString( "text" ) );
	tip.length = SEC2MS( decl->dict.GetFloat( "length", "5" ) );
	if ( !decl->dict.GetBool( "useSoundLength" ) ) {
		tip.length = idMath::Ftoi( tip.length * g_tooltipTimeScale.GetFloat() );
	}
	if ( tip.text.Length() > 0 ) {
		toolTips.Append( tip );
	}
}

ETQW_SYS_EVENT( broadcastToolTip ) {
	idEntity* other = EventArgEntity( args, 1 );
	if ( other == NULL || !other->IsType( idPlayer::Type ) ) {
		gameLocal.Error( "sdSysCallThread::Event_BroadcastToolTip Supplied Entity is not a Player" );
	}
	declType_t type = declManager->GetDeclTypeFromName( "toolTip" );
	int index = EventArgInt( args, 0 );
	if ( type == DECL_MAX_TYPES || index < 0 || index >= declManager->GetNumDecls( type ) ) {
		gameLocal.Warning( "sdSysCallThread::Event_BroadcastToolTip Invalid Tooltip" );
		return;
	}
	Etqw_HudSendToolTip( static_cast< idPlayer* >( other ), index );
}

ETQW_OBJECT_EVENT( idPlayer, cancelToolTips ) {
	if ( self != gameLocal.GetLocalPlayer() ) {
		return;
	}
	toolTips.Clear();
	toolTipEndTime = 0;
	toolTipText.Clear();
	UI_HookToolTip( -1, NULL );
}

ETQW_OBJECT_EVENT( idPlayer, isToolTipPlaying ) {
	sdProgram::ReturnBoolean( self == gameLocal.GetLocalPlayer() && ( gameLocal.time < toolTipEndTime || toolTips.Num() > 0 ) );
}

int Etqw_HudCurrentToolTip( void ) {
	return gameLocal.time < toolTipEndTime ? toolTipIndex : -1;
}

ETQW_OBJECT_EVENT( idEntity, getGUI ) {
	const char* name = EventArgString( args, 0 );
	if ( idStr::Icmp( name, "hud" ) == 0 ) {
		sdProgram::ReturnInteger( 1 );
	} else if ( idStr::Icmp( name, "scoreboard" ) == 0 ) {
		sdProgram::ReturnInteger( 2 );
	} else {
		int handle = 0;
		if ( name[ 0 ] >= '0' && name[ 0 ] <= '2' && name[ 1 ] == '\0' ) {
			handle = Etqw_UISurfaceGuiHandle( self, name[ 0 ] - '0' );
		}
		sdProgram::ReturnInteger( handle != 0 ? handle : -1 );
	}
}

static const char* PlayerName( idPlayer* player ) {
	return va( "%s", Etqw_UserInfoName( player->entityNumber, player->name.c_str() ).c_str() );
}

static bool ToolTipMessage( const char* name, const idStrList& parms, idStr& out ) {
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "toolTip", name );
	if ( decl == NULL ) {
		return false;
	}
	idStr text;
	text.Fill( ' ', decl->GetTextLength() + 1 );
	decl->GetText( &text[ 0 ] );
	idLexer src( text.c_str(), text.Length(), decl->GetName(), DECL_LEXER_FLAGS );
	idStrList messages;
	idToken token;
	while ( src.ReadToken( &token ) ) {
		if ( token.Icmp( "text" ) != 0 ) {
			continue;
		}
		idToken value;
		if ( src.ReadToken( &value ) && value.type == TT_STRING ) {
			messages.Append( value );
		}
	}
	if ( messages.Num() == 0 ) {
		out.Clear();
		return true;
	}
	bool found;
	idStr message = Etqw_LocalizeRaw( messages[ gameLocal.random.RandomInt( messages.Num() ) ], found );
	idStr formatted;
	for ( int i = 0; i < message.Length(); i++ ) {
		if ( message[ i ] == '%' && i + 1 < message.Length() && message[ i + 1 ] >= 'a' && message[ i + 1 ] <= 'a' + 9 ) {
			int index = message[ i + 1 ] - 'a';
			formatted += index < parms.Num() ? parms[ index ].c_str() : "<EMPTY>";
			i++;
			continue;
		}
		formatted.Append( message[ i ] );
	}
	out = ReplaceKeys( formatted );
	return true;
}

static idStr ObituaryText( idPlayer* victim, idEntity* killerEnt, const idDeclEtqwGeneric* damageDecl ) {
	idPlayer* killerPlayer = killerEnt != NULL && killerEnt->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( killerEnt ) : NULL;
	const idDict& dict = damageDecl->dict;
	const char* obituary;
	if ( killerPlayer == NULL ) {
		const char* friendly = dict.GetString( "tt_obituary_unknown_friendly" );
		if ( killerEnt != NULL && victim->etqwGameTeam != NULL && killerEnt->etqwGameTeam == victim->etqwGameTeam && friendly[ 0 ] != '\0' ) {
			obituary = friendly;
		} else {
			obituary = dict.GetString( "tt_obituary_unknown" );
		}
		if ( obituary[ 0 ] == '\0' ) {
			return va( "%s killed by unknown (UNSPECIFIED METHOD OF DEATH on %s)", PlayerName( victim ), damageDecl->GetName() );
		}
	} else if ( killerPlayer == victim ) {
		obituary = dict.GetString( "tt_obituary_self" );
		if ( obituary[ 0 ] == '\0' ) {
			return va( "%s killed self (UNSPECIFIED METHOD OF DEATH on %s)", PlayerName( victim ), damageDecl->GetName() );
		}
	} else if ( Etqw_EntityAllegiance( victim, killerPlayer ) == ETQW_TA_FRIEND ) {
		obituary = dict.GetString( "tt_obituary_team_kill" );
		if ( obituary[ 0 ] == '\0' ) {
			return va( "%s^1 was team killed by ^0 %s ^0(UNSPECIFIED METHOD OF DEATH on %s)", PlayerName( victim ), PlayerName( killerPlayer ), damageDecl->GetName() );
		}
	} else {
		obituary = dict.GetString( "tt_obituary" );
		if ( obituary[ 0 ] == '\0' ) {
			return va( "%s died (UNSPECIFIED METHOD OF DEATH on %s)", PlayerName( victim ), damageDecl->GetName() );
		}
	}
	idStrList parms;
	parms.Append( PlayerName( victim ) );
	parms.Append( killerPlayer != NULL ? PlayerName( killerPlayer ) : "<UNKNOWN>" );
	idStr text;
	ToolTipMessage( obituary, parms, text );
	return text;
}

static void AddObituary( const idStr& text ) {
	gameLocal.Printf( "%s\n", text.c_str() );
	UI_AddChatLine( UI_CHAT_MODE_OBITUARY, text );
}

static void Obituary( idPlayer* victim, idEntity* attacker, const idDeclEtqwGeneric* damageDecl ) {
	UI_HookObituary( victim, attacker );
	AddObituary( ObituaryText( victim, attacker, damageDecl ) );
}

void Etqw_HudPlayerKilled( idPlayer* victim, idEntity* attacker ) {
	deaths[ victim->entityNumber ]++;
	idPlayer* killer = attacker != NULL && attacker->IsType( idPlayer::Type ) && attacker != victim ? static_cast< idPlayer* >( attacker ) : NULL;
	bool teamKill = killer != NULL && idStr::Icmp( killer->spawnArgs.GetString( "etqw_team" ), victim->spawnArgs.GetString( "etqw_team" ) ) == 0;
	if ( killer != NULL && !teamKill ) {
		kills[ killer->entityNumber ]++;
	}
	if ( gameLocal.isClient ) {
		return;
	}
	const idDeclEtqwGeneric* damageDecl = Etqw_FindGenericDecl( "damageDef", Etqw_CurrentPlayerDamage() );
	if ( damageDecl == NULL ) {
		UI_HookObituary( victim, attacker );
		AddObituary( killer != NULL ? va( "%s %s %s", PlayerName( killer ), teamKill ? "team killed" : "killed", PlayerName( victim ) ) : va( "%s died", PlayerName( victim ) ) );
		return;
	}
	Obituary( victim, attacker, damageDecl );
	if ( gameLocal.isServer ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_OBITUARY );
		msg.WriteByte( victim->entityNumber );
		msg.WriteInt( attacker != NULL ? gameLocal.GetSpawnId( attacker ) : -1 );
		msg.WriteString( damageDecl->GetName() );
		networkSystem->ServerSendReliableMessage( -1, msg );
	}
}

void Etqw_HudWriteScore( int clientNum, idBitMsgDelta& msg ) {
	msg.WriteShort( kills[ clientNum ] );
	msg.WriteShort( deaths[ clientNum ] );
}

void Etqw_HudClearScores( void ) {
	memset( kills, 0, sizeof( kills ) );
	memset( deaths, 0, sizeof( deaths ) );
}

void Etqw_HudReadScore( int clientNum, const idBitMsgDelta& msg ) {
	kills[ clientNum ] = msg.ReadShort();
	deaths[ clientNum ] = msg.ReadShort();
}

void Etqw_HudObituaryClientMessage( const idBitMsg& msg ) {
	int victimNum = msg.ReadByte();
	int attackerSpawnId = msg.ReadInt();
	char damageName[ MAX_STRING_CHARS ];
	msg.ReadString( damageName, sizeof( damageName ) );
	idEntity* victimEnt = victimNum >= 0 && victimNum < MAX_CLIENTS ? gameLocal.entities[ victimNum ] : NULL;
	if ( victimEnt == NULL || !victimEnt->IsType( idPlayer::Type ) ) {
		return;
	}
	idEntityPtr< idEntity > attackerPtr;
	attackerPtr.SetSpawnId( attackerSpawnId );
	const idDeclEtqwGeneric* damageDecl = Etqw_FindGenericDecl( "damageDef", damageName );
	if ( damageDecl == NULL ) {
		return;
	}
	Obituary( static_cast< idPlayer* >( victimEnt ), attackerPtr.GetEntity(), damageDecl );
}

void Etqw_HudAddMessage( idPlayer* player, const char* text, bool fromServer ) {
	if ( player != gameLocal.GetLocalPlayer() || text == NULL || text[ 0 ] == '\0' ) {
		return;
	}
	if ( fromServer ) {
		UI_AddChatLine( UI_CHAT_MODE_SAY, va( "Server: %s", text ) );
	} else {
		UI_AddChatLine( UI_CHAT_MODE_DEFAULT, text );
	}
}

static idStr ClassTitle( const char* playerClass ) {
	const idDeclEtqwGeneric* decl = Etqw_FindGenericDecl( "playerClass", playerClass );
	const idDict* info = decl != NULL ? decl->FindBlock( "info" ) : NULL;
	return info != NULL ? Etqw_Localize( info->GetString( "title" ) ) : playerClass;
}

static void UpdateToolTips( void ) {
	if ( g_tooltipTimeScale.GetFloat() <= 0.0f ) {
		toolTips.Clear();
		if ( toolTipText.Length() > 0 || toolTipEndTime != 0 ) {
			toolTipEndTime = 0;
			toolTipText.Clear();
			UI_HookToolTip( -1, NULL );
		}
		return;
	}
	if ( gameLocal.time < toolTipEndTime ) {
		return;
	}
	bool wasShowing = toolTipText.Length() > 0;
	toolTipText.Clear();
	if ( toolTips.Num() == 0 ) {
		if ( wasShowing ) {
			UI_HookToolTip( -1, NULL );
		}
		return;
	}
	toolTipText = toolTips[ 0 ].text;
	toolTipEndTime = gameLocal.time + toolTips[ 0 ].length;
	toolTipIndex = toolTips[ 0 ].index;
	if ( toolTipIndex >= 0 && toolTipIndex < toolTipPlayCount.Num() ) {
		toolTipPlayCount[ toolTipIndex ]++;
		toolTipLastUsed[ toolTipIndex ] = gameLocal.time;
	}
	toolTips.RemoveIndex( 0 );
	UI_HookToolTip( toolTipIndex, toolTipText );
}

static const idDict& TaskData( const etqwPlayerTask* task ) {
	const idDict* data = task->GetDecl()->FindBlock( "data" );
	return data != NULL ? *data : task->GetDict();
}

static bool TaskEligible( const etqwPlayerTask* task, idPlayer* player ) {
	idStr expression;
	const idKeyValue* kv = TaskData( task ).MatchPrefix( "require_eligible" );
	while ( kv != NULL ) {
		if ( kv->GetValue().Length() > 0 ) {
			if ( expression.Length() > 0 ) {
				expression = va( "( %s ) && ( %s )", expression.c_str(), kv->GetValue().c_str() );
			} else {
				expression = kv->GetValue();
			}
		}
		kv = TaskData( task ).MatchPrefix( "require_eligible", kv );
	}
	return expression.Length() == 0 || Etqw_CheckRequirements( expression, player, task->GetEntity() );
}

bool Etqw_TaskEligible( const etqwPlayerTask* task, idPlayer* player ) {
	return TaskEligible( task, player );
}

static const etqwPlayerTask* ObjectiveTask( idPlayer* player ) {
	etqwTaskManager* manager = Etqw_GetTaskManager();
	if ( manager == NULL || player->etqwGameTeam == NULL ) {
		return NULL;
	}
	for ( int i = 0; i < etqwTaskManager::MAX_TASKS; i++ ) {
		const etqwPlayerTask* task = manager->GetTask( i );
		if ( task == NULL || task->IsComplete() || TaskData( task ).GetBool( "task" ) || !TaskData( task ).GetBool( "objective" ) ) {
			continue;
		}
		if ( idStr::Icmp( TaskData( task ).GetString( "team" ), player->etqwGameTeam->GetLookupName() ) != 0 ) {
			continue;
		}
		return task;
	}
	return NULL;
}

static bool TaskAvailable( const etqwPlayerTask* task, idPlayer* player ) {
	if ( task == NULL || task->IsComplete() || task->IsUserCreated() || TaskData( task ).GetBool( "objective" ) ) {
		return false;
	}
	const char* team = TaskData( task ).GetString( "team" );
	if ( team[ 0 ] != '\0' && ( player->etqwGameTeam == NULL || idStr::Icmp( team, player->etqwGameTeam->GetLookupName() ) != 0 ) ) {
		return false;
	}
	return TaskEligible( task, player );
}

static float TaskRange( const etqwPlayerTask* task, idPlayer* player ) {
	idEntity* entity = task->GetEntity();
	return entity != NULL ? ( entity->GetPhysics()->GetOrigin() - player->GetPhysics()->GetOrigin() ).Length() : 0.0f;
}

static bool TaskBefore( const etqwPlayerTask* a, const etqwPlayerTask* b, idPlayer* player ) {
	int diff = TaskData( a ).GetInt( "priority" ) - TaskData( b ).GetInt( "priority" );
	if ( diff != 0 ) {
		return diff < 0;
	}
	return idMath::Ftoi( idMath::Ceil( TaskRange( a, player ) - TaskRange( b, player ) ) ) < 0;
}

static void BuildPlayerTaskList( idPlayer* player, idList< const etqwPlayerTask* >& list ) {
	list.Clear();
	etqwTaskManager* manager = Etqw_GetTaskManager();
	for ( int i = 0; manager != NULL && i < etqwTaskManager::MAX_TASKS; i++ ) {
		const etqwPlayerTask* task = manager->GetTask( i );
		if ( !TaskAvailable( task, player ) ) {
			continue;
		}
		int at = list.Num();
		while ( at > 0 && TaskBefore( task, list[ at - 1 ], player ) ) {
			at--;
		}
		list.Insert( task, at );
	}
}

static bool TaskFireTeam( idPlayer* player, idList< int >& members ) {
	members.Clear();
	if ( Etqw_PlayerFireTeam( player->entityNumber ) == NULL || player->etqwGameTeam == NULL ) {
		return false;
	}
	idStr name;
	bool isPrivate = false;
	for ( int i = 0; i < MAX_TASK_FIRETEAMS; i++ ) {
		if ( Etqw_FireTeamInfo( player->etqwGameTeam->GetIndex(), i, name, isPrivate, members ) && members.FindIndex( player->entityNumber ) != -1 ) {
			return true;
		}
	}
	members.Clear();
	return false;
}

static bool CanSelectTask( idPlayer* player ) {
	idList< int > members;
	return !TaskFireTeam( player, members ) || members[ 0 ] == player->entityNumber;
}

static void BuildTaskList( idPlayer* player, idList< const etqwPlayerTask* >& list ) {
	idList< int > members;
	if ( !TaskFireTeam( player, members ) ) {
		BuildPlayerTaskList( player, list );
		return;
	}
	list.Clear();
	if ( members[ 0 ] != player->entityNumber ) {
		return;
	}
	BuildPlayerTaskList( player, list );
	for ( int i = 0; i < members.Num(); i++ ) {
		idEntity* ent = gameLocal.entities[ members[ i ] ];
		if ( members[ i ] == player->entityNumber || ent == NULL || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idList< const etqwPlayerTask* > memberTasks;
		BuildPlayerTaskList( static_cast< idPlayer* >( ent ), memberTasks );
		if ( memberTasks.Num() > 0 ) {
			list.AddUnique( memberTasks[ 0 ] );
		}
	}
}

static int								remoteActiveTasks[ MAX_CLIENTS ];

static void SetActiveTask( const etqwPlayerTask* task ) {
	int handle = task != NULL ? task->GetHandle() : -1;
	UI_HookTaskSelected( activeTaskHandle, task );
	if ( gameLocal.isClient && handle != activeTaskHandle ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_ACTIVETASK );
		msg.WriteInt( handle );
		networkSystem->ClientSendReliableMessage( msg );
	}
	activeTask = task;
	activeTaskHandle = handle;
}

void Etqw_HudActiveTaskServerMessage( int clientNum, const idBitMsg& msg ) {
	int handle = msg.ReadInt();
	if ( clientNum >= 0 && clientNum < MAX_CLIENTS ) {
		remoteActiveTasks[ clientNum ] = handle >= 0 && handle < etqwTaskManager::MAX_TASKS ? handle + 1 : 0;
	}
}

static const etqwPlayerTask* ActiveTask( void ) {
	etqwTaskManager* manager = Etqw_GetTaskManager();
	if ( activeTaskHandle < 0 || manager == NULL || manager->GetTask( activeTaskHandle ) != activeTask ) {
		return NULL;
	}
	return activeTask;
}

void Etqw_HudBuildTaskList( idPlayer* player, idList< const etqwPlayerTask* >& list ) {
	BuildTaskList( player, list );
}

idPlayer* Etqw_HudTaskFireTeamLeader( idPlayer* player ) {
	idList< int > members;
	if ( !TaskFireTeam( player, members ) || members.Num() == 0 ) {
		return NULL;
	}
	idEntity* ent = gameLocal.entities[ members[ 0 ] ];
	if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
		return NULL;
	}
	return static_cast< idPlayer* >( ent );
}

const etqwPlayerTask* Etqw_HudPlayerActiveTask( idPlayer* player ) {
	const etqwPlayerTask* task = NULL;
	if ( gameLocal.GetLocalPlayer() == player ) {
		task = ActiveTask();
	} else if ( !gameLocal.isClient && player->entityNumber >= 0 && player->entityNumber < MAX_CLIENTS && remoteActiveTasks[ player->entityNumber ] > 0 ) {
		etqwTaskManager* manager = Etqw_GetTaskManager();
		task = manager != NULL ? manager->GetTask( remoteActiveTasks[ player->entityNumber ] - 1 ) : NULL;
	}
	return task;
}

ETQW_OBJECT_EVENT( idPlayer, getActiveTask ) {
	const etqwPlayerTask* task = Etqw_HudPlayerActiveTask( self );
	sdProgram::ReturnObject( task != NULL ? task->GetEtqwScriptObject() : NULL );
}

static void UpdateActiveTask( idPlayer* player, idList< const etqwPlayerTask* >& list ) {
	BuildTaskList( player, list );
	if ( activeTaskHandle >= 0 && ( ActiveTask() == NULL || list.FindIndex( activeTask ) == -1 ) ) {
		SetActiveTask( NULL );
		manualTaskSelection = false;
	}
	if ( !manualTaskSelection && activeTaskHandle < 0 && list.Num() > 0 && CanSelectTask( player ) ) {
		SetActiveTask( list[ 0 ] );
	}
}

bool Etqw_HudTaskAvailable( const etqwPlayerTask* task, idPlayer* player ) {
	return TaskAvailable( task, player );
}

void Etqw_HudRetailThink( idPlayer* player ) {
	UpdateToolTips();
	idList< const etqwPlayerTask* > tasks;
	UpdateActiveTask( player, tasks );
}

static void SelectNextTask( idPlayer* player ) {
	idList< const etqwPlayerTask* > tasks;
	UpdateActiveTask( player, tasks );
	if ( tasks.Num() == 0 ) {
		const char* sound = player->spawnArgs.GetString( "snd_no_mission", "sounds/ui/main/bad" );
		if ( gameSoundWorld != NULL && declManager->FindSound( sound, false ) != NULL ) {
			gameSoundWorld->PlayShaderDirectly( sound, SND_CHANNEL_ANY );
		}
		return;
	}
	if ( ObjectiveTask( player ) != NULL ) {
		tasks.Insert( NULL, 0 );
	}
	const etqwPlayerTask* task = ActiveTask();
	int index = tasks.FindIndex( task );
	if ( index == -1 ) {
		index = tasks.Num() - 1;
	}
	int num = Min( MAX_CHOOSABLE_TASKS + 1, tasks.Num() );
	index = ( index + 1 ) % num;
	if ( tasks[ index ] != task ) {
		UI_HookTaskIndex( index, num );
	}
	SetActiveTask( tasks[ index ] );
	manualTaskSelection = true;
}


void Etqw_HudAddChatLine( const char* text ) {
	idStr line = text;
	line.StripTrailing( '\n' );
	if ( line.Length() == 0 ) {
		return;
	}
	chatLines.Append( line );
	while ( chatLines.Num() > MAX_CHAT_LINES ) {
		chatLines.RemoveIndex( 0 );
	}
}

ETQW_OBJECT_EVENT( idPlayer, getCrosshairTitle ) {
	idStrList values;
	values.Append( "" );
	if ( EventArgBool( args, 0 ) && Etqw_PlayerIsDisguised( self ) ) {
		idPlayer* other = Etqw_PlayerDisguiseClient( self );
		values.Append( other != NULL ? idStr( PlayerName( other ) ) : idStr( Etqw_PlayerDisguiseName( self ) ) );
		values.Append( "" );
		values.Append( ClassTitle( Etqw_PlayerDisguiseClass( self ) ) );
	} else {
		values.Append( PlayerName( self ) );
		values.Append( "" );
		values.Append( ClassTitle( self->spawnArgs.GetString( "etqw_class" ) ) );
	}
	idStr title = LocalizeWithArgs( "guis/game/crosshair_title", values );
	title.StripLeading( ' ' );
	ReturnWide( title );
}

static void Etqw_CommandMap_f( const idCmdArgs& args ) {
	UI_HookToggleCommandMap();
}

static void Etqw_ZoomInCommandMap_f( const idCmdArgs& args ) {
	g_commandMapZoom.SetFloat( g_commandMapZoom.GetFloat() - g_commandMapZoomStep.GetFloat() );
}

static void Etqw_ZoomOutCommandMap_f( const idCmdArgs& args ) {
	g_commandMapZoom.SetFloat( g_commandMapZoom.GetFloat() + g_commandMapZoomStep.GetFloat() );
}

static void Etqw_SayFireteam_f( const idCmdArgs& args ) {
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player == NULL || !gameLocal.isMultiplayer ) {
		return;
	}
	if ( args.Argc() < 2 ) {
		gameLocal.Printf( "usage: sayFireteam <text>\n" );
		return;
	}
	idStr text = args.Args();
	if ( text.Length() == 0 ) {
		return;
	}
	if ( gameLocal.isClient ) {
		idBitMsg msg;
		byte buffer[ MAX_GAME_MESSAGE_SIZE ];
		msg.Init( buffer, sizeof( buffer ) );
		msg.BeginWriting();
		msg.WriteByte( GAME_RELIABLE_MESSAGE_ETQW_FIRETEAMCHAT );
		msg.WriteString( text, -1, false );
		networkSystem->ClientSendReliableMessage( msg );
		return;
	}
	if ( Etqw_PlayerFireTeam( player->entityNumber ) == NULL ) {
		gameLocal.Printf( "sayFireteam: you are not in a fireteam\n" );
		return;
	}
	Etqw_HudSayFireteam( player, text );
}

void Etqw_HudSayFireteam( idPlayer* player, const char* text ) {
	etqwFireTeam_t* fireTeam = Etqw_PlayerFireTeam( player->entityNumber );
	if ( fireTeam == NULL || Etqw_AdminChatBlocked( player->entityNumber, true ) ) {
		return;
	}
	idStr name = va( "%s%s", PlayerName( player ), Etqw_ChatLocation( player ).c_str() );
	idStr uiLocation;
	if ( g_showChatLocation.GetBool() ) {
		uiLocation = va( ", ^L%s^0", Etqw_LocationText( player->GetPhysics()->GetOrigin() ).c_str() );
	}
	idStr uiLine = va( "%s%s: %s", PlayerName( player ), uiLocation.c_str(), text );
	idBitMsg msg;
	byte buffer[ MAX_GAME_MESSAGE_SIZE ];
	msg.Init( buffer, sizeof( buffer ) );
	msg.BeginWriting();
	msg.WriteByte( GAME_RELIABLE_MESSAGE_CHAT );
	msg.WriteString( name );
	msg.WriteString( text, -1, false );
	msg.WriteByte( UI_CHAT_MODE_SAY_FIRETEAM );
	msg.WriteString( uiLine, -1, false );
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( Etqw_PlayerFireTeam( i ) != fireTeam ) {
			continue;
		}
		if ( i == gameLocal.localClientNum ) {
			gameLocal.mpGame.AddChatLine( "%s^0: %s", name.c_str(), text );
			UI_AddChatLine( UI_CHAT_MODE_SAY_FIRETEAM, uiLine.c_str() );
		} else if ( !Etqw_IsBot( i ) ) {
			networkSystem->ServerSendReliableMessage( i, msg );
		}
	}
}

void Etqw_HudFireteamChatServerMessage( int clientNum, const idBitMsg& msg ) {
	char text[ 128 ];
	msg.ReadString( text, sizeof( text ) );
	idEntity* ent = clientNum >= 0 && clientNum < MAX_CLIENTS ? gameLocal.entities[ clientNum ] : NULL;
	if ( ent == NULL || !ent->IsType( idPlayer::Type ) || text[ 0 ] == '\0' ) {
		return;
	}
	Etqw_HudSayFireteam( static_cast< idPlayer* >( ent ), text );
}

static void Etqw_TaskMenu_f( const idCmdArgs& args ) {
	idPlayer* player = gameLocal.GetLocalPlayer();
	if ( player == NULL || player->etqwGameTeam == NULL ) {
		return;
	}
	SelectNextTask( player );
}

void Etqw_HudInit( void ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		remoteActiveTasks[ i ] = -1;
	}
	sdCommandMapInfoManager::GetInstance().Init();
	cmdSystem->AddCommand( "_commandmap", Etqw_CommandMap_f, CMD_FL_GAME, "toggles the full screen command map" );
	cmdSystem->AddCommand( "zoomInCommandMap", Etqw_ZoomInCommandMap_f, CMD_FL_GAME, "zoom in the command map" );
	cmdSystem->AddCommand( "zoomOutCommandMap", Etqw_ZoomOutCommandMap_f, CMD_FL_GAME, "zoom out the command map" );
	cmdSystem->AddCommand( "sayFireteam", Etqw_SayFireteam_f, CMD_FL_GAME, "fireteam text chat" );
	cmdSystem->AddCommand( "_taskmenu", Etqw_TaskMenu_f, CMD_FL_GAME, "selects the next available task" );
	Etqw_MenusInit();
}

void Etqw_HudMapShutdown( void ) {
	toolTips.Clear();
	toolTipText.Clear();
	toolTipEndTime = 0;
	toolTipIndex = -1;
	for ( int i = 0; i < toolTipLastUsed.Num(); i++ ) {
		toolTipLastUsed[ i ] = -1;
	}
	locArgs.Clear();
	chatLines.Clear();
	SetActiveTask( NULL );
	manualTaskSelection = false;
	Etqw_MenusMapShutdown();
	sdCommandMapInfoManager::GetInstance().Clear();
	worldIcons.Clear();
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		playerIcons[ i ].Clear();
	}
	Etqw_HudClearScores();
	localizeCache.Clear();
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		remoteActiveTasks[ i ] = -1;
	}
}
