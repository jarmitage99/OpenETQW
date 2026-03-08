#ifndef __ETQW_UI_STACK_H__
#define __ETQW_UI_STACK_H__

template< class T >
class sdStack {
public:
	T&				Push();
	T&				Push( const T& element );
	void			Pop();
	T&				Top();
	const T&		Top() const;

	void			Clear();
	void			DeleteContents( bool clear );
	void			SetGranularity( int newGranularity );
	bool			Empty() const;

	int				Num() const;
	void			Swap( sdStack& rhs );

private:
	idList< T > stack;
};

template< class T >
ID_INLINE T& sdStack< T >::Push() {
	return stack.Alloc();
}

template< class T >
ID_INLINE T& sdStack< T >::Push( const T& element ) {
	T& ref = stack.Alloc();
	ref = element;
	return ref;
}

template< class T >
ID_INLINE void sdStack< T >::Pop() {
	stack.RemoveIndex( Num() - 1 );
}

template< class T >
ID_INLINE T& sdStack< T >::Top() {
	return stack[ Num() - 1 ];
}

template< class T >
ID_INLINE const T& sdStack< T >::Top() const {
	return stack[ Num() - 1 ];
}

template< class T >
ID_INLINE void sdStack< T >::Clear() {
	stack.Clear();
}

template< class T >
ID_INLINE void sdStack< T >::DeleteContents( bool clear ) {
	stack.DeleteContents( clear );
}

template< class T >
ID_INLINE void sdStack< T >::SetGranularity( int newGranularity ) {
	stack.SetGranularity( newGranularity );
}

template< class T >
ID_INLINE bool sdStack< T >::Empty() const {
	return stack.Num() == 0;
}

template< class T >
ID_INLINE int sdStack< T >::Num() const {
	return stack.Num();
}

template< class T >
ID_INLINE void sdStack< T >::Swap( sdStack& rhs ) {
	stack.Swap( rhs.stack );
}

#endif
