#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "renderer/Material.h"

#include "cm/CollisionModel_local.h"

void CM_GetNodeBounds( idBounds *bounds, cm_node_t *node );
int CM_GetNodeContents( cm_node_t *node );

static const int ETQW_SHARED_CONTENTS = 0x1F7F;
static const int ETQW_CONTENTS_VEHICLECLIP = 1 << 13;
static const int ETQW_CONTENTS_CROSSHAIRSOLID = 1 << 18;

class idBinaryCMReader {
public:
					idBinaryCMReader( const byte *data, int length ) : data( data ), length( length ), pos( 0 ), error( false ) {}

	bool			Ok( void ) const { return !error; }
	void			Skip( int num ) {
						if ( num < 0 || pos + num > length ) {
							error = true;
						} else {
							pos += num;
						}
					}
	int				ReadInt( void ) {
						if ( pos + 4 > length ) {
							error = true;
							return -1;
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
	short			ReadShort( void ) {
						if ( pos + 2 > length ) {
							error = true;
							return -1;
						}
						short v;
						memcpy( &v, data + pos, 2 );
						pos += 2;
						return LittleShort( v );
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
	void			ReadShortBounds( idBounds &b ) {
						for ( int i = 0; i < 2; i++ ) {
							for ( int j = 0; j < 3; j++ ) {
								b[i][j] = ReadShort();
							}
						}
					}

private:
	const byte *	data;
	int				length;
	int				pos;
	bool			error;
};

static int CM_ETQWContents( int contents ) {
	return ( contents & ETQW_SHARED_CONTENTS ) | ( ( contents & ETQW_CONTENTS_VEHICLECLIP ) ? CONTENTS_VEHICLECLIP : 0 ) | ( ( contents & ETQW_CONTENTS_CROSSHAIRSOLID ) ? CONTENTS_CROSSHAIRSOLID : 0 );
}

cm_node_t *idCollisionModelManagerLocal::ParseNodesBinary( idBinaryCMReader &r, cm_model_t *model, cm_node_t *parent ) {
	model->numNodes++;
	cm_node_t *node = AllocNode( model, model->numNodes < NODE_BLOCK_SIZE_SMALL ? NODE_BLOCK_SIZE_SMALL : NODE_BLOCK_SIZE_LARGE );
	node->brushes = NULL;
	node->polygons = NULL;
	node->parent = parent;
	node->planeType = r.ReadInt();
	node->planeDist = r.ReadFloat();
	node->children[0] = node->children[1] = NULL;
	if ( node->planeType != -1 && r.Ok() ) {
		node->children[0] = ParseNodesBinary( r, model, node );
		node->children[1] = ParseNodesBinary( r, model, node );
	}
	return node;
}

bool idCollisionModelManagerLocal::ParseCollisionModelBinary( idBinaryCMReader &r, cm_model_t *model ) {
	r.ReadInt();

	model->numVertices = model->maxVertices = r.ReadInt();
	if ( !r.Ok() || model->numVertices < 0 ) {
		return false;
	}
	model->vertices = (cm_vertex_t *) Mem_ClearedAlloc( Max( 1, model->maxVertices ) * sizeof( cm_vertex_t ) );
	for ( int i = 0; i < model->numVertices; i++ ) {
		model->vertices[i].p.x = r.ReadFloat();
		model->vertices[i].p.y = r.ReadFloat();
		model->vertices[i].p.z = r.ReadFloat();
	}

	model->numEdges = model->maxEdges = r.ReadInt();
	if ( !r.Ok() || model->numEdges < 0 ) {
		return false;
	}
	model->edges = (cm_edge_t *) Mem_ClearedAlloc( Max( 1, model->maxEdges ) * sizeof( cm_edge_t ) );
	for ( int i = 0; i < model->numEdges; i++ ) {
		cm_edge_t &e = model->edges[i];
		e.vertexNum[0] = (unsigned short)r.ReadShort();
		e.vertexNum[1] = (unsigned short)r.ReadShort();
		e.internal = (unsigned short)r.ReadShort();
		e.numUsers = (unsigned short)r.ReadShort();
		e.normal = vec3_origin;
		model->numInternalEdges += e.internal;
	}

	model->node = ParseNodesBinary( r, model, NULL );

	int numMaterials = r.ReadInt();
	if ( !r.Ok() || numMaterials < 0 ) {
		return false;
	}
	idList<const idMaterial *> materials;
	materials.SetNum( numMaterials );
	idStr materialName;
	for ( int i = 0; i < numMaterials; i++ ) {
		r.ReadString( materialName );
		materials[i] = declManager->FindMaterial( materialName );
	}

	r.ReadInt();
	r.ReadInt();
	int numPolyEdges = r.ReadShort();
	while ( numPolyEdges >= 0 && r.Ok() ) {
		cm_polygon_t *p = AllocPolygon( model, numPolyEdges );
		p->numEdges = numPolyEdges;
		for ( int i = 0; i < numPolyEdges; i++ ) {
			p->edges[i] = r.ReadShort();
		}
		idVec3 normal;
		normal.x = r.ReadFloat();
		normal.y = r.ReadFloat();
		normal.z = r.ReadFloat();
		p->plane.SetNormal( normal );
		p->plane[3] = r.ReadFloat();
		r.ReadShortBounds( p->bounds );
		int materialIndex = r.ReadInt();
		int contentsAdd = r.ReadInt();
		int contentsRemove = r.ReadInt();
		for ( int i = 0; i < 4; i++ ) {
			p->texAxis[i] = r.ReadFloat();
		}
		p->texOffset[0] = (unsigned short)r.ReadShort();
		p->texOffset[1] = (unsigned short)r.ReadShort();
		if ( materialIndex < 0 || materialIndex >= materials.Num() ) {
			return false;
		}
		p->material = materials[materialIndex];
		p->contents = ( p->material->GetContentFlags() | CM_ETQWContents( contentsAdd ) ) & ~CM_ETQWContents( contentsRemove );
		p->checkcount = 0;
		R_FilterPolygonIntoTree( model, model->node, NULL, p );
		numPolyEdges = r.ReadShort();
	}

	r.ReadInt();
	r.ReadInt();
	int numPlanes = r.ReadInt();
	idStr contents;
	while ( numPlanes >= 0 && r.Ok() ) {
		cm_brush_t *b = AllocBrush( model, numPlanes );
		b->numPlanes = numPlanes;
		for ( int i = 0; i < numPlanes; i++ ) {
			idVec3 normal;
			normal.x = r.ReadFloat();
			normal.y = r.ReadFloat();
			normal.z = r.ReadFloat();
			b->planes[i].SetNormal( normal );
			b->planes[i][3] = r.ReadFloat();
		}
		r.ReadShortBounds( b->bounds );
		r.ReadString( contents );
		b->contents = ContentsFromString( contents );
		b->material = NULL;
		b->checkcount = 0;
		b->primitiveNum = 0;
		R_FilterBrushIntoTree( model, model->node, NULL, b );
		numPlanes = r.ReadInt();
	}
	if ( !r.Ok() ) {
		return false;
	}

	checkCount++;
	CalculateEdgeNormals( model, model->node );
	CM_GetNodeBounds( &model->bounds, model->node );
	model->contents = CM_GetNodeContents( model->node );
	model->usedMemory = model->numVertices * sizeof(cm_vertex_t) +
						model->numEdges * sizeof(cm_edge_t) +
						model->polygonMemory +
						model->brushMemory +
						model->numNodes * sizeof(cm_node_t) +
						model->numPolygonRefs * sizeof(cm_polygonRef_t) +
						model->numBrushRefs * sizeof(cm_brushRef_t);
	return true;
}

bool idCollisionModelManagerLocal::LoadCollisionModelFileBinary( const char *name ) {
	idStr fileName = name;
	fileName.SetFileExtension( "cmb" );

	byte *buffer;
	int length = fileSystem->ReadFile( fileName, (void **)&buffer );
	if ( length <= 0 ) {
		return false;
	}

	idBinaryCMReader r( buffer, length );
	idStr fileId, version;
	r.ReadString( fileId );
	r.ReadString( version );
	int count = r.ReadInt();
	if ( !r.Ok() || fileId != "CM" || version != "2.70" || count < 0 || numModels + count + 1 > MAX_SUBMODELS ) {
		common->Warning( "%s is not a usable ETQW collision file", fileName.c_str() );
		fileSystem->FreeFile( buffer );
		return false;
	}

	cm_model_t *world = NULL;
	if ( numModels == 0 ) {
		world = AllocModel();
		world->name = "worldMap";
		world->bounds.Clear();
		models[numModels++] = world;
	}

	bool ok = true;
	idStr modelName;
	for ( int i = 0; i < count && ok; i++ ) {
		r.ReadString( modelName );
		cm_model_t *model = AllocModel();
		bool isWorldBlock = modelName.Icmpn( "worldMap", 8 ) == 0;
		model->name = isWorldBlock ? va( "worldMap_block_%s", modelName.c_str() + 8 ) : modelName.c_str();
		models[numModels] = model;
		ok = ParseCollisionModelBinary( r, model );
		if ( ok && isWorldBlock && world ) {
			world->subModels.Append( numModels );
			world->bounds += model->bounds;
			world->contents |= model->contents;
		}
		numModels++;
	}

	fileSystem->FreeFile( buffer );

	if ( !ok ) {
		common->Warning( "%s: failed to parse binary collision data", fileName.c_str() );
		return false;
	}
	return true;
}

cm_model_t *idCollisionModelManagerLocal::LoadModelFileBinary( const char *modelName ) {
	idStr fileName = "generated/cm/";
	fileName += modelName;
	fileName.BackSlashesToSlashes();
	fileName.SetFileExtension( "cmb" );

	byte *buffer;
	int length = fileSystem->ReadFile( fileName, (void **)&buffer );
	if ( length <= 0 ) {
		return NULL;
	}

	idBinaryCMReader r( buffer, length );
	idStr fileId, version, name;
	r.ReadString( fileId );
	r.ReadString( version );
	int count = r.ReadInt();
	cm_model_t *model = NULL;
	if ( r.Ok() && fileId == "CM" && version == "2.70" && count > 0 ) {
		r.ReadString( name );
		model = AllocModel();
		model->name = modelName;
		if ( !ParseCollisionModelBinary( r, model ) ) {
			common->Warning( "%s: failed to parse binary collision data", fileName.c_str() );
			FreeModel( model );
			model = NULL;
		}
	}
	fileSystem->FreeFile( buffer );
	return model;
}
