REM > BKeys : keys that come while the disc is read, and one that is held
DIM b% 12000:PRINT "Type:"
a$="":REPEAT:OSCLI "Load !Fonts.Pixel.Medium.x90y45 "+STR$~b%
REPEAT:k%=INKEY(0):IF k%>31 THEN a$+=CHR$k%
UNTIL k%=-1 OR k%=13:UNTIL k%=13:PRINT a$
REM the delay and the rate are configured as 32 and 8, in 1/100 second
*FX 11,9
*FX 12
k%=GET:t%=TIME:n%=0
REPEAT:l%=INKEY(60):IF l%=k% THEN n%+=1:u%=TIME:IF n%=1 THEN f%=TIME
UNTIL l%<>k%
IF n%<4 THEN PRINT "It came ";n%+1;" times":END
f%-=t%:r=(u%-t%-f%)/(n%-1)
IF f%<30 OR f%>40 OR r<7 OR r>10 THEN PRINT "After ";f%;", every ";r ELSE PRINT "Repeats passed"
END
