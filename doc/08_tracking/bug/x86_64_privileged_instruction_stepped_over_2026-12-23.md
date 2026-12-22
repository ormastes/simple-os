# x86_64: a ring-3 program goes on after a privileged instruction

Status: OPEN (P1). Fix: lane L20, branch `work/simpleos-runtime-20261223` (fault stop, not finished at b2307ef).

- Seen: `examples/simple_os/userspace/ring3_proof` executes `hlt` in ring 3. The processor faults (serial log: `rip=0x000000004006059b`, `errcode=0`, `cs=0x2b`, then `END FRAME (recovering)`). The kernel's fault handler steps over the instruction and returns: the program prints `SURVIVED the privileged instruction` and ends with status 0.
- Wanted: the program ends with a status that says so; the kernel and other programs go on.
- Why it matters: the handler "recovers" by going on, so a program that did something forbidden keeps running with wrong state. Other kinds of fault were not tried.
- Check: `test/03_system/os/ring3_proof/ring3_proof.shs`, line "the program must end after the privileged instruction". It is red until the fix is in and must not be relaxed.
