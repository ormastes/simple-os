# After 256 started programs no program gets DMA, and a device grant leaves its IRQ route behind

Status: open. Found by lane L29 by reading simple-os main at fd26bf74. Not run,
neither in a spec nor in a booted kernel.

The clean-up table of a task is indexed by task id and holds 256 of them
(`kernel/lifecycle/task_cleanup.spl:24`, `val MAX_TASKS: u64 = 256`). Task ids
are never reused: `kernel/scheduler/scheduler_types.spl:127` and `:146` only
count up. So the limit is not 256 programs at a time but 256 since the start.

For a task with an id from 256 on:

| place | what happens |
|-------|--------------|
| `kernel/lifecycle/task_cleanup.spl:60` | `task_register_resource` answers false |
| `kernel/ipc/syscall_device.spl:434` | DMA is refused with -12 (ENOMEM), although memory is free |
| `kernel/ipc/syscall_device.spl:244-247` | the device grant does not look at the answer: it succeeds, and nobody records the notification and the IRQ route |
| `kernel/lifecycle/task_cleanup.spl:111` | `task_cleanup` returns at once: that route and that notification stay when the program ends |

The same silent loss happens to any task that already has 16 entries
(`MAX_RESOURCES_PER_TASK`).

Notifications made by a program itself are not recorded at all on main. Branch
`work/file-owner-20261223` records them, and then refuses them from id 256 on.

## Repair

1. The device grant refuses when a clean-up entry cannot be made and leaves
   nothing behind. Lane L29, on its branch, with a test.
2. The table is keyed by the slot of the live task and its lifecycle generation
   instead of by task id. Lane L30. This one removes the limit. Its test: the
   300th program still gets a notification and a DMA buffer, and gives both back.

## Not repaired on purpose

The bring-up launcher (`kernel/loader/x86_64_fs_exec_ring3.spl:638`) gives back
no DMA, notifications or IRQ routes when its program ends. It goes away when
programs start through the spawn path.
