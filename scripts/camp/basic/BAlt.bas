REM > BAlt : characters 128 to 255, and what Alt types into an icon
bad$="":ON ERROR PROCend("error "+STR$ERR+" "+REPORT$+" at "+STR$ERL)
DIM b% 1000,t% 100,s% 2047
REM all have shapes, and *FX 20 brings them back
n%=0:FOR I%=128 TO 255:?b%=I%:SYS "OS_Word",10,b%
s%!(I%*8)=b%!1:s%!(I%*8+4)=b%!5:IF b%!1=0 AND b%!5=0 THEN n%+=1
NEXT:IF n%<>1 THEN bad$+=STR$n%+" without a shape "
VDU 23,233,1,2,3,4,5,6,7,8:?b%=233:SYS "OS_Word",10,b%
IF b%!1<>&4030201 THEN bad$+="not defined "
*FX 20
FOR I%=128 TO 255:?b%=I%:SYS "OS_Word",10,b%
IF s%!(I%*8)<>b%!1 OR s%!(I%*8+4)<>b%!5 THEN bad$+=STR$I%+" is not back "
NEXT
PRINT CHR$233;:VDU 8:SYS "OS_Byte",135 TO ,c%
IF c%<>233 THEN bad$+="read "+STR$c%+" "
VDU 9
REM a window with an icon to type into
SYS "Wimp_Initialise",200,&4B534154,"BAlt" TO v%,me%
!b%=200:b%!4=300:b%!8=900:b%!12=700:b%!16=0:b%!20=0:b%!24=-1:b%!28=&84000012
b%!32=&01070207:b%!36=&00020103:b%!40=0:b%!44=-400:b%!48=700:b%!52=0
b%!56=0:b%!60=&3000:b%!64=0:b%!68=0:$(b%+72)="":b%!84=1
b%!88=20:b%!92=-100:b%!96=680:b%!100=-40:b%!104=&0700F13D
b%!108=t%:b%!112=-1:b%!116=40:$t%=""
SYS "Wimp_CreateWindow",,b% TO w%
!b%=w%:b%!4=200:b%!8=300:b%!12=900:b%!16=700:b%!20=0:b%!24=0:b%!28=-1
SYS "Wimp_OpenWindow",,b%
SYS "Wimp_SetCaretPosition",w%,0,0,0,-1,0
k$="":REPEAT:SYS "Wimp_Poll",1,b% TO r%
CASE r% OF
WHEN 1:SYS "Wimp_RedrawWindow",,b% TO m%:WHILE m%:SYS "Wimp_GetRectangle",,b% TO m%:ENDWHILE
WHEN 2:SYS "Wimp_OpenWindow",,b%
WHEN 8:k$+=STR$~(b%!24)+" "
ENDCASE
UNTIL RIGHT$(k$,2)="D "
a$="":FOR I%=1 TO LEN$t%:a$+=STR$~ASCMID$($t%,I%)+" ":NEXT
SYS "Wimp_CloseDown"
IF a$<>"61 C9 C0 8C 94 CF 62 " THEN bad$+="typed "+a$
IF k$<>"181 D " THEN bad$+="keys "+k$
PROCend(bad$)
DEF PROCend(a$):IF a$="" THEN a$="Alt passed"
SYS "OS_SetVarVal","BAlt$Result",a$,LEN a$,0,4
MODE 0:END
ENDPROC
