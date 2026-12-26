REM > BColour : the modules ColourTrans and Hourglass
bad$="":ok%=0
DIM t% 256,q% 72,f% 32
black%=0:white%=&FFFFFF00:red%=&0000FF00:green%=&00FF0000:blue%=&FF000000:yellow%=&00FFFF00:grey%=&80808000
MODE 12
PROCn("white",white%,7):PROCn("red",red%,1):PROCn("yellow",&10E0F000,3):PROCn("black",&20102000,0)
SYS "ColourTrans_ReturnOppColourNumber",white% TO c%:PROCis("far from white",c%,0)
SYS "ColourTrans_ReturnOppGCOL",yellow% TO c%:PROCis("far from yellow",c%,4)
VDU 19,5,16,128,128,128
PROCn("grey",grey%,5):VDU 20
SYS "ColourTrans_ReturnGCOLForMode",yellow%,0,0 TO c%:PROCis("mode 0",c%,1)
SYS "ColourTrans_ReturnGCOLForMode",red%,1,0 TO c%:PROCis("mode 1",c%,1)
SYS "ColourTrans_ReturnColourNumberForMode",white%,15,0 TO c%:PROCis("mode 15",c%,255)
SYS "ColourTrans_ReturnOppColourNumberForMode",white%,15,0 TO c%:PROCis("far in mode 15",c%,0)
!q%=0:q%!4=&40404000:q%!8=&80808000:q%!12=&C0C0C000
SYS "ColourTrans_ReturnColourNumberForMode",grey%,1,q% TO c%:PROCis("own palette",c%,2)
SYS "XColourTrans_ReturnGCOLForMode",0,99,0 TO e%;f:PROCis("bad mode",f AND 1,1):PROCis("its number",!e%,25)
REM setting a colour, and with an action
SYS "ColourTrans_SetGCOL",red%,,,0,0 TO c%,,b%,a%:PROCis("set",c%,1):PROCis("bits",b%,2)
RECTANGLE FILL 0,0,100,100:PROCis("red",POINT(50,50),1)
SYS "ColourTrans_SetGCOL",green%,,,0,1:RECTANGLE FILL 0,0,100,100:PROCis("or green",POINT(50,50),3)
SYS "ColourTrans_SetGCOL",blue%,,,128,0 TO ,,,a%:PROCis("background",a%,128):CLG:PROCis("blue",POINT(50,50),4)
SYS "ColourTrans_SetOppGCOL",blue%,,,0,0:RECTANGLE FILL 0,0,100,100:PROCis("not blue",POINT(50,50),3)
REM tables
SYS "ColourTrans_SelectTable",12,0,0,0,t%:PROCis("to 2 colours",t%?0+t%?1+t%?7,1)
SYS "ColourTrans_SelectTable",1,0,12,0,t%:PROCis("4 to 16",!t%,&07030100)
SYS "ColourTrans_SelectTable",0,0,15,0,t%:PROCis("2 to 256",t%?0+t%?1,255)
REM the colours of a sprite
DIM s% 2000:!s%=2000:s%!8=16:SYS "OS_SpriteOp",&109,s%:SYS "OS_SpriteOp",&110,s%,"a",0,0,0,20,20
SYS "ColourTrans_SelectTable",12,0,15,0,t%:SYS "ColourTrans_SelectTable",s%,"a",15,0,t%+128,0
d%=0:FOR I%=0 TO 15:d%-=t%?I%<>t%?(I%+128):NEXT:PROCis("sprite",d%,0)
REM text
SYS "ColourTrans_ReturnFontColours",1,white%,black%,14 TO h%,b%,f%,o%:PROCis("font handle",h%,1):PROCis("back",b%,7):PROCis("text",f%+o%,0)
FOR I%=0 TO 15:VDU 19,I%,16,I%*17,I%*17,I%*17:NEXT
SYS "ColourTrans_ReturnFontColours",0,black%,white%,14 TO ,b%,f%,o%:PROCis("greys",b%*10000+f%*100+o%,114)
SYS "ColourTrans_ReturnFontColours",0,white%,black%,3 TO ,b%,f%,o%:PROCis("greys down",f%+o%,0)
SYS "ColourTrans_SetFontColours",0,black%,white%,14:SYS "Font_CurrentFont" TO ,b%,f%,o%:PROCis("font manager",b%*10000+f%*100+o%,114)
REM 256 colours: what the calls say is what the screen gets
MODE 15:q%!0=149:q%!4=-1:SYS "OS_ReadVduVariables",q%,q%:s%=!q%
REPEAT READ e%:IF e%<>1 THEN PROCscreen(e%)
UNTIL e%=1
DATA &FFFFFF00,&80808000,&30609000,&F0A05000,1
FOR I%=0 TO 255:SYS "ColourTrans_GCOLToColourNumber",I% TO n%:SYS "ColourTrans_ColourNumberToGCOL",n% TO g%:IF g%<>I% THEN bad$+="GCOL "+STR$I%+" "
NEXT
SYS "ColourTrans_SelectTable",15,0,15,0,t%:d%=0:FOR I%=0 TO 255:d%-=t%?I%<>I%:NEXT:PROCis("same table",d%,0)
SYS "ColourTrans_SelectGCOLTable",15,0,15,0,t%:d%=0:FOR I%=0 TO 255:SYS "ColourTrans_GCOLToColourNumber",t%?I% TO n%:d%-=n%<>I%:NEXT:PROCis("GCOL table",d%,0)
SYS "ColourTrans_InvalidateCache"
MODE 0
REM the hourglass: the VIDC cannot be read, so only what the calls return
SYS "Hourglass_On":SYS "Hourglass_Start",5
SYS "Hourglass_LEDs",3,0 TO l%:PROCis("lights",l%,0)
SYS "Hourglass_LEDs",1,-1 TO l%:PROCis("lights on",l%,3)
SYS "Hourglass_LEDs",0,-1 TO l%:PROCis("lights turned",l%,2)
SYS "Hourglass_Percentage",42:TIME=0:REPEAT UNTIL TIME>50
SYS "OS_Byte",106,1 TO ,p%:PROCis("pointer kept",p% AND 127,0):SYS "OS_Byte",106,0
SYS "Hourglass_Off":SYS "Hourglass_LEDs",0,-1 TO l%:PROCis("still on",l%,2)
SYS "Hourglass_Off":SYS "Hourglass_LEDs",0,-1 TO l%:PROCis("off",l%,0)
SYS "Hourglass_On":SYS "Hourglass_On":SYS "Hourglass_LEDs",1,0:SYS "Hourglass_Smash":SYS "Hourglass_LEDs",0,-1 TO l%:PROCis("smashed",l%,0)
IF bad$="" THEN bad$="Colours passed "+STR$ok%
SYS "OS_SetVarVal","BColour$Result",bad$,LEN(bad$),0,0
END
DEFPROCis(n$,a%,b%)
IF a%=b% THEN ok%+=1 ELSE IF LEN(bad$)<180 THEN bad$+=n$+": "+STR$a%+" not "+STR$b%+"  "
ENDPROC
DEFPROCn(n$,e%,w%)
LOCAL c%,g%
SYS "ColourTrans_ReturnColourNumber",e% TO c%:SYS "ColourTrans_ReturnGCOL",e% TO g%
PROCis(n$,c%*256+g%,w%*257)
ENDPROC
REM the pixel that is drawn is the one named, and none is nearer
DEFPROCscreen(e%)
LOCAL c%,g%,n%,I%,b%,d%
SYS "ColourTrans_ReturnColourNumber",e% TO c%:SYS "ColourTrans_SetGCOL",e%,,,0,0 TO g%
RECTANGLE FILL 0,1000,40,23:PROCis("pixel of "+STR$~e%,?s%,c%)
SYS "ColourTrans_GCOLToColourNumber",g% TO n%:PROCis("GCOL of "+STR$~e%,n%,c%)
b%=1E9:FOR I%=0 TO 255:d%=FNfar(I%,e%):IF d%<b% THEN b%=d%
NEXT:PROCis("nearest to "+STR$~e%,FNfar(c%,e%),b%)
ENDPROC
DEFFNfar(p%,e%)
LOCAL t%,r%,g%,b%
t%=p% AND 3:r%=t%+(p% AND 4)+(p% AND 16)/2:g%=t%+(p% AND 96)/8:b%=t%+(p% AND 8)/2+(p% AND 128)/16
=2*FNsq(r%,e%>>>8)+3*FNsq(g%,e%>>>16)+FNsq(b%,e%>>>24)
DEFFNsq(l%,w%)
LOCAL h%:w%=w% AND 255:h%=w%>>>4:IF (w% AND 15)<h% THEN h%=w% AND 15
=(l%*16-w%+h%)^2
