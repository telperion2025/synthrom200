REM > BCall : CALL with parameters, its functions for machine code, and USR
bad$="":ok%=0
DIM code% 600, b% 20, l%(3,4), q(5)
a=12.5:a%=42:a$="char":!b%=&1234:l%(1,2)=77:B%=3
DIM r% 256
FOR O%=0 TO 2 STEP 2:P%=code%
[OPT O%
.list STMFD R13!,{R14}
ADR R0,store:LDR R0,[R0]
STR R10,[R0],#4
.loop SUBS R10,R10,#1:LDMGEIA R9!,{R1,R2}:STMGEIA R0!,{R1,R2}:BGE loop
STR R1,[R0]:LDMFD R13!,{PC}^
.store EQUD r%
.double STMFD R13!,{R14}
LDR R0,[R9]:MOV R4,R0:LDR R9,[R9,#4]:MOV R5,R9:MOV R10,R14
STMFD R13!,{R4,R5,R10}
ADR R14,back:ADD PC,R10,#&30
.back LDMFD R13!,{R4,R5,R10}
ADD R0,R0,R0:ADR R14,done:ADD PC,R10,#&34
.done LDMFD R13!,{PC}
.eval STMFD R13!,{R14}:MOV R10,R14:ADR R11,string:ADR R14,got:ADD PC,R10,#&44
.got MOV R4,#0:MOVEQ R4,#1:MOVMI R4,#2
ADR R3,store:LDR R3,[R3]:STMIA R3,{R0,R1,R2,R4}
LDMFD R13!,{PC}
.string EQUS "a%+B%*2":EQUB 13:ALIGN
.half STMFD R13!,{R14}:MOV R8,R14:LDR R9,[R9]:MOV R7,R9:ADR R14,h1:ADD PC,R8,#&5C
.h1 ADR R14,h2:MOV R9,R7:STMFD R13!,{R7}:ADD PC,R8,#&60
.h2 LDMFD R13!,{R9}:ADR R14,h3:ADD PC,R8,#&58
.h3 LDMFD R13!,{PC}
]:NEXT
CALL list,a,a%,a$,?b%,!b%,$b%,l%(),l%(1,2),q()
PROCn("parameters",!r%,9)
REM the last is first; for each an address and a type
RESTORE:FOR I%=0 TO 8:READ T%:PROCn("type "+STR$I%,r%!(8+8*I%),T%):NEXT
DATA 261,4,260,129,4,0,128,4,5
PROCn("l%(1,2)",!(r%!12),77):PROCn("$b%",r%!28,b%):PROCn("a%",!(r%!60),42)
CALL double,a%:PROCn("a% twice",a%,84):B%=3
CALL eval:PROCn("EVAL",!r%,90):PROCn("its type",r%!12,0)
CALL half,a:PROCn("a twice",a*4,100)
A%=135:PROCn("OS_Byte",(USR&FFF4 AND &FF0000)DIV 65536,MODE)
IF bad$="" THEN PRINT "Calls passed ";ok% ELSE PRINT bad$
END
DEFPROCn(n$,got%,want%):IF got%<>want% THEN bad$+=n$+"="+STR$got%+" " ELSE ok%+=1
ENDPROC
