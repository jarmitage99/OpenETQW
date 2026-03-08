#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UIList.h"
#include "etqw/ui/UiMain.h"

static const int UI_MAX_CHAT_LINES = 128;

idCVar g_chatDefaultColor( "g_chatDefaultColor", "1 1 1 1", CVAR_GAME | CVAR_NOCHEAT | CVAR_PROFILE, "RGBA value for normal chat prints" );
idCVar g_chatTeamColor( "g_chatTeamColor", "1 1 0 1", CVAR_GAME | CVAR_NOCHEAT | CVAR_PROFILE, "RGBA value for team chat prints" );
idCVar g_chatFireTeamColor( "g_chatFireTeamColor", "0.8 0.8 0.8 1", CVAR_GAME | CVAR_NOCHEAT | CVAR_PROFILE, "RGBA value for fire team chat prints" );
extern idCVar g_chatLineTimeout;

struct uiChatLine_t {
	int			time;
	idVec4		color;
	idWStr		text;
	bool		expired;
	bool		obituary;
};

static idList< uiChatLine_t >	chatLines;

static void ChatModeColor( int mode, idVec4& color ) {
	if ( mode == UI_CHAT_MODE_SAY_TEAM || mode == UI_CHAT_MODE_QUICK_TEAM ) {
		sdProperties::sdFromString( color, g_chatTeamColor.GetString() );
	} else if ( mode == UI_CHAT_MODE_SAY_FIRETEAM || mode == UI_CHAT_MODE_QUICK_FIRETEAM ) {
		sdProperties::sdFromString( color, g_chatFireTeamColor.GetString() );
	} else {
		sdProperties::sdFromString( color, g_chatDefaultColor.GetString() );
	}
}

static bool ChatLineExpired( const uiChatLine_t& line ) {
	return ( uiGame.ToGuiTime( gameLocal.time ) - line.time ) >= SEC2MS( g_chatLineTimeout.GetFloat() );
}

void UI_AddChatLine( int mode, const wchar_t* text ) {
	if ( !UI_DoClientSideStuff() ) {
		return;
	}
	if ( chatLines.Num() >= UI_MAX_CHAT_LINES ) {
		chatLines.RemoveIndex( 0 );
	}
	uiChatLine_t& line = chatLines.Alloc();
	line.time = uiGame.ToGuiTime( gameLocal.time );
	line.expired = ChatLineExpired( line );
	line.obituary = false;
	line.color = colorWhite;
	if ( line.expired ) {
		return;
	}
	line.text = text;
	line.obituary = ( mode == UI_CHAT_MODE_OBITUARY );
	ChatModeColor( mode, line.color );
}

void UI_AddChatLine( int mode, const char* text ) {
	UI_AddChatLine( mode, va( L"%hs", text ) );
}

void UI_ChatThink( void ) {
	for ( int i = 0; i < chatLines.Num(); i++ ) {
		chatLines[ i ].expired = ChatLineExpired( chatLines[ i ] );
	}
}

void UI_ClearChat( void ) {
	chatLines.Clear();
}

void UI_CreateChatList( sdUIList* list ) {
	sdUIList::ClearItems( list );

	int mode = 0;
	int num = 0;
	int showExpired = 0;
	list->GetUI()->PopScriptVar( num );
	list->GetUI()->PopScriptVar( mode );
	list->GetUI()->PopScriptVar( showExpired );

	if ( num <= 0 ) {
		num = UI_MAX_CHAT_LINES;
	}

	idWStr cleanedInput;
	int added = 0;
	for ( int i = chatLines.Num() - 1; i >= 0 && added < num; i-- ) {
		const uiChatLine_t& line = chatLines[ i ];
		if ( mode != UI_CHAT_MODE_OBITUARY && line.obituary ) {
			continue;
		}
		if ( mode == UI_CHAT_MODE_OBITUARY && !line.obituary ) {
			continue;
		}
		if ( !showExpired && line.expired ) {
			continue;
		}
		cleanedInput = line.text;
		sdUIList::CleanUserInput( cleanedInput );
		int index = sdUIList::InsertItem( list, cleanedInput.c_str(), 0, 0 );
		sdUIList::SetItemForeColor( list, line.color, index, -1 );
		added++;
	}
}
