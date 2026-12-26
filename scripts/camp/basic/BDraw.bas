REM > BDraw : the module Draw
bad$="":ok%=0
DIM p% 2000,o% 8000,c% 16,d% 20,m% 24,b% 16
u%=256:N%=0
MODE 12
REM fills and rules: a square with one inside that turns the same way
PROCn:PROCr(100,100,200):PROCr(140,140,120):PROCe
GCOL 0,1:SYS "Draw_Fill",p%,0,0,0
PROCp(120,120,1):PROCp(200,200,1):PROCp(90,200,0):PROCp(310,200,0):PROCp(100,100,1):PROCp(298,296,1):PROCp(300,200,0):PROCp(200,300,0)
CLG:SYS "Draw_Fill",p%,2,0,0:PROCp(120,120,1):PROCp(200,200,0)
CLG:SYS "Draw_Fill",p%,3,0,0:PROCp(200,200,1)
CLG:SYS "Draw_Fill",p%,1,0,0:PROCp(200,200,0):PROCp(120,120,0)
CLG:SYS "Draw_Fill",p%,&18,0,0:PROCp(120,120,0):PROCp(100,200,1):PROCp(200,140,1)
CLG:SYS "Draw_Fill",p%,&04,0,0:PROCp(120,120,0):PROCp(400,600,1):PROCp(1200,20,1)
REM the window, actions, and an origin
CLG:VDU 24,150;0;1279;1023;:GCOL 3,3:SYS "Draw_Fill",p%,0,0,0:PROCp(120,120,-1):PROCp(200,200,3)
SYS "Draw_Fill",p%,0,0,0:PROCp(200,200,0):VDU 26:CLG
VDU 29,400;300;:GCOL 0,2:SYS "Draw_Fill",p%,0,0,0:PROCp(100,100,2):PROCp(90,90,0):VDU 29,0;0;:PROCp(500,400,2):CLG
REM a matrix: twice as large, turned to the left, moved
m%!0=0:m%!4=2*65536:m%!8=-2*65536:m%!12=0:m%!16=900*u%:m%!20=u%*0
GCOL 0,4:SYS "Draw_Fill",p%,0,m%,0:PROCp(690,210,4):PROCp(310,590,4):PROCp(290,400,0):PROCp(710,400,0):PROCp(500,190,0):PROCp(500,610,0):CLG
REM lines: butt and square caps, joins
c%!0=0:c%!4=4*65536
PROCn:PROCm(200,200):PROCl(600,200):PROCl(600,600):PROCe
GCOL 0,3:SYS "Draw_Stroke",p%,0,0,0,80*u%,c%,0
PROCp(204,200,3):PROCp(180,200,0):PROCp(400,232,3):PROCp(400,250,0):PROCp(400,168,3):PROCp(636,164,3):PROCp(600,592,3):PROCp(600,620,0)
c%?0=2:c%?1=2:c%?2=2:CLG:SYS "Draw_Stroke",p%,0,0,0,80*u%,c%,0
PROCp(170,230,3):PROCp(600,630,3):PROCp(634,164,0):PROCp(610,180,3)
c%?0=1:c%?1=1:c%?2=1:CLG:SYS "Draw_Stroke",p%,0,0,0,80*u%,c%,0
PROCp(170,230,0):PROCp(166,200,3):PROCp(634,164,0):PROCp(624,176,3)
c%?1=3:c%!8=&02000100:CLG:SYS "Draw_Stroke",p%,0,0,0,80*u%,c%,0
PROCp(50,200,3):PROCp(30,200,0):PROCp(130,220,3):PROCp(130,252,0):PROCp(190,270,3)
REM thin lines, closed paths with a hole, curves
CLG:SYS "Draw_Stroke",p%,0,0,0,0,0,0:PROCp(400,200,3):PROCp(400,204,0):PROCp(400,196,0):PROCp(600,400,3):PROCp(596,400,0):PROCp(604,400,0)
PROCn:PROCr(100,100,200):PROCe:CLG:SYS "Draw_Stroke",p%,0,0,0,40*u%,0,0:PROCp(200,200,0):PROCp(110,200,3):PROCp(290,200,3):PROCp(200,90,3)
PROCn:PROCm(200,200):PROCa(6):PROCv(200,480):PROCv(600,480):PROCv(600,200):PROCe
CLG:SYS "Draw_Fill",p%,0,0,0:PROCp(400,404,3):PROCp(400,416,0):PROCp(256,340,3):PROCp(236,340,0)
REM dashes
d%!0=0:d%!4=2:d%!8=100*u%:d%!12=60*u%
PROCn:PROCm(100,600):PROCl(1000,600):PROCe:c%!0=0
CLG:SYS "Draw_Stroke",p%,0,0,0,20*u%,c%,d%:PROCp(150,600,3):PROCp(230,600,0):PROCp(300,600,3):PROCp(390,600,0):PROCp(430,600,3)
d%!0=100*u%:CLG:SYS "Draw_Stroke",p%,0,0,0,0,c%,d%:PROCp(130,600,0):PROCp(200,600,3)
REM paths as output
PROCn:PROCr(100,100,200):PROCe
SYS "Draw_FlattenPath",p%,0,0 TO s%:PROCis("size",s%,4*3*4+4+8)
!o%=0:o%!4=1000:SYS "Draw_FlattenPath",p%,o%,0 TO e%:PROCis("end",e%-o%,52):PROCis("left",e%!4,1000-52):PROCis("first",!o%,2):PROCis("close",e%!-4,5)
!o%=0:o%!4=40:SYS "XDraw_FlattenPath",p%,o%,0 TO ;f:PROCis("too long",f AND 1,1)
SYS "Draw_ProcessPath",p%,&30000000,0,0,0,0,0,b%+&80000000
PROCis("box",(b%!0+b%!4*2+b%!8*3+b%!12*5)/256,100+200+900+1500)
SYS "Draw_TransformPath",p%,0,m%,0:PROCis("x",p%!4/256,700):PROCis("y",p%!8/256,200)
SYS "Draw_StrokePath",p%,0,0,0,40*u%,c%,0 TO s%:!o%=0:o%!4=s%
SYS "Draw_StrokePath",p%,o%,0,0,40*u%,c%,0 TO e%:PROCis("stroked",e%-o%,s%-8)
CLG:SYS "Draw_Fill",o%,0,0,0:PROCp(690,300,3):PROCp(500,300,0)
REM a path in two parts, elements it does not know, floating point
PROCn:PROCm(100,100):PROCl(300,100):PROCa(1):PROCa(p%+400):q%=p%+400:PROCl(300,300):PROCl(100,300):PROCe
CLG:SYS "Draw_Fill",p%,0,0,0:PROCp(200,280,3)
!p%=99:SYS "XDraw_Fill",p%,0,0,0 TO ;f:PROCis("unknown",f AND 1,1)
SYS "XDraw_FillFP",p%,0,0,0 TO ;f:PROCis("FP",f AND 1,1)
REM far outside the screen
PROCn:PROCm(-900000,-900000):PROCl(900000,-900000):PROCl(900000,900000):PROCe
CLG:SYS "Draw_Fill",p%,0,0,0:PROCp(600,200,3):PROCp(200,600,0):PROCp(500,480,3):PROCp(480,500,0)
MODE 0
IF bad$="" THEN bad$="Drawing passed "+STR$ok%
SYS "OS_SetVarVal","BDraw$Result",bad$,LEN(bad$),0,0
END
DEFPROCis(n$,a%,w%)
IF a%=w% THEN ok%+=1 ELSE IF LEN(bad$)<180 THEN bad$+=n$+": "+STR$a%+" not "+STR$w%+"  "
ENDPROC
DEFPROCp(x%,y%,w%):N%+=1:PROCis(STR$N%+" at "+STR$x%+","+STR$y%,POINT(x%,y%),w%):ENDPROC
DEFPROCr(x%,y%,s%):PROCm(x%,y%):PROCl(x%+s%,y%):PROCl(x%+s%,y%+s%):PROCl(x%,y%+s%):PROCa(5):ENDPROC
DEFPROCn:q%=p%:ENDPROC
DEFPROCa(a%):!q%=a%:q%+=4:ENDPROC
DEFPROCv(x%,y%):PROCa(x%*u%):PROCa(y%*u%):ENDPROC
DEFPROCm(x%,y%):PROCa(2):PROCv(x%,y%):ENDPROC
DEFPROCl(x%,y%):PROCa(8):PROCv(x%,y%):ENDPROC
DEFPROCe:PROCa(0):PROCa(0):ENDPROC
