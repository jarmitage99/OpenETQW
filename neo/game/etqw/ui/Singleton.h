#ifndef __ETQW_UI_SINGLETON_H__
#define __ETQW_UI_SINGLETON_H__

template < typename T > class sdSingleton {
public:
	sdSingleton( void ) { ; }

private:
	~sdSingleton( void ) {
		DestroyInstance();
	}

public:
	static T& GetInstance( void ) {
		if ( !instance ) {
			instance = new T;
		}
		return *instance;
	}

	static void DestroyInstance( void ) {
		if ( instance ) {
			delete instance;
			instance = NULL;
		}
	}

private:
	static T* instance;
};

template < typename T > T* sdSingleton< T >::instance = NULL;

#endif
