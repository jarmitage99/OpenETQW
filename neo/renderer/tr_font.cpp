/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/FileSystem.h"
#include "framework/DeclManager.h"

#include "renderer/tr_local.h"
#include "renderer/Image.h"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "libs/imgui/imstb_truetype.h"
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

static const int FONT_PIXEL_SIZE = 48;
static const int FONT_PAGE_SIZE = 512;
static const int FONT_FIRST_CHAR = 32;
static const int FONT_LAST_CHAR = 126;
static const int MAX_REGISTERED_FONTS = 8;
static const char *DEFAULT_FONT = "dinpro";

typedef struct {
	idStr			imageName;
	fontInfo_t		info;
	byte *			page;
} registeredFont_t;

static registeredFont_t	registeredFonts[MAX_REGISTERED_FONTS];
static int				numRegisteredFonts;

static void R_FontPageImage( idImage *image ) {
	for ( int i = 0; i < numRegisteredFonts; i++ ) {
		if ( registeredFonts[i].imageName.Icmp( image->imgName ) == 0 ) {
			image->GenerateImage( registeredFonts[i].page, FONT_PAGE_SIZE, FONT_PAGE_SIZE, TF_DEFAULT, false, TR_CLAMP, TD_HIGH_QUALITY );
			return;
		}
	}
}

static byte *R_ReadFontFile( const char *name ) {
	idLexer src( va( "localization/english/fonts/%s.font", name ), LEXFL_NOSTRINGCONCAT | LEXFL_NOFATALERRORS | LEXFL_ALLOWPATHNAMES );
	idToken token;
	if ( !src.IsLoaded() || !src.ExpectTokenString( "file" ) || !src.ReadToken( &token ) ) {
		return NULL;
	}
	void *data = NULL;
	fileSystem->ReadFile( token, &data );
	return static_cast<byte *>( data );
}

static bool R_BuildFont( const byte *data, registeredFont_t &font ) {
	stbtt_fontinfo face;
	if ( !stbtt_InitFont( &face, data, stbtt_GetFontOffsetForIndex( data, 0 ) ) ) {
		return false;
	}
	const float scale = stbtt_ScaleForMappingEmToPixels( &face, FONT_PIXEL_SIZE );
	byte *coverage = static_cast<byte *>( Mem_ClearedAlloc( FONT_PAGE_SIZE * FONT_PAGE_SIZE ) );

	memset( &font.info, 0, sizeof( font.info ) );
	font.info.glyphScale = 1.0f;

	int x = 1;
	int y = 1;
	int rowHeight = 0;
	for ( int c = FONT_FIRST_CHAR; c <= FONT_LAST_CHAR; c++ ) {
		int advance, bearing, x0, y0, x1, y1;
		stbtt_GetCodepointHMetrics( &face, c, &advance, &bearing );
		stbtt_GetCodepointBitmapBox( &face, c, scale, scale, &x0, &y0, &x1, &y1 );

		const int width = Max( x1, 1 ) + 2;
		const int height = y1 - y0 + 2;
		if ( x + width + 1 > FONT_PAGE_SIZE ) {
			x = 1;
			y += rowHeight + 1;
			rowHeight = 0;
		}
		if ( y + height > FONT_PAGE_SIZE ) {
			Mem_Free( coverage );
			return false;
		}
		if ( x1 > x0 && y1 > y0 ) {
			byte *dest = coverage + ( y + 1 ) * FONT_PAGE_SIZE + x + 1 + x0;
			stbtt_MakeCodepointBitmap( &face, dest, x1 - x0, y1 - y0, FONT_PAGE_SIZE, scale, scale, c );
		}

		glyphInfo_t &glyph = font.info.glyphs[c];
		glyph.height = height;
		glyph.top = 1 - y0;
		glyph.bottom = -y1 - 1;
		glyph.pitch = width;
		glyph.xSkip = idMath::FtoiFast( advance * scale + 0.5f );
		glyph.imageWidth = width;
		glyph.imageHeight = height;
		glyph.s = x / static_cast<float>( FONT_PAGE_SIZE );
		glyph.t = y / static_cast<float>( FONT_PAGE_SIZE );
		glyph.s2 = ( x + width ) / static_cast<float>( FONT_PAGE_SIZE );
		glyph.t2 = ( y + height ) / static_cast<float>( FONT_PAGE_SIZE );

		x += width + 1;
		rowHeight = Max( rowHeight, height );
	}

	font.page = static_cast<byte *>( Mem_Alloc( FONT_PAGE_SIZE * FONT_PAGE_SIZE * 4 ) );
	memset( font.page, 255, FONT_PAGE_SIZE * FONT_PAGE_SIZE * 4 );
	for ( int i = 0; i < FONT_PAGE_SIZE * FONT_PAGE_SIZE; i++ ) {
		font.page[i * 4 + 3] = coverage[i];
	}
	Mem_Free( coverage );
	return true;
}

bool idRenderSystemLocal::RegisterFont( const char *fontName, fontInfoEx_t &font ) {
	idStr name = fontName;
	if ( name.Icmp( "fonts" ) == 0 ) {
		name = DEFAULT_FONT;
	} else {
		name.StripPath();
	}
	const idStr imageName = va( "_font_%s", name.c_str() );

	int index = 0;
	while ( index < numRegisteredFonts && registeredFonts[index].imageName.Icmp( imageName ) != 0 ) {
		index++;
	}
	if ( index == numRegisteredFonts ) {
		if ( index == MAX_REGISTERED_FONTS ) {
			common->Warning( "RegisterFont: too many fonts, '%s' not loaded", fontName );
			return false;
		}
		registeredFont_t &newFont = registeredFonts[index];
		byte *data = R_ReadFontFile( name );
		const bool built = data != NULL && R_BuildFont( data, newFont );
		if ( data != NULL ) {
			fileSystem->FreeFile( data );
		}
		if ( !built ) {
			common->Warning( "RegisterFont: couldn't load font '%s'", fontName );
			return false;
		}
		newFont.imageName = imageName;
		idStr::Copynz( newFont.info.name, fontName, sizeof( newFont.info.name ) );
		numRegisteredFonts++;
	}

	globalImages->ImageFromFunction( imageName, R_FontPageImage );
	const idMaterial *material = declManager->FindMaterial( imageName );
	material->SetSort( SS_GUI );

	int maxWidth = 0;
	int maxHeight = 0;
	fontInfo_t &info = registeredFonts[index].info;
	for ( int i = 0; i < GLYPHS_PER_FONT; i++ ) {
		info.glyphs[i].glyph = material;
		maxWidth = Max( maxWidth, info.glyphs[i].xSkip );
		maxHeight = Max( maxHeight, info.glyphs[i].height );
	}

	memset( &font, 0, sizeof( font ) );
	font.fontInfoSmall = info;
	font.fontInfoMedium = info;
	font.fontInfoLarge = info;
	font.maxWidthSmall = font.maxWidthMedium = font.maxWidthLarge = maxWidth;
	font.maxHeightSmall = font.maxHeightMedium = font.maxHeightLarge = maxHeight;
	return true;
}

void R_ShutdownFonts( void ) {
	for ( int i = 0; i < numRegisteredFonts; i++ ) {
		Mem_Free( registeredFonts[i].page );
		registeredFonts[i].imageName.Clear();
	}
	numRegisteredFonts = 0;
}
