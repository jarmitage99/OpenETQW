#ifndef __GAME_ETQW_ENTITIES_H__
#define __GAME_ETQW_ENTITIES_H__

#include "Entity.h"
#include "Projectile.h"

extern idCVar g_etqwTeam;

class idPlayer;

idEntity *		Etqw_SelectSpawnPoint( const char *teamName );

const char *	Etqw_RemapSpawnClass( const char *spawnClass, const idDict &args );

class etqwLODEntity : public idEntity {
public:
	CLASS_PROTOTYPE( etqwLODEntity );

							etqwLODEntity( void );
	virtual					~etqwLODEntity( void );

	void					Spawn( void );

private:
	void					AddClipModel( const char *modelName, const idVec3 &origin, const idMat3 &axis );

	idList<qhandle_t>		renderHandles;
	idList<renderEntity_t>	renderEntities;
	idList<idClipModel *>	clipModels;
};

struct etqwImposterView_t {
	idVec2					rectMin;
	idVec2					rectMax;
	idVec2					texCoords[4];
};

class idDeclEtqwImposter : public idDecl {
public:
	virtual size_t			Size( void ) const { return sizeof( idDeclEtqwImposter ); }
	virtual const char *	DefaultDefinition( void ) const { return "{}"; }
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	const idMaterial *		material;
	idVec3					origin;
	float					scaleX;
	float					scaleY;
	int						numAngles;
	idList<etqwImposterView_t> views;
};

void Etqw_RegisterImposterDecls( void );

extern idCVar g_etqwSpec;
int Etqw_SpecLevel( const char *spec );

class etqwInstStatic : public idEntity {
public:
	CLASS_PROTOTYPE( etqwInstStatic );

							etqwInstStatic( void );
	virtual					~etqwInstStatic( void );

	void					Spawn( void );

protected:
	struct imposterPlacement_t {
		idVec3				origin;
		idMat3				axis;
		idVec3				clusterCenter;
		float				switchDist;
		float				maxDist;
	};
	void					AddImposterModel( const idDeclEtqwImposter *imposter, const idList<imposterPlacement_t> &placements );

	idList<idRenderModel *>	mergedModels;
	idList<qhandle_t>		mergedHandles;
	idList<idClipModel *>	clipModels;
};

class idDeclEtqwStuffType : public idDecl {
public:
	virtual size_t			Size( void ) const { return sizeof( idDeclEtqwStuffType ); }
	virtual const char *	DefaultDefinition( void ) const { return "{ }"; }
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void ) { models.Clear(); }

	idStrList				models;
};

class etqwStuffSystem : public idEntity {
public:
	CLASS_PROTOTYPE( etqwStuffSystem );

							~etqwStuffSystem( void );
	void					Spawn( void );
};

class etqwModelStatic : public idEntity {
public:
	CLASS_PROTOTYPE( etqwModelStatic );

	void					Spawn( void );
};

class etqwFlare : public idEntity {
public:
	CLASS_PROTOTYPE( etqwFlare );

							etqwFlare( void );
	virtual					~etqwFlare( void );

	void					Spawn( void );

private:
	static bool				ModelCallback( renderEntity_t *renderEntity, const renderView_t *renderView );
	void					BuildModel( renderEntity_t *renderEntity, const renderView_t *renderView ) const;

	float					depth;
	float					width;
	float					height;
	float					endWidth;
	float					endHeight;
	int						slices;
	const idMaterial *		material;
	idRenderModel *			flareModel;
};

class etqwProjectile : public idProjectile {
public:
	CLASS_PROTOTYPE( etqwProjectile );

	void					Spawn( void );
	virtual void			Launch( const idVec3 &start, const idVec3 &dir, const idVec3 &pushVelocity, const float timeSinceFire = 0.0f, const float launchPower = 1.0f, const float dmgPower = 1.0f );
	virtual void			Think( void );
	virtual bool			Collide( const trace_t &collision, const idVec3 &velocity );
	virtual void			Explode( const trace_t &collision, idEntity *ignore );
	virtual bool			GetPhysicsToVisualTransform( idVec3 &origin, idMat3 &axis );
	void					SetEnemy( idEntity* newEnemy );
	idEntity*				GetEnemy( void ) const { return enemy.GetEntity(); }
	virtual void			WriteToSnapshot( idBitMsgDelta &msg ) const;
	virtual void			ReadFromSnapshot( const idBitMsgDelta &msg );

private:
	void					Thrust( void );

	idEntityPtr< idEntity >	enemy;
	int						netEnemySpawnId;
	float					launchSpeed;
	int						thrustStartTime;
	int						targetForgetTime;
	bool					thrustOn;
	bool					faceVelocitySet;
	idMat3					visualAxes;
};

class etqwProp : public idAnimatedEntity {
public:
	CLASS_PROTOTYPE( etqwProp );

	void					Spawn( void );
	virtual void			GetImpactInfo( idEntity *ent, int id, const idVec3 &point, impactInfo_t *info );
};

struct etqwPathPoint_t {
	idVec3					origin;
	idMat3					axis;
};

class etqwScriptEntity : public idAnimatedEntity {
public:
	CLASS_PROTOTYPE( etqwScriptEntity );

							etqwScriptEntity( void );
	virtual					~etqwScriptEntity( void );

	void					Spawn( void );
	void					SetActive( bool value ) { active = value; }
	bool					IsActive( void ) const { return active; }
	bool					IsTerritory( void ) const;
	bool					RetailClipModel( void ) const;
	virtual void			Damage( idEntity *inflictor, idEntity *attacker, const idVec3 &dir, const char *damageDefName, const float damageScale, const int location );
	virtual void			GetImpactInfo( idEntity *ent, int id, const idVec3 &point, impactInfo_t *info );
	virtual bool			Collide( const trace_t &collision, const idVec3 &velocity );

	idList< etqwPathPoint_t >	pathPoints;
	float					lastPathPosition;
	float					lastPathLength;
	int						lastPathPoint;

	float					PathGetLength( void ) const;
	const idVec3&			PathGetPoint( int index ) const;
	void					PathGetPosition( float position, idVec3& result );
	void					PathGetDirection( float position, idVec3& result );
	void					PathGetAxes( float position, idMat3& result );
	void					LevelPathSegment( float maxSlope, int startPoint, int endPoint, bool reverse );

	idAngles				remoteDeltaAngles;
	idVec3					cachedBombAccel;
	float					cachedBombFallTime;
	int						teamDamageDone;

	virtual void			PostThink( void );
	virtual void			Present( void );
	virtual void			Hide( void );
	virtual void			WriteToSnapshot( idBitMsgDelta &msg ) const;
	virtual void			ReadFromSnapshot( const idBitMsgDelta &msg );
	virtual void			ClientPredictionThink( void );
	virtual void			OnPlayerEntered( idPlayer* player, int index ) { }
	virtual void			OnPlayerExited( idPlayer* player, int index ) { }

	idPlayer*				GetBoundPlayer( int index ) const;
	int						GetPlayerPosition( const idPlayer* player ) const;
	bool					FindPositionForPlayer( idPlayer* player );
	bool					ExitPlayer( idPlayer* player, bool force );
	bool					OnUsed( idPlayer* player, float distance );
	bool					GetPlayerView( const idPlayer* player, idVec3& origin, idMat3& axis, float& fov ) const;
	void					ClampPlayerViewAngles( idPlayer* player, const idAngles& oldViewAngles ) const;

	idLinkList< etqwScriptEntity >	postThinkNode;

protected:
	void					InitUsableInterface( void );
	void					FreeUsableInterface( void );
	void					AddToPostThink( void );

private:
	bool					active;
	idPhysics*				ownedPhysics;
	struct etqwUsableInterface_s*	usable;
	idClipModel*			combatModel;

	void					LinkCombat( void );
};

void					Etqw_ScriptEntityPostThink( void );
etqwScriptEntity*		Etqw_PlayerScriptProxy( const idPlayer* player );

class rvEffect;

class etqwRepairDrone : public etqwScriptEntity {
public:
	CLASS_PROTOTYPE( etqwRepairDrone );

							etqwRepairDrone( void );
	virtual					~etqwRepairDrone( void );

	void					Spawn( void );
	virtual void			Think( void );
	virtual void			ClientPredictionThink( void );
	virtual void			WriteToSnapshot( idBitMsgDelta &msg ) const;
	virtual void			ReadFromSnapshot( const idBitMsgDelta &msg );

	void					MoveTo( const idVec3& newOrigin, float timeDelta );
	void					SetEffectOrigins( const idVec3& start, const idVec3& end, bool active );
	void					HideThrusters( void );
	void					Disable( void );
	void					SetFriction( float linear, float angular, float contact );

	idEntityPtr< idEntity >	repairTarget;
	idEntityPtr< idEntity >	ownerEntity;

private:
	void					UpdateMove( void );
	void					UpdateEffects( void );

	idPhysics_RigidBody		physicsObj;
	idVec3					moveToOrigin;
	idVec3					moveFromOrigin;
	idVec3					moveVelocity;
	float					moveToTime;
	float					moveFromTime;
	idVec3					jetOffsets[ 4 ];
	float					throttleVelScale;
	float					throttleMin;
	float					throttleMax;
	float					velocityToAngle;
	float					directionRecovery;
	float					angleMax;
	float					angleToForce;
	float					maxSideVel;
	float					maxUpVel;
	float					lastThrottle;
	idVec3					effectStart;
	idVec3					effectEnd;
	bool					effectActive;
	idEntityPtr< rvEffect >	beamEffect;
	idEntityPtr< rvEffect >	engineEffect;
	int						netRepairTargetId;
	int						netOwnerId;
};

class etqwDeliveryVehicle : public etqwScriptEntity {
public:
	CLASS_PROTOTYPE( etqwDeliveryVehicle );

	void					Spawn( void );
	virtual void			Think( void );

	void					StartMagog( bool deliver, float startTime, float pathSpeed, float leadTime, const idVec3& endPoint, float itemRotation );
	void					StartJotun( bool deliver, float startTime, float pathSpeed, float leadTime );

private:
	void					Jotun_Think( void );
	void					Jotun_DoMove( const idVec3& aheadPointIdeal, const idVec3& aheadPointDirIdeal, const idVec3& endPoint, bool levelOut, bool leaving, float pathSpeed );
	void					Magog_Think( void );
	void					Magog_DoMove( const idVec3& aheadPoint, const idVec3& aheadPointDir, float maxYawScale, bool orientToEnd, bool clampRoll, bool slowNearEnd );

	int						vehicleMode;
	int						deliveryMode;
	int						modeStartTime;
	float					lastRollAccel;
	idVec3					endPoint;
	float					pathSpeed;
	float					pathLength;
	float					leadTime;
	float					maxZVel;
	float					maxZAccel;
	float					itemRotation;
};

class etqwPlayZoneEntity : public idEntity {
public:
	CLASS_PROTOTYPE( etqwPlayZoneEntity );

	void					Spawn( void );
};

class etqwPlayZoneMarker : public idEntity {
public:
	CLASS_PROTOTYPE( etqwPlayZoneMarker );

	void					Spawn( void );
};

class etqwAASObstacle : public idEntity {
public:
	CLASS_PROTOTYPE( etqwAASObstacle );

	void					Spawn( void );

private:
	void					Event_Activate( idEntity* activator );
	void					ChangeAreaState( void );

	bool					enabled;
	int						team;
};

class etqwVehiclePad : public idEntity {
public:
	CLASS_PROTOTYPE( etqwVehiclePad );

	void					Spawn( void );
	virtual void			Think( void );

private:
	int						spawnTime;
	bool					spawned;
	idEntity *				vehicle;
};

class etqwTeamInfo;
etqwScriptEntity *	Etqw_TerritoryForPoint( const idVec3& point, etqwTeamInfo* team, bool requireTeam, bool requireActive );

class idPlayer;
void				Etqw_InterpolateSample( void );
bool				Etqw_BulletWaterImpact( const idDict& dict, const idVec3& start, const idVec3& end, idEntity* ignore );
idEntity*			Etqw_EntityForSpawnId( int spawnId );
void				Etqw_InterpolateSnapshot( int sequence, int snapshotTime );
void				Etqw_ApplySyncedScriptState( void );
void				Etqw_QueueClientHealthChange( idEntity* ent, int oldHealth, int newHealth );
void				Etqw_WriteSyncedScriptFields( const idEntity* ent, idBitMsgDelta& msg );
void				Etqw_ReadSyncedScriptFields( idEntity* ent, const idBitMsgDelta& msg );
void				Etqw_WriteTeamsToSnapshot( idBitMsgDelta& msg );
void				Etqw_ReadTeamsFromSnapshot( const idBitMsgDelta& msg );
bool				Etqw_SnapshotInterpolated( const idEntity *ent );
void				Etqw_InterpolateDraw( float fraction );
void				Etqw_InterpolateViewAngles( bool valid, const float angles[3] );
void				Etqw_InterpolateCorrected( void );
idPlayer *				Etqw_InterpolateViewPlayer( void );
const renderView_t *	Etqw_InterpolatedView( idPlayer *player, renderView_t &interpolated );

#endif
