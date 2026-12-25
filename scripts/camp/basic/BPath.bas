REM > BPath : files along a path
bad$="":ok%=0:DIM b% 300
ON ERROR PRINT REPORT$;" at ";ERL:END
REM Docs has Note, the root directory has ReadMe
PROCn("no path",FNinfo("Note"),0)
*Set File$Path ,Docs.
PROCn("File$Path",FNinfo("Note"),1):PROCn("here first",FNinfo("ReadMe"),1)
PROCn("nowhere",FNinfo("Nothing"),0):PROCn("a full name",FNinfo("$.Note"),0)
F%=OPENIN("Note"):PROCn("opened",F%<>0,TRUE)
A$=GET$#F%:CLOSE#F%:PROCs("its text",A$,"A note inside Docs.")
SYS "OS_File",255,"Note",b%,0:b%?19=13:PROCs("loaded",$b%,"A note inside Docs.")
SYS "OS_File",17,"Note" TO T%:PROCn("without the path",T%,0)
SYS "XOS_File",16,"Note",b%,0 TO E%;F%:PROCn("and to load",F% AND 1,1)
*Unset File$Path
SYS "OS_File",13,"Note",,,"Nix.,Docs." TO T%,,,,L%:PROCn("a path",T%,1):PROCn("length",L%,20)
*Set Text$Path $.Docs.
SYS "OS_File",15,"Note",,,"Text$Path" TO T%:PROCn("a variable",T%,1)
SYS "OS_Find",&41,"Note","$.,$.Docs." TO F%:PROCn("find on a path",F%<>0,TRUE):CLOSE#F%
SYS "OS_Find",&42,"Note","Text$Path" TO F%:PROCn("and a variable",F%<>0,TRUE):CLOSE#F%
SYS "OS_Find",&43,"Note" TO F%:PROCn("no path to open",F%,0)
PROCn("a name with its place",FNinfo("Text:Note"),1)
F%=OPENOUT("Text:New"):BPUT#F%,"x":CLOSE#F%
PROCn("written there",FNinfo("$.Docs.New"),1):PROCn("not here",FNinfo("New"),0)
*Delete Text:New
PROCn("deleted",FNinfo("$.Docs.New"),0)
PROCn("a disc",FNinfo("adfs::0.$.ReadMe"),1)
*Set Loop$Path Loop:
PROCn("a circle",FNinfo("Loop:ReadMe")>=0,TRUE)
*Unset Loop$Path
*Unset Text$Path
IF bad$="" THEN PRINT "Paths passed ";ok% ELSE PRINT bad$
END
DEFFNinfo(n$):LOCAL T%:SYS "OS_File",5,n$ TO T%:=T%
DEFPROCn(n$,got%,want%):IF got%<>want% THEN bad$+=n$+"="+STR$got%+"  " ELSE ok%+=1
ENDPROC
DEFPROCs(n$,got$,want$):IF got$<>want$ THEN bad$+=n$+"="+got$+"  " ELSE ok%+=1
ENDPROC
