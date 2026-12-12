/* Maquette de syscode.h pour le banc de test PC (pas le vrai fichier de fpdoom). */
#ifndef SHIM_SYSCODE_H
#define SHIM_SYSCODE_H
#include <stdint.h>
#define KEYPAD_ENUM(X) \
	X(1, UP) X(2, DOWN) X(3, LEFT) X(4, RIGHT) X(5, CENTER) X(6, LSOFT) X(7, RSOFT) \
	X(8, STAR) X(9, HASH) X(10, DIAL) \
	X(16, 0) X(17, 1) X(18, 2) X(19, 3) X(20, 4) X(21, 5) X(22, 6) X(23, 7) X(24, 8) X(25, 9)
enum { EVENT_END = 0, EVENT_KEYDOWN, EVENT_KEYUP, EVENT_QUIT };
struct sys_display { uint16_t w1, h1, w2, h2; };
struct sys_data { struct sys_display display; uint8_t keytrn[2][64]; };
extern struct sys_data sys_data;
uint32_t sys_timer_ms(void);
void sys_wait_ms(uint32_t d);
void sys_start(void);
void sys_framebuffer(void *b);
void sys_wait_refresh(void);
void sys_start_refresh(void);
int sys_event(int *rkey);
#endif
