#ifndef __JA_COMMON_H__
#define __JA_COMMON_H__

#include "sys/platform.h"
#include "idlib/Lib.h"
#include "idlib/Str.h"
#include "idlib/Lexer.h"
#include "idlib/Dict.h"
#include "idlib/containers/List.h"
#include "idlib/math/Vector.h"
#include "idlib/math/Matrix.h"
#include "idlib/math/Plane.h"
#include "idlib/geometry/DrawVert.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/CmdSystem.h"

class jaImage {
public:
	int				width;
	int				height;
	int				channels;
	idList<byte>	data;

					jaImage() : width( 0 ), height( 0 ), channels( 0 ) {}

	void			Alloc( int w, int h, int c ) { width = w; height = h; channels = c; data.SetNum( w * h * c ); }
	byte *			Pixel( int x, int y ) { return &data[ ( y * width + x ) * channels ]; }
	const byte *	Pixel( int x, int y ) const { return &data[ ( y * width + x ) * channels ]; }
	bool			IsEmpty() const { return width == 0; }

	bool			LoadTGA( const char *relativePath, bool quiet = false );
	bool			WriteTGA( const char *relativePath, bool topDown = false ) const;
};

class jaOptions {
public:
	void			Parse( const idCmdArgs &args, int first = 1 );
	bool			Has( const char *name ) const;
	const char *	Get( const char *name, int index = 0, const char *def = "" ) const;
	float			GetFloat( const char *name, int index, float def ) const { return atof( Get( name, index, va( "%g", def ) ) ); }
	int				GetInt( const char *name, int index, int def ) const { return atoi( Get( name, index, va( "%d", def ) ) ); }

	idStrList		positional;
private:
	idList<int>		optionStart;
	idStrList		tokens;
};

void		JA_Printf( const char *fmt, ... ) id_attribute((format(printf,1,2)));
void		JA_Warning( const char *fmt, ... ) id_attribute((format(printf,1,2)));
int			JA_NumWarnings();
void		JA_ResetWarnings();

void		JA_Normalize( float &x, float &y, float &z );

void		JA_RegisterCommands();

void		JA_CompileWorld_f( const idCmdArgs &args );
void		JA_MakeMegaTexture_f( const idCmdArgs &args );
void		JA_MegaGen_f( const idCmdArgs &args );
void		JA_RenderLight_f( const idCmdArgs &args );
void		JA_AAS_f( const idCmdArgs &args );
void		JA_AASExpand_f( const idCmdArgs &args );
void		JA_AASFinish_f( const idCmdArgs &args );
void		JA_AASAreas_f( const idCmdArgs &args );
void		JA_GenImage_f( const idCmdArgs &args );
void		JA_TraceTest_f( const idCmdArgs &args );
void		JA_TangentTest_f( const idCmdArgs &args );

#endif
