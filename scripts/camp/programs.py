#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run programs from an ADFS floppy and check the SWI interface they use.

Unlike the other boot-camp tests this one must pass: CI runs it.  Every
program (see progs.py) calls SWIs the way real RISC OS software does.

The first session's disc must be byte-for-byte unchanged at the end, so it
also proves that booting and running programs never writes to the disc.  The
second session (4 MB) runs the calls and commands that do write, on a disc of its own,
and then checks that disc's directories and free space.
Exit status 1 if any check fails.  Needs Arculator built by
scripts/arculator-test.sh.
"""
import array, math, os, re, sys, time, camp, cards, mkadfs, mkfont, progs, shutil
from PIL import Image

DISC, WDISC, SDISC, BDISC, CDISC, MDISC, HDISC, *HARD = (
    f'{camp.OUT}/{n}.adl' for n in ('programs', 'writing', 'starts', 'basic', 'clib', 'fs', 'drive0', 'drive1', 'drive4', 'drive5'))
FDISC = f'{camp.OUT}/format.adf'
ODISC = f'{camp.OUT}/commands.adl'
RDISC = f'{camp.OUT}/redirect.adl'
ZDISC = f'{camp.OUT}/serial.adl'
YDISC = f'{camp.OUT}/system.adl'
PDISC = f'{camp.OUT}/cards.adl'
SPARE = f'{camp.OUT}/spare1.adl', f'{camp.OUT}/spare2.adf'
HELP = ['*Help <subject> tells about a command or a module, or:', '  *Help Commands',
        '  *Help FileCommands', '  *Help Modules', '  *Help Syntax']
HELLO = ['Hello from a program', '*']
# Keys in a line to type, such as <Left>; <Hold-h>: hold h down for a second;
# <Stop>: do not press Return; <Enter>: press it; <Wait>: for 8 seconds.
# <Alt-[>, <Alt-S-c>, <Alt-233>: see Session.alt().
# <Copy>, <Shift-F1>, <Ctrl-Shift-F1>.  <Soft-reset>, <Hard-reset>: Break with
# Shift or Ctrl, and wait for the prompt.
KEYS = re.compile(r'<(Left|Right|Up|Down|Copy|Prior|Next|Insert|BackSpace|Delete|Escape|Ctrl-[UBCD]|(?:Ctrl-)?(?:Shift-)?F\d+|Hold-h|Enter|Wait|Stop|Caps_Lock|Soft-reset|Hard-reset|Alt-(?:S-)?(?:\d+|.))>')
def where(path, option='00 (Off)', csd='$', disc='BootCamp', lib=None, urd=None, of=None):
    """The first lines of *Cat and *Ex."""
    d = f'ADFS::{disc}.'
    return [f'Dir. {of or d}{path}  Option {option}', f'CSD  {d}{csd}',
            'Lib. "Unset"' if lib == 'Unset' else f'Lib. ADFS::{lib or disc}' + '.$' * ('$' not in (lib or disc)),
            f'URD  ADFS::{urd}' if urd else 'URD  "Unset"']
NOTE = 'Note        WR/     Text     00:00:00 01-Jan-1900     20 bytes'
# What *Time prints; the clock must be running, so it is not checked further.
ANY_TIME = [re.compile(r'(Sun|Mon|Tue|Wed|Thu|Fri|Sat),\d\d [A-Z][a-z]{2} (19|20)\d\d\.\d\d:\d\d:\d\d')]
MODULE_NAMES = ('UtilityModule', 'FileSwitch', 'Desktop', 'BASIC', 'WindowManager', 'Filer', 'TaskManager',
                'SoundDMA', 'SoundChannels', 'SoundScheduler', 'FPEmulator', 'SharedCLibrary',
                'FontManager', 'ColourTrans', 'Draw', 'Hourglass', 'ADFS', 'International',
                'ShellCLI', 'Free', 'Podule', 'Debugger', 'SpriteUtils', 'DeskFS',
                'WaveSynth', 'StringLib', 'Percussion', 'FileCore', 'RamFS')
ROM_MODULES = ['No. Position Workspace Name'] + [
    re.compile(rf' {n:2} 038[02-7][0-9A-F]{{4}} {"018[0-9A-F]{5}" if name == "SoundDMA" else "00000000"}  {name}') for n, name in enumerate(MODULE_NAMES, 1)]
# command (or the lines to type), expected output lines[, the first line as shown]
CHECKS = [
    ('Hello', HELLO),
    ('run Hello', HELLO),
    ('/Hello', HELLO),
    ('SwiTest one two', ['==', '== SWI tests passed SwiTest one two']),
    ('GenErr', ['Error from a program']),
    ('BadSwi', ['Unknown SWI']),
    # all but the first options, which have left the screen
    ('status', ['Floppies   1',
                re.compile(r'FontMax    \d+K')] + [re.compile(rf'FontMax{n}   \d+') for n in range(1, 6)] + [
                re.compile(r'FontSize   \d+K'), 'HardDiscs  0', 'Ignore     10', 'Language   0', 'Mode       0',
                'MonitorType 0', 'MouseStep  2', 'NoBoot', 'NoCaps', 'Print      1', 'Quiet', 'RamFsSize  0K',
                'Repeat     8', 'RMASize    16K', 'ScreenSize 0K', 'Scroll', 'SoundDefault 1 7 1', 'SpriteSize 8K', 'Step       3 3 3 3',
                'Sync       1', 'SystemSize 0K', 'TV         0,1', 'WimpFlags  0', 'WimpMode   12'], None),
    (['configure delay 40', 'status delay'], ['* status delay', 'Delay      40']),
    (['configure fontsize 62k', 'status fontsize'], ['* status fontsize', 'FontSize   64K']),
    (['configure ramfssize 9k', 'status ramfssize', 'configure ramfssize 0'],
     ['* status ramfssize', re.compile('RamFsSize  (16|32)K'), '* configure ramfssize 0'], 'configure ramfssize 9k'),
    (['configure rmasize 40k', 'status rmasize', 'configure rmasize 2'],
     ['* status rmasize', 'RMASize    40K', '* configure rmasize 2'], 'configure rmasize 40k'),
    (['configure screensize 20', 'status screensize', 'configure screensize 0'],
     ['* status screensize', 'ScreenSize 160K', '* configure screensize 0'], 'configure screensize 20'),
    (['configure ignore', 'status ignore', 'configure ignore 10', 'status ignore'],
     ['* status ignore', 'NoIgnore', '* configure ignore 10', '* status ignore', 'Ignore     10'], 'configure ignore'),
    ('configure print 8', ['The number is too large']),
    ('ignore 256', ['Syntax: *Ignore [<number>]']),
    ('ram', ['There is no RAM disc']),
    ('configure drive 8', ['The number is too large']),
    ('configure nothing', ['Unknown configuration option']),
    ('Returns', ['returning']),
    ('run Data', ['No run action for this file type']),
    ('ReadMe', ['This disc was made for the synthrom200 boot camp.', 'Second line.']),     # text
    ('run Nope', ['File not found']),
    ('Nope', ['Unknown command']),
    ('Fault', ['Abort on data transfer at &00008004']),
    ('Undef', ['Undefined instruction at &00008000']),
    ('FileTest', ['Files passed']),
    ('VarTest', ['Variables passed']),
    (['LineTest', 'abcdefghijk'], ['Name? abcdefgh', 'Read [abcdefgh]']),
    ('CtrlTest', ['Handler passed', 'Caught error']),
    ('ExitTest', ['Exit handler passed']),
    ('IrqTest', ['IrqTest passed']),
    (['EscTest', '<Escape><Stop>'], ['Press Escape', 'EscTest passed']),
    ('ClockTest', ['Clocks passed']),
    ('TextTest', ['Texts passed']),
    ('MemTest', ['Memory passed']),
    ('set Who SwiTest', []),
    ('<Who> with <Who>', ['==', '== SWI tests passed SwiTest with SwiTest']),
    ('help', HELP),   # the prompt still works
    ('ConvTest', ['word ' * 14 + 'word', 'long word two   the letters', 'Conversions passed']),
    ('HeapTest', ['Heap passed']),
    ('VduTest', ['VDU passed']),
    ('SpriteTest', ['Sprite passed']),
    ('VecTest', ['Vectors passed']),
    ('KernelTest', ['Kernel passed']),
    # modules
    ('modules', ROM_MODULES),
    ('rmload TestMod', []),
    ('modules', ROM_MODULES + [
                 re.compile(rf' {len(MODULE_NAMES) + 1} 018[4-9A-F][0-9A-F]{{4}} 018[4-9A-F][0-9A-F]{{4}}  TestMod')], None),
    ('ModTest', ['TestMod ends', 'Said by TestMod', 'Modules passed']),
    ('params a "b c" d', ['3 a "b c" d']),
    ('PAR. one', ['1 one']),
    ('params', ['Syntax: *Params <one> [<two> [<three>]]']),
    ('modfail', ['Error from TestMod']),
    ('help params', ['==> Help on keyword Params', '*Params shows its parameters.',
                     'Syntax: *Params <one> [<two> [<three>]]']),
    ('help testmod', ['==> Help on keyword TestMod', 'Module is: TestMod 1.23 (25 Dec 2026)',
                      '  Params', '  ModFail']),
    ('help set', ['==> Help on keyword Set', 'Syntax: *Set <name> <text>']),
    ('help nonsense', ['No help found.']),
    ('rmensure TestMod 1.23 echo old', []),
    ('rmensure TestMod 1.24 echo old', ['old']),
    ('rmensure TestMod 2', ['Module is missing or too old']),
    ('rmreinit TestMod', ['TestMod ends']),
    ('TestMod by name', ['TestMod ends', 'TestMod runs with by name']),
    ('rmload TestMod Fail', ['TestMod ends', 'TestMod will not start']),
    ('modules', ROM_MODULES),
    ('rmrun TestMod with <Who>', ['TestMod runs with with SwiTest']),
    ('rmclear', ['TestMod ends']),
    ('rmkill TestMod', ['Module not found']),
    ('rmload Hello', ['Not a relocatable module']),
    ('params a', ['Unknown command']),
    # the filing system control call; the last lines are of the lists it makes
    ('FscTest', ['FSControl passed'] + where('$.Docs') + ['Note       WR/', NOTE,
                 'Note        WR/     Text     00:00:00.00 01-Jan-1900 00000014 bytes']
     + where('$.Docs', lib='BootCamp.$.Docs') + ['Note       WR/']
     + where('$.Docs', lib='BootCamp.$.Docs') + [NOTE] + HELLO),
    # commands that need no filing system
    ('echo |<Who> is <Who><33>', ['<Who> is SwiTest!']),
    ('setmacro Twice <Who><Who>', []),
    ('seteval Size 6 * 7', []),
    ('show', ['Size(Number) : 42', re.compile(r'Sys\$Date : \w{3},\d\d \w{3}'),
              re.compile(r'Sys\$Time : \d\d:\d\d:\d\d'), re.compile(r'Sys\$Year : \d{4}'),
              'Test$Num(Number) : -1230', 'Twice(Macro) : <Who><Who>', 'Who : SwiTest',
              'Wimp$Path : DeskFS:']),
    ('unset W*', []),
    ('echo [<Twice>]', ['[]']),
    ('show Who', ['System variable not found']),
    ('eval Size / 4 - 1 << 4', ['Result is an integer, value : 144']),
    ('eval "abc" + str Size', ['Result is a string, value : abc42']),
    ('if Size > 40 then echo Big else echo Small', ['Big']),
    ('if Size > 50 then echo Big else echo Small', ['Small']),
    ('if Size > 50 then echo Big', []),
    ('error 5 Oh dear', ['Oh dear']),
    ('error', ['Syntax: *Error [<number>] <text>']),
    ('| not a command', []),
    ('fx15', []),
    ('key 1 echo Size is <Size>|M', []),
    ('<F1><Stop>', ['Size is 42'], 'echo Size is 42'),
    ('<F12>help', HELP, 'help'),      # it has no text
    ('time', ANY_TIME),
    ('set Sys$Date 29 Feb 2028', []),
    ('set Sys$Time 23:59', []),
    ('echo <Sys$Year>', ['2028']),
    ('time', [re.compile(r'(Tue,29 Feb 2028\.23:59|Wed,01 Mar 2028\.00:0\d):\d\d')]),
    ('set Sys$Year 2027', ['Bad date or time']),        # it had no 29 February
    # aliases
    ('set Alias$Greet echo Hello %1, %0', []),
    ('greet a b c', ['Hello b, a c']),
    ('set Alias$Echo %echo [%*0]', []),
    ('echo x "y z"', ['[x "y z"]']),
    ('unset Alias$*', []),
    ('set Alias$Loop loop', []),
    ('loop', ['Too many aliases']),
    # line editing
    ('hzz<BackSpace><Delete>elpx<Delete>', HELP, 'help'),
    ('xyz<Ctrl-U>Hello', HELLO, 'Hello'),
    # copied from the line above; the cursor keys do not move in the line
    (['|       lo there', 'echo Hel<Up>' + '<Copy>' * 5 + '<Right>' * 2 + '<Copy><Delete>'],
     ['* echo Hello th', 'Hello th'], '|       lo there'),
    ('a' * 90 + '<BackSpace>' * 85 + '<Ctrl-U>Hello', HELLO, 'Hello'),      # over two rows
    ('hel<Escape><Stop>', ['Escape'], 'hel'),
    # filing system commands that only read
    ('cat Docs', where('$.Docs') + ['Note       WR/']),
    ('.docs', where('$.Docs') + ['Note       WR/']),
    (['dir Docs', 'ex', 'up', 'ex Docs'],
     ['* ex'] + where('$.Docs', csd='$.Docs') + [NOTE, '* up', '* ex Docs'] + where('$.Docs') + [NOTE]),
    ('cat Nowhere', ['File not found']),
    ('dir ReadMe', ['Not a directory']),
    ('info U*', ['Undef       WR/     Absolut  00:00:00 01-Jan-1900     28 bytes',
                 'Untyped     WR/     00009000 00009000                 24 bytes']),
    ('fileinfo ADFS::BootCamp.$.Docs',
     ['Docs        DL/     00000000 00000000             00000500 bytes']),
    ('type ReadMe', ['This disc was made for the synthrom200 boot camp.', 'Second line.']),
    ('list ReadMe', ['    1 This disc was made for the synthrom200 boot camp.', '    2 Second line.']),
    ('dump Docs.Note', ['Address  : 00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F : ASCII data',
                        '00000000 : 41 20 6E 6F 74 65 20 69 6E 73 69 64 65 20 44 6F : A note inside Do',
                        '00000010 : 63 73 2E 0A                                     : cs..']),
    ('count Docs', ['1 file counted, total 20 bytes']),
    ('load ReadMe', ['Bad address']),
    ('delete Docs', ['Locked']),
    ('rename ReadMe', ['Syntax: *Rename <object> <new name>']),
]

# These change the disc.  *Rename and *Remove with a path used to write the
# wrong directory over the current one.
WRITE_CHECKS = [
    ('MemTest', ['Memory passed']),
    ('WriteTest', ['Writing passed']),
    ('WriteTest', ['Writing passed']),                  # replaces what it made
    ('OutTest', ['Output passed']),
    ('OutTest', ['Output passed']),
    ('FscWrite', ['FSControl passed']),
    ('cdir Asked', []),
    (['FscAsk', 'y<Stop>', 'q<Stop>'], [
        'Copy file Docs.Note as Asked.Note (Yes/No/Quiet/Abandon) ? Yes',
        'File Docs.Note copied as Asked.Note, 20 bytes',
        'Copy file Docs.Out as Asked.Out (Yes/No/Quiet/Abandon) ? Quiet',
        'File Docs.Out copied as Asked.Out, 12050 bytes',
        '2 files copied, total 12070 bytes', 'Copy passed']),
    (['FscAsk', 'q<Stop>', 'n<Stop>', 'y<Stop>'], [
        'Copy file Docs.Note as Asked.Note (Yes/No/Quiet/Abandon) ? Quiet',
        'File Asked.Note already exists. Overwrite (Y/N) ? No',
        'File Asked.Out already exists. Overwrite (Y/N) ? Yes',
        'File Docs.Out copied as Asked.Out, 12050 bytes',
        '1 file copied, total 12050 bytes', 'Copy passed']),
    (['FscAsk', 'a<Stop>'], ['Copy file Docs.Note as Asked.Note (Yes/No/Quiet/Abandon) ? Abandon',
                             '0 files copied, total 0 bytes', 'Copy passed']),
    ('wipe Asked r~c~v', []),
    ('cdir NewDir.Sub', []),
    ('rename Docs.Note Docs.Memo', []),
    ('rename Docs.Memo Memo', []),                      # to another directory
    ('rename Memo Docs.Memo', []),
    ('rename Docs Docs.In', ['Locked']),
    ('rename ReadMe Hello', ['Bad rename']),            # in use
    ('cdir Docs.Sub', []),
    ('cdir Docs.Sub.Deeper', []),
    ('cdir ReadMe.Sub', ['File not found']),            # not a directory
    ('cdir ReadMe', ['Already exists']),
    ('remove Docs.Sub.Deeper', []),
    ('copy Docs.Out Docs.Sub.* ~c~v', []),               # the whole tree, then away
    ('copy Docs Copy r~c', ['3 files copied, total 24120 bytes']),
    ('copy Copy Copy.Sub.X r~c', ["Can't copy into itself"]),
    ('count Copy', ['3 files counted, total 24120 bytes']),
    (['wipe Copy.Sub.*', 'y<Stop>'], ['Delete Copy.Sub.Out (Y/N/Q/A) ? Y', '1 file deleted, total 12050 bytes']),
    (['copy Docs.Memo Copy.Two', 'n<Stop>'],
     ['Copy Docs.Memo as Copy.Two (Y/N/Q/A) ? N', '0 files copied, total 0 bytes']),
    ('access Copy.Memo l/r', []),
    ('info Copy.Memo', ['Memo        L/r     Text     00:00:00 01-Jan-1900     20 bytes']),
    ('wipe Copy r~c', ['Locked']),
    ('wipe Copy rf~c~v', []),
    ('cat Copy', ['File not found']),
    ('SpriteFile', ['Files passed']),
    ('screensave Shot', []),
    ('screenload ReadMe', ['Not a sprite file']),
    ('save Block 8000 +123', []),
    ('settype Block Text', []),
    ('create Empty', []),
    (['append Docs.Memo', 'More text', '<Escape><Stop>'], ['   1 More text', '   2']),
    ('type Docs.Memo', ['A note inside Docs.', 'More text']),
    ('enumdir Docs Names', []),
    ('type Names', ['Memo', 'Out', 'Sub']),
    ('spool Log', []),
    ('echo One', ['One']),
    ('spool', []),
    ('spoolon Log', []),
    ('echo Two', ['Two']),
    ('spool', []),
    ('type Log', ['* echo One', 'One', '* spool', '* echo Two', 'Two', '* spool']),
    (['build Do', 'echo From a file', 'stamp Memo', '<Escape><Stop>'],
     ['   1 echo From a file', '   2 stamp Memo', '   3']),
    ('exec Do', ['* echo From a file', 'From a file', '* stamp Memo', 'File not found']),
    ('exec Nope', ['File not found']),
    # *Obey, and an application
    (['build Ob', 'echo %0-%1-%*1', 'Hello', 'obey Do', 'echo No', '<Escape><Stop>'],
     ['   1 echo %0-%1-%*1', '   2 Hello', '   3 obey Do', '   4 echo No', '   5']),
    ('obey Ob a "b c" d', ['a-"b c"-"b c" d'] + HELLO + ['From a file', 'File not found']),
    ('obey -v Ob', ['echo --', '--', 'Hello'] + HELLO + ['obey Do', 'From a file', 'File not found']),
    ('cdir !App', []),
    (['build !App.!Run', 'set App$Dir <Obey$Dir>', 'Run <App$Dir>.Prog %*0', 'echo %0', '<Escape><Stop>'],
     ['   1 set App$Dir <Obey$Dir>', '   2 Run <App$Dir>.Prog %*0', '   3 echo %0', '   4']),
    ('settype !App.!Run Obey', []),
    ('copy Hello !App.Prog ~c~v', []),
    ('!App one', HELLO + ['one']),
    ('echo <App$Dir>', ['ADFS::BootCamp.$.!App']),
    ('Prog', ['Unknown command']),
    ('set Run$Path ,!App.', []),
    ('Prog', HELLO),
    ('unset Run$Path', []),
    ('opt 1,1', []),
    ('load Docs.Memo 9000',                              # *Append stamped it
     [re.compile(r'Memo        WR/     Text     \d\d:\d\d:\d\d \d\d-[A-Z][a-z]{2}-(19|20)\d\d     30 bytes')]),
    ('opt 1', []),
    ('opt 4,2', []),                                    # FscWrite has shut the filing systems down
    ('cat Docs.Sub', where('$.Docs.Sub', '02 (Run)', lib='Unset') + ['Out        WR/']),
    ('opt 4,0', []),
    ('rename ReadMe About', []),
    ('delete Data', []),
    ('delete Data', ['File not found']),
    ('remove Data', []),
    ('Hello', HELLO),
    ('shutdown', []),
    ('FscApp', []),                                     # it takes all of the module area
    ('count Large', ['1 file counted, total 12050 bytes']),
]

# On a machine with two floppy drives and two hard discs: the programs on :4,
# "HardDisc4", and MANY files on :5, "Second".
MANY = {f'F{i:02d}': bytes([i + 1]) * (i * 97) for i in range(70)}
HARD_CHECKS = [
    ('free :4', ['Bytes free &004AEA00 =    4909568', 'Bytes used &00019600 =     103936']),
    ('mount :4', []),
    ('cat Docs', where('$.Docs', csd='$', disc='HardDisc4', lib='BootCamp') + ['Note       WR/']),
    ('Hello', HELLO),
    ('FileTest', ['Files passed']),
    ('WriteTest', ['Writing passed']),
    ('OutTest', ['Output passed']),
    ('OutTest', ['Output passed']),
    ('SpriteFile', ['Files passed']),
    ('cdir Many', []),
    ('dir Many', []),
    ('copy ::Second.$.F* * ~c~v', []),                  # more than fit in an old directory
    ('count *', ['70 files counted, total 234255 bytes']),
    ('copy F69 ::BootCamp.$.F69 ~c~v', []),             # to a floppy, to the other
    ('copy :0.F69 :1.Copied ~c~v', []),
    ('copy ::Other.$.Copied :5.Copied ~c~v', []),
    ('delete F3#', ['Bad name']),
    ('wipe F3# ~c~v', []),
    ('rename F01 ^.Docs.F01', []),
    ('rename :4.Many.F02 :5.F02', ['Bad rename']),
    ('compact', []),
    ('drive 5', []),
    ('cdir In', []),
    ('rename F50 In.Fifty', []),
    ('save Memory 8000 +25432', []),
    ('cat In', where('$.In', csd='$', disc='Second', lib='BootCamp') + ['Fifty      WR/']),
    ('dismount :4', []),
    ('dir :6', ['Disc not found']),
    ('dir ::Nowhere', ['Disc not known']),
    ('mount :1', []),
    ('cat', where('$', disc='Other', lib='BootCamp') + ['Copied     WR/      Data       WR/      Docs       DL/      Hello      WR/',
                                       'ReadMe     WR/      Untyped    WR/']),
    ('info :5.Copied', ['Copied      WR/     Absolut  00:00:00 01-Jan-1900      7 K']),
    ('mount :0', []),
    ('Hello', HELLO),
]

# The programs are on a disc in E format.  Two others full of something else are
# formatted, one with 640K and one with 800K.
SOME = {n: d for n, d in MANY.items() if n < 'F16'}
ASKED = 'This will take all from the disc in drive 2. Go on (Y/N)? '
FORMAT_CHECKS = [
    ('format 1 l First y', ['Track 79', 'The disc is formatted: First']),
    ('copy Many.F0* :1.* ~c~v', []),
    ('copy SpriteFile :1.Sprites ~c~v', []),
    ('cat :1', where('$', of='ADFS::First.') + [
        'F00        WR/      F01        WR/      F02        WR/      F03        WR/',
        'F04        WR/      F05        WR/      F06        WR/      F07        WR/',
        'F08        WR/      F09        WR/      Sprites    WR/']),
    ('verify 1', ['The disc is good']),
    ('format 4', ['Only the discs in drives 0 to 3 can be formatted']),
    ('format 2 f y', ['The format is L (640K), D or E (800K)']),
    (['format 2', 'n<Stop>'], [ASKED + 'N']),
    (['format 2 D Second', 'y<Stop>'], [ASKED + 'Y', 'Track 79', 'The disc is formatted: Second']),
    ('cdir :2.In', []),
    ('copy Many :2.Many ~cr~v', []),
    ('copy :1.Sprites :2.In.Sprites ~c~v', []),
    ('dir :2', []),
    ('save Memory 8000 +5432', []),
    (':0.WriteTest', ['Writing passed']),
    ('wipe Many.F0* ~cf~v', []),
    ('copy Memory Many.Memory ~c~v', []),
    ('delete Memory', []),
    ('compact', []),
    ('dir Many', []),
    ('rename F15 ^.Last', []),
    ('verify', ['The disc is good']),
    ('free', [re.compile(r'Bytes free &[0-9A-F]{8} = +\d+'), re.compile(r'Bytes used &[0-9A-F]{8} = +\d+')]),
    ('delete :0.ReadMe', []),                           # shares its place with others
    ('copy :0.SpriteFile :0.Extra ~c~v', []),
    ('dismount :1', []),
    ('dismount', []),
    ('Hello', HELLO),
]
# The one in drive 2 again, in E format.  Big, a part of the
# ROM, has to go into two pieces.
E_CHECKS = [
    ('format 2 E Third y', ['Track 79', 'The disc is formatted: Third']),
    ('copy Many :2.Many ~cr~v', []),
    ('dir :2', []),
    ('save One 3800000 +2F000', []),
    ('save Two 3800000 +2F000', []),
    ('save Three 3800000 +2F000', []),
    ('save Four 3800000 +20000', []),
    ('delete One', []),
    ('delete Three', []),
    ('save Big 3800000 +5B123', []),
    (':0.WriteTest', ['Writing passed']),
    ('wipe Many.F0* ~cf~v', []),
    ('copy :0.SpriteFile Many.Sprites ~c~v', []),
    ('opt 4 2', []),
    ('rename Many.F15 Last', []),
    ('compact', []),
    ('verify', ['The disc is good']),
    ('dir :0', []),
    ('SwiTest one two', ['==', '== SWI tests passed SwiTest one two']),
]

# The commands of the modules UtilityModule, International, Debugger, SpriteUtils,
# DeskFS, and the options of *Configure; the disc is written to.
TEMPLATES = [f'{n:<12}LR/r   Template   12:00:00 29-Dec-2026       {size} bytes'
             for n, size in (('Filer', 136), ('Palette', 252), ('Switcher', 136), ('Wimp', 264))]
def set_and_read(option, *values):
    """*Configure with each value, and what *Status says then."""
    return [([f'configure {option} {v}', f'status {option}'], [f'* status {option}', w],
             f'configure {option} {v}') for v, w in values]
ON_IT = ['Data       WR/      Docs       DL/      Fault      WR/      Hello      WR/',
         'Mine       WR/      Pics       WR/      ReadMe     WR/      SpriteFile WR/', 'Untyped    WR/']
COMMAND_CHECKS = [
    ('rommodules', ['No. Position      Module Name      Status'] + [
        re.compile(rf' *{n} System ROM +{name} +Active') for n, name in enumerate(MODULE_NAMES, 1)]),
    ('unplug', ['No modules are unplugged']),
    ('unplug Debugger', []),
    ('breaklist', ['Unknown command']),
    ('rmreinit Debugger', []),
    ('breaklist', ['No breakpoints are set']),
    ('rmtidy', []),
    ('rmfaster Debugger', []),
    ('help dir', ['==> Help on keyword Dir', 'Syntax: *Dir [<directory>]']),
    # countries: the alphabet and the keyboard
    ('country Greece', []),
    (['country', 'alphabet'], ['Greece', '* alphabet', 'Greek']),
    ('alphabet Latin2', []),
    ('alphabet', ['Latin2']),
    ('alphabet Nowhere', ['Unknown alphabet']),
    ('country UK', []),
    ('alphabets', ['Alphabets:', 'BFont      Latin1     Latin2     Latin3     Latin4     Greek']),
    # the debugger
    ('memoryi 0 +4', [re.compile(r'00000000 : .{4} : [0-9A-F]{8} : \S+ +\S+')]),
    ('breakset 8000', []),
    ('breaklist', ['Address     Old Data', re.compile('00008000    [0-9A-F]{8}')]),
    ('breakclr 8000', []),
    ('breaklist', ['No breakpoints are set']),
    ('breakset 3800000', ['Bad breakpoint address']),
    ('Fault', ['Abort on data transfer at &00008004']),
    ('showregs', [re.compile('Register dump .stored at &[0-9A-F]{8}. is:')]
     + [re.compile(' '.join([r'R\d+ += [0-9A-F]{8}'] * 4))] * 3
     + [re.compile(r'R12 = [0-9A-F]{8} R13 = [0-9A-F]{8} R14 = [0-9A-F]{8} R15 = 00008004'),
        re.compile('Mode USR flags set : .*')]),
    # the system sprites
    ('snew', []),
    ('sload SpriteFile', ['Not a sprite file']),        # a program
    ('iconsprites SpriteFile', ['Not a sprite file']),
    ('sload Pics', []),
    ('slist', ['one', 'two']),
    ('sinfo', ['Sprite status', '8 Kbytes sprite workspace', '7848 byte(s) free', '2 sprite(s) defined']),
    ('scopy one three', []),
    ('srename two four', []),
    ('sflipx four', []),
    ('sflipy four', []),
    ('schoose four', []),
    ('sdelete one', []),
    ('ssave Mine', []),
    ('smerge Pics', []),
    ('slist', ['four', 'three', 'one', 'two']),
    ('sdelete one two', []),
    ('scopy nothing other', ["Sprite doesn't exist"]),
    ('snew', []),
    ('slist', []),
    ('sload Mine', []),
    ('slist', ['four', 'three']),
    # where one is in the filing system
    ('urd Docs', []),
    ('cat &', where('$.Docs', urd='BootCamp.$.Docs') + ['Note       WR/']),
    ('nourd', []),
    ('dir Docs', []),
    ('back', []),
    ('lcat', where('$') + ON_IT),
    ('nodir', []),
    ('cat', ['Dir. ADFS::BootCamp.$  Option 00 (Off)', 'CSD  "Unset"', 'Lib. ADFS::BootCamp.$', 'URD  "Unset"'] + ON_IT),
    ('dir', []),
    ('title Programs', []),
    ('namedisc 0 Renamed', []),
    ('cat Docs', where('$.Docs', disc='Renamed') + ['Note       WR/']),
    ('checkmap', ['The map is good']),
    ('defect 0 32000', ['Only discs in E format can have a defect marked']),
    # DeskFS
    ('cat DeskFS:', ['Dir. DeskFS:$', 'Templates   DLR/r']),
    ('ex DeskFS:Templates', ['Dir. DeskFS:$.Templates'] + TEMPLATES),
    ('deskfs', []),
    ('info Templates.P*', TEMPLATES[1:2]),
    ('delete Templates.Wimp', ['Locked']),
    ('adfs', []),
    ('copy DeskFS:Templates.Wimp Errors ~c~v', []),
    ('info Errors', ['Errors      LR/r    Templat  12:00:00 29-Dec-2026    264 bytes']),
    ('type Wimp:Templates.None', ['File not found']),
]
CONFIGURE_CHECKS = [
    *set_and_read('Country', ('Greece', 'Country    Greece'), ('UK', 'Country    UK')),
    *set_and_read('DumpFormat', ('0', 'DumpFormat 0')),
    *set_and_read('FileSystem', ('RAM', 'FileSystem ram'), ('ADFS', 'FileSystem adfs')),
    *set_and_read('FontMax', ('64k', 'FontMax    64K')),
    *set_and_read('FontMax5', ('9', 'FontMax5   9')),
    *set_and_read('HardDiscs', ('1', 'HardDiscs  1')),
    *set_and_read('Mode', ('12', 'Mode       12'), ('0', 'Mode       0')),
    *set_and_read('MouseStep', ('3', 'MouseStep  3')),
    *set_and_read('SoundDefault', ('0 5 2', 'SoundDefault 0 5 2')),
    *set_and_read('SpriteSize', ('32k', 'SpriteSize 32K')),
    *set_and_read('Step', ('6 1', 'Step       3 6 3 3')),
    *set_and_read('TV', ('255,1', 'TV         255,1')),
    *set_and_read('WimpFlags', ('15', 'WimpFlags  15')),
    *set_and_read('WimpMode', ('15', 'WimpMode   15')),
    *set_and_read('ADFSbuffers', ('4', 'ADFSbuffers 4')),
]

def spare_discs(names):
    """The two for that session -> (drive, file, cylinders) of each."""
    for n, size in zip(names, (mkadfs.TOTAL, mkadfs.BIG)):
        with open(n, 'wb') as f:
            f.write(bytes(i * 7 & 255 for i in range(256)) * size)
    return (1, names[0], 0), (2, names[1], 0)

def sound(d):
    """Is all right in what check_disc says?"""
    return not d['unsorted'] and not d['broken'] and d['overlap'] == 0 and d['lost'] == 0

def e_result(floppy, others):
    """The same after the session with E_CHECKS"""
    three = others[1][1]
    d = [mkadfs.check_disc(f) for f in (floppy, three)]
    kept = [n for n in SOME if n[1] == '1' and n != 'F15']
    two, big = mkadfs.read_file(three, 'Two'), mkadfs.read_file(three, 'Big')
    with open(camp.ROM, 'rb') as f:
        rom = f.read()
    ok = (all(sound(x) for x in d) and d[1]['pieces'] == 2
          and 'ReadMe' not in d[0]['names']['$'] and 'Extra' in d[0]['names']['$']
          and set(d[1]['names']['$']) >= {'Big', 'Four', 'Last', 'Many', 'NewDir', 'Two'}
          and d[1]['names']['$.Many'] == kept + ['Sprites']
          and all(mkadfs.read_file(three, 'Many.' + n) == SOME[n] for n in kept)
          and mkadfs.read_file(three, 'Last') == SOME['F15']
          and (two, big) == (rom[:0x2F000], rom[:0x5B123])
          and open(three, 'rb').read()[11] == 2)
    return ok, [{**x, 'names': {k: len(v) for k, v in x['names'].items()}} for x in d]

def format_result(others):
    """What must have come of it -> whether it has, and what is on the discs."""
    one, two = (o[1] for o in others)
    d = [mkadfs.check_disc(f) for f in (one, two)]
    made = progs.build()['SpriteFile']
    made = made if isinstance(made, bytes) else made[1]
    kept = [n for n in SOME if n[1] == '1' and n != 'F15']
    ok = (all(sound(x) for x in d)
          and [x['total'] for x in d] == [mkadfs.TOTAL, mkadfs.BIG]
          and d[1]['names'].get('$.Many') == kept + ['Memory']
          and all(mkadfs.read_file(two, 'Many.' + n) == SOME[n] for n in kept)
          and mkadfs.read_file(two, 'Last') == SOME['F15']
          and mkadfs.read_file(one, 'F09') == SOME['F09']
          and mkadfs.find_file(mkadfs.read_image(two), 'Many.Memory')['len'] == 0x5432
          and all(mkadfs.read_file(f, n) == made for f, n in ((one, 'Sprites'), (two, 'In.Sprites'))))
    return ok, [{**x, 'names': {k: len(v) for k, v in x['names'].items()}} for x in d]

def hard_discs(names):
    """The other discs of that session -> (drive, file, cylinders) of each."""
    mkadfs.build(names[0], {}, 'Other')
    mkadfs.build(names[1], progs.build(), 'HardDisc4', 153)
    mkadfs.build(names[2], MANY, 'Second', 615)
    return (1, names[0], 0), (4, names[1], 153), (5, names[2], 615)

def hard_result(floppy, others):
    """Is all right on the discs after the session?"""
    one, four, five = (o[1] for o in others)
    d = [mkadfs.check_disc(f) for f in (floppy, one, four, five)]
    kept = [n for n in MANY if n[1] != '3' and n != 'F01']
    ok = (not any(x['unsorted'] or x['broken'] or x['overlap'] for x in d)
          and all(mkadfs.read_file(four, 'Many.' + n) == MANY[n] for n in kept)
          and d[2]['names']['$.Many'] == kept
          and mkadfs.read_file(four, 'Docs.F01') == MANY['F01']
          and mkadfs.read_file(four, 'Docs.Out') == progs.out_contents()
          and mkadfs.read_file(five, 'In.Fifty') == MANY['F50']
          and all(mkadfs.read_file(f, n) == MANY['F69']
                  for f, n in ((floppy, 'F69'), (one, 'Copied'), (five, 'Copied')))
          and mkadfs.find_file(mkadfs.read_image(five), 'Memory')['len'] == 0x25432)
    return ok, [{**x, 'names': {k: len(v) for k, v in x['names'].items()}} for x in d]

# On a disc with the programs in basic/, as text files.
BASIC_CHECKS = [
    ('BASIC -quit BArith', ['Numbers and text passed']),
    ('BASIC -quit BFlow', ['Statements passed']),
    ('BASIC -quit BAsm', ['Assembler passed']),
    (['BASIC -quit BPat', 'show BPat$Result'], ['BPat$Result : Patterns passed 33'],
     'show BPat$Result'),
    ('BASIC -quit BPath', ['Paths passed 22']),
    ('BASIC -quit BSound', ['Sound passed 42']),
    (['BASIC -quit BKeys', 'typed while a disc is read', '<Hold-h><Stop>'],
     ['Type:', 'typed while a disc is read', 'Repeats passed']),
    # Alt: accents, symbols, numbers on the keypad, and characters whose codes
    # are also those of cursor and function keys
    ("echo <Alt-[>e<Alt-]>a<Alt-;>u<Alt-'>o<Alt-,>n<Alt-.>a<Alt-/>c <Alt-[>E<Alt-;>x<Alt-e>", ['éàüôñåç Éx'],
     'echo éàüôñåç Éx'),
    ('echo <Alt-S-v>q<Alt-S-b> <Alt-163>5 <Alt-S-c><Alt-a><Alt-S-a><Alt-65><Alt-419>',
     ['“q” £5 ©æÆA£'], 'echo “q” £5 ©æÆA£'),
    ('echo <Alt-140>bd<Alt-144><BackSpace>', ['…bd'], 'echo …bd'),
    ('echo <Caps_Lock><Alt-a><Alt-q><Alt-b><Alt-[>e<Alt-s><Caps_Lock>e', ['ÆŒ’Éße'], 'echo ÆŒ’Éße'),
    (['BASIC -quit BAlt', 'a<Alt-[>E<Alt-]>A<Alt-140><Alt-S-v><F1><Alt-;>Ib<Enter><Wait><Stop>', 'show BAlt$Result'],
     ['BAlt$Result : Alt passed'], 'show BAlt$Result'),
    (['BASIC -quit BFont', 'show BFont$Result'], ['BFont$Result : Fonts passed 71'],
     'show BFont$Result'),
    (['BASIC -quit BRam', 'show BRam$Result'], ['BRam$Result : RAM disc passed 36'],
     'show BRam$Result'),
    (['BASIC -quit BReal', 'show BReal$Result'], ['BReal$Result : Real programs passed 71'],
     'show BReal$Result'),
    (['BASIC -quit BColour', 'show BColour$Result'], ['BColour$Result : Colours passed 52'],
     'show BColour$Result'),
    (['BASIC -quit BDraw', 'show BDraw$Result'], ['BDraw$Result : Drawing passed 92'],
     'show BDraw$Result'),
    ('fontcat', ['Pixel.Medium', 'Plain.Medium', 'Plain.Slanted']),
    ('fontcat Nowhere', ['No fonts found']),
    ('fontlist', ['No. Name                                    Used by  Dots/inch  Size'] + [
        f' {n}  {name:40}0        {x} x 45    {size} point' for n, name, x, size in (
            (1, 'Plain.Medium', 45, 24), (2, 'Plain.Medium', 90, 20), (3, 'Plain.Medium', 90, 40),
            (4, 'Plain.Medium', 90, 9), (5, 'Plain.Slanted', 90, 16), (6, 'Pixel.Medium', 90, 12),
            (7, 'Pixel.Medium', 90, 17))] + [re.compile(r'Font cache: \d+ Kbytes used of 32 Kbytes')]),
    (['BASIC -quit BScreen', 'show BScreen$Result'], ['BScreen$Result : Screen passed 22'],
     'show BScreen$Result'),
    ('BASIC -quit BCall', ['Calls passed 18']),
    # The desktop ends when its program tells all tasks to quit.
    (['desktop BASIC -quit BWimp', 'show BWimp$Result'], ['BWimp$Result : Windows passed'],
     'show BWimp$Result'),
    # Its commands are in a file: *Desktop -File.  A program moves the mouse.
    (['desktop -file StartDesk', 'show BDesk$Result'], ['BDesk$Result : Desktop passed 17'],
     'show BDesk$Result'),
    # typed: a program is entered, listed, run, changed, saved and run again
    (['BASIC', '10FOR I%=1TO3', '20P."Line ";I%', '30N.', 'LIST', 'RUN', '20', '25PRINT I%*I%',
      'RENUMBER', 'LISTO 1', 'LIST', 'SAVE "Prog"', 'PRINT 1/0', '*echo Hi', 'QUIT'],
     ['BBC BASIC V for synthrom200', re.compile(r'Starting with \d+ bytes free\.'),
      '>10FOR I%=1TO3', '>20P."Line ";I%', '>30N.', '>LIST', '   10FOR I%=1TO3',
      '   20PRINT"Line ";I%', '   30NEXT', '>RUN', 'Line 1', 'Line 2', 'Line 3', '>20',
      '>25PRINT I%*I%', '>RENUMBER', '>LISTO 1', '>LIST', '   10 FOR I%=1TO3',
      '   20 PRINT I%*I%', '   30 NEXT', '>SAVE "Prog"', '>PRINT 1/0', 'Division by zero',
      '>*echo Hi', 'Hi', '>QUIT']),
    ('Prog', ['         1', '         4', '         9']),            # by its file type
    ('BASIC -quit Prog', ['         1', '         4', '         9']),
    ('BASIC -quit Nope', ['File not found']),
    # four parts of a file in turns, which are kept in memory: ADFSbuffers
    (['BASIC', 'A%=OPENIN"BWimp"', 'T%=TIME:FORI%=1TO99:PTR#A%=I%MOD4*2048:B%=BGET#A%:NEXT:PRINT;TIME-T%<300',
      'CLOSE#A%', 'QUIT'],
     ['BBC BASIC V for synthrom200', re.compile(r'Starting with \d+ bytes free\.')] + [re.compile('>.*')] * 2
     + ['-1', '>CLOSE#A%', '>QUIT']),
    # CRUNCH leaves out what a program does not need: not in strings, * commands,
    # DATA or the assembler, nor an empty line that GOTO names.
    (['BASIC', '10REM Kept', '20 A% = 1 : : REM gone', '40:', '50IF A% = 1 THEN PRINT "a  b" : GOTO 40',
      '60 DATA x  y', '70 *echo  A  B', '80 [ OPT 2 ; Two  words', '90 ]', '100 B = A% + 2 : PRINT ; B;"c";"d" "e"',
      '110:', '120 FOR I% = 1 TO 3 : NEXT', 'CRUNCH %11111', 'LIST', 'QUIT'],
     ['BBC BASIC V for synthrom200', re.compile(r'Starting with \d+ bytes free\.')] + [re.compile('>.*')] * 12
     + ['>LIST', '   10REM Kept', '   20A%=1', '   40', '   50IFA%=1THENPRINT"a  b":GOTO40',
        '   60DATA x  y', '   70*echo  A  B', '   80[OPT 2 ; Two  words', '   90]',
        '  100B=A%+2:PRINT;B;"c";"d" "e"', '  120FORI%=1TO3:NEXT', '>QUIT']),
    ('help BASIC', ['==> Help on keyword BASIC', 'Module is: BBC BASIC V 0.10 (25 Dec 2026) synthrom200',
                    '  BASIC', '==> Help on keyword BASIC', '*BASIC starts the BBC BASIC interpreter.',
                    'Syntax: *BASIC [-chain|-load|-quit] [<file name>]']),
]

# On a disc with the programs in clib/bin, made by a C compiler.
C_CHECKS = [
    ('CText', ['C text passed 83']),
    ('CMath', ['C maths passed 113']),
    ('CFiles', ['C files passed 44']),
    ('CSystem', ['C system passed 30', 'first at the end', 'last']),
    ('CSystem fail', [re.compile(r'Abort on data transfer at &0000[0-9A-F]{4}')]),
    ('CSystem abort', ['Abnormal termination (abort() function)']),
    (['CSystem keys', 'some text', '17'], ['Name? some text', '17', 'C keys passed 2']),
    # a module in C: its commands, and as a program
    ('rmload CModule', []),
    ('CModCall', ['C module calls passed 6']),
    ('CModCall error', ['An error from CModule']),
    ('CModRun one', ['C module program passed 3', 'the end of CModRun']),
    ('CModCall', ['C module calls passed 6']),
    ('modules', ROM_MODULES + [re.compile(' 30 .* CModule')], None),
    # the library is unpacked into the module area: it stays there after a soft
    # reset, and is unpacked again after a hard one, if there is room
    ('<Soft-reset><Stop>', [re.compile('.+')], None),
    ('CModCall', ['C module calls passed 6']),
    ('CText', ['C text passed 83']),
    ('rmkill CModule', []),
    ('<Hard-reset><Stop>', [re.compile('.+')], None),
    (['BASIC', 'SYS "OS_Module",6,,,80000', 'QUIT'], [re.compile('.+')] * 6, None),
    ('CText', ['No room in module area']),
    ('<Hard-reset><Stop>', [re.compile('.+')], None),
    ('CMath', ['C maths passed 113']),
]

# On a disc with the programs in fs/bin: the filing system of the module MemFS,
# which has a line for each command that reaches it.
RIGHT = ['00000000 mistakes, the first 00000000, open 00000000']
FS_CHECKS = [
    ('rmload MemFS', []),
    ('FsTest', ['Files of modules: 313 right, 0 wrong']),
    ('memcheck', RIGHT + ['Shut down 00000000, special Field']),
    ('rmkill MemFS', []),
    ('rmload MemFS', []),
    ('free', [re.compile('Bytes free .*'), re.compile('Bytes used .*')]),
    ('mem', []),
    ('free', ['00000000 objects in memory']),
    ('map', ['Unknown command']),
    ('save A 8000 +10', []),
    ('save B 8000 +20 0 0', []),
    ('cdir Dir', []),
    ('save Dir.LongNameHere 8000 +30', []),
    ('cat', ['Dir. Mem:$', 'A B Dir']),
    ('ex', ['Dir. Mem:$', 'A 00008000 00000010', 'B 00000000 00000020', 'Dir D 00000000 00000000']),
    ('fileinfo B', ['Full: B 00000000 00000020']),
    ('access A LR', []),
    ('delete A', ['Locked']),
    ('info A', ['A 00008000 00000010 L']),
    ('access A WR', []),
    ('rename A C', []),
    ('rename C B', ['Already exists']),
    ('settype B Text', []),
    ('info B', [re.compile('B FFFFFF.. 00000020')]),
    ('dir Dir', []),
    ('cat', ['Dir. Mem:Dir', 'LongNameHere']),
    ('up', []),
    ('lib Dir', []),
    ('cat %', ['Dir. Mem:Dir', 'LongNameHere']),
    ('cat Nope', ['Not found in memory']),
    ('opt 4,2', []),
    ('opt 5', ['MemFS cannot do that']),
    ('info adfs:SwiTest', [re.compile('SwiTest .*')]),
    # copy, count and wipe; the module has the names in no order
    ('copy adfs:SwiTest %.* ~c~v', []),
    ('copy Dir Twin r~c', ['File Dir.LongNameHere copied as Twin.LongNameHere, 48 bytes',
                           'File Dir.SwiTest copied as Twin.SwiTest, 308 bytes', '2 files copied, total 356 bytes']),
    ('count *', [re.compile(r'6 files counted, total \d+ bytes')]),
    ('wipe Twin r~c~v', []),
    ('cat Twin', ['Not found in memory']),
    # a command for another filing system, by its name, or for a module
    ('adfs:cat Docs', where('$.Docs') + ['Note       WR/']),
    ('-adfs-cat Docs', where('$.Docs') + ['Note       WR/']),
    ('adfs:cat Nope', ['File not found']),
    ('cat %', ['Dir. Mem:Dir', 'LongNameHere SwiTest']),
    ('adfs:checkmap :0', ['The map is good']),
    ('-Module#UtilityModule-echo Hello', ['Hello']),
    # programs, by their name, from the library and from another filing system
    ('SwiTest one', ['==', '== SWI tests passed SwiTest one']),
    ('copy adfs:!App !App r~c~v', []),
    ('adfs', []),
    ('mem:Dir.SwiTest two', ['==', '== SWI tests passed mem:Dir.SwiTest two']),
    ('mem:!App', ['mem:!App', '==', '== SWI tests passed mem:!App.SwiTest three']),
    ('copy mem:C Back ~c~v', []),
    ('info Back', [re.compile('Back .* 16 bytes')]),
    ('SwiTest four', ['==', '== SWI tests passed SwiTest four']),
    ('mem', []),
    # text files
    ('copy adfs:ReadMe Text ~c~v', []),
    ('type Text', ['This disc was made for the synthrom200 boot camp.', 'Second line.']),
    ('Text', ['This disc was made for the synthrom200 boot camp.', 'Second line.']),
    ('enumdir @ Names', []),
    ('type Names', ['C', 'B', 'Dir', '!App', 'Text', 'Names']),
    ('spool Log', []),
    ('echo to the log', ['to the log']),
    ('spool', []),
    ('type Log', ['* echo to the log', 'to the log', '* spool']),
    ('memcheck', RIGHT + [re.compile('Shut down .*')]),
    ('shutdown', []),
    ('memcheck', RIGHT + ['Shut down 00000001, special']),
    ('rmkill MemFS', []),
    # nothing is selected now; it is again when the module comes back
    ('cat', ['Disc not found']),
    ('rmload adfs:MemFS', []),
    ('cat', ['Dir. Mem:$']),
    ('adfs', []),
    ('cat mem:', ['Dir. Mem:$']),
    ('rmkill MemFS', []),
    ('info mem:F', ['File not found']),
]

# What a printer gets, on the same disc.  PrTest calls the SWIs; the emulated
# printer writes what comes to the file PRINTER.
PRINTER = f'{camp.OUT}/printed'
PRINT_CHECKS = [
    ('PrTest', [re.compile('.*')] * 4 + ['Printing: 118 right, 0 wrong'], None),    # it clears the screen
    ('copy ReadMe printer: ~c~v', []),
    (['spool printer#parallel:', 'echo to the spool', 'spool'], ['* echo to the spool', 'to the spool', '* spool'],
     'spool printer#parallel:'),
    (['<Ctrl-B>echo typed', '<Ctrl-C><Stop>'], ['typed'], 'echo typed'),
    (['ignore 101', 'fx3,8', 'echo eleven', 'fx3', 'ignore', 'fx3,8', 'echo all', 'fx3', 'ignore 10'],
     ['* fx3,8', '* echo eleven', 'eleven', '* fx3', '* ignore', '* fx3,8', '* echo all', 'all', '* fx3', '* ignore 10'],
     'ignore 101'),
    ('copy PrTest printer: ~c~v', []),
]
PRINTED = (
    b'Hello\r\n\x1boffon[char]\n[streams]a\x07\x11\x07bcdy[ignore]heollhello\n[buffer]PEF'
    + bytes(range(48, 88)) + bytes(97 + i % 26 for i in range(3000))
    + b'[by 5][device]\nblock1csaved[end]' + mkadfs.README
    + b'* echo to the spool\n\rto the spool\n\r* spool\n\r'
    + b'echo typed\rtyped\r* '
    + b'* cho lvn\n\rlvn\n\r* fx3\n\r' + b'* echo all\n\rall\n\r* fx3\n\r')
# With *Configure Print 5 and *Configure Ignore, and a printer that has no more
# paper after 30 characters: Escape helps.
JAM_CHECKS = [
    (['set PrinterType$5 Out', 'fx3,8', 'echo kept', 'fx3', 'fx5,1', 'dump Out'],
     ['* fx3,8', '* echo kept', 'kept', '* fx3', '* fx5,1', '* dump Out',
      'Address  : 00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F : ASCII data',
      '00000000 : 2A 20 65 63 68 6F 20 6B 65 70 74 0A 0D 6B 65 70 : * echo kept..kep',
      '00000010 : 74 0A 0D 2A 20 66 78 33 0A 0D                   : t..* fx3..'], 'set PrinterType$5 Out'),
    ('copy MemFS printer: ~c~v<Enter><Wait><Escape><Stop>', ['Escape'], 'copy MemFS printer: ~c~v'),
    ('copy ReadMe printer: ~c~v', []),
    ('fx5,0<Enter><Wait><Escape><Stop>', ['*', 'Escape'], 'fx5,0'),
    ('copy MemFS printer: ~c~v', []),                   # to nowhere
]

# Redirection.  RdTest calls the SWIs; these are about programs, Obey files,
# the keyboard and the screen.
REDIRECT_CHECKS = [
    ('RdTest', ['Redirection: 274 right, 0 wrong'], None),   # it clears the screen
    ('Hello { > Out }', []),
    ('Hello { >> Out }', []),
    ('type Out', HELLO + HELLO),
    ('LineTest { < Lines > Out }', []),
    ('type Out', ['Name? abcdefgh|G|G|G', 'Read [abcdefgh]']),
    # an error is for the screen, and ends the redirection
    ('nosuch { > Out }', ['Unknown command']),
    ('GenErr { > Out }', ['Error from a program']),
    ('Fault { > Out }', ['Abort on data transfer at &00008004']),
    ('echo a { > Out }{ < None }', ['File not found']),
    ('echo a { > adfs::7.Out }', ['Disc not found']),
    ('type Out', []),
    # Obey files, one in another
    ('One { > Out }', []),
    ('type Out', ['one'] + HELLO + ['two']),
    ('Two { > Out }', []),
    ('type Out', ['start', 'one'] + HELLO + ['two', 'end']),
    ('type Out2', ['one'] + HELLO + ['two']),
    ('type Out3', HELLO),
    ('Bad { > Out }', ['Unknown command']),
    ('type Out', ['one']),
    ('One', ['one'] + HELLO + ['two']),
    # all of a line, an alias, a device that is a file
    ('if 1 = 1 then echo yes { > Out }', []),
    ('set Alias$Both echo %0|Mecho %1', []),
    ('Both 1 2 { >> Out }', []),
    ('type Out', ['yes', '1', '2']),
    ('Both 3 4', ['3', '4']),
    ('set Alias$Wrong nosuch|Mecho never', []),
    ('Wrong', ['Unknown command']),
    ('set Alias$Self Self { > null: }|Mecho never', []),
    ('Self', ['Too many aliases']),
    ('set Alias$Self Self|MSelf', []),
    ('Self', ['Too many aliases']),
    ('set Alias$Self echo again|MSelf', []),
    ('Self { > null: }', ['Too many aliases']),
]
# The keyboard and the screen, on the same disc
KEY_CHECKS = [
    ('copy Codes vdu: ~c~v<Enter>', ['a|b|Aé|?|M|Jnext|M|J*'], 'copy Codes vdu: ~c~v'),
    ('echo x { > rawvdu: }', ['x']),
    ('echo x { > null: }', []),
    ('type kbd: { > Out }<Enter>typed<Enter>lines<Enter><Ctrl-D>', [], 'type kbd: { > Out }'),    # what is typed is output
    ('type Out', ['typed', 'typed', 'lines', 'lines', '|D']),
    (['LineTest { < kbd: }', 'xyz'], ['Name? xyz', 'xyz', 'Read [xyz]'], 'LineTest { < kbd: }'),
    (['LineTest { < rawkbd: }', 'xyz'], ['Name? xyz', 'Read [xyz]'], 'LineTest { < rawkbd: }'),
    ('type kbd:<Enter>abc<Escape><Stop>', ['abc', 'Escape'], 'type kbd:'),
    # function keys
    ('fx225 1', []),
    ('key 1 echo one|M', []),
    ('key 12 echo left|M', []),
    ('key 15 echo up|M', []),
    ('<F1><Stop>', ['one'], 'echo one'),
    ('fx4 2', []),
    ('<Left><Stop>', ['left'], 'echo left'),
    ('<Up><Stop>', ['up'], 'echo up'),
    ('fx4', []),
    ('fx226 65', []),
    ('fx227 97', []),
    ('fx228 48', []),
    ('echo <Shift-F1><Ctrl-F2><Ctrl-Shift-F3>', ['Bc3'], 'echo Bc3'),
    ('fx225 81', []),
    ('echo <F1><F2>', ['RS'], 'echo RS'),
    ('fx225 1', []),
    # the disc gets full
    ('type Lots { > Out }', ['Disc full']),
    ('delete Out', []),
    ('Hello', HELLO),
]
REDIRECT_FILES = {
    'One': (0xFEB, b'echo one\nHello\necho two\n'), 'Bad': (0xFEB, b'echo one\nnosuch\necho two\n'),
    'Two': (0xFEB, b'echo start\nOne { > Out2 }\nOne\nHello { > Out3 }\necho end\n'),
    'Lines': (0xFFF, b'abcdefghijk\rmore\r'), 'Codes': (0xFFF, b'a|b\x01\xe9\x7f\r\nnext\r\n'),
    'Lots': (0xFFF, b'all work and no play\n' * 600)}

def redirecting():
    """Redirection, the devices, and the function keys."""
    made = progs.build()
    files = {**{n: made[n] for n in ('LineTest', 'GenErr', 'Fault')},
             'RdTest': compiled('fs')['RdTest'], **REDIRECT_FILES}
    mkadfs.build(RDISC, files)
    room = mkadfs.check_disc(RDISC)['free'] * 256       # 8K of it are left
    mkadfs.build(RDISC, {**files, 'Fill': (0xFFD, bytes(room - 8192))})
    res = session('a3000_1m', RDISC, 'redirect', REDIRECT_CHECKS)
    res += session('a3000_1m', RDISC, 'keys', KEY_CHECKS)
    d = mkadfs.check_disc(RDISC)
    ok = sound(d) and {'Out2', 'Out3'} < set(d['names']['$']) and 'Out' not in d['names']['$']
    res.append(dict(cmd='directories and free space after redirection', ok=ok, out=d))
    print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {d}')
    return res

# The serial port, which scripts/serial6551.c adds to Arculator with something at
# its other end: SeTest calls the SWIs, SENT is what comes out, but for the codes
# &FE that tell the other end what to do.
SERIAL = f'{camp.OUT}/serial'
SERIAL_CHECKS = [
    ('SeTest', [']', 'Serial: 436 right, 0 wrong']),
    ('copy ReadMe serial: ~c~v', []),
    (['fx3,1', 'echo both', 'fx3'], ['* echo both', 'both', '* fx3'], 'fx3,1'),
    (['fx5,2', '<Ctrl-B>echo typed', '<Ctrl-C><Stop>'], ['* echo typed', 'typed'], 'fx5,2'),
    ('fx5,1', []),
    # the other end types a command, and gives the prompt back to the keyboard
    (['fx2,2', 'copy Ask serial: ~c~v'], ['* copy Ask serial: ~c~v'], 'fx2,2'),
    ('fx2,1<Enter><Wait><Stop>', ['* echo from the other end', 'from the other end', '* fx2'], 'fx2,1'),
    ('echo back', ['back']),
    ('type serial:<Enter><Wait><Escape><Stop>', ['Escape'], 'type serial:'),
    (['configure baud 0', 'status baud'], ['* status baud', 'Baud       7'], 'configure baud 0'),
    (['configure baud 8', 'status baud'], ['* status baud', 'Baud       8'], 'configure baud 8'),
    ('configure baud 9', ['The number is too large']),
    (['configure data 5', 'status data'], ['* status data', 'Data       5'], 'configure data 5'),
    ('configure data 8', ['The number is too large']),
]
SENT = (b'Helloabcctsdsrxoz' + bytes(48 + i % 10 for i in range(192)) + b'[stream]\rdevicesaved'
        + bytes(97 + i % 26 for i in range(1000)) + b'[end]' + mkadfs.README
        + b'* echo both\n\rboth\n\r* fx3\n\r' + b'echo typed\rtyped\r* ')
NO_SERIAL_CHECKS = [
    ('copy ReadMe serial: ~c~v', ['There is no serial port']),
    (['fx3,1', 'echo on', 'fx3'], ['* echo on', 'on', '* fx3'], 'fx3,1'),
    ('copy ReadMe printer#serial: ~c~v', ['There is no serial port']),
    ('type serial:', ['There is no serial port']),
    ('fx2,2', []),
    ('echo on', ['on']),
]

# OsTest clears the screen, says which of its lines were wrong, and how many.
SYSTEM_CHECKS = [
    ('OsTest', ['System: 563 right, 0 wrong'], None),
    # a key, and Escape, while it watches the events
    ('OsTest keys<Enter><Wait>a<Wait><Escape><Stop>', ['System: 16 right, 0 wrong'], None),
]

# Expansion cards.  The first session ends with a soft and a hard reset.
CARD_TEXT = b'This text was put into the memory of an expansion card and back.\n'
CARD_RAM = 0x1F800      # where it starts in the code space of scripts/testcard.c
def rom_list(*of_cards):
    """*ROMModules"""
    return ['No. Position      Module Name      Status'] + [
        f'{n:3} System ROM    {name:17}Active' for n, name in enumerate(MODULE_NAMES, 1)] + list(of_cards)
CARD_MODULES = '  1 Podule 0      CardMod          ', '  1 Podule 2      CardTwo          '
CARDS = ['Podule 0: Test card with a loader', 'Podule 1: Simple podule &8', 'Podule 2: Test card without one']
CARD_RIGHT = re.compile(r'Cards: \d+ right, 0 wrong')
AFTER_RESET = [
    ('podules', CARDS + ['Podule 3: No installed podule']),
    ('CardMod', ['Said by a module of a card']),
    ('PoTest', [CARD_RIGHT]),
]
CARD_CHECKS = AFTER_RESET + [
    (f'poduleload 0 Words {CARD_RAM}', []),
    (f'podulesave 0 Copy {len(CARD_TEXT)} {CARD_RAM}', []),
    ('type Copy', [CARD_TEXT.decode().strip()]),
    ('podulesave 0 Copy 4 &1F800', []),
    ('type Copy', ['This']),
    ('poduleload 0 Words', ['Read only device']),
    ('podulesave 0 Copy 1000000', ['Address too big']),
    ('poduleload 0 Nothing 129024', ['File not found']),
    ('poduleload 2 Words', ['No loader to call']),
    ('podulesave 3 Copy 10', ['No installed podule']),
    ('podulesave 4 Copy 10', ['Bad podule number']),
    ('podulesave 0 Copy', ['Syntax: *PoduleSave <expansion card number> <filename> <size> [<offset>]']),
    ('poduleload 0', ['Syntax: *PoduleLoad <expansion card number> <filename> [<offset>]']),
    ('rommodules', rom_list(*(m + 'Active' for m in CARD_MODULES))[1:], None),   # its first line leaves the screen
    ('unplug CardMod', []),
    ('unplug', ['CardMod']),
    ('CardMod', ['Unknown command']),
    ('rmkill CardTwo', []),
    ('rommodules', rom_list(CARD_MODULES[0] + 'Unplugged', CARD_MODULES[1] + 'Dormant')[1:], None),
    ('rmreinit CardMod', []),
    ('rmreinit CardTwo', []),
    ('unplug', ['No modules are unplugged']),
    ('rmtidy', []),
    ('PoTest', [CARD_RIGHT]),
    ('unplug CardMod', []),
    ('<Hard-reset><Stop>', [re.compile('.+')], None),
    ('CardMod', ['Unknown command']),
    ('podules', CARDS + ['Podule 3: No installed podule']),
    ('rmreinit CardMod', []),
    ('podulesave 0 Copy 4', []),                         # the card shows another page now
    ('<Soft-reset><Stop>', [re.compile('.+')], None),
] + AFTER_RESET + [
    ('<Hard-reset><Stop>', [re.compile('.+')], None),
] + AFTER_RESET
ODD_CARD_CHECKS = [
    ('podules', ['Podule 0: Podule type &0102 of manufacturer &0304', 'Podule 1: Test card with links',
                 'Podule 2: Podule type &0000 of manufacturer &0000', 'Podule 3: Test card with a loader']),
    ('CardMod', ['Said by a module of a card']),
    ('unplug CardMod', []),
    ('modules', ROM_MODULES),
]
NO_CARD_CHECKS = [
    ('podules', [f'Podule {n}: No installed podule' for n in range(4)]),
    ('rommodules', rom_list()),
    ('poduleload 0 Words', ['No installed podule']),
    ('help podules', ['==> Help on keyword Podules', '*Podules tells which expansion cards there are.',
                      'Syntax: *Podules']),
]
def serial():
    """The serial port, and a machine that has none."""
    mkadfs.build(ZDISC, {'SeTest': compiled('fs')['SeTest'], 'Ask': (0xFFD, b'\xfeL\x64')})
    res = session('a3000_1m', ZDISC, 'serial', SERIAL_CHECKS, env=dict(ARC_SERIAL=SERIAL))
    # how often XOFF and XON come depends on how fast SeTest is
    got = re.sub(rb'(?s)\xfe..|(?:\x13\x11)+', b'', open(SERIAL, 'rb').read())
    res.append(dict(cmd='what was sent', ok=got == SENT, out=repr(got)))
    print(f'{"PASS" if got == SENT else "FAIL"}  what was sent: {got}', flush=True)
    return res + session('a3000_1m', ZDISC, 'noserial', NO_SERIAL_CHECKS)

def printing(disc):
    """Two sessions with a printer, and what it got."""
    res = session('a3000_1m', disc, 'printing', PRINT_CHECKS, env=dict(ARC_PRINTER=PRINTER))
    got = open(PRINTER, 'rb').read()
    program = compiled('fs')['PrTest'][1]
    ok = got == PRINTED + program
    res.append(dict(cmd='what was printed', ok=ok, out=repr(got.replace(program, b'<PrTest>'))))
    res += session('a3000_1m', disc, 'jam', JAM_CHECKS, cmos={**camp.PROMPT, 14: 10, 15: 5 << 5 | 2},
                   env=dict(ARC_PRINTER=PRINTER, ARC_PRINTER_STOP='30'))
    got = open(PRINTER, 'rb').read()
    ok = got == compiled('fs')['MemFS'][1][:30]
    res.append(dict(cmd='what was printed before the paper ended', ok=ok, out=repr(got)))
    for r in res:
        if r['cmd'].startswith('what'):
            print(f'{"PASS" if r["ok"] else "FAIL"}  {r["cmd"]}: {r["out"]}', flush=True)
    return res

def fs_disc():
    run = b'Echo <Obey$Dir>\n<Obey$Dir>.SwiTest three\n'
    return {**compiled('fs'), 'SwiTest': progs.switest(),
            '!App': {'!Run': (0xFEB, run), 'SwiTest': progs.switest()}}

def compiled(where):
    d = os.path.join(os.path.dirname(os.path.abspath(__file__)), where, 'bin')
    return {n[:-4]: (int(n[-3:], 16), open(os.path.join(d, n), 'rb').read())
            for n in sorted(os.listdir(d))}

def basic_disc():
    d = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'basic')
    return {'!Fonts': mkfont.build(),
            'StartDesk': (0xFEA, b'| for BDesk\nSet BDesk$File Yes\nBASIC -quit BDesk\n'),
            'Desk': {'Alpha': (0xFFF, b'first\n'), 'Beta': (0xFFD, bytes(3000)),
                     'Dir': {'One': (0xFFF, b'1\n')}, 'Gone': (0xFFF, b'not for long\n')},
            **{n[:-4]: (0xFFF, open(os.path.join(d, n), 'rb').read()) for n in sorted(os.listdir(d))}}

def output(rows, cmd):
    """Everything between '* cmd' and the final prompt line.  (camp.output_after
    stops at a line holding only '*', which Hello prints itself.)  If cmd is
    None, everything on the screen before that line."""
    at = -1 if cmd is None else max((i for i, r in enumerate(rows) if r == '* ' + cmd), default=None)
    if at is None or rows[-1] != '*':
        return None
    return [r for r in rows[at + 1:-1] if r]

def same(got, want):
    """Are these the lines wanted?  One of those may be a pattern."""
    return got is not None and len(got) == len(want) and all(
        w.fullmatch(g) if isinstance(w, re.Pattern) else w == g for g, w in zip(got, want))

def type_line(s, line):
    """Session.run() for a line with KEYS in it."""
    if not KEYS.search(line):
        return s.run(line)
    for i, part in enumerate(KEYS.split(line)):
        if i % 2 == 0:
            s.type(part)
        elif re.fullmatch('Ctrl-[A-Z]', part):
            s.combo('Control_L', part[-1].lower())
        elif re.search('-F\\d', part):
            *held, key = part.split('-')
            held = [{'Ctrl': 'Control_L', 'Shift': 'Shift_L'}[h] for h in held]
            for h in held:
                s._x('keydown', h); time.sleep(0.1)
            s.tap(key)
            for h in held:
                s._x('keyup', h); time.sleep(0.1)
        elif part == 'Copy':                            # where Arculator has it
            s.tap('End')
        elif part.startswith('Alt-'):
            s.alt(part[4:])
        elif part == 'Hold-h':
            s.tap('h', hold=1.2)
        elif part == 'Enter':
            s.tap('Return')
        elif part.endswith('-reset'):
            held = 'Control_L' if part[0] == 'H' else 'Shift_L'
            s._x('keydown', held); time.sleep(0.1)
            s.tap('Pause', hold=0.3)
            time.sleep(18)
            s._x('keyup', held)
        elif part == 'Wait':
            time.sleep(8)
        elif part != 'Stop':
            s.tap(part)
    if not line.endswith('<Stop>'):
        s.tap('Return')
    png, rows, ok = s.settle()
    return rows or [], ok, png

CLEARS = ('desktop ', 'BASIC -quit BSheet', 'BASIC -quit BRam', 'BASIC -quit BFont', 'BASIC -quit BPat',
          'BASIC -quit BColour', 'BASIC -quit BDraw', 'BASIC -quit BScreen')

def session(cfg, disc, tag, checks, others=(), cmos=camp.PROMPT, env=None, roms={}, hostfs=False):
    """Runs the checks; returns the results."""
    s, res = camp.Session(cfg, disc=disc, tag=tag, others=others, cmos=cmos, extra_env=env, cards=roms, hostfs=hostfs), []
    try:
        s.boot(wait=18)
        for cmd, want, *shown in checks:
            lines = [cmd] if isinstance(cmd, str) else cmd
            # a long program takes a while to load, all of a disc and many files longer
            end = time.time() + (300 if lines[0].startswith(('format', 'verify', 'copy Many ', 'BASIC -quit BSheet')) else 90)
            for line in lines:
                rows, _, _ = type_line(s, line)
                while (not rows or rows[-1] == '* ' + line) and time.time() < end:
                    _, rows, _ = s.settle()
                # These change the mode, and have ended when there is only a prompt
                # again.  A key typed ahead was once lost here, probably while
                # Arculator changed the size of its window.
                while line.startswith(CLEARS) and [r for r in rows or [] if r.strip()] != ['*'] \
                        and time.time() < end:
                    _, rows, _ = s.settle()
            while (not rows or rows[-1] != '*') and time.time() < end:
                _, rows, _ = s.settle()
            got = output(rows or [''], shown[0] if shown else lines[0])
            ok = same(got, want)
            res.append(dict(cmd=' / '.join(lines), ok=ok, out=got))
            print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {got if got is not None else rows}',
                  flush=True)
    finally:
        s.close()
    return res

def quarters(png):
    """Size of the picture inside its black border, and the colour (0-15 each
    for red, green and blue) in the middle of the quarters of progs.SCREENS."""
    im = Image.open(png).convert('RGB'); px = im.load()
    row, column = im.height // 2 - 20, im.width // 2 - 20
    xs = [x for x in range(im.width) if max(px[x, row]) > 100]
    ys = [y for y in range(im.height) if max(px[column, y]) > 100]
    if not xs or not ys:
        return None
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    at = [(x0 + (1 + i % 2 * 2) * (x1 - x0) // 4, y1 - (1 + i // 2 * 2) * (y1 - y0) // 4)
          for i in range(4)]
    return (x1 - x0 + 1, y1 - y0 + 1), [tuple(v // 16 for v in px[p]) for p in at]

def pictures(cfg, disc, shown=progs.SCREENS, cmos=camp.PROMPT, size=None):
    """Looks at the window in each of these modes: are the colours there, and does
    the picture have the same size in all modes, or that of size(mode)?"""
    s, res = camp.Session(cfg, disc=disc, tag='screens', cmos=cmos, area='2048x1536'), []
    try:
        s.boot(wait=18); s.type('Screens'); s.tap('Return'); time.sleep(8)
        first = None
        for mode, want in shown:
            for _ in range(10):
                time.sleep(1)
                got = quarters(s.snap(f'mode{mode}')[0])
                ok = got is not None and all(abs(g - w) < 5 for c, (_, d) in zip(got[1], want)
                                             for g, w in zip(c, d))
                if ok:
                    break
            if ok:
                first = size(mode) if size else first or got[0]
                ok = all(abs(a - b) <= 8 for a, b in zip(got[0], first))
            res.append(dict(cmd=f'picture in mode {mode}', ok=ok, out=got))
            print(f'{"PASS" if ok else "FAIL"}  picture in mode {mode}: {got}', flush=True)
            s.tap('space')
    finally:
        s.close()
    return res

def in_desktop(png):
    """Is there the background and the icon bar, but nothing between them?"""
    im = Image.open(png).convert('L')
    w, h = im.size
    at = [im.getpixel((int(w * x), int(h * y))) for x, y in ((.3, .4), (.7, .6), (.5, .93))]
    return all(60 < v < 150 for v in at[:2]) and at[2] > at[0] + 30

# A BASIC program: which reset it was, as OS_Byte 253 has it.
KIND = b'SYS "OS_Byte",253,0,255 TO ,k%:PRINT "Reset ";k%'
def starts(cfg, disc):
    """What is started after a reset, with a disc that has *Opt 4,2."""
    s, res = camp.Session(cfg, disc=disc, tag='starts', cmos={11: 0x10}), []
    BOOT = ['from the boot file']
    def check(what, want):
        end = time.time() + 40
        while True:
            png, rows, _ = s.settle()
            rows = [r for r in rows or [] if r.strip()]
            got = 'desktop' if in_desktop(png) else rows[1:-1] if rows and rows[-1] == '*' else None
            ok = got == want or (isinstance(got, list) and isinstance(want, list) and same(got, want))
            if ok or time.time() > end:
                break
        res.append(dict(cmd=what, ok=ok, out=got if got is not None else rows))
        print(f'{"PASS" if ok else "FAIL"}  {what}: {res[-1]["out"]}', flush=True)
    def reset(key, also=None):
        for k in filter(None, (key, also)):
            s._x('keydown', k); time.sleep(0.1)
        s._x('keydown', 'Pause'); time.sleep(0.3); s._x('keyup', 'Pause')
        time.sleep(18)
        for k in filter(None, (key, also)):
            s._x('keyup', k); time.sleep(0.1)
    def command(line):
        s.type(line); s.tap('Return'); time.sleep(1)
    try:
        s.boot(wait=18)
        check('the desktop after switching on', 'desktop')
        s.tap('F12'); time.sleep(2)
        command('configure language 0')
        reset('Control_L')
        check('the prompt after *Configure Language 0', [])
        command('configure boot')
        reset('Control_L')
        check('the boot file after *Configure Boot', BOOT)
        reset('Shift_L')
        check('no boot file with Shift', [])
        command('rmload TestMod')
        command('set Kept is kept')
        reset('Shift_L')
        HEARD = ['TestMod hears of a reset']
        check('the module hears of a soft reset', HEARD)
        for line, out in (('echo A variable <Kept>', 'A variable is kept'),
                          ('params and a module', '3 and a module'), ('BASIC -quit Kind', 'Reset 0')):
            command(line)
            HEARD += ['* ' + line, out]
        check('a module and a variable after a soft reset', HEARD)
        reset('Control_L')
        command('configure ramfssize 64k')
        command('params'); command('BASIC -quit Kind')
        check('no module after a hard reset', BOOT + ['* configure ramfssize 64k',
            '* params', 'Unknown command', '* BASIC -quit Kind', 'Reset 2'])
        # The RAM disc is there from the next hard reset on, a new one each time.
        reset('Control_L')
        command('copy TestMod ram::0.Kept ~c')
        copied = ['* copy TestMod ram::0.Kept ~c', re.compile(r'1 file copied, total \d+ bytes')]
        check('a file copied to the RAM disc', BOOT + copied)
        reset('Shift_L')
        ram, disc = where('$', of='RAM::RamDisc0.'), ['* cat ram:']
        command('cat ram:')
        check('it is there after a soft reset', disc + ram + ['Kept       WR/'])
        command('FscRam'); time.sleep(5); command('info Kept')
        check('it can be the temporary filing system', disc + ram + [
            'Kept       WR/', '* FscRam', 'FSControl passed', '* info Kept', 'File not found'])
        reset('Control_L'); command('cat ram:')
        check('and not after a hard reset', BOOT + disc + ram)
        command('configure ramfssize 0')
        command('configure noboot')
        reset('Control_L')
        check('no boot file after *Configure NoBoot', [])
        reset('Shift_L')
        check('the boot file after *Configure NoBoot with Shift', BOOT)
        command('configure language 3')
        reset('Control_L', 'KP_Multiply')
        check('the prompt with * of the keypad', [])
        reset('Control_L')
        check('the desktop after *Configure Language 3', 'desktop')
    finally:
        s.close()
    return res

def strength(part, hz, rate=48000):
    """How loud one frequency is in some samples (Goertzel)."""
    k, a, b = 2 * math.cos(2 * math.pi * hz / rate), 0.0, 0.0
    for v in part:
        a, b = v + k * a - b, a
    return 2 * math.sqrt(max(0, a * a + b * b - k * a * b)) / len(part)

NOTES = (262, 523)          # middle C and the C above

def notes(samples, rate=48000):
    """The notes in a recording: [Hz, tenths of a second, how many of them were
    clear].  There is also Arculator's noise of the disc drive, which does not
    matter here.  In a clear part, a frequency 20 Hz off is much weaker.  A few
    parts are not: a busy host puts 256 silent samples into what it plays."""
    n, res, end = rate // 10, [], 0
    for i in range(0, len(samples) - n, n):
        part = samples[i:i + n]
        for hz in NOTES if max(map(abs, part)) > 4000 else ():
            level = strength(part, hz)
            if level > 4000 and all(strength(part, hz + d) < level / 3 for d in (-20, 20)):
                if not res or res[-1][0] != hz or i - end > 3 * n:
                    res.append([hz, 0, 0])
                    start = i
                end = i + n
                res[-1][1] = (end - start) // n
                res[-1][2] += 1
    return res

def heard(cfg, disc):
    """Records what Arculator plays, as 16 bit stereo: two notes of 3 s."""
    raw = f'{camp.OUT}/sound.raw'
    s = camp.Session(cfg, disc=disc, tag='sound', extra_env=dict(
        SDL_AUDIODRIVER='disk', SDL_DISKAUDIOFILE=raw))
    try:
        s.boot(wait=18)
        for pitch in 53, 101:
            type_line(s, f'Sound 1 -15 {pitch} 60')
            time.sleep(6)
    finally:
        s.close()
    if not os.path.exists(raw):
        return False, 'nothing recorded'
    data = open(raw, 'rb').read()
    os.remove(raw)                              # it is large
    got = notes(array.array('h', data[:len(data) // 4 * 4])[::2])
    ok = [hz for hz, _, _ in got] == list(NOTES) and all(
        27 <= t <= 32 and clear >= 18 for _, t, clear in got)
    return ok, got

def monitor(kind, screen=0):
    """CMOS RAM with *Configure MonitorType kind, and ScreenSize in pages."""
    return {**camp.PROMPT, 133: 1 | kind << 2, 143: screen}

def size_of(mode):
    """The size of the picture, where rows are doubled if the pixels are high."""
    _, _, most, _, ye, row, high, _ = progs.MODES[mode]
    return row * 8 // {1: 1, 3: 2, 15: 4, 63: 8}[most], high * ye

def modes():
    """The modes 16 to 28, with the three kinds of monitor that have some of them."""
    def run(cfg, tag, kind, numbers, *more, screen=327680):
        disc = f'{camp.OUT}/{tag}.adl'
        mkadfs.build(disc, {**{f'Mode{m}': progs.modetest(m, screen) for m in numbers},
                            'Screens': progs.screens(progs.NEW_SCREENS)})
        return session(cfg, disc, tag, [(f'Mode{m}', [f'Mode {m} passed']) for m in numbers] + list(more),
                       cmos=monitor(kind, 10 if screen > 163840 else 0))
    res = run('a3000_4m_multisync', 'multisync', 1, [m for m in progs.MODES if m != 23],
              ('status monitortype', ['MonitorType 1']), ('configure monitortype 4', ['The number is too large']),
              (['configure monitortype', 'status monitortype'],
               ['This option needs a number', '* status monitortype', 'MonitorType 1'],
               'configure monitortype'))
    res += pictures('a3000_4m_multisync', f'{camp.OUT}/multisync.adl', progs.NEW_SCREENS, monitor(1, 10), size_of)
    res += run('a440_4m_mono', 'mono', 2, [23], ('status monitortype', ['MonitorType 2']))
    res += run('a3000_1m_vga', 'vga', 3, [25, 26, 27], ('status monitortype', ['MonitorType 3']), screen=163840)
    return res

def reading():
    """The sessions with programs, on discs that most of them only read."""
    mkadfs.build(DISC, {**progs.build(), 'FscTest': progs.fsctest()})
    before = open(DISC, 'rb').read()
    res = session('a3000_1m', DISC, 'programs', CHECKS)
    res.append(dict(cmd='disc unchanged after boot and programs', ok=open(DISC, 'rb').read() == before))
    print(f'{"PASS" if res[-1]["ok"] else "FAIL"}  {res[-1]["cmd"]}')

    res += pictures('a3000_1m', DISC)

    mkadfs.build(SDISC, {'!Boot': (0xFEB, b'Echo from the boot file\n'),
                         'TestMod': (0xFFA, progs.testmodule()), 'Kind': (0xFFF, KIND),
                         'FscRam': progs.fscram()}, option=2)
    res += starts('a3000_1m', SDISC)

    return res

def languages():
    """The programs in BASIC and in C, and the sound that Arculator plays."""
    mkadfs.build(BDISC, basic_disc())
    res = session('a3000_1m', BDISC, 'basic', BASIC_CHECKS)

    ok, got = heard('a3000_1m', BDISC)
    res.append(dict(cmd='two notes heard from Arculator', ok=ok, out=got))
    print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {got}', flush=True)

    mkadfs.build(CDISC, compiled('clib'))
    res += session('a3000_1m', CDISC, 'clib', C_CHECKS)
    d = mkadfs.check_disc(CDISC)
    ok = not d['unsorted'] and d['overlap'] == 0 and d['lost'] == 0
    res.append(dict(cmd='directories and free space after the C programs', ok=ok, out=d))
    print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {d}')

    return res

def discs():
    """The sessions that are about writing to discs, and the filing system of a module."""
    mkadfs.build(MDISC, fs_disc())
    res = session('a3000_1m', MDISC, 'modules', FS_CHECKS)

    mkadfs.build(MDISC, fs_disc())
    res += printing(MDISC)

    mkadfs.build(WDISC, progs.writers())
    res += session('a3000_4m', WDISC, 'writing', WRITE_CHECKS)
    d = mkadfs.check_disc(WDISC)
    ok = (not d['unsorted'] and d['overlap'] == 0 and d['lost'] == 0
          and d['names'].get('$.Docs') == ['Memo', 'Out', 'Sub']
          and mkadfs.read_file(WDISC, 'Docs.Out') == progs.out_contents()
          and {'!App', 'Block', 'Do', 'Empty', 'Log', 'Names', 'Ob', 'Pics', 'Pics2', 'Screen'} < set(d['names']['$'])
          and mkadfs.read_file(WDISC, 'Pics') == progs.sprite_file()
          and mkadfs.file_type(WDISC, 'Shot') == 0xFF9
          and d['names'].get('$.NewDir') == ['Sub', 'Two'] and d['names'].get('$.Docs.Sub') == ['Out']
          and 'About' in d['names']['$'] and not {'One', 'Data', 'ReadMe'} & set(d['names']['$']))
    res.append(dict(cmd='directories and free space after writing', ok=ok, out=d))
    print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {d}')

    mkadfs.build(HDISC, {})
    others = hard_discs(HARD)
    res += session('a4401_4m', HDISC, 'hard', HARD_CHECKS, others)
    ok, d = hard_result(HDISC, others)
    res.append(dict(cmd='four discs after writing', ok=ok, out=d))
    print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {d}')

    mkadfs.build(FDISC, {**progs.build(), 'Many': SOME}, new=True)
    others = spare_discs(SPARE)
    res += session('a3000_1m', FDISC, 'format', FORMAT_CHECKS, others)
    ok, d = format_result(others)
    res.append(dict(cmd='two discs after formatting', ok=ok, out=d))
    print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {d}')

    res += session('a3000_1m', FDISC, 'eformat', E_CHECKS, others)
    ok, d = e_result(FDISC, others)
    res.append(dict(cmd='two discs in E format', ok=ok, out=d))
    print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {d}')

    return res

SWAP = 'Insert the disc to copy to in drive 0 and press Space'
SAME = 'This may be the disc to copy from. Write to it (Y/N)? '

CORE = ['Dir. Core::Memory.$  Option 00 (Off)', 'CSD  Core::Memory.$', 'Lib. ADFS::LowLevel.$', 'URD  "Unset"']
# A filing system that FileCore makes
CORE_CHECKS = [
    ('rmload CoreFS', []),
    ('corecheck', [re.compile(r'4 0 1 \d+ Disc error 10 at :4/00020000 0 done')]),
    ('copy Docs Core:Docs r~c~v', []),
    ('copy DiscTest Core::4.$.Prog ~c~v', []),
    ('core', []),
    ('cat', CORE + ['Docs       D/       Prog       WR/']),
    ('checkmap', ['The map is good']),
    ('dir Docs', []),
    ('type Note', ['A note inside Docs.']),
    ('copy Note adfs::0.$.Back ~c~v', []),
    ('adfs:info Back', [re.compile('Back .* 20 bytes')]),
    ('cat core:', ['Dir. Core::Memory.$.Docs  Option 00 (Off)', 'CSD  Core::Memory.$.Docs'] + CORE[2:] + ['Note       WR/']),
    ('free', ['Bytes free &00016A00 =      92672', 'Bytes used &00009600 =      38400']),
    ('adfs', []),
    ('cat', where('$', disc='LowLevel') + [re.compile('Back .*'), re.compile('Docs .*')]),
    ('cat Core::Nope', ['Disc not known']),
    ('rmload CoreFS', []),
    ('rmkill CoreFS', []),
    ('cat core:', ['File not found']),
    ('rmload CoreFS', []),
    ('core', []),
    ('cat', CORE),
    ('rmkill CoreFS', []),                      # ADFS is the current filing system again
    ('cat', where('$', disc='LowLevel') + [re.compile('Back .*'), re.compile('Docs .*')]),
]
# Two filing systems of FileCore at once.  That of MoreFS has a floppy disc in E
# format, which is changed for one in D format, a hard disc with an old map and
# one with a new map.
MORE_CHECKS = [
    ('rmload CoreFS', []),
    ('rmload MoreFS', []),
    ('morecheck', [re.compile(r'5 1 2 815104 128000 \d+ 0 mistakes')]),
    ('cat More::Hard', ['Dir. More::Hard.$  Option 00 (Off)'] + where('$', disc='LowLevel')[1:]),
    ('morefiles', ['8 77 78 78 78 0 wrong']),
    ('copy Docs More::Flop.$.Docs r~c~v', []),
    ('copy MoreFS More::Flop.$.Docs.File ~c~v', []),
    ('copy More::0.$.Docs More::5.$.In r~c~v', []),
    ('copy More::5.$.In Core::4.$.In r~c~v', []),
    ('copy Core::4.$.In More::4.$.In r~c~v', []),
    ('more', []),
    ('cat', ['Dir. More::Image.$  Option 00 (Off)', 'CSD  More::Image.$', 'Lib. ADFS::LowLevel.$', 'URD  "Unset"',
             'Data       WR/      Docs       DL/      F          WR/      Hello      WR/',
             'In         D/       ReadMe     WR/      Untyped    WR/']),
    ('checkmap', ['The map is good']),
    ('checkmap :0', ['The map is good']),
    ('checkmap :Hard', ['The map is good']),
    ('dir In', []),
    ('core', []),
    ('dir In', []),
    ('info File', [re.compile('File  .* Module .* 5 K')]),
    ('rename File More::5.$.In.File', ['Bad rename']),
    ('delete More::4.$.In.File', []),
    ('info File', [re.compile('File  .* Module .* 5 K')]),
    ('info More:File', [re.compile('File  .* Module .* 5 K')]),
    ('rename More::5.$.In.File More::5.$.File', []),
    ('more', []),
    ('up', []),
    ('info F*', [re.compile('F  .* Data .* 5 K'), re.compile('File  .* Module .* 5 K')]),
    ('back', []),
    ('cat', ['Dir. More::Image.$.In  Option 00 (Off)', 'CSD  More::Image.$.In', 'Lib. ADFS::LowLevel.$', 'URD  "Unset"',
             'Note       WR/']),
    ('drive 0', []),
    ('free', [re.compile('Bytes free .*'), re.compile('Bytes used .*')]),
    ('drive 5', []),
    ('moreswap', []),
    ('copy adfs:Docs :Spare.$.Docs r~c~v', []),
    ('copy adfs:MoreFS :0.$.File ~c~v', []),
    ('cat :0', ['Dir. More::Spare.$  Option 00 (Off)', re.compile('CSD  .*'), 'Lib. ADFS::LowLevel.$', 'URD  "Unset"',
                'Docs       D/       File       WR/']),
    ('checkmap :0', ['The map is good']),
    ('moreswap', []),
    ('cat :Flop', ['Dir. More::Flop.$  Option 00 (Off)', re.compile('CSD  .*'), 'Lib. ADFS::LowLevel.$', 'URD  "Unset"',
                   'Docs       D/       F          WR/']),
    ('checkmap :0', ['The map is good']),
    ('morecheck', [re.compile(r'5 1 2 \d+ \d+ \d+ 0 mistakes')]),
    ('adfs', []),
    ('delete Image', []),
    ('moresave Saved', []),
    ('rmkill CoreFS', []),
    ('cat More::4', [re.compile('.*')] * 4 + ['F          WR/      In         D/']),
    ('rmkill MoreFS', []),
    ('cat more:', ['File not found']),
]
def filecores():
    """Filing systems that two modules make with FileCore."""
    floppy, image = f'{camp.OUT}/more.adf', f'{camp.OUT}/image.adf'
    made = compiled('fs')
    mkadfs.build(image, {}, 'Image', 10, new=True, bits=12, shift=7)
    with open(image, 'rb') as f:
        disc = f.read()
    mkadfs.build(floppy, {'CoreFS': made['CoreFS'], 'MoreFS': made['MoreFS'], 'Image': (0xFFD, disc)}, 'LowLevel', new=True)
    res = session('a3000_4m', floppy, 'filecores', MORE_CHECKS)
    with open(image, 'wb') as f:
        f.write(mkadfs.read_file(floppy, 'Saved') or disc)
    d = [mkadfs.check_disc(f) for f in (floppy, image)]
    ok = all(sound(x) for x in d) and mkadfs.read_file(image, 'File') == made['MoreFS'][1]
    res.append(dict(cmd='what is on the discs', ok=ok, out=repr([d[1]['names'], [{**x, 'names': 0} for x in d]])[:900]))
    print(f'{"PASS" if ok else "FAIL"}  what is on the discs: {res[-1]["out"]}', flush=True)
    return res

def lowlevel():
    """The SWIs of ADFS, FileCore and RamFS."""
    names = [f'{camp.OUT}/low{n}.adl' for n in (1, 4, 5)] + [f'{camp.OUT}/low{n}.adf' for n in (0, 2)]
    one, four, five, zero, two = names
    mkadfs.build(zero, {'DiscTest': compiled('fs')['DiscTest']}, 'LowLevel', new=True)
    mkadfs.build(one, {}, 'Other')
    mkadfs.build(two, {}, 'Big', big=True)
    mkadfs.build(four, MANY, 'Damaged', 40)
    mkadfs.build(five, {}, 'Second', 60)
    free = [mkadfs.check_disc(n)['free'] * 256 for n in (zero, one, two, four, five)]
    others = (1, one, 0), (2, two, 0), (4, four, mkadfs.damage(four, [0x100, 0x101, 0x250])), (5, five, 60)
    res = session('a4401_4m', zero, 'lowlevel', [
        ('DiscTest', ['Free: ' + ' '.join(map(str, free)), re.compile(r'Discs: \d+ right, 0 wrong')]),
        ('cat :1', ['Dir. ADFS::MadeL.$  Option 00 (Off)'] + where('$', disc='LowLevel')[1:]),
        ('copy :4.F69 :2.F69 ~c~v', []),
        ('checkmap :2', ['The map is good']),
        ('backup 0 1', ['The two discs have different formats']),
        ('backup 0 4', ['Only the discs in drives 0 to 3 can be copied']),
        ('backup 0 2', ['The disc is copied']),
        ('checkmap :2', ['The map is good']),
        ('cat :2', where('$', disc='LowLevel') + [
            'Data       WR/      DiscTest   WR/      Docs       DL/      Hello      WR/',
            'ReadMe     WR/      Untyped    WR/']),
        ('backup 2 0 q', ['The disc is copied']),
        ('mount 0', []),
        # The disc is not changed between the two, and it asks because of that.
        (['backup 0 0', ' <Stop>', 'n<Stop>', '<Escape><Stop>'], [SWAP, SAME + 'N', SWAP, 'Escape'], 'backup 0 0'),
        (['backup 0 0', ' <Stop>', 'y<Stop>'], [SWAP, SAME + 'Y', 'The disc is copied'], 'backup 0 0'),
        ('checkmap :0', ['The map is good']),
    ], others, cmos={**camp.PROMPT, 144: 2, 135: 3})
    programs = compiled('fs')
    mkadfs.build(zero, {n: programs[n] for n in ('DiscTest', 'CoreFS')}, 'LowLevel', new=True)
    return res + session('a3000_4m', zero, 'filecore', CORE_CHECKS)

# Two hard discs with new maps of several zones, each with a damaged sector: of
# 256 bytes to a bit, and of 512.  The second has a file of more than 1 MB.
HUGE = bytes(i * i >> 9 & 255 for i in range(0x130000))
NEWMAP_CHECKS = [
    ('cat :4', where('$', disc='BootCamp', of='ADFS::Zones.') + [
        'Data       WR/      Docs       DL/      F68        WR/      Hello      WR/',
        'Many       DL/      ReadMe     WR/      Untyped    WR/']),
    ('checkmap :4', ['The map is good']),
    ('checkmap :5', ['The map is good']),
    ('drive 4', []),
    ('type Docs.Note', ['A note inside Docs.']),
    ('Hello', HELLO),
    ('copy :5.Huge Copied ~c~v', []),                   # between the two
    ('copy Many.F6* :5.* ~c~v', []),
    ('cdir In', []),
    ('copy Many In.Many ~cr~v', []),
    ('wipe Many.F1# ~cf~v', []),
    ('copy Copied In.Again ~c~v', []),
    ('delete Copied', []),
    ('rename In.Again Huge', []),
    ('checkmap', ['The map is good']),
    ('save Memory 3800000 +23456', []),                 # goes where files were
    ('copy Data :0.FromHard ~c~v', []),
    ('opt 4 3', []),
    ('nameDisc :4 Renamed', []),
    ('drive 5', []),
    # From less than 1 MB to more, in place
    ('save Grows 3800000 +FF000', []),
    (['BASIC', 'A%=OPENUP"Grows":PTR#A%=&7FFFF:BPUT#A%,1:PTR#A%=&1013FF:BPUT#A%,2:CLOSE#A%:QUIT'],
     ['BBC BASIC V for synthrom200', re.compile('Starting with .*'), re.compile('>A%=.*QUIT')]),
    ('delete F68', []),
    ('defect 5 200000', ['This place is marked already']),
    ('defect 5 300000', []),
    ('checkmap', ['The map is good']),
    ('dismount 4', []),
    ('dismount 5', []),
    ('cat :4.In', ['Dir. ADFS::Renamed.$.In  Option 03 (Exec)', 'CSD  ADFS::BootCamp.$',
                   'Lib. ADFS::BootCamp.$', 'URD  "Unset"', 'Many       D/']),
    ('checkmap :4', ['The map is good']),
    ('checkmap :5', ['The map is good']),
    ('compact :4', []),
    ('compact :5', []),
    ('checkmap :4', ['The map is good']),
    ('checkmap :5', ['The map is good']),
]
def newmap():
    """Hard discs with maps of several zones."""
    floppy, four, five = (f'{camp.OUT}/zones{n}.adf' for n in (0, 4, 5))
    mkadfs.build(floppy, {}, new=True)
    mkadfs.build(four, {'F68': MANY['F68'], 'Many': MANY}, 'Zones', 153, new=True, bits=15, shift=8, bad=[0x700, 0x3000])
    mkadfs.build(five, {'Huge': HUGE}, 'Second', 615, new=True, bits=13, shift=9, bad=[0x2000])
    res = session('a4401_4m', floppy, 'newmap', NEWMAP_CHECKS, [(4, four, 153), (5, five, 615)])
    d = [mkadfs.check_disc(f) for f in (floppy, four, five)]
    kept = [n for n in MANY if n[1] != '1']
    with open(camp.ROM, 'rb') as f:
        rom = f.read()
    grown = mkadfs.read_file(five, 'Grows')
    ok = (all(sound(x) for x in d) and len(d[2]['bad']) == 3 and d[1]['apart'] == d[2]['apart'] == 0
          and mkadfs.read_file(four, 'Huge') == mkadfs.read_file(five, 'Huge') == HUGE
          and d[1]['names']['$.Many'] == kept and d[1]['names']['$.In.Many'] == list(MANY)
          and all(mkadfs.read_file(four, 'Many.' + n) == MANY[n] for n in kept)
          and all(mkadfs.read_file(four, 'In.Many.' + n) == MANY[n] for n in MANY)
          and [n for n in d[2]['names']['$'] if n < 'G' and n > 'F'] == [f'F6{i}' for i in range(10) if i != 8]
          and mkadfs.read_file(four, 'Memory') == rom[:0x23456]
          and mkadfs.read_file(floppy, 'FromHard') == bytes(range(256)) * 4
          and len(grown) == 0x101400 and grown[:0x7FFFF] == rom[:0x7FFFF]
          and grown[0x7FFFF] == 1 and grown[0xFF000:] == bytes(0x23FF) + b'\2')
    out = [{**x, 'names': {k: len(v) for k, v in x['names'].items()}} for x in d]
    res.append(dict(cmd='discs with several zones', ok=ok, out=out))
    print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {out}')
    return res

def fonts():
    """Fonts as pixels in files, which programs make."""
    disc = f'{camp.OUT}/fonts.adf'
    files = basic_disc()
    mkadfs.build(disc, {'!Fonts': mkfont.build(True), **{n: files[n] for n in ('BSheet', 'BLook')}}, new=True)
    return session('a3000_4m', disc, 'fonts', [
        (['BASIC -quit BSheet', 'show BSheet$Result'], ['BSheet$Result : Sheets passed 29'], 'show BSheet$Result'),
        # The windows of the desktop come from changed copies of those in DeskFS.
        ('BASIC -quit BLook', ['Made']),
        ('set Wimp$Path ADFS::0.$.New.,DeskFS:', []),
        ('set BLook$Desk Yes', []),
        (['desktop BASIC -quit BLook', 'show BLook$Result'], ['BLook$Result : Looks passed 7'], 'show BLook$Result')])

def commands():
    """The commands of the other modules and the options of *Configure."""
    all_ = progs.build()
    mkadfs.build(ODISC, {**{n: all_[n] for n in ('Docs', 'Fault', 'SpriteFile') if n in all_}, 'Pics': (0xFF9, progs.sprite_file())})
    return (session('a3000_1m', ODISC, 'commands', COMMAND_CHECKS)
            + session('a3000_1m', ODISC, 'configure', CONFIGURE_CHECKS))

def system():
    """System calls, vectors, events and service calls, as OsTest sees them."""
    made = progs.build()
    mkadfs.build(YDISC, {'OsTest': compiled('fs')['OsTest'], **{n: made[n] for n in ('Docs', 'Fault') if n in made}})
    return session('a3000_1m', YDISC, 'system', SYSTEM_CHECKS)

def expansion_cards():
    """Expansion cards, their loaders, modules and interrupts; and a machine
    that has none."""
    made = compiled('fs')
    mkadfs.build(PDISC, {'PoTest': made['PoTest'], 'Words': (0xFFF, CARD_TEXT)})
    roms = cards.build(camp.OUT, made['CardLdr'][1], made['CardMod'][1])
    res = session('a3000_1m', PDISC, 'cards', CARD_CHECKS, roms=roms['usual'])
    res += session('a3000_4m', PDISC, 'oddcards', ODD_CARD_CHECKS, roms=roms['odd'])
    return res + session('a3000_1m', PDISC, 'nocards', NO_CARD_CHECKS)

# HostFS: the modules are in the extension ROM that comes with Arculator, and the
# files in its directory hostfs.
def host_where(path='', csd='', lib=''):
    d = 'HostFS::HostFS.$'
    return [f'Dir. {d}{path}  Option 02 (Run)', f'CSD  {d}{csd}', f'Lib. {d}{lib}', f'URD  {d}']
HOST_CHECKS = [
    ('modules', ROM_MODULES[1:] + [re.compile(rf' {len(MODULE_NAMES) + n} 018[0-9A-F]{{5}} [0-9A-F]{{8}}  {name}')
                               for n, name in enumerate(('RPCEmuHostFS', 'RPCEmuHostFSFiler'), 1)], None),
    ('hostfs', []),
    ('HfTest', ['Files of the host: 96 right, 0 wrong']),
    ('dir', []),
    ('lib', []),
    ('delete Saved', []),
    ('wipe Twin r~c~v', []),
    ('cat', host_where() + ['A name that is long/txt WR/             HfTest     WR/      Numbers    WR/',
                            'Sub        DWR/']),
    ('cat Sub', host_where('.Sub') + ['Deep       DWR/     Inner      WR/']),
    ('info Num*', [re.compile(r'Numbers     WR/     Data     \d\d:\d\d:\d\d \d\d-[A-Z][a-z]{2}-20\d\d   5120 bytes')]),
    ('type A#name#that#is#long/txt', ['Written on the host.', 'Two lines.']),
    ('showfree -fs hostfs hostfs', [re.compile(r'(Free|Used|Size) +\d+K')] * 3),
    # to and from a floppy disc, and programs on the host
    ('copy adfs:SwiTest Sub.* ~c~v', []),
    ('copy adfs:!App !App r~c~v', []),
    ('copy Sub Again r~c', ['File Sub.Inner copied as Again.Inner, 15 bytes',
                            'File Sub.SwiTest copied as Again.SwiTest, 308 bytes', '2 files copied, total 323 bytes']),
    ('copy Again.Inner Again.Early ~c', ['File Again.Inner copied as Again.Early, 15 bytes',
                                         '1 file copied, total 15 bytes']),
    ('delete Again.Inner', []),
    ('dir Sub', []),
    ('SwiTest one', ['==', '== SWI tests passed SwiTest one']),
    ('hostfs:$.!App', ['HostFS::HostFS.$.!App', '==', '== SWI tests passed HostFS::HostFS.$.!App.SwiTest three']),
    ('dir ^', []),
    ('settype Sub.Inner Data', []),
    ('rename Sub.Inner Sub.Renamed', []),
    ('set Lib$Path HostFS:$.Sub.', []),
    ('lib:SwiTest one', ['==', '== SWI tests passed lib:SwiTest one']),
    ('lib:nope', ['Unknown command']),
    ('echo<Lib$Path>Inner', ['HostFS:$.Sub.Inner']),
    ('run<Lib$Path>SwiTest two', ['==', '== SWI tests passed HostFS:$.Sub.SwiTest two']),
    ('dir<Lib$Path>^', []),
    ('dir $', []),
    ('settype Sub.Renamed FF7', []),
    ('lib:Renamed', ['In a directory']),
    ('settype Sub.Renamed Data', []),
    ('key1echo x', []),
    ('show key$1', ['Key$1 : echo x']),
    ('save Raw 8000 +20 1234 5678', []),
    ('spool Log', []),
    ('echo to the host', ['to the host']),
    ('spool', []),
    ('dir nope', ['File not found']),
    ('cat :other', ['Disc not found']),
    ('rmkill RPCEmuHostFS', []),
    ('info hostfs:Raw', ['File not found']),
    ('rmreinit RPCEmuHostFS', []),
    ('info hostfs:Raw', ['Raw         WR/     00005678 00001234                 32 bytes']),
    ('<Soft-reset><Stop>', [re.compile('.+')], None),
    ('info hostfs:Raw', ['Raw         WR/     00005678 00001234                 32 bytes']),
]
HOST = f'{camp.ARC}/hostfs'

def host_files():
    """What is in the directory of the host, as {name: bytes}"""
    return {os.path.relpath(os.path.join(at, n), HOST): open(os.path.join(at, n), 'rb').read()
            for at, _, names in os.walk(HOST) for n in names}

def hostfs():
    """Files of the host, as a filing system: typed commands, a program that makes
    the calls, and the desktop, where a file is dragged from window to window."""
    kept = HOST + '.kept'                       # what someone has there stays theirs
    if os.path.exists(HOST) and not os.path.exists(kept):
        os.rename(HOST, kept)
    try:
        return host_sessions()
    finally:
        if os.path.exists(kept):
            shutil.rmtree(HOST, ignore_errors=True)
            os.rename(kept, HOST)

def host_sessions():
    numbers = bytes(range(256)) * 20
    def fresh():
        shutil.rmtree(HOST, ignore_errors=True)
        os.makedirs(f'{HOST}/Sub/Deep')
        for name, data in {'A name that is long.txt': b'Written on the host.\nTwo lines.\n', 'Numbers,ffd': numbers,
                           'Sub/Inner': b'In a directory\n', 'HfTest,ff8': compiled('fs')['HfTest'][1]}.items():
            with open(f'{HOST}/{name}', 'wb') as f:
                f.write(data)
    made = fs_disc()
    mkadfs.build(YDISC, {n: made[n] for n in ('SwiTest', '!App')})
    fresh()
    res = session('a3000_1m', YDISC, 'hostfs', HOST_CHECKS, hostfs=True)
    got = host_files()
    want = ['!App/!Run,feb', 'A name that is long.txt', 'Again/Early', 'Again/SwiTest,ff8', 'HfTest,ff8', 'Log,ffd',
            'Numbers,ffd', 'Raw,5678-1234', 'Sub/Renamed,ffd', 'Sub/SwiTest,ff8']
    def add(what, ok, out):
        res.append(dict(cmd=what, ok=ok, out=out))
        print(f'{"PASS" if ok else "FAIL"}  {what}: {out}', flush=True)
    add('the files are on the host', set(want) <= set(got) and 'Sub/Inner' not in got
        and got['Numbers,ffd'] == numbers and got['Again/Early'] == b'In a directory\n'
        and got['Sub/SwiTest,ff8'] == made['SwiTest'] and b'to the host' in got['Log,ffd'], sorted(got))

    fresh()
    s = camp.Session('a3000_1m', tag='hostdesk', cmos={11: 0x10}, hostfs=True)
    def move(x, y):                             # Arculator adds up small movements
        for i in range(32):
            s._x('mousemove_relative', '--', *(str(v * (i + 1) // 32 - v * i // 32) for v in (x, y)))
            time.sleep(0.03)
        time.sleep(1)
    def go(x, y):                               # from the top left corner
        move(-1000, -1000); move(x, y)
    def click(n=1):
        for _ in range(n):
            s._x('mousedown', '1'); time.sleep(0.1); s._x('mouseup', '1'); time.sleep(0.1)
        time.sleep(4)
    try:
        s.boot(wait=25)
        click()                                 # Arculator takes the mouse
        go(80, 486); click()                # the icon HostFS: a window
        s.snap('root')
        go(327, 140); click(2)            # Sub in it: another one before it
        s.snap('sub')
        go(135, 166)                        # Numbers, below that
        s._x('mousedown', '1'); time.sleep(1.5)
        move(150, -56)
        s._x('mouseup', '1'); time.sleep(5)
        s.snap('copied')
    finally:
        s.close()
    got = host_files()
    add('a file dragged into another window of the desktop', got.get('Sub/Numbers,ffd') == numbers, sorted(got))
    return res

PARTS = dict(reading=reading, languages=languages, discs=discs, modes=modes, commands=commands,
             redirecting=redirecting, lowlevel=lowlevel, serial=serial, system=system, cards=expansion_cards,
             newmap=newmap, filecores=filecores, fonts=fonts, hostfs=hostfs)

def main():
    """All, or the parts that are named.  CI runs them on machines of their own."""
    parts = sys.argv[1:] or list(PARTS)
    if set(parts) - set(PARTS):
        sys.exit('usage: programs.py [' + '] ['.join(PARTS) + ']')
    res = sum((PARTS[p]() for p in parts), [])
    failed = any(not r['ok'] for r in res)
    camp.save('programs', res)
    print('PROGRAMS:', 'FAIL' if failed else 'PASS')
    return 1 if failed else 0

if __name__ == '__main__':
    sys.exit(main())
