#include "arrange.h"

struct arrange_state *const arrange_state_ptr =
    (struct arrange_state *)(uintptr_t)ARRANGE_STATE_ADDR;

#define S (arrange_state_ptr)

/* Private stack for the arrange_tick call chain.
 *
 * Measured root cause of the stage-3 start crash: the native tick
 * (SEQ engine update, 0x80041788) runs on a small dedicated stack in
 * the 0x8005Bxxx BSS region.  A cd_prepare entered from that context
 * sits at sp=0x8005B710, while every native caller of cd_prepare
 * runs on the main stack (sp=0x801FFxxx).  cd_prepare's 296-byte
 * frame, plus the pump/CD_WAIT chain below it, descends into live
 * CD-subsystem and dispatcher data under that small stack (e.g. the
 * words at 0x8005B640..0x8005B670) and overwrites the dispatcher's
 * saved stack pointer.  The next dispatcher cycle then entered the
 * tick with sp=2 (resp. -70 at the fault): AdES at the tick
 * prologue store (EPC 0x80041798, BadVAddr = sp+0x44 =
 * 0xFFFFFFFE) or an AdEL fetch at 0xFFFFFFFF.  The tick trampoline
 * therefore switches to this private stack for the C call and
 * restores the game stack afterwards. */
static uint8_t arrange_tick_stack[6656] __attribute__((aligned(8)));
uint8_t *arrange_tick_stack_top =
    arrange_tick_stack + sizeof arrange_tick_stack;

/* Private stack for the arrange_on_drain call chain (1536 bytes,
 * carved out of the former tick-stack reservation so the total BSS
 * is unchanged).  The queue drain 0x800345F0 is called from the
 * sound manager's pump on the same small-stack context as the tick;
 * the first drain veneer ran arrange_on_drain on the caller's stack
 * and wedged the manager queue (v33 cold boot stalled after the
 * logo jingle; neutralising the drain hook in RAM released it,
 * neutralising the two apply hooks did not). */
static uint8_t arrange_drain_stack[1536] __attribute__((aligned(8)));
uint8_t *arrange_drain_stack_top =
    arrange_drain_stack + sizeof arrange_drain_stack;
#define MODE_NORMAL 0u
#define MODE_ARRANGE 1u
#define MAGIC 0x3141524eu /* 'NAR1' */

/* Diagnostic breadcrumb ring (16 entries) at 0x80250BC4, head
 * counter at 0x80250C04: records the last arrange_tick / start_service
 * / cd_service waypoints so a freeze can be localized to the code
 * between the final two crumbs.  Diagnostic builds only
 * (-DARRANGE_DIAG); a no-op in production builds. */
#ifdef ARRANGE_DIAG
#define CRUMB(n) do { \
    volatile uint32_t *cr_ = (volatile uint32_t *)(uintptr_t)0x80250BC4u; \
    uint32_t h_ = *(volatile uint32_t *)(uintptr_t)0x80250C04u; \
    cr_[h_ & 15u] = (uint32_t)(n); \
    *(volatile uint32_t *)(uintptr_t)0x80250C04u = h_ + 1u; \
} while (0)
#else
#define CRUMB(n) do { } while (0)
#endif


typedef uint32_t (*prepare_fn)(uint32_t, uint32_t, uint32_t, uint32_t,
                               uint32_t *);
typedef uint32_t (*pump_fn)(uint32_t *);
typedef void (*wait_fn)(uint32_t, uint32_t);

/* Provided by arrange_entry.S: call the native functions past
 * their hooked first words, with the veneer-installed GP. */
void native_issue_real(uint32_t a0, uint32_t a1);
void native_stop_real(uint32_t a0, uint32_t a1);

static void __attribute__((unused)) native_issue(uint32_t a0, uint32_t a1)
{
    native_issue_real(a0, a1);
}

static void __attribute__((unused)) native_stop(uint32_t a0, uint32_t a1)
{
    native_stop_real(a0, a1);
}

static uint32_t cd_prepare(uint32_t file, uint32_t buf, uint32_t off,
                           uint32_t size, uint32_t *req)
{
    return ((prepare_fn)(uintptr_t)NATIVE_CD_PREPARE)(file, buf, off,
                                                      size, req);
}

static uint32_t cd_pump(uint32_t *req)
{
    return ((pump_fn)(uintptr_t)NATIVE_CD_PUMP)(req);
}

static void cd_wait(void)
{
    ((wait_fn)(uintptr_t)NATIVE_CD_WAIT)(0, 0);
}

static void mem_zero(void *dst, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    uint32_t i;
    for (i = 0; i < n; i++) d[i] = 0;
}

static uint32_t ring_addr(unsigned ch)
{
    return ch ? ARRANGE_SPU_RING_R : ARRANGE_SPU_RING_L;
}

static uint32_t voice_mask(void)
{
    return (1u << ARRANGE_VOICE_L) | (1u << ARRANGE_VOICE_R);
}

/* v33 diagnostic event ring in the state struct.  Written by
 * the hook paths so a stuck sequence can be reconstructed
 * after the fact from a memory dump.  Event codes:
 * 1=sub08 (a=pair, b=ret), 2=apply_direct divert (a=cmd,
 * b=is_a tag), 3=begin_start (a=payload, b=pair), 4=hard_stop,
 * 8=start abort (a=stage: 1=header validation, 0xB=CD timeout;
 * b=start_pair), 9=finish_start (a=pair). */
static void evlog(uint32_t code, uint32_t a, uint32_t b)
{
    uint32_t i = S->ev_head & 31u;
    S->ev_ring[i][0] = (code << 24) | (a & 0xFFFFFFu);
    S->ev_ring[i][1] = b;
    S->ev_head = S->ev_head + 1u;
}

/* ------------------------------------------------------------------ */
/* Mode flag                                                           */
/* ------------------------------------------------------------------ */

static uint32_t sys_loaded(void)
{
    const volatile uint32_t *st =
        (const volatile uint32_t *)(uintptr_t)ARRANGE_SYS_STRUCT;
    /* SYS expansion is 0x20E8 bytes; an unloaded structure is all
     * zero (Phase A observation R_title).  Probe spread words. */
    return (st[0] | st[0x40] | st[0x400] | st[0x800]) != 0;
}

static uint32_t read_mode(void)
{
    /* The setting is owned by opt_latch, and only by opt_latch
     * (mode specification decided by the user, 2027-01-01):
     * a session always starts in NORMAL, and the mode changes
     * only when the user changes the setting in an options
     * screen during that session -- the title options or the
     * in-map system settings, both of which reach
     * arrange_on_apply through the setter veneers.  The saved
     * value on the memory card is never a mode source: there
     * is no path that consults the card before the title, and
     * the SYS word it lands in must not make the title menu
     * play arrange from the first frame.
     *
     * This replaces the earlier SYS-word fallback.  Its
     * rationale ("the pairs issued before the first apply have
     * no payload either way") was falsified by pair 32, the
     * title BGM, which does have a payload: with an
     * arrange-saved card, v34 played the title in arrange from
     * cold boot, which the user rejected.  The latch exists
     * because neither game word can be sampled reliably (see
     * the history at sync_setting_words); the fallback reached
     * around it to the card, which is exactly what the
     * specification forbids.  Before the first apply event of
     * a session the mode is therefore NORMAL, unconditionally. */
    if (S->opt_latch >= 0)
        return S->opt_latch ? MODE_ARRANGE : MODE_NORMAL;
    return MODE_NORMAL;
}

/* Setting-word sampling and latch write-back.
 *
 * History: d18db8a added a write-through sync here that
 * propagated a change in either word to the other, on the
 * diagnosis that the options screen re-derives the title word
 * from the SYS word on entry and erases uncommitted edits.
 * Live measurement on the v25 candidate showed the mechanism is
 * different, and that the propagation itself could erase edits:
 *
 *   - On options entry the module's all-stop sweep (~47 stop
 *     hooks) runs BEFORE the module loads the SYS expansion into
 *     the two words (sweep hits all sample the pre-load values,
 *     (0,0) on a cold boot).  No hook and no tick runs inside
 *     the options screens afterwards (breakpoint-verified across
 *     cursor moves and popup confirms), so the first resident
 *     context that can observe the loaded pair is the next BGM
 *     issue/stop -- by which time a popup edit has also landed.
 *     Against the pre-load baseline (0,0), "load stereo, then
 *     edit to mono" is indistinguishable from "SYS word changed
 *     to stereo", and the old rule propagated the SYS word over
 *     the title word, erasing the edit and dropping read_mode
 *     to NORMAL (reproduced live: sound-test play went native
 *     with the title word restored to 1).
 *   - The game's apply function (0x800D2F98) DOES run on popup
 *     confirm (breakpoint-verified), and the setter branch it
 *     takes is exactly the value being applied.  The commit
 *     therefore moved there: see arrange_on_apply.
 *
 * The v27 candidate first added an adoption rule here (a SYS
 * word change against a previously sampled plausible value was
 * adopted into the latch).  Live measurement killed it: on
 * options RE-entry the module restores both words from the
 * memory-card-backed data (observed (0,0) -> (1,4) during the
 * entry processing, with no apply and no resident context in
 * between that could order the events), so the card's saved
 * value is indistinguishable from a fresh user edit, and the
 * adoption flipped the latch back to NORMAL on every re-entry
 * -- the user's v24 report, reproduced.  The card only learns
 * an edit when the game saves, so a reload is NOT a setting
 * event and must never move the latch.
 *
 * What remains: once the latch holds a confirmed choice, the
 * two words are written back from it here, so a reload is
 * undone at the next resident context (the entry sweep's stop
 * hooks run during entry processing) and the re-entered
 * options screen shows the latched value.  Writing the title
 * word outside the title/options screens is safe in the
 * measured scope: the word is a BOOT BSS cell of the title
 * module, sampled static across scenario dialogue play on v27;
 * no in-game writer was observed.  The SYS word is only
 * written while the SYS structure is expanded (sys_loaded). */
static void sync_setting_words(void)
{
    volatile uint32_t *tw =
        (volatile uint32_t *)(uintptr_t)ARRANGE_TITLE_WORD;
    volatile uint32_t *sw =
        (volatile uint32_t *)(uintptr_t)ARRANGE_SYS_WORD;
    if (S->opt_latch >= 0 && sys_loaded()) {
        uint32_t want_t = S->opt_latch ? 0u : 1u;
        uint32_t want_s = S->opt_latch ? 0u : 4u;
        if (*tw != want_t) *tw = want_t;
        if (*sw != want_s) *sw = want_s;
    }
    S->prev_title = *tw;
    S->prev_sysw = *sw;
}

/* Called from the setter veneers (arrange_entry.S) when one of
 * the native sound setters is invoked from a sound-setting
 * apply path -- the title/options apply function (0x800D2F98,
 * measured live: it runs on popup confirm, and the setter it
 * calls is exactly the value being applied) or one of the two
 * map overlays' apply sites.  This is the one moment the user's
 * confirmed choice is known exactly, with no sampling race.
 * Latch it, and commit it to the SYS word: that is the word SYS
 * saves carry.  The veneer performs the setter's own store to
 * the native driver flag afterwards (with the mono setter's
 * write value fixed to 0 for the stereo-fixed output). */
void arrange_on_apply(uint32_t arrange)
{
    volatile uint32_t *sw =
        (volatile uint32_t *)(uintptr_t)ARRANGE_SYS_WORD;
    S->opt_latch = arrange ? 1 : 0;
    *sw = arrange ? 0u : 4u;
    S->prev_sysw = *sw;
}

static uint32_t pair_volume(uint32_t pair)
{
    uint32_t v = *(volatile uint8_t *)(uintptr_t)(
        ARRANGE_PAIR_VOL_TABLE + pair * 2u);
    return (v * 0x3fffu) / 127u;
}

/* ------------------------------------------------------------------ */
/* CD window                                                           */
/* ------------------------------------------------------------------ */

static uint32_t total_slots(void)
{
    return (S->total_blocks + ARRANGE_SLOT_BLOCKS - 1u) /
           ARRANGE_SLOT_BLOCKS;
}

/* Map an absolute block position to a source (file) block
 * index.  Written without 64-bit division/modulo (the freestanding
 * link has no libgcc helpers): the caller only ever asks for
 * positions a bounded distance past the end, so the loop wrap is
 * resolved by repeated subtraction. */
static uint32_t src_index(uint64_t abs_block)
{
    uint64_t y;
    if (abs_block < S->total_blocks) return (uint32_t)abs_block;
    if (!S->loop_blocks) return S->total_blocks;
    y = abs_block - S->total_blocks;
    while (y >= S->loop_blocks) y -= S->loop_blocks;
    return S->intro_blocks + (uint32_t)y;
}

static int slot_tagged(uint32_t src_slot)
{
    return S->tags[src_slot % ARRANGE_WINDOW_SLOTS] == src_slot + 1u;
}

/* Start an async read of `slots` slot pairs beginning at source
 * slot src_slot into the window.  Caller clamps the geometry. */
/* True whenever any native CD or XA voice activity is in flight:
 *   - 0x800785EC (high-level FS busy word)
 *   - 0x800FE2D0 & 0x03C0 (0x200 cd_pump | 0x1C0 XA voice streaming)
 *   - *(int32_t *)0x8005BC4C > 0 (CdReadSync remaining sectors)
 * Checking 0x1C0 prevents arrange CD fills from interrupting XA voice
 * streams (e.g. Voltes V fusion demo / combat voices) and wedging the
 * demo's XA completion wait on blackout. */
static volatile uint32_t g_native_cd_hold;

static int native_cd_busy(void)
{
    if (g_native_cd_hold)
        return 1;
    if (*(volatile uint32_t *)(uintptr_t)ARRANGE_FS_BUSY_WORD)
        return 1;
    if ((*(volatile uint32_t *)(uintptr_t)ARRANGE_CD_PUMP_FLAG_WORD) &
        ARRANGE_CD_PUMP_BUSY_BIT)
        return 1;
    if (*(volatile int32_t *)(uintptr_t)0x8005BC4Cu > 0)
        return 1;
    return 0;
}

static void cd_start(uint32_t src_slot, uint32_t slots)
{
    uint32_t file_off = ARRANGE_CONTAINER_BASE +
        S->cur_payload_offset + 2048u +
        src_slot * (2u * ARRANGE_SLOT_BYTES);
    uint32_t buf = ARRANGE_CACHE_BASE +
        (src_slot % ARRANGE_WINDOW_SLOTS) * (2u * ARRANGE_SLOT_BYTES);
    mem_zero(S->cd_req, sizeof S->cd_req);
    cd_prepare(ARRANGE_VAB_FILE_ID, buf, file_off,
               slots * (2u * ARRANGE_SLOT_BYTES), S->cd_req);
    S->cd_busy = 1;
    S->cd_src_slot = src_slot;
    S->cd_slots = slots;
}

/* Pump the active request once (or to completion when wait_all).
 * Returns 1 when no request is active or it has completed. */
/* v39: libcd's CdRead (0x8004E4F4) saves the current CdReadyCallback
 * (0x8005B924) into 0x8005BC60 and installs cb_read (0x8004E0F8).
 * When cd_pump retries a CdRead after a ReadSpeedup sector drop while
 * cb_read is still active, CdRead saves cb_read into 0x8005BC60, so
 * cb_read "restores" itself forever.  Later, when XA_play_B plays an
 * XA stream containing a Submode=0x00 sector (e.g. Voltes V fusion
 * demo LBA 47628), INT1 invokes the zombie cb_read which sees
 * remaining==0 and issues CdlPause, deadlocking the XA stream.
 * Scrub any dangling cb_read whenever our read finishes or XA starts. */
#define LIBCD_READY_CB_ADDR  0x8005B924u
#define LIBCD_SAVED_READY_CB 0x8005BC60u
#define LIBCD_CB_READ_ADDR   0x8004E0F8u

static void clear_stale_cd_ready_cb(void)
{
    volatile uint32_t *cur =
        (volatile uint32_t *)(uintptr_t)LIBCD_READY_CB_ADDR;
    volatile uint32_t *sav =
        (volatile uint32_t *)(uintptr_t)LIBCD_SAVED_READY_CB;
    if (*cur == LIBCD_CB_READ_ADDR) *cur = 0;
    if (*sav == LIBCD_CB_READ_ADDR) *sav = 0;
}

static int cd_service(int wait_all)
{
    uint32_t guard = 0;
    if (!S->cd_busy) return 1;
    for (;;) {
        uint32_t st;
        CRUMB(10);
        st = cd_pump(S->cd_req);
        CRUMB(0xB0u + (st & 0x3fu));
        if (st == 5u) {
            uint32_t i;
            for (i = 0; i < S->cd_slots; i++)
                S->tags[(S->cd_src_slot + i) % ARRANGE_WINDOW_SLOTS] =
                    S->cd_src_slot + i + 1u;
            S->cd_busy = 0;
            clear_stale_cd_ready_cb();
            return 1;
        }
        if (!wait_all) return 0;
        cd_wait();
        if (++guard > 200000u) {
            S->cd_errors++;
            S->cd_busy = 0;
            clear_stale_cd_ready_cb();
            return 0;
        }
    }
}

/* NOTE: there is deliberately no blocking fill.  The native CD
 * pump's completion deadlines run on the game's frame counter
 * (0x8005B85C, folded into the timer read by the state-4 poll
 * 0x8004E5FC), and that counter only advances while the caller's
 * main loop keeps iterating.  Spinning on cd_service(1) from the
 * issue-hook context therefore starves the very timebase the pump
 * waits on: live-observed on the v8 candidate, a 64-sector fill
 * sat in pump state 4 forever with the frame counter frozen,
 * while 2-sector header reads slipped through on stale deadlines.
 * All CD work below is staged across arrange_tick calls instead,
 * where the main loop (and the counter) keeps running. */

/* A wrapped (loop-head) source slot w reuses a window slot shared
 * by every source slot congruent to w modulo ARRANGE_WINDOW_SLOTS
 * (w, w+128, w+256, ...).  Prefetching w across the loop wrap is
 * safe only once the window slot's CURRENT occupant has been
 * fully copied in the current pass: before that point the two
 * generations evict each other in turn and the frontier starves
 * (measured on payload 0: abs_copied froze at source slot 152 =
 * window slot 24 while chunks for source slots 152 and 24
 * alternately completed and re-tagged window slot 24, and nearly
 * every ring fill underran).  The copy frontier never re-reads a
 * source block behind src_index(abs_copied), so an occupant whose
 * end is at or behind that position is dead.
 *
 * The first version of this check tested only the w+128 mate.
 * That is exact only when no w+256 slot exists; on payload 24
 * (338 slots, head slot 42 with mates 170 and 298) the lookahead
 * had already fetched tail slot 298 into head slot 42's window
 * slot, the w+128 test (170, long copied) passed, and the head
 * prefetch evicted the live tail data the frontier was about to
 * copy: underruns cascaded from source block ~151k and abs_copied
 * stalled while cd_src alternated 298<->45, 300<->46, ...
 * Read the occupant from the tag word instead: it names exactly
 * which source slot the window slot currently holds. */
static int wrap_slot_dead(uint32_t w)
{
    uint32_t tag = S->tags[w % ARRANGE_WINDOW_SLOTS];
    uint32_t occ;
    if (tag == 0) return 1;          /* window slot never filled */
    occ = tag - 1u;
    if (occ == w) return 1;          /* already holds w itself */
    return (uint64_t)(occ + 1u) * ARRANGE_SLOT_BLOCKS <=
           (uint64_t)src_index(S->abs_copied);
}

/* Keep the window stocked ahead of the copy frontier. */
static void filler_tick(void)
{
    uint32_t k;
    if (S->cd_busy || S->playing == 0) return;
    if (native_cd_busy()) return;
    /* The scan below steps in 512-block strides anchored at
     * abs_copied, whose phase modulo one slot is constant across a
     * whole pass (fills advance in whole slots except at the wrap
     * itself).  The slot containing the loop head is therefore
     * stepped over for an entire pass whenever the stride phase
     * misses the intro_blocks..slot-end sliver (for payload 0 that
     * sliver is 7 blocks wide): the head slot then reaches the
     * wrap unfetched and the straddling ring fill stalls on it
     * (measured on v30: tag for window slot 23 still held the tail
     * generation at the wrap, underruns +1 and 359 = 512-153
     * blocks of lead lost per wrap).  Probe that one slot
     * explicitly; the dead check keeps the probe silent until the
     * tail occupant has been fully copied. */
    if (S->loop_blocks) {
        uint32_t hs = S->intro_blocks / ARRANGE_SLOT_BLOCKS;
        if (!slot_tagged(hs) && wrap_slot_dead(hs)) {
            cd_start(hs, 1u);
            return;
        }
    }
    uint32_t prev_s = 0;
    int have_prev = 0;
    int crossed = 0;
    for (k = 0; k < ARRANGE_LOOKAHEAD_SLOTS; k++) {
        uint64_t abs_b = S->abs_copied + (k << 9);
        uint32_t s, chunk, room, tslots;
        if (!S->loop_blocks && abs_b >= S->total_blocks) return;
        s = src_index(abs_b) / ARRANGE_SLOT_BLOCKS;
        /* The scan may cross the loop wrap, but a wrapped slot is
         * only fetched while its window occupant is dead
         * (wrap_slot_dead).  Without the prefetch the loop head
         * is fetched only after the frontier itself wraps, and
         * the ring slot straddling the wrap underruns once per
         * loop (the section-10 hitch: underruns +1 and about 350
         * blocks of lead lost per wrap).  With it, the head is
         * resident before the frontier arrives. */
        if (have_prev && s < prev_s) crossed = 1;
        prev_s = s;
        have_prev = 1;
        if (slot_tagged(s)) continue;
        if (crossed && !wrap_slot_dead(s)) return;
        /* Fill from s: clamp to chunk size, window wrap and the
         * end of the source slot range. */
        chunk = ARRANGE_CHUNK_SLOTS;
        room = ARRANGE_WINDOW_SLOTS - (s % ARRANGE_WINDOW_SLOTS);
        if (chunk > room) chunk = room;
        tslots = total_slots();
        if (s + chunk > tslots) chunk = tslots - s;
        /* Do not overrun slots that are already tagged. */
        while (chunk > 0 && slot_tagged(s + chunk - 1u)) chunk--;
        /* Nor slots whose window occupant is still live. */
        if (crossed)
            while (chunk > 0 && !wrap_slot_dead(s + chunk - 1u))
                chunk--;
        if (!chunk) continue;
        cd_start(s, chunk);
        return;
    }
}

/* ------------------------------------------------------------------ */
/* Ring refill                                                         */
/* ------------------------------------------------------------------ */

/* Slot staging scratch in the pool, past the window and the
 * header page: window 2 MiB + header 4 KiB, then 8 KiB here. */
#define scratch ((uint8_t *)(uintptr_t)(ARRANGE_CACHE_BASE + \
                                        ARRANGE_WINDOW_BYTES + 0x1000u))

/* Fill one ring slot (both channels) from abs_copied.  Follows the
 * F rule: copy only the available prefix, insert silence past the
 * frontier, and advance the source only over available blocks. */
static void fill_ring_slot(void)
{
    unsigned ch;
    uint32_t slot = S->ring_next;
    int underran = 0;
    uint32_t advance = 0;
    for (ch = 0; ch < 2; ch++) {
        uint32_t j;
        for (j = 0; j < ARRANGE_SLOT_BLOCKS; j++) {
            uint64_t abs_b = S->abs_copied + j;
            uint32_t pos = slot * ARRANGE_SLOT_BLOCKS + j;
            uint8_t *dst = scratch + j * ARRANGE_BLOCK_BYTES;
            int avail = 0;
            if (S->loop_blocks || abs_b < S->total_blocks) {
                uint32_t idx = src_index(abs_b);
                uint32_t ss = idx / ARRANGE_SLOT_BLOCKS;
                if (slot_tagged(ss)) {
                    const uint8_t *blk =
                        (const uint8_t *)(uintptr_t)(
                            ARRANGE_CACHE_BASE +
                            (ss % ARRANGE_WINDOW_SLOTS) *
                                (2u * ARRANGE_SLOT_BYTES) +
                            ch * ARRANGE_SLOT_BYTES +
                            (idx % ARRANGE_SLOT_BLOCKS) *
                                ARRANGE_BLOCK_BYTES);
                    uint32_t b;
                    for (b = 0; b < ARRANGE_BLOCK_BYTES; b++)
                        dst[b] = blk[b];
                    avail = 1;
                }
            }
            if (!avail) {
                uint32_t b;
                for (b = 0; b < ARRANGE_BLOCK_BYTES; b++) dst[b] = 0;
                underran = 1;
            } else if (ch == 0 && advance == j) {
                advance = j + 1u;
            }
            /* Whole-ring hardware loop: loop-start flag on ring
             * block 0, end+repeat on the last ring block (F). */
            dst[1] = (uint8_t)((pos == 0 ? 4 : 0) |
                               (pos == ARRANGE_RING_BLOCKS - 1u ? 3 : 0));
        }
        asp_write(&S->spu, ring_addr(ch) + slot * ARRANGE_SLOT_BYTES,
                  scratch, ARRANGE_SLOT_BYTES);
    }
    if (underran) S->underruns++;
    S->abs_copied += advance;
    S->ring_next = (slot + 1u) % ARRANGE_RING_SLOTS;
}

/* ------------------------------------------------------------------ */
/* Track start / stop                                                  */
/* ------------------------------------------------------------------ */

static void reserve_spu_voices(int reserve)
{
    *(volatile uint8_t *)(uintptr_t)ARRANGE_SVM_MAX_VOICE =
        reserve ? 22u : 24u;
}

static void hard_stop(void)
{
    evlog(4, 0, 0);
    S->start_stage = 0;
    S->cd_busy = 0;
    if (S->spu_ready) {
        asp_voice_volume(&S->spu, ARRANGE_VOICE_L, 0, 0);
        asp_voice_volume(&S->spu, ARRANGE_VOICE_R, 0, 0);
        asp_key_off(&S->spu, voice_mask());
        asp_irq_ack(&S->spu);
    }
    reserve_spu_voices(0);
    S->playing = 0;
    S->cur_pair = -1;
    S->cur_payload = -1;
}

static void start_fade(void)
{
    if (S->playing == 1) {
        S->playing = 2;
        S->fade_left = ARRANGE_FADE_TICKS;
    } else if (S->playing == 0) {
        /* nothing to fade */
    }
}

/* Queue an asynchronous track start.  The start proceeds across
 * arrange_tick calls: wait for the CD queue to idle, read and
 * validate the RAS2 header, fill the head of the window, then set
 * up the SPU and key on (finish_start).  Nothing here blocks. */
static void begin_start_gated(int32_t payload, int32_t pair,
                              uint32_t min_age)
{
    evlog(3, (uint32_t)payload, (uint32_t)pair);
    S->start_payload = payload;
    S->start_pair = pair;
    S->start_ticks = 0;
    S->start_age = 0;
    S->start_min_age = min_age;
    reserve_spu_voices(1);
    S->start_stage = 3; /* wait for CD idle */
}

static void __attribute__((unused)) begin_start(int32_t payload, int32_t pair)
{
    begin_start_gated(payload, pair, 0);
}

/* SPU setup + first ring fill + key-on, run from the tick once
 * the head fill has landed. */
static void finish_start(void)
{
    uint32_t i;
    evlog(9, (uint32_t)S->start_pair, 0);

    if (!S->spu_ready) {
        asp_init(&S->spu);
        /* Silence both rings once, from a zeroed scratch page. */
        mem_zero(scratch, ARRANGE_SLOT_BYTES);
        for (i = 0; i < ARRANGE_RING_BLOCKS * ARRANGE_BLOCK_BYTES /
                            ARRANGE_SLOT_BYTES;
             i++) {
            asp_write(&S->spu, ARRANGE_SPU_RING_L + i * ARRANGE_SLOT_BYTES,
                      scratch, ARRANGE_SLOT_BYTES);
            asp_write(&S->spu, ARRANGE_SPU_RING_R + i * ARRANGE_SLOT_BYTES,
                      scratch, ARRANGE_SLOT_BYTES);
        }
        S->spu_ready = 1;
    } else {
        asp_key_off(&S->spu, voice_mask());
    }
    reserve_spu_voices(1);
    asp_clear_masks(&S->spu, voice_mask());
    asp_voice_setup(&S->spu, ARRANGE_VOICE_L, ARRANGE_SPU_RING_L,
                    (uint16_t)S->pitch, (uint16_t)S->vol,
                    (uint16_t)S->vol);
    asp_voice_setup(&S->spu, ARRANGE_VOICE_R, ARRANGE_SPU_RING_R,
                    (uint16_t)S->pitch, (uint16_t)S->vol,
                    (uint16_t)S->vol);
    for (i = 0; i < ARRANGE_RING_SLOTS; i++) fill_ring_slot();
    asp_key_on(&S->spu, voice_mask());
    asp_irq_arm(&S->spu,
                ARRANGE_SPU_RING_L + ARRANGE_SLOT_BYTES);
    S->playing = 1;
    S->starts++;
}

/* Advance the pending track start by one step.  Called from the
 * tick after the per-tick CD pump, so a stage whose read has
 * completed (cd_busy cleared by cd_service) moves on here.  A
 * stage that makes no progress for ARRANGE_START_TICK_LIMIT ticks
 * is abandoned with a cd_errors bump rather than waited on
 * forever. */
#define ARRANGE_START_TICK_LIMIT 600u

static void start_service(void)
{
    const struct arrange_track_cfg *cfg;
    const uint32_t *hdr = (const uint32_t *)(uintptr_t)ARRANGE_HDRBUF;
    uint32_t chunk, room;

    if (S->start_stage == 0) return;
    CRUMB(4);
    S->start_age++;
    if (S->cd_busy) {
        if (++S->start_ticks > ARRANGE_START_TICK_LIMIT) {
            evlog(8, 0xBu, S->start_pair);
            S->cd_errors++;
            S->cd_busy = 0;
            S->start_stage = 0;
            if (!S->playing) reserve_spu_voices(0);
        }
        return;
    }
    /* start_ticks is NOT reset here: stage 3 uses it as its
     * FS-idle run counter.  Each stage transition resets it. */
    cfg = &arrange_tracks[S->start_payload];

    if (S->start_stage == 3) {
        /* Direct-path starts additionally wait out a settle
         * period (see ARRANGE_DIRECT_SETTLE_TICKS): the FS-idle
         * run below does not cover module loaders that read the
         * disc without raising the FS busy word. */
        if (S->start_age < S->start_min_age) return;
        /* Wait until the native file system has been idle for a
         * run of consecutive ticks before touching the CD queue.
         * The CD sequencer is shared: live-observed on the v9
         * candidate, a header read issued while the sound test
         * was still loading the selected pair's VAB wedged the
         * native side's own load path (its completion signal was
         * consumed by the interleaved request), freezing the
         * game.  The native load for an issued pair starts before
         * the issue reaches this resident, so waiting for a
         * sustained FS idle serialises the two users. */
        if (native_cd_busy()) {
            S->start_ticks = 0;
            return;
        }
        if (++S->start_ticks < 6u) return;
        S->start_ticks = 0;
        /* CD idle: issue the RAS2 header read. */
        uint32_t hdr_off = ARRANGE_CONTAINER_BASE +
                           cfg->offset_sectors * 2048u;
        *(volatile uint32_t *)(uintptr_t)ARRANGE_HDRBUF = 0;
        mem_zero(S->cd_req, sizeof S->cd_req);
#ifdef ARRANGE_DIAG
        *(volatile uint32_t *)(uintptr_t)0x80250C0Cu =
            (uint32_t)(uintptr_t)&hdr_off;
#endif
        CRUMB(5);
        cd_prepare(ARRANGE_VAB_FILE_ID, ARRANGE_HDRBUF, hdr_off,
                   2048u, S->cd_req);
        CRUMB(6);
        S->cd_busy = 1;
        S->cd_slots = 0;
        S->start_stage = 1;
        return;
    }

    if (S->start_stage == 1) {
        CRUMB(12);
        /* Header read completed: validate and set up the track. */
        uint32_t i, head;
        if (hdr[0] != 0x32534152u /* 'RAS2' */ || hdr[1] != 44100u ||
            hdr[9] != ARRANGE_SLOT_BLOCKS ||
            hdr[10] != cfg->file_sectors) {
            evlog(8, 1u, S->start_pair);
            if (S->start_age < 240u) {
                /* Transient CD contention during module transition: wait
                 * 15 ticks and retry the 1-sector header read cleanly. */
                S->start_min_age = S->start_age + 15u;
                S->start_ticks = 0;
                S->start_stage = 3;
                return;
            }
            S->cd_errors++;
            S->start_stage = 0;
            if (!S->playing) reserve_spu_voices(0);
            return;
        }
        S->total_blocks = hdr[5];
        S->intro_blocks = hdr[3];
        /* The F encoder marks one-shot tracks with a one-block
         * "loop" over the final block; treat that as non-looping
         * so the track ends instead of droning on its last block.
         * All genuine loops in the set are tens of thousands of
         * blocks. */
        S->loop_blocks = hdr[4] > 1u ? hdr[4] : 0u;
        S->pitch = hdr[2];
        S->cur_payload_offset = cfg->offset_sectors * 2048u;
        S->cur_pair = S->start_pair;
        S->cur_payload = S->start_payload;
        S->vol = pair_volume((uint32_t)S->start_pair);
        S->abs_copied = 0;
        S->abs_played = 0;
        S->ring_next = 0;
        S->ticks_since_irq = 0;
        for (i = 0; i < ARRANGE_WINDOW_SLOTS; i++) S->tags[i] = 0;
        head = total_slots();
        if (head > ARRANGE_HEAD_SLOTS) head = ARRANGE_HEAD_SLOTS;
        S->start_head = head;
        S->start_next = 0;
        S->start_stage = 2;
        /* fall through to issue the first head chunk */
    }

    if (S->start_stage == 2) {
        CRUMB(13);
        if (S->start_next >= S->start_head) {
            S->start_stage = 0;
            finish_start();
            return;
        }
        /* Same shared-sequencer rule as the header stage: do not
         * start a chunk while the native FS is active. */
        if (native_cd_busy())
            return;
        chunk = S->start_head - S->start_next;
        room = ARRANGE_WINDOW_SLOTS -
               (S->start_next % ARRANGE_WINDOW_SLOTS);
        if (chunk > ARRANGE_CHUNK_SLOTS) chunk = ARRANGE_CHUNK_SLOTS;
        if (chunk > room) chunk = room;
        /* cd_start reads the payload offset from the state, which
         * the header stage has just set. */
        S->start_ticks = 0;
        cd_start(S->start_next, chunk);
        S->start_next += chunk;
    }
}

/* ------------------------------------------------------------------ */
/* Hooks                                                               */
/* ------------------------------------------------------------------ */

/* Perform the mode-toggle actions the tick had to defer.  The
 * native issue/stop calls block until the driver's command queue
 * drains, and the queue is advanced by the same per-frame driver
 * tick the toggle is detected in: calling them from the tick
 * deadlocked the game (measured: CPU spinning in the module's
 * queue-wait loops on the tick stack after a toggle to normal).
 * Hook invocations run in game context, where blocking is what
 * the game itself does, so the deferred calls are serviced here,
 * before the current call is handled (a new command supersedes
 * the deferred one naturally).  If no hook fires for a while the
 * action simply waits, matching the original setting semantics
 * (applies from the next BGM command). */
uint32_t arrange_on_issue(uint32_t a0, uint32_t a1)
{
    (void)a0;
    (void)a1;
    CRUMB(0x20);
    sync_setting_words();
    /* v37: shadow-record model.  Every native issue runs untouched so
     * the native 32-slot sound record pool stays 100% consistent.
     * BGM diversion happens at the single SsSeqPlay choke point
     * (snd_dfc, 0x80034DFC), and native SEQ volume is muted to (0,0)
     * at set_vol (0x80035854). */
    return 1;
}

uint32_t arrange_on_stop(uint32_t a0, uint32_t a1)
{
    CRUMB(0x30);
    sync_setting_words();
    /* v37: on bulk BGM stop (0x30) or options-exit reset (0x9E),
     * cleanly disarm our SPU IRQ and silence voices 22/23 BEFORE
     * letting the native stop run.  Always return 1 so native records
     * and the command queue never leak or wedge. */
    if ((a0 == 0x30u || a0 == 0x9eu) && a1 == 0x80190000u) {
        S->pending_payload = -1;
        if (S->start_stage != 0 || S->playing) hard_stop();
    }
    return 1;
}

/* ---- v33: the event interpreter's direct BGM path ----
 * Scenario/event scripts (the prologue conversation included)
 * do not issue BGM through the issue entry above: script
 * subcommand 0x08 builds the play descriptors inline and the
 * apply subcommands (0x0E for the VAB side, 0x0C for the SEQ
 * side, 0x0B for the same VAB-side apply) call the manager's
 * apply functions 0x80034B80 / 0x80034C2C directly.  The hooks
 * sit on those two entries and divert only the calls that
 * arrive from the interpreter's apply subcommands (identified
 * by $ra); the manager's own issue/stop processing calls the
 * same functions with other return addresses and is untouched.
 *
 * v33 diverted here (suppressing the native applies); v34 no
 * longer does: suppressing an apply starves the interpreter's
 * phase machine, which re-issues the apply subcommand until
 * the block-table entry exists (measured on v33: the title
 * sequence looped on apply_b, and only the sub 0x08 stub's
 * faked completion code let any direct sequence finish).
 * The diversion moved to the by-id finalise (arrange_on_dfc),
 * so this hook is observation-only: every apply proceeds
 * natively, and the body below only keeps the resident's
 * bookkeeping (native-pair tracking and stream retirement)
 * aligned with what the native side is doing. */
uint32_t arrange_on_apply_direct(uint32_t cmd_id, uint32_t ra,
                                 uint32_t is_a)
{
    uint32_t pair;
    if (is_a) {
        if (ra != APPLY_A_RA_SUB0C) return 1;
    } else {
        if (ra != APPLY_B_RA_SUB0E && ra != APPLY_B_RA_SUB0B)
            return 1;
    }
    if ((cmd_id & 0xff00u) != 0xff00u) return 1;
    pair = cmd_id & 0xffu;
    if (pair >= ARRANGE_PAIR_COUNT) return 1;
    S->mode = read_mode();
    /* Native side takes this pair (in v34: every pair -- the
     * stream takes over at the finalise instead, when it
     * applies).  Retire our stream if it is playing something
     * else, and track the native pair as in arrange_on_issue. */
    if (S->start_stage != 0 && S->start_pair != (int32_t)pair)
        S->start_stage = 0;
    if (S->playing && S->cur_pair != (int32_t)pair) {
        S->pending_payload = -1;
        start_fade();
    }
    S->native_pair = (int32_t)pair;
    return 1;
}

/* ---- direct-path takeover decision ----
 * v33 called this from the arrange_sub08 stub at the head of
 * the interpreter's sub 0x08 handler and faked the phase
 * machine's completion code; v34 calls it from
 * arrange_on_dfc, at the sequence's by-id finalise, when the
 * native build has genuinely completed.  Returns 1 when the
 * pair is taken over by the stream (the caller then
 * suppresses the native start), 0 for native handling
 * (normal mode or a pair without a payload).
 *
 * Direct-path starts carry a settle delay
 * (ARRANGE_DIRECT_SETTLE_TICKS): the issuing module may still
 * be loading its graphics when its BGM sequence finishes --
 * on the title screen that load runs after the finalise, and
 * the stream's CD reads racing it corrupted the background
 * (the v33 regression).  The FS-idle gate in the start
 * machine does not cover that loader, so the start waits out
 * a fixed quiet period first.  The value was 240 ticks in
 * v34/v35; section 19 of the stage-3 document measured the
 * ladder 240/120/60/0 in the isolated instance: 60 ticks
 * keeps every measured scene (title return, prologue, map
 * entry) free of drawing corruption, while 0 corrupts the
 * title background persistently.  60 is the shortest
 * verified value (30 was not measured). */
#define ARRANGE_DIRECT_SETTLE_TICKS 60u
uint32_t arrange_on_sub08(uint32_t pair)
{
    int32_t payload;
    if (pair >= ARRANGE_PAIR_COUNT) { evlog(1, pair, 0); return 0; }
    S->mode = read_mode();
    payload = arrange_pair_payload[pair];
    if (S->mode != MODE_ARRANGE || payload < 0) {
        evlog(1, pair, 0);
        return 0;
    }
    S->native_pair = -1;
    S->direct_fake_pair = (int32_t)pair;
    evlog(1, pair, 1);
    if (S->playing && S->cur_pair == (int32_t)pair) return 1;
    if (S->start_stage != 0 && S->start_pair == (int32_t)pair)
        return 1;
    if (S->playing) {
        S->pending_payload = payload;
        S->pending_pair = (int32_t)pair;
        S->pending_min_age = ARRANGE_DIRECT_SETTLE_TICKS;
        start_fade();
    } else {
        begin_start_gated(payload, (int32_t)pair,
                          ARRANGE_DIRECT_SETTLE_TICKS);
    }
    return 1;
}

/* ---- v34: divert at the direct path's by-id finalise ----
 * snd_dfc (0x80034DFC) is the sound manager's finalise: find
 * the block-table record for a 0xFFxx command and start it.
 * On the event interpreter's direct path it is called from
 * inside the sub 0x10 handler (return address 0x800C0C84)
 * after the script's build and wait phases have completed on
 * real native records, so diverting here leaves the whole
 * phase machine intact and only replaces what starts.
 * (v33's title failure: the sub 0x08 stub resolved the title
 * sequence's indirect operand to pair 0 and the stream played
 * Dancouga's track under a corrupted background; the finalise
 * receives the resolved 0xFF20 command directly.)  Calls
 * from any other return address, and non-0xFF commands,
 * proceed natively.  Returns 1 = proceed native, 0 = the
 * native start is suppressed (the stream takes the pair). */
/* v37: Unified BGM start observer at snd_dfc (0x80034DFC), the sole
 * caller of SsSeqPlay in SLPS_005.50.  Always returns 1 so the native
 * shadow record starts and stays alive (SsSeqIsPlay == 1) while
 * arrange_on_set_vol keeps its volume at (0, 0). */
uint32_t arrange_on_dfc(uint32_t cmd, uint32_t ra)
{
    uint32_t pair, mode;
    int32_t payload;
    (void)ra;
    sync_setting_words();
    if ((cmd & 0xff00u) != 0xff00u) return 1;
    pair = cmd & 0xffu;
    if (pair >= ARRANGE_PAIR_COUNT) return 1;
    mode = read_mode();
    S->mode = mode;
    payload = arrange_pair_payload[pair];
    if (mode == MODE_ARRANGE && payload >= 0) {
        /* Only Title (pair 32) needs a 60-tick settle for its
         * unflagged background graphics load; Map 1, Prologue, Sound
         * Test, Battle, etc. start immediately (settle = 0). */
        uint32_t settle = (pair == 32u) ? 60u : 0u;
        if (S->playing) {
            S->pending_payload = payload;
            S->pending_pair = (int32_t)pair;
            S->pending_min_age = settle;
            start_fade();
        } else {
            begin_start_gated(payload, (int32_t)pair, settle);
        }
        return 1;
    }
    /* Normal mode or exception pair: stop any active arrange stream. */
    S->pending_payload = -1;
    if (S->start_stage != 0 || S->playing) hard_stop();
    S->native_pair = (int32_t)pair;
    return 1;
}

/* v38: Suppress SPU note key-on at real SpuVmKeyOn (0x80048028,
 * called from _SsNoteOn 0x8003F068 for SEQ and 0x800488DC with
 * seq_sep_no=0x21 for SE).  Lets SsSeqPlay, SsSeqSetVol, SsSeqGetVol,
 * SsSeqSetDecrescendo, and all SEs run 100% natively while emitting
 * 0 SPU voices and 100% digital silence for diverted shadow SEQs. */
uint32_t arrange_on_seq_keyon(uint32_t seq_sep_no)
{
    uint32_t i;
    int16_t seq_id;
    if (read_mode() != MODE_ARRANGE) return 1;
    seq_id = (int16_t)(seq_sep_no & 0xffu);
    for (i = 0; i < 32u; i++) {
        uintptr_t rec = 0x80081C18u + i * 28u;
        if (*(volatile int16_t *)(rec + 2u) == seq_id) {
            uint16_t cmd = *(volatile uint16_t *)(rec + 8u);
            if ((cmd & 0xff00u) == 0xff00u) {
                uint32_t pair = cmd & 0xffu;
                if (pair < ARRANGE_PAIR_COUNT &&
                    arrange_pair_payload[pair] >= 0) {
                    return 0; /* suppress note for shadow SEQ */
                }
            }
        }
    }
    return 1;
}

/* v37: Unified BGM stop observer at rec_stop (0x8003552C).  Catches
 * Sound Test stop button, stop_by_id, drain, scene/demo transitions,
 * and every other native record retirement. */
void arrange_on_rec_stop(uint32_t rec_addr)
{
    uint16_t cmd = *(volatile uint16_t *)(uintptr_t)(rec_addr + 8u);
    if ((cmd & 0xff00u) != 0xff00u) return;
    {
        uint32_t pair = cmd & 0xffu;
        if (pair >= ARRANGE_PAIR_COUNT) return;
        if (S->start_stage != 0 && S->start_pair == (int32_t)pair) {
            S->start_stage = 0;
            if (!S->playing) reserve_spu_voices(0);
        }
        if (S->playing && S->cur_pair == (int32_t)pair) {
            S->pending_payload = -1;
            hard_stop();
            S->drain_stops++;
        }
    }
}

/* v39: 2-way XA/CD mutex -- drain any in-flight arrange CdRead
 * synchronously before the game's XA voice routines (0x80033524 /
 * 0x8003359C) send CdlSetfilter / CdlSetmode(0xC8) / CdReadyCallback. */
void arrange_on_xa_enter(void)
{
    if (S->magic != MAGIC) return;
    g_native_cd_hold = 1;
    if (S->cd_busy) {
        cd_service(1);
    }
    clear_stale_cd_ready_cb();
    g_native_cd_hold = 0;
}

/* v39g: 2-way CD mutex for all native file reads (cd_prepare 0x80032C08).
 * Synchronous native reads (e.g. 0x80032A18 -> MAP/ANIME.DAT reload after
 * Enemy Phase banner) do not set 0x800785EC and do not check 0x800FE2D0&0x200;
 * if an arrange CdRead is already in flight (S->cd_busy==1), arrange_tick()
 * inside cd_wait() interleaves cd_pump(S->cd_req) on the single libcd channel,
 * truncating MAP/ANIME.DAT at sector 7 (0x3800) and crashing battle entry.
 * Drain S->cd_busy to completion before native cd_prepare runs, and set bit
 * 0x200 immediately so arrange_tick cannot start a new read before cd_pump. */
void arrange_on_cd_prepare(uint32_t req_ptr)
{
    if (S->magic != MAGIC) return;
    if (req_ptr == (uint32_t)(uintptr_t)S->cd_req) return;
    g_native_cd_hold = 1;
    if (S->cd_busy) {
        cd_service(1);
    }
    clear_stale_cd_ready_cb();
    *(volatile uint32_t *)(uintptr_t)ARRANGE_CD_PUMP_FLAG_WORD |= 0x200u;
    g_native_cd_hold = 0;
}

/* ---- v33: stop observation at the command-queue drain ----
 * Every queued sound command -- the sound test's stop button
 * included -- is retired by the manager's drain function
 * (0x800345F0), which pops the last queue slot and stops every
 * live record matching the command's ID (the slot's +8 field).
 * The hook observes the slot at drain entry: when the command
 * targets the pair the stream is playing (or starting), the
 * stream fades out with it.  The native retirement always runs.
 * This closes the gap left in arrange_on_stop above: the sound
 * test's stop button never reaches the stop entry (its command
 * is enqueued by the UI module and only takes effect here),
 * which is why it could not stop the arrange stream. */
uint32_t arrange_on_drain(void)
{
    uint32_t count = *(volatile uint32_t *)(uintptr_t)
        ARRANGE_QUEUE_COUNT;
    const uint16_t *slot;
    uint32_t id, pair;
    if (count == 0 || count > 64u) return 1;
    slot = (const uint16_t *)(uintptr_t)
        (ARRANGE_QUEUE_BASE + (count - 1u) * 28u);
    id = slot[4]; /* +8 */
    if ((id & 0xff00u) != 0xff00u) return 1;
    pair = id & 0xffu;
    if (pair >= ARRANGE_PAIR_COUNT) return 1;
    S->mode = read_mode();
    if (S->mode != MODE_ARRANGE) return 1;
    if (S->start_stage != 0 && S->start_pair == (int32_t)pair)
        S->start_stage = 0;
    if ((int32_t)pair == S->direct_fake_pair)
        S->direct_fake_pair = -1; /* a queued stop supersedes
                                   * the direct cue (and its
                                   * tick-side start retry) */
    if (S->playing && S->cur_pair == (int32_t)pair &&
        S->playing != 2) {
        S->pending_payload = -1;
        start_fade();
        S->drain_stops++;
    }
    return 1;
}

/* Diagnostic exception recorder (stage-3 blocker work): the stub
 * in arrange_entry.S records into the last 0x40 bytes of the owned
 * metadata range (0x80250C20..0x80250C60), a fixed address in a
 * region the stage-3 runs prove is exclusively ours (the arrange
 * state at 0x80250800 behaves exactly as written there).  An
 * earlier version recorded into a resident .bss buffer; its
 * contents were found overwritten by an unidentified writer, so
 * the record moved here.  Layout (word offsets from 0x80250C20):
 *   [0] magic 0xE57C0001 (set by arrange_init)
 *   [1] heartbeat (all vector entries)
 *   [2] non-interrupt exception count
 *   [3] first-exception flag
 *   [4] first Cause, [5] first EPC
 *   [6] last Cause, [7] last EPC, [8] last BadVAddr, [9] last SR
 *   [10] last ra, [11] last sp, [12] last a0, [13] last a1,
 *   [14] last t9, [15] last gp
 * Installed over RAM exception vector word 0 at driver init. */
#define EXC_REC_BASE 0x80250C20u
#ifdef ARRANGE_DIAG
extern void exc_stub(void);

static void exc_recorder_install(void)
{
    volatile uint32_t *vec = (volatile uint32_t *)0x80000080u;
    uint32_t want = 0x08000000u |
        (((uint32_t)(uintptr_t)&exc_stub >> 2) & 0x03ffffffu);
    if (*vec == 0x3c1a0000u)
        *vec = want;
}
#endif

void arrange_on_driver_init(void)
{
#ifdef ARRANGE_DIAG
    exc_recorder_install();
#endif
    sync_setting_words();
    hard_stop();
    S->native_pair = -1;
}

void arrange_tick(void)
{
    uint32_t mode;
    if (S->magic != MAGIC) return;
#ifdef ARRANGE_DIAG
    *(volatile uint32_t *)(uintptr_t)0x80250C08u =
        (uint32_t)(uintptr_t)&mode;
#endif
    CRUMB(1);
    sync_setting_words();
    mode = read_mode();
    if (mode != S->mode) {
        S->mode = mode;
        if (mode == MODE_NORMAL && S->playing) {
            /* Toggle to normal mid-stream: fade out and stop the
             * stream here; the native re-issue of this pair (the F
             * "re-request on toggle" behaviour) is deferred to the
             * next hook context (see service_deferred) because the
             * native issue call blocks on the driver queue. */
            S->pending_payload = -3; /* sentinel: defer re-issue */
            S->pending_pair = S->cur_pair;
            S->pending_min_age = 0;
            start_fade();
        } else if (mode == MODE_ARRANGE && !S->playing &&
                   S->start_stage == 0 &&
                   S->native_pair >= 0 &&
                   arrange_pair_payload[S->native_pair] >= 0) {
            /* Shadow-record takeover: immediately silence any
             * already-ringing voices of this native SEQ via
             * SpuVmSeqKeyOff (0x80048BB0) while keeping its record
             * alive as our muted shadow, then start arrange. */
            int32_t tp = S->native_pair;
            uint32_t i;
            typedef void (*seq_keyoff_fn)(int16_t);
            seq_keyoff_fn keyoff = (seq_keyoff_fn)(uintptr_t)0x80048BB0u;
            for (i = 0; i < 32u; i++) {
                uintptr_t rec = 0x80081C18u + i * 28u;
                uint16_t cmd = *(volatile uint16_t *)(rec + 8u);
                if (cmd == (uint16_t)(0xff00u | (uint32_t)tp)) {
                    int16_t sid = *(volatile int16_t *)(rec + 2u);
                    if (sid >= 0) keyoff(sid);
                }
            }
            S->native_pair = -1;
            begin_start_gated(arrange_pair_payload[tp], tp, 0);
        }
    }
    /* v33: a diverted direct-path start can lose its first
     * header read to the scene transition's own load traffic
     * (measured at the title entry: the start aborted, and the
     * game's later re-issue of the same cue succeeded).  While
     * the script's diverted pair is still pending, retry the
     * start from the tick; the start machine's own FS-idle
     * gate still serialises the actual CD reads. */
    if (S->direct_fake_pair >= 0 && !S->playing &&
        S->start_stage == 0 &&
        S->cur_pair != S->direct_fake_pair &&
        arrange_pair_payload[S->direct_fake_pair] >= 0 &&
        mode == MODE_ARRANGE &&
        !native_cd_busy()) {
        begin_start_gated(arrange_pair_payload[S->direct_fake_pair],
                          S->direct_fake_pair,
                          ARRANGE_DIRECT_SETTLE_TICKS);
    }
    if (S->cd_busy) { CRUMB(2); cd_service(0); CRUMB(3); }
    start_service();

    if (S->playing == 2) {
        /* Fade out over ARRANGE_FADE_TICKS ticks. */
        if (S->fade_left) S->fade_left--;
        {
            uint32_t v = (S->vol * S->fade_left) / ARRANGE_FADE_TICKS;
            asp_voice_volume(&S->spu, ARRANGE_VOICE_L, (uint16_t)v,
                             (uint16_t)v);
            asp_voice_volume(&S->spu, ARRANGE_VOICE_R, (uint16_t)v,
                             (uint16_t)v);
        }
        if (!S->fade_left) {
            int32_t pend = S->pending_payload;
            int32_t pend_pair = S->pending_pair;
            uint32_t pend_age = S->pending_min_age;
            S->pending_payload = -1;
            S->pending_min_age = 0;
            hard_stop();
            if (pend >= 0) {
                begin_start_gated(pend, pend_pair, pend_age);
            } else if (pend == -3 && pend_pair >= 0) {
                /* Toggle-to-normal: hand the pair back to the
                 * native side at the next hook context. */
                S->deferred_issue_pair = pend_pair;
            }
        }
        return;
    }
    if (S->playing != 1) return;

    /* Ring refill on slot consumption (SPU IRQ at the next slot
     * boundary), with a tick-count watchdog for a missed flag.
     * The order inside an event follows the F Route A resident:
     * ack first, then arm the FOLLOWING boundary, and only then
     * run the refill transfer -- the CPU transfer itself steps
     * on the IRQ address, so the armed address must never sit
     * inside the slot being written.  (ring_next still names
     * the slot fill_ring_slot is about to write, so the
     * following boundary is ring_next + 2.) */
    if (asp_irq_pending(&S->spu)) {
        asp_irq_ack(&S->spu);
        S->irq_hits++;
        S->ticks_since_irq = 0;
        S->abs_played += ARRANGE_SLOT_BLOCKS;
        asp_irq_arm(&S->spu, ARRANGE_SPU_RING_L +
                                 ((S->ring_next + 2u) %
                                  ARRANGE_RING_SLOTS) *
                                     ARRANGE_SLOT_BYTES);
        fill_ring_slot();
    } else if (++S->ticks_since_irq > 40u) {
        S->irq_missed++;
        S->ticks_since_irq = 0;
        S->abs_played += ARRANGE_SLOT_BLOCKS;
        asp_irq_arm(&S->spu, ARRANGE_SPU_RING_L +
                                 ((S->ring_next + 2u) %
                                  ARRANGE_RING_SLOTS) *
                                     ARRANGE_SLOT_BYTES);
        fill_ring_slot();
    }
    /* Non-looping track end. */
    if (!S->loop_blocks && S->abs_played >= S->total_blocks) {
        hard_stop();
        return;
    }
    filler_tick();
}

uint32_t arrange_init(void)
{
#ifdef ARRANGE_DIAG
    volatile uint32_t *rec = (volatile uint32_t *)(uintptr_t)EXC_REC_BASE;
    volatile uint32_t *ring = (volatile uint32_t *)(uintptr_t)0x80250B00u;
    int i;
    for (i = 0; i < 16; i++) rec[i] = 0;
    rec[0] = 0xE57C0001u;
    for (i = 0; i < 49; i++) ring[i] = 0; /* 8 entries * 6 words + head */
    { volatile uint32_t *cr = (volatile uint32_t *)(uintptr_t)0x80250BC4u;
      for (i = 0; i < 17; i++) cr[i] = 0; }
#endif
    g_native_cd_hold = 0;
    mem_zero(S, sizeof *S);
    S->magic = MAGIC;
    S->mode = MODE_NORMAL;
    S->cur_pair = -1;
    S->cur_payload = -1;
    S->native_pair = -1;
    S->pending_payload = -1;
    S->deferred_issue_pair = -1;
    S->deferred_takeover_pair = -1;
    S->prev_title = 0xFFFFFFFFu;
    S->prev_sysw = 0xFFFFFFFFu;
    S->opt_latch = -1;
    S->direct_fake_pair = -1;
    return 1;
}
