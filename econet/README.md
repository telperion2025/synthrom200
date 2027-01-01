# A virtual Econet

Econet was Acorn's network for schools. Here it exists only between programs: emulated
machines in Arculator, and a file and printer server, `server.py`, which shares a folder
of your computer with them. No hardware is involved, and nothing leaves your computer
unless you say so.

As in RISC OS 2 the network modules are in the main ROM, packed. They are unpacked into
memory, about 70K, when a machine starts with the card, and take no memory without it.
Arculator has no Econet of its own, so the card is still needed: it is the cable.

## Using it

You need a copy of Arculator that you compiled, with its source, a C compiler and Python 3.
On a Mac, `xcode-select --install` provides the last two.
Arculator itself is configured there with `--enable-wx-main-window`, and version 2.2 needed
changes to its window, keyboard and mouse code, which are not in this project.

1. Compile the card into the folder of Arculator that has `podules/` in it:

   ```sh
   sh scripts/econet-card.sh <Arculator's folder>
   ```

   If its source is somewhere other than `src/` in that folder:
   `ARCULATOR_SRC=<the source's src folder> sh scripts/econet-card.sh <folder>`.
2. In the settings of a machine in Arculator, choose "Virtual Econet" for one of its podules.
3. Start the server with a folder to share, and leave it running:

   ```sh
   python3 econet/server.py ~/Archimedes
   ```
4. In the desktop, click on the network's icon, "Net", and type any user name. Or at the prompt:

   ```
   *I am 254 guest
   *Cat
   ```

The folder's files now appear as `Net::Host.$`, and what is saved there is an ordinary file.

- **File types** are the end of the name, as in other emulators: `Prog,ffb` is `Prog`
  with the type BASIC. Without that, a name with no extension or `.txt` is a text, others are data.
- **Names** have at most 10 letters in RISC OS 2: longer ones are shown short, with `~1` at the end.
  A `.` is shown as `/`. Hidden files, and links out of the folder, are not shown.
- **Size**: a file can have up to 16M, a limit of the protocol.
- **Locked** files are read-only on your computer.
- **Printing**: `*PS 235`, then print to `NetPrint:`, or choose printer 4 with `*FX5,4`. Each
  job becomes a file in the folder `Printed` of the shared one. It holds exactly what was sent.

| Option of `server.py` | |
|---|---|
| `--user NAME[:PASSWORD]` | Only these may log on; can be given several times. `*Pass` changes a password until the server stops |
| `--disc NAME` | Its name, instead of `Host` |
| `--prints FOLDER`, `--no-printer` | Where printed files go, or none |
| `--listen ADDRESS` | Also lets other computers in. Without `--user` anybody there can then change the folder, and passwords travel unprotected |

Other servers that speak Acorn's AUN protocol work too, but use ports of their own (below).
It was tried with [aun-filestore](https://github.com/johnhomelan/aun-filestore), which reports files over 64K with the wrong length.

## Messages

Notify in the menu of the network's icon sends a line to another machine: type its station
number, Return, the message and Return. In the desktop there it comes in a box, and at a prompt
it is typed, as `-- 21: hello --`, where it can be deleted. A program in the desktop can show
the messages itself: it acknowledges `Message_Notify` (&40040).

## Several machines

Each emulated machine takes the first station number that is free, from 1 on; the card's
settings can fix it. `*Station` tells it. Machines on the same computer find each other, so
programs that send packets with the SWIs of the module Econet work between them.

| Station | Address |
|---|---|
| 254 | 127.0.0.1, UDP port 32768 |
| 1 to 253 | 127.0.0.1, UDP port 10000 + the number |

A file `econet.txt` next to the card changes that, one place in a line:

```
0.253  127.0.0.1:32769      a station: another server here
2.7    192.168.1.20:10007   a station of another computer
3      192.168.2.0:32768    a whole network: station n is 192.168.2.n
```

The card hears other computers only if this file names one that is not this computer. They
cannot read or change the memory of the emulated machine, as stations here can (unless `Econet_SetProtection` forbids it).

## What there is

| Module | |
|---|---|
| Econet | The 23 SWIs, `*Station`, events 8, 14, 15 and 16, immediate operations, `Service_ReAllocatePorts` and `Service_EconetDying` |
| NetFS | The filing system `Net:`, 13 SWIs, `*Net`, `*FS`, `*ListFS`, `*I am`, `*Logon`, `*Bye`, `*Pass`, `*SDisc`, `*Mount`, `*Free`, `*Configure FS` and `Lib` |
| NetPrint | The filing system `NetPrint:`, 6 SWIs, `*PS`, `*SetPS`, `*Configure PS` |
| NetStatus | The hourglass while the network is busy, from `EconetV` |
| NetFiler | The icon and its menu: Logon, FS list, Open $, Notify, Free and Bye |

Not there: halting and continuing another machine; bridges. Bye closes
the windows of `&` and `$`, but not those of directories in them. They were only tried with
this ROM in Arculator, on Linux and on an Intel Mac. On the Mac that was the card's test, NetTest
between two machines, some commands, and logging on with the icon, with simulated mouse movements.

## How it is made

`card.c` is the card, and has no code for the emulated machine. The modules (`*.S` and `*.c`)
are compiled by `build.sh`, which `rom/c/build.sh` calls, and packed into the main ROM
(`rom/c/pack.c`). The ROM knows the card by its identity. A card and a ROM have to be from
the same version of this project: an older card brings its own modules. All was written
from public descriptions of RISC OS 2, AUN and the servers' protocols, not from Acorn's code.

`python3 scripts/camp/network.py` tests everything in about a minute and a half: `cardtest.c`
tries the card alone, `scripts/camp/fs/NetTest.c` makes 190 checks between two machines, and
commands and the icon are used as a person would.
