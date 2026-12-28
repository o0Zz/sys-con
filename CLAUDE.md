# CLAUDE.md

## Git

- **Commit and push every finished piece of work.** One commit per logical change, straight
  to `master`, Conventional Commits style, then `git push origin master`. Do not wait to be
  asked.
- **No Claude sign-off.** No `Co-Authored-By`, no session line, no "Generated with" footer.
- **Never commit a change whose device build or host tests failed.** When hardware
  verification is still pending, commit anyway and say so in the report.

## Changelog

- **Keep it simple.** One short line per user-visible change, in plain words, with the issue
  number when there is one. Leave out build, CI, refactor and warning commits, and skip
  sections and technical detail.

## Code style

- **No fallbacks, no compatibility shims.** Implement exactly one path — the correct one. Do
  not add "if the new way fails, try the old way" branches, legacy aliases, defensive
  defaults that paper over a missing value, or dead configuration kept around for
  compatibility. If something is wrong or absent, fail loudly at the point it is detected.
- **Breaking changes are fine — prefer them over accretion.** Rename, change signatures,
  delete config keys and drop old behaviour when that yields the cleaner design. There is no
  external API to preserve and no deprecation period; update every call site in the same
  change and say in the report what broke.
- **Avoid comments.** Code must speak for itself — use clear names and structure instead of explaining what the code does. Only comment non-obvious things: a hardware quirk, a protocol constraint, a workaround, or a "why" that cannot be read off the code. Do not add comments that restate the line below them, and do not leave narration of changes in the code.
- **Naming.** Types, functions and methods PascalCase; members `m_snake_case`; struct fields,
  parameters and locals snake_case; constants and enumerators PascalCase (`constexpr`, never
  `#define`); enums are `enum class`. File-scope state sits in an anonymous namespace as
  `g_name`. App and platform code live in `namespace syscon`, the library in `controllerlib`.
  A file is named after the class it holds.
- **Services are objects.** Something with a lifetime (a thread, a service handle, a session)
  is a class whose constructor or `Start()` acquires it and whose destructor releases it, owned
  by `App`; no `Initialize()`/`Exit()` free-function modules over file-scope globals. Threads
  are `syscon::Thread`.

## Working with me

- **I'm an engineer.** Skip the beginner explanations and go straight to the technical point.
- **Keep plans minimal.** Write the shortest plan that is still executable — the change, the files touched, how to verify. No long write-ups, no restating what I already said, no listing alternatives I did not ask for.

## HID MITM (`mode=mitm`)

- **One server, on libnx.** `src/platform/libnx/HidMitmServer.cpp`, a hand-written server;
  log lines read `HidMitm: ...`. `src/platform/ams/` is the former libstratosphere server,
  kept as reference only: nothing builds it.
- **In the MITM server, never touch TLS between a syscall and the use of its message.** The
  logger writes the SD card, which is IPC and reuses the TLS command buffer; a single log line
  after `BuildCmifReply` once sent the applet an fs reply and wedged the whole console
  (ICMP alive, all TCP dead, power-cycle). Requests are snapshotted into `m_request` right
  after the syscall, replies staged in `g_reply` and copied into TLS just before sending —
  keep it that way. Tell: a wrong `aruid` in the log, or `SFCO` inside a request.
- **A MITM registration on `hid` survives sys-con's death until reboot.** sm never reclaims
  it and refuses `UninstallMitm` from non-owners, so after `devtools stop`/`restart` the next
  sys-con gets `0x815` and runs without a MITM. Never abort on a failed
  `smMitmInstall` (the abort fatals the console). **Test mitm mode after a reboot, never a
  restart.**
- **Only the application and the Album are mitm'd** (`HidSharedMemoryManager::ShouldMitm`;
  "application" covers Nintendo's `0x01…` range from `0x0100000000010000` and homebrew
  forwarders' `0x05…` range, #138).
  qlaunch, am, the applets and overlays talk to the real hid. A run proves nothing unless the
  log shows a client intercepted (`HidMitm: session accepted` / `CreateAppletResource hooked
  for program`, or `HidMitmService creation for program id` at Debug). Targets: the companion
  NRO (`/switch/sys-con.nro` under hbmenu via the Album, shows buttons, six-axis, and
  vibration "Permitted"/echo) and any game.
- **Data plane:** the pad is a plain hiddbg device carrying the whole state, Home and Capture
  included, exactly as in `mode=hiddbg`. Each view's fake (application / Album, allocated at
  `Start()`) is a copy of the client's own real view, done top-down so a lifo header is never
  newer than its storage. sys-con writes only the `full_key_six_axis_sensor_lifo` of a pad
  with motion (hiddbg's virtual six-axis reaches no client) and answers the vibration
  commands for its slots (hid reports a hiddbg device as not mounted). Everything else -
  styles, the grip screen, an overlay taking the input away - is the real hid's doing.
- **Fatals:** use the `hw-triage` skill. `0xFFE` is `std::abort` with the failing Result in
  X[0].

## Hardware test rig

- **Drive the UI with the UDP pad** (`python tools/networkpad.py --host <console> tap A`),
  which reaches every process in both modes, including the "press the same button three
  times" pairing screen. The touch panel (`python tools/devtools touch X Y` / `swipe`, in
  `devtools screenshot`'s 1280x720 space, handheld only) covers what the pad cannot. Home on
  the UDP pad does nothing, in either build.
- **Do not `devtools iterate` in mitm mode on this console.** It stops sys-con to deploy, and
  stopping a sys-con that holds the `hid` MITM with a live client aborts sm (fatal `0xFFE`
  in `0x0100000000000004`). Upload `exefs.nsp`, check its hash, then `power/restart`: the
  boot2 flag starts the new build.
- **The test console carries sys-con's `boot2.flag` on purpose.** `devtools doctor`'s boot2
  check is red by design; never run `setup-console --write` (it deletes the flag). As a
  consequence sys-autopilot reports `running: false` for sys-con and `/process/start` fails
  with `0x00010801` — check `/atmosphere/contents/<TID>/flags/` and the mtime of
  `/config/sys-con/log.txt` before chasing a memory budget.
- **sys-autopilot drops `hid:dbg` whenever it launches a sysmodule** (`/input/tap` →
  `0xe401`). To get input back with sys-con running, `POST /process/start
  {"titleId":"0100000000001007"}`: it fails in the location resolver and reopens `hid:dbg` (also what wakes scripted
  input on a fresh boot).
  **Never start/stop Tesla or sys-patch for this — it took the console down.** Known-good binary:
  `C:\dev\sys-autopilot\sys-autopilot-1.5.0-known-good.nsp`.
- **`/process/start` only launches sysmodules under `/atmosphere/contents`;** games are
  launched by driving the Home Menu.
