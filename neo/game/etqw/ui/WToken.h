#ifndef __ETQW_UI_WTOKEN_H__
#define __ETQW_UI_WTOKEN_H__

class idWToken :
	public idWStr,
	public sdPoolAllocator< idWToken, sdPoolAllocator_DefaultIdentifier, 128 > {

	friend class idWLexer;

public:
	int				type;
	int				subtype;
	int				line;
	int				linesCrossed;
	int				flags;

public:
					idWToken( void );
					idWToken( const idWToken &token );
					~idWToken( void );

	void			operator=( const idWStr &text );
	void			operator=( const wchar_t *text );

	double			GetDoubleValue( void );
	float			GetFloatValue( void );
	unsigned long	GetUnsignedLongValue( void );
	int				GetIntValue( void );
	int				WhiteSpaceBeforeToken( void ) const;

	void			NumberValue( void );

	void			AppendDirty( const wchar_t a );

	void			SetIntValue( unsigned long intvalue );
	void			SetFloatValue( double floatvalue );

private:
	unsigned long	intvalue;
	double			floatvalue;
	const wchar_t *	whiteSpaceStart_p;
	const wchar_t *	whiteSpaceEnd_p;
	idWToken *		next;
};

ID_INLINE idWToken::idWToken( void ) :
	type( 0 ),
	subtype( 0 ),
	line( 0 ),
	linesCrossed( 0 ),
	flags( 0 ),
	intvalue( 0 ),
	floatvalue( 0.0 ),
	whiteSpaceStart_p( NULL ),
	whiteSpaceEnd_p( NULL ),
	next( NULL ) {
}

ID_INLINE idWToken::idWToken( const idWToken &token ) {
	*this = token;
}

ID_INLINE idWToken::~idWToken( void ) {
}

ID_INLINE void idWToken::operator=( const wchar_t *text) {
	idWStr::operator=( text );
}

ID_INLINE void idWToken::operator=( const idWStr& text ) {
	idWStr::operator=( text );
}

ID_INLINE double idWToken::GetDoubleValue( void ) {
	if ( type != TT_NUMBER ) {
		return 0.0;
	}
	if ( !(subtype & TT_VALUESVALID) ) {
		NumberValue();
	}
	return floatvalue;
}

ID_INLINE float idWToken::GetFloatValue( void ) {
	return (float) GetDoubleValue();
}

ID_INLINE unsigned long	idWToken::GetUnsignedLongValue( void ) {
	if ( type != TT_NUMBER ) {
		return 0;
	}
	if ( !(subtype & TT_VALUESVALID) ) {
		NumberValue();
	}
	return intvalue;
}

ID_INLINE int idWToken::GetIntValue( void ) {
	return (int) GetUnsignedLongValue();
}

ID_INLINE int idWToken::WhiteSpaceBeforeToken( void ) const {
	return ( whiteSpaceEnd_p > whiteSpaceStart_p );
}

ID_INLINE void idWToken::AppendDirty( const wchar_t a ) {
	EnsureAlloced( len + 2, true );
	data[len++] = a;
}

ID_INLINE void idWToken::SetIntValue( unsigned long intvalue ) {
	this->intvalue = intvalue;
}

ID_INLINE void idWToken::SetFloatValue( double floatvalue ) {
	this->floatvalue = floatvalue;
}

#endif
