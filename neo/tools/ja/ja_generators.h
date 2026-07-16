#ifndef __JA_GENERATORS_H__
#define __JA_GENERATORS_H__

#include "tools/ja/ja_common.h"

bool		JA_GenerateImage( const char *type, const idDict &props, jaImage &out );

bool		JA_IsGeneratorType( const char *type );

void		JA_GenImage_f( const idCmdArgs &args );

#endif
