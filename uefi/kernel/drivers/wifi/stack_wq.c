/* Workqueue/timer subset for the UEFI wireless stack.
 *
 * There is no scheduler: plain work runs inline (the callers expect the work to
 * make progress before they continue) while *delayed* work is queued against
 * jiffies and drained from minios_poll().  Running delayed work inline was the
 * wrong model: iwlwifi schedules its scan timeout 30 s ahead, and firing it
 * immediately forced an NMI into the firmware ("Microcode SW error detected")
 * before the scan had a chance to complete.
 */
#include <linux/workqueue.h>
#include <linux/timer.h>
#include <linux/delay.h>
#include <linux/jiffies.h>
#include <linux/errno.h>

struct workqueue_struct *system_wq = (struct workqueue_struct *)1;
struct workqueue_struct *system_highpri_wq = (struct workqueue_struct *)1;
struct workqueue_struct *system_long_wq = (struct workqueue_struct *)1;
struct workqueue_struct *system_power_efficient_wq = (struct workqueue_struct *)1;

struct workqueue_struct *alloc_workqueue_noprof(const char *fmt,
                                                unsigned int flags,
                                                int max_active, ...)
{
    (void)fmt; (void)flags; (void)max_active;
    return (struct workqueue_struct *)1;
}

void destroy_workqueue(struct workqueue_struct *wq) { (void)wq; }

bool queue_work_on(int cpu, struct workqueue_struct *wq, struct work_struct *work)
{
    (void)cpu; (void)wq;
    if (work && work->func)
        work->func(work);
    return true;
}

/* Delayed work: bounded table, drained by minios_poll(). */
#define MINIOS_DELAYED_MAX 32

static struct {
    struct delayed_work *dwork;
    unsigned long expires;
} g_delayed[MINIOS_DELAYED_MAX];

static int delayed_find(struct delayed_work *dwork)
{
    int i;

    for (i = 0; i < MINIOS_DELAYED_MAX; i++)
        if (g_delayed[i].dwork == dwork)
            return i;
    return -1;
}

extern unsigned long minios_jiffies(void);

static bool delayed_add(struct delayed_work *dwork, unsigned long delay)
{
    int i = delayed_find(dwork);

    if (!dwork || !dwork->work.func)
        return false;
    if (i < 0) {
        for (i = 0; i < MINIOS_DELAYED_MAX; i++)
            if (g_delayed[i].dwork == (struct delayed_work *)0)
                break;
        if (i == MINIOS_DELAYED_MAX) {
            /* Table full: better to run late than to drop the work. */
            dwork->work.func(&dwork->work);
            return true;
        }
        g_delayed[i].dwork = dwork;
    }
    g_delayed[i].expires = minios_jiffies() + delay;
    return true;
}

static void delayed_del(struct delayed_work *dwork)
{
    int i = delayed_find(dwork);

    if (i >= 0)
        g_delayed[i].dwork = (struct delayed_work *)0;
}

/* Run every delayed work whose deadline has passed. */
static void minios_timers_run(void);

void minios_wq_run(void)
{
    int i;

    for (i = 0; i < MINIOS_DELAYED_MAX; i++) {
        struct delayed_work *dwork = g_delayed[i].dwork;

        if (!dwork)
            continue;
        if ((long)(minios_jiffies() - g_delayed[i].expires) < 0)
            continue;
        g_delayed[i].dwork = (struct delayed_work *)0;
        if (dwork->work.func)
            dwork->work.func(&dwork->work);
    }

    minios_timers_run();
}

bool queue_delayed_work_on(int cpu, struct workqueue_struct *wq,
                           struct delayed_work *dwork, unsigned long delay)
{
    (void)cpu; (void)wq;
    return delayed_add(dwork, delay);
}

bool mod_delayed_work_on(int cpu, struct workqueue_struct *wq,
                         struct delayed_work *dwork, unsigned long delay)
{
    (void)cpu; (void)wq;
    return delayed_add(dwork, delay);
}

bool cancel_delayed_work(struct delayed_work *dwork)
{
    int i = delayed_find(dwork);

    if (i < 0)
        return false;
    g_delayed[i].dwork = (struct delayed_work *)0;
    return true;
}

bool cancel_delayed_work_sync(struct delayed_work *dwork)
{
    return cancel_delayed_work(dwork);
}

void __flush_workqueue(struct workqueue_struct *wq) { (void)wq; }
bool flush_work(struct work_struct *work) { (void)work; return true; }
bool cancel_work_sync(struct work_struct *work) { (void)work; return true; }
bool cancel_work(struct work_struct *work)
{
    (void)work;
    return true;
}

/*
 * Timers: bounded table drained from minios_wq_run(), the same model as the
 * delayed-work table above.  The old stubs never armed anything at all, so
 * every mac80211 timer (scan abort, connection monitoring, BSS aging) was dead.
 */
#define MINIOS_TIMER_MAX 32

static struct {
    struct timer_list *timer;
    unsigned long expires;
} g_timers[MINIOS_TIMER_MAX];

static int timer_find(struct timer_list *timer)
{
    int i;

    for (i = 0; i < MINIOS_TIMER_MAX; i++)
        if (g_timers[i].timer == timer)
            return i;
    return -1;
}

static int timer_arm(struct timer_list *timer, unsigned long expires)
{
    int i = timer_find(timer);

    if (i < 0) {
        for (i = 0; i < MINIOS_TIMER_MAX; i++)
            if (!g_timers[i].timer)
                break;
        if (i == MINIOS_TIMER_MAX)
            return 0;
        g_timers[i].timer = timer;
    }
    g_timers[i].expires = expires;
    return 1;
}

static void minios_timers_run(void)
{
    int i;

    for (i = 0; i < MINIOS_TIMER_MAX; i++) {
        struct timer_list *timer = g_timers[i].timer;

        if (!timer)
            continue;
        if ((long)(minios_jiffies() - g_timers[i].expires) < 0)
            continue;
        /* Linux clears the pending state before running the callback, so a
         * callback that re-arms itself (mod_timer) works. */
        g_timers[i].timer = (struct timer_list *)0;
        if (timer->function)
            timer->function(timer);
    }
}

int mod_timer(struct timer_list *timer, unsigned long expires)
{
    int was_pending = timer_find(timer) >= 0;

    if (!timer_arm(timer, expires))
        return was_pending;
    return was_pending;
}

void add_timer(struct timer_list *timer)
{
    if (timer)
        (void)timer_arm(timer, timer->expires);
}

int del_timer(struct timer_list *timer)
{
    int i = timer_find(timer);

    if (i < 0)
        return 0;
    g_timers[i].timer = (struct timer_list *)0;
    return 1;
}

int del_timer_sync(struct timer_list *timer) { return del_timer(timer); }
int timer_delete(struct timer_list *timer) { return del_timer(timer); }
int timer_delete_sync(struct timer_list *timer) { return del_timer(timer); }

int timer_shutdown_sync(struct timer_list *timer)
{
    int pending = del_timer(timer);

    if (timer)
        timer->function = (void (*)(struct timer_list *))0;
    return pending;
}

void timer_init_key(struct timer_list *timer,
                    void (*func)(struct timer_list *), unsigned int flags,
                    const char *name, struct lock_class_key *key)
{
    (void)name;
    (void)key;
    if (!timer)
        return;
    timer->entry.next = (void *)0;
    timer->entry.pprev = (void *)0;
    timer->function = func;
    timer->expires = 0;
    timer->flags = flags;
}

/* A delayed_work's timer: run the work when the timer expires. */
void delayed_work_timer_fn(struct timer_list *t)
{
    struct delayed_work *dwork =
        (struct delayed_work *)((char *)t - offsetof(struct delayed_work, timer));

    if (dwork->work.func)
        dwork->work.func(&dwork->work);
}
