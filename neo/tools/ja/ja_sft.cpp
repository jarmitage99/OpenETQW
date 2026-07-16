#include "tools/ja/ja_sft.h"

static const char *jaImageSlotNames[JA_IMG_COUNT] = {
	"heightmap", "diffuse", "local", "distribution", "distributionPattern", "globalMask", "projectionPattern"
};

static void JA_ReadLayer( const jaStatement *b, jaSftLayer &l ) {
	l.alpha = 1.0f;
	l.color.Set( 1, 1, 1 );
	l.texScale.Set( 1, 1 );
	l.rampWidth = 1.0f;
	l.rotation = 0.0f;
	l.maskRotation = 0.0f;
	l.rotationCenter.Set( 0.5f, 0.5f );
	l.surfaceTypeThreshold = 0.5f;
	l.distributionPatternTexScale.Set( 1, 1 );
	l.distributionPatternRotation = 0.0f;
	l.blendParms.Zero();
	l.detailTextureType = 0;
	l.propagateDistribution = false;
	l.inverseAlpha = false;
	l.clamp = false;
	if ( !b ) {
		return;
	}
	for ( int i = 0; i < b->block.Num(); i++ ) {
		const jaStatement *s = b->block[i];
		if ( s->NumTokens() >= 3 && !idStr::Icmp( s->Token( 1 ), "image" ) ) {
			for ( int k = 0; k < JA_IMG_COUNT; k++ ) {
				if ( !idStr::Icmp( s->Token( 0 ), jaImageSlotNames[k] ) ) {
					jaSftImage &img = l.images[k];
					img.type = s->Token( 2 );
					for ( int j = 0; j < s->block.Num(); j++ ) {
						const jaStatement *p = s->block[j];
						if ( !p->NumTokens() ) {
							continue;
						}
						idStr v;
						for ( int t = 1; t < p->NumTokens(); t++ ) {
							if ( p->tokens[t] == "(" || p->tokens[t] == ")" ) {
								continue;
							}
							if ( v.Length() ) {
								v += " ";
							}
							v += p->tokens[t];
						}
						if ( !idStr::Icmp( p->Token( 0 ), "name" ) ) {
							img.name = v.Icmp( "<none>" ) ? v : "";
						} else {
							img.props.Set( p->Token( 0 ), v );
						}
					}
				}
			}
		}
	}
	l.alpha = b->GetFloat( "alpha", 1.0f );
	b->GetVec( "color", l.color.ToFloatPtr(), 3 );
	b->GetVec( "texScale", l.texScale.ToFloatPtr(), 2 );
	l.rampWidth = b->GetFloat( "rampWidth", 1.0f );
	l.rotation = b->GetFloat( "rotation", 0.0f );
	l.maskRotation = b->GetFloat( "maskRotation", 0.0f );
	b->GetVec( "rotationCenter", l.rotationCenter.ToFloatPtr(), 2 );
	l.surfaceType = b->GetString( "surfaceType" );
	l.surfaceTypeThreshold = b->GetFloat( "surfaceTypeThreshold", 0.5f );
	b->GetVec( "distributionPatternTexScale", l.distributionPatternTexScale.ToFloatPtr(), 2 );
	l.distributionPatternRotation = b->GetFloat( "distributionPatternRotation", 0.0f );
	l.blend = b->GetString( "blend" );
	b->GetVec( "blendParms", l.blendParms.ToFloatPtr(), 4 );
	l.detailTextureType = b->GetInt( "detailTextureType", 0 );
	l.propagateDistribution = b->Find( "propagateDistribution" ) != NULL;
	l.inverseAlpha = b->Find( "inverseAlpha" ) != NULL;
	l.clamp = b->Find( "clamp" ) != NULL;
}

static jaSftNode *JA_ReadNode( const jaStatement *s ) {
	jaSftNode *n = new jaSftNode;
	n->name = s->Token( 1 );
	n->visible = s->GetInt( "visible", 1 ) != 0;
	const jaStatement *r = s->Find( "renderer" );
	if ( r ) {
		n->renderer = r->Token( 1 );
		const jaStatement *first = NULL;
		for ( int i = 0; i < r->block.Num(); i++ ) {
			if ( !r->block[i]->NumTokens() && r->block[i]->hasBlock ) {
				if ( !first ) {
					first = r->block[i];
				} else if ( !n->extra ) {
					n->extra = r->block[i];
				}
			}
		}
		JA_ReadLayer( first, n->layer );
	} else {
		JA_ReadLayer( NULL, n->layer );
	}
	for ( int i = 0; i < s->block.Num(); i++ ) {
		if ( s->block[i]->Is( "sdNode" ) ) {
			jaSftNode *child = JA_ReadNode( s->block[i] );
			child->parent = n;
			n->children.Append( child );
		}
	}
	return n;
}

bool jaSurfaceTree::Load( const char *path ) {
	if ( !document.LoadFile( path ) ) {
		return false;
	}
	overlayImageAlpha = 0.0f;
	for ( int i = 0; i < document.root.block.Num(); i++ ) {
		const jaStatement *s = document.root.block[i];
		if ( s->Is( "version" ) ) {
			version = atoi( s->Token( 1 ) );
		} else if ( !s->NumTokens() && s->hasBlock ) {
			model = s->GetString( "model" );
			stModel = s->GetString( "stmodel" );
			overlayImage = s->GetString( "overlayImage" );
			overlayImageAlpha = s->GetFloat( "overlayImageAlpha" );
			for ( int k = 0; k < 4; k++ ) {
				detailTextures[k] = s->GetString( va( "detailTexture%d", k ) );
			}
		} else if ( s->Is( "sdRootNode" ) ) {
			root = JA_ReadNode( s );
		}
	}
	if ( version != 5 ) {
		JA_Warning( "ja: %s: surface tree version %d (5 expected)", path, version );
	}
	return root != NULL;
}
