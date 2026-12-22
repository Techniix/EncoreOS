| SPDX-License-Identifier: GPL-2.0-or-later
|
| EncoreOS Sleep: Special > Sleep puts the PC to sleep.
|
| Mac OS 9 offers Sleep in the Finder's Special menu, but on EncoreOS's
| machine, which has none of Apple's power hardware, its Power Manager
| only answers "Your computer cannot be put into sleep until the case is
| closed". It says so with a notification (Notification Manager), after
| any request to sleep, whoever made it.
|
| This system extension ('INIT', 68k, as extensions of this kind are)
| patches _NMInstall. A notification with exactly that text is emptied (no
| text, sound, icon or mark: the caller's response procedure still runs)
| and a counter goes up. EncoreOS Disks watches the counter (Gestalt
| 'EnSl' gives its address) and asks EncoreOS to put the PC to sleep
| (power.sleep over the Bridge).
|
| The text is read from the running system at startup ('STR#' -20981, item
| 5, in the System file), so this works in every language and nothing of
| Apple's is in this file. A system without that string is left alone.

	.equ	kList, -20981
	.equ	kItem, 5
	| NMRec (Inside Macintosh: Processes, Notification Manager)
	.equ	nmMark, 14
	.equ	nmIcon, 16
	.equ	nmSound, 20
	.equ	nmStr, 24

	.text
start:	bra.s	install
	.word	0
	.ascii	"INIT"
	.word	0, 0

install:
	movem.l	%d0-%d7/%a0-%a6, -(%sp)
	subq.l	#4, %sp
	move.l	#0x53545223, -(%sp)	| 'STR#'
	move.w	#kList, -(%sp)
	.word	0xA9A0			| GetResource
	move.l	(%sp)+, %d7
	beq	done
	move.l	%d7, %a3
	move.l	(%a3), %a3		| nothing below moves memory until it is copied
	cmp.w	#kItem, (%a3)+
	blt	done
	move.w	#kItem - 2, %d1
	moveq	#0, %d0
skip:	move.b	(%a3), %d0
	lea	1(%a3, %d0.w), %a3
	dbra	%d1, skip
	tst.b	(%a3)
	beq	done
	lea	-256(%sp), %sp		| the string, while memory is allocated
	move.l	%sp, %a0
	move.b	(%a3), %d0
save:	move.b	(%a3)+, (%a0)+
	dbra	%d0, save

	move.l	#block_end - block, %d0
	.word	0xA71E			| NewPtrSysClear
	bne.s	nomem
	move.l	%a0, %a2
	lea	block(%pc), %a1
	move.w	#block_end - block - 1, %d0
copy:	move.b	(%a1)+, (%a0)+
	dbra	%d0, copy
	lea	text - block(%a2), %a0
	move.l	%sp, %a1
	moveq	#0, %d0
	move.b	(%a1), %d0
fill:	move.b	(%a1)+, (%a0)+
	dbra	%d0, fill
	move.w	#0xA05E, %d0		| _NMInstall
	.word	0xA346			| GetOSTrapAddress
	move.l	%a0, old_nminstall - block(%a2)
	lea	new_nminstall - block(%a2), %a0
	move.w	#0xA05E, %d0
	.word	0xA247			| SetOSTrapAddress (flushes the caches)
	lea	gestalt - block(%a2), %a0
	move.l	#0x456E536C, %d0	| 'EnSl'
	.word	0xA3AD			| NewGestalt
nomem:	lea	256(%sp), %sp
done:	movem.l	(%sp)+, %d0-%d7/%a0-%a6
	rts

	.align	2
block:
requests:	.long	0		| requests to sleep since startup
old_nminstall:	.long	0

| pascal OSErr gestalt(OSType selector, long *response)
gestalt:
	move.l	4(%sp), %a0
	lea	requests(%pc), %a1
	move.l	%a1, (%a0)
	move.l	(%sp)+, %a0
	addq.l	#8, %sp
	clr.w	(%sp)
	jmp	(%a0)

| OSErr NMInstall(NMRecPtr: A0)
new_nminstall:
	movem.l	%d0-%d1/%a0-%a2, -(%sp)
	move.l	nmStr(%a0), %d0
	beq.s	pass
	move.l	%d0, %a1
	lea	text(%pc), %a2
	moveq	#0, %d1
	move.b	(%a2), %d1
same:	cmpm.b	(%a1)+, (%a2)+
	dbne	%d1, same
	bne.s	pass
	clr.l	nmStr(%a0)
	clr.l	nmSound(%a0)
	clr.l	nmIcon(%a0)
	clr.w	nmMark(%a0)
	lea	requests(%pc), %a1
	addq.l	#1, (%a1)
pass:	movem.l	(%sp)+, %d0-%d1/%a0-%a2
	move.l	old_nminstall(%pc), -(%sp)
	rts

	.align	2
text:	.space	256			| the Power Manager's refusal, a Pascal string
block_end:
