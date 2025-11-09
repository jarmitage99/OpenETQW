#include "sys/platform.h"
#include "Game_local.h"

#include "etqw/script/Script_Thread.h"
#include "etqw/script/Script_Helper.h"
#include "etqw/script/Script_ScriptObject.h"

namespace etqwScript {

int								idThread::nextSerial = 1;
idThread*						idThread::currentThread = NULL;
int								idThread::threadIndex = 0;
idLinkList< idThread >			idThread::threadList;
idList< int >					idThread::threadNumList;
idList< idThread* >				idThread::threadsByNum;
idBlockAlloc< idThread, 16 >	idThread::threadAllocator;

idThread *idThread::CurrentThread( void ) {
	return currentThread;
}

idThread::idThread() {
	threadNode.SetOwner( this );

	interpreter.Init( static_cast< idProgram* >( gameProgram ) );
	interpreter.SetThread( this );

	SetName( "unnamedthread" );
}

void idThread::Init( idInterpreter *source, const sdProgram::sdFunction* func, int args, bool guiThread ) {
	Init();
	this->guiThread = guiThread;
	interpreter.ThreadCall( source, reinterpret_cast< const function_t* >( func ), args );
}

void idThread::Finalize( void ) {
	executeTime = -1;
	removePending = false;
	serial = 0;

	threadNode.Remove();
	GetAutoNode().Remove();

	interpreter.Reset();

	threadName.Clear();

	if ( currentThread == this ) {
		currentThread = NULL;
	}

	if ( threadNum > 0 && threadNum < threadsByNum.Num() && threadsByNum[ threadNum ] == this ) {
		threadsByNum[ threadNum ] = NULL;
	}
	threadNumList.Alloc() = threadNum;

}

idThread::~idThread( void ) {
	Finalize();
}

void idThread::ManualDelete( void ) {
	interpreter.terminateOnExit = false;
}

void idThread::AutoDelete( void ) {
	interpreter.terminateOnExit = true;
}

int idThread::GetFreeThreadNum( void ) {
	if ( !threadNumList.Num() ) {
		return ++threadIndex;
	}

	int index = threadNumList.Num() - 1;
	int value = threadNumList[ index ];
	threadNumList.RemoveIndex( index );
	return value;
}

void idThread::Init( void ) {
	if ( threadNode.InList() && threadNum > 0 && threadNum < threadsByNum.Num() && threadsByNum[ threadNum ] == this ) {
		threadsByNum[ threadNum ] = NULL;
	}
	threadNum = GetFreeThreadNum();
	threadNode.AddToEnd( threadList );
	while ( threadsByNum.Num() <= threadNum ) {
		threadsByNum.Append( NULL );
	}
	threadsByNum[ threadNum ] = this;

	creationTime = gameLocal.time;
	lastExecuteTime = 0;
	executeTime = -1;
	removePending = false;
	serial = nextSerial++;
	manualControl = false;
	guiThread = false;

	ClearWaitFor();
}

idThread *idThread::GetThread( int num ) {
	if ( num <= 0 || num >= threadsByNum.Num() ) {
		return NULL;
	}
	return threadsByNum[ num ];
}

void idThread::PruneThreads( void ) {
	idThread* next = NULL;
	for ( idThread* thread = threadList.Next(); thread; thread = next ) {
		next = thread->threadNode.Next();

		if ( thread->interpreter.terminateOnExit ) {
			FreeThread( thread );
			continue;
		}
	}
}

void idThread::Restart( void ) {

	threadIndex = 0;

	currentThread = NULL;

	threadAllocator.Shutdown();

	while ( !threadList.IsListEmpty() ) {
		FreeThread( threadList.Next() );
	}
	threadNumList.Clear();
	threadsByNum.Clear();
}

void idThread::DelayedStart( int delay ) {
	if ( gameLocal.time <= 0 ) {
		delay++;
	}
	executeTime = gameLocal.time + delay;
}

void idThread::SetName( const char *name ) {
	threadName = name;
}

void idThread::End( void ) {
	assert( threadName.Icmp( "__dead__" ) != 0 );

	Pause();
	interpreter.threadDying = true;
}

void idThread::EndThread( void ) {
	assert( threadName.Icmp( "__dead__" ) != 0 );

	interpreter.threadDying = true;
}

void idThread::KillThread( const char *name ) {
	for ( idThread* thread = threadList.Next(); thread; thread = thread->threadNode.Next() ) {
		if ( !idStr::Cmp( thread->GetThreadName(), name ) ) {
			thread->End();
		}
	}
}

void idThread::KillThread( int num ) {
	idThread* thread = GetThread( num );
	if ( thread != NULL ) {

		thread->End();
	} else {
		gameLocal.Warning( "Couldn't Find Thread '%d'", num );
	}
}

bool idThread::Execute( void ) {
	idThread	*oldThread;
	bool		done;

	int now = gameLocal.time;

	if ( manualControl && ( waitingUntil > now ) ) {
		return false;
	}

	oldThread = currentThread;
	currentThread = this;

	lastExecuteTime = now;
	ClearWaitFor();
	done = interpreter.Execute();
	if ( done ) {
		End();
		if ( interpreter.terminateOnExit ) {
			removePending = true;
		}
	} else if ( !manualControl ) {
		if ( waitingUntil > lastExecuteTime ) {
			executeTime = waitingUntil;
		} else if ( waitFrame ) {
			waitFrame = false;
			executeTime = lastExecuteTime + 1;
		}
	}

	currentThread = oldThread;

	return done;
}

void idThread::CallFunction( const sdProgram::sdFunction* func ) {
	ClearWaitFor();
	interpreter.EnterFunction( reinterpret_cast< const function_t* >( func ), true );
}

void idThread::CallFunction( idScriptObject* object, const sdProgram::sdFunction* func ) {
	assert( object );
	ClearWaitFor();
	interpreter.EnterObjectFunction( object, reinterpret_cast< const function_t* >( func ), true );
}

void idThread::ClearWaitFor( void ) {
	waitingUntil		= 0;
	waitFrame			= false;
}

void idThread::Error( const char* text ) const {
	interpreter.Error( "%s", text );
}

void idThread::Warning( const char *fmt, ... ) const {
	va_list	argptr;
	char	text[ 1024 ];

	va_start( argptr, fmt );
	vsprintf( text, fmt, argptr );
	va_end( argptr );

	interpreter.Warning( "%s", text );
}

const char* idThread::CurrentFile( void ) const {
	return interpreter.CurrentFile();
}

int idThread::CurrentLine( void ) const {
	return interpreter.CurrentLine();
}

void idThread::StackTrace( void ) const {
	interpreter.StackTrace();
}

void idThread::Pause( void ) {
	ClearWaitFor();
	interpreter.doneProcessing = true;
}

void idThread::WaitMS( int time ) {
	if ( time <= 0 ) {
		WaitFrame();
		return;
	}

	Pause();
	waitingUntil = gameLocal.time + time;
}

void idThread::Wait( float time ) {
	WaitMS( SEC2MS( time ) );
}

void idThread::WaitFrame( void ) {
	Pause();

	if ( !manualControl ) {
		waitFrame = true;
	}
}

void idThread::Assert( void ) {
}

void idThread::ServiceThreads( void ) {
	struct pending_t {
		idThread*	thread;
		int			serial;
	};
	idList< pending_t > pending;
	for ( idThread* thread = threadList.Next(); thread; thread = thread->threadNode.Next() ) {
		if ( thread->removePending || ( thread->executeTime >= 0 && thread->executeTime <= gameLocal.time ) ) {
			pending_t& p = pending.Alloc();
			p.thread = thread;
			p.serial = thread->serial;
		}
	}
	for ( int i = 0; i < pending.Num(); i++ ) {
		idThread* thread = pending[ i ].thread;
		if ( thread->serial != pending[ i ].serial ) {
			continue;
		}
		if ( thread->removePending ) {
			FreeThread( thread );
			continue;
		}
		if ( thread->executeTime < 0 || thread->executeTime > gameLocal.time ) {
			continue;
		}
		thread->executeTime = -1;
		thread->Execute();
		if ( thread->serial == pending[ i ].serial && thread->removePending ) {
			FreeThread( thread );
		}
	}
}

idThread* idThread::AllocThread( void ) {
	idThread* thread = threadAllocator.Alloc();
	if ( thread->IsDying() ) {
		assert( false );
		thread->Finalize();
	}
	thread->Init();
	thread->AutoDelete();

	return thread;
}

void idThread::FreeThread( idThread* thread ) {
	thread->Finalize();
	threadAllocator.Free( thread );
}

}
