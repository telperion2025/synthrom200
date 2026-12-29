REM Listens to the sound system: a voice on channel 2 records what channel 1
REM has put into the buffer before it.
ON ERROR PRINT REPORT$;" at line ";ERL:SYS "Sound_QInit":VOICES 1:END
N%=0:F%=0:M%=12000
DIM B% M%,C% 1024,D% 8
D%!0=&FFF10001:D%!4=&00020035:O%=D%
PROCassemble
SYS "Sound_InstallVoice",C%,0 TO E%,V%
PROCcheck("install",E%=0 AND V%=10)
SYS "Sound_InstallVoice",0,V% TO E%
PROCcheck("its name",FNtext(E%)="Listener")
SYS "Sound_InstallVoice",0,1 TO E%
PROCcheck("first name",FNtext(E%)="WaveSynth-Beep")
SYS "Sound_Configure" TO A%,L%,P%
PROCcheck("configured",A%=1 AND L%=208 AND P%=48)
VOICES 2:VOICE 2,"Listener"
SYS "Sound_AttachVoice",2,V% TO ,A%
PROCcheck("attached",A%=V%)
SYS "Sound_Enable" TO A%:SYS "Sound_Speaker" TO D%
PROCcheck("on",A%=2 AND D%=2)
SYS "Sound_Volume",127 TO A%
PROCcheck("volume",A%=127)
SYS "Sound_Stereo",1,-50 TO ,A%:STEREO 1,100:SYS "Sound_Stereo",1,-128 TO ,D%
PROCcheck("stereo",A%=0 AND D%=100)

REM Pitch and level
SOUND 2,-15,53,-1:PROCrest(5)
SYS "Sound_Pitch",&4000 TO A%:SYS "Sound_Pitch",&5000 TO D%
PROCcheck("pitch",ABS(A%-823)<2 AND ABS(D%-1646)<3)
PROCsound(-15,53,20):H%=T%
PROCcheck("middle C "+STR$FNhertz,ABS(FNhertz-262)<4)
PROCcheck("loud "+STR$T%,T%>2500)
PROCsound(-15,101,20):PROCcheck("octave "+STR$FNhertz,ABS(FNhertz-523)<6)
PROCsound(&17F,&4C00,20):PROCcheck("fraction "+STR$FNhertz,ABS(FNhertz-440)<6)
PROCsound(&16F,&4000,20):PROCcheck("16 less "+STR$T%,ABS(T%/H%-.5)<.08)
*Volume 111
PROCsound(-15,53,20):PROCcheck("volume 111 "+STR$T%,ABS(T%/H%-.5)<.08)
*Volume 127
*Tuning -4096
PROCsound(-15,53,20):PROCcheck("tuning "+STR$FNhertz,ABS(FNhertz-131)<3)
*Tuning 0
PROCsound(0,53,20):PROCcheck("silence",T%=0)
SOUND OFF:SYS "Sound_Enable" TO A%:PROCrest(5):D%=!Z%:PROCrest(10)
PROCcheck("off",A%=1 AND !Z%=D%)
SOUND ON

REM Every voice sounds and ends
FOR I%=1 TO 9
SYS "Sound_AttachVoice",1,I%
PROCsound(-15,53,4):PROCcheck("voice "+STR$I%,T%>1000 AND W%<M%-500)
NEXT
VOICE 1,"WaveSynth-Beep"

REM How long a buffer lasts: 9.984 ms
A%=!Z%:PROCrest(300):D%=!Z%-A%
PROCcheck("buffers "+STR$D%,ABS(D%-300.5)<2.5)

REM It goes on while a disc is read
DIM L% 12000
SOUND 1,-10,53,-1
A%=!Z%:D%=TIME
FOR I%=1 TO 4:OSCLI "Load BSound "+STR$~L%:NEXT
D%=TIME-D%:A%=!Z%-A%
SOUND 1,0,0,0
PROCcheck("disc "+STR$A%+" in "+STR$D%,D%>10 AND ABS(A%-D%)<4)

REM Tempo, beats and the queue
SYS "Sound_QFree" TO A%:PROCcheck("queue",A%=64)
PROCcheck("tempo",TEMPO=&1000)
BEATS 1000:PROCrest(10)
PROCcheck("beats",BEATS=1000 AND BEAT>=9 AND BEAT<=13)
PROCstart
A%=BEAT:SOUND 1,-15,53,2,40:PROCwait:PROCwave
PROCcheck("queued "+STR$U%+" "+STR$A%,ABS(U%*.0048+A%-40)<4)
BEATS 0:PROCcheck("no beats",BEATS=0)
TEMPO &800:PROCcheck("slow",TEMPO=&800)
PROCstart:SOUND 1,-15,53,2,10:PROCwait:PROCwave
PROCcheck("half as fast "+STR$U%,ABS(U%*.0048-20)<4)
SYS "Sound_QInit":PROCcheck("quiet",TEMPO=&1000)
FOR I%=1 TO 64:SYS "Sound_QSchedule",3000,0,0,0 TO A%:NEXT
SYS "Sound_QSchedule",3000,0,0,0 TO D%
PROCcheck("queue full",A%=0 AND D%<0)
SYS "Sound_QInit"
A%=0:SYS "OS_SWINumberFromString",,"Sound_QSchedule" TO A%
PROCcheck("name of SWI",A%=&401C1)

REM The bell, and OS_Word 7
OSCLI "FX 212,144":REM as loud as after *Configure Loud
PROCstart:VDU 7:PROCwait:PROCwave
PROCcheck("bell "+STR$FNhertz,T%>2500 AND ABS(FNhertz-515)<6)
PROCstart:SYS "OS_Word",7,O%:PROCwait:PROCwave
PROCcheck("OS_Word "+STR$FNhertz,ABS(FNhertz-262)<8)
SYS "Sound_RemoveVoice",0,V% TO E%
VOICES 1:STEREO 1,0
SYS "XSound_AttachNamedVoice",1,"Nobody" TO A%;D%
PROCcheck("no such voice",(D% AND 1)=1)
IF F%=0 PRINT "Sound passed ";N%
END

DEF PROCcheck(A$,A%)
N%+=1:IF NOT A% F%+=1:PRINT "FAILED: ";A$
ENDPROC
DEF FNtext(A%)
LOCAL A$
WHILE ?A%>31:A$+=CHR$?A%:A%+=1:ENDWHILE
=A$
DEF PROCrest(A%)
A%+=TIME:REPEAT UNTIL TIME>=A%
ENDPROC
REM Z%: buffers so far, where to record the next sample, and the end
DEF PROCstart
Z%!4=B%:Z%!8=B%+M%
ENDPROC
DEF PROCwait
REPEAT UNTIL Z%!4=Z%!8
ENDPROC
DEF PROCsound(A%,P%,D%)
PROCrest(3):PROCstart:SOUND 1,A%,P%,D%:PROCwait:PROCwave
SOUND 1,0,0,0
ENDPROC
REM T% = loudest, U% = the first sample, X% = waves, from R% to Y%, W% = the last
DEF PROCwave
LOCAL A%,B%
CALL wave
T%=W!0:U%=W!4:X%=W!8:R%=W!12:Y%=W!16:W%=W!20
T%=T%>>1:T%=16*(2^(T%>>4)-1)+(T% AND 15)*2^(T%>>4)
ENDPROC
DEF FNhertz
IF X%<2 =0
=INT((X%-1)/((Y%-R%)*48E-6)+.5)

DEF PROCassemble
FOR P=0 TO 2 STEP 2
P%=C%:[OPT P
.code% B fill:B fill:B fill:B fill
LDMFD R13!,{PC}:LDMFD R13!,{PC}:LDMFD R13!,{PC}
EQUD name-code%
.fill STMFD R13!,{R4}
ADR R4,Z%:LDMIA R4,{R0-R2}
ADD R0,R0,#1
.next LDRB R3,[R12,#-1] \ channel 1
CMP R1,R2:STRCCB R3,[R1],#1
MOV R3,#0:STRB R3,[R12],R11
CMP R12,R10:BCC next
STMIA R4,{R0,R1}
MOV R0,#8:LDMFD R13!,{R4,PC}
\ r0 = loudest, r1 = first, r2 = waves, r3, r4 = first and last, r5 = end
.wave LDR R6,Z%+8:SUB R6,R6,#M% AND &FF:SUB R6,R6,#M% AND &FF00
MOV R0,#0:MVN R1,#0:MOV R2,#0:MOV R3,#0:MOV R4,#0:MOV R5,#0
MOV R7,#0:MOV R8,#1 \ sample, sign before
.look LDRB R9,[R6,R7]
CMP R9,#1:BLS quiet
CMP R1,#0:MOVLT R1,R7
CMP R9,R0:MOVHI R0,R9
MOV R5,R7
AND R9,R9,#1
CMP R9,R8:MOV R8,R9:BCS quiet
ADD R2,R2,#1:MOV R4,R7
CMP R2,#1:MOVEQ R3,R7
.quiet ADD R7,R7,#1
CMP R7,#M% AND &FF00:BCC look
ADR R9,W:STMIA R9,{R0-R5}
MOV PC,R14
.W EQUD 0:EQUD 0:EQUD 0:EQUD 0:EQUD 0:EQUD 0
.Z% EQUD 0:EQUD 0:EQUD 0
.name EQUS "Listener"+CHR$0:ALIGN
]:NEXT
ENDPROC
