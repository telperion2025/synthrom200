REM > BReal : what real programs do; leaves BReal$Result
bad$="":ok%=0:DIM code% 400,q% 100,v% 100
ON ERROR PRINT REPORT$;" at ";ERL:END
REM a function that assembles, used as a statement, and labels after odd bytes
FOR pass%=0 TO 2 STEP 2
P%=code%
[OPT pass%
FNput(3)
EQUB 7
.odd
FNput(1)
.odd2 MOV R0,R0
.end
]
NEXT
PROCn("by a function",code%!8,&E2800001):PROCn("in the middle",code%?12,7)
PROCn("its place",odd,code%+13):PROCn("aligned",code%!16,&E2800001)
PROCn("the next",odd2,code%+20):PROCn("its end",end,code%+24)
REM parameters that are not variables
v%!4=5:$(v%+24)="old":PROCset(8,"text"):PROCn("as before",v%!4,5):PROCn("text",$(v%+24)="old",TRUE)
PROCback:PROCn("back",v%!4,5)
PROCn("levels",FNdeep(150),150)
REM *Obey does its lines at once
F%=OPENOUT("RealOb"):BPUT#F%,"Set Real$One <Obey$Dir>":BPUT#F%,"Set Real$Two %0":CLOSE#F%
*Obey RealOb arg
PROCn("obeyed",FNvar("Real$Two")="arg",TRUE):PROCn("its directory",RIGHT$(FNvar("Real$One"),1)="$",TRUE)
F%=OPENOUT("RealOb"):BPUT#F%,"Set Real$One before":BPUT#F%,"NoSuchThing":BPUT#F%,"Set Real$One after":CLOSE#F%
SYS "XOS_CLI","Obey RealOb" TO E%;F%:PROCn("its error",F% AND 1,1):PROCn("no further",FNvar("Real$One")="before",TRUE)
REM names with variables
*Set Real$Name RealOb
SYS "OS_File",5,"<Real$Name>" TO T%:PROCn("a name",T%,1)
F%=OPENIN("<Real$Name>"):PROCn("opened",F%<>0,TRUE):CLOSE#F%
REM a transient program
FOR pass%=0 TO 2 STEP 2:P%=code%:[OPT pass%:MOV R4,R14:ADR R0,set:SWI "OS_CLI":MOV PC,R4:.set EQUS "Set Real$Three gone":EQUB 0:ALIGN:]:NEXT
SYS "OS_File",10,"RealTr",&FFC,,code%,P%
*RealTr
PROCn("transient",FNvar("Real$Three")="gone",TRUE):PROCn("not over me",ok%>10,TRUE)
REM registers and errors
SYS "OS_Byte",129,-256,255,77 TO a%,,,b%:PROCn("OS_Byte keeps r0",a%,129):PROCn("and r3",b%,77)
SYS "OS_ReadMonotonicTime",0,1,2,3 TO ,a%,b%,c%:PROCn("the clock keeps r1 to r3",a%*100+b%*10+c%,123)
SYS "XOS_FSControl",99 TO E%;F%:PROCn("FSControl",!E%,&401)
SYS "XOS_CLI","RMEnsure UtilityModule Set Real$One no" TO ;F%:PROCn("RMEnsure without a version",F% AND 1,0)
PROCn("is there",FNvar("Real$One")="before",TRUE)
REM the areas of memory, in the desktop
HIMEM=PAGE+150*1024
SYS "Wimp_Initialise",200,&4B534154,"BReal"
SYS "Wimp_SlotSize",HIMEM-&8000,-1
SYS "OS_ReadMemMapInfo" TO p%
s%=FNarea(2):PROCn("the screen",s%,FNscreen):SYS "OS_ReadDynamicArea",2 TO a%:PROCn("where",a%,(1<<25)-s%):PROCn("&164",!&164,a%):PROCn("&10C0",!&10C0,a%)
SYS "OS_ChangeDynamicArea",2,-2*p% TO ,m%:PROCn("smaller",m%,2*p%):PROCn("so much",FNarea(2),s%-2*p%):PROCn("known",FNscreen,s%-2*p%)
MODE 0:PRINT TAB(0,31)"Q";:PROCn("still shows",FNchar,ASC"Q")
SYS "OS_ChangeDynamicArea",2,2*p% TO ,m%:PROCn("larger",m%,2*p%):PROCn("all",FNarea(2),s%):PROCn("kept",FNchar,ASC"Q")
SYS "XOS_ChangeDynamicArea",2,-1E6:PROCn("no less than the mode",FNarea(2),(20479 DIV p%+1)*p%)
SYS "XOS_ChangeDynamicArea",2,s%-FNarea(2):PROCn("again",FNarea(2),s%)
h%=FNarea(1)
SYS "OS_ChangeDynamicArea",1,p%:PROCn("modules",FNarea(1),h%+p%):SYS "OS_ChangeDynamicArea",1,-p%:PROCn("and less",FNarea(1),h%)
SYS "OS_Module",6,,,h%-8192 TO ,,a%:PROCn("grows by itself",FNarea(1)>h%,TRUE)
FOR I%=0 TO h%-8196 STEP 64:a%!I%=I%:NEXT:PROCn("is memory",a%!4096,4096):SYS "OS_Module",7,,a%
SYS "XOS_ChangeDynamicArea",1,h%-FNarea(1):PROCn("as it was",FNarea(1),h%)
s%=FNarea(3):SYS "OS_ChangeDynamicArea",3,p% TO ,m%:PROCn("sprites",FNarea(3),s%+p%):PROCn("by",m%,p%)
SYS "OS_SpriteOp",8 TO ,,a%,b%:PROCn("known to sprites",a%,s%+p%):PROCn("none yet",b%,0)
SYS "OS_ChangeDynamicArea",3,-p%:PROCn("as before",FNarea(3),s%)
link=14:score=5
FOR pass%=0 TO 2 STEP 2:P%=code%:[OPTpass%:STMFDR13!,{link}:STMFD (13)!,{link}:MOVscore,#6:ADDSR0,score,#1:BLsub:BLTsub:LDMFD(13)!,{link}:LDMFDR13!,{PC}:.sub ADDR0,R0,#10:movpc,link:]:NEXT
PROCn("no spaces",USR code%,17)
DIM most% HIMEM-END-4000:PROCn("nearly all",most%+HIMEM-END-4000<HIMEM,TRUE)
FOR pass%=0 TO 2 STEP 2:P%=code%:[OPT pass%:MOV R0,#1:CMP R0,R0:B after:EQUB 0:EQUB 0:EQUB &80:.after MOV PC,R14:]:NEXT
PROCn("branch",USR code%,1)
P%=code%:[OPT 2:EQUB 1:.odd MOV R0,#7:EQUB 2:EQUD 3:]
PROCn("aligned",code%!4,&E3A00007):PROCn("odd",odd,code%+1):PROCn("data",code%!9,3):PROCn("end",P%,code%+13)
SYS "Wimp_GetPointerInfo",,q%:s%=FNarea(2):SYS "OS_ChangeDynamicArea",2,-p%:PROCn("smaller with windows",FNarea(2),s%-p%)
SYS "OS_ChangeDynamicArea",2,p%:PROCn("larger with windows",FNarea(2),s%)
SYS "Wimp_CloseDown"
FOR pass%=0 TO 2 STEP 2:P%=code%:[OPT pass%:STMFD 13!,{0-3,14}:MOV R3,#5:LDMFD 13!,{0-3,15}:.bytev:STMFD R13!,{R3,R10,R11,R12,R14}
LDR R3,before:ADD R3,R3,#1:STR R3,before:STMFD R13!,{R15}:ADD R12,R13,#8:LDMIA R12,{R10,R11,R12,R15}:MOV R0,R0:LDR R12,after:ADD R12,R12,#1:STR R12,after:LDMFD R13!,{R3,R10,R11,R12,R14,R15}
.before EQUD 0:.after EQUD 0:.player EQUD fill:EQUD fix:EQUD fix:.fill LDR R0,fills:ADD R0,R0,#1:STR R0,fills:LDMFD R13!,{PC}^:.fix MOVS PC,R14:.fills EQUD 0:]:NEXT
PROCn("list",!code%,&E92D400F)
SYS "OS_Claim",6,bytev,0:SYS "OS_Claim",6,bytev,4:x%=POS:VDU 32,32:PROCn("rest of a vector",POS-x%,2):PROCn("passed on",!before>1 AND !before=!after,TRUE)
SYS "OS_Release",6,bytev,0:SYS "OS_Release",6,bytev,4
SYS "Sound_Configure",0,0,0,player,0 TO ,,,x%:T%=TIME:REPEAT UNTIL TIME>T%+20:SYS "Sound_Configure",0,0,0,x%,0:PROCn("sound handler",!fills>1,TRUE)
SYS "OS_Module",18,"SoundDMA" TO ,,,,x%:PROCn("sound buffer",x%!12>=&1F06000 AND x%!12<&1F08000 AND x%?19<4,TRUE)
PROCn("chosen",FNor("")="none",TRUE):PROCn("and else",FNor("x")="x",TRUE)
*Set 3$Real abc
SYS "OS_GSTrans","<3$Real>d",q%,99 TO ,,l%:q%?l%=13:PROCn("digit first",$q%="abcd",TRUE):*Unset 3$Real
SYS "OS_File",10,"RealLd",&FFD,,code%,code%+64
OSCLI"Load""RealLd"" "+STR$~q%:PROCn("load in quotes",!q%,!code%)
!v%=148:v%!4=-1:SYS "OS_ReadVduVariables",v%,v%+8:x%=v%!8:OSCLI"Load RealLd "+STR$~x%:PROCn("load to the screen",x%!4,code%!4):CLS
SYS "OS_Find",1,"RealLd" TO x%:PROCn("find 1",BGET#x%,?code%):CLOSE#x%:*Delete RealLd
*RMReInit WaveSynth
x%=END:END=END+20000:PROCn("END=",HIMEM-x%>=20000,TRUE)
*Delete RealOb
*Delete RealTr
IF bad$="" THEN bad$="Real programs passed "+STR$ok%
SYS "OS_SetVarVal","BReal$Result",bad$,LENbad$,0,0
END
DEFFNor(a$):IFa$="" ="none" ELSE =a$
DEFFNput(n%):LOCAL I%:FOR I%=1 TO n%
[OPT pass%
ADD R0,R0,#1
]
NEXT:=0
DEFPROCset(v%!4,$(v%+24)):PROCn("inside",v%!4,8):PROCn("its text",$(v%+24)="text",TRUE):ENDPROC
DEFPROCback:v%!4=5:PROCin(9):ENDPROC
DEFPROCin(v%!4):PROCn("local",v%!4,9):ENDPROC
DEFFNdeep(n%):IF n%=0 THEN =0 ELSE =1+FNdeep(n%-1)
DEFFNvar(n$):LOCAL e%,l%:SYS "XOS_ReadVarVal",n$,q%,99,0,0 TO ,,l%;e%:IF e% AND 1 THEN =""
q%?l%=13:=$q%
DEFFNarea(n%):LOCAL s%:SYS "OS_ReadDynamicArea",n% TO ,s%:=s%
DEFFNscreen:LOCAL s%:SYS "OS_ReadSysInfo",0 TO s%:=s%
DEFFNchar:LOCAL c%:PRINT TAB(0,31);:SYS "OS_Byte",135 TO ,c%:=c%
DEFPROCn(n$,got%,want%):IF got%<>want% THEN bad$+=n$+"="+STR$got%+"  " ELSE ok%+=1
ENDPROC
