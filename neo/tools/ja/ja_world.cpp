#include "tools/ja/ja_world.h"

float JA_LexFloat( const char *text ) {
	const char *p = text;
	bool negative = false;
	if ( *p == '-' ) {
		negative = true;
		p++;
	}
	double value = 0.0;
	while ( *p && *p != '.' && *p != 'e' && *p != 'E' ) {
		if ( *p < '0' || *p > '9' ) {
			return (float)atof( text );
		}
		value = value * 10.0 + (double)( *p - '0' );
		p++;
	}
	if ( *p == '.' ) {
		p++;
		double m = 0.1f;
		for ( ; *p && *p != 'e' && *p != 'E'; p++ ) {
			value = value + (double)( *p - '0' ) * m;
			m *= 0.1;
		}
	}
	if ( *p == 'e' || *p == 'E' ) {
		p++;
		bool div = false;
		if ( *p == '-' ) {
			div = true;
			p++;
		} else if ( *p == '+' ) {
			p++;
		}
		int pow = 0;
		for ( ; *p; p++ ) {
			pow = pow * 10 + ( *p - '0' );
		}
		double m = 1.0;
		for ( int i = 0; i < pow; i++ ) {
			m *= 10.0;
		}
		value = div ? value / m : value * m;
	}
	float f = (float)value;
	return negative ? -f : f;
}

static bool JA_ReadLexFloats( const jaStatement *s, int *pos, float *out, int n ) {
	int got = 0;
	while ( got < n && *pos < s->tokens.Num() ) {
		const idToken &t = s->tokens[ (*pos)++ ];
		if ( t.type == TT_PUNCTUATION && ( t == "(" || t == ")" ) ) {
			continue;
		}
		out[ got++ ] = JA_LexFloat( t.c_str() );
	}
	while ( *pos < s->tokens.Num() && s->tokens[ *pos ].type == TT_PUNCTUATION && s->tokens[ *pos ] == ")" ) {
		(*pos)++;
	}
	return got == n;
}

static bool JA_GetLexVec( const jaStatement *body, const char *keyword, float *out, int n ) {
	const jaStatement *s = body->Find( keyword );
	if ( !s ) {
		return false;
	}
	int pos = 1;
	return JA_ReadLexFloats( s, &pos, out, n );
}

static void JA_ReadRawDict( const jaStatement *block, idStrList &keys, idStrList &values ) {
	for ( int i = 0; i < block->block.Num(); i++ ) {
		const jaStatement *s = block->block[i];
		if ( s->NumTokens() < 2 ) {
			continue;
		}
		idStr v;
		if ( s->NumTokens() == 2 ) {
			v = s->Token( 1 );
		} else {
			for ( int j = 1; j < s->NumTokens(); j++ ) {
				if ( s->tokens[j] == "(" || s->tokens[j] == ")" ) {
					continue;
				}
				if ( v.Length() ) {
					v += " ";
				}
				v += s->tokens[j];
			}
		}
		int k;
		for ( k = 0; k < keys.Num(); k++ ) {
			if ( !keys[k].Icmp( s->Token( 0 ) ) ) {
				break;
			}
		}
		if ( k < keys.Num() ) {
			values[k] = v;
		} else {
			keys.Append( s->Token( 0 ) );
			values.Append( v );
		}
	}
}

static bool JA_IsObjectKind( const char *t ) {
	return t[0] == 's' && t[1] == 'd' && t[2] >= 'A' && t[2] <= 'Z';
}

void JA_ReadObjects( const jaStatement &block, idList<jaObject> &objects ) {
	for ( int i = 0; i < block.block.Num(); i++ ) {
		const jaStatement *s = block.block[i];
		if ( !s->NumTokens() || !JA_IsObjectKind( s->Token( 0 ) ) ) {
			continue;
		}
		jaObject &o = objects.Alloc();
		o.kind = s->Token( 0 );
		o.name = s->Token( 1 );
		if ( s->hasBlock ) {
			o.body = s;
			continue;
		}
		while ( i + 1 < block.block.Num() ) {
			const jaStatement *m = block.block[i + 1];
			if ( m->Is( "groups" ) ) {
				for ( int j = 0; j < m->block.Num(); j++ ) {
					o.groups.Append( m->block[j]->Token( 0 ) );
				}
			} else if ( m->Is( "hidden" ) ) {
				o.hidden = true;
			} else if ( m->Is( "flags" ) ) {
				o.flags = atoi( m->Token( 1 ) );
			} else if ( !m->NumTokens() && m->hasBlock ) {
				o.body = m;
				i++;
				break;
			} else {
				break;
			}
			i++;
		}
	}
}

void jaTransform::Read( const jaStatement *body ) {
	const jaStatement *t = body ? body->Find( "sdTransform" ) : NULL;
	if ( !t ) {
		return;
	}
	float v[9];
	if ( JA_GetLexVec( t, "translation", v, 3 ) ) {
		origin.Set( v[0], v[1], v[2] );
		hasTranslation = true;
	}
	if ( JA_GetLexVec( t, "rotation", v, 9 ) ) {
		axis = idMat3( v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8] );
		hasRotation = true;
	}
}

static void JA_ReadBrush( const jaStatement *body, jaPrimitive &p ) {
	const jaStatement *d = body->Find( "sdDictionary" );
	if ( d ) {
		d->ReadDict( p.dict );
	}
	const jaStatement *faces = body->Find( "faces" );
	if ( !faces ) {
		return;
	}
	for ( int i = 0; i < faces->block.Num(); i++ ) {
		const jaStatement *f = faces->block[i];
		int pos;
		if ( f->Is( "plane" ) ) {
			pos = 1;
		} else if ( f->NumTokens() && f->tokens[0].type == TT_PUNCTUATION && f->tokens[0] == "(" ) {
			pos = 0;
		} else {
			continue;
		}
		jaBrushFace &face = p.faces.Alloc();
		memset( face.texMatrix, 0, sizeof( face.texMatrix ) );
		memset( face.texBounds, 0, sizeof( face.texBounds ) );
		float v[6];
		JA_ReadLexFloats( f, &pos, v, 4 );
		face.plane.SetNormal( idVec3( v[0], v[1], v[2] ) );
		face.plane[3] = v[3];
		if ( pos < f->NumTokens() && f->tokens[ pos ].type == TT_PUNCTUATION && f->tokens[ pos ] == "(" ) {
			JA_ReadLexFloats( f, &pos, &face.texMatrix[0][0], 6 );
		}
		while ( pos < f->NumTokens() ) {
			const idToken &t = f->tokens[ pos ];
			if ( !t.Icmp( "matrix" ) ) {
				pos++;
				JA_ReadLexFloats( f, &pos, &face.texMatrix[0][0], 6 );
			} else if ( !t.Icmp( "texBounds" ) ) {
				pos++;
				JA_ReadLexFloats( f, &pos, &face.texBounds[0][0], 4 );
			} else if ( t.type == TT_STRING ) {
				face.material = t;
				pos++;
			} else {
				pos++;
			}
		}
	}
}

static void JA_ReadPatch( const jaStatement *body, jaPrimitive &p ) {
	jaPatch *patch = p.patch = new jaPatch;
	const jaStatement *d = body->Find( "sdDictionary" );
	if ( d ) {
		d->ReadDict( patch->dict );
	}
	patch->transform.Read( body );
	patch->allowThicken = body->GetBool( "allowThicken" );
	patch->allowCap = body->GetBool( "allowCap" );
	patch->thickenAllEdges = body->GetBool( "thickenAllEdges" );
	patch->useExplicitSubdivisions = body->GetBool( "useExplicitSubdivisions" );
	float v[6];
	patch->explicitSubdivisions[0] = patch->explicitSubdivisions[1] = 0;
	if ( body->GetVec( "explicitSubdivisions", v, 2 ) ) {
		patch->explicitSubdivisions[0] = (int)v[0];
		patch->explicitSubdivisions[1] = (int)v[1];
	}
	memset( patch->texMatrix, 0, sizeof( patch->texMatrix ) );
	memset( patch->texBounds, 0, sizeof( patch->texBounds ) );
	JA_GetLexVec( body, "texMatrix", &patch->texMatrix[0][0], 6 );
	JA_GetLexVec( body, "texBounds", &patch->texBounds[0][0], 4 );
	patch->material = body->GetString( "material" );
	patch->width = patch->height = 0;
	const jaStatement *cp = body->Find( "controlPoints" );
	if ( cp ) {
		int pos = 1;
		if ( cp->ReadFloats( &pos, v, 2 ) ) {
			patch->width = (int)v[0];
			patch->height = (int)v[1];
		}
	}
	if ( !cp || patch->width <= 0 || patch->height <= 0 ) {
		return;
	}
	idList<float> nums;
	for ( int i = 0; i < cp->block.Num(); i++ ) {
		const jaStatement *s = cp->block[i];
		for ( int j = 0; j < s->NumTokens(); j++ ) {
			if ( s->tokens[j].type == TT_NUMBER ) {
				nums.Append( JA_LexFloat( s->tokens[j].c_str() ) );
			}
		}
	}
	int n = patch->width * patch->height;
	if ( nums.Num() != n * 5 ) {
		JA_Warning( "ja: patch '%s': %d control point numbers, expected %d", p.object.name.c_str(), nums.Num(), n * 5 );
		return;
	}
	patch->verts.SetNum( n );
	for ( int i = 0; i < n; i++ ) {
		idDrawVert &dv = patch->verts[i];
		dv.Clear();
		dv.xyz.Set( nums[i * 5 + 0], nums[i * 5 + 1], nums[i * 5 + 2] );
		dv.st.Set( nums[i * 5 + 3], nums[i * 5 + 4] );
	}
}

jaWorldEntity::~jaWorldEntity() {
	for ( int i = 0; i < primitives.Num(); i++ ) {
		delete primitives[i]->patch;
	}
	primitives.DeleteContents( true );
}

jaWorld::~jaWorld() {
	entities.DeleteContents( true );
}

const jaWorldGroup *jaWorld::FindGroup( const char *name ) const {
	for ( int i = 0; i < groups.Num(); i++ ) {
		if ( !groups[i].object.name.Icmp( name ) ) {
			return &groups[i];
		}
	}
	return NULL;
}

bool jaWorld::Load( const char *path ) {
	fileName = path;
	if ( !document.LoadFile( path ) ) {
		return false;
	}
	const jaStatement *file = NULL;
	for ( int i = 0; i < document.root.block.Num(); i++ ) {
		if ( document.root.block[i]->Is( "sdWorldFile" ) ) {
			file = document.root.block[i];
			break;
		}
	}
	if ( !file || !file->hasBlock ) {
		JA_Warning( "ja: %s is not an sdWorldFile", path );
		return false;
	}
	version = atoi( file->Token( 2 ) );
	if ( version != 5 ) {
		JA_Warning( "ja: %s: sdWorldFile version %d (expected 5)", path, version );
	}

	const jaStatement *d = file->Find( "sdDictionary" );
	if ( d ) {
		d->ReadDict( settings );
	}

	const jaStatement *meta = file->Find( "meta" );
	if ( meta ) {
		idList<jaObject> objs;
		JA_ReadObjects( *meta, objs );
		for ( int i = 0; i < objs.Num(); i++ ) {
			jaWorldGroup &g = groups.Alloc();
			g.object = objs[i];
			g.state = 0;
			if ( objs[i].body ) {
				g.state = objs[i].body->GetInt( "state" );
				const jaStatement *pt = objs[i].body->Find( "propertyTable" );
				if ( pt ) {
					pt->ReadDict( g.properties );
				}
				const jaStatement *lv = objs[i].body->Find( "levels" );
				if ( lv ) {
					for ( int j = 0; j < lv->block.Num(); j++ ) {
						g.levels.Append( lv->block[j]->Token( 0 ) );
					}
				}
			}
		}
	}

	const jaStatement *holders = file->Find( "primitiveHolders" );
	if ( holders ) {
		idList<jaObject> objs;
		JA_ReadObjects( *holders, objs );
		for ( int i = 0; i < objs.Num(); i++ ) {
			const jaObject &o = objs[i];
			if ( !o.kind.Icmp( "sdPrimitiveEntity" ) ) {
				jaWorldEntity *e = new jaWorldEntity;
				entities.Append( e );
				e->object = o;
				if ( !o.body ) {
					continue;
				}
				e->classname = o.body->GetString( "classname" );
				const jaStatement *dict = o.body->Find( "sdDictionary" );
				if ( dict ) {
					dict->ReadDict( e->dict );
					JA_ReadRawDict( dict, e->keys, e->values );
				}
				e->hasTransform = o.body->Find( "sdTransform" ) != NULL;
				e->transform.Read( o.body );
				const jaStatement *prims = o.body->Find( "primitives" );
				if ( prims ) {
					idList<jaObject> pobjs;
					JA_ReadObjects( *prims, pobjs );
					for ( int j = 0; j < pobjs.Num(); j++ ) {
						jaPrimitive *p = new jaPrimitive;
						e->primitives.Append( p );
						p->object = pobjs[j];
						if ( !p->object.body ) {
							continue;
						}
						p->transform.Read( p->object.body );
						if ( !p->object.kind.Icmp( "sdPrimitiveBrush" ) ) {
							JA_ReadBrush( p->object.body, *p );
						} else if ( !p->object.kind.Icmp( "sdPrimitivePatch" ) ) {
							JA_ReadPatch( p->object.body, *p );
						} else {
							JA_Warning( "ja: %s: unknown primitive %s", path, p->object.kind.c_str() );
						}
					}
				}
			} else if ( !o.kind.Icmp( "sdPrimitiveReference" ) ) {
				jaWorldReference &r = references.Alloc();
				r.object = o;
				r.transform.Read( o.body );
				r.url = o.body ? o.body->GetString( "url" ) : "";
				r.path = r.url;
				if ( !r.path.Icmpn( "filesystem://", 13 ) ) {
					r.path = r.url.c_str() + 13;
				}
			} else if ( !o.kind.Icmp( "sdPrimitiveTerrainFile" ) ) {
				terrainFiles.Append( o.name );
			} else {
				JA_Warning( "ja: %s: unknown primitive holder %s", path, o.kind.c_str() );
			}
		}
	}
	return true;
}
