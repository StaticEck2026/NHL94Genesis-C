#ifndef PCPALFIX_H
#define PCPALFIX_H
#include <stdint.h>
/* NHL 95 PC's jerseys as Abdul fixed them: side 0 HOMEPALS, 1 AWAYPALS; records: teams records of 448 bytes, as read from the disc */
void pcpal_fix(int side, uint8_t *records, int teams);
#endif
