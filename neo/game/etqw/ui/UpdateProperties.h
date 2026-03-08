#ifndef __ETQW_UI_UPDATEPROPERTIES_H__
#define __ETQW_UI_UPDATEPROPERTIES_H__

#include "etqw/ui/UserInterfaceTypes.h"

typedef enum {
	UPDATE_AVAIL_UNKNOWN = 0,
	UPDATE_AVAIL_NOREPLY,
	UPDATE_AVAIL_NONE,
	UPDATE_AVAIL_WEB,
	UPDATE_AVAIL_WEB_REQUIRED,
	UPDATE_AVAIL_SOFT,
	UPDATE_AVAIL_REQUIRED
} updateAvailability_t;

typedef enum {
	UPDATE_IDLE = 0,
	UPDATE_WAITING,
	UPDATE_PROCESS_UPDATE,
	UPDATE_INITIATE_DOWNLOAD,
	UPDATE_REMINDING,
	UPDATE_PROMPTING_SETUP,
	UPDATE_PROMPTING,
	UPDATE_DOWNLOADING,
	UPDATE_DOWNLOAD_FAILED,
	UPDATE_PROMPT_DL_FAILED,
	UPDATE_DOWNLOAD_DONE,
	UPDATE_EXECUTE,
	UPDATE_REMIND_READY,
	UPDATE_PROMPT_READY
} updateState_t;

typedef enum {
	UPDATE_GUI_MIN = -1,
	UPDATE_GUI_NONE = 0,
	UPDATE_GUI_DOWNLOAD,
	UPDATE_GUI_WEBSITE,
	UPDATE_GUI_LATER,
	UPDATE_GUI_YES,
	UPDATE_GUI_NO,
	UPDATE_GUI_CANCEL,
	UPDATE_GUI_MAX
} guiUpdateResponse_t;

class sdUpdateManager : public sdUIPropertyHolder {
public:
	typedef sdUITemplateFunction< sdUpdateManager > uiFunction_t;
											sdUpdateManager( void );
											~sdUpdateManager( void );

	virtual sdProperties::sdProperty*		GetProperty( const char* name );
	virtual sdProperties::sdProperty*		GetProperty( const char* name, sdProperties::ePropertyType type );
	virtual sdProperties::sdPropertyHandler& GetProperties() { return properties; }
	virtual const char*						GetName() const { return "updateProperties"; }
	virtual const char*						FindPropertyName( sdProperties::sdProperty* property, sdUserInterfaceScope*& scope ) { scope = this; return properties.NameForProperty( property ); }

	sdUIFunctionInstance*					GetFunction( const char* name );

	void									Init( void );
	void									Shutdown( void );

	void									Script_SetResponse( sdUIFunctionStack& stack );

private:
	static void								InitFunctions();
	static void								ShutdownFunctions();
	static uiFunction_t*					FindFunction( const char* name );

private:
	static idHashMap< uiFunction_t* >		uiFunctions;

	sdWStringProperty						message;
	sdFloatProperty							state;
	sdFloatProperty							availability;
	sdFloatProperty							progress;
	sdFloatProperty							fromServer;

	guiUpdateResponse_t						response;

	sdProperties::sdPropertyHandler			properties;
};

sdUserInterfaceScope&	UI_UpdatesScope( void );
void					UI_UpdatePropertiesInit( void );
void					UI_UpdatePropertiesShutdown( void );

#endif
