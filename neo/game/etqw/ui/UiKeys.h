#ifndef __ETQW_UI_UIKEYS_H__
#define __ETQW_UI_UIKEYS_H__

class sdKeyCommand {
public:
							sdKeyCommand( void ) {}
	void					Set( const char* binding_ ) { binding = binding_; }
	const char*				GetBinding( void ) const { return binding.c_str(); }

private:
	idStr					binding;
};

class idKey {
public:
							idKey( int id_, const char* name_ ) : down( false ), id( id_ ), activeCommand( NULL ) { name = name_; }

	void					SetDown( bool down_ ) { down = down_; }
	bool					IsDown( void ) const { return down; }
	int						GetId( void ) const { return id; }
	void					GetLocalizedText( idWStr& text );
	void					SetActiveCommand( sdKeyCommand* cmd ) { activeCommand = cmd; }
	sdKeyCommand*			GetActiveCommand( void ) const { return activeCommand; }
	const char*				GetName( void ) const { return name.c_str(); }

private:
	bool					down;
	int						id;
	idStr					name;
	sdKeyCommand*			activeCommand;
};

class sdBindContext {
public:
							sdBindContext( const char* name_ ) { name = name_; }
							~sdBindContext( void ) { UnBindAll(); }

	const char*				GetName( void ) const { return name.c_str(); }
	sdKeyCommand*			GetCommand( int key, int modifier );
	void					Bind( int key, int modifier, const char* binding );
	void					UnBind( int key, int modifier );
	void					UnBindAll( void );
	int						FindKeys( const char* binding, idList< int >& keys, idList< int >& modifiers ) const;

private:
	struct bind_t {
		int					key;
		int					modifier;
		sdKeyCommand		command;
	};
	idList< bind_t >		binds;
	idStr					name;
};

class sdKeyInputManager {
public:
							~sdKeyInputManager( void );

	void					SetBinding( sdBindContext* context, idKey& key, const char* binding, idKey* modifierKey );
	const char*				GetBinding( sdBindContext* context, idKey& key, idKey* modifierKey );
	void					KeysFromBinding( sdBindContext* context, const char* binding, bool useBindStrWhenEmpty, idWStr& keyName );
	void					KeysFromBinding( sdBindContext* context, const char* binding, int& numKeys, idKey** keys );
	bool					IsDown( int key );
	idKey*					GetKey( const char* name );
	idKey*					GetKey( int keyNum );
	idKey*					GetKeyForEvent( const sdSysEvent& evt, bool& down );
	void					ProcessUserCmdEvent( const sdSysEvent& event ) {}
	sdKeyCommand*			GetCommand( sdBindContext* context, const idKey& key );
	sdBindContext*			AllocBindContext( const char* context );
	void					UnbindKey( sdBindContext* context, idKey& key, idKey* modifier = NULL );
	bool					AnyKeysDown( void );
	sdBindContext*			GetDefaultBindContext( void ) { return AllocBindContext( "default" ); }
	void					Shutdown( void );

private:
	idList< idKey* >		keys;
	idList< sdBindContext* >	contexts;
	sdKeyCommand			engineCommand;
};

extern sdKeyInputManager* keyInputManager;

#endif
