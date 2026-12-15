# Changelog

Write user-facing changes under "Unreleased" as they land. A release turns that
section into the version's entry: `packaging/release.py <version>` moves it,
and generates the AppStream `<release>` and the Fedora `%changelog` from it. The
first paragraph is the release's summary, and each `- ` item is one change. Wrap
items by indenting the following lines.

## Unreleased

## 0.7 - 2026-12-15

Choose what the picker offers: hide, reorder and rename its entries, and add
applications of your own. Firefox's profile switcher profiles are found too.

- The settings window has a **Browsers and applications** section listing
  every row the picker can show. Each can be hidden, moved up or down -- the
  picker's digit keys follow the order -- and given a name of your own. A
  hidden browser stays usable in rules. In `rules.json` these are
  `targetOrder`, `hiddenTargets` and `targetLabels`.
- **Add Application…** in that section offers any installed application that
  accepts links, for ones that do not register as a link handler
  (`addedApplications` in `rules.json`). Applications that are not browsers are
  now switched on and off in the same list, replacing the separate "Other
  applications" section.
- `lob --list` says when a target is hidden, renamed or not enabled.
- The selected cell in the picker uses the colour scheme's selected-text
  colour. With a bright accent colour its label and digit were light text on
  a light highlight and could hardly be read.
- Firefox profiles made in Firefox's own profile switcher (the avatar menu)
  now show up as targets. Firefox keeps those in a separate store and lists
  only one of them in `profiles.ini`, so Lob showed a single Firefox however
  many profiles there were. They also carry the name Firefox shows for them.

## 0.6 - 2026-12-01

The browser comes to the front again after the countdown.

- A link a rule or a memory opens after the countdown brings the browser to
  the front again. When the app the link came from passed no activation token,
  only the first such link after the daemon started was raised;
  every later one opened behind the window you clicked in.
- The countdown overlay no longer activates itself with the link's activation
  token, so the token reaches the browser unused.
- `QT_LOGGING_RULES=lob.activation=true` logs whether each link arrived with
  an activation token, to tell apart a focus problem in Lob from one in the
  app the link came from.

## 0.5.2 - 2026-11-04

A fix to focus while the daemon runs.

- While the daemon runs, a link now brings its browser to the front however
  it was clicked. A link that reached the daemon through a second `lob`
  process lost its activation token on the way, so the browser opened behind
  the app the link was clicked in.

## 0.5.1 - 2026-11-04

Nothing changes in Lob itself; this release is about its release notes.

- Every release now has notes on its GitHub release page, taken from a
  changelog kept in the repository.

## 0.5 - 2026-09-22

A release of fixes, most of all to focus.

- A link a rule or a remembered choice decides now brings the browser to the
  front. Through the hold bar it mostly opened behind whatever was already
  there.
- The match and action dropdowns in the settings window edit the rule they
  belong to, rather than whichever rule shared the option's number.
- Remembering a path covers that path segment and no other: github.com/kde no
  longer answers for github.com/kdeconnect.
- A shortened link inside a link scanner still opens through the scanner once
  the shortener is resolved.
- A hold as long as the maximum no longer drops the link.
- Applications whose names merely contain a browser's, such as "Operator", are
  no longer mistaken for browsers.

## 0.4 - 2026-09-17

Lob can be configured without a text editor, and speaks three more languages.

- A settings window over the rules, the remembered choices, the applications
  that register for links without being browsers, and the hold duration. Rules
  are listed in the order they are matched and can be reordered there, because
  that order decides which one wins.
- "Remember" can now cover a host, a whole domain, or everything under a path,
  rather than always the host alone. "lob --forget" drops whichever memory
  actually decides a link.
- The picker can be filtered by typing, which it needed once a machine had more
  browsers and profiles than there are digits.
- German, Italian and French. None of the three has been reviewed by a native
  speaker yet, and corrections are welcome.

## 0.3 - 2026-09-17

Lob looks like itself now, and installs somewhere other than Arch.

- An icon of its own. Lob no longer borrows the generic web-browser icon, which
  made the application for telling browsers apart the one you could not tell
  apart.
- A remembered choice can be undone. "Remember for this host" had no way back
  short of editing rules.json by hand; "lob --forget <host>" drops it, and
  "lob --explain" names the command when a memory is what decided a link.
- Lob can be translated. Every string is in one catalogue and a translation is
  installed and used once someone writes one. None ships yet, so English is
  still what you get.
- A Fedora package, built and installed on every change.
- A rule that could never match is refused rather than accepted. A pathPrefix
  pattern with no path matched nothing and said nothing about it; it is now
  reported when the file is read.
- Without layer-shell, the picker opens on the screen the pointer is on rather
  than wherever it was last shown.

## 0.2 - 2026-09-17

Links now reach the browser you meant, and say so when they cannot.

- A link clicked in Slack, a search result or a mail client is routed by where
  it actually goes, rather than by the redirector it arrived through.
- The picker stays up until a launch succeeds or fails, and a choice is
  remembered only once it has worked.
- Desktop entries are honoured as written, so Flatpak browsers, wrapped commands
  and custom profile directories launch correctly.
- Private windows never silently fall back to ordinary ones.
- Every browser profile keeps a stable identity, and the picker no longer lists
  the same browser twice.
- A malformed or half-finished edit to rules.json leaves the last valid
  configuration in place instead of dropping every rule.
- Restoring the previous default browser puts back exactly what was there,
  including having had no default at all.
- A URL copied to the clipboard survives the process that copied it.

## 0.1 - 2026-09-16

First working version: browser and profile discovery, a keyboard-driven picker,
rules with a hold bar, and a resident daemon.
