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

/* ---- tick hook (trampoline body generated by the builder) ---- */
#include "arrange_tick_trampoline.inc"
