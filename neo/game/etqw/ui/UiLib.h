#ifndef __ETQW_UI_UILIB_H__
#define __ETQW_UI_UILIB_H__

#include "sys/platform.h"
#include "idlib/Heap.h"
#include "idlib/containers/List.h"
#include "idlib/containers/HashIndex.h"
#include "idlib/containers/StrList.h"
#include "idlib/Str.h"
#include "idlib/Lexer.h"
#include "idlib/Parser.h"
#include "idlib/Dict.h"
#include "idlib/Timer.h"
#include "idlib/math/Math.h"
#include "idlib/math/Vector.h"
#include "idlib/math/Angles.h"
#include "idlib/math/Interpolate.h"
#include "idlib/containers/StaticList.h"
#include "idlib/math/Matrix.h"
#include "idlib/bv/Bounds.h"
#include "idlib/geometry/JointTransform.h"
#include "framework/Common.h"

#include <wchar.h>
#include <limits.h>
#ifdef _WIN32
#include <malloc.h>
#else
#include <alloca.h>
#endif
#include <wctype.h>

#define P_MEMBER_SELECTION_POINTER	P_POINTERREF
#define P_SCOPE_RESOLUTION			P_CPP1
#define P_POINTER_TO_MEMBER_OBJECT	P_CPP2
#define P_MEMBER_SELECTION_OBJECT	P_REF
#define P_POINTER_TO_MEMBER_POINTER	53

template< int N >
struct BITT {
	enum { VALUE = 1 << N };
};

static const idVec2 vec2_one( 1.0f, 1.0f );

#define CVAR_PROFILE CVAR_ARCHIVE
#define CALL_MEMBER_FN_PTR( object, ptrToMember ) ( ( object )->*( ptrToMember ) )

template< typename T >
ID_INLINE T InchesToMetres( const T value ) {
	return static_cast< T >( value * 0.0254f );
}

template< typename T >
ID_INLINE float UPSToMPH( const T value ) {
	return ( ( value / 12.0f ) / 5280.0f ) * 60.0f * 60.0f;
}

template< typename T >
ID_INLINE T Lerp( const T from, const T to, float f ) {
	return from + ( ( to - from ) * f );
}

ID_INLINE int UI_HashKey( const idHashIndex& hash, const int value ) {
	return hash.GenerateKey( value, 0 );
}

ID_INLINE int UI_HashKey( const idHashIndex& hash, const float value ) {
	int bits;
	memcpy( &bits, &value, sizeof( bits ) );
	return hash.GenerateKey( bits, 0 );
}

ID_INLINE int UI_HashKey( const idHashIndex& hash, const idStr& value ) {
	return hash.GenerateKey( value.c_str(), true );
}

ID_INLINE int UI_HashKey( const idHashIndex& hash, const idVec2& value ) {
	return UI_HashKey( hash, value.x ) ^ UI_HashKey( hash, value.y );
}

ID_INLINE int UI_HashKey( const idHashIndex& hash, const idVec3& value ) {
	return UI_HashKey( hash, value.x ) ^ UI_HashKey( hash, value.y ) ^ UI_HashKey( hash, value.z );
}

ID_INLINE int UI_HashKey( const idHashIndex& hash, const idVec4& value ) {
	return UI_HashKey( hash, value.x ) ^ UI_HashKey( hash, value.y ) ^ UI_HashKey( hash, value.z ) ^ UI_HashKey( hash, value.w );
}

ID_INLINE byte UI_Ftob( float f ) {
	if ( f <= 0.0f ) {
		return 0;
	}
	if ( f >= 255.0f ) {
		return 255;
	}
	return static_cast< byte >( f );
}

#include "etqw/ui/PoolAllocator.h"
#include "etqw/ui/Handle.h"
#include "etqw/ui/Handles.h"

using namespace sdUtility;

typedef sdHandle< int, -1 > taskHandle_t;
typedef sdHandle< unsigned int, 0 > guiHandle_t;

#include "etqw/ui/Pair.h"
#include "etqw/ui/Callable.h"
#include "etqw/ui/Sort.h"
#include "etqw/ui/Stack.h"
#include "etqw/ui/HashMap.h"
#include "etqw/ui/HashMapGeneric.h"
#include "etqw/ui/Color.h"
#include "etqw/ui/Bounds2D.h"
#include "etqw/ui/Winding2D.h"
#include "etqw/ui/WStr.h"
#include "etqw/ui/UTF8.h"

typedef idList< idWStr > idWStrList;

#include "etqw/ui/WToken.h"
#include "etqw/ui/WLexer.h"
#include "etqw/ui/StrBuilder.h"
#include "etqw/ui/PtrPolicies.h"
#include "etqw/ui/AutoPtr.h"
#include "etqw/ui/Factory.h"
#include "etqw/ui/Singleton.h"
#include "etqw/ui/Properties.h"
#include "etqw/ui/PropertiesImpl.h"

#endif
