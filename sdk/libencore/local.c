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
