# Verified download queue and HTTPS downloads on hosted Linux

Install the source package with SPM. Use a self-hosted Simple compiler on
PATH and set SIMPLE_PROJECT_ROOT to an absolute Simple release/1.0.0 source
checkout. Build with a C compiler, GNU-compatible linker, libcurl development
headers and libcurl.so.4 (8.4 or later). The CLI uses Linux coreutils.

```sh
spm install simple-os --source --install-dir="$HOME/packages"
cd "$HOME/packages/simple-os"
sh tools/consumer/download/build.sh
python3 tools/consumer/download/smoke.py ./download
python3 tools/consumer/download/smoke.py ./download --resume-only
python3 -B tools/consumer/download/smoke.py ./download --queue-only
./download "$HTTPS_URL" archive.bin "$TRUSTED_SHA256"
```

Keep download and download.https together. The CLI resolves its sibling via Linux procfs, including when launched through PATH. Work in
a trusted directory writable only by you. Supply a single output file name
in that directory and an independently trusted lowercase SHA-256 digest.
Use public URLs without credentials or secrets. Command arguments can be
visible to other processes. The adapter honors SSL_CERT_FILE for a CA file.

Simple allocates a private staging directory. The C adapter streams a single
HTTPS 200 response through libcurl, checks write errors and syncs the file.
The connection timeout is 15 seconds and the total limit is 30 minutes.
The file size cap is 10 GiB. Redirects are rejected. Only an explicit resume can accept a partial response.
Simple verifies the staged bytes and publishes by atomic hard link, which
requires a local filesystem with hard-link support. Existing destinations
are preserved. A crash can leave a private .download-* directory. Check
that a transfer is no longer running before cleaning it up.

| Exit | Result |
| --- | --- |
| 0 | Verified and published |
| 2 | Invalid arguments |
| 3 | Provider, TLS, network, response or write failure |
| 4 | Digest check failed |
| 5 | Staging, publication or queue storage failed |
| 6 | Another worker holds the job |

The smoke test needs Python 3 and OpenSSL. It serves a 16,777,472-byte
binary fixture over local TLS, compares every byte, and checks rejection of
plaintext transport, traversal, malformed hashes, an untrusted certificate,
truncation, redirects, a wrong digest, and existing files and symlinks.
The Linux x86-64 run used libcurl 8.18.0 and the rc.85 compiler with Simple
runtime source 69a8847290c0c4dccd97c0367067a2ec9939378a.

## Retry interrupted downloads

Use the following command for both the initial attempt and each retry.

```sh
./download "$HTTPS_URL" archive.bin "$TRUSTED_SHA256" --resume
```

After a network interruption during a 200 response, a known length and a
strong ASCII ETag allow a private checkpoint in the working directory.
The file is named `.download-resume-<digest>`. Its Linux user xattr stores
the public URL, ETag and total length. A filesystem without user xattrs can
still download, but cannot save checkpoints. No credentials belong in the URL.
A failed first attempt without a usable validator leaves no partial file.

With the same URL and digest, the provider locks the prefix and requests
the remaining bytes with Range and If-Range. A 206 must match the strong
ETag, exact Content-Range and total length. The provider copies the prefix
into fresh private staging before writing the tail, so allow space for both
copies. A 200 starts fresh. Full-file SHA-256 remains mandatory in both
cases. An interrupted tail or invalid 206 preserves the original checkpoint.
To discard it, remove only the specific checkpoint you own after stopping
all jobs using it. A normal invocation ignores any existing checkpoint.

The resume fixture verifies request headers, exact bytes, replacement via
200, changed ETag, wrong offset, weak ETag, wrong digest and a symlink.

## Persistent queue

Use a shared, trusted downloads directory on a local Linux filesystem.
Install both binaries together and use the absolute path to the CLI.

```sh
tool="$HOME/packages/simple-os/download"
cd "$HOME/Downloads"
job=$("$tool" submit "$HTTPS_URL" archive.bin "$TRUSTED_SHA256")
"$tool" status "$job"
"$tool" run "$job"
"$tool" status "$job"
```

Each successful submit returns a new 32-character lowercase hexadecimal
ID. Save the ID. Browser and CLI callers must use the same working directory
and pass arguments separately. Use status and run on the existing ID when
reconnecting. Submitting again creates another job. Public URLs and output
file names are stored in plaintext in a private SDN record. Never submit
credentials, cookies, signed links or secret query parameters. The queue
rejects userinfo, @, quotes, backslashes, line breaks and reserved names.

| Command | Behavior |
| --- | --- |
| submit URL FILE SHA256 | Persist a queued request and print its ID. |
| status ID | Print queued, transferring, pausing, paused, cancelling, cancelled, verifying, published or failed. |
| pause ID | Pause a queued job or request interruption of a running transfer. |
| resume ID | Move a paused job to queued. Run it to continue. |
| cancel ID | Cancel before verification. A cancelled job cannot be retried. |
| run ID [BYTES_PER_SECOND] | Process a queued request synchronously. Published jobs return success without another network request. |
| retry ID | Requeue a failed or interrupted job. If publication already linked the verified payload, recover the published state instead. |

A successful active control request means accepted. Poll status for completion.
The worker exits 7 on pause and 8 on cancellation. A busy lock returns 6.
Repeat the pending control after a worker crash. Verification closes the
control window. Cancellation discards staging and checkpoint files on a
best-effort basis. A pause retains an HTTPS checkpoint with a strong ETag
or a provisional FTPS/SFTP prefix when possible. Otherwise the next
run restarts from zero or the last usable prefix. The optional positive decimal receive limit (up to ten
digits) applies to this run only. Rate-limited runs use a 60-second
low-speed timeout instead of the ordinary total deadline.

After ordinary failure or worker termination, run `"$tool" retry "$job"` and then
`"$tool" run "$job"`. Resume is automatic when the provider retained a
valid prefix. A worker holds an exclusive nonblocking job lock. Readers
can observe status during the transfer. An interrupted job keeps its last
durable state until retry. Published describes the original result even if
someone later removes or changes the file.

Each private `.simple-downloads/ID/job.sdn` snapshot is synced and atomically
replaced. The job stores its own partial data, separate from one-shot
downloads. A job ID selects a single transfer. No background scheduler or
automatic retry loop runs. The queue test covers separate CLI processes,
a 200 interruption and 206 retry, exclusion during a live transfer, worker
termination, a simulated crash after publication and a conflicting file.
The 10 GiB resource benchmark and SimpleOS guest qualification remain open.

## Large binary transfer check

Run `TMPDIR=/absolute/scratch python3 tools/consumer/download/large_transfer.py ./download`
on Linux with Python 3, OpenSSL and 12 GiB free. This generates a 10 GiB
indexed binary stream on loopback HTTPS, submits and runs one job, checks
publication, and independently compares every output byte. Only the worker
phase is timed, including digest validation and publication. The harness
samples aggregate worker and descendant RSS about every 20 ms. This is a
sampled absolute value, including shared pages in each process. It excludes
the fixture server and might miss short peaks.

On 2027-01-02 KST, Linux x86-64, [queue da6a469](https://github.com/ormastes/simple-os/commit/da6a469f85cf26bec287121cc4f4dfd9638219da),
rc.85 compiler and Simple runtime source 69a8847290c0c4dccd97c0367067a2ec9939378a,
the worker completed in 11.55 s with 15,908 KiB peak sampled RSS. All
10,737,418,240 bytes matched. This single loopback run was below the
128 MiB budget even before subtracting idle memory. It does not establish
WAN throughput, concurrent job capacity or performance on other systems.

| SHA-256 | Local run |
| --- | --- |
| Payload | `511eaa802e2c49e0ba5cfbc03317d7baaf05c38a79484870fd96bcfc6d0b9e85` |
| Worker | `a30175fccde5f0308f367d9395fd909272f2d834a6451bed294205e407791185` |
| HTTPS adapter | `890143c0d61c30185b4dd7d3b182858358acf0dec30b3948b7ba4caa051480d4` |

## Remote files on Linux

Queued jobs also support passive anonymous FTP and implicit FTPS, plus SFTP
through a running SSH agent. Supply a trusted SHA-256 for every file.
The same run, pause, cancel, resume and retry commands apply. Plain FTP
restarts at byte zero. FTPS and SFTP can resume queued transfers.
Use a direct connection. HTTP gateways and credentials in URLs are rejected
or bypassed. Plain FTP exposes both file contents and paths on the network.

```sh
download submit-plaintext-ftp ftp://mirror.example/file legacy.bin "$SHA"
download submit ftps://mirror.example/file secure.bin "$SHA"
export SIMPLE_SFTP_USER=myaccount
export SIMPLE_SFTP_KNOWN_HOSTS="$HOME/.ssh/known_hosts"
download submit sftp://files.example/absolute/path local.bin "$SHA"
download run "$JOB_ID"
```

Use the returned ID for JOB_ID. For SFTP, independently verify and enroll
the host key and set both variables in the worker environment. Unknown or
changed keys fail. No interactive trust prompt or password fallback is
provided. Agent selection and the account are worker settings. Keep the
same settings for retries. FTPS requires TLS on control and data channels.
Use the platform CA bundle or a trusted SSL_CERT_FILE.

Run `python3 protocol_smoke.py /absolute/download` as an unprivileged user
with pyftpdlib, pyOpenSSL, OpenSSL, OpenSSH server and client installed.
The isolated loopback test checks arbitrary binary bytes, wrong digests,
untrusted certificates, SSH agent access and missing or changed host keys.

### Resume FTPS and SFTP jobs

For an active transfer run `download pause "$JOB_ID"`, wait for paused
status, then use `download resume "$JOB_ID"` and `download run "$JOB_ID"`.
After a failure use retry instead of resume. This applies to queued jobs.
The one-shot --resume command remains HTTPS-only.

An incomplete response with a known total can preserve a private prefix
in the job directory. This requires Linux user xattrs. A new checkpoint
atomically replaces the previous one only after its bytes and metadata
have been synced. The xattr records the total, account name and URL.
Do not include secrets in URLs. Keep the SFTP account unchanged. Without
a checkpoint, retries start from zero. A killed worker can only recover
a checkpoint that was already saved.

On retry the provider locks the prefix, checks ownership, URL, account,
size and link count, then copies it into fresh staging. Allow enough space
for the prefix and staging file together. Authentication runs again.
The transfer requests an FTPS REST or SFTP read offset and checks the
returned length and final file length. Neither protocol supplies an HTTP
strong ETag. The prefix remains untrusted until the entire staged file
matches the expected SHA-256. A mismatch fails without publication.
After a mismatch the next retry starts at zero.

Run the following tests from this directory. In addition to the protocol
smoke dependencies, SFTP offset checks use the read-only OpenSSH server
at /usr/lib/openssh/sftp-server with logging in the disposable directory.

```sh
python3 protocol_smoke.py /absolute/download --resume-only
python3 protocol_smoke.py /absolute/download --resume-only --negative
```

On Linux x86-64, both isolated loopback servers observed an offset of
131,072 bytes after two pauses on a 1,048,832-byte binary fixture. Each
worker retained the checkpoint on trust failure and recovered exact
bytes after trust was restored. Both rejected a corrupted prefix before
publication, restarted cleanly on retry and removed a cancelled checkpoint.
This evidence covers anonymous implicit FTPS and SFTP using an SSH agent.

## Download Manager

Run `download --gui` on a Zenity 4 desktop or `download --tui` in a
terminal. Both open the private queue in the working directory. Choose
Add for HTTPS, FTPS or SFTP. Select a row and Actions in the GUI or
enter `start JOB_ID`, `pause JOB_ID`, `resume JOB_ID`, `retry JOB_ID` or
`cancel JOB_ID` in the terminal. Resume requeues a paused transfer.
Cancellation is final. Views show 40 jobs per page, suppress URLs and
replace names outside a small display alphabet with a generic label.

Use `download list` to inspect all jobs. Run `download drain` in a second
terminal for a sequential pass, oldest directory modification time first.
This checks each job when reached, skips nonqueued jobs and leaves new
submissions for the next pass. Per-job locks still exclude concurrent
writers. Run and drain wait for completion. Only one drain pass can run
at a time. Use Refresh to read the latest state.

Both drain and background accept a worker count from 1 through 4 and an
optional decimal receive budget in bytes per second. With no arguments
a pass uses one worker and no explicit rate limit. For example,
`download drain 2 16777216` runs at most two jobs, each with an 8 MiB/s
libcurl limit. Use `download background 4` for four detached slots.

The supervisor divides the budget by the configured slot count, rounding
down. The budget must give every slot at least one byte per second.
Limits are per pass and allow short bursts. Spare bandwidth stays unused
when a slot is idle. Separately launched jobs are outside the pass.
The next queued job can start as soon as any slot finishes. A job failure
does not stop the pass. Foreground output includes worker diagnostics and
one job ID and exit status per completed child. Inspect individual job
states after any nonzero result. A pass does not retry failed jobs.
An interrupted supervisor can leave running jobs behind. Their per-job
locks still prevent duplicate writers.

Use `download start JOB_ID` for one queued job or `download background`
for a detached pass over an existing queue. On Linux with
glibc 2.34 or newer these commands start an independent session with
standard descriptors redirected to /dev/null. Start in the GUI or TUI
also returns to the list. Success means the worker executable started.
A competing worker may acquire the lock first. Confirm actual results
by job ID. New submissions after the pass need another start.
The worker inherits the current directory and environment. Closing the
manager leaves it running. Logging out may terminate the user session.

`download progress JOB_ID` prints the state and staged byte count.
`download watch JOB_ID` samples every half second until pause, cancellation,
publication or failure. Interrupting watch only stops the display. A queued
job waits for a worker and an interrupted worker may require retry.
The byte count measures the current staging file or saved checkpoint,
not network traffic or verified bytes. A dash indicates no current reading.
After publication the destination is independent of queue observations.

Test the terminal and batch worker with `python3 smoke.py ./download --manager`.
Run `python3 smoke.py ./download --manager-gui` under a private Xvfb display
with Zenity 4 and xdotool to exercise selection, pause and background start.
Run `python3 smoke.py ./download --background` for detached CLI and terminal
workers, live byte counts, batch exclusion and interrupted checkpoints.

Use `python3 smoke.py ./download --parallel` to exercise concurrent gated
HTTPS responses, slot refill, batch exclusion, a queued pause and a shared
rate limit. Use `python3 smoke.py ./download --batch-failure` for default
ordering and a digest failure followed by successful publication.
