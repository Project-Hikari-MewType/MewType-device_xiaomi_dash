/* placeholder for proprietary mi_module.h - RE pending */
/* MI_SCHED_TYPE: number of scheduler hook types (EAS/WALT) */
#ifndef MI_SCHED_TYPE
#define MI_SCHED_TYPE 2
#endif

/* Scheduler hook structs (opaque - RE pending).
 * Empty structs cause -Werror=empty-body under -Wall -Werror in GCC C,
 * so each struct has a single dummy member to remain a complete type. */
struct enqueue_task_fair_hooks { int _pad; };
struct dequeue_task_fair_hooks { int _pad; };
struct find_energy_cpu_hooks { int _pad; };
struct walt_get_indicies_hooks { int _pad; };
struct mi_try_to_wake_up_hooks { int _pad; };
struct metis_choose_cpu_args { int _pad; };

/* LAYERED_LOAD enum values */
#define LAYERED_LOAD_UPDATE 0
#define LAYERED_LOAD_DEC 1
#define LAYERED_LOAD_INC 2
