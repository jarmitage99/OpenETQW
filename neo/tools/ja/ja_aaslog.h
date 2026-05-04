#ifndef __JA_AASLOG_H__
#define __JA_AASLOG_H__

void	JA_AASLog( const char *fmt, ... ) id_attribute((format(printf,1,2)));
void	JA_AASLogWrite( const char *dir, const char *stage );
void	JA_AASLogClear();
double	JA_AASSeconds( int startMsec );

#endif
