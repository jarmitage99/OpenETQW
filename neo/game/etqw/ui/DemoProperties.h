#ifndef __ETQW_UI_DEMOPROPERTIES_H__
#define __ETQW_UI_DEMOPROPERTIES_H__

#include "etqw/ui/UserInterfaceTypes.h"

class sdDemoProperties : public sdUIPropertyHolder {
public:
												sdDemoProperties( void ) {}
												~sdDemoProperties( void ) {}

	virtual sdProperties::sdProperty*			GetProperty( const char* name );
	virtual sdProperties::sdProperty*			GetProperty( const char* name, sdProperties::ePropertyType type );
	virtual sdProperties::sdPropertyHandler&	GetProperties() { return properties; }
	virtual const char*							FindPropertyName( sdProperties::sdProperty* property, sdUserInterfaceScope*& scope ) { scope = this; return properties.NameForProperty( property ); }

	virtual const char*							GetName() const { return "demoProperties"; }

	void										Init( void );
	void										Shutdown( void );

private:
	sdFloatProperty		state;

	sdFloatProperty		time;
	sdFloatProperty		size;
	sdFloatProperty		position;

	sdFloatProperty		frame;

	sdFloatProperty		cutIsSet;
	sdFloatProperty		cutStartMarker;
	sdFloatProperty		cutEndMarker;

	sdStringProperty	demoName;
	sdFloatProperty		writingMDF;
	sdStringProperty	mdfName;

	sdVec3Property		viewOrigin;
	sdVec3Property		viewAngles;

	sdProperties::sdPropertyHandler				properties;
};

sdUserInterfaceScope&	UI_DemoScope( void );
void					UI_DemoPropertiesInit( void );
void					UI_DemoPropertiesShutdown( void );

#endif
