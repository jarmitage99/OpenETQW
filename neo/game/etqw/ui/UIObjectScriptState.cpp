#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/UserInterfaceManager.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UIObjectScriptState.h"
#include "etqw/ui/UIObject.h"

using namespace sdProperties;

sdUIWindowState::sdUIWindowState( void ) : window( NULL ) {
}

sdUIWindowState::~sdUIWindowState( void ) {
}

void sdUIWindowState::Init( sdUIObject* _window ) {
	window = _window;
}

sdUserInterfaceLocal* sdUIWindowState::GetUI() {
	return window->GetUI();
}

const char*	sdUIWindowState::GetName() const {
	return window->GetName();
}

const char*	sdUIWindowState::GetScopeClassName() const {
	return window->GetScopeClassName();
}

sdUserInterfaceScope* sdUIWindowState::GetSubScope( const char* name ) {
	if( !idStr::Icmp( name, "gui" ) ) {
		return &window->GetUI()->GetState();
	}

	if( !idStr::Icmp( name, "timeline" ) ) {
		return window->GetTimelineManager();
	}

	return NULL;
}

sdProperties::sdProperty* sdUIWindowState::GetProperty( const char* name ) {
	return properties.GetProperty( name, PT_INVALID, false );
}

sdProperties::sdProperty* sdUIWindowState::GetProperty( const char* name, sdProperties::ePropertyType type ) {
	sdProperties::sdProperty* prop = properties.GetProperty( name, type, false );
	return prop;
}

sdUIFunctionInstance* sdUIWindowState::GetFunction( const char* name ) {
	return window->GetFunction( name );
}

sdUIEvaluatorTypeBase* sdUIWindowState::GetEvaluator( const char* name ) {
	return GetUI()->GetState().GetEvaluator( name );
}

int sdUIWindowState::IndexForProperty( sdProperties::sdProperty* property ) {
	return window->GetUI()->GetState().IndexForProperty( property );
}

const char* sdUIWindowState::FindPropertyNameByKey( int index, sdUserInterfaceScope*& scope ) {
	return window->GetUI()->GetState().FindPropertyNameByKey( index, scope );
}

const char* sdUIWindowState::FindPropertyName( sdProperties::sdProperty* property, sdUserInterfaceScope*& scope ) {
	scope = this;
	return properties.NameForProperty( property );
}

void sdUIWindowState::SetPropertyExpression( int propertyKey, int propertyIndex, sdUIExpression* expression ) {
	window->GetUI()->GetState().SetPropertyExpression( propertyKey, propertyIndex, expression );
}

void sdUIWindowState::ClearPropertyExpression( int propertyKey, int propertyIndex ) {
	window->GetUI()->GetState().ClearPropertyExpression( propertyKey, propertyIndex );
}

void sdUIWindowState::RunFunction( int expressionIndex ) {
	window->GetUI()->GetState().RunFunction( expressionIndex );
}

sdUIEventHandle sdUIWindowState::GetEvent( const sdUIEventInfo& info ) const {
	return window->GetEvent( info );
}

void sdUIWindowState::AddEvent( const sdUIEventInfo& info, sdUIEventHandle scriptHandle ) {
	window->AddEvent( info, scriptHandle );
}

int sdUIWindowState::AddExpression( sdUIExpression* expression ) {
	return window->GetUI()->GetState().AddExpression( expression );
}

sdUIExpression*	sdUIWindowState::GetExpression( int index ) {
	return window->GetUI()->GetState().GetExpression( index );
}
