#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/DemoProperties.h"
#include "etqw/ui/PropertiesImpl.h"

static sdDemoProperties demoPropertiesLocal;

sdProperties::sdProperty* sdDemoProperties::GetProperty( const char* name ) {
	return properties.GetProperty( name, sdProperties::PT_INVALID, false );
}

sdProperties::sdProperty* sdDemoProperties::GetProperty( const char* name, sdProperties::ePropertyType type ) {
	sdProperties::sdProperty* prop = properties.GetProperty( name, sdProperties::PT_INVALID, false );
	if ( prop && prop->GetValueType() != type ) {
		gameLocal.Error( "sdDemoProperties::GetProperty: type mismatch for property '%s'", name );
	}
	return prop;
}

void sdDemoProperties::Init( void ) {
	properties.RegisterProperty( "state",			state );
	state = -1.0f;
	properties.RegisterProperty( "time",			time );
	properties.RegisterProperty( "size",			size );
	properties.RegisterProperty( "position",		position );
	properties.RegisterProperty( "frame",			frame );
	properties.RegisterProperty( "cutIsSet",		cutIsSet );
	properties.RegisterProperty( "cutStartMarker",	cutStartMarker );
	properties.RegisterProperty( "cutEndMarker",	cutEndMarker );

	properties.RegisterProperty( "demoName",		demoName );
	properties.RegisterProperty( "writingMDF",		writingMDF );
	properties.RegisterProperty( "mdfName",			mdfName );

	properties.RegisterProperty( "viewOrigin",		viewOrigin );
	properties.RegisterProperty( "viewAngles",		viewAngles );
}

void sdDemoProperties::Shutdown( void ) {
	properties.Clear();
}

sdUserInterfaceScope& UI_DemoScope( void ) {
	return demoPropertiesLocal;
}

void UI_DemoPropertiesInit( void ) {
	demoPropertiesLocal.Init();
}

void UI_DemoPropertiesShutdown( void ) {
	demoPropertiesLocal.Shutdown();
}
