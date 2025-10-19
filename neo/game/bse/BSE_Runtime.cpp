#include "sys/platform.h"
#include "renderer/ModelManager.h"
#include "renderer/Model.h"

#include "Game_local.h"
#include "Player.h"
#include "Projectile.h"

#include "bse/BSE.h"
#include "etqw/EtqwAtmosphere.h"

static const float BSE_FOREVER = 1e30f;

static ID_INLINE float BSE_RandomRange( idRandom &random, const idVec2 &range ) {
	return range.x + random.RandomFloat() * ( range.y - range.x );
}

static ID_INLINE idVec4 BSE_EvaluateParm( const rvBSEParm &parm, const idVec4 &start, const idVec4 &end, float fraction, int components ) {
	if ( !parm.envelope.IsSet() ) {
		return start;
	}
	idVec4 r = start;
	for ( int i = 0; i < components; i++ ) {
		r[i] = start[i] + ( end[i] - start[i] ) * parm.envelope.Evaluate( fraction, i );
	}
	return r;
}

static void BSE_SampleStartEnd( const rvParticleTemplate &pt, int parm, idRandom &random, idVec4 &start, idVec4 &end ) {
	const rvBSEParm &p = pt.parms[parm];
	const int components = pt.NumComponents( parm );

	if ( p.start.type != BSE_DOMAIN_NONE ) {
		start = p.start.Sample( components, random );
	} else if ( parm == BSE_PARM_TINT || parm == BSE_PARM_FADE || parm == BSE_PARM_SIZE ) {
		start.Set( 1.0f, 1.0f, 1.0f, 1.0f );
	} else {
		start.Zero();
	}

	if ( p.end.type != BSE_DOMAIN_NONE ) {
		end = p.end.Sample( components, random );
		if ( p.end.relative ) {
			end += start;
		}
	} else {
		end.Zero();
	}
}

rvBSE::rvBSE( void ) {
	decl = NULL;
	owner = NULL;
	startTime = 0;
	time = 0.0f;
	iterationEnd = 0.0f;
	loop = false;
	stopped = false;
	hasEndOrigin = false;
	endOrigin.Zero();
	brightness = 1.0f;
	color.Set( 1.0f, 1.0f, 1.0f );
	alpha = 1.0f;
	curOrigin.Zero();
	curAxis.Identity();
	prevOrigin.Zero();
	prevTime = 0.0f;
	bounds.Zero();
}

rvBSE::~rvBSE( void ) {
	FreeLights();
}

void rvBSE::FreeLights( void ) {
	for ( int i = 0; i < segStates.Num(); i++ ) {
		if ( segStates[i].lightHandle != -1 ) {
			if ( gameRenderWorld ) {
				gameRenderWorld->FreeLightDef( segStates[i].lightHandle );
			}
			segStates[i].lightHandle = -1;
		}
	}
}

void rvBSE::Init( const rvDeclEffect *effect, rvEffect *ownerEntity, int gameTime, bool looping, int seed ) {
	FreeLights();

	decl = effect;
	owner = ownerEntity;
	startTime = gameTime;
	loop = looping;
	stopped = false;
	time = 0.0f;
	prevTime = 0.0f;
	random.SetSeed( seed );
	particles.Clear();

	segStates.SetNum( decl->segments.Num() );
	for ( int i = 0; i < segStates.Num(); i++ ) {
		memset( &segStates[i], 0, sizeof( segStates[i] ) );
		segStates[i].lightHandle = -1;
	}
	StartIteration( 0.0f );
}

void rvBSE::Stop( void ) {
	stopped = true;
	loop = false;
}

void rvBSE::StartIteration( float t ) {
	iterationEnd = t + decl->loopDuration;

	for ( int i = 0; i < segStates.Num(); i++ ) {
		const rvSegmentTemplate &seg = decl->segments[i];
		bseSegmentState_t &st = segStates[i];

		if ( seg.constant && t > 0.0f ) {
			continue;
		}

		st.start = t + BSE_RandomRange( random, seg.startTime );
		st.end = seg.constant ? BSE_FOREVER : st.start + BSE_RandomRange( random, seg.duration );
		st.rate = BSE_RandomRange( random, seg.count );
		st.nextSpawn = st.start;
		st.triggered = false;
		st.done = false;
	}
}

void rvBSE::FrameAt( float t, idVec3 &org, idMat3 &ax ) const {
	ax = curAxis;
	if ( time <= prevTime || t >= time ) {
		org = curOrigin;
		return;
	}
	if ( t <= prevTime ) {
		org = prevOrigin;
		return;
	}
	const float f = ( t - prevTime ) / ( time - prevTime );
	org = prevOrigin + ( curOrigin - prevOrigin ) * f;
}

void rvBSE::SpawnParticle( int segmentIndex, float t, float spawnFraction ) {
	const rvSegmentTemplate &seg = decl->segments[segmentIndex];
	const rvParticleTemplate &pt = seg.particle;

	if ( particles.Num() >= bse_maxParticles.GetInteger() ) {
		return;
	}

	bseParticle_t &p = particles.Alloc();
	p.segment = segmentIndex;
	p.spawnTime = t;
	p.spawnFraction = spawnFraction;
	p.life = BSE_RandomRange( random, pt.duration );
	p.frameSeed = random.RandomInt( 0x7fff );
	FrameAt( t, p.origin, p.axis );
	if ( seg.orientateIdentity ) {
		p.axis.Identity();
	}

	p.position = pt.parms[BSE_PARM_POSITION].start.Sample( 3, random ).ToVec3();
	p.velocity = pt.parms[BSE_PARM_VELOCITY].start.Sample( 3, random ).ToVec3();
	p.acceleration = pt.parms[BSE_PARM_ACCELERATION].start.Sample( 3, random ).ToVec3();
	const float friction = pt.parms[BSE_PARM_FRICTION].start.Sample( 3, random ).x;
	const float windStrength = pt.parms[BSE_PARM_WINDSTRENGTH].start.type != BSE_DOMAIN_NONE ? pt.parms[BSE_PARM_WINDSTRENGTH].start.Sample( 1, random ).x : 0.0f;
	p.gravity = BSE_RandomRange( random, pt.gravity );
	p.lengthToEnd = pt.parms[BSE_PARM_LENGTH].start.useEndOrigin && hasEndOrigin;

	if ( pt.parms[BSE_PARM_VELOCITY].start.cone ) {
		idVec3 dir = p.position;
		if ( dir.Normalize() > 0.001f ) {
			p.velocity = p.velocity * dir.ToMat3();
		}
	}

	if ( windStrength != 0.0f ) {
		const idVec3 wind = p.axis * Etqw_WindVector();
		if ( wind.LengthSqr() > 1e-4f ) {
			const float cosAngle = idMath::Cos( DEG2RAD( pt.windDeviationAngle ) );
			const float z = cosAngle + ( 1.0f - cosAngle ) * random.RandomFloat();
			const float phi = idMath::TWO_PI * random.RandomFloat();
			const float r = idMath::Sqrt( Max( 0.0f, 1.0f - z * z ) );
			const idVec3 dir( z, r * idMath::Cos( phi ), r * idMath::Sin( phi ) );
			p.velocity += ( dir * wind.ToMat3() ) * windStrength;
		}
	}

	p.friction = friction != 0.0f ? 1.0f / ( friction + p.life ) : 0.0f;

	for ( int i = BSE_PARM_TINT; i < BSE_PARM_COUNT; i++ ) {
		BSE_SampleStartEnd( pt, i, random, p.start[i], p.end[i] );
	}

	if ( pt.parms[BSE_PARM_OFFSET].end.cone ) {
		idVec3 dir = p.position;
		if ( dir.Normalize() > 0.001f ) {
			idVec3 o = p.end[BSE_PARM_OFFSET].ToVec3() * dir.ToMat3();
			p.end[BSE_PARM_OFFSET].Set( o.x, o.y, o.z, 0.0f );
		}
	}

	EvaluateParticle( p, time );

	if ( pt.type == PTYPE_DEBRIS ) {
		SpawnDebris( p, pt.entityDefName );
		particles.RemoveIndex( particles.Num() - 1 );
	}
}

void rvBSE::SpawnDebris( const bseParticle_t &p, const idStr &entityDefName ) const {
	const idDict *def = gameLocal.FindEntityDefDict( entityDefName, false );
	if ( def == NULL ) {
		return;
	}
	const float removeTime = p.life + 2.5f;
	idDict args;
	args.Set( "classname", "idDebris" );
	args.Set( "model", def->GetString( "model" ) );
	args.Set( "clipmodel", def->GetString( "cm_model" ) );
	args.Set( "snd_bounce", def->GetString( "snd_bounce" ) );
	args.SetFloat( "fuse", removeTime );
	args.SetFloat( "bounce", def->GetFloat( "bouncyness", "0.6" ) );
	args.SetFloat( "linear_friction", 0.6f );
	args.SetFloat( "angular_friction", 0.6f );
	args.SetFloat( "contact_friction", def->GetFloat( "friction", "0.05" ) );
	args.SetFloat( "mass", 1.0f );
	args.SetFloat( "gravity", gameLocal.GetGravity().Length() );
	idDebris *debris = static_cast<idDebris *>( gameLocal.SpawnEntityType( idDebris::Type, &args ) );
	if ( debris == NULL ) {
		return;
	}
	debris->Create( owner, p.worldPos, p.axis );
	debris->Launch();
	debris->GetPhysics()->SetLinearVelocity( p.velocity * p.axis );
	debris->GetPhysics()->SetAngularVelocity( p.start[BSE_PARM_ROTATE].ToVec3() * idMath::TWO_PI );
	if ( gameLocal.isClient ) {
		debris->PostEventSec( &EV_Remove, removeTime );
	}
}

float rvBSE::SegmentAttenuation( const rvSegmentTemplate &seg ) const {
	if ( !seg.attenuateEmitter && !seg.inverseAttenuateEmitter ) {
		return 1.0f;
	}
	if ( seg.attenuation.x <= 0.0f && seg.attenuation.y <= 0.0f ) {
		return 1.0f;
	}
	idPlayer *player = gameLocal.GetLocalPlayer();
	const renderView_t *view = player != NULL ? player->GetRenderView() : NULL;
	if ( view == NULL ) {
		return 1.0f;
	}
	const idVec3 delta = view->vieworg - curOrigin;
	idVec3 outside;
	for ( int i = 0; i < 3; i++ ) {
		outside[i] = Max( 0.0f, idMath::Fabs( delta * curAxis[i] ) - decl->size );
	}
	const float d = idMath::ClampFloat( 1.0f, 131072.0f, outside.Length() );
	float f;
	if ( d < seg.attenuation.x + 1.0f ) {
		f = 1.0f;
	} else if ( d > seg.attenuation.y - 1.0f ) {
		f = 0.0f;
	} else {
		f = 1.0f - ( d - seg.attenuation.x ) / ( seg.attenuation.y - seg.attenuation.x );
	}
	return seg.inverseAttenuateEmitter ? 1.0f - f : f;
}

void rvBSE::EvaluateParticle( bseParticle_t &p, float t ) const {
	const rvSegmentTemplate &seg = decl->segments[p.segment];
	const rvParticleTemplate &pt = seg.particle;

	const float age = Max( 0.0f, t - p.spawnTime );
	const float fraction = idMath::ClampFloat( 0.0f, 1.0f, age / p.life );
	p.fraction = fraction;

	idVec3 org;
	idMat3 ax;
	if ( seg.locked ) {
		org = curOrigin;
		ax = seg.orientateIdentity ? mat3_identity : curAxis;
	} else {
		org = p.origin;
		ax = p.axis;
	}

	const float motionAge = Min( age, p.life );
	const float warped = motionAge - 0.5f * p.friction * motionAge * motionAge;
	idVec3 accel = p.acceleration;
	if ( p.gravity != 0.0f ) {
		accel += ax * ( gameLocal.GetGravity() * p.gravity );
	}
	idVec3 pos = p.position + p.velocity * warped + accel * ( 0.5f * warped * warped );

	const idVec4 offset = BSE_EvaluateParm( pt.parms[BSE_PARM_OFFSET], p.start[BSE_PARM_OFFSET], p.end[BSE_PARM_OFFSET], fraction, 3 );
	pos += offset.ToVec3();
	p.worldPos = org + pos * ax;

	p.size = BSE_EvaluateParm( pt.parms[BSE_PARM_SIZE], p.start[BSE_PARM_SIZE], p.end[BSE_PARM_SIZE], fraction, pt.NumComponents( BSE_PARM_SIZE ) );
	p.rotate = BSE_EvaluateParm( pt.parms[BSE_PARM_ROTATE], p.start[BSE_PARM_ROTATE], p.end[BSE_PARM_ROTATE], fraction, pt.NumComponents( BSE_PARM_ROTATE ) );

	const idVec4 tint = BSE_EvaluateParm( pt.parms[BSE_PARM_TINT], p.start[BSE_PARM_TINT], p.end[BSE_PARM_TINT], fraction, 3 );
	const idVec4 fadeV = BSE_EvaluateParm( pt.parms[BSE_PARM_FADE], p.start[BSE_PARM_FADE], p.end[BSE_PARM_FADE], fraction, 1 );
	const float fade = idMath::ClampFloat( 0.0f, 1.0f, fadeV[0] );
	idVec3 rgb( tint[0] * color[0], tint[1] * color[1], tint[2] * color[2] );
	rgb *= brightness;
	if ( pt.additive ) {
		rgb *= fade;
	}
	if ( pt.additive ) {
		rgb *= alpha;
	}
	p.color.Set( idMath::ClampFloat( 0.0f, 1.0f, rgb[0] ), idMath::ClampFloat( 0.0f, 1.0f, rgb[1] ),
				idMath::ClampFloat( 0.0f, 1.0f, rgb[2] ), fade * alpha );

	if ( pt.type == PTYPE_LINE || pt.type == PTYPE_ELECTRICITY ) {
		if ( p.lengthToEnd ) {
			p.worldEnd = endOrigin;
		} else {
			const idVec4 length = BSE_EvaluateParm( pt.parms[BSE_PARM_LENGTH], p.start[BSE_PARM_LENGTH], p.end[BSE_PARM_LENGTH], fraction, 3 );
			p.worldEnd = p.worldPos + length.ToVec3() * ax;

			if ( hasEndOrigin ) {
				idVec3 dir = endOrigin - org;
				const float dist = dir.Normalize();
				const float d0 = ( p.worldPos - org ) * dir;
				const float d1 = ( p.worldEnd - org ) * dir;
				if ( d0 > dist && d1 > dist ) {
					p.fraction = 2.0f;
				} else {
					if ( d0 > dist ) {
						p.worldPos -= dir * ( d0 - dist );
					}
					if ( d1 > dist ) {
						p.worldEnd -= dir * ( d1 - dist );
					}
				}
			}
		}
	}

	if ( pt.type == PTYPE_ORIENTED || pt.type == PTYPE_MODEL || pt.type == PTYPE_ORIENTEDLINKED || pt.type == PTYPE_DEBRIS ) {
		idAngles angles( p.rotate[0] * 360.0f, p.rotate[1] * 360.0f, p.rotate[2] * 360.0f );
		p.worldAxis = angles.ToMat3() * ax;
	} else {
		p.worldAxis = ax;
	}
}

void rvBSE::TriggerSegment( int index, float t ) {
	const rvSegmentTemplate &seg = decl->segments[index];
	const rvParticleTemplate &pt = seg.particle;
	bseSegmentState_t &st = segStates[index];

	idVec3 org;
	idMat3 ax;
	FrameAt( t, org, ax );

	switch ( seg.type ) {
		case SEG_SOUND: {
			if ( seg.soundShader && owner ) {
				owner->PlaySoundSegment( seg.soundShader, BSE_RandomRange( random, seg.volume ), BSE_RandomRange( random, seg.freqShift ) );
			}
			break;
		}
		case SEG_DECAL: {
			if ( pt.material && gameLocal.isNewFrame ) {
				idVec4 size, dummy;
				BSE_SampleStartEnd( pt, BSE_PARM_SIZE, random, size, dummy );
				idVec4 rot;
				BSE_SampleStartEnd( pt, BSE_PARM_ROTATE, random, rot, dummy );
				const float s = Max( size[0], 1.0f );
				gameLocal.ProjectDecal( org + ax[0] * 8.0f, -ax[0], 16.0f, true, s, pt.material->GetName(), rot[0] * 360.0f );
			}
			break;
		}
		case SEG_EFFECT: {
			if ( !stopped ) {
				for ( int i = 0; i < seg.effects.Num(); i++ ) {
					rvEffect *child = gameLocal.PlayEffect( seg.effects[i], org, ax, false, hasEndOrigin ? &endOrigin : NULL );
					if ( child && owner && seg.locked ) {
						child->Bind( owner, true );
					}
				}
			}
			break;
		}
		case SEG_LIGHT: {
			st.lightSpawn = t;
			st.lightLife = BSE_RandomRange( random, pt.duration );
			for ( int i = 0; i < BSE_PARM_COUNT; i++ ) {
				BSE_SampleStartEnd( pt, i, random, st.lightStart[i], st.lightEnd[i] );
			}
			st.lightStart[BSE_PARM_POSITION] = pt.parms[BSE_PARM_POSITION].start.Sample( 3, random );
			break;
		}
		default:
			break;
	}
}

void rvBSE::UpdateLight( int index, float t ) {
	const rvSegmentTemplate &seg = decl->segments[index];
	const rvParticleTemplate &pt = seg.particle;
	bseSegmentState_t &st = segStates[index];

	if ( !st.triggered || pt.type == PTYPE_NONE ) {
		return;
	}

	float age = t - st.lightSpawn;
	bool alive = age < st.lightLife;
	if ( seg.constant && !stopped ) {
		alive = true;
		age = fmodf( age, Max( st.lightLife, 0.01f ) );
	}
	if ( !alive || !gameRenderWorld ) {
		if ( st.lightHandle != -1 ) {
			gameRenderWorld->FreeLightDef( st.lightHandle );
			st.lightHandle = -1;
		}
		return;
	}

	const float fraction = idMath::ClampFloat( 0.0f, 1.0f, age / Max( st.lightLife, 0.001f ) );
	const idVec4 size = BSE_EvaluateParm( pt.parms[BSE_PARM_SIZE], st.lightStart[BSE_PARM_SIZE], st.lightEnd[BSE_PARM_SIZE], fraction, 3 );
	const idVec4 tint = BSE_EvaluateParm( pt.parms[BSE_PARM_TINT], st.lightStart[BSE_PARM_TINT], st.lightEnd[BSE_PARM_TINT], fraction, 3 );
	const idVec4 fade = BSE_EvaluateParm( pt.parms[BSE_PARM_FADE], st.lightStart[BSE_PARM_FADE], st.lightEnd[BSE_PARM_FADE], fraction, 1 );
	const idVec4 offset = BSE_EvaluateParm( pt.parms[BSE_PARM_OFFSET], st.lightStart[BSE_PARM_OFFSET], st.lightEnd[BSE_PARM_OFFSET], fraction, 3 );

	idVec3 org;
	idMat3 ax;
	if ( seg.locked || seg.constant ) {
		org = curOrigin;
		ax = curAxis;
	} else {
		FrameAt( st.lightSpawn, org, ax );
	}

	renderLight_t light;
	memset( &light, 0, sizeof( light ) );
	light.origin = org + ( st.lightStart[BSE_PARM_POSITION].ToVec3() + offset.ToVec3() ) * ax;
	light.axis.Identity();
	light.lightRadius.Set( Max( size[0], 1.0f ), Max( size[1], 1.0f ), Max( size[2], 1.0f ) );
	light.pointLight = true;
	light.noShadows = !pt.shadows;
	light.shader = pt.material;
	const float f = idMath::ClampFloat( 0.0f, 1.0f, fade[0] ) * brightness;
	light.shaderParms[SHADERPARM_RED] = Max( 0.0f, tint[0] * f * color[0] );
	light.shaderParms[SHADERPARM_GREEN] = Max( 0.0f, tint[1] * f * color[1] );
	light.shaderParms[SHADERPARM_BLUE] = Max( 0.0f, tint[2] * f * color[2] );
	light.shaderParms[SHADERPARM_ALPHA] = 1.0f;
	light.shaderParms[SHADERPARM_TIMEOFFSET] = -MS2SEC( startTime );

	if ( st.lightHandle == -1 ) {
		st.lightHandle = gameRenderWorld->AddLightDef( &light );
	} else {
		gameRenderWorld->UpdateLightDef( st.lightHandle, &light );
	}
}

void rvBSE::UpdateSegment( int index, float t ) {
	const rvSegmentTemplate &seg = decl->segments[index];
	bseSegmentState_t &st = segStates[index];

	if ( st.done ) {
		return;
	}

	switch ( seg.type ) {
		case SEG_EMITTER:
		case SEG_TRAIL: {
			if ( stopped || !seg.HasParticles() ) {
				st.done = true;
				break;
			}
			const float rate = st.rate * SegmentAttenuation( seg );
			int spawned = 0;
			while ( st.nextSpawn <= t ) {
				if ( st.nextSpawn > st.start && st.nextSpawn >= st.end ) {
					st.done = true;
					break;
				}
				if ( rate <= 0.0f && st.rate > 0.0f ) {
					st.nextSpawn = t + 1.0f / st.rate;
					break;
				}
				SpawnParticle( index, st.nextSpawn, st.nextSpawn );
				if ( rate <= 0.0f ) {
					st.done = true;
					break;
				}
				st.nextSpawn += 1.0f / rate;
				if ( ++spawned > 256 ) {
					st.nextSpawn = Max( st.nextSpawn, t );
					break;
				}
			}
			break;
		}
		case SEG_SPAWNER: {
			if ( stopped ) {
				st.done = true;
				break;
			}
			if ( t >= st.start ) {
				if ( seg.HasParticles() ) {
					const int count = Max( 0, idMath::FtoiFast( st.rate * SegmentAttenuation( seg ) + 0.5f ) );
					for ( int i = 0; i < count; i++ ) {
						SpawnParticle( index, st.start, count > 1 ? (float)i / ( count - 1 ) : 0.0f );
					}
				}
				st.done = true;
			}
			break;
		}
		case SEG_SOUND:
		case SEG_DECAL:
		case SEG_EFFECT:
		case SEG_LIGHT: {
			if ( stopped && seg.type != SEG_LIGHT ) {
				st.done = true;
				break;
			}
			if ( !st.triggered && t >= st.start && !stopped ) {
				TriggerSegment( index, st.start );
				st.triggered = true;
			}
			if ( seg.type != SEG_LIGHT && st.triggered ) {
				st.done = true;
			}
			break;
		}
		default:
			st.done = true;
			break;
	}
}

bool rvBSE::Update( int gameTime, const idVec3 &origin, const idMat3 &axis ) {
	const float t = MS2SEC( gameTime - startTime );
	const bool first = ( particles.Num() == 0 && time == 0.0f && prevTime == 0.0f );

	prevOrigin = first ? origin : curOrigin;
	prevTime = time;
	curOrigin = origin;
	curAxis = axis;
	time = t;

	if ( loop && !stopped ) {
		if ( t - iterationEnd > decl->maxDuration + decl->loopDuration ) {
			const float skip = idMath::Floor( ( t - decl->maxDuration - iterationEnd ) / decl->loopDuration ) * decl->loopDuration;
			if ( skip > 0.0f ) {
				StartIteration( iterationEnd + skip );
			}
		}
		int iterations = 0;
		while ( t >= iterationEnd && iterations++ < 1024 ) {
			for ( int i = 0; i < segStates.Num(); i++ ) {
				UpdateSegment( i, iterationEnd );
			}
			StartIteration( iterationEnd );
		}
		if ( t >= iterationEnd ) {
			StartIteration( t );
		}
	}

	for ( int i = 0; i < segStates.Num(); i++ ) {
		UpdateSegment( i, t );
	}

	bounds.Clear();
	for ( int i = 0; i < particles.Num(); i++ ) {
		bseParticle_t &p = particles[i];
		if ( t - p.spawnTime >= p.life ) {
			particles.RemoveIndex( i );
			i--;
			continue;
		}
		EvaluateParticle( p, t );
		if ( p.fraction > 1.0f ) {
			particles.RemoveIndex( i );
			i--;
			continue;
		}
		const rvParticleTemplate &pt = decl->segments[p.segment].particle;
		float radius = Max( idMath::Fabs( p.size[0] ), idMath::Fabs( p.size[1] ) );
		if ( pt.type == PTYPE_MODEL ) {
			radius = Max( radius, idMath::Fabs( p.size[2] ) ) * ( pt.model ? pt.model->Bounds().GetRadius() : 8.0f );
		}
		radius *= 1.5f;
		if ( pt.type == PTYPE_ELECTRICITY ) {
			radius += 4.0f * pt.jitterSize.Length();
			if ( pt.fork > 0 ) {
				radius += Max( pt.forkMins.Length(), pt.forkMaxs.Length() );
			}
		}
		bounds.AddPoint( p.worldPos - idVec3( radius, radius, radius ) );
		bounds.AddPoint( p.worldPos + idVec3( radius, radius, radius ) );
		if ( pt.type == PTYPE_LINE || pt.type == PTYPE_ELECTRICITY ) {
			bounds.AddPoint( p.worldEnd - idVec3( radius, radius, radius ) );
			bounds.AddPoint( p.worldEnd + idVec3( radius, radius, radius ) );
		}
	}
	if ( bounds.IsCleared() ) {
		bounds[0] = bounds[1] = origin;
	}
	bounds.ExpandSelf( 4.0f );

	bool lightsActive = false;
	for ( int i = 0; i < segStates.Num(); i++ ) {
		if ( decl->segments[i].type == SEG_LIGHT || decl->segments[i].particle.type == PTYPE_LIGHT ) {
			UpdateLight( i, t );
			if ( segStates[i].lightHandle != -1 || ( !segStates[i].triggered && !stopped ) ) {
				lightsActive = true;
			}
		}
	}

	if ( loop && !stopped ) {
		return true;
	}

	if ( particles.Num() || lightsActive ) {
		return true;
	}
	for ( int i = 0; i < segStates.Num(); i++ ) {
		if ( !segStates[i].done && decl->segments[i].type != SEG_LIGHT ) {
			return true;
		}
	}
	return false;
}

static void BSE_EmitQuad( srfTriangles_t *tri, const idVec3 xyz[4], const idVec2 st[4], const byte colorTop[4], const byte colorBottom[4], const idVec3 &viewOrg ) {
	const int base = tri->numVerts;
	idDrawVert *v = &tri->verts[base];

	idVec3 normal = ( xyz[2] - xyz[0] ).Cross( xyz[3] - xyz[0] );
	const bool flip = ( normal * ( xyz[0] - viewOrg ) ) < 0.0f;
	normal.Normalize();
	if ( !flip ) {
		normal = -normal;
	}

	for ( int i = 0; i < 4; i++ ) {
		const byte *color = i < 2 ? colorTop : colorBottom;
		v[i].Clear();
		v[i].xyz = xyz[i];
		v[i].st = st[i];
		v[i].normal = normal;
		v[i].color[0] = color[0];
		v[i].color[1] = color[1];
		v[i].color[2] = color[2];
		v[i].color[3] = color[3];
	}
	v[0].tangents[0] = v[1].tangents[0] = v[2].tangents[0] = v[3].tangents[0] = xyz[1] - xyz[0];
	v[0].tangents[1] = v[1].tangents[1] = v[2].tangents[1] = v[3].tangents[1] = xyz[2] - xyz[0];
	for ( int i = 0; i < 4; i++ ) {
		v[i].tangents[0].Normalize();
		v[i].tangents[1].Normalize();
	}

	glIndex_t *idx = &tri->indexes[tri->numIndexes];
	if ( !flip ) {
		idx[0] = base + 0; idx[1] = base + 2; idx[2] = base + 3;
		idx[3] = base + 0; idx[4] = base + 3; idx[5] = base + 1;
	} else {
		idx[0] = base + 0; idx[1] = base + 3; idx[2] = base + 2;
		idx[3] = base + 0; idx[4] = base + 1; idx[5] = base + 3;
	}
	tri->numVerts += 4;
	tri->numIndexes += 6;
}

static const int BSE_BOLT_DEPTH = 2;

typedef struct bseBoltPoint_s {
	idVec3					pos;
	idVec3					side;
	float					s;
	bool					start;
	byte					color[4];
} bseBoltPoint_t;

typedef struct bseBolt_s {
	idList<bseBoltPoint_t> *	points;
	idRandom2				random;
	idVec3					viewOrg;
	idVec3					left;
	idVec3					up;
	idVec3					jitterSize;
	const rvBSETable *		jitterTable;
	float					width;
	byte					color[4];
	bool					start;
} bseBolt_t;

static float BSE_BoltRandom( bseBolt_t &bolt, float mins, float maxs ) {
	return mins + bolt.random.RandomFloat() * ( maxs - mins );
}

static void BSE_BoltPoint( bseBolt_t &bolt, const idVec3 &pos, const idVec3 &dir, float s ) {
	bseBoltPoint_t &point = bolt.points->Alloc();
	point.pos = pos;
	point.side = dir.Cross( bolt.viewOrg - pos );
	if ( point.side.Normalize() < 0.0001f ) {
		point.side = bolt.left;
	}
	point.side *= bolt.width;
	point.s = s;
	point.start = bolt.start;
	memcpy( point.color, bolt.color, sizeof( point.color ) );
	bolt.start = false;
}

static void BSE_BoltLine( bseBolt_t &bolt, const idVec3 &start, const idVec3 &end, float s0, float s1, int depth ) {
	const idVec3 delta = end - start;
	if ( depth <= 0 ) {
		BSE_BoltPoint( bolt, start, delta, s0 );
		return;
	}
	const float scale = delta.Length() * 0.7f;
	const float upA = BSE_BoltRandom( bolt, 0.05f, 0.09f );
	const float leftA = BSE_BoltRandom( bolt, 0.05f, 0.09f );
	const float startA = BSE_BoltRandom( bolt, 0.56f, 0.76f );
	const float upB = BSE_BoltRandom( bolt, -0.02f - upA, 0.02f - upA );
	const float leftB = BSE_BoltRandom( bolt, -0.02f - leftA, 0.02f - leftA );
	const float startB = BSE_BoltRandom( bolt, 0.23f, 0.43f );
	const idVec3 mid1 = start * startA + end * ( 1.0f - startA ) + ( bolt.left * leftA + bolt.up * upA ) * scale;
	const idVec3 mid2 = start * startB + end * ( 1.0f - startB ) + ( bolt.left * leftB + bolt.up * upB ) * scale;
	const float third = ( s1 - s0 ) / 3.0f;
	BSE_BoltLine( bolt, start, mid1, s0, s0 + third, depth - 1 );
	BSE_BoltLine( bolt, mid1, mid2, s0 + third, s1 - third, depth - 1 );
	BSE_BoltLine( bolt, mid2, end, s1 - third, s1, depth - 1 );
}

static int BSE_NumBolts( float length ) {
	return idMath::ClampInt( 3, 50, idMath::Ftoi( length * 0.0625f ) );
}

static void BSE_BoltBranch( bseBolt_t &bolt, const idVec3 &start, const idVec3 &end, idList<idVec3> *joints ) {
	const idVec3 delta = end - start;
	idVec3 forward = delta;
	const int numBolts = BSE_NumBolts( forward.Normalize() );
	forward.OrthogonalBasis( bolt.left, bolt.up );
	bolt.start = true;

	idVec3 offset = vec3_origin;
	idVec3 current = start;
	idVec3 dir = delta;
	for ( int i = 1; i <= numBolts; i++ ) {
		const float fraction = static_cast<float>( i ) / numBolts;
		offset += forward * ( bolt.random.CRandomFloat() * bolt.jitterSize.x );
		offset += bolt.left * ( bolt.random.CRandomFloat() * bolt.jitterSize.y );
		offset += bolt.up * ( bolt.random.CRandomFloat() * bolt.jitterSize.z );
		const float jitter = bolt.jitterTable != NULL ? bolt.jitterTable->Lookup( fraction ) : 1.0f;
		const idVec3 next = start + delta * fraction + offset * jitter;
		BSE_BoltLine( bolt, current, next, static_cast<float>( i - 1 ) / numBolts, fraction, BSE_BOLT_DEPTH );
		dir = next - current;
		current = next;
		if ( joints != NULL ) {
			joints->Append( current );
		}
	}
	BSE_BoltPoint( bolt, current, dir, 1.0f );
}

static void BSE_BuildElectricity( const rvParticleTemplate &pt, const bseParticle_t &p, float time, const idVec3 &modelOrigin, const idVec3 &localViewOrg, idList<bseBoltPoint_t> &points ) {
	const idVec3 start = p.worldPos - modelOrigin;
	const idVec3 end = p.worldEnd - modelOrigin;
	const float length = ( end - start ).Length();
	if ( length < 0.1f ) {
		return;
	}

	bseBolt_t bolt;
	bolt.points = &points;
	bolt.random.SetSeed( p.frameSeed + idMath::Ftoi( pt.jitterRate > 0.0f ? ( time - p.spawnTime ) / pt.jitterRate : time * 1000.0f ) );
	bolt.viewOrg = localViewOrg;
	bolt.jitterSize = pt.jitterSize;
	bolt.jitterTable = pt.jitterTable;
	bolt.width = p.size[0];
	for ( int i = 0; i < 4; i++ ) {
		bolt.color[i] = idMath::FtoiFast( p.color[i] * 255.0f );
	}

	idList<idVec3> joints;
	BSE_BoltBranch( bolt, start, end, &joints );
	for ( int i = 0; i < pt.fork; i++ ) {
		const idVec3 forkStart = joints[ bolt.random.RandomInt( joints.Num() - 1 ) ];
		idVec3 offset;
		for ( int j = 0; j < 3; j++ ) {
			offset[j] = BSE_BoltRandom( bolt, pt.forkMins[j], pt.forkMaxs[j] );
		}
		const idVec3 forkEnd = ( forkStart + end ) * 0.5f + offset * p.worldAxis;
		const float forkLength = ( forkEnd - forkStart ).Length();
		if ( forkLength > 1.0f && forkLength < length ) {
			BSE_BoltBranch( bolt, forkStart, forkEnd, NULL );
		}
	}
}

void rvBSE::BuildModel( idRenderModel *model, const idVec3 &modelOrigin, const renderView_t *view ) const {
	model->InitEmpty( "_BSE_Snapshot_" );
	if ( !decl || !particles.Num() ) {
		return;
	}

	const idVec3 viewOrg = view ? view->vieworg : curOrigin;
	const idVec3 viewLeft = view ? view->viewaxis[1] : idVec3( 0.0f, 1.0f, 0.0f );
	const idVec3 viewUp = view ? view->viewaxis[2] : idVec3( 0.0f, 0.0f, 1.0f );
	const idVec3 localViewOrg = viewOrg - modelOrigin;

	for ( int s = 0; s < decl->segments.Num(); s++ ) {
		const rvSegmentTemplate &seg = decl->segments[s];
		const rvParticleTemplate &pt = seg.particle;
		if ( !seg.HasParticles() ) {
			continue;
		}

		int numVerts = 0, numIndexes = 0;
		idList<bseBoltPoint_t> boltPoints;
		boltPoints.SetGranularity( 512 );
		for ( int i = 0; i < particles.Num(); i++ ) {
			if ( particles[i].segment != s ) {
				continue;
			}
			if ( pt.type == PTYPE_ELECTRICITY ) {
				BSE_BuildElectricity( pt, particles[i], time, modelOrigin, localViewOrg, boltPoints );
				numVerts = boltPoints.Num() * 4;
				numIndexes = boltPoints.Num() * 6;
				continue;
			}
			if ( pt.type == PTYPE_MODEL ) {
				if ( !pt.model ) {
					continue;
				}
				for ( int j = 0; j < pt.model->NumSurfaces(); j++ ) {
					const srfTriangles_t *mt = pt.model->Surface( j )->geometry;
					if ( mt ) {
						numVerts += mt->numVerts;
						numIndexes += mt->numIndexes;
					}
				}
			} else {
				numVerts += 4;
				numIndexes += 6;
			}
		}
		if ( !numVerts ) {
			continue;
		}

		const idMaterial *material = pt.material ? pt.material : declManager->FindMaterial( NULL );

		if ( pt.type == PTYPE_MODEL ) {
			for ( int j = 0; j < pt.model->NumSurfaces(); j++ ) {
				const modelSurface_t *ms = pt.model->Surface( j );
				const srfTriangles_t *mt = ms->geometry;
				if ( !mt || !mt->numVerts ) {
					continue;
				}
				int count = 0;
				for ( int i = 0; i < particles.Num(); i++ ) {
					if ( particles[i].segment == s ) {
						count++;
					}
				}
				srfTriangles_t *tri = model->AllocSurfaceTriangles( mt->numVerts * count, mt->numIndexes * count );
				for ( int i = 0; i < particles.Num(); i++ ) {
					const bseParticle_t &p = particles[i];
					if ( p.segment != s ) {
						continue;
					}
					const int base = tri->numVerts;
					const idVec3 scale( p.size[0], p.size[1], p.size[2] );
					const idVec3 pos = p.worldPos - modelOrigin;
					for ( int k = 0; k < mt->numVerts; k++ ) {
						idDrawVert &dv = tri->verts[base + k];
						dv = mt->verts[k];
						const idVec3 scaled( dv.xyz.x * scale.x, dv.xyz.y * scale.y, dv.xyz.z * scale.z );
						dv.xyz = pos + scaled * p.worldAxis;
						dv.normal = dv.normal * p.worldAxis;
						dv.tangents[0] = dv.tangents[0] * p.worldAxis;
						dv.tangents[1] = dv.tangents[1] * p.worldAxis;
						dv.color[0] = idMath::FtoiFast( p.color[0] * 255.0f );
						dv.color[1] = idMath::FtoiFast( p.color[1] * 255.0f );
						dv.color[2] = idMath::FtoiFast( p.color[2] * 255.0f );
						dv.color[3] = idMath::FtoiFast( p.color[3] * 255.0f );
					}
					for ( int k = 0; k < mt->numIndexes; k++ ) {
						tri->indexes[tri->numIndexes + k] = base + mt->indexes[k];
					}
					tri->numVerts += mt->numVerts;
					tri->numIndexes += mt->numIndexes;
				}
				tri->tangentsCalculated = true;
				SIMDProcessor->MinMax( tri->bounds[0], tri->bounds[1], tri->verts, tri->numVerts );

				modelSurface_t surf;
				memset( &surf, 0, sizeof( surf ) );
				surf.id = s * 64 + j;
				surf.shader = ( pt.material && pt.material->GetState() != DS_DEFAULTED ) ? pt.material : ms->shader;
				surf.geometry = tri;
				model->AddSurface( surf );
			}
			continue;
		}

		srfTriangles_t *tri = model->AllocSurfaceTriangles( numVerts, numIndexes );
		tri->numVerts = 0;
		tri->numIndexes = 0;

		const int numParticles = particles.Num();
		if ( pt.type == PTYPE_LINKED || pt.type == PTYPE_ORIENTEDLINKED ) {
			idList<int> list;
			for ( int n = 0; n < numParticles; n++ ) {
				if ( particles[n].segment == s ) {
					list.Append( n );
				}
			}
			const float tile = pt.tiling > 0.0f ? pt.tiling : 1.0f;
			for ( int k = 0; k + 1 < list.Num(); k++ ) {
				const bseParticle_t &a = particles[ list[k] ];
				const bseParticle_t &b = particles[ list[k + 1] ];
				if ( b.spawnTime - a.spawnTime > 0.5f ) {
					continue;
				}
				const idVec3 pa = a.worldPos - modelOrigin;
				const idVec3 pb = b.worldPos - modelOrigin;
				idVec3 sideA = a.worldAxis[0].Cross( localViewOrg - pa );
				idVec3 sideB = b.worldAxis[0].Cross( localViewOrg - pb );
				if ( sideA.Normalize() < 0.0001f ) {
					sideA = viewLeft;
				}
				if ( sideB.Normalize() < 0.0001f ) {
					sideB = viewLeft;
				}
				sideA *= a.size[0];
				sideB *= b.size[0];

				const float s0 = a.spawnFraction * tile;
				const float s1 = b.spawnFraction * tile;

				idVec3 xyz[4];
				idVec2 st[4];
				xyz[0] = pa - sideA;
				xyz[1] = pa + sideA;
				xyz[2] = pb - sideB;
				xyz[3] = pb + sideB;
				st[0].Set( s0, 0.0f );
				st[1].Set( s0, 1.0f );
				st[2].Set( s1, 0.0f );
				st[3].Set( s1, 1.0f );

				byte ca[4], cb[4];
				for ( int c = 0; c < 4; c++ ) {
					ca[c] = idMath::FtoiFast( a.color[c] * 255.0f );
					cb[c] = idMath::FtoiFast( b.color[c] * 255.0f );
				}
				if ( pt.fadeIn && k == 0 ) {
					for ( int c = pt.additive ? 0 : 3; c < 4; c++ ) {
						ca[c] = 0;
					}
				}
				BSE_EmitQuad( tri, xyz, st, ca, cb, localViewOrg );
				for ( int v = tri->numVerts - 4; v < tri->numVerts; v++ ) {
					idSwap( tri->verts[v].tangents[0], tri->verts[v].tangents[1] );
				}
			}
		}

		for ( int k = 1; k < boltPoints.Num(); k++ ) {
			const bseBoltPoint_t &a = boltPoints[k - 1];
			const bseBoltPoint_t &b = boltPoints[k];
			if ( b.start ) {
				continue;
			}
			idVec3 xyz[4];
			idVec2 st[4];
			xyz[0] = a.pos + a.side;
			xyz[1] = b.pos + b.side;
			xyz[2] = a.pos - a.side;
			xyz[3] = b.pos - b.side;
			st[0].Set( a.s, 0.0f );
			st[1].Set( b.s, 0.0f );
			st[2].Set( a.s, 1.0f );
			st[3].Set( b.s, 1.0f );
			BSE_EmitQuad( tri, xyz, st, a.color, a.color, localViewOrg );
		}

		for ( int n = 0; n < numParticles; n++ ) {
			if ( pt.type == PTYPE_LINKED || pt.type == PTYPE_ORIENTEDLINKED || pt.type == PTYPE_ELECTRICITY ) {
				break;
			}
			const bseParticle_t &p = particles[ seg.inverseDrawOrder ? numParticles - 1 - n : n ];
			if ( p.segment != s ) {
				continue;
			}

			byte color[4];
			for ( int k = 0; k < 4; k++ ) {
				color[k] = idMath::FtoiFast( p.color[k] * 255.0f );
			}

			float s0 = 0.0f, s1 = 1.0f;
			if ( pt.numFrames > 1 ) {
				const int frame = Min( pt.numFrames - 1, idMath::FtoiFast( p.fraction * pt.numFrames ) );
				s0 = (float)frame / pt.numFrames;
				s1 = (float)( frame + 1 ) / pt.numFrames;
			}

			idVec3 xyz[4];
			idVec2 st[4];
			const idVec3 pos = p.worldPos - modelOrigin;

			switch ( pt.type ) {
				case PTYPE_LINE: {
					const idVec3 end = p.worldEnd - modelOrigin;
					idVec3 dir = end - pos;
					const float length = dir.Normalize();
					idVec3 side = dir.Cross( localViewOrg - pos );
					if ( side.Normalize() < 0.0001f ) {
						side = viewLeft;
					}
					side *= p.size[0];
					xyz[0] = pos + side;
					xyz[1] = end + side;
					xyz[2] = pos - side;
					xyz[3] = end - side;
					if ( pt.tiling > 0.0f ) {
						s0 = 0.0f;
						s1 = length / pt.tiling;
					}
					st[0].Set( s0, 0.0f );
					st[1].Set( s1, 0.0f );
					st[2].Set( s0, 1.0f );
					st[3].Set( s1, 1.0f );
					break;
				}
				case PTYPE_ORIENTED:
				case PTYPE_DECAL: {
					const idVec3 left = p.worldAxis[1] * p.size[0];
					const idVec3 up = p.worldAxis[2] * p.size[1];
					xyz[0] = pos - left + up;
					xyz[1] = pos + left + up;
					xyz[2] = pos - left - up;
					xyz[3] = pos + left - up;
					st[0].Set( s0, 0.0f );
					st[1].Set( s1, 0.0f );
					st[2].Set( s0, 1.0f );
					st[3].Set( s1, 1.0f );
					break;
				}
				default: {
					const float angle = p.rotate[0] * idMath::TWO_PI;
					float sa, ca;
					idMath::SinCos( angle, sa, ca );
					const idVec3 left = ( viewLeft * ca + viewUp * sa ) * p.size[0];
					const idVec3 up = ( viewUp * ca - viewLeft * sa ) * p.size[1];
					xyz[0] = pos - left + up;
					xyz[1] = pos + left + up;
					xyz[2] = pos - left - up;
					xyz[3] = pos + left - up;
					st[0].Set( s0, 0.0f );
					st[1].Set( s1, 0.0f );
					st[2].Set( s0, 1.0f );
					st[3].Set( s1, 1.0f );
					break;
				}
			}
			BSE_EmitQuad( tri, xyz, st, color, color, localViewOrg );
		}

		if ( !tri->numIndexes ) {
			model->FreeSurfaceTriangles( tri );
			continue;
		}
		tri->tangentsCalculated = true;
		SIMDProcessor->MinMax( tri->bounds[0], tri->bounds[1], tri->verts, tri->numVerts );

		modelSurface_t surf;
		memset( &surf, 0, sizeof( surf ) );
		surf.id = s * 64;
		surf.shader = material;
		surf.geometry = tri;
		model->AddSurface( surf );

		if ( pt.trailType == 2 && pt.trailMaterial && pt.type == PTYPE_SPRITE ) {
			int count = 0;
			for ( int n = 0; n < numParticles; n++ ) {
				if ( particles[n].segment == s ) {
					count++;
				}
			}
			srfTriangles_t *ttri = model->AllocSurfaceTriangles( count * 4, count * 6 );
			ttri->numVerts = 0;
			ttri->numIndexes = 0;

			const float trailTime = Max( 0.01f, ( pt.trailTime.x + pt.trailTime.y ) * 0.5f );
			const float scale = pt.trailScale > 0.0f ? pt.trailScale : 1.0f;
			const byte black[4] = { 0, 0, 0, 0 };
			for ( int n = 0; n < numParticles; n++ ) {
				const bseParticle_t &p = particles[n];
				if ( p.segment != s ) {
					continue;
				}
				bseParticle_t past = p;
				EvaluateParticle( past, Max( p.spawnTime, time - trailTime ) );
				const idVec3 a = past.worldPos - modelOrigin;
				const idVec3 b = p.worldPos - modelOrigin;
				idVec3 side = ( b - a ).Cross( localViewOrg - b );
				if ( ( b - a ).LengthSqr() < 0.01f || side.Normalize() < 0.0001f ) {
					continue;
				}
				side *= p.size[0] * scale;

				idVec3 xyz[4];
				idVec2 st[4];
				xyz[0] = b - side;
				xyz[1] = b + side;
				xyz[2] = a - side;
				xyz[3] = a + side;
				st[0].Set( 0.0f, 0.0f );
				st[1].Set( 1.0f, 0.0f );
				st[2].Set( 0.0f, 1.0f );
				st[3].Set( 1.0f, 1.0f );
				byte color[4];
				for ( int k = 0; k < 4; k++ ) {
					color[k] = idMath::FtoiFast( p.color[k] * 255.0f );
				}
				BSE_EmitQuad( ttri, xyz, st, color, pt.additive ? black : color, localViewOrg );
			}
			if ( !ttri->numVerts ) {
				model->FreeSurfaceTriangles( ttri );
				continue;
			}
			ttri->tangentsCalculated = true;
			SIMDProcessor->MinMax( ttri->bounds[0], ttri->bounds[1], ttri->verts, ttri->numVerts );

			memset( &surf, 0, sizeof( surf ) );
			surf.id = s * 64 + 63;
			surf.shader = pt.trailMaterial;
			surf.geometry = ttri;
			model->AddSurface( surf );
		}
	}
}
