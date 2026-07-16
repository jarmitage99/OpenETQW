#ifndef __JA_MEGAENC_H__
#define __JA_MEGAENC_H__

#include "sys/platform.h"
#include "idlib/containers/List.h"

class jaMegaEncoder {
public:
						jaMegaEncoder();

	void				SetQuality( int lum, int chrom, int alpha );
	int					EncodeRGBA( const byte *rgba, int w, int h, bool alpha, idList<byte> &out );
	int					EncodeLuminanceResidual( const byte *ycocg, const byte *predicted, int w, int h, idList<byte> &out );

	bool				DecodeYCoCg( const byte *data, int size, int w, int h, byte *out );

	bool				DecodeRGBA( const byte *data, int size, int w, int h, bool alpha, byte *rgba );

	int					quality[3];

private:
	struct huffTable_t {
		unsigned int	code[256];
		signed char		size[256];
	};

	void				PutBits( unsigned int v, int n );
	void				FlushBits();
	void				EncodeBlock( const short *coef, const huffTable_t &dc, const huffTable_t &ac, int &lastDC );

	unsigned short		quantY[64];
	unsigned short		quantC[64];
	unsigned short		quantA[64];
	huffTable_t			ydc, yac, cdc, cac;

	idList<byte> *		outData;
	unsigned int		acc;
	int					numBits;
};

#endif
