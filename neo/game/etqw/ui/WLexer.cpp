#include "etqw/ui/UiLib.h"

#define PUNCTABLE

static wpunctuation_t default_punctuations[] = {

	{L">>=",P_RSHIFT_ASSIGN},
	{L"<<=",P_LSHIFT_ASSIGN},

	{L"...",P_PARMS},
	{L"->*",P_POINTER_TO_MEMBER_POINTER},

	{L"##",P_PRECOMPMERGE},

	{L"&&",P_LOGIC_AND},
	{L"||",P_LOGIC_OR},
	{L">=",P_LOGIC_GEQ},
	{L"<=",P_LOGIC_LEQ},
	{L"==",P_LOGIC_EQ},
	{L"!=",P_LOGIC_UNEQ},

	{L"*=",P_MUL_ASSIGN},
	{L"/=",P_DIV_ASSIGN},
	{L"%=",P_MOD_ASSIGN},
	{L"+=",P_ADD_ASSIGN},
	{L"-=",P_SUB_ASSIGN},
	{L"++",P_INC},
	{L"--",P_DEC},

	{L"&=",P_BIN_AND_ASSIGN},
	{L"|=",P_BIN_OR_ASSIGN},
	{L"^=",P_BIN_XOR_ASSIGN},
	{L">>",P_RSHIFT},
	{L"<<",P_LSHIFT},

	{L"->",P_MEMBER_SELECTION_POINTER},
	{L"::",P_SCOPE_RESOLUTION},
	{L".*",P_POINTER_TO_MEMBER_OBJECT},

	{L"*",P_MUL},
	{L"/",P_DIV},
	{L"%",P_MOD},
	{L"+",P_ADD},
	{L"-",P_SUB},
	{L"=",P_ASSIGN},

	{L"&",P_BIN_AND},
	{L"|",P_BIN_OR},
	{L"^",P_BIN_XOR},
	{L"~",P_BIN_NOT},

	{L"!",P_LOGIC_NOT},
	{L">",P_LOGIC_GREATER},
	{L"<",P_LOGIC_LESS},

	{L".",P_MEMBER_SELECTION_OBJECT},

	{L",",P_COMMA},
	{L";",P_SEMICOLON},

	{L":",P_COLON},

	{L"?",P_QUESTIONMARK},

	{L"(",P_PARENTHESESOPEN},
	{L")",P_PARENTHESESCLOSE},
	{L"{",P_BRACEOPEN},
	{L"}",P_BRACECLOSE},
	{L"[",P_SQBRACKETOPEN},
	{L"]",P_SQBRACKETCLOSE},

	{L"\\",P_BACKSLASH},

	{L"#",P_PRECOMP},
	{L"$",P_DOLLAR},
	{NULL, 0}
};

static int default_punctuationtable[ 256 ];
static int default_nextpunctuation[ sizeof( default_punctuations ) / sizeof( wpunctuation_t ) ];
static bool default_setup;

void idWLexer::CreatePunctuationTable( const wpunctuation_t* punctuations ) {
	int i, n, lastp;
	const wpunctuation_t *p, *newp;

	if ( punctuations == default_punctuations ) {
		punctuationtable = default_punctuationtable;
		nextpunctuation = default_nextpunctuation;
		if ( default_setup ) {
			return;
		}
		default_setup = true;
		i = sizeof( default_punctuations ) / sizeof( punctuation_t );
	}
	else {
		if ( !punctuationtable || punctuationtable == default_punctuationtable ) {
			punctuationtable = (int *) Mem_Alloc( 256 * sizeof( int ) );
		}
		if ( nextpunctuation && nextpunctuation != default_nextpunctuation ) {
			Mem_Free( nextpunctuation );
		}
		for (i = 0; punctuations[i].p; i++) {
		}
		nextpunctuation = (int *) Mem_Alloc(i * sizeof(int));
	}
	memset(punctuationtable, 0xFF, 256 * sizeof(int));
	memset(nextpunctuation, 0xFF, i * sizeof(int));

	for (i = 0; punctuations[i].p; i++) {
		newp = &punctuations[i];
		lastp = -1;

		for (n = punctuationtable[(unsigned int) newp->p[0]]; n >= 0; n = nextpunctuation[n] ) {
			p = &punctuations[n];
			if ( idWStr::Length( p->p ) < idWStr::Length( newp->p ) ) {
				nextpunctuation[i] = n;
				if (lastp >= 0) {
					nextpunctuation[lastp] = i;
				}
				else {
					punctuationtable[(unsigned int) newp->p[0]] = i;
				}
				break;
			}
			lastp = n;
		}
		if (n < 0) {
			nextpunctuation[i] = -1;
			if (lastp >= 0) {
				nextpunctuation[lastp] = i;
			}
			else {
				punctuationtable[(unsigned int) newp->p[0]] = i;
			}
		}
	}
}

void idWLexer::Error( const char *str, ... ) {
	char text[MAX_STRING_CHARS];
	va_list ap;

	hadError = true;

	va_start( ap, str );
	vsprintf( text, str, ap );
	va_end( ap );

	idLib::common->Warning( "file %s, line %d: %s", filename.c_str(), line, text );
}

void idWLexer::Warning( const char *str, ... ) {
	char text[4096];
	va_list ap;

	hadWarning = true;

	va_start( ap, str );
	vsprintf( text, str, ap );
	va_end( ap );

	idLib::common->Warning( "file %s, line %d: %s", filename.c_str(), line, text );
}

void idWLexer::SetPunctuations( const wpunctuation_t* p ) {
#ifdef PUNCTABLE
	if ( p != NULL ) {
		CreatePunctuationTable( p );
	} else {
		CreatePunctuationTable( default_punctuations );
	}
#endif
	if ( p != NULL ) {
		punctuations = p;
	} else {
		punctuations = default_punctuations;
	}
}

bool idWLexer::SkipWhiteSpace( bool currentLine ) {
	while ( true ) {

		while ( *script_p <= L' ' ) {
			if ( !*script_p ) {
				return 0;
			}
			if ( *script_p == L'\n' ) {
				line++;
				if ( currentLine ) {
					script_p++;
					return 1;
				}
			}
			script_p++;
		}

		if ( *script_p == L'/' ) {

			if ( *( script_p + 1 ) == L'/' ) {
				script_p++;
				do {
					script_p++;
					if ( *script_p == L'\0' ) {
						return false;
					}
				}
				while ( *script_p != L'\n' );
				line++;
				script_p++;
				if ( currentLine ) {
					return true;
				}
				if ( *script_p == L'\0' ) {
					return false;
				}
				continue;
			}

			else if ( *( script_p + 1 ) == L'*' ) {
				script_p++;
				while ( true ) {
					script_p++;
					if ( *script_p == L'\0' ) {
						return 0;
					}
					if ( *script_p == L'\n' ) {
						line++;
					}
					else if ( *script_p == L'/' ) {
						if ( *( script_p - 1 ) == L'*' ) {
							break;
						}
						if ( *( script_p + 1 ) == L'*' ) {
							Warning( "nested comment" );
						}
					}
				}
				script_p++;
				if ( *script_p == L'\0' ) {
					return false;
				}
				continue;
			}
		}
		break;
	}
	return true;
}

bool idWLexer::ReadEscapeCharacter( wchar_t* ch ) {
	wchar_t c;

	script_p++;

	switch( *script_p ) {
		case L'\\': c = L'\\'; break;
		case L'n': c = L'\n'; break;
		case L'r': c = L'\r'; break;
		case L't': c = L'\t'; break;
		case L'v': c = L'\v'; break;
		case L'b': c = L'\b'; break;
		case L'f': c = L'\f'; break;
		case L'a': c = L'\a'; break;
		case L'\'': c = L'\''; break;
		case L'\"': c = L'\"'; break;
		case L'\?': c = L'\?'; break;
		default:
			Error( "unsupported escape character" );
			return false;
			break;
	}

	script_p++;

	*ch = c;

	return true;
}

bool idWLexer::ReadString( idWToken *token, wchar_t quote ) {
	wchar_t ch;

	if ( quote == L'\"' ) {
		token->type = TT_STRING;
	} else {
		token->type = TT_LITERAL;
	}

	script_p++;

	while ( true ) {

		if ( *script_p == L'\\' ) {
			if ( !ReadEscapeCharacter( &ch ) ) {
				return false;
			}
			token->AppendDirty( ch );
		}

		else if ( *script_p == quote ) {

			script_p++;

			break;
		}
		else {
			if ( *script_p == L'\0' ) {
				Error( "missing trailing quote" );
				return false;
			}
			if ( *script_p == L'\n' ) {
				Error( "newline inside string" );
				return false;
			}
			token->AppendDirty( *script_p++ );
		}
	}
	token->data[token->len] = L'\0';

	if ( token->type == TT_LITERAL ) {
		token->subtype = (*token)[0];
	} else {

		token->subtype = token->Length();
	}
	return true;
}

bool idWLexer::ReadName( idWToken *token ) {
	wchar_t c;

	token->type = TT_NAME;
	do {
		token->AppendDirty( *script_p++ );
		c = *script_p;
	} while ((c >= L'a' && c <= L'z') ||
				(c >= L'A' && c <= L'Z') ||
				(c >= L'0' && c <= L'9') ||
				c == L'_' );
	token->data[token->len] = L'\0';

	token->subtype = token->Length();
	return true;
}

ID_INLINE bool idWLexer::CheckString( const wchar_t *str ) const {
	int i;

	for ( i = 0; str[i]; i++ ) {
		if ( script_p[i] != str[i] ) {
			return false;
		}
	}
	return true;
}

bool idWLexer::ReadNumber( idWToken *token ) {
	int i;
	int dot;
	wchar_t c, c2;

	token->type = TT_NUMBER;
	token->subtype = 0;
	token->intvalue = 0;
	token->floatvalue = 0;

	c = *script_p;
	c2 = *(script_p + 1);

	if ( c == L'0' && c2 != L'.' ) {

		if ( c2 == L'x' || c2 == L'X' ) {
			token->AppendDirty( *script_p++ );
			token->AppendDirty( *script_p++ );
			c = *script_p;
			while((c >= L'0' && c <= L'9') ||
						(c >= L'a' && c <= L'f') ||
						(c >= L'A' && c <= L'F')) {
				token->AppendDirty( c );
				c = *(++script_p);
			}
			token->subtype = TT_HEX | TT_INTEGER;
		}

		else if ( c2 == L'b' || c2 == L'B' ) {
			token->AppendDirty( *script_p++ );
			token->AppendDirty( *script_p++ );
			c = *script_p;
			while( c == L'0' || c == L'1' ) {
				token->AppendDirty( c );
				c = *(++script_p);
			}
			token->subtype = TT_BINARY | TT_INTEGER;
		}

		else {
			token->AppendDirty( *script_p++ );
			c = *script_p;
			while( c >= L'0' && c <= L'7' ) {
				token->AppendDirty( c );
				c = *(++script_p);
			}
			token->subtype = TT_OCTAL | TT_INTEGER;
		}
	}
	else {

		dot = 0;
		while( 1 ) {
			if ( c >= L'0' && c <= L'9' ) {
			} else if ( c == L'.' ) {
				dot++;
			} else {
				break;
			}
			token->AppendDirty( c );
			c = *(++script_p);
		}

		if ( dot == 1 || c == L'e' ) {
			token->subtype = TT_DECIMAL | TT_FLOAT;

			if ( c == L'e' ) {
				c = *(++script_p);
				if ( c == L'-' ) {
					token->AppendDirty( c );
					c = *(++script_p);
				} else if ( c == L'+' ) {
					token->AppendDirty( c );
					c = *(++script_p);
				}
				while( c >= L'0' && c <= L'9' ) {
					token->AppendDirty( c );
					c = *(++script_p);
				}
			}

			else if ( c == L'#' ) {
				token->AppendDirty( c );
				c = *(++script_p);
				if ( CheckString( L"INF" ) ) {
					token->subtype |= TT_INFINITE;
					c2 = 3;
				} else if ( CheckString( L"IND" ) ) {
					token->subtype |= TT_INDEFINITE;
					c2 = 3;
				} else if ( CheckString( L"NAN" ) ) {
					token->subtype |= TT_NAN;
					c2 = 3;
				} else if ( CheckString( L"QNAN" ) ) {
					token->subtype |= TT_NAN;
					c2 = 4;
				} else if ( CheckString( L"SNAN" ) ) {
					token->subtype |= TT_NAN;
					c2 = 4;
				}
				for ( i = 0; i < c2; i++ ) {
					token->AppendDirty( c );
					c = *(++script_p);
				}
				while( c >= L'0' && c <= L'9' ) {
					token->AppendDirty( c );
					c = *(++script_p);
				}
				token->AppendDirty( 0 );
				Error( "parsed %s", token->c_str() );
			}
		}
		else if ( dot > 1 ) {
			Error( "more than one dot in number" );
		}
		else {
			token->subtype = TT_DECIMAL | TT_INTEGER;
		}
	}

	if ( token->subtype & TT_FLOAT ) {
		if ( c > L' ' ) {

			if ( c == L'f' || c == L'F' ) {
				token->subtype |= TT_SINGLE_PRECISION;
				script_p++;
			}

			else if ( c == L'l' || c == L'L' ) {
				token->subtype |= TT_EXTENDED_PRECISION;
				script_p++;
			}

			else {
				token->subtype |= TT_DOUBLE_PRECISION;
			}
		}
		else {
			token->subtype |= TT_DOUBLE_PRECISION;
		}
	}
	else if ( token->subtype & TT_INTEGER ) {
		if ( c > L' ' ) {

			for ( i = 0; i < 2; i++ ) {

				if ( c == L'l' || c == L'L' ) {
					token->subtype |= TT_LONG;
				}

				else if ( c == L'u' || c == L'U' ) {
					token->subtype |= TT_UNSIGNED;
				}
				else {
					break;
				}
				c = *(++script_p);
			}
		}
	}
	token->data[token->len] = L'\0';
	return true;
}

bool idWLexer::ReadPunctuation( idWToken *token ) {
	int l, n, i;
	const wchar_t* p;
	const wpunctuation_t *punc;

	if ( (unsigned int)*(script_p) >= 0xFF ) {
		return false;
	}

#ifdef PUNCTABLE
	for (n = punctuationtable[(unsigned int)*(script_p)]; n >= 0; n = nextpunctuation[n])
	{
		punc = &(punctuations[n]);
#else
	for (n = 0; punctuations[n].p; n++) {
		punc = &punctuations[n];
#endif
		p = punc->p;

		for ( l = 0; p[l] && script_p[l]; l++ ) {
			if ( script_p[l] != p[l] ) {
				break;
			}
		}
		if ( !p[l] ) {

			token->EnsureAlloced( l+1, false );
			for ( i = 0; i <= l; i++ ) {
				token->data[i] = p[i];
			}
			token->len = l;

			script_p += l;
			token->type = TT_PUNCTUATION;

			token->subtype = punc->n;
			return true;
		}
	}
	return false;
}

bool idWLexer::ReadToken( idWToken* token ) {
	wchar_t c;

	if ( !loaded ) {
		idLib::common->Error( "idWLexer::ReadToken: no file loaded" );
		return false;
	}

	lastScript_p = script_p;

	lastline = line;

	token->data[0] = L'\0';
	token->len = 0;

	whiteSpaceStart_p = script_p;
	token->whiteSpaceStart_p = script_p;

	if ( !SkipWhiteSpace( false ) ) {
		return false;
	}

	whiteSpaceEnd_p = script_p;
	token->whiteSpaceEnd_p = script_p;

	token->line = line;

	token->linesCrossed = line - lastline;

	token->flags = 0;

	c = *script_p;

	if ( ( c >= L'0' && c <= L'9' ) ||
			( c == L'.' && ( *(script_p + 1) >= L'0' && *(script_p + 1) <= L'9' ) ) ) {
		if ( !ReadNumber( token ) ) {
			return false;
		}
	}

	else if ( c == L'\"' || c == L'\'' ) {
		if ( !ReadString( token, c ) ) {
			return false;
		}
	}

	else if ( (c >= 'a' && c <= 'z') ||	(c >= 'A' && c <= 'Z') || c == '_' ) {
		if ( !ReadName( token ) ) {
			return 0;
		}
	}

	else if ( !ReadPunctuation( token ) ) {
		Error( "unknown punctuation %lc", c );
		return 0;
	}

	return true;
}

bool idWLexer::ExpectTokenString( const wchar_t* string ) {
	idWToken token;

	if ( !ReadToken( &token ) ) {
		Error( "couldn't find expected '%ls'", string );
		return false;
	}
	if ( token != string ) {
		Error( "expected '%ls' but found '%ls'", string, token.c_str() );
		return false;
	}
	return true;
}

bool idWLexer::LoadMemory( const wchar_t* ptr, int length, const char* name, int startLine ) {
	if ( loaded ) {
		idLib::common->Error( "idWLexer::LoadMemory: another script already loaded" );
		return false;
	}
	filename = name;
	buffer = ptr;
	length = length;

	script_p = buffer;

	lastScript_p = buffer;

	end_p = &(buffer[length]);

	line = startLine;
	lastline = startLine;
	allocated = false;
	loaded = true;

	return true;
}

void idWLexer::FreeSource( void ) {
	if ( allocated ) {
		Mem_Free( (void*)buffer );
		buffer = NULL;
		allocated = false;
	}
	loaded = false;
}

idWLexer::idWLexer( const wchar_t* ptr, int length, const char* name, int startLine ) {
	loaded = false;
	SetPunctuations( NULL );
	allocated = false;
	hadError = false;
	hadWarning = false;
	LoadMemory( ptr, length, name, startLine );
}

idWLexer::~idWLexer( void ) {
	FreeSource();
}
