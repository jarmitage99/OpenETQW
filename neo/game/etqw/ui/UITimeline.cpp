#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UserInterfaceTypes.h"
#include "etqw/ui/UITimeline.h"
#include "etqw/ui/UIWindow.h"

const char	sdUITimelineEvent_Identifier[]				= "sdUITimelineEvent";
const char	sdUITemplateFunctionInstance_Identifier[]	= "sdUITemplateFunctionInstance";

sdUITimelineManager::sdUITimelineManager( sdUserInterfaceLocal& ui_, sdUserInterfaceScope& enclosingScope_, sdUIScript& script_ ) :
	ui( ui_ ),
	enclosingScope( enclosingScope_ ),
	script( script_ ) {
}

bool sdUITimelineManager::CreateTimelines( const sdDeclGUITimelineHolder& timelineInfo, const sdDeclGUI* guiDecl ) {
	for( int timelineIndex = 0; timelineIndex < timelineInfo.GetNumTimelines(); timelineIndex++ ) {
		const char* timelineName = timelineInfo.GetTimelineName( timelineIndex );

		sdUITimeline* newTimeline = new sdUITimeline( timelineName, this );
		timelines[ timelineName ] = newTimeline;
	}
	return true;
}

bool sdUITimelineManager::CreateEvents( const sdDeclGUITimelineHolder& timelineInfo, const sdDeclGUI* guiDecl, idTokenCache& tokenCache ) {
	if( timelines.Num() != timelineInfo.GetNumTimelines() ) {
		assert( 0 );
		return false;
	}

	for( int timelineIndex = 0; timelineIndex < timelines.Num(); timelineIndex++ ) {
		sdUITimeline* newTimeline = timelines.FindIndex( timelineIndex )->second;

		newTimeline->CreateEvents( *timelineInfo.GetTimeline( timelineIndex ), guiDecl, tokenCache );
	}
	return true;
}

bool sdUITimelineManager::CreateProperties( const sdDeclGUITimelineHolder& timelineInfo, const sdDeclGUI* guiDecl, const idTokenCache& tokenCache ) {
	if( timelines.Num() != timelineInfo.GetNumTimelines() ) {
		assert( 0 );
		return false;
	}

	for( int timelineIndex = 0; timelineIndex < timelines.Num(); timelineIndex++ ) {
		sdUITimeline* newTimeline = timelines.FindIndex( timelineIndex )->second;

		newTimeline->CreateProperties( *timelineInfo.GetTimeline( timelineIndex ), guiDecl, tokenCache );
	}
	return true;
}

sdUserInterfaceScope* sdUITimelineManager::GetSubScope( const char* name ) {
	timelineHash_t::Iterator iter = timelines.Find( name );
	if( iter != timelines.End() ) {
		return iter->second;
	}
	return NULL;
}

void sdUITimelineManager::Clear() {
	timelines.DeleteValues();
	timelines.Clear();
	resetScopes.SetNum( 0, false );
	timelineEvents.DeleteContents( true );
}

void sdUITimelineManager::PostTimelineEvent( int offset, int index, sdUITimeline* scope ) {
	sdUITimelineEvent* event = new sdUITimelineEvent;
	event->index = index;
	event->timeline = scope;
	event->time	= ui.GetCurrentTime() + offset;

	timelineEvents.Append( event );
}

void sdUITimelineManager::ClearTimelineEvents( sdUITimeline* scope ) {
	int i;
	for ( i = timelineEvents.Num() - 1; i >= 0; i-- ) {
		if ( timelineEvents[ i ]->timeline == scope ) {
			delete timelineEvents[ i ];
			timelineEvents.RemoveIndex( i );
		}
	}
}

void sdUITimelineManager::ResetAllTimelines() {
	for( int i = 0; i < timelines.Num(); i++ ) {
		sdUITimeline* timeline = timelines.FindIndex( i )->second;
		timeline->Reset();
	}
}

void sdUITimelineManager::ClearAllTimelines() {
	for( int i = 0; i < timelines.Num(); i++ ) {
		sdUITimeline* timeline = timelines.FindIndex( i )->second;
		timeline->Clear();
	}
}

void sdUITimelineManager::PushAllTimelines() {
	for( int i = 0; i < timelines.Num(); i++ ) {
		sdUITimeline* timeline = timelines.FindIndex( i )->second;
		timeline->PushEvents();
	}
}

void sdUITimelineManager::OnSnapshotHitch( int delta ) {
	for ( int i = 0; i < timelineEvents.Num(); i++ ) {
		sdUITimelineEvent* event = timelineEvents[ i ];
		event->time -= delta;
	}
}

void sdUITimelineManager::Run( int time ) {
	for ( int i = 0; i < timelineEvents.Num(); ) {
		sdUITimelineEvent* event = timelineEvents[ i ];
		if ( time >= event->time ) {
			event->timeline->RunTimeEvent( event->index );
			if ( timelineEvents.Remove( event ) ) {
				delete event;
			}
			i = 0;
		} else {
			i++;
		}
	}
	for ( int i = 0; i < resetScopes.Num(); i++ ) {
		resetScopes[ i ]->Reset();
	}
	resetScopes.SetNum( 0, false );
}

const char sdUITemplateFunctionInstance_IdentifierTimeline[] = "sdUITimelineFunction";
idHashMap< sdUITemplateFunction< sdUITimeline >* >	sdUITimeline::timelineFunctions;

sdUITimeline::sdUITimeline( const char* name_, sdUITimelineManager* manager_ ) :
	active( 1.0f ),
	name( name_ ),
	needsReset( false ),
	resetTime( 0 ),
	manager( manager_ ) {

	events.SetNumEvents( TE_NUM_EVENTS );

	properties.RegisterProperty( "active", active );
	properties.RegisterProperty( "name", name );

	name.SetReadOnly( true );

	UI_ADD_FLOAT_CALLBACK( active, sdUITimeline, OnActiveChanged );
}

bool sdUITimeline::RunTimeEvent( int index ) {
	return script.RunEventHandle( events.GetEvent( sdUIEventInfo( TE_ONTIME, index ) ), this );
}

sdProperties::sdProperty* sdUITimeline::GetProperty( const char* name ) {
	using namespace sdProperties;
	sdProperty* prop = properties.GetProperty( name, sdProperties::PT_INVALID, false );
	if( !prop ) {
		return manager->GetScope().GetProperty( name );
	}
	return prop;
}

sdProperties::sdProperty* sdUITimeline::GetProperty( const char* name, sdProperties::ePropertyType type ) {
	using namespace sdProperties;
	sdProperty* prop = properties.GetProperty( name, type, false );
	if( !prop ) {
		return manager->GetScope().GetProperty( name, type );
	}
	return prop;
}

const char* sdUITimeline::FindPropertyName( sdProperties::sdProperty* property, sdUserInterfaceScope*& scope ) {
	scope = this;
	return properties.NameForProperty( property );
}

void sdUITimeline::PushEvents() {
	Clear();

	if( active == 0.0f ) {
		return;
	}

	for( int i = 0; i < timeline.Num(); i++ ) {
		if( timeline[ i ] >= resetTime ) {
			manager->PostTimelineEvent( timeline[ i ] - resetTime, i, this );
		}
	}
}

void sdUITimeline::Clear() {
	manager->ClearTimelineEvents( this );
}

sdUIFunctionInstance* sdUITimeline::GetFunction( const char* name ) {
	const sdUITemplateFunction< sdUITimeline >* function = sdUITimeline::FindFunction( name );
	if( !function ) {
		return manager->GetScope().GetFunction( name );
	}

	return new sdUITemplateFunctionInstance< sdUITimeline, sdUITemplateFunctionInstance_IdentifierTimeline >( this, function );
}

const sdUITemplateFunction< sdUITimeline >* sdUITimeline::FindFunction( const char* name ) {
	sdUITemplateFunction< sdUITimeline >** ptr;
	return timelineFunctions.Get( name, &ptr ) ? *ptr : NULL;
}

void sdUITimeline::InitFunctions() {
	timelineFunctions.Set( "resetTime",	new sdUITemplateFunction< sdUITimeline >( 'v', "f",	&sdUITimeline::Script_ResetTime ) );
}

void sdUITimeline::OnActiveChanged( const float oldValue, const float newValue ) {
	if( newValue == 0.0f ) {
		Clear();
	} else {
		DeferredReset();
	}
}

void sdUITimeline::Reset() {
	PushEvents();
}

void sdUITimeline::DeferredReset() {
	manager->DeferredResetTimeline( this );
}

bool sdUITimeline::CreateEvents( const sdDeclGUITimeline& timelineInfo, const sdDeclGUI* guiDecl, idTokenCache& tokenCache ) {
	const idList< sdDeclGUITimeEvent* > events = timelineInfo.GetEvents();
	const idList< sdDeclGUIProperty* > properties = timelineInfo.GetProperties();

	timeline.AssureSize( events.Num() );

	idList<unsigned short> constructorTokens;
	bool hasValues = sdDeclGUI::CreateConstructor( properties, constructorTokens, tokenCache );

	if ( hasValues ) {
		idLexer parser( sdDeclGUI::LEXER_FLAGS );
		parser.LoadTokenStream( constructorTokens, tokenCache, "sdUITimeline::CreateEvents" );

		sdUIEventInfo constructionEvent( TE_CONSTRUCTOR, 0 );
		script.ParseEvent( &parser, constructionEvent, this );
		script.RunEventHandle( GetEvent( constructionEvent ), this );
	}

	for( int eventIndex = 0; eventIndex < events.Num(); eventIndex++ ) {
		const sdDeclGUITimeEvent* eventInfo = events[ eventIndex ];

		sdUserInterfaceLocal::PushTrace( eventInfo->GetTextInfo() );

		idLexer parser( sdDeclGUI::LEXER_FLAGS );
		parser.LoadTokenStream( eventInfo->GetTokenIndices(), tokenCache, va( "onTime '%i'", eventInfo->GetStartTime() ) );

		script.ParseEvent( &parser, sdUIEventInfo( TE_ONTIME, eventIndex ), this );

		timeline[ eventIndex ] = eventInfo->GetStartTime();

		sdUserInterfaceLocal::PopTrace();
	}
	return true;
}

bool sdUITimeline::CreateProperties( const sdDeclGUITimeline& declProperties, const sdDeclGUI* guiDecl, const idTokenCache& tokenCache ) {
	sdUIWindow::SetupProperties( properties, declProperties.GetProperties(), manager->GetUI(), tokenCache );
	return true;
}

void sdUITimeline::Script_ResetTime( sdUIFunctionStack& stack ) {
	stack.Pop( resetTime );
	DeferredReset();
}

void sdUITimeline::OnSnapshotHitch( int delta ) {
	for( int i = 0; i < timeline.Num(); i++ ) {
		timeline[ i ] -= delta;
	}
}
