REM > BFont : the font manager and the fonts in !Fonts; see mkfont.py
bad$="":ok%=0:DIM b% 256,e% 200
ON ERROR bad$=LEFT$(bad$,99)+"error "+STR$ERR+" "+REPORT$+" at "+STR$ERL:PROCend
MODE 12
*Set Font$Prefix ADFS::0.$.!Fonts
SYS "Font_CacheAddr" TO v%:PROCn("version",v%,200)
REM the list
$b%="":n%=0:a$="":REPEAT:SYS "Font_ListFonts",,b%,n%,-1 TO ,,n%:IF n%<>-1 THEN a$+=$b%+" "
UNTIL n%=-1:PROCs("list",a$,"Pixel.Medium Plain.Medium Plain.Slanted ")
REM a font and its handle
SYS "Font_FindFont",,"Plain.Medium",24*16,24*16,0,0 TO h%,,,,x%,y%
PROCn("across",x%,90):PROCn("down",y%,45)
SYS "Font_FindFont",,"plain.medium",24*16,24*16,0,0 TO i%:PROCn("same handle",i%,h%)
SYS "Font_ReadDefn",h%,b% TO ,,x%,y%,,,,u%
PROCs("its name",$b%,"Plain.Medium"):PROCn("its size",x%,384):PROCn("twice",u%,2)
SYS "Font_LoseFont",h%
SYS "Font_CurrentFont" TO i%:PROCn("current",i%,h%)
SYS "Font_ReadFontPrefix",h%,b%,256:PROCs("prefix",FNzero(b%),"ADFS::0.$.!Fonts.Plain.Medium.")
SYS "XFont_FindFont",,"Plain.None",160,160,0,0 TO r%;F%
PROCn("no such font",F% AND 1,1):PROCs("which one",FNzero(r%+4),"Font 'Plain.None' not found")
SYS "XFont_SetFont",77 TO ;F%:PROCn("no such handle",F% AND 1,1)
REM widths: 24000 millipoints for an em; A = 0.6, H = 0.64, i = 0.248
SYS "Font_StringWidth",,"AHi",1E9,1E9,-1,99 TO ,,x%,y%,n%,i%
PROCn("width",x%,35712):PROCn("height",y%,0):PROCn("characters",n%,3):PROCn("index",i%,3)
SYS "Font_StringWidth",,"AAA AAA AAA",100000,1E9,32,99 TO ,,x%,,n%,i%
PROCn("split",i%,7):PROCn("its width",x%,14400*6+6720):PROCn("splits",n%,1)
SYS "Font_StringWidth",,"AAAAA",1E9,1E9,-1,2 TO ,,x%:PROCn("part",x%,28800)
a$="A"+CHR$9+CHR$&10+CHR$&27+CHR$0+"A"+CHR$21+"not this"+CHR$26+"A"+CHR$26+CHR$h%
SYS "Font_StringWidth",,a$,1E9,1E9,-1,99 TO ,,x%:PROCn("moves",x%,43200+10000)
SYS "XFont_StringWidth",,CHR$2,1E9,1E9,-1,99 TO ;F%:PROCn("bad control",F% AND 1,1)
SYS "Font_FindCaret",,"AAAA",30000,0 TO ,,x%,,n%:PROCn("caret",x%,28800):PROCn("after",n%,2)
SYS "Font_FindCaretJ",,"A A A",40000,0,8000,0 TO ,,x%,,n%:PROCn("wide caret",x%,14400*2+14720):PROCn("after it",n%,3)
SYS "Font_StringBBox",,"AA" TO ,x%,,i%,y%:PROCn("box left",x%,480):PROCn("right",i%,28320):PROCn("top",y%,16800)
SYS "Font_CharBBox",h%,ASC"A",16 TO ,x%,y%,i%,j%:PROCn("box",x%*1000000+y%*10000+i%*100+j%,3644)
SYS "Font_ReadInfo",h% TO ,x%,y%,i%,j%:PROCn("all boxes",x%<=0 AND y%<=-12 AND i%>=50 AND j%>=47,TRUE)
SYS "Font_ConverttoOS",,4000,-400 TO ,x%,y%:PROCn("OS units",x%*10+y%,99)
SYS "Font_Converttopoints",,10,2 TO ,x%,y%:PROCn("points",x%+y%,4800)
REM colours
SYS "Font_SetFontColours",0,8,9,6:SYS "Font_CurrentFont" TO ,x%,y%,i%:PROCn("colours",x%*100+y%*10+i%,896)
SYS "Font_ReadColourTable",,b%:PROCn("table",b%?0*10000+b%?2*100+b%?15,80915)
SYS "Font_ReadThresholds",,b%:PROCn("offset",?b%,6):PROCn("first",b%?1,2):PROCn("last",b%?7,14):PROCn("end",b%?8,&FF)
SYS "Font_StringWidth",,CHR$17+CHR$3,1E9,1E9,-1,99:SYS "Font_FutureFont" TO ,,x%:PROCn("future",x%,3)
SYS "Font_CurrentFont" TO ,,x%:PROCn("still",x%,9)
REM all levels: characters against pictures of them made elsewhere
SYS "Font_SetFontColours",0,0,1,14
DIM p% 5000:OSCLI "Load !Fonts.Expected "+STR$~p%
WHILE ?p%:PROCcompare:ENDWHILE
REM lines, places and what is outside the window
CLG:SYS "Font_SetFont",h%:SYS "Font_SetFontColours",0,0,1,14
SYS "Font_Paint",,CHR$25+CHR$(-20 AND 255)+CHR$20+"II"+CHR$25+CHR$0+CHR$0+"I",16,100,100
PROCn("underlined",POINT(120,94),15):PROCn("no more",POINT(145,94),0)
CLG:SYS "Font_Paint",,"I",0,400*100,400*200:PROCn("points",POINT(108,210),15)
CLG:VDU 24,0;0;107;1023;:SYS "Font_Paint",,"H",16,100,100:VDU 26
PROCn("window",POINT(106,120)*100+POINT(108,120),1500)
CLG:VDU 29,100;100;:SYS "Font_Paint",,"I",16,0,0:VDU 29,0;0;:PROCn("origin",POINT(108,110),15)
CLG:SYS "Font_SetFontColours",0,5,1,14:MOVE 100,80:MOVE 400,160:MOVE 380,100
SYS "Font_Paint",,"I I",19,100,100
PROCn("rubbed out",POINT(300,150),5):PROCn("not there",POINT(400,150),0)
x%=380:REPEAT:x%-=2:UNTIL POINT(x%,110)=15:PROCn("at the right",x%>360 AND x%<380,TRUE)
CLG:SYS "Font_Caret",7,40,16,100,100:PROCn("caret line",POINT(100,120),7)
SYS "Font_Caret",7,40,16,100,100:PROCn("caret gone",POINT(100,120),0)
REM other modes
MODE 15:SYS "Font_SetPalette",,0,1,14,&FF000000,&00FF0000:SYS "Font_SetFontColours",0,0,1,14
SYS "Font_Paint",,"I",16,100,100:PROCn("256 colours",POINT(108,120)+TINT(108,120)/64,14)
MODE 0:SYS "Font_SetFontColours",0,0,1,0:SYS "Font_Paint",,"I",16,100,100
PROCn("two colours",POINT(108,120),1):PROCn("beside",POINT(120,120),0)
MODE 9:SYS "Font_Paint",,"I",16,100,100:SYS "Font_ReadDefn",h%,b% TO ,,,,x%
PROCn("it follows the mode",x%,45):PROCn("wide pixels",POINT(108,120),1)
SYS "Font_LoseFont",h%:SYS "XFont_SetFont",h% TO ;F%:PROCn("lost",F% AND 1,1)
PROCend
DEFPROCcompare:LOCAL n$,d%,m%,w%,g%
n$=LEFT$($(p%+1),?p%):p%+=1+?p%
s%=?p%:c%=p%?1:x%=FNs(p%?2):y%=FNs(p%?3):w%=p%?4:g%=p%?5:p%+=6
SYS "Font_FindFont",,n$,s%*16,s%*16,0,0 TO i%:CLG:SYS "Font_SetFontColours",0,0,1,14
SYS "Font_Paint",,CHR$c%,16,400,400
FOR Y%=0 TO g%-1:FOR X%=0 TO w%-1
D%=ABS(POINT(400+(x%+X%)*2,400+(y%+Y%)*4)-?p%):p%+=1:d%+=D%:IF D%>4 THEN m%+=1
NEXT:NEXT:SYS "Font_LoseFont",i%
IF m%*50>w%*g% OR d%*2>w%*g%*3 THEN PROCn(n$+STR$s%+CHR$c%+" "+STR$m%+"/"+STR$d%+" of",w%*g%,0) ELSE ok%+=1
ENDPROC
DEFFNs(v%):IF v%>127 THEN =v%-256 ELSE =v%
DEFFNzero(p%):LOCAL a$:WHILE ?p%>31:a$+=CHR$?p%:p%+=1:ENDWHILE:=a$
DEFPROCn(n$,got%,want%):IF got%<>want% THEN bad$+=n$+"="+STR$got%+" " ELSE ok%+=1
ENDPROC
DEFPROCs(n$,got$,want$):IF got$<>want$ THEN bad$+=n$+"="+got$+" " ELSE ok%+=1
ENDPROC
DEFPROCend:MODE 0:IF bad$="" THEN bad$="Fonts passed "+STR$ok%
SYS "OS_SetVarVal","BFont$Result",bad$,LEN(bad$),0,0
END
