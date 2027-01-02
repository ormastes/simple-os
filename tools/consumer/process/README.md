# Local Linux process inspection and graceful termination

Install with `spm install simple-os --source --install-dir="$HOME/packages"`.
From `$HOME/packages/simple-os`, set SIMPLE_PROJECT_ROOT to an absolute
Simple release/1.0.0 source checkout and use a self-hosted compiler on PATH.
This tool needs Linux procfs and libc with pidfd_open and pidfd_send_signal
(tested on Linux x86-64). An unavailable handle blocks the action.

```sh
sh tools/consumer/process/build.sh
python3 tools/consumer/process/test_process.py ./consumer-process
```

Choose the PID of a disposable process you own from the monitor. Run
`./consumer-process inspect PID` to see the numeric owner, boot ID and
start time in kernel clock ticks since boot. Run
`./consumer-process terminate PID` to preview SIGTERM. Compare all
fields with the intended target before typing the entire confirmation
line. EOF or a different line cancels. Never pipe untrusted input into
the confirmation prompt.

The action opens a pidfd before preview and holds it through confirmation.
It requires the caller's real and effective UID to match all four target
UIDs. It checks the process leader, boot ID, start ticks and the kernel's
PID binding for the descriptor again before sending SIGTERM through that
descriptor. PID 1 and the tool's own PID are ineligible. There is no
remote action, numeric kill fallback, escalation, batch mode or SIGKILL.

The identity describes a process lifetime. An exec inside that process
does not start a new lifetime. Success reports signal delivery. A process
can handle or ignore SIGTERM and continue running. Exit 2 means invalid
arguments, 3 means unavailable or changed identity, 4 means cancellation
and 5 means signal delivery failed.

The test creates its own fixtures. It checks a name containing a newline
and closing parentheses, the retained pidfd while waiting for input,
mismatched confirmation fields, cancellation, a target exiting during
preview and a child that handles SIGTERM and exits with status 43.
