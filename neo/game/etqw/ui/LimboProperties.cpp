#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/LimboProperties.h"
#include "etqw/ui/PropertiesImpl.h"
#include "Player.h"

sdLimboProperties::sdLimboProperties( void ) :
	proficiencySource( "" ) {
}

sdLimboProperties::~sdLimboProperties( void ) {
}

sdProperties::sdProperty* sdLimboProperties::GetProperty( const char* name ) {
	return properties.GetProperty( name, sdProperties::PT_INVALID, false );
}

sdProperties::sdProperty* sdLimboProperties::GetProperty( const char* name, sdProperties::ePropertyType type ) {
	sdProperties::sdProperty* prop = properties.GetProperty( name, sdProperties::PT_INVALID, false );
	if ( prop && prop->GetValueType() != type && type != sdProperties::PT_INVALID ) {
		gameLocal.Error( "sdLimboProperties::GetProperty: type mismatch for property '%s'", name );
	}
	return prop;
}

void sdLimboProperties::Init( void ) {
	properties.RegisterProperty( "role",			role );
	properties.RegisterProperty( "name",			name );
	properties.RegisterProperty( "weaponIndex",		weaponIndex );
	properties.RegisterProperty( "teamName",		teamName );
	properties.RegisterProperty( "rank",			rank );
	properties.RegisterProperty( "rankMaterial",	rankMaterial );
	properties.RegisterProperty( "xp",				xp );
	properties.RegisterProperty( "matchTime",		matchTime );
	properties.RegisterProperty( "availablePlayZones",		availablePlayZones );
	properties.RegisterProperty( "defaultPlayZone",			defaultPlayZone );
	properties.RegisterProperty( "spawnLocation",			spawnLocation );

	int numProficiency = UI_NumProficiencyTypes();
	proficiency.SetNum( numProficiency );
	proficiencyID.SetNum( numProficiency );
	proficiencyXP.SetNum( numProficiency );
	proficiencyTitle.SetNum( numProficiency );
	proficiencyLevels.SetNum( numProficiency );
	proficiencyPercent.SetNum( numProficiency );
	proficiencyName.SetNum( numProficiency );

	for( int i = 0; i < numProficiency; i++ ) {
		properties.RegisterProperty( va( "proficiency%i", i ),			proficiency[ i ] );
		properties.RegisterProperty( va( "proficiencyXP%i", i ),		proficiencyXP[ i ] );
		properties.RegisterProperty( va( "proficiencyID%i", i ),		proficiencyID[ i ] );
		properties.RegisterProperty( va( "proficiencyPercent%i", i ),	proficiencyPercent[ i ] );
		properties.RegisterProperty( va( "proficiencyTitle%i", i ),		proficiencyTitle[ i ] );
		properties.RegisterProperty( va( "proficiencyLevels%i", i ),	proficiencyLevels[ i ] );
		properties.RegisterProperty( va( "proficiencyName%i", i ),		proficiencyName[ i ] );
	}
}

void sdLimboProperties::Shutdown( void ) {
	properties.Clear();
}

void sdLimboProperties::Update( void ) {
	idPlayer* player = gameLocal.GetLocalPlayer();
	if( !player ) {
		return;
	}

	availablePlayZones = UI_NumChoosablePlayZones();
	defaultPlayZone = UI_ChoosablePlayZoneForPoint( player->GetPhysics()->GetOrigin() );

	if( const sdTeamInfo* team = player->etqwGameTeam ) {
		teamName = team->GetLookupName();
	} else {
		teamName = "spec";
	}

	name = UI_PlayerName( player );

	idStr className;
	int classOption = 0;
	if( UI_PlayerSelectedClass( player, className, classOption ) ) {
		role = className;
		weaponIndex = classOption;
	} else {
		role = "spectating";
		weaponIndex = 0;
	}

	xp = idMath::Floor( Etqw_ProficiencyXP( player->entityNumber ) );

	idStr rankTitle;
	idStr rankMaterialName;
	if ( UI_PlayerRank( player->entityNumber, rankTitle, rankMaterialName ) ) {
		rank			= rankTitle.IsEmpty() ? -1 : declHolder.declLocStrType.LocalFind( rankTitle )->Index();
		rankMaterial	= rankMaterialName;
	} else {
		rank = declHolder.declLocStrType.LocalFind( "blank" )->Index();
		rankMaterial = "nodraw";
	}

	if( Etqw_GetRules() != NULL ) {
		matchTime		= Etqw_GetRules()->GetGameTime();
	}

	UpdateProficiency( player, proficiencySource );
}

void sdLimboProperties::UpdateProficiency( idPlayer* player, const char* className ) {
	idList< int > categories;
	if ( className != NULL && className[ 0 ] != '\0' && UI_ClassProficiencies( className, categories ) ) {
		etqwTeamInfo* teamInfo = UI_ClassTeam( className );

		for( int i = 0; i < categories.Num(); i++ ) {
			int profIndex = categories[ i ];
			proficiencyID[ i ] = profIndex;
			proficiency[ i ] = static_cast< float >( Etqw_ProficiencyLevel( player->entityNumber, profIndex ) );

			idStr lookupTitle;
			idStr profName;
			int numLevels = 0;
			UI_ProficiencyTypeInfo( profIndex, lookupTitle, profName, numLevels );
			const char* titleName = teamInfo != NULL ? teamInfo->GetDict().GetString( va( "prof_%s", lookupTitle.c_str() ) ) : "";
			proficiencyTitle[ i ]	= declHolder.declLocStrType.LocalFind( titleName )->Index();
			proficiencyLevels[ i ]	= numLevels;
			proficiencyName[ i ]	= profName;
			proficiencyPercent[ i ]	= UI_ProficiencyPercent( player->entityNumber, profIndex );
			proficiencyXP[ i ]		= Etqw_ProficiencyPoints( player->entityNumber, profIndex );
		}
	} else {
		for( int i = 0; i < proficiency.Num(); i++ ) {
			proficiency[ i ]		= 0.0f;
			proficiencyPercent[ i ] = 0.0f;
			proficiencyTitle[ i ]	= -1;
			proficiencyLevels[ i  ]	= 0.0f;
		}
	}
}

void sdLimboProperties::SetProficiencySource( const char* className ) {
	proficiencySource = "";
	if( idStr::Length( className ) > 0 && Etqw_FindGenericDecl( "playerClass", className ) != NULL ) {
		proficiencySource = className;
	}

	idPlayer* player = gameLocal.GetLocalPlayer();
	if( player != NULL ) {
		UpdateProficiency( player, proficiencySource );
	}
}

void sdLimboProperties::OnSetActiveSpawn( idEntity* newSpawn ) {
	if( newSpawn == NULL ) {
		spawnLocation = UI_LocalizeText( "guis/mainmenu/defaultspawn" );
	} else {
		spawnLocation = UI_LocationText( newSpawn->GetPhysics()->GetOrigin() );
	}
}
