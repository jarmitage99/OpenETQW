#ifndef __GAME_ETQW_ATMOSPHERE_H__
#define __GAME_ETQW_ATMOSPHERE_H__

#include "framework/DeclManager.h"
#include "Entity.h"

#include "etqw/EtqwPrecipitation.h"

class idDeclEtqwAtmosphere : public idDecl {
public:
	virtual size_t			Size( void ) const { return sizeof( idDeclEtqwAtmosphere ); }
	virtual const char *	DefaultDefinition( void ) const { return "{ }"; }
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	idVec3					sunDir;
	idVec3					sunColor;
	idVec3					fogColor;
	float					fogStart;
	float					fogEnd;
	float					fogDistHalf;
	float					fogHeightHalf;
	float					fogHeightOffset;
	idStr					ambientCubeMap;
	idStr					cloudLayer;
	idStr					cloudStyle;
	static const int		MAX_CLOUD_LAYERS = 4;
	idStr					layerMaterial[MAX_CLOUD_LAYERS];
	idStr					layerStyle[MAX_CLOUD_LAYERS];
	float					layerParms[MAX_CLOUD_LAYERS][12];
	int						numCloudLayers;
	bool					isNight;
	idStr					sunMaterial;
	float					windAngle;
	float					windAngleDev;
	float					windStrength;
	float					windStrengthDev;
	idStr					skyGradientImage;
	idVec3					postTint;
	float					postSaturation;
	float					postContrast;
	idVec4					glareParms;
	idVec4					glareBases;
	idVec3					defaultPostTint;
	float					defaultPostSaturation;
	float					defaultPostContrast;
	idVec4					defaultGlareParms;
	idVec3					minSpecShadowColor;
	idStr					sunSpriteMaterial;
	float					sunSpriteSize;
	idStr					sunFlareMaterial;
	float					sunFlareSize;
	float					sunFlareTime;
	static const int		MAX_PRECIPITATION = 2;
	etqwPrecipitationParms_t precipitation[MAX_PRECIPITATION];
	int						numPrecipitation;
};

class idDeclEtqwAmbientCubeMap : public idDecl {
public:
	virtual size_t			Size( void ) const { return sizeof( idDeclEtqwAmbientCubeMap ); }
	virtual const char *	DefaultDefinition( void ) const { return "{ }"; }
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	idList<idVec3>			directions;
	idList<idVec3>			colors;
	idList<idVec3>			specularDirections;
	idList<idVec3>			specularColors;
	idVec3					minSpecAmbientColor;
	idVec3					ambientColor;
	idVec3					highLightColor;
	float					brightness;
	bool					indoors;
	idStr					envMap;
};

void						Etqw_RegisterAtmosphereDecls( void );

class etqwAtmosphere : public idEntity {
public:
	CLASS_PROTOTYPE( etqwAtmosphere );

							etqwAtmosphere( void );
	virtual					~etqwAtmosphere( void );

	void					Spawn( void );
	virtual void			Think( void );

	static const idDeclEtqwAtmosphere *CurrentDecl( void ) { return master ? master->atmosphere : NULL; }
	static void				PostProcessChanged( void );
	static etqwAtmosphere *	Current( void ) { return master; }

private:
	void					SetupLights( void );
	void					FreeLights( void );
	void					SetupSky( void );
	void					SetupCloudLayers( void );
	void					FreeCloudLayers( void );
	void					UpdateSky( void );
	void					SetupSunSprites( void );
	void					UpdateSunFlare( void );
	void					FreeSunSprites( void );
	void					UpdatePrecipitation( void );
	void					FreePrecipitation( void );

	void					Activate( int instance );

	static etqwAtmosphere *	master;
	idList<const idDeclEtqwAtmosphere *> instances;
	idList<int>				areaInstance;
	int						activeInstance;
	int						pendingSince;

	const idDeclEtqwAtmosphere *atmosphere;
	renderLight_t			sunLight;
	qhandle_t				sunHandle;
	renderLight_t			ambientLight;
	qhandle_t				ambientHandle;
	renderEntity_t			skyEntity;
	qhandle_t				skyHandle;
	renderEntity_t			layerEntities[idDeclEtqwAtmosphere::MAX_CLOUD_LAYERS];
	qhandle_t				layerHandles[idDeclEtqwAtmosphere::MAX_CLOUD_LAYERS];
	bool					skyPlaced;
	idVec3					skyOrigin;
	float					skyAzimuth;
	renderEntity_t			sunSprite;
	qhandle_t				sunSpriteHandle;
	renderEntity_t			sunFlare;
	qhandle_t				sunFlareHandle;
	float					sunFlareScale;
	etqwPrecipitation *		precipitation[idDeclEtqwAtmosphere::MAX_PRECIPITATION];
};

class etqwAmbientLight : public idEntity {
public:
	CLASS_PROTOTYPE( etqwAmbientLight );

	void					Spawn( void );
};

int Etqw_RegisterAmbientCube( const char *name );
idVec3 Etqw_WindVector( void );

#endif
