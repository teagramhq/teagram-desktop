## Running the tests

`test_unit` is a console binary covering the parts of the client that can be
checked without a display or a server. It links the same `td_mtproto` objects
the application does, so what it exercises is the shipped code.

It is built by the ordinary build — no option to turn on — and it runs in the
`Linux.` GitHub Actions workflow between the build check and the artifact
upload, so a failing test stops the upload.

### One command

From the repository root, with the `tdesktop:centos_env` image present and
the submodules checked out (`git submodule update --init --recursive --depth 1
-j 4`, about 90 seconds; without them the configure step dies on
`ModuleNotFoundError: No module named 'run_cmake'`):

```bash
docker run --rm -u $(id -u) -v $PWD:/usr/src/tdesktop -e CONFIG=Debug \
	tdesktop:centos_env \
	/usr/src/tdesktop/Telegram/build/docker/centos_env/build_tests.sh \
	-D CMAKE_CONFIGURATION_TYPES=Debug \
	-D TDESKTOP_API_TEST=ON \
	-D DESKTOP_APP_USE_PANGO=OFF
```

`build_tests.sh` configures the tree, builds `--target test_unit` only, and
runs it. Building just that target skips the application's own translation
units, which is most of the build: 171 compile steps against 2217 for the
client. On four arm64 cores that is about 13 minutes from cold and under a
minute for a rebuild after touching one file — a loop you can actually use,
which a full client build is not.

The exit code is the result: `0` all cases passed, `1` at least one failed —
or no case ran at all, which is treated as a failure rather than a pass, since
a binary that covers nothing would otherwise report success.

Output goes to stderr: a `run` line before each case and a `ok` or `FAIL` line
after it, so a case that aborts the process still names itself, plus a
`file:line` and both sides of the comparison for every failed check.

If the tree is already configured, the build and run alone are:

```bash
docker run --rm -u $(id -u) -v $PWD:/usr/src/tdesktop tdesktop:centos_env \
	bash -lc "cd /usr/src/tdesktop && cmake --build out --config Debug --target test_unit && out/Debug/test_unit"
```

### Run one case

Pass the registered case's exact name to run only that case:

```bash
out/Debug/test_unit --case EveryUpdaterEntryPointIsDenied
```

Without `--case`, the runner continues to execute every registered case. A
name that does not match a registered case runs none and exits nonzero. Linux
CI checks that the named case runs by itself and that an unknown name fails.

### Focused feedback on GitHub Actions

The opt-in `Unit feedback.` workflow provisions the Linux dependency image,
configures Debug with `TDESKTOP_API_TEST=ON`, and builds only `test_unit`.
Its `ref` input selects the source branch or full commit SHA independently
of the workflow revision. Its optional `cases` input accepts up to 32 exact
names separated by whitespace; an empty input retains the complete unit run.

For the updater integration cases:

```bash
gh workflow run unit_feedback.yml --repo teagramhq/teagram-desktop --ref dev \
  -f ref=FULL_SOURCE_SHA \
  -f cases='TeagramUpdateDownloadAcceptsProducerArtifactsAndDiscardsArchive TeagramUpdateDownloadAcceptsFixedSource TeagramUpdateChannelSwitchDoesNotDowngrade TeagramUpdateRestartWaitsForActiveWork TeagramUpdateWorkerShutdownCleansCandidateArchive TeagramUpdateDownloadFailsWithoutMutation TeagramUpdateRejectsUntrustedOrIneligiblePackage'
```

The job summary records the resolved source SHA, requested case names and
combined case counts. The `unit-feedback-<run-id>-<attempt>` artifact retains
`tested-sha.txt`, `unit-cases.txt` and `test_unit.log` for seven days, including
failed runs. Download it with `gh run download <run-id> --repo
teagramhq/teagram-desktop --name unit-feedback-<run-id>-<attempt>`.

Every requested case runs even if an earlier case fails. The log records each
case's exit status; any failed or incomplete case makes the batch fail after
reporting the combined results.

The job has a four-hour limit to include a cold dependency image build; the
configure, `test_unit` build and execution step has a 30-minute limit. This
feedback lane does not replace the required `Linux.` build/unit or formatting
checks. No release assets or shared dependency caches are written.

### Adding a case

Write a `TEST_CASE` in a file under `Telegram/SourceFiles/tests/unit/` and add
that file to `Telegram/cmake/tests_unit.cmake`. Registration happens at static
initialisation, so there is no central list of cases to keep in sync.

```cpp
TEST_CASE(SomethingHolds) {
	CHECK(condition);
	CHECK_EQ(actual, expected);
}
```

A case that cannot fail is not evidence of anything. When adding one, break
the code it covers on purpose, confirm the case goes red, and restore it.

### The build image

The workflow builds `tdesktop:centos_env` from
`Telegram/build/docker/centos_env/`. That directory's `Dockerfile` is a Jinja
template, not a Dockerfile: `docker build` on it as committed fails part way
through with `gcc: error: unrecognized debug output level 'z{%'`, because
`CFLAGS` still holds the unrendered `{% if DEBUG %}` markers. Render it first,
the way the workflow does:

```bash
cd Telegram/build/docker/centos_env
poetry install
DEBUG= LTO= poetry run gen_dockerfile > Dockerfile.rendered
docker build -f Dockerfile.rendered -t tdesktop:centos_env .
```

The image builds every dependency, Qt included, from source. On four arm64
cores it took about two and a quarter hours and came out at roughly 4.2 GB;
budget well more than that in free disk for the intermediate layers. It builds
natively on aarch64 — no emulation, no cross-compilation — and it is a
one-time cost, after which the loop above reuses it.

### test_text

`Telegram/SourceFiles/tests/test_text.cpp` is a separate, older thing: a
windowed application a human looks at, wired up by
`Telegram/cmake/tests.cmake` behind `DESKTOP_APP_TEST_APPS`, off by default. It
needs a display and does not report a pass or fail exit code, so it is not part
of CI.
