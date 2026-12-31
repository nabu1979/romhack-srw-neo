/* Hook trampolines for the SRW-NEW arrange resident.
 *
 * Each hook site in the native BOOT code has its first word
 * replaced (by a loader contract patch) with a `j` to the
 * trampoline here.  The patched jump's delay slot executes the
 * original entry+4 instruction before the trampoline runs; for
 * the issue/stop functions that is the prologue's stack
 * adjustment (`addiu $sp, $sp, -0x40`).  The trampoline
 * therefore treats the SP it sees on entry as the hooked
 * function's frame SP, executes the displaced entry word
 * itself, and resumes at entry+8.  On the skip path (the C hook
 * returned 0) it adds the hook's SPFIX back to undo the
 * delay-slot stack adjustment before returning to the caller.
 * A plain `j` patch (not `jal`) keeps the caller's $ra intact.
 *
 * Displaced words (verified against the original BOOT):
 *   issue   0x80034170: lw $v0, 0x5b68($gp)   (0x8f825b68)
 *   stop    0x800342D4: lw $v0, 0x5b68($gp)   (0x8f825b68)
 *   drvinit 0x80033F4C: jal 0x800432E0        (engine open call)
 *
 * While the C body runs, $gp is the native sound module's fixed
 * GP (0x8007B970, from gp+0x5B68 == 0x800814D8).  The caller's
 * registers are restored before the displaced word and the
 * resume jump.  (An earlier revision of this file patched with
 * `jal` and resumed at entry+4: the patch jump's delay slot ran
 * the prologue's stack adjustment a first time and the resumed
 * prologue ran it again, and the `jal` overwrote the caller's
 * $ra, corrupting the hooked function's frame.  That version
 * hung the boot inside the native issue loop.)
 *
 * The C code calls the native functions through
 * native_issue_real / native_stop_real, which execute the
 * displaced word and jump to entry+4 (the stack adjustment
 * still has to run on that path).  They run with the
 * veneer-installed GP.
 */
    .set noreorder
    .set noat
    .text

#define GAME_GP_HI 0x8008
#define GAME_GP_LO -18064

    .globl native_issue_real
native_issue_real:
    lw   $v0, 0x5b68($gp)
    j    0x80034174
    nop

    .globl native_stop_real
native_stop_real:
    lw   $v0, 0x5b68($gp)
    j    0x800342d8
    nop

/* Veneer prologue: save the caller context, install the module
 * GP, call the C impl.  On return, restore everything except
 * $v0 (the proceed flag) and $ra/$sp (handled by the resume /
 * skip tails after the displaced word). */
.macro VENEER_PROLOGUE impl
    addiu $sp, $sp, -80
    sw    $ra, 76($sp)
    sw    $gp, 72($sp)
    sw    $a0, 68($sp)
    sw    $a1, 64($sp)
    sw    $a2, 60($sp)
    sw    $a3, 56($sp)
    sw    $t0, 52($sp)
    sw    $t1, 48($sp)
    sw    $t2, 44($sp)
    sw    $v1, 40($sp)
    sw    $at, 36($sp)
    addiu $t0, $sp, 80
    sw    $t0, 32($sp)
    lui   $gp, GAME_GP_HI
    addiu $gp, $gp, GAME_GP_LO
    jal   \impl
    nop
    lw    $a0, 68($sp)
    lw    $a1, 64($sp)
    lw    $a2, 60($sp)
    lw    $a3, 56($sp)
    lw    $t0, 52($sp)
    lw    $t1, 48($sp)
    lw    $t2, 44($sp)
    lw    $v1, 40($sp)
    lw    $at, 36($sp)
    lw    $gp, 72($sp)
.endm

/* Tails: resume at entry+8 with the frame SP as seen on entry;
 * skip returns to the caller with the delay-slot stack
 * adjustment undone.  SP is restored arithmetically: no scratch
 * register is available here, because every register the tails
 * touched would be a non-restored clobber for the caller (an
 * earlier revision reloaded SP through $t9, which the game's
 * event interpreter keeps live across the issue call; that
 * version hung the boot after the first hooked issue). */
.macro VENEER_TAILS name, resume, spfix
    j     .Lresume_\name
    nop
.Lskip_\name:
    lw    $ra, 76($sp)
    addiu $sp, $sp, 80 + \spfix
    jr    $ra
    nop
.Lresume_\name:
    lw    $ra, 76($sp)
    addiu $sp, $sp, 80
    j     \resume
    nop
.endm

    .globl arrange_hook_issue
arrange_hook_issue:
    VENEER_PROLOGUE arrange_on_issue
    beqz  $v0, .Lskip_arrange_hook_issue
    nop
    lw    $v0, 0x5b68($gp)
    VENEER_TAILS arrange_hook_issue, 0x80034178, 0x40

    .globl arrange_hook_stop
arrange_hook_stop:
    VENEER_PROLOGUE arrange_on_stop
    beqz  $v0, .Lskip_arrange_hook_stop
    nop
    lw    $v0, 0x5b68($gp)
    VENEER_TAILS arrange_hook_stop, 0x800342dc, 0x40

/* Diagnostic veneer for the issue hook: full register/GP/stack
 * veneer mechanics but no C call (forces the native path).
 * Bisects the veneer mechanics against the C body's execution. */
    .globl arrange_hook_issue_nocall
arrange_hook_issue_nocall:
    addiu $sp, $sp, -80
    sw    $ra, 76($sp)
    sw    $gp, 72($sp)
    sw    $a0, 68($sp)
    sw    $a1, 64($sp)
    sw    $a2, 60($sp)
    sw    $a3, 56($sp)
    sw    $t0, 52($sp)
    sw    $t1, 48($sp)
    sw    $t2, 44($sp)
    sw    $v1, 40($sp)
    sw    $at, 36($sp)
    addiu $t0, $sp, 80
    sw    $t0, 32($sp)
    lui   $gp, GAME_GP_HI
    addiu $gp, $gp, GAME_GP_LO
    lw    $a0, 68($sp)
    lw    $a1, 64($sp)
    lw    $a2, 60($sp)
    lw    $a3, 56($sp)
    lw    $t0, 52($sp)
    lw    $t1, 48($sp)
    lw    $t2, 44($sp)
    lw    $v1, 40($sp)
    lw    $at, 36($sp)
    lw    $gp, 72($sp)
    addiu $v0, $zero, 1
    lw    $v0, 0x5b68($gp)
    VENEER_TAILS arrange_hook_issue_nocall, 0x80034178, 0x40

/* Diagnostic passthrough for the issue hook: displaced word
 * and resume at entry+8, no C call, no stack use.  The patch
 * jump's delay slot has already executed entry+4 (the stack
 * adjustment), exactly as for the full veneers. */
    .globl arrange_hook_passthrough
arrange_hook_passthrough:
    lw    $v0, 0x5b68($gp)
    j     0x80034178
    nop

    .globl arrange_hook_driver_init
arrange_hook_driver_init:
    VENEER_PROLOGUE arrange_on_driver_init
    beqz  $v0, .Lskip_arrange_hook_driver_init
    nop
    jal   0x800432e0
    nop
    VENEER_TAILS arrange_hook_driver_init, 0x80033f54, 0

/* ---- sound-option setter veneers ----
 * The BOOT patches replace the FIRST word of each native sound
 * setter with a jump here: mono setter 0x800432CC ->
 * arrange_setter_mono, stereo setter 0x800432E0 ->
 * arrange_setter_stereo.  Each veneer first checks $ra against
 * the return addresses of the game's sound-setting apply paths
 * (the title/options apply function 0x800D2F98 and the two map
 * overlays, Phase A; $ra = jal site + 8 on MIPS): a call from
 * one of those sites is a
 * user-confirmed apply of that setter's value, so the C body
 * latches it (arrange_on_apply).  Any other caller (driver
 * init's stereo default, this resident's own driver-init
 * veneer) just gets the setter body.  The body replicates the
 * original setter exactly -- store to the driver mono flag at
 * 0x80081420 -- with the mono setter's write value fixed to 0
 * (the stereo-fixed output patch, previously a one-word edit
 * of the same instruction).  $ra is preserved throughout and
 * the veneer returns straight to the game's caller.  The
 * register check clobbers only $t0 (caller-saved; the original
 * setters are leaf functions clobbering $v0/$at). */
    .globl arrange_setter_mono
arrange_setter_mono:
    li    $t0, 0x800d2fe8
    beq   $ra, $t0, .Lapply_mono
    nop
    li    $t0, 0x8013b8f4
    beq   $ra, $t0, .Lapply_mono
    nop
    li    $t0, 0x8014b6ac
    beq   $ra, $t0, .Lapply_mono
    nop
    j     .Lsetter_mono_body
    nop
.Lapply_mono:
    addiu $sp, $sp, -32
    sw    $ra, 28($sp)
    sw    $gp, 24($sp)
    lui   $gp, GAME_GP_HI
    addiu $gp, $gp, GAME_GP_LO
    addiu $a0, $zero, 1
    jal   arrange_on_apply
    nop
    lw    $ra, 28($sp)
    lw    $gp, 24($sp)
    addiu $sp, $sp, 32
.Lsetter_mono_body:
    addiu $v0, $zero, 0
    lui   $at, 0x8008
    sh    $v0, 0x1420($at)
    jr    $ra
    nop

    .globl arrange_setter_stereo
arrange_setter_stereo:
    li    $t0, 0x800d2fd8
    beq   $ra, $t0, .Lapply_stereo
    nop
    li    $t0, 0x8013b8e4
    beq   $ra, $t0, .Lapply_stereo
    nop
    li    $t0, 0x8014b69c
    beq   $ra, $t0, .Lapply_stereo
    nop
    j     .Lsetter_stereo_body
    nop
.Lapply_stereo:
    addiu $sp, $sp, -32
    sw    $ra, 28($sp)
    sw    $gp, 24($sp)
    lui   $gp, GAME_GP_HI
    addiu $gp, $gp, GAME_GP_LO
    addiu $a0, $zero, 0
    jal   arrange_on_apply
    nop
    lw    $ra, 28($sp)
    lw    $gp, 24($sp)
    addiu $sp, $sp, 32
.Lsetter_stereo_body:
    lui   $at, 0x8008
    sh    $zero, 0x1420($at)
    jr    $ra
    nop

/* ---- tick hook (trampoline body generated by the builder) ---- */
#include "arrange_tick_trampoline.inc"

#ifdef ARRANGE_DIAG
    /* ---- diagnostic exception recorder (stage-3 blocker work) ----
     * Installed over the RAM exception vector word 0 by
     * arrange_on_driver_init.  Uses only $k0/$k1, records into the
     * fixed record at 0x80250C20 (the tail of the owned metadata
     * range; see arrange.c for why it lives there), and chains to
     * the kernel handler with the original vector's contract
     * ($k0 = 0x0C80).  Record layout (word offsets):
     *   +0x00 magic (arrange_init), +0x04 heartbeat,
     *   +0x08 non-interrupt exception count, +0x0C first flag,
     *   +0x10 first Cause, +0x14 first EPC,
     *   +0x18 last Cause, +0x1C last EPC, +0x20 last BadVAddr,
     *   +0x24 last SR, +0x28 last ra, +0x2C last sp,
     *   +0x30 last a0, +0x34 last a1, +0x38 last t9, +0x3C last gp. */
    .globl exc_stub
exc_stub:
    .set  noreorder
    lui   $k1, 0x8025
    addiu $k1, $k1, 0x0c20      /* record base 0x80250C20 */
    lw    $k0, 0x04($k1)        /* heartbeat */
    nop
    addiu $k0, $k0, 1
    sw    $k0, 0x04($k1)
    mfc0  $k0, $13              /* Cause */
    nop
    andi  $k0, $k0, 0x7c
    beqz  $k0, exc_chain        /* interrupt: heartbeat only */
    nop
    lw    $k0, 0x08($k1)        /* exception count */
    nop
    addiu $k0, $k0, 1
    sw    $k0, 0x08($k1)
    mfc0  $k0, $13
    nop
    sw    $k0, 0x18($k1)        /* last Cause */
    mfc0  $k0, $14              /* EPC */
    nop
    sw    $k0, 0x1c($k1)        /* last EPC */
    mfc0  $k0, $8               /* BadVAddr */
    nop
    sw    $k0, 0x20($k1)
    mfc0  $k0, $12              /* SR */
    nop
    sw    $k0, 0x24($k1)
    sw    $ra, 0x28($k1)
    sw    $sp, 0x2c($k1)
    sw    $a0, 0x30($k1)
    sw    $a1, 0x34($k1)
    sw    $t9, 0x38($k1)
    sw    $gp, 0x3c($k1)
    lw    $k0, 0x0c($k1)        /* first flag */
    nop
    bnez  $k0, exc_first_done
    nop
    lw    $k0, 0x18($k1)
    nop
    sw    $k0, 0x10($k1)        /* first Cause */
    lw    $k0, 0x1c($k1)
    nop
    sw    $k0, 0x14($k1)        /* first EPC */
    addiu $k0, $zero, 1
    sw    $k0, 0x0c($k1)
exc_first_done:
    /* Ring of the last 8 exception contexts at 0x80250B00,
     * head counter at 0x80250BC0.  Entry (24 bytes):
     * [cause, epc, badv, ra, sp, t9].  The summary record above
     * only keeps the most recent entry, which a nested-exception
     * cascade overwrites; the ring preserves the sequence so the
     * FIRST fault of a cascade stays visible. */
    lui   $k1, 0x8025
    addiu $k1, $k1, 0x0bc0      /* head counter address */
    lw    $k0, 0($k1)
    nop
    addiu $k0, $k0, 1
    sw    $k0, 0($k1)
    addiu $k0, $k0, -1
    andi  $k0, $k0, 7
    sll   $k0, $k0, 3
    addiu $k1, $k1, -0x00c0      /* 0x80250B00 ring base */
    addu  $k1, $k1, $k0
    sll   $k0, $k0, 1
    addu  $k1, $k1, $k0         /* base + slot*24 */
    mfc0  $k0, $13
    nop
    sw    $k0, 0($k1)
    mfc0  $k0, $14
    nop
    sw    $k0, 4($k1)
    mfc0  $k0, $8
    nop
    sw    $k0, 8($k1)
    sw    $ra, 12($k1)
    sw    $sp, 16($k1)
    sw    $t9, 20($k1)
exc_chain:
    addiu $k0, $zero, 0x0c80
    jr    $k0
    nop
    .set  reorder
#endif /* ARRANGE_DIAG */
