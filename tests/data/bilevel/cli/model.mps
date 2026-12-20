NAME bilevel-cli
ROWS
 N OBJ
 G recourse
COLUMNS
 MARKER 'MARKER' 'INTORG'
 x OBJ 0
 x recourse -1
 MARKER 'MARKER' 'INTEND'
 y OBJ -1
 y recourse 1
RHS
 RHS recourse 0
BOUNDS
 BV BND x
 LO BND y 0
 UP BND y 2
ENDATA
