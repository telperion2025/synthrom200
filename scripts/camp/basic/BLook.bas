REM > BLook : changes copies of the templates of DeskFS, then runs in the desktop,
REM which uses them, and looks at its windows; leaves BLook$Result
bad$="":ok%=0:me%=0:DIM b% 2048,t% 2048
ON ERROR bad$=LEFT$(bad$,99)+"error "+STR$ERR+" "+REPORT$+" at "+STR$ERL:PROCend
SYS "XOS_ReadVarVal","BLook$Desk",b%,20,0,0 TO ;F%:IF F% AND 1 THEN PROCmake:PRINT "Made":END
SYS "Wimp_Initialise",200,&4B534154,"BLook" TO v%,me%
*Filer_OpenDir ADFS::0.$.New
T%=TIME+300:REPEAT:SYS "Wimp_Poll",0,b% TO r%:UNTIL TIME>T%
REM all windows are blocks in the module area: size, used, next; their work areas' colours
p%=&1840000:REPEAT
!b%=p%+12:SYS "XWimp_GetWindowInfo",,b% TO ;F%
IF (F% AND 1)=0 THEN PROClook
p%=p%!8:UNTIL p%=0
PROCn("windows",ok%,3):PROCn("directory",dir%,1):PROCn("tasks",tasks%,1):PROCn("save",save%,1)
PROCend
DEFPROCmake
*CDir New
*CDir New.Templates
RESTORE:FOR i%=1 TO 3:READ f$,c%
OSCLI "Load DeskFS:Templates."+f$+" "+STR$~t%:SYS "OS_File",5,"DeskFS:Templates."+f$ TO ,,,,n%
w%=t%+t%!16:w%?35=c%:IF f$="Palette" THEN $(w%+184)="Keep as":w%!(88+20)=&736559
SYS "OS_File",10,"New.Templates."+f$,&FEC,,t%,t%+n%:NEXT
ENDPROC
DATA Filer,5,Switcher,6,Palette,4
DEFPROClook
IF b%?39=5 THEN ok%+=1:dir%+=1
IF b%?39=6 THEN ok%+=1:tasks%-=FNzero(b%+76)="Tasks"
IF b%?39=4 AND b%!88=3 THEN ok%+=1:save%-=FNzero(b%!76)="Keep as" AND FNzero(b%+92+20)="Yes" AND FNzero(b%!(92+32+20))="Palette"
ENDPROC
DEFFNzero(p%):LOCAL a$:WHILE ?p%>31:a$+=CHR$?p%:p%+=1:ENDWHILE:=a$
DEFPROCn(n$,got%,want%):IF got%<>want% THEN bad$+=n$+"="+STR$got%+" " ELSE ok%+=1
ENDPROC
DEFPROCend:ON ERROR OFF
IF me%=0 THEN PRINT bad$:END
IF bad$="" THEN bad$="Looks passed "+STR$ok%
SYS "OS_SetVarVal","BLook$Result",bad$,LEN(bad$),0,0
!b%=20:b%!12=0:b%!16=0:SYS "Wimp_SendMessage",17,b%,0
SYS "Wimp_CloseDown",me%,&4B534154:END
