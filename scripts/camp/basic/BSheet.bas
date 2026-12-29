REM > BSheet : fonts as pixels in files, and Font_SetFontMax; see mkfont.py
bad$="":ok%=0:DIM b% 256,e% 200,p%(9,900),w%(9),q% 32
ON ERROR bad$=LEFT$(bad$,99)+"error "+STR$ERR+" "+REPORT$+" at "+STR$ERL:PROCend
MODE 12
*Set Font$Prefix ADFS::0.$.!Fonts
REM 16 points are 20 by 10 pixels: 1/16 of those are in the name
big%=200*72*16
PROCpicture(0,"Plain.Medium",16,"aR",0):PROCn("levels",FNgrey(0)>20,TRUE)
SYS "Font_MakeBitmap",,"Plain.Medium",256,256,90,45,1
SYS "OS_File",5,"!Fonts.Plain.Medium.f320x160" TO t%,,l%:PROCn("made",t%,1):PROCn("its type",l%>>>8,&FFFFF6)
PROCpicture(1,"Plain.Medium",16,"aR",0):PROCn("the same",FNdiff(0,1),0)
SYS "Font_MakeBitmap",,"Plain.Medium",256,256,90,45,0
SYS "OS_File",5,"!Fonts.Plain.Medium.b320x160" TO t%:PROCn("made too",t%,1)
PROCpicture(1,"Plain.Medium",16,"aR",0):PROCn("still the other",FNdiff(0,1),0)
REM black and white
SYS "Font_SetFontMax",-1,-1,8*72*16,-1,-1,-1,-1,-1
SYS "Font_ReadFontMax" TO ,,t%:PROCn("FontMax2",t%,9216)
PROCpicture(2,"Plain.Medium",16,"aR",0):PROCn("no levels",FNgrey(2),0):PROCn("near",FNnear(0,2),0)
SYS "Font_MakeBitmap",,"Plain.Medium",256,256,90,45,8:SYS "Font_MakeBitmap",,"Plain.Medium",256,256,90,45,9
SYS "OS_File",5,"!Fonts.Plain.Medium.b320x160" TO t%:PROCn("gone",t%,0)
SYS "OS_File",5,"!Fonts.Plain.Medium.f320x160" TO t%:PROCn("gone too",t%,0)
PROCpicture(1,"Plain.Medium",16,"aR",0):PROCn("from outlines",FNdiff(1,2),0)
PROCpicture(1,"Plain.Medium",8,"aR",0):PROCn("small ones",FNgrey(1)>0,TRUE)
SYS "Font_SetFontMax",-1,-1,big%,8*72*16,-1,-1,-1,-1
PROCpicture(1,"Plain.Medium",16,"aR",0):PROCn("direct",FNdiff(1,2),0)
SYS "Font_SetFontMax",-1,-1,big%,big%,-1,-1,-1,-1
PROCpicture(1,"Plain.Medium",16,"aR",0):PROCn("as before",FNdiff(0,1),0)
REM quarters of a pixel, of 800 by 1600 millipoints
PROCpicture(9,"Plain.Medium",16,"R",0):PROCpicture(1,"Plain.Medium",16,"R",300):PROCn("whole pixels",FNdiff(9,1),0)
SYS "Font_SetFontMax",-1,-1,-1,-1,big%,big%,-1,-1
PROCpicture(1,"Plain.Medium",16,"R",0):PROCn("no part",FNdiff(9,1),0)
PROCpicture(3,"Plain.Medium",16,"aR",200):PROCpicture(4,"Plain.Medium",16,"aR",400)
PROCn("a quarter",FNdiff(0,3)>20,TRUE):PROCn("a half",FNdiff(3,4)>20 AND FNdiff(0,4)>FNdiff(0,3),TRUE)
SYS "Font_SetFontMax",-1,-1,-1,-1,big%,0,-1,-1
PROCpicture(3,"Plain.Medium",16,"aR",200):PROCpicture(4,"Plain.Medium",16,"aR",400)
SYS "Font_FindFont",,"Plain.Medium",256,256,0,0 TO h%
SYS "Font_MakeBitmap",,h%,256,256,90,45,3:SYS "Font_LoseFont",h%
SYS "Font_SetFontMax",-1,-1,-1,-1,0,0,-1,-1
PROCpicture(1,"Plain.Medium",16,"R",0):PROCn("in the file",FNdiff(9,1),0)
PROCpicture(1,"Plain.Medium",16,"aR",200):PROCn("a quarter there",FNdiff(3,1),0)
PROCpicture(1,"Plain.Medium",16,"aR",400):PROCn("a half there",FNdiff(4,1),0)
SYS "Font_MakeBitmap",,"Plain.Medium",256,256,90,45,9
PROCpicture(1,"Plain.Medium",16,"aR",400):PROCn("without it",FNdiff(0,1)>0,TRUE)
SYS "Font_SetFontMax",-1,-1,-1,-1,0,big%,-1,-1
PROCpicture(8,"Plain.Medium",8,"aR",400):SYS "Font_MakeBitmap",,"Plain.Medium",128,128,90,45,5
SYS "Font_SetFontMax",-1,-1,-1,-1,0,0,-1,-1
PROCpicture(1,"Plain.Medium",8,"aR",400):PROCn("half a row",FNdiff(8,1),0)
REM a font with outlines that slant and pixels that do not
PROCpicture(5,"Plain.Medium",12,"RH",0):PROCpicture(1,"Two.Kinds",12,"RH",0):PROCn("exact size",FNfar(5,1),0)
PROCpicture(6,"Plain.Slanted",11,"RH",0):PROCpicture(1,"Two.Kinds",11,"RH",0):PROCn("outlines",FNdiff(6,1),0)
SYS "Font_SetFontMax",-1,20*72*16,-1,-1,-1,-1,-1,-1
PROCpicture(1,"Two.Kinds",11,"RH",0):PROCn("FontMax1",FNdiff(6,1)>20,TRUE)
REM runs of black and white
PROCpicture(7,"Plain.Medium",20,"g8",0):PROCpicture(1,"Two.Kinds",20,"g8",0)
PROCn("runs",FNgrey(1),0):PROCn("as they should be",FNnear(7,1)<40,TRUE)
PROCend
DEFPROCpicture(n%,f$,s%,a$,m%):LOCAL h%,k%,X%,Y%
SYS "Font_FindFont",,f$,s%*16,s%*16,0,0 TO h%:CLG:SYS "Font_SetFontColours",0,0,1,14
SYS "Font_Paint",,a$,0,40000+m%,40000+2*m%:SYS "Font_LoseFont",h%
FOR Y%=80 TO 156 STEP 4:FOR X%=96 TO 176 STEP 2:p%(n%,k%)=POINT(X%,Y%):k%+=1:NEXT:NEXT:w%(n%)=k%-1
ENDPROC
DEFFNdiff(a%,b%):LOCAL k%,d%:FOR k%=0 TO w%(a%):IF p%(a%,k%)<>p%(b%,k%) THEN d%+=1
NEXT:=d%
DEFFNgrey(a%):LOCAL k%,d%:FOR k%=0 TO w%(a%):IF p%(a%,k%)>0 AND p%(a%,k%)<15 THEN d%+=1
NEXT:=d%
REM not the nearer of black and white
DEFFNnear(a%,b%):LOCAL k%,d%:FOR k%=0 TO w%(a%):IF ABS(p%(a%,k%)-p%(b%,k%))>7 THEN d%+=1
NEXT:=d%
DEFFNfar(a%,b%):LOCAL k%,d%:FOR k%=0 TO w%(a%):IF ABS(p%(a%,k%)-p%(b%,k%))>5 THEN d%+=1
NEXT:=d%
DEFPROCn(n$,got%,want%):IF got%<>want% THEN bad$+=n$+"="+STR$got%+" " ELSE ok%+=1
ENDPROC
DEFPROCend:MODE 0:IF bad$="" THEN bad$="Sheets passed "+STR$ok%
SYS "OS_SetVarVal","BSheet$Result",bad$,LEN(bad$),0,0
END
