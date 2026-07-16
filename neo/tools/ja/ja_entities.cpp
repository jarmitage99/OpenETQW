#include "tools/ja/ja_entities.h"
#include "tools/ja/ja_keypool.h"
#include "framework/DeclManager.h"
#include "framework/DeclEntityDef.h"
#include "idlib/bv/Box.h"
#include "idlib/math/Rotation.h"
#include "idlib/math/Matrix.h"
#include "idlib/geometry/Winding.h"
#include "idlib/math/Angles.h"
#include "renderer/Model.h"
#include "renderer/ModelManager.h"

jaKeyPool *jaEntDict::pool = NULL;

idStr JA_FormatFixed( double value, int precision ) {
	char buf[512];
	idStr::snPrintf( buf, sizeof( buf ), "%.170f", value );
	idStr s = buf;
	int dot = s.Find( '.' );
	if ( dot < 0 ) {
		return s;
	}
	bool negative = s[0] == '-';
	idStr intPart = s.Mid( negative ? 1 : 0, dot - ( negative ? 1 : 0 ) );
	idStr frac = s.Right( s.Length() - dot - 1 );
	idStr digits = intPart + frac.Left( precision );
	bool roundUp = frac.Length() > precision && frac[precision] >= '5';
	if ( roundUp ) {
		int i = digits.Length() - 1;
		while ( i >= 0 ) {
			if ( digits[i] == '9' ) {
				digits[i] = '0';
				i--;
			} else {
				digits[i] = digits[i] + 1;
				break;
			}
		}
		if ( i < 0 ) {
			digits.Insert( '1', 0 );
		}
	}
	int intLen = digits.Length() - precision;
	idStr out = negative ? "-" : "";
	out += digits.Left( intLen );
	if ( precision > 0 ) {
		out += ".";
		out += digits.Right( precision );
	}
	return out;
}

idStr JA_FloatArrayString( const float *array, int length, int precision ) {
	idStr out;
	for ( int i = 0; i < length; i++ ) {
		idStr s = JA_FormatFixed( array[i], precision );
		if ( precision > 0 ) {
			int n = s.Length();
			while ( n > 0 && s[n - 1] == '0' ) {
				n--;
			}
			while ( n > 0 && s[n - 1] == '.' ) {
				n--;
			}
			s.CapLength( n );
		}
		if ( i ) {
			out += " ";
		}
		out += s;
	}
	return out;
}

void jaKeyPool::Init() {
	spellings.Clear();
	hash.Free();
	for ( int i = 0; i < (int)( sizeof( JA_STARTUP_KEY_POOL ) / sizeof( JA_STARTUP_KEY_POOL[0] ) ); i++ ) {
		Canon( JA_STARTUP_KEY_POOL[i] );
	}
}

const char *jaKeyPool::Canon( const char *key ) {
	int h = hash.GenerateKey( key, false );
	for ( int i = hash.First( h ); i != -1; i = hash.Next( i ) ) {
		if ( !spellings[i].Icmp( key ) ) {
			return spellings[i].c_str();
		}
	}
	hash.Add( h, spellings.Append( key ) );
	return spellings[ spellings.Num() - 1 ].c_str();
}

int jaEntDict::Find( const char *key ) const {
	for ( int i = 0; i < keys.Num(); i++ ) {
		if ( !keys[i].Icmp( key ) ) {
			return i;
		}
	}
	return -1;
}

const char *jaEntDict::Get( const char *key, const char *def ) const {
	int i = Find( key );
	return i >= 0 ? values[i].c_str() : def;
}

int jaEntDict::GetInt( const char *key, int def ) const {
	int i = Find( key );
	return i >= 0 ? atoi( values[i] ) : def;
}

void jaEntDict::Set( const char *key, const char *value ) {
	int i = Find( key );
	if ( i >= 0 ) {
		values[i] = value;
		return;
	}
	keys.Append( pool ? pool->Canon( key ) : key );
	values.Append( value );
}

void jaEntDict::Delete( const char *key ) {
	int i = Find( key );
	if ( i >= 0 ) {
		keys.RemoveIndex( i );
		values.RemoveIndex( i );
	}
}

void jaEntDict::Copy( const jaEntDict &other ) {
	if ( this == &other ) {
		return;
	}
	for ( int i = 0; i < other.keys.Num(); i++ ) {
		Set( other.keys[i], other.values[i] );
	}
}

static char JA_EditorLower( char c ) {
	if ( ( c >= 'A' && c <= 'Z' ) || ( (unsigned char)c >= 0xc0 && (unsigned char)c <= 0xdf ) ) {
		return c + 0x20;
	}
	return c;
}

static void JA_StripWhitespace( idStr &s ) {
	int a = 0;
	while ( a < s.Length() && (unsigned char)s[a] <= ' ' ) {
		a++;
	}
	if ( a > 0 && a != s.Length() ) {
		s = s.Right( s.Length() - a );
	}
	int n = s.Length();
	while ( n > 0 && (unsigned char)s[n - 1] <= ' ' ) {
		n--;
	}
	s.CapLength( n );
}

static void JA_SplitName( const char *name, idStr &base, int &number ) {
	base = name;
	for ( int i = 0; i < base.Length(); i++ ) {
		base[i] = JA_EditorLower( base[i] );
	}
	number = 0;
	int n = 0;
	while ( n < base.Length() && base[ base.Length() - 1 - n ] >= '0' && base[ base.Length() - 1 - n ] <= '9' ) {
		n++;
	}
	if ( n ) {
		int v;
		if ( sscanf( base.c_str() + base.Length() - n, "%d", &v ) == 1 ) {
			number = v;
		}
		base.CapLength( base.Length() - n );
		JA_StripWhitespace( base );
		int idx = base.Last( '_' );
		if ( idx >= 0 && idx == base.Length() - 1 ) {
			base.CapLength( idx );
		}
	}
	JA_StripWhitespace( base );
}

idStr jaEntityCompiler::nameManager_t::GetUnique( const char *name, bool flag, jaEntDict *renames ) {
	if ( !name[0] ) {
		return "";
	}
	idStr base;
	int number;
	JA_SplitName( name, base, number );
	int h = hash.GenerateKey( base, true );
	int found = -1;
	for ( int i = hash.First( h ); i != -1; i = hash.Next( i ) ) {
		if ( bases[i] == base ) {
			found = i;
			break;
		}
	}
	bool renamed = false;
	int count;
	if ( found < 0 ) {
		count = flag ? 1 : number;
		hash.Add( h, bases.Append( base ) );
		counts.Append( count );
	} else {
		count = counts[found] + 1;
		if ( !flag && count <= number ) {
			count = number;
		}
		counts[found] = count;
		renamed = true;
	}
	idStr result;
	if ( !flag ) {
		result = name;
	} else if ( renamed ) {
		result = va( "%s_%i", base.c_str(), count );
	} else {
		result = base;
	}
	if ( renames && idStr::Cmp( name, result ) ) {
		renames->Set( name, result );
	}
	return result;
}

void jaEntityCompiler::LoadTextDefs() {
	idFileList *files = fileSystem->ListFilesTree( "def", ".def", true );
	for ( int f = 0; f < files->GetNumFiles(); f++ ) {
		idLexer src( LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_ALLOWMULTICHARLITERALS | LEXFL_ALLOWBACKSLASHSTRINGCONCAT | LEXFL_NOFATALERRORS );
		if ( !src.LoadFile( files->GetFile( f ) ) ) {
			continue;
		}
		idToken token, name;
		while ( src.ReadToken( &token ) ) {
			if ( token.Icmp( "entityDef" ) || !src.ReadToken( &name ) || !src.CheckTokenString( "{" ) ) {
				continue;
			}
			idDict *d = new idDict;
			idToken k, v;
			while ( src.ReadToken( &k ) && k != "}" ) {
				if ( !src.ReadToken( &v ) ) {
					break;
				}
				d->Set( k, v );
			}
			d->Set( "classname", name );
			idStr lower = name;
			lower.ToLower();
			textDefs.Set( lower, d );
			textDefNames.Append( name );
		}
	}
	fileSystem->FreeFileList( files );
}

const idDict *jaEntityCompiler::FindDef( const char *classname, idStr &defName, int depth ) {
	idStr lower = classname;
	lower.ToLower();
	idDict **text;
	if ( textDefs.Get( lower, &text ) ) {
		if ( depth < 8 ) {
			const idKeyValue *kv;
			while ( ( kv = (*text)->MatchPrefix( "inherit" ) ) != NULL ) {
				idStr parentName;
				idStr parent = kv->GetValue();
				(*text)->Delete( kv->GetKey() );
				const idDict *pd = FindDef( parent, parentName, depth + 1 );
				if ( pd ) {
					(*text)->SetDefaults( pd );
				}
			}
		}
		defName = (*text)->GetString( "classname", classname );
		return *text;
	}
	const idDeclEntityDef *def = static_cast<const idDeclEntityDef *>( declManager->FindType( DECL_ENTITYDEF, classname, false ) );
	if ( def ) {
		defName = def->GetName();
		return &def->dict;
	}
	return NULL;
}

const jaEntityClass *jaEntityCompiler::ClassForName( const char *classname ) {
	idStr lower = classname;
	lower.ToLower();
	jaEntityClass **found;
	if ( classes.Get( lower, &found ) ) {
		return *found;
	}
	jaEntityClass *c = new jaEntityClass;
	classList.Append( c );
	classes.Set( lower, c );
	c->name = classname;
	c->def = NULL;
	c->unique = false;
	idStr spawn = "sdEntityClass_FixedSize";
	idStr defName;
	const idDict *def = FindDef( classname, defName, 0 );
	if ( def && def->MatchPrefix( "editor_" ) ) {
		c->def = def;
		c->name = defName;
		idStr mins = def->GetString( "editor_mins" );
		spawn = mins.Find( '?' ) >= 0 ? "sdEntityClass" : "sdEntityClass_FixedSize";
		spawn = def->GetString( "editor_spawnclass", spawn );
		c->unique = atoi( def->GetString( "editor_unique", "0" ) ) != 0;
		for ( const idKeyValue *kv = def->MatchPrefix( "compiler_makevalueunique" ); kv; kv = def->MatchPrefix( "compiler_makevalueunique", kv ) ) {
			idStr key = kv->GetKey().c_str() + strlen( "compiler_makevalueunique" );
			JA_StripWhitespace( key );
			key.ToLower();
			if ( key.Length() ) {
				c->makeValueUnique.AddUnique( key );
			}
		}
	}
	static const char *noModelClasses[] = {
		"sdEntityClass_AmbientLight", "sdEntityClass_Atmosphere", "sdEntityClass_BotEntity_FixedSize",
		"sdEntityClass_BotEntity_LocationRemap_Target", "sdEntityClass_BotEntity_Reachability",
		"sdEntityClass_BotEntity_Reachability_Target", "sdEntityClass_Camera", "sdEntityClass_FixedSize",
		"sdEntityClass_Flare", "sdEntityClass_Imposter", "sdEntityClass_Light", "sdEntityClass_Sound",
		"sdEntityClass_Task", NULL
	};
	c->noModel = false;
	for ( int i = 0; noModelClasses[i]; i++ ) {
		if ( !spawn.Icmp( noModelClasses[i] ) ) {
			c->noModel = true;
		}
	}
	c->kind = c->noModel ? jaEntityClass::FIXEDSIZE : jaEntityClass::BASE;
	if ( !spawn.Icmp( "sdEntityClass_Light" ) ) {
		c->kind = jaEntityClass::LIGHT;
	} else if ( !spawn.Icmp( "sdEntityClass_Worldspawn" ) ) {
		c->kind = jaEntityClass::WORLDSPAWN;
	} else if ( !spawn.Icmp( "sdEntityClass_StaticModel" ) ) {
		c->kind = jaEntityClass::STATICMODEL;
	} else if ( !spawn.Icmp( "sdEntityClass_LODEntity" ) ) {
		c->kind = jaEntityClass::LODENTITY;
	} else if ( !spawn.Icmp( "sdEntityClass_Imposter" ) ) {
		c->kind = jaEntityClass::IMPOSTER;
	} else if ( !spawn.Icmp( "sdEntityClass_EnvBounds" ) ) {
		c->kind = jaEntityClass::ENVBOUNDS;
	} else if ( !spawn.Icmpn( "sdEntityClass_BotEntity", 23 ) ) {
		c->kind = jaEntityClass::BOT;
	}
	c->botBox = !spawn.Icmp( "sdEntityClass_BotEntity" ) || !spawn.Icmp( "sdEntityClass_BotEntity_LocationRemap" );
	return c;
}

jaEntityCompiler::jaEntityCompiler() : mainWorld( NULL ), lodModelCount( 0 ), fullCompile( false ), imposterCount( 0 ) {
}

jaEntityCompiler::~jaEntityCompiler() {
	entities.DeleteContents( true );
	outputs.DeleteContents( true );
	spawners.DeleteContents( true );
	bots.DeleteContents( true );
	worlds.DeleteContents( true );
	classList.DeleteContents( true );
	for ( int i = 0; i < textDefs.Num(); i++ ) {
		delete *textDefs.GetIndex( i );
	}
	renameStack.DeleteContents( true );
	valueStack.DeleteContents( true );
	if ( jaEntDict::pool == &pool ) {
		jaEntDict::pool = NULL;
	}
}

void jaEntityCompiler::PoolWorldKeys( const jaWorld *world ) {
	idList<const jaWorldReference *> refs;
	for ( int i = 0; i < world->references.Num(); i++ ) {
		refs.Append( &world->references[i] );
	}
	int r = 0;
	for ( int i = 0; i <= world->entities.Num(); i++ ) {
		int line = i < world->entities.Num() && world->entities[i]->object.body ? world->entities[i]->object.body->line : INT_MAX;
		while ( r < refs.Num() && ( !refs[r]->object.body || refs[r]->object.body->line < line ) ) {
			jaWorld *rw = LoadWorld( refs[r]->path );
			(void)rw;
			r++;
		}
		if ( i < world->entities.Num() ) {
			const jaWorldEntity *e = world->entities[i];
			for ( int k = 0; k < e->keys.Num(); k++ ) {
				pool.Canon( e->keys[k] );
			}
		}
	}
}

jaWorld *jaEntityCompiler::LoadWorld( const char *path ) {
	if ( !path || !path[0] ) {
		return NULL;
	}
	idStr p = path;
	p.BackSlashesToSlashes();
	for ( int i = 0; i < worldPaths.Num(); i++ ) {
		if ( !worldPaths[i].Icmp( p ) ) {
			return worlds[i];
		}
	}
	jaWorld *w = new jaWorld;
	worlds.Append( w );
	worldPaths.Append( p );
	if ( !w->Load( p ) ) {
		JA_Warning( "ja: couldn't load %s", p.c_str() );
		return w;
	}
	PoolWorldKeys( w );
	return w;
}

jaEntDict *jaEntityCompiler::NewOutput() {
	jaEntDict *d = new jaEntDict;
	outputs.Append( d );
	return d;
}

bool jaEntityCompiler::NameExists( const char *name ) const {
	for ( int i = 0; i < outputs.Num(); i++ ) {
		if ( !idStr::Cmp( outputs[i]->Get( "name" ), name ) ) {
			return true;
		}
	}
	return false;
}

jaEntDict *jaEntityCompiler::StackDict( idList<jaEntDict *> &stack, int depth ) {
	while ( stack.Num() <= depth ) {
		stack.Append( new jaEntDict );
	}
	return stack[depth];
}

void jaEntityCompiler::NameStep( const jaCompiledEntity &ce, jaEntDict &dict, int depth ) {
	const jaEntityClass *c = ce.eclass;
	if ( c->kind == jaEntityClass::LODENTITY ) {
		return;
	}
	if ( c->kind == jaEntityClass::WORLDSPAWN ) {
		dict.Set( "name", "worldspawn" );
		dict.Set( "classname", c->name );
		return;
	}
	const idStr &name = ce.source->object.name;
	bool unique = !( atoi( ce.source->dict.GetString( "editor_unique", "0" ) ) || c->unique );
	idStr full = unique ? ce.prefix + name : name;
	bool flag = unique && NameExists( full );
	idStr result = entityNameManager.GetUnique( full, flag, StackDict( renameStack, depth ) );
	if ( idStr::Cmp( name, result ) ) {
		StackDict( renameStack, depth )->Set( name, result );
	}
	if ( idStr::Cmp( full, result ) ) {
		entityNames.Set( result, name );
	}
	dict.Set( "name", result );
	dict.Set( "classname", c->name );
	dict.Delete( "editor_unique" );
}

void jaEntityCompiler::ModelStep( const jaCompiledEntity &ce, jaEntDict &dict ) {
	const jaEntityClass *c = ce.eclass;
	if ( c->kind == jaEntityClass::WORLDSPAWN ) {
		dict.Delete( "model" );
		return;
	}
	if ( c->kind == jaEntityClass::LODENTITY || c->noModel ) {
		return;
	}
	if ( dict.Find( "model" ) >= 0 ) {
		if ( dict.Find( "cm_model" ) < 0 ) {
			idStr model = dict.Get( "model" );
			dict.Set( "cm_model", model );
		}
	} else {
		idStr name = dict.Get( "name" );
		dict.Set( "model", name );
		dict.Set( "cm_model", name );
	}
}

void jaEntityCompiler::TransformStep( const jaCompiledEntity &ce, jaEntDict &dict ) {
	const jaEntityClass *c = ce.eclass;
	if ( c->kind == jaEntityClass::LODENTITY || c->kind == jaEntityClass::WORLDSPAWN ) {
		return;
	}
	const idMat3 &A = axisStack[ axisStack.Num() - 1 ];
	const idVec3 &P = originStack[ originStack.Num() - 1 ];
	const idVec3 &o = ce.source->transform.origin;
	const idMat3 &a = ce.source->transform.axis;
	float w[3];
	for ( int i = 0; i < 3; i++ ) {
		float r = (float)( ( (double)A[0][i] * o.x + (double)A[1][i] * o.y ) + (double)A[2][i] * o.z );
		w[i] = (float)( (double)P[i] + (double)r );
	}
	const char *originKey = c->kind == jaEntityClass::LIGHT ? "light_origin" : "origin";
	const char *rotationKey = c->kind == jaEntityClass::LIGHT ? "light_rotation" : "rotation";
	if ( idMath::Fabs( w[0] ) > 0.001f || idMath::Fabs( w[1] ) > 0.001f || idMath::Fabs( w[2] ) > 0.001f ) {
		dict.Set( originKey, JA_FloatArrayString( w, 3, 2 ) );
	}
	float R[9];
	bool identity = true;
	for ( int r = 0; r < 3; r++ ) {
		for ( int k = 0; k < 3; k++ ) {
			R[r * 3 + k] = (float)( ( (double)a[r][0] * A[0][k] + (double)a[r][1] * A[1][k] ) + (double)a[r][2] * A[2][k] );
			if ( idMath::Fabs( R[r * 3 + k] - ( r == k ? 1.0f : 0.0f ) ) > 0.001f ) {
				identity = false;
			}
		}
	}
	if ( !identity ) {
		dict.Set( rotationKey, JA_FloatArrayString( R, 9, 6 ) );
	}
}

void jaEntityCompiler::EntityBase( const jaCompiledEntity &ce, jaEntDict &dict, int depth ) {
	NameStep( ce, dict, depth );
	ModelStep( ce, dict );
	TransformStep( ce, dict );
	if ( !idStr::Cmp( ce.eclass->name, "func_static" ) && dict.GetInt( "inlineCollisionModel" ) ) {
		dict.Set( "solid", "0" );
		dict.Set( "noClipModel", "1" );
	}
}

void jaEntityCompiler::MakeValuesUnique( const jaCompiledEntity &ce, jaEntDict &dict, int depth ) {
	const jaEntityClass *c = ce.eclass;
	if ( !c->makeValueUnique.Num() ) {
		return;
	}
	jaEntDict *values = StackDict( valueStack, depth );
	for ( int i = 0; i < dict.keys.Num(); i++ ) {
		idStr key = dict.keys[i];
		key.ToLower();
		bool match = false;
		for ( int j = 0; j < c->makeValueUnique.Num(); j++ ) {
			if ( !c->makeValueUnique[j].Icmp( key ) ) {
				match = true;
				break;
			}
		}
		if ( match && values->Find( key ) < 0 ) {
			valueNameManager.GetUnique( dict.values[i], true, values );
		}
	}
}

static void JA_BoxFromPoints( const idVec3 *points, const int numPoints, idVec3 &center, idVec3 &extents, idMat3 &axis ) {
	int i;
	float invNumPoints, sumXX, sumXY, sumXZ, sumYY, sumYZ, sumZZ;
	idVec3 dir;
	idBounds bounds;
	idMatX eigenVectors;
	idVecX eigenValues;

	center = points[0];
	for ( i = 1; i < numPoints; i++ ) {
		center += points[i];
	}
	invNumPoints = 1.0f / numPoints;
	center *= invNumPoints;

	sumXX = 0.0f; sumXY = 0.0f; sumXZ = 0.0f;
	sumYY = 0.0f; sumYZ = 0.0f; sumZZ = 0.0f;
	for ( i = 0; i < numPoints; i++ ) {
		dir = points[i] - center;
		sumXX += dir.x * dir.x;
		sumXY += dir.x * dir.y;
		sumXZ += dir.x * dir.z;
		sumYY += dir.y * dir.y;
		sumYZ += dir.y * dir.z;
		sumZZ += dir.z * dir.z;
	}
	sumXX *= invNumPoints;
	sumXY *= invNumPoints;
	sumXZ *= invNumPoints;
	sumYY *= invNumPoints;
	sumYZ *= invNumPoints;
	sumZZ *= invNumPoints;

	eigenValues.SetData( 3, VECX_ALLOCA( 3 ) );
	eigenVectors.SetData( 3, 3, MATX_ALLOCA( 3 * 3 ) );

	eigenVectors[0][0] = sumXX;
	eigenVectors[0][1] = sumXY;
	eigenVectors[0][2] = sumXZ;
	eigenVectors[1][0] = sumXY;
	eigenVectors[1][1] = sumYY;
	eigenVectors[1][2] = sumYZ;
	eigenVectors[2][0] = sumXZ;
	eigenVectors[2][1] = sumYZ;
	eigenVectors[2][2] = sumZZ;
	eigenVectors.Eigen_SolveSymmetric( eigenValues );
	eigenVectors.Eigen_SortIncreasing( eigenValues );

	axis[1][0] = eigenVectors[0][1];
	axis[1][1] = eigenVectors[1][1];
	axis[1][2] = eigenVectors[2][1];

	axis[2][0] = eigenVectors[0][2];
	axis[2][1] = eigenVectors[1][2];
	axis[2][2] = eigenVectors[2][2];

	axis[0].Cross( axis[1], axis[2] );

	const float epsilon = 0.1f;
	int rotationAxis = -1;
	if ( idMath::Fabs( eigenValues[0] - eigenValues[1] ) < epsilon ) {
		rotationAxis = 2;
	} else if ( idMath::Fabs( eigenValues[0] - eigenValues[2] ) < epsilon ) {
		rotationAxis = 1;
	} else if ( idMath::Fabs( eigenValues[1] - eigenValues[2] ) < epsilon ) {
		rotationAxis = 0;
	}
	if ( rotationAxis >= 0 ) {
		idRotation rot;
		rot.SetVec( axis[rotationAxis] );
		bounds.Clear();
		for ( i = 0; i < numPoints; i++ ) {
			bounds.AddPoint( idVec3( points[i] * axis[0], points[i] * axis[1], points[i] * axis[2] ) );
		}
		float bestVolume = bounds.GetVolume();
		float bestAngle = 0.0f;
		float angleStep = 30.0f;
		for ( int iteration = 0; iteration < 8; iteration++ ) {
			float startAngle = bestAngle;
			for ( int a = -1; a <= 1; a += 2 ) {
				rot.SetAngle( startAngle + ( a * angleStep ) );
				idMat3 a2 = axis * rot.ToMat3();
				bounds.Clear();
				for ( i = 0; i < numPoints; i++ ) {
					bounds.AddPoint( idVec3( points[i] * a2[0], points[i] * a2[1], points[i] * a2[2] ) );
				}
				float volume = bounds.GetVolume();
				if ( volume < bestVolume ) {
					bestVolume = volume;
					bestAngle = rot.GetAngle();
				}
			}
			angleStep *= 0.5f;
		}
		rot.SetAngle( bestAngle );
		axis *= rot.ToMat3();
	}

	bounds.Clear();
	for ( i = 0; i < numPoints; i++ ) {
		bounds.AddPoint( idVec3( points[i] * axis[0], points[i] * axis[1], points[i] * axis[2] ) );
	}

	center = ( bounds[0] + bounds[1] ) * 0.5f;
	extents = bounds[1] - center;
	center *= axis;
}

void jaEntityCompiler::BotBox( const jaCompiledEntity &ce, jaEntDict &dict ) {
	idList<idVec3> points;
	const jaWorldEntity *e = ce.source;
	for ( int p = 0; p < e->primitives.Num(); p++ ) {
		const jaPrimitive &prim = *e->primitives[p];
		if ( prim.patch ) {
			continue;
		}
		for ( int f = 0; f < prim.faces.Num(); f++ ) {
			idWinding w;
			w.BaseForPlane( -prim.faces[f].plane );
			for ( int g = 0; g < prim.faces.Num() && w.GetNumPoints(); g++ ) {
				if ( g != f ) {
					w.ClipInPlace( -prim.faces[g].plane, 0.0f );
				}
			}
			for ( int i = 0; i < w.GetNumPoints(); i++ ) {
				idVec3 v = prim.transform.Apply( w[i].ToVec3() );
				v = e->transform.Apply( v );
				v = ce.refOrigin + v * ce.refAxis;
				bool dup = false;
				for ( int k = 0; k < points.Num() && !dup; k++ ) {
					dup = points[k].Compare( v, 0.01f );
				}
				if ( !dup ) {
					points.Append( v );
				}
			}
		}
	}
	idVec3 center, extents;
	idMat3 axis;
	JA_BoxFromPoints( points.Ptr(), points.Num(), center, extents, axis );
	dict.Set( "box_center", JA_FloatArrayString( center.ToFloatPtr(), 3, 2 ) );
	dict.Set( "box_extents", JA_FloatArrayString( extents.ToFloatPtr(), 3, 2 ) );
	idAngles angles = axis.ToAngles();
	dict.Set( "box_angles", JA_FloatArrayString( angles.ToFloatPtr(), 3, 2 ) );
	dict.Delete( "origin" );
}

void jaEntityCompiler::AddImposter( const jaEntDict &dict, const jaEntityClass *c, int levelMaxVisDist, bool fade, const idVec3 &fadeOrigin ) {
	if ( !imposterEntity.Num() ) {
		imposterEntity.Set( "classname", "misc_imposter_spawner" );
	}
	const int n = imposterCount++;
	imposterEntity.Set( va( "imposter%i", n ), dict.Get( "imposter" ) );
	if ( fade && levelMaxVisDist ) {
		imposterEntity.Set( va( "maxvisdist%i", n ), va( "%i", levelMaxVisDist ) );
	}
	const char *originKey = c->kind == jaEntityClass::LIGHT ? "light_origin" : "origin";
	const char *rotationKey = c->kind == jaEntityClass::LIGHT ? "light_rotation" : "rotation";
	if ( dict.Find( originKey ) >= 0 ) {
		imposterEntity.Set( va( "origin%i", n ), dict.Get( originKey ) );
	}
	if ( dict.Find( rotationKey ) >= 0 ) {
		imposterEntity.Set( va( "rotation%i", n ), dict.Get( rotationKey ) );
	}
	if ( fade ) {
		imposterEntity.Set( va( "fadeOrigin%i", n ), JA_FloatArrayString( fadeOrigin.ToFloatPtr(), 3, 2 ) );
	} else if ( dict.Find( "maxvisdist" ) >= 0 ) {
		imposterEntity.Set( va( "maxvisdist%i", n ), dict.Get( "maxvisdist" ) );
	}
}

bool jaEntityCompiler::EntityBounds( const jaWorldEntity *e, idBounds &b ) const {
	b.Clear();
	const char *model = e->dict.GetString( "model" );
	if ( model[0] ) {
		idRenderModel *rm = renderModelManager->CheckModel( model );
		if ( rm && !rm->IsDefaultModel() ) {
			idBounds mb;
			mb.FromTransformedBounds( rm->Bounds(), e->transform.origin, e->transform.axis );
			b.AddBounds( mb );
		}
	}
	for ( int p = 0; p < e->primitives.Num(); p++ ) {
		const jaPrimitive &prim = *e->primitives[p];
		if ( prim.patch ) {
			for ( int i = 0; i < prim.patch->verts.Num(); i++ ) {
				b.AddPoint( e->transform.Apply( prim.patch->transform.Apply( prim.patch->verts[i].xyz ) ) );
			}
			continue;
		}
		for ( int f = 0; f < prim.faces.Num(); f++ ) {
			idWinding w;
			w.BaseForPlane( -prim.faces[f].plane );
			for ( int g = 0; g < prim.faces.Num() && w.GetNumPoints(); g++ ) {
				if ( g != f ) {
					w.ClipInPlace( -prim.faces[g].plane, 0.0f );
				}
			}
			for ( int i = 0; i < w.GetNumPoints(); i++ ) {
				b.AddPoint( e->transform.Apply( prim.transform.Apply( w[i].ToVec3() ) ) );
			}
		}
	}
	return !b.IsCleared();
}

void jaEntityCompiler::CompileEntity( const jaWorld *world, const jaWorldEntity *e, int depth, const char *prefix ) {
	jaCompiledEntity *ce = new jaCompiledEntity;
	entities.Append( ce );
	ce->source = e;
	ce->world = world;
	ce->eclass = ClassForName( e->classname );
	ce->out = NULL;
	ce->refAxis = axisStack[ axisStack.Num() - 1 ];
	ce->refOrigin = originStack[ originStack.Num() - 1 ];
	ce->prefix = prefix;
	ce->depth = depth;
	ce->lodLevel = -1;
	ce->inlineModel = false;

	if ( atoi( e->dict.GetString( "noCompile", "0" ) ) ) {
		return;
	}
	const jaEntityClass *c = ce->eclass;

	jaEntDict local;
	for ( int i = 0; i < e->keys.Num(); i++ ) {
		local.Set( e->keys[i], e->values[i] );
	}
	EntityBase( *ce, local, depth );

	jaEntDict *target = NULL;
	if ( c->kind == jaEntityClass::IMPOSTER ) {
		jaEntDict d;
		for ( int i = 0; i < e->keys.Num(); i++ ) {
			d.Set( e->keys[i], e->values[i] );
		}
		EntityBase( *ce, d, depth );
		AddImposter( d, c, 0, false, vec3_origin );
	}
	switch ( c->kind ) {
		case jaEntityClass::WORLDSPAWN:
			target = outputs[0];
			break;
		case jaEntityClass::STATICMODEL:
		case jaEntityClass::LODENTITY:
		case jaEntityClass::IMPOSTER:
			break;
		default:
			target = NewOutput();
			ce->out = target;
			target->skip = c->kind == jaEntityClass::ENVBOUNDS || c->kind == jaEntityClass::BOT;
			break;
	}

	MakeValuesUnique( *ce, local, depth );

	if ( c->kind == jaEntityClass::WORLDSPAWN ) {
		if ( !target->Num() ) {
			target->Copy( local );
		}
		for ( int i = 0; i < local.keys.Num(); i++ ) {
			if ( !local.keys[i].Icmpn( "merge_", 6 ) ) {
				target->Set( local.keys[i].c_str() + 6, local.values[i] );
			}
		}
	} else if ( target ) {
		target->Copy( local );
		if ( target->GetInt( "mergeCM" ) || atoi( e->dict.GetString( "inlineCollisionModel", "0" ) ) || target->GetInt( "noclipmodel" ) ) {
			target->Delete( "cm_model" );
		}
	}

	if ( c->kind == jaEntityClass::BOT && target ) {
		jaEntDict *bot = new jaEntDict;
		bots.Append( bot );
		bot->Copy( *target );
		if ( c->botBox ) {
			BotBox( *ce, *bot );
		}
	}
	if ( c->kind == jaEntityClass::STATICMODEL ) {
		bool merge = atoi( e->dict.GetString( "mergecm", "0" ) ) || atoi( e->dict.GetString( "inlineCollisionModel", "0" ) );
		if ( merge || atoi( e->dict.GetString( "noclipmodel", "0" ) ) ) {
			ce->inlineModel = merge;
		} else {
			jaEntDict *out = NewOutput();
			ce->out = out;
			for ( int i = 0; i < e->keys.Num(); i++ ) {
				out->Set( e->keys[i], e->values[i] );
			}
			EntityBase( *ce, *out, depth );
		}
	}
}

void jaEntityCompiler::CompileLodGroups( const jaWorld *world, int depth, const char *prefix ) {
	for ( int g = 0; g < world->groups.Num(); g++ ) {
		const jaWorldGroup *level = &world->groups[g];
		if ( level->object.kind.Icmp( "sdLODGroup_Level" ) ) {
			continue;
		}
		{
			idList<int> members;
			bool primitiveMembers = false;
			for ( int i = 0; i < world->entities.Num(); i++ ) {
				const jaWorldEntity *e = world->entities[i];
				if ( atoi( e->dict.GetString( "noCompile", "0" ) ) ) {
					continue;
				}
				for ( int p = 0; p < e->primitives.Num(); p++ ) {
					if ( e->primitives[p]->object.groups.FindIndex( level->object.name ) >= 0 ) {
						primitiveMembers = true;
					}
				}
				if ( e->object.groups.FindIndex( level->object.name ) < 0 ) {
					continue;
				}
				jaCompiledEntity *ce = new jaCompiledEntity;
				ce->source = e;
				ce->world = world;
				ce->eclass = ClassForName( e->classname );
				ce->out = NULL;
				ce->refAxis = axisStack[ axisStack.Num() - 1 ];
				ce->refOrigin = originStack[ originStack.Num() - 1 ];
				ce->prefix = prefix;
				ce->depth = depth;
				ce->lodLevel = lodLevels.Num();
				ce->inlineModel = false;
				members.Append( entities.Append( ce ) );
			}
			if ( !members.Num() && !primitiveMembers ) {
				continue;
			}
			const idDict &p = level->properties;
			const bool hasModel = (int)p.GetFloat( "maxvisdist", "0" ) != 0;
			int index = lodLevels.Num();
			jaLodLevel &lod = lodLevels.Alloc();
			lod.level = level;
			lod.world = world;
			lod.members = members;
			lod.hasModel = hasModel;
			lod.modelIndex = -1;
			if ( hasModel ) {
				index = lodModelCount++;
				lod.modelIndex = index;
			}

			if ( !hasModel ) {
			} else if ( !lodEntity.Num() ) {
				lodEntity.Set( "classname", "lodentity" );
			}
			if ( hasModel ) {
			lodEntity.Set( va( "model%d", index ), va( "_lodentity_%d", index ) );
			lodEntity.Set( va( "maxvisdist%d", index ), va( "%i", (int)p.GetFloat( "maxvisdist", "0" ) ) );
			lodEntity.Set( va( "minvisdist%d", index ), va( "%i", (int)p.GetFloat( "minvisdist", "0" ) ) );
			lodEntity.Set( va( "shadowVisDistMult%d", index ), JA_FormatFixed( p.GetFloat( "shadowvisdistmult", "0" ), 6 ) );
			lodEntity.Set( va( "visDistFalloff%d", index ), JA_FormatFixed( p.GetFloat( "visdistfalloff", "0.25" ), 6 ) );
			lodEntity.Set( va( "occlusionTest%d", index ), va( "%i", p.GetInt( "occlusiontest", "0" ) != 0 ) );
			lodEntity.Set( va( "mapid%d", index ), va( "%i", index + 0x801 ) );
			lodEntity.Set( va( "noShadows%d", index ), va( "%i", p.GetInt( "noshadows", "0" ) != 0 ) );
			lodEntity.Set( va( "dontCastFromAtmosLight%d", index ), va( "%i", p.GetInt( "dontcastfromatmoslight", "0" ) != 0 ) );
			idStr s = p.GetString( "drawspec" );
			if ( s.Length() ) {
				lodEntity.Set( va( "drawSpec%d", index ), s );
			}
			s = p.GetString( "shadowspec" );
			if ( s.Length() ) {
				lodEntity.Set( va( "shadowSpec%d", index ), s );
			}
			s = p.GetString( "ambientcubemap" );
			if ( s.Length() ) {
				lodEntity.Set( va( "ambientCubeMap%d", index ), s );
			}
			if ( fullCompile && !p.GetInt( "inlinecollisionmodel", "1" ) ) {
				lodEntity.Set( va( "inlineCollisionModel%d", index ), "0" );
				const idMat3 &A = axisStack[ axisStack.Num() - 1 ];
				const idVec3 &P = originStack[ originStack.Num() - 1 ];
				int k = 0;
				for ( int m = 0; m < members.Num(); m++ ) {
					const jaWorldEntity *me = entities[ members[m] ]->source;
					const char *model = me->dict.GetString( "model" );
					if ( !model[0] ) {
						continue;
					}
					const idVec3 &o = me->transform.origin;
					const idMat3 &a = me->transform.axis;
					float w[3], R[9];
					for ( int i = 0; i < 3; i++ ) {
						const float r = (float)( ( (double)A[0][i] * o.x + (double)A[1][i] * o.y ) + (double)A[2][i] * o.z );
						w[i] = (float)( (double)P[i] + (double)r );
					}
					for ( int r = 0; r < 3; r++ ) {
						for ( int c = 0; c < 3; c++ ) {
							R[r * 3 + c] = (float)( ( (double)a[r][0] * A[0][c] + (double)a[r][1] * A[1][c] ) + (double)a[r][2] * A[2][c] );
						}
					}
					lodEntity.Set( va( "cm_model%d_%d", index, k ), model );
					lodEntity.Set( va( "cmodel%d_%d_origin", index, k ), JA_FloatArrayString( w, 3, 2 ) );
					lodEntity.Set( va( "cmodel%d_%d_axis", index, k ), JA_FloatArrayString( R, 9, 6 ) );
					k++;
				}
			}
			if ( p.GetInt( "pushbyorigin", "0" ) ) {
				lodEntity.Set( va( "pushByOrigin%d", index ), "1" );
			}
			}
			if ( p.GetString( "visdummies" )[0] ) {
				JA_Warning( "ja: LOD level '%s': visdummies are not supported", level->object.name.c_str() );
			}

			if ( !p.GetInt( "instance", "0" ) ) {
				idBounds lb;
				lb.Clear();
				for ( int m = 0; m < members.Num(); m++ ) {
					idBounds eb;
					if ( EntityBounds( entities[ members[m] ]->source, eb ) ) {
						lb.AddBounds( eb );
					}
				}
				idVec3 center = vec3_origin;
				if ( !lb.IsCleared() ) {
					idBounds wb;
					wb.FromTransformedBounds( lb, vec3_origin, axisStack[ axisStack.Num() - 1 ] );
					wb[0] += originStack[ originStack.Num() - 1 ];
					wb[1] += originStack[ originStack.Num() - 1 ];
					center = ( wb[0] + wb[1] ) * 0.5f;
				}
				for ( int m = 0; m < members.Num(); m++ ) {
					const jaCompiledEntity &ce = *entities[ members[m] ];
					if ( ce.source->dict.FindKey( "imposter" ) == NULL ) {
						continue;
					}
					jaEntDict d;
					for ( int k = 0; k < ce.source->keys.Num(); k++ ) {
						d.Set( ce.source->keys[k], ce.source->values[k] );
					}
					EntityBase( ce, d, depth );
					AddImposter( d, ce.eclass, (int)p.GetFloat( "maxvisdist", "0" ), true, center );
				}
			}

			if ( p.GetInt( "instance", "0" ) ) {
				idStrList models;
				idList<idList<jaEntDict *> > instances;
				for ( int m = 0; m < members.Num(); m++ ) {
					const jaCompiledEntity &ce = *entities[ members[m] ];
					jaEntDict d;
					for ( int k = 0; k < ce.source->keys.Num(); k++ ) {
						d.Set( ce.source->keys[k], ce.source->values[k] );
					}
					EntityBase( ce, d, depth );
					idStr model = d.Get( "model" );
					if ( !model.Length() ) {
						JA_Warning( "ja: %s: Empty 'model' key", ce.source->object.name.c_str() );
						continue;
					}
					idStr imposter = d.Get( "imposter" );
					d.Delete( "name" );
					d.Delete( "classname" );
					d.Delete( "model" );
					d.Delete( "imposter" );
					idStr key = model + "\n" + imposter;
					for ( int k = 0; k < key.Length(); k++ ) {
						key[k] = JA_EditorLower( key[k] );
					}
					int idx = models.FindIndex( key );
					if ( idx < 0 ) {
						idx = models.Append( key );
						instances.Alloc();
						instances[idx].Append( NULL );
						jaEntDict *first = new jaEntDict;
						first->Set( "model", model );
						first->Set( "imposter", imposter );
						instances[idx][0] = first;
					}
					jaEntDict *inst = new jaEntDict;
					*inst = d;
					instances[idx].Append( inst );
				}
				for ( int m = 0; m < models.Num(); m++ ) {
					jaEntDict *sp = new jaEntDict;
					spawners.Append( sp );
					sp->Set( "classname", "misc_instance_spawner" );
					sp->Set( "model_instance", instances[m][0]->Get( "model" ) );
					sp->Set( "pushByOrigin", p.GetInt( "pushbyorigin", "0" ) ? "1" : "0" );
					if ( instances[m][0]->Get( "imposter" )[0] ) {
						sp->Set( "imposter_instance", instances[m][0]->Get( "imposter" ) );
					}
					for ( int i = 1; i < instances[m].Num(); i++ ) {
						const jaEntDict &d = *instances[m][i];
						for ( int k = 0; k < d.keys.Num(); k++ ) {
							sp->Set( va( "%i %s", i - 1, d.keys[k].c_str() ), d.values[k] );
						}
					}
					instances[m].DeleteContents( true );
				}
			}
		}
	}
}

void jaEntityCompiler::PushTransform( const idVec3 &o, const idMat3 &a ) {
	const idMat3 P = axisStack[ axisStack.Num() - 1 ];
	const idVec3 Po = originStack[ originStack.Num() - 1 ];
	idVec3 no;
	for ( int i = 0; i < 3; i++ ) {
		float r = (float)( ( (double)P[0][i] * o.x + (double)P[1][i] * o.y ) + (double)P[2][i] * o.z );
		no[i] = (float)( (double)Po[i] + (double)r );
	}
	idMat3 na;
	for ( int r = 0; r < 3; r++ ) {
		for ( int k = 0; k < 3; k++ ) {
			na[r][k] = (float)( ( (double)a[r][0] * P[0][k] + (double)a[r][1] * P[1][k] ) + (double)a[r][2] * P[2][k] );
		}
	}
	axisStack.Append( na );
	originStack.Append( no );
}

void jaEntityCompiler::PopTransform() {
	axisStack.RemoveIndex( axisStack.Num() - 1 );
	originStack.RemoveIndex( originStack.Num() - 1 );
}

void jaEntityCompiler::Remap( jaEntDict &dict, const jaEntDict &renames ) const {
	for ( int i = 0; i < dict.keys.Num(); i++ ) {
		const idStr &key = dict.keys[i];
		if ( !key.Cmp( "name" ) || !key.Cmp( "model" ) || !key.Cmp( "cm_model" ) || !key.Cmp( "classname" ) ) {
			continue;
		}
		idStr value = dict.values[i];
		if ( value.Length() < 1 || value.Right( 1 ) != "," ) {
			value += ",";
		}
		idStrList parts;
		int start = 0;
		for ( int j = 0; j < value.Length(); j++ ) {
			if ( value[j] == ',' ) {
				parts.Append( value.Mid( start, j - start ) );
				start = j + 1;
			}
		}
		idStr out;
		for ( int j = 0; j < parts.Num(); j++ ) {
			if ( !parts[j].Length() ) {
				continue;
			}
			int k = renames.Find( parts[j] );
			out += k >= 0 ? renames.values[k] : parts[j];
			if ( j < parts.Num() - 1 ) {
				out += ",";
			}
		}
		dict.values[i] = out;
	}
}

void jaEntityCompiler::CompileWorld( const jaWorld *world, int depth, const char *prefixArg ) {
	const idStr prefix = prefixArg;
	int start = outputs.Num();
	int botStart = bots.Num();
	int spawnerStart = spawners.Num();

	CompileLodGroups( world, depth, prefix );

	for ( int i = 0; i < world->entities.Num(); i++ ) {
		const jaWorldEntity *e = world->entities[i];
		bool lodMember = false;
		for ( int g = 0; g < e->object.groups.Num() && !lodMember; g++ ) {
			const jaWorldGroup *grp = world->FindGroup( e->object.groups[g] );
			lodMember = grp && !grp->object.kind.Icmp( "sdLODGroup_Level" );
		}
		if ( lodMember ) {
			continue;
		}
		if ( e->primitives.Num() ) {
			bool allLod = true;
			for ( int p = 0; p < e->primitives.Num() && allLod; p++ ) {
				bool inLevel = false;
				const idStrList &pg = e->primitives[p]->object.groups;
				for ( int g = 0; g < pg.Num() && !inLevel; g++ ) {
					const jaWorldGroup *grp = world->FindGroup( pg[g] );
					inLevel = grp && !grp->object.kind.Icmp( "sdLODGroup_Level" );
				}
				allLod = inLevel;
			}
			if ( allLod ) {
				continue;
			}
		}
		CompileEntity( world, e, depth, prefix );
	}

	for ( int i = 0; i < world->references.Num(); i++ ) {
		const jaWorldReference &r = world->references[i];
		jaWorld *rw = LoadWorld( r.path );
		if ( !rw || !rw->entities.Num() ) {
			continue;
		}
		idStr path = r.path;
		path.StripFileExtension();
		PushTransform( r.transform.origin, r.transform.axis );
		StackDict( renameStack, depth + 1 );
		StackDict( valueStack, depth + 1 );
		CompileWorld( rw, depth + 1, va( "<%s>/", path.c_str() ) );
		PopTransform();
	}

	const jaEntDict &renames = *StackDict( renameStack, depth );
	const jaEntDict &values = *StackDict( valueStack, depth );
	Remap( *outputs[0], renames );
	for ( int i = start; i < outputs.Num(); i++ ) {
		Remap( *outputs[i], renames );
	}
	for ( int i = botStart; i < bots.Num(); i++ ) {
		Remap( *bots[i], renames );
	}
	for ( int i = spawnerStart; i < spawners.Num(); i++ ) {
		Remap( *spawners[i], renames );
	}
	for ( int i = start; i < outputs.Num(); i++ ) {
		Remap( *outputs[i], values );
	}
	Remap( *outputs[0], renames );
}

bool jaEntityCompiler::Compile( const char *path ) {
	pool.Init();
	jaEntDict::pool = &pool;
	LoadTextDefs();
	mainWorld = LoadWorld( path );
	if ( !mainWorld || !mainWorld->entities.Num() ) {
		return false;
	}
	axisStack.Append( mat3_identity );
	originStack.Append( vec3_origin );
	StackDict( renameStack, 0 );
	StackDict( valueStack, 0 );
	NewOutput();
	CompileWorld( mainWorld, 0, "" );
	return true;
}

static const char *JA_ENTITIES_HEADER =
	"// ===================================================\n"
	"// GENERATED BY EDITWORLD\n"
	"// DO NOT EDIT THIS FILE\n"
	"// Entity names in this file do not reflect the names in the .world file.\n"
	"// ===================================================\n";

static void JA_DictText( const jaEntDict &d, idStr &out ) {
	out += "{\n";
	for ( int i = 0; i < d.keys.Num(); i++ ) {
		out += va( "\t\"%s\"\t\"%s\"\n", d.keys[i].c_str(), d.values[i].c_str() );
	}
	out += "}\n";
}

bool jaEntityCompiler::Write( const char *mapBase ) const {
	idStr text = JA_ENTITIES_HEADER;
	text += "Version 1\n";
	for ( int i = 0; i < outputs.Num(); i++ ) {
		if ( !outputs[i]->skip ) {
			JA_DictText( *outputs[i], text );
		}
	}
	bool lodModels = false;
	for ( int i = 0; i < lodEntity.keys.Num(); i++ ) {
		if ( !lodEntity.keys[i].Icmpn( "model", 5 ) ) {
			lodModels = true;
		}
	}
	if ( lodModels ) {
		JA_DictText( lodEntity, text );
	}
	bool imposters = false;
	for ( int i = 0; i < imposterEntity.keys.Num(); i++ ) {
		if ( !imposterEntity.keys[i].Icmpn( "imposter", 8 ) ) {
			imposters = true;
		}
	}
	if ( imposters ) {
		JA_DictText( imposterEntity, text );
	}
	for ( int i = 0; i < spawners.Num(); i++ ) {
		JA_DictText( *spawners[i], text );
	}
	idStr path = va( "%s.entities", mapBase );
	if ( fileSystem->WriteFile( path, text.c_str(), text.Length() ) < 0 ) {
		JA_Warning( "ja: couldn't write %s", path.c_str() );
		return false;
	}
	JA_Printf( "writing %s\n", path.c_str() );

	idStr bot = JA_ENTITIES_HEADER;
	bot += "Version 2\n";
	for ( int i = 0; i < bots.Num(); i++ ) {
		JA_DictText( *bots[i], bot );
	}
	path = va( "%s.bot_entities", mapBase );
	if ( fileSystem->WriteFile( path, bot.c_str(), bot.Length() ) < 0 ) {
		JA_Warning( "ja: couldn't write %s", path.c_str() );
		return false;
	}
	JA_Printf( "writing %s\n", path.c_str() );

	if ( entityNames.Num() ) {
		idStr names =
			"// ===================================================\n"
			"// The following entities were renamed due to name collisions\n"
			"// This is usually due to entities imported from references\n"
			"// sharing common names\n"
			"// ===================================================\n"
			"\n";
		for ( int i = 0; i < entityNames.keys.Num(); i++ ) {
			names += va( "%s <from> %s\n", entityNames.keys[i].c_str(), entityNames.values[i].c_str() );
		}
		path = va( "%s.entitynames", mapBase );
		if ( fileSystem->WriteFile( path, names.c_str(), names.Length() ) < 0 ) {
			JA_Warning( "ja: couldn't write %s", path.c_str() );
			return false;
		}
		JA_Printf( "writing %s\n", path.c_str() );
	}
	return true;
}
