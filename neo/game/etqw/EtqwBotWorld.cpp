#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/FileSystem.h"
#include "Game_local.h"
#include "Entity.h"
#include "Player.h"

#include "etqw/EtqwBotWorld.h"
#include "etqw/EtqwRules.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwBots.h"
#include "etqw/EtqwAAS.h"
#include "etqw/EtqwDamage.h"
#include "etqw/EtqwVehicle.h"
#include "etqw/EtqwDisguise.h"
#include "etqw/EtqwUiHooks.h"
#include "etqw/script/Script_ScriptObject.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_Program.h"
#include "etqw/script/Script_Events.h"

extern idCVar bot_allowClassChanges;

etqwBotWorld etqwBotWorldState;

void etqwBotWorld::Clear( void ) {
	actions.Clear();
	routes.Clear();
	nodes.Clear();
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		clients[ i ].hasTeleporterInWorld = false;
		for ( int j = 0; j < ETQW_BOT_MAX_MINES; j++ ) {
			clients[ i ].landMines[ j ] = NULL;
			clients[ i ].landMineArmed[ j ] = false;
			clients[ i ].landMineSpotted[ j ] = false;
		}
		for ( int j = 0; j < ETQW_BOT_MAX_GRENADES; j++ ) {
			clients[ i ].grenades[ j ] = NULL;
		}
		clients[ i ].artyOrigin.Zero();
		clients[ i ].artyRadius = 0.0f;
		clients[ i ].artyDeathTime = 0;
		clients[ i ].covertTool = NULL;
		clients[ i ].supplyCrate = NULL;
		for ( int j = 0; j < ETQW_BOT_MAX_ITEMS; j++ ) {
			clients[ i ].packs[ j ] = NULL;
		}
		clients[ i ].airstrike = NULL;
		clients[ i ].airstrikeOrigin.Zero();
		clients[ i ].airstrikeTime = 0;
		clients[ i ].killTarget = NULL;
		clients[ i ].killTargetUpdateTime = 0;
		clients[ i ].repairTarget = NULL;
		clients[ i ].repairTargetUpdateTime = 0;
		clients[ i ].pickupTarget = NULL;
		clients[ i ].pickupRequestTime = 0;
		clients[ i ].escort = NULL;
		clients[ i ].escortRequestTime = 0;
		smokeGrenades[ i ].ent = NULL;
		smokeGrenades[ i ].birthTime = -ETQW_BOT_SMOKE_GRENADE_LIFETIME;
		smokeGrenades[ i ].origin.Zero();
		smokeGrenades[ i ].xySpeed = 0.0f;
	}
	for ( int i = 0; i < ETQW_BOT_MAX_CHARGES; i++ ) {
		charges[ i ].ent = NULL;
		charges[ i ].ownerNum = -1;
		charges[ i ].team = -1;
		charges[ i ].armed = false;
		charges[ i ].explodeTime = 0;
		charges[ i ].origin.Zero();
	}
	for ( int i = 0; i < ETQW_BOT_MAX_CARRYABLES; i++ ) {
		carryables[ i ].entNum = 0;
		carryables[ i ].spawnID = -1;
		carryables[ i ].parentActionNum = -1;
		carryables[ i ].ownerTeam = -1;
		carryables[ i ].onGround = false;
		carryables[ i ].carrierEntNum = -1;
		carryables[ i ].origin.Zero();
	}
	for ( int i = 0; i < ETQW_BOT_MAX_SPAWNHOSTS; i++ ) {
		spawnHosts[ i ] = NULL;
	}
	goals.attackingTeam = -1;
	for ( int i = 0; i < ETQW_BOT_NUM_TEAMS; i++ ) {
		goals.criticalClass[ i ] = -1;
		goals.primaryAction[ i ] = -1;
		goals.useRearSpawn[ i ] = false;
		goals.rearSpawnPercentage[ i ] = 0.0f;
		goals.retreatTime[ i ] = 0.0f;
		goals.minePlantIsPriority[ i ] = false;
		goals.neededClass[ i ] = -1;
		goals.rearSpawn[ i ] = NULL;
	}
	goals.sightDist = 0.0f;
	goals.gameIsOnFinalObjective = false;
}

static bool ReadEntity( idLexer& src, idDict& dict ) {
	idToken key, value;
	dict.Clear();
	if ( !src.ReadToken( &key ) ) {
		return false;
	}
	if ( key != "{" ) {
		src.Warning( "expected '{' found '%s'", key.c_str() );
		return false;
	}
	while ( src.ReadToken( &key ) ) {
		if ( key == "}" ) {
			return true;
		}
		if ( !src.ReadToken( &value ) ) {
			return false;
		}
		dict.Set( key, value );
	}
	return false;
}

void etqwBotWorld::LoadMap( const char* mapName ) {
	Clear();
	idStr fileName = mapName;
	fileName.StripFileExtension();
	fileName += ".bot_entities";

	idLexer src( LEXFL_NOSTRINGCONCAT | LEXFL_NOSTRINGESCAPECHARS | LEXFL_ALLOWPATHNAMES );
	if ( !src.LoadFile( fileName ) ) {
		gameLocal.Printf( "no bot entities: %s\n", fileName.c_str() );
		return;
	}
	if ( src.CheckTokenString( "Version" ) ) {
		src.ParseInt();
	}
	idDict dict;
	idStrList bboxTargets;
	idStrList lookTargets;
	idList< idVec3 > lookOrigins;
	idList< idBox > bboxes;
	while ( ReadEntity( src, dict ) ) {
		const char* classname = dict.GetString( "classname" );
		if ( idStr::Icmp( classname, "bot_action" ) == 0 ) {
			etqwBotAction_t& a = actions.Alloc();
			a.baseActionType = ETQW_BOT_BASE_ACTION;
			a.name = dict.GetString( "name" );
			a.origin = dict.GetVector( "origin" );
			a.radius = dict.GetFloat( "radius", "120" );
			a.groupID = dict.GetInt( "groupID", "0" );
			a.active = dict.GetBool( "active", "0" );
			a.activeForever = dict.GetBool( "activeForever", "0" );
			a.priority = dict.GetBool( "priority", "1" );
			a.humanGoal = dict.GetInt( "humanGoal", "-1" );
			a.stroggGoal = dict.GetInt( "stroggGoal", "-1" );
			a.vehicleType = dict.GetInt( "vehicleType", "-1" );
			a.teamOwner = dict.GetInt( "teamOwner", "-1" );
			a.posture = dict.GetInt( "posture", "2" );
			a.activateTime = 0;
			a.state = 0;
			a.objState = false;
			a.hasBBox = false;
			a.actionBBox.Clear();
			a.deployableType = dict.GetInt( "deployableType", "0" );
			a.actionTime = dict.GetInt( "actionTime", "30" );
			a.weaponType = dict.GetInt( "weaponType", "-1" );
			a.soldierOnly = dict.GetBool( "validClasses", "0" );
			a.baseHumanGoal = a.humanGoal;
			a.baseStroggGoal = a.stroggGoal;
		} else if ( idStr::Icmp( classname, "bot_action_bbox" ) == 0 || idStr::Icmp( classname, "bot_action_target" ) == 0 ) {
			bool bbox = idStr::Icmp( classname, "bot_action_bbox" ) == 0;
			etqwBotAction_t& a = actions.Alloc();
			a.baseActionType = bbox ? ETQW_BOT_BBOX_ACTION : ETQW_BOT_TARGET_ACTION;
			a.name = dict.GetString( "name" );
			a.origin = bbox ? vec3_origin : dict.GetVector( "origin" );
			a.radius = bbox ? 0.0f : dict.GetFloat( "radius", "70" );
			a.groupID = -1;
			a.active = false;
			a.activeForever = false;
			a.priority = false;
			a.humanGoal = -1;
			a.stroggGoal = -1;
			a.vehicleType = -1;
			a.teamOwner = -1;
			a.posture = 2;
			a.activateTime = 0;
			a.state = 0;
			a.objState = false;
			a.hasBBox = bbox;
			a.actionBBox.Clear();
			if ( bbox ) {
				a.actionBBox = idBox( dict.GetVector( "box_center" ), dict.GetVector( "box_extents" ), dict.GetAngles( "box_angles" ).ToMat3() );
				bboxTargets.Append( dict.GetString( "target" ) );
				bboxes.Append( a.actionBBox );
			} else {
				lookTargets.Append( dict.GetString( "target" ) );
				lookOrigins.Append( a.origin );
			}
			a.deployableType = 0;
			a.actionTime = 0;
			a.weaponType = -1;
			a.soldierOnly = false;
			a.baseHumanGoal = -1;
			a.baseStroggGoal = -1;
		} else if ( idStr::Icmp( classname, "bot_route_start" ) == 0 || idStr::Icmp( classname, "bot_route_link" ) == 0 ) {
			etqwBotRoute_t& r = routes.Alloc();
			r.name = dict.GetString( "name" );
			r.groupID = dict.GetInt( "targetRouteID", "-1" );
			r.active = dict.GetBool( "active", "1" );
		}
	}
	for ( int i = 0; i < bboxTargets.Num(); i++ ) {
		int index = FindAction( bboxTargets[ i ] );
		if ( index >= 0 ) {
			actions[ index ].actionBBox = bboxes[ i ];
			actions[ index ].hasBBox = true;
		}
	}
	for ( int i = 0; i < lookTargets.Num(); i++ ) {
		int index = FindAction( lookTargets[ i ] );
		if ( index >= 0 ) {
			actions[ index ].lookTargets.Append( lookOrigins[ i ] );
		}
	}
	gameLocal.Printf( "%d bot actions, %d bot route nodes\n", actions.Num(), routes.Num() );
	fileName.SetFileExtension( "nav" );
	LoadNodes( fileName );
}

void etqwBotWorld::LoadNodes( const char* fileName ) {
	nodes.Clear();
	idFile* file = fileSystem->OpenFileRead( fileName );
	if ( file == NULL ) {
		gameLocal.DWarning( "Could not open %s", fileName );
		return;
	}
	int version = 0;
	int numNodes = 0;
	file->ReadInt( version );
	if ( version != 7 && version != 8 ) {
		gameLocal.DWarning( "The nodes in this map's nav file are out of date!" );
		fileSystem->CloseFile( file );
		return;
	}
	file->ReadInt( numNodes );
	for ( int i = 0; i < numNodes; i++ ) {
		etqwBotNode_t& node = nodes.Alloc();
		int numLinks = 0;
		file->ReadVec3( node.origin );
		file->ReadString( node.name );
		file->ReadFloat( node.radius );
		file->ReadInt( node.team );
		file->ReadBool( node.active );
		node.flags = 0;
		if ( version == 8 ) {
			file->ReadInt( node.flags );
		}
		file->ReadInt( numLinks );
		for ( int j = 0; j < numLinks; j++ ) {
			int index;
			float cost;
			file->ReadInt( index );
			file->ReadFloat( cost );
			node.links.Append( index );
			node.linkCosts.Append( cost );
		}
	}
	fileSystem->CloseFile( file );
	gameLocal.Printf( "%s: %d bot vehicle nodes\n", fileName, nodes.Num() );
}

void etqwBotWorld::ActivateNodes( const char* name, bool activate ) {
	for ( int i = 0; i < nodes.Num(); i++ ) {
		if ( nodes[ i ].name.Icmp( name ) == 0 ) {
			nodes[ i ].active = activate;
		}
	}
}

static bool NodeUsable( const etqwBotNode_t& node, int team, int vehicleFlags ) {
	return node.active && ( node.team < 0 || node.team == team ) && ( node.flags & vehicleFlags ) != 0;
}

int etqwBotWorld::NearestNode( const idVec3& origin, int team, int vehicleFlags ) const {
	int best = -1;
	int bestVisible = -1;
	float bestDist = 4096.0f * 4096.0f;
	float bestVisibleDist = bestDist;
	for ( int i = 0; i < nodes.Num(); i++ ) {
		if ( !NodeUsable( nodes[ i ], team, vehicleFlags ) ) {
			continue;
		}
		float dist = ( nodes[ i ].origin - origin ).LengthSqr();
		if ( dist < bestDist ) {
			bestDist = dist;
			best = i;
		}
		if ( dist < bestVisibleDist ) {
			trace_t trace;
			gameLocal.clip.TracePoint( trace, origin + idVec3( 0.0f, 0.0f, 64.0f ), nodes[ i ].origin + idVec3( 0.0f, 0.0f, 64.0f ), MASK_SOLID, NULL );
			if ( trace.fraction >= 1.0f ) {
				bestVisibleDist = dist;
				bestVisible = i;
			}
		}
	}
	return bestVisible >= 0 ? bestVisible : best;
}

bool etqwBotWorld::NodePath( const idVec3& start, const idVec3& goal, int team, int vehicleFlags, idList< idVec3 >& points ) const {
	points.Clear();
	int startNode = NearestNode( start, team, vehicleFlags );
	int goalNode = NearestNode( goal, team, vehicleFlags );
	if ( startNode < 0 || goalNode < 0 ) {
		return false;
	}
	int numNodes = nodes.Num();
	idList< float > cost;
	idList< int > parent;
	idList< bool > closed;
	cost.AssureSize( numNodes, idMath::INFINITY );
	parent.AssureSize( numNodes, -1 );
	closed.AssureSize( numNodes, false );
	cost[ startNode ] = 0.0f;
	while ( true ) {
		int current = -1;
		float bestScore = idMath::INFINITY;
		for ( int i = 0; i < numNodes; i++ ) {
			if ( closed[ i ] || cost[ i ] == idMath::INFINITY ) {
				continue;
			}
			float score = cost[ i ] + ( nodes[ i ].origin - nodes[ goalNode ].origin ).LengthFast();
			if ( score < bestScore ) {
				bestScore = score;
				current = i;
			}
		}
		if ( current < 0 ) {
			return false;
		}
		if ( current == goalNode ) {
			break;
		}
		closed[ current ] = true;
		const etqwBotNode_t& node = nodes[ current ];
		for ( int j = 0; j < node.links.Num(); j++ ) {
			int next = node.links[ j ];
			if ( next < 0 || next >= numNodes || closed[ next ] || !NodeUsable( nodes[ next ], team, vehicleFlags ) ) {
				continue;
			}
			float newCost = cost[ current ] + node.linkCosts[ j ];
			if ( newCost < cost[ next ] ) {
				cost[ next ] = newCost;
				parent[ next ] = current;
			}
		}
	}
	for ( int i = goalNode; i >= 0; i = parent[ i ] ) {
		points.Insert( nodes[ i ].origin );
	}
	points.Append( goal );
	return true;
}

void etqwBotWorld::SetNodeTeam( const char* name, int team ) {
	for ( int i = 0; i < nodes.Num(); i++ ) {
		if ( nodes[ i ].name.Icmp( name ) == 0 ) {
			nodes[ i ].team = team;
		}
	}
}

int etqwBotWorld::FindAction( const char* name ) const {
	for ( int i = 0; i < actions.Num(); i++ ) {
		if ( actions[ i ].baseActionType == ETQW_BOT_BASE_ACTION && actions[ i ].name.Icmp( name ) == 0 ) {
			return i;
		}
	}
	return -1;
}

int etqwBotWorld::FindRoute( const char* name ) const {
	for ( int i = 0; i < routes.Num(); i++ ) {
		if ( routes[ i ].name.Icmp( name ) == 0 ) {
			return i;
		}
	}
	return -1;
}

static etqwBotAction_t* ArgAction( const intptr_t* args, int i, const char* eventName ) {
	const char* name = etqwScript::EventArgString( args, i );
	int index = etqwBotWorldState.FindAction( name );
	if ( index < 0 ) {
		gameLocal.DWarning( "no bot action named '%s' in %s", name, eventName );
		return NULL;
	}
	return &etqwBotWorldState.actions[ index ];
}

static bool ActionIsValid( const etqwBotAction_t& a ) {
	return a.baseActionType == ETQW_BOT_BASE_ACTION && ( a.humanGoal != -1 || a.stroggGoal != -1 );
}

static int ArgTeam( const intptr_t* args, int i ) {
	int team = etqwScript::EventArgInt( args, i );
	if ( team < 0 || team >= ETQW_BOT_NUM_TEAMS ) {
		gameLocal.DWarning( "invalid bot team %d", team );
		return -1;
	}
	return team;
}

static void SetActionActive( etqwBotAction_t& a, bool active ) {
	if ( active && !a.active ) {
		a.activateTime = gameLocal.time;
	}
	a.active = active;
}

static void KillAction( etqwBotAction_t& a ) {
	a.active = false;
	a.humanGoal = -1;
	a.stroggGoal = -1;
	a.groupID = -1;
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, activateBotActionGroup ) {
	int group = etqwScript::EventArgInt( args, 0 );
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		etqwBotAction_t& a = etqwBotWorldState.actions[ i ];
		if ( ActionIsValid( a ) && a.groupID == group ) {
			SetActionActive( a, true );
		}
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, deactivateBotActionGroup ) {
	int group = etqwScript::EventArgInt( args, 0 );
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		etqwBotAction_t& a = etqwBotWorldState.actions[ i ];
		if ( ActionIsValid( a ) && !a.activeForever && a.groupID == group ) {
			a.active = false;
		}
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, killBotActionGroup ) {
	int group = etqwScript::EventArgInt( args, 0 );
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		etqwBotAction_t& a = etqwBotWorldState.actions[ i ];
		if ( ActionIsValid( a ) && !a.activeForever && a.groupID == group ) {
			KillAction( a );
		}
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, activateBotAction ) {
	etqwBotAction_t* a = ArgAction( args, 0, "activateBotAction" );
	if ( a != NULL ) {
		SetActionActive( *a, true );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, deactivateBotAction ) {
	etqwBotAction_t* a = ArgAction( args, 0, "deactivateBotAction" );
	if ( a != NULL ) {
		a->active = false;
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, killBotAction ) {
	etqwBotAction_t* a = ArgAction( args, 0, "killBotAction" );
	if ( a != NULL ) {
		KillAction( *a );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, isActionGroupActive ) {
	int group = etqwScript::EventArgInt( args, 0 );
	bool active = false;
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		const etqwBotAction_t& a = etqwBotWorldState.actions[ i ];
		if ( ActionIsValid( a ) && a.groupID == group && a.active && !a.activeForever ) {
			active = true;
			break;
		}
	}
	etqwScript::sdProgram::ReturnFloat( active ? 1.0f : 0.0f );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, isActionActive ) {
	etqwBotAction_t* a = ArgAction( args, 0, "isActionActive" );
	etqwScript::sdProgram::ReturnFloat( a != NULL && a->active ? 1.0f : 0.0f );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setActionPriority ) {
	etqwBotAction_t* a = ArgAction( args, 0, "setActionPriority" );
	if ( a != NULL ) {
		a->priority = etqwScript::EventArgBool( args, 1 );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setActionHumanGoal ) {
	etqwBotAction_t* a = ArgAction( args, 0, "setActionHumanGoal" );
	if ( a != NULL ) {
		a->humanGoal = etqwScript::EventArgInt( args, 1 );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setActionStroggGoal ) {
	etqwBotAction_t* a = ArgAction( args, 0, "setActionStroggGoal" );
	if ( a != NULL ) {
		a->stroggGoal = etqwScript::EventArgInt( args, 1 );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setBotActionVehicleType ) {
	etqwBotAction_t* a = ArgAction( args, 0, "setBotActionVehicleType" );
	if ( a != NULL ) {
		a->vehicleType = etqwScript::EventArgInt( args, 1 );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setBotActionGroupVehicleType ) {
	int group = etqwScript::EventArgInt( args, 0 );
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		if ( etqwBotWorldState.actions[ i ].baseActionType == ETQW_BOT_BASE_ACTION && etqwBotWorldState.actions[ i ].groupID == group ) {
			etqwBotWorldState.actions[ i ].vehicleType = etqwScript::EventArgInt( args, 1 );
		}
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, enableRouteGroup ) {
	int group = etqwScript::EventArgInt( args, 0 );
	for ( int i = 0; i < etqwBotWorldState.routes.Num(); i++ ) {
		if ( etqwBotWorldState.routes[ i ].groupID == group ) {
			etqwBotWorldState.routes[ i ].active = true;
		}
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, disableRouteGroup ) {
	int group = etqwScript::EventArgInt( args, 0 );
	for ( int i = 0; i < etqwBotWorldState.routes.Num(); i++ ) {
		if ( etqwBotWorldState.routes[ i ].groupID == group ) {
			etqwBotWorldState.routes[ i ].active = false;
		}
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, enableRoute ) {
	int index = etqwBotWorldState.FindRoute( etqwScript::EventArgString( args, 0 ) );
	if ( index >= 0 ) {
		etqwBotWorldState.routes[ index ].active = true;
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, disableRoute ) {
	int index = etqwBotWorldState.FindRoute( etqwScript::EventArgString( args, 0 ) );
	if ( index >= 0 ) {
		etqwBotWorldState.routes[ index ].active = false;
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setBotCriticalClass ) {
	int team = ArgTeam( args, 0 );
	if ( team >= 0 ) {
		etqwBotWorldState.goals.criticalClass[ team ] = etqwScript::EventArgInt( args, 1 );
		UI_HookSetCriticalClass( team, etqwBotWorldState.goals.criticalClass[ team ] );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, getBotCriticalClass ) {
	int team = ArgTeam( args, 0 );
	etqwScript::sdProgram::ReturnFloat( team >= 0 ? static_cast< float >( etqwBotWorldState.goals.criticalClass[ team ] ) : -1.0f );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, enableNode ) {
	etqwBotWorldState.ActivateNodes( etqwScript::EventArgString( args, 0 ), true );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, disableNode ) {
	etqwBotWorldState.ActivateNodes( etqwScript::EventArgString( args, 0 ), false );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setTeamNeededClass ) {
	int team = ArgTeam( args, 0 );
	if ( team < 0 ) {
		return;
	}
	int neededClass = etqwScript::EventArgInt( args, 1 );
	int sampleClass = etqwScript::EventArgInt( args, 2 );
	int minNeeded = etqwScript::EventArgInt( args, 3 );
	bool priority = etqwScript::EventArgBool( args, 4 );
	if ( !bot_allowClassChanges.GetBool() ) {
		return;
	}
	if ( Etqw_GetRules() != NULL && ( Etqw_GetRules()->GetState() == etqwGameRules::GS_WARMUP || Etqw_GetRules()->GetState() == etqwGameRules::GS_COUNTDOWN ) ) {
		return;
	}
	if ( etqwScript::EventArgBool( args, 5 ) ) {
		etqwBotWorldState.goals.neededClass[ team ] = neededClass;
	}
	Etqw_BotsSetTeamNeededClass( team, neededClass, sampleClass, minNeeded, priority );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, switchTeamWeapons ) {
	Etqw_BotsSwitchTeamWeapons( etqwScript::EventArgInt( args, 0 ), etqwScript::EventArgInt( args, 1 ), etqwScript::EventArgInt( args, 3 ), etqwScript::EventArgBool( args, 4 ) );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, botUpdateForEvent ) {
	Etqw_BotsReplan( etqwScript::EventArgInt( args, 0 ), etqwScript::EventArgInt( args, 1 ) );
}

ETQW_OBJECT_EVENT( etqwTeamInfo, setTeamRearSpawn ) {
	int team = self->GetIndex();
	if ( team >= 0 && team < ETQW_BOT_NUM_TEAMS ) {
		etqwBotWorldState.goals.rearSpawn[ team ] = etqwScript::EventArgEntity( args, 0 );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, getNumClassPlayers ) {
	static const char* classNames[ ETQW_BOT_NUM_TEAMS ][ 5 ] = {
		{ "medic", "soldier", "engineer", "fieldops", "covertops" },
		{ "technician", "aggressor", "constructor", "oppressor", "infiltrator" }
	};
	static const char* teamNames[ ETQW_BOT_NUM_TEAMS ] = { "gdf", "strogg" };
	int team = ArgTeam( args, 0 );
	int playerClass = etqwScript::EventArgInt( args, 1 );
	if ( team < 0 || playerClass < 0 || playerClass >= 5 ) {
		etqwScript::sdProgram::ReturnFloat( 0.0f );
		return;
	}
	int count = 0;
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		if ( idStr::Icmp( ent->spawnArgs.GetString( "etqw_team" ), teamNames[ team ] ) == 0 && idStr::Icmp( ent->spawnArgs.GetString( "etqw_class" ), classNames[ team ][ playerClass ] ) == 0 ) {
			count++;
		}
	}
	etqwScript::sdProgram::ReturnFloat( static_cast< float >( count ) );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setAttackingTeam ) {
	int team = ArgTeam( args, 0 );
	if ( team < 0 ) {
		return;
	}
	etqwBotWorldState.goals.attackingTeam = team;
	etqwTeamInfo* attacker = Etqw_FindTeam( team == 0 ? "gdf" : "strogg" );
	etqwTeamInfo* defender = Etqw_FindTeam( team == 0 ? "strogg" : "gdf" );
	if ( Etqw_GetRules() != NULL ) {
		Etqw_GetRules()->SetAttacker( attacker );
		Etqw_GetRules()->SetDefender( defender );
	}
}

static int TeamActionArg( const intptr_t* args ) {
	const char* name = etqwScript::EventArgString( args, 1 );
	if ( idStr::Icmp( name, "NULL" ) == 0 ) {
		return -1;
	}
	return etqwBotWorldState.FindAction( name );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setPrimaryTeamAction ) {
	int team = ArgTeam( args, 0 );
	if ( team >= 0 ) {
		etqwBotWorldState.goals.primaryAction[ team ] = TeamActionArg( args );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setSecondaryTeamAction ) {
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setTeamUseRearSpawn ) {
	int team = ArgTeam( args, 0 );
	if ( team >= 0 ) {
		etqwBotWorldState.goals.useRearSpawn[ team ] = etqwScript::EventArgBool( args, 1 );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setTeamUseRearSpawnPercentage ) {
	int team = ArgTeam( args, 0 );
	if ( team >= 0 ) {
		etqwBotWorldState.goals.rearSpawnPercentage[ team ] = etqwScript::EventArgFloat( args, 1 );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setBotTeamRetreatTime ) {
	int team = ArgTeam( args, 0 );
	if ( team >= 0 ) {
		etqwBotWorldState.goals.retreatTime[ team ] = gameLocal.time + etqwScript::EventArgFloat( args, 1 ) * 1000.0f;
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setTeamMinePlantIsPriority ) {
	int team = ArgTeam( args, 0 );
	if ( team >= 0 ) {
		etqwBotWorldState.goals.minePlantIsPriority[ team ] = etqwScript::EventArgBool( args, 1 );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setTeamAttacksDeployables ) {
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setMapHasMCPGoal ) {
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setBotSightDist ) {
	etqwBotWorldState.goals.sightDist = etqwScript::EventArgFloat( args, 0 );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, gameIsOnFinalObjective ) {
	etqwBotWorldState.goals.gameIsOnFinalObjective = true;
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, mapIsTraingingMap ) {
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setPlayerIsOnFinalMission ) {
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setTrainingBotsCanGrabForwardSpawns ) {
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setBriefingPauseTime ) {
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setActorPrimaryAction ) {
}

enum {
	ETQW_ACTION_NULL = -1,
	ETQW_ACTION_DENY_SPAWNPOINT = 2,
	ETQW_ACTION_MAJOR_OBJ_BUILD = 3,
	ETQW_ACTION_HE_CHARGE = 6,
	ETQW_ACTION_DEFUSE = 7,
	ETQW_ACTION_HACK = 8,
	ETQW_ACTION_STEAL = 10,
	ETQW_ACTION_FORWARD_SPAWN = 25,
	ETQW_ACTION_MG_NEST = 33,
	ETQW_ACTION_MG_NEST_BUILD = 34
};

enum {
	ETQW_ACTION_STATE_NORMAL = 0,
	ETQW_ACTION_STATE_START_BUILD = 1,
	ETQW_ACTION_STATE_PLANTED = 2,
	ETQW_ACTION_STATE_START_HACK = 3,
	ETQW_ACTION_STATE_OBJ_STOLEN = 4,
	ETQW_ACTION_STATE_DEFUSED = 5,
	ETQW_ACTION_STATE_BUILD_FIZZLED = 6,
	ETQW_ACTION_STATE_HACK_FIZZLED = 7,
	ETQW_ACTION_STATE_OBJ_RETURNED = 8,
	ETQW_ACTION_STATE_OBJ_DROPPED = 9,
	ETQW_ACTION_STATE_OBJ_BORN = 11,
	ETQW_ACTION_STATE_OBJ_DELIVERED = 12,
	ETQW_ACTION_STATE_GUN_READY = 13,
	ETQW_ACTION_STATE_GUN_DESTROYED = 14
};

static const float ETQW_ACTION_BBOX_EXPAND_BIG = 64.0f;
static const float ETQW_MAX_VEHICLE_RANGE = 2500.0f;

static const char* teamNames[ ETQW_BOT_NUM_TEAMS ] = { "gdf", "strogg" };

static bool BotOnTeam( int clientNum, int team ) {
	idEntity* ent = gameLocal.entities[ clientNum ];
	return ent != NULL && ent->IsType( idPlayer::Type ) && Etqw_IsBot( clientNum ) && idStr::Icmp( Etqw_ClientTeam( clientNum ), teamNames[ team ] ) == 0;
}

static bool ActionMatches( const etqwBotAction_t& a, int filter, int filter2 ) {
	if ( a.humanGoal == filter || a.stroggGoal == filter ) {
		return true;
	}
	return filter2 != ETQW_ACTION_NULL && ( a.humanGoal == filter2 || a.stroggGoal == filter2 );
}

static bool OriginInActionBBox( const etqwBotAction_t& a, const idVec3& origin, bool expand ) {
	if ( !a.hasBBox ) {
		return false;
	}
	idBox box = a.actionBBox;
	if ( expand ) {
		box.ExpandSelf( ETQW_ACTION_BBOX_EXPAND_BIG );
	}
	return box.ContainsPoint( origin );
}

static void CallObjectiveScript( const char* function, const char* actionName ) {
	etqwObjectiveManager* manager = Etqw_GetObjectiveManager();
	etqwScript::idScriptObject* object = manager != NULL ? manager->GetEtqwScriptObject() : NULL;
	const etqwScript::sdProgram::sdFunction* func = object != NULL ? object->GetFunction( function ) : NULL;
	if ( func == NULL ) {
		return;
	}
	etqwScript::sdScriptHelper helper;
	helper.Push( actionName );
	object->CallNonBlockingScriptEvent( func, helper );
}

static void NotifyBotsOfEvent( void ) {
	Etqw_BotsReplan( -1, -1 );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setBotActionStateForEvent ) {
	int state = etqwScript::EventArgInt( args, 0 );
	idEntity* triggerEntity = etqwScript::EventArgEntity( args, 1 );
	if ( triggerEntity == NULL ) {
		gameLocal.DWarning( "An invalid entity was passed to \"setBotActionStateForEvent\"!" );
		return;
	}
	int filter;
	int filter2 = ETQW_ACTION_NULL;
	if ( state == ETQW_ACTION_STATE_PLANTED || state == ETQW_ACTION_STATE_DEFUSED ) {
		filter = ETQW_ACTION_HE_CHARGE;
		filter2 = ETQW_ACTION_DEFUSE;
	} else if ( state == ETQW_ACTION_STATE_START_BUILD || state == ETQW_ACTION_STATE_BUILD_FIZZLED ) {
		filter = ETQW_ACTION_MAJOR_OBJ_BUILD;
	} else if ( state == ETQW_ACTION_STATE_START_HACK || state == ETQW_ACTION_STATE_HACK_FIZZLED ) {
		filter = ETQW_ACTION_HACK;
	} else if ( state == ETQW_ACTION_STATE_OBJ_STOLEN || state == ETQW_ACTION_STATE_OBJ_RETURNED || state == ETQW_ACTION_STATE_OBJ_DROPPED ) {
		filter = ETQW_ACTION_STEAL;
	} else if ( state == ETQW_ACTION_STATE_GUN_READY || state == ETQW_ACTION_STATE_GUN_DESTROYED ) {
		filter = ETQW_ACTION_MG_NEST;
		filter2 = ETQW_ACTION_MG_NEST_BUILD;
	} else {
		gameLocal.DWarning( "Invalid action state passed to setBotActionStateForEvent!" );
		return;
	}
	const idVec3& origin = triggerEntity->GetPhysics()->GetOrigin();
	bool charge = state == ETQW_ACTION_STATE_PLANTED || state == ETQW_ACTION_STATE_DEFUSED;
	bool needsBox = charge || filter == ETQW_ACTION_MG_NEST || filter == ETQW_ACTION_MAJOR_OBJ_BUILD;
	for ( int pass = 0; pass < 2; pass++ ) {
		bool expandBox = pass == 1 || !charge;
		for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
			etqwBotAction_t& a = etqwBotWorldState.actions[ i ];
			if ( !a.active || !ActionIsValid( a ) || !ActionMatches( a, filter, filter2 ) ) {
				continue;
			}
			if ( needsBox && !OriginInActionBBox( a, origin, expandBox ) ) {
				continue;
			}
			switch ( state ) {
				case ETQW_ACTION_STATE_PLANTED:
				case ETQW_ACTION_STATE_START_BUILD:
				case ETQW_ACTION_STATE_START_HACK:
					a.state = state;
					NotifyBotsOfEvent();
					break;
				case ETQW_ACTION_STATE_DEFUSED:
				case ETQW_ACTION_STATE_BUILD_FIZZLED:
					a.state = ETQW_ACTION_STATE_NORMAL;
					NotifyBotsOfEvent();
					break;
				case ETQW_ACTION_STATE_HACK_FIZZLED:
					a.state = ETQW_ACTION_STATE_NORMAL;
					break;
				case ETQW_ACTION_STATE_GUN_READY:
				case ETQW_ACTION_STATE_GUN_DESTROYED:
					a.state = state;
					break;
			}
			return;
		}
	}
	gameLocal.DWarning( "Couldn't find an bot action for entity #%i and action state: %i", triggerEntity->entityNumber, state );
}

static int FindActionByOrigin( int actionType, const idVec3& origin ) {
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		const etqwBotAction_t& a = etqwBotWorldState.actions[ i ];
		if ( !ActionIsValid( a ) || !a.hasBBox ) {
			continue;
		}
		if ( actionType != ETQW_ACTION_NULL && a.humanGoal != actionType && a.stroggGoal != actionType ) {
			continue;
		}
		if ( ( a.origin - origin ).LengthSqr() > Square( 1024.0f ) ) {
			continue;
		}
		if ( a.actionBBox.ContainsPoint( origin ) ) {
			return i;
		}
	}
	return -1;
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setActionObjState ) {
	int state = etqwScript::EventArgInt( args, 0 );
	int ownerTeam = etqwScript::EventArgInt( args, 1 );
	idEntity* carryable = etqwScript::EventArgEntity( args, 2 );
	idEntity* carrier = etqwScript::EventArgEntity( args, 3 );
	if ( carryable == NULL ) {
		gameLocal.DWarning( "An invalid carryable entity was passed to \"setActionObjState\"!" );
		return;
	}
	if ( gameLocal.GameState() == GAMESTATE_SHUTDOWN ) {
		return;
	}
	etqwBotCarryable_t* slots = etqwBotWorldState.carryables;
	if ( state == ETQW_ACTION_STATE_OBJ_BORN ) {
		for ( int i = 0; i < ETQW_BOT_MAX_CARRYABLES; i++ ) {
			if ( slots[ i ].entNum != 0 ) {
				continue;
			}
			slots[ i ].entNum = carryable->entityNumber;
			slots[ i ].spawnID = gameLocal.GetSpawnId( carryable );
			slots[ i ].parentActionNum = FindActionByOrigin( ETQW_ACTION_STEAL, carryable->GetPhysics()->GetOrigin() );
			slots[ i ].ownerTeam = ownerTeam;
			slots[ i ].onGround = false;
			slots[ i ].carrierEntNum = -1;
			if ( slots[ i ].parentActionNum != -1 ) {
				etqwBotWorldState.actions[ slots[ i ].parentActionNum ].objState = true;
			} else {
				gameLocal.DWarning( "No action for found for carryable entity in \"setActionObjState\"! for state STATE_BORN" );
			}
			return;
		}
		gameLocal.DWarning( "No open slot was found for carryable entity %i in \"setActionObjState\"!", carryable->entityNumber );
		return;
	}
	if ( state != ETQW_ACTION_STATE_OBJ_DELIVERED && state != ETQW_ACTION_STATE_OBJ_STOLEN && state != ETQW_ACTION_STATE_OBJ_RETURNED && state != ETQW_ACTION_STATE_OBJ_DROPPED ) {
		gameLocal.DWarning( "Invalid action state passed to \"setActionObjState\"!" );
		return;
	}
	if ( state == ETQW_ACTION_STATE_OBJ_STOLEN && carrier == NULL ) {
		gameLocal.DWarning( "An invalid carrier client was passed to \"setActionObjState\"!" );
		return;
	}
	for ( int i = 0; i < ETQW_BOT_MAX_CARRYABLES; i++ ) {
		etqwBotCarryable_t& slot = slots[ i ];
		if ( slot.entNum != carryable->entityNumber ) {
			continue;
		}
		const char* actionName = slot.parentActionNum != -1 ? etqwBotWorldState.actions[ slot.parentActionNum ].name.c_str() : NULL;
		if ( state == ETQW_ACTION_STATE_OBJ_DELIVERED ) {
			slot.onGround = false;
			slot.carrierEntNum = -1;
			slot.entNum = 0;
			slot.spawnID = -1;
		} else if ( state == ETQW_ACTION_STATE_OBJ_STOLEN ) {
			if ( !slot.onGround && actionName != NULL ) {
				CallObjectiveScript( "OnCarryableItemStolen", actionName );
			}
			slot.onGround = false;
			slot.carrierEntNum = carrier->entityNumber;
			NotifyBotsOfEvent();
			if ( slot.parentActionNum != -1 ) {
				etqwBotWorldState.actions[ slot.parentActionNum ].objState = false;
			}
		} else if ( state == ETQW_ACTION_STATE_OBJ_RETURNED ) {
			if ( actionName != NULL ) {
				CallObjectiveScript( "OnCarryableItemReturned", actionName );
			}
			slot.onGround = false;
			slot.carrierEntNum = -1;
			NotifyBotsOfEvent();
			if ( slot.parentActionNum != -1 ) {
				etqwBotWorldState.actions[ slot.parentActionNum ].objState = true;
			}
		} else {
			slot.onGround = true;
			slot.carrierEntNum = -1;
			slot.origin = carryable->GetPhysics()->GetOrigin();
			NotifyBotsOfEvent();
		}
		return;
	}
	gameLocal.DWarning( "Can't find matching slot for carryable objective %i in \"setActionObjState\"!", carryable->entityNumber );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setSpawnActionOwner ) {
	int playerTeam = etqwScript::EventArgInt( args, 0 );
	idEntity* triggerEntity = etqwScript::EventArgEntity( args, 1 );
	if ( triggerEntity == NULL ) {
		gameLocal.DWarning( "An invalid entity was passed to \"setSpawnActionOwner\"!" );
		return;
	}
	idBox entBounds( triggerEntity->GetPhysics()->GetBounds(), triggerEntity->GetPhysics()->GetOrigin(), triggerEntity->GetPhysics()->GetAxis() );
	entBounds.ExpandSelf( 16.0f );
	for ( int i = 0; i < etqwBotWorldState.actions.Num(); i++ ) {
		etqwBotAction_t& a = etqwBotWorldState.actions[ i ];
		if ( !a.active || !ActionIsValid( a ) || !ActionMatches( a, ETQW_ACTION_DENY_SPAWNPOINT, ETQW_ACTION_FORWARD_SPAWN ) ) {
			continue;
		}
		if ( !a.hasBBox || !a.actionBBox.IntersectsBox( entBounds ) ) {
			continue;
		}
		CallObjectiveScript( playerTeam == -1 ? "OnSpawnLiberated" : "OnSpawnCaptured", a.name );
		a.teamOwner = playerTeam;
		break;
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, getNumBotsOnTeam ) {
	int team = etqwScript::EventArgInt( args, 0 );
	if ( team < 0 || team >= ETQW_BOT_NUM_TEAMS ) {
		gameLocal.DWarning( "Map Script Error! Invalid team passed into \"getNumBotsOnTeam\"!" );
		etqwScript::sdProgram::ReturnFloat( 0.0f );
		return;
	}
	int count = 0;
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		if ( BotOnTeam( i, team ) ) {
			count++;
		}
	}
	etqwScript::sdProgram::ReturnFloat( static_cast< float >( count ) );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, setNodeTeam ) {
	etqwBotWorldState.SetNodeTeam( etqwScript::EventArgString( args, 0 ), etqwScript::EventArgInt( args, 1 ) );
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, disableAASAreaInLocation ) {
	Etqw_AASDisableAreaInLocation( etqwScript::EventArgInt( args, 0 ), etqwScript::EventArgVector( args, 1 ) );
}

ETQW_SYS_EVENT( enableBotReachability ) {
	Etqw_AASEnableReachability( etqwScript::EventArgString( args, 0 ), etqwScript::EventArgInt( args, 1 ), etqwScript::EventArgBool( args, 2 ) );
}

static int TeamRespawnTime( int team ) {
	etqwTeamInfo* info = Etqw_FindTeam( teamNames[ team ] );
	etqwScript::idScriptObject* object = info != NULL ? info->GetEtqwScriptObject() : NULL;
	const etqwScript::sdProgram::sdFunction* func = object != NULL ? object->GetFunction( "GetNextRespawnTime" ) : NULL;
	if ( func == NULL ) {
		return 0;
	}
	etqwScript::sdScriptHelper helper;
	object->CallNonBlockingScriptEvent( func, helper );
	return idMath::Ftoi( etqwScript::gameProgram->GetReturnedFloat() ) - gameLocal.time / 1000;
}

static bool UsableVehicleNear( const idVec3& origin ) {
	for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( etqwVehicle::Type ) || ent->health <= 0 ) {
			continue;
		}
		etqwVehicle* vehicle = static_cast< etqwVehicle* >( ent );
		if ( vehicle->GetDriver() != NULL || vehicle->immobilized || vehicle->HasDetachedParts() || vehicle->GetPhysics()->GetAxis()[ 2 ].z < idMath::Cos( DEG2RAD( 60.0f ) ) ) {
			continue;
		}
		if ( vehicle->spawnArgs.GetBool( "amphibious" ) || vehicle->GetRBPhysics()->InWater() > 0.0f ) {
			continue;
		}
		if ( ( vehicle->GetPhysics()->GetOrigin() - origin ).LengthSqr() > ETQW_MAX_VEHICLE_RANGE ) {
			continue;
		}
		return true;
	}
	return false;
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, teamSuicideIfNotNearAction ) {
	const char* actionName = etqwScript::EventArgString( args, 0 );
	float requiredDist = etqwScript::EventArgFloat( args, 1 );
	int team = etqwScript::EventArgInt( args, 2 );
	if ( team < 0 || team >= ETQW_BOT_NUM_TEAMS ) {
		gameLocal.Error( "Invalid team parameter passsed to \"teamSuicideIfNotNearAction\"!\nTeam must be either \"GDF\" or \"STROGG\"" );
	}
	if ( TeamRespawnTime( team ) > 10 ) {
		return;
	}
	int actionNum = etqwBotWorldState.FindAction( actionName );
	if ( actionNum == -1 ) {
		gameLocal.Error( "No valid bot action found by the name %s in \"teamSuicideIfNotNearAction\"!", actionName );
	}
	if ( requiredDist < 0.0f ) {
		gameLocal.Error( "Invalid dist parameter passsed to \"teamSuicideIfNotNearAction\"!" );
	}
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		if ( !BotOnTeam( i, team ) ) {
			continue;
		}
		idPlayer* player = static_cast< idPlayer* >( gameLocal.entities[ i ] );
		if ( player->health <= 0 || player->spectating ) {
			continue;
		}
		idEntity* master = player->GetBindMaster();
		if ( master != NULL && master->IsType( etqwVehicle::Type ) ) {
			continue;
		}
		const idVec3& origin = player->GetPhysics()->GetOrigin();
		if ( UsableVehicleNear( origin ) ) {
			continue;
		}
		if ( player->lastDmgTime + 3000 > gameLocal.time ) {
			continue;
		}
		if ( ( etqwBotWorldState.actions[ actionNum ].origin - origin ).LengthSqr() < Square( requiredDist ) ) {
			continue;
		}
		player->Damage( NULL, NULL, vec3_origin, "damage_suicide", 1.0f, INVALID_JOINT );
	}
}

static idEntity* ScriptOwner( idEntity* ent ) {
	etqwScript::idScriptObject* object = ent->GetEtqwScriptObject();
	byte* data = object != NULL ? object->GetVariable( "owner", etqwScript::ev_object ) : NULL;
	if ( data == NULL ) {
		return NULL;
	}
	etqwScript::idScriptObject* owner = etqwScript::gameProgram->GetScriptObject( *reinterpret_cast< int* >( data ) );
	idClass* cls = owner != NULL ? owner->GetClass() : NULL;
	return cls != NULL && cls->IsType( idEntity::Type ) ? static_cast< idEntity* >( cls ) : NULL;
}

idEntity* Etqw_BotOwnedDeployable( idPlayer* player ) {
	etqwTeamInfo* team = player->etqwGameTeam;
	if ( team == NULL ) {
		return NULL;
	}
	for ( int i = 0; i < team->deployables.Num(); i++ ) {
		idEntity* deployable = team->deployables[ i ].GetEntity();
		if ( deployable != NULL && ScriptOwner( deployable ) == player ) {
			return deployable;
		}
	}
	return NULL;
}

static void ClearClientBoundEntities( int clientNum ) {
	idEntity* client = gameLocal.entities[ clientNum ];
	etqwTeamInfo* team = client != NULL ? client->etqwGameTeam : NULL;
	if ( team != NULL ) {
		for ( int i = 0; i < team->deployables.Num(); i++ ) {
			idEntity* deployable = team->deployables[ i ].GetEntity();
			if ( deployable != NULL && ScriptOwner( deployable ) == client ) {
				Etqw_ApplyDamage( deployable, NULL, NULL, idVec3( 0.0f, 0.0f, 1.0f ), Etqw_FindDamage( "damage_deployable_destruct" ), 1.0f, NULL );
				break;
			}
		}
	}
	etqwBotClientState_t& state = etqwBotWorldState.clients[ clientNum ];
	for ( int i = 0; i < ETQW_BOT_MAX_MINES; i++ ) {
		idEntity* mine = state.landMines[ i ].GetEntity();
		if ( mine != NULL ) {
			mine->PostEventMS( &EV_Remove, 0 );
		}
	}
	idEntity* covertTool = state.covertTool.GetEntity();
	if ( covertTool != NULL ) {
		Etqw_ApplyDamageAmount( covertTool, NULL, NULL, idVec3( 0.0f, 0.0f, 1.0f ), 999.0f, INVALID_JOINT );
	}
	idEntity* supplyCrate = state.supplyCrate.GetEntity();
	if ( supplyCrate != NULL ) {
		Etqw_ApplyDamageAmount( supplyCrate, NULL, NULL, idVec3( 0.0f, 0.0f, 1.0f ), 999.0f, INVALID_JOINT );
	}
}

ETQW_OBJECT_EVENT( etqwObjectiveManager, clearTeamBotBoundEntities ) {
	int team = etqwScript::EventArgInt( args, 0 );
	if ( team < 0 || team >= ETQW_BOT_NUM_TEAMS ) {
		gameLocal.DWarning( "Map Script Error! Invalid team passed into \"clearTeamBotBoundEntities\"!" );
		return;
	}
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		if ( BotOnTeam( i, team ) ) {
			ClearClientBoundEntities( i );
		}
	}
}

static etqwBotClientState_t* ClientState( idPlayer* player ) {
	return player->entityNumber >= 0 && player->entityNumber < MAX_CLIENTS ? &etqwBotWorldState.clients[ player->entityNumber ] : NULL;
}

ETQW_OBJECT_EVENT( idPlayer, setTeleporterState ) {
	etqwBotClientState_t* state = ClientState( self );
	if ( state != NULL ) {
		state->hasTeleporterInWorld = !etqwScript::EventArgBool( args, 0 );
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerSpawnHostTarget ) {
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerSpawnHostState ) {
	idEntity* host = etqwScript::EventArgEntity( args, 0 );
	if ( host == NULL ) {
		return;
	}
	bool destroy = etqwScript::EventArgBool( args, 1 );
	for ( int i = 0; i < ETQW_BOT_MAX_SPAWNHOSTS; i++ ) {
		idEntityPtr< idEntity >& slot = etqwBotWorldState.spawnHosts[ i ];
		if ( destroy ) {
			if ( slot.GetEntity() == host ) {
				slot = NULL;
				return;
			}
		} else if ( slot.GetEntity() == NULL ) {
			slot = host;
			return;
		}
	}
}

ETQW_OBJECT_EVENT( idPlayer, setSmokeNadeState ) {
	idEntity* grenade = etqwScript::EventArgEntity( args, 0 );
	if ( grenade == NULL ) {
		return;
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		etqwBotSmokeGrenade_t& slot = etqwBotWorldState.smokeGrenades[ i ];
		if ( slot.ent.GetEntity() != NULL || slot.birthTime + ETQW_BOT_SMOKE_GRENADE_LIFETIME > gameLocal.time ) {
			continue;
		}
		slot.ent = grenade;
		slot.birthTime = gameLocal.time;
		slot.origin = grenade->GetPhysics()->GetOrigin();
		slot.xySpeed = grenade->GetPhysics()->GetLinearVelocity().ToVec2().Length();
		return;
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerMineState ) {
	idEntity* mine = etqwScript::EventArgEntity( args, 0 );
	if ( mine == NULL ) {
		return;
	}
	bool destroy = etqwScript::EventArgBool( args, 1 );
	bool spotted = etqwScript::EventArgBool( args, 2 );
	if ( !destroy && !spotted ) {
		etqwBotClientState_t* state = ClientState( self );
		if ( state == NULL ) {
			return;
		}
		int slot = 0;
		for ( int i = 0; i < ETQW_BOT_MAX_MINES; i++ ) {
			if ( state->landMines[ i ].GetEntity() == NULL ) {
				slot = i;
				break;
			}
		}
		state->landMines[ slot ] = mine;
		state->landMineArmed[ slot ] = false;
		state->landMineSpotted[ slot ] = false;
		return;
	}
	for ( int j = 0; j < MAX_CLIENTS; j++ ) {
		for ( int i = 0; i < ETQW_BOT_MAX_MINES; i++ ) {
			etqwBotClientState_t& state = etqwBotWorldState.clients[ j ];
			if ( state.landMines[ i ].GetEntity() != mine ) {
				continue;
			}
			if ( destroy ) {
				state.landMines[ i ] = NULL;
				state.landMineArmed[ i ] = false;
				state.landMineSpotted[ i ] = false;
			} else {
				state.landMineSpotted[ i ] = true;
			}
			return;
		}
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerMineArmed ) {
	bool armed = etqwScript::EventArgBool( args, 0 );
	idEntity* mine = etqwScript::EventArgEntity( args, 1 );
	if ( mine == NULL ) {
		return;
	}
	for ( int j = 0; j < MAX_CLIENTS; j++ ) {
		for ( int i = 0; i < ETQW_BOT_MAX_MINES; i++ ) {
			etqwBotClientState_t& state = etqwBotWorldState.clients[ j ];
			if ( state.landMines[ i ].GetEntity() != mine ) {
				continue;
			}
			if ( armed ) {
				state.landMineArmed[ i ] = true;
				state.landMineSpotted[ i ] = etqwScript::EventArgBool( args, 2 );
			} else {
				state.landMines[ i ] = NULL;
				state.landMineArmed[ i ] = false;
				state.landMineSpotted[ i ] = false;
			}
			return;
		}
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerGrenadeState ) {
	idEntity* grenade = etqwScript::EventArgEntity( args, 0 );
	if ( grenade == NULL ) {
		return;
	}
	if ( !etqwScript::EventArgBool( args, 1 ) ) {
		etqwBotClientState_t* state = ClientState( self );
		if ( state == NULL ) {
			return;
		}
		int slot = 0;
		for ( int i = 0; i < ETQW_BOT_MAX_GRENADES; i++ ) {
			if ( state->grenades[ i ].GetEntity() == NULL ) {
				slot = i;
				break;
			}
		}
		state->grenades[ slot ] = grenade;
		return;
	}
	for ( int j = 0; j < MAX_CLIENTS; j++ ) {
		if ( etqwBotWorldState.smokeGrenades[ j ].ent.GetEntity() == grenade ) {
			etqwBotWorldState.smokeGrenades[ j ].ent = NULL;
			return;
		}
		for ( int i = 0; i < ETQW_BOT_MAX_GRENADES; i++ ) {
			if ( etqwBotWorldState.clients[ j ].grenades[ i ].GetEntity() == grenade ) {
				etqwBotWorldState.clients[ j ].grenades[ i ] = NULL;
				return;
			}
		}
	}
}

ETQW_OBJECT_EVENT( idPlayer, setArtyAttackLocation ) {
	etqwBotClientState_t* state = ClientState( self );
	if ( state == NULL ) {
		return;
	}
	int type = etqwScript::EventArgInt( args, 1 );
	state->artyOrigin = etqwScript::EventArgVector( args, 0 );
	if ( type == ETQW_BOT_TARGET_ARTILLERY ) {
		state->artyRadius = 1024.0f;
		state->artyDeathTime = gameLocal.time + 20000;
	} else if ( type == ETQW_BOT_TARGET_ROCKETS ) {
		state->artyRadius = 512.0f;
		state->artyDeathTime = gameLocal.time + 15000;
	} else if ( type == ETQW_BOT_TARGET_SSM ) {
		state->artyRadius = 2048.0f;
		state->artyDeathTime = gameLocal.time + 15000;
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerCovertToolState ) {
	idEntity* tool = etqwScript::EventArgEntity( args, 0 );
	etqwBotClientState_t* state = ClientState( self );
	if ( tool == NULL || state == NULL ) {
		return;
	}
	state->covertTool = etqwScript::EventArgBool( args, 1 ) ? NULL : tool;
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerSupplyCrateState ) {
	idEntity* crate = etqwScript::EventArgEntity( args, 0 );
	if ( crate == NULL ) {
		return;
	}
	if ( !etqwScript::EventArgBool( args, 1 ) ) {
		etqwBotClientState_t* state = ClientState( self );
		if ( state != NULL ) {
			state->supplyCrate = crate;
		}
		return;
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( etqwBotWorldState.clients[ i ].supplyCrate.GetEntity() == crate ) {
			etqwBotWorldState.clients[ i ].supplyCrate = NULL;
			break;
		}
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerItemState ) {
	idEntity* item = etqwScript::EventArgEntity( args, 0 );
	if ( item == NULL ) {
		return;
	}
	if ( !etqwScript::EventArgBool( args, 1 ) ) {
		etqwBotClientState_t* state = ClientState( self );
		if ( state == NULL ) {
			return;
		}
		int slot = 0;
		for ( int i = 0; i < ETQW_BOT_MAX_ITEMS; i++ ) {
			if ( state->packs[ i ].GetEntity() == NULL ) {
				slot = i;
				break;
			}
		}
		state->packs[ slot ] = item;
		return;
	}
	for ( int j = 0; j < MAX_CLIENTS; j++ ) {
		for ( int i = 0; i < ETQW_BOT_MAX_ITEMS; i++ ) {
			if ( etqwBotWorldState.clients[ j ].packs[ i ].GetEntity() == item ) {
				etqwBotWorldState.clients[ j ].packs[ i ] = NULL;
				return;
			}
		}
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerChargeOrigin ) {
	idEntity* charge = etqwScript::EventArgEntity( args, 0 );
	if ( charge == NULL ) {
		return;
	}
	for ( int i = 0; i < ETQW_BOT_MAX_CHARGES; i++ ) {
		etqwBotCharge_t& slot = etqwBotWorldState.charges[ i ];
		if ( slot.ent.GetEntity() != NULL ) {
			continue;
		}
		slot.ent = charge;
		slot.ownerNum = self->entityNumber;
		slot.team = idStr::Icmp( self->spawnArgs.GetString( "etqw_team" ), "strogg" ) == 0 ? 1 : 0;
		slot.armed = false;
		slot.explodeTime = 0;
		slot.origin = charge->GetPhysics()->GetOrigin();
		return;
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerChargeArmed ) {
	idEntity* charge = etqwScript::EventArgEntity( args, 1 );
	if ( charge == NULL ) {
		return;
	}
	for ( int i = 0; i < ETQW_BOT_MAX_CHARGES; i++ ) {
		etqwBotCharge_t& slot = etqwBotWorldState.charges[ i ];
		if ( slot.ent.GetEntity() != charge ) {
			continue;
		}
		if ( etqwScript::EventArgBool( args, 0 ) ) {
			const idDict* constants = gameLocal.FindEntityDefDict( "globalConstants", false );
			float explodeTime = constants != NULL ? constants->GetFloat( "charge_explode_time", "40" ) : 40.0f;
			slot.armed = true;
			slot.explodeTime = gameLocal.time + idMath::Ftoi( ( explodeTime - ETQW_BOT_TIME_BEFORE_CHARGE_BLOWS_AWARENESS_TIME ) * 1000.0f );
		} else {
			slot.ent = NULL;
			slot.ownerNum = -1;
			slot.team = -1;
			slot.armed = false;
			slot.explodeTime = 0;
		}
		return;
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerAirstrikeState ) {
	idEntity* marker = etqwScript::EventArgEntity( args, 0 );
	etqwBotClientState_t* state = ClientState( self );
	if ( marker == NULL || state == NULL ) {
		return;
	}
	if ( etqwScript::EventArgBool( args, 1 ) ) {
		state->airstrike = NULL;
		state->airstrikeTime = 0;
	} else if ( etqwScript::EventArgBool( args, 2 ) ) {
		state->airstrikeOrigin = marker->GetPhysics()->GetOrigin();
		state->airstrike = NULL;
		state->airstrikeTime = gameLocal.time + 8000;
	} else {
		state->airstrike = marker;
		state->airstrikeOrigin = marker->GetPhysics()->GetOrigin();
		state->airstrikeTime = 0;
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerKillTarget ) {
	idEntity* target = etqwScript::EventArgEntity( args, 0 );
	etqwBotClientState_t* state = ClientState( self );
	if ( target != NULL && state != NULL ) {
		state->killTarget = target;
		state->killTargetUpdateTime = gameLocal.time;
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerRepairTarget ) {
	idEntity* target = etqwScript::EventArgEntity( args, 0 );
	etqwBotClientState_t* state = ClientState( self );
	if ( target != NULL && state != NULL ) {
		state->repairTarget = target;
		state->repairTargetUpdateTime = gameLocal.time;
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerPickupRequestTime ) {
	etqwBotClientState_t* state = ClientState( self );
	if ( state != NULL ) {
		state->pickupRequestTime = gameLocal.time;
		state->pickupTarget = etqwScript::EventArgEntity( args, 0 );
	}
}

ETQW_OBJECT_EVENT( idPlayer, setPlayerCommandRequestTime ) {
}

ETQW_OBJECT_EVENT( idPlayer, setBotEscort ) {
	idEntity* bot = etqwScript::EventArgEntity( args, 0 );
	etqwBotClientState_t* state = ClientState( self );
	if ( bot == NULL || state == NULL || !bot->IsType( idPlayer::Type ) ) {
		return;
	}
	if ( Etqw_PlayerIsDisguised( static_cast< idPlayer* >( bot ) ) ) {
		return;
	}
	state->escort = bot;
	state->escortRequestTime = gameLocal.time;
}
