#include "tools/ja/ja_common.h"

static int ja_numWarnings;

void JA_Printf( const char *fmt, ... ) {
	va_list argptr;
	char text[4096];
	va_start( argptr, fmt );
	idStr::vsnPrintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );
	common->Printf( "%s", text );
}

void JA_Warning( const char *fmt, ... ) {
	va_list argptr;
	char text[4096];
	va_start( argptr, fmt );
	idStr::vsnPrintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );
	ja_numWarnings++;
	common->Warning( "%s", text );
}

int JA_NumWarnings() {
	return ja_numWarnings;
}

void JA_ResetWarnings() {
	ja_numWarnings = 0;
}

void JA_Normalize( float &x, float &y, float &z ) {
	const float lenSqr = (float)( ( (double)y * y + (double)x * x ) + (double)z * z );
	const float len = (float)sqrt( (double)lenSqr );
	if ( !( 1.1920929e-07f < len ) ) {
		return;
	}
	const float inv = (float)( 1.0 / len );
	x = (float)( (double)x * inv );
	y = (float)( (double)y * inv );
	z = (float)( (double)z * inv );
}

void jaOptions::Parse( const idCmdArgs &args, int first ) {
	tokens.Clear();
	optionStart.Clear();
	positional.Clear();
	for ( int i = first; i < args.Argc(); i++ ) {
		tokens.Append( args.Argv( i ) );
	}
	for ( int i = 0; i < tokens.Num(); i++ ) {
		const idStr &t = tokens[i];
		if ( t.Length() > 1 && t[0] == '-' && !( t[1] >= '0' && t[1] <= '9' ) && t[1] != '.' ) {
			optionStart.Append( i );
		}
	}
	if ( tokens.Num() && ( optionStart.Num() == 0 || optionStart[ optionStart.Num() - 1 ] != tokens.Num() - 1 ) ) {
		positional.Append( tokens[ tokens.Num() - 1 ] );
	}
}

bool jaOptions::Has( const char *name ) const {
	for ( int i = 0; i < optionStart.Num(); i++ ) {
		if ( !tokens[ optionStart[i] ].Icmp( va( "-%s", name ) ) ) {
			return true;
		}
	}
	return false;
}

const char *jaOptions::Get( const char *name, int index, const char *def ) const {
	for ( int i = 0; i < optionStart.Num(); i++ ) {
		if ( !tokens[ optionStart[i] ].Icmp( va( "-%s", name ) ) ) {
			int t = optionStart[i] + 1 + index;
			if ( t < tokens.Num() ) {
				return tokens[t].c_str();
			}
		}
	}
	return def;
}

bool jaImage::LoadTGA( const char *relativePath, bool quiet ) {
	byte *buffer;
	int len = fileSystem->ReadFile( relativePath, (void **)&buffer );
	if ( len < 18 ) {
		if ( len >= 0 ) {
			fileSystem->FreeFile( buffer );
		}
		if ( !quiet ) {
			JA_Warning( "ja: couldn't load %s", relativePath );
		}
		return false;
	}
	const byte *p = buffer;
	int idLength = p[0];
	int colorMapType = p[1];
	int imageType = p[2];
	int w = p[12] | ( p[13] << 8 );
	int h = p[14] | ( p[15] << 8 );
	int bits = p[16];
	int desc = p[17];
	if ( colorMapType != 0 || ( imageType != 2 && imageType != 3 && imageType != 10 && imageType != 11 ) ||
		( bits != 8 && bits != 24 && bits != 32 ) || w <= 0 || h <= 0 ) {
		fileSystem->FreeFile( buffer );
		JA_Warning( "ja: %s: unsupported TGA (type %d, %d bits)", relativePath, imageType, bits );
		return false;
	}
	int bpp = bits / 8;
	Alloc( w, h, bpp == 1 ? 1 : bpp );
	const byte *src = p + 18 + idLength;
	const byte *end = buffer + len;
	idList<byte> raw;
	raw.SetNum( w * h * bpp );
	if ( imageType == 2 || imageType == 3 ) {
		if ( src + raw.Num() > end ) {
			fileSystem->FreeFile( buffer );
			JA_Warning( "ja: %s: truncated", relativePath );
			return false;
		}
		memcpy( raw.Ptr(), src, raw.Num() );
	} else {
		int o = 0;
		while ( o < raw.Num() && src < end ) {
			int c = *src++;
			int n = ( c & 127 ) + 1;
			if ( c & 128 ) {
				for ( int i = 0; i < n && o < raw.Num(); i++ ) {
					memcpy( &raw[o], src, bpp );
					o += bpp;
				}
				src += bpp;
			} else {
				int bytes = Min( n * bpp, raw.Num() - o );
				memcpy( &raw[o], src, bytes );
				o += bytes;
				src += n * bpp;
			}
		}
	}
	bool topDown = ( desc & 0x20 ) != 0;
	bool rightToLeft = ( desc & 0x10 ) != 0;
	for ( int y = 0; y < h; y++ ) {
		int sy = topDown ? y : h - 1 - y;
		for ( int x = 0; x < w; x++ ) {
			int sx = rightToLeft ? w - 1 - x : x;
			const byte *s = &raw[ ( sy * w + sx ) * bpp ];
			byte *d = Pixel( x, y );
			if ( bpp == 1 ) {
				d[0] = s[0];
			} else {
				d[0] = s[2];
				d[1] = s[1];
				d[2] = s[0];
				if ( bpp == 4 ) {
					d[3] = s[3];
				}
			}
		}
	}
	fileSystem->FreeFile( buffer );
	return true;
}

bool jaImage::WriteTGA( const char *relativePath, bool topDown ) const {
	idFile *f = fileSystem->OpenFileWrite( relativePath );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", relativePath );
		return false;
	}
	byte header[18];
	memset( header, 0, sizeof( header ) );
	header[2] = channels == 1 ? 3 : 2;
	header[12] = width & 255;
	header[13] = width >> 8;
	header[14] = height & 255;
	header[15] = height >> 8;
	header[16] = channels * 8;
	header[17] = ( channels == 4 ? 8 : 0 ) | ( topDown ? 0x20 : 0 );
	f->Write( header, sizeof( header ) );
	idList<byte> row;
	row.SetNum( width * channels );
	for ( int y = 0; y < height; y++ ) {
		const byte *s = Pixel( 0, topDown ? y : height - 1 - y );
		for ( int x = 0; x < width; x++ ) {
			byte *d = &row[ x * channels ];
			const byte *p = s + x * channels;
			if ( channels == 1 ) {
				d[0] = p[0];
			} else {
				d[0] = p[2];
				d[1] = p[1];
				d[2] = p[0];
				if ( channels == 4 ) {
					d[3] = p[3];
				}
			}
		}
		f->Write( row.Ptr(), row.Num() );
	}
	fileSystem->CloseFile( f );
	return true;
}

void JA_RegisterCommands() {
	cmdSystem->AddCommand( "jaCompileWorld", JA_CompileWorld_f, CMD_FL_TOOL,
		"ja: compiles an ETQW .world map (like editWorld -compile): jaCompileWorld [options] maps/name.world" );
	cmdSystem->AddCommand( "jaMakeMegaTexture", JA_MakeMegaTexture_f, CMD_FL_TOOL,
		"ja: compiles megatextures/name.tga (or its _X_Y tiles) into a .mega (like makeMegaTexture)" );
	cmdSystem->AddCommand( "jaMegaGen", JA_MegaGen_f, CMD_FL_TOOL,
		"ja: renders the megatexture tiles of maps/name.sft (like megaGen)" );
	cmdSystem->AddCommand( "jaRenderLight", JA_RenderLight_f, CMD_FL_TOOL,
		"ja: bakes the terrain lighting of renderlight/name.rlt into the megatexture source (like renderLight)" );
	cmdSystem->AddCommand( "jaAAS", JA_AAS_f, CMD_FL_TOOL,
		"ja: compiles the AAS of an ETQW .world map (like editWorld -compile -aasPlayer): jaAAS [-vehicle] [-exportOnly] maps/name.world" );
	cmdSystem->AddCommand( "jaAASExpand", JA_AASExpand_f, CMD_FL_TOOL,
		"ja: expands AAS cell geometry into a configuration space surface (like compilerAAS2 file.cellgeom): jaAASExpand path/expand_X.cellgeom [...]" );
	cmdSystem->AddCommand( "jaAASFinish", JA_AASFinish_f, CMD_FL_TOOL,
		"ja: stitches the expanded cell surfaces into aas_cspace.bspsurf (like compilerAAS2 -finish): jaAASFinish generated/aas2/maps/NAME/aas_TYPE" );
	cmdSystem->AddCommand( "jaAASAreas", JA_AASAreas_f, CMD_FL_TOOL,
		"ja: builds the AAS areas from aas_cspace.bspsurf (like compilerAAS2 -aas): jaAASAreas generated/aas2/maps/NAME/aas_TYPE" );
	cmdSystem->AddCommand( "jaGenImage", JA_GenImage_f, CMD_FL_TOOL,
		"ja: test: generates a megaGen procedural image: jaGenImage <sdImage_Generator_*_Properties> <out.tga|out.raw> [key value ...]" );
	cmdSystem->AddCommand( "jaTraceTest", JA_TraceTest_f, CMD_FL_TOOL,
		"ja: test: megaGen's terrain ray trace of road vertices: jaTraceTest <mesh.lwo> <in.txt> <out.bin>" );
	cmdSystem->AddCommand( "jaTangentTest", JA_TangentTest_f, CMD_FL_TOOL,
		"ja: test: R_DeriveTangents of road vertices: jaTangentTest <verts.bin> <indexes.bin> <out.bin>" );
}
