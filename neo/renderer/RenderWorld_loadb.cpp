#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "renderer/ModelManager.h"
#include "renderer/tr_local.h"

idCVar r_showPortalFlags( "r_showPortalFlags", "0", CVAR_RENDERER | CVAR_BOOL, "print the ETQW portal flags at map load" );
#include "renderer/RenderWorld_local.h"

class idBinaryProcReader {
public:
					idBinaryProcReader( const byte *data, int length ) : data( data ), length( length ), pos( 0 ), error( false ) {}

	bool			Ok( void ) const { return !error; }
	int				Tell( void ) const { return pos; }
	int				Length( void ) const { return length; }
	void			Seek( int p ) {
						if ( p < 0 || p > length ) {
							error = true;
						} else {
							pos = p;
						}
					}
	int				ReadInt( void ) {
						if ( pos + 4 > length ) {
							error = true;
							return 0;
						}
						int v;
						memcpy( &v, data + pos, 4 );
						pos += 4;
						return LittleInt( v );
					}
	float			ReadFloat( void ) {
						if ( pos + 4 > length ) {
							error = true;
							return 0.0f;
						}
						float v;
						memcpy( &v, data + pos, 4 );
						pos += 4;
						return LittleFloat( v );
					}
	byte			ReadByte( void ) {
						if ( pos + 1 > length ) {
							error = true;
							return 0;
						}
						return data[pos++];
					}
	void			ReadString( idStr &str ) {
						int len = ReadInt();
						str.Clear();
						if ( error || len < 0 || pos + len > length ) {
							error = true;
							return;
						}
						str.Append( (const char *)data + pos, len );
						pos += len;
					}
	bool			ReadFloatArray( float *out, int count ) {
						int n = ReadInt();
						if ( n != count ) {
							error = true;
							return false;
						}
						for ( int i = 0; i < count; i++ ) {
							out[i] = ReadFloat();
						}
						return !error;
					}
	void			Skip( int num ) { Seek( pos + num ); }

private:
	const byte *	data;
	int				length;
	int				pos;
	bool			error;
};

idRenderModel *idRenderWorldLocal::ParseModelBinary( idBinaryProcReader &r, const idStrList &materials ) {
	idStr name;
	r.ReadString( name );
	int numSurfaces = r.ReadInt();
	int numFixedAreas = r.ReadInt();
	if ( !r.Ok() || numSurfaces < 0 || numFixedAreas < 0 ) {
		return NULL;
	}
	r.Skip( numFixedAreas * 4 );

	idRenderModel *model = renderModelManager->AllocModel();
	model->InitEmpty( name );

	for ( int i = 0; i < numSurfaces; i++ ) {
		int materialIndex = r.ReadInt();
		bool hasVertexColors = r.ReadByte() != 0;
		r.Skip( 6 * 4 );
		int numVerts = r.ReadInt();
		int numIndexes = r.ReadInt();
		int numIndexTree = r.ReadInt();
		if ( !r.Ok() || materialIndex < 0 || materialIndex >= materials.Num() || numVerts < 0 || numIndexes < 0 || numIndexTree < 0 ) {
			renderModelManager->FreeModel( model );
			return NULL;
		}

		modelSurface_t surf;
		surf.id = i;
		surf.shader = declManager->FindMaterial( materials[materialIndex] );
		((idMaterial *)surf.shader)->AddReference();

		srfTriangles_t *tri = R_AllocStaticTriSurf();
		surf.geometry = tri;
		tri->numVerts = numVerts;
		tri->numIndexes = numIndexes;
		R_AllocStaticTriSurfVerts( tri, numVerts );
		for ( int j = 0; j < numVerts; j++ ) {
			float vec[32];
			int numFloats = r.ReadInt();
			if ( numFloats < 8 || numFloats > 32 ) {
				r.Seek( -1 );
				break;
			}
			for ( int k = 0; k < numFloats; k++ ) {
				vec[k] = r.ReadFloat();
			}
			int numColors = r.ReadInt();
			byte color[16] = { 255, 255, 255, 255 };
			if ( numColors < 0 || numColors > 16 ) {
				r.Seek( -1 );
				break;
			}
			for ( int k = 0; k < numColors; k++ ) {
				color[k] = r.ReadByte();
			}

			idDrawVert &v = tri->verts[j];
			v.Clear();
			v.xyz.Set( vec[0], vec[1], vec[2] );
			v.st.Set( vec[3], vec[4] );
			v.normal.Set( vec[5], vec[6], vec[7] );
			for ( int k = 0; k < 4; k++ ) {
				v.color[k] = ( hasVertexColors && numColors >= 4 ) ? color[k] : 255;
			}
		}
		R_AllocStaticTriSurfIndexes( tri, numIndexes );
		for ( int j = 0; j < numIndexes; j++ ) {
			int index = r.ReadInt();
			if ( index < 0 || index >= numVerts ) {
				index = 0;
			}
			tri->indexes[j] = index;
		}
		r.Skip( numIndexTree * ( 6 * 4 + 4 * 4 ) );

		if ( !r.Ok() ) {
			R_FreeStaticTriSurf( tri );
			renderModelManager->FreeModel( model );
			return NULL;
		}

		model->AddSurface( surf );
	}

	model->FinishSurfaces();
	return model;
}

bool idRenderWorldLocal::ParseInterAreaPortalsBinary( idBinaryProcReader &r ) {
	numPortalAreas = r.ReadInt();
	numInterAreaPortals = r.ReadInt();
	if ( !r.Ok() || numPortalAreas < 0 || numInterAreaPortals < 0 ) {
		return false;
	}

	portalAreas = (portalArea_t *)R_ClearedStaticAlloc( numPortalAreas * sizeof( portalAreas[0] ) );
	areaScreenRect = (idScreenRect *) R_ClearedStaticAlloc( numPortalAreas * sizeof( idScreenRect ) );
	SetupAreaRefs();

	doublePortals = (doublePortal_t *)R_ClearedStaticAlloc( numInterAreaPortals * sizeof( doublePortals[0] ) );

	for ( int i = 0; i < numInterAreaPortals; i++ ) {
		int numPoints = r.ReadInt();
		int a1 = r.ReadInt();
		int a2 = r.ReadInt();
		const int portalFlags = r.ReadInt();
		r.ReadInt();
		idVec3 unused;
		r.ReadFloatArray( unused.ToFloatPtr(), 3 );
		if ( !r.Ok() || numPoints < 3 || a1 < 0 || a1 >= numPortalAreas || a2 < 0 || a2 >= numPortalAreas ) {
			return false;
		}

		idWinding *w = new idWinding( numPoints );
		w->SetNumPoints( numPoints );
		for ( int j = 0; j < numPoints; j++ ) {
			r.ReadFloatArray( (*w)[j].ToFloatPtr(), 3 );
			(*w)[j][3] = 0;
			(*w)[j][4] = 0;
		}

		portal_t *p = (portal_t *)R_ClearedStaticAlloc( sizeof( *p ) );
		p->intoArea = a2;
		p->doublePortal = &doublePortals[i];
		p->w = w;
		p->w->GetPlane( p->plane );
		p->next = portalAreas[a1].portals;
		portalAreas[a1].portals = p;
		doublePortals[i].portals[0] = p;

		p = (portal_t *)R_ClearedStaticAlloc( sizeof( *p ) );
		p->intoArea = a1;
		p->doublePortal = &doublePortals[i];
		p->w = w->Reverse();
		p->w->GetPlane( p->plane );
		p->next = portalAreas[a2].portals;
		portalAreas[a2].portals = p;
		doublePortals[i].portals[1] = p;
		doublePortals[i].etqwFlags = portalFlags;
		if ( r_showPortalFlags.GetBool() ) {
			common->Printf( "portal %d areas %d %d flags 0x%x\n", i, a1, a2, portalFlags );
		}
	}
	return r.Ok();
}

bool idRenderWorldLocal::ParseNodesBinary( idBinaryProcReader &r ) {
	numAreaNodes = r.ReadInt();
	if ( !r.Ok() || numAreaNodes < 0 ) {
		return false;
	}
	areaNodes = (areaNode_t *)R_ClearedStaticAlloc( numAreaNodes * sizeof( areaNodes[0] ) );
	for ( int i = 0; i < numAreaNodes; i++ ) {
		areaNode_t *node = &areaNodes[i];
		r.ReadFloatArray( node->plane.ToFloatPtr(), 4 );
		node->children[0] = r.ReadInt();
		node->children[1] = r.ReadInt();
	}
	return r.Ok();
}

bool idRenderWorldLocal::ParseMegaTextureInfoBinary( idBinaryProcReader &r ) {
	r.ReadFloatArray( megaTextureBounds[0].ToFloatPtr(), 3 );
	r.ReadFloatArray( megaTextureBounds[1].ToFloatPtr(), 3 );
	megaTextureGridWidth = r.ReadInt();
	megaTextureGridHeight = r.ReadInt();
	if ( !r.Ok() || megaTextureGridWidth < 0 || megaTextureGridHeight < 0 || megaTextureGridWidth * megaTextureGridHeight > ( 1 << 24 ) ) {
		megaTextureGridWidth = megaTextureGridHeight = 0;
		return false;
	}
	megaTextureGrid.SetNum( megaTextureGridWidth * megaTextureGridHeight );
	for ( int i = 0; i < megaTextureGrid.Num(); i++ ) {
		r.ReadFloatArray( megaTextureGrid[i].ToFloatPtr(), 2 );
	}
	return r.Ok();
}

bool idRenderWorldLocal::LoadBinaryProc( const char *fileName ) {
	byte *buffer;
	int length = fileSystem->ReadFile( fileName, (void **)&buffer );
	if ( length <= 0 ) {
		return false;
	}

	idBinaryProcReader r( buffer, length );
	idStr header;
	r.ReadString( header );
	if ( header.Icmp( "mapProcFile010" ) ) {
		common->Warning( "%s: bad id '%s'", fileName, header.c_str() );
		fileSystem->FreeFile( buffer );
		return false;
	}

	idStrList materials;
	idStr section;
	bool ok = true;
	int numModels = 0;
	megaTextureGridWidth = megaTextureGridHeight = 0;
	megaTextureGrid.Clear();

	while ( ok && r.Tell() < r.Length() ) {
		r.ReadString( section );
		if ( !r.Ok() ) {
			ok = false;
			break;
		}
		if ( !section.Icmp( "materials" ) ) {
			int num = r.ReadInt();
			if ( num < 0 ) {
				ok = false;
				break;
			}
			materials.SetNum( num );
			for ( int i = 0; i < num; i++ ) {
				r.ReadString( materials[i] );
			}
			ok = r.Ok();
			continue;
		}

		int chunkLength = r.ReadInt();
		int chunkEnd = r.Tell() + chunkLength;
		if ( !r.Ok() || chunkLength < 0 || chunkEnd > r.Length() ) {
			ok = false;
			break;
		}

		if ( !section.Icmp( "model" ) ) {
			idRenderModel *model = ParseModelBinary( r, materials );
			if ( !model ) {
				common->Warning( "%s: bad model at offset %d", fileName, r.Tell() );
				ok = false;
				break;
			}
			renderModelManager->AddModel( model );
			localModels.Append( model );
			numModels++;
		} else if ( !section.Icmp( "interAreaPortals" ) ) {
			ok = ParseInterAreaPortalsBinary( r );
		} else if ( !section.Icmp( "nodes" ) ) {
			ok = ParseNodesBinary( r );
		} else if ( !section.Icmp( "megaTextureInfo" ) ) {
			ParseMegaTextureInfoBinary( r );
		}
		r.Seek( chunkEnd );
		ok = ok && r.Ok();
	}

	fileSystem->FreeFile( buffer );

	if ( !ok ) {
		common->Warning( "%s: failed to parse binary proc file", fileName );
		return false;
	}
	common->Printf( "%s: %d models, %d areas, %d portals, %d nodes\n", fileName, numModels, numPortalAreas, numInterAreaPortals, numAreaNodes );
	return true;
}
