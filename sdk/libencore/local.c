/*
 * libencore: Toolbox calls that are pure arithmetic on rectangles and
 * points, computed here rather than with a round trip to Mac OS
 * (annotations.yaml "local"). Written from their documented behaviour
 * (Inside Macintosh: Imaging With QuickDraw, "Rectangles" and "Points"):
 * an empty rectangle has bottom <= top or right <= left; SectRect and
 * UnionRect may be given the same rectangle as a source and the
 * destination; SectRect sets an empty result to (0, 0, 0, 0).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "Encore/Toolbox.h"

void SetRect(Rect *r, INTEGER left, INTEGER top, INTEGER right, INTEGER bottom)
{
    r->left = left;
    r->top = top;
    r->right = right;
    r->bottom = bottom;
}

void OffsetRect(Rect *r, INTEGER dh, INTEGER dv)
{
    r->left = (INTEGER)(r->left + dh);
    r->right = (INTEGER)(r->right + dh);
    r->top = (INTEGER)(r->top + dv);
    r->bottom = (INTEGER)(r->bottom + dv);
}

void InsetRect(Rect *r, INTEGER dh, INTEGER dv)
{
    r->left = (INTEGER)(r->left + dh);
    r->right = (INTEGER)(r->right - dh);
    r->top = (INTEGER)(r->top + dv);
    r->bottom = (INTEGER)(r->bottom - dv);
    if (r->bottom <= r->top || r->right <= r->left)
        r->left = r->top = r->right = r->bottom = 0;
}

Boolean EmptyRect(const Rect *r)
{
    return r->bottom <= r->top || r->right <= r->left;
}

Boolean SectRect(const Rect *a, const Rect *b, Rect *d)
{
    Rect t;
    t.left = a->left > b->left ? a->left : b->left;
    t.top = a->top > b->top ? a->top : b->top;
    t.right = a->right < b->right ? a->right : b->right;
    t.bottom = a->bottom < b->bottom ? a->bottom : b->bottom;
    if (EmptyRect(&t)) {
        d->left = d->top = d->right = d->bottom = 0;
        return false;
    }
    *d = t;
    return true;
}

void UnionRect(const Rect *a, const Rect *b, Rect *d)
{
    Rect t;
    t.left = a->left < b->left ? a->left : b->left;
    t.top = a->top < b->top ? a->top : b->top;
    t.right = a->right > b->right ? a->right : b->right;
    t.bottom = a->bottom > b->bottom ? a->bottom : b->bottom;
    *d = t;
}

Boolean PtInRect(Point p, const Rect *r)
{
    return p.h >= r->left && p.h < r->right && p.v >= r->top && p.v < r->bottom;
}

Boolean EqualRect(const Rect *a, const Rect *b)
{
    return a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}

void SetPt(Point *pt, INTEGER h, INTEGER v)
{
    pt->h = h;
    pt->v = v;
}

void AddPt(Point src, Point *dst)
{
    dst->h = (INTEGER)(dst->h + src.h);
    dst->v = (INTEGER)(dst->v + src.v);
}

void SubPt(Point src, Point *dst)
{
    dst->h = (INTEGER)(dst->h - src.h);
    dst->v = (INTEGER)(dst->v - src.v);
}

Boolean EqualPt(Point a, Point b)
{
    return a.h == b.h && a.v == b.v;
}

/* --- Pascal strings and numbers (Encore.h) --- */

#include "Encore/Encore.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void EncoreCToPStr(unsigned char *dst, const char *src)
{
    size_t n = strlen(src);
    if (n > 255)
        n = 255;
    memmove(dst + 1, src, n);
    dst[0] = (unsigned char)n;
}

void EncorePToCStr(char *dst, int cap, const unsigned char *src)
{
    int n = src[0];
    if (cap <= 0)
        return;
    if (n > cap - 1)
        n = cap - 1;
    memmove(dst, src + 1, (size_t)n);
    dst[n] = 0;
}

void EncorePStrPrintf(unsigned char *dst, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);   /* truncated to what fits */
    va_end(ap);
    EncoreCToPStr(dst, buf);
}

void NumToString(long n, unsigned char *s)
{
    char buf[24];
    snprintf(buf, sizeof buf, "%ld", (long)(int32_t)n);  /* a Mac long is 32-bit */
    EncoreCToPStr(s, buf);
}

void StringToNum(const unsigned char *s, long *n)
{
    long v = 0;
    int i = 1, neg = 0;
    if (s[0] && (s[1] == '-' || s[1] == '+'))
        neg = s[i++] == '-';
    for (; i <= s[0]; i++)
        v = v * 10 + (s[i] - '0');      /* as the Toolbox: other characters are not checked */
    *n = (int32_t)(neg ? -v : v);
}
