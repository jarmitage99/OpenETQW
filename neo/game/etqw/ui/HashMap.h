#ifndef __ETQW_UI_HASHMAP_H__
#define __ETQW_UI_HASHMAP_H__

template< class Type >
class idHashMap {
public:
					idHashMap();
					idHashMap( const idHashMap<Type> &map );
					~idHashMap( void );

	size_t			Allocated( void ) const;

	size_t			Size( void ) const;

	Type &			Set( const char *key, const Type &value );
	bool			Get( const char *key, Type **value = NULL );
	bool			Get( const char *key, const Type **value = NULL ) const;

	int				Num( void ) const;
	const idStr	&	GetKey( int index ) const;
	Type *			GetIndex( int index );
	const Type *	GetIndex( int index ) const;

	bool			Remove( const char *key );

	const idList<idStr> &GetKeyList( void ) const { return keyList; }
	const idList<Type>  &GetValList( void ) const { return list; }

	void			Clear( void );
	void			DeleteContents( bool clear = true );

	int				GetSpread( void ) const;


private:
	idList<Type>	list;
	idHashIndex		hashIndex;
	idList<idStr>	keyList;
};

template< class Type >
ID_INLINE idHashMap<Type>::idHashMap() {
}

template< class Type >
ID_INLINE idHashMap<Type>::idHashMap( const idHashMap<Type> &map ) {
	list = map.list;
	hashIndex = map.hashIndex;
	keyList = map.keyList;
}

template< class Type >
ID_INLINE idHashMap<Type>::~idHashMap( void ) {
	Clear();
}

template< class Type >
ID_INLINE size_t idHashMap<Type>::Allocated( void ) const {
	return list.Allocated();
}

template< class Type >
ID_INLINE size_t idHashMap<Type>::Size( void ) const {
	return list.Size() + hashIndex.Size() + keyList.Size();
}

template< class Type >
ID_INLINE Type &idHashMap<Type>::Set( const char *key, const Type& value ) {
	Type *existingValue;
	if ( Get( key, &existingValue ) ) {
		*existingValue = value;
		return *existingValue;
	} else {
		int index = list.Append( value );
		keyList.Append( key );
		hashIndex.Add( hashIndex.GenerateKey( key ), index );
		return list[index];
	}
}

template< class Type >
ID_INLINE bool idHashMap<Type>::Remove( const char *key ) {
	int hashKey = hashIndex.GenerateKey( key );
	int i;
	for ( i = hashIndex.First( hashKey ); i != -1; i = hashIndex.Next( i ) ) {
		if ( keyList[ i ].Cmp( key ) == 0 ) {
			hashIndex.RemoveIndex( hashKey, i );
			keyList.RemoveIndex( i );
			list.RemoveIndex( i );
			return true;
		}
	}
	return false;
}

template< class Type >
ID_INLINE bool idHashMap<Type>::Get( const char *key, Type **value ) {
	int hashKey = hashIndex.GenerateKey( key );
	int i;
	for ( i = hashIndex.First( hashKey ); i != -1; i = hashIndex.Next( i ) ) {
		if ( keyList[i].Cmp( key ) == 0 ) {
			if ( value ) {
				*value = &list[ i ];
			}
			return true;
		}
	}
	if ( value ) {
		*value = NULL;
	}
	return false;
}

template< class Type >
ID_INLINE bool idHashMap<Type>::Get( const char *key, const Type **value ) const {
	return const_cast<idHashMap<Type> *>(this)->Get( key, const_cast<Type **>( value ) );
}

template< class Type >
ID_INLINE Type *idHashMap<Type>::GetIndex( int index ) {
	if ( index >= 0 && index < list.Num() ) {
		return &list[index];
	}
	return NULL;
}

template< class Type >
ID_INLINE const Type *idHashMap<Type>::GetIndex( int index ) const {
	if ( index >= 0 && index < list.Num() ) {
		return &list[index];
	}
	return NULL;
}

template< class Type >
ID_INLINE const idStr &idHashMap<Type>::GetKey( int index ) const {
	if ( index >= 0 && index < list.Num() ) {
		return keyList[index];
	}
	static idStr blank;
	return blank;
}

template< class Type >
ID_INLINE void idHashMap<Type>::Clear( void ) {
	list.Clear();
	hashIndex.Clear();
	keyList.Clear();
}

template< class Type >
ID_INLINE void idHashMap<Type>::DeleteContents( bool clear ) {
	list.DeleteContents( clear );
	if ( clear ) {

		hashIndex.Clear();
		keyList.Clear();
	}
}

template< class Type >
ID_INLINE int idHashMap<Type>::Num( void ) const {
	return list.Num();
}

template< class Type >
ID_INLINE int idHashMap<Type>::GetSpread( void ) const {
	return hashIndex.GetSpread();
}

#endif
