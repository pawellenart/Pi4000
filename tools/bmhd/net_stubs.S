/* net_stubs.S — uaenet.device (net.c): register entry points.
 * exec calls the device vectors with a6 = device base; C takes stack
 * arguments; d2-d7/a2-a6 survive it.
 * SPDX-License-Identifier: MIT
 */
        .text
        .globl  uns_open, uns_close, uns_expunge, uns_null, uns_beginio, uns_abortio
        .globl  uns_irq, uns_soft, net_call_copy

| a1 = io, d0 = unit, d1 = flags
uns_open:
        move.l  %d1,-(%sp)
        move.l  %d0,-(%sp)
        move.l  %a1,-(%sp)
        move.l  %a6,-(%sp)
        jsr     net_open
        lea     16(%sp),%sp
        rts
uns_close:
        move.l  %a1,-(%sp)
        move.l  %a6,-(%sp)
        jsr     net_close
        addq.l  #8,%sp
        rts
uns_expunge:
uns_null:
        moveq   #0,%d0
        rts
uns_beginio:
        move.l  %a1,-(%sp)
        move.l  %a6,-(%sp)
        jsr     net_beginio
        addq.l  #8,%sp
        rts
uns_abortio:
        move.l  %a1,-(%sp)
        move.l  %a6,-(%sp)
        jsr     net_abortio
        addq.l  #8,%sp
        rts
| interrupt server: a1 = is_Data; d0 = 0, Z set: the next server runs too
uns_irq:
        move.l  %a1,-(%sp)
        jsr     net_irq
        addq.l  #4,%sp
        moveq   #0,%d0
        rts
| software interrupt: a1 = is_Data
uns_soft:
        move.l  %a1,-(%sp)
        jsr     net_soft
        addq.l  #4,%sp
        moveq   #0,%d0
        rts
| net_call_copy(fn, to, from, n): the stack's buffer function
| (a0 = to, a1 = from, d0 = n) -> d0 = TRUE / FALSE
net_call_copy:
        movem.l %d2-%d7/%a2-%a6,-(%sp)
        move.l  48(%sp),%a2
        move.l  52(%sp),%a0
        move.l  56(%sp),%a1
        move.l  60(%sp),%d0
        jsr     (%a2)
        movem.l (%sp)+,%d2-%d7/%a2-%a6
        rts
