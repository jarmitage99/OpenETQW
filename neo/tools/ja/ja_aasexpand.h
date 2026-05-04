#ifndef __JA_AASEXPAND_H__
#define __JA_AASEXPAND_H__

#include "tools/ja/ja_aassurf.h"

struct jaAASGridEntry {
	jaAASSurface *	surf;
	int				listIndex;
	int				firstLink;
	int				stamp;
};

struct jaAASGridLink {
	int				entry;
	int				next;
	int				prev;
	int				nextOfEntry;
};

template< class type >
class jaAASBlockPool {
public:
	idList<type>	items;
	idList<int>		freeList;

	int				Alloc() {
						if ( freeList.Num() == 0 ) {
							int base = items.Num();
							JA_AASListSetNum( items, base + 1024 );
							for ( int i = 0; i < 1024; i++ ) {
								freeList.Append( base + i );
							}
						}
						int n = freeList[freeList.Num() - 1];
						freeList.SetNum( freeList.Num() - 1, false );
						return n;
					}
	void			Free( int n ) {
						freeList.Append( n );
					}
};

class jaAASGrid {
public:
	float			bounds[6];
	float			cellSize[3];
	float			invCellSize[3];
	int				dims[3];
	int				numCells;
	idList<int>		surfaces;
	int				stamp;
	jaAASBlockPool<jaAASGridEntry> entries;
	jaAASBlockPool<jaAASGridLink> links;

	void			Init( const float b[6], float avg );
	int				CellLink( int x, int y, int z ) const { return ( x * dims[1] + y ) * dims[2] + z; }
	jaAASGridEntry &Entry( int e ) { return entries.items[e]; }
	jaAASGridLink &	Link( int l ) { return links.items[l]; }
	int				Add( jaAASSurface *s );
	void			Remove( int e );
};

struct jaAASGridIter {
	int				fwd;
	int				back;
	int				nextLink;

	void			Start( jaAASGrid &grid, int entry );
	int				Next( jaAASGrid &grid, int self, int stamp );
};

bool	JA_AASReadCellSurf( const char *path, idList<jaAASSurface *> &surfaces );
bool	JA_AASBoundsOverlap( const jaAASSurface &a, const jaAASSurface &b, float epsilon );
void	JA_AASGridToList( jaAASGrid &grid, idList<jaAASSurface *> &surfaces );
void	JA_AASWeldVerts( idList<jaAASSurface *> &surfaces, float epsilon, float snap );
void	JA_AASMergeSurfaces( idList<jaAASSurface *> &surfaces );

#endif
