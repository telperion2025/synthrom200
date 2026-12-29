REM > BScreen : teletext, the cursor and scrolling codes of VDU 23
bad$="":ok%=0:DIM q% 32,v% 32
ON ERROR bad$=LEFT$(bad$,99)+"error "+STR$ERR+" "+REPORT$+" at "+STR$ERL:PROCend
MODE 7:!q%=148:q%!4=6:q%!8=-1:SYS "OS_ReadVduVariables",q%,v%:s%=!v%:l%=v%!4
PRINT CHR$129;"R";CHR$130;"G";CHR$132;CHR$157;CHR$131;"Y";CHR$156;"B"
PRINT CHR$141;"D":PRINT CHR$141;"D"
PRINT CHR$145;CHR$255;CHR$152;CHR$255
PROCn("red",FNc(1,0),3):PROCn("green",FNc(3,0),5):PROCn("yellow on blue",FNc(7,0),&18)
PROCn("black again",FNc(9,0),9):PROCn("block",FNc(1,3),2):PROCn("hidden",FNc(3,3),1)
PROCn("double height",FNc(1,1)=129 AND FNc(1,2)=129 AND FNsum(1,1)<>FNsum(1,2),TRUE)
PRINT TAB(5,10);"x#";:PROCn("cursor",POS*100+VPOS,710)
VDU 31,5,10:PROCn("read",FNr,ASC"x"):VDU 31,6,10:PROCn("read #",FNr,ASC"#")
PRINT TAB(0,24)"last":PROCn("scrolled",FNat(0,23),ASC"l")
MODE 1:PRINT TAB(0,5);STRING$(120,"x");
VDU 31,10,6,23,8,5,6,0,0,0,0;0;
PROCn("kept",FNat(9,6),ASC"x"):PROCn("cleared",FNat(10,6),32)
PROCn("to the end",FNat(39,6),32):PROCn("the next line",FNat(0,7),ASC"x")
CLS:VDU 23,16,8;0;0;0;0;:PRINT TAB(3,3);"ab";:VDU 23,16,0;0;0;0;0;
PROCn("down",FNat(3,3),ASC"a"):PROCn("first",FNat(3,4),ASC"b")
CLS:VDU 23,16,2;0;0;0;0;:VDU 31,3,3:PRINT "ab";:VDU 23,16,0;0;0;0;0;
PROCn("left",FNat(36,3),ASC"a"):PROCn("on",FNat(35,3),ASC"b")
CLS:PRINT TAB(5,5);"m";:VDU 23,7,0,0,0,0;0;0;:PROCn("to the right",FNat(6,5),ASC"m")
VDU 23,7,0,1,0,0;0;0;:PROCn("to the left",FNat(5,5),ASC"m")
VDU 23,7,0,3,1,0;0;0;:PROCn("up",FNat(5,4),ASC"m")
PROCend
DEFFNr:LOCAL c%:SYS "OS_Byte",135 TO ,c%:=c%
DEFFNat(x%,y%):VDU 31,x%,y%:=FNr
REM a bit for each colour in a character of mode 7, and a sum of its bytes
DEFFNc(x%,y%):LOCAL i%,j%,p%,m%,h%:h%=10
FOR j%=0 TO h%-1:p%=s%+(y%*h%+j%)*l%+x%*8:FOR i%=0 TO 7
m%=m% OR 1<<(p%?i% AND 15) OR 1<<(p%?i%>>>4):NEXT:NEXT:=m%
DEFFNsum(x%,y%):LOCAL i%,j%,p%,m%
FOR j%=0 TO 9:p%=s%+(y%*10+j%)*l%+x%*8:FOR i%=0 TO 7:m%+=(p%?i%)*(j%+1):NEXT:NEXT:=m%
DEFPROCn(n$,got%,want%):IF got%<>want% THEN bad$+=n$+"="+STR$got%+" " ELSE ok%+=1
ENDPROC
DEFPROCend:MODE 0:IF bad$="" THEN bad$="Screen passed "+STR$ok%
SYS "OS_SetVarVal","BScreen$Result",bad$,LEN(bad$),0,0
END
