REM > BPat : patterns of colours
bad$="":ok%=0
MODE 12
VDU 23,12,1,2,3,4,5,6,7,0
GCOL 16,0:RECTANGLE FILL 0,0,200,200
REM the pattern starts at the bottom left
PROCp(0,0,7):PROCp(2,0,0):PROCp(4,0,7):PROCp(0,4,5):PROCp(2,4,6):PROCp(0,12,1):PROCp(2,28,2)
SYS "OS_SetECFOrigin",2,4
RECTANGLE FILL 0,0,200,200
PROCp(2,4,7):PROCp(4,4,0):PROCp(0,0,2)
VDU 23,17,6,0;0;0,0,0
REM the bytes of a BBC Micro: pixels of 4 bits are mixed
VDU 23,3,&BF,&40,0,0,0,0,0,&2A
GCOL 32,0:RECTANGLE FILL 0,0,200,200
PROCp(0,0,7):PROCp(2,28,7):PROCp(0,28,15):PROCp(0,24,0):PROCp(2,24,8)
REM or ours
VDU 23,17,4,1|:VDU 23,3,&21,0,0,0,0,0,0,&43
RECTANGLE FILL 0,0,200,200
PROCp(0,28,1):PROCp(2,28,2):PROCp(0,0,3):PROCp(2,0,4)
REM with an action, and all four side by side
GCOL 0,1:RECTANGLE FILL 0,0,200,200:GCOL 32+3,0:RECTANGLE FILL 0,0,200,200
PROCp(0,0,2):PROCp(2,0,5):PROCp(0,8,1)
FOR I%=2 TO 5:VDU 23,I%,I%,I%,I%,I%,I%,I%,I%,I%:NEXT
GCOL 80,0:RECTANGLE FILL 0,0,200,200
FOR I%=0 TO 3:PROCp(I%*4,0,I%+2):PROCp(I%*4+2,0,0):NEXT
REM as a background, and back to one colour
GCOL 16,128:CLG:PROCp(600,600,2):PROCp(602,600,0)
GCOL 0,3:POINT 600,600:PROCp(600,600,3)
MODE 0
IF bad$="" THEN bad$="Patterns passed "+STR$ok%
SYS "OS_SetVarVal","BPat$Result",bad$,LEN(bad$),0,0
END
DEFPROCp(x%,y%,c%)
IF POINT(x%,y%)=c% THEN ok%+=1:ENDPROC
bad$+=STR$x%+","+STR$y%+": "+STR$POINT(x%,y%)+" not "+STR$c%+"  "
ENDPROC
