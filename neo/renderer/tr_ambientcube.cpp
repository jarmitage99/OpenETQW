#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/Image.h"

typedef struct {
	idStr				name;
	idList<idVec3>		dirs;
	idList<idVec3>		colors;
	idVec3				fill;
	idVec3				minSpecAmbient;
	idVec3				gradientLow;
	idVec3				gradientHigh;
	float				normScale;
	float				brightness;
	idImage *			image;
	idImage *			environment;
} etqwAmbientCube_t;

static idList<etqwAmbientCube_t *> ambientCubes;

void R_ETQW_BakeAmbientCube( idImage *image, const idList<idVec3> &dirs, const idList<idVec3> &colors, const idVec3 &fill, float normScale ) {
	const int size = 32;
	static byte faces[6][size][size][4];
	const byte *pics[6];

	for ( int f = 0; f < 6; f++ ) {
		for ( int y = 0; y < size; y++ ) {
			for ( int x = 0; x < size; x++ ) {
				const float s = 2.0f * ( x + 0.5f ) / size - 1.0f;
				const float t = 2.0f * ( y + 0.5f ) / size - 1.0f;
				idVec3 dir;
				switch( f ) {
					case 0: dir.Set( 1.0f, -t, -s ); break;
					case 1: dir.Set( -1.0f, -t, s ); break;
					case 2: dir.Set( s, 1.0f, t ); break;
					case 3: dir.Set( s, -1.0f, -t ); break;
					case 4: dir.Set( s, -t, 1.0f ); break;
					default: dir.Set( -s, -t, -1.0f ); break;
				}
				dir.Normalize();
				idVec3 color = fill;
				for ( int i = 0; i < dirs.Num(); i++ ) {
					const float d = dir * dirs[i];
					if ( d > 0.0f ) {
						color += colors[i] * d;
					}
				}
				color /= normScale;
				for ( int c = 0; c < 3; c++ ) {
					faces[f][y][x][c] = idMath::ClampInt( 0, 255, idMath::FtoiFast( color[c] * 255.0f ) );
				}
				faces[f][y][x][3] = 255;
			}
		}
		pics[f] = faces[f][0][0];
	}
	image->GenerateCubeImage( pics, size, TF_LINEAR, false, TD_HIGH_QUALITY );
}

static void R_ETQW_AmbientCubeImage( idImage *image ) {
	const int index = atoi( image->imgName.c_str() + strlen( "_etqwAmbientCube" ) );
	if ( index <= 0 || index >= ambientCubes.Num() ) {
		image->MakeDefault();
		return;
	}
	const etqwAmbientCube_t *cube = ambientCubes[index];
	R_ETQW_BakeAmbientCube( image, cube->dirs, cube->colors, cube->fill, cube->normScale );
}

idImage *idRenderSystemLocal::EtqwEnvironmentCube( const char *name ) {
	if ( !name || !name[0] ) {
		return NULL;
	}
	R_SMP_TakeContext();
	idImage *image = globalImages->ImageFromFile( name, TF_DEFAULT, false, TR_CLAMP, TD_HIGH_QUALITY, CF_NATIVE );
	if ( image == NULL || image->defaulted ) {
		return NULL;
	}
	return image;
}

void RB_ETQW_BindEnvironmentCube( int cube ) {
	if ( cube > 0 && cube < ambientCubes.Num() && ambientCubes[cube] && ambientCubes[cube]->environment ) {
		ambientCubes[cube]->environment->Bind();
	} else if ( backEnd.atmo.atmospherePostValid && backEnd.atmo.atmospherePost.environmentCube ) {
		backEnd.atmo.atmospherePost.environmentCube->Bind();
	} else if ( cube > 0 && cube < ambientCubes.Num() && ambientCubes[cube] ) {
		ambientCubes[cube]->image->Bind();
	} else {
		globalImages->ambientNormalMap->Bind();
	}
}

int idRenderSystemLocal::RegisterAmbientCube( const char *name, int numLights, const idVec3 *directions, const idVec3 *colors, float brightness, const idVec3 &ambientColor, const idVec3 &minSpecAmbientColor, const idVec3 &highLightColor, const char *envMap ) {
	for ( int i = 1; i < ambientCubes.Num(); i++ ) {
		if ( !ambientCubes[i]->name.Icmp( name ) ) {
			return i;
		}
	}
	R_SMP_TakeContext();
	if ( !ambientCubes.Num() ) {
		ambientCubes.Append( NULL );
	}
	etqwAmbientCube_t *cube = new etqwAmbientCube_t;
	cube->name = name;
	cube->fill.Zero();
	cube->minSpecAmbient = minSpecAmbientColor;
	cube->gradientLow = ambientColor;
	cube->gradientHigh = highLightColor;
	for ( int i = 0; i < numLights; i++ ) {
		idVec3 dir = directions[i];
		if ( dir.Normalize() < 0.001f ) {
			continue;
		}
		cube->dirs.Append( dir );
		cube->colors.Append( colors[i] );
	}
	cube->brightness = brightness;
	cube->normScale = 1.0f;
	cube->environment = EtqwEnvironmentCube( envMap );
	const int index = ambientCubes.Append( cube );
	const char *imageName = va( "_etqwAmbientCube%d", index );
	const bool existed = globalImages->GetImage( imageName ) != NULL;
	cube->image = globalImages->ImageFromFunction( imageName, R_ETQW_AmbientCubeImage );
	if ( existed ) {
		cube->image->Reload( false, true );
	}
	return index;
}

void R_ETQW_ClearAmbientCubes( void ) {
	R_SMP_TakeContext();
	for ( int i = 1; i < ambientCubes.Num(); i++ ) {
		delete ambientCubes[i];
	}
	ambientCubes.Clear();
}

void idRenderWorldLocal::FloodAmbientCube( const idVec3 &origin, int cube ) {
	if ( !portalAreas || numPortalAreas <= 0 ) {
		return;
	}
	int start = PointInArea( origin );
	if ( start < 0 ) {
		return;
	}
	if ( !etqwAreaAmbientCube.Num() ) {
		etqwAreaAmbientCube.SetNum( numPortalAreas );
		for ( int i = 0; i < numPortalAreas; i++ ) {
			etqwAreaAmbientCube[i] = 0;
		}
	}
	idList<bool> visited;
	visited.SetNum( numPortalAreas );
	for ( int i = 0; i < numPortalAreas; i++ ) {
		visited[i] = false;
	}
	idList<int> stack;
	stack.Append( start );
	visited[start] = true;
	while ( stack.Num() ) {
		const int area = stack[ stack.Num() - 1 ];
		stack.RemoveIndex( stack.Num() - 1 );
		etqwAreaAmbientCube[area] = cube;
		for ( portal_t *p = portalAreas[area].portals; p; p = p->next ) {
			if ( p->doublePortal->etqwFlags & ETQW_PORTAL_BLOCKAMBIENT ) {
				continue;
			}
			if ( !visited[p->intoArea] ) {
				visited[p->intoArea] = true;
				stack.Append( p->intoArea );
			}
		}
	}
}

static idCVar r_etqwAreaAmbient( "r_etqwAreaAmbient", "1", CVAR_RENDERER | CVAR_BOOL, "ambient cube maps per area (interiors), 0 = the atmosphere's everywhere" );

int R_ETQW_AreaOfEntity( idRenderEntityLocal *def ) {
	if ( def->ambientArea == -2 && def->world ) {
		const idVec3 center = def->parms.origin + def->referenceBounds.GetCenter() * def->parms.axis;
		def->ambientArea = def->world->PointInArea( center );
		if ( def->ambientArea < 0 ) {
			def->ambientArea = def->world->PointInArea( def->parms.origin );
		}
	}
	return def->ambientArea;
}

int R_ETQW_AmbientCubeOfEntity( idRenderEntityLocal *def ) {
	idRenderWorldLocal *world = def->world;
	if ( !world || !world->etqwAreaAmbientCube.Num() || !r_etqwAreaAmbient.GetBool() ) {
		return 0;
	}
	R_ETQW_AreaOfEntity( def );
	if ( def->ambientArea < 0 || def->ambientArea >= world->etqwAreaAmbientCube.Num() ) {
		return 0;
	}
	return world->etqwAreaAmbientCube[ def->ambientArea ];
}

static int rbBoundCube = -1;
static int rbBoundCubeFrame = -1;

void RB_ETQW_ResetAmbientCube( void ) {
	rbBoundCube = -1;
}

void RB_ETQW_BindAmbientCube( int cube ) {
	if ( cube < 0 || cube >= ambientCubes.Num() || !ambientCubes[cube] ) {
		cube = 0;
	}
	globalImages->ambientNormalMap->Bind();
	float scale = backEnd.atmo.sunAmbientScale;
	idVec3 minSpecAmbient = backEnd.atmo.atmospherePost.minSpecAmbientColor;
	if ( cube > 0 ) {
		minSpecAmbient = ambientCubes[cube]->minSpecAmbient;
		ambientCubes[cube]->image->Bind();
		scale = backEnd.atmo.sunAmbientScale / Max( backEnd.atmo.ambientCubeBrightness, 0.0001f ) * ambientCubes[cube]->brightness;
		if ( !R_ETQW_MapView( backEnd.viewDef ) ) {
			scale = ambientCubes[cube]->brightness;
		}
	}
	if ( cube == rbBoundCube && rbBoundCubeFrame == backEnd.frameCount ) {
		return;
	}
	rbBoundCube = cube;
	rbBoundCubeFrame = backEnd.frameCount;
	RB_ETQW_SetSunParmsAmbient( scale );
	const float amb[4] = { minSpecAmbient.x, minSpecAmbient.y, minSpecAmbient.z, 0.0f };
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SUN_AMBIENT, amb );
}

void RB_ETQW_SetSmokeGradient( int cube ) {
	idVec3 low( 1.0f, 1.0f, 1.0f ), high( 1.0f, 1.0f, 1.0f );
	if ( cube > 0 && cube < ambientCubes.Num() && ambientCubes[cube] ) {
		low = ambientCubes[cube]->gradientLow;
		high = ambientCubes[cube]->gradientHigh;
	} else if ( backEnd.atmo.atmospherePostValid ) {
		low = backEnd.atmo.atmospherePost.smokeLow;
		high = backEnd.atmo.atmospherePost.smokeHigh;
	}
	const float l[4] = { low.x, low.y, low.z, 1.0f };
	const float h[4] = { high.x, high.y, high.z, 1.0f };
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SMOKE_LOW, l );
	qglProgramEnvParameter4fvARB( GL_FRAGMENT_PROGRAM_ARB, PP_ETQW_SMOKE_HIGH, h );
}
