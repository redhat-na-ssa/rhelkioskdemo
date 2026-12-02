Do not distribute! Internal analysis of a customer email ([Observations.md](Observations.md)).

# Analysis: customer RFEs for GNOME headless sessions on RHEL 10

**Date:** 2026-12-01
**Compared against:** this project's conclusions (CLAUDE.md, [docs/architecture-options.md](../docs/architecture-options.md), [docs/multi-monitor-sharing-options.md](../docs/multi-monitor-sharing-options.md), [docs/feedback.md](../docs/feedback.md)) and read-only checks run on our own RHEL 10 VMs.

## Summary

- **Nothing on the customer's list is solved by our work.** Their setup is too different from ours (see "How their setup differs" below). We do have a **partial answer for the random Xauthority name**: the session publishes `DISPLAY` and `XAUTHORITY` in `systemctl --user show-environment`, which is a public interface they could read instead of scanning `/tmp` lock files.
- **Our tests confirm these claims:**
  - each session takes two X display numbers
  - the Xauthority file name is random
  - Motif/X11 programs under Xwayland are a sound base on RHEL 10
  - relying on undocumented Mutter internals is risky across updates
- **Our results also support their design choice:** two separate sessions are needed for two operators working at the same time. They didn't make this argument, but our testing gives the reason.
- **New detail they didn't mention:** GDM's login screen uses `:1024`/`:1025`, not the low numbers. Mutter therefore picks display numbers by rule, so a supported way to request one is a reasonable thing to ask for.
- **Still untested by us:**
  - headless sessions started at boot without GDM
  - a second headless session for the same user
  - FIPS mode
  - OpenShift Virtualization
  - letting one user's apps draw on another user's display
- **The email is not ready to send.** The package-version placeholder (`[paste the output of: rpm -q ...]`) is still unfilled.

## How their setup differs from ours

| | Customer | This project |
|---|---|---|
| Sessions | One GNOME headless session per operator position, started at boot by `gnome-headless-session@<user>.service`, no GDM | One autologin `gnome-shell` session on seat0 via GDM |
| Remote access | Per-user `gnome-remote-desktop-headless.service`, one RDP port per user | `gnome-remote-desktop` mirroring the existing session (`mirror-primary`), port 3389 |
| Applications | Legacy X11 Motif programs under Xwayland with a fixed `DISPLAY`, all run as user1, also drawing on user2's display via `xhost` | Our own app, run as the session owner from a `systemd --user` unit |
| Platform | RHEL 10.1, OpenShift Virtualization, FIPS on, SELinux enforcing, air-gapped | RHEL 10.2, libvirt/KVM, FIPS off |

Most of their problems are in areas this project never tested.

## How we tested

Two VMs, both RHEL 10.2, checked read-only on 2026-12-01:

| VM | Session type | Package versions |
|---|---|---|
| `rhel10-atop` (192.168.122.111) | `gnome-shell` | gnome-shell 49.4-8, mutter 49.4-4, gdm 47.0-22, gnome-session 46.0-11, gnome-remote-desktop 49.3-4, Xwayland 24.1.9-4 |
| `rhel10-kiosk` (192.168.122.81) | `gnome-kiosk` 49.0 | same mutter and Xwayland, gdm 47.0-21, gnome-remote-desktop 49.3-3 |

A third VM, `rhel10-epel-motif` (192.168.122.57), could not be checked: it rejects our admin account and key.

The customer runs RHEL 10.1, so their versions may be older. Ask them to fill in the `rpm -q` output.

## 1. Problems they list where we have an answer

### 1a. Finding the Xauthority file from outside the session: partial answer, verified

On both VMs the session publishes its display variables into the user's service-manager environment:

```
$ systemctl --user show-environment     # as kioskusr
DISPLAY=:0
WAYLAND_DISPLAY=wayland-0
XAUTHORITY=/run/user/1001/.mutter-Xwaylandauth.3AQCZ3
```

This is a public systemd interface. Reading it, for example with `systemctl --user -M user2@ show-environment`, could replace their readiness script's use of lock files and the Xauthority symlink.

It removes their dependence on two internals: the auth file's name and its location. It does **not** fix the display number depending on start order.

**Limits:**
- There is one such environment per user. It works for their current two-account setup, but not for the "two sessions, one user" setup they ask for in RFE 2.
- We have not verified that it is filled in before their `ExecStartPost=` script runs in a headless session.

### 1b. Fixed `DISPLAY` values: avoided in our design, not usable for them

We never hard-code a display number. Our app is a `systemd --user` unit bound to `graphical-session.target` and inherits `DISPLAY`/`XAUTHORITY` from the session.

That only works when the apps run as the session's own user. Their design runs every app as user1, which rules it out.

### 1c. Fragile session startup: same kind of problem, different case

We hit undocumented session-startup behaviour in our own setup:
- GDM taking seat0 back after a readiness timeout, fixed with a `loginctl activate` watchdog
- a leftover startup overlay that swallowed all clicks

This supports their general point, but it does not fix their display-number problem.

## 2. Their claims our findings support

| Customer claim | Status | Evidence |
|---|---|---|
| Each session takes two X display numbers (`:0` and `:1`) | **Confirmed on-box** | Both VMs: `/tmp/.X0-lock` and `/tmp/.X1-lock` name the compositor PID, and sockets `X0`/`X1` are owned by the session user. Only one Xwayland process runs, on `:0`. The same happens under `gnome-kiosk`, so this is Mutter behaviour, not gnome-shell. |
| The Xauthority file is `/run/user/<UID>/.mutter-Xwaylandauth.XXXXXX` with a new suffix each session | **Confirmed on-box** | `Xwayland :0 ... -auth /run/user/1001/.mutter-Xwaylandauth.3AQCZ3` (atop), `.VA18Y3` (kiosk), `.I3LDZ3` (GDM login screen) |
| Legacy Motif/X11 programs under Xwayland are a workable base on RHEL 10 | **Supported, tested** | [tools/x11wmtest.c](../tools/x11wmtest.c) found 0 failures on RHEL 10.2 / mutter 49.4. Mutter honours exact position, move/resize, keep-above, iconify/restore, `DOCK` + struts (reserved screen space) and `_MOTIF_WM_HINTS` for Xwayland clients ([architecture-options.md §A4](../docs/architecture-options.md)). Xwayland's long-term future is covered in [docs/feedback.md](../docs/feedback.md). |
| A headless session is an independent desktop | **Supported, documented** | Remote Login / headless gives each connection its own session and seat ([multi-monitor-sharing-options.md](../docs/multi-monitor-sharing-options.md), architecture-options B2). |
| Relying on undocumented Mutter behaviour could break in an update | **Strongly supported** | The same binary behaved differently on mutter 49.4 (RHEL 10: `xdg_toplevel.set_minimized` ignored) and mutter 50.1 (Fedora 44). [docs/feedback.md](../docs/feedback.md) expects mutter/gnome-shell 50 in RHEL 10.3. That rebase is the point at which all four of their assumptions should be re-tested. |
| GPU-less VMs with software rendering work | **Supported** | Our VMs use virtio-vga with `-virgl` (no 3D acceleration), so GL is software-rendered, the same situation as theirs. gnome-shell and RDP work there. We have not measured performance. |
| Per-user RDP ports via `grdctl rdp set-port` | **Command exists** | `grdctl --help` on RHEL 10.2 lists `set-port` and `enable-port-negotiation`. We have not tested it with headless sessions. |

### Supported, but not argued in their email: why two sessions are needed

They might be asked: "Why not one session with two monitors, one per operator?"

Our input-attribution testing answers this. All RDP clients connected to one session feed into **one seat**: the same `GdkSeat` and the same "Core Pointer"/"Core Keyboard" device for every client. Two operators in one session would share one keyboard focus and could interrupt each other's typing.

Independent sessions, each with its own seat, are therefore the correct design for two operators working at the same time. That makes their RFE 2 (two sessions for one user) the right thing to ask for, rather than a workaround.

## 3. Their claims we have not considered (or only partly)

| Topic | What we know | Gap |
|---|---|---|
| How display numbers are chosen (first free number, lock files naming a live PID are skipped) | Two numbers per session confirmed. The GDM login screen uses **`:1024`/`:1025`**, so Mutter gives the login screen a separate range. | We have not checked how Mutter scans for numbers or how it treats a placeholder lock file (their step 2). Our unverified understanding of upstream Mutter is that the second number is reserved for Mutter itself, which would make two numbers a design choice, though still undocumented. |
| Choosing a fixed display number | No setting for it found. | We have not searched the mutter 49 source or `gdm-headless-login-session` for environment variables or options. |
| One headless session per user | Each session writes `DISPLAY`/`XAUTHORITY`/`WAYLAND_DISPLAY` into the user's **single** `systemd --user` environment and starts the user's single `graphical-session.target`, so a second session would collide there. | This explanation is inferred. We have not tried starting a second headless session for one user. |
| Headless sessions at boot without GDM | `gnome-headless-session@.service` and `gnome-remote-desktop.service` are installed (disabled) on both VMs. | We have never run one. |
| One user's apps drawing on another user's display with `xhost +SI:localuser:user1` | Not in our scope: our app always runs as the session owner. | Not evaluated. A possible alternative to `xhost` is giving user1 read access to user2's Xauthority file (an ACL on the file). That is untested, and the file name is random. |
| FIPS mode | Off on our VMs (`fips_enabled=0`). | Untested. RDP's NLA login normally uses NTLM (MD4/MD5), which FIPS disallows. Their system works, so they may be using a path without NTLM. We have no data. |
| SELinux enforcing, air-gapped hosts | Not specifically tested. | Not evaluated. |
| OpenShift Virtualization, RHEL 10.1 | We test on libvirt/KVM, RHEL 10.2. | Version and platform differences have not been checked. |

## 4. Something they didn't mention

Under RHEL 10's Mutter, X11 window frames are drawn by `/usr/libexec/mutter-x11-frames`, which uses libadwaita.

- Their Motif apps get GNOME-style title bars, not Motif ones.
- The `org.gnome.desktop.interface gtk-theme` setting is ignored.
- We restyled the frames with CSS on `.ssd-frame` in `~/.config/gtk-4.0/gtk.css`, which needs a session restart to take effect.
- `org.gnome.desktop.wm.preferences button-layout` applies straight away.

## 5. Possible next steps

1. Ask the customer for the `rpm -q` package versions and compare them with mutter 49.4.
2. Enable `gnome-headless-session@` on one VM and test:
   - which display numbers headless sessions get
   - whether start order changes them
   - whether a placeholder `/tmp/.X1-lock` behaves as they describe
   - whether `show-environment` is filled in by the time `ExecStartPost=` runs
   - whether a second session for the same user can start
3. Read the mutter 49 Xwayland startup code to confirm how display numbers are chosen, and whether any variable or option selects one.
4. Repeat the checks with FIPS mode enabled.
5. Set up the admin account and key on `rhel10-epel-motif` and run the same checks there.
