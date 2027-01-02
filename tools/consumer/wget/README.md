# Hosted wget for SimpleOS packages

Install with `spm install simple-os --source`. From the installed repository,
follow the [shared downloader prerequisites](../download/README.md), then run

```sh
sh tools/consumer/wget/build.sh
python3 tools/consumer/wget/smoke.py ./wget
./wget "$HTTPS_URL" -o archive.bin --sha256 "$TRUSTED_SHA256"
./download status "$JOB_ID"
./wget -c "$JOB_ID"
```

The optional build argument is the output path, relative to the package root
or absolute. Keep the native wget executable beside `download` and
`download.https`. The builder creates the pair if absent. Rebuild the
download pair explicitly after upgrading an existing installation. This
hosted Linux adapter uses procfs to locate the worker and does not search
PATH. The worker owns the persistent queue, certificate validation,
validator-bound resume, SHA-256 verification and no-overwrite publication.

- Use a trusted working directory. Supply a local file name and a public
  HTTPS URL without credentials. The lowercase SHA-256 must come from a
  trusted source. The CLI prints the job ID unless quiet.
- As in SimpleOS, `-o FILE` saves output. `-O FILE` is an alias. GNU
  `-o LOG` and stdout streaming are unsupported. Without an explicit name
  the final URL segment is used, falling back to `index.html`.
- `-q` suppresses transfer output. `-t N` allows 1 to 5 total attempts
  (default 1). Only transfer errors trigger another attempt.
- `-c JOB_ID` continues an existing queue job from this working directory.
  The stored URL, output and digest are reused. Byte range handling belongs
  to the [worker](../download/README.md). This differs from GNU `-c URL`.
- `-h` prints help. Exit 2 indicates invalid usage. Other worker exit statuses
  propagate. The local TLS fixture requires Python 3 and OpenSSL.

The guest [wget entry](../../net/wget_tool.spl) stays unchanged. Its HTTP
command has no hosted Linux procfs, executable sibling or libcurl contract.
The hosted front end requires HTTPS and a digest and does not replace the
guest command.
