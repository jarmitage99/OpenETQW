#include "tools/ja/ja_rprog.h"
#include "renderer/tr_local.h"

class jaDeclScanner {
public:
	const char *	p;
	const char *	end;

					jaDeclScanner( const char *text, int len ) : p( text ), end( text + len ) {}

	void SkipWhite() {
		while ( p < end ) {
			if ( isspace( (byte)*p ) ) {
				p++;
			} else if ( p + 1 < end && p[0] == '/' && p[1] == '/' ) {
				while ( p < end && *p != '\n' ) {
					p++;
				}
			} else if ( p + 1 < end && p[0] == '/' && p[1] == '*' ) {
				p += 2;
				while ( p + 1 < end && !( p[0] == '*' && p[1] == '/' ) ) {
					p++;
				}
				p += 2;
			} else {
				break;
			}
		}
	}
	bool AtEnd() {
		SkipWhite();
		return p >= end;
	}
	idStr Token() {
		SkipWhite();
		idStr t;
		if ( p >= end ) {
			return t;
		}
		if ( *p == '"' ) {
			p++;
			while ( p < end && *p != '"' ) {
				t += *p++;
			}
			p++;
			return t;
		}
		if ( isalnum( (byte)*p ) || *p == '_' || *p == '/' || *p == '.' || *p == '-' || *p == '$' ) {
			while ( p < end && ( isalnum( (byte)*p ) || *p == '_' || *p == '/' || *p == '.' || *p == '-' || *p == '$' ) ) {
				t += *p++;
			}
			return t;
		}
		t += *p++;
		return t;
	}
	idStr Peek() {
		const char *save = p;
		idStr t = Token();
		p = save;
		return t;
	}
	bool CodeBlock( idStr &out ) {
		SkipWhite();
		if ( p + 1 >= end || p[0] != '<' || p[1] != '%' ) {
			return false;
		}
		p += 2;
		const char *start = p;
		while ( p + 1 < end && !( p[0] == '%' && p[1] == '>' ) ) {
			p++;
		}
		out.Clear();
		out.Append( start, p - start );
		p += 2;
		return true;
	}
	void SkipBraced() {
		int depth = 0;
		while ( p < end ) {
			SkipWhite();
			if ( p + 1 < end && p[0] == '<' && p[1] == '%' ) {
				idStr dummy;
				CodeBlock( dummy );
				continue;
			}
			if ( *p == '{' ) {
				depth++;
			} else if ( *p == '}' ) {
				depth--;
				if ( depth == 0 ) {
					p++;
					return;
				}
			}
			p++;
		}
	}
	idStr Line() {
		idStr t;
		while ( p < end && *p != '\n' && *p != '}' ) {
			t += *p++;
		}
		t.StripTrailingWhitespace();
		return t;
	}
};

bool jaRenderProgs::ParseFile( const char *path ) {
	char *buffer;
	int len = fileSystem->ReadFile( path, (void **)&buffer );
	if ( len <= 0 ) {
		return false;
	}
	jaDeclScanner s( buffer, len );
	while ( !s.AtEnd() ) {
		idStr kind = s.Token();
		if ( !kind.Icmp( "renderProgram" ) ) {
			rawProgram_t &rp = raw.Alloc();
			rp.name = s.Token();
			s.Token();
			while ( !s.AtEnd() && s.Peek() != "}" ) {
				idStr t = s.Token();
				if ( t.Icmp( "program" ) ) {
					if ( s.Peek() == "{" ) {
						s.SkipBraced();
					}
					continue;
				}
				idStr which = s.Token();
				idStr type = s.Token();
				if ( !type.Icmp( "reference" ) ) {
					( which.Icmp( "vertex" ) ? rp.fragmentRef : rp.vertexRef ) = s.Token();
					continue;
				}
				s.Token();
				idStr code;
				s.CodeBlock( code );
				s.Token();
				if ( !type.Icmp( "arb" ) ) {
					( which.Icmp( "vertex" ) ? rp.fragment : rp.vertex ) = code;
				}
			}
			s.Token();
		} else if ( !kind.Icmp( "template" ) ) {
			template_t &t = templates.Alloc();
			t.name = s.Token();
			s.Token();
			while ( !s.AtEnd() && s.Peek() != "}" ) {
				idStr k = s.Token();
				if ( !k.Icmp( "parameters" ) ) {
					s.Token();
					while ( !s.AtEnd() && s.Peek() != ">" ) {
						idStr parm = s.Token();
						if ( parm == "," ) {
							continue;
						}
						idStr def;
						if ( s.Peek() == "=" ) {
							s.Token();
							def = s.Token();
						}
						t.parms.Append( parm );
						t.defaults.Append( def );
					}
					s.Token();
				} else if ( !k.Icmp( "text" ) ) {
					s.Token();
					s.CodeBlock( t.text );
					s.Token();
				}
			}
			s.Token();
		} else if ( !kind.Icmp( "blend" ) ) {
			jaBlendDecl &b = blends.Alloc();
			b.name = s.Token();
			b.colorMod = b.heightMap = b.normalMod = b.hasBlendFunc = false;
			b.blendSrc = GL_ONE;
			b.blendDst = GL_ZERO;
			b.numParms = 0;
			s.Token();
			while ( !s.AtEnd() && s.Peek() != "}" ) {
				idStr k = s.Token();
				if ( !k.Icmp( "colorMod" ) ) {
					b.colorMod = true;
				} else if ( !k.Icmp( "heightMap" ) ) {
					b.heightMap = true;
				} else if ( !k.Icmp( "normalMod" ) ) {
					b.normalMod = true;
				} else if ( !k.Icmp( "blend" ) ) {
					s.Token();
					idStr src = s.Token();
					s.Token();
					idStr dst = s.Token();
					s.Token();
					static const struct { const char *name; unsigned int value; } factors[] = {
						{ "GL_ZERO", GL_ZERO }, { "GL_ONE", GL_ONE }, { "GL_SRC_ALPHA", GL_SRC_ALPHA }, { "GL_ONE_MINUS_SRC_ALPHA", GL_ONE_MINUS_SRC_ALPHA },
						{ "GL_DST_COLOR", GL_DST_COLOR }, { "GL_SRC_COLOR", GL_SRC_COLOR }, { "GL_ONE_MINUS_SRC_COLOR", GL_ONE_MINUS_SRC_COLOR },
						{ "GL_DST_ALPHA", GL_DST_ALPHA }, { "GL_ONE_MINUS_DST_ALPHA", GL_ONE_MINUS_DST_ALPHA }, { "GL_ONE_MINUS_DST_COLOR", GL_ONE_MINUS_DST_COLOR }
					};
					for ( int i = 0; i < (int)( sizeof( factors ) / sizeof( factors[0] ) ); i++ ) {
						if ( !src.Icmp( factors[i].name ) ) {
							b.blendSrc = factors[i].value;
						}
						if ( !dst.Icmp( factors[i].name ) ) {
							b.blendDst = factors[i].value;
						}
					}
					b.hasBlendFunc = true;
				} else if ( !k.Icmp( "fragmentProgram" ) ) {
					s.Token();
					while ( !s.AtEnd() && s.Peek() != "}" ) {
						idStr f = s.Token();
						if ( !f.Icmp( "program" ) ) {
							b.program = s.Token();
						} else if ( !f.Icmp( "parm" ) && b.numParms < 2 ) {
							const int pi = b.numParms++;
							b.parmIndex[pi] = atoi( s.Token() );
							idStr line = s.Line();
							int depth = 0, n = 0;
							idStr cur;
							for ( int i = 0; i < line.Length() && n < 4; i++ ) {
								char c = line[i];
								if ( c == '(' ) {
									depth++;
								} else if ( c == ')' ) {
									depth--;
								}
								if ( c == ',' && depth == 0 ) {
									b.parmExprs[pi][n++] = cur;
									cur.Clear();
								} else {
									cur += c;
								}
							}
							if ( n < 4 ) {
								b.parmExprs[pi][n] = cur;
							}
						}
					}
					s.Token();
				}
			}
			s.Token();
		} else if ( s.Peek() == "{" || !kind.Icmp( "renderBinding" ) ) {
			while ( !s.AtEnd() && s.Peek() != "{" ) {
				s.Token();
			}
			s.SkipBraced();
		}
	}
	fileSystem->FreeFile( buffer );
	return true;
}

bool jaRenderProgs::LoadMegaGen() {
	const char *dirs[] = { "renderprogs/tools/megagen", "renderprogs/tools/megastamp" };
	for ( int d = 0; d < 2; d++ ) {
		idFileList *files = fileSystem->ListFiles( dirs[d], ".rprog", true );
		for ( int i = 0; i < files->GetNumFiles(); i++ ) {
			ParseFile( va( "%s/%s", dirs[d], files->GetFile( i ) ) );
		}
		fileSystem->FreeFileList( files );
	}
	idFileList *files = fileSystem->ListFiles( "megagen/blends", ".blend", true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		ParseFile( va( "megagen/blends/%s", files->GetFile( i ) ) );
	}
	fileSystem->FreeFileList( files );
	JA_Printf( "ja: %d render programs, %d templates, %d blends\n", raw.Num(), templates.Num(), blends.Num() );
	return raw.Num() > 0;
}

idStr jaRenderProgs::ExpandTemplates( const char *text, int depth ) {
	idStr src = text;
	if ( depth > 8 ) {
		return src;
	}
	idStr out;
	int pos = 0;
	while ( true ) {
		int at = src.Find( "useTemplate", true, pos );
		if ( at < 0 ) {
			out += src.c_str() + pos;
			break;
		}
		out.Append( src.c_str() + pos, at - pos );
		jaDeclScanner s( src.c_str() + at + 11, src.Length() - at - 11 );
		idStr name = s.Token();
		idStrList args;
		if ( s.Peek() == "<" ) {
			s.Token();
			idStr cur;
			while ( !s.AtEnd() && s.Peek() != ">" ) {
				idStr t = s.Token();
				if ( t == "," ) {
					args.Append( cur );
					cur.Clear();
				} else {
					cur += t;
				}
			}
			if ( cur.Length() ) {
				args.Append( cur );
			}
			s.Token();
		}
		pos = s.p - src.c_str();
		const template_t *t = NULL;
		for ( int i = 0; i < templates.Num(); i++ ) {
			if ( !templates[i].name.Icmp( name ) ) {
				t = &templates[i];
				break;
			}
		}
		if ( !t ) {
			JA_Warning( "ja: unknown template %s", name.c_str() );
			continue;
		}
		idStr body = t->text;
		for ( int i = 0; i < t->parms.Num(); i++ ) {
			body.Replace( t->parms[i], i < args.Num() ? args[i] : t->defaults[i] );
		}
		out += ExpandTemplates( body, depth + 1 );
	}
	return out;
}

idStr jaRenderProgs::Preprocess( const char *text, bool vertex, idStrList &defines, int depth ) {
	idStr expanded = ExpandTemplates( text, 0 );
	idStr out;
	idList<bool> active;
	idList<bool> taken;
	idStrList lines;
	idStr line;
	for ( const char *c = expanded.c_str(); ; c++ ) {
		if ( *c == '\n' || !*c ) {
			lines.Append( line );
			line.Clear();
			if ( !*c ) {
				break;
			}
		} else {
			line += *c;
		}
	}
	for ( int i = 0; i < lines.Num(); i++ ) {
		idStr l = lines[i];
		idStr t = l;
		t.StripLeading( ' ' );
		t.StripLeading( '\t' );
		const bool on = active.Num() == 0 || active[ active.Num() - 1 ];
		if ( !t.Icmpn( "$define", 7 ) ) {
			if ( on ) {
				idStr name = t.c_str() + 7;
				name.Strip( ' ' );
				name.Strip( '\t' );
				name.StripTrailingWhitespace();
				defines.Append( name );
			}
			out += "\n";
			continue;
		}
		if ( !t.Icmpn( "$ifdef", 6 ) || !t.Icmpn( "$ifndef", 7 ) ) {
			bool neg = !t.Icmpn( "$ifndef", 7 );
			idStr name = t.c_str() + ( neg ? 7 : 6 );
			name.Strip( ' ' );
			name.Strip( '\t' );
			name.StripTrailingWhitespace();
			bool defined = defines.FindIndex( name ) >= 0;
			bool cond = neg ? !defined : defined;
			active.Append( on && cond );
			taken.Append( cond );
			out += "\n";
			continue;
		}
		if ( !t.Icmpn( "$else", 5 ) ) {
			if ( active.Num() ) {
				bool parentOn = active.Num() < 2 || active[ active.Num() - 2 ];
				active[ active.Num() - 1 ] = parentOn && !taken[ taken.Num() - 1 ];
			}
			out += "\n";
			continue;
		}
		if ( !t.Icmpn( "$endif", 6 ) ) {
			if ( active.Num() ) {
				active.RemoveIndex( active.Num() - 1 );
				taken.RemoveIndex( taken.Num() - 1 );
			}
			out += "\n";
			continue;
		}
		if ( !on ) {
			out += "\n";
			continue;
		}
		if ( !t.Icmpn( "$include", 8 ) ) {
			idStr file = t.c_str() + 8;
			file.Strip( ' ' );
			file.Strip( '\t' );
			file.StripTrailingWhitespace();
			file.Strip( '"' );
			char *buffer;
			int len = fileSystem->ReadFile( va( "renderprogs/%s", file.c_str() ), (void **)&buffer );
			if ( len > 0 && depth < 8 ) {
				idStr inc;
				inc.Append( buffer, len );
				fileSystem->FreeFile( buffer );
				out += Preprocess( inc, vertex, defines, depth + 1 );
			} else {
				JA_Warning( "ja: couldn't include %s", file.c_str() );
			}
			out += "\n";
			continue;
		}
		if ( vertex && t.Icmpn( "OPTION", 6 ) == 0 && l.Find( "ARB_position_invariant" ) >= 0 ) {
			out += "PARAM  __mvp[4]={state.matrix.mvp};\n"
				"DP4 result.position.x, __mvp[0], vertex.position;\n"
				"DP4 result.position.y, __mvp[1], vertex.position;\n"
				"DP4 result.position.z, __mvp[2], vertex.position;\n"
				"DP4 result.position.w, __mvp[3], vertex.position;\n";
			continue;
		}
		l.Replace( "$texCoordAttrib", "vertex.texcoord[0]" );
		out += l;
		out += "\n";
	}
	return out;
}

const jaRenderProgram *jaRenderProgs::FindProgram( const char *name ) {
	for ( int i = 0; i < programs.Num(); i++ ) {
		if ( !programs[i]->name.Icmp( name ) ) {
			return programs[i];
		}
	}
	const rawProgram_t *rp = NULL;
	for ( int i = 0; i < raw.Num(); i++ ) {
		if ( !raw[i].name.Icmp( name ) ) {
			rp = &raw[i];
			break;
		}
	}
	if ( !rp ) {
		JA_Warning( "ja: render program %s not found", name );
		return NULL;
	}
	jaRenderProgram *p = new jaRenderProgram;
	p->name = name;
	p->vertexProgram = p->fragmentProgram = 0;
	idStr vtext = rp->vertex, ftext = rp->fragment;
	if ( rp->vertexRef.Length() ) {
		for ( int i = 0; i < raw.Num(); i++ ) {
			if ( !raw[i].name.Icmp( rp->vertexRef ) ) {
				vtext = raw[i].vertex;
			}
		}
	}
	if ( rp->fragmentRef.Length() ) {
		for ( int i = 0; i < raw.Num(); i++ ) {
			if ( !raw[i].name.Icmp( rp->fragmentRef ) ) {
				ftext = raw[i].fragment;
			}
		}
	}
	idStrList defines;
	p->vertexText = "!!ARBvp1.0\n\n" + Preprocess( vtext, true, defines, 0 ) + "\nEND\n";
	defines.Clear();
	p->fragmentText = "!!ARBfp1.0\n\n" + Preprocess( ftext, false, defines, 0 ) + "\nEND\n";
	BindParms( p->vertexText, NULL );
	BindParms( p->fragmentText, p->fragmentParmSlot );
	programs.Append( p );
	return p;
}

void jaRenderProgs::BindParms( idStr &text, int *slotOfParm ) {
	int slots[JA_MAX_BLEND_PARMS];
	int numSlots = 0;
	for ( int i = 0; i < JA_MAX_BLEND_PARMS; i++ ) {
		slots[i] = -1;
	}
	int at;
	while ( ( at = text.Find( "$blendParm_" ) ) >= 0 ) {
		int e = at + 11;
		while ( e < text.Length() && text[e] >= '0' && text[e] <= '9' ) {
			e++;
		}
		int n = atoi( text.Mid( at + 11, e - at - 11 ) );
		int slot = 0;
		if ( n >= 0 && n < JA_MAX_BLEND_PARMS ) {
			if ( slots[n] < 0 ) {
				slots[n] = numSlots++;
			}
			slot = slots[n];
		}
		text = text.Left( at ) + va( "program.local[%d]", slot ) + text.Right( text.Length() - e );
	}
	if ( slotOfParm ) {
		memcpy( slotOfParm, slots, sizeof( slots ) );
	}
}

const jaBlendDecl *jaRenderProgs::FindBlend( const char *name ) const {
	for ( int i = 0; i < blends.Num(); i++ ) {
		if ( !blends[i].name.Icmp( name ) ) {
			return &blends[i];
		}
	}
	return NULL;
}

static unsigned int JA_CompileARB( GLenum target, const idStr &text, const char *name ) {
	GLuint id;
	qglGenProgramsARB( 1, &id );
	qglBindProgramARB( target, id );
	qglGetError();
	qglProgramStringARB( target, GL_PROGRAM_FORMAT_ASCII_ARB, text.Length(), text.c_str() );
	if ( qglGetError() != GL_NO_ERROR ) {
		GLint pos;
		qglGetIntegerv( GL_PROGRAM_ERROR_POSITION_ARB, &pos );
		JA_Warning( "ja: %s program %s: error at %d: %s", target == GL_VERTEX_PROGRAM_ARB ? "vertex" : "fragment", name, pos,
			(const char *)qglGetString( GL_PROGRAM_ERROR_STRING_ARB ) );
	}
	return id;
}

bool jaRenderProgs::Bind( const jaRenderProgram *prog ) {
	if ( !prog ) {
		return false;
	}
	jaRenderProgram *p = const_cast<jaRenderProgram *>( prog );
	if ( !p->vertexProgram ) {
		p->vertexProgram = JA_CompileARB( GL_VERTEX_PROGRAM_ARB, p->vertexText, p->name );
		p->fragmentProgram = JA_CompileARB( GL_FRAGMENT_PROGRAM_ARB, p->fragmentText, p->name );
	}
	qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, p->vertexProgram );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, p->fragmentProgram );
	return true;
}

typedef void ( APIENTRY *jaDeleteProgramsARB_t )( GLsizei, const GLuint * );

void jaRenderProgs::FreeGL() {
	static jaDeleteProgramsARB_t deletePrograms = (jaDeleteProgramsARB_t)GLimp_ExtensionPointer( "glDeleteProgramsARB" );
	for ( int i = 0; i < programs.Num(); i++ ) {
		if ( programs[i]->vertexProgram ) {
			if ( deletePrograms ) {
				deletePrograms( 1, &programs[i]->vertexProgram );
				deletePrograms( 1, &programs[i]->fragmentProgram );
			}
			programs[i]->vertexProgram = programs[i]->fragmentProgram = 0;
		}
	}
}

static float JA_EvalSum( const char *&p, const float *parms );

static void JA_SkipSpace( const char *&p ) {
	while ( *p == ' ' || *p == '\t' ) {
		p++;
	}
}

static float JA_EvalAtom( const char *&p, const float *parms ) {
	JA_SkipSpace( p );
	if ( *p == '(' ) {
		p++;
		float v = JA_EvalSum( p, parms );
		JA_SkipSpace( p );
		if ( *p == ')' ) {
			p++;
		}
		return v;
	}
	if ( *p == '-' ) {
		p++;
		return -JA_EvalAtom( p, parms );
	}
	if ( !idStr::Icmpn( p, "parm", 4 ) && p[4] >= '0' && p[4] <= '3' ) {
		int i = p[4] - '0';
		p += 5;
		return parms[i];
	}
	char *e;
	float v = (float)strtod( p, &e );
	p = e;
	return v;
}

static float JA_EvalProduct( const char *&p, const float *parms ) {
	float v = JA_EvalAtom( p, parms );
	while ( true ) {
		JA_SkipSpace( p );
		if ( *p == '*' ) {
			p++;
			v *= JA_EvalAtom( p, parms );
		} else if ( *p == '/' ) {
			p++;
			v /= JA_EvalAtom( p, parms );
		} else {
			return v;
		}
	}
}

static float JA_EvalSum( const char *&p, const float *parms ) {
	float v = JA_EvalProduct( p, parms );
	while ( true ) {
		JA_SkipSpace( p );
		if ( *p == '+' ) {
			p++;
			v += JA_EvalProduct( p, parms );
		} else if ( *p == '-' ) {
			p++;
			v -= JA_EvalProduct( p, parms );
		} else {
			return v;
		}
	}
}

float jaRenderProgs::EvalExpression( const char *expr, const float parms[4] ) {
	const char *p = expr;
	return JA_EvalSum( p, parms );
}
