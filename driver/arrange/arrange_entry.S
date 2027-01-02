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

/* ---- v33 veneers: direct-path applies + queue drain ----
 * The apply hooks patch the FIRST word of the manager's apply
 * functions; the patch jump's delay slot executes entry+4:
 *   apply_b 0x80034B80: entry+0 addiu $sp,$sp,-0x18 (displaced),
 *                       entry+4 move $t1,$a0 (delay slot, harmless)
 *   apply_a 0x80034C2C: entry+0 addiu $sp,$sp,-0x20 (displaced),
 *                       entry+4 lw $v0, 0x5b60($gp) (delay slot;
 *                       the loaded block-counter $v0 is live into
 *                       the body, so the proceed tail re-executes
 *                       the load after the C call clobbered $v0)
 *   drain   0x800345F0: entry+0 lw $v1, 0x5b68($gp) (displaced),
 *                       entry+4 addiu $sp,$sp,-0x28 (delay slot,
 *                       so SPFIX is 0x28 on the unused skip tail)
 * The C body for the applies receives (cmd_id, $ra, is_a) so it
 * can restrict the diversion to the event interpreter's apply
 * subcommands. */
.macro VENEER_PROLOGUE_APPLY impl, isa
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
    move  $a0, $a1
    lw    $a1, 76($sp)
    addiu $a2, $zero, \isa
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

/* The apply hooks cannot use VENEER_TAILS on the proceed path:
 * their displaced word is the function's stack adjustment, and
 * executing it before the shared tail would shift the tail's
 * $ra reload (76($sp)) onto the saved-$t0 slot.  The tails are
 * therefore written out by hand: reload $ra from the prologue
 * frame first, undo the prologue frame, then execute the
 * displaced stack adjustment and resume at entry+8.  The skip
 * tails return with SP back at the caller's value (the patch
 * jump's delay slot was a move / a $v0 load, no stack change). */
    .globl arrange_hook_apply_b
arrange_hook_apply_b:
    VENEER_PROLOGUE_APPLY arrange_on_apply_direct, 0
    beqz  $v0, .Lskip_arrange_hook_apply_b
    nop
    lw    $ra, 76($sp)
    addiu $sp, $sp, 80
    addiu $sp, $sp, -0x18
    j     0x80034b88
    nop
.Lskip_arrange_hook_apply_b:
    lw    $ra, 76($sp)
    addiu $sp, $sp, 80
    jr    $ra
    nop

    .globl arrange_hook_apply_a
arrange_hook_apply_a:
    VENEER_PROLOGUE_APPLY arrange_on_apply_direct, 1
    beqz  $v0, .Lskip_arrange_hook_apply_a
    nop
    lw    $ra, 76($sp)
    addiu $sp, $sp, 80
    lw    $v0, 0x5b60($gp)
    addiu $sp, $sp, -0x20
    j     0x80034c34
    nop
.Lskip_arrange_hook_apply_a:
    lw    $ra, 76($sp)
    addiu $sp, $sp, 80
    jr    $ra
    nop

/* ---- v34 veneer: direct-path finalise (snd_dfc) ----
 * The builder patches the first word of snd_dfc (0x80034DFC,
 * entry+0: addiu $sp,$sp,-0x18) with a jump here; the patch's
 * delay slot executes entry+4 (andi $a0,$a0,0xffff), so $a0 on
 * entry here is already the masked command.  The C hook
 * (arrange_on_dfc) diverts only finalises that arrive from the
 * event interpreter's sub 0x10 handler: the native start is
 * then skipped entirely and the function returns 0 (the same
 * value the native finalise returns when its record search
 * finds nothing, which the sub 0x10 handler already
 * tolerates).  On the proceed path the displaced stack
 * adjustment is replayed and execution resumes at entry+8,
 * mirroring the apply veneers' hand-written tails. */
    .globl arrange_hook_dfc
arrange_hook_dfc:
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
    move  $a1, $ra
    jal   arrange_on_dfc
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
    beqz  $v0, .Lskip_arrange_hook_dfc
    nop
    lw    $ra, 76($sp)
    addiu $sp, $sp, 80
    addiu $sp, $sp, -0x18
    j     0x80034e04
    nop
.Lskip_arrange_hook_dfc:
    lw    $ra, 76($sp)
    addiu $sp, $sp, 80
    jr    $ra
    nop

/* Drain hook: stack-switching trampoline, mirroring the builder-
 * generated tick trampoline.  The drain (0x800345F0) is called from
 * the sound manager's pump, which runs on the same small dedicated
 * stack family as the SEQ tick (see the arrange.c note on the tick
 * stack): running the C observer on the caller's stack descended
 * into live manager data and wedged the queue (cold boot stalled
 * after the logo jingle; neutralising this hook in RAM released
 * it).  The C call therefore runs on arrange_drain_stack.  At hook
 * entry the patch's delay slot (entry+4: addiu $sp,$sp,-0x28) has
 * already run, so the caller $sp saved here is entry_sp-0x28, which
 * is exactly the frame base the native body expects at entry+8. */
    .globl arrange_hook_drain
arrange_hook_drain:
    addu  $t0, $sp, $zero
    addiu $sp, $sp, -48
    addiu $t1, $zero, -8
    and   $sp, $sp, $t1
    sw    $t0, 40($sp)
    sw    $ra, 36($sp)
    sw    $gp, 32($sp)
    sw    $s7, 44($sp)
    addu  $s7, $t0, $zero
    lui   $gp, %hi(0x8007B970)
    addiu $gp, $gp, %lo(0x8007B970)
    lw    $sp, arrange_drain_stack_top
    jal   arrange_on_drain
    nop
    addu  $sp, $s7, $zero
    addiu $sp, $sp, -48
    addiu $t1, $zero, -8
    and   $sp, $sp, $t1
    lw    $ra, 36($sp)
    lw    $gp, 32($sp)
    lw    $t0, 40($sp)
    lw    $s7, 44($sp)
    addu  $sp, $t0, $zero
    lw    $v1, 0x5b68($gp)
    j     0x800345f8
    nop

/* Sub 0x08 (direct BGM play) handler stub, reached via the
 * interpreter's subcommand table (entry 0x08 redirected by the
 * candidate builder).  The native handler is a phase machine:
 * it reports 0x5002 while the pair's VAB-side block-table entry
 * is missing, 0x5004 while the SEQ-side entry is missing, and
 * 0x5006 once both exist, and the script runs the load/apply
 * subcommands for the missing phase between its calls.  With
 * the applies diverted the entries never appear and the phase
 * never advances (measured on v33: sub0E re-calling apply_b
 * endlessly for the title pair).  This stub therefore diverts
 * at the handler itself: in arrange mode for a payload pair it
 * starts the stream via arrange_on_sub08 and returns 0x5006 at
 * once, so the script skips the load/apply subcommands and
 * reaches its wait/finalise tail (the wait is released by
 * arrange_sub0d; the finalise's record search finds nothing).
 * Every other case tail-jumps to the native handler with all
 * registers untouched.  The operand byte (the pair, or the
 * 0xFE/0xFF indirect forms) is read from the stream pointer
 * cell exactly as the native handler does. */
    .globl arrange_sub08
arrange_sub08:
    lui   $v0, 0x8010
    lw    $v0, -0x23b8($v0)
    lbu   $v1, 1($v0)
    addiu $v0, $v1, -0xfe
    beqz  $v0, .Lsub08_fe
    nop
    addiu $v0, $v1, -47
    bgez  $v0, .Lsub08_native
    nop
    b     .Lsub08_call
    nop
.Lsub08_fe:
    /* The 0xFE indirect form (the title and prologue BGM
     * sequences use it): the native handler resolves the pair
     * from the default-pair cell 0x800FD7FC as (cell - 0x100).
     * Resolve it the same way and divert on the resolved pair;
     * anything that does not resolve to a plain pair command
     * stays native. */
    lui   $v0, 0x8010
    lw    $v0, -0x2804($v0)
    addiu $v0, $v0, -0x100
    andi  $v1, $v0, 0xff
    srl   $v0, $v0, 8
    addiu $v0, $v0, -0xff
    bnez  $v0, .Lsub08_native
    nop
    addiu $v0, $v1, -47
    bgez  $v0, .Lsub08_native
    nop
.Lsub08_call:
    addiu $sp, $sp, -32
    sw    $ra, 28($sp)
    sw    $gp, 24($sp)
    move  $a0, $v1
    lui   $gp, %hi(0x8007B970)
    addiu $gp, $gp, %lo(0x8007B970)
    jal   arrange_on_sub08
    nop
    lw    $ra, 28($sp)
    lw    $gp, 24($sp)
    addiu $sp, $sp, 32
    beqz  $v0, .Lsub08_native
    nop
    ori   $v0, $zero, 0x5006
    jr    $ra
    nop
.Lsub08_native:
    j     0x800c068c
    nop

/* Sub 0x0D ("wait for the driver") handler stub, reached via
 * the interpreter's subcommand table (entry 0x0D redirected by
 * the candidate builder).  The native handler polls the driver
 * status (0x80034DD8) until it becomes non-zero; for a pair
 * whose direct-path apply was diverted to the arrange stream,
 * the native sequencer never starts, the status never changes,
 * and the script waits forever -- while the arrange start
 * machine, driven by the SEQ tick the script's own loop feeds,
 * starves (measured on v33: start_ticks frozen, apply_diverts
 * climbing as the sequence was re-run).  While the diverted
 * pair's start is in flight (or it is the playing pair), this
 * stub returns the handler's completion code 0xD001 at once;
 * in every other case it tail-jumps to the native handler with
 * all registers untouched.  State fields are read by absolute
 * address (state base 0x80250800): direct_fake_pair +760,
 * start_stage +704, start_pair +712, playing +20, cur_pair +8. */
    .globl arrange_sub0d
arrange_sub0d:
    lui   $v0, 0x8025
    lw    $v0, 0x0af8($v0)
    bltz  $v0, .Lsub0d_native
    nop
    lui   $at, 0x8025
    lw    $v1, 0x0ac0($at)
    beqz  $v1, .Lsub0d_check_playing
    nop
    lw    $v1, 0x0ac8($at)
    bne   $v1, $v0, .Lsub0d_native
    nop
    b     .Lsub0d_fake
    nop
.Lsub0d_check_playing:
    lw    $v1, 0x0814($at)
    addiu $v1, $v1, -1
    bnez  $v1, .Lsub0d_native
    nop
    lw    $v1, 0x0808($at)
    bne   $v1, $v0, .Lsub0d_native
    nop
.Lsub0d_fake:
    ori   $v0, $zero, 0xd001
    jr    $ra
    nop
.Lsub0d_native:
    j     0x800c0bd0
    nop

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

    .section .text
    .set noreorder
/* v37: rec_stop (0x8003552C) and set_vol (0x80035854) observer hooks.
 * Both run on arrange_drain_stack_top (stack-switched trampoline)
 * because rec_stop is called from the sound manager's pump on its
 * small dedicated stack. */
    .globl arrange_hook_rec_stop
arrange_hook_rec_stop:
    addu  $t0, $sp, $zero
    addiu $sp, $sp, -48
    addiu $t1, $zero, -8
    and   $sp, $sp, $t1
    sw    $s7, 44($sp)
    sw    $t0, 40($sp)
    sw    $ra, 36($sp)
    sw    $gp, 32($sp)
    sw    $a0, 28($sp)
    sw    $a1, 24($sp)
    sw    $a2, 20($sp)
    sw    $a3, 16($sp)
    addu  $s7, $sp, $zero
    lui   $gp, GAME_GP_HI
    addiu $gp, $gp, GAME_GP_LO
    lw    $sp, arrange_drain_stack_top
    jal   arrange_on_rec_stop
    nop
    addu  $sp, $s7, $zero
    lw    $a3, 16($sp)
    lw    $a2, 20($sp)
    lw    $a1, 24($sp)
    lw    $a0, 28($sp)
    lw    $gp, 32($sp)
    lw    $ra, 36($sp)
    lw    $t0, 40($sp)
    lw    $s7, 44($sp)
    addu  $sp, $t0, $zero
    sw    $s0, 16($sp)
    j     0x80035534
    nop

    .globl arrange_hook_seq_keyon
arrange_hook_seq_keyon:
    /* v38: Hook real SpuVmKeyOn at 0x80048028 (v37 mistakenly hooked
     * 0x80048E84 which is SpuVmSetSeqVol).
     * Patch at 0x80048028: j arrange_hook_seq_keyon
     * Delay slot 0x8004802C: addiu $sp, $sp, -320 (already ran!)
     * Displaced word at 0x8004802C: move $v1, $a0 (addu $v1, $a0, $zero)
     * Save caller regs inside the freshly allocated 320-byte frame at
     * 0($sp)..31($sp) so zero extra bytes are pushed on the tick stack. */
    sw    $s7, 28($sp)
    sw    $ra, 24($sp)
    sw    $gp, 20($sp)
    sw    $a0, 16($sp)
    sw    $a1, 12($sp)
    sw    $a2, 8($sp)
    sw    $a3, 4($sp)
    addu  $s7, $sp, $zero
    lui   $gp, GAME_GP_HI
    addiu $gp, $gp, GAME_GP_LO
    lw    $sp, arrange_drain_stack_top
    jal   arrange_on_seq_keyon
    nop
    addu  $sp, $s7, $zero
    lw    $a3, 4($sp)
    lw    $a2, 8($sp)
    lw    $a1, 12($sp)
    lw    $a0, 16($sp)
    lw    $gp, 20($sp)
    lw    $ra, 24($sp)
    lw    $s7, 28($sp)
    beqz  $v0, .Lskip_seq_keyon
    nop
    addu  $v1, $a0, $zero
    j     0x80048030
    nop
.Lskip_seq_keyon:
    addiu $sp, $sp, 320
    jr    $ra
    nop

/* v39: 2-way XA/CD mutex trampolines at 0x80033524 (XA_play_A) and
 * 0x8003359C (XA_play_B).  Delay slots (0x80033528: ori $v0, 5 and
 * 0x800335A0: andi $v1, $a3, 0xff) run before entering the veneer,
 * so $v0/$v1 are saved alongside $a0..$a3 before switching to
 * arrange_drain_stack_top and draining S->cd_busy. */
    .globl arrange_hook_xa_a
arrange_hook_xa_a:
    addu  $t0, $sp, $zero
    addiu $sp, $sp, -56
    addiu $t1, $zero, -8
    and   $sp, $sp, $t1
    sw    $s7, 52($sp)
    sw    $t0, 48($sp)
    sw    $ra, 44($sp)
    sw    $gp, 40($sp)
    sw    $a0, 36($sp)
    sw    $a1, 32($sp)
    sw    $a2, 28($sp)
    sw    $a3, 24($sp)
    sw    $v0, 20($sp)
    sw    $v1, 16($sp)
    addu  $s7, $sp, $zero
    lui   $gp, GAME_GP_HI
    addiu $gp, $gp, GAME_GP_LO
    lw    $sp, arrange_drain_stack_top
    jal   arrange_on_xa_enter
    nop
    addu  $sp, $s7, $zero
    lw    $v1, 16($sp)
    lw    $v0, 20($sp)
    lw    $a3, 24($sp)
    lw    $a2, 28($sp)
    lw    $a1, 32($sp)
    lw    $a0, 36($sp)
    lw    $gp, 40($sp)
    lw    $ra, 44($sp)
    lw    $t0, 48($sp)
    lw    $s7, 52($sp)
    addu  $sp, $t0, $zero
    addiu $sp, $sp, -0x20
    j     0x8003352c
    nop

    .globl arrange_hook_xa_b
arrange_hook_xa_b:
    addu  $t0, $sp, $zero
    addiu $sp, $sp, -56
    addiu $t1, $zero, -8
    and   $sp, $sp, $t1
    sw    $s7, 52($sp)
    sw    $t0, 48($sp)
    sw    $ra, 44($sp)
    sw    $gp, 40($sp)
    sw    $a0, 36($sp)
    sw    $a1, 32($sp)
    sw    $a2, 28($sp)
    sw    $a3, 24($sp)
    sw    $v0, 20($sp)
    sw    $v1, 16($sp)
    addu  $s7, $sp, $zero
    lui   $gp, GAME_GP_HI
    addiu $gp, $gp, GAME_GP_LO
    lw    $sp, arrange_drain_stack_top
    jal   arrange_on_xa_enter
    nop
    addu  $sp, $s7, $zero
    lw    $v1, 16($sp)
    lw    $v0, 20($sp)
    lw    $a3, 24($sp)
    lw    $a2, 28($sp)
    lw    $a1, 32($sp)
    lw    $a0, 36($sp)
    lw    $gp, 40($sp)
    lw    $ra, 44($sp)
    lw    $t0, 48($sp)
    lw    $s7, 52($sp)
    addu  $sp, $t0, $zero
    addiu $sp, $sp, -0x20
    j     0x800335a4
    nop

/* v39g: 2-way CD mutex trampoline at 0x80032C08 (native cd_prepare).
 * Patch replaces 0x80032C08 (lui $v0, 0x8010) with j arrange_hook_cd_prepare
 * and 0x80032C0C (lw $v0, -7472($v0)) with nop.  5th arg req_ptr is at
 * 16($sp) of the caller's stack. */
    .globl arrange_hook_cd_prepare
arrange_hook_cd_prepare:
    addu  $t0, $sp, $zero
    addiu $sp, $sp, -48
    addiu $t1, $zero, -8
    and   $sp, $sp, $t1
    sw    $s7, 44($sp)
    sw    $t0, 40($sp)
    sw    $ra, 36($sp)
    sw    $gp, 32($sp)
    sw    $a0, 28($sp)
    sw    $a1, 24($sp)
    sw    $a2, 20($sp)
    sw    $a3, 16($sp)
    addu  $s7, $sp, $zero
    lw    $a0, 312($t0)
    lui   $gp, GAME_GP_HI
    addiu $gp, $gp, GAME_GP_LO
    lw    $sp, arrange_drain_stack_top
    jal   arrange_on_cd_prepare
    nop
    addu  $sp, $s7, $zero
    lw    $a3, 16($sp)
    lw    $a2, 20($sp)
    lw    $a1, 24($sp)
    lw    $a0, 28($sp)
    lw    $gp, 32($sp)
    lw    $ra, 36($sp)
    lw    $t0, 40($sp)
    lw    $s7, 44($sp)
    addu  $sp, $t0, $zero
    lui   $v0, 0x8010
    lw    $v0, -7472($v0)
    j     0x80032c14
    nop
