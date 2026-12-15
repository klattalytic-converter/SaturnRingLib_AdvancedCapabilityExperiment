#ifndef CALYPONE_SRL_H
#define CALYPONE_SRL_H

#ifdef __cplusplus
extern "C" {
#endif

void *	calypone_srl_alloc(unsigned int size);
void	calypone_srl_free(void * ptr);
void	calypone_srl_add_vblank(void (*handler)(void));
void	calypone_srl_synchronize(void);
void	calypone_srl_cd_init(void);

void	pcmsys_set_stream_vblank(void (*handler)(void));

#ifdef __cplusplus
}
#endif

#endif
