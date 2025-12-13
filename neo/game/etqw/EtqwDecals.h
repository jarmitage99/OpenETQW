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

#ifndef __GAME_ETQW_DECALS_H__
#define __GAME_ETQW_DECALS_H__

class idDeclEtqwDecal : public idDecl {
public:
	virtual size_t			Size( void ) const { return sizeof( idDeclEtqwDecal ); }
	virtual const char *	DefaultDefinition( void ) const { return "{ }"; }
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );

	idStr					material;
	float					lifeTime;
	idVec2					size;
	int						gridWidth, gridHeight;
	idList<idVec4>			images;
};

void						Etqw_RegisterDecalDecls( void );

bool						Etqw_ProjectDecal( const char *declName, const idVec3 &point, const idVec3 &normal );

#endif
