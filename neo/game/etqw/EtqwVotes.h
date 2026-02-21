#ifndef __GAME_ETQW_VOTES_H__
#define __GAME_ETQW_VOTES_H__

class idPlayer;
class idEntity;
class idBitMsg;
class etqwTeamInfo;

enum etqwVoteId_t {
	ETQW_VI_NONE,
	ETQW_VI_FIRETEAM_INVITE,
	ETQW_VI_FIRETEAM_PROPOSE,
	ETQW_VI_TEAMKILL_COMPLAINT
};

class etqwVoteFinalizer {
public:
	virtual						~etqwVoteFinalizer( void ) { }
	virtual void				OnVoteCompleted( bool passed ) const = 0;
};

class etqwPlayerVote {
public:
	enum voteState_t {
		VS_NOT_VOTED,
		VS_CANNOT_VOTE,
		VS_YES,
		VS_NO
	};

								etqwPlayerVote( void );
								~etqwPlayerVote( void );

	void						Init( int _index ) { index = _index; }
	void						MakePrivateVote( idPlayer* client );
	void						MakeGlobalVote( void );
	void						SetFinalizer( etqwVoteFinalizer* _finalizer );
	void						SetText( const char* toolTip ) { text = toolTip; }
	void						AddTextParm( const char* parm ) { textParms.Append( parm ); }
	void						DisableFinishMessage( void ) { displayFinishedMessage = false; }
	void						Tag( etqwVoteId_t id, idEntity* object );
	bool						Match( etqwVoteId_t id, idEntity* object ) const;
	void						Start( idPlayer* player );
	void						Vote( idPlayer* client, bool result );
	void						CountVote( bool result );
	bool						Complete( void );
	bool						GetDisplayFinishedMessage( void ) const { return displayFinishedMessage; }
	bool						GetPlayerCanVote( int clientNum ) const { return votes[ clientNum ] == VS_NOT_VOTED; }
	voteState_t					GetVoteState( int clientNum ) const { return votes[ clientNum ]; }
	void						SetVoteState( int clientNum, voteState_t state ) { votes[ clientNum ] = state; }
	int							GetIndex( void ) const { return index; }
	int							GetEndTime( void ) const { return endTime; }
	void						SetEndTime( int time ) { endTime = time; }
	int							GetYesCount( void ) const { return yesCount; }
	int							GetNoCount( void ) const { return noCount; }
	const char*					GetFinalText( void ) const { return finalText.c_str(); }
	void						SetFinalText( const char* text ) { finalText = text; }
	etqwVoteFinalizer*			GetFinalizer( void ) const { return finalizer; }
	void						SendCreate( int clientNum ) const;

private:
	enum mode_t {
		MODE_GLOBAL,
		MODE_TEAM,
		MODE_PRIVATE
	};

	bool						CanVote( idPlayer* player ) const;
	void						SetVoteFlags( void );
	void						SendToVoters( const idBitMsg& msg ) const;

	int							index;
	mode_t						mode;
	etqwTeamInfo*				modeTeam;
	idEntityPtr< idPlayer >		modeClient;
	etqwVoteFinalizer*			finalizer;
	idStr						text;
	idStrList					textParms;
	idStr						finalText;
	int							endTime;
	voteState_t					votes[ MAX_CLIENTS ];
	int							yesCount;
	int							noCount;
	int							totalCount;
	bool						displayFinishedMessage;
	etqwVoteId_t				voteId;
	idEntityPtr< idEntity >		voteObject;
	idEntityPtr< idPlayer >		voteCaller;
};

etqwPlayerVote*	Etqw_AllocVote( void );
etqwPlayerVote*	Etqw_FindVote( etqwVoteId_t id, idEntity* object );
int				Etqw_NumActiveVotes( etqwVoteId_t id, idEntity* object );
void			Etqw_CancelVote( etqwVoteId_t id, idEntity* object );
void			Etqw_CancelFireTeamVotesForPlayer( idPlayer* player );
etqwPlayerVote*	Etqw_GetActiveVote( idPlayer* player );

int				Etqw_NumCallVotes( void );
int				Etqw_NextCallVoteTime( int clientNum );
bool			Etqw_CanUseCallVote( int index, idPlayer* player );
idStr			Etqw_CallVoteTitle( int index );
void			Etqw_CallVoteOptions( int index, idStrList& titles, idStrList& values );
void			Etqw_CallVoteOptionImages( int index, idStrList& images );
void			Etqw_ExecCallVote( int index, const char* value );
const char*		Etqw_CallVoteCommand( int index );
void			Etqw_ServerConfigNames( idStrList& names );

void			Etqw_PlayerTeamKilled( idPlayer* victim, idEntity* attacker );

void			Etqw_VotesServerMessage( int clientNum, int id, const idBitMsg& msg );
void			Etqw_VotesClientMessage( const idBitMsg& msg );
void			Etqw_VotesClientLeft( int clientNum );
bool			Etqw_IsClientBanned( const char* address );
void			Etqw_SetPendingClientAddress( const char* address );
void			Etqw_ClientConnected( int clientNum );
bool			Etqw_IsChatMuted( int clientNum );
void			Etqw_SetChatMuted( idPlayer* player, bool muted );
void			Etqw_KickClient( idPlayer* player, bool kickBan );
void			Etqw_BanClient( idPlayer* player, int minutes );
void			Etqw_ListBans( void );
bool			Etqw_UnBan( int index );
bool			Etqw_IsPlayableMap( const char* name );
const char*		Etqw_ServerConfigFile( const char* name );

void			Etqw_VotesInit( void );
void			Etqw_VotesMapShutdown( void );
void			Etqw_VotesThink( void );

#endif
