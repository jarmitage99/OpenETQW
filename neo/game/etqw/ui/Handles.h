#ifndef __ETQW_UI_HANDLES_H__
#define __ETQW_UI_HANDLES_H__

#include "etqw/ui/Handle.h"

template< class T >
class sdHandles {
public:
	typedef sdUtility::sdHandle< int, -1 > handle_t;

	handle_t			Acquire();
	void				Release( handle_t& handle );
	T&					operator[]( const handle_t& handle );
	const T&			operator[]( const handle_t& handle ) const;

	handle_t			GetFirst() const;
	handle_t			GetNext( const handle_t& handle ) const;

	void				SetGranularity( int newGranularity );

	int					Num() const;
	bool				IsValid( const handle_t& handle ) const;

	void				DeleteContents();

	void				Swap( sdHandles& rhs );

private:
	idList< T >			items;
};

template< class T >
typename sdHandles< T >::handle_t sdHandles< T >::Acquire() {
	for( int i = 0; i < items.Num(); i++ ) {
		if( items[ i ] == NULL ) {
			return handle_t( i );
		}
	}
	return handle_t( items.Append( T() ));
}

template< class T >
void sdHandles< T >::Release( handle_t& handle ) {
	assert( handle.IsValid() );
	items[ handle ] = NULL;
	handle.Release();
}

template< class T >
T& sdHandles< T >::operator[]( const handle_t& handle ) {
	assert( handle.IsValid() );
	return items[ handle ];
}

template< class T >
const T& sdHandles< T >::operator[]( const handle_t& handle ) const {
	assert( handle.IsValid() );
	return items[ handle ];
}

template< class T >
void sdHandles< T >::SetGranularity( int newGranularity ) {
	items.SetGranularity( newGranularity );
}

template< class T >
int sdHandles< T >::Num() const {
	return items.Num();
}

template< class T >
bool sdHandles< T >::IsValid( const handle_t& handle ) const {
	if( !handle.IsValid() ) {
		return false;
	}
	return items[ handle ] != NULL;
}

template< class T >
void sdHandles< T >::DeleteContents() {
	items.DeleteContents( true );
}

template< class T >
typename sdHandles< T >::handle_t sdHandles< T >::GetFirst() const {
	for( int i = 0; i < items.Num(); i++ ) {
		if( IsValid( i ) ) {
			return handle_t( i );
		}
	}
	return handle_t();
}

template< class T >
typename sdHandles< T >::handle_t sdHandles< T >::GetNext( const handle_t& handle ) const {
	if( !handle.IsValid() || handle >= items.Num() ) {
		return handle_t();
	}

	for( int i = handle + 1; i < items.Num(); i++ ) {
		if( IsValid( i ) ) {
			return handle_t( i );
		}
	}
	return handle_t();
}

template< class T >
void sdHandles< T >::Swap( sdHandles& rhs ) {
	items.Swap( rhs.items );
}

#endif
