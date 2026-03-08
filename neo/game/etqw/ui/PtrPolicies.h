#ifndef __ETQW_UI_PTRPOLICIES_H__
#define __ETQW_UI_PTRPOLICIES_H__

template< class T >
class sdNULLPtrCheck {
public:
	typedef T* Pointer;
	static void Check( const Pointer p ) {
		assert( p != NULL && "NULL pointer dereferenced!" );
	}
};

template< class T >
class sdNoPtrCheck {
public:
	typedef T* Pointer;
	static void Check( const Pointer p ) {}
};

template< class T >
class sdDefaultCleanupPolicy {
public:
	typedef T* Pointer;

	static void Free( Pointer p ) {
		delete p;
	}
};

template< class T >
class sdWeakCleanupPolicy {
public:
	typedef T* Pointer;

	static void Free( Pointer p ) {
	}
};

template< class T >
class sdArrayCleanupPolicy {
public:
	typedef T* Pointer;

	static void Free( Pointer p ) {
		delete [] p;
	}
};

template< class T >
class sdAlignedMemCleanupPolicy {
public:
	typedef T* Pointer;

	static void Free( Pointer p ) {
		Mem_FreeAligned( p );
	}
};

#endif
