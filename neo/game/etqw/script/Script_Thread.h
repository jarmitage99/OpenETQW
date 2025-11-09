#ifndef __GAME_ETQW_SCRIPT_THREAD_H__
#define __GAME_ETQW_SCRIPT_THREAD_H__

#include "idlib/containers/List.h"
#include "idlib/Heap.h"
#include "etqw/script/Script_Interpreter.h"

namespace etqwScript {

class idThread : public sdProgramThread {
private:
	int								waitingUntil;
	bool							waitFrame;
	idInterpreter					interpreter;

	int 							threadNum;
	idStr 							threadName;

	idLinkList< idThread >			threadNode;

	int								lastExecuteTime;
	int								creationTime;

	bool							manualControl;
	bool							guiThread;

	int								executeTime;
	bool							removePending;
	int								serial;

	static int						nextSerial;
	static idThread*				currentThread;
	static int						threadIndex;
	static idLinkList< idThread >	threadList;
	static idList< int >			threadNumList;
	static idList< idThread* >		threadsByNum;

	static idBlockAlloc< idThread, 16 > threadAllocator;

	void						Init( void );
	void						Pause( void );
	void						Finalize( void );

public:
															idThread();

	void						Init( idInterpreter *source, const sdProgram::sdFunction* func, int args, bool guiThread );

	virtual						~idThread();

	void						ManualDelete( void );
	void						AutoDelete( void );

	void						WaitMS( int time );
	void						WaitFrame( void );

	virtual void				Wait( float time );
	virtual void				Assert( void );

	virtual void				CallFunction( const sdProgram::sdFunction* func );
	virtual void				CallFunction( idScriptObject* object, const sdProgram::sdFunction* func );
	virtual void				SetName( const char* name );
	virtual bool				IsWaiting( void ) const { return waitingUntil > gameLocal.time; }
	virtual bool				IsDying( void ) const { return interpreter.threadDying; };

	idInterpreter&				GetInterpreter( void ) { return interpreter; }
	static idThread*			GetThread( int num );
	static void					PruneThreads( void );
	static void					Restart( void );
	static idThread*			AllocThread( void );
	static void					FreeThread( idThread* thread );

	static idLinkList<idThread>*GetThreads ( void );

	bool						IsDoneProcessing ( void );

	void						End( void );
	static void					KillThread( const char *name );
	static void					KillThread( int num );
	bool						Execute( void );
	void						ManualControl( void ) { manualControl = true; executeTime = -1; };
	void						DoneProcessing( void ) { interpreter.doneProcessing = true; };
	void						ContinueProcessing( void ) { interpreter.doneProcessing = false; };
	void						EndThread( void );
	void						ClearWaitFor( void );
	void						DelayedStart( int delay );
	void						SetThreadNum( int num );
	int 						GetThreadNum( void );
	const char					*GetThreadName( void );

	void						Error( const char* text ) const;
	void						Warning( const char *fmt, ... ) const;

	static int					GetFreeThreadNum( void );
	static idThread*			CurrentThread( void );

	virtual const char*			CurrentFile( void ) const;
	virtual int					CurrentLine( void ) const;
	virtual void				StackTrace( void ) const;

	static void					ServiceThreads( void );
	int							GetSerial( void ) const { return serial; }
};

ID_INLINE void idThread::SetThreadNum( int num ) {
	threadNum = num;
}

ID_INLINE int idThread::GetThreadNum( void ) {
	return threadNum;
}

ID_INLINE const char *idThread::GetThreadName( void ) {
	return threadName.c_str();
}

ID_INLINE idLinkList<idThread>* idThread::GetThreads ( void ) {
	return &threadList;
}

ID_INLINE bool idThread::IsDoneProcessing ( void ) {
	return interpreter.doneProcessing;
}

}

#endif
