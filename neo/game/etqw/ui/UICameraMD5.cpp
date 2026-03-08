#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/UICameraMD5.h"
#include "gamesys/SysCvar.h"

idCamera_MD5::idCamera_MD5( void ) {
	offset.Zero();
	frameRate = 0;
	cycle = 1;
	starttime = 0;
}

idCamera_MD5::~idCamera_MD5( void ) {
}

bool idCamera_MD5::LoadAnim( const char* filename ) {
	int			version;
	idLexer		parser( LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS | LEXFL_NOSTRINGCONCAT );
	idToken		token;
	int			numFrames;
	int			numCuts;
	int			i;
	idStr		md5FileName;

	md5FileName = filename;
	md5FileName.SetFileExtension( MD5_CAMERA_EXT );
	if ( !parser.LoadFile( md5FileName ) ) {
		gameLocal.Warning( "Failed to open '%s'", md5FileName.c_str() );
		return false;
	}

	cameraCuts.Clear();
	cameraCuts.SetGranularity( 1 );
	camera.Clear();
	camera.SetGranularity( 1 );

	parser.ExpectTokenString( MD5_VERSION_STRING );
	version = parser.ParseInt();
	if ( version != MD5_VERSION ) {
		parser.Error( "Invalid version %d.  Should be version %d", version, MD5_VERSION );
		return false;
	}

	parser.ExpectTokenString( "commandline" );
	parser.ReadToken( &token );

	parser.ExpectTokenString( "numFrames" );
	numFrames = parser.ParseInt();
	if ( numFrames <= 0 ) {
		parser.Error( "Invalid number of frames: %d", numFrames );
		return false;
	}

	parser.ExpectTokenString( "frameRate" );
	frameRate = parser.ParseInt();
	if ( frameRate <= 0 ) {
		parser.Error( "Invalid framerate: %d", frameRate );
		return false;
	}

	parser.ExpectTokenString( "numCuts" );
	numCuts = parser.ParseInt();
	if ( ( numCuts < 0 ) || ( numCuts > numFrames ) ) {
		parser.Error( "Invalid number of camera cuts: %d", numCuts );
		return false;
	}

	parser.ExpectTokenString( "cuts" );
	parser.ExpectTokenString( "{" );
	cameraCuts.SetNum( numCuts );
	for( i = 0; i < numCuts; i++ ) {
		cameraCuts[ i ] = parser.ParseInt();
		if ( ( cameraCuts[ i ] < 1 ) || ( cameraCuts[ i ] >= numFrames ) ) {
			parser.Error( "Invalid camera cut" );
			return false;
		}
	}
	parser.ExpectTokenString( "}" );

	parser.ExpectTokenString( "camera" );
	parser.ExpectTokenString( "{" );
	camera.SetNum( numFrames );
	for( i = 0; i < numFrames; i++ ) {
		parser.Parse1DMatrix( 3, camera[ i ].t.ToFloatPtr() );
		parser.Parse1DMatrix( 3, camera[ i ].q.ToFloatPtr() );
		camera[ i ].fov = parser.ParseFloat();
	}
	parser.ExpectTokenString( "}" );

	return true;
}

bool idCamera_MD5::Evaluate( idVec3& origin, idMat3& axis, float& fov, int time ) {
	int				realFrame;
	int				frame;
	int				frameTime;
	float			lerp;
	float			invlerp;
	cameraFrame_t	*camFrame;
	int				i;
	int				cut;
	idQuat			q1, q2, q3;
	bool			stopped = false;

	if ( camera.Num() == 0 ) {

		origin = vec3_origin;
		axis = mat3_identity;
		fov = 90.f;
		return stopped;
	}

	if ( frameRate == USERCMD_HZ ) {
		frameTime	= time - starttime;
		frame		= frameTime / gameLocal.msec;
		lerp		= 0.0f;
	} else {
		frameTime	= ( time - starttime ) * frameRate;
		frame		= frameTime / 1000;
		lerp		= ( frameTime % 1000 ) * 0.001f;
	}

	realFrame = frame;
	cut = 0;
	for( i = 0; i < cameraCuts.Num(); i++ ) {
		if ( frame < cameraCuts[ i ] ) {
			break;
		}
		frame++;
		cut++;
	}

	if ( g_debugCinematic.GetBool() ) {
		int prevFrameTime	= ( time - starttime - gameLocal.msec ) * frameRate;
		int prevFrame		= prevFrameTime / 1000;
		int prevCut;

		prevCut = 0;
		for( i = 0; i < cameraCuts.Num(); i++ ) {
			if ( prevFrame < cameraCuts[ i ] ) {
				break;
			}
			prevFrame++;
			prevCut++;
		}

		if ( prevCut != cut ) {
			gameLocal.Printf( "%d: cut %d\n", gameLocal.framenum, cut );
		}
	}

	if ( ( frame < 0 ) || ( camera.Num() < 2 ) ) {
		axis = camera[ 0 ].q.ToQuat().ToMat3();
		origin = camera[ 0 ].t + offset;
		fov = camera[ 0 ].fov;
	} else if ( frame > camera.Num() - 2 ) {
		if ( cycle > 0 ) {
			cycle--;
		}

		if ( cycle != 0 ) {

			starttime += ( ( camera.Num() - cameraCuts.Num() ) * 1000 ) / frameRate;
			Evaluate( origin, axis, fov, time );
			return stopped;
		}

		stopped = true;

		camFrame = &camera[ camera.Num() - 1 ];
		axis = camFrame->q.ToQuat().ToMat3();
		origin = camFrame->t + offset;
		fov = camFrame->fov;
	} else if ( lerp == 0.0f ) {
		camFrame = &camera[ frame ];
		axis = camFrame[ 0 ].q.ToMat3();
		origin = camFrame[ 0 ].t + offset;
		fov = camFrame[ 0 ].fov;
	} else {
		camFrame = &camera[ frame ];
		invlerp = 1.0f - lerp;
		q1 = camFrame[ 0 ].q.ToQuat();
		q2 = camFrame[ 1 ].q.ToQuat();
		q3.Slerp( q1, q2, lerp );
		axis = q3.ToMat3();
		origin = camFrame[ 0 ].t * invlerp + camFrame[ 1 ].t * lerp + offset;
		fov = camFrame[ 0 ].fov * invlerp + camFrame[ 1 ].fov * lerp;
	}

	if ( g_showcamerainfo.GetBool() ) {
		gameLocal.Printf( "^5Frame: ^7%d/%d\n\n\n", realFrame + 1, camera.Num() - cameraCuts.Num() );
	}

	return stopped;
}
