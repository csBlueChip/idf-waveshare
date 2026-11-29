# heredoc (PRINT PRINTG DEBUG <<[-]["]X["]), "text"_ (no line end), GFX SHOW as PRINT
LET $who = "Tim"
PRINT <<END
Hello $who
  # not a comment; not ; split
tab\tescape \$who \g7\g-\g9
END
	PRINT <<-END
		tabs stripped $who
	END
PRINT <<"RAW"
literal $who \n \g7 "quotes"
RAW
PRINTG <<-"BOX"
	7-9 $who
	1-3 \n
	BOX
PRINTG <<B2
7-8-9 $who \| \iy\pbcol\ip
1-2-3
B2
DEBUG <<D
debug $who
D
PRINT <<E
E
PRINT "Loading"_
PRINT '...'_
PRINT " done"
PRINTG "7-9"_
PRINTG "|"
PRINT <<END>>
PRINT <<1x>>
INK r
PRINT <<C
red $who
C
GFX SHOW demo map
INK 8
GET $l = GFX SHOW demo
PRINT "list: $l"
ONERROR CONT
PRINTG "\iq"
PRINT "bad: $.err"
PRINT "a" _
PRINT "bad: $.err"
DEBUG "d"_
PRINT "bad: $.err"
