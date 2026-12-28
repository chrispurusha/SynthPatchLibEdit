# ftpClient.c, loginStore.c, fileServer.c, fileServerWindow.c

Device > Samples and Files: an instrument's own drive over the network. A layout asks for it with `fileServer` (panelConfig.h.md §83).

## 1. The FTP client
Plain sockets and only the commands needed. The library macOS once had for FTP is gone and curl is not on every system. It blocks, so only the
worker (§7) calls it. An address may end in `:port`; 21 is used otherwise.

FTP sends the name and the password unencrypted. The instrument offers nothing else, so the README says to use it on one's own network only.

## 2. Data connections
Always passive, EPSV first and PASV after it. The connection goes to the address the control connection already has, whatever a PASV reply names:
a reply cannot point the application at another machine.

## 3. Names
A name with a line break would be a second command, so it is refused before it is sent. A listed name with a slash in it, or `.` or `..`, is left
out of the list, so nothing fetched can land outside the chosen folder.

## 4. The listing
`LIST -a` after going to the folder, since a folder's name with a space in it may be read as an option. The lines are Unix ones: type, size, date,
name. A link is marked as one and never followed.

## 5. The Keychain
A password typed in the window is kept only after it has worked, and only with the box ticked. It is an ordinary "internet password" in the Mac's
Keychain under the address and the name, which Keychain Access shows. Windows and Linux keep nothing and the box is not shown. The preferences hold
the address and the name, never the password.

## 6. ~/.netrc
Read when no password is typed and none is kept. The machine must be written there exactly as in the Address field: `kronos.local` and the number
are two different machines to it. The `default` entry is not used.

## 7. The worker
One thread, made at the first job, does one job at a time; a second one is refused while it is busy. It alone touches the connection. The window
reads a copy of the state and the list under a lock, and is told to redraw at most ten times a second.

The instrument hangs up on an idle connection, so each job first asks whether it is still there, and signs in once more if not.

## 8. What is left alone
The layout's `protect=` folder: nothing in it is written, renamed or deleted, nor any folder that holds it. The window dims the buttons, and the
worker checks again.

## 9. Sending
A file goes under its name with `.part` after it, its size is compared, and only then does it take its own name. A stopped or broken transfer leaves
the old file as it was. Sending over something that exists needs the window's yes; the worker looks for itself, since the list may be old.

A folder sent onto one of the same name is added to it: files of the same names are replaced and the rest stay. `.DS_Store`, `._*` and links are
not sent.

## 10. Fetching
Never writes over anything: a second copy is named "name 2".

## 11. The window
A modal popup below the file browser and the alerts, which open in front of it. A click ticks a row and a double click opens a folder. The line at
the bottom says what the control under the pointer does. Closing the window does not stop a transfer.

Drawn text is ASCII only, so other letters in a file's name show as `?`. The name itself is used unchanged.

## Checks
Every operation and every refusal was run against a small local FTP server with the sanitizers on (2026-12-28). Signing in and listing were run
against a Kronos.
