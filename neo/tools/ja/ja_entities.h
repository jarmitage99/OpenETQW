#ifndef __JA_ENTITIES_H__
#define __JA_ENTITIES_H__

#include "tools/ja/ja_world.h"
#include "idlib/containers/HashTable.h"
#include "idlib/containers/HashIndex.h"
#include "idlib/bv/Bounds.h"

class idDeclEntityDef;

class jaKeyPool {
public:
	void					Init();
	const char *			Canon( const char *key );
private:
	idStrList				spellings;
	idHashIndex				hash;
};

class jaEntDict {
public:
	idStrList				keys;
	idStrList				values;
	bool					skip;

							jaEntDict() : skip( false ) {}

	int						Num() const { return keys.Num(); }
	int						Find( const char *key ) const;
	const char *			Get( const char *key, const char *def = "" ) const;
	int						GetInt( const char *key, int def = 0 ) const;
	void					Set( const char *key, const char *value );
	void					Delete( const char *key );
	void					Copy( const jaEntDict &other );
	void					Clear() { keys.Clear(); values.Clear(); }

	static jaKeyPool *		pool;
};

struct jaEntityClass {
	enum kind_t {
		BASE,
		FIXEDSIZE,
		LIGHT,
		WORLDSPAWN,
		STATICMODEL,
		LODENTITY,
		IMPOSTER,
		ENVBOUNDS,
		BOT,
	};
	idStr					name;
	kind_t					kind;
	bool					noModel;
	bool					unique;
	bool					botBox;
	idStrList				makeValueUnique;
	const idDict *			def;
};

struct jaCompiledEntity {
	const jaWorldEntity *	source;
	const jaWorld *			world;
	const jaEntityClass *	eclass;
	jaEntDict *				out;
	idMat3					refAxis;
	idVec3					refOrigin;
	idStr					prefix;
	int						depth;
	int						lodLevel;
	bool					inlineModel;
};

struct jaLodLevel {
	const jaWorldGroup *	level;
	const jaWorld *			world;
	idList<int>				members;
	bool					hasModel;
	int						modelIndex;
};

class jaEntityCompiler {
public:
							jaEntityCompiler();
							~jaEntityCompiler();

	bool					Compile( const char *path );
	bool					Write( const char *mapBase ) const;

	jaWorld *				mainWorld;
	idList<jaCompiledEntity *> entities;
	idList<jaEntDict *>		outputs;
	jaEntDict				lodEntity;
	idList<jaEntDict *>		spawners;
	idList<jaEntDict *>		bots;
	jaEntDict				imposterEntity;
	int						imposterCount;
	jaEntDict				entityNames;
	idList<jaLodLevel>		lodLevels;
	int						lodModelCount;
	bool					fullCompile;

	jaWorld *				LoadWorld( const char *path );

private:
	struct nameManager_t {
		idStrList			bases;
		idList<int>			counts;
		idHashIndex			hash;
		idStr				GetUnique( const char *name, bool flag, jaEntDict *renames );
	};

	jaKeyPool				pool;
	idList<jaWorld *>		worlds;
	idStrList				worldPaths;
	idHashTable<jaEntityClass *> classes;
	idList<jaEntityClass *>	classList;
	nameManager_t			entityNameManager;
	nameManager_t			valueNameManager;
	idList<jaEntDict *>		renameStack;
	idList<jaEntDict *>		valueStack;
	idList<idMat3>			axisStack;
	idList<idVec3>			originStack;

	idHashTable<idDict *>	textDefs;
	idStrList				textDefNames;

	void					LoadTextDefs();
	const idDict *			FindDef( const char *classname, idStr &defName, int depth );
	void					PoolWorldKeys( const jaWorld *world );
	const jaEntityClass *	ClassForName( const char *classname );
	jaEntDict *				NewOutput();
	bool					NameExists( const char *name ) const;
	void					NameStep( const jaCompiledEntity &ce, jaEntDict &dict, int depth );
	void					ModelStep( const jaCompiledEntity &ce, jaEntDict &dict );
	void					TransformStep( const jaCompiledEntity &ce, jaEntDict &dict );
	void					EntityBase( const jaCompiledEntity &ce, jaEntDict &dict, int depth );
	void					MakeValuesUnique( const jaCompiledEntity &ce, jaEntDict &dict, int depth );
	void					BotBox( const jaCompiledEntity &ce, jaEntDict &dict );
	void					AddImposter( const jaEntDict &dict, const jaEntityClass *c, int levelMaxVisDist, bool fade, const idVec3 &fadeOrigin );
	bool					EntityBounds( const jaWorldEntity *e, idBounds &b ) const;
	void					CompileEntity( const jaWorld *world, const jaWorldEntity *e, int depth, const char *prefix );
	void					CompileLodGroups( const jaWorld *world, int depth, const char *prefix );
	void					CompileWorld( const jaWorld *world, int depth, const char *prefix );
	void					Remap( jaEntDict &dict, const jaEntDict &renames ) const;
	void					PushTransform( const idVec3 &origin, const idMat3 &axis );
	void					PopTransform();
	jaEntDict *				StackDict( idList<jaEntDict *> &stack, int depth );
};

idStr JA_FloatArrayString( const float *array, int length, int precision );
idStr JA_FormatFixed( double value, int precision );

#endif
