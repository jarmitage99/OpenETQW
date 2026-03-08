#include "etqw/ui/UiPrecompiled.h"

#include "etqw/EtqwHud.h"
#include "etqw/EtqwScriptSys.h"

sdUIDeclHolder declHolder;

static sdUISys uiSysLocal;
sdUISys* uiSys = &uiSysLocal;

sdUIDeclHolder::sdUIDeclHolder( void ) :
	declMaterialType( "material" ),
	declSoundShaderType( "sound" ),
	declTableType( "table" ),
	declGUIType( "gui" ),
	declGUIThemeType( "guiTheme" ),
	declAtmosphereType( "atmosphere" ),
	declPlayerClassType( "playerClass" ),
	declInvSlotType( "invSlotDef" ),
	declRadialMenuType( "radialMenuDef" ),
	declStringMapType( "stringMap" ),
	declModelDefType( "model" ),
	declEntityDefType( "entityDef" ) {
}

idTokenCache& UI_TokenCache( void ) {
	static idTokenCache tokenCache;
	return tokenCache;
}

bool UI_ParseDict( idLexer& src, idDict& dict ) {
	idToken token;
	idToken token2;
	bool errors = false;

	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}

	src.ReadToken( &token );
	while( ( token.type != TT_PUNCTUATION ) || ( token != "}" ) ) {
		if ( token.type != TT_STRING ) {
			src.Error( "Expected quoted string, but found '%s'", token.c_str() );
			break;
		}

		if ( !src.ReadToken( &token2 ) ) {
			src.Error( "Unexpected end of file" );
			break;
		}

		if ( dict.FindKey( token ) ) {
			src.Warning( "'%s' already defined", token.c_str() );
			errors = true;
		}
		dict.Set( token, token2 );

		if ( !src.ReadToken( &token ) ) {
			src.Error( "Unexpected end of file" );
			break;
		}
	}

	return !errors;
}

const char* UI_ParseBracedSection( idLexer& src, idStr& out, int tabs, bool parseFirstBrace, char intro, char outro ) {
	idToken token;
	char temp[ 2 ] = { intro, '\0' };

	out.Empty();
	if ( parseFirstBrace ) {
		if ( !src.ExpectTokenString( temp ) ) {
			return out.c_str();
		}
		out = temp;
	}
	int depth = 1;
	bool doTabs = ( tabs >= 0 );
	do {
		if ( !src.ReadToken( &token ) ) {
			src.Error( "missing closing brace" );
			return out.c_str();
		}

		for ( int i = 0; i < token.linesCrossed; i++ ) {
			out += "\r\n";
		}

		if ( doTabs && token.linesCrossed ) {
			int i = tabs;
			if ( token[ 0 ] == outro && i > 0 ) {
				i--;
			}
			while( i-- > 0 ) {
				out += "\t";
			}
		}
		if ( token.type != TT_STRING ) {
			if ( token[ 0 ] == intro ) {
				depth++;
				if ( doTabs ) {
					tabs++;
				}
			} else if ( token[ 0 ] == outro ) {
				depth--;
				if ( doTabs ) {
					tabs--;
				}
			}
			if ( out.Length() ) {
				out += " ";
			}
			out += token;
		} else {
			if ( out.Length() ) {
				out += " ";
			}
			out += "\"" + token + "\"";
		}
	} while( depth );

	return out.c_str();
}

bool UI_Parse1DMatrix( idLexer& src, int x, float* m, bool expectCommas ) {
	if ( !src.ExpectTokenString( "(" ) ) {
		return false;
	}

	for ( int i = 0; i < x; i++ ) {
		m[ i ] = src.ParseFloat();
		if ( expectCommas && i != x - 1 ) {
			if ( !src.ExpectTokenString( "," ) ) {
				return false;
			}
		}
	}

	if ( !src.ExpectTokenString( ")" ) ) {
		return false;
	}
	return true;
}

static idWStr UTF8ToWide( const char* text ) {
	idWStr out;
	const byte* p = reinterpret_cast< const byte* >( text );
	while ( *p != 0 ) {
		int c = *p++;
		if ( c >= 0xF0 && p[ 0 ] != 0 && p[ 1 ] != 0 && p[ 2 ] != 0 ) {
			c = ( ( c & 0x07 ) << 18 ) | ( ( p[ 0 ] & 0x3F ) << 12 ) | ( ( p[ 1 ] & 0x3F ) << 6 ) | ( p[ 2 ] & 0x3F );
			p += 3;
		} else if ( c >= 0xE0 && p[ 0 ] != 0 && p[ 1 ] != 0 ) {
			c = ( ( c & 0x0F ) << 12 ) | ( ( p[ 0 ] & 0x3F ) << 6 ) | ( p[ 1 ] & 0x3F );
			p += 2;
		} else if ( c >= 0xC0 && p[ 0 ] != 0 ) {
			c = ( ( c & 0x1F ) << 6 ) | ( p[ 0 ] & 0x3F );
			p += 1;
		}
		out.Append( static_cast< wchar_t >( c ) );
	}
	return out;
}

static idStr WideToUTF8( const wchar_t* text ) {
	idStr out;
	for ( int i = 0; text[ i ] != L'\0'; i++ ) {
		unsigned int c = static_cast< unsigned int >( text[ i ] );
		if ( c < 0x80 ) {
			out.Append( static_cast< char >( c ) );
		} else if ( c < 0x800 ) {
			out.Append( static_cast< char >( 0xC0 | ( c >> 6 ) ) );
			out.Append( static_cast< char >( 0x80 | ( c & 0x3F ) ) );
		} else if ( c < 0x10000 ) {
			out.Append( static_cast< char >( 0xE0 | ( c >> 12 ) ) );
			out.Append( static_cast< char >( 0x80 | ( ( c >> 6 ) & 0x3F ) ) );
			out.Append( static_cast< char >( 0x80 | ( c & 0x3F ) ) );
		} else {
			out.Append( static_cast< char >( 0xF0 | ( c >> 18 ) ) );
			out.Append( static_cast< char >( 0x80 | ( ( c >> 12 ) & 0x3F ) ) );
			out.Append( static_cast< char >( 0x80 | ( ( c >> 6 ) & 0x3F ) ) );
			out.Append( static_cast< char >( 0x80 | ( c & 0x3F ) ) );
		}
	}
	return out;
}

static idList< sdDeclLocStr* > locStrings;

static sdDeclLocStr* LocStrForHandle( int handle ) {
	if ( handle < 0 ) {
		return NULL;
	}
	if ( handle >= locStrings.Num() ) {
		int oldNum = locStrings.Num();
		locStrings.SetNum( handle + 1 );
		for ( int i = oldNum; i < locStrings.Num(); i++ ) {
			locStrings[ i ] = NULL;
		}
	}
	if ( locStrings[ handle ] == NULL ) {
		sdDeclLocStr* str = new sdDeclLocStr;
		str->name = Etqw_LocStrName( handle );
		str->index = handle;
		bool found = false;
		idStr text = Etqw_LocalizeRaw( str->name, found );
		str->state = found ? DS_PARSED : DS_DEFAULTED;
		str->text = UTF8ToWide( text );
		locStrings[ handle ] = str;
	}
	return locStrings[ handle ];
}

const sdDeclLocStr* sdUIDeclLocStrType::LocalFind( const char* name, bool makeDefault ) const {
	if ( !makeDefault && Etqw_FindGenericDecl( "locString", name ) == NULL ) {
		return NULL;
	}
	return LocStrForHandle( Etqw_LocStrHandle( name ) );
}

const sdDeclLocStr* sdUIDeclLocStrType::LocalFindByIndex( int index, bool forceParse ) const {
	if ( index < 0 || index >= Etqw_LocStrCount() ) {
		return NULL;
	}
	return LocStrForHandle( index );
}

int sdUIDeclLocStrType::Num( void ) const {
	return Etqw_LocStrCount();
}

idWStr UI_LocalizeText( const char* name ) {
	idWStrList args;
	return UI_LocalizeText( name, args );
}

idWStr UI_LocalizeText( const char* name, const idWStrList& args ) {
	const sdDeclLocStr* str = declHolder.declLocStrType.LocalFind( name, false );
	if ( str == NULL ) {
		gameLocal.Warning( "Failed to localize '%s'", name );
		return idWStr( L"###UNLOCALIZED STRING###" );
	}
	idWStr result = str->GetText();
	for ( int i = 0; i < args.Num(); i++ ) {
		result.Replace( va( L"%%%i", i + 1 ), args[ i ].c_str() );
	}
	return result;
}

struct uiCVarCallback_t {
	idCVar*				cvar;
	idCVarCallback*		callback;
	idStr				lastValue;
};

static idList< uiCVarCallback_t > cvarCallbacks;

void UI_RegisterCVarCallback( idCVar& cvar, idCVarCallback* callback ) {
	uiCVarCallback_t& entry = cvarCallbacks.Alloc();
	entry.cvar = &cvar;
	entry.callback = callback;
	entry.lastValue = cvar.GetString();
}

void UI_UnRegisterCVarCallback( idCVar& cvar, idCVarCallback* callback ) {
	for ( int i = 0; i < cvarCallbacks.Num(); i++ ) {
		if ( cvarCallbacks[ i ].callback == callback && cvarCallbacks[ i ].cvar == &cvar ) {
			cvarCallbacks.RemoveIndex( i );
			return;
		}
	}
}

void UI_CheckCVarCallbacks( void ) {
	for ( int i = 0; i < cvarCallbacks.Num(); i++ ) {
		uiCVarCallback_t& entry = cvarCallbacks[ i ];
		if ( entry.lastValue.Cmp( entry.cvar->GetString() ) == 0 ) {
			continue;
		}
		entry.lastValue = entry.cvar->GetString();
		entry.callback->OnChanged();
	}
}

bool sdUIKeyboard::IsConsoleKey( const sdSysEvent& event ) const {
	if ( !event.IsKeyEvent() ) {
		return false;
	}
	int key = event.GetKey();
	return key == '`' || key == '~';
}

keyNum_e sdUIKeyboard::ConvertCharToKey( wchar_t ch ) const {
	if ( ch >= L'A' && ch <= L'Z' ) {
		ch = ch - L'A' + L'a';
	}
	return static_cast< keyNum_e >( ch & 0xFF );
}

int sdUISys::Milliseconds( void ) const {
	return sys->GetMilliseconds();
}

void sdUISys::SetClipboardData( const wchar_t* text ) {
	common->SetClipboardText( WideToUTF8( text ) );
}

idWStr sdUISys::GetClipboardData( void ) {
	return UTF8ToWide( common->GetClipboardText() );
}

void sdUISys::OpenURL( const char* url, bool quit ) {
	sys->OpenURL( url, quit );
}

const char* UI_MS2HMS( double ms ) {
	if ( ms < 0.0 ) {
		ms = 0.0;
	}

	int sec = idMath::FtoiFast( MS2SEC( ms ) );
	if ( sec == 0 ) {
		return "00";
	}

	int min = sec / 60;
	int hour = min / 60;

	sec -= min * 60;
	min -= hour * 60;

	if ( min == 0 && hour == 0 ) {
		return va( "%02i", sec );
	}

	if ( hour == 0 ) {
		return va( "%02i:%02i", min, sec );
	}
	return va( "%02i:%02i:%02i", hour, min, sec );
}

char* va_floatstring( const char* fmt, ... ) {
	va_list argPtr;
	static int bufferIndex = 0;
	static char string[ 4 ][ 16384 ];
	char* buf = string[ bufferIndex ];
	bufferIndex = ( bufferIndex + 1 ) & 3;

	int index = 0;
	idStr format;

	va_start( argPtr, fmt );
	while( *fmt ) {
		if ( *fmt == '%' ) {
			format = "";
			format += *fmt++;
			while ( ( *fmt >= '0' && *fmt <= '9' ) || *fmt == '.' || *fmt == '-' || *fmt == '+' || *fmt == '#' ) {
				format += *fmt++;
			}
			format += *fmt;
			switch( *fmt ) {
				case 'f':
				case 'e':
				case 'E':
				case 'g':
				case 'G': {
					double f = va_arg( argPtr, double );
					if ( format.Length() <= 2 ) {
						idStr tmp = va( "%1.10f", f );
						tmp.StripTrailing( '0' );
						tmp.StripTrailing( '.' );
						index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, "%s", tmp.c_str() );
					} else {
						index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, format.c_str(), f );
					}
					break;
				}
				case 'd':
				case 'i':
				case 'c': {
					long i = va_arg( argPtr, long );
					index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, format.c_str(), i );
					break;
				}
				case 'u':
				case 'o':
				case 'x':
				case 'X': {
					unsigned long u = va_arg( argPtr, unsigned long );
					index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, format.c_str(), u );
					break;
				}
				case 's': {
					char* str = va_arg( argPtr, char* );
					index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, format.c_str(), str );
					break;
				}
				case '%':
					index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, "%%" );
					break;
				default:
					common->Error( "va_floatstring: invalid format %s", format.c_str() );
					break;
			}
			fmt++;
		} else if ( *fmt == '\\' ) {
			fmt++;
			switch( *fmt ) {
				case 't':
					index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, "\t" );
					break;
				case 'v':
					index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, "\v" );
					break;
				case 'n':
					index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, "\n" );
					break;
				case '\\':
					index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, "\\" );
					break;
				default:
					common->Error( "va_floatstring: unknown escape character '%c'", *fmt );
					break;
			}
			fmt++;
		} else {
			index += idStr::snPrintf( buf + index, sizeof( string[ 0 ] ) - index, "%c", *fmt );
			fmt++;
		}
	}
	va_end( argPtr );

	return buf;
}

void idSplitStringIntoList( idStrList& list, const char* string, const char* separator ) {
	int separatorLength = idStr::Length( separator );
	idStr str( string );

	if ( idStr::Icmp( str.Mid( str.Length() - separatorLength, separatorLength ), separator ) != 0 ) {
		str += separator;
	}

	int startIndex = 0;
	int endIndex = str.Find( separator );

	while ( endIndex != -1 && endIndex < str.Length() ) {
		list.Append( str.Mid( startIndex, endIndex - startIndex ) );
		startIndex = endIndex + separatorLength;
		endIndex = str.Find( separator, false, startIndex );
	}
}

void idSplitStringIntoList( idWStrList& list, const wchar_t* string, const wchar_t* separator ) {
	int separatorLength = idWStr::Length( separator );
	idWStr str( string );

	if ( idWStr::Icmp( str.Mid( str.Length() - separatorLength, separatorLength ).c_str(), separator ) != 0 ) {
		str += separator;
	}

	int startIndex = 0;
	int endIndex = str.Find( separator );

	while ( endIndex != -1 && endIndex < str.Length() ) {
		list.Append( str.Mid( startIndex, endIndex - startIndex ) );
		startIndex = endIndex + separatorLength;
		endIndex = str.Find( separator, false, startIndex );
	}
}

void UI_CollapseColors( idStr& text ) {
	int colorBegin = -1;
	int lastColor = -1;
	for ( int i = 0; i < text.Length(); i++ ) {
		while ( i < text.Length() && idStr::IsColor( text.c_str() + i ) ) {
			if ( colorBegin == -1 ) {
				colorBegin = i;
			}
			lastColor = i;
			i += 2;
		}
		if ( colorBegin != -1 && lastColor != colorBegin ) {
			UI_EraseRange( text, colorBegin, lastColor - colorBegin );
			i -= lastColor - colorBegin;
		}
		colorBegin = -1;
		lastColor = -1;
	}
}

bool UI_QuerySpeakers( int numSpeakers ) {
	return numSpeakers == 2 || numSpeakers == 6;
}
