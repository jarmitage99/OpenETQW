#ifndef __ETQW_UI_AUTOPTR_H__
#define __ETQW_UI_AUTOPTR_H__

#ifdef _DEBUG
template< class T, class CleanupPolicy = sdDefaultCleanupPolicy< T >, class CheckingPolicy = sdNULLPtrCheck< T > >
#else
template< class T, class CleanupPolicy = sdDefaultCleanupPolicy< T >, class CheckingPolicy = sdNoPtrCheck< T > >
#endif
class sdAutoPtr {
public:
	typedef CleanupPolicy cleanupPolicy;
	typedef CheckingPolicy checkingPolicy;

	explicit sdAutoPtr( T* p = NULL ) :
		Pointee ( p )
#ifdef _DEBUG
		,size( 0 )
#endif
									{ ; }
	~sdAutoPtr()					{ cleanupPolicy::Free( Pointee ); }

	sdAutoPtr( sdAutoPtr< T, CleanupPolicy, CheckingPolicy >& rhs ) {
		Pointee = rhs.Release();
#ifdef _DEBUG
		size = rhs.size;
#endif
	}

	sdAutoPtr< T, CleanupPolicy, CheckingPolicy >& operator=( sdAutoPtr< T, CleanupPolicy, CheckingPolicy >& rhs ) {
		if ( &rhs != this ) {
#ifdef _DEBUG
			Reset( rhs.Release(), rhs.size );
#else
			Reset( rhs.Release() );
#endif
		}

		return (*this);
	}

	T&			operator[]( size_t index )			{
					checkingPolicy::Check( Pointee );
#ifdef _DEBUG
					if( size != 0 && ( index >= size ) ) {
						idLib::Error( "Index '%u' out of range '%u'", index, size );
					}
#endif
					return Get()[ index ];
				}
	const T&	operator[]( size_t index ) const	{
					checkingPolicy::Check( Pointee );
#ifdef _DEBUG
					if( size != 0 && ( index >= size ) ) {
						idLib::Error( "Index '%u' out of range '%u'", index, size );
					}
#endif
					return Get()[ index ];
				}

	bool		IsValid() const			{ return Pointee != NULL; }

	T*			operator->()			{ checkingPolicy::Check( Pointee ); return Get(); }
	const T*	operator->() const		{ checkingPolicy::Check( Pointee ); return Get(); }
	T&			operator*()				{ checkingPolicy::Check( Pointee ); return *Get(); }
	const T&	operator*() const		{ checkingPolicy::Check( Pointee ); return *Get(); }
	T*			Get()					{ return Pointee; }
	const T*	Get() const				{ return Pointee; }

	T*	Release() {
		T* tmp = Pointee;
		Pointee = NULL;
		return tmp;
	}

#ifdef _DEBUG
	void Reset( T* p = NULL, size_t size = 0 ) {
		this->size = size;
#else
	void Reset( T* p = NULL ) {
#endif
		if( p != Pointee ) {
			cleanupPolicy::Free( Pointee );
		}

		Pointee = p;
	}

	template< class U >
#ifdef _DEBUG
		void Reset( U* p = NULL, size_t size = 0 ) {
			this->size = size;
#else
		void Reset( U* p = NULL ) {
#endif
		if( p != Pointee ) {
			cleanupPolicy::Free( Pointee );
		}

		Pointee = p;
	}

private:
	T* Pointee;
#ifdef _DEBUG
	size_t size;
#endif
};

#endif
