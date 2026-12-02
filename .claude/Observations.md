Do not distribute!
From a customer email, their obserations and request for features.

## Summary

 

We run GNOME headless sessions on RHEL 10 as remote operator workstations. Each session is reached over RDP through gnome-remote-desktop. The applications are legacy X11 programs that must know their `DISPLAY` before they start.

 

There are two problems:

 

1. **There is no supported way to choose a headless session's X display number.** Mutter takes the first free number when the session starts. When two sessions run on one host, the start order decides which user gets which display. If the order changes, each position's applications appear on the other position's desktop.

2. **One user can only run one headless session.** To give one host two desktops, we have to create a second Linux account. We then grant the first account access to the second display with `xhost`, because our applications all run as the first user.

 

We'd like a supported way to pin a headless session to a fixed display number with a stable Xauthority path. We'd also like a supported way for one user to own more than one headless session (for example, `:0` and `:2`), each on its own RDP port.

 

---

 

## Environment

 

- **Hosts:** RHEL 10.1 virtual machines on OpenShift Virtualization. They have no GPU and no physical display, so Mutter renders with llvmpipe.

- **Security:** FIPS mode is enabled, SELinux is enforcing, and the network is air-gapped.

- **Sessions:** each operator position is one GNOME headless session, started at boot by `gnome-headless-session@<user>.service`. RDP is provided by the per-user `gnome-remote-desktop-headless.service` on a fixed port per user (`grdctl rdp set-port`). Thin clients connect over RDP, and there is no GDM login.

- **Applications:** legacy X11 (Motif) programs that run through Xwayland. Their launch configuration sets a fixed `DISPLAY` value.

- **Two-position host:** user1 is meant to have display `:0` and RDP port 3389, and user2 display `:2` and RDP port 3390. The applications for both positions run as user1.

- **Package versions:**

  ```

  [paste the output of: rpm -q gdm gnome-shell mutter gnome-session gnome-remote-desktop xorg-x11-server-Xwayland]

  ```

 

---

 

## Current behaviour

 

### 1. The X display number depends on start order

 

When a headless session starts, Mutter takes the first free X display number. Each session takes two numbers. On our hosts, the first session holds both `:0` and `:1` (`/tmp/.X0-lock` and `/tmp/.X1-lock` both name its gnome-shell PID), so the second session gets `:2`. We found no supported way to request a specific number.

 

This means the start order of the two units decides which user owns which display. We have seen the order change in our lab. A restart sequence started user2's session before user1's, and user2 came up on `:0` with user1 on `:2`. Each user's RDP port follows the user, so the RDP connections still reached the right account. But the applications are configured for fixed display numbers, so each position's applications drew on the other position's desktop.

 

### 2. The Xauthority file has a random name

 

Each session's Xwayland authority file is created as `/run/user/<UID>/.mutter-Xwaylandauth.XXXXXX`, with a new random suffix every session. Nothing outside the session can set `XAUTHORITY` to a known path without finding this file at run time.

 

### 3. One headless session per user

 

`gnome-headless-session@<user>.service` runs one session for each user, and a second headless session for the same user is not possible. To run two desktops on one host, we:

 

- create and manage a second Linux account on every two-position host

- configure a second set of RDP credentials and a second TLS certificate

- run `xhost +SI:localuser:user1` on user2's display, so that user1's applications can draw there

 

This doubles the accounts we have to manage, audit, and rotate credentials for. It also adds an X access-control exception that our security reviewers have to accept.

 

---

 

## Workaround in production

 

We worked around problems 1 and 2 with systemd drop-ins and a readiness script:

 

1. user2's session unit has `Requires=` and `After=` on user1's session unit, so user1 always starts first.

2. Before user2's session starts, a placeholder lock file `/tmp/.X1-lock` is created that names PID 1. This makes sure `:1` is taken even if user1's session has not claimed it yet.

3. An `ExecStartPost=` script polls the X lock files, the Xauthority file and the RDP port owner for up to 120 seconds. If the session is on the wrong display, the unit fails.

4. When the session is ready, the script creates a symlink `/run/user/<UID>/Xauthority` to the random authority file. It also writes `/run/user/<UID>/display.env` with `DISPLAY=` and `XAUTHORITY=`, so other units can read them.

 

In testing, this came up correctly on 1,845 reboots in a row. But it depends on behaviour that we could not find documented:

 

- the order in which Mutter or Xwayland scans for free display numbers

- each session taking two display numbers

- the name and location of the Xwayland authority file

- Xwayland skipping a display whose lock file names a live PID that is not its own

 

If any of these changes in a mutter, gnome-shell or gdm update, the workaround could break without an error. The first sign would be applications appearing on the wrong position.

 

---

 

## Requested changes

 

### RFE 1: Fixed display number for a headless session

 

- A supported way to set the X display number for a headless session. For example: a unit or instance parameter, an environment variable read by `gdm-headless-login-session` or Mutter, or a Mutter option.

- If the requested number is already in use, the session should fail with a clear error and not quietly take a different number.

- A stable, documented Xauthority path for that display, or a fixed name that `XAUTHORITY` can point at.

 

### RFE 2: Multiple headless sessions for one user

 

- Allow one user to run two or more headless sessions at the same time. Each session would have its own X display number (with RFE 1) and its own gnome-remote-desktop RDP port and credentials. For example, user1 would own `:0` on port 3389 and `:2` on port 3390.

- If the current design rules this out (for example, one GNOME session per user service manager), we'd welcome guidance on a supported alternative. What we need is two independent desktops, each reachable over its own RDP connection, where one account's X11 applications can draw on both without an `xhost` exception.

 

---

 

## Business impact

 

- Each host serves two operator positions. If the displays are assigned the wrong way round, each position's applications show on the other position's screen. Recovery is a VM reboot, which takes both positions out of service.

- The second account on every two-position host adds account management, audit and credential-rotation work across the fleet. The `xhost` grant is an exception we have to justify in security reviews.

- Our workaround relies on undocumented internals. We need a supported mechanism before future RHEL 10 minor updates change this behaviour.

 

---

 

## Questions

 

1. Is there a supported way today to choose the X display number for a GNOME headless session on RHEL 10?

2. Is the behaviour of one session taking two X display numbers (`:0` and `:1`) intended and stable, or could it change in an update?

3. Is the Xwayland authority file name and location stable, or is there a supported way to find it from outside the session?

4. Is a second headless session for the same user supported in any configuration?

5. If these are upstream changes, can Red Hat raise or track them with the GNOME projects (mutter, gdm)?

 

---

 

## Available on request

 

- **Configuration files:** the systemd drop-ins and readiness script from the workaround.

- **Test report:** the 1,845-run reboot test.

- **sosreport:** the hosts are air-gapped, so we can provide a sanitized one.