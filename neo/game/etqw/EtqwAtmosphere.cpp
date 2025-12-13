#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "renderer/RenderSystem.h"
#include "renderer/Material.h"
#include "renderer/ModelManager.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwAtmosphere.h"
#include "etqw/script/Script_Events.h"

static idCVar g_etqwSunScale( "g_etqwSunScale", "1.0", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "scale of the ETQW sun light" );
static idCVar g_etqwAmbientScale( "g_etqwAmbientScale", "1.0", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "scale of the ETQW ambient light" );
static idCVar g_etqwFog( "g_etqwFog", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "draw the ETQW atmosphere fog" );
static idCVar g_etqwFogScale( "g_etqwFogScale", "1.0", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT, "distance scale of the ETQW atmosphere fog" );
static idCVar g_etqwSunShadows( "g_etqwSunShadows", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "the ETQW sun casts stencil shadows" );

static idVec3 ParseVector( idLexer &src ) {
	idVec3 v;
	idToken token;
	bool paren = src.CheckTokenString( "(" );
	v.x = src.ParseFloat();
	v.y = src.ParseFloat();
	v.z = src.ParseFloat();
	if ( paren ) {
		src.ExpectTokenString( ")" );
	}
	return v;
}

static void SkipValue( idLexer &src ) {
	idToken token;
	if ( !src.ReadToken( &token ) ) {
		return;
	}
	if ( token == "(" ) {
		src.SkipUntilString( ")" );
		return;
	}
	if ( token == "{" ) {
		src.UnreadToken( &token );
		src.SkipBracedSection();
		return;
	}
	if ( token == "-" ) {
		src.ReadToken( &token );
	}
	if ( src.CheckTokenString( "{" ) ) {
		idToken brace;
		brace = "{";
		brace.type = TT_PUNCTUATION;
		src.UnreadToken( &brace );
		src.SkipBracedSection();
	}
}

void idDeclEtqwAtmosphere::FreeData( void ) {
	sunDir.Set( 0.0f, 0.0f, 1.0f );
	sunColor.Set( 1.0f, 1.0f, 1.0f );
	fogColor.Set( 0.5f, 0.5f, 0.5f );
	fogStart = 0.0f;
	fogEnd = 0.0f;
	fogDistHalf = 0.0f;
	fogHeightHalf = 0.0f;
	fogHeightOffset = 0.0f;
	ambientCubeMap.Clear();
	cloudLayer.Clear();
	cloudStyle.Clear();
	numCloudLayers = 0;
	isNight = false;
	sunMaterial.Clear();
	windAngle = 0.0f;
	windAngleDev = 0.0f;
	windStrength = 0.0f;
	windStrengthDev = 0.0f;
	skyGradientImage.Clear();
	postTint.Set( 1.0f, 1.0f, 1.0f );
	postSaturation = 1.0f;
	postContrast = 1.0f;
	glareParms.Set( 1.0f, 0.0f, 1.0f, 0.0f );
	glareBases.Zero();
	minSpecShadowColor.Set( 0.75f, 0.75f, 0.75f );
	sunSpriteMaterial.Clear();
	sunSpriteSize = 0.0f;
	sunFlareMaterial.Clear();
	sunFlareSize = 0.0f;
	sunFlareTime = 0.0f;
	for ( int i = 0; i < MAX_PRECIPITATION; i++ ) {
		precipitation[i].Default();
	}
	numPrecipitation = 0;
}

bool idDeclEtqwAtmosphere::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token;

	FreeData();
	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "sunDir" ) ) {
			sunDir = ParseVector( src );
			sunDir.Normalize();
		} else if ( !token.Icmp( "sunColor" ) ) {
			sunColor = ParseVector( src );
		} else if ( !token.Icmp( "fogColor" ) ) {
			fogColor = ParseVector( src );
		} else if ( !token.Icmp( "fogStart" ) ) {
			fogStart = src.ParseFloat();
		} else if ( !token.Icmp( "fogEnd" ) ) {
			fogEnd = src.ParseFloat();
		} else if ( !token.Icmp( "fogDistHalf" ) ) {
			fogDistHalf = src.ParseFloat();
		} else if ( !token.Icmp( "fogHeightHalf" ) ) {
			fogHeightHalf = src.ParseFloat();
		} else if ( !token.Icmp( "fogHeightOffset" ) ) {
			fogHeightOffset = src.ParseFloat();
		} else if ( !token.Icmp( "ambientCubeMap" ) ) {
			src.ReadToken( &token );
			ambientCubeMap = token;
		} else if ( !token.Icmp( "minSpecShadowColor" ) ) {
			src.Parse1DMatrix( 3, minSpecShadowColor.ToFloatPtr() );
		} else if ( !token.Icmp( "sunMaterial" ) ) {
			src.ReadToken( &token );
			sunMaterial = token;
		} else if ( !token.Icmp( "windAngle" ) ) {
			windAngle = src.ParseFloat();
		} else if ( !token.Icmp( "windAngleDev" ) ) {
			windAngleDev = src.ParseFloat();
		} else if ( !token.Icmp( "windStrength" ) ) {
			windStrength = src.ParseFloat();
		} else if ( !token.Icmp( "windStrengthDev" ) ) {
			windStrengthDev = src.ParseFloat();
		} else if ( !token.Icmp( "sunSpriteMaterial" ) ) {
			src.ReadToken( &token );
			sunSpriteMaterial = token;
		} else if ( !token.Icmp( "sunSpriteSize" ) ) {
			sunSpriteSize = src.ParseFloat();
		} else if ( !token.Icmp( "sunFlareMaterial" ) ) {
			src.ReadToken( &token );
			sunFlareMaterial = token;
		} else if ( !token.Icmp( "sunFlareSize" ) ) {
			sunFlareSize = src.ParseFloat();
		} else if ( !token.Icmp( "sunFlareTime" ) ) {
			sunFlareTime = src.ParseFloat();
		} else if ( !token.Icmp( "skyGradientImage" ) ) {
			src.ReadToken( &token );
			skyGradientImage = token;
		} else if ( !token.Icmp( "postProcessParms" ) ) {
			src.ExpectTokenString( "{" );
			while ( src.ReadToken( &token ) && token != "}" ) {
				if ( !token.Icmp( "tint" ) ) {
					postTint = ParseVector( src );
				} else if ( !token.Icmp( "saturation" ) ) {
					postSaturation = src.ParseFloat();
				} else if ( !token.Icmp( "contrast" ) ) {
					postContrast = src.ParseFloat();
				} else if ( !token.Icmp( "glareParms" ) ) {
					src.Parse1DMatrix( 4, glareParms.ToFloatPtr() );
				} else if ( !token.Icmp( "glareBases" ) ) {
					src.Parse1DMatrix( 4, glareBases.ToFloatPtr() );
				} else {
					SkipValue( src );
				}
			}
		} else if ( !token.Icmp( "precipitationLayer" ) ) {
			if ( numPrecipitation < MAX_PRECIPITATION ) {
				if ( !precipitation[ numPrecipitation ].Parse( src ) ) {
					src.Warning( "bad precipitationLayer" );
					precipitation[ numPrecipitation ].Default();
				}
				numPrecipitation++;
			} else {
				SkipValue( src );
			}
		} else if ( !token.Icmp( "isNight" ) ) {
			isNight = src.ParseInt() != 0;
		} else if ( !token.Icmp( "cloudLayer" ) ) {
			src.ReadToken( &token );
			cloudLayer = token;
			const int layer = numCloudLayers < MAX_CLOUD_LAYERS ? numCloudLayers++ : -1;
			if ( layer >= 0 ) {
				layerMaterial[layer] = token;
				layerStyle[layer].Clear();
				memset( layerParms[layer], 0, sizeof( layerParms[layer] ) );
			}
			if ( src.CheckTokenString( "{" ) ) {
				while ( src.ReadToken( &token ) && token != "}" ) {
					if ( !token.Icmp( "style" ) ) {
						src.ReadToken( &token );
						cloudStyle = token;
						if ( layer >= 0 ) {
							layerStyle[layer] = token;
						}
					} else if ( !token.Icmp( "parms" ) ) {
						const int count = src.ParseInt();
						src.ExpectTokenString( "(" );
						for ( int i = 0; i < count; i++ ) {
							const float value = src.ParseFloat();
							if ( layer >= 0 && i < 12 ) {
								layerParms[layer][i] = value;
							}
						}
						src.ExpectTokenString( ")" );
					}
				}
			}
		} else {
			SkipValue( src );
		}
	}
	defaultPostTint = postTint;
	defaultPostSaturation = postSaturation;
	defaultPostContrast = postContrast;
	defaultGlareParms = glareParms;
	return true;
}

void idDeclEtqwAmbientCubeMap::FreeData( void ) {
	directions.Clear();
	colors.Clear();
	specularDirections.Clear();
	specularColors.Clear();
	minSpecAmbientColor.Set( 0.6f, 0.6f, 0.6f );
	ambientColor.Set( 0.5f, 0.5f, 0.5f );
	highLightColor.Set( 0.8f, 0.8f, 0.8f );
	brightness = 1.0f;
	envMap.Clear();
	indoors = false;
}

bool idDeclEtqwAmbientCubeMap::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token;

	FreeData();
	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "ambientLight" ) ) {
			idVec3 color( 1.0f, 1.0f, 1.0f );
			idVec3 dir( 1.0f, 0.0f, 0.0f );
			bool ambient = true;
			bool specular = true;
			src.ExpectTokenString( "{" );
			while ( src.ReadToken( &token ) && token != "}" ) {
				if ( !token.Icmp( "color" ) ) {
					color = ParseVector( src );
				} else if ( !token.Icmp( "direction" ) ) {
					dir = ParseVector( src );
				} else if ( !token.Icmp( "brightness" ) ) {
					color *= src.ParseFloat();
				} else if ( !token.Icmp( "ambient" ) ) {
					ambient = src.ParseInt() != 0;
				} else if ( !token.Icmp( "specular" ) ) {
					specular = src.ParseInt() != 0;
				} else {
					SkipValue( src );
				}
			}
			dir.Normalize();
			if ( ambient ) {
				directions.Append( dir );
				colors.Append( color );
			}
			if ( specular ) {
				specularDirections.Append( dir );
				specularColors.Append( color );
			}
		} else if ( !token.Icmp( "ambientColor" ) ) {
			ambientColor = ParseVector( src );
		} else if ( !token.Icmp( "highLightColor" ) ) {
			highLightColor = ParseVector( src );
		} else if ( !token.Icmp( "minSpecAmbientColor" ) ) {
			minSpecAmbientColor = ParseVector( src );
		} else if ( !token.Icmp( "brightness" ) ) {
			brightness = src.ParseFloat();
		} else if ( !token.Icmp( "indoors" ) ) {
			indoors = true;
		} else if ( !token.Icmp( "envMap" ) ) {
			src.ReadToken( &token );
			envMap = token;
		} else {
			SkipValue( src );
		}
	}
	return true;
}

void Etqw_RegisterAtmosphereDecls( void ) {
	declManager->RegisterDeclType( "atmosphere", DECL_ETQW_ATMOSPHERE, idDeclAllocator<idDeclEtqwAtmosphere> );
	declManager->RegisterDeclType( "ambientCubeMap", DECL_ETQW_AMBIENTCUBEMAP, idDeclAllocator<idDeclEtqwAmbientCubeMap> );
	declManager->RegisterDeclFolder( "atmosphere", ".atm", DECL_ETQW_ATMOSPHERE );
}

CLASS_DECLARATION( idEntity, etqwAtmosphere )
END_CLASS

etqwAtmosphere *etqwAtmosphere::master = NULL;

etqwAtmosphere::etqwAtmosphere( void ) {
	atmosphere = NULL;
	sunHandle = -1;
	ambientHandle = -1;
	skyHandle = -1;
	for ( int i = 0; i < idDeclEtqwAtmosphere::MAX_CLOUD_LAYERS; i++ ) {
		layerHandles[i] = -1;
	}
	skyPlaced = false;
	skyOrigin.Zero();
	skyAzimuth = 0.0f;
	activeInstance = -1;
	pendingSince = 0;
	memset( &skyEntity, 0, sizeof( skyEntity ) );
	sunSpriteHandle = -1;
	sunFlareHandle = -1;
	sunFlareScale = 0.0f;
	memset( &sunSprite, 0, sizeof( sunSprite ) );
	memset( &sunFlare, 0, sizeof( sunFlare ) );
	memset( &sunLight, 0, sizeof( sunLight ) );
	memset( &ambientLight, 0, sizeof( ambientLight ) );
	for ( int i = 0; i < idDeclEtqwAtmosphere::MAX_PRECIPITATION; i++ ) {
		precipitation[i] = NULL;
	}
}

etqwAtmosphere::~etqwAtmosphere( void ) {
	FreePrecipitation();
	if ( master != this ) {
		return;
	}
	master = NULL;
	FreeLights();
	renderSystem->SetAtmosphereFog( false, vec3_origin, 0.0f, 0.0f, 0.0f );
	renderSystem->SetSunLight( false, idVec3( 0, 0, 1 ), vec3_origin, 0.0f, false );
	renderSystem->SetAtmospherePost( NULL );
	if ( skyHandle != -1 ) {
		gameRenderWorld->FreeEntityDef( skyHandle );
	}
	FreeCloudLayers();
	FreeSunSprites();
}

void etqwAtmosphere::FreeLights( void ) {
	if ( sunHandle != -1 ) {
		gameRenderWorld->FreeLightDef( sunHandle );
		sunHandle = -1;
	}
	if ( ambientHandle != -1 ) {
		gameRenderWorld->FreeLightDef( ambientHandle );
		ambientHandle = -1;
	}

}

void etqwAtmosphere::Spawn( void ) {
	const char *declName = spawnArgs.GetString( "atmospheredecl" );
	atmosphere = static_cast<const idDeclEtqwAtmosphere *>( declManager->FindType( DECL_ETQW_ATMOSPHERE, declName, false ) );
	if ( !atmosphere ) {
		gameLocal.Warning( "atmosphere '%s' not found", declName );
		return;
	}

	const int numAreas = gameRenderWorld->NumAreas();
	const int area = gameRenderWorld->PointInArea( GetPhysics()->GetOrigin() );
	if ( !master || master->areaInstance.Num() != numAreas ) {
		master = this;
		instances.Append( atmosphere );
		areaInstance.SetNum( numAreas );
		for ( int i = 0; i < numAreas; i++ ) {
			areaInstance[i] = 0;
		}
		Activate( 0 );
		BecomeActive( TH_THINK );
		return;
	}

	const int instance = master->instances.Append( atmosphere );
	for ( int i = 0; i < numAreas && area >= 0; i++ ) {
		if ( i == area || gameRenderWorld->AreasAreConnected( area, i, PS_BLOCK_VIEW ) ) {
			master->areaInstance[i] = instance;
		}
	}
}

void etqwAtmosphere::Activate( int instance ) {
	if ( instance == activeInstance || instance < 0 || instance >= instances.Num() ) {
		return;
	}
	activeInstance = instance;
	atmosphere = instances[instance];
	gameLocal.Printf( "atmosphere %s active (sun color %s, %d precipitation layers)\n", atmosphere->GetName(), atmosphere->sunColor.ToString( 3 ), atmosphere->numPrecipitation );
	if ( skyHandle != -1 ) {
		gameRenderWorld->FreeEntityDef( skyHandle );
		skyHandle = -1;
	}
	FreeCloudLayers();
	skyPlaced = false;
	SetupLights();
	SetupCloudLayers();
	SetupSky();
	SetupSunSprites();
}

static idStr ImageFromStageLine( const char *text, const char *keyword ) {
	idLexer src( LEXFL_NOFATALERRORS | LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS );
	idToken token;
	src.LoadMemory( text, strlen( text ), "sky" );
	while ( src.ReadToken( &token ) ) {
		if ( token.Icmp( keyword ) ) {
			continue;
		}
		idStr last;
		while ( src.ReadTokenOnLine( &token ) ) {
			last = token;
		}
		return last;
	}
	return "";
}

void etqwAtmosphere::FreeCloudLayers( void ) {
	for ( int i = 0; i < idDeclEtqwAtmosphere::MAX_CLOUD_LAYERS; i++ ) {
		if ( layerHandles[i] != -1 ) {
			gameRenderWorld->FreeEntityDef( layerHandles[i] );
			layerHandles[i] = -1;
		}
	}
}

void etqwAtmosphere::SetupCloudLayers( void ) {
	int lastSkybox = -1;
	for ( int i = 0; i < atmosphere->numCloudLayers; i++ ) {
		if ( !atmosphere->layerStyle[i].Icmp( "skybox" ) ) {
			lastSkybox = i;
		}
	}
	for ( int i = lastSkybox + 1; i < atmosphere->numCloudLayers; i++ ) {
		if ( !atmosphere->layerStyle[i].Icmp( "skybox" ) ) {
			continue;
		}
		const idMaterial *material = declManager->FindMaterial( atmosphere->layerMaterial[i], false );
		if ( !material || material->GetNumStages() == 0 ) {
			continue;
		}
		idRenderModel *model = renderModelManager->FindModel( spawnArgs.GetString( atmosphere->layerStyle[i].Icmp( "old" ) ? "skymodel_box" : "skymodel_old", "models/skydomes/skydome_boxstyle2.ase" ) );
		if ( !model || model->IsDefaultModel() ) {
			continue;
		}
		renderEntity_t &ent = layerEntities[i];
		memset( &ent, 0, sizeof( ent ) );
		ent.hModel = model;
		ent.customShader = material;
		ent.bounds = model->Bounds();
		ent.axis = mat3_identity;
		ent.noShadow = true;
		ent.noSelfShadow = true;
		ent.etqwSky = true;
		ent.entityNum = entityNumber;
		memcpy( ent.shaderParms, atmosphere->layerParms[i], sizeof( atmosphere->layerParms[i] ) );
		layerHandles[i] = gameRenderWorld->AddEntityDef( &ent );
	}
}

void etqwAtmosphere::SetupSky( void ) {
	if ( !atmosphere->cloudLayer.Length() ) {
		return;
	}
	const idMaterial *layer = declManager->FindMaterial( atmosphere->cloudLayer, false );
	if ( !layer ) {
		return;
	}
	char *text = (char *)Mem_Alloc( layer->GetTextLength() + 1 );
	layer->GetText( text );
	idStr side = ImageFromStageLine( text, "map" );
	idStr top = ImageFromStageLine( text, "mask" );
	Mem_Free( text );
	if ( !side.Length() ) {
		return;
	}
	if ( !top.Length() ) {
		top = side;
	}

	idStr skyName = va( "etqwsky/%s", atmosphere->cloudLayer.c_str() );
	idStr skyText = va(
		"material %s {\n"
		"	noShadows\n"
		"	noSelfShadow\n"
		"	noFog\n"
		"	sort opaque\n"
		"	{\n"
		"		vertexProgram etqw_sky.vfp\n"
		"		fragmentProgram etqw_sky.vfp\n"
		"		fragmentMap 0 clamp linear highquality %s\n"
		"		fragmentMap 1 clamp_x linear highquality %s\n"
		"	}\n"
		"}\n", skyName.c_str(), top.c_str(), side.c_str() );
	idDecl *decl = declManager->CreateNewDecl( DECL_MATERIAL, skyName, "materials/etqwport_generated.mtr" );
	decl->SetText( skyText );
	decl->Invalidate();

	const char *modelName = spawnArgs.GetString( atmosphere->cloudStyle == "old" ? "skymodel_old" : "skymodel_box", "models/skydomes/skydome_boxstyle2.ase" );
	idRenderModel *model = renderModelManager->FindModel( modelName );
	if ( !model || model->IsDefaultModel() ) {
		return;
	}

	memset( &skyEntity, 0, sizeof( skyEntity ) );
	skyEntity.hModel = model;
	skyEntity.customShader = declManager->FindMaterial( skyName );
	skyEntity.bounds = model->Bounds();
	skyEntity.axis = mat3_identity;
	skyEntity.origin = vec3_origin;
	skyEntity.noShadow = true;
	skyEntity.noSelfShadow = true;
	skyEntity.etqwSky = true;
	skyEntity.entityNum = entityNumber;
	for ( int i = 0; i < 4; i++ ) {
		skyEntity.shaderParms[ i ] = 1.0f;
	}
	skyHandle = gameRenderWorld->AddEntityDef( &skyEntity );

}

void etqwAtmosphere::UpdateSky( void ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !player ) {
		return;
	}
	const float azimuth = RAD2DEG( idMath::ATan( atmosphere->sunDir.y, atmosphere->sunDir.x ) );
	const idVec3 eye = player->GetEyePosition();
	if ( skyPlaced && azimuth == skyAzimuth && ( eye - skyOrigin ).LengthSqr() < Square( 32.0f ) ) {
		return;
	}
	skyPlaced = true;
	skyOrigin = eye;
	skyAzimuth = azimuth;
	for ( int i = 0; i < idDeclEtqwAtmosphere::MAX_CLOUD_LAYERS; i++ ) {
		if ( layerHandles[i] == -1 ) {
			continue;
		}
		layerEntities[i].origin = eye + idVec3( 0.0f, 0.0f, i );
		layerEntities[i].axis = idAngles( 0.0f, azimuth, 0.0f ).ToMat3();
		gameRenderWorld->UpdateEntityDef( layerHandles[i], &layerEntities[i] );
	}
	if ( skyHandle == -1 ) {
		return;
	}
	skyEntity.origin = eye;
	skyEntity.axis = idAngles( 0.0f, azimuth, 0.0f ).ToMat3();
	gameRenderWorld->UpdateEntityDef( skyHandle, &skyEntity );

}

void etqwAtmosphere::FreeSunSprites( void ) {
	if ( sunSpriteHandle != -1 ) {
		gameRenderWorld->FreeEntityDef( sunSpriteHandle );
		sunSpriteHandle = -1;
	}
	if ( sunFlareHandle != -1 ) {
		gameRenderWorld->FreeEntityDef( sunFlareHandle );
		sunFlareHandle = -1;
	}
}

static void Etqw_SetupSunSprite( renderEntity_t &ent, const idDeclEtqwAtmosphere *atmosphere, const idVec3 &origin, const char *material, float size, int entityNum ) {
	memset( &ent, 0, sizeof( ent ) );
	ent.hModel = renderModelManager->FindModel( "_SPRITE" );
	ent.customShader = declManager->FindMaterial( material );
	ent.origin = origin;
	ent.axis = atmosphere->sunDir.ToMat3();
	ent.noShadow = true;
	ent.noSelfShadow = true;
	ent.etqwSky = true;
	ent.entityNum = entityNum;
	ent.shaderParms[ SHADERPARM_RED ] = atmosphere->sunColor.x;
	ent.shaderParms[ SHADERPARM_GREEN ] = atmosphere->sunColor.y;
	ent.shaderParms[ SHADERPARM_BLUE ] = atmosphere->sunColor.z;
	ent.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
	ent.shaderParms[ SHADERPARM_SPRITE_OFFSET ] = 60000.0f;
	ent.shaderParms[ SHADERPARM_SPRITE_WIDTH ] = size;
	ent.shaderParms[ SHADERPARM_SPRITE_HEIGHT ] = size;
	ent.bounds.Zero();
	ent.bounds.ExpandSelf( 200000.0f );
}

void etqwAtmosphere::SetupSunSprites( void ) {
	FreeSunSprites();
	if ( atmosphere->isNight ) {
		return;
	}
	const idVec3 origin = GetPhysics()->GetOrigin();
	if ( atmosphere->sunSpriteMaterial.Length() && atmosphere->sunSpriteSize > 0.0f ) {
		Etqw_SetupSunSprite( sunSprite, atmosphere, origin, atmosphere->sunSpriteMaterial, atmosphere->sunSpriteSize, entityNumber );
		sunSpriteHandle = gameRenderWorld->AddEntityDef( &sunSprite );
	}
	if ( atmosphere->sunFlareMaterial.Length() && atmosphere->sunFlareSize > 0.0f ) {
		Etqw_SetupSunSprite( sunFlare, atmosphere, origin, atmosphere->sunFlareMaterial, 0.0f, entityNumber );
		sunFlare.shaderParms[ SHADERPARM_ALPHA ] = 0.0f;
		sunFlareHandle = gameRenderWorld->AddEntityDef( &sunFlare );
	}
	sunFlareScale = 0.0f;
}

void etqwAtmosphere::UpdateSunFlare( void ) {
	if ( sunFlareHandle == -1 ) {
		return;
	}
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !player ) {
		return;
	}
	const renderView_t *view = player->GetRenderView();
	float target = 0.0f;
	if ( view && view->fov_x > 0.0f && view->fov_y > 0.0f ) {
		const idVec3 sun = sunFlare.origin + atmosphere->sunDir * 60000.0f;
		const idVec3 local = ( sun - view->vieworg ) * view->viewaxis.Transpose();
		if ( local.x > 1.0f ) {
			const float width = renderSystem->GetScreenWidth();
			const float height = renderSystem->GetScreenHeight();
			const float scaleX = width * 0.5f / idMath::Tan( DEG2RAD( view->fov_x * 0.5f ) );
			const float scaleY = height * 0.5f / idMath::Tan( DEG2RAD( view->fov_y * 0.5f ) );
			const float cx = width * 0.5f - local.y / local.x * scaleX;
			const float cy = height * 0.5f - local.z / local.x * scaleY;
			const float halfX = 1000.0f / local.x * scaleX;
			const float halfY = 1000.0f / local.x * scaleY;
			const float w = Max( 0.0f, Min( cx + halfX, width ) - Max( cx - halfX, 0.0f ) );
			const float h = Max( 0.0f, Min( cy + halfY, height ) - Max( cy - halfY, 0.0f ) );
			float pixels = w * h;
			if ( pixels > 0.0f ) {
				trace_t tr;
				gameLocal.clip.TracePoint( tr, view->vieworg, view->vieworg + atmosphere->sunDir * 65536.0f, MASK_OPAQUE, player );
				if ( tr.fraction < 1.0f && !( tr.c.material && ( tr.c.material->GetSurfaceFlags() & SURF_NOIMPACT ) ) ) {
					pixels = 0.0f;
				}
			}
			target = Min( 1.0f, pixels / 100.0f );
		}
	}
	const float growTime = atmosphere->sunFlareTime * 0.001f;
	if ( growTime > 0.0f ) {
		const float step = MS2SEC( gameLocal.msec ) / growTime;
		sunFlareScale = target > sunFlareScale ? Min( target, sunFlareScale + step ) : Max( target, sunFlareScale - step );
	} else {
		sunFlareScale = target;
	}
	if ( sunFlare.shaderParms[ SHADERPARM_ALPHA ] == sunFlareScale ) {
		return;
	}
	sunFlare.shaderParms[ SHADERPARM_SPRITE_WIDTH ] = atmosphere->sunFlareSize * sunFlareScale;
	sunFlare.shaderParms[ SHADERPARM_SPRITE_HEIGHT ] = atmosphere->sunFlareSize * sunFlareScale;
	sunFlare.shaderParms[ SHADERPARM_ALPHA ] = sunFlareScale;
	gameRenderWorld->UpdateEntityDef( sunFlareHandle, &sunFlare );
}

void etqwAtmosphere::SetupLights( void ) {
	FreeLights();

	idBounds bounds = gameLocal.clip.GetWorldBounds();
	if ( bounds.IsCleared() ) {
		bounds = idBounds( idVec3( -32768, -32768, -8192 ), idVec3( 32768, 32768, 16384 ) );
	}
	bounds.ExpandSelf( 1024.0f );
	idVec3 center = bounds.GetCenter();
	idVec3 extents = ( bounds[1] - bounds[0] ) * 0.5f;

	memset( &sunLight, 0, sizeof( sunLight ) );
	sunLight.shader = declManager->FindMaterial( "lights/etqwport_sun" );
	sunLight.pointLight = true;
	sunLight.parallel = true;
	sunLight.origin = center;
	sunLight.axis = mat3_identity;
	sunLight.lightRadius = extents;
	sunLight.lightCenter = atmosphere->sunDir * extents.Length();
	sunLight.noShadows = true;
	sunLight.etqwOutsideOnly = true;
	for ( int i = 0; i < 3; i++ ) {
		sunLight.shaderParms[ SHADERPARM_RED + i ] = atmosphere->sunColor[i] * g_etqwSunScale.GetFloat();
	}
	sunLight.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
	sunHandle = gameRenderWorld->AddLightDef( &sunLight );

	for ( int i = 0; i < 3; i++ ) {
		gameLocal.globalShaderParms[ 4 + i ] = atmosphere->sunColor[i];
	}

	const idDeclEtqwAmbientCubeMap *cube = NULL;
	if ( atmosphere->ambientCubeMap.Length() ) {
		cube = static_cast<const idDeclEtqwAmbientCubeMap *>( declManager->FindType( DECL_ETQW_AMBIENTCUBEMAP, atmosphere->ambientCubeMap, false ) );
	}
	float scale = 1.0f;
	if ( cube && cube->directions.Num() ) {
		scale = renderSystem->SetAmbientCubeLights( cube->directions.Num(), cube->directions.Ptr(), cube->colors.Ptr(), cube->ambientColor ) * cube->brightness;
		renderSystem->SetAmbientCubeBrightness( cube->brightness );
	} else {
		idVec3 dirs[2] = { idVec3( 0, 0, 1 ), idVec3( 0, 0, -1 ) };
		idVec3 colors[2] = { atmosphere->fogColor * 0.6f, atmosphere->fogColor * 0.3f };
		scale = renderSystem->SetAmbientCubeLights( 2, dirs, colors, vec3_origin );
		renderSystem->SetAmbientCubeBrightness( 1.0f );
	}

	memset( &ambientLight, 0, sizeof( ambientLight ) );
	ambientLight.shader = declManager->FindMaterial( "lights/etqwport_ambient" );
	ambientLight.pointLight = true;
	ambientLight.origin = center;
	ambientLight.axis = mat3_identity;
	ambientLight.lightRadius = extents;
	ambientLight.noShadows = true;
	ambientLight.etqwInsideOnly = g_etqwSunScale.GetFloat() > 0.0f;
	for ( int i = 0; i < 3; i++ ) {
		ambientLight.shaderParms[ SHADERPARM_RED + i ] = scale * g_etqwAmbientScale.GetFloat();
	}
	ambientLight.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
	ambientHandle = gameRenderWorld->AddLightDef( &ambientLight );

	renderSystem->SetSunLight( true, atmosphere->sunDir, atmosphere->sunColor * g_etqwSunScale.GetFloat(), scale * g_etqwAmbientScale.GetFloat(), g_etqwSunShadows.GetBool() );

	renderSystem->SetAtmosphereFog( g_etqwFog.GetBool(), atmosphere->fogColor, atmosphere->fogDistHalf * g_etqwFogScale.GetFloat(),
		atmosphere->fogHeightHalf, atmosphere->fogHeightOffset );

	idRenderSystem::etqwAtmospherePost_t post;
	memset( &post, 0, sizeof( post ) );
	post.sunMaterial = atmosphere->sunMaterial.Length() ? declManager->FindMaterial( atmosphere->sunMaterial, false ) : NULL;
	const float windRadians = DEG2RAD( atmosphere->windAngle );
	post.wind.Set( idMath::Cos( windRadians ), idMath::Sin( windRadians ) );
	post.tint = atmosphere->postTint;
	post.saturation = atmosphere->postSaturation;
	post.contrast = atmosphere->postContrast;
	post.glareParms = atmosphere->glareParms;
	post.glareBases = atmosphere->glareBases;
	post.skyGradient = renderSystem->EtqwSkyGradient( atmosphere->skyGradientImage );
	post.minSpecShadowColor = atmosphere->minSpecShadowColor;
	post.skyOrigin = GetPhysics()->GetOrigin();
	post.fogStart = atmosphere->fogStart;
	post.fogEnd = atmosphere->fogEnd;
	post.minSpecAmbientColor = ( cube ? cube->minSpecAmbientColor : idVec3( 0.6f, 0.6f, 0.6f ) ) * g_etqwAmbientScale.GetFloat();
	post.smokeLow = cube ? cube->ambientColor : idVec3( 1.0f, 1.0f, 1.0f );
	post.smokeHigh = cube ? cube->highLightColor : idVec3( 1.0f, 1.0f, 1.0f );
	post.environmentCube = renderSystem->EtqwEnvironmentCube( cube ? cube->envMap.c_str() : "" );
	renderSystem->SetAtmospherePost( &post );

	gameLocal.globalShaderParms[ 2 ] = post.wind.x;
	gameLocal.globalShaderParms[ 3 ] = post.wind.y;
	const float desaturated = ( atmosphere->sunColor.x + atmosphere->sunColor.y + atmosphere->sunColor.z ) * 0.33f * 0.8f;
	gameLocal.globalShaderParms[ 0 ] = atmosphere->sunColor.x * 0.2f + desaturated;
	gameLocal.globalShaderParms[ 1 ] = atmosphere->sunColor.y * 0.2f + desaturated;
	gameLocal.globalShaderParms[ 7 ] = atmosphere->sunColor.z * 0.2f + desaturated;
}

void etqwAtmosphere::Think( void ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( player && areaInstance.Num() ) {
		const int area = gameRenderWorld->PointInArea( player->GetEyePosition() );
		const int wanted = area >= 0 && area < areaInstance.Num() ? areaInstance[area] : activeInstance;
		if ( wanted == activeInstance || activeInstance < 0 ) {
			pendingSince = gameLocal.time;
		}
		if ( activeInstance < 0 || gameLocal.time - pendingSince >= 250 ) {
			Activate( wanted );
		}
	}

	UpdateSky();
	UpdateSunFlare();
	UpdatePrecipitation();

	if ( g_etqwSunScale.IsModified() || g_etqwAmbientScale.IsModified() || g_etqwSunShadows.IsModified() || g_etqwFog.IsModified() || g_etqwFogScale.IsModified() ) {
		g_etqwFog.ClearModified();
		g_etqwFogScale.ClearModified();
		g_etqwSunScale.ClearModified();
		g_etqwAmbientScale.ClearModified();
		g_etqwSunShadows.ClearModified();
		SetupLights();
	}
}

extern idCVar g_skipPrecipitation;

void etqwAtmosphere::UpdatePrecipitation( void ) {
	if ( master != this ) {
		FreePrecipitation();
		return;
	}
	for ( int i = 0; i < idDeclEtqwAtmosphere::MAX_PRECIPITATION; i++ ) {
		const etqwPrecipitationParms_t *wanted = NULL;
		if ( atmosphere && i < atmosphere->numPrecipitation && !g_skipPrecipitation.GetBool() ) {
			const etqwPrecipitationParms_t &p = atmosphere->precipitation[i];
			if ( p.type == etqwPrecipitationParms_t::PT_RAIN || p.type == etqwPrecipitationParms_t::PT_SNOW ) {
				wanted = &p;
			}
		}
		if ( precipitation[i] && ( !wanted || !( precipitation[i]->Parms() == *wanted ) ) ) {
			delete precipitation[i];
			precipitation[i] = NULL;
		}
		if ( wanted && !precipitation[i] ) {
			precipitation[i] = new etqwPrecipitation( *wanted );
		}
		if ( precipitation[i] ) {
			precipitation[i]->Update();
		}
	}
}

void etqwAtmosphere::FreePrecipitation( void ) {
	for ( int i = 0; i < idDeclEtqwAtmosphere::MAX_PRECIPITATION; i++ ) {
		delete precipitation[i];
		precipitation[i] = NULL;
	}
}

int Etqw_RegisterAmbientCube( const char *name ) {
	const idDeclEtqwAmbientCubeMap *cube = static_cast<const idDeclEtqwAmbientCubeMap *>( declManager->FindType( DECL_ETQW_AMBIENTCUBEMAP, name, false ) );
	if ( !cube || !cube->directions.Num() ) {
		return -1;
	}
	return renderSystem->RegisterAmbientCube( cube->GetName(), cube->directions.Num(), cube->directions.Ptr(), cube->colors.Ptr(), cube->brightness, cube->ambientColor, cube->minSpecAmbientColor * g_etqwAmbientScale.GetFloat(), cube->highLightColor, cube->envMap );
}

CLASS_DECLARATION( idEntity, etqwAmbientLight )
END_CLASS

void etqwAmbientLight::Spawn( void ) {
	const char *name = spawnArgs.GetString( "ambientCubeMap" );
	const int cube = name[0] ? Etqw_RegisterAmbientCube( name ) : -1;
	if ( cube < 0 ) {
		gameLocal.Warning( "light_ambient '%s': ambientCubeMap '%s' not found", GetName(), name );
		return;
	}
	gameRenderWorld->FloodAmbientCube( GetPhysics()->GetOrigin(), cube );
}

idVec3 Etqw_WindVector( void ) {
	const idDeclEtqwAtmosphere *atm = etqwAtmosphere::CurrentDecl();
	if ( !atm ) {
		return vec3_origin;
	}
	const float timeScale = 0.00005f;
	float lerp = idMath::Sin( gameLocal.time * timeScale );
	const float angle = atm->windAngle + lerp * atm->windAngleDev;
	lerp = idMath::Sin( gameLocal.time * timeScale + 1.23f );
	const float strength = atm->windStrength + lerp * atm->windStrengthDev;
	float s, c;
	idMath::SinCos( DEG2RAD( angle ), s, c );
	return idVec3( c, s, 0.0f ) * strength;
}

void etqwAtmosphere::PostProcessChanged( void ) {
	if ( master != NULL ) {
		master->SetupLights();
	}
}

static idDeclEtqwAtmosphere *PostProcessDecl( void ) {
	return const_cast< idDeclEtqwAtmosphere * >( etqwAtmosphere::CurrentDecl() );
}

ETQW_OBJECT_EVENT( etqwAtmosphere, isNight ) {
	const idDeclEtqwAtmosphere *atm = etqwAtmosphere::CurrentDecl();
	etqwScript::sdProgram::ReturnBoolean( atm != NULL && atm->isNight );
}

ETQW_OBJECT_EVENT( etqwAtmosphere, resetPostProcess ) {
	idDeclEtqwAtmosphere *atm = PostProcessDecl();
	if ( atm == NULL ) {
		return;
	}
	atm->postTint = atm->defaultPostTint;
	atm->postSaturation = atm->defaultPostSaturation;
	atm->postContrast = atm->defaultPostContrast;
	atm->glareParms = atm->defaultGlareParms;
	etqwAtmosphere::PostProcessChanged();
}

ETQW_OBJECT_EVENT( etqwAtmosphere, getDefaultPostProcessSaturation ) {
	const idDeclEtqwAtmosphere *atm = etqwAtmosphere::CurrentDecl();
	if ( atm != NULL ) {
		etqwScript::sdProgram::ReturnFloat( atm->defaultPostSaturation );
	}
}

ETQW_OBJECT_EVENT( etqwAtmosphere, getDefaultPostProcessGlareSourceBrightness ) {
	const idDeclEtqwAtmosphere *atm = etqwAtmosphere::CurrentDecl();
	if ( atm != NULL ) {
		etqwScript::sdProgram::ReturnFloat( atm->defaultGlareParms[ 0 ] );
	}
}

ETQW_OBJECT_EVENT( etqwAtmosphere, getDefaultPostProcessGlareBlurBrightness ) {
	const idDeclEtqwAtmosphere *atm = etqwAtmosphere::CurrentDecl();
	if ( atm != NULL ) {
		etqwScript::sdProgram::ReturnFloat( atm->defaultGlareParms[ 1 ] );
	}
}

ETQW_OBJECT_EVENT( etqwAtmosphere, getDefaultPostProcessGlareBrightnessThreshold ) {
	const idDeclEtqwAtmosphere *atm = etqwAtmosphere::CurrentDecl();
	if ( atm != NULL ) {
		etqwScript::sdProgram::ReturnFloat( atm->defaultGlareParms[ 2 ] );
	}
}

ETQW_OBJECT_EVENT( etqwAtmosphere, getDefaultPostProcessGlareThresholdDependency ) {
	const idDeclEtqwAtmosphere *atm = etqwAtmosphere::CurrentDecl();
	if ( atm != NULL ) {
		etqwScript::sdProgram::ReturnFloat( atm->defaultGlareParms[ 3 ] );
	}
}

ETQW_OBJECT_EVENT( etqwAtmosphere, setPostProcessTint ) {
	idDeclEtqwAtmosphere *atm = PostProcessDecl();
	if ( atm != NULL ) {
		atm->postTint = etqwScript::EventArgVector( args, 0 );
		etqwAtmosphere::PostProcessChanged();
	}
}

ETQW_OBJECT_EVENT( etqwAtmosphere, setPostProcessSaturation ) {
	idDeclEtqwAtmosphere *atm = PostProcessDecl();
	if ( atm != NULL ) {
		atm->postSaturation = etqwScript::EventArgFloat( args, 0 );
		etqwAtmosphere::PostProcessChanged();
	}
}

ETQW_OBJECT_EVENT( etqwAtmosphere, setPostProcessContrast ) {
	idDeclEtqwAtmosphere *atm = PostProcessDecl();
	if ( atm != NULL ) {
		atm->postContrast = etqwScript::EventArgFloat( args, 0 );
		etqwAtmosphere::PostProcessChanged();
	}
}

ETQW_OBJECT_EVENT( etqwAtmosphere, setPostProcessGlareParms ) {
	idDeclEtqwAtmosphere *atm = PostProcessDecl();
	if ( atm != NULL ) {
		atm->glareParms.Set( etqwScript::EventArgFloat( args, 0 ), etqwScript::EventArgFloat( args, 1 ), etqwScript::EventArgFloat( args, 2 ), etqwScript::EventArgFloat( args, 3 ) );
		etqwAtmosphere::PostProcessChanged();
	}
}
