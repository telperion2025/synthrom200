REM > BFlow : statements
bad%=0
S%=0:FOR I%=1 TO 10:S%+=I%:NEXT:PROCn("for",S%,55)
S%=0:FOR I%=10 TO 1 STEP -3:S%+=I%:NEXT I%:PROCn("step",S%,22)
S=0:FOR I=0 TO 1 STEP 0.25:S+=I:NEXT:PROCn("forreal",S,2.5)
S%=0:FOR I%=1 TO 3:FOR J%=1 TO 3:S%+=I%*J%:NEXT J%,I%:PROCn("nested",S%,36)
S%=0:REPEAT:S%+=1:UNTIL S%=5:PROCn("repeat",S%,5)
S%=0:WHILE S%<7:S%+=1:ENDWHILE:PROCn("while",S%,7)
WHILE FALSE
  S%=99
  WHILE TRUE:ENDWHILE
ENDWHILE
PROCn("skipwhile",S%,7)
IF S%=7 THEN
  S%=1
  IF S%=2 THEN
    S%=3
  ELSE
    S%=4
  ENDIF
ELSE
  S%=5
ENDIF
PROCn("blockif",S%,4)
IF S%=1 THEN S%=10 ELSE S%=11
PROCn("lineelse",S%,11)
IF S%=11 S%=12
PROCn("nothen",S%,12)
FOR I%=1 TO 4
  CASE I% OF
    WHEN 1:PROCn("case1",I%,1)
    WHEN 2,3:S%+=100
      S%+=1
    OTHERWISE S%+=1000
  ENDCASE
NEXT
PROCn("case",S%,1214)
CASE "b" OF
  WHEN "a":S%=1
  WHEN "b":S%=2
ENDCASE
PROCn("casetext",S%,2)
CASE TRUE OF
  WHEN S%=1:S%=5
  WHEN S%=2:S%=6
ENDCASE
PROCn("casetrue",S%,6)
GOSUB 7000
PROCn("gosub",S%,77)
ON 2 GOSUB 7010,7020,7030
PROCn("ongosub",S%,2)
ON 3 GOTO 2000,2000,2100
2000 PROCn("ongoto",1,0)
2100 ON 9 GOSUB 7010 ELSE S%=9
PROCn("onelse",S%,9)
ON 2 PROCone,PROCtwo:PROCn("onproc",S%,222)
PROCn("fn",FNfact(10),3628800)
PROCn("fnmulti",FNmulti(5),15)
X%=1:Y%=2:PROCswap(X%,Y%):PROCn("return",X%*10+Y%,21)
L%=5:PROClocal:PROCn("local",L%,5)
DIM v%(3):v%()=1:PROCarray(v%()):PROCn("arraypar",SUM(v%()),13)
PROClocalarray:PROCn("localarray",v%(0),10)
RESTORE 8000:READ A%,B$,C$,D:PROCs("read",B$+"|"+C$,"word |a,b"):PROCn("readn",A%+D,14.5)
RESTORE +2
DATA 1
DATA 2
DATA 3
READ A%:PROCn("restoreplus",A%,3)
PROCerr:PROCn("error",E%,18)
LOCAL ERROR
ON ERROR LOCAL:E%=ERR:GOTO 3000
S%=1/0
3000 PROCn("onerror",E%,18):PROCs("report",REPORT$,"Division by zero")
RESTORE ERROR
ON ERROR E%=ERR:M$=REPORT$:GOTO 4000
ERROR 42,"Mine"
4000 PROCn("mine",E%,42):PROCs("mine2",M$,"Mine")
ON ERROR E%=ERR:GOTO 5000
PRINT nothere
5000 PROCn("unknown",E%,26)
ON ERROR OFF
F%=OPENOUT "BData":BPUT#F%,65:BPUT#F%,"line one":PRINT#F%,12,1.5,"text":PROCn("ptr",PTR#F%,27)
CLOSE#F%
F%=OPENIN "BData":PROCn("bget",BGET#F%,65):PROCs("gets",GET$#F%,"line one")
INPUT#F%,A%,B,C$:PROCn("input",A%+B,13.5):PROCs("inputs",C$,"text"):PROCn("eof",EOF#F%,TRUE)
PROCn("ext",EXT#F%,27):PTR#F%=0:PROCn("ptrset",BGET#F%,65):CLOSE#F%
OSCLI "Delete BData"
PROCn("missing",OPENIN "BData",0)
SYS "OS_ConvertHex4",&ABCD,STRING$(20," ")+"",20 TO A$:PROCs("sys",A$,"ABCD")
DIM m% 20:SYS "OS_ConvertCardinal4",1234,m%,20 TO ,E%,R%:PROCn("sys2",E%-m%,4):PROCn("sys3",R%,16)
SYS "XOS_CLI","nosuchthing" TO P%;F%:PROCn("sysflags",F% AND 1,1)
PROCrecurse(200):PROCn("recurse",depth%,200)
IF bad%=0 THEN PRINT "Statements passed"
END
7000 S%=77:RETURN
7010 S%=1:RETURN
7020 S%=2:RETURN
7030 S%=3:RETURN
8000 DATA 12, word ,"a,b",2.5
DEF PROCone:S%=111:ENDPROC
DEF PROCtwo:S%=222:ENDPROC
DEF FNfact(n%):IF n%<2 THEN =1 ELSE =n%*FNfact(n%-1)
DEF FNmulti(n%)
LOCAL t%,i%
FOR i%=1 TO n%:t%+=i%:NEXT
=t%
DEF PROCswap(RETURN a%,RETURN b%):LOCAL t%:t%=a%:a%=b%:b%=t%:ENDPROC
DEF PROClocal:LOCAL L%:PROCn("localzero",L%,0):L%=9:ENDPROC
DEF PROCarray(a%()):a%(0)=10:ENDPROC
DEF PROClocalarray:LOCAL v%():DIM v%(5):v%()=3:PROCn("inlocal",SUM(v%()),18):ENDPROC
DEF PROCerr
LOCAL ERROR
ON ERROR LOCAL:E%=ERR:ENDPROC
FOR I%=1 TO 3:S%=1/0:NEXT
ENDPROC
DEF PROCrecurse(n%):depth%=n%:IF n%<200 THEN PROCrecurse(n%+1)
IF n%=200 THEN depth%=200
IF n%>1 AND n%<200 THEN depth%=200
IF depth%<200 THEN PROCdown(1)
ENDPROC
DEF PROCdown(n%):depth%=n%:IF n%<200 THEN PROCdown(n%+1)
ENDPROC
DEF PROCn(n$,a,b):IF a<>b THEN PROCbad(n$,STR$(a),STR$(b))
ENDPROC
DEF PROCs(n$,a$,b$):IF a$<>b$ THEN PROCbad(n$,a$,b$)
ENDPROC
DEF PROCbad(n$,a$,b$):bad%+=1:PRINT "BFlow ";n$;" failed: ";a$;" not ";b$
ENDPROC
