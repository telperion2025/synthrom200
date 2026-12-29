REM > BDesk : the filer, the palette utility and the task manager, with a mouse
REM that moves as the lines of DATA say; run by *Desktop -File, leaves BDesk$Result
bad$="":ok%=0:mouse%=FALSE:DIM b% 256,c% 100
ON ERROR bad$=LEFT$(bad$,99)+"error "+STR$ERR+" "+REPORT$+" at "+STR$ERL:PROCend
FOR p%=0 TO 2 STEP 2:P%=c%:[OPT p%
LDR R3,time:LDR R0,x:LDR R1,y:LDR R2,k:LDMFD R13!,{PC}
.time DCD 0
.x DCD 640
.y DCD 500
.k DCD 0
]:NEXT
SYS "OS_Module",6,,,100 TO ,,m%
FOR i%=0 TO 96 STEP 4:m%!i%=c%!i%:NEXT
x%=m%+x-c%:y%=m%+y-c%:k%=m%+k-c%
HIMEM=&8000+192*1024:SYS "Wimp_SlotSize",192*1024,-1
SYS "Wimp_Initialise",200,&4B534154,"BDesk" TO v%,me%
SYS "OS_Claim",&1A,m%,0:mouse%=TRUE
t%=TIME+100:up%=FALSE:last%=FALSE
REPEAT
SYS "Wimp_Poll",0,b% TO r%
IF r%=0 IF TIME>t% PROCstep
UNTIL last%
PROCchecks:PROCend
REM M x y: there, C n: a click, D n and U: down and up, W n: waits, X: a command
DEFPROCstep
IF up% THEN !k%=0:up%=FALSE:t%=TIME+25:ENDPROC
READ a$:p$=MID$(a$,3):t%=TIME+15
CASE LEFT$(a$,1) OF
WHEN "M":!x%=VAL(p$):!y%=VAL(MID$(p$,INSTR(p$," ")+1))
WHEN "C":!k%=VAL(p$):up%=TRUE:t%=TIME+6
WHEN "D":!k%=VAL(p$)
WHEN "U":!k%=0
WHEN "W":t%=TIME+VAL(p$)
WHEN "X":OSCLI p$
WHEN "E":last%=TRUE
ENDCASE
ENDPROC
REM the directory with the files is over that where one goes to
DATA X Filer_OpenDir ADFS::0.$.Desk.Dir,W 200,X Filer_OpenDir ADFS::0.$.Desk,W 200
REM Delete, of the menu for the fourth file
DATA M 800 796,C 2,W 40,M 900 750,W 20,M 1032 750,W 40,M 1100 650,C 4,W 200
REM Access for the first: Locked, and Update
DATA M 224 796,C 2,W 40,M 350 750,W 20,M 456 750,W 40,M 560 606,W 20,M 648 606,W 40
DATA M 686 596,C 4,W 20,M 792 348,C 4,W 200
REM the second is copied
DATA M 416 796,D 4,W 40,M 300 860,W 20,M 100 880,W 20,U,W 200
REM less red in colour 5, and the colours are saved
DATA M 1140 78,C 4,W 50,M 970 440,C 4,W 30,M 1060 628,D 4,W 20,M 800 628,W 20,U,W 20
DATA M 1140 78,C 2,W 30,M 1030 160,W 20,M 1266 160,W 40
DATA M 1144 130,D 4,W 50,M 900 600,W 20,M 860 800,W 20,U,W 300
REM Invert, and the usual ones
DATA M 1140 78,C 2,W 30,M 1030 204,C 4,W 60,M 1140 78,C 2,W 30,M 1030 116,C 4,W 60
REM the bar for the next task
DATA M 1220 78,C 4,W 100,M 560 800,D 4,W 30,M 700 800,W 50,U,W 50,E
DEFPROCchecks
PROCn("deleted",FNfile("Gone"),0)
PROCn("there",FNfile("Alpha"),1):PROCn("locked",b%!16 AND 8,8)
PROCn("copied",FNfile("Dir.Beta"),1):PROCn("its size",b%!12,3000)
PROCn("saved",FNfile("Palette"),1):PROCn("its type",b%!4>>>8,&FFFFED):PROCn("its length",b%!12,120)
SYS "OS_File",16,"ADFS::0.$.Desk.Palette",b%,0
PROCn("VDU 19",b%?30,19):PROCn("colour",b%?31,5)
PROCn("red",b%?33,&22):PROCn("green",b%?34,&55):PROCn("border",b%?98,24)
SYS "Wimp_ReadPalette",,b%:PROCn("white again",!b% AND &FFFFFF00,&FFFFFF00)
PROCn("colour 5 again",b%!20 AND &FFFFFF00,&55555500)
SYS "Wimp_SlotSize",-1,-1 TO ,n%:PROCn("next",n%,336*1024)
SYS "OS_ReadVarVal","BDesk$File",b%,20,0,0 TO ,,n%:PROCn("the line before",n%,3)
ENDPROC
DEFFNfile(n$):LOCAL t%:SYS "OS_File",5,"ADFS::0.$.Desk."+n$ TO t%,,b%!4,b%!8,b%!12,b%!16:=t%
DEFPROCn(n$,got%,want%):IF got%<>want% THEN bad$+=n$+"="+STR$got%+" " ELSE ok%+=1
ENDPROC
DEFPROCend:ON ERROR OFF
IF mouse% THEN SYS "OS_Release",&1A,m%,0
IF bad$="" THEN bad$="Desktop passed "+STR$ok%
SYS "OS_SetVarVal","BDesk$Result",bad$,LEN(bad$),0,0
!b%=20:b%!12=0:b%!16=0:SYS "Wimp_SendMessage",17,b%,0
SYS "Wimp_CloseDown",me%,&4B534154:END
