#ifndef __ETQW_UI_SORT_H__
#define __ETQW_UI_SORT_H__

template< class T >
class sdSortLess {
public:
	int operator()( const T& lhs, const T& rhs ) const {
		return lhs < rhs;
	}

};
namespace  {

	template< class ElementIter, class Cmp >
	ID_INLINE void sdShortSort( ElementIter lo, ElementIter hi, Cmp comp ) {
		ElementIter p, max;

		while( hi > lo ) {

			max = lo;
			for( p = lo + 1; p <= hi; p++ ) {

				if( comp( *p, *max ) > 0 ) {
					max = p;
				}

			}

			idSwap( *max, *hi );

			hi--;

		}

	}
}

template< class ElementIter, class Cmp >
ID_INLINE void sdQuickSort( ElementIter begin, ElementIter end, Cmp comp ) {

	ElementIter lo, hi;
	ElementIter mid;
	ElementIter loguy, higuy;
	size_t size;

	const size_t STKSIZ = ( 8 * sizeof( ElementIter ) - 2 );
	const size_t CUTOFF = 8;
	ElementIter lostk[STKSIZ], histk[STKSIZ];

	int stkptr;

	if( end - begin < 2 ) {
		return;
	}

	stkptr = 0;

	lo = begin;
	hi = end - 1;

recurse:

	size = (hi - lo) + 1;

	if( size <= CUTOFF ) {
		sdShortSort( lo, hi, comp );
	} else {

		mid = lo + (size / 2);

		if( comp( *lo, *mid ) > 0 ) {
			idSwap( *lo, *mid );
		}
		if( comp( *lo, *hi ) > 0 ) {
			idSwap( *lo, *hi );
		}
		if( comp( *mid, *hi ) > 0 ) {
			idSwap( *mid, *hi );
		}

		loguy = lo;
		higuy = hi;

		for (;;) {

			if( mid > loguy ) {
				do  {
					loguy++;
				} while( loguy < mid && comp( *loguy, *mid) <= 0 );
			}
			if( mid <= loguy ) {
				do  {
					loguy++;
				} while( loguy <= hi && comp( *loguy, *mid) <= 0 );
			}

			do  {
				higuy--;
			} while( higuy > mid && comp( *higuy, *mid ) > 0 );

			if( higuy < loguy) {
				break;
			}

			idSwap( *loguy, *higuy );

			if( mid == higuy ) {
				mid = loguy;
			}

		}

		higuy++;
		if( mid < higuy ) {
			do  {
				higuy--;
			} while( higuy > mid && comp( *higuy, *mid ) == 0 );
		}
		if( mid >= higuy ) {
			do  {
				higuy--;
			} while( higuy > lo && comp( *higuy, *mid ) == 0 );
		}

		if( higuy - lo >= hi - loguy ) {
			if( lo < higuy ) {
				lostk[stkptr] = lo;
				histk[stkptr] = higuy;
				++stkptr;
			}

			if( loguy < hi ) {
				lo = loguy;
				goto recurse;
			}
		} else {
			if( loguy < hi ) {
				lostk[stkptr] = loguy;
				histk[stkptr] = hi;
				++stkptr;
			}

			if( lo < higuy ) {
				hi = higuy;
				goto recurse;
			}
		}
	}

	--stkptr;
	if( stkptr >= 0 ) {
		lo = lostk[stkptr];
		hi = histk[stkptr];
		goto recurse;
	} else {
		return;
	}
}

class LeonardoNumber
{
    public:

    LeonardoNumber (void) : b (1), c (1)
        { return; }

    LeonardoNumber (const LeonardoNumber & _l)  : b (_l.b), c (_l.c)
        { return; }

    unsigned gap (void) const throw ()
        { return b - c; }

    LeonardoNumber & operator ++ (void)
        { unsigned s = b; b = b + c + 1; c = s; return * this; }

    LeonardoNumber & operator -- (void)
        { unsigned s = c; c = b - c - 1; b = s; return * this; }

    unsigned operator ~ (void) const
        { return c; }

    operator unsigned (void) const
        { return b; }

    private:
    unsigned b;
    unsigned c;
};

template <typename T>
ID_INLINE void sift (T * _m, unsigned _r, LeonardoNumber _b)
{
    unsigned r2;

    while (_b >= 3)
    {
        if (_m [_r - _b.gap ()] >= _m [_r - 1])
        r2 = _r - _b.gap ();
        else
        { r2 = _r - 1; --_b; }

        if (_m [_r] >= _m [r2])  break;
        else
        { _m [_r].swap (_m [r2]); _r = r2; --_b; }
    }

    return;
}

template <typename T>
ID_INLINE void trinkle (T * _m, unsigned _r, unsigned long long _p, LeonardoNumber _b)
{
    while (_p)
    {
        for ( ; !(_p % 2); _p >>= 1)  ++_b;

        if (!--_p || (_m [_r] >= _m [_r - _b]))  break;
        else
        if (_b == 1)
            { _m [_r].swap (_m [_r - _b]); _r -= _b; }

        else if (_b >= 3)
            {
            unsigned r2 = _r - _b.gap (), r3 = _r - _b;

            if (_m [_r - 1] >= _m [r2])
                { r2 = _r - 1; _p <<= 1; --_b; }

            if (_m [r3] >= _m [r2])
                { _m [_r].swap (_m [r3]); _r = r3; }

            else
                { _m [_r].swap (_m [r2]); _r = r2; --_b; break; }
            }
    }

    sift<T> (_m, _r, _b);

    return;
}

template <typename T>
ID_INLINE void semitrinkle (T * _m, unsigned _r, unsigned long long _p, LeonardoNumber _b)

{
    if (_m [_r - ~_b] >= _m [_r])
    {
        _m [_r].swap (_m [_r - ~_b]);
        trinkle<T> (_m, _r - ~_b, _p, _b);
    }

    return;
}

template <typename T>
void smoothsort (T * _m, unsigned _n)
{
    if (!(_m && _n)) return;

    unsigned long long p = 1;
    LeonardoNumber b;

    for (unsigned q = 0; ++q < _n ; ++p)
    if (p % 8 == 3)
        {
        sift<T> (_m, q - 1, b);

        ++++b; p >>= 2;
        }

    else if (p % 4 == 1)
        {
        if (q + ~b < _n)  sift<T> (_m, q - 1, b);
        else  trinkle<T> (_m, q - 1, p, b);

        for (p <<= 1; --b > 1; p <<= 1)  ;
        }

    trinkle<T> (_m, _n - 1, p, b);

    for (--p; _n-- > 1; --p)
    if (b == 1)
        for ( ; !(p % 2); p >>= 1)  ++b;

    else if (b >= 3)
        {
        if (p)  semitrinkle<T> (_m, _n - b.gap (), p, b);

        --b; p <<= 1; ++p;
        semitrinkle<T> (_m, _n - 1, p, b);
        --b; p <<= 1; ++p;
        }
    return;
}

#endif
