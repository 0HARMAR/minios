/* Synchronous workqueue/timer subset for the UEFI wireless stack. */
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

bool queue_delayed_work_on(int cpu, struct workqueue_struct *wq,
                           struct delayed_work *dwork, unsigned long delay)
{
    (void)cpu; (void)wq; (void)delay;
    if (dwork && dwork->work.func)
        dwork->work.func(&dwork->work);
    return true;
}

void __flush_workqueue(struct workqueue_struct *wq) { (void)wq; }
bool flush_work(struct work_struct *work) { (void)work; return true; }
bool cancel_work_sync(struct work_struct *work) { (void)work; return true; }
bool cancel_delayed_work_sync(struct delayed_work *dwork) { (void)dwork; return true; }

int mod_timer(struct timer_list *timer, unsigned long expires)
{ (void)timer; (void)expires; return 0; }
void add_timer(struct timer_list *timer) { (void)timer; }
int del_timer(struct timer_list *timer) { (void)timer; return 0; }
int del_timer_sync(struct timer_list *timer) { (void)timer; return 0; }
