REM > BArith : numbers and text
bad%=0
A%=7:b=2.5:C$="abc"
PROCn("sum",1+2*3-4/2,5)
PROCn("div",-17 DIV 5,-3):PROCn("mod",-17 MOD 5,-2)
PROCn("power",2^10,1024):PROCn("powers",2^3^2,64)
PROCn("minus",-2^2,4)
PROCn("shift",1<<4,16):PROCn("asr",-16>>2,-4):PROCn("lsr",-16>>>28,15)
PROCn("hex",&FF,255):PROCn("bin",%1011,11)
PROCn("and",12 AND 10,8):PROCn("or",12 OR 10,14):PROCn("eor",12 EOR 10,6)
PROCn("not",NOT 0,-1):PROCn("true",1=1,TRUE):PROCn("less",2<1,FALSE)
PROCn("ge",3>=3,TRUE):PROCn("ne",3<>3,FALSE)
PROCn("textless","abc"<"abd",TRUE):PROCn("textequal","a"+"b"="ab",TRUE)
PROCn("int",INT(-2.5),-3):PROCn("intneg",INT-0.1,-1)
PROCn("abs",ABS(-3.5),3.5):PROCn("sgn",SGN(-7),-1)
PROCr("sin",SIN(PI/6),0.5):PROCr("cos",COS(PI/3),0.5):PROCr("tan",TAN(PI/4),1)
PROCr("asn",ASN(1),PI/2):PROCr("acs",ACS(0.5),PI/3):PROCr("atn",ATN(1),PI/4)
PROCr("ln",LN(EXP(3)),3):PROCr("log",LOG(1000),3):PROCr("sqr",SQR(2)^2,2)
PROCr("rad",RAD(180),PI):PROCr("deg",DEG(PI),180)
PROCn("overflow",2147483647+1,2147483648)
PROCn("big",100000*100000,1E10)
PROCn("exponent",1.5E3,1500):PROCn("small",2E-3,0.002)
PROCs("str",STR$(1/3),"0.333333333"):PROCs("str2",STR$(100),"100")
PROCs("str3",STR$(1E20),"1E20"):PROCs("str4",STR$(-0.05),"-5E-2")
PROCs("strhex",STR$~(255),"FF"):PROCs("strneg",STR$~-1,"FFFFFFFF")
@%=&01020209:PROCs("fixed",STR$(3.14159),"3.14"):PROCs("fixed2",STR$(2),"2.00")
@%=&01010309:PROCs("expform",LEFT$(STR$(1234),6),"1.23E3")
@%=&90A
PROCn("val",VAL("12.5abc"),12.5):PROCn("val2",VAL("x"),0):PROCn("val3",VAL("-3"),-3)
PROCn("eval",EVAL("A%*2+1"),15):PROCs("evals",EVAL("C$+""d"""),"abcd")
PROCn("len",LEN("hello"),5):PROCn("asc",ASC("A"),65):PROCn("ascempty",ASC(""),-1)
PROCs("chr",CHR$(66),"B")
PROCs("left",LEFT$("hello",2),"he"):PROCs("left1",LEFT$("hello"),"hell")
PROCs("right",RIGHT$("hello",2),"lo"):PROCs("right1",RIGHT$("hello"),"o")
PROCs("mid",MID$("hello",2,3),"ell"):PROCs("mid2",MID$("hello",3),"llo")
PROCn("instr",INSTR("hello","l"),3):PROCn("instr2",INSTR("hello","l",4),4)
PROCn("instr3",INSTR("hello","z"),0)
PROCs("string",STRING$(3,"ab"),"ababab")
D$="hello":LEFT$(D$,2)="JA":PROCs("setleft",D$,"JAllo")
MID$(D$,3,1)="xyz":PROCs("setmid",D$,"JAxlo")
RIGHT$(D$,2)="??":PROCs("setright",D$,"JAx??")
A%+=3:PROCn("plus",A%,10):A%-=4:PROCn("minusis",A%,6)
C$+="!":PROCs("textplus",C$,"abc!")
SWAP A%,b:PROCn("swap",A%*10+b,26)
DIM M% 100
!M%=&12345678:PROCn("byte",?M%,&78):PROCn("byte1",M%?1,&56)
M%!4=99:PROCn("word",M%!4,99)
$M%="text":PROCs("text",$M%,"text"):PROCn("textend",M%?4,13)
|M%=PI:PROCn("float",|M%=PI,TRUE):M%?2=7:PROCn("byte2",M%?2,7)
DIM a%(3),r(2,2),s$(4)
a%()=5:PROCn("fill",SUM(a%()),20)
a%()=1,2,3,4:PROCn("list",a%(2),3):PROCn("dim",DIM(a%(),1),3)
PROCn("dims",DIM(r()),2):PROCn("dim2",DIM(r(),2),2)
DIM c%(3):c%()=a%()*2:PROCn("times",c%(3),8)
c%()=a%()+c%():PROCn("arrays",c%(1),6)
c%()+=a%():PROCn("arrayplus",c%(1),8):c%()=-a%():PROCn("arrayminus",c%(0),-1)
s$()="x":s$(1)="yy":PROCs("textarray",s$(0)+s$(1),"xyy"):PROCn("sumlen",SUMLEN(s$()),6)
DIM p(1,1),q(1,1),t(1,1):p()=1,2,3,4:q()=1,0,1,1
t()=p().q():PROCn("matrix",t(0,0)*1000+t(0,1)*100+t(1,0)*10+t(1,1),3274)
X=RND(-5):Y=RND(1):Z=RND(-5):PROCn("rnd",Y=RND(1),TRUE)
OK%=TRUE:FOR I%=1 TO 200:R%=RND(6):IF R%<1 OR R%>6 THEN OK%=FALSE
NEXT:PROCn("dice",OK%,TRUE)
IF bad%=0 THEN PRINT "Numbers and text passed"
END
DEF PROCn(n$,a,b):IF a<>b THEN PROCbad(n$,STR$(a),STR$(b))
ENDPROC
DEF PROCr(n$,a,b):IF ABS(a-b)>1E-8 THEN PROCbad(n$,STR$(a),STR$(b))
ENDPROC
DEF PROCs(n$,a$,b$):IF a$<>b$ THEN PROCbad(n$,a$,b$)
ENDPROC
DEF PROCbad(n$,a$,b$):bad%+=1:PRINT "BArith ";n$;" failed: ";a$;" not ";b$
ENDPROC
