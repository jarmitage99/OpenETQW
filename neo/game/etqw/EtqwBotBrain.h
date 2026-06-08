#ifndef __GAME_ETQW_BOTBRAIN_H__
#define __GAME_ETQW_BOTBRAIN_H__

class idPlayer;
class etqwVehicle;
class idEntity;

void Etqw_BotBrainMapShutdown( void );

class etqwBotBrain {
public:
	void					Reset( int clientNum );
	void					Think( idPlayer* player, usercmd_t& cmd );
	void					Replan( void ) { path.Clear(); pathTime = 0; }
	bool					WantsVehicle( const idEntity* vehicle ) const { return vehicleTarget.GetEntity() == vehicle; }
	int						GetMCPBoardTime( void ) const { return mcpBoardTime; }
	int						GetCampAction( void ) const { return campAction; }
	const idEntity*			GetReviveTarget( void ) const { return reviveTarget.GetEntity(); }
	void					ApplySprint( idPlayer* player, usercmd_t& cmd ) const;

private:
	void					Aim( idPlayer* player, const idVec3& target, usercmd_t& cmd );
	void					SelectWeapon( idPlayer* player, int slot, usercmd_t& cmd );
	int						FightSlot( idPlayer* player, idPlayer* enemy );
	bool					WantGrenade( idPlayer* player, idPlayer* enemy );
	bool					ThrowGrenade( idPlayer* player, idPlayer* enemy, usercmd_t& cmd );
	idPlayer*				FindEnemy( idPlayer* player ) const;
	idPlayer*				CurrentEnemy( idPlayer* player );
	int						FindGoal( idPlayer* player ) const;
	bool					NeedsGoal( idPlayer* player, int action ) const;
	bool					CampSpotFree( idPlayer* player, int action ) const;
	int						FindCampGoal( idPlayer* player, idPlayer* enemy, int primary );
	void					Camp( idPlayer* player, usercmd_t& cmd );
	bool					CanReachEnemy( idPlayer* player, idPlayer* enemy );
	int						ChooseFightMove( idPlayer* player, idPlayer* enemy );
	void					ChaseEnemy( idPlayer* player, idPlayer* enemy, usercmd_t& cmd );
	void					FightMove( idPlayer* player, idPlayer* enemy, usercmd_t& cmd );
	bool					MoveTo( idPlayer* player, const idVec3& target, float radius, usercmd_t& cmd );
	void					UseObjective( idPlayer* player, int action, usercmd_t& cmd );
	bool					CanUseGoal( idPlayer* player, int action ) const;
	bool					DriveMCP( idPlayer* player, const idVec3& target, usercmd_t& cmd );
	bool					AvoidDanger( idPlayer* player, usercmd_t& cmd );
	bool					HandleRequests( idPlayer* player, usercmd_t& cmd );
	bool					RideVehicle( idPlayer* player, usercmd_t& cmd );
	bool					GrabVehicle( idPlayer* player, const idVec3& target, usercmd_t& cmd );
	void					PressUse( usercmd_t& cmd );
	bool					ClassTasks( idPlayer* player, usercmd_t& cmd );
	bool					SpawnHostTasks( idPlayer* player, usercmd_t& cmd );
	void					UpdateReviveTarget( idPlayer* player );
	bool					ReviveTasks( idPlayer* player, usercmd_t& cmd );
	bool					CovertTasks( idPlayer* player, usercmd_t& cmd );
	bool					UseToolOn( idPlayer* player, idEntity* target, usercmd_t& cmd );
	idEntity*				FindSupplyPack( idPlayer* player, bool health );
	bool					SelfSupply( idPlayer* player, idPlayer* enemy, usercmd_t& cmd );

	int						clientNum;
	int						goalAction;
	idVec3					moveTarget;
	bool					moveTargetValid;
	idEntityPtr< idEntity >	searchedEnemy;
	int						enemySearchTime;
	idEntityPtr< idEntity >	spawnHostTarget;
	int						spawnHostEndTime;
	int						spawnHostMode;
	idEntityPtr< idEntity >	reviveTarget;
	int						reviveEndTime;
	bool					reviveReached;
	idEntityPtr< idEntity >	reviveIgnore;
	int						reviveIgnoreTime;
	int						covertAction;
	int						covertEndTime;
	int						covertNextTime;
	int						covertFireTime;
	bool					impulseToggle;
	int						lastImpulseTime;
	idVec3					lastCheckOrigin;
	int						lastCheckTime;
	int						stuckTime;
	float					strafe;
	idStr					state;
	idList< idVec3 >		path;
	int						pathIndex;
	idVec3					followOrigin;
	idVec3					pathGoal;
	int						pathTime;
	int						pathType;
	idVec3					progressTarget;
	int						pathAdvanceTime;
	float					progressDistance;
	int						progressTime;
	idVec3					detourPoint;
	int						detourTime;
	int						lastMoveTime;
	idList< idVec3 >		route;
	bool					routeBuilt;
	int						routeIndex;
	idVec3					dangerTarget;
	int						dangerEndTime;
	int						escortClient;
	int						escortEndTime;
	idEntityPtr< idEntity >	repairEntity;
	int						repairEndTime;
	idEntityPtr< idEntity >	packEntity;
	int						packEndTime;
	bool					packHealth;
	bool					packCrate;
	int						supplySelfTime;
	idEntityPtr< idEntity >	vehicleTarget;
	int						vehicleBoardTime;
	int						vehicleGrabDelayTime;
	idList< idVec3 >		vehiclePath;
	int						vehiclePathIndex;
	int						vehiclePathTime;
	idVec3					vehiclePathGoal;
	int						vehicleCheckTime;
	idVec3					vehicleCheckOrigin;
	int						vehicleStuckSince;
	int						vehicleProgressTime;
	float					vehicleProgressDist;
	int						vehicleGoalNode;
	idEntityPtr< idEntity >	decayVehicle;
	int						decayVehicleTime;
	int						mcpBoardTime;
	int						vehicleNoDriverSince;
	int						surrenderClient;
	int						surrenderTime;
	int						deployDelayTime;
	idEntityPtr< idEntity >	mineTarget;
	int						mineEndTime;
	int						mineAction;
	int						mineActionEndTime;
	int						mineIgnoreAction;
	int						mineIgnoreTime;
	int						proneDelay;
	int						fightSlot;
	int						fightSlotTime;
	idVec3					grenadeTarget;
	int						grenadeCheckTime;
	int						grenadeEndTime;
	int						grenadeHoldTime;
	int						campAction;
	int						campLastAction;
	int						campEndTime;
	bool					campRoam;
	bool					campReached;
	bool					campCrouch;
	idVec3					campLook;
	int						fightMove;
	int						fightMoveDir;
	int						fightMoveTime;
	int						fightMoveFails;
	int						fightEnemy;
	bool					fightReachable;
	int						fightReachTime;

	idVec3					RouteTarget( const idVec3& origin, const idVec3& target );

	bool					FollowPath( idPlayer* player, int type, const idVec3& from, const idVec3& target, idVec3& waypoint );
	void					DetourAroundVehicle( idPlayer* player, const idVec3& origin, idVec3& waypoint );
	void					CheckObstacleDecay( idPlayer* player, const idVec3& origin );
	void					DecayBlockingVehicle( idPlayer* player, etqwVehicle* vehicle );
};

#endif
