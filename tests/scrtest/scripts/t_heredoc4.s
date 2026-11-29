# heredoc literal lines skip the VARS check, expanded ones do not
VARS $a
LET $a = 1
PRINT <<"R"
$b literal
R
PRINT <<X
$b expanded
X
