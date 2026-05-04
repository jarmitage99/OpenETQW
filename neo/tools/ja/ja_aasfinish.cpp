#include "tools/ja/ja_common.h"
#include "tools/ja/ja_aassurf.h"
#include "tools/ja/ja_aasfix.h"
#include "tools/ja/ja_aasexpand.h"
#include "tools/ja/ja_aasdebug.h"
#include "tools/ja/ja_aaslog.h"

struct jaAASFinishList {
	float			bbox[6];
	float			cellSize;
	idStrList		cells;
};

static bool JA_AASReadFinishList( const char *path, jaAASFinishList &list ) {
	idLexer src( LEXFL_NOSTRINGCONCAT | LEXFL_NOSTRINGESCAPECHARS | LEXFL_ALLOWPATHNAMES );
	if ( !src.LoadFile( path ) ) {
		return false;
	}
	for ( int i = 0; i < 6; i++ ) {
		list.bbox[i] = src.ParseFloat();
	}
	list.cellSize = src.ParseFloat();
	int num = src.ParseInt();
	idToken token;
	for ( int i = 0; i < num; i++ ) {
		if ( !src.ReadToken( &token ) ) {
			return false;
		}
		list.cells.Append( token );
	}
	return true;
}

static void JA_AASStitch( jaAASGrid &grid, float epsilon, float boundsEpsilon ) {
	idList<jaAASSurface *> done;
	while ( grid.surfaces.Num() > 0 ) {
		int ea = grid.surfaces[0];
		jaAASSurface *as = grid.Entry( ea ).surf;
		int stamp = grid.stamp++;
		jaAASGridIter it;
		it.Start( grid, ea );
		while ( 1 ) {
			int eb = it.Next( grid, ea, stamp );
			if ( eb == -1 ) {
				break;
			}
			jaAASSurface *bs = grid.Entry( eb ).surf;
			if ( JA_AASBoundsOverlap( *as, *bs, boundsEpsilon ) ) {
				as->FixTJunctions( *bs, 8, 4, epsilon );
			}
		}
		grid.Remove( ea );
		done.Append( as );
	}
	for ( int i = 0; i < done.Num(); i++ ) {
		grid.Add( done[i] );
	}
}

static void JA_AASDebugColors( jaAASSurface *s ) {
	for ( int v = 0; v < s->verts.Num(); v++ ) {
		int c = (int)( s->verts[v].xyz[0] * 2.0f );
		s->verts[v].flags |= ( 255 - c % 255 ) << 16;
	}
}

static bool JA_AASFinish( const char *dir ) {
	JA_AASLog( "Finalizing Surface...\n" );
	jaAASFinishList list;
	if ( !JA_AASReadFinishList( va( "%s/aas_cspace_finish.txt", dir ), list ) ) {
		JA_Warning( "ja: couldn't read %s/aas_cspace_finish.txt", dir );
		return false;
	}
	JA_AASResetSurfacePool();
	JA_AASLog( "Reading Cell Surfaces...\n" );
	idList<jaAASSurface *> surfaces;
	for ( int i = 0; i < list.cells.Num(); i++ ) {
		idStr path = list.cells[i];
		path.SetFileExtension( "cellsurf" );
		if ( !JA_AASReadCellSurf( path, surfaces ) ) {
			JA_Warning( "ja: couldn't read %s", path.c_str() );
			surfaces.DeleteContents( true );
			return false;
		}
	}
	JA_AASLog( "%6d grid cells\n", list.cells.Num() );
	float bounds[6] = { 1e30f, 1e30f, 1e30f, -1e30f, -1e30f, -1e30f };
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		jaAASSurface *s = surfaces[i];
		if ( !s->boundsValid ) {
			s->CalcBounds();
		}
		for ( int k = 0; k < 3; k++ ) {
			if ( s->bounds[k] <= bounds[k] ) {
				bounds[k] = s->bounds[k];
			}
			if ( bounds[k + 3] <= s->bounds[k + 3] ) {
				bounds[k + 3] = s->bounds[k + 3];
			}
		}
	}
	jaAASGrid grid;
	grid.Init( bounds, list.cellSize );
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		grid.Add( surfaces[i] );
	}
	JA_AASLog( "Stitching Cell Surfaces...\n" );
	JA_AASStitch( grid, 0.25f, 1.0f );
	JA_AASGridToList( grid, surfaces );
	JA_AASLog( "Welding Cell Surfaces...\n" );
	JA_AASWeldVerts( surfaces, 0.25f, 0.01f );
	JA_AASLog( "Creating Single Surface...\n" );
	JA_AASMergeSurfaces( surfaces );
	JA_AASLog( "Fixing Two-Manifold...\n" );
	jaAASFixer fixer;
	int stats[AASFIX_NUM_STATS];
	fixer.Fix( surfaces[0], stats );
	JA_AASLog( "-------------------\n" );
	JA_AASLog( "removed %d duplicate triangles\n", stats[AASFIX_DUPLICATES] );
	JA_AASLog( "removed %d dangling triangles\n", stats[AASFIX_DANGLING] );
	JA_AASLog( "removed %d sliver triangles\n", stats[AASFIX_SLIVERS] );
	JA_AASLog( "removed %d dangling islands\n", stats[AASFIX_ISLANDS] );
	JA_AASLog( "patched %d holes\n", stats[AASFIX_HOLES] );
	JA_AASLog( "collapsed %d non-two-manifold edges\n", stats[AASFIX_NONMANIFOLD] );
	JA_AASLog( "collapsed %d crevice edges\n", stats[AASFIX_FOLDS] );
	JA_AASLog( "removed %d planar vertices\n", stats[AASFIX_PLANAR_VERTS] );
	JA_AASLog( "removed %d planar triangles\n", stats[AASFIX_PLANAR_TRIS] );
	JA_AASLog( "optimized %d quads\n", stats[AASFIX_QUADS] );
	JA_AASLog( "-------------------\n" );
	JA_AASLog( "%d triangles\n", stats[AASFIX_NUM_TRIS] );
	JA_AASLog( "Writing Surface...\n" );
	JA_AASDebugColors( surfaces[0] );
	idStr out = va( "%s/aas_cspace.bspsurf", dir );
	idFile *f = fileSystem->OpenFileWrite( out );
	if ( !f ) {
		JA_Warning( "ja: couldn't write %s", out.c_str() );
		surfaces.DeleteContents( true );
		return false;
	}
	surfaces[0]->Write( f );
	fileSystem->CloseFile( f );
	JA_AASLog( "written '%s'\n", out.c_str() );
	JA_AASLog( "Writing Render Model...\n" );
	JA_AASWriteDebugModel( dir, "debug_cspace", "textures/concrete/concrete03", *surfaces[0] );
	JA_AASLogWrite( dir, "finish" );
	surfaces.DeleteContents( true );
	return true;
}

void JA_AASFinish_f( const idCmdArgs &args ) {
	jaOptions opts;
	opts.Parse( args );
	if ( opts.positional.Num() != 1 ) {
		common->Printf( "usage: jaAASFinish generated/aas2/maps/NAME/aas_TYPE\n" );
		return;
	}
	JA_ResetWarnings();
	JA_Printf( "--- jaAASFinish ---\n" );
	int start = Sys_Milliseconds();
	idStr dir = opts.positional[0];
	dir.BackSlashesToSlashes();
	dir.StripTrailing( '/' );
	JA_AASLog( "Finishing C-Space Surface...\n" );
	if ( !JA_AASFinish( dir ) ) {
		JA_Printf( "--- jaAASFinish FAILED ---\n" );
		return;
	}
	JA_AASLog( "... %1.1f seconds\n", JA_AASSeconds( start ) );
	JA_Printf( "--- jaAASFinish done in %d ms ---\n", Sys_Milliseconds() - start );
}
