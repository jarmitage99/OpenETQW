/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

#ifndef __GAME_ETQW_PRECIPITATION_H__
#define __GAME_ETQW_PRECIPITATION_H__

struct etqwPrecipitationParms_t {
	enum {
		PT_NONE,
		PT_RAIN,
		PT_SNOW,
		PT_SPLASH,
		PT_MODELRAIN,
		PT_MODELSNOW
	};
	int						type;
	int						maxParticles;
	float					heightMin, heightMax;
	float					weightMin, weightMax;
	float					windScale;
	float					gustWindScale;
	float					fallMin, fallMax;
	float					timeMin, timeMax;
	float					tumbleStrength;
	float					distance;
	idStr					material;
	idStr					model;
	idStr					effect;

	void					Default( void );
	bool					Parse( idLexer &src );
	bool					operator==( const etqwPrecipitationParms_t &p ) const;
};

class rvDeclEffect;
class rvEffect;

class etqwPrecipitation {
public:
							etqwPrecipitation( const etqwPrecipitationParms_t &parms );
							~etqwPrecipitation( void );

	const etqwPrecipitationParms_t &Parms( void ) const { return parms; }

	void					Update( void );

private:
	typedef struct {
		idVec3				pos;
		idVec3				vel;
		idVec3				velNorm;
		float				height;
		float				weight;
		bool				active;
	} particle_t;

	bool					SpawnParticle( particle_t &p );
	bool					MoveParticle( particle_t &p, float dt );
	void					BuildModel( idRenderModel *model, const renderView_t *view );
	void					UpdateEffect( void );
	static bool				ModelCallback( renderEntity_t *renderEntity, const renderView_t *renderView );

	etqwPrecipitationParms_t	parms;
	const idMaterial *		material;
	const rvDeclEffect *	effectDecl;
	idList<particle_t>		particles;
	idVec3					viewOrg;
	idBounds				bounds;

	renderEntity_t			renderEntity;
	qhandle_t				renderEntityHandle;
	idRenderModel *			renderModel;
	bool					geometryDirty;

	idEntityPtr<rvEffect>	effect;
	bool					effectRunning;

	static idList<etqwPrecipitation *> systems;
};

#endif
