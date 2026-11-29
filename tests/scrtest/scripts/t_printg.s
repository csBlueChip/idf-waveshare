# text graphics: PRINTG, \gX, glyphs in variables, files get ASCII, $.gfx
PRINTG "7---9"
PRINTG "| a |"
PRINTG "1---3"
PRINTG "<>^v # 5 \7 \| \\ \$ end"
PRINTG "two\nlines"
PRINT "x\g7y\g-z\g#"
LET $b = "4-6"
PRINTG "[$b]"
LET $c = "\g8"
PRINT "var: $c"
PRINT "gfx: $.gfx"
FWRITE tg "\g7\g-\g9 ok"
FSEEK tg START
FREAD $r tg EOL
PRINT "file: $r"
ONERROR CONT
PRINT "\gx"
PRINT "bad: $.err"
