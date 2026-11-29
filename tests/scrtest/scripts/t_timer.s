# TIMER as a command: MAX, FREE, one-shot, repeat, list, status, STOP, errors
GET $m = TIMER MAX
PRINT "max: $m"
GET $f = TIMER FREE
PRINT "free: $f"
ON TIMER onTimer
TIMER 1 100
TIMER 3 50 200
GET $l = TIMER
PRINT "list: $l"
GET $s = TIMER 3
PRINT "status 3: $s"
GET $f = TIMER FREE
PRINT "free: $f"
GET $f = TIMER FREE 3
PRINT "free from 3: $f"
WAIT 500
GET $l = TIMER
PRINT "after 500: $l"
TIMER 3 STOP
GET $s = TIMER 3
PRINT "stopped: $s"
TIMER 1 10 10
TIMER 2 10 10
TIMER 3 10 10
TIMER 4 10 10
TIMER 5 10 10
TIMER 6 10 10
GET $f = TIMER FREE
PRINT "all running: $f"
TIMER 1 0
TIMER 2 0
TIMER 3 0
TIMER 4 0
TIMER 5 0
TIMER 6 0
ONERROR CONT
TIMER 7 100
PRINT "n 7: $.err"
TIMER 1 -5
PRINT "bad ms: $.err"
TIMER SCRIPT 1 100
PRINT "owner word: $.err"
TIMER FREE 9
PRINT "free 9: $.err"
EXIT
FN onTimer
  PRINT "tick: $arg"
END
