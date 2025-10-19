#ifndef __GAME_BSE_H__
#define __GAME_BSE_H__

#include "framework/DeclManager.h"
#include "Entity.h"

class idMaterial;
class idRenderModel;
class idSoundShader;

extern idCVar bse_enabled;
extern idCVar bse_debug;
extern idCVar bse_maxParticles;

class rvBSETable {
public:
	float					Lookup( float index ) const;

	idStr					name;
	bool					clamp;
	bool					snap;
	idList<float>			values;
};

const rvBSETable *			BSE_FindTable( const char *name );

typedef enum {
	SEG_NONE = 0,
	SEG_EFFECT,
	SEG_EMITTER,
	SEG_SPAWNER,
	SEG_TRAIL,
	SEG_SOUND,
	SEG_DECAL,
	SEG_LIGHT,
	SEG_DELAY,
	SEG_SHAKE,
	SEG_TUNNEL
} bseSegmentType_t;

typedef enum {
	PTYPE_NONE = 0,
	PTYPE_SPRITE,
	PTYPE_LINE,
	PTYPE_ORIENTED,
	PTYPE_DECAL,
	PTYPE_MODEL,
	PTYPE_LIGHT,
	PTYPE_ELECTRICITY,
	PTYPE_LINKED,
	PTYPE_ORIENTEDLINKED,
	PTYPE_DEBRIS
} bseParticleType_t;

typedef enum {
	BSE_DOMAIN_NONE = 0,
	BSE_DOMAIN_POINT,
	BSE_DOMAIN_LINE,
	BSE_DOMAIN_BOX,
	BSE_DOMAIN_SPHERE,
	BSE_DOMAIN_CYLINDER,
	BSE_DOMAIN_SPIRAL,
	BSE_DOMAIN_MODEL
} bseDomainType_t;

typedef enum {
	BSE_PARM_POSITION = 0,
	BSE_PARM_DIRECTION,
	BSE_PARM_VELOCITY,
	BSE_PARM_ACCELERATION,
	BSE_PARM_FRICTION,
	BSE_PARM_TINT,
	BSE_PARM_FADE,
	BSE_PARM_SIZE,
	BSE_PARM_ROTATE,
	BSE_PARM_ANGLE,
	BSE_PARM_OFFSET,
	BSE_PARM_LENGTH,
	BSE_PARM_WINDSTRENGTH,
	BSE_PARM_COUNT
} bseParm_t;

const int BSE_MAX_DOMAIN_VALUES	= 12;

class rvBSEDomain {
public:
							rvBSEDomain( void ) { Clear(); }
	void					Clear( void );
	idVec4					Sample( int components, idRandom &random ) const;
	void					AddBounds( int components, idBounds &bounds ) const;

	bseDomainType_t			type;
	int						numValues;
	float					values[BSE_MAX_DOMAIN_VALUES];
	bool					relative;
	bool					useEndOrigin;
	bool					cone;
	bool					surface;
};

class rvBSEEnvelope {
public:
							rvBSEEnvelope( void ) { Clear(); }
	void					Clear( void );
	bool					IsSet( void ) const { return set; }
	float					Evaluate( float fraction, int component ) const;

	bool					set;
	const rvBSETable *		table;
	idVec4					count;
	idVec4					offset;
};

class rvBSEParm {
public:
	void					Clear( void ) { start.Clear(); end.Clear(); envelope.Clear(); }

	rvBSEDomain				start;
	rvBSEDomain				end;
	rvBSEEnvelope			envelope;
};

class rvParticleTemplate {
public:
							rvParticleTemplate( void ) { Init(); }
	void					Init( void );
	int						NumComponents( int parm ) const;

	int						type;
	idStr					materialName;
	idStr					modelName;
	const idMaterial *		material;
	idRenderModel *			model;
	bool					additive;
	idVec2					duration;
	idVec2					gravity;
	float					windDeviationAngle;
	int						numFrames;
	float					tiling;
	int						trailType;
	idVec2					trailTime;
	idVec2					trailCount;
	float					trailScale;
	idStr					trailMaterialName;
	const idMaterial *		trailMaterial;
	bool					persist;
	bool					parentVelocity;
	bool					generatedLine;
	bool					shadows;
	bool					fadeIn;
	int						fork;
	idVec3					forkMins;
	idVec3					forkMaxs;
	idVec3					jitterSize;
	float					jitterRate;
	const rvBSETable *		jitterTable;
	idStr					entityDefName;
	rvBSEParm				parms[BSE_PARM_COUNT];
};

class rvSegmentTemplate {
public:
							rvSegmentTemplate( void ) { Init(); }
	void					Init( void );
	bool					HasParticles( void ) const;

	idStr					name;
	int						type;
	idVec2					startTime;
	idVec2					duration;
	idVec2					count;
	bool					hasDensity;
	idVec2					volume;
	idVec2					freqShift;
	int						decalAxis;
	idStr					soundShaderName;
	const idSoundShader *	soundShader;
	idStrList				effects;
	bool					locked;
	bool					constant;
	bool					orientateIdentity;
	bool					inverseDrawOrder;
	bool					attenuateEmitter;
	bool					inverseAttenuateEmitter;
	idVec2					attenuation;
	rvParticleTemplate		particle;
};

class rvDeclEffect : public idDecl {
public:
							rvDeclEffect( void );
	virtual					~rvDeclEffect( void );

	virtual size_t			Size( void ) const;
	virtual const char *	DefaultDefinition( void ) const;
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	void					Precache( void ) const;

	float					size;
	float					cutOffDistance;
	float					loopDuration;
	float					maxDuration;
	idBounds				localBounds;
	idList<rvSegmentTemplate> segments;

private:
	bool					ParseSegment( idLexer &src, int segmentType );
	bool					ParseParticle( idLexer &src, rvParticleTemplate &particle, int particleType );
	bool					ParseParmGroup( idLexer &src, rvParticleTemplate &particle, int group );
	void					Finish( void );
};

const rvDeclEffect *		BSE_FindEffect( const char *name, bool makeDefault = false );

typedef struct bseParticle_s {
	int						segment;
	float					spawnTime;
	float					life;
	float					spawnFraction;
	int						frameSeed;
	idVec3					origin;
	idMat3					axis;
	idVec3					position;
	idVec3					velocity;
	idVec3					acceleration;
	float					friction;
	float					gravity;
	bool					lengthToEnd;
	idVec4					start[BSE_PARM_COUNT];
	idVec4					end[BSE_PARM_COUNT];

	idVec3					worldPos;
	idVec3					worldEnd;
	idMat3					worldAxis;
	idVec4					size;
	idVec4					rotate;
	idVec4					color;
	float					fraction;
} bseParticle_t;

typedef struct bseSegmentState_s {
	float					start;
	float					end;
	float					rate;
	float					nextSpawn;
	bool					triggered;
	bool					done;
	qhandle_t				lightHandle;
	float					lightSpawn;
	float					lightLife;
	idVec4					lightStart[BSE_PARM_COUNT];
	idVec4					lightEnd[BSE_PARM_COUNT];
} bseSegmentState_t;

class rvEffect;

class rvBSE {
public:
							rvBSE( void );
							~rvBSE( void );

	void					Init( const rvDeclEffect *decl, rvEffect *owner, int startTime, bool loop, int seed );
	void					Stop( void );
	void					FreeLights( void );

	bool					Update( int gameTime, const idVec3 &origin, const idMat3 &axis );

	void					BuildModel( idRenderModel *model, const idVec3 &modelOrigin, const renderView_t *view ) const;

	const idBounds &		GetBounds( void ) const { return bounds; }
	int						NumParticles( void ) const { return particles.Num(); }
	int						GetStartTime( void ) const { return startTime; }
	bool					IsStopped( void ) const { return stopped; }

	void					SetEndOrigin( const idVec3 &end ) { endOrigin = end; hasEndOrigin = true; }
	const idVec3 &			GetEndOrigin( void ) const { return endOrigin; }
	void					SetColor( const idVec3 &c ) { color = c; }
	void					SetAlpha( float a ) { alpha = a; }
	void					SetBrightness( float b ) { brightness = b; }
	void					SetLoop( bool value ) { loop = value; }

private:
	void					StartIteration( float time );
	void					UpdateSegment( int index, float time );
	void					SpawnParticle( int segmentIndex, float time, float spawnFraction );
	void					EvaluateParticle( bseParticle_t &p, float time ) const;
	float					SegmentAttenuation( const rvSegmentTemplate &seg ) const;
	void					TriggerSegment( int index, float time );
	void					SpawnDebris( const bseParticle_t &p, const idStr &entityDefName ) const;
	void					UpdateLight( int index, float time );
	void					FrameAt( float time, idVec3 &org, idMat3 &ax ) const;

	const rvDeclEffect *	decl;
	rvEffect *				owner;
	idRandom				random;
	int						startTime;
	float					time;
	float					iterationEnd;
	bool					loop;
	bool					stopped;
	bool					hasEndOrigin;
	idVec3					endOrigin;
	float					brightness;
	idVec3					color;
	float					alpha;

	idVec3					curOrigin;
	idMat3					curAxis;
	idVec3					prevOrigin;
	float					prevTime;

	idList<bseSegmentState_t> segStates;
	idList<bseParticle_t>	particles;
	idBounds				bounds;
};

class rvEffect : public idEntity {
public:
	CLASS_PROTOTYPE( rvEffect );

							rvEffect( void );
	virtual					~rvEffect( void );

	void					Spawn( void );
	void					Save( idSaveGame *savefile ) const;
	void					Restore( idRestoreGame *savefile );

	virtual void			Think( void );

	bool					Play( const rvDeclEffect *effect, bool loop, const idVec3 *endOrigin = NULL );
	void					Stop( bool removeWhenDone = true );

	void					SetEndOrigin( const idVec3 &end );
	idVec3					GetEndOrigin( void ) const;
	void					SetLooping( bool looping );
	bool					IsLooping( void ) const { return loop; }
	void					SetEffectColor( const idVec4 &color );
	void					SetAttenuation( float attenuation );
	float					GetAttenuation( void ) const { return attenuation; }
	void					SetRemoveWhenDone( bool remove ) { removeWhenDone = remove; }
	void					DetachRotationBind( void );
	void					SetWorldAxis( const idMat3 &axis );

	int						PlaySoundSegment( const idSoundShader *shader, float volume, float pitch );

	static bool				ModelCallback( renderEntity_t *renderEntity, const renderView_t *renderView );

private:
	void					FreeEffect( void );
	void					Event_Activate( idEntity *activator );

	const rvDeclEffect *	effect;
	rvBSE *					bse;
	bool					loop;
	float					attenuation;
	bool					removeWhenDone;
	int						soundEndTime;
	int						soundCount;
	int						lastModelTime;
	bool					geometryDirty;
	idRenderModel *			renderModel;
	bool					axisUnbound;
	idMat3					unboundAxis;
};

void						BSE_Init( void );

rvEffect *					BSE_PlayBoundEffect( idEntity *master, const char *effectName );
void						BSE_StopBoundEffects( idEntity *master );
const char *				BSE_SurfaceEffect( const idDict &dict, const char *key, const contactInfo_t &contact );
rvEffect *					BSE_PlayImpactEffect( const idDict &dict, const char *key, const trace_t &trace );

#endif
