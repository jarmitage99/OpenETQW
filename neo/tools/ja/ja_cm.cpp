#include "tools/ja/ja_common.h"
#include "tools/ja/ja_cm.h"
#include "tools/ja/ja_tri.h"
#include "tools/ja/ja_entities.h"
#include "framework/FileSystem.h"
#include "framework/DeclManager.h"
#include "framework/DeclTemplate.h"
#include "renderer/Material.h"
#include "renderer/Model.h"
#include "renderer/ModelManager.h"
#include "idlib/containers/HashIndex.h"
#include "idlib/containers/HashTable.h"

#include <math.h>
#include <string>
#include <vector>

static const float	CM_CHOP_EPSILON			= 0.1f;
static const float	CM_VERTEX_EPSILON		= 0.1f;
static const float	CM_INTEGRAL_EPSILON		= 0.01f;
static const float	CM_NORMAL_EPSILON		= 0.01f;
static const float	CM_CONTINUOUS_EPSILON	= 0.005f;
static const int	CM_MAX_POLYGON_EDGES	= 64;
static const int	CM_MAX_WINDING_LIST		= 256;
static const int	CM_MIN_NODE_SIZE		= 256;

static const int	ETQW_CONTENTS_SOLID			= BIT(0);
static const int	ETQW_CONTENTS_OPAQUE		= BIT(1);
static const int	ETQW_COLLISION_MASK			= 0x8cfffffd;
static const int	ETQW_SURF_COLLISION			= BIT(2);
static const int	ETQW_SURF_NONSOLID			= BIT(9);

static const char *etqwContentsNames[] = {
	"solid", "opaque", "water", "playerclip", "moveableclip", "ikclip", "slidemover", "body", "corpse",
	"trigger", "vehicleclip", "rendermodel", "projectile", "explosion", "monster", "forcefield", "crosshair", "flyerhive", NULL
};
static const int etqwContentsFlags[] = {
	0x1, 0x2, 0x4, 0x8, 0x20, 0x40, 0x80, 0x100, 0x400,
	0x1000, 0x2000, 0x800, 0x200, 0x4000, 0x8000, 0x10000, 0x40000, 0x80000, 0
};

struct jaInfoParm {
	const char *	name;
	int				clearSolid;
	int				surfaceFlags;
	int				contents;
};

static const jaInfoParm etqwInfoParms[] = {
	{ "solid", 0, 0, 0x1 }, { "water", 1, 0, 0x4 }, { "playerclip", 0, 0, 0x8 }, { "vehicleclip", 0, 0, 0x2000 },
	{ "moveableclip", 0, 0, 0x20 }, { "rendermodelclip", 0, 0, 0x800 }, { "ikclip", 0, 0, 0x40 }, { "trigger", 0, 0, 0x1000 },
	{ "nonsolid", 1, 0x200, 0 }, { "nullNormal", 0, 0x100, 0 }, { "projectileclip", 0, 0, 0x200 }, { "explosionclip", 0, 0, 0x4000 },
	{ "aassolidplayer", 0, 0, 0x1000000 }, { "aassolidvehicle", 0, 0, 0x2000000 }, { "aasclusterportal", 0, 0, 0x4000000 },
	{ "aasobstacle", 0, 0, 0x8000000 }, { "areaportal", 1, 0, 0x10000000 }, { "qer_nocarve", 1, 0, 0x20000000 },
	{ "occluder", 1, 0, 0x40000000 }, { "discrete", 1, 0x40, 0 }, { "noFragment", 0, 0x80, 0 }, { "slick", 0, 0x2, 0 },
	{ "collision", 0, 0x4, 0 }, { "shadowcollision", 0, 0x1000, 0 }, { "allcontent", 0, 0, (int)0xffffffff },
	{ "noimpact", 0, 0x10, 0 }, { "nodamage", 0, 0x1, 0 }, { "ladder", 0, 0x8, 0 }, { "nosteps", 0, 0x20, 0 },
	{ "noplant", 0, 0x400, 0 }, { "noareas", 0, 0x800, 0 }, { "walkerclip", 0, 0, 0x10 }, { "forcefieldclip", 0, 0, 0x10000 },
	{ "crosshairclip", 0, 0, 0x40000 }, { "flyerhiveclip", 0, 0, 0x80000 }, { NULL, 0, 0, 0 }
};

struct jaCMMaterial {
	const idMaterial *	material;
	int					contents;
	int					surfaceFlags;
	float				slopTexCoordMod;
	bool				requiresTexCoords;
	bool				twoSided;
};

static idList<jaCMMaterial *>	jaCMMaterials;

static idHashTable<idStr> *jaSDKMaterials;

static const char *JA_SDKMaterialText( const char *name ) {
	if ( !jaSDKMaterials ) {
		jaSDKMaterials = new idHashTable<idStr>;
		idFileList *files = fileSystem->ListFiles( "ja_sdkmaterials", ".mtr", true );
		for ( int f = 0; f < files->GetNumFiles(); f++ ) {
			idStr path = va( "ja_sdkmaterials/%s", files->GetFile( f ) );
			char *buf;
			int len = fileSystem->ReadFile( path, (void **)&buf );
			if ( len <= 0 ) {
				continue;
			}
			idLexer src( buf, len, path, LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS );
			idToken token;
			while ( src.ReadToken( &token ) ) {
				if ( token.Icmp( "material" ) ) {
					if ( token == "{" ) {
						src.SkipBracedSection( false );
					}
					continue;
				}
				idToken matName;
				if ( !src.ReadToken( &matName ) ) {
					break;
				}
				int start = src.GetFileOffset();
				idToken brace;
				if ( !src.ReadToken( &brace ) || brace != "{" ) {
					continue;
				}
				src.UnreadToken( &brace );
				src.SkipBracedSection( true );
				int end = src.GetFileOffset();
				idStr text = "material ";
				text += matName;
				text += " ";
				text.Append( buf + start, end - start );
				idStr key = matName;
				key.ToLower();
				if ( !jaSDKMaterials->Get( key ) ) {
					jaSDKMaterials->Set( key, text );
				}
			}
			fileSystem->FreeFile( buf );
		}
		fileSystem->FreeFileList( files );
	}
	idStr key = name;
	key.ToLower();
	idStr *text;
	if ( jaSDKMaterials->Get( key, &text ) ) {
		return text->c_str();
	}
	return NULL;
}

void JA_DefineSDKMaterials( const idStrList &names ) {
	int count = 0, implicit = 0, defaulted = 0;
	for ( int i = 0; i < names.Num(); i++ ) {
		const char *textPtr = JA_SDKMaterialText( names[i] );
		if ( !textPtr ) {
			continue;
		}
		const idStr text = textPtr;
		const idStr &name = names[i];
		const idDecl *d = declManager->FindType( DECL_MATERIAL, name, false );
		if ( d && !d->IsImplicit() && d->GetState() != DS_DEFAULTED ) {
			continue;
		}
		if ( d ) {
			implicit += d->IsImplicit();
			defaulted += !d->IsImplicit();
		}
		idDecl *nd = d ? const_cast<idDecl *>( d ) : declManager->CreateNewDecl( DECL_MATERIAL, name, "materials/ja_sdkmaterials.mtr" );
		nd->SetText( text.c_str() );
		nd->Invalidate();
		nd->EnsureNotPurged();
		JA_Printf( "SDK only material %s\n", name.c_str() );
		count++;
	}
	JA_Printf( "%d SDK only materials defined (%d were implicit, %d defaulted)\n", count, implicit, defaulted );
}

static const jaCMMaterial *JA_CMMaterial( const idMaterial *m ) {
	for ( int i = 0; i < jaCMMaterials.Num(); i++ ) {
		if ( jaCMMaterials[i]->material == m ) {
			return jaCMMaterials[i];
		}
	}
	jaCMMaterial *info = new jaCMMaterial;
	info->material = m;
	info->contents = ETQW_CONTENTS_SOLID;
	info->surfaceFlags = 0;
	info->slopTexCoordMod = 1.0f;
	info->requiresTexCoords = false;
	info->twoSided = m->GetCullType() == CT_TWO_SIDED || m->ShouldCreateBackSides();
	if ( m->GetContentFlags() & CONTENTS_OPAQUE ) {
		info->contents |= ETQW_CONTENTS_OPAQUE;
	}
	idList<char> text;
	text.SetNum( m->GetTextLength() + 1 );
	m->GetText( text.Ptr() );
	if ( !text[0] ) {
		const char *sdk = JA_SDKMaterialText( m->GetName() );
		if ( sdk ) {
			text.SetNum( (int)strlen( sdk ) + 1 );
			memcpy( text.Ptr(), sdk, text.Num() );
		}
	}
	idStr expanded;
	DeclTemplate_Expand( m->GetName(), text.Ptr(), expanded );
	idLexer src( expanded.c_str(), expanded.Length(), "material", LEXFL_NOERRORS | LEXFL_NOWARNINGS | LEXFL_ALLOWPATHNAMES );
	idToken token;
	int depth = 0;
	if ( src.ReadToken( &token ) && token == "{" ) {
		depth = 1;
	} else {
		src.UnreadToken( &token );
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "{" ) {
			depth++;
			continue;
		}
		if ( token == "}" ) {
			depth--;
			continue;
		}
		if ( depth > 1 ) {
			continue;
		}
		if ( !token.Icmp( "slopTexCoordMod" ) ) {
			info->slopTexCoordMod = src.ParseFloat();
			continue;
		}
		if ( !token.Icmp( "surfaceTypeMap" ) ) {
			info->requiresTexCoords = true;
			continue;
		}
		for ( int i = 0; etqwInfoParms[i].name; i++ ) {
			if ( !token.Icmp( etqwInfoParms[i].name ) ) {
				if ( etqwInfoParms[i].clearSolid ) {
					info->contents &= ~ETQW_CONTENTS_SOLID;
				}
				info->surfaceFlags |= etqwInfoParms[i].surfaceFlags;
				info->contents |= etqwInfoParms[i].contents;
				break;
			}
		}
	}
	jaCMMaterials.Append( info );
	if ( getenv( "JA_CMDEBUG" ) ) {
		JA_Printf( "cm material %s contents 0x%x surf 0x%x slop %g tc %d text [%s] -> [%s]\n", m->GetName(), info->contents, info->surfaceFlags, info->slopTexCoordMod, info->requiresTexCoords, text.Ptr(), expanded.c_str() );
	}
	return info;
}

void JA_MaterialFlags( const idMaterial *m, int &contents, int &surfaceFlags ) {
	const jaCMMaterial *mi = JA_CMMaterial( m );
	contents = mi->contents;
	surfaceFlags = mi->surfaceFlags;
}

static const char *JA_StringFromContents( int contents ) {
	static char buf[1024];
	buf[0] = '\0';
	int len = 0;
	for ( int i = 0; etqwContentsFlags[i]; i++ ) {
		if ( contents & etqwContentsFlags[i] ) {
			if ( len ) {
				len += idStr::snPrintf( buf + len, sizeof( buf ) - len, "," );
			}
			len += idStr::snPrintf( buf + len, sizeof( buf ) - len, "%s", etqwContentsNames[i] );
		}
	}
	return buf;
}

template< class T >
static void JA_Grow( idList<T> &list, int num ) {
	if ( num > list.NumAllocated() ) {
		list.Resize( Max( num, list.NumAllocated() * 2 ) );
	}
	list.SetNum( num, false );
}

struct jaCMEdge {
	short			internal;
	short			numUsers;
	int				vertexNum[2];
	idVec3			normal;
};

struct jaCMPolygon {
	short			bounds[2][3];
	const idMaterial *material;
	int				primitiveNum;
	int				numEdges;
	int				contents;
	idPlane			plane;
	float			texAxis[2][2];
	unsigned short	texOffset[2];
	int				firstEdge;
};

struct jaCMBrush {
	short			bounds[2][3];
	int				contents;
	const idMaterial *material;
	int				primitiveNum;
	int				numPlanes;
	int				firstPlane;
};

struct jaCMPolygonRef {
	int				polygonNum;
	jaCMPolygonRef *next;
};

struct jaCMBrushRef {
	int				brushNum;
	jaCMBrushRef *	next;
};

struct jaCMNode {
	int				planeType;
	float			planeDist;
	jaCMPolygonRef *polygons;
	jaCMBrushRef *	brushes;
	jaCMNode *		parent;
	jaCMNode *		children[2];
};

struct jaCMModel {
	idStr					name;
	int						numPrimitives;
	idList<idVec3>			vertices;
	idList<idVec2>			texCoords;
	bool					hasTexCoords;
	idList<jaCMEdge>		edges;
	idList<jaCMPolygon>		polygons;
	idList<int>				polygonEdges;
	idList<int>				contentsAdd, contentsRemove;
	idList<jaCMBrush>		brushes;
	idList<idPlane>			brushPlanes;
	jaCMNode *				node;
	idBounds				bounds;
	idList<jaCMNode *>		allNodes;
	idList<jaCMPolygonRef *> allPolygonRefs;
	idList<jaCMBrushRef *>	allBrushRefs;
	int						numRemovedPolys, numMergedPolys, numInternalEdges, numSharpEdges;

							jaCMModel() : numPrimitives( 0 ), hasTexCoords( false ), node( NULL ),
								numRemovedPolys( 0 ), numMergedPolys( 0 ), numInternalEdges( 0 ), numSharpEdges( 0 ) {
								bounds[0].Set( 1e30f, 1e30f, 1e30f );
								bounds[1].Set( -1e30f, -1e30f, -1e30f );
								const int g = 1 << 14;
								vertices.SetGranularity( g ); texCoords.SetGranularity( g ); edges.SetGranularity( g );
								polygons.SetGranularity( g ); polygonEdges.SetGranularity( g ); contentsAdd.SetGranularity( g );
								contentsRemove.SetGranularity( g ); brushes.SetGranularity( g ); brushPlanes.SetGranularity( g );
								allNodes.SetGranularity( g ); allPolygonRefs.SetGranularity( g ); allBrushRefs.SetGranularity( g );
							}
							~jaCMModel() {
								allNodes.DeleteContents( true );
								allPolygonRefs.DeleteContents( true );
								allBrushRefs.DeleteContents( true );
							}

	jaCMNode *				AllocNode() {
								jaCMNode *n = new jaCMNode;
								memset( n, 0, sizeof( *n ) );
								allNodes.Append( n );
								return n;
							}
	jaCMPolygonRef *		AllocPolygonRef() { jaCMPolygonRef *r = new jaCMPolygonRef; allPolygonRefs.Append( r ); return r; }
	jaCMBrushRef *			AllocBrushRef() { jaCMBrushRef *r = new jaCMBrushRef; allBrushRefs.Append( r ); return r; }
	int *					PolyEdges( const jaCMPolygon &p ) { return &polygonEdges[ p.firstEdge ]; }
	const int *				PolyEdges( const jaCMPolygon &p ) const { return &polygonEdges[ p.firstEdge ]; }
};

struct jaCMWindingList {
	int						numWindings;
	idFixedWinding			w[CM_MAX_WINDING_LIST];
	idVec3					normal;
	idBounds				bounds;
	idVec3					origin;
	float					radius;
	int						contents;
	int						primitiveNum;
};

template< class CMP >
static void JA_MsvcQsortInts( int *base, int num, const CMP &comp ) {
	if ( num < 2 ) {
		return;
	}
	int lostk[64], histk[64];
	int stkptr = 0;
	int lo = 0, hi = num - 1;
	for ( ;; ) {
		int size = hi - lo + 1;
		if ( size <= 8 ) {
			int h = hi;
			while ( h > lo ) {
				int mx = lo;
				for ( int p = lo + 1; p <= h; p++ ) {
					if ( comp( base[p], base[mx] ) > 0 ) {
						mx = p;
					}
				}
				idSwap( base[mx], base[h] );
				h--;
			}
		} else {
			int mid = lo + size / 2;
			if ( comp( base[lo], base[mid] ) > 0 ) {
				idSwap( base[lo], base[mid] );
			}
			if ( comp( base[lo], base[hi] ) > 0 ) {
				idSwap( base[lo], base[hi] );
			}
			if ( comp( base[mid], base[hi] ) > 0 ) {
				idSwap( base[mid], base[hi] );
			}
			int loguy = lo, higuy = hi;
			for ( ;; ) {
				if ( mid > loguy ) {
					do {
						loguy++;
					} while ( loguy < mid && comp( base[loguy], base[mid] ) <= 0 );
				}
				if ( mid <= loguy ) {
					do {
						loguy++;
					} while ( loguy <= hi && comp( base[loguy], base[mid] ) <= 0 );
				}
				do {
					higuy--;
				} while ( higuy > mid && comp( base[higuy], base[mid] ) > 0 );
				if ( higuy < loguy ) {
					break;
				}
				idSwap( base[loguy], base[higuy] );
				if ( mid == higuy ) {
					mid = loguy;
				}
			}
			higuy++;
			if ( mid < higuy ) {
				do {
					higuy--;
				} while ( higuy > mid && comp( base[higuy], base[mid] ) == 0 );
			}
			if ( mid >= higuy ) {
				do {
					higuy--;
				} while ( higuy > lo && comp( base[higuy], base[mid] ) == 0 );
			}
			if ( higuy - lo >= hi - loguy ) {
				if ( lo < higuy ) {
					lostk[stkptr] = lo;
					histk[stkptr] = higuy;
					stkptr++;
				}
				if ( loguy < hi ) {
					lo = loguy;
					continue;
				}
			} else {
				if ( loguy < hi ) {
					lostk[stkptr] = loguy;
					histk[stkptr] = hi;
					stkptr++;
				}
				if ( lo < higuy ) {
					hi = higuy;
					continue;
				}
			}
		}
		if ( --stkptr < 0 ) {
			return;
		}
		lo = lostk[stkptr];
		hi = histk[stkptr];
	}
}

class jaCMBuilder {
public:
							jaCMBuilder();
							~jaCMBuilder();

	idList<jaCMModel *>		models;
	idList<jaCMProcNode>	procNodes;

	void					CollisionModelForMapEntity( const jaCMEntity &ent );
	bool					Write( const char *fileBase );

private:
	idHashIndex				vertexHash;
	idHashIndex				edgeHash;
	idBounds				modelBounds;
	bool					requiresTexCoords;
	float					texCoordEpsilon;
	int						buildPrimitiveNum;
	int						checkCount;
	idList<int>				polygonCheck;
	idList<int>				brushCheck;

	jaCMWindingList *		windingList;
	jaCMWindingList *		tmpList;
	jaCMWindingList *		outList;

	void					ClearHash( const idBounds &bounds );
	int						VertexHashKey( const idVec3 &v ) const;
	bool					GetVertex( jaCMModel *model, const idVec3 &v, int *vertexNum, const idVec2 &st );
	bool					GetEdge( jaCMModel *model, const idVec3 &v1, const idVec3 &v2, int *edgeNum, int v1num, const idVec2 &st1, const idVec2 &st2 );
	int						AllocPolygon( jaCMModel *model, int numEdges );
	int						AllocBrush( jaCMModel *model, int numPlanes );
	void					CreatePolygon( jaCMModel *model, idFixedWinding *w, const idPlane &plane, const idMaterial *material, int primitiveNum, int contentsAdd, int contentsRemove, bool noOverride );
	void					PolygonFromWinding( jaCMModel *model, idFixedWinding *w, const idPlane &plane, const idMaterial *material, int contentsAdd, int contentsRemove, int primitiveNum, bool noOverride );
	int						R_ChoppedAwayByProcBSP( int nodeNum, idFixedWinding *w, const idVec3 &normal, const idVec3 &origin, const float radius );
	int						ChoppedAwayByProcBSP( const idFixedWinding &w, const idPlane &plane, int contents );
	void					ChopWindingListWithBrush( jaCMModel *model, jaCMWindingList *list, const jaCMBrush &b );
	void					R_ChopWindingListWithTreeBrushes( jaCMModel *model, jaCMWindingList *list, jaCMNode *node );
	idFixedWinding *		WindingOutsideBrushes( jaCMModel *model, idFixedWinding *w, const idPlane &plane, int contents, int primitiveNum );
	void					R_FilterPolygonIntoTree( jaCMModel *model, jaCMNode *node, jaCMPolygonRef *pref, int p );
	void					R_FilterBrushIntoTree( jaCMModel *model, jaCMNode *node, jaCMBrushRef *bref, int b );
	void					AddBrushToNode( jaCMModel *model, jaCMNode *node, int b );
	jaCMNode *				R_CreateAxialBSPTree( jaCMModel *model, jaCMNode *node, const idBounds &bounds );
	jaCMNode *				CreateAxialBSPTree( jaCMModel *model, jaCMNode *node );
	void					ConvertBrush( jaCMModel *model, const jaCMEntity &ent, int brushNum );
	void					ConvertBrushSides( jaCMModel *model, const jaCMEntity &ent, int brushNum );
	void					LoadRenderModel( jaCMModel *model, const jaCMMesh &mesh );
	void					ConvertRenderModel( jaCMModel *model, idRenderModel *renderModel, const idMat3 &axis, const idVec3 &origin, int contentsAdd, int contentsRemove );
	void					CalculateTextureAxes( jaCMModel *model );
	void					ReplacePolygons( jaCMModel *model, jaCMNode *node, int p1, int p2, int newp );
	int						TryMergePolygons( jaCMModel *model, int p1, int p2 );
	bool					MergePolygonWithTreePolygons( jaCMModel *model, jaCMNode *node, int polygon, bool mergeAll );
	void					MergeTreePolygons( jaCMModel *model, jaCMNode *node, bool mergeAll );
	bool					PointInsidePolygon( jaCMModel *model, const jaCMPolygon &p, const idVec3 &v );
	void					FindInternalEdgesOnPolygon( jaCMModel *model, int p1, int p2 );
	void					FindInternalPolygonEdges( jaCMModel *model, jaCMNode *node, int polygon );
	void					FindInternalEdges( jaCMModel *model, jaCMNode *node );
	void					RemapPolygonRefs_r( jaCMNode *node, const idList<int> &remap );
	void					RemapBrushRefs_r( jaCMNode *node, const idList<int> &remap );
	void					OptimizeArrays( jaCMModel *model );
	void					FinishModel( jaCMModel *model );
	void					IncCheckCount( jaCMModel *model );
	void					GrowCheckArrays( jaCMModel *model );
	void					DuplicatePolygon( jaCMModel *dst, const jaCMModel *src, int pn );
	void					CreatePatchPolygons( jaCMModel *model, const jaCMPatch &mesh, int primitiveNum );
	void					SubdivideModel_r( idList<jaCMModel *> &parts, const jaCMModel *src, int start, int end, idList<int> &polys );
	void					SubdivideModel( idList<jaCMModel *> &parts, jaCMModel *src );
};

jaCMBuilder::jaCMBuilder() {
	vertexHash.Clear( 4096, 1024 );
	edgeHash.Clear( 16384, 1024 );
	requiresTexCoords = false;
	texCoordEpsilon = 0.001f;
	buildPrimitiveNum = 0;
	checkCount = 0;
	windingList = new jaCMWindingList;
	tmpList = new jaCMWindingList;
	outList = new jaCMWindingList;
}

jaCMBuilder::~jaCMBuilder() {
	models.DeleteContents( true );
	delete windingList;
	delete tmpList;
	delete outList;
}

void jaCMBuilder::IncCheckCount( jaCMModel *model ) {
	checkCount++;
	GrowCheckArrays( model );
}

void jaCMBuilder::GrowCheckArrays( jaCMModel *model ) {
	if ( polygonCheck.Num() < model->polygons.Num() ) {
		int old = polygonCheck.Num();
		JA_Grow( polygonCheck, model->polygons.Num() );
		for ( int i = old; i < polygonCheck.Num(); i++ ) {
			polygonCheck[i] = 0;
		}
	}
	if ( brushCheck.Num() < model->brushes.Num() ) {
		int old = brushCheck.Num();
		JA_Grow( brushCheck, model->brushes.Num() );
		for ( int i = old; i < brushCheck.Num(); i++ ) {
			brushCheck[i] = 0;
		}
	}
}

static void JA_CalculateSides( const idFixedWinding &w, const idPlane &plane, float epsilon, double *dists, byte *sides, int counts[3] ) {
	counts[0] = counts[1] = counts[2] = 0;
	float negEps = -epsilon;
	int n = w.GetNumPoints();
	for ( int i = 0; i < n; i++ ) {
		const idVec5 &p = w[i];
		float d = (float)( (double)p.x * plane[0] + (double)p.y * plane[1] + (double)p.z * plane[2] + (double)plane[3] );
		dists[i] = d;
		float t1 = negEps - d;
		float t2 = epsilon - d;
		int back = !( *(unsigned int *)&t1 >> 31 );
		int notFront = !( *(unsigned int *)&t2 >> 31 );
		byte side = (byte)( ( ( notFront ^ back ) << 1 ) | back );
		sides[i] = side;
		counts[side]++;
	}
	sides[n] = sides[0];
	dists[n] = dists[0];
}

static idVec5 JA_SplitPoint( const idVec5 &p1, const idVec5 &p2, const idPlane &plane, double dot ) {
	idVec5 mid;
	for ( int j = 0; j < 3; j++ ) {
		if ( plane[j] == 1.0f ) {
			mid[j] = -plane[3];
		} else if ( plane[j] == -1.0f ) {
			mid[j] = plane[3];
		} else {
			mid[j] = (float)( ( (double)p2[j] - (double)p1[j] ) * dot + (double)p1[j] );
		}
	}
	mid.s = (float)( ( (double)p2.s - (double)p1.s ) * dot + (double)p1.s );
	mid.t = (float)( ( (double)p2.t - (double)p1.t ) * dot + (double)p1.t );
	return mid;
}

int JA_SplitInPlace( idFixedWinding &w, const idPlane &plane, float epsilon, idFixedWinding &back ) {
	double dists[MAX_POINTS_ON_WINDING + 4];
	byte sides[MAX_POINTS_ON_WINDING + 4];
	int counts[3];
	JA_CalculateSides( w, plane, epsilon, dists, sides, counts );
	if ( !counts[SIDE_BACK] ) {
		return counts[SIDE_FRONT] ? SIDE_FRONT : SIDE_ON;
	}
	if ( !counts[SIDE_FRONT] ) {
		return SIDE_BACK;
	}
	idFixedWinding out;
	back.Clear();
	int n = w.GetNumPoints();
	for ( int i = 0; i < n; i++ ) {
		const idVec5 &p1 = w[i];
		if ( sides[i] == SIDE_ON ) {
			out.AddPoint( p1 );
			back.AddPoint( p1 );
			continue;
		}
		if ( sides[i] == SIDE_FRONT ) {
			out.AddPoint( p1 );
		}
		if ( sides[i] == SIDE_BACK ) {
			back.AddPoint( p1 );
		}
		if ( sides[i + 1] == SIDE_ON || sides[i + 1] == sides[i] ) {
			continue;
		}
		const idVec5 &p2 = w[ ( i + 1 ) % n ];
		double dot = dists[i] / ( dists[i] - dists[i + 1] );
		idVec5 mid = JA_SplitPoint( p1, p2, plane, dot );
		out.AddPoint( mid );
		back.AddPoint( mid );
	}
	w = out;
	return SIDE_CROSS;
}

void JA_GetPlane( const idFixedWinding &w, idPlane &plane ) {
	int n = w.GetNumPoints();
	if ( n < 3 ) {
		plane.Zero();
		return;
	}
	float c[3] = { 0.0f, 0.0f, 0.0f };
	for ( int i = 0; i < n; i++ ) {
		c[0] = w[i].x + c[0];
		c[1] = w[i].y + c[1];
		c[2] = w[i].z + c[2];
	}
	float inv = (float)( 1.0 / (double)(float)n );
	c[0] = inv * c[0];
	c[1] = c[1] * inv;
	c[2] = inv * c[2];
	float v1[3] = { w[0].x - c[0], w[0].y - c[1], w[0].z - c[2] };
	float v2[3] = { w[1].x - c[0], w[1].y - c[1], w[1].z - c[2] };
	float a = (float)( (double)v2[1] * v1[2] - (double)v2[2] * v1[1] );
	float b = (float)( (double)v2[2] * v1[0] - (double)v1[2] * v2[0] );
	float cc = (float)( (double)v1[1] * v2[0] - (double)v2[1] * v1[0] );
	float sqr = (float)( ( (double)a * a + (double)b * b ) + (double)cc * cc );
	float len = (float)sqrt( (double)sqr );
	idVec3 normal( a, b, cc );
	if ( len >= 1.1920929e-07f ) {
		float il = (float)( 1.0 / (double)len );
		normal.x = il * a;
		normal.y = b * il;
		normal.z = il * cc;
	}
	normal.FixDegenerateNormal();
	plane.SetNormal( normal );
	float d = (float)( ( (double)w[0].y * normal.y + (double)normal.x * w[0].x ) + (double)w[0].z * normal.z );
	plane[3] = -d;
}

bool JA_ClipInPlace( idFixedWinding &w, const idPlane &plane, float epsilon, bool keepOn ) {
	double dists[MAX_POINTS_ON_WINDING + 4];
	byte sides[MAX_POINTS_ON_WINDING + 4];
	int counts[3];
	JA_CalculateSides( w, plane, epsilon, dists, sides, counts );
	if ( !counts[SIDE_FRONT] ) {
		if ( keepOn && !counts[SIDE_BACK] ) {
			return true;
		}
		w.Clear();
		return false;
	}
	if ( !counts[SIDE_BACK] ) {
		return true;
	}
	idFixedWinding out;
	int n = w.GetNumPoints();
	for ( int i = 0; i < n; i++ ) {
		const idVec5 &p1 = w[i];
		if ( sides[i] == SIDE_ON ) {
			out.AddPoint( p1 );
			continue;
		}
		if ( sides[i] == SIDE_FRONT ) {
			out.AddPoint( p1 );
		}
		if ( sides[i + 1] == SIDE_ON || sides[i + 1] == sides[i] ) {
			continue;
		}
		const idVec5 &p2 = w[ ( i + 1 ) % n ];
		double dot = dists[i] / ( dists[i] - dists[i + 1] );
		out.AddPoint( JA_SplitPoint( p1, p2, plane, dot ) );
	}
	w = out;
	return true;
}

void jaCMBuilder::ClearHash( const idBounds &bounds ) {
	vertexHash.Clear();
	edgeHash.Clear();
	modelBounds = bounds;
}

static int JA_Ftol( double d ) {
	if ( !( d > -2147483648.0 && d < 2147483648.0 ) ) {
		return (int)0x80000000;
	}
	return (int)d;
}

int jaCMBuilder::VertexHashKey( const idVec3 &v ) const {
	int x = (int)( ( (long long)JA_Ftol( (double)( v.x - modelBounds[0].x ) + 0.5 ) + 2 ) >> 2 );
	int y = (int)( ( (long long)JA_Ftol( (double)( v.y - modelBounds[0].y ) + 0.5 ) + 2 ) >> 2 );
	int z = (int)( ( (long long)JA_Ftol( (double)( v.z - modelBounds[0].z ) + 0.5 ) + 2 ) >> 2 );
	return (int)( ( (unsigned int)y * 64u + (unsigned int)z + (unsigned int)x ) & 0xfffu );
}

bool jaCMBuilder::GetVertex( jaCMModel *model, const idVec3 &v, int *vertexNum, const idVec2 &st ) {
	idVec3 vert;
	for ( int i = 0; i < 3; i++ ) {
		float r = (float)floor( v[i] + 0.5f );
		if ( idMath::Fabs( v[i] - r ) < CM_INTEGRAL_EPSILON ) {
			vert[i] = r;
		} else {
			vert[i] = v[i];
		}
	}
	int key = VertexHashKey( vert );
	for ( int vn = vertexHash.First( key ); vn >= 0; vn = vertexHash.Next( vn ) ) {
		const idVec3 &p = model->vertices[vn];
		if ( idMath::Fabs( vert.z - p.z ) < CM_VERTEX_EPSILON && idMath::Fabs( vert.x - p.x ) < CM_VERTEX_EPSILON &&
				idMath::Fabs( vert.y - p.y ) < CM_VERTEX_EPSILON ) {
			if ( !model->hasTexCoords ) {
				*vertexNum = vn;
				return true;
			}
			const idVec2 &t = model->texCoords[vn];
			if ( idMath::Fabs( st.x - t.x ) < texCoordEpsilon && idMath::Fabs( st.y - t.y ) < texCoordEpsilon ) {
				*vertexNum = vn;
				return true;
			}
		}
	}
	*vertexNum = model->vertices.Append( vert );
	if ( model->hasTexCoords ) {
		model->texCoords.Append( st );
	}
	vertexHash.Add( key, *vertexNum );
	return false;
}

bool jaCMBuilder::GetEdge( jaCMModel *model, const idVec3 &v1, const idVec3 &v2, int *edgeNum, int v1num, const idVec2 &st1, const idVec2 &st2 ) {
	if ( model->edges.Num() == 0 ) {
		jaCMEdge &e = model->edges.Alloc();
		memset( &e, 0, sizeof( e ) );
	}
	bool found;
	if ( v1num != -1 ) {
		found = true;
	} else {
		found = GetVertex( model, v1, &v1num, st1 );
	}
	int v2num;
	found &= GetVertex( model, v2, &v2num, st2 );
	if ( v1num == v2num ) {
		*edgeNum = 0;
		return true;
	}
	int hashKey = ( v1num + v2num ) & 0x3fff;
	if ( found ) {
		int e;
		for ( e = edgeHash.First( hashKey ); e >= 0; e = edgeHash.Next( e ) ) {
			const jaCMEdge &edge = model->edges[e];
			if ( edge.numUsers == 1 && edge.vertexNum[0] == v2num && edge.vertexNum[1] == v1num ) {
				*edgeNum = -e;
				break;
			}
		}
		if ( e >= 0 ) {
			model->edges[e].numUsers++;
			return true;
		}
	}
	int n = model->edges.Num();
	jaCMEdge &edge = model->edges.Alloc();
	edge.vertexNum[0] = v1num;
	edge.vertexNum[1] = v2num;
	edge.internal = 0;
	edge.numUsers = 1;
	edge.normal.Zero();
	*edgeNum = n;
	edgeHash.Add( hashKey, n );
	return false;
}

int jaCMBuilder::AllocPolygon( jaCMModel *model, int numEdges ) {
	int n = model->polygons.Num();
	jaCMPolygon &p = model->polygons.Alloc();
	memset( &p, 0, sizeof( p ) );
	p.numEdges = numEdges;
	p.firstEdge = model->polygonEdges.Num();
	JA_Grow( model->polygonEdges, p.firstEdge + numEdges );
	return n;
}

int jaCMBuilder::AllocBrush( jaCMModel *model, int numPlanes ) {
	int n = model->brushes.Num();
	jaCMBrush &b = model->brushes.Alloc();
	memset( &b, 0, sizeof( b ) );
	b.numPlanes = numPlanes;
	b.firstPlane = model->brushPlanes.Num();
	JA_Grow( model->brushPlanes, b.firstPlane + numPlanes );
	return n;
}

static void JA_ShortBounds( const idBounds &b, short out[2][3] ) {
	for ( int i = 0; i < 3; i++ ) {
		out[0][i] = (short)(int)floor( b[0][i] );
		out[1][i] = (short)(int)ceil( b[1][i] );
	}
}

void jaCMBuilder::CreatePolygon( jaCMModel *model, idFixedWinding *w, const idPlane &plane, const idMaterial *material, int primitiveNum, int contentsAdd, int contentsRemove, bool noOverride ) {
	const jaCMMaterial *mi = JA_CMMaterial( material );
	texCoordEpsilon = mi->slopTexCoordMod * 0.001f;

	int polyEdges[256];
	int numPolyEdges = 0;
	int v1num = -1;
	for ( int i = 0, j = 1; i < w->GetNumPoints(); i++, j++ ) {
		if ( j >= w->GetNumPoints() ) {
			j = 0;
		}
		const idVec5 &a = (*w)[i];
		const idVec5 &b = (*w)[j];
		GetEdge( model, a.ToVec3(), b.ToVec3(), &polyEdges[numPolyEdges], v1num, idVec2( a.s, a.t ), idVec2( b.s, b.t ) );
		if ( polyEdges[numPolyEdges] ) {
			int e = polyEdges[numPolyEdges];
			v1num = model->edges[ abs( e ) ].vertexNum[ e >= 0 ? 1 : 0 ];
			numPolyEdges++;
		}
	}
	if ( numPolyEdges < 3 ) {
		return;
	}
	for ( int i = 0; i < numPolyEdges; i++ ) {
		for ( int j = i + 1; j < numPolyEdges; j++ ) {
			if ( abs( polyEdges[i] ) == abs( polyEdges[j] ) ) {
				return;
			}
		}
	}
	if ( numPolyEdges > CM_MAX_POLYGON_EDGES ) {
		JA_Warning( "idCollisionModelManagerLocal::CreatePolygon: polygon has more than %d edges", numPolyEdges );
		numPolyEdges = CM_MAX_POLYGON_EDGES;
	}
	idBounds bounds;
	w->GetBounds( bounds );

	int pn = AllocPolygon( model, numPolyEdges );
	jaCMPolygon &p = model->polygons[pn];
	p.material = material;
	p.primitiveNum = abs( primitiveNum ) & 0xffff;
	p.contents = ( mi->contents | contentsAdd ) & ~contentsRemove;
	p.plane = plane;
	JA_ShortBounds( bounds, p.bounds );
	int *edges = model->PolyEdges( p );
	for ( int i = 0; i < numPolyEdges; i++ ) {
		edges[i] = polyEdges[i];
	}
	R_FilterPolygonIntoTree( model, model->node, NULL, pn );
	if ( !noOverride ) {
		model->contentsAdd.Append( contentsAdd );
		model->contentsRemove.Append( contentsRemove );
	}
}

void jaCMBuilder::PolygonFromWinding( jaCMModel *model, idFixedWinding *w, const idPlane &plane, const idMaterial *material, int contentsAdd, int contentsRemove, int primitiveNum, bool noOverride ) {
	const jaCMMaterial *mi = JA_CMMaterial( material );
	int contents = ( ( mi->contents & ETQW_COLLISION_MASK ) | contentsAdd ) & ~contentsRemove;

	if ( !model->name.Icmp( "worldMap" ) ) {
		if ( ChoppedAwayByProcBSP( *w, plane, contents ) ) {
			model->numRemovedPolys++;
			return;
		}
	}
	idFixedWinding *ow = WindingOutsideBrushes( model, w, plane, contents, primitiveNum );
	if ( !ow ) {
		model->numRemovedPolys++;
		return;
	}
	if ( ow->IsHuge() ) {
		JA_Warning( "idCollisionModelManagerLocal::PolygonFromWinding: model %s primitive %d is degenerate", model->name.c_str(), abs( primitiveNum ) );
		return;
	}
	CreatePolygon( model, ow, plane, material, buildPrimitiveNum, contentsAdd, contentsRemove, noOverride );
	if ( mi->twoSided ) {
		ow->ReverseSelf();
		CreatePolygon( model, ow, -plane, material, buildPrimitiveNum, contentsAdd, contentsRemove, noOverride );
	}
}

int jaCMBuilder::R_ChoppedAwayByProcBSP( int nodeNum, idFixedWinding *w, const idVec3 &normal, const idVec3 &origin, const float radius ) {
	idFixedWinding back;
	do {
		const jaCMProcNode &node = procNodes[nodeNum];
		float dist = (float)( (double)node.plane[3] + (double)node.plane[2] * origin.z + (double)node.plane[1] * origin.y + (double)origin.x * node.plane[0] );
		int res;
		if ( dist > radius ) {
			res = SIDE_FRONT;
		} else if ( dist < -radius ) {
			res = SIDE_BACK;
		} else {
			res = JA_SplitInPlace( *w, node.plane, CM_CHOP_EPSILON, back );
		}
		if ( res == SIDE_FRONT ) {
			nodeNum = node.children[0];
		} else if ( res == SIDE_BACK ) {
			nodeNum = node.children[1];
		} else if ( res == SIDE_ON ) {
			if ( (double)normal.z * node.plane[2] + (double)normal.x * node.plane[0] + (double)normal.y * node.plane[1] > 0.0 ) {
				nodeNum = node.children[0];
			} else {
				nodeNum = node.children[1];
			}
		} else {
			if ( node.children[0] < 0 || node.children[1] < 0 ) {
				return false;
			}
			if ( node.children[1] > 0 ) {
				if ( !R_ChoppedAwayByProcBSP( node.children[1], &back, normal, origin, radius ) ) {
					return false;
				}
			}
			nodeNum = node.children[0];
		}
	} while ( nodeNum > 0 );
	if ( nodeNum < 0 ) {
		return false;
	}
	return true;
}

int jaCMBuilder::ChoppedAwayByProcBSP( const idFixedWinding &w, const idPlane &plane, int contents ) {
	if ( !procNodes.Num() || !( contents & ETQW_CONTENTS_SOLID ) ) {
		return false;
	}
	idFixedWinding neww;
	neww = w;
	idBounds bounds;
	neww.GetBounds( bounds );
	float dx = bounds[1].x - bounds[0].x;
	float dy = bounds[1].y - bounds[0].y;
	float dz = bounds[1].z - bounds[0].z;
	float radius = (float)( sqrt( (double)dx * 0.5f * ( dx * 0.5f ) + (double)( dy * 0.5f ) * ( dy * 0.5f ) + (double)( dz * 0.5f ) * ( dz * 0.5f ) ) + 0.1 );
	idVec3 origin( bounds[0].x + dx * 0.5f, bounds[0].y + dy * 0.5f, bounds[0].z + dz * 0.5f );
	return R_ChoppedAwayByProcBSP( 0, &neww, plane.Normal(), origin, radius );
}

void jaCMBuilder::ChopWindingListWithBrush( jaCMModel *model, jaCMWindingList *list, const jaCMBrush &b ) {
	if ( b.numPlanes > 64 ) {
		return;
	}
	int sidedness[64];
	const idPlane *planes = &model->brushPlanes[ b.firstPlane ];
	for ( int i = 0; i < b.numPlanes; i++ ) {
		idPlane plane = -planes[i];
		float dist = (float)( (double)plane[2] * list->origin.z + (double)list->origin.x * plane[0] + (double)list->origin.y * plane[1] + plane[3] );
		if ( dist > list->radius ) {
			sidedness[i] = SIDE_FRONT;
		} else if ( dist < -list->radius ) {
			sidedness[i] = SIDE_BACK;
		} else {
			int s = list->bounds.PlaneSide( plane, 0.1f );
			if ( s == PLANESIDE_FRONT ) {
				sidedness[i] = SIDE_FRONT;
			} else if ( s == PLANESIDE_BACK ) {
				sidedness[i] = SIDE_BACK;
			} else {
				sidedness[i] = SIDE_CROSS;
			}
		}
	}

	idFixedWinding front, back;
	outList->numWindings = 0;
	for ( int k = 0; k < list->numWindings; k++ ) {
		int startPlane = 0;
		int bestNumWindings = 1 + b.numPlanes;
		bool chopped = false;
		do {
			front = list->w[k];
			tmpList->numWindings = 0;
			for ( int planeNum = startPlane, i = 0; i < b.numPlanes; i++, planeNum++ ) {
				if ( planeNum >= b.numPlanes ) {
					planeNum = 0;
				}
				int res = sidedness[planeNum];
				if ( res == SIDE_CROSS ) {
					res = JA_SplitInPlace( front, -planes[planeNum], CM_CHOP_EPSILON, back );
				}
				if ( res == SIDE_ON ) {
					if ( list->primitiveNum >= 0 && (double)planes[planeNum][2] * list->normal.z + (double)planes[planeNum][0] * list->normal.x + (double)planes[planeNum][1] * list->normal.y > 0.0 ) {
						return;
					}
				} else if ( res == SIDE_BACK ) {
					if ( outList->numWindings >= CM_MAX_WINDING_LIST ) {
						JA_Warning( "idCollisionModelManagerLocal::ChopWindingWithBrush: primitive %d more than %d windings", list->primitiveNum, CM_MAX_WINDING_LIST );
						return;
					}
					outList->w[ outList->numWindings ] = list->w[k];
					outList->numWindings++;
					chopped = false;
					break;
				} else if ( res == SIDE_CROSS ) {
					if ( tmpList->numWindings >= CM_MAX_WINDING_LIST ) {
						JA_Warning( "idCollisionModelManagerLocal::ChopWindingWithBrush: primitive %d more than %d windings", list->primitiveNum, CM_MAX_WINDING_LIST );
						return;
					}
					tmpList->w[ tmpList->numWindings ] = back;
					tmpList->numWindings++;
					chopped = true;
				}
				if ( tmpList->numWindings >= bestNumWindings ) {
					break;
				}
			}
			if ( tmpList->numWindings < bestNumWindings ) {
				bestNumWindings = tmpList->numWindings;
				for ( int i = 0; i < tmpList->numWindings; i++ ) {
					if ( outList->numWindings + i >= CM_MAX_WINDING_LIST ) {
						JA_Warning( "idCollisionModelManagerLocal::ChopWindingWithBrush: primitive %d more than %d windings", list->primitiveNum, CM_MAX_WINDING_LIST );
						return;
					}
					outList->w[ outList->numWindings + i ] = tmpList->w[i];
				}
				if ( bestNumWindings == 1 ) {
					break;
				}
			}
			startPlane++;
		} while ( chopped && startPlane < b.numPlanes );
		if ( chopped ) {
			outList->numWindings += bestNumWindings;
		}
	}
	for ( int k = 0; k < outList->numWindings; k++ ) {
		list->w[k] = outList->w[k];
	}
	list->numWindings = outList->numWindings;
}

void jaCMBuilder::R_ChopWindingListWithTreeBrushes( jaCMModel *model, jaCMWindingList *list, jaCMNode *node ) {
	while ( 1 ) {
		for ( jaCMBrushRef *bref = node->brushes; bref; bref = bref->next ) {
			if ( brushCheck[ bref->brushNum ] == checkCount ) {
				continue;
			}
			brushCheck[ bref->brushNum ] = checkCount;
			const jaCMBrush &b = model->brushes[ bref->brushNum ];
			if ( b.primitiveNum == list->primitiveNum ) {
				continue;
			}
			if ( b.contents != list->contents ) {
				continue;
			}
			int i;
			for ( i = 0; i < 3; i++ ) {
				if ( (float)b.bounds[1][i] < list->bounds[0][i] || list->bounds[1][i] < (float)b.bounds[0][i] ) {
					break;
				}
			}
			if ( i < 3 ) {
				continue;
			}
			ChopWindingListWithBrush( model, list, b );
			if ( !list->numWindings ) {
				return;
			}
		}
		if ( node->planeType == -1 ) {
			return;
		}
		if ( list->bounds[0][node->planeType] > node->planeDist ) {
			node = node->children[0];
		} else if ( list->bounds[1][node->planeType] < node->planeDist ) {
			node = node->children[1];
		} else {
			R_ChopWindingListWithTreeBrushes( model, list, node->children[1] );
			if ( !list->numWindings ) {
				return;
			}
			node = node->children[0];
		}
	}
}

idFixedWinding *jaCMBuilder::WindingOutsideBrushes( jaCMModel *model, idFixedWinding *w, const idPlane &plane, int contents, int primitiveNum ) {
	windingList->bounds.Clear();
	for ( int i = 0; i < w->GetNumPoints(); i++ ) {
		windingList->bounds.AddPoint( (*w)[i].ToVec3() );
	}
	idBounds &b = windingList->bounds;
	idVec3 half( ( b[1].x - b[0].x ) * 0.5f, ( b[1].y - b[0].y ) * 0.5f, ( b[1].z - b[0].z ) * 0.5f );
	windingList->radius = (float)( sqrt( (double)half.z * half.z + (double)half.y * half.y + (double)half.x * half.x ) + 0.1 );
	windingList->origin = half + b[0];
	b[0] -= idVec3( CM_CHOP_EPSILON, CM_CHOP_EPSILON, CM_CHOP_EPSILON );
	b[1] += idVec3( CM_CHOP_EPSILON, CM_CHOP_EPSILON, CM_CHOP_EPSILON );
	windingList->w[0] = *w;
	windingList->numWindings = 1;
	windingList->normal = plane.Normal();
	windingList->contents = contents;
	windingList->primitiveNum = primitiveNum;

	IncCheckCount( model );
	R_ChopWindingListWithTreeBrushes( model, windingList, model->node );

	if ( !windingList->numWindings ) {
		return NULL;
	}
	if ( windingList->numWindings == 1 ) {
		return &windingList->w[0];
	}
	if ( model->name.Cmp( "worldMap" ) ) {
		return w;
	}
	int windingLeft = -1;
	for ( int i = 0; i < windingList->numWindings; i++ ) {
		if ( !ChoppedAwayByProcBSP( windingList->w[i], plane, contents ) ) {
			if ( windingLeft >= 0 ) {
				return w;
			}
			windingLeft = i;
		}
	}
	if ( windingLeft >= 0 ) {
		return &windingList->w[windingLeft];
	}
	return NULL;
}

static int JA_CM_InsideAllChildren( const jaCMNode *node, const short bounds[2][3] ) {
	if ( node->planeType == -1 ) {
		return true;
	}
	if ( node->planeDist <= (float)bounds[0][node->planeType] ) {
		return false;
	}
	if ( !( node->planeDist < (float)bounds[1][node->planeType] ) ) {
		return false;
	}
	if ( !JA_CM_InsideAllChildren( node->children[0], bounds ) ) {
		return false;
	}
	if ( !JA_CM_InsideAllChildren( node->children[1], bounds ) ) {
		return false;
	}
	return true;
}

void jaCMBuilder::R_FilterPolygonIntoTree( jaCMModel *model, jaCMNode *node, jaCMPolygonRef *pref, int p ) {
	while ( node->planeType != -1 ) {
		const short ( *b )[3] = model->polygons[p].bounds;
		if ( JA_CM_InsideAllChildren( node, b ) ) {
			break;
		}
		if ( (float)b[0][node->planeType] >= node->planeDist ) {
			node = node->children[0];
		} else if ( node->planeDist < (float)b[1][node->planeType] ) {
			R_FilterPolygonIntoTree( model, node->children[1], NULL, p );
			node = node->children[0];
		} else {
			node = node->children[1];
		}
	}
	if ( pref ) {
		pref->next = node->polygons;
		node->polygons = pref;
	} else {
		pref = model->AllocPolygonRef();
		pref->polygonNum = p;
		pref->next = node->polygons;
		node->polygons = pref;
	}
}

void jaCMBuilder::R_FilterBrushIntoTree( jaCMModel *model, jaCMNode *node, jaCMBrushRef *bref, int b ) {
	while ( node->planeType != -1 ) {
		const short ( *bb )[3] = model->brushes[b].bounds;
		if ( JA_CM_InsideAllChildren( node, bb ) ) {
			break;
		}
		if ( (float)bb[0][node->planeType] >= node->planeDist ) {
			node = node->children[0];
		} else if ( node->planeDist < (float)bb[1][node->planeType] ) {
			R_FilterBrushIntoTree( model, node->children[1], NULL, b );
			node = node->children[0];
		} else {
			node = node->children[1];
		}
	}
	if ( bref ) {
		bref->next = node->brushes;
		node->brushes = bref;
	} else {
		AddBrushToNode( model, node, b );
	}
}

void jaCMBuilder::AddBrushToNode( jaCMModel *model, jaCMNode *node, int b ) {
	jaCMBrushRef *bref = model->AllocBrushRef();
	bref->brushNum = b;
	bref->next = node->brushes;
	node->brushes = bref;
}

static bool JA_CM_FindSplitter( const jaCMModel *model, const jaCMNode *node, const idBounds &bounds, int *planeType, float *planeDist ) {
	float size[3];
	int axis[3];
	for ( int i = 0; i < 3; i++ ) {
		size[i] = bounds[1][i] - bounds[0][i];
		axis[i] = i;
	}
	for ( int i = 0; i < 2; i++ ) {
		if ( size[i] < size[i + 1] ) {
			idSwap( size[i], size[i + 1] );
			idSwap( axis[i], axis[i + 1] );
			i = -1;
		}
	}
	int totalPolys = 0;
	for ( const jaCMNode *n = node; n; n = n->parent ) {
		for ( const jaCMPolygonRef *pref = n->polygons; pref; pref = pref->next ) {
			totalPolys++;
		}
	}
	int nodePolys = 0;
	for ( const jaCMPolygonRef *pref = node->polygons; pref; pref = pref->next ) {
		nodePolys++;
	}
	if ( nodePolys <= 2 ) {
		return false;
	}
	if ( !( size[0] >= CM_MIN_NODE_SIZE || totalPolys > 15 ) ) {
		return false;
	}
	for ( int i = 0; i < 3; i++ ) {
		int type = axis[i];
		float bestt = size[i];
		if ( bestt < CM_MIN_NODE_SIZE ) {
			return false;
		}
		for ( const jaCMNode *n = node; n; n = n->parent ) {
			for ( const jaCMPolygonRef *pref = n->polygons; pref; pref = pref->next ) {
				const jaCMPolygon &p = model->polygons[ pref->polygonNum ];
				for ( int j = 0; j < 2; j++ ) {
					float dist = (float)p.bounds[j][type];
					if ( dist < bounds[1][type] && bounds[0][type] < dist ) {
						float t = idMath::Fabs( ( bounds[1][type] - dist ) - ( dist - bounds[0][type] ) );
						if ( t < bestt ) {
							bestt = t;
							*planeType = type;
							*planeDist = dist;
						}
					}
				}
			}
		}
		if ( bestt < size[i] && bounds[1][type] - *planeDist > 128.0f && *planeDist - bounds[0][type] > 128.0f ) {
			return true;
		}
	}
	return false;
}

jaCMNode *jaCMBuilder::R_CreateAxialBSPTree( jaCMModel *model, jaCMNode *node, const idBounds &bounds ) {
	int planeType = 0;
	float planeDist = 0.0f;
	if ( !JA_CM_FindSplitter( model, node, bounds, &planeType, &planeDist ) ) {
		node->planeType = -1;
		return node;
	}
	jaCMNode *frontNode = model->AllocNode();
	frontNode->parent = node;
	frontNode->planeType = -1;
	jaCMNode *backNode = model->AllocNode();
	backNode->parent = node;
	backNode->planeType = -1;
	idBounds frontBounds = bounds;
	frontBounds[0][planeType] = planeDist;
	idBounds backBounds = bounds;
	backBounds[1][planeType] = planeDist;
	node->planeType = planeType;
	node->planeDist = planeDist;
	node->children[0] = frontNode;
	node->children[1] = backNode;
	for ( jaCMNode *n = node; n; n = n->parent ) {
		jaCMPolygonRef *prev = NULL, *next;
		for ( jaCMPolygonRef *pref = n->polygons; pref; pref = next ) {
			next = pref->next;
			if ( !JA_CM_InsideAllChildren( n, model->polygons[ pref->polygonNum ].bounds ) ) {
				R_FilterPolygonIntoTree( model, n, pref, pref->polygonNum );
				if ( prev ) {
					prev->next = next;
				} else {
					n->polygons = next;
				}
			} else {
				prev = pref;
			}
		}
		jaCMBrushRef *bprev = NULL, *bnext;
		for ( jaCMBrushRef *bref = n->brushes; bref; bref = bnext ) {
			bnext = bref->next;
			if ( !JA_CM_InsideAllChildren( n, model->brushes[ bref->brushNum ].bounds ) ) {
				R_FilterBrushIntoTree( model, n, bref, bref->brushNum );
				if ( bprev ) {
					bprev->next = bnext;
				} else {
					n->brushes = bnext;
				}
			} else {
				bprev = bref;
			}
		}
	}
	R_CreateAxialBSPTree( model, frontNode, frontBounds );
	R_CreateAxialBSPTree( model, backNode, backBounds );
	return node;
}

jaCMNode *jaCMBuilder::CreateAxialBSPTree( jaCMModel *model, jaCMNode *node ) {
	idBounds bounds;
	bounds.Clear();
	for ( jaCMPolygonRef *pref = node->polygons; pref; pref = pref->next ) {
		const jaCMPolygon &p = model->polygons[ pref->polygonNum ];
		bounds.AddPoint( idVec3( p.bounds[0][0], p.bounds[0][1], p.bounds[0][2] ) );
		bounds.AddPoint( idVec3( p.bounds[1][0], p.bounds[1][1], p.bounds[1][2] ) );
	}
	for ( jaCMBrushRef *bref = node->brushes; bref; bref = bref->next ) {
		const jaCMBrush &b = model->brushes[ bref->brushNum ];
		bounds.AddPoint( idVec3( b.bounds[0][0], b.bounds[0][1], b.bounds[0][2] ) );
		bounds.AddPoint( idVec3( b.bounds[1][0], b.bounds[1][1], b.bounds[1][2] ) );
	}
	return R_CreateAxialBSPTree( model, node, bounds );
}

void JA_BaseForPlane( idFixedWinding &w, const idVec3 &normal, const float dist, const float maxCoord ) {
	float left[3];
	float d = normal.x * normal.x + normal.y * normal.y;
	if ( d == 0.0f ) {
		left[0] = 1.0f;
		left[1] = 0.0f;
	} else {
		float inv = (float)( 1.0 / (float)sqrt( (double)d ) );
		left[0] = inv * -normal.y;
		left[1] = inv * normal.x;
	}
	left[2] = 0.0f;
	float up[3] = { maxCoord * left[0], maxCoord * left[1], maxCoord * 0.0f };
	float down[3];
	down[0] = (float)( (double)left[1] * normal.z - (double)normal.y * 0.0f ) * maxCoord;
	down[1] = (float)( (double)normal.x * 0.0f - (double)left[0] * normal.z ) * maxCoord;
	down[2] = maxCoord * (float)( (double)normal.y * left[0] - (double)normal.x * left[1] );
	float org[3] = { dist * normal.x, normal.y * dist, dist * normal.z };
	w.Clear();
	idVec5 p;
	p.s = p.t = 0.0f;
	float om[3] = { org[0] - down[0], org[1] - down[1], org[2] - down[2] };
	float op[3] = { org[0] + down[0], org[1] + down[1], org[2] + down[2] };
	p.x = up[0] + om[0]; p.y = up[1] + om[1]; p.z = up[2] + om[2];
	w.AddPoint( p );
	p.x = op[0] + up[0]; p.y = op[1] + up[1]; p.z = op[2] + up[2];
	w.AddPoint( p );
	p.x = op[0] - up[0]; p.y = op[1] - up[1]; p.z = op[2] - up[2];
	w.AddPoint( p );
	p.x = om[0] - up[0]; p.y = om[1] - up[1]; p.z = om[2] - up[2];
	w.AddPoint( p );
}

static void JA_FixPlane( idPlane &p ) {
	idVec3 n = p.Normal();
	bool fixed = n.FixDegenerateNormal();
	p.SetNormal( n );
	if ( fixed ) {
		float r = (float)floor( p[3] + 0.5f );
		if ( idMath::Fabs( p[3] - r ) < 0.0001f ) {
			p[3] = r;
		}
	}
}

void jaCMBuilder::ConvertBrush( jaCMModel *model, const jaCMEntity &ent, int brushNum ) {
	int first = ent.brushFirstSide[brushNum];
	int end = ent.brushEndSide[brushNum];
	int numPlanes = end - first;
	idList<idPlane> planes;
	planes.SetNum( numPlanes );
	for ( int i = 0; i < numPlanes; i++ ) {
		planes[i] = ent.sides[ first + i ].plane;
		JA_FixPlane( planes[i] );
	}
	idBounds bounds;
	bounds.Clear();
	int contents = 0;
	const idMaterial *material = NULL;
	idFixedWinding w;
	for ( int i = 0; i < numPlanes - 1; i++ ) {
		const jaCMSide &side = ent.sides[ first + i ];
		material = side.material;
		const jaCMMaterial *mi = JA_CMMaterial( material );
		contents = ( ( mi->contents & ETQW_COLLISION_MASK ) | side.contentsAdd | contents ) & ~side.contentsRemove;
		idPlane p = -planes[i];
		JA_BaseForPlane( w, p.Normal(), p.Dist(), 131072.0f );
		for ( int j = 0; j < numPlanes && w.GetNumPoints(); j++ ) {
			if ( j == i ) {
				continue;
			}
			JA_ClipInPlace( w, -planes[j], 0.0f, false );
		}
		for ( int j = 0; j < w.GetNumPoints(); j++ ) {
			bounds.AddPoint( w[j].ToVec3() );
		}
	}
	if ( !contents ) {
		return;
	}
	int bn = AllocBrush( model, numPlanes );
	jaCMBrush &b = model->brushes[bn];
	b.contents = contents;
	b.material = material;
	b.primitiveNum = buildPrimitiveNum;
	JA_ShortBounds( bounds, b.bounds );
	for ( int i = 0; i < numPlanes; i++ ) {
		model->brushPlanes[ b.firstPlane + i ] = planes[i];
	}
	AddBrushToNode( model, model->node, bn );
}

void jaCMBuilder::ConvertBrushSides( jaCMModel *model, const jaCMEntity &ent, int brushNum ) {
	int first = ent.brushFirstSide[brushNum];
	int end = ent.brushEndSide[brushNum];
	idList<idPlane> planes;
	planes.SetNum( end - first );
	for ( int i = first; i < end; i++ ) {
		planes[i - first] = ent.sides[i].plane;
		JA_FixPlane( planes[i - first] );
	}
	idFixedWinding w;
	for ( int i = first; i < end; i++ ) {
		const jaCMSide &side = ent.sides[i];
		const jaCMMaterial *mi = JA_CMMaterial( side.material );
		if ( !( mi->contents & ETQW_COLLISION_MASK ) ) {
			continue;
		}
		w.Clear();
		for ( int j = side.winding.GetNumPoints() - 1; j >= 0; j-- ) {
			w.AddPoint( side.winding[j] );
		}
		if ( !w.GetNumPoints() ) {
			continue;
		}
		PolygonFromWinding( model, &w, planes[i - first], side.material, side.contentsAdd, side.contentsRemove, brushNum, false );
	}
}

static bool JA_PatchPlane( const idVec3 &v1, const idVec3 &v2, const idVec3 &v3, idPlane &plane ) {
	float d1[3] = { v2.x - v1.x, v2.y - v1.y, v2.z - v1.z };
	float d2[3] = { v3.x - v1.x, v3.y - v1.y, v3.z - v1.z };
	float a = (float)( (double)d1[1] * d2[2] - (double)d1[2] * d2[1] );
	float b = (float)( (double)d2[0] * d1[2] - (double)d1[0] * d2[2] );
	float c = (float)( (double)d2[1] * d1[0] - (double)d1[1] * d2[0] );
	float len = (float)sqrt( ( (double)a * a + (double)b * b ) + (double)c * c );
	idVec3 n( a, b, c );
	bool ok = len >= 1.1920929e-07f;
	if ( ok ) {
		float il = (float)( 1.0 / len );
		n.x = il * a;
		n.y = il * b;
		n.z = il * c;
	}
	n.FixDegenerateNormal();
	plane.SetNormal( n );
	plane[3] = -(float)( ( (double)n.y * v1.y + (double)v1.x * n.x ) + (double)v1.z * n.z );
	return ok;
}

static idVec5 JA_PatchVert( const idDrawVert &v ) {
	idVec5 p;
	p.x = v.xyz.x;
	p.y = v.xyz.y;
	p.z = v.xyz.z;
	p.s = (float)(int)(short)(int)( v.st.x * 4096.0f ) * 0.00024414062f;
	p.t = (float)(int)(short)(int)( v.st.y * 4096.0f ) * 0.00024414062f;
	return p;
}

void jaCMBuilder::CreatePatchPolygons( jaCMModel *model, const jaCMPatch &mesh, int primitiveNum ) {
	idFixedWinding w;
	for ( int i = 0; i < mesh.width - 1; i++ ) {
		for ( int j = 0; j < mesh.height - 1; j++ ) {
			int v1 = j * mesh.width + i;
			int v2 = v1 + 1;
			int v3 = v1 + mesh.width + 1;
			int v4 = v1 + mesh.width;
			idPlane plane;
			if ( JA_PatchPlane( mesh.verts[v1].xyz, mesh.verts[v2].xyz, mesh.verts[v3].xyz, plane ) ) {
				const idVec3 &p4 = mesh.verts[v4].xyz;
				float dot = (float)( ( (double)plane[1] * p4.y + (double)p4.x * plane[0] ) + (double)p4.z * plane[2] + plane[3] );
				w.Clear();
				if ( idMath::Fabs( dot ) < 0.1f ) {
					w.AddPoint( JA_PatchVert( mesh.verts[v1] ) );
					w.AddPoint( JA_PatchVert( mesh.verts[v2] ) );
					w.AddPoint( JA_PatchVert( mesh.verts[v3] ) );
					w.AddPoint( JA_PatchVert( mesh.verts[v4] ) );
					PolygonFromWinding( model, &w, plane, mesh.material, mesh.contentsAdd, mesh.contentsRemove, -primitiveNum, false );
					continue;
				}
				w.AddPoint( JA_PatchVert( mesh.verts[v1] ) );
				w.AddPoint( JA_PatchVert( mesh.verts[v2] ) );
				w.AddPoint( JA_PatchVert( mesh.verts[v3] ) );
				PolygonFromWinding( model, &w, plane, mesh.material, mesh.contentsAdd, mesh.contentsRemove, -primitiveNum, false );
			}
			if ( JA_PatchPlane( mesh.verts[v1].xyz, mesh.verts[v3].xyz, mesh.verts[v4].xyz, plane ) ) {
				w.Clear();
				w.AddPoint( JA_PatchVert( mesh.verts[v1] ) );
				w.AddPoint( JA_PatchVert( mesh.verts[v3] ) );
				w.AddPoint( JA_PatchVert( mesh.verts[v4] ) );
				PolygonFromWinding( model, &w, plane, mesh.material, mesh.contentsAdd, mesh.contentsRemove, -primitiveNum, false );
			}
		}
	}
}

void jaCMBuilder::LoadRenderModel( jaCMModel *model, const jaCMMesh &mesh ) {
	idStr ext;
	mesh.modelName.ExtractFileExtension( ext );
	if ( ext.Icmp( "ase" ) && ext.Icmp( "lwo" ) && ext.Icmp( "obj" ) ) {
		return;
	}
	idRenderModel *renderModel = renderModelManager->CheckModel( mesh.modelName );
	if ( !renderModel || renderModel->IsDefaultModel() ) {
		return;
	}
	ConvertRenderModel( model, renderModel, mesh.axis, mesh.origin, mesh.contentsAdd, mesh.contentsRemove );
	JA_Printf( "loaded collision model %s\n", mesh.modelName.c_str() );
}

void jaCMBuilder::ConvertRenderModel( jaCMModel *model, idRenderModel *renderModel, const idMat3 &axis, const idVec3 &origin, int contentsAdd, int contentsRemove ) {
	int numSurfaces = renderModel->NumSurfaces();
	idList<bool> use;
	use.SetNum( numSurfaces );
	bool anyCollision = false;
	for ( int i = 0; i < numSurfaces; i++ ) {
		use[i] = false;
		const idMaterial *m = renderModel->Surface( i )->shader;
		if ( !m ) {
			continue;
		}
		const jaCMMaterial *mi = JA_CMMaterial( m );
		if ( ( mi->contents & ETQW_COLLISION_MASK ) && ( mi->surfaceFlags & ETQW_SURF_COLLISION ) ) {
			anyCollision = true;
		}
	}
	for ( int i = 0; i < numSurfaces; i++ ) {
		const idMaterial *m = renderModel->Surface( i )->shader;
		if ( !m || !renderModel->Surface( i )->geometry ) {
			continue;
		}
		const jaCMMaterial *mi = JA_CMMaterial( m );
		if ( ( mi->contents & ETQW_COLLISION_MASK ) && ( !anyCollision || ( mi->surfaceFlags & ETQW_SURF_COLLISION ) ) ) {
			use[i] = true;
		}
	}
	int numUsed = 0;
	for ( int i = 0; i < numSurfaces; i++ ) {
		numUsed += use[i];
	}
	if ( !numUsed ) {
		JA_Printf( "Skipping model '%s', no collision geometry\n", renderModel->Name() );
		return;
	}
	for ( int s = 0; s < numSurfaces; s++ ) {
		if ( !use[s] ) {
			continue;
		}
		const modelSurface_t *surf = renderModel->Surface( s );
		const srfTriangles_t *tri = surf->geometry;
		idList<int> order;
		order.SetNum( tri->numIndexes );
		for ( int i = 0; i < tri->numIndexes; i++ ) {
			order[i] = tri->indexes[i];
		}
		JA_OrderIndexes( order.Num(), order.Ptr() );
		for ( int i = 0; i + 2 < order.Num(); i += 3 ) {
			idFixedWinding w;
			for ( int k = 2; k >= 0; k-- ) {
				const idDrawVert &v = tri->verts[ order[ i + k ] ];
				idVec5 p;
				p.x = (float)( (double)origin.x + (double)v.xyz.z * axis[2].x + (double)v.xyz.y * axis[1].x + (double)axis[0].x * v.xyz.x );
				p.y = (float)( (double)origin.y + (double)axis[2].y * v.xyz.z + (double)v.xyz.y * axis[1].y + (double)v.xyz.x * axis[0].y );
				p.z = (float)( (double)v.xyz.z * axis[2].z + (double)axis[0].z * v.xyz.x + (double)axis[1].z * v.xyz.y + (double)origin.z );
				p.s = v.st.x;
				p.t = v.st.y;
				w.AddPoint( p );
			}
			idPlane plane;
			JA_GetPlane( w, plane );
			plane = -plane;
			PolygonFromWinding( model, &w, plane, surf->shader, contentsAdd, contentsRemove, model->numPrimitives, false );
		}
		model->numPrimitives++;
	}
}

void jaCMBuilder::CalculateTextureAxes( jaCMModel *model ) {
	for ( int pn = 0; pn < model->polygons.Num(); pn++ ) {
		jaCMPolygon &p = model->polygons[pn];
		p.texAxis[0][0] = 1.0f;
		p.texAxis[0][1] = 0.0f;
		p.texAxis[1][0] = 0.0f;
		p.texAxis[1][1] = 1.0f;
		p.texOffset[0] = p.texOffset[1] = 0;
		if ( !model->hasTexCoords || !p.numEdges ) {
			continue;
		}
		const int *edges = model->PolyEdges( p );
		int e0 = edges[0];
		const jaCMEdge &edge0 = model->edges[ abs( e0 ) ];
		int v0 = edge0.vertexNum[ e0 < 0 ? 1 : 0 ];
		int v1 = edge0.vertexNum[ e0 < 0 ? 0 : 1 ];
		for ( int i = 0; i < p.numEdges; i++ ) {
			const jaCMEdge &edge = model->edges[ abs( edges[i] ) ];
			if ( &edge == &edge0 ) {
				continue;
			}
			int v2;
			if ( edge.vertexNum[0] == v0 ) {
				v2 = edge.vertexNum[1];
			} else if ( edge.vertexNum[1] == v0 ) {
				v2 = edge.vertexNum[0];
			} else {
				continue;
			}
			const idVec3 &p0 = model->vertices[v0];
			const idVec3 &p1 = model->vertices[v1];
			const idVec3 &p2 = model->vertices[v2];
			const idVec2 &st0 = model->texCoords[v0];
			const idVec2 &st1 = model->texCoords[v1];
			const idVec2 &st2 = model->texCoords[v2];
			float n0 = idMath::Fabs( p.plane[0] );
			float n1 = idMath::Fabs( p.plane[1] );
			float n2 = idMath::Fabs( p.plane[2] );
			int ax;
			if ( n1 > n0 || n2 > n0 ) {
				if ( n1 < n0 || n1 < n2 ) {
					if ( n0 > n2 || n2 < n1 ) {
						ax = 0;
					} else {
						ax = 2;
					}
				} else {
					ax = 1;
				}
			} else {
				ax = 0;
			}
			int u = ( ax + 1 ) % 3;
			int v = ( ax + 2 ) % 3;
			float e1[3] = { p1.x - p0.x, p1.y - p0.y, p1.z - p0.z };
			float e2[3] = { p2.x - p0.x, p2.y - p0.y, p2.z - p0.z };
			float ds1s = st1.x - st0.x, ds1t = st1.y - st0.y;
			float ds2s = st2.x - st0.x, ds2t = st2.y - st0.y;
			float inv = (float)( 1.0 / ( (double)e1[u] * e2[v] - (double)e1[v] * e2[u] ) );
			float l88 = e1[v] * ds2s;
			float l84 = ds2t * e1[v];
			float l70 = ds1s * e2[v];
			float l6c = ds1t * e2[v];
			float l78 = l70 - l88;
			float l74 = l6c - l84;
			float s0 = inv * l78;
			float t0 = l74 * inv;
			float l80 = e2[u] * ds1s;
			float l7c = ds1t * e2[u];
			float l48 = e1[u] * ds2s;
			float l44 = ds2t * e1[u];
			float l50 = l48 - l80;
			float l4c = l44 - l7c;
			float s1 = l50 * inv;
			float t1 = inv * l4c;
			float fos = (float)( (double)st0.x + ( (double)-p0[u] * s0 + (double)-p0[v] * s1 ) );
			float fot = (float)( (double)st0.y + ( (double)-p0[u] * t0 + (double)-p0[v] * t1 ) );
			p.texAxis[0][0] = s0;
			p.texAxis[0][1] = t0;
			p.texAxis[1][0] = s1;
			p.texAxis[1][1] = t1;
			float fracS = (float)( (double)fos - (double)(float)floor( fos ) );
			float fracT = (float)( (double)fot - (double)(float)floor( fot ) );
			p.texOffset[0] = (unsigned short)(int)( (double)fracS * 65536.0 );
			p.texOffset[1] = (unsigned short)(int)( (double)fracT * 65536.0 );
			break;
		}
	}
}

void jaCMBuilder::ReplacePolygons( jaCMModel *model, jaCMNode *node, int p1, int p2, int newp ) {
	while ( 1 ) {
		bool linked = false;
		jaCMPolygonRef *prev = NULL, *next;
		for ( jaCMPolygonRef *pref = node->polygons; pref; pref = next ) {
			next = pref->next;
			if ( pref->polygonNum == p1 || pref->polygonNum == p2 ) {
				if ( linked ) {
					if ( prev ) {
						prev->next = next;
					} else {
						node->polygons = next;
					}
					continue;
				}
				pref->polygonNum = newp;
				linked = true;
			}
			prev = pref;
		}
		if ( node->planeType == -1 ) {
			break;
		}
		const jaCMPolygon &a = model->polygons[p1];
		const jaCMPolygon &b = model->polygons[p2];
		int t = node->planeType;
		if ( (float)a.bounds[0][t] <= node->planeDist || (float)b.bounds[0][t] <= node->planeDist ) {
			if ( node->planeDist <= (float)a.bounds[1][t] || node->planeDist <= (float)b.bounds[1][t] ) {
				ReplacePolygons( model, node->children[1], p1, p2, newp );
				node = node->children[0];
			} else {
				node = node->children[1];
			}
		} else {
			node = node->children[0];
		}
	}
}

static inline int JA_EdgeStart( const jaCMEdge &e, int edgeNum ) {
	return e.vertexNum[ edgeNum < 0 ? 1 : 0 ];
}

static inline int JA_EdgeEnd( const jaCMEdge &e, int edgeNum ) {
	return e.vertexNum[ edgeNum < 0 ? 0 : 1 ];
}

int jaCMBuilder::TryMergePolygons( jaCMModel *model, int pn1, int pn2 ) {
	const jaCMPolygon &p1 = model->polygons[pn1];
	const jaCMPolygon &p2 = model->polygons[pn2];
	if ( p1.material != p2.material || p1.contents != p2.contents ) {
		return -1;
	}
	if ( idMath::Fabs( -p1.plane[3] - -p2.plane[3] ) > CM_NORMAL_EPSILON ) {
		return -1;
	}
	for ( int i = 0; i < 3; i++ ) {
		if ( idMath::Fabs( p1.plane[i] - p2.plane[i] ) > CM_NORMAL_EPSILON ) {
			return -1;
		}
		if ( p2.bounds[1][i] < p1.bounds[0][i] ) {
			return -1;
		}
		if ( p1.bounds[1][i] < p2.bounds[0][i] ) {
			return -1;
		}
	}
	const int *e1 = model->PolyEdges( p1 );
	const int *e2 = model->PolyEdges( p2 );
	int p1BeforeShare = -1, p1AfterShare = -1, p2BeforeShare = -1, p2AfterShare = -1;
	if ( !p1.numEdges ) {
		return -1;
	}
	for ( int i = 0; i < p1.numEdges; i++ ) {
		int nexti = ( i + 1 ) % p1.numEdges;
		for ( int j = 0; j < p2.numEdges; j++ ) {
			int prevj = ( j + p2.numEdges - 1 ) % p2.numEdges;
			if ( abs( e1[i] ) != abs( e2[j] ) ) {
				if ( abs( e1[nexti] ) == abs( e2[prevj] ) ) {
					if ( e1[nexti] != e2[prevj] ) {
						p1BeforeShare = i;
						p2AfterShare = j;
					}
					break;
				}
			} else if ( e1[i] != e2[j] ) {
				if ( abs( e1[nexti] ) != abs( e2[prevj] ) ) {
					p1AfterShare = nexti;
					p2BeforeShare = prevj;
					break;
				}
			}
		}
	}
	if ( p1BeforeShare < 0 || p1AfterShare < 0 || p2BeforeShare < 0 || p2AfterShare < 0 ) {
		return -1;
	}
	if ( model->hasTexCoords ) {
		for ( int i = 0; i < 2; i++ ) {
			for ( int j = 0; j < 2; j++ ) {
				if ( idMath::Fabs( p1.texAxis[i][j] - p2.texAxis[i][j] ) > 0.001f ) {
					return -1;
				}
			}
			if ( p1.texOffset[i] != p2.texOffset[i] ) {
				return -1;
			}
		}
	}

	idVec3 normal;
	auto edgeNormal = [&]( int edgeNum ) {
		const jaCMEdge &edge = model->edges[ abs( edgeNum ) ];
		const idVec3 &a = model->vertices[ JA_EdgeEnd( edge, edgeNum ) ];
		const idVec3 &b = model->vertices[ JA_EdgeStart( edge, edgeNum ) ];
		float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
		idVec3 n;
		n.x = (float)( (double)dz * p1.plane[1] - (double)dy * p1.plane[2] );
		n.y = (float)( (double)dx * p1.plane[2] - (double)p1.plane[0] * dz );
		n.z = (float)( (double)dy * p1.plane[0] - (double)p1.plane[1] * dx );
		float len = (float)sqrt( (double)n.z * n.z + (double)n.y * n.y + (double)n.x * n.x );
		if ( len >= 1.1920929e-07f ) {
			float inv = (float)( 1.0 / len );
			n.x = inv * n.x;
			n.y = n.y * inv;
			n.z = inv * n.z;
		}
		return n;
	};
	auto edgeDot = [&]( int edgeNum, const idVec3 &n ) {
		const jaCMEdge &edge = model->edges[ abs( edgeNum ) ];
		const idVec3 &a = model->vertices[ JA_EdgeEnd( edge, edgeNum ) ];
		const idVec3 &b = model->vertices[ JA_EdgeStart( edge, edgeNum ) ];
		float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
		return (float)( (double)dz * n.z + (double)dy * n.y + (double)dx * n.x );
	};
	normal = edgeNormal( e1[p1BeforeShare] );
	float dot = edgeDot( e2[p2AfterShare], normal );
	if ( dot < -CM_CONTINUOUS_EPSILON ) {
		return -1;
	}
	bool keep1 = dot > CM_CONTINUOUS_EPSILON;
	normal = edgeNormal( e2[p2BeforeShare] );
	dot = edgeDot( e1[p1AfterShare], normal );
	if ( dot < -CM_CONTINUOUS_EPSILON ) {
		return -1;
	}
	bool keep2 = dot > CM_CONTINUOUS_EPSILON;

	{
		int which = e1[p1AfterShare] >= 0 ? 1 : 0;
		for ( int i = 0; i < p2.numEdges; i++ ) {
			const idVec3 &v = model->vertices[ model->edges[ abs( e2[i] ) ].vertexNum[which] ];
			if ( (double)v.z * p1.plane[2] + (double)v.x * p1.plane[0] + (double)v.y * p1.plane[1] + p1.plane[3] > 0.01 ) {
				return -1;
			}
		}
		for ( int i = 0; i < p1.numEdges; i++ ) {
			const idVec3 &v = model->vertices[ model->edges[ abs( e1[i] ) ].vertexNum[which] ];
			if ( (double)v.z * p2.plane[2] + (double)p2.plane[0] * v.x + (double)v.y * p2.plane[1] + p2.plane[3] > 0.01 ) {
				return -1;
			}
		}
	}

	int newEdgeNum1 = 0, newEdgeNum2 = 0;
	if ( !keep1 ) {
		texCoordEpsilon = JA_CMMaterial( p1.material )->slopTexCoordMod * 0.001f;
		int edgeNum1 = e1[p1BeforeShare];
		int edgeNum2 = e2[p2AfterShare];
		int va = JA_EdgeStart( model->edges[ abs( edgeNum1 ) ], edgeNum1 );
		int vb = JA_EdgeEnd( model->edges[ abs( edgeNum2 ) ], edgeNum2 );
		idVec2 sta = model->hasTexCoords ? model->texCoords[va] : vec2_origin;
		idVec2 stb = model->hasTexCoords ? model->texCoords[vb] : vec2_origin;
		idVec3 pa = model->vertices[va], pb = model->vertices[vb];
		GetEdge( model, pa, pb, &newEdgeNum1, -1, sta, stb );
		if ( newEdgeNum1 == 0 ) {
			keep1 = true;
		}
	}
	if ( !keep2 ) {
		const jaCMPolygon &q2 = model->polygons[pn2];
		texCoordEpsilon = JA_CMMaterial( q2.material )->slopTexCoordMod * 0.001f;
		int edgeNum1 = model->PolyEdges( q2 )[p2BeforeShare];
		int edgeNum2 = model->PolyEdges( model->polygons[pn1] )[p1AfterShare];
		int va = JA_EdgeStart( model->edges[ abs( edgeNum1 ) ], edgeNum1 );
		int vb = JA_EdgeEnd( model->edges[ abs( edgeNum2 ) ], edgeNum2 );
		idVec2 sta = model->hasTexCoords ? model->texCoords[va] : vec2_origin;
		idVec2 stb = model->hasTexCoords ? model->texCoords[vb] : vec2_origin;
		idVec3 pa = model->vertices[va], pb = model->vertices[vb];
		GetEdge( model, pa, pb, &newEdgeNum2, -1, sta, stb );
		if ( newEdgeNum2 == 0 ) {
			keep2 = true;
		}
	}

	int newEdges[CM_MAX_POLYGON_EDGES * 2 + 2];
	int newNumEdges = 0;
	{
		const int *a1 = model->PolyEdges( model->polygons[pn1] );
		const int *a2 = model->PolyEdges( model->polygons[pn2] );
		int n1 = model->polygons[pn1].numEdges;
		int n2 = model->polygons[pn2].numEdges;
		if ( !keep2 ) {
			newEdges[newNumEdges++] = newEdgeNum2;
		}
		if ( p1AfterShare < p1BeforeShare ) {
			for ( int i = p1AfterShare + ( !keep2 ); i <= p1BeforeShare - ( !keep1 ); i++ ) {
				newEdges[newNumEdges++] = a1[i];
			}
		} else {
			for ( int i = p1AfterShare + ( !keep2 ); i < n1; i++ ) {
				newEdges[newNumEdges++] = a1[i];
			}
			for ( int i = 0; i <= p1BeforeShare - ( !keep1 ); i++ ) {
				newEdges[newNumEdges++] = a1[i];
			}
		}
		if ( !keep1 ) {
			newEdges[newNumEdges++] = newEdgeNum1;
		}
		if ( p2AfterShare < p2BeforeShare ) {
			for ( int i = p2AfterShare + ( !keep1 ); i <= p2BeforeShare - ( !keep2 ); i++ ) {
				newEdges[newNumEdges++] = a2[i];
			}
		} else {
			for ( int i = p2AfterShare + ( !keep1 ); i < n2; i++ ) {
				newEdges[newNumEdges++] = a2[i];
			}
			for ( int i = 0; i <= p2BeforeShare - ( !keep2 ); i++ ) {
				newEdges[newNumEdges++] = a2[i];
			}
		}
	}

	int np = AllocPolygon( model, newNumEdges );
	model->contentsAdd.Append( model->contentsAdd[pn1] );
	model->contentsRemove.Append( model->contentsRemove[pn1] );
	jaCMPolygon &newp = model->polygons[np];
	const jaCMPolygon &q1 = model->polygons[pn1];
	const jaCMPolygon &q2 = model->polygons[pn2];
	int firstEdge = newp.firstEdge;
	newp = q1;
	newp.firstEdge = firstEdge;
	newp.numEdges = newNumEdges;
	int *ne = model->PolyEdges( newp );
	for ( int i = 0; i < newNumEdges; i++ ) {
		ne[i] = newEdges[i];
		if ( !keep1 && ne[i] == newEdgeNum1 ) {
			continue;
		}
		if ( !keep2 && ne[i] == newEdgeNum2 ) {
			continue;
		}
		model->edges[ abs( ne[i] ) ].numUsers++;
	}
	for ( int i = 0; i < 3; i++ ) {
		newp.bounds[0][i] = Min( q1.bounds[0][i], q2.bounds[0][i] );
		newp.bounds[1][i] = Max( q1.bounds[1][i], q2.bounds[1][i] );
	}
	return np;
}

bool jaCMBuilder::MergePolygonWithTreePolygons( jaCMModel *model, jaCMNode *node, int polygon, bool mergeAll ) {
	while ( 1 ) {
		for ( jaCMPolygonRef *pref = node->polygons; pref; pref = pref->next ) {
			int pn = pref->polygonNum;
			if ( pn == polygon ) {
				continue;
			}
			if ( !mergeAll && model->polygons[pn].primitiveNum != model->polygons[polygon].primitiveNum ) {
				continue;
			}
			int newp = TryMergePolygons( model, polygon, pn );
			if ( newp < 0 ) {
				continue;
			}
			model->numMergedPolys++;
			pn = pref->polygonNum;
			ReplacePolygons( model, model->node, polygon, pn, newp );
			for ( int k = 0; k < 2; k++ ) {
				jaCMPolygon &p = model->polygons[ k ? pn : polygon ];
				const int *e = model->PolyEdges( p );
				for ( int i = 0; i < p.numEdges; i++ ) {
					model->edges[ abs( e[i] ) ].numUsers--;
				}
			}
			model->polygons[polygon].numEdges = 0;
			model->polygons[pn].numEdges = 0;
			return true;
		}
		if ( node->planeType == -1 ) {
			return false;
		}
		const jaCMPolygon &p = model->polygons[polygon];
		if ( (float)p.bounds[0][node->planeType] <= node->planeDist ) {
			if ( node->planeDist <= (float)p.bounds[1][node->planeType] ) {
				if ( MergePolygonWithTreePolygons( model, node->children[1], polygon, mergeAll ) ) {
					return true;
				}
				node = node->children[0];
			} else {
				node = node->children[1];
			}
		} else {
			node = node->children[0];
		}
	}
}

void jaCMBuilder::MergeTreePolygons( jaCMModel *model, jaCMNode *node, bool mergeAll ) {
	while ( 1 ) {
		bool merged;
		do {
			merged = false;
			for ( jaCMPolygonRef *pref = node->polygons; pref; pref = pref->next ) {
				GrowCheckArrays( model );
				if ( polygonCheck[ pref->polygonNum ] == checkCount ) {
					continue;
				}
				polygonCheck[ pref->polygonNum ] = checkCount;
				if ( MergePolygonWithTreePolygons( model, model->node, pref->polygonNum, mergeAll ) ) {
					merged = true;
					break;
				}
			}
		} while ( merged );
		if ( node->planeType == -1 ) {
			return;
		}
		MergeTreePolygons( model, node->children[1], mergeAll );
		node = node->children[0];
	}
}

bool jaCMBuilder::PointInsidePolygon( jaCMModel *model, const jaCMPolygon &p, const idVec3 &v ) {
	const int *e = model->PolyEdges( p );
	for ( int i = 0; i < p.numEdges; i++ ) {
		const jaCMEdge &edge = model->edges[ abs( e[i] ) ];
		const idVec3 &v2 = model->vertices[ JA_EdgeEnd( edge, e[i] ) ];
		const idVec3 &v1 = model->vertices[ JA_EdgeStart( edge, e[i] ) ];
		float dx = v2.x - v1.x, dy = v2.y - v1.y, dz = v2.z - v1.z;
		double d = ( (double)p.plane[1] * dx - (double)dy * p.plane[0] ) * (double)( v.z - v1.z ) +
			( (double)dy * p.plane[2] - (double)dz * p.plane[1] ) * (double)( v.x - v1.x ) +
			( (double)p.plane[0] * dz - (double)dx * p.plane[2] ) * (double)( v.y - v1.y );
		if ( d > 0.1 ) {
			return false;
		}
	}
	return true;
}

void jaCMBuilder::FindInternalEdgesOnPolygon( jaCMModel *model, int pn1, int pn2 ) {
	const jaCMPolygon &p1 = model->polygons[pn1];
	const jaCMPolygon &p2 = model->polygons[pn2];
	for ( int i = 0; i < 3; i++ ) {
		if ( p2.bounds[1][i] < p1.bounds[0][i] || p1.bounds[1][i] < p2.bounds[0][i] ) {
			return;
		}
	}
	const int *e1 = model->PolyEdges( p1 );
	const int *e2 = model->PolyEdges( p2 );
	for ( int i = 0; i < p1.numEdges; i++ ) {
		int edgeNum = e1[i];
		jaCMEdge &edge = model->edges[ abs( edgeNum ) ];
		if ( edge.internal ) {
			continue;
		}
		const idVec3 &v1 = model->vertices[ JA_EdgeStart( edge, edgeNum ) ];
		const idVec3 &v2 = model->vertices[ JA_EdgeEnd( edge, edgeNum ) ];
		int k;
		for ( k = 0; k < 3; k++ ) {
			float d = (float)p2.bounds[1][k] + 0.1f;
			if ( v1[k] > d || v2[k] > d ) {
				break;
			}
			d = (float)p2.bounds[0][k] - 0.1f;
			if ( v1[k] < d || v2[k] < d ) {
				break;
			}
		}
		if ( k < 3 ) {
			continue;
		}
		int j;
		for ( j = 0; j < p2.numEdges; j++ ) {
			if ( abs( edgeNum ) == abs( e2[j] ) ) {
				break;
			}
		}
		if ( j < p2.numEdges ) {
			if ( edge.numUsers >= 3 || edgeNum == e2[j] ) {
				continue;
			}
		} else {
			double d1 = (double)p2.plane[2] * v1.z + (double)v1.x * p2.plane[0] + (double)p2.plane[1] * v1.y + p2.plane[3];
			double d2 = (double)p2.plane[2] * v2.z + (double)v2.x * p2.plane[0] + (double)p2.plane[1] * v2.y + p2.plane[3];
			if ( !( fabs( (float)d1 ) <= 0.1f && fabs( (float)d2 ) <= 0.1f ) ) {
				continue;
			}
		}
		float dx = v2.x - v1.x, dy = v2.y - v1.y, dz = v2.z - v1.z;
		double d = (double)p2.plane[2] * ( (double)dy * p1.plane[0] - (double)p1.plane[1] * dx ) +
			(double)p2.plane[0] * ( (double)dz * p1.plane[1] - (double)dy * p1.plane[2] ) +
			(double)p2.plane[1] * ( (double)dx * p1.plane[2] - (double)p1.plane[0] * dz );
		if ( d < 0.0 ) {
			return;
		}
		if ( j < p2.numEdges || ( PointInsidePolygon( model, p2, v1 ) && PointInsidePolygon( model, p2, v2 ) ) ) {
			edge.internal = 1;
			model->numInternalEdges++;
		}
	}
}

void jaCMBuilder::FindInternalPolygonEdges( jaCMModel *model, jaCMNode *node, int polygon ) {
	const jaCMPolygon &poly = model->polygons[polygon];
	if ( JA_CMMaterial( poly.material )->twoSided ) {
		return;
	}
	while ( 1 ) {
		for ( jaCMPolygonRef *pref = node->polygons; pref; pref = pref->next ) {
			const jaCMPolygon &p = model->polygons[ pref->polygonNum ];
			if ( p.material == poly.material && p.contents == poly.contents && pref->polygonNum != polygon ) {
				FindInternalEdgesOnPolygon( model, polygon, pref->polygonNum );
			}
		}
		if ( node->planeType == -1 ) {
			return;
		}
		if ( (float)poly.bounds[0][node->planeType] <= node->planeDist ) {
			if ( node->planeDist <= (float)poly.bounds[1][node->planeType] ) {
				FindInternalPolygonEdges( model, node->children[1], polygon );
				node = node->children[0];
			} else {
				node = node->children[1];
			}
		} else {
			node = node->children[0];
		}
	}
}

void jaCMBuilder::FindInternalEdges( jaCMModel *model, jaCMNode *node ) {
	while ( 1 ) {
		for ( jaCMPolygonRef *pref = node->polygons; pref; pref = pref->next ) {
			if ( polygonCheck[ pref->polygonNum ] == checkCount ) {
				continue;
			}
			polygonCheck[ pref->polygonNum ] = checkCount;
			FindInternalPolygonEdges( model, model->node, pref->polygonNum );
		}
		if ( node->planeType == -1 ) {
			return;
		}
		FindInternalEdges( model, node->children[1] );
		node = node->children[0];
	}
}

void jaCMBuilder::RemapPolygonRefs_r( jaCMNode *node, const idList<int> &remap ) {
	while ( 1 ) {
		for ( jaCMPolygonRef *pref = node->polygons; pref; pref = pref->next ) {
			pref->polygonNum = remap[ pref->polygonNum ];
		}
		if ( node->planeType == -1 ) {
			return;
		}
		RemapPolygonRefs_r( node->children[1], remap );
		node = node->children[0];
	}
}

void jaCMBuilder::RemapBrushRefs_r( jaCMNode *node, const idList<int> &remap ) {
	while ( 1 ) {
		for ( jaCMBrushRef *bref = node->brushes; bref; bref = bref->next ) {
			bref->brushNum = remap[ bref->brushNum ];
		}
		if ( node->planeType == -1 ) {
			return;
		}
		RemapBrushRefs_r( node->children[1], remap );
		node = node->children[0];
	}
}

void jaCMBuilder::OptimizeArrays( jaCMModel *model ) {
	if ( model->vertices.Num() <= 0 ) {
		return;
	}
	idList<int> remap;
	remap.SetNum( Max( model->edges.Num(), 1 ) );
	remap[0] = 0;
	int numEdges = 1;
	for ( int i = 1; i < model->edges.Num(); i++ ) {
		if ( model->edges[i].numUsers ) {
			remap[i] = numEdges;
			model->edges[numEdges++] = model->edges[i];
		} else {
			remap[i] = 0;
		}
	}
	for ( int i = 0; i < model->polygons.Num(); i++ ) {
		jaCMPolygon &p = model->polygons[i];
		int *e = model->PolyEdges( p );
		for ( int j = 0; j < p.numEdges; j++ ) {
			int n = remap[ abs( e[j] ) ];
			e[j] = e[j] < 0 ? -n : n;
		}
	}
	model->edges.SetNum( Min( numEdges, model->edges.Num() ) );

	idList<int> used;
	used.SetNum( model->vertices.Num() );
	memset( used.Ptr(), 0, used.Num() * sizeof( int ) );
	for ( int i = 0; i < model->edges.Num(); i++ ) {
		used[ model->edges[i].vertexNum[0] ] = 1;
		used[ model->edges[i].vertexNum[1] ] = 1;
	}
	int numVerts = 0;
	for ( int i = 0; i < model->vertices.Num(); i++ ) {
		if ( used[i] ) {
			used[i] = numVerts;
			model->vertices[numVerts] = model->vertices[i];
			if ( model->hasTexCoords ) {
				model->texCoords[numVerts] = model->texCoords[i];
			}
			numVerts++;
		} else {
			used[i] = -1;
		}
	}
	model->vertices.SetNum( numVerts );
	if ( model->hasTexCoords ) {
		model->texCoords.SetNum( numVerts );
	}
	for ( int i = 1; i < model->edges.Num(); i++ ) {
		model->edges[i].vertexNum[0] = used[ model->edges[i].vertexNum[0] ];
		model->edges[i].vertexNum[1] = used[ model->edges[i].vertexNum[1] ];
	}

	idList<int> premap;
	premap.SetNum( model->polygons.Num() );
	idList<int> newEdges;
	int numPolys = 0;
	for ( int i = 0; i < model->polygons.Num(); i++ ) {
		if ( !model->polygons[i].numEdges ) {
			premap[i] = 0xffff;
			continue;
		}
		premap[i] = numPolys;
		jaCMPolygon p = model->polygons[i];
		int first = newEdges.Num();
		for ( int j = 0; j < p.numEdges; j++ ) {
			newEdges.Append( model->polygonEdges[ p.firstEdge + j ] );
		}
		p.firstEdge = first;
		model->contentsAdd[numPolys] = model->contentsAdd[i];
		model->contentsRemove[numPolys] = model->contentsRemove[i];
		model->polygons[numPolys++] = p;
	}
	model->polygons.SetNum( numPolys );
	model->contentsAdd.SetNum( numPolys );
	model->contentsRemove.SetNum( numPolys );
	model->polygonEdges = newEdges;
	RemapPolygonRefs_r( model->node, premap );

	idList<int> bremap;
	bremap.SetNum( model->brushes.Num() );
	idList<idPlane> newPlanes;
	int numBrushes = 0;
	for ( int i = 0; i < model->brushes.Num(); i++ ) {
		if ( !model->brushes[i].numPlanes ) {
			bremap[i] = 0xffff;
			continue;
		}
		bremap[i] = numBrushes;
		jaCMBrush b = model->brushes[i];
		int first = newPlanes.Num();
		for ( int j = 0; j < b.numPlanes; j++ ) {
			newPlanes.Append( model->brushPlanes[ b.firstPlane + j ] );
		}
		b.firstPlane = first;
		model->brushes[numBrushes++] = b;
	}
	model->brushes.SetNum( numBrushes );
	model->brushPlanes = newPlanes;
	RemapBrushRefs_r( model->node, bremap );
}

void jaCMBuilder::FinishModel( jaCMModel *model ) {
	CalculateTextureAxes( model );
	IncCheckCount( model );
	MergeTreePolygons( model, model->node, false );
	IncCheckCount( model );
	FindInternalEdges( model, model->node );
	OptimizeArrays( model );
}

void jaCMBuilder::CollisionModelForMapEntity( const jaCMEntity &ent ) {
	ClearHash( ent.bounds );
	if ( !ent.patches.Num() && !ent.sides.Num() && !ent.meshes.Num() ) {
		return;
	}
	idStr name = ent.epairs.GetString( "model" );
	if ( !name.Length() ) {
		name = ent.name;
		if ( !name.Length() || !name.Icmp( "worldspawn" ) ) {
			name = models.Num() ? "inline model" : "worldMap";
		}
	}

	requiresTexCoords = false;
	for ( int b = 0; b < ent.brushFirstSide.Num() && !requiresTexCoords; b++ ) {
		for ( int s = ent.brushFirstSide[b]; s < ent.brushEndSide[b]; s++ ) {
			if ( JA_CMMaterial( ent.sides[s].material )->requiresTexCoords ) {
				requiresTexCoords = true;
				break;
			}
		}
	}
	for ( int i = 0; i < ent.patches.Num() && !requiresTexCoords; i++ ) {
		if ( ent.patches[i].material && JA_CMMaterial( ent.patches[i].material )->requiresTexCoords ) {
			requiresTexCoords = true;
		}
	}
	for ( int i = 0; i < ent.meshes.Num() && !requiresTexCoords; i++ ) {
		idStr ext;
		ent.meshes[i].modelName.ExtractFileExtension( ext );
		if ( ext.Icmp( "ase" ) && ext.Icmp( "lwo" ) && ext.Icmp( "obj" ) ) {
			continue;
		}
		idRenderModel *rm = renderModelManager->CheckModel( ent.meshes[i].modelName );
		if ( !rm ) {
			continue;
		}
		for ( int s = 0; s < rm->NumSurfaces(); s++ ) {
			if ( rm->Surface( s )->shader && JA_CMMaterial( rm->Surface( s )->shader )->requiresTexCoords ) {
				requiresTexCoords = true;
				break;
			}
		}
	}

	jaCMModel *model = new jaCMModel;
	model->name = name;
	model->hasTexCoords = requiresTexCoords;
	model->node = model->AllocNode();
	model->node->planeType = -1;

	buildPrimitiveNum = model->numPrimitives;
	int numBrushes = ent.brushFirstSide.Num();
	for ( int i = 0; i < numBrushes; i++ ) {
		ConvertBrush( model, ent, i );
		buildPrimitiveNum++;
	}
	model->numPrimitives += buildPrimitiveNum;
	buildPrimitiveNum = model->numPrimitives;
	for ( int i = 0; i < numBrushes; i++ ) {
		ConvertBrushSides( model, ent, i );
		buildPrimitiveNum++;
	}
	for ( int i = 0; i < ent.patches.Num(); i++ ) {
		const jaCMPatch &patch = ent.patches[i];
		if ( patch.material && ( JA_CMMaterial( patch.material )->contents & ETQW_COLLISION_MASK ) ) {
			CreatePatchPolygons( model, patch, i );
		}
		buildPrimitiveNum++;
	}
	for ( int i = 0; i < ent.meshes.Num(); i++ ) {
		LoadRenderModel( model, ent.meshes[i] );
		buildPrimitiveNum++;
	}
	model->numPrimitives += buildPrimitiveNum;

	idList<jaCMModel *> parts;
	if ( models.Num() == 0 && ( model->vertices.Num() > 0xffff || model->edges.Num() > 0x7fff ) ) {
		JA_Printf( "Subdividing %s\n", model->name.c_str() );
		SubdivideModel( parts, model );
		delete model;
	} else {
		parts.Append( model );
	}
	for ( int pi = 0; pi < parts.Num(); pi++ ) {
		jaCMModel *m = parts[pi];
		ClearHash( m->bounds );
		for ( int i = 0; i < m->vertices.Num(); i++ ) {
			vertexHash.Add( VertexHashKey( m->vertices[i] ), i );
		}
		for ( int i = 0; i < m->edges.Num(); i++ ) {
			edgeHash.Add( ( m->edges[i].vertexNum[0] + m->edges[i].vertexNum[1] ) & 0x3fff, i );
		}
		if ( m->polygons.Num() < 16 ) {
			m->node->planeType = -1;
		} else {
			m->node = CreateAxialBSPTree( m, m->node );
		}
		if ( m->vertices.Num() < 1 && m->brushes.Num() == 0 ) {
			delete m;
			continue;
		}
		FinishModel( m );
		models.Append( m );
	}
}

void jaCMBuilder::DuplicatePolygon( jaCMModel *dst, const jaCMModel *src, int pn ) {
	const jaCMPolygon &sp = src->polygons[pn];
	int np = AllocPolygon( dst, sp.numEdges );
	jaCMPolygon &p = dst->polygons[np];
	int firstEdge = p.firstEdge;
	p = sp;
	p.firstEdge = firstEdge;
	texCoordEpsilon = JA_CMMaterial( p.material )->slopTexCoordMod * 0.001f;
	const int *se = src->PolyEdges( sp );
	for ( int i = 0; i < sp.numEdges; i++ ) {
		int e = se[i];
		const jaCMEdge &edge = src->edges[ abs( e ) ];
		int v1 = JA_EdgeStart( edge, e );
		int v2 = JA_EdgeEnd( edge, e );
		idVec2 st1 = src->hasTexCoords ? src->texCoords[v1] : vec2_origin;
		idVec2 st2 = src->hasTexCoords ? src->texCoords[v2] : vec2_origin;
		int n;
		GetEdge( dst, src->vertices[v1], src->vertices[v2], &n, -1, st1, st2 );
		dst->polygonEdges[ firstEdge + i ] = n;
	}
	R_FilterPolygonIntoTree( dst, dst->node, NULL, np );
	dst->contentsAdd.Append( src->contentsAdd[pn] );
	dst->contentsRemove.Append( src->contentsRemove[pn] );
}

static float JA_ShortestDistance( const idBounds &b, const idVec3 &point ) {
	if ( b.ContainsPoint( point ) ) {
		return 0.0f;
	}
	float distance = 0.0f;
	for ( int i = 0; i < 3; i++ ) {
		if ( point[i] < b[0][i] ) {
			float delta = b[0][i] - point[i];
			distance += delta * delta;
		} else if ( point[i] > b[1][i] ) {
			float delta = point[i] - b[1][i];
			distance += delta * delta;
		}
	}
	return idMath::Sqrt( distance );
}

static float JA_PolyCenter( const jaCMPolygon &p, int axis ) {
	return ( (float)p.bounds[0][axis] + (float)p.bounds[1][axis] ) * 0.5f;
}

void jaCMBuilder::SubdivideModel_r( idList<jaCMModel *> &parts, const jaCMModel *src, int start, int end, idList<int> &polys ) {
	if ( end - start < 60001 ) {
		ClearHash( src->bounds );
		jaCMModel *sub = new jaCMModel;
		sub->node = sub->AllocNode();
		sub->node->planeType = -1;
		sub->hasTexCoords = src->hasTexCoords;
		sub->name = va( "%s%d", src->name.c_str(), parts.Num() );
		sub->bounds.Zero();
		for ( int i = start; i < end; i++ ) {
			DuplicatePolygon( sub, src, polys[i] );
		}
		if ( sub->vertices.Num() < 0x10000 && sub->edges.Num() < 0x8000 ) {
			parts.Append( sub );
			return;
		}
		delete sub;
	}
	idBounds b;
	b.Clear();
	for ( int i = start; i < end; i++ ) {
		const jaCMPolygon &p = src->polygons[ polys[i] ];
		b.AddPoint( idVec3( p.bounds[0][0], p.bounds[0][1], p.bounds[0][2] ) );
		b.AddPoint( idVec3( p.bounds[1][0], p.bounds[1][1], p.bounds[1][2] ) );
	}
	float d[3] = { b[1].x - b[0].x, b[1].y - b[0].y, b[1].z - b[0].z };
	int axis = d[0] < d[1] ? 1 : 0;
	if ( d[axis] < d[2] ) {
		axis = 2;
	}
	if ( end - start >= 2 ) {
		struct cmp_t {
			const jaCMModel *m;
			int axis;
			int operator()( int a, int b ) const {
				float ca = JA_PolyCenter( m->polygons[a], axis );
				float cb = JA_PolyCenter( m->polygons[b], axis );
				return ca < cb ? -1 : ( ca > cb ? 1 : 0 );
			}
		} cmp = { src, axis };
		JA_MsvcQsortInts( polys.Ptr() + start, end - start, cmp );
	}
	int mid = ( start + end ) / 2;
	SubdivideModel_r( parts, src, start, mid, polys );
	SubdivideModel_r( parts, src, mid, end, polys );
}

void jaCMBuilder::SubdivideModel( idList<jaCMModel *> &parts, jaCMModel *src ) {
	idList<int> polys;
	polys.SetNum( src->polygons.Num() );
	for ( int i = 0; i < polys.Num(); i++ ) {
		polys[i] = i;
	}
	SubdivideModel_r( parts, src, 0, polys.Num(), polys );
	for ( int bi = 0; bi < src->brushes.Num(); bi++ ) {
		const jaCMBrush &b = src->brushes[bi];
		idVec3 center( ( (float)b.bounds[0][0] + (float)b.bounds[1][0] ) * 0.5f, ( (float)b.bounds[0][1] + (float)b.bounds[1][1] ) * 0.5f,
			( (float)b.bounds[0][2] + (float)b.bounds[1][2] ) * 0.5f );
		int best = -1;
		int bestDist = 0;
		for ( int i = 0; i < parts.Num(); i++ ) {
			float dist = JA_ShortestDistance( parts[i]->bounds, center );
			bool take = false;
			if ( dist < (float)bestDist || best == -1 ) {
				take = true;
			} else if ( dist < 0.0001f ) {
				const idBounds &a = parts[i]->bounds, &c = parts[best]->bounds;
				float ax = a[1].x - a[0].x, ay = a[1].y - a[0].y, az = a[1].z - a[0].z;
				float cx = c[1].x - c[0].x, cy = c[1].y - c[0].y, cz = c[1].z - c[0].z;
				if ( ( ay * az + ay * ax + az * ax ) * 2.0f < ( cy * cz + cy * cx + cz * cx ) * 2.0f ) {
					take = true;
				}
			}
			if ( take ) {
				best = i;
				bestDist = (int)dist;
			}
		}
		if ( best < 0 ) {
			continue;
		}
		jaCMModel *dst = parts[best];
		int nb = AllocBrush( dst, b.numPlanes );
		jaCMBrush &db = dst->brushes[nb];
		int firstPlane = db.firstPlane;
		db = b;
		db.firstPlane = firstPlane;
		for ( int j = 0; j < b.numPlanes; j++ ) {
			dst->brushPlanes[ firstPlane + j ] = src->brushPlanes[ b.firstPlane + j ];
		}
		AddBrushToNode( dst, dst->node, nb );
	}
}

static idStr JA_CMFloat( float f ) {
	idStr s = JA_FormatFixed( f, 10 );
	if ( s.Find( '.' ) >= 0 ) {
		s.StripTrailing( '0' );
		s.StripTrailing( '.' );
	}
	return s;
}

static void JA_CollectPolygons_r( const jaCMNode *node, idList<int> &polygons, idList<bool> &seen ) {
	while ( 1 ) {
		for ( const jaCMPolygonRef *pref = node->polygons; pref; pref = pref->next ) {
			if ( !seen[ pref->polygonNum ] ) {
				seen[ pref->polygonNum ] = true;
				polygons.Append( pref->polygonNum );
			}
		}
		if ( node->planeType == -1 ) {
			return;
		}
		JA_CollectPolygons_r( node->children[0], polygons, seen );
		node = node->children[1];
	}
}

static void JA_CollectBrushes_r( const jaCMModel *model, const jaCMNode *node, idList<int> &brushes, idList<bool> &seen ) {
	while ( 1 ) {
		for ( const jaCMBrushRef *bref = node->brushes; bref; bref = bref->next ) {
			if ( ( model->brushes[ bref->brushNum ].contents & ~3 ) && !seen[ bref->brushNum ] ) {
				seen[ bref->brushNum ] = true;
				brushes.Append( bref->brushNum );
			}
		}
		if ( node->planeType == -1 ) {
			return;
		}
		JA_CollectBrushes_r( model, node->children[0], brushes, seen );
		node = node->children[1];
	}
}

static void JA_WriteNodesText_r( std::string &out, const jaCMNode *node ) {
	out += va( "\t( %d %s )\n", node->planeType, JA_CMFloat( node->planeDist ).c_str() );
	while ( node->planeType != -1 ) {
		JA_WriteNodesText_r( out, node->children[0] );
		node = node->children[1];
		out += va( "\t( %d %s )\n", node->planeType, JA_CMFloat( node->planeDist ).c_str() );
	}
}

static void JA_WriteText( std::string &out, const jaCMModel *model ) {
	out += va( "collisionModel \"%s\" %d {\n", model->name.c_str(), model->numPrimitives );
	out += va( "\tvertices { /* numVertices = */ %d\n", model->vertices.Num() );
	for ( int i = 0; i < model->vertices.Num(); i++ ) {
		const idVec3 &v = model->vertices[i];
		out += va( "\t/* %d */ ( %s %s %s )\n", i, JA_CMFloat( v.x ).c_str(), JA_CMFloat( v.y ).c_str(), JA_CMFloat( v.z ).c_str() );
	}
	out += "\t}\n";
	out += va( "\tedges { /* numEdges = */ %d\n", model->edges.Num() );
	for ( int i = 0; i < model->edges.Num(); i++ ) {
		const jaCMEdge &e = model->edges[i];
		out += va( "\t/* %d */ ( %d %d ) %d %d\n", i, e.vertexNum[0], e.vertexNum[1], e.internal, e.numUsers );
	}
	out += "\t}\n";
	out += "\tnodes {\n";
	JA_WriteNodesText_r( out, model->node );
	out += "\t}\n";
	idList<int> polygons;
	idList<bool> seen;
	seen.SetNum( model->polygons.Num() );
	memset( seen.Ptr(), 0, seen.Num() * sizeof( bool ) );
	JA_CollectPolygons_r( model->node, polygons, seen );
	out += va( "\tpolygons /* numPolygons = */ %d /* numPolygonEdges = */ %d {\n", model->polygons.Num(), model->polygonEdges.Num() );
	for ( int i = 0; i < polygons.Num(); i++ ) {
		const jaCMPolygon &p = model->polygons[ polygons[i] ];
		out += va( "\t%d (", p.numEdges );
		const int *e = model->PolyEdges( p );
		for ( int j = 0; j < p.numEdges; j++ ) {
			out += va( " %d", e[j] );
		}
		out += va( " ) ( %s %s %s ) %s", JA_CMFloat( p.plane[0] ).c_str(), JA_CMFloat( p.plane[1] ).c_str(), JA_CMFloat( p.plane[2] ).c_str(), JA_CMFloat( -p.plane[3] ).c_str() );
		out += va( " ( %s %s %s )", JA_CMFloat( p.bounds[0][0] ).c_str(), JA_CMFloat( p.bounds[0][1] ).c_str(), JA_CMFloat( p.bounds[0][2] ).c_str() );
		out += va( " ( %s %s %s )", JA_CMFloat( p.bounds[1][0] ).c_str(), JA_CMFloat( p.bounds[1][1] ).c_str(), JA_CMFloat( p.bounds[1][2] ).c_str() );
		out += va( " \"%s\"", p.material->GetName() );
		out += va( " %i", model->contentsAdd[ polygons[i] ] );
		out += va( " %i", model->contentsRemove[ polygons[i] ] );
		out += va( " %s %s %s %s", JA_CMFloat( p.texAxis[0][0] ).c_str(), JA_CMFloat( p.texAxis[0][1] ).c_str(), JA_CMFloat( p.texAxis[1][0] ).c_str(), JA_CMFloat( p.texAxis[1][1] ).c_str() );
		out += va( " %d %d\n", p.texOffset[0], p.texOffset[1] );
	}
	out += "\t}\n";
	idList<int> brushes;
	idList<bool> bseen;
	bseen.SetNum( model->brushes.Num() );
	memset( bseen.Ptr(), 0, bseen.Num() * sizeof( bool ) );
	JA_CollectBrushes_r( model, model->node, brushes, bseen );
	out += va( "\tbrushes /* numBrushes = */ %d /* numBrushPlanes = */ %d {\n", model->brushes.Num(), model->brushPlanes.Num() );
	for ( int i = 0; i < brushes.Num(); i++ ) {
		const jaCMBrush &b = model->brushes[ brushes[i] ];
		out += va( "\t%d {\n", b.numPlanes );
		for ( int j = 0; j < b.numPlanes; j++ ) {
			const idPlane &pl = model->brushPlanes[ b.firstPlane + j ];
			out += va( "\t\t( %s %s %s ) %s\n", JA_CMFloat( pl[0] ).c_str(), JA_CMFloat( pl[1] ).c_str(), JA_CMFloat( pl[2] ).c_str(), JA_CMFloat( -pl[3] ).c_str() );
		}
		out += va( "\t} ( %s %s %s )", JA_CMFloat( b.bounds[0][0] ).c_str(), JA_CMFloat( b.bounds[0][1] ).c_str(), JA_CMFloat( b.bounds[0][2] ).c_str() );
		out += va( " ( %s %s %s )", JA_CMFloat( b.bounds[1][0] ).c_str(), JA_CMFloat( b.bounds[1][1] ).c_str(), JA_CMFloat( b.bounds[1][2] ).c_str() );
		out += va( " \"%s\"", JA_StringFromContents( b.contents ) );
		out += " 0\n";
	}
	out += "\t}\n";
	out += "}\n";
}

class jaBinWriter {
public:
	std::vector<byte> data;
	void			Raw( const void *p, int n ) { const byte *b = (const byte *)p; data.insert( data.end(), b, b + n ); }
	void			Int( int v ) { v = LittleInt( v ); Raw( &v, 4 ); }
	void			Short( short v ) { v = LittleShort( v ); Raw( &v, 2 ); }
	void			Float( float v ) {
		unsigned int bits;
		memcpy( &bits, &v, 4 );
		if ( ( v > -1.1920928955078125e-07f && v < 1.1920928955078125e-07f ) || ( bits & 0x7f800000 ) == 0x7f800000 ) {
			v = 0.0f;
		}
		v = LittleFloat( v );
		Raw( &v, 4 );
	}
	void			RawFloat( float v ) { v = LittleFloat( v ); Raw( &v, 4 ); }
	void			String( const char *s ) { int n = strlen( s ); Int( n ); Raw( s, n ); }
};

static void JA_WriteNodesBinary_r( jaBinWriter &out, const jaCMNode *node ) {
	out.Int( node->planeType );
	out.Float( node->planeDist );
	while ( node->planeType != -1 ) {
		JA_WriteNodesBinary_r( out, node->children[0] );
		node = node->children[1];
		out.Int( node->planeType );
		out.Float( node->planeDist );
	}
}

static void JA_WriteBinary( jaBinWriter &out, const jaCMModel *model ) {
	out.String( model->name );
	out.Int( model->numPrimitives );
	out.Int( model->vertices.Num() );
	for ( int i = 0; i < model->vertices.Num(); i++ ) {
		out.RawFloat( model->vertices[i].x );
		out.RawFloat( model->vertices[i].y );
		out.RawFloat( model->vertices[i].z );
	}
	out.Int( model->edges.Num() );
	for ( int i = 0; i < model->edges.Num(); i++ ) {
		const jaCMEdge &e = model->edges[i];
		out.Short( e.vertexNum[0] );
		out.Short( e.vertexNum[1] );
		out.Short( e.internal );
		out.Short( e.numUsers );
	}
	JA_WriteNodesBinary_r( out, model->node );
	idList<const idMaterial *> materials;
	for ( int i = 0; i < model->polygons.Num(); i++ ) {
		materials.AddUnique( model->polygons[i].material );
	}
	out.Int( materials.Num() );
	for ( int i = 0; i < materials.Num(); i++ ) {
		out.String( materials[i]->GetName() );
	}
	idList<int> polygons;
	idList<bool> seen;
	seen.SetNum( model->polygons.Num() );
	memset( seen.Ptr(), 0, seen.Num() * sizeof( bool ) );
	JA_CollectPolygons_r( model->node, polygons, seen );
	out.Int( model->polygons.Num() );
	out.Int( model->polygonEdges.Num() );
	for ( int i = 0; i < polygons.Num(); i++ ) {
		const jaCMPolygon &p = model->polygons[ polygons[i] ];
		out.Short( p.numEdges );
		const int *e = model->PolyEdges( p );
		for ( int j = 0; j < p.numEdges; j++ ) {
			out.Short( e[j] );
		}
		out.RawFloat( p.plane[0] );
		out.RawFloat( p.plane[1] );
		out.RawFloat( p.plane[2] );
		out.RawFloat( p.plane[3] );
		for ( int j = 0; j < 2; j++ ) {
			for ( int k = 0; k < 3; k++ ) {
				out.Short( p.bounds[j][k] );
			}
		}
		out.Int( materials.FindIndex( p.material ) );
		out.Int( model->contentsAdd[ polygons[i] ] );
		out.Int( model->contentsRemove[ polygons[i] ] );
		out.Float( p.texAxis[0][0] );
		out.Float( p.texAxis[0][1] );
		out.Float( p.texAxis[1][0] );
		out.Float( p.texAxis[1][1] );
		out.Short( p.texOffset[0] );
		out.Short( p.texOffset[1] );
	}
	out.Short( -1 );
	idList<int> brushes;
	idList<bool> bseen;
	bseen.SetNum( model->brushes.Num() );
	memset( bseen.Ptr(), 0, bseen.Num() * sizeof( bool ) );
	JA_CollectBrushes_r( model, model->node, brushes, bseen );
	int numPlanes = 0;
	for ( int i = 0; i < brushes.Num(); i++ ) {
		numPlanes += model->brushes[ brushes[i] ].numPlanes;
	}
	out.Int( brushes.Num() );
	out.Int( numPlanes );
	for ( int i = 0; i < brushes.Num(); i++ ) {
		const jaCMBrush &b = model->brushes[ brushes[i] ];
		out.Int( b.numPlanes );
		for ( int j = 0; j < b.numPlanes; j++ ) {
			const idPlane &pl = model->brushPlanes[ b.firstPlane + j ];
			out.RawFloat( pl[0] );
			out.RawFloat( pl[1] );
			out.RawFloat( pl[2] );
			out.RawFloat( pl[3] );
		}
		for ( int j = 0; j < 2; j++ ) {
			for ( int k = 0; k < 3; k++ ) {
				out.Short( b.bounds[j][k] );
			}
		}
		out.String( JA_StringFromContents( b.contents ) );
	}
	out.Int( -1 );
}

bool jaCMBuilder::Write( const char *fileBase ) {
	std::string text;
	text.reserve( 1 << 20 );
	text += "CM \"2.70\"\n";
	text += "0\n";
	for ( int i = 0; i < models.Num(); i++ ) {
		JA_WriteText( text, models[i] );
	}
	idStr name = fileBase;
	name.SetFileExtension( "cm" );
	JA_Printf( "writing %s\n", name.c_str() );
	bool ok = fileSystem->WriteFile( name, text.c_str(), (int)text.size() ) >= 0;

	jaBinWriter bin;
	bin.String( "CM" );
	bin.String( "2.70" );
	bin.Int( models.Num() );
	for ( int i = 0; i < models.Num(); i++ ) {
		JA_WriteBinary( bin, models[i] );
	}
	name.SetFileExtension( "cmb" );
	JA_Printf( "writing %s\n", name.c_str() );
	ok &= fileSystem->WriteFile( name, bin.data.data(), (int)bin.data.size() ) >= 0;
	return ok;
}

bool JA_CompileCollision( const char *fileBase, const idList<jaCMEntity *> &entities, const idList<jaCMProcNode> &procNodes ) {
	jaCMBuilder builder;
	builder.procNodes = procNodes;
	for ( int i = 0; i < entities.Num(); i++ ) {
		builder.CollisionModelForMapEntity( *entities[i] );
	}
	builder.procNodes.Clear();
	bool ok = builder.Write( fileBase );
	int numVerts = 0, numEdges = 0, numPolys = 0, numBrushes = 0;
	for ( int i = 0; i < builder.models.Num(); i++ ) {
		numVerts += builder.models[i]->vertices.Num();
		numEdges += builder.models[i]->edges.Num();
		numPolys += builder.models[i]->polygons.Num();
		numBrushes += builder.models[i]->brushes.Num();
	}
	JA_Printf( "collision data:\n%6i models\n%6i vertices\n%6i edges\n%6i polygons\n%6i brushes\n", builder.models.Num(), numVerts, numEdges, numPolys, numBrushes );
	jaCMMaterials.DeleteContents( true );
	return ok;
}
