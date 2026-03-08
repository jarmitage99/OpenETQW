#ifndef __ETQW_UI_WLEXER_H__
#define __ETQW_UI_WLEXER_H__

struct wpunctuation_t {
	const wchar_t* p;
	int n;
};

class idWLexer {
public:
					idWLexer( const wchar_t* ptr, int length, const char* name, int startLine = 1 );

					~idWLexer();

	bool			LoadMemory( const wchar_t* ptr, int length, const char* name, int startLine = 1 );

	void			FreeSource( void );

	bool			IsLoaded( void ) const { return loaded; }

	bool			ReadToken( idWToken* token );

	bool			ExpectTokenString( const wchar_t* string );

	bool			SkipWhiteSpace( bool currentLine );

	void			SetPunctuations( const wpunctuation_t* p );

	bool			HadError( void ) const;

	bool			HadWarning( void ) const;

	void			Error( const char *str, ... );

	void			Warning( const char *str, ... );

	int				GetFileOffset( void ) const;

private:

	void			CreatePunctuationTable( const wpunctuation_t* punctuations );
	bool			ReadEscapeCharacter( wchar_t* ch );
	bool			ReadString( idWToken* token, wchar_t quote );
	bool			ReadName( idWToken *token );
	bool			ReadNumber( idWToken *token );
	bool			ReadPunctuation( idWToken* token );
	bool			CheckString( const wchar_t *str ) const;

private:
	bool			loaded;
	idStr			filename;
	bool			allocated;
	const wchar_t*	buffer;
	const wchar_t*	script_p;
	const wchar_t*	end_p;
	const wchar_t*	lastScript_p;
	const wchar_t*	whiteSpaceStart_p;
	const wchar_t*	whiteSpaceEnd_p;
	int				line;
	int				lastline;
	const wpunctuation_t* punctuations;
	int*			punctuationtable;
	int*			nextpunctuation;
	bool			hadError;
	bool			hadWarning;
};

ID_INLINE bool idWLexer::HadError( void ) const {
	return hadError;
}

ID_INLINE bool idWLexer::HadWarning( void ) const {
	return hadWarning;
}

ID_INLINE int idWLexer::GetFileOffset( void ) const {
	return this->script_p - this->buffer;
}

#endif
