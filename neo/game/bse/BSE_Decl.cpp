#include "sys/platform.h"
#include "renderer/ModelManager.h"
#include "renderer/Model.h"

#include "Game_local.h"

#include "bse/BSE.h"

static const int BSE_GLS_SRCBLEND_BITS	= 0x0000000f;
static const int BSE_GLS_DSTBLEND_BITS	= 0x000000f0;
static const int BSE_GLS_SRCBLEND_ONE	= 0x00000002;
static const int BSE_GLS_DSTBLEND_ONE	= 0x00000020;

static idList<rvBSETable *>	bseTables;
static idHashIndex			bseTableHash;

float rvBSETable::Lookup( float index ) const {
	const int num = values.Num();
	if ( num <= 0 ) {
		return 1.0f;
	}
	if ( num == 1 ) {
		return values[0];
	}

	int i0, i1;
	float frac;
	if ( clamp ) {
		index *= ( num - 1 );
		if ( index >= num - 1 ) {
			return values[num - 1];
		} else if ( index <= 0.0f ) {
			return values[0];
		}
		i0 = idMath::FtoiFast( index );
		frac = index - i0;
		i1 = Min( i0 + 1, num - 1 );
	} else {
		index *= num;
		index -= num * idMath::Floor( index / num );
		i0 = idMath::FtoiFast( idMath::Floor( index ) );
		frac = index - i0;
		i0 = i0 % num;
		i1 = ( i0 + 1 ) % num;
	}
	if ( snap ) {
		return values[i0];
	}
	return values[i0] * ( 1.0f - frac ) + values[i1] * frac;
}

const rvBSETable *BSE_FindTable( const char *name ) {
	if ( !name || !name[0] ) {
		return NULL;
	}
	idStr canonical = name;
	canonical.ToLower();
	canonical.BackSlashesToSlashes();

	const int key = bseTableHash.GenerateKey( canonical.c_str(), false );
	for ( int i = bseTableHash.First( key ); i != -1; i = bseTableHash.Next( i ) ) {
		if ( bseTables[i]->name == canonical ) {
			return bseTables[i];
		}
	}

	rvBSETable *table = new rvBSETable;
	table->name = canonical;
	table->clamp = false;
	table->snap = false;

	const idDecl *decl = declManager->FindType( DECL_TABLE, canonical.c_str(), false );
	if ( decl && decl->GetTextLength() > 0 ) {
		const int len = decl->GetTextLength();
		char *text = (char *)_alloca( len + 1 );
		decl->GetText( text );

		idLexer src( text, len, decl->GetFileName(), DECL_LEXER_FLAGS );
		idToken token;
		if ( src.SkipUntilString( "{" ) ) {
			while ( src.ReadToken( &token ) ) {
				if ( token == "clamp" ) {
					table->clamp = true;
				} else if ( token == "snap" ) {
					table->snap = true;
				} else if ( token == "{" ) {
					while ( 1 ) {
						bool errorFlag = false;
						float v = src.ParseFloat( &errorFlag );
						if ( errorFlag ) {
							break;
						}
						table->values.Append( v );
						if ( !src.ReadToken( &token ) || token != "," ) {
							break;
						}
					}
					break;
				}
			}
		}
	} else if ( canonical != "linear" ) {
		gameLocal.Warning( "BSE: envelope table '%s' not found, using linear", canonical.c_str() );
	}

	if ( !table->values.Num() ) {
		table->clamp = true;
		table->values.Append( 0.0f );
		table->values.Append( 1.0f );
	}

	const int index = bseTables.Append( table );
	bseTableHash.Add( key, index );
	return table;
}

void rvBSEDomain::Clear( void ) {
	type = BSE_DOMAIN_NONE;
	numValues = 0;
	memset( values, 0, sizeof( values ) );
	relative = false;
	useEndOrigin = false;
	cone = false;
	surface = false;
}

idVec4 rvBSEDomain::Sample( int components, idRandom &random ) const {
	idVec4 result( 0.0f, 0.0f, 0.0f, 0.0f );
	float mins[4], maxs[4];
	int i;

	if ( type == BSE_DOMAIN_NONE || numValues == 0 ) {
		return result;
	}

	for ( i = 0; i < components; i++ ) {
		mins[i] = values[ Min( i, numValues - 1 ) ];
		maxs[i] = ( i + components < numValues ) ? values[i + components] : mins[i];
	}

	switch ( type ) {
		case BSE_DOMAIN_POINT:
		case BSE_DOMAIN_MODEL:
		default: {
			for ( i = 0; i < components; i++ ) {
				result[i] = mins[i];
			}
			break;
		}
		case BSE_DOMAIN_LINE: {
			const float f = random.RandomFloat();
			for ( i = 0; i < components; i++ ) {
				result[i] = mins[i] + f * ( maxs[i] - mins[i] );
			}
			break;
		}
		case BSE_DOMAIN_BOX: {
			const int surfaceAxis = surface ? random.RandomInt( components ) : -1;
			for ( i = 0; i < components; i++ ) {
				if ( i == surfaceAxis ) {
					result[i] = random.RandomInt( 2 ) ? maxs[i] : mins[i];
				} else {
					result[i] = mins[i] + random.RandomFloat() * ( maxs[i] - mins[i] );
				}
			}
			break;
		}
		case BSE_DOMAIN_SPHERE: {
			idVec3 dir;
			do {
				dir.Set( random.CRandomFloat(), random.CRandomFloat(), random.CRandomFloat() );
			} while ( dir.LengthSqr() > 1.0f || dir.LengthSqr() < 0.0001f );
			if ( surface ) {
				dir.Normalize();
			}
			for ( i = 0; i < components; i++ ) {
				const float center = ( mins[i] + maxs[i] ) * 0.5f;
				const float radius = ( maxs[i] - mins[i] ) * 0.5f;
				result[i] = center + dir[ i % 3 ] * radius;
			}
			break;
		}
		case BSE_DOMAIN_CYLINDER:
		case BSE_DOMAIN_SPIRAL: {
			const float angle = random.RandomFloat() * idMath::TWO_PI;
			const float radius = surface ? 1.0f : idMath::Sqrt( random.RandomFloat() );
			const float fx = random.RandomFloat();
			for ( i = 0; i < components; i++ ) {
				const float center = ( mins[i] + maxs[i] ) * 0.5f;
				const float half = ( maxs[i] - mins[i] ) * 0.5f;
				if ( i == 0 ) {
					result[i] = mins[i] + fx * ( maxs[i] - mins[i] );
				} else if ( i == 1 ) {
					result[i] = center + idMath::Cos( angle ) * half * radius;
				} else {
					result[i] = center + idMath::Sin( angle ) * half * radius;
				}
			}
			break;
		}
	}
	return result;
}

void rvBSEDomain::AddBounds( int components, idBounds &bounds ) const {
	if ( type == BSE_DOMAIN_NONE || numValues == 0 ) {
		return;
	}
	idVec3 mins( 0.0f, 0.0f, 0.0f ), maxs( 0.0f, 0.0f, 0.0f );
	for ( int i = 0; i < components && i < 3; i++ ) {
		mins[i] = values[ Min( i, numValues - 1 ) ];
		maxs[i] = ( i + components < numValues ) ? values[i + components] : mins[i];
	}
	bounds.AddPoint( mins );
	bounds.AddPoint( maxs );
}

void rvBSEEnvelope::Clear( void ) {
	set = false;
	table = NULL;
	count.Set( 1.0f, 1.0f, 1.0f, 1.0f );
	offset.Zero();
}

float rvBSEEnvelope::Evaluate( float fraction, int component ) const {
	const float f = fraction * count[component] + offset[component];
	if ( !table ) {
		return idMath::ClampFloat( 0.0f, 1.0f, f );
	}
	return table->Lookup( f );
}

void rvParticleTemplate::Init( void ) {
	type = PTYPE_NONE;
	materialName.Clear();
	modelName.Clear();
	material = NULL;
	model = NULL;
	additive = false;
	duration.Set( 1.0f, 1.0f );
	gravity.Zero();
	windDeviationAngle = 0.0f;
	numFrames = 0;
	tiling = 0.0f;
	fork = 0;
	forkMins.Set( -20.0f, -20.0f, -20.0f );
	forkMaxs.Set( 20.0f, 20.0f, 20.0f );
	jitterSize.Set( 3.0f, 7.0f, 7.0f );
	jitterRate = 0.0f;
	jitterTable = NULL;
	entityDefName.Clear();
	trailType = 0;
	trailTime.Zero();
	trailCount.Zero();
	trailScale = 0.0f;
	trailMaterialName.Clear();
	trailMaterial = NULL;
	persist = false;
	parentVelocity = false;
	generatedLine = false;
	shadows = false;
	fadeIn = false;
	for ( int i = 0; i < BSE_PARM_COUNT; i++ ) {
		parms[i].Clear();
	}
}

int rvParticleTemplate::NumComponents( int parm ) const {
	switch ( parm ) {
		case BSE_PARM_FADE:
		case BSE_PARM_WINDSTRENGTH:
			return 1;
		case BSE_PARM_SIZE:
			switch ( type ) {
				case PTYPE_SPRITE:
				case PTYPE_ORIENTED:
				case PTYPE_ORIENTEDLINKED:
					return 2;
				case PTYPE_LINE:
				case PTYPE_LINKED:
				case PTYPE_ELECTRICITY:
					return 1;
				default:
					return 3;
			}
		case BSE_PARM_ROTATE:
			switch ( type ) {
				case PTYPE_ORIENTED:
				case PTYPE_ORIENTEDLINKED:
				case PTYPE_MODEL:
				case PTYPE_DEBRIS:
					return 3;
				default:
					return 1;
			}
		default:
			return 3;
	}
}

void rvSegmentTemplate::Init( void ) {
	name.Clear();
	type = SEG_NONE;
	startTime.Zero();
	duration.Zero();
	count.Set( 1.0f, 1.0f );
	hasDensity = false;
	volume.Zero();
	freqShift.Set( 1.0f, 1.0f );
	decalAxis = 0;
	soundShaderName.Clear();
	soundShader = NULL;
	effects.Clear();
	locked = false;
	constant = false;
	orientateIdentity = false;
	inverseDrawOrder = false;
	attenuateEmitter = false;
	inverseAttenuateEmitter = false;
	attenuation.Zero();
	particle.Init();
}

bool rvSegmentTemplate::HasParticles( void ) const {
	if ( type != SEG_EMITTER && type != SEG_SPAWNER && type != SEG_TRAIL ) {
		return false;
	}
	return particle.type != PTYPE_NONE && particle.type != PTYPE_LIGHT && particle.type != PTYPE_DECAL;
}

static idVec2 BSE_ParseRange( idLexer &src ) {
	idVec2 r;
	r.x = src.ParseFloat();
	idToken token;
	if ( src.ReadToken( &token ) ) {
		if ( token == "," ) {
			r.y = src.ParseFloat();
			return r;
		}
		src.UnreadToken( &token );
	}
	r.y = r.x;
	return r;
}

static idStr BSE_ParseString( idLexer &src ) {
	idToken token;
	if ( !src.ReadToken( &token ) ) {
		return "";
	}
	return token;
}

static int BSE_ParseNumberList( idLexer &src, float *out, int max ) {
	idToken token;
	int num = 0;
	while ( src.ReadToken( &token ) ) {
		if ( token.type != TT_NUMBER && token != "-" ) {
			src.UnreadToken( &token );
			break;
		}
		src.UnreadToken( &token );
		float v = src.ParseFloat();
		if ( num < max ) {
			out[num] = v;
		}
		num++;
		if ( !src.ReadToken( &token ) ) {
			break;
		}
		if ( token != "," ) {
			src.UnreadToken( &token );
			break;
		}
	}
	return Min( num, max );
}

static void BSE_SkipUnknown( idLexer &src, const idToken &token ) {
	if ( bse_debug.GetInteger() > 1 ) {
		src.Warning( "BSE: unknown token '%s'", token.c_str() );
	}
	idToken t;
	if ( src.ReadToken( &t ) ) {
		if ( t == "{" ) {
			src.SkipBracedSection( false );
		} else if ( t.linesCrossed ) {
			src.UnreadToken( &t );
		} else {
			while ( src.ReadTokenOnLine( &t ) ) {
				if ( t == "{" ) {
					src.SkipBracedSection( false );
					return;
				}
			}
		}
	}
}

static void BSE_ParseDomain( idLexer &src, rvBSEParm &parm, rvBSEDomain &domain, bool motion ) {
	idToken token;
	float list[4];

	if ( !src.ExpectTokenString( "{" ) ) {
		return;
	}
	domain.Clear();

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( token.type == TT_NUMBER || token == "-" ) {
			src.UnreadToken( &token );
			domain.numValues = BSE_ParseNumberList( src, domain.values, BSE_MAX_DOMAIN_VALUES );
			if ( domain.type == BSE_DOMAIN_NONE ) {
				domain.type = BSE_DOMAIN_POINT;
			}
			continue;
		}
		if ( token == "," ) {
			continue;
		}
		if ( !token.Icmp( "envelope" ) ) {
			idToken name;
			src.ReadToken( &name );
			parm.envelope.set = true;
			parm.envelope.table = name.Icmp( "linear" ) ? BSE_FindTable( name ) : NULL;
		} else if ( !token.Icmp( "count" ) || !token.Icmp( "rate" ) ) {
			const int n = BSE_ParseNumberList( src, list, 4 );
			for ( int i = 0; i < 4; i++ ) {
				parm.envelope.count[i] = n ? list[ Min( i, n - 1 ) ] : 1.0f;
			}
		} else if ( !token.Icmp( "offset" ) ) {
			const int n = BSE_ParseNumberList( src, list, 4 );
			for ( int i = 0; i < 4; i++ ) {
				parm.envelope.offset[i] = n ? list[ Min( i, n - 1 ) ] : 0.0f;
			}
		} else if ( !token.Icmp( "point" ) ) {
			domain.type = BSE_DOMAIN_POINT;
		} else if ( !token.Icmp( "line" ) ) {
			domain.type = BSE_DOMAIN_LINE;
		} else if ( !token.Icmp( "box" ) ) {
			domain.type = BSE_DOMAIN_BOX;
		} else if ( !token.Icmp( "sphere" ) ) {
			domain.type = BSE_DOMAIN_SPHERE;
		} else if ( !token.Icmp( "cylinder" ) ) {
			domain.type = BSE_DOMAIN_CYLINDER;
		} else if ( !token.Icmp( "spiral" ) ) {
			domain.type = BSE_DOMAIN_SPIRAL;
		} else if ( !token.Icmp( "model" ) ) {
			domain.type = BSE_DOMAIN_MODEL;
			if ( src.ReadToken( &token ) && token.type != TT_STRING ) {
				src.UnreadToken( &token );
			}
		} else if ( !token.Icmp( "relative" ) ) {
			domain.relative = true;
		} else if ( !token.Icmp( "useEndOrigin" ) ) {
			domain.useEndOrigin = true;
		} else if ( !token.Icmp( "cone" ) ) {
			domain.cone = true;
		} else if ( !token.Icmp( "surface" ) ) {
			domain.surface = true;
		} else {
		}
	}
}

rvDeclEffect::rvDeclEffect( void ) {
	size = 8.0f;
	cutOffDistance = 0.0f;
	loopDuration = 1.0f;
	maxDuration = 0.0f;
	localBounds.Zero();
}

rvDeclEffect::~rvDeclEffect( void ) {
	FreeData();
}

size_t rvDeclEffect::Size( void ) const {
	return sizeof( rvDeclEffect ) + segments.Allocated();
}

const char *rvDeclEffect::DefaultDefinition( void ) const {
	return "{\n\tsize 8\n}";
}

void rvDeclEffect::FreeData( void ) {
	segments.Clear();
	size = 8.0f;
	cutOffDistance = 0.0f;
	loopDuration = 1.0f;
	maxDuration = 0.0f;
	localBounds.Zero();
}

bool rvDeclEffect::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );

	while ( 1 ) {
		if ( !src.ReadToken( &token ) ) {
			break;
		}
		if ( token == "}" ) {
			break;
		}

		if ( !token.Icmp( "size" ) ) {
			size = src.ParseFloat();
		} else if ( !token.Icmp( "cutOffDistance" ) ) {
			cutOffDistance = src.ParseFloat();
		} else if ( !token.Icmp( "effect" ) ) {
			ParseSegment( src, SEG_EFFECT );
		} else if ( !token.Icmp( "emitter" ) ) {
			ParseSegment( src, SEG_EMITTER );
		} else if ( !token.Icmp( "spawner" ) ) {
			ParseSegment( src, SEG_SPAWNER );
		} else if ( !token.Icmp( "trail" ) ) {
			ParseSegment( src, SEG_TRAIL );
		} else if ( !token.Icmp( "sound" ) ) {
			ParseSegment( src, SEG_SOUND );
		} else if ( !token.Icmp( "decal" ) ) {
			ParseSegment( src, SEG_DECAL );
		} else if ( !token.Icmp( "light" ) ) {
			ParseSegment( src, SEG_LIGHT );
		} else if ( !token.Icmp( "delay" ) ) {
			ParseSegment( src, SEG_DELAY );
		} else if ( !token.Icmp( "shake" ) ) {
			ParseSegment( src, SEG_SHAKE );
		} else if ( !token.Icmp( "tunnel" ) ) {
			ParseSegment( src, SEG_TUNNEL );
		} else {
			BSE_SkipUnknown( src, token );
		}

		if ( src.HadError() ) {
			src.Warning( "BSE: parse error in effect '%s'", GetName() );
			MakeDefault();
			return false;
		}
	}

	Finish();
	return true;
}

bool rvDeclEffect::ParseSegment( idLexer &src, int segmentType ) {
	rvSegmentTemplate seg;
	idToken token;

	seg.type = segmentType;

	if ( !src.ReadToken( &token ) ) {
		return false;
	}
	if ( token != "{" ) {
		seg.name = token;
		if ( !src.ExpectTokenString( "{" ) ) {
			return false;
		}
	} else {
		seg.name = va( "unnamed%d", segments.Num() );
	}

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "count" ) || !token.Icmp( "rate" ) ) {
			seg.count = BSE_ParseRange( src );
		} else if ( !token.Icmp( "density" ) ) {
			seg.count = BSE_ParseRange( src );
			seg.hasDensity = true;
		} else if ( !token.Icmp( "start" ) ) {
			seg.startTime = BSE_ParseRange( src );
		} else if ( !token.Icmp( "duration" ) ) {
			seg.duration = BSE_ParseRange( src );
		} else if ( !token.Icmp( "attenuation" ) ) {
			seg.attenuation = BSE_ParseRange( src );
		} else if ( !token.Icmp( "attenuateEmitter" ) ) {
			seg.attenuateEmitter = true;
		} else if ( !token.Icmp( "inverseAttenuateEmitter" ) ) {
			seg.inverseAttenuateEmitter = true;
		} else if ( !token.Icmp( "volume" ) ) {
			seg.volume = BSE_ParseRange( src );
		} else if ( !token.Icmp( "freqshift" ) ) {
			seg.freqShift = BSE_ParseRange( src );
		} else if ( !token.Icmp( "soundShader" ) ) {
			seg.soundShaderName = BSE_ParseString( src );
		} else if ( !token.Icmp( "effect" ) ) {
			seg.effects.Append( BSE_ParseString( src ) );
		} else if ( !token.Icmp( "decalAxis" ) ) {
			seg.decalAxis = src.ParseInt();
		} else if ( !token.Icmp( "detail" ) || !token.Icmp( "particleCap" ) || !token.Icmp( "scale" ) ) {
			src.ParseFloat();
		} else if ( !token.Icmp( "channel" ) ) {
			BSE_ParseString( src );
		} else if ( !token.Icmp( "locked" ) ) {
			seg.locked = true;
		} else if ( !token.Icmp( "constant" ) ) {
			seg.constant = true;
		} else if ( !token.Icmp( "orientateIdentity" ) ) {
			seg.orientateIdentity = true;
		} else if ( !token.Icmp( "inverseDrawOrder" ) ) {
			seg.inverseDrawOrder = true;
		} else if ( !token.Icmp( "useMaterialColor" ) || !token.Icmp( "calcDuration" ) ||
					!token.Icmp( "depthsort" ) || !token.Icmp( "looping" ) ) {
		} else if ( !token.Icmp( "sprite" ) ) {
			ParseParticle( src, seg.particle, PTYPE_SPRITE );
		} else if ( !token.Icmp( "line" ) ) {
			ParseParticle( src, seg.particle, PTYPE_LINE );
		} else if ( !token.Icmp( "oriented" ) ) {
			ParseParticle( src, seg.particle, PTYPE_ORIENTED );
		} else if ( !token.Icmp( "decal" ) ) {
			ParseParticle( src, seg.particle, PTYPE_DECAL );
		} else if ( !token.Icmp( "model" ) ) {
			ParseParticle( src, seg.particle, PTYPE_MODEL );
		} else if ( !token.Icmp( "light" ) ) {
			ParseParticle( src, seg.particle, PTYPE_LIGHT );
		} else if ( !token.Icmp( "electricity" ) ) {
			ParseParticle( src, seg.particle, PTYPE_ELECTRICITY );
		} else if ( !token.Icmp( "linked" ) ) {
			ParseParticle( src, seg.particle, PTYPE_LINKED );
		} else if ( !token.Icmp( "orientedlinked" ) ) {
			ParseParticle( src, seg.particle, PTYPE_ORIENTEDLINKED );
		} else if ( !token.Icmp( "debris" ) ) {
			ParseParticle( src, seg.particle, PTYPE_DEBRIS );
		} else {
			BSE_SkipUnknown( src, token );
		}
	}

	segments.Append( seg );
	return true;
}

bool rvDeclEffect::ParseParmGroup( idLexer &src, rvParticleTemplate &particle, int group ) {
	static const char *parmNames[BSE_PARM_COUNT] = {
		"position", "direction", "velocity", "acceleration", "friction", "tint", "fade",
		"size", "rotate", "angle", "offset", "length", "windStrength"
	};
	idToken token;

	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		int parm;
		for ( parm = 0; parm < BSE_PARM_COUNT; parm++ ) {
			if ( !token.Icmp( parmNames[parm] ) ) {
				break;
			}
		}
		if ( parm == BSE_PARM_COUNT ) {
			BSE_SkipUnknown( src, token );
			continue;
		}
		rvBSEParm &p = particle.parms[parm];
		if ( group == 0 ) {
			BSE_ParseDomain( src, p, p.start, false );
		} else if ( group == 2 ) {
			BSE_ParseDomain( src, p, p.end, false );
		} else {
			rvBSEDomain motion;
			BSE_ParseDomain( src, p, motion, true );
		}
	}
	return false;
}

bool rvDeclEffect::ParseParticle( idLexer &src, rvParticleTemplate &particle, int particleType ) {
	idToken token;

	particle.Init();
	particle.type = particleType;

	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		if ( !token.Icmp( "start" ) ) {
			ParseParmGroup( src, particle, 0 );
		} else if ( !token.Icmp( "motion" ) ) {
			ParseParmGroup( src, particle, 1 );
		} else if ( !token.Icmp( "end" ) ) {
			ParseParmGroup( src, particle, 2 );
		} else if ( !token.Icmp( "duration" ) ) {
			particle.duration = BSE_ParseRange( src );
			particle.duration.x = idMath::ClampFloat( 0.002f, 300.0f, particle.duration.x );
			particle.duration.y = idMath::ClampFloat( 0.002f, 300.0f, particle.duration.y );
		} else if ( !token.Icmp( "gravity" ) ) {
			particle.gravity = BSE_ParseRange( src );
		} else if ( !token.Icmp( "material" ) ) {
			particle.materialName = BSE_ParseString( src );
		} else if ( !token.Icmp( "model" ) ) {
			particle.modelName = BSE_ParseString( src );
		} else if ( !token.Icmp( "trailMaterial" ) ) {
			particle.trailMaterialName = BSE_ParseString( src );
		} else if ( !token.Icmp( "trailScale" ) ) {
			particle.trailScale = src.ParseFloat();
		} else if ( !token.Icmp( "entityDef" ) ) {
			particle.entityDefName = BSE_ParseString( src );
		} else if ( !token.Icmp( "jitterTable" ) ) {
			particle.jitterTable = BSE_FindTable( BSE_ParseString( src ) );
		} else if ( !token.Icmp( "numFrames" ) ) {
			particle.numFrames = src.ParseInt();
		} else if ( !token.Icmp( "tiling" ) ) {
			particle.tiling = src.ParseFloat();
		} else if ( !token.Icmp( "trailType" ) ) {
			idStr t = BSE_ParseString( src );
			particle.trailType = !t.Icmp( "burn" ) ? 1 : ( !t.Icmp( "motion" ) ? 2 : 0 );
		} else if ( !token.Icmp( "trailTime" ) ) {
			particle.trailTime = BSE_ParseRange( src );
		} else if ( !token.Icmp( "trailCount" ) ) {
			particle.trailCount = BSE_ParseRange( src );
		} else if ( !token.Icmp( "windDeviationAngle" ) ) {
			particle.windDeviationAngle = src.ParseFloat();
		} else if ( !token.Icmp( "jitterRate" ) ) {
			particle.jitterRate = src.ParseFloat();
		} else if ( !token.Icmp( "trailRepeat" ) ) {
			src.ParseInt();
		} else if ( !token.Icmp( "fork" ) ) {
			particle.fork = Min( src.ParseInt(), 16 );
		} else if ( !token.Icmp( "forkMins" ) ) {
			BSE_ParseNumberList( src, particle.forkMins.ToFloatPtr(), 3 );
		} else if ( !token.Icmp( "forkMaxs" ) ) {
			BSE_ParseNumberList( src, particle.forkMaxs.ToFloatPtr(), 3 );
		} else if ( !token.Icmp( "jitterSize" ) ) {
			BSE_ParseNumberList( src, particle.jitterSize.ToFloatPtr(), 3 );
		} else if ( !token.Icmp( "blend" ) ) {
			idStr b = BSE_ParseString( src );
			if ( !b.Icmp( "add" ) ) {
				particle.additive = true;
			}
		} else if ( !token.Icmp( "impact" ) || !token.Icmp( "timeout" ) ) {
			if ( src.ExpectTokenString( "{" ) ) {
				src.SkipBracedSection( false );
			}
		} else if ( !token.Icmp( "persist" ) ) {
			particle.persist = true;
		} else if ( !token.Icmp( "parentvelocity" ) ) {
			particle.parentVelocity = true;
		} else if ( !token.Icmp( "generatedLine" ) ) {
			particle.generatedLine = true;
		} else if ( !token.Icmp( "shadows" ) ) {
			particle.shadows = true;
		} else if ( !token.Icmp( "fadeIn" ) ) {
			particle.fadeIn = true;
		} else if ( !token.Icmp( "lineHit" ) || !token.Icmp( "generatedNormal" ) ||
					!token.Icmp( "generatedOriginNormal" ) || !token.Icmp( "flipNormal" ) ||
					!token.Icmp( "useLightningAxis" ) || !token.Icmp( "specular" ) ) {
		} else {
			BSE_SkipUnknown( src, token );
		}
	}
	return false;
}

void rvDeclEffect::Finish( void ) {
	loopDuration = 0.0f;
	maxDuration = 0.0f;
	localBounds.Clear();
	localBounds.AddPoint( vec3_origin );

	for ( int i = 0; i < segments.Num(); i++ ) {
		rvSegmentTemplate &seg = segments[i];
		const rvParticleTemplate &pt = seg.particle;

		float segEnd = seg.startTime.y + seg.duration.y;
		float life = 0.0f;
		if ( pt.type != PTYPE_NONE ) {
			life = pt.duration.y;
		}
		if ( seg.type == SEG_SPAWNER || seg.type == SEG_LIGHT || seg.type == SEG_DECAL ) {
			loopDuration = Max( loopDuration, seg.startTime.y + Max( seg.duration.y, life ) );
		} else if ( seg.type == SEG_EFFECT || seg.type == SEG_SOUND ) {
			loopDuration = Max( loopDuration, seg.startTime.y );
		} else {
			loopDuration = Max( loopDuration, segEnd );
		}
		maxDuration = Max( maxDuration, segEnd + life );

		if ( seg.HasParticles() ) {
			idBounds b;
			b.Clear();
			pt.parms[BSE_PARM_POSITION].start.AddBounds( 3, b );
			if ( b.IsCleared() ) {
				b.AddPoint( vec3_origin );
			}
			idBounds o;
			o.Clear();
			o.AddPoint( vec3_origin );
			pt.parms[BSE_PARM_OFFSET].start.AddBounds( 3, o );
			pt.parms[BSE_PARM_OFFSET].end.AddBounds( 3, o );
			b[0] += o[0];
			b[1] += o[1];
			localBounds.AddBounds( b );
		}
	}
	loopDuration = Max( loopDuration, 0.05f );
	maxDuration = Max( maxDuration, loopDuration );

	localBounds.ExpandSelf( 16.0f );
}

void rvDeclEffect::Precache( void ) const {
	for ( int i = 0; i < segments.Num(); i++ ) {
		rvSegmentTemplate &seg = const_cast<rvSegmentTemplate &>( segments[i] );
		rvParticleTemplate &pt = seg.particle;

		if ( pt.materialName.Length() && !pt.material ) {
			pt.material = declManager->FindMaterial( pt.materialName );
			if ( pt.material && pt.material->GetNumStages() > 0 ) {
				const int bits = pt.material->GetStage( 0 )->drawStateBits;
				if ( ( bits & BSE_GLS_DSTBLEND_BITS ) == BSE_GLS_DSTBLEND_ONE ||
					( ( bits & BSE_GLS_SRCBLEND_BITS ) == BSE_GLS_SRCBLEND_ONE && ( bits & BSE_GLS_DSTBLEND_BITS ) == BSE_GLS_DSTBLEND_ONE ) ) {
					pt.additive = true;
				}
			}
		}
		if ( pt.trailType == 2 && !pt.trailMaterial ) {
			pt.trailMaterial = pt.trailMaterialName.Length() ? declManager->FindMaterial( pt.trailMaterialName ) : pt.material;
		}
		if ( pt.modelName.Length() && !pt.model && pt.type == PTYPE_MODEL ) {
			pt.model = renderModelManager->FindModel( pt.modelName );
			if ( pt.model && pt.model->IsDefaultModel() ) {
				pt.model = NULL;
			}
		}
		if ( pt.type == PTYPE_ELECTRICITY && !pt.jitterTable ) {
			pt.jitterTable = BSE_FindTable( "halfsintable" );
		}
		if ( pt.entityDefName.Length() ) {
			gameLocal.FindEntityDef( pt.entityDefName, false );
		}
		if ( seg.soundShaderName.Length() && !seg.soundShader ) {
			seg.soundShader = declManager->FindSound( seg.soundShaderName );
		}
		for ( int j = 0; j < seg.effects.Num(); j++ ) {
			declManager->FindType( DECL_EFFECT, seg.effects[j], false );
		}
	}
}

const rvDeclEffect *BSE_FindEffect( const char *name, bool makeDefault ) {
	if ( !name || !name[0] ) {
		return NULL;
	}
	idStr n = name;
	if ( n.Length() > 7 && !n.Right( 7 ).Icmp( ".effect" ) ) {
		n.CapLength( n.Length() - 7 );
	}
	const idDecl *decl = declManager->FindType( DECL_EFFECT, n.c_str(), makeDefault );
	if ( !decl ) {
		return NULL;
	}
	const rvDeclEffect *effect = static_cast<const rvDeclEffect *>( decl );
	effect->Precache();
	return effect;
}
