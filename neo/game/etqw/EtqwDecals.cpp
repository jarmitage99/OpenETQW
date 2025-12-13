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

#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "renderer/Material.h"
#include "renderer/Image.h"

#include "Game_local.h"
#include "etqw/EtqwDecals.h"

void idDeclEtqwDecal::FreeData( void ) {
	material.Clear();
	lifeTime = 15.0f;
	size.Set( 8.0f, 8.0f );
	gridWidth = gridHeight = 1;
	images.Clear();
}

bool idDeclEtqwDecal::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token;

	FreeData();
	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS );
	src.SkipUntilString( "{" );

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "material" ) ) {
			src.ReadToken( &token );
			material = token;
		} else if ( !token.Icmp( "lifeTime" ) ) {
			lifeTime = src.ParseFloat();
		} else if ( !token.Icmp( "size" ) ) {
			size.x = src.ParseFloat();
			src.ExpectTokenString( "," );
			size.y = src.ParseFloat();
		} else if ( !token.Icmp( "gridSize" ) ) {
			gridWidth = Max( 1, src.ParseInt() );
			src.ExpectTokenString( "," );
			gridHeight = Max( 1, src.ParseInt() );
		} else if ( !token.Icmp( "image" ) ) {
			idVec4 cell;
			for ( int i = 0; i < 4; i++ ) {
				if ( i ) {
					src.ExpectTokenString( "," );
				}
				cell[i] = src.ParseFloat();
			}
			images.Append( cell );
		} else {
			src.Warning( "decal '%s': unknown key '%s'", GetName(), token.c_str() );
			src.SkipRestOfLine();
		}
	}
	return true;
}

void Etqw_RegisterDecalDecls( void ) {
	declManager->RegisterDeclType( "decal", DECL_ETQW_DECAL, idDeclAllocator<idDeclEtqwDecal> );
	declManager->RegisterDeclFolder( "decals", ".decal", DECL_ETQW_DECAL );
}

static const idMaterial *Etqw_DecalMaterial( const idDeclEtqwDecal *decl ) {
	const idStr name = va( "_etqwdecal/%s", decl->GetName() );
	const idMaterial *material = declManager->FindMaterial( name, false );
	if ( material ) {
		return material;
	}
	const idMaterial *base = declManager->FindMaterial( decl->material, false );
	if ( !base || !base->GetNumStages() || !base->GetStage( 0 )->texture.image ) {
		return NULL;
	}
	const float fade = Min( 5.0f, decl->lifeTime );
	const idStr text = va(
		"material %s {\n"
		"	sort decal\n"
		"	noShadows\n"
		"	noimpact\n"
		"	translucent\n"
		"	polygonOffset %g\n"
		"	decalInfo %g %g ( 1 1 1 1 ) ( 1 1 1 0 )\n"
		"	{\n"
		"		blend blend\n"
		"		map clamp %s\n"
		"		vertexColor\n"
		"		maskAlpha\n"
		"	}\n"
		"}\n", name.c_str(), base->TestMaterialFlag( MF_POLYGONOFFSET ) ? base->GetPolygonOffset() : 1.0f,
		decl->lifeTime - fade, fade, base->GetStage( 0 )->texture.image->imgName.c_str() );
	idDecl *newDecl = declManager->CreateNewDecl( DECL_MATERIAL, name, "materials/etqwport_generated.mtr" );
	newDecl->SetText( text );
	newDecl->Invalidate();
	return declManager->FindMaterial( name );
}

bool Etqw_ProjectDecal( const char *declName, const idVec3 &point, const idVec3 &normal ) {
	if ( !declName || !declName[0] ) {
		return false;
	}
	const idDeclEtqwDecal *decl = static_cast<const idDeclEtqwDecal *>( declManager->FindType( DECL_ETQW_DECAL, declName, false ) );
	if ( !decl ) {
		return false;
	}
	const idMaterial *material = Etqw_DecalMaterial( decl );
	if ( !material ) {
		return false;
	}
	idVec4 rect( 0.0f, 0.0f, 1.0f, 1.0f );
	if ( decl->images.Num() ) {
		const idVec4 &cell = decl->images[ gameLocal.random.RandomInt( decl->images.Num() ) ];
		rect.Set( cell.x / decl->gridWidth, cell.y / decl->gridHeight, cell.z / decl->gridWidth, cell.w / decl->gridHeight );
	}
	const float size = decl->size.x + gameLocal.random.RandomFloat() * ( decl->size.y - decl->size.x );
	gameLocal.ProjectDecal( point, -normal, 8.0f, true, size, material->GetName(), 0.0f, &rect );
	return true;
}
