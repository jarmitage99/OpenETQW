#include "tools/ja/ja_common.h"
#include "tools/ja/ja_world.h"
#include "tools/ja/ja_procb.h"
#include "tools/ja/ja_entities.h"

void JA_CompileWorld_f( const idCmdArgs &args ) {
	jaOptions opts;
	opts.Parse( args );
	if ( !opts.positional.Num() ) {
		common->Printf( "usage: jaCompileWorld [options] maps/name.world\n" );
		return;
	}
	JA_ResetWarnings();
	int start = Sys_Milliseconds();

	idStr path = opts.positional[0];
	path.BackSlashesToSlashes();
	if ( path.Icmpn( "maps/", 5 ) ) {
		path = "maps/" + path;
	}
	path.SetFileExtension( "world" );
	idStr mapBase = path;
	mapBase.StripFileExtension();

	JA_Printf( "--- jaCompileWorld %s ---\n", path.c_str() );
	jaWorld world;
	if ( !world.Load( path ) ) {
		return;
	}
	int brushes = 0, patches = 0;
	for ( int i = 0; i < world.entities.Num(); i++ ) {
		for ( int j = 0; j < world.entities[i]->primitives.Num(); j++ ) {
			if ( world.entities[i]->primitives[j]->patch ) {
				patches++;
			} else {
				brushes++;
			}
		}
	}
	JA_Printf( "%5d brushes\n%5d patches\n%5d entities\n%5d references\n%5d terrain files\n",
		brushes, patches, world.entities.Num(), world.references.Num(), world.terrainFiles.Num() );

	jaEntityCompiler ents;
	ents.fullCompile = !opts.Has( "entitiesOnly" );
	if ( !ents.Compile( path ) ) {
		JA_Warning( "ja: couldn't compile the entities of %s", path.c_str() );
		return;
	}
	ents.Write( mapBase );

	if ( !opts.Has( "entitiesOnly" ) ) {
		idStr terrainModel;
		if ( world.terrainFiles.Num() ) {
			jaDocument sft;
			if ( sft.LoadFile( mapBase + ".sft" ) ) {
				for ( int i = 0; i < sft.root.block.Num(); i++ ) {
					const jaStatement *s = sft.root.block[i];
					if ( !s->NumTokens() && s->hasBlock ) {
						terrainModel = s->GetString( "model" );
						break;
					}
				}
			}
		}
		jaCompileOptions co;
		co.noFlood = opts.Has( "noFlood" );
		co.noCurves = opts.Has( "noCurves" );
		co.verbose = opts.Has( "v" );
		co.noCM = opts.Has( "noCM" );
		if ( !JA_CompileProcb( world, mapBase, terrainModel, co, &ents ) ) {
			JA_Printf( "--- jaCompileWorld FAILED in %d ms, %d warnings ---\n", Sys_Milliseconds() - start, JA_NumWarnings() );
			return;
		}
	}

	JA_Printf( "--- jaCompileWorld done in %d ms, %d warnings ---\n", Sys_Milliseconds() - start, JA_NumWarnings() );
}
