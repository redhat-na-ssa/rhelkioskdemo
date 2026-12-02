Do not distribute! Internal analysis of a customer email ([Observations.md](Observations.md)).

# Analysis: customer RFEs for GNOME headless sessions on RHEL 10 (v2)

**Version:** 2 (2026-12-01). Replaces version 1 from the same day.
**Compared against:** this project's conclusions (CLAUDE.md, [docs/architecture-options.md](../docs/architecture-options.md), [docs/multi-monitor-sharing-options.md](../docs/multi-monitor-sharing-options.md), [docs/feedback.md](../docs/feedback.md)), read-only checks on two RHEL 10.2 VMs, and hands-on tests of the customer's headless setup on two RHEL 10.3 VMs, one of them installed in FIPS mode.

## What changed since v1

v1 was based on the project's earlier findings and on read-only checks of sessions started through GDM's normal login. Since then we rebuilt the customer's setup (two users, headless sessions started at boot, one RDP port each) on a RHEL 10.3 test VM, and again on a RHEL 10.3 VM installed in FIPS mode, and tested their assumptions directly.

- **Confirmed by test (v1 said "not considered"):**
  - each session takes two X display numbers, and start order decides who gets which
  - Xwayland's handling of lock files
  - only one headless session per user
- **Corrected:**
  - **Display numbers:** the two numbers a session takes need not be adjacent.
  - **Lock files:** a stale lock is reclaimed only if it belongs to the same user.
  - **GDM is not absent:** the GDM daemon is required for headless sessions on their hosts.
  - **Helper name:** the session helper is `gdm-new-session` on 10.3, not `gdm-headless-login-session`.
  - **Rendering:** headless sessions use a different rendering path from our console-session VMs, so "same as theirs" was too strong.
  - **mutter 50:** RHEL 10.3 still ships mutter 49.4, not 50 as expected in [docs/feedback.md](../docs/feedback.md).
- **New findings:**
  - their workaround only works because of the readiness check (step 3); the `:1` placeholder (step 2) did nothing in our runs
  - one session per user is enforced in both polkit and GDM's code
  - headless sessions have no monitor until a client connects, and windows move when a smaller client connects
  - an ACL on the Xauthority file can replace `xhost`
  - a quick session restart is unreliable
  - X11 un-iconify fails while a session is locked
  - **FIPS:** username/password RDP login does not work in FIPS mode; Kerberos login does (v1 listed FIPS as untested)

## Summary

- **Their problem descriptions are accurate.** We reproduced the display-number swap exactly.
- **Their workaround works for a reason they don't state.** In our tests it was correct 10 of 10 times **only** with the readiness check on the first user's unit. Without it, 10 of 10 runs failed. The `:1` placeholder never did anything, and in some timings it makes things worse.
- **RFE 1 (fixed display number)** remains justified. We found no setting for it, and the numbers are clearly chosen by rule, since GDM's login screen always gets `:1024`.
- **RFE 2 (several sessions per user) needs a GDM code change.** It is blocked twice: by GDM's shipped polkit rule, and by GDM itself ("There's already an opened session for user").
- **Two of their pain points have answers today:**
  - `systemctl --user show-environment` gives `DISPLAY` and `XAUTHORITY` without scanning lock files
  - an ACL on the Xauthority file can replace the `xhost` exception
- **New risks they haven't mentioned:**
  - **No monitor at startup:** a headless session has no monitor (a 0×0 screen) until an RDP client connects, and Mutter moves windows when a client connects at a smaller size.
  - **Restarts:** a quick session restart can leave a position with no session and no error.
  - **FIPS:** with FIPS on, stock gnome-remote-desktop can't accept username/password RDP logins. Kerberos logins work, but need a Kerberos realm the thin clients can use. FIPS doesn't affect any of the display-number behaviour.
- **Still untested by us:** OpenShift Virtualization, RHEL 10.1.
- **The email is not ready to send.** The package-version placeholder (`[paste the output of: rpm -q ...]`) is still unfilled.

## How their setup differs from ours

| | Customer | This project |
|---|---|---|
| Sessions | One GNOME headless session per operator position, started at boot by `gnome-headless-session@<user>.service`, with no GDM login (the GDM daemon still runs, see 2.1) | One autologin `gnome-shell` session on seat0 via GDM |
| Remote access | Per-user `gnome-remote-desktop-headless.service`, one RDP port per user | `gnome-remote-desktop` mirroring the existing session (`mirror-primary`), port 3389 |
| Applications | Legacy X11 Motif programs under Xwayland with a fixed `DISPLAY`, all run as user1, also drawing on user2's display via `xhost` | Our own app, run as the session owner from a `systemd --user` unit |
| Platform | RHEL 10.1, OpenShift Virtualization, FIPS on, SELinux enforcing, air-gapped | RHEL 10.2/10.3, libvirt/KVM, FIPS off (one test VM with FIPS on), SELinux enforcing |

## How we tested

| VM | Use | Versions |
|---|---|---|
| `rhel10-atop` | RHEL 10.2, `gnome-shell` autologin session, read-only checks | gnome-shell 49.4-8, mutter 49.4-4, gdm 47.0-22, gnome-remote-desktop 49.3-4, Xwayland 24.1.9-4 |
| `rhel10-kiosk` | RHEL 10.2, `gnome-kiosk` autologin session, read-only checks | mutter 49.4-4, gdm 47.0-21, gnome-remote-desktop 49.3-3, Xwayland 24.1.9-4 |
| `rhel10-epel-motif` | RHEL 10.3, **customer setup rebuilt**: two users (`user1`, `user2`), headless sessions, RDP on 3389/3390, Motif 2.3.8 from EPEL | gnome-shell 49.5-13, mutter 49.4-6, gdm 47.0-32, gnome-remote-desktop 49.3-18, Xwayland 24.1.9-7 |
| `rhelfips` | RHEL 10.3 **installed in FIPS mode** (`fips=1`, crypto policy `FIPS`, OpenSSL FIPS provider active). Same customer setup, plus a throwaway Kerberos realm for the login tests | identical to `rhel10-epel-motif` |

All four VMs are GPU-less (virtio-vga without 3D). Only `rhelfips` has FIPS on.

Tools used:
- [tools/x11wmtest.c](../tools/x11wmtest.c) for X11 window-management checks
- a new Motif test app, [tools/motifprobe.c](../tools/motifprobe.c), which opens at a fixed position and logs every time its window moves
- `xfreerdp` as the RDP client

The customer runs RHEL 10.1, so their versions may be older. Ask them to fill in the `rpm -q` output.

## 1. Customer claims: test results

### 1.1 Display numbers depend on start order: confirmed

On RHEL 10.3, with the GDM login screen up and nobody logged in at the console (as on their hosts):

| Start order | user1 | user2 |
|---|---|---|
| user1, then user2 | `:0` + `:1` | `:2` + `:3` |
| user2, then user1 | `:2` + `:3` | `:0` + `:1` |

- GDM's login screen always holds `:1024`/`:1025`, so it never competes for the low numbers.
- The same two-numbers-per-session pattern appears in GDM-started console sessions on 10.2, under both gnome-shell and gnome-kiosk, so it is Mutter behaviour.
- **Correction to their model:** the two numbers do not have to be adjacent. With `/tmp/.X1-lock` already taken, a session took `:0` and `:2`.

### 1.2 Lock files naming a live PID are skipped: confirmed, with a caveat

| Placeholder in `/tmp/.X0-lock` (and `.X1-lock`) | Result |
|---|---|
| Owned by root, names PID 1 (alive) | Skipped. The session took `:2`/`:3`. |
| Owned by root, names a dead PID | **Also skipped**, not reclaimed. |
| Owned by the starting user, names a dead PID | Reclaimed. The session took `:0`/`:1`. |
| GDM login screen's own stale lock after it exits | Reclaimed by the next login screen (same `gdm` user). |

`/tmp` is sticky, so a session can't delete a stale lock that belongs to another user. A dead **root-owned** placeholder therefore blocks that display number until someone removes it, for example at the next boot. Their step 2 creates exactly that kind of file.

### 1.3 The customer's workaround: works, but because of step 3, not steps 1–2

We rebuilt it with systemd drop-ins: `user2`'s unit gets `Requires=`/`After=` on `user1`'s, plus an `ExecStartPre=` that writes the root-owned `/tmp/.X1-lock` naming PID 1 if the file is absent. We then ran 10 cold starts.

| Variant | Correct layout (user1 `:0`, user2 `:2`) |
|---|---|
| Steps 1 + 2 only (ordering + placeholder) | **0 of 10.** user2 took `:0` in 7 runs; user1 was pushed onto non-adjacent numbers such as `:0`/`:2`. |
| Steps 1 + 2 + readiness `ExecStartPost=` on **both** units (step 3) | **10 of 10.** Each display was claimed 0.4–0.5 s after start. |

Why:
- `gnome-headless-session@.service` is `Type=simple`. systemd treats it as started about 17 ms after launch, while Mutter claims the display about 0.5 s later.
- `After=` therefore only makes user2 wait if user1's unit has an `ExecStartPost=` that blocks until the display really exists.
- With that in place, the `:1` placeholder is never needed: user1 already holds `:1`.
- Without it, the placeholder is usually written **before** user1 claims `:1`. That moves user1 off its expected pair, and the root-owned placeholder can't be reclaimed afterwards (1.2).

**Recommendation to pass on:**
- Make sure the readiness check is an `ExecStartPost=` on **user1's** unit, not only user2's.
- Consider dropping the placeholder step.
- Confirm against their actual drop-ins, which they offer to share.

### 1.4 The Xauthority file has a random name: confirmed, but there is a supported way to find it

- The file is `/run/user/<UID>/.mutter-Xwaylandauth.XXXXXX`, with a new random suffix each session, passed to Xwayland as `-auth`.
- Each session, headless included, publishes `DISPLAY` and `XAUTHORITY` into the user's `systemd --user` environment:

```
$ systemctl --user show-environment     # as user2, headless session
DISPLAY=:2
XAUTHORITY=/run/user/1003/.mutter-Xwaylandauth.53C4Y3
```

- This appears about 26 ms after the display lock file. Their readiness script can read it (or root can run `systemctl --user -M user2@ show-environment`) instead of scanning lock files and directories.
- Apps started as `systemd --user` services in the session inherit both values automatically; we confirmed this for a Motif app in a headless session.
- **Caveat:** during a restart the old session's lock file and environment can still be present briefly. A readiness check should confirm the PID belongs to the *new* session (see 2.4).

### 1.5 One headless session per user: confirmed, enforced twice

1. **Polkit.** GDM's shipped `/usr/share/polkit-1/rules.d/20-gdm.rules` only lets `gdm` start a session for user X from a system unit named exactly `gnome-headless-session@X.service`. systemd allows one instance per unit name. A second session started from another unit was refused: *"Not authorized for action org.gnome.displaymanager.displayfactory.manage-user-displays"*.
2. **GDM itself.** With a temporary polkit rule allowing the other unit, GDM refused anyway: *"Starting session failed: There's already an opened session for user user1"*.

This is deliberate, so **RFE 2 needs an upstream GDM change**. No configuration will do it.

The user's single `systemd --user` environment (one `DISPLAY`/`XAUTHORITY`) would also collide with two sessions for one user.

### 1.6 Per-user RDP ports and certificates: works

- `grdctl --headless rdp set-port`, `set-tls-cert`/`set-tls-key` and `set-credentials` per user give `user1` on 3389 and `user2` on 3390. `xfreerdp` connects to each.
- With no TPM, credentials fall back to a file (`GKeyFile`), not the keyring.
- Without FIPS, `xfreerdp` attempted Kerberos and then logged in with the password (NTLM). With FIPS on, that password login fails: see 2.5.

### 1.7 Legacy Motif/X11 programs under Xwayland: supported

- [tools/x11wmtest.c](../tools/x11wmtest.c) had 0 failures on RHEL 10.2 and RHEL 10.3, in both gravity modes. Mutter honours:
  - exact position and move/resize
  - keep-above
  - iconify/restore
  - `DOCK` + struts (reserved screen space)
  - `_MOTIF_WM_HINTS`
- A real Motif (Xm/Xt) app lands where it asks to be: frame at the requested x,y, or exactly at it with Motif's "no decorations" hint.
- EPEL's `mwm` cannot replace Mutter ("Another window manager is running"), which is expected: Mutter is the window manager for all X11 clients.

### 1.8 Relying on undocumented internals is risky across updates: supported

- The same binary behaved differently on mutter 49.4 (RHEL 10.2: `xdg_toplevel.set_minimized` ignored) and mutter 50.1 (Fedora 44).
- RHEL 10.3 still ships mutter 49.4, and all display-number behaviour above was identical on 10.2 and 10.3.
- A future mutter rebase is the point at which their assumptions need re-testing.

### 1.9 GPU-less VMs: supported, with a correction

- All our VMs lack 3D acceleration and work, including headless sessions with RDP.
- **Correction to v1:** our console sessions still drive a (virtual) graphics device (`Created gbm renderer for '/dev/dri/card1'`). Headless sessions have no device at all: the logs show `failed to get driver name for fd -1` and `ZINK: failed to choose pdev` before falling back to software rendering. That is the customer's path.
- We have not measured performance.

## 2. Risks they haven't mentioned

### 2.1 The GDM daemon is required

"No GDM login" cannot mean "no GDM": `gnome-headless-session@.service` has `Requires=gdm.service` and `After=gdm.service`, and runs `/usr/libexec/gdm-new-session <user> --headless` as the `gdm` user. A GDM login screen therefore runs on their hosts too, on `:1024`, which does not affect the low display numbers.

### 2.2 No monitor until an RDP client connects, and windows move

- With no client connected, a headless session has **no monitor at all**: Mutter reports no monitors, and X clients see a 0×0 screen. Apps started at boot start on that screen.
- When a client connects, its size becomes the monitor. Results with [tools/motifprobe.c](../tools/motifprobe.c):

| Step | Window requested at 200,150 | Window requested at 1150,550 (400×300) |
|---|---|---|
| Started before any client (0×0) or at 1600×900 | stays at 200,150 | stays at 1150,550 |
| Client disconnects (back to 0×0) | no change | no change |
| Client reconnects at 1024×768 | no change | **moved to 624,431** to fit on screen |
| Client reconnects at 1600×900 | no change | **moved back** to 1150,550 |

- A thin client with a smaller resolution than expected will see windows in different places from where the app put them.
- Xlib remembers the screen size from when the app connected. Motif apps that read it once at startup, to centre or size windows, will see 0×0 if they start before anyone connects.

### 2.3 Locked sessions block un-iconify

- While a session is locked, restoring an iconified X11 window silently fails: the window stays iconic.
- After unlocking, the same test passes.
- If their sessions can lock (idle timeout), operators may see minimised windows that won't come back.

### 2.4 A quick session restart can leave a position empty

- `systemctl restart gnome-headless-session@user2` left **no session in 2 of 3 tries**. GDM logged "Session started" then "Session finished", and the unit exited with *success*, so `Restart=on-failure` never fires.
- Stop, wait 8 s, then start worked 3 of 3.
- During the failed restarts our readiness check reported success after 0.1 s, because the old session's lock file was still present.
- This fits their statement that recovery is a VM reboot. A safer recovery is stop, wait, start, with a readiness check that confirms the PID is new.

### 2.5 FIPS mode: password RDP login fails, Kerberos login works

**Context:** FIPS is not part of their display-number problem; it may have been suggested as a fix and it is not one. It is very likely a **production requirement**, though, so we checked whether the setup survives it. The test VM was installed in FIPS mode and runs the same package versions as the non-FIPS test VM.

| Test | Without FIPS | With FIPS |
|---|---|---|
| Display numbers, start order, readiness check, `show-environment` | as in section 1 | **identical** (display claimed in 0.7–0.8 s instead of 0.4–0.5 s) |
| RDP TLS certificate (RSA-4096, SHA-256, made with `openssl req`) | works | **works** |
| Username/password RDP login (NLA with NTLM) | works | **fails**, on both ends (see below) |
| Kerberos RDP login (`grdctl --headless rdp set-auth-methods kerberos`) | not tested | **works**, from a FIPS client and from a non-FIPS client |
| One position's credentials on the other position's port (Kerberos) | not tested | **refused**: the other session's screen never changed |

Why password logins fail:
- RDP password logins use NTLM, which needs the MD4 hash. FIPS blocks MD4.
- **Server:** gnome-remote-desktop logs `Failed to initialize digest md4`, then `Could not find user in SAM database`, and rejects the login.
- **Client:** a FIPS-mode FreeRDP client refuses NTLM itself: *"FIPS mode active: non-approved algorithms are unavailable as expected. NTLM ... will not work."*

What the working Kerberos setup needed:
- A Kerberos realm whose KDC offers only AES key types. With the default list, which includes RC4 (`arcfour-hmac`), creating user principals fails under FIPS. The shipped `kdc.conf` has an AES-only line commented out for this.
- A service principal `TERMSRV/<hostname>` per host, exported to each position's keytab and set with `grdctl --headless rdp set-kerberos-keytab`.
  - **Gotcha:** `ktadd` generates a new key each time it runs, so exporting one principal to a second keytab needs `-norandkey`, or the first keytab goes stale.
- Clients that connect by **hostname** (or pass FreeRDP's `/server-name:`). FreeRDP doesn't use Kerberos for a bare IP address and silently falls back to NTLM, which FIPS then blocks.
- Tickets were AES-256 with SHA-384 (`aes256-cts-hmac-sha384-192`) throughout.

**What to ask the customer:** their hosts run FIPS today and their thin clients connect. Either they already use Kerberos login, or FIPS isn't enforced on the RDP path the way they think. If they are planning to move to FIPS, password logins will stop working and they need a Kerberos realm their air-gapped thin clients can reach.

## 3. Alternatives to their current setup

| Pain point | Option | Status |
|---|---|---|
| Finding `DISPLAY`/`XAUTHORITY` | Read `systemctl --user show-environment` for the session user | Tested on 10.2 and 10.3 |
| `xhost +SI:localuser:user1` on user2's display | Give user1 read access by ACL: `setfacl -m u:user1:x /run/user/<uid2>` and `setfacl -m u:user1:r <user2's auth file>`, then `XAUTHORITY=` that file | Tested: user1's Motif app connects to `:2`, no SELinux denials, `xhost` unchanged. The ACL must be re-applied for each new session (new file name), for example in the readiness script. Still an access grant, but a file-level one that is easier to audit than an X server exception. |
| Wrong display after a start-order change | Readiness `ExecStartPost=` on **both** units; drop the root-owned placeholder | Tested 10 of 10 correct |
| RDP login under FIPS | Kerberos login (`set-auth-methods kerberos` + keytab), clients connecting by hostname | Tested on a FIPS-mode VM (2.5) |
| Two desktops for one user | Not possible today (1.5) | Needs GDM change: RFE 2 stands |
| Fixed display number | No setting found | RFE 1 stands |

## 4. Still not considered or untested

| Topic | Gap |
|---|---|
| FIPS with their thin clients | Our Kerberos tests used FreeRDP clients. Whether their thin clients support Kerberos login (and with AES-SHA2 tickets) is unknown. |
| OpenShift Virtualization | We test on libvirt/KVM. |
| RHEL 10.1 | We tested 10.2 and 10.3, and the display-number behaviour was identical on both. |
| Upstream Mutter display-number code | Not read. Whether any variable or option selects a number is unconfirmed (we found none). |
| Air-gapped hosts, sosreport | Not relevant to our tests. |

## 5. Something they didn't mention

Under RHEL 10's Mutter, X11 window frames are drawn by `/usr/libexec/mutter-x11-frames`, which uses libadwaita.

- Their Motif apps get GNOME-style title bars, not Motif ones.
- The `org.gnome.desktop.interface gtk-theme` setting is ignored.
- We restyled the frames with CSS on `.ssd-frame` in `~/.config/gtk-4.0/gtk.css`, which needs a session restart to take effect.
- `org.gnome.desktop.wm.preferences button-layout` applies straight away.

## 6. Possible next steps

1. Ask the customer for their `rpm -q` versions and their actual drop-ins and readiness script, and check the latter against 1.3 and 2.4.
2. Ask how their RDP logins work today with FIPS on (Kerberos or password), and whether their thin clients support Kerberos (2.5).
3. Read the mutter 49 Xwayland startup code to confirm how display numbers are chosen, as background for RFE 1.
4. If RFE 2 is pursued, raise it upstream with GDM, citing the two enforcement points in 1.5.
