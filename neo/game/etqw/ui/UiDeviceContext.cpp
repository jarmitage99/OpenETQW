#include "etqw/ui/UiPrecompiled.h"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "libs/imgui/imstb_truetype.h"
#pragma GCC diagnostic pop

static const float MIN_VISIBLE_ALPHA = 1.1920929e-7f;
static const int GLYPH_CACHE_SIZE = 512;
static const int MAX_FONT_FACES = 16;
static const int MAX_TEXT_GLYPHS = 4096;

static const byte textColorTable[ 32 ][ 3 ] = {
	{ 0, 0, 0 }, { 255, 0, 0 }, { 0, 255, 0 }, { 255, 255, 0 },
	{ 0, 0, 255 }, { 0, 255, 255 }, { 255, 0, 255 }, { 255, 255, 255 },
	{ 127, 127, 127 }, { 33, 33, 33 }, { 191, 191, 191 }, { 4, 4, 4 },
	{ 0, 127, 0 }, { 127, 127, 0 }, { 0, 0, 127 }, { 127, 0, 0 },
	{ 127, 63, 0 }, { 255, 153, 25 }, { 0, 127, 127 }, { 127, 0, 127 },
	{ 255, 127, 0 }, { 127, 0, 255 }, { 51, 153, 204 }, { 204, 255, 204 },
	{ 0, 102, 51 }, { 255, 0, 51 }, { 178, 25, 25 }, { 153, 51, 0 },
	{ 204, 153, 51 }, { 153, 153, 51 }, { 255, 255, 191 }, { 255, 255, 127 }
};

struct uiFontFace_t {
	idStr				name;
	byte*				data;
	int					dataLength;
	stbtt_fontinfo		info;
	float				scale;
	int					ascent;
	int					descent;
	int					lineGap;
	int					unitsPerEm;
};

struct uiGlyph_t {
	int					face;
	int					pixelSize;
	int					glyphIndex;
	int					left;
	int					top;
	int					advance;
	int					width;
	int					rows;
	float				s0;
	float				t0;
	float				s1;
	float				t1;
	bool				uploaded;
};

struct uiGlyphRow_t {
	int					x;
	int					y;
	int					height;
	int					minX;
	int					maxX;
};

class sdUIFontManager {
public:
						sdUIFontManager( void );
						~sdUIFontManager( void );

	int					FindFont( const char* name );
	void				Clear( void );
	void				BeginFrame( void );

	void				SetScale( float scale, float aspect );
	float				GetScale( void ) const { return scale; }
	void				SetFont( int handle );
	int					GetFont( void ) const { return currentFont; }
	void				SetSize( int pointSize );
	int					GetPixelSize( void ) const { return pixelSize; }

	int					GetFontHeight( int font, int pointSize );
	void				GetTextDimensions( const wchar_t* text, const sdBounds2D& rect, unsigned int flags, int font, int pointSize, int& width, int& height, float* scaleOut, int** charAdvances, idList< int >* lineBreaks );
	void				DrawText( const wchar_t* text, const sdBounds2D& rect, unsigned int flags, const idVec4& color );

	const idMaterial*	GetMaterial( void );

private:
	struct layout_t {
		const uiGlyph_t*	glyph[ MAX_TEXT_GLYPHS ];
		int					pos[ MAX_TEXT_GLYPHS ];
		int					lineStart[ MAX_TEXT_GLYPHS ];
		int					lineWidth[ MAX_TEXT_GLYPHS ];
		int					numLines;
		int					width;
		int					height;
		int					len;
	};

	bool				LoadFace( const char* name, uiFontFace_t& face );
	const uiGlyph_t*	GetGlyph( wchar_t c );
	bool				CacheGlyph( uiGlyph_t& glyph, const byte* bitmap );
	bool				IsEscape( const wchar_t* text, int i, int len, unsigned int flags ) const;
	bool				Layout( const wchar_t* text, int len, const sdBounds2D& rect, unsigned int flags, layout_t& layout, idList< int >* lineBreaks );
	int					Ascender( void ) const;
	int					Descender( void ) const;
	int					LineHeight( void ) const;
	void				EmitGlyph( float x, float y, float w, float h, const uiGlyph_t& glyph, bool snap, bool clip, const idVec4& color );
	void				UploadCache( void );

	uiFontFace_t		faces[ MAX_FONT_FACES ];
	int					numFaces;

	float				scale;
	float				aspect;
	int					currentFont;
	int					pixelSize;

	idList< uiGlyph_t >	glyphs;
	idHashIndex			glyphHash;
	byte*				cacheImage;
	bool				cacheDirty;
	bool				cacheOverflow;
	uiGlyphRow_t		rows[ 2 ];
	const idMaterial*	cacheMaterial;

	layout_t			layout;
};

static sdUIFontManager fontManager;

class sdDeviceContextLocal : public sdDeviceContext {
public:
							sdDeviceContextLocal( void );

	virtual void			Reset();
	virtual void			BeginEmitToCurrentView( const float modelMatrix[16], const int allowInViewID, const bool weaponDepthHack );
	virtual void			BeginEmitFullScreen();
	virtual void			End();
	virtual void			SetColor( const idVec4& color );
	virtual void			SetColor( const float r, const float g, const float b, const float a );
	virtual idVec4			SetColorMultiplier( const idVec4& c );
	virtual void			SetRegister( const int index, const float value );
	virtual void			SetRegisters( const float* values );
	virtual void			EnableClipping( bool enable );
	virtual void 			PushClipRect( const sdBounds2D& bounds );
	virtual void 			PopClipRect();
	virtual void			DrawRect( float x, float y, float w, float h, float s1, float t1, float s2, float t2, const idMaterial* material, float angle = 0.0f );
	virtual void			DrawClippedRect( float x, float y, float w, float h, float s1, float t1, float s2, float t2, const idMaterial* material, float angle = 0.0f );
	virtual void			DrawMaskedClippedRect( float x, float y, float w, float h, float s01, float t01, float s02, float t02, float s11, float t11, float s12, float t12, const idMaterial* material, float angle = 0.0f );
	virtual void			DrawCinematic( float x, float y, float w, float h, float s1, float t1, float s2, float t2, const idMaterial* material, idSoundEmitter* referenceSound, float angle = 0.0f );
	virtual void			DrawClippedWinding( const sdWinding2D& winding, const idMaterial* material );
	virtual void			DrawClippedWindingMasked( const sdWinding2D& winding, const idMaterial* material, float minx, float miny, float width, float height );
	virtual void			DrawMaskedMaterial( float x, float y, float w, float h, float u0, float v0, float u1, float v1, const idMaterial* material, const idVec4 &color, float scaleX = 1.0f, float scaleY = 1.0f, float offsetX = 0.0f, float offsetY = 0.0f, float angle = 0.0f );
	virtual void			DrawMaterial( float x, float y, float w, float h, const idMaterial* material, const idVec4 &color, float scaleX = 1.0f, float scaleY = 1.0f, float offsetX = 0.0f, float offsetY = 0.0f, float angle = 0.0f );
	virtual void			DrawMaterial( const idVec4& rect, const idMaterial *material, const idVec4 &color, const idVec2& scale = idVec2( 1.0f, 1.0f ), const idVec2& offset = vec2_origin, float angle = 0.0f );
	virtual void			DrawMaterial( const sdBounds2D& rect, const idMaterial *material, const idVec4 &color, const idVec2& scale = idVec2( 1.0f, 1.0f ), const idVec2& offset = vec2_origin, float angle = 0.0f );
	virtual void			DrawMaterial( float x, float y, float w, float h, const idMaterial* material, const idVec4 &color, const idVec2& st0, const idVec2& st1 );
	virtual void			DrawRotatedMaterial( float angle, idVec2 topLeft, idVec2 extents, const idMaterial* material, const idVec4& color );
	virtual void			DrawWindingMaterial( const sdWinding2D& winding, const idMaterial* material, const idVec4& color );
	virtual void			DrawRect( float x, float y, float w, float h, const idVec4 &color );
	virtual void			DrawClippedRect( float x, float y, float w, float h, const idVec4 &color );
	virtual void			DrawBox( float x, float y, float w, float h, float size, const idVec4 &color );
	virtual void			DrawClippedBox( float x, float y, float w, float h, float size, const idVec4 &color );
	virtual void			DrawCircleMaterial( const float x, const float y, const idVec2& radius, const int numSides, const idVec4& tcInfo, const idMaterial* material, const idVec4& color, float rotation );
	virtual void			DrawCircleMaterialMasked( const float x, const float y, const idVec2& radius, const int numSides, const idVec4& tcInfo, const idMaterial* material, const idVec4& color, float rotation, float s11, float t11, float s12, float t12 );
	virtual void			DrawCircle( const float x, const float y, const idVec2& radius, const float width, const int numSides, const idVec4& color );
	virtual void			DrawLineMaterial( const idVec2& start, const idVec2& end, const float width, const idMaterial* material, const idVec4& color );
	virtual void			DrawLine( const idVec2& start, const idVec2& end, const float width, const idVec4 &color );
	virtual void			DrawFilledArc( const float x, const float y, const float radius, int numSides, float percent, const idVec4 &color, float startAngle = 0.0f, const idMaterial *material = NULL );
	virtual void			DrawFilledArcMasked( const float x, const float y, const float radius, int numSides, float percent, const idVec4 &color, float s11, float t11, float s12, float t12, float startAngle = 0.0f, const idMaterial *material = NULL );
	virtual void			DrawArc( const float x, const float y, const float radius, const float width, const int numSides, const float percent, const idVec4 &color, const float startAngle = 0.0f );
	virtual void			DrawTimer( const float x, const float y, const float w, const float h, float percent, const idVec4 &color, const idMaterial* material, bool invert, const idVec2& st0 = vec2_zero, const idVec2& st1 = vec2_one );
	virtual qhandle_t		FindFont( const char* fontName );
	virtual void			FreeFont( const qhandle_t font );
	virtual const int		GetFontHeight( const qhandle_t font, const int pointSize );
	virtual void			SetFont( const qhandle_t font );
	virtual void			SetFontSize( const int pointSize );
	virtual void			DrawText( const wchar_t* text, const sdBounds2D& rect, unsigned int flags );
	virtual void			GetTextDimensions( const wchar_t* text, const sdBounds2D& rect, unsigned int flags, const qhandle_t font, const int pointSize, int& width, int& height, float* scale = NULL, int** charAdvances = NULL, idList< int >* lineBreaks = NULL );
	virtual void			OverrideAspectRationCorrection( bool setOverride );
	virtual float			GetAspectRatioCorrection() const;

	bool					ClipWinding( sdWinding2D& winding ) const;
	float					ToScreenX( void ) const { return emitFullScreen ? correction : 1.0f; }
	const idVec4&			GetCurrentColor( void ) const { return currentColor; }

private:
	void					GenerateCircle( sdWinding2D& winding, float x, float y, const idVec2& radius, int numSides, const idVec4& tcInfo ) const;
	void					DrawWindingMaterialMasked( const sdWinding2D& winding, const idMaterial* material, const idVec4& color, float minx, float miny, float width, float height );
	void					EmitWinding( const sdWinding2D& winding, const idMaterial* material, bool clipped, bool masked, float maskX, float maskY, float maskW, float maskH );
	void					EmitRect( float x, float y, float w, float h, float s1, float t1, float s2, float t2, float ms1, float mt1, float ms2, float mt2, const idMaterial* material, float angle, bool clipped, bool masked );

	const idMaterial*		defaultMaterial;
	idVec4					currentColor;
	idVec4					colorMultiplier;
	float					registers[ 12 ];
	bool					clippingEnabled;
	idList< sdBounds2D >	clipRects;
	int						currentFont;
	int						currentFontSize;
	bool					overrideAspectRatio;
	bool					emitFullScreen;
	float					correction;
};

static sdDeviceContextLocal deviceContextLocal;
sdDeviceContext* deviceContext = &deviceContextLocal;

static float AspectRatioCorrection( void ) {
	const float width = static_cast< float >( renderSystem->GetScreenWidth() );
	const float height = static_cast< float >( renderSystem->GetScreenHeight() );
	if ( width <= 0.0f || height <= 0.0f ) {
		return 1.0f;
	}
	return 1.3333334f / ( width / height );
}

sdUIFontManager::sdUIFontManager( void ) {
	numFaces = 0;
	scale = 1.0f;
	aspect = 1.0f;
	currentFont = -1;
	pixelSize = 0;
	cacheImage = NULL;
	cacheDirty = false;
	cacheOverflow = false;
	cacheMaterial = NULL;
	memset( rows, 0, sizeof( rows ) );
}

sdUIFontManager::~sdUIFontManager( void ) {
	for ( int i = 0; i < numFaces; i++ ) {
		Mem_Free( faces[ i ].data );
	}
	Mem_Free( cacheImage );
}

void sdUIFontManager::Clear( void ) {
	glyphs.Clear();
	glyphHash.Clear();
	if ( cacheImage == NULL ) {
		cacheImage = static_cast< byte* >( Mem_Alloc( GLYPH_CACHE_SIZE * GLYPH_CACHE_SIZE * 4 ) );
	}
	for ( int i = 0; i < GLYPH_CACHE_SIZE * GLYPH_CACHE_SIZE; i++ ) {
		cacheImage[ i * 4 + 0 ] = 255;
		cacheImage[ i * 4 + 1 ] = 255;
		cacheImage[ i * 4 + 2 ] = 255;
		cacheImage[ i * 4 + 3 ] = 0;
	}
	rows[ 0 ].x = 257;
	rows[ 0 ].y = 1;
	rows[ 0 ].height = 0;
	rows[ 0 ].minX = 257;
	rows[ 0 ].maxX = 511;
	rows[ 1 ].x = 1;
	rows[ 1 ].y = 1;
	rows[ 1 ].height = 0;
	rows[ 1 ].minX = 1;
	rows[ 1 ].maxX = 255;
	cacheDirty = true;
	cacheOverflow = false;
}

void sdUIFontManager::BeginFrame( void ) {
	if ( cacheOverflow || cacheImage == NULL ) {
		Clear();
	}
}

const idMaterial* sdUIFontManager::GetMaterial( void ) {
	if ( cacheMaterial == NULL ) {
		cacheMaterial = declManager->FindMaterial( "_etqwGlyphCache" );
	}
	return cacheMaterial;
}

bool sdUIFontManager::LoadFace( const char* name, uiFontFace_t& face ) {
	idStr fileName = va( "localization/english/fonts/%s.font", name );
	idLexer src( fileName, LEXFL_NOSTRINGCONCAT | LEXFL_NOFATALERRORS | LEXFL_ALLOWPATHNAMES );
	if ( !src.IsLoaded() ) {
		return false;
	}
	idStr fontFile;
	int faceIndex = 0;
	face.scale = 1.0f;
	idToken token;
	while ( src.ReadToken( &token ) ) {
		if ( token.Icmp( "file" ) == 0 ) {
			if ( !src.ReadToken( &token ) ) {
				return false;
			}
			fontFile = token;
		} else if ( token.Icmp( "faceIndex" ) == 0 ) {
			faceIndex = src.ParseInt();
		} else if ( token.Icmp( "scale" ) == 0 ) {
			face.scale = src.ParseFloat();
		} else {
			src.Warning( "unknown font key '%s'", token.c_str() );
			return false;
		}
	}
	void* buffer = NULL;
	int length = fileSystem->ReadFile( fontFile, &buffer );
	if ( buffer == NULL || length <= 0 ) {
		return false;
	}
	face.data = static_cast< byte* >( Mem_Alloc( length ) );
	memcpy( face.data, buffer, length );
	face.dataLength = length;
	fileSystem->FreeFile( buffer );
	int offset = stbtt_GetFontOffsetForIndex( face.data, faceIndex );
	if ( offset < 0 || !stbtt_InitFont( &face.info, face.data, offset ) ) {
		Mem_Free( face.data );
		face.data = NULL;
		return false;
	}
	stbtt_GetFontVMetrics( &face.info, &face.ascent, &face.descent, &face.lineGap );
	face.unitsPerEm = ttUSHORT( face.info.data + face.info.head + 18 );
	face.name = name;
	return true;
}

int sdUIFontManager::FindFont( const char* name ) {
	for ( int i = 0; i < numFaces; i++ ) {
		if ( faces[ i ].name.Icmp( name ) == 0 ) {
			return i;
		}
	}
	if ( numFaces >= MAX_FONT_FACES ) {
		return -1;
	}
	if ( !LoadFace( name, faces[ numFaces ] ) ) {
		return -1;
	}
	return numFaces++;
}

void sdUIFontManager::SetScale( float s, float a ) {
	scale = s > 0.001f ? s : 0.001f;
	aspect = a;
}

void sdUIFontManager::SetFont( int handle ) {
	if ( handle < 0 || handle >= numFaces ) {
		return;
	}
	currentFont = handle;
}

void sdUIFontManager::SetSize( int pointSize ) {
	float fontScale = currentFont >= 0 ? faces[ currentFont ].scale : 1.0f;
	pixelSize = idMath::ClampInt( 0, 65535, static_cast< int >( scale * pointSize * fontScale ) );
}

int sdUIFontManager::Ascender( void ) const {
	const uiFontFace_t& face = faces[ currentFont ];
	return static_cast< int >( idMath::Ceil( face.ascent * pixelSize / static_cast< float >( face.unitsPerEm ) ) ) << 6;
}

int sdUIFontManager::Descender( void ) const {
	const uiFontFace_t& face = faces[ currentFont ];
	return static_cast< int >( idMath::Floor( face.descent * pixelSize / static_cast< float >( face.unitsPerEm ) ) ) << 6;
}

int sdUIFontManager::LineHeight( void ) const {
	const uiFontFace_t& face = faces[ currentFont ];
	float height = ( face.ascent - face.descent + face.lineGap ) * pixelSize / static_cast< float >( face.unitsPerEm );
	return static_cast< int >( idMath::Floor( height + 0.5f ) ) << 6;
}

bool sdUIFontManager::CacheGlyph( uiGlyph_t& glyph, const byte* bitmap ) {
	uiGlyphRow_t& row = glyph.rows <= 46 && glyph.width <= 46 ? rows[ 0 ] : rows[ 1 ];
	int w = glyph.width + 2;
	int h = glyph.rows + 2;
	if ( row.x + w > row.maxX + 1 ) {
		row.x = row.minX;
		row.y += row.height;
		row.height = 0;
	}
	if ( row.y + h > GLYPH_CACHE_SIZE - 1 || w > row.maxX - row.minX + 1 ) {
		if ( !cacheOverflow ) {
			common->Printf( "Glyph cache overflowed\n" );
		}
		cacheOverflow = true;
		return false;
	}
	for ( int y = 0; y < glyph.rows; y++ ) {
		for ( int x = 0; x < glyph.width; x++ ) {
			int dst = ( ( row.y + 1 + y ) * GLYPH_CACHE_SIZE + row.x + 1 + x ) * 4;
			cacheImage[ dst + 3 ] = bitmap[ y * glyph.width + x ];
		}
	}
	glyph.s0 = ( row.x + 1 ) / static_cast< float >( GLYPH_CACHE_SIZE );
	glyph.s1 = ( row.x + 1 + glyph.width ) / static_cast< float >( GLYPH_CACHE_SIZE );
	glyph.t0 = ( row.y + 1 ) / static_cast< float >( GLYPH_CACHE_SIZE );
	glyph.t1 = ( row.y + 1 + glyph.rows ) / static_cast< float >( GLYPH_CACHE_SIZE );
	row.x += w;
	if ( h > row.height ) {
		row.height = h;
	}
	cacheDirty = true;
	return true;
}

const uiGlyph_t* sdUIFontManager::GetGlyph( wchar_t c ) {
	if ( currentFont < 0 ) {
		return NULL;
	}
	uiFontFace_t& face = faces[ currentFont ];
	int glyphIndex = stbtt_FindGlyphIndex( &face.info, c );
	if ( glyphIndex == 0 ) {
		return NULL;
	}
	int key = glyphHash.GenerateKey( glyphIndex * 131 + pixelSize, currentFont );
	for ( int i = glyphHash.First( key ); i != -1; i = glyphHash.Next( i ) ) {
		const uiGlyph_t& g = glyphs[ i ];
		if ( g.face == currentFont && g.pixelSize == pixelSize && g.glyphIndex == glyphIndex ) {
			return &g;
		}
	}
	if ( cacheImage == NULL ) {
		Clear();
	}
	uiGlyph_t glyph;
	memset( &glyph, 0, sizeof( glyph ) );
	glyph.face = currentFont;
	glyph.pixelSize = pixelSize;
	glyph.glyphIndex = glyphIndex;
	float s = stbtt_ScaleForMappingEmToPixels( &face.info, static_cast< float >( pixelSize ) );
	int advanceWidth = 0;
	int leftSideBearing = 0;
	stbtt_GetGlyphHMetrics( &face.info, glyphIndex, &advanceWidth, &leftSideBearing );
	glyph.advance = static_cast< int >( idMath::Floor( advanceWidth * s + 0.5f ) ) << 6;
	int x0 = 0;
	int y0 = 0;
	int x1 = 0;
	int y1 = 0;
	stbtt_GetGlyphBitmapBox( &face.info, glyphIndex, s, s, &x0, &y0, &x1, &y1 );
	glyph.left = x0 << 6;
	glyph.top = ( -y0 ) << 6;
	glyph.width = x1 - x0;
	glyph.rows = y1 - y0;
	if ( glyph.width > 0 && glyph.rows > 0 ) {
		byte* bitmap = static_cast< byte* >( Mem_Alloc( glyph.width * glyph.rows ) );
		stbtt_MakeGlyphBitmap( &face.info, bitmap, glyph.width, glyph.rows, glyph.width, s, s, glyphIndex );
		glyph.uploaded = CacheGlyph( glyph, bitmap );
		Mem_Free( bitmap );
	}
	int index = glyphs.Append( glyph );
	glyphHash.Add( key, index );
	return &glyphs[ index ];
}

void sdUIFontManager::UploadCache( void ) {
	if ( !cacheDirty || cacheImage == NULL ) {
		return;
	}
	GetMaterial();
	renderSystem->UpdateImage( "_etqwGlyphCacheImage", cacheImage, GLYPH_CACHE_SIZE, GLYPH_CACHE_SIZE );
	cacheDirty = false;
}

int sdUIFontManager::GetFontHeight( int font, int pointSize ) {
	if ( font < 0 ) {
		return -1;
	}
	int savedFont = currentFont;
	int savedSize = pixelSize;
	SetFont( font );
	SetSize( pointSize );
	int h = LineHeight() >> 6;
	currentFont = savedFont;
	pixelSize = savedSize;
	return static_cast< int >( idMath::Ceil( h / scale ) );
}

bool sdUIFontManager::IsEscape( const wchar_t* text, int i, int len, unsigned int flags ) const {
	if ( flags & DTF_INCLUDECOLORESCAPES ) {
		return false;
	}
	return text[ i ] == L'^' && i + 1 < len && text[ i + 1 ] != L'\0' && text[ i + 1 ] != L' ';
}

bool sdUIFontManager::Layout( const wchar_t* text, int len, const sdBounds2D& rect, unsigned int flags, layout_t& out, idList< int >* lineBreaks ) {
	out.numLines = 1;
	out.lineStart[ 0 ] = 0;
	out.lineWidth[ 0 ] = 0;
	out.width = 0;
	out.len = len;
	const int H = LineHeight();
	for ( int i = 0; i < len; i++ ) {
		out.glyph[ i ] = NULL;
		out.pos[ i ] = 0;
	}

	if ( flags & DTF_SINGLELINE ) {
		int penX = 0;
		int prev = -1;
		for ( int i = 0; i < len; i++ ) {
			const uiGlyph_t* g = GetGlyph( text[ i ] );
			out.glyph[ i ] = g;
			if ( g == NULL ) {
				continue;
			}
			if ( IsEscape( text, i, len, flags ) ) {
				i++;
				continue;
			}
			out.pos[ i ] = static_cast< int >( g->advance * aspect );
			if ( prev >= 0 ) {
				penX += out.pos[ prev ];
			}
			prev = i;
		}
		if ( prev >= 0 ) {
			penX += out.pos[ prev ];
		}
		out.lineWidth[ 0 ] = penX;
		out.width = penX;
		out.height = H;
		return true;
	}

	if ( !( flags & DTF_WORDWRAP ) ) {
		int penX = 0;
		int prev = -1;
		int penY = 0;
		for ( int i = 0; i < len; i++ ) {
			if ( text[ i ] == L'\n' ) {
				int lineW = penX + ( prev >= 0 ? out.pos[ prev ] : 0 );
				out.lineWidth[ out.numLines - 1 ] = lineW;
				if ( lineW > out.width ) {
					out.width = lineW;
				}
				if ( i + 1 < len ) {
					penY += H;
					out.lineStart[ out.numLines ] = i + 1;
					out.lineWidth[ out.numLines ] = 0;
					out.numLines++;
				}
				penX = 0;
				prev = -1;
				continue;
			}
			const uiGlyph_t* g = GetGlyph( text[ i ] );
			out.glyph[ i ] = g;
			if ( g == NULL ) {
				continue;
			}
			if ( IsEscape( text, i, len, flags ) ) {
				i++;
				continue;
			}
			out.pos[ i ] = static_cast< int >( g->advance * aspect );
			if ( prev >= 0 ) {
				penX += out.pos[ prev ];
			}
			prev = i;
		}
		int lineW = penX + ( prev >= 0 ? out.pos[ prev ] : 0 );
		out.lineWidth[ out.numLines - 1 ] = lineW;
		if ( lineW > out.width ) {
			out.width = lineW;
		}
		out.height = penY + H;
		return true;
	}

	const int maxW = static_cast< int >( ( rect.GetMaxs().x - rect.GetMins().x ) * scale ) << 6;
	int penX = 0;
	int penY = 0;
	int prev = -1;
	int lastBreak = 0;
	int breakW = 0;
	for ( int i = 0; i < len; i++ ) {
		if ( text[ i ] == L'\n' ) {
			int lineW = penX + ( prev >= 0 ? out.pos[ prev ] : 0 );
			out.lineWidth[ out.numLines - 1 ] = lineW;
			if ( lineW > out.width ) {
				out.width = lineW;
			}
			if ( lineBreaks != NULL ) {
				lineBreaks->Append( i );
			}
			if ( i + 1 < len ) {
				penY += H;
				out.lineStart[ out.numLines ] = i + 1;
				out.lineWidth[ out.numLines ] = 0;
				out.numLines++;
			}
			penX = 0;
			prev = -1;
			lastBreak = 0;
			breakW = 0;
			out.glyph[ i ] = NULL;
			out.pos[ i ] = 0;
			continue;
		}
		const uiGlyph_t* g = GetGlyph( text[ i ] );
		out.glyph[ i ] = g;
		out.pos[ i ] = 0;
		if ( g == NULL ) {
			continue;
		}
		if ( IsEscape( text, i, len, flags ) ) {
			out.pos[ i + 1 ] = 0;
			i++;
			continue;
		}
		out.pos[ i ] = static_cast< int >( g->advance * aspect );
		if ( prev >= 0 ) {
			penX += out.pos[ prev ];
		}
		if ( penX + out.pos[ i ] >= maxW ) {
			int newStart;
			if ( lastBreak == 0 ) {
				out.lineWidth[ out.numLines - 1 ] = penX;
				newStart = i;
			} else {
				out.lineWidth[ out.numLines - 1 ] = breakW;
				out.glyph[ lastBreak - 1 ] = NULL;
				newStart = lastBreak;
			}
			if ( out.lineWidth[ out.numLines - 1 ] > out.width ) {
				out.width = out.lineWidth[ out.numLines - 1 ];
			}
			penY += H;
			penX = 0;
			out.lineStart[ out.numLines ] = newStart;
			out.lineWidth[ out.numLines ] = 0;
			out.numLines++;
			if ( lineBreaks != NULL ) {
				lineBreaks->Append( newStart );
			}
			if ( out.pos[ i ] >= maxW ) {
				out.width = 0;
				out.height = 0;
				return false;
			}
			prev = -1;
			lastBreak = 0;
			breakW = 0;
			i = newStart - 1;
			continue;
		}
		if ( text[ i ] == L' ' || text[ i ] == L'\t' ) {
			lastBreak = i + 1;
			breakW = penX;
		}
		prev = i;
	}
	int lineW = penX + ( prev >= 0 ? out.pos[ prev ] : 0 );
	out.lineWidth[ out.numLines - 1 ] = lineW;
	if ( lineW > out.width ) {
		out.width = lineW;
	}
	out.height = penY + H;
	return true;
}

void sdUIFontManager::GetTextDimensions( const wchar_t* text, const sdBounds2D& rect, unsigned int flags, int font, int pointSize, int& width, int& height, float* scaleOut, int** charAdvances, idList< int >* lineBreaks ) {
	if ( font < 0 ) {
		return;
	}
	int savedFont = currentFont;
	int savedSize = pixelSize;
	SetFont( font );
	SetSize( pointSize );
	if ( lineBreaks != NULL ) {
		lineBreaks->SetNum( 0, false );
	}
	int len = Min( idWStr::Length( text ), MAX_TEXT_GLYPHS );
	if ( Layout( text, len, rect, flags, layout, lineBreaks ) ) {
		width = static_cast< int >( idMath::Ceil( ( layout.width >> 6 ) / scale ) );
		height = static_cast< int >( idMath::Ceil( ( layout.height >> 6 ) / scale ) );
	} else {
		width = 0;
		height = 0;
	}
	if ( charAdvances != NULL && *charAdvances != NULL && ( flags & ( DTF_SINGLELINE | DTF_WORDWRAP ) ) ) {
		for ( int i = 0; i < len; i++ ) {
			( *charAdvances )[ i ] = layout.glyph[ i ] != NULL ? layout.pos[ i ] : 0;
		}
	}
	if ( scaleOut != NULL ) {
		*scaleOut = scale;
	}
	currentFont = savedFont;
	pixelSize = savedSize;
}

static int PixelRound( int v ) {
	return ( v + 32 ) & ~63;
}

void sdUIFontManager::EmitGlyph( float x, float y, float w, float h, const uiGlyph_t& glyph, bool snap, bool clip, const idVec4& color ) {
	const float sx = renderSystem->GetScreenWidth() / 640.0f;
	const float arc = deviceContextLocal.ToScreenX();
	float s0 = glyph.s0;
	float s1 = glyph.s1;
	float x0;
	float x1;
	const float X0 = x * arc * sx;
	const float X1 = idMath::Ceil( ( x + w ) * arc * sx );
	if ( snap ) {
		const float Xs = idMath::Floor( X0 + 0.5f );
		const float W = X1 - Xs;
		const float denom = w * arc * sx;
		if ( denom > 0.0f ) {
			s1 = s0 + W * ( glyph.s1 - glyph.s0 ) / denom;
		}
		x0 = Xs / sx;
		x1 = X1 / sx;
	} else {
		x0 = X0 / sx;
		x1 = ( x + w ) * arc;
	}

	sdWinding2D winding;
	winding.AddPoint( x0 / arc, y, s0, glyph.t0 );
	winding.AddPoint( x1 / arc, y, s1, glyph.t0 );
	winding.AddPoint( x1 / arc, y + h, s1, glyph.t1 );
	winding.AddPoint( x0 / arc, y + h, s0, glyph.t1 );
	if ( clip && !deviceContextLocal.ClipWinding( winding ) ) {
		return;
	}
	renderSystem->SetColor( color );
	idDrawVert verts[ sdWinding2D::MAX_POINTS ];
	glIndex_t indexes[ ( sdWinding2D::MAX_POINTS - 2 ) * 3 ];
	int numVerts = winding.GetNumPoints();
	for ( int i = 0; i < numVerts; i++ ) {
		verts[ i ].Clear();
		verts[ i ].xyz.Set( winding[ i ].x * arc, winding[ i ].y, 0.0f );
		verts[ i ].st = winding.GetST( i );
		verts[ i ].normal.Set( 0.0f, 0.0f, 1.0f );
		verts[ i ].tangents[ 0 ].Set( 1.0f, 0.0f, 0.0f );
		verts[ i ].tangents[ 1 ].Set( 0.0f, 1.0f, 0.0f );
	}
	int numIndexes = 0;
	for ( int i = 2; i < numVerts; i++ ) {
		indexes[ numIndexes++ ] = 0;
		indexes[ numIndexes++ ] = i - 1;
		indexes[ numIndexes++ ] = i;
	}
	renderSystem->DrawStretchPic( verts, indexes, numVerts, numIndexes, GetMaterial(), false );
}

void sdUIFontManager::DrawText( const wchar_t* text, const sdBounds2D& rect, unsigned int flags, const idVec4& baseColor ) {
	if ( currentFont < 0 || text == NULL || baseColor.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	int len = Min( idWStr::Length( text ), MAX_TEXT_GLYPHS );
	if ( !Layout( text, len, rect, flags, layout, NULL ) ) {
		return;
	}
	UploadCache();

	const float left = rect.GetMins().x;
	const float right = rect.GetMaxs().x;
	const float top = rect.GetMins().y;
	const float bottom = rect.GetMaxs().y;
	const int L = static_cast< int >( scale * left * 64.0f );
	const int R = static_cast< int >( scale * right * 64.0f );
	const int C = static_cast< int >( ( ( right - left ) * 0.5f + left ) * scale * 64.0f );
	const int H = LineHeight();
	const bool snap = !( flags & DTF_NO_SNAP_TO_PIXELS );
	const bool clip = !( flags & DTF_NOCLIPPING );

	int penY;
	if ( flags & DTF_SINGLELINE ) {
		if ( flags & DTF_BOTTOM ) {
			penY = PixelRound( static_cast< int >( scale * bottom * 64.0f ) + Descender() );
		} else if ( flags & DTF_VCENTER ) {
			penY = PixelRound( static_cast< int >( ( ( top + bottom ) * 0.5f ) * scale * 64.0f ) - Descender() );
		} else {
			penY = PixelRound( static_cast< int >( scale * top * 64.0f ) + Ascender() );
		}
	} else {
		penY = PixelRound( static_cast< int >( scale * top * 64.0f ) + Ascender() );
	}

	idVec4 color = baseColor;
	for ( int line = 0; line < layout.numLines; line++ ) {
		int start = layout.lineStart[ line ];
		int end = line + 1 < layout.numLines ? layout.lineStart[ line + 1 ] : len;
		int lineW = layout.lineWidth[ line ];
		int penX;
		if ( flags & DTF_CENTER ) {
			penX = PixelRound( C - static_cast< int >( lineW * 0.5f ) );
		} else if ( flags & DTF_RIGHT ) {
			penX = PixelRound( R - lineW );
		} else {
			penX = PixelRound( L );
		}
		if ( line > 0 ) {
			penY += H;
		}
		for ( int i = start; i < end; i++ ) {
			const uiGlyph_t* g = layout.glyph[ i ];
			if ( g == NULL ) {
				continue;
			}
			if ( text[ i ] == L'^' && i + 1 < len && text[ i + 1 ] != L'\0' && text[ i + 1 ] != L' ' ) {
				if ( !( flags & DTF_NOCOLORS ) ) {
					wchar_t c = text[ i + 1 ];
					if ( c == L'0' ) {
						color = baseColor;
					} else {
						const byte* rgb = textColorTable[ ( c - 16 ) & 31 ];
						color.Set( rgb[ 0 ] / 255.0f, rgb[ 1 ] / 255.0f, rgb[ 2 ] / 255.0f, color.w );
					}
				}
				if ( !( flags & DTF_INCLUDECOLORESCAPES ) ) {
					i++;
					continue;
				}
			}
			if ( g->width > 0 && g->rows > 0 && g->uploaded ) {
				int gx = penX + static_cast< int >( g->left * aspect );
				int gy = penY - g->top;
				float x = ( gx >> 6 ) / scale;
				float y = ( gy >> 6 ) / scale;
				float w = g->width / scale * aspect;
				float h = g->rows / scale;
				if ( flags & DTF_DROPSHADOW ) {
					const byte* rgb = textColorTable[ ( L'9' - 16 ) & 31 ];
					idVec4 shadow( rgb[ 0 ] / 255.0f, rgb[ 1 ] / 255.0f, rgb[ 2 ] / 255.0f, color.w );
					EmitGlyph( x + 1.01f, y + 1.01f, w, h, *g, snap, clip, shadow );
				}
				EmitGlyph( x, y, w, h, *g, snap, clip, color );
			}
			penX += layout.pos[ i ];
		}
	}
}

sdDeviceContextLocal::sdDeviceContextLocal( void ) {
	defaultMaterial = NULL;
	currentColor = colorWhite;
	colorMultiplier = colorWhite;
	memset( registers, 0, sizeof( registers ) );
	clippingEnabled = true;
	currentFont = -1;
	currentFontSize = 0;
	overrideAspectRatio = false;
	emitFullScreen = true;
	correction = 1.0f;
}

void sdDeviceContextLocal::Reset() {
	defaultMaterial = declHolder.FindMaterial( "_whiteVertexColor", true );
	currentColor = colorWhite;
	colorMultiplier = colorWhite;
	memset( registers, 0, sizeof( registers ) );
	clippingEnabled = true;
	clipRects.Clear();
	currentFont = -1;
	currentFontSize = 0;
	overrideAspectRatio = false;
	renderSystem->SetColor( colorWhite );
}

void sdDeviceContextLocal::BeginEmitToCurrentView( const float modelMatrix[16], const int allowInViewID, const bool weaponDepthHack ) {
	Reset();
	emitFullScreen = false;
	renderSystem->SetGuiColorParms( false );
	correction = 1.0f;
	fontManager.SetScale( 1.0f, 1.0f );
	fontManager.BeginFrame();
}

void sdDeviceContextLocal::BeginEmitFullScreen() {
	Reset();
	emitFullScreen = true;
	renderSystem->SetGuiColorParms( false );
	correction = AspectRatioCorrection();
	const float width = static_cast< float >( renderSystem->GetScreenWidth() );
	const float height = static_cast< float >( renderSystem->GetScreenHeight() );
	fontManager.SetScale( height / 480.0f, 1.0f );
	if ( width > 0.0f ) {
		fontManager.SetScale( height / 480.0f, height * ( 1.3333334f / correction ) / width );
	}
	fontManager.BeginFrame();
}

void sdDeviceContextLocal::End() {
	renderSystem->SetColor( colorWhite );
	renderSystem->SetGuiColorParms( true );
}

idVec4 sdDeviceContextLocal::SetColorMultiplier( const idVec4& c ) {
	const idVec4 previous = colorMultiplier;
	colorMultiplier = c;
	return previous;
}

void sdDeviceContextLocal::SetColor( const idVec4& color ) {
	currentColor.Set( color.x * colorMultiplier.x, color.y * colorMultiplier.y, color.z * colorMultiplier.z, color.w * colorMultiplier.w );
}

void sdDeviceContextLocal::SetColor( const float r, const float g, const float b, const float a ) {
	SetColor( idVec4( r, g, b, a ) );
}

void sdDeviceContextLocal::SetRegister( const int index, const float value ) {
	if ( index < 0 || index >= MAX_ENTITY_SHADER_PARMS ) {
		return;
	}
	renderSystem->SetGuiShaderParm( index, value );
}

void sdDeviceContextLocal::SetRegisters( const float* values ) {
	if ( values == NULL ) {
		return;
	}
	for ( int i = 0; i < 8; i++ ) {
		renderSystem->SetGuiShaderParm( 4 + i, values[ i ] );
	}
}

void sdDeviceContextLocal::EnableClipping( bool enable ) {
	clippingEnabled = enable;
}

void sdDeviceContextLocal::PushClipRect( const sdBounds2D& bounds ) {
	clipRects.Append( bounds );
}

void sdDeviceContextLocal::PopClipRect() {
	if ( clipRects.Num() > 0 ) {
		clipRects.SetNum( clipRects.Num() - 1, false );
	}
}

bool sdDeviceContextLocal::ClipWinding( sdWinding2D& winding ) const {
	if ( clippingEnabled && clipRects.Num() > 0 ) {
		winding.ClipByBounds( clipRects[ clipRects.Num() - 1 ] );
	}
	return winding.GetNumPoints() >= 3;
}

void sdDeviceContextLocal::EmitWinding( const sdWinding2D& source, const idMaterial* material, bool clipped, bool masked, float maskX, float maskY, float maskW, float maskH ) {
	if ( material == NULL || currentColor.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	sdWinding2D winding = source;
	if ( clipped ) {
		if ( !ClipWinding( winding ) ) {
			return;
		}
	} else if ( winding.GetNumPoints() < 3 ) {
		return;
	}
	const float arc = ToScreenX();
	idDrawVert verts[ sdWinding2D::MAX_POINTS ];
	glIndex_t indexes[ ( sdWinding2D::MAX_POINTS - 2 ) * 3 ];
	int numVerts = winding.GetNumPoints();
	for ( int i = 0; i < numVerts; i++ ) {
		verts[ i ].Clear();
		verts[ i ].xyz.Set( winding[ i ].x * arc, winding[ i ].y, 0.0f );
		verts[ i ].st = winding.GetST( i );
		if ( masked ) {
			verts[ i ].normal.Set( maskW != 0.0f ? ( winding[ i ].x - maskX ) / maskW : 0.0f, maskH != 0.0f ? ( winding[ i ].y - maskY ) / maskH : 0.0f, 1.0f );
		} else {
			verts[ i ].normal.Set( 0.0f, 0.0f, 1.0f );
		}
		verts[ i ].tangents[ 0 ].Set( 1.0f, 0.0f, 0.0f );
		verts[ i ].tangents[ 1 ].Set( 0.0f, 1.0f, 0.0f );
	}
	int numIndexes = 0;
	for ( int i = 2; i < numVerts; i++ ) {
		indexes[ numIndexes++ ] = 0;
		indexes[ numIndexes++ ] = i - 1;
		indexes[ numIndexes++ ] = i;
	}
	renderSystem->SetColor( currentColor );
	renderSystem->DrawStretchPic( verts, indexes, numVerts, numIndexes, material, false );
}

void sdDeviceContextLocal::EmitRect( float x, float y, float w, float h, float s1, float t1, float s2, float t2, float ms1, float mt1, float ms2, float mt2, const idMaterial* material, float angle, bool clipped, bool masked ) {
	sdWinding2D winding;
	winding.AddPoint( x, y, s1, t1 );
	winding.AddPoint( x + w, y, s2, t1 );
	winding.AddPoint( x + w, y + h, s2, t2 );
	winding.AddPoint( x, y + h, s1, t2 );
	if ( angle != 0.0f ) {
		winding.Rotation( idVec2( x + w * 0.5f, y + h * 0.5f ), DEG2RAD( -angle ) );
	}
	if ( masked ) {
		float maskW = ms2 - ms1 != 0.0f ? w / ( ms2 - ms1 ) : 0.0f;
		float maskH = mt2 - mt1 != 0.0f ? h / ( mt2 - mt1 ) : 0.0f;
		EmitWinding( winding, material, clipped, true, x - ms1 * maskW, y - mt1 * maskH, maskW, maskH );
		return;
	}
	EmitWinding( winding, material, clipped, false, 0.0f, 0.0f, 0.0f, 0.0f );
}

void sdDeviceContextLocal::DrawRect( float x, float y, float w, float h, float s1, float t1, float s2, float t2, const idMaterial* material, float angle ) {
	EmitRect( x, y, w, h, s1, t1, s2, t2, 0.0f, 0.0f, 1.0f, 1.0f, material, angle, false, false );
}

void sdDeviceContextLocal::DrawClippedRect( float x, float y, float w, float h, float s1, float t1, float s2, float t2, const idMaterial* material, float angle ) {
	EmitRect( x, y, w, h, s1, t1, s2, t2, 0.0f, 0.0f, 1.0f, 1.0f, material, angle, true, false );
}

void sdDeviceContextLocal::DrawMaskedClippedRect( float x, float y, float w, float h, float s01, float t01, float s02, float t02, float s11, float t11, float s12, float t12, const idMaterial* material, float angle ) {
	EmitRect( x, y, w, h, s01, t01, s02, t02, s11, t11, s12, t12, material, angle, true, true );
}

void sdDeviceContextLocal::DrawCinematic( float x, float y, float w, float h, float s1, float t1, float s2, float t2, const idMaterial* material, idSoundEmitter* referenceSound, float angle ) {
	EmitRect( x, y, w, h, s1, t1, s2, t2, 0.0f, 0.0f, 1.0f, 1.0f, material, angle, true, false );
}

void sdDeviceContextLocal::DrawClippedWinding( const sdWinding2D& winding, const idMaterial* material ) {
	EmitWinding( winding, material, true, false, 0.0f, 0.0f, 0.0f, 0.0f );
}

void sdDeviceContextLocal::DrawClippedWindingMasked( const sdWinding2D& winding, const idMaterial* material, float minx, float miny, float width, float height ) {
	EmitWinding( winding, material, true, true, minx, miny, width, height );
}

void sdDeviceContextLocal::DrawMaterial( float x, float y, float w, float h, const idMaterial* material, const idVec4& color, float scaleX, float scaleY, float offsetX, float offsetY, float angle ) {
	if ( material == NULL || color.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	SetColor( color );

	float s1 = 0.0f;
	float t1 = 0.0f;
	float s2 = scaleX;
	float t2 = scaleY;
	if ( scaleX < 0.0f ) {
		w = -w;
		s2 = -scaleX;
	}
	if ( scaleY < 0.0f ) {
		h = -h;
		t2 = -scaleY;
	}
	if ( w < 0.0f ) {
		w = -w;
		idSwap( s1, s2 );
	}
	if ( h < 0.0f ) {
		h = -h;
		idSwap( t1, t2 );
	}
	DrawClippedRect( x, y, w, h, s1 + offsetX, t1 + offsetY, s2 + offsetX, t2 + offsetY, material, angle );
}

void sdDeviceContextLocal::DrawMaskedMaterial( float x, float y, float w, float h, float u0, float v0, float u1, float v1, const idMaterial* material, const idVec4& color, float scaleX, float scaleY, float offsetX, float offsetY, float angle ) {
	if ( material == NULL || color.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	SetColor( color );
	float s1 = 0.0f;
	float t1 = 0.0f;
	float s2 = scaleX;
	float t2 = scaleY;
	if ( scaleX < 0.0f ) {
		w = -w;
		s2 = -scaleX;
	}
	if ( scaleY < 0.0f ) {
		h = -h;
		t2 = -scaleY;
	}
	if ( w < 0.0f ) {
		w = -w;
		idSwap( s1, s2 );
	}
	if ( h < 0.0f ) {
		h = -h;
		idSwap( t1, t2 );
	}
	DrawMaskedClippedRect( x, y, w, h, s1 + offsetX, t1 + offsetY, s2 + offsetX, t2 + offsetY, u0, v0, u1, v1, material, angle );
}

void sdDeviceContextLocal::DrawMaterial( const idVec4& rect, const idMaterial* material, const idVec4& color, const idVec2& scale, const idVec2& offset, float angle ) {
	DrawMaterial( rect.x, rect.y, rect.z, rect.w, material, color, scale.x, scale.y, offset.x, offset.y, angle );
}

void sdDeviceContextLocal::DrawMaterial( const sdBounds2D& rect, const idMaterial* material, const idVec4& color, const idVec2& scale, const idVec2& offset, float angle ) {
	DrawMaterial( rect.GetMins().x, rect.GetMins().y, rect.GetWidth(), rect.GetHeight(), material, color, scale.x, scale.y, offset.x, offset.y, angle );
}

void sdDeviceContextLocal::DrawMaterial( float x, float y, float w, float h, const idMaterial* material, const idVec4& color, const idVec2& st0, const idVec2& st1 ) {
	if ( material == NULL || color.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	SetColor( color );
	DrawClippedRect( x, y, w, h, st0.x, st0.y, st1.x, st1.y, material, 0.0f );
}

void sdDeviceContextLocal::DrawRotatedMaterial( float angle, idVec2 topLeft, idVec2 extents, const idMaterial* material, const idVec4& color ) {
	if ( material == NULL || color.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	SetColor( color );
	float s1 = extents.x < 0.0f ? 1.0f : 0.0f;
	float s2 = extents.x < 0.0f ? 0.0f : 1.0f;
	float t1 = extents.y < 0.0f ? 1.0f : 0.0f;
	float t2 = extents.y < 0.0f ? 0.0f : 1.0f;
	extents.x = idMath::Fabs( extents.x );
	extents.y = idMath::Fabs( extents.y );
	sdWinding2D winding;
	winding.AddPoint( topLeft.x, topLeft.y, s1, t1 );
	winding.AddPoint( topLeft.x + extents.x, topLeft.y, s2, t1 );
	winding.AddPoint( topLeft.x + extents.x, topLeft.y + extents.y, s2, t2 );
	winding.AddPoint( topLeft.x, topLeft.y + extents.y, s1, t2 );
	winding.RotationST( idVec2( 0.5f, 0.5f ), DEG2RAD( angle ) );
	DrawClippedWinding( winding, material );
}

void sdDeviceContextLocal::DrawWindingMaterial( const sdWinding2D& winding, const idMaterial* material, const idVec4& color ) {
	if ( material == NULL || color.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	SetColor( color );
	DrawClippedWinding( winding, material );
}

void sdDeviceContextLocal::DrawWindingMaterialMasked( const sdWinding2D& winding, const idMaterial* material, const idVec4& color, float minx, float miny, float width, float height ) {
	if ( material == NULL || color.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	SetColor( color );
	DrawClippedWindingMasked( winding, material, minx, miny, width, height );
}

void sdDeviceContextLocal::DrawRect( float x, float y, float w, float h, const idVec4& color ) {
	if ( color.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	SetColor( color );
	DrawRect( x, y, w, h, 0.0f, 0.0f, 0.0f, 0.0f, defaultMaterial, 0.0f );
}

void sdDeviceContextLocal::DrawClippedRect( float x, float y, float w, float h, const idVec4& color ) {
	if ( color.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	SetColor( color );
	DrawClippedRect( x, y, w, h, 0.0f, 0.0f, 0.0f, 0.0f, defaultMaterial, 0.0f );
}

void sdDeviceContextLocal::DrawBox( float x, float y, float w, float h, float size, const idVec4& color ) {
	if ( color.w < MIN_VISIBLE_ALPHA || size <= 0.0f ) {
		return;
	}
	DrawRect( x, y, w, size, color );
	DrawRect( x, y + h - size, w, size, color );
	DrawRect( x, y + size, size, h - size * 2.0f, color );
	DrawRect( x + w - size, y + size, size, h - size * 2.0f, color );
}

void sdDeviceContextLocal::DrawClippedBox( float x, float y, float w, float h, float size, const idVec4& color ) {
	if ( color.w < MIN_VISIBLE_ALPHA || size <= 0.0f ) {
		return;
	}
	DrawClippedRect( x, y, w, size, color );
	DrawClippedRect( x, y + h - size, w, size, color );
	DrawClippedRect( x, y + size, size, h - size * 2.0f, color );
	DrawClippedRect( x + w - size, y + size, size, h - size * 2.0f, color );
}

void sdDeviceContextLocal::GenerateCircle( sdWinding2D& winding, float x, float y, const idVec2& radius, int numSides, const idVec4& tcInfo ) const {
	winding.Clear();
	numSides = idMath::ClampInt( 3, sdWinding2D::MAX_POINTS, numSides );
	for ( int i = 0; i < numSides; i++ ) {
		const float angle = idMath::TWO_PI * static_cast< float >( i ) / static_cast< float >( numSides );
		const float c = idMath::Cos( angle );
		const float s = idMath::Sin( angle );
		winding.AddPoint( x + s * radius.x, y - c * radius.y, tcInfo.x + s * tcInfo.z, tcInfo.y - c * tcInfo.w );
	}
}

void sdDeviceContextLocal::DrawCircleMaterial( const float x, const float y, const idVec2& radius, const int numSides, const idVec4& tcInfo, const idMaterial* material, const idVec4& color, float rotation ) {
	if ( material == NULL || color.w < MIN_VISIBLE_ALPHA || radius.x < 1.0f || radius.y < 1.0f ) {
		return;
	}
	sdWinding2D winding;
	GenerateCircle( winding, x, y, radius, numSides, tcInfo );
	winding.RotationST( idVec2( tcInfo.x, tcInfo.y ), DEG2RAD( rotation ) );
	DrawWindingMaterial( winding, material, color );
}

void sdDeviceContextLocal::DrawCircleMaterialMasked( const float x, const float y, const idVec2& radius, const int numSides, const idVec4& tcInfo, const idMaterial* material, const idVec4& color, float rotation, float minx, float miny, float width, float height ) {
	if ( material == NULL || color.w < MIN_VISIBLE_ALPHA || radius.x < 1.0f || radius.y < 1.0f ) {
		return;
	}
	sdWinding2D winding;
	GenerateCircle( winding, x, y, radius, numSides, tcInfo );
	winding.RotationST( idVec2( tcInfo.x, tcInfo.y ), DEG2RAD( rotation ) );
	DrawWindingMaterialMasked( winding, material, color, minx, miny, width, height );
}

void sdDeviceContextLocal::DrawCircle( const float x, const float y, const idVec2& radius, const float width, const int numSides, const idVec4& color ) {
	if ( color.w < MIN_VISIBLE_ALPHA || radius.x < 1.0f || radius.y < 1.0f ) {
		return;
	}
	int sides = idMath::ClampInt( 3, sdWinding2D::MAX_POINTS, numSides );
	idVec2 previous( x, y + radius.y );
	for ( int i = 1; i <= sides; i++ ) {
		const float angle = idMath::TWO_PI * static_cast< float >( i % sides ) / static_cast< float >( sides );
		const idVec2 next( x + idMath::Sin( angle ) * radius.x, y + idMath::Cos( angle ) * radius.y );
		DrawLine( previous, next, width, color );
		previous = next;
	}
}

void sdDeviceContextLocal::DrawLineMaterial( const idVec2& start, const idVec2& end, const float width, const idMaterial* material, const idVec4& color ) {
	if ( material == NULL || color.w < MIN_VISIBLE_ALPHA || width <= 0.0f ) {
		return;
	}
	idVec2 direction = end - start;
	const float length = direction.Normalize();
	if ( length <= 0.0f ) {
		return;
	}
	const idVec2 side( -direction.y * width, direction.x * width );
	sdWinding2D line;
	line.AddPoint( start - side, idVec2( 0.0f, 1.0f ) );
	line.AddPoint( start + side, idVec2( 0.0f, 0.0f ) );
	line.AddPoint( end + side, idVec2( 1.0f, 0.0f ) );
	line.AddPoint( end - side, idVec2( 1.0f, 1.0f ) );
	DrawWindingMaterial( line, material, color );
}

void sdDeviceContextLocal::DrawLine( const idVec2& start, const idVec2& end, const float width, const idVec4& color ) {
	DrawLineMaterial( start, end, width, defaultMaterial, color );
}

void sdDeviceContextLocal::DrawFilledArc( const float x, const float y, const float radius, int numSides, float percent, const idVec4& color, float startAngle, const idMaterial* material ) {
	numSides = idMath::ClampInt( 3, 31, numSides );
	percent = idMath::ClampFloat( 0.0f, 1.0f, percent );
	startAngle -= idMath::Floor( startAngle / 360.0f ) * 360.0f;
	sdWinding2D winding;
	winding.AddPoint( x, y, 0.5f, 0.5f );
	for ( int i = 0; i < numSides; i++ ) {
		const float fraction = static_cast< float >( i ) / static_cast< float >( numSides - 1 );
		const float angle = DEG2RAD( startAngle - 360.0f * percent * fraction );
		const float c = idMath::Cos( angle );
		const float s = idMath::Sin( angle );
		winding.AddPoint( x + c * radius, y + s * radius, ( c + 1.0f ) * 0.5f, ( s + 1.0f ) * 0.5f );
	}
	DrawWindingMaterial( winding, material != NULL ? material : defaultMaterial, color );
}

void sdDeviceContextLocal::DrawFilledArcMasked( const float x, const float y, const float radius, int numSides, float percent, const idVec4& color, float minx, float miny, float width, float height, float startAngle, const idMaterial* material ) {
	numSides = idMath::ClampInt( 3, 31, numSides );
	percent = idMath::ClampFloat( 0.0f, 1.0f, percent );
	sdWinding2D winding;
	winding.AddPoint( x, y, 0.5f, 0.5f );
	for ( int i = 0; i < numSides; i++ ) {
		const float fraction = static_cast< float >( i ) / static_cast< float >( numSides - 1 );
		const float angle = DEG2RAD( startAngle - 360.0f * percent * fraction );
		const float c = idMath::Cos( angle );
		const float s = idMath::Sin( angle );
		winding.AddPoint( x + c * radius, y + s * radius, ( c + 1.0f ) * 0.5f, ( s + 1.0f ) * 0.5f );
	}
	DrawWindingMaterialMasked( winding, material != NULL ? material : defaultMaterial, color, minx, miny, width, height );
}

void sdDeviceContextLocal::DrawArc( const float x, const float y, const float radius, const float width, const int numSides, const float percent, const idVec4& color, const float startAngle ) {
	if ( radius < 1.0f ) {
		return;
	}
	int sides = idMath::ClampInt( 3, 32, numSides );
	float fractionTotal = idMath::ClampFloat( 0.0f, 1.0f, percent );
	const float start = DEG2RAD( startAngle ) + idMath::PI;
	idVec2 previous( x + idMath::Sin( start ) * radius, y + idMath::Cos( start ) * radius );
	for ( int i = 1; i < sides; i++ ) {
		const float fraction = static_cast< float >( i ) / static_cast< float >( sides - 1 );
		const float angle = start + idMath::TWO_PI * fractionTotal * fraction;
		const idVec2 next( x + idMath::Sin( angle ) * radius, y + idMath::Cos( angle ) * radius );
		DrawLine( previous, next, width, color );
		previous = next;
	}
}

void sdDeviceContextLocal::DrawTimer( const float x, const float y, const float w, const float h, float percent, const idVec4& color, const idMaterial* material, bool invert, const idVec2& st0, const idVec2& st1 ) {
	percent = idMath::ClampFloat( 0.0f, 1.0f, percent );
	if ( invert ) {
		percent = 1.0f - percent;
	}
	if ( material == NULL || color.w < MIN_VISIBLE_ALPHA || percent <= 0.0f ) {
		return;
	}
	const int sides = 30;
	const float halfW = w * 0.5f;
	const float halfH = h * 0.5f;
	const float cx = x + halfW;
	const float cy = y + halfH;
	sdWinding2D winding;
	winding.AddPoint( cx, cy, ( st0.x + st1.x ) * 0.5f, ( st0.y + st1.y ) * 0.5f );
	for ( int i = 0; i <= sides * percent; i++ ) {
		const float fraction = static_cast< float >( i ) / static_cast< float >( sides );
		const float angle = -idMath::HALF_PI + idMath::TWO_PI * fraction;
		const float c = idMath::Cos( angle );
		const float s = idMath::Sin( angle );
		winding.AddPoint( cx + c * halfW, cy + s * halfH, st0.x + ( c + 1.0f ) * 0.5f * ( st1.x - st0.x ), st0.y + ( s + 1.0f ) * 0.5f * ( st1.y - st0.y ) );
	}
	DrawWindingMaterial( winding, material, color );
}

qhandle_t sdDeviceContextLocal::FindFont( const char* fontName ) {
	if ( fontName == NULL || fontName[ 0 ] == '\0' ) {
		return -1;
	}
	return fontManager.FindFont( fontName );
}

void sdDeviceContextLocal::FreeFont( const qhandle_t font ) {
}

const int sdDeviceContextLocal::GetFontHeight( const qhandle_t font, const int pointSize ) {
	return fontManager.GetFontHeight( font, pointSize );
}

void sdDeviceContextLocal::SetFont( const qhandle_t font ) {
	currentFont = font;
	fontManager.SetFont( font );
}

void sdDeviceContextLocal::SetFontSize( const int pointSize ) {
	currentFontSize = pointSize;
	fontManager.SetSize( pointSize );
}

void sdDeviceContextLocal::DrawText( const wchar_t* text, const sdBounds2D& rect, unsigned int flags ) {
	if ( currentColor.w < MIN_VISIBLE_ALPHA ) {
		return;
	}
	fontManager.DrawText( text, rect, flags, currentColor );
}

void sdDeviceContextLocal::GetTextDimensions( const wchar_t* text, const sdBounds2D& rect, unsigned int flags, const qhandle_t font, const int pointSize, int& width, int& height, float* scale, int** charAdvances, idList< int >* lineBreaks ) {
	fontManager.GetTextDimensions( text, rect, flags, font, pointSize, width, height, scale, charAdvances, lineBreaks );
}

void sdDeviceContextLocal::OverrideAspectRationCorrection( bool setOverride ) {
	overrideAspectRatio = setOverride;
}

float sdDeviceContextLocal::GetAspectRatioCorrection() const {
	if ( overrideAspectRatio ) {
		return 1.0f;
	}
	return AspectRatioCorrection();
}
