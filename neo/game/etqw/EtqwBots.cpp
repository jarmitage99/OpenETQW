#include "sys/platform.h"
#include "framework/CmdSystem.h"
#include "framework/async/NetworkSystem.h"
#include "Game_local.h"
#include "Player.h"

#include "etqw/EtqwBots.h"
#include "etqw/EtqwClasses.h"
#include "etqw/EtqwBotBrain.h"
#include "etqw/EtqwBotWorld.h"
#include "etqw/EtqwPlayer.h"
#include "etqw/EtqwSpawn.h"
#include "etqw/EtqwTeams.h"
#include "etqw/EtqwVehicle.h"

idCVar bot_enable( "bot_enable", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL | CVAR_SERVERINFO, "allows bots on a server" );
idCVar bot_minClients( "bot_minClients", "-1", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER, "the server adds bots until this many clients are in the game, -1 adds none" );
idCVar bot_allowClassChanges( "bot_allowClassChanges", "1", CVAR_GAME | CVAR_BOOL | CVAR_NOCHEAT, "0 = bots won't ever change their class. 1 = Bots can change their class thru script/code." );
idCVar bot_useRearSpawn( "bot_useRearSpawn", "1", CVAR_GAME | CVAR_BOOL, "debug bots using rear spawns" );
idCVar bot_useSuicideWhenStuck( "bot_useSuicideWhenStuck", "1", CVAR_GAME | CVAR_BOOL, "0 = bots never suicide when stuck. 1 = bots suicide if they detect that they're stuck" );
idCVar bot_allowObstacleDecay( "bot_allowObstacleDecay", "1", CVAR_GAME | CVAR_BOOL, "0 = dont allow obstacle decay. 1 = allow obstacle decay." );

extern idCVar g_etqwTeam;
extern idCVar g_etqwClass;

struct etqwBotSlot_t {
	bool					active;
	idStr					team;
	idStr					playerClass;
	int						classOption;
	bool					kick;
	bool					spawnChosen;
	etqwBotBrain			brain;
};

static etqwBotSlot_t	bots[ MAX_CLIENTS ];

static int ClassIndex( int clientNum );
static void ChooseBotSpawn( int clientNum, idPlayer* player );
static idStr			clientTeams[ MAX_CLIENTS ];
static int				nextMinClientsCheck;

bool Etqw_IsBot( int clientNum ) {
	return clientNum >= 0 && clientNum < MAX_CLIENTS && bots[ clientNum ].active;
}

bool Etqw_BotWantsVehicle( int clientNum, const idEntity* vehicle ) {
	return Etqw_IsBot( clientNum ) && bots[ clientNum ].brain.WantsVehicle( vehicle );
}

int Etqw_BotMCPBoardTime( int clientNum ) {
	return Etqw_IsBot( clientNum ) ? bots[ clientNum ].brain.GetMCPBoardTime() : 0;
}

int Etqw_BotCampAction( int clientNum ) {
	return Etqw_IsBot( clientNum ) ? bots[ clientNum ].brain.GetCampAction() : -1;
}

const idEntity* Etqw_BotReviveTarget( int clientNum ) {
	return Etqw_IsBot( clientNum ) ? bots[ clientNum ].brain.GetReviveTarget() : NULL;
}

const char* Etqw_BotClass( int clientNum ) {
	return Etqw_IsBot( clientNum ) ? bots[ clientNum ].playerClass.c_str() : "";
}

const char* Etqw_ClientTeam( int clientNum ) {
	if ( Etqw_IsBot( clientNum ) ) {
		return bots[ clientNum ].team.c_str();
	}
	if ( clientNum >= 0 && clientNum < MAX_CLIENTS && clientTeams[ clientNum ].Length() > 0 ) {
		return clientTeams[ clientNum ].c_str();
	}
	if ( clientNum == gameLocal.localClientNum || clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return g_etqwTeam.GetString();
	}
	const char* team = gameLocal.userInfo[ clientNum ].GetString( "g_etqwTeam", "gdf" );
	return idStr::Icmp( team, "strogg" ) == 0 ? "strogg" : "gdf";
}

void Etqw_StoreClientTeam( int clientNum, const char* team, const char* playerClass ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return;
	}
	if ( Etqw_IsBot( clientNum ) ) {
		bots[ clientNum ].team = team;
		bots[ clientNum ].playerClass = playerClass;
		bots[ clientNum ].brain.Reset( clientNum );
		return;
	}
	clientTeams[ clientNum ] = team;
	if ( clientNum == gameLocal.localClientNum ) {
		g_etqwTeam.SetString( team );
		g_etqwClass.SetString( playerClass );
	}
}

void Etqw_ClearClientTeam( int clientNum ) {
	if ( clientNum >= 0 && clientNum < MAX_CLIENTS ) {
		clientTeams[ clientNum ].Clear();
	}
}

bool Etqw_HasClientTeam( int clientNum ) {
	return clientNum >= 0 && clientNum < MAX_CLIENTS && clientTeams[ clientNum ].Length() > 0;
}

void Etqw_KickBot( int clientNum ) {
	if ( Etqw_IsBot( clientNum ) ) {
		bots[ clientNum ].kick = true;
	}
}

static int CountTeam( const char* team ) {
	int count = 0;
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent != NULL && ent->IsType( idPlayer::Type ) && idStr::Icmp( Etqw_ClientTeam( i ), team ) == 0 ) {
			count++;
		}
	}
	return count;
}

static const char* teamClasses[ 2 ][ 5 ] = {
	{ "medic", "soldier", "engineer", "fieldops", "covertops" },
	{ "technician", "aggressor", "constructor", "oppressor", "infiltrator" }
};

static int TeamIndex( const char* team ) {
	return idStr::Icmp( team, "strogg" ) == 0 ? 1 : 0;
}

static int CountClass( const char* team, const char* playerClass, int ignore ) {
	int count = 0;
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( i == ignore || ent == NULL || !ent->IsType( idPlayer::Type ) || idStr::Icmp( Etqw_ClientTeam( i ), team ) != 0 ) {
			continue;
		}
		const char* current = Etqw_IsBot( i ) ? bots[ i ].playerClass.c_str() : ent->spawnArgs.GetString( "etqw_class" );
		if ( idStr::Icmp( current, playerClass ) == 0 ) {
			count++;
		}
	}
	return count;
}

static const char* ChooseClass( const char* team, int ignore ) {
	int teamIndex = TeamIndex( team );
	int critical = etqwBotWorldState.goals.criticalClass[ teamIndex ];
	if ( critical >= 0 && critical < 5 && CountClass( team, teamClasses[ teamIndex ][ critical ], ignore ) == 0 ) {
		return teamClasses[ teamIndex ][ critical ];
	}
	static const int order[ 5 ] = { 1, 0, 2, 3, 4 };
	const char* best = teamClasses[ teamIndex ][ order[ 0 ] ];
	int bestCount = CountClass( team, best, ignore );
	for ( int i = 1; i < 5; i++ ) {
		const char* playerClass = teamClasses[ teamIndex ][ order[ i ] ];
		int count = CountClass( team, playerClass, ignore );
		if ( count < bestCount ) {
			best = playerClass;
			bestCount = count;
		}
	}
	return best;
}

static int SoldierOption( int clientNum ) {
	int teamIndex = TeamIndex( bots[ clientNum ].team );
	bool haveRocket = false;
	bool haveHeavy = false;
	for ( int i = 0; i < gameLocal.numClients; i++ ) {
		idEntity* ent = gameLocal.entities[ i ];
		if ( i == clientNum || ent == NULL || !ent->IsType( idPlayer::Type ) || TeamIndex( Etqw_ClientTeam( i ) ) != teamIndex ) {
			continue;
		}
		const char* playerClass = Etqw_IsBot( i ) ? bots[ i ].playerClass.c_str() : ent->spawnArgs.GetString( "etqw_class" );
		if ( idStr::Icmp( playerClass, teamClasses[ teamIndex ][ 1 ] ) != 0 ) {
			continue;
		}
		int option = Etqw_ClientClassOption( i );
		haveRocket |= option == 1;
		haveHeavy |= option == 2;
	}
	if ( !haveRocket ) {
		return 1;
	}
	return haveHeavy ? bots[ clientNum ].classOption : 2;
}

static int FreeBotSlot( void ) {
	for ( int i = MAX_CLIENTS - 1; i > gameLocal.localClientNum; i-- ) {
		if ( gameLocal.entities[ i ] == NULL && !bots[ i ].active && gameLocal.userInfo[ i ].GetNumKeyVals() == 0 ) {
			return i;
		}
	}
	return -1;
}

static bool AddBot( const char* team, const char* playerClass ) {
	if ( !gameLocal.isMultiplayer || gameLocal.isClient || !bot_enable.GetBool() ) {
		gameLocal.Printf( "bots need a server: spawnServer <map>\n" );
		return false;
	}
	int slot = FreeBotSlot();
	if ( slot < 0 ) {
		gameLocal.Printf( "no free client slot for a bot\n" );
		return false;
	}
	etqwBotSlot_t& bot = bots[ slot ];
	bot.active = true;
	bot.team = team;
	bot.playerClass = playerClass[ 0 ] ? playerClass : ChooseClass( team, slot );
	bot.classOption = 0;
	if ( ClassIndex( slot ) == 1 ) {
		bot.classOption = SoldierOption( slot );
	}
	bot.kick = false;
	bot.brain.Reset( slot );
	gameLocal.ServerClientConnect( slot, "BOT" );
	idDict info;
	info.Set( "ui_name", va( "Bot %d", slot ) );
	info.Set( "ui_spectate", "Play" );
	gameLocal.SetUserInfo( slot, info, false, false );
	gameLocal.ServerClientBegin( slot );
	gameLocal.mpGame.EnterGame( slot );
	gameLocal.Printf( "bot %d joined %s as %s\n", slot, team, bot.playerClass.c_str() );
	return true;
}

static void Etqw_AddBot_f( const idCmdArgs& args ) {
	const char* team = args.Argc() > 1 ? args.Argv( 1 ) : ( CountTeam( "gdf" ) <= CountTeam( "strogg" ) ? "gdf" : "strogg" );
	if ( idStr::Icmp( team, "gdf" ) != 0 && idStr::Icmp( team, "strogg" ) != 0 ) {
		gameLocal.Printf( "usage: addBot [gdf|strogg] [class]\n" );
		return;
	}
	AddBot( team, args.Argc() > 2 ? args.Argv( 2 ) : "" );
}

void Etqw_BotsInit( void ) {
	cmdSystem->AddCommand( "addBot", Etqw_AddBot_f, CMD_FL_GAME, "adds a bot on a server: addBot [gdf|strogg] [class]" );
}

void Etqw_BotsMapShutdown( void ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		bots[ i ].active = false;
		bots[ i ].kick = false;
		bots[ i ].team.Clear();
		bots[ i ].playerClass.Clear();
	}
	nextMinClientsCheck = 0;
	Etqw_BotBrainMapShutdown();
}

static void CheckMinClients( void ) {
	if ( bot_minClients.GetInteger() < 0 || !gameLocal.isMultiplayer || gameLocal.isClient || gameLocal.time < nextMinClientsCheck ) {
		return;
	}
	nextMinClientsCheck = gameLocal.time + 1000;
	int clients = CountTeam( "gdf" ) + CountTeam( "strogg" );
	if ( clients < bot_minClients.GetInteger() ) {
		AddBot( CountTeam( "gdf" ) <= CountTeam( "strogg" ) ? "gdf" : "strogg", "" );
	}
}

void Etqw_BotsFrame( usercmd_t* usercmds ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( !bots[ i ].active || !bots[ i ].kick ) {
			continue;
		}
		gameLocal.Printf( "bot %d kicked\n", i );
		gameLocal.ServerClientDisconnect( i );
		gameLocal.userInfo[ i ].Clear();
		bots[ i ].active = false;
		bots[ i ].kick = false;
		bots[ i ].team.Clear();
		bots[ i ].playerClass.Clear();
	}
	CheckMinClients();
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( !bots[ i ].active ) {
			continue;
		}
		idEntity* ent = gameLocal.entities[ i ];
		if ( ent == NULL || !ent->IsType( idPlayer::Type ) ) {
			continue;
		}
		idPlayer* player = static_cast< idPlayer* >( ent );
		if ( !player->IsInLimbo() && !player->IsEtqwDead() ) {
			bots[ i ].spawnChosen = false;
		} else if ( !bots[ i ].spawnChosen ) {
			bots[ i ].spawnChosen = true;
			ChooseBotSpawn( i, player );
		}
		if ( player->IsInLimbo() || player->IsEtqwDead() ) {
			int teamIndex = TeamIndex( bots[ i ].team );
			int critical = etqwBotWorldState.goals.criticalClass[ teamIndex ];
			if ( critical >= 0 && critical < 5 && CountClass( bots[ i ].team, teamClasses[ teamIndex ][ critical ], -1 ) == 0 ) {
				bots[ i ].playerClass = teamClasses[ teamIndex ][ critical ];
				bots[ i ].classOption = 0;
			}
			if ( ClassIndex( i ) == 1 ) {
				bots[ i ].classOption = SoldierOption( i );
			}
		}
		bots[ i ].brain.Think( player, usercmds[ i ] );
		bots[ i ].brain.ApplySprint( player, usercmds[ i ] );
		networkSystem->ServerSetBotUserCommand( i, usercmds[ i ] );
	}
}

static const float BOT_MAX_VEHICLE_RANGE = 2500.0f;
static const int BOT_MAX_REAR_SPAWN_NUMBER = 2;

static bool VehicleNearLocation( idPlayer* player, const idVec3& origin ) {
	for ( idEntity* ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( !ent->IsType( etqwVehicle::Type ) || ent->health <= 0 || ent->etqwGameTeam != player->etqwGameTeam ) {
			continue;
		}
		etqwVehicle* vehicle = static_cast< etqwVehicle* >( ent );
		if ( vehicle->GetDriver() != NULL || vehicle->immobilized || vehicle->HasDetachedParts() ) {
			continue;
		}
		if ( ( vehicle->GetPhysics()->GetOrigin() - origin ).LengthSqr() > Square( BOT_MAX_VEHICLE_RANGE ) ) {
			continue;
		}
		return true;
	}
	return false;
}

static void ChooseBotSpawn( int clientNum, idPlayer* player ) {
	idEntity* current = Etqw_GetPlayerSpawnPoint( clientNum );
	int teamIndex = TeamIndex( bots[ clientNum ].team );
	if ( teamIndex == 1 && current != NULL ) {
		for ( int i = 0; i < ETQW_BOT_MAX_SPAWNHOSTS; i++ ) {
			if ( etqwBotWorldState.spawnHosts[ i ].GetEntity() == current ) {
				return;
			}
		}
	}
	Etqw_SetPlayerSpawnPoint( clientNum, NULL );
	if ( !bot_useRearSpawn.GetBool() || player->etqwGameTeam == NULL || teamIndex < 0 || !etqwBotWorldState.goals.useRearSpawn[ teamIndex ] ) {
		return;
	}
	idEntity* homeBase = etqwBotWorldState.goals.rearSpawn[ teamIndex ].GetEntity();
	if ( homeBase == NULL ) {
		return;
	}
	if ( etqwBotWorldState.goals.criticalClass[ teamIndex ] == ClassIndex( clientNum ) ) {
		return;
	}
	if ( !VehicleNearLocation( player, homeBase->GetPhysics()->GetOrigin() ) ) {
		return;
	}
	int atRear = 0;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( bots[ i ].active && i != clientNum && Etqw_GetPlayerSpawnPoint( i ) == homeBase ) {
			atRear++;
		}
	}
	if ( atRear >= BOT_MAX_REAR_SPAWN_NUMBER || gameLocal.random.RandomInt( 100 ) >= etqwBotWorldState.goals.rearSpawnPercentage[ teamIndex ] ) {
		return;
	}
	Etqw_SetPlayerSpawnPoint( clientNum, homeBase );
}

int Etqw_BotClassOption( int clientNum ) {
	return Etqw_IsBot( clientNum ) ? bots[ clientNum ].classOption : 0;
}

static int ClassIndex( int clientNum ) {
	int teamIndex = TeamIndex( bots[ clientNum ].team );
	for ( int i = 0; i < 5; i++ ) {
		if ( !bots[ clientNum ].playerClass.Icmp( teamClasses[ teamIndex ][ i ] ) ) {
			return i;
		}
	}
	return -1;
}

void Etqw_BotsSetTeamNeededClass( int team, int neededClass, int sampleClass, int minNeeded, bool priority ) {
	if ( neededClass < 0 || neededClass >= 5 ) {
		return;
	}
	const char* teamName = team == 1 ? "strogg" : "gdf";
	int numClass = CountClass( teamName, teamClasses[ team ][ neededClass ], -1 );
	for ( int pass = 0; pass < 2 && numClass < minNeeded; pass++ ) {
		for ( int i = 0; i < MAX_CLIENTS && numClass < minNeeded; i++ ) {
			if ( !bots[ i ].active || TeamIndex( bots[ i ].team ) != team ) {
				continue;
			}
			int current = ClassIndex( i );
			if ( current == neededClass ) {
				continue;
			}
			if ( pass == 0 ? current != sampleClass : current == 0 ) {
				continue;
			}
			bots[ i ].playerClass = teamClasses[ team ][ neededClass ];
			bots[ i ].classOption = 0;
			numClass++;
			idEntity* ent = gameLocal.entities[ i ];
			if ( priority && ent != NULL && ent->IsType( idPlayer::Type ) ) {
				static_cast< idPlayer* >( ent )->Kill( false, false );
			}
		}
	}
}

void Etqw_BotsSwitchTeamWeapons( int team, int playerClass, int desiredWeapon, bool randomly ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( !bots[ i ].active ) {
			continue;
		}
		int classIndex = ClassIndex( i );
		if ( playerClass != -1 && classIndex != playerClass ) {
			continue;
		}
		if ( team != -1 && TeamIndex( bots[ i ].team ) != team ) {
			continue;
		}
		if ( randomly && gameLocal.random.RandomInt( 100 ) > 50 ) {
			continue;
		}
		int option = -1;
		if ( desiredWeapon == 11 ) {
			if ( classIndex == 0 || classIndex == 2 ) {
				option = 1;
			} else if ( classIndex == 1 ) {
				option = 3;
			}
		} else if ( desiredWeapon == 15 ) {
			option = classIndex == 4 ? 1 : -1;
		} else if ( desiredWeapon == 2 ) {
			option = 0;
		} else if ( desiredWeapon == 5 ) {
			option = classIndex == 1 ? 1 : -1;
		} else if ( desiredWeapon == 6 ) {
			option = 2;
		}
		if ( option != -1 ) {
			bots[ i ].classOption = option;
		}
	}
}

void Etqw_BotsReplan( int team, int playerClass ) {
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( !bots[ i ].active ) {
			continue;
		}
		if ( team != -1 && TeamIndex( bots[ i ].team ) != team ) {
			continue;
		}
		if ( playerClass != -1 && ClassIndex( i ) != playerClass ) {
			continue;
		}
		bots[ i ].brain.Replan();
	}
}
