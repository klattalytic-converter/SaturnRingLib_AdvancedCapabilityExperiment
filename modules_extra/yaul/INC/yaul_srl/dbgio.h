#ifndef YAUL_SRL_DBGIO_H
#define YAUL_SRL_DBGIO_H

#include <stdint.h>
#include <yaul_compat/cdefs.h>

__BEGIN_DECLS

/* Yaul's dbgio_puts for libmenu, printed on SRL's text layer with
 * SRL::Debug::Print. Only '\n' is interpreted; Yaul's escape sequences are
 * not. */
void dbgio_puts(const char *text);

/* Moves the dbgio_puts cursor to column x, row y. A '\n' returns to column x. */
void yaul_srl_dbgio_home(uint8_t x, uint8_t y);

__END_DECLS

#endif /* YAUL_SRL_DBGIO_H */
