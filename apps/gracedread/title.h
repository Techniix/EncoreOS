/* Grace & Dread: the title, over the whole window (title.c). */
#ifndef FW_TITLE_H
#define FW_TITLE_H
#include "pages.h"

/* stage: the world that lies there; choose: with the menu; secs: since it
   came up */
void fw_title_draw(const FwWorld *stage, const FwPages *p, int choose, uint32_t *px, int stride, int w, int h, int threads, double secs, uint32_t frame);
int fw_title_hit(int x, int y);       /* PB_*, 0 nothing */
/* how the stage was last seen, for what is heard of it; 0: not yet */
int fw_title_view(FwView *v);

#endif
