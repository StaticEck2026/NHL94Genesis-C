/* The NHL 94 Deluxe Edition title (deluxetitle.c): the Title page row's Deluxe Edition choice, drawn over the whole picture while
 * the cartridge's title runs, as the NHL 94 Genesis ROM's deluxetitle mod shows it. */
#ifndef DELUXETITLE_H
#define DELUXETITLE_H
#include <stdint.h>

struct mdrt_vdp;
void deluxetitle_set(int on);
int deluxetitle_on(void);
int deluxetitle_ready(void);             /* (its art read: the deluxe-title folder beside the program, or DELUXE_TITLE_DIR) */
/* the whole picture as it is about to show (out: w x h, opitch a line; wide 1 for 16:9): the Deluxe Edition title in its place
 * while the cartridge's title is up, at square pixels (299 or 398 wide): the picture's width returned (w: left as it was) */
/* the Deluxe Edition's credits as the cartridge's Strings at a 68k address rom_ptr reads: 0 = the first page (made afresh for
 * the mods on now), 1 = the rest (title.c's CreditsList); for an extension's own title that runs them its own way */
uint32_t deluxetitle_credits(int list);
int deluxetitle_present(const struct mdrt_vdp *v, uint32_t *out, int opitch, int w, int h, int wide);

#endif
