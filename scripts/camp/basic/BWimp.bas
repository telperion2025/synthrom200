REM > BWimp : the window manager; run by *Desktop, leaves BWimp$Result
bad$="":ON ERROR PROCend("error "+STR$ERR+" "+REPORT$+" at "+STR$ERL)
DIM b% 1000,q% 256,t% 100
SYS "Wimp_Initialise",200,&4B534154,"BWimp" TO v%,me%
PROCn("version",v%,200)
SYS "Wimp_SlotSize",-1,-1 TO s%,n%,f%
PROCn("slot",s%,HIMEM-&8000)
SYS "Wimp_SlotSize",-1,256*1024 TO ,n2%:PROCn("next slot",n2%<=256*1024,TRUE)
SYS "Wimp_SlotSize",-1,n%
SYS "TaskManager_TaskNameFromHandle",me% TO a$:PROCs("name",a$,"BWimp")
REM a window with 3 icons, drawn by the window manager
w%=FNwindow(200,300,600,700,&FF000012,3)
PROCstate(w%):PROCn("closed",b%!32 AND 1<<16,0)
!b%=w%:b%!4=200:b%!8=300:b%!12=600:b%!16=700:b%!20=0:b%!24=0:b%!28=-1
SYS "Wimp_OpenWindow",,b%
PROCstate(w%):PROCn("open and on top",(b%!32>>>16) AND 3,3)
PROCn("width",b%!12-b%!4,400):PROCn("in front",b%!28,-1)
!b%=w%:SYS "Wimp_GetWindowOutline",,b%
PROCn("outline left",b%!4,198):PROCn("outline top",b%!16,740)
PROCidle
PROCn("work area colour",FNcolour(560,320),1)
PROCn("filled icon",FNcolour(230,686),11)
PROCn("title bar",FNcolour(290,732),2)
PROCn("background",FNcolour(100,300),4)
!b%=w%:b%!4=0:SYS "Wimp_GetIconState",,b%:PROCn("icon flags",b%!24,&B7000025)
!b%=w%:b%!4=0:b%!8=1<<21:b%!12=1<<21:SYS "Wimp_SetIconState",,b%
!b%=w%:b%!4=0:SYS "Wimp_GetIconState",,b%:PROCn("selected",b%!24,&B7200025)
PROCidle:PROCn("selected icon",FNcolour(230,686),7)
SYS "Wimp_WhichIcon",w%,b%,1<<21,1<<21:PROCn("which icon",!b%,0):PROCn("no more",b%!4,-1)
REM a second one over it, then away again
w2%=FNwindow(100,500,400,800,&84000012,0)
!b%=w2%:b%!4=100:b%!8=500:b%!12=400:b%!16=800:b%!20=0:b%!24=0:b%!28=-1
SYS "Wimp_OpenWindow",,b%
PROCidle:PROCn("covered",FNcolour(230,686),1)
PROCstate(w%):PROCn("behind",b%!28,w2%):PROCn("not on top",b%!32 AND 1<<17,0)
!b%=w2%:SYS "Wimp_CloseWindow",,b%
PROCidle:PROCn("drawn again",FNcolour(230,686),7)
!b%=w2%:SYS "Wimp_DeleteWindow",,b%
!b%=w2%:SYS "XWimp_GetWindowState",,b% TO ;F%:PROCn("gone",F% AND 1,1)
REM moving copies what can be seen
!b%=w%:b%!4=600:b%!8=300:b%!12=1000:b%!16=700:b%!20=0:b%!24=0:b%!28=-1
SYS "Wimp_OpenWindow",,b%:PROCidle
PROCn("moved",FNcolour(630,686),7):PROCn("not there",FNcolour(230,686),4)
REM the caret and typing
!b%=w%:SYS "Wimp_SetCaretPosition",w%,2,0,0,-1,1
SYS "Wimp_GetCaretPosition",,b%:PROCn("caret window",!b%,w%):PROCn("caret icon",b%!4,2)
PROCn("caret place",b%!20,1)
SYS "OS_Byte",138,0,ASC"x":SYS "OS_Byte",138,0,13
r%=FNwait(8):PROCn("key",r%,8):PROCn("RETURN",b%!24,13)
$t%=$t%:PROCs("typed",$t%,"axbc")
REM messages: to itself, and one for all that nobody answers
!q%=24:q%!12=0:q%!16=&12345:q%!20=99
SYS "Wimp_SendMessage",17,q%,me%
r%=FNwait(17):PROCn("message",b%!20,99):PROCn("sender",b%!4,me%)
!q%=24:q%!12=0:q%!16=&12346:q%!20=98
SYS "Wimp_SendMessage",18,q%,0
r%=FNwait(19):PROCn("came back",b%!20,98)
REM drawing by the task itself
!b%=w%:SYS "Wimp_CloseWindow",,b%
w3%=FNwindow(200,300,600,700,&84000002,0)
!b%=w3%:b%!4=200:b%!8=300:b%!12=600:b%!16=700:b%!20=100:b%!24=-50:b%!28=-1
SYS "Wimp_OpenWindow",,b%
r%=FNwait(1):PROCn("redraw",!b%,w3%)
SYS "Wimp_RedrawWindow",,b% TO m%:boxes%=0
WHILE m%
boxes%+=1:SYS "Wimp_SetColour",10
RECTANGLE FILL b%!4-b%!20+200,b%!16-b%!24-200,100,100
SYS "Wimp_GetRectangle",,b% TO m%
ENDWHILE
PROCn("boxes",boxes%,1):PROCn("scrolled",FNcolour(310,560),10)
PROCn("beside it",FNcolour(290,560),1)
!b%=w3%:b%!4=0:b%!8=-1000:b%!12=1000:b%!16=0
SYS "Wimp_UpdateWindow",,b% TO m%:PROCn("update",m%,1)
SYS "Wimp_GetRectangle",,b% TO m%:PROCn("all done",m%,0)
SYS "Wimp_BlockCopy",w3%,200,-200,300,-100,200,-400
PROCn("copied",FNcolour(310,360),10)
SYS "Wimp_ReadSysInfo",0 TO n%:PROCn("tasks",n%,3)
SYS "Wimp_SlotSize",-1,-1 TO ,,f%
SYS "Wimp_ClaimFreeMemory",1,1024 TO ,n%,a%:PROCn("claimed",n%,f%):PROCn("place",a%=0,f%<1024)
SYS "Wimp_ClaimFreeMemory",1,0 TO ,n%,a%:PROCn("claimed again",n%+a%,0)
SYS "Wimp_ClaimFreeMemory",0:SYS "Wimp_SlotSize",-1,-1 TO ,,n%:PROCn("given back",n%,f%)
SYS "Wimp_ClaimFreeMemory",1,&7FFFFFFF TO ,n%,a%:PROCn("too much",a%,0)
!b%=w3%:SYS "Wimp_DeleteWindow",,b%
PROCtemplates
PROCfonts
PROCsave
PROCend("")
END
DEFPROCn(n$,got%,want%):IF got%<>want% THEN bad$+=n$+"="+STR$~got%+" "
ENDPROC
DEFPROCs(n$,got$,want$):IF got$<>want$ THEN bad$+=n$+"="+got$+" "
ENDPROC
DEFPROCend(e$)
ON ERROR OFF
IF e$+bad$="" THEN e$="Windows passed"
SYS "OS_SetVarVal","BWimp$Result",e$+bad$,LEN(e$+bad$),0,0
REM the desktop ends too
!q%=20:q%!12=0:q%!16=0
SYS "Wimp_SendMessage",17,q%,0
SYS "Wimp_CloseDown",me%,&4B534154
END
REM a template file with one window: a title and an icon with text elsewhere
DEFPROCtemplates:LOCAL f%,h%,p%,e%,n%
DIM h% 300,p% 200:!h%=-1:h%!4=0:h%!8=0:h%!12=0
h%!16=44:h%!20=88+32+20:h%!24=1:$(h%+28)="main":h%!40=0
w%=h%+44:!w%=200:w%!4=300:w%!8=600:w%!12=700:w%!16=0:w%!20=0:w%!24=-1:w%!28=&84000012
w%!32=&01070207:w%!36=&000C0103:w%!40=0:w%!44=-1000:w%!48=1000:w%!52=0
w%!56=&119:w%!60=0:w%!64=1:w%!68=0:w%!72=120:w%!76=-1:w%!80=10:w%!84=1
w%!88=20:w%!92=-60:w%!96=200:w%!100=-8:w%!104=&07000125:w%!108=130:w%!112=-1:w%!116=10
$(w%+120)="Titled":$(w%+130)="Icon"
SYS "OS_File",10,"Templ",&FEC,,h%,h%+44+140
SYS "Wimp_OpenTemplate",,"Templ"
$p%="m*":SYS "Wimp_LoadTemplate",,0,0,0,-1,p%,0 TO ,n%,e%:PROCn("template size",n%,120):PROCn("its texts",e%,20)
$p%="m*":SYS "Wimp_LoadTemplate",,b%,p%+20,p%+100,-1,p%,0 TO ,,e%,,,,n%
PROCn("template found",n%<>0,TRUE):PROCs("its name",$p%,"main"):PROCn("texts used",e%-p%,40)
PROCs("title text",$(b%!72),"Titled"):PROCs("icon text",$(b%!108),"Icon")
SYS "Wimp_LoadTemplate",,b%,p%+20,p%+100,-1,p%,n% TO ,,,,,,n%:PROCn("no second one",n%,0)
SYS "Wimp_CloseTemplate":*Delete Templ
SYS "Wimp_CreateWindow",,b% TO w%:PROCn("made from it",w%<>0,TRUE)
!b%=w%:SYS "Wimp_DeleteWindow",,b%
ENDPROC
REM an icon with a font, also from a template
DEFPROCfonts:LOCAL h%,w%,p%,n%,f%,x%,x0%,x1%
*Set Font$Prefix ADFS::0.$.!Fonts
DIM h% 300,p% 270:!h%=44+140:h%!4=0:h%!8=0:h%!12=0
h%!16=44:h%!20=88+32+20:h%!24=1:$(h%+28)="fonts":h%!40=0
w%=h%+44:!w%=200:w%!4=300:w%!8=600:w%!12=700:w%!16=0:w%!20=0:w%!24=-1:w%!28=&84000012
w%!32=&01070207:w%!36=&000C0103:w%!40=0:w%!44=-1000:w%!48=1000:w%!52=0
w%!56=&119:w%!60=0:w%!64=1:w%!68=0:w%!72=120:w%!76=-1:w%!80=10:w%!84=1
w%!88=20:w%!92=-100:w%!96=300:w%!100=-20:w%!104=&0100F17D:w%!108=130:w%!112=-1:w%!116=10
$(w%+120)="Titled":$(w%+130)="Ill"
w%!140=24*16:w%!144=24*16:$(w%+148)="Plain.Medium"
SYS "OS_File",10,"Templ",&FEC,,h%,h%+44+140+48
SYS "Wimp_OpenTemplate",,"Templ":FORI%=0 TO 255:p%?I%=0:NEXT
$q%="f*":SYS "Wimp_LoadTemplate",,b%,q%+20,q%+100,p%,q%,0 TO ,,,,,,n%
PROCn("template with a font",n%<>0,TRUE):f%=b%?107:PROCn("counted",p%?f%,1)
SYS "Wimp_CloseTemplate":*Delete Templ
SYS "Font_ReadDefn",f%,b%+200 TO ,,x%:PROCn("its font",x%,384)
SYS "Wimp_CreateWindow",,b% TO w%
!b%=w%:b%!4=200:b%!8=300:b%!12=600:b%!16=700:b%!20=0:b%!24=0:b%!28=-1
SYS "Wimp_OpenWindow",,b%:PROCidle
REM three letters in the middle: black on the colour of the icon
FOR x%=230 TO 490 STEP 2
IF FNcolour(x%,644)=7 THEN x1%=x%:IF x0%=0 THEN x0%=x%
NEXT
PROCn("text in a font",x1%-x0%>30 AND x1%-x0%<42,TRUE):PROCn("in the middle",ABS(x0%+x1%-720)<8,TRUE)
SYS "Wimp_SetCaretPosition",w%,0,0,0,-1,1:SYS "Wimp_GetCaretPosition",,q%
PROCn("caret in it",q%!8>130 AND q%!8<160,TRUE):PROCn("caret height",q%!16>50 AND q%!16<90,TRUE)
SYS "Wimp_SetFontColours",,0,7:SYS "Font_CurrentFont" TO ,x%,x0%,x1%
PROCn("shades",x%*10000+x0%*100+x1%,106)
!b%=w%:SYS "Wimp_DeleteWindow",,b%:SYS "Font_LoseFont",f%
ENDPROC
REM saves a file by handing it to the filer
DEFPROCsave:LOCAL w%,f%,T%
w%=FNwindow(200,100,600,250,&FF000012,0)
PROCstate(w%):b%!28=-1:SYS "Wimp_OpenWindow",,b%
*Filer_OpenDir adfs::0.$.Docs
T%=TIME+1000:REPEAT:SYS "Wimp_Poll",0,b% TO r%:PROCstate(w%):f%=b%!28:UNTIL f%<>-1 OR TIME>T%
PROCn("directory window",f%<>-1,TRUE):IF f%=-1 THEN ENDPROC
!q%=64:q%!12=0:q%!16=1:q%!20=f%:q%!24=-1:q%!28=300:q%!32=300:q%!36=5:q%!40=&FFF:$(q%+44)="Saved"
SYS "Wimp_SendMessage",17,q%,f%,-1
r%=FNmessage(2):PROCn("place to save",r%,TRUE):IF r%=0 THEN ENDPROC
f$=FNzero(b%+44):PROCs("its path",f$,"adfs::0.$.Docs.Saved")
SYS "OS_File",10,f$,&FFF,,b%,b%+5
T%=b%!4:q%!12=b%!8:q%!16=3:q%!40=&FFF:$(q%+44)=f$+CHR$0
SYS "Wimp_SendMessage",18,q%,T%
PROCn("file taken",FNmessage(4),TRUE)
OSCLI "Delete "+f$
*Filer_CloseDir adfs::0.$.Docs
!b%=w%:SYS "Wimp_DeleteWindow",,b%
ENDPROC
DEFFNmessage(m%):LOCAL r%,T%
T%=TIME+500:REPEAT:SYS "Wimp_Poll",0,b% TO r%:UNTIL (r%=17 OR r%=18) AND b%!16=m% OR TIME>T%
=(r%=17 OR r%=18) AND b%!16=m%
DEFFNzero(p%):LOCAL a$:WHILE ?p%>31:a$+=CHR$?p%:p%+=1:ENDWHILE:=a$
DEFPROCstate(w%):!b%=w%:SYS "Wimp_GetWindowState",,b%:ENDPROC
DEFFNcolour(x%,y%)=POINT(x%,y%)
REM until there is nothing more to do
DEFPROCidle:LOCAL r%
FOR I%=1 TO 3:REPEAT:SYS "Wimp_Poll",0,b% TO r%:UNTIL r%=0:NEXT:ENDPROC
DEFFNwait(e%):LOCAL r%,T%
T%=TIME+500:REPEAT:SYS "Wimp_Poll",0,b% TO r%:UNTIL r%=e% OR TIME>T%:=r%
DEFFNwindow(x0%,y0%,x1%,y1%,f%,n%):LOCAL h%
!b%=x0%:b%!4=y0%:b%!8=x1%:b%!12=y1%:b%!16=0:b%!20=0:b%!24=-1:b%!28=f%
b%!32=&01070207:b%!36=&000C0103:b%!40=0:b%!44=-1000:b%!48=1000:b%!52=0
b%!56=&19:b%!60=0:b%!64=0:b%!68=0:$(b%+72)="Test":b%!84=n%
$t%="abc":I%=b%+88
!I%=20:I%!4=-60:I%!8=200:I%!12=-8:I%!16=&B7000025:$(I%+20)="One":I%+=32
!I%=20:I%!4=-160:I%!8=88:I%!12=-90:I%!16=&3002:$(I%+20)="directory":I%+=32
!I%=20:I%!4=-240:I%!8=300:I%!12=-180:I%!16=&0700F125:I%!20=t%:I%!24=-1:I%!28=20
SYS "Wimp_CreateWindow",,b% TO h%:=h%
