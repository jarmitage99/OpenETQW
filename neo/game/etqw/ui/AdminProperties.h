#ifndef __ETQW_UI_ADMINPROPERTIES_H__
#define __ETQW_UI_ADMINPROPERTIES_H__

#include "etqw/ui/UserInterfaceTypes.h"

class sdDeclLocStr;

class sdAdminProperties : public sdUIPropertyHolder {
public:
	virtual sdProperties::sdProperty*			GetProperty( const char* name );
	virtual sdProperties::sdProperty*			GetProperty( const char* name, sdProperties::ePropertyType type );
	virtual sdProperties::sdPropertyHandler&	GetProperties() { return properties; }
	virtual const char*							GetName() const { return "adminProperties"; }
	virtual const char*							FindPropertyName( sdProperties::sdProperty* property, sdUserInterfaceScope*& scope ) { scope = this; return properties.NameForProperty( property ); }

	enum commandState_e { CS_NOCOMMAND, CS_SUCCESS, CS_FAILED };

	void										Update( void );
	void										RegisterProperties( void );
	void										Shutdown( void );

private:
	sdWStringProperty							userGroup;
	sdFloatProperty								commandState;
	sdFloatProperty								commandStateTime;
	sdFloatProperty								canAddBot;
	sdFloatProperty								canAdjustBots;
	sdFloatProperty								canKick;
	sdFloatProperty								canBan;
	sdFloatProperty								canSetTeam;
	sdFloatProperty								canChangeCampaign;
	sdFloatProperty								canChangeMap;
	sdFloatProperty								canGlobalMute;
	sdFloatProperty								canGlobalMuteVoip;
	sdFloatProperty								canPlayerMute;
	sdFloatProperty								canPlayerMuteVoip;
	sdFloatProperty								canWarn;
	sdFloatProperty								canRestartMap;
	sdFloatProperty								canRestartCampaign;
	sdFloatProperty								canStartMatch;
	sdFloatProperty								canExecConfig;
	sdFloatProperty								canShuffleTeams;
	sdFloatProperty								isSuperUser;
	sdFloatProperty								canLogin;
	sdFloatProperty								canDisableProficiency;
	sdFloatProperty								canSetTimelimit;
	sdFloatProperty								canSetTeamDamage;
	sdFloatProperty								canSetTeamBalance;

	sdProperties::sdPropertyHandler				properties;

	const sdDeclLocStr*							superUserString;
};

sdUserInterfaceScope&	UI_AdminScope( void );
void					UI_AdminPropertiesInit( void );
void					UI_AdminPropertiesShutdown( void );
void					UI_AdminPropertiesUpdate( void );

#endif
