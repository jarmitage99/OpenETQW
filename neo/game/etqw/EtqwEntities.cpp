#include "sys/platform.h"
#include "idlib/math/Quat.h"
#include "renderer/ModelManager.h"
#include "renderer/Model.h"
#include "framework/FileSystem.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Misc.h"

#include "etqw/EtqwEntities.h"
#include "etqw/EtqwPhysicsSimple.h"
#include "physics/Physics_SimpleRigidBody.h"
#include "etqw/EtqwDamage.h"
#include "etqw/script/Script_Interface.h"
#include "etqw/script/Script_Events.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/EtqwInventory.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwPlayer.h"

idCVar g_etqwTeam( "g_etqwTeam", "gdf", CVAR_GAME | CVAR_ARCHIVE | CVAR_USERINFO, "team of the local player, gdf or strogg" );

idEntity *Etqw_SelectSpawnPoint( const char *teamName ) {
	idList<idEntity *> base, team, any;
	idStr teamClass = va( "info_team_%s_spawn", teamName );

	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( idPlayerStart::Type ) ) {
			continue;
		}
		any.Append( ent );
		if ( teamClass.Icmp( ent->spawnArgs.GetString( "classname" ) ) != 0 ) {
			continue;
		}
		team.Append( ent );
		if ( idStr::FindText( ent->spawnArgs.GetString( "owner" ), "base", false ) >= 0 ) {
			base.Append( ent );
		}
	}
	idList<idEntity *> &list = base.Num() ? base : ( team.Num() ? team : any );
	if ( !list.Num() ) {
		return NULL;
	}
	return list[ gameLocal.random.RandomInt( list.Num() ) ];
}

idCVar g_etqwSpec( "g_etqwSpec", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER, "ETQW detail level for the map's drawSpec / shadowSpec keys: 0 low, 1 medium, 2 high (needs a map restart)", 0, 2 );

int Etqw_SpecLevel( const char *spec ) {
	if ( !idStr::Icmp( spec, "high" ) ) {
		return 2;
	}
	if ( !idStr::Icmp( spec, "med" ) || !idStr::Icmp( spec, "medium" ) ) {
		return 1;
	}
	return 0;
}

static int Etqw_ConstructibleStartState( const char *name ) {
	static const idMapFile *cachedMap = NULL;
	static int cachedEntities = -1;
	static idDict *statesDict = NULL;
	const idMapFile *map = gameLocal.GetLevelMap();
	if ( !map ) {
		return -1;
	}
	if ( !statesDict ) {
		statesDict = new idDict;
	}
	idDict &states = *statesDict;
	if ( map != cachedMap || map->GetNumEntities() != cachedEntities ) {
		cachedMap = map;
		cachedEntities = map->GetNumEntities();
		states.Clear();
		for ( int i = 0; i < map->GetNumEntities(); i++ ) {
			const idDict &ent = map->GetEntity( i )->epairs;
			const char *remove = ent.GetString( "construction_remove" );
			const char *constructed = ent.GetString( "constructed" );
			if ( !remove[0] && !constructed[0] ) {
				continue;
			}
			const bool built = ent.GetBool( "start_constructed" );
			if ( remove[0] ) {
				states.Set( remove, built ? "0" : "1" );
			}
			if ( constructed[0] && built ) {
				states.Set( constructed, "1" );
			}
		}
	}
	const idKeyValue *kv = states.FindKey( name );
	return kv ? atoi( kv->GetValue() ) : -1;
}

typedef struct {
	const char *	file;
	idStr			map;
	idHashIndex		hash;
	idStrList		names;
} etqwMapList_t;

static bool Etqw_MapListHas( etqwMapList_t &list, const char *name ) {
	idStr mapName = gameLocal.GetMapName();
	mapName.StripPath();
	mapName.StripFileExtension();
	if ( mapName.Icmp( list.map ) != 0 ) {
		list.map = mapName;
		list.hash.Clear();
		list.names.Clear();
		idLexer src( list.file, LEXFL_NOERRORS | LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES );
		idToken map, ent;
		while ( src.IsLoaded() && src.ReadToken( &map ) && src.ReadToken( &ent ) ) {
			if ( !map.Icmp( mapName ) ) {
				list.hash.Add( list.hash.GenerateKey( ent.c_str(), false ), list.names.Append( ent ) );
			}
		}
	}
	for ( int i = list.hash.First( list.hash.GenerateKey( name, false ) ); i != -1; i = list.hash.Next( i ) ) {
		if ( !list.names[i].Icmp( name ) ) {
			return true;
		}
	}
	return false;
}

static bool Etqw_HiddenByMapScript( const char *name ) {
	static etqwMapList_t *list = NULL;
	if ( !list ) {
		list = new etqwMapList_t;
		list->file = "maps/etqwport_initobjectives.txt";
	}
	return Etqw_MapListHas( *list, name );
}

static bool Etqw_VehiclePadActive( const char *name ) {
	static etqwMapList_t *list = NULL;
	if ( !list ) {
		list = new etqwMapList_t;
		list->file = "maps/etqwport_vehiclepads.txt";
	}
	return Etqw_MapListHas( *list, name );
}

static idCVar g_etqwVehicles( "g_etqwVehicles", "1", CVAR_GAME | CVAR_BOOL, "the vehicles of the spawn pads active at the start of a match (map restart)" );

const char *Etqw_RemapSpawnClass( const char *spawnClass, const idDict &args ) {
	if ( Etqw_SpecLevel( args.GetString( "drawSpec", "low" ) ) > g_etqwSpec.GetInteger() ) {
		return NULL;
	}
	const bool scriptsActive = etqwScript::gameProgram != NULL;
	if ( !scriptsActive && Etqw_HiddenByMapScript( args.GetString( "name" ) ) ) {
		return NULL;
	}

	if ( !idStr::Icmp( args.GetString( "scriptobject" ), "auto_respawn" ) ) {
		if ( !g_etqwVehicles.GetBool() ) {
			return NULL;
		}
		if ( !scriptsActive && !Etqw_VehiclePadActive( args.GetString( "name" ) ) ) {
			return NULL;
		}
		return "etqwVehiclePad";
	}

	static const char *remap[][2] = {
		{ "sdVehicle_RigidBody",	"etqwVehicle" },
		{ "sdWalker",			"etqwVehicle" },
		{ "sdJetPack",			"etqwVehicle" },
		{ "sdLODEntity",		"etqwLODEntity" },
		{ "sdInstStatic",		"etqwInstStatic" },
		{ "sdModelStatic",		"etqwModelStatic" },
		{ "sdAtmosphere",		"etqwAtmosphere" },
		{ "sdAmbientLight",		"etqwAmbientLight" },
		{ "sdImposterEntity",	NULL },
		{ "sdStuffSystem",		"etqwStuffSystem" },
		{ "sdLadderEntity",		"idStaticEntity" },
		{ "sdAdEntity",			"idStaticEntity" },
		{ "idProjectile_RigidBody",	"etqwProjectile" },
		{ "sdProjectile_Parabolic",	"etqwProjectile" },
		{ "sdScriptEntity_Projectile", "etqwProjectile" },
		{ "sdClientProjectile_Parabolic", "etqwProjectile" },
		{ "sdDeliveryVehicle",	"etqwDeliveryVehicle" },
		{ "sdRepairDrone",		"etqwRepairDrone" },
		{ "sdPlayZoneEntity",	"etqwPlayZoneEntity" },
		{ "sdPlayZoneMarker",	"etqwPlayZoneMarker" },
		{ "idAASObstacleEntity",	"etqwAASObstacle" },
		{ "sdTeleporter",		"etqwTeleporter" },
		{ "sdJumpPad",			"etqwJumpPad" },
		{ "sdGeneralMover",		"etqwGeneralMover" },
		{ "sdMiscFlare",		"etqwFlare" },
		{ "sdPlayerBody",		"etqwPlayerBody" },
		{ NULL, NULL }
	};

	if ( !scriptsActive ) {
		const char *scriptObject = args.GetString( "scriptobject" );
		const int startState = Etqw_ConstructibleStartState( args.GetString( "name" ) );
		if ( startState == 0 ) {
			return NULL;
		}
		if ( startState < 0 && !idStr::Icmpn( scriptObject, "constructible", 13 ) && idStr::Icmpn( scriptObject, "constructible_materials", 23 ) ) {
			return NULL;
		}
	}
	if ( !scriptsActive ) {
		idStr model = args.GetString( "model" );
		idStr ext;
		model.ExtractFileExtension( ext );
		if ( !ext.Icmp( "lwo" ) || !ext.Icmp( "ase" ) ) {
			model.StripPath();
			model.StripFileExtension();
			model.ToLower();
			static const char *destroyedTokens[] = { "_destroyed", "_destr", "_damaged", "_broken", "_busted", NULL };
			for ( int i = 0; destroyedTokens[i]; i++ ) {
				if ( model.Find( destroyedTokens[i] ) >= 0 ) {
					return NULL;
				}
			}
		}
	}
	if ( idClass::GetClass( spawnClass ) ) {
		return spawnClass;
	}
	if ( !idStr::Icmp( spawnClass, "sdScriptEntity" ) && !idStr::Icmp( args.GetString( "scriptobject" ), "synced_effect" ) ) {
		return "rvEffect";
	}
	for ( int i = 0; remap[i][0]; i++ ) {
		if ( !idStr::Icmp( spawnClass, remap[i][0] ) ) {
			return remap[i][1];
		}
	}
	if ( scriptsActive && ( !idStr::Icmp( spawnClass, "sdScriptEntity" ) || !idStr::Icmp( spawnClass, "sdSpawnController" ) ) ) {
		return "etqwScriptEntity";
	}
	if ( scriptsActive && !idStr::Icmp( spawnClass, "sdDefenceTurret" ) ) {
		return "etqwDefenceTurret";
	}
	const char *model = args.GetString( "model" );
	if ( model[0] && !args.GetBool( "etqw_nomodel" ) ) {
		idStr ext;
		idStr( model ).ExtractFileExtension( ext );
		if ( !ext.Icmp( "lwo" ) || !ext.Icmp( "ase" ) || !ext.Icmp( "modelb" ) ) {
			return "idStaticEntity";
		}
		if ( model[0] == '<' && !idStr::Icmpn( args.GetString( "scriptobject" ), "destructible", 12 ) ) {
			return "idStaticEntity";
		}
		if ( !idStr::Icmp( spawnClass, "sdLiquid" ) ) {
			return "etqwLiquid";
		}
		if ( ( !idStr::Icmp( spawnClass, "sdScriptEntity" ) || !idStr::Icmp( spawnClass, "sdDefenceTurret" ) ) &&
			declManager->FindType( DECL_MODELDEF, model, false ) ) {
			return "etqwProp";
		}
	}
	if ( scriptsActive ) {
		return "etqwScriptEntity";
	}
	return NULL;
}

class etqwLiquid : public idStaticEntity {
public:
	CLASS_PROTOTYPE( etqwLiquid );

	void					Spawn( void );
};

CLASS_DECLARATION( idStaticEntity, etqwLiquid )
END_CLASS

void etqwLiquid::Spawn( void ) {
	idClipModel *clipModel = GetPhysics()->GetClipModel();
	int contents;
	if ( clipModel != NULL && collisionModelManager->GetModelContents( clipModel->Handle(), contents ) ) {
		GetPhysics()->SetContents( contents );
	}
}

CLASS_DECLARATION( idEntity, etqwLODEntity )
END_CLASS

etqwLODEntity::etqwLODEntity( void ) {
}

etqwLODEntity::~etqwLODEntity( void ) {
	for ( int i = 0; i < renderHandles.Num(); i++ ) {
		gameRenderWorld->FreeEntityDef( renderHandles[i] );
	}
	clipModels.DeleteContents( true );
}

void etqwLODEntity::Spawn( void ) {
	renderEntities.SetNum( 0 );
	for ( int i = 0; ; i++ ) {
		const char *modelName = spawnArgs.GetString( va( "model%d", i ), NULL );
		if ( !modelName ) {
			break;
		}
		if ( Etqw_SpecLevel( spawnArgs.GetString( va( "drawSpec%d", i ), "low" ) ) > g_etqwSpec.GetInteger() ) {
			continue;
		}
		idRenderModel *model = renderModelManager->CheckModel( modelName );
		if ( !model ) {
			gameLocal.DPrintf( "lodentity: model '%s' not found\n", modelName );
			continue;
		}

		renderEntity_t re;
		memset( &re, 0, sizeof( re ) );
		re.hModel = model;
		re.bounds = model->Bounds();
		re.axis = mat3_identity;
		re.origin = vec3_origin;
		re.entityNum = entityNumber;
		re.shaderParms[ SHADERPARM_RED ] = 1.0f;
		re.shaderParms[ SHADERPARM_GREEN ] = 1.0f;
		re.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
		re.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
		re.noShadow = spawnArgs.GetBool( va( "noShadows%d", i ) );
		re.maxVisDist = spawnArgs.GetFloat( va( "maxvisdist%d", i ), "0" );
		re.minVisDist = spawnArgs.GetFloat( va( "minvisdist%d", i ), "0" );
		re.visDistFalloff = spawnArgs.GetFloat( va( "visDistFalloff%d", i ), "0.25" );
		if ( re.minVisDist > 0.0f ) {
			for ( int j = 0; spawnArgs.GetString( va( "model%d", j ), NULL ); j++ ) {
				if ( j != i && idMath::Fabs( spawnArgs.GetFloat( va( "maxvisdist%d", j ), "0" ) - re.minVisDist ) < 1.0f ) {
					re.minVisDistFalloff = spawnArgs.GetFloat( va( "visDistFalloff%d", j ), "0.25" );
					break;
				}
			}
		}
		re.noSunShadow = spawnArgs.GetBool( va( "dontCastFromAtmosLight%d", i ), "0" );
		renderHandles.Append( gameRenderWorld->AddEntityDef( &re ) );

		if ( re.minVisDist > 0.0f ) {
			continue;
		}

		if ( collisionModelManager->FindModelHandle( modelName ) >= 0 ) {
			AddClipModel( modelName, vec3_origin, mat3_identity );
		}

		for ( int j = 0; ; j++ ) {
			const char *cmName = spawnArgs.GetString( va( "cm_model%d_%d", i, j ), NULL );
			if ( !cmName ) {
				break;
			}
			const idVec3 origin = spawnArgs.GetVector( va( "cmodel%d_%d_origin", i, j ), "0 0 0" );
			const idMat3 axis = spawnArgs.GetMatrix( va( "cmodel%d_%d_axis", i, j ), "1 0 0 0 1 0 0 0 1" );
			AddClipModel( cmName, origin, axis );
		}
	}
}

void etqwLODEntity::AddClipModel( const char *modelName, const idVec3 &origin, const idMat3 &axis ) {
	if ( !idClipModel::CheckModel( modelName ) ) {
		gameLocal.DPrintf( "lodentity: no collision model '%s'\n", modelName );
		return;
	}
	idClipModel *clip = new idClipModel( modelName );
	if ( !clip->GetContents() ) {
		clip->SetContents( CONTENTS_SOLID );
	}
	clip->Link( gameLocal.clip, this, clipModels.Num() + 1, origin, axis );
	clipModels.Append( clip );
}

CLASS_DECLARATION( idEntity, etqwInstStatic )
END_CLASS

etqwInstStatic::etqwInstStatic( void ) {
}

etqwInstStatic::~etqwInstStatic( void ) {
	for ( int i = 0; i < mergedHandles.Num(); i++ ) {
		gameRenderWorld->FreeEntityDef( mergedHandles[i] );
	}
	for ( int i = 0; i < mergedModels.Num(); i++ ) {
		renderModelManager->FreeModel( mergedModels[i] );
	}
	clipModels.DeleteContents( true );
}

static idCVar g_etqwImposters( "g_etqwImposters", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "draw distant instanced trees as billboards (needs a map restart)" );
static idCVar g_etqwImposterMaxDistScale( "g_etqwImposterMaxDistScale", "2", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "billboards are drawn up to this many times the maxVisDist of the full models (needs a map restart)" );
static idCVar g_etqwImposterDistScale( "g_etqwImposterDistScale", "4", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "trees switch to billboards at this many times their height (needs a map restart)" );

void idDeclEtqwImposter::FreeData( void ) {
	material = NULL;
	origin.Zero();
	scaleX = scaleY = 1.0f;
	numAngles = 1;
	views.Clear();
}

bool idDeclEtqwImposter::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );
	FreeData();

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "material" ) ) {
			src.ReadToken( &token );
			material = declManager->FindMaterial( token );
		} else if ( !token.Icmp( "origin" ) ) {
			origin.x = src.ParseFloat();
			origin.y = src.ParseFloat();
			origin.z = src.ParseFloat();
		} else if ( !token.Icmp( "scalex" ) ) {
			scaleX = src.ParseFloat();
		} else if ( !token.Icmp( "scaley" ) ) {
			scaleY = src.ParseFloat();
		} else if ( !token.Icmp( "numAngles" ) ) {
			numAngles = src.ParseInt();
		} else if ( !token.Icmp( "screenScale" ) || !token.Icmp( "tileSize" ) ) {
			src.ParseFloat();
		} else if ( !token.Icmp( "SubImage" ) ) {
			etqwImposterView_t view;
			memset( &view, 0, sizeof( view ) );
			int numTexCoords = 0;
			src.ExpectTokenString( "{" );
			while ( src.ReadToken( &token ) && token != "}" ) {
				if ( !token.Icmp( "min" ) ) {
					view.rectMin.x = src.ParseFloat();
					view.rectMin.y = src.ParseFloat();
				} else if ( !token.Icmp( "max" ) ) {
					view.rectMax.x = src.ParseFloat();
					view.rectMax.y = src.ParseFloat();
				} else if ( !token.Icmp( "texCoord" ) && numTexCoords < 4 ) {
					view.texCoords[numTexCoords].x = src.ParseFloat();
					view.texCoords[numTexCoords].y = src.ParseFloat();
					numTexCoords++;
				}
			}
			views.Append( view );
		}
	}
	if ( !material || views.Num() == 0 ) {
		FreeData();
	}
	return true;
}

void Etqw_RegisterImposterDecls( void ) {
	declManager->RegisterDeclType( "imposter", DECL_ETQW_IMPOSTER, idDeclAllocator<idDeclEtqwImposter> );
	declManager->RegisterDeclFolder( "imposters", ".imp", DECL_ETQW_IMPOSTER );
	declManager->RegisterDeclType( "stuffType", DECL_ETQW_STUFFTYPE, idDeclAllocator<idDeclEtqwStuffType> );
	declManager->RegisterDeclFolder( "stuff", ".stuff", DECL_ETQW_STUFFTYPE );
}

bool idDeclEtqwStuffType::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );
	FreeData();
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "model" ) ) {
			src.ReadToken( &token );
			models.Append( token );
		}
	}
	return true;
}

static idCVar g_etqwStuff( "g_etqwStuff", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "spawn the ETQW stuff: grass, rubbish and small rocks (needs a map restart)" );

CLASS_DECLARATION( idEntity, etqwStuffSystem )
END_CLASS

etqwStuffSystem::~etqwStuffSystem( void ) {
	if ( gameRenderWorld ) {
		gameRenderWorld->SetEtqwStuff( NULL, 0 );
	}
}

void etqwStuffSystem::Spawn( void ) {
	if ( !g_etqwStuff.GetBool() ) {
		return;
	}
	idStr mapName = gameLocal.GetMapName();
	mapName.StripPath();
	mapName.StripFileExtension();
	const idStr fileName = va( "stuff/%s/stuff.clustb", mapName.c_str() );
	idFile *file = fileSystem->OpenFileRead( fileName );
	if ( !file ) {
		return;
	}
	idStr version;
	file->ReadString( version );
	if ( version.Icmp( "Version 2" ) ) {
		gameLocal.Warning( "%s: unknown version '%s'", fileName.c_str(), version.c_str() );
		fileSystem->CloseFile( file );
		return;
	}

	idList<etqwStuffLayer_t> layers;
	idList< idList<etqwStuffInstance_t> * > instanceLists;
	const int length = file->Length();
	while ( file->Tell() < length ) {
		int numTypes = 0;
		if ( file->ReadInt( numTypes ) != sizeof( int ) || numTypes <= 0 || numTypes > 64 ) {
			break;
		}
		idStr typeName;
		for ( int i = 0; i < numTypes; i++ ) {
			file->ReadString( typeName );
		}
		float distanceScale = 1.0f;
		int numInstances = 0;
		file->ReadFloat( distanceScale );
		if ( file->ReadInt( numInstances ) != sizeof( int ) || numInstances < 0 || numInstances > ( 1 << 24 ) ) {
			break;
		}

		const idDeclEtqwStuffType *type = static_cast<const idDeclEtqwStuffType *>( declManager->FindType( DECL_ETQW_STUFFTYPE, typeName, false ) );
		etqwStuffLayer_t layer;
		memset( &layer, 0, sizeof( layer ) );
		if ( type ) {
			for ( int m = 0; m < type->models.Num() && layer.numModels < 16; m++ ) {
				idRenderModel *model = renderModelManager->FindModel( type->models[m] );
				if ( model && !model->IsDefaultModel() ) {
					layer.models[ layer.numModels++ ] = model;
				}
			}
		}
		if ( !layer.numModels ) {
			gameLocal.Warning( "%s: stuff type '%s' has no models", fileName.c_str(), typeName.c_str() );
			file->Seek( numInstances * 36, FS_SEEK_CUR );
			continue;
		}

		idList<etqwStuffInstance_t> *instances = new idList<etqwStuffInstance_t>;
		instances->SetNum( numInstances );
		unsigned int seed = numInstances;
		for ( int i = 0; i < numInstances; i++ ) {
			idVec3 origin, angles, color;
			file->ReadVec3( origin );
			file->ReadVec3( angles );
			file->ReadVec3( color );
			seed = 69069 * seed + 1;
			etqwStuffInstance_t &inst = (*instances)[i];
			inst.origin = origin;
			inst.axis = idAngles( angles.x, angles.y, angles.z ).ToMat3();
			for ( int k = 0; k < 3; k++ ) {
				inst.color[k] = (byte)idMath::ClampInt( 0, 255, idMath::Ftoi( color[k] * 255.0f ) );
			}
			inst.model = (byte)( ( seed & 0x7fff ) % layer.numModels );
		}
		layer.distanceScale = distanceScale > 0.0f ? distanceScale : 1.0f;
		layer.instances = instances->Ptr();
		layer.numInstances = numInstances;
		layers.Append( layer );
		instanceLists.Append( instances );
	}
	fileSystem->CloseFile( file );

	gameRenderWorld->SetEtqwStuff( layers.Ptr(), layers.Num() );
	instanceLists.DeleteContents( true );
}

void etqwInstStatic::AddImposterModel( const idDeclEtqwImposter *imposter, const idList<imposterPlacement_t> &placements ) {
	if ( !placements.Num() ) {
		return;
	}
	const int numAngles = Max( 1, Min( imposter->numAngles, imposter->views.Num() ) );
	const float sector = idMath::Cos( idMath::PI / numAngles ) - 0.01f;
	const byte threshold = numAngles == 1 ? 0 : (byte)Max( 0.0f, idMath::Floor( sector * 255.0f ) );

	idRenderModel *model = renderModelManager->AllocModel();
	model->InitEmpty( va( "_etqwimposter_%d_%s", entityNumber, imposter->GetName() ) );
	const int numQuads = placements.Num() * numAngles;
	srfTriangles_t *tri = model->AllocSurfaceTriangles( numQuads * 4, numQuads * 6 );
	tri->numVerts = numQuads * 4;
	tri->numIndexes = numQuads * 6;
	tri->bounds.Clear();

	static const int cornerX[4] = { 0, 1, 1, 0 };
	static const int cornerY[4] = { 0, 0, 1, 1 };
	static const int quad[6] = { 0, 1, 2, 0, 2, 3 };
	int q = 0;
	for ( int n = 0; n < placements.Num(); n++ ) {
		const imposterPlacement_t &p = placements[n];
		const float scale = p.axis[2].Length();
		const idVec3 center = p.origin + imposter->origin * p.axis;
		const float maxDist = p.maxDist > 0.0f ? p.maxDist : 1e9f;
		for ( int a = 0; a < numAngles; a++, q++ ) {
			const etqwImposterView_t &view = imposter->views[a];
			const float yaw = a * idMath::TWO_PI / numAngles;
			idVec3 dir = idVec3( idMath::Cos( yaw ), idMath::Sin( yaw ), 0.0f ) * p.axis;
			dir.z = 0.0f;
			if ( numAngles == 1 || !dir.Normalize() ) {
				dir.Zero();
			}
			for ( int k = 0; k < 4; k++ ) {
				idDrawVert &v = tri->verts[q * 4 + k];
				v.Clear();
				v.xyz = center;
				v.st = view.texCoords[k];
				const float u = cornerX[k] ? view.rectMax.x : view.rectMin.x;
				const float t = cornerY[k] ? view.rectMax.y : view.rectMin.y;
				v.normal.Set( ( u - 0.5f ) * 2.0f * imposter->scaleX * scale, ( 0.5f - t ) * 2.0f * imposter->scaleY * scale, dir.x );
				v.tangents[0] = p.clusterCenter;
				v.tangents[1].Set( p.switchDist, maxDist, dir.y );
				v.color[0] = threshold;
				v.color[1] = v.color[2] = v.color[3] = 255;
			}
			for ( int i = 0; i < 6; i++ ) {
				tri->indexes[q * 6 + i] = q * 4 + quad[i];
			}
		}
		const float r = Max( imposter->scaleX, imposter->scaleY ) * scale;
		tri->bounds.AddPoint( center - idVec3( r, r, r ) );
		tri->bounds.AddPoint( center + idVec3( r, r, r ) );
	}

	modelSurface_t surf;
	surf.id = 0;
	surf.shader = imposter->material;
	surf.geometry = tri;
	model->AddSurface( surf );
	model->FinishSurfacesRaw();

	renderEntity_t re;
	memset( &re, 0, sizeof( re ) );
	re.hModel = model;
	re.bounds = model->Bounds();
	re.axis = mat3_identity;
	re.origin = vec3_origin;
	re.entityNum = entityNumber;
	re.noShadow = true;
	for ( int i = 0; i < 4; i++ ) {
		re.shaderParms[i] = 1.0f;
	}
	mergedModels.Append( model );
	mergedHandles.Append( gameRenderWorld->AddEntityDef( &re ) );
}

void etqwInstStatic::Spawn( void ) {
	const char *modelName = spawnArgs.GetString( "model_instance" );
	if ( !modelName[0] ) {
		return;
	}
	idRenderModel *base = renderModelManager->FindModel( modelName );
	if ( !base || base->IsDefaultModel() || base->IsDynamicModel() != DM_STATIC ) {
		return;
	}

	const idDeclEtqwImposter *imposter = NULL;
	const char *imposterName = spawnArgs.GetString( "imposter_instance" );
	if ( imposterName[0] && g_etqwImposters.GetBool() ) {
		imposter = static_cast<const idDeclEtqwImposter *>( declManager->FindType( DECL_ETQW_IMPOSTER, imposterName, false ) );
		if ( imposter && ( imposter->IsImplicit() || imposter->views.Num() == 0 || !imposter->material ) ) {
			imposter = NULL;
		}
	}
	const float switchDist = imposter ? imposter->scaleY * 2.0f * g_etqwImposterDistScale.GetFloat() : 0.0f;
	const float clusterSize = imposter ? idMath::ClampFloat( 256.0f, 1024.0f, switchDist * 0.25f ) : 2048.0f;

	idList<idVec3> origins;
	idList<idMat3> axes;
	idList<float> maxDists;
	idList<int> clusterOf;
	idList<idVec3> clusterKeys;
	idList<float> clusterDist;
	for ( int i = 0; ; i++ ) {
		const char *org = spawnArgs.GetString( va( "%d origin", i ), NULL );
		if ( !org ) {
			break;
		}
		idVec3 origin;
		sscanf( org, "%f %f %f", &origin.x, &origin.y, &origin.z );
		idMat3 axis = spawnArgs.GetMatrix( va( "%d rotation", i ), "1 0 0 0 1 0 0 0 1" );
		float scale = spawnArgs.GetFloat( va( "%d scale", i ), "1" );
		if ( scale != 1.0f ) {
			axis *= scale;
		}
		origins.Append( origin );
		axes.Append( axis );

		idVec3 key( idMath::Floor( origin.x / clusterSize ), idMath::Floor( origin.y / clusterSize ), 0.0f );
		int c;
		for ( c = 0; c < clusterKeys.Num(); c++ ) {
			if ( clusterKeys[c] == key ) {
				break;
			}
		}
		if ( c == clusterKeys.Num() ) {
			clusterKeys.Append( key );
			clusterDist.Append( 0.0f );
		}
		clusterOf.Append( c );
		float dist = spawnArgs.GetFloat( va( "%d maxVisDist", i ), "0" );
		maxDists.Append( dist );
		if ( dist <= 0.0f ) {
			clusterDist[c] = -1.0f;
		} else if ( clusterDist[c] >= 0.0f ) {
			clusterDist[c] = Max( clusterDist[c], dist );
		}

		if ( !spawnArgs.GetBool( va( "%d noclipmodel", i ), "0" ) ) {
			idClipModel *clip = new idClipModel( modelName );
			clip->Link( gameLocal.clip, this, clipModels.Num() + 1, origin, axis );
			clipModels.Append( clip );
		}
	}

	idList<idVec3> clusterCenters;
	clusterCenters.SetNum( clusterKeys.Num() );
	for ( int c = 0; c < clusterKeys.Num(); c++ ) {
		int count = 0;
		for ( int n = 0; n < origins.Num(); n++ ) {
			if ( clusterOf[n] == c ) {
				count++;
			}
		}

		idRenderModel *merged = renderModelManager->AllocModel();
		merged->InitEmpty( va( "_etqwinst_%d_%d_%s", entityNumber, c, modelName ) );
		for ( int s = 0; s < base->NumSurfaces(); s++ ) {
			const modelSurface_t *surf = base->Surface( s );
			const srfTriangles_t *src = surf->geometry;
			if ( !src || !src->numVerts ) {
				continue;
			}
			srfTriangles_t *tri = merged->AllocSurfaceTriangles( src->numVerts * count, src->numIndexes * count );
			tri->numVerts = 0;
			tri->numIndexes = 0;
			for ( int n = 0; n < origins.Num(); n++ ) {
				if ( clusterOf[n] != c ) {
					continue;
				}
				const int firstVert = tri->numVerts;
				for ( int v = 0; v < src->numVerts; v++ ) {
					idDrawVert &dv = tri->verts[ tri->numVerts++ ];
					dv = src->verts[v];
					dv.xyz = origins[n] + src->verts[v].xyz * axes[n];
					dv.normal = src->verts[v].normal * axes[n];
					dv.normal.Normalize();
					dv.tangents[0] = src->verts[v].tangents[0] * axes[n];
					dv.tangents[1] = src->verts[v].tangents[1] * axes[n];
				}
				for ( int i = 0; i < src->numIndexes; i++ ) {
					tri->indexes[ tri->numIndexes++ ] = firstVert + src->indexes[i];
				}
			}
			modelSurface_t newSurf;
			newSurf.id = s;
			newSurf.shader = surf->shader;
			newSurf.geometry = tri;
			merged->AddSurface( newSurf );
		}
		merged->FinishSurfaces();
		clusterCenters[c] = merged->Bounds().GetCenter();

		renderEntity_t re;
		memset( &re, 0, sizeof( re ) );
		re.hModel = merged;
		re.bounds = merged->Bounds();
		re.axis = mat3_identity;
		re.origin = vec3_origin;
		re.entityNum = entityNumber;
		if ( imposter ) {
			re.maxVisDist = clusterDist[c] > 0.0f ? Min( switchDist, clusterDist[c] ) : switchDist;
			re.visDistFalloff = cvarSystem->GetCVarFloat( "r_etqwImposterFade" );
		} else {
			re.maxVisDist = clusterDist[c] > 0.0f ? clusterDist[c] + merged->Bounds().GetRadius() : 0.0f;
			re.visDistFalloff = 0.001f;
		}
		for ( int i = 0; i < 4; i++ ) {
			re.shaderParms[i] = 1.0f;
		}
		mergedModels.Append( merged );
		mergedHandles.Append( gameRenderWorld->AddEntityDef( &re ) );
	}

	if ( imposter ) {
		idList<imposterPlacement_t> placements;
		for ( int n = 0; n < origins.Num(); n++ ) {
			if ( maxDists[n] > 0.0f && maxDists[n] <= switchDist ) {
				continue;
			}
			imposterPlacement_t &p = placements.Alloc();
			p.origin = origins[n];
			p.axis = axes[n];
			p.clusterCenter = clusterCenters[ clusterOf[n] ];
			p.switchDist = switchDist;
			p.maxDist = maxDists[n] * g_etqwImposterMaxDistScale.GetFloat();
		}
		AddImposterModel( imposter, placements );
	}
}

CLASS_DECLARATION( idEntity, etqwModelStatic )
END_CLASS

void etqwModelStatic::Spawn( void ) {
	const char *cmName = spawnArgs.GetString( "cm_model" );
	if ( cmName[0] && !spawnArgs.GetBool( "mergecm" ) && collisionModelManager->FindModelHandle( cmName ) >= 0 ) {
		idClipModel *clip = new idClipModel( cmName );
		GetPhysics()->SetClipModel( clip, 1.0f );
		GetPhysics()->SetContents( CONTENTS_SOLID );
		GetPhysics()->LinkClip();
	}
}

CLASS_DECLARATION( idEntity, etqwFlare )
END_CLASS

etqwFlare::etqwFlare( void ) {
	flareModel = NULL;
	material = NULL;
	slices = 0;
	depth = width = height = endWidth = endHeight = 0.0f;
}

etqwFlare::~etqwFlare( void ) {
	FreeModelDef();
	renderEntity.hModel = NULL;
	if ( flareModel != NULL ) {
		renderModelManager->FreeModel( flareModel );
	}
}

void etqwFlare::Spawn( void ) {
	depth = spawnArgs.GetFloat( "depth", "100" );
	endHeight = spawnArgs.GetFloat( "end_height", "100" ) * 0.5f;
	endWidth = spawnArgs.GetFloat( "end_width", "100" ) * 0.5f;
	height = spawnArgs.GetFloat( "height", "100" ) * 0.5f;
	width = spawnArgs.GetFloat( "width", "100" ) * 0.5f;
	slices = Max( 1, spawnArgs.GetInt( "slices", "10" ) );
	material = declManager->FindMaterial( spawnArgs.GetString( "material" ) );

	const float overBright = spawnArgs.GetFloat( "_overbright", "1" );
	idVec4 color;
	spawnArgs.GetVec4( "_color", "1 1 1 1", color );
	renderEntity.shaderParms[ SHADERPARM_RED ] = color[0] * overBright;
	renderEntity.shaderParms[ SHADERPARM_GREEN ] = color[1] * overBright;
	renderEntity.shaderParms[ SHADERPARM_BLUE ] = color[2] * overBright;
	renderEntity.shaderParms[ SHADERPARM_ALPHA ] = color[3];
	renderEntity.noShadow = true;
	renderEntity.noSelfShadow = true;
	renderEntity.noDynamicInteractions = true;
	renderEntity.maxVisDist = spawnArgs.GetFloat( "maxVisDist" );

	idBounds bounds;
	bounds.Clear();
	for ( int i = 0; i < slices; i++ ) {
		const float factor = i / (float)slices;
		const float w = factor * ( endWidth - width ) + width;
		const float h = factor * ( endHeight - height ) + height;
		idBounds slice;
		slice.Zero();
		slice.ExpandSelf( idMath::Sqrt( w * w + h * h ) );
		slice.TranslateSelf( idVec3( depth * factor, 0.0f, 0.0f ) );
		bounds.AddBounds( slice );
	}

	flareModel = renderModelManager->AllocModel();
	flareModel->InitEmpty( "_etqwFlare_" );
	renderEntity.hModel = flareModel;
	renderEntity.bounds = bounds;
	renderEntity.callback = ModelCallback;
	UpdateVisuals();
}

void etqwFlare::BuildModel( renderEntity_t *re, const renderView_t *renderView ) const {
	idRenderModel *model = re->hModel;
	model->InitEmpty( "_etqwFlare_" );
	if ( material == NULL ) {
		return;
	}
	const idMat3 mat = renderView->viewaxis * re->axis.Inverse();
	srfTriangles_t *tri = model->AllocSurfaceTriangles( slices * 4, slices * 6 );
	static const float corners[4][2] = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
	for ( int i = 0; i < slices * 4; i++ ) {
		const float factor = ( i / 4 ) / (float)slices;
		const int c = i % 4;
		const float w = corners[c][0] * ( factor * ( endWidth - width ) + width );
		const float h = corners[c][1] * ( factor * ( endHeight - height ) + height );
		idDrawVert &v = tri->verts[i];
		v.Clear();
		v.st.Set( c == 1 || c == 2 ? 1.0f : 0.0f, c >= 2 ? 1.0f : 0.0f );
		v.xyz = idVec3( depth * factor, 0.0f, 0.0f ) + mat[1] * w + mat[2] * h;
		v.normal = -mat[0];
		*(int *)v.color = -1;
	}
	for ( int i = 0; i < slices; i++ ) {
		tri->indexes[ i * 6 + 0 ] = i * 4 + 0;
		tri->indexes[ i * 6 + 1 ] = i * 4 + 1;
		tri->indexes[ i * 6 + 2 ] = i * 4 + 2;
		tri->indexes[ i * 6 + 3 ] = i * 4 + 0;
		tri->indexes[ i * 6 + 4 ] = i * 4 + 2;
		tri->indexes[ i * 6 + 5 ] = i * 4 + 3;
	}
	tri->numVerts = slices * 4;
	tri->numIndexes = slices * 6;
	tri->tangentsCalculated = true;
	SIMDProcessor->MinMax( tri->bounds[0], tri->bounds[1], tri->verts, tri->numVerts );
	modelSurface_t surf;
	memset( &surf, 0, sizeof( surf ) );
	surf.shader = material;
	surf.geometry = tri;
	model->AddSurface( surf );
}

bool etqwFlare::ModelCallback( renderEntity_t *renderEntity, const renderView_t *renderView ) {
	if ( renderView == NULL || renderEntity->entityNum < 0 || renderEntity->entityNum >= MAX_GENTITIES ) {
		return false;
	}
	idEntity *ent = gameLocal.entities[ renderEntity->entityNum ];
	if ( ent == NULL || !ent->IsType( etqwFlare::Type ) ) {
		return false;
	}
	static_cast<etqwFlare *>( ent )->BuildModel( renderEntity, renderView );
	return true;
}

CLASS_DECLARATION( idProjectile, etqwProjectile )
END_CLASS

void etqwProjectile::Spawn( void ) {
	netEnemySpawnId = 0;
	launchSpeed = 0.0f;
	thrustStartTime = 0;
	targetForgetTime = 0;
	thrustOn = false;
	faceVelocitySet = false;
	if ( etqwScript::gameProgram != NULL && spawnArgs.GetFloat( "fuse" ) <= 0.0f ) {
		spawnArgs.SetFloat( "fuse", 86400.0f );
		spawnArgs.SetBool( "detonate_on_fuse", false );
	}
}

CLASS_DECLARATION( idAnimatedEntity, etqwProp )
END_CLASS

void etqwProp::Spawn( void ) {
	int anim = animator.GetAnim( "base" );
	if ( !anim ) {
		anim = animator.GetAnim( "idle" );
	}
	if ( anim ) {
		animator.CycleAnim( ANIMCHANNEL_ALL, anim, gameLocal.time, 0 );
	}
	BecomeActive( TH_ANIMATE );
	if ( !anim ) {
		UpdateAnimation();
		BecomeInactive( TH_ANIMATE );
	}
}

CLASS_DECLARATION( idAnimatedEntity, etqwScriptEntity )
END_CLASS

etqwScriptEntity::etqwScriptEntity( void ) {
	active = false;
	ownedPhysics = NULL;
	remoteDeltaAngles.Zero();
	cachedBombAccel.Zero();
	cachedBombFallTime = 0.0f;
	teamDamageDone = 0;
	usable = NULL;
	combatModel = NULL;
	postThinkNode.SetOwner( this );
	lastPathPosition = 0.0f;
	lastPathLength = 0.0f;
	lastPathPoint = 0;
}

etqwScriptEntity::~etqwScriptEntity( void ) {
	FreeUsableInterface();
	delete combatModel;
	combatModel = NULL;
	if ( ownedPhysics != NULL ) {
		SetPhysics( NULL );
		delete ownedPhysics;
	}
}

bool etqwScriptEntity::RetailClipModel( void ) const {
	idVec3 vec;
	if ( spawnArgs.GetString( "cm_model" )[ 0 ] != '\0' || spawnArgs.GetString( "clipmodel" )[ 0 ] != '\0' ) {
		return true;
	}
	if ( spawnArgs.GetVector( "mins", NULL, vec ) && spawnArgs.GetVector( "maxs", NULL, vec ) ) {
		return true;
	}
	return spawnArgs.GetVector( "size", NULL, vec );
}

struct etqwSyncPending_t {
	idEntityPtr< idEntity >					entity;
	int										objectHandle;
	const etqwScript::sdProgram::sdFunction*	callback;
	etqwTeamInfo*							team;
	bool									healthChange;
	int										oldHealth;
	int										newHealth;
};

static idList< etqwSyncPending_t > syncPending;

static void QueueSyncCallbacks( etqwScript::idScriptObject* object, const idList< const etqwScript::sdProgram::sdFunction* >& changed ) {
	for ( int i = 0; i < changed.Num(); i++ ) {
		etqwSyncPending_t& pending = syncPending.Alloc();
		pending.entity = NULL;
		pending.objectHandle = object->GetHandle();
		pending.callback = changed[ i ];
		pending.team = NULL;
		pending.healthChange = false;
	}
}

idEntity* Etqw_EntityForSpawnId( int spawnId ) {
	const int entityNum = spawnId & ( ( 1 << GENTITYNUM_BITS ) - 1 );
	if ( spawnId == 0 || gameLocal.spawnIds[ entityNum ] != ( spawnId >> GENTITYNUM_BITS ) ) {
		return NULL;
	}
	return gameLocal.entities[ entityNum ];
}

static void QueueTeamChange( idEntity* ent, int teamIndex ) {
	etqwTeamInfo* team = teamIndex >= 0 ? Etqw_GetTeam( teamIndex ) : NULL;
	if ( team == ent->etqwGameTeam ) {
		return;
	}
	etqwSyncPending_t& pending = syncPending.Alloc();
	pending.entity = ent;
	pending.objectHandle = 0;
	pending.callback = NULL;
	pending.team = team;
	pending.healthChange = false;
}

void Etqw_QueueClientHealthChange( idEntity* ent, int oldHealth, int newHealth ) {
	if ( oldHealth == newHealth ) {
		return;
	}
	etqwSyncPending_t& pending = syncPending.Alloc();
	pending.entity = ent;
	pending.objectHandle = 0;
	pending.callback = NULL;
	pending.team = NULL;
	pending.healthChange = true;
	pending.oldHealth = oldHealth;
	pending.newHealth = newHealth;
}

void Etqw_ApplySyncedScriptState( void ) {
	for ( int i = 0; i < syncPending.Num(); i++ ) {
		if ( syncPending[ i ].healthChange ) {
			idEntity* ent = syncPending[ i ].entity.GetEntity();
			if ( ent != NULL ) {
				Etqw_ClientHealthChanged( ent, syncPending[ i ].oldHealth, syncPending[ i ].newHealth );
			}
			continue;
		}
		if ( syncPending[ i ].callback == NULL ) {
			idEntity* ent = syncPending[ i ].entity.GetEntity();
			if ( ent != NULL ) {
				Etqw_SetEntityTeam( ent, syncPending[ i ].team );
			}
			continue;
		}
		etqwScript::idScriptObject* object = etqwScript::gameProgram->GetScriptObject( syncPending[ i ].objectHandle );
		if ( object == NULL ) {
			continue;
		}
		etqwScript::sdScriptHelper helper;
		object->CallNonBlockingScriptEvent( syncPending[ i ].callback, helper );
	}
	syncPending.Clear();
}

void Etqw_WriteSyncedScriptFields( const idEntity* ent, idBitMsgDelta& msg ) {
	etqwScript::idScriptObject* object = ent->GetEtqwScriptObject();
	if ( object != NULL ) {
		object->WriteSyncFields( msg );
	} else {
		msg.WriteByte( 0 );
	}
}

void Etqw_ReadSyncedScriptFields( idEntity* ent, const idBitMsgDelta& msg ) {
	etqwScript::idScriptObject* object = ent->GetEtqwScriptObject();
	idList< const etqwScript::sdProgram::sdFunction* > changed;
	etqwScript::idScriptObject::ReadSyncFields( object, msg, changed );
	if ( object != NULL ) {
		QueueSyncCallbacks( object, changed );
	}
}

void Etqw_WriteTeamsToSnapshot( idBitMsgDelta& msg ) {
	msg.WriteByte( Etqw_NumTeams() );
	for ( int i = 0; i < Etqw_NumTeams(); i++ ) {
		etqwScript::idScriptObject* object = Etqw_GetTeam( i )->GetEtqwScriptObject();
		if ( object != NULL ) {
			object->WriteSyncFields( msg );
		} else {
			msg.WriteByte( 0 );
		}
	}
}

void Etqw_ReadTeamsFromSnapshot( const idBitMsgDelta& msg ) {
	const int count = msg.ReadByte();
	for ( int i = 0; i < count; i++ ) {
		etqwScript::idScriptObject* object = i < Etqw_NumTeams() ? Etqw_GetTeam( i )->GetEtqwScriptObject() : NULL;
		idList< const etqwScript::sdProgram::sdFunction* > changed;
		etqwScript::idScriptObject::ReadSyncFields( object, msg, changed );
		if ( object != NULL ) {
			QueueSyncCallbacks( object, changed );
		}
	}
}

void etqwScriptEntity::WriteToSnapshot( idBitMsgDelta &msg ) const {
	idPhysics *physics = const_cast<etqwScriptEntity *>( this )->GetPhysics();
	msg.WriteBits( IsHidden() ? 1 : 0, 1 );
	msg.WriteInt( physics->GetContents() );
	msg.WriteShort( health );
	msg.WriteByte( etqwGameTeam != NULL ? etqwGameTeam->GetIndex() + 1 : 0 );
	Etqw_WriteSyncedScriptFields( this, msg );
	WriteBindToSnapshot( msg );
	if ( GetBindMaster() != NULL ) {
		return;
	}
	const idVec3 &origin = physics->GetOrigin();
	const idCQuat quat = physics->GetAxis().ToCQuat();
	for ( int i = 0; i < 3; i++ ) {
		msg.WriteFloat( origin[ i ] );
	}
	for ( int i = 0; i < 3; i++ ) {
		msg.WriteFloat( quat[ i ] );
	}
}

void etqwScriptEntity::ReadFromSnapshot( const idBitMsgDelta &msg ) {
	const bool hidden = msg.ReadBits( 1 ) != 0;
	const int contents = msg.ReadInt();
	const int oldHealth = health;
	health = msg.ReadShort();
	QueueTeamChange( this, msg.ReadByte() - 1 );
	Etqw_ReadSyncedScriptFields( this, msg );
	Etqw_QueueClientHealthChange( this, oldHealth, health );
	const int bindInfo = msg.ReadBits( GENTITYNUM_BITS + 3 + 9 );
	const int bindEntityNum = bindInfo & ( ( 1 << GENTITYNUM_BITS ) - 1 );
	const int bindType = ( bindInfo >> ( GENTITYNUM_BITS + 1 ) ) & 3;
	const int bindPos = bindInfo >> ( GENTITYNUM_BITS + 3 );
	idEntity *master = bindEntityNum != ENTITYNUM_NONE ? gameLocal.entities[ bindEntityNum ] : NULL;
	const bool sameJoint = bindType == 1 ? GetBindJoint() == (jointHandle_t)bindPos : GetBindJoint() == INVALID_JOINT;
	const bool sameBody = bindType == 2 ? GetBindBody() == bindPos : GetBindBody() == -1;
	if ( master != GetBindMaster() || !sameJoint || !sameBody ) {
		const bool orientated = ( ( bindInfo >> GENTITYNUM_BITS ) & 1 ) != 0;
		if ( master == NULL ) {
			Unbind();
		} else if ( bindType == 1 ) {
			BindToJoint( master, (jointHandle_t)bindPos, orientated );
		} else if ( bindType == 2 ) {
			BindToBody( master, bindPos, orientated );
		} else {
			Bind( master, orientated );
		}
	}
	if ( hidden != IsHidden() ) {
		if ( hidden ) {
			Hide();
		} else {
			Show();
		}
	}
	idPhysics *physics = GetPhysics();
	if ( contents != physics->GetContents() ) {
		physics->SetContents( contents );
	}
	if ( bindEntityNum != ENTITYNUM_NONE ) {
		return;
	}
	idVec3 origin;
	idCQuat quat;
	for ( int i = 0; i < 3; i++ ) {
		origin[ i ] = msg.ReadFloat();
	}
	for ( int i = 0; i < 3; i++ ) {
		quat[ i ] = msg.ReadFloat();
	}
	if ( IsTerritory() || ( origin == physics->GetOrigin() && quat.Compare( physics->GetAxis().ToCQuat(), 0.0001f ) ) ) {
		return;
	}
	physics->SetOrigin( origin );
	physics->SetAxis( quat.ToMat3() );
	UpdateVisuals();
}

void etqwScriptEntity::ClientPredictionThink( void ) {
	if ( GetBindMaster() != NULL ) {
		RunPhysics();
	}
	UpdateAnimation();
	Present();
}

void etqwScriptEntity::Spawn( void ) {
	active = false;
	fl.networkSync = !spawnArgs.GetBool( "option_no_sync" );
	const char *climate = spawnArgs.GetString( "climate_skin_key" );
	if ( climate[ 0 ] != '\0' ) {
		const idDeclSkin *skin = Etqw_ClimateSkin( climate );
		if ( skin != NULL ) {
			renderEntity.customSkin = skin;
			UpdateVisuals();
		}
	}
	health = spawnArgs.GetInt( "health" );
	if ( health > 0 ) {
		fl.takedamage = true;
	}
	if ( !RetailClipModel() ) {
		GetPhysics()->SetContents( 0 );
	}
	idClipModel* spawnClip = GetPhysics()->GetClipModel();
	const bool rigidBody = spawnArgs.GetBool( "option_rigid_body_physics" );
	const bool simpleRigidBody = spawnArgs.GetBool( "option_simple_rigid_body_physics" );
	if ( ( rigidBody || simpleRigidBody ) && spawnClip != NULL && spawnClip->IsTraceModel() && !IsType( etqwRepairDrone::Type ) ) {
		idVec3 gravityNormal = gameLocal.GetGravity();
		gravityNormal.Normalize();
		if ( rigidBody ) {
			idPhysics_RigidBody* rbPhysics = new idPhysics_RigidBody;
			rbPhysics->SetBouncyness( spawnArgs.GetFloat( "bouncyness", "0.6" ) );
			rbPhysics->SetFriction( spawnArgs.GetFloat( "linear_friction" ), spawnArgs.GetFloat( "angular_friction" ), spawnArgs.GetFloat( "contact_friction" ) );
			ownedPhysics = rbPhysics;
		} else {
			sdPhysics_SimpleRigidBody* rbPhysics = new sdPhysics_SimpleRigidBody;
			rbPhysics->SetBouncyness( spawnArgs.GetFloat( "bouncyness", "0.6" ) );
			ownedPhysics = rbPhysics;
		}
		ownedPhysics->SetSelf( this );
		ownedPhysics->SetClipModel( new idClipModel( spawnClip ), 1.0f );
		ownedPhysics->SetGravity( spawnArgs.GetFloat( "gravity", "1066" ) * gravityNormal );
		ownedPhysics->SetMass( spawnArgs.GetFloat( "mass", "100" ) );
		ownedPhysics->SetLinearVelocity( spawnArgs.GetVector( "velocity", "0 0 0" ) );
		ownedPhysics->SetAngularVelocity( spawnArgs.GetVector( "angular_velocity", "0 0 0" ) );
		ownedPhysics->SetOrigin( GetPhysics()->GetOrigin() );
		ownedPhysics->SetAxis( GetPhysics()->GetAxis() );
		SetPhysics( ownedPhysics );
	} else if ( spawnArgs.GetBool( "option_simple_physics" ) && spawnClip != NULL ) {
		idVec3 gravityNormal = gameLocal.GetGravity();
		gravityNormal.Normalize();
		ownedPhysics = new etqwPhysics_Simple;
		ownedPhysics->SetSelf( this );
		ownedPhysics->SetClipModel( new idClipModel( spawnClip ), 1.0f );
		ownedPhysics->SetOrigin( GetPhysics()->GetOrigin() );
		ownedPhysics->SetAxis( GetPhysics()->GetAxis() );
		ownedPhysics->SetGravity( spawnArgs.GetFloat( "gravity", "1066" ) * gravityNormal );
		ownedPhysics->SetMass( spawnArgs.GetFloat( "mass", "100" ) );
		ownedPhysics->SetLinearVelocity( spawnArgs.GetVector( "velocity", "0 0 0" ) );
		ownedPhysics->SetAngularVelocity( spawnArgs.GetVector( "angular_velocity", "0 0 0" ) );
		SetPhysics( ownedPhysics );
		BecomeActive( TH_PHYSICS );
	}
	if ( IsTerritory() || renderEntity.hModel == NULL ) {
		FreeModelDef();
		renderEntity.hModel = NULL;
	}
	if ( IsTerritory() ) {
		GetPhysics()->UnlinkClip();
	}
	if ( spawnArgs.GetBool( "option_combat_model" ) && renderEntity.hModel != NULL ) {
		UpdateVisuals();
		Present();
		if ( modelDefHandle != -1 ) {
			combatModel = new idClipModel( modelDefHandle );
			LinkCombat();
		} else {
			gameLocal.Printf( "Failed to create combat model on %s\n", GetName() );
		}
	}
	if ( spawnArgs.GetBool( "option_usable_interface" ) ) {
		InitUsableInterface();
	}
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	if ( usable != NULL || ( object != NULL && object->GetFunction( "OnPostThink" ) != NULL ) ) {
		AddToPostThink();
	}
}

void etqwScriptEntity::Damage( idEntity *inflictor, idEntity *attacker, const idVec3 &dir, const char *damageDefName, const float damageScale, const int location ) {
	if ( !fl.takedamage ) {
		return;
	}
	const idDict *def = gameLocal.FindEntityDefDict( damageDefName, false );
	if ( def == NULL ) {
		gameLocal.Warning( "Unknown damageDef '%s'", damageDefName );
		return;
	}
	float amount = def->GetFloat( "damage" ) * damageScale;
	if ( amount < idMath::FLT_EPSILON ) {
		return;
	}
	Etqw_ApplyDamageAmount( this, inflictor, attacker, dir, amount, location );
}

void etqwScriptEntity::LinkCombat( void ) {
	if ( fl.hidden || combatModel == NULL || modelDefHandle == -1 ) {
		return;
	}
	combatModel->Link( gameLocal.clip, this, 0, renderEntity.origin, renderEntity.axis, modelDefHandle );
}

void etqwScriptEntity::Present( void ) {
	bool visualsChanged = gameLocal.isNewFrame && ( thinkFlags & TH_UPDATEVISUALS ) != 0;
	idAnimatedEntity::Present();
	if ( visualsChanged ) {
		LinkCombat();
	}
}

void etqwScriptEntity::Hide( void ) {
	idAnimatedEntity::Hide();
	if ( combatModel != NULL ) {
		combatModel->Unlink();
	}
}

bool etqwScriptEntity::IsTerritory( void ) const {
	return idStr::Icmp( spawnArgs.GetString( "spawnclass" ), "sdDeployZone" ) == 0;
}

CLASS_DECLARATION( idEntity, etqwVehiclePad )
END_CLASS

void etqwVehiclePad::Spawn( void ) {
	spawnTime = gameLocal.time + SEC2MS( spawnArgs.GetFloat( "delay_time", "0.5" ) );
	vehicle = NULL;
	spawned = etqwScript::gameProgram != NULL;
	GetPhysics()->SetContents( 0 );
	GetPhysics()->UnlinkClip();
	if ( !spawned ) {
		BecomeActive( TH_THINK );
	}
}

void etqwVehiclePad::Think( void ) {
	if ( spawned || gameLocal.time < spawnTime ) {
		return;
	}
	spawned = true;
	BecomeInactive( TH_THINK );
	const char *defName = spawnArgs.GetString( "def_construction" );
	const idDict *def = gameLocal.FindEntityDefDict( defName, false );
	if ( !def ) {
		gameLocal.Warning( "vehicle pad '%s': unknown vehicle '%s'", name.c_str(), defName );
		return;
	}
	idDict args;
	args.Set( "classname", defName );
	args.SetVector( "origin", GetPhysics()->GetOrigin() );
	args.SetMatrix( "rotation", GetPhysics()->GetAxis() );
	args.Set( "team", spawnArgs.GetString( "team" ) );
	gameLocal.SpawnEntityDef( args, &vehicle );
}


static void Etqw_NoPushImpactInfo( idEntity *self, impactInfo_t *info ) {
	if ( self->spawnArgs.GetBool( "option_no_collision_push" ) ) {
		info->invMass = 0.0f;
		info->invInertiaTensor.Zero();
	}
}

void etqwProp::GetImpactInfo( idEntity *ent, int id, const idVec3 &point, impactInfo_t *info ) {
	idAnimatedEntity::GetImpactInfo( ent, id, point, info );
	Etqw_NoPushImpactInfo( this, info );
}

void etqwScriptEntity::GetImpactInfo( idEntity *ent, int id, const idVec3 &point, impactInfo_t *info ) {
	idAnimatedEntity::GetImpactInfo( ent, id, point, info );
	Etqw_NoPushImpactInfo( this, info );
}

etqwScript::idScriptObject* Etqw_RegisterLoggedTrace( const trace_t& trace );
void Etqw_FreeLoggedTrace( etqwScript::idScriptObject* object );

static const etqwScript::sdProgram::sdFunction* ScriptCollideFunction( const idEntity* ent ) {
	etqwScript::idScriptObject* object = ent->GetEtqwScriptObject();
	return object != NULL ? object->GetFunction( "OnCollide" ) : NULL;
}

static bool ScriptCollide( idEntity* ent, const trace_t &collision, const idVec3 &velocity ) {
	etqwScript::idScriptObject* loggedTrace = Etqw_RegisterLoggedTrace( collision );
	etqwScript::sdScriptHelper helper;
	helper.Push( loggedTrace );
	helper.Push( velocity );
	helper.Push( -1 );
	ent->GetEtqwScriptObject()->CallNonBlockingScriptEvent( ScriptCollideFunction( ent ), helper );
	const bool result = helper.GetReturnedFloat() != 0.0f;
	Etqw_FreeLoggedTrace( loggedTrace );
	return result;
}

bool etqwScriptEntity::Collide( const trace_t &collision, const idVec3 &velocity ) {
	if ( ScriptCollideFunction( this ) == NULL ) {
		return false;
	}
	return ScriptCollide( this, collision, velocity );
}

void etqwProjectile::Launch( const idVec3 &start, const idVec3 &dir, const idVec3 &pushVelocity, const float timeSinceFire, const float launchPower, const float dmgPower ) {
	idProjectile::Launch( start, dir, pushVelocity, timeSinceFire, launchPower, dmgPower );
	spawnArgs.SetFloat( "etqw_launch_time", MS2SEC( gameLocal.time ) - timeSinceFire );
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	const etqwScript::sdProgram::sdFunction* onLaunchTimeChanged = object != NULL ? object->GetFunction( "OnLaunchTimeChanged" ) : NULL;
	if ( gameLocal.isClient || onLaunchTimeChanged == NULL || idStr::Icmp( spawnArgs.GetString( "spawnclass" ), "sdScriptEntity_Projectile" ) == 0 ) {
		return;
	}
	CancelEvents( &EV_Explode );
	CancelEvents( &EV_Fizzle );
	etqwScript::sdScriptHelper helper;
	object->CallNonBlockingScriptEvent( onLaunchTimeChanged, helper );
}

bool etqwProjectile::Collide( const trace_t &collision, const idVec3 &velocity ) {
	if ( ScriptCollideFunction( this ) == NULL ) {
		return idProjectile::Collide( collision, velocity );
	}
	return ScriptCollide( this, collision, velocity );
}

void etqwProjectile::Explode( const trace_t &collision, idEntity *ignore ) {
	if ( gameLocal.isClient || ScriptCollideFunction( this ) == NULL ) {
		idProjectile::Explode( collision, ignore );
		return;
	}
	etqwScript::sdScriptHelper helper;
	GetEtqwScriptObject()->CallNonBlockingScriptEvent( GetEtqwScriptObject()->GetFunction( "OnKilled" ), helper );
}

void etqwProjectile::WriteToSnapshot( idBitMsgDelta &msg ) const {
	idProjectile::WriteToSnapshot( msg );
	msg.WriteByte( etqwGameTeam != NULL ? etqwGameTeam->GetIndex() + 1 : 0 );
	msg.WriteBits( enemy.GetSpawnId(), 32 );
	Etqw_WriteSyncedScriptFields( this, msg );
}

void etqwProjectile::ReadFromSnapshot( const idBitMsgDelta &msg ) {
	idProjectile::ReadFromSnapshot( msg );
	QueueTeamChange( this, msg.ReadByte() - 1 );
	netEnemySpawnId = msg.ReadBits( 32 );
	Etqw_ReadSyncedScriptFields( this, msg );
}

void etqwProjectile::Think( void ) {
	if ( gameLocal.isClient ) {
		idEntity* netEnemy = Etqw_EntityForSpawnId( netEnemySpawnId );
		if ( netEnemy != enemy.GetEntity() ) {
			SetEnemy( netEnemy );
		}
	}
	if ( state == LAUNCHED && spawnArgs.GetBool( "face_velocity" ) ) {
		idVec3 dir = physicsObj.GetLinearVelocity();
		if ( dir.Normalize() > 0.75f ) {
			faceVelocitySet = true;
			visualAxes = dir.ToMat3();
		}
	}
	if ( spawnArgs.GetBool( "has_thrust" ) ) {
		Thrust();
	}
	idProjectile::Think();
}

bool etqwProjectile::GetPhysicsToVisualTransform( idVec3 &origin, idMat3 &axis ) {
	if ( !faceVelocitySet ) {
		return idProjectile::GetPhysicsToVisualTransform( origin, axis );
	}
	origin.Zero();
	axis = visualAxes * GetPhysics()->GetAxis().Transpose();
	return true;
}

void etqwProjectile::Thrust( void ) {
	idVec3 velocity = physicsObj.GetLinearVelocity();
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	if ( object == NULL || state != LAUNCHED || physicsObj.IsAtRest() || velocity.LengthSqr() < 1.0f ) {
		return;
	}
	if ( launchSpeed <= 0.0f ) {
		launchSpeed = velocity.Length();
		thrustStartTime = gameLocal.time + SEC2MS( spawnArgs.GetFloat( "target_post_launch" ) );
		targetForgetTime = thrustStartTime + SEC2MS( spawnArgs.GetFloat( "target_forget" ) );
	}
	if ( gameLocal.isClient || !thrustOn ) {
		idVec3 dir = velocity;
		dir.Normalize();
		physicsObj.SetAxis( dir.ToMat3() );
	}
	if ( gameLocal.time < thrustStartTime ) {
		return;
	}
	if ( !thrustOn ) {
		thrustOn = true;
		etqwScript::sdScriptHelper started;
		object->CallNonBlockingScriptEvent( object->GetFunction( "OnThrustStarted" ), started );
	}
	if ( gameLocal.isClient ) {
		return;
	}
	if ( targetForgetTime > 0 && gameLocal.time >= targetForgetTime ) {
		targetForgetTime = 0;
		SetEnemy( NULL );
	}
	etqwScript::sdScriptHelper targeting;
	object->CallNonBlockingScriptEvent( object->GetFunction( "OnUpdateTargeting" ), targeting );
	velocity += spawnArgs.GetFloat( "thrust_power", "7500" ) * MS2SEC( gameLocal.msec ) * physicsObj.GetAxis()[ 0 ];
	velocity.Truncate( launchSpeed );
	physicsObj.SetLinearVelocity( velocity );
}

void etqwProjectile::SetEnemy( idEntity* newEnemy ) {
	if ( enemy.GetEntity() == newEnemy ) {
		return;
	}
	etqwScript::idScriptObject* object = GetEtqwScriptObject();
	etqwScript::sdScriptHelper helper;
	helper.Push( enemy.GetEntity() != NULL ? enemy.GetEntity()->GetEtqwScriptObject() : NULL );
	helper.Push( newEnemy != NULL ? newEnemy->GetEtqwScriptObject() : NULL );
	enemy = newEnemy;
	if ( object != NULL ) {
		object->CallNonBlockingScriptEvent( object->GetFunction( "OnSetEnemy" ), helper );
	}
}

ETQW_OBJECT_EVENT( etqwProjectile, setEnemy ) {
	self->SetEnemy( etqwScript::EventArgEntity( args, 0 ) );
}

ETQW_OBJECT_EVENT( etqwProjectile, getEnemy ) {
	etqwScript::sdProgram::ReturnEntity( self->GetEnemy() );
}

class etqwJumpPad : public idEntity {
public:
	CLASS_PROTOTYPE( etqwJumpPad );

	void					Spawn( void );

private:
	void					Event_PostSpawn( void );
	void					Event_Touch( idEntity* other, trace_t* trace );

	idForce_Field			forceField;
	int						nextTriggerTime;
	int						triggerWait;
};

CLASS_DECLARATION( idEntity, etqwJumpPad )
	EVENT( EV_PostSpawn,	etqwJumpPad::Event_PostSpawn )
	EVENT( EV_Touch,		etqwJumpPad::Event_Touch )
END_CLASS

void etqwJumpPad::Spawn( void ) {
	GetPhysics()->SetContents( CONTENTS_TRIGGER );
	forceField.SetApplyType( FORCEFIELD_APPLY_VELOCITY );
	forceField.SetClipModel( new idClipModel( GetPhysics()->GetClipModel() ) );
	triggerWait = spawnArgs.GetInt( "trigger_wait", "0" );
	nextTriggerTime = 0;
	PostEventMS( &EV_PostSpawn, 0 );
}

void etqwJumpPad::Event_PostSpawn( void ) {
	FindTargets();
	RemoveNullTargets();
	if ( targets.Num() != 1 ) {
		gameLocal.Warning( "sdJumpPad::PostMapSpawn: jumppad %s should have only 1 target", name.c_str() );
		return;
	}
	idVec3 diff = targets[ 0 ].GetEntity()->GetPhysics()->GetOrigin() - GetPhysics()->GetOrigin();
	idVec3 gravity = GetPhysics()->GetGravity();
	idVec3 vertical( 0.0f, 0.0f, diff.z );
	float time = idMath::Sqrt( vertical.Length() / ( 0.5f * gravity.Length() ) );
	if ( time <= idMath::FLT_EPSILON ) {
		gameLocal.Warning( "sdJumpPad::PostMapSpawn: removing jumppad %s as target too close to trigger", name.c_str() );
		PostEventMS( &EV_Remove, 0 );
		return;
	}
	idVec3 velocity = diff - vertical;
	float distance = velocity.Normalize();
	velocity = velocity * ( distance / time );
	velocity += gravity * -time;
	forceField.Uniform( velocity );
}

void etqwJumpPad::Event_Touch( idEntity* other, trace_t* trace ) {
	if ( gameLocal.time < nextTriggerTime ) {
		return;
	}
	if ( Etqw_EntityAllegiance( this, other ) == ETQW_TA_ENEMY ) {
		return;
	}
	nextTriggerTime = gameLocal.time + triggerWait;
	forceField.Evaluate( gameLocal.time );
	StartSound( "snd_jump", SND_CHANNEL_ANY, 0, false, NULL );
}
