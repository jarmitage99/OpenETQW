#ifndef __ETQW_UI_POOLALLOCATOR_H__
#define __ETQW_UI_POOLALLOCATOR_H__

extern const char sdPoolAllocator_DefaultIdentifier[];

template< class T, const char* name = sdPoolAllocator_DefaultIdentifier, size_t baseBlockSize = 512 >
class sdPoolAllocator {
public:
	static void PurgeAllocator( void ) {
	}
};

#endif
