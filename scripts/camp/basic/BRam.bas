REM > BRam : the RAM disc, from none to one and back; leaves BRam$Result
bad$="":ok%=0:DIM b% 300
ON ERROR PRINT REPORT$;" at ";ERL:END
PROCsize("none yet",0)
SYS "XOS_ChangeDynamicArea",5,8192 TO ;F%:PROCn("a program is in the way",F% AND 1,1)
SYS "XOS_CLI","RAM" TO ;F%:PROCn("no *RAM",F% AND 1,1)
PROCn("no file",FNinfo("ram:Test"),0)
REM In the desktop there can be free memory.
HIMEM=PAGE+150*1024
SYS "Wimp_Initialise",200,&4B534154,"BRam"
SYS "Wimp_SlotSize",HIMEM-&8000,-1
SYS "OS_ReadMemMapInfo" TO p%
SYS "OS_ChangeDynamicArea",5,1 TO ,m%:PROCn("one page",m%,p%):PROCsize("its size",p%)
SYS "OS_ChangeDynamicArea",5,96*1024-p% TO ,m%:PROCn("more",m%,96*1024-p%):PROCsize("all",96*1024)
SYS "OS_ReadDynamicArea",5 TO a%,s%:PROCn("address",a%,1<<24):PROCn("area",s%,96*1024)
SYS "XOS_ChangeDynamicArea",6,8192 TO ;F%:PROCn("no such area",F% AND 1,1)
REM files
SYS "OS_Args",0,0 TO n%:PROCn("on a disc",n%,8)
F%=OPENOUT("RAM::RamDisc0.$.Test"):FOR I%=1 TO 5000:BPUT#F%,I%:NEXT:CLOSE#F%
PROCn("written",FNinfo("ram:Test"),1):PROCn("by its drive",FNinfo("ram::0.$.Test"),1)
PROCn("not here",FNinfo("Test"),0):PROCn("no such disc",FNinfo("ram::1.$.Test"),0)
F%=OPENIN("ram:$.Test"):PROCn("length",EXT#F%,5000):PTR#F%=4000
PROCn("read",BGET#F%,4001 AND 255):CLOSE#F%
*CDir ram:Dir
*Copy ram:Test ram:Dir.Two ~C~V
*Ram
SYS "OS_Args",0,0 TO n%:PROCn("on the RAM disc",n%,23)
PROCn("current",FNinfo("Dir.Two"),1):PROCn("drive 0",FNinfo(":0.$.Test"),1)
*Dir Dir
PROCn("in Dir",FNinfo("Two"),1):PROCn("the other disc",FNinfo("adfs:BRam"),1)
*Adfs
PROCn("back again",FNinfo("BRam"),1):PROCn("stays in Dir",FNinfo("RAM:Two"),1)
*Ram
PROCn("and here",FNinfo("Two"),1)
*Copy adfs:BRam Three ~C~V
SYS "OS_File",5,"adfs:BRam" TO ,,,,l%:SYS "OS_File",5,"Three" TO ,,,,m%:PROCn("a copy",m%,l%)
*Rename Three $.Three
PROCn("renamed",FNinfo("^.Three"),1)
SYS "XOS_File",10,"Large",&FFF,,&8000,&8000+99*1024 TO ;F%:PROCn("full",F% AND 1,1)
REM smaller, as far as the files let it
SYS "XOS_ChangeDynamicArea",5,-1E6 TO ,m%;F%:PROCn("files stay",F% AND 1,1):PROCn("some moved",m%>=p%,TRUE)
PROCn("still there",FNinfo("$.Three"),1)
SYS "OS_ChangeDynamicArea",5,p%:PROCn("after more",FNinfo("Two"),1)
*Dir $
*Wipe * ~CR~V
PROCn("wiped",FNinfo("Test"),0)
SYS "XOS_ChangeDynamicArea",5,-1E6:PROCsize("gone",0)
PROCn("on the disc again",FNinfo("BRam"),1)
SYS "Wimp_CloseDown"
IF bad$="" THEN bad$="RAM disc passed "+STR$ok%
SYS "OS_SetVarVal","BRam$Result",bad$,LENbad$,0,0
END
DEFFNinfo(n$):LOCAL T%:SYS "XOS_File",5,n$ TO T%;F%:IF F% AND 1 THEN =0
=T%
DEFPROCsize(n$,s%):LOCAL a%,z%:SYS "OS_ReadRAMFsLimits" TO a%,z%:PROCn(n$,z%-a%,s%):ENDPROC
DEFPROCn(n$,got%,want%):IF got%<>want% THEN bad$+=n$+"="+STR$got%+"  " ELSE ok%+=1
ENDPROC
