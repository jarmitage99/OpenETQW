#ifndef __GAME_ETQW_BOTWORLD_H__
#define __GAME_ETQW_BOTWORLD_H__

const int ETQW_BOT_NUM_TEAMS = 2;

const int ETQW_BOT_BASE_ACTION = 1;
const int ETQW_BOT_BBOX_ACTION = 2;
const int ETQW_BOT_TARGET_ACTION = 4;

struct etqwBotAction_t {
	int			baseActionType;
	idStr		name;
	idVec3		origin;
	float		radius;
	int			groupID;
	bool		active;
	bool		activeForever;
	bool		priority;
	int			humanGoal;
	int			stroggGoal;
	int			vehicleType;
	int			teamOwner;
	int			posture;
	int			activateTime;
	int			state;
	bool		objState;
	bool		hasBBox;
	idBox		actionBBox;
	int			deployableType;
	int			actionTime;
	int			weaponType;
	bool		soldierOnly;
	idList< idVec3 >	lookTargets;
	int			baseHumanGoal;
	int			baseStroggGoal;
};

struct etqwBotNode_t {
	idStr		name;
	idVec3		origin;
	float		radius;
	int			team;
	bool		active;
	int			flags;
	idList< int >	links;
	idList< float >	linkCosts;
};

const int ETQW_BOT_NODE_PERSONAL = 1;
const int ETQW_BOT_NODE_GROUND = 2;
const int ETQW_BOT_NODE_WATER = 16;

const int ETQW_BOT_MAX_MINES = 3;
const int ETQW_BOT_MAX_GRENADES = 6;
const int ETQW_BOT_TARGET_ARTILLERY = 0;
const int ETQW_BOT_TARGET_ROCKETS = 1;
const int ETQW_BOT_TARGET_SSM = 2;
const int ETQW_BOT_MAX_ITEMS = 8;
const int ETQW_BOT_MAX_CHARGES = MAX_CLIENTS * 2;
const int ETQW_BOT_MAX_TARGET_TIME = 10000;
const int ETQW_BOT_REQUEST_CONSIDER_TIME = 5000;
const int ETQW_BOT_FOLLOW_MATE_TIMELIMIT = 120000;
const float ETQW_BOT_TOO_CLOSE_TO_GOAL_TO_FOLLOW_DIST = 1000.0f;
const float ETQW_BOT_ITEM_RANGE = 900.0f;
const float ETQW_BOT_SUPPLY_MATE_DIST = 250.0f;
const float ETQW_BOT_SUPPLY_BASE_CHARGE = 80.0f;
const int ETQW_BOT_SUPPLY_NBG_HEALTH = 60;
const int ETQW_BOT_SUPPLY_SELF_TIME = 1200;
const float ETQW_BOT_MAX_RIDE_DIST = 6000.0f;
const int ETQW_BOT_ACTION_LANDMINE = 14;
const int ETQW_BOT_ACTION_DROP_DEPLOYABLE = 27;
const int ETQW_BOT_ACTION_DEFENSE_MINE = 30;
const int ETQW_BOT_ACTION_DROP_PRIORITY_DEPLOYABLE = 38;
const int ETQW_BOT_DEPLOY_ARTILLERY = 1;
const int ETQW_BOT_DEPLOY_ROCKET_ARTILLERY = 2;
const int ETQW_BOT_DEPLOY_NUKE = 4;
const int ETQW_BOT_DEPLOY_APT = 8;
const int ETQW_BOT_DEPLOY_AVT = 16;
const int ETQW_BOT_DEPLOY_RADAR = 32;
const int ETQW_BOT_DEPLOY_AIT = 64;
const int ETQW_BOT_DEPLOY_DELAY = 60000;
const int ETQW_BOT_VEHICLE_NODE_TIMEOUT = 10000;
const int ETQW_BOT_VEHICLE_PROGRESS_TIME = 30000;
const float ETQW_BOT_PATH_REACHED = 8.0f;
const float ETQW_BOT_PATH_LOOKAHEAD = 24.0f;
const float ETQW_BOT_VEHICLE_PROGRESS_DIST = 512.0f;
const float ETQW_BOT_VEHICLE_GRAB_RANGE = 2500.0f;
const float ETQW_BOT_VEHICLE_GRAB_GOAL_DIST = 3000.0f;
const float ETQW_BOT_VEHICLE_LEAVE_GOAL_DIST = 500.0f;
const int ETQW_BOT_VEHICLE_IGNORE_TIME = 15000;
const float ETQW_BOT_WALKING_SPEED = 78.0f;
const float ETQW_BOT_DECAY_HUMAN_RANGE = 300.0f;
const int ETQW_BOT_DECAY_BLOCK_TIME = 5000;
const float ETQW_BOT_OBSTACLE_SEEK_DIST = 1024.0f * 0.9f;
const float ETQW_BOT_OBSTACLE_CULL_DIST = 4096.0f;
const int ETQW_BOT_FIX_MCP_TIME = 600000;
const int ETQW_BOT_MCP_BOARD_TIME = 1000;
const int ETQW_BOT_MCP_BOARDERS = 2;
const float ETQW_BOT_MEDIC_RANGE = 1500.0f;
const int ETQW_BOT_REVIVE_TIME = 15000;
const int ETQW_BOT_REVIVE_REACHED_TIME = 9000;
const int ETQW_BOT_MEDIC_IGNORE_TIME = 15000;
const int ETQW_BOT_REVIVE_UNDER_ATTACK_TIME = 1000;
const float ETQW_BOT_REVIVE_DIST = 65.0f;
const float ETQW_BOT_REVIVE_TOOL_DIST = 700.0f;
const int ETQW_BOT_TIME_BEFORE_CHARGE_BLOWS_AWARENESS_TIME = 4;
const int ETQW_BOT_MAX_CARRYABLES = 4;
const int ETQW_BOT_MAX_SPAWNHOSTS = 20;
const int ETQW_BOT_SMOKE_GRENADE_LIFETIME = 32000;

struct etqwBotClientState_t {
	bool						hasTeleporterInWorld;
	idEntityPtr< idEntity >		landMines[ ETQW_BOT_MAX_MINES ];
	bool						landMineArmed[ ETQW_BOT_MAX_MINES ];
	bool						landMineSpotted[ ETQW_BOT_MAX_MINES ];
	idEntityPtr< idEntity >		grenades[ ETQW_BOT_MAX_GRENADES ];
	idVec3						artyOrigin;
	float						artyRadius;
	int							artyDeathTime;
	idEntityPtr< idEntity >		covertTool;
	idEntityPtr< idEntity >		supplyCrate;
	idEntityPtr< idEntity >		packs[ ETQW_BOT_MAX_ITEMS ];
	idEntityPtr< idEntity >		airstrike;
	idVec3						airstrikeOrigin;
	int							airstrikeTime;
	idEntityPtr< idEntity >		killTarget;
	int							killTargetUpdateTime;
	idEntityPtr< idEntity >		repairTarget;
	int							repairTargetUpdateTime;
	idEntityPtr< idEntity >		pickupTarget;
	int							pickupRequestTime;
	idEntityPtr< idEntity >		escort;
	int							escortRequestTime;
};

struct etqwBotCharge_t {
	idEntityPtr< idEntity >	ent;
	int			ownerNum;
	int			team;
	bool		armed;
	int			explodeTime;
	idVec3		origin;
};

struct etqwBotCarryable_t {
	int			entNum;
	int			spawnID;
	int			parentActionNum;
	int			ownerTeam;
	bool		onGround;
	int			carrierEntNum;
	idVec3		origin;
};

struct etqwBotSmokeGrenade_t {
	idEntityPtr< idEntity >	ent;
	int			birthTime;
	idVec3		origin;
	float		xySpeed;
};

struct etqwBotRoute_t {
	idStr		name;
	int			groupID;
	bool		active;
};

struct etqwBotGoalInfo_t {
	int			attackingTeam;
	int			criticalClass[ ETQW_BOT_NUM_TEAMS ];
	int			primaryAction[ ETQW_BOT_NUM_TEAMS ];
	bool		useRearSpawn[ ETQW_BOT_NUM_TEAMS ];
	float		rearSpawnPercentage[ ETQW_BOT_NUM_TEAMS ];
	float		retreatTime[ ETQW_BOT_NUM_TEAMS ];
	bool		minePlantIsPriority[ ETQW_BOT_NUM_TEAMS ];
	float		sightDist;
	bool		gameIsOnFinalObjective;
	int			neededClass[ ETQW_BOT_NUM_TEAMS ];
	idEntityPtr< idEntity >	rearSpawn[ ETQW_BOT_NUM_TEAMS ];
};

class etqwBotWorld {
public:
	void						Clear( void );
	void						LoadMap( const char* mapName );

	int							FindAction( const char* name ) const;
	int							FindRoute( const char* name ) const;
	void						LoadNodes( const char* fileName );
	void						ActivateNodes( const char* name, bool activate );
	void						SetNodeTeam( const char* name, int team );
	int							NearestNode( const idVec3& origin, int team, int vehicleFlags ) const;
	bool						NodePath( const idVec3& start, const idVec3& goal, int team, int vehicleFlags, idList< idVec3 >& points ) const;

	idList< etqwBotAction_t >	actions;
	idList< etqwBotRoute_t >	routes;
	idList< etqwBotNode_t >		nodes;
	etqwBotGoalInfo_t			goals;
	etqwBotClientState_t		clients[ MAX_CLIENTS ];
	etqwBotCarryable_t			carryables[ ETQW_BOT_MAX_CARRYABLES ];
	idEntityPtr< idEntity >		spawnHosts[ ETQW_BOT_MAX_SPAWNHOSTS ];
	etqwBotSmokeGrenade_t		smokeGrenades[ MAX_CLIENTS ];
	etqwBotCharge_t				charges[ ETQW_BOT_MAX_CHARGES ];
};

extern etqwBotWorld etqwBotWorldState;

idEntity*	Etqw_BotOwnedDeployable( idPlayer* player );

#endif
